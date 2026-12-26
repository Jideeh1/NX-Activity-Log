// cant swap the nro live, romfs (music, fonts) is literally being read out of it. so that waits till platExit closes it
#ifdef __SWITCH__
#include "platform.h"

#include <switch.h>
#include <curl/curl.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <strings.h>
#include <sys/stat.h>
#include <thread>

static std::mutex g_mx;
static UpdateInfo g_info;
static std::thread g_th;
static std::atomic<bool> g_stop(false);
static std::string g_self = "sdmc:/switch/activity-log.nro", g_url;
static bool g_net = false;
static bool g_fake = false;
static std::atomic<u32> g_dns(0);

static const char* DIR_ = "sdmc:/switch/activity-log";
// never the file we're running from. a leftover update.nro shows up in the homebrew menu, somebody WILL open it
static std::string tmpPath() {
    std::string p = std::string(DIR_) + "/update.nro";
    return strcasecmp(p.c_str(), g_self.c_str()) ? p : std::string(DIR_) + "/update2.nro";
}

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
    std::lock_guard<std::mutex> l(g_mx);
    if (total > 0 && g_info.state == UPD_DOWNLOADING) g_info.progress = (float)now / (float)total;
    return 0;
}

// onProgress can stop everything but a name lookup, only the console can cut that one off. n a handle is good for ONE lookup, github sends us to a 2nd server so thats 2
static int onLookup(void*, void*, void*) {
    g_dns = resolverGetCancelHandle();
    return g_stop ? 1 : 0;
}

static CURL* easy(const std::string& url) {
    CURL* c = curl_easy_init();
    if (!c) return nullptr;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "NX-Activity-Log-updater");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(c, CURLOPT_RESOLVER_START_FUNCTION, onLookup);
    return c;
}
static CURLcode run(CURL* c) {
    CURLcode rc = g_stop ? CURLE_ABORTED_BY_CALLBACK : curl_easy_perform(c);
    g_dns = 0;
    return rc;
}

static int hex4(const std::string& j, size_t i) {
    if (i + 4 > j.size()) return -1;
    int v = 0;
    for (size_t k = i; k < i + 4; k++) {
        if (!isxdigit((unsigned char)j[k])) return -1;
        v = v * 16 + (j[k] <= '9' ? j[k] - '0' : (j[k] | 32) - 'a' + 10);
    }
    return v;
}
static void addUtf8(std::string& o, int c) {
    if (c < 0x80) { o += (char)c; return; }
    int n = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    o += (char)((n == 1 ? 0xc0 : n == 2 ? 0xe0 : 0xf0) | (c >> (6 * n)));
    while (n--) o += (char)(0x80 | ((c >> (6 * n)) & 63));
}

static std::string jsonStr(const std::string& j, size_t from, const char* key, size_t* at = nullptr) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k, from);
    if (p == std::string::npos) return "";
    p = j.find_first_not_of(" \t\r\n:", p + k.size());
    if (p == std::string::npos || j[p] != '"') return "";
    std::string out;
    for (size_t i = p + 1; i < j.size(); i++) {
        char c = j[i];
        if (c == '"') { if (at) *at = i; return out; }
        if (c == '\\' && i + 1 < j.size()) {
            char e = j[++i];
            if (e == 'u') {
                int v = hex4(j, i + 1), lo;
                if (v < 0) continue;
                i += 4;
                if (v >= 0xd800 && v < 0xdc00 && !j.compare(i + 1, 2, "\\u") && (lo = hex4(j, i + 3)) >= 0xdc00 && lo < 0xe000) {
                    v = 0x10000 + ((v - 0xd800) << 10) + (lo - 0xdc00);
                    i += 6;
                }
                if (v && (v < 0xd800 || v > 0xdfff)) addUtf8(out, v);
            } else out += e == 'n' ? '\n' : e == 't' ? ' ' : e == 'r' ? '\r' : e;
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

// a file called debug_update next to settings.txt = pretend theres an update. line 1 is the tag, the rest is the notes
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
    remove(tmpPath().c_str());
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
        CURLcode rc = run(c);
        curl_easy_cleanup(c);
        // offline, rate limited, no release yet... kahit ano pa yan, no popup. nobody wants an error on launch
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

// real nros have "NRO0" at 0x10, a 404 page wont. and what's on the card has to be as long as what came in
static bool looksRight(const std::string& path, curl_off_t len) {
    char magic[4] = {0};
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    bool ok = !fseek(f, 0x10, SEEK_SET) && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "NRO0", 4);
    ok = ok && !fseek(f, 0, SEEK_END) && (curl_off_t)ftell(f) == len;
    fclose(f);
    return ok;
}

void platUpdateDownload() {
    if (platUpdateInfo().state != UPD_AVAILABLE) return;
    if (g_th.joinable()) g_th.join();
    setState(UPD_DOWNLOADING);
    if (g_fake) {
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
        std::string tmp = tmpPath(), part = tmp + ".part";
        FILE* f = fopen(part.c_str(), "wb");
        if (!f) { setState(UPD_FAILED, "Couldn't write to the SD card"); return; }
        CURL* c = easy(g_url);
        CURLcode rc = CURLE_FAILED_INIT;
        curl_off_t got = 0;
        if (c) {
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, toFile);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
            rc = run(c);
            curl_easy_getinfo(c, CURLINFO_SIZE_DOWNLOAD_T, &got);
            curl_easy_cleanup(c);
        }
        // a full card can say yes to every write n only complain in fclose. plastik
        bool wrote = !fclose(f) && rc != CURLE_WRITE_ERROR;
        bool ok = wrote && rc == CURLE_OK && looksRight(part, got);
        if (ok) {
            remove(tmp.c_str());
            ok = wrote = !rename(part.c_str(), tmp.c_str());
        }
        if (!ok) {
            remove(part.c_str());
            setState(UPD_FAILED, g_stop ? "" : wrote ? "The download didn't finish" : "Couldn't write to the SD card");
            return;
        }
        setState(UPD_READY);
    });
}

void platUpdateFinish() {
    g_stop = true;
    while (u32 h = g_dns) { resolverCancel(h); svcSleepThread(50000000ULL); }
    if (g_th.joinable()) g_th.join();
    if (g_net) { curl_global_cleanup(); socketExit(); g_net = false; }
    if (platUpdateInfo().state != UPD_READY || g_fake) return;
    std::string old = g_self + ".old";
    struct stat st;
    if (!stat(g_self.c_str(), &st)) {
        remove(old.c_str());
        if (rename(g_self.c_str(), old.c_str()) != 0) return;   // old app beats no app
    }
    if (rename(tmpPath().c_str(), g_self.c_str()) == 0) remove(old.c_str());
    else rename(old.c_str(), g_self.c_str());
}
#endif
