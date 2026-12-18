// self updater. asks github for the newest release, grabs the .nro, and swaps it in when the app closes.
// cant swap it while running cuz romfs (music, fonts) is literally being read out of that file rn
#ifdef __SWITCH__
#include "platform.h"

#include <switch.h>
#include <curl/curl.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sys/stat.h>
#include <thread>

static std::mutex g_mx;
static UpdateInfo g_info;
static std::thread g_th;
static std::atomic<bool> g_stop(false);
static std::string g_self = "sdmc:/switch/activity-log.nro", g_url;
static bool g_net = false;
static bool g_fake = false;   // debug_update file = pretend theres a new version, nothing real gets touched

static const char* DIR_ = "sdmc:/switch/activity-log";
static std::string tmpPath() { return std::string(DIR_) + "/update.nro"; }

void platSetSelfPath(const char* p) {
    if (p && !strncmp(p, "sdmc:/", 6)) g_self = p;
}

UpdateInfo platUpdateInfo() {
    std::lock_guard<std::mutex> l(g_mx);
    return g_info;
}
static void setState(int s, const std::string& err = "") {
    std::lock_guard<std::mutex> l(g_mx);
    g_info.state = s;
    if (!err.empty()) g_info.err = err;
}

static size_t toString(char* p, size_t n, size_t k, void* ud) {
    ((std::string*)ud)->append(p, n * k);
    return g_stop ? 0 : n * k;
}
static size_t toFile(char* p, size_t n, size_t k, void* ud) {
    if (g_stop) return 0;
    return fwrite(p, n, k, (FILE*)ud) * n;
}
static int onProgress(void*, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    if (g_stop) return 1;
    if (total > 0) {
        std::lock_guard<std::mutex> l(g_mx);
        g_info.progress = (float)now / (float)total;
    }
    return 0;
}

static CURL* easy(const std::string& url) {
    CURL* c = curl_easy_init();
    if (!c) return nullptr;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "NX-Activity-Log-updater");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);   // release assets bounce to githubs file cdn
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    return c;
}

// tiny json picker. github's reply is big but we only need 3 strings out of it, no need for a whole parser lol
static std::string jsonStr(const std::string& j, size_t from, const char* key, size_t* at = nullptr) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k, from);
    if (p == std::string::npos) return "";
    p = j.find(':', p + k.size());
    if (p == std::string::npos) return "";
    p = j.find('"', p);
    if (p == std::string::npos) return "";
    std::string out;
    for (size_t i = p + 1; i < j.size(); i++) {
        char c = j[i];
        if (c == '"') { if (at) *at = i; return out; }
        if (c == '\\' && i + 1 < j.size()) {
            char e = j[++i];
            out += e == 'n' ? '\n' : e == 't' ? ' ' : e == 'r' ? '\r' : e;
        } else out += c;
    }
    return "";
}

static void parseVer(const std::string& v, int o[3]) {
    o[0] = o[1] = o[2] = 0;
    size_t i = 0;
    while (i < v.size() && !isdigit((unsigned char)v[i])) i++;
    sscanf(v.c_str() + i, "%d.%d.%d", &o[0], &o[1], &o[2]);
}
static bool newer(const std::string& a, const std::string& b) {
    int x[3], y[3];
    parseVer(a, x);
    parseVer(b, y);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}

// drop a file called debug_update in sdmc:/switch/activity-log/ to see the popup w/o a real release.
// first line = the tag (v1.3.0 if empty), the rest = the notes. delete the file to turn it off
static bool fakeCheck(const std::string& current) {
    FILE* f = fopen((std::string(DIR_) + "/debug_update").c_str(), "rb");
    if (!f) return false;
    std::string body;
    char buf[512];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
    fclose(f);
    size_t nl = body.find('\n');
    std::string tag = body.substr(0, nl);
    while (!tag.empty() && (tag.back() == '\r' || tag.back() == ' ')) tag.pop_back();
    std::string notes = nl == std::string::npos ? "" : body.substr(nl + 1);
    if (tag.empty()) tag = "v1.3.0";
    if (notes.empty()) notes = "- Play history as a bar graph\n- Album page for every game\n- Year ring zoom and colours\n- Right stick scrolling";
    std::lock_guard<std::mutex> l(g_mx);
    g_info = UpdateInfo();
    g_info.current = current;
    g_info.tag = tag;
    g_info.notes = notes;
    g_info.state = UPD_AVAILABLE;
    g_fake = true;
    return true;
}

void platUpdateCheck(const std::string& repo, const std::string& current) {
    remove((tmpPath() + ".part").c_str());
    if (fakeCheck(current)) return;
    {
        std::lock_guard<std::mutex> l(g_mx);
        g_info = UpdateInfo();
        g_info.current = current;
    }
    g_net = R_SUCCEEDED(socketInitializeDefault());
    if (!g_net) { setState(UPD_NONE); return; }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    g_th = std::thread([repo, current] {
        std::string body;
        CURL* c = easy("https://api.github.com/repos/" + repo + "/releases/latest");
        if (!c) { setState(UPD_NONE); return; }
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, toString);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
        CURLcode rc = curl_easy_perform(c);
        curl_easy_cleanup(c);
        // offline, rate limited, no release yet... whatever it is, no popup. nobody wants an error on launch
        if (rc != CURLE_OK) { setState(UPD_NONE); return; }
        std::string tag = jsonStr(body, 0, "tag_name");
        std::string url;
        size_t p = 0, end = 0;
        while (!(url = jsonStr(body, p, "browser_download_url", &end)).empty()) {
            if (url.size() > 4 && url.compare(url.size() - 4, 4, ".nro") == 0) break;
            p = end;
            url.clear();
        }
        if (tag.empty() || url.empty() || !newer(tag, current)) { setState(UPD_NONE); return; }
        std::lock_guard<std::mutex> l(g_mx);
        g_info.tag = tag;
        g_info.notes = jsonStr(body, 0, "body");
        g_info.state = UPD_AVAILABLE;
        g_url = url;
    });
}

void platUpdateDownload() {
    if (platUpdateInfo().state != UPD_AVAILABLE) return;
    if (g_th.joinable()) g_th.join();
    setState(UPD_DOWNLOADING);
    if (g_fake) {
        // fake download: just walk the bar to 100 so the whole flow can be checked
        g_th = std::thread([] {
            for (int i = 1; i <= 40 && !g_stop; i++) {
                svcSleepThread(60000000ULL);
                std::lock_guard<std::mutex> l(g_mx);
                g_info.progress = i / 40.f;
            }
            setState(UPD_READY);
        });
        return;
    }
    g_th = std::thread([] {
        mkdir("sdmc:/switch", 0777);
        mkdir(DIR_, 0777);
        std::string part = tmpPath() + ".part";
        FILE* f = fopen(part.c_str(), "wb");
        if (!f) { setState(UPD_FAILED, "Couldn't write to the SD card"); return; }
        CURL* c = easy(g_url);
        CURLcode rc = CURLE_FAILED_INIT;
        if (c) {
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, toFile);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
            curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
            rc = curl_easy_perform(c);
            curl_easy_cleanup(c);
        }
        fclose(f);
        // sanity check before we trust it: real nros have "NRO0" at 0x10. a 404 page or half a file wont
        char magic[4] = {0};
        bool ok = rc == CURLE_OK;
        if (ok && (f = fopen(part.c_str(), "rb"))) {
            fseek(f, 0x10, SEEK_SET);
            ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "NRO0", 4);
            fclose(f);
        } else ok = false;
        if (!ok) {
            remove(part.c_str());
            setState(UPD_FAILED, g_stop ? "" : "The download didn't finish");
            return;
        }
        remove(tmpPath().c_str());
        rename(part.c_str(), tmpPath().c_str());
        setState(UPD_READY);
    });
}

// called from platExit after romfs is closed, so nothing holds the old nro open anymore
void platUpdateFinish() {
    g_stop = true;
    if (g_th.joinable()) g_th.join();
    if (g_net) { curl_global_cleanup(); socketExit(); g_net = false; }
    if (platUpdateInfo().state != UPD_READY || g_fake) return;
    std::string old = g_self + ".old";
    remove(old.c_str());
    if (rename(g_self.c_str(), old.c_str()) != 0) remove(g_self.c_str());
    if (rename(tmpPath().c_str(), g_self.c_str()) == 0) remove(old.c_str());
    else rename(old.c_str(), g_self.c_str());   // put the old one back, better than no app at all
}
#endif
