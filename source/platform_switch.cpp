#ifdef __SWITCH__
#include "cut.h"
#include "playlog.h"
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"
#endif

#include <switch.h>
#include <SDL_image.h>
#include <SDL_mixer.h>
#include <zlib.h>
#include <mpg123.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <dirent.h>
#include <strings.h>
#include <vector>

void watchStop();   // crash_switch.cpp
static bool g_pl = false, g_romfs = false, g_psm = false, g_caps = false;

bool platInit() {
    appletLockExit();   // closing from the home menu has to wait for us now, 15s tops, so no half written files
    g_romfs = R_SUCCEEDED(romfsInit());
    g_pl = R_SUCCEEDED(plInitialize(PlServiceType_User));
    g_psm = R_SUCCEEDED(psmInitialize());
    g_caps = R_SUCCEEDED(capsaInitialize());

    Result rc = accountInitialize(AccountServiceType_Application);
    if (R_FAILED(rc)) rc = accountInitialize(AccountServiceType_System);
    if (R_FAILED(rc)) return false;
    if (R_FAILED(nsInitialize())) return false;
    if (R_FAILED(pdmqryInitialize())) return false;

    return true;
}

void platExit() {
    pdmqryExit();
    nsExit();
    accountExit();
    if (g_psm) psmExit();
    if (g_caps) capsaExit();
    if (g_pl) plExit();
    if (g_romfs) romfsExit();
    platUpdateFinish();
    watchStop();
    appletUnlockExit();
}

std::atomic<u32> gBeat{0};
bool platRunning() { gBeat++; return appletMainLoop(); }

static u32 padStyle(int pad) { return hidGetNpadStyleSet(pad ? HidNpadIdType_No2 : HidNpadIdType_No1); }
bool platPadOn(int pad) { return padStyle(pad) || (!pad && hidGetNpadStyleSet(HidNpadIdType_Handheld)); }
int platPadLone(int pad) {
    u32 st = padStyle(pad);
    return st & HidNpadStyleTag_NpadJoyRight ? 2 : st & HidNpadStyleTag_NpadJoyLeft ? 1 : 0;
}

// utc offset, asked per day cuz summer time moves it. on a hiccup the last answer stays, not everybody lives in iceland
static std::map<i64, int> g_offs;
static int askOffset(i64 t) {
    static int good = 0;
    TimeCalendarTime cal;
    TimeCalendarAdditionalInfo info;
    memset(&info, 0, sizeof(info));
    if (t > 0 && R_SUCCEEDED(timeToCalendarTimeWithMyRule((u64)t, &cal, &info))) good = info.offset;
    return good;
}
int platUtcOffset(i64 t) {
    auto day = [](i64 d) {
        auto it = g_offs.find(d);
        return it != g_offs.end() ? it->second : g_offs[d] = askOffset(d * 86400);
    };
    int a = day(t / 86400), b = day(t / 86400 + 1);
    return a == b ? a : askOffset(t);
}
void platClockReset() { g_offs.clear(); }

i64 platNow() {
    static u64 last = 0;
    static i64 cached = 0;
    u64 tick = armGetSystemTick();
    if (cached && armTicksToNs(tick - last) < 1000000000ULL) return cached + (i64)(armTicksToNs(tick - last) / 1000000000ULL);
    u64 now = 0;
    cached = R_SUCCEEDED(timeGetCurrentTime(TimeType_Default, &now)) ? (i64)now : (i64)time(NULL);
    last = tick;
    return cached;
}

int platBattery(bool* charging) {
    static u64 last = 0;
    static int pct = -1;
    static bool chg = false;
    u64 tick = armGetSystemTick();
    if (!last || armTicksToNs(tick - last) > 5000000000ULL) {
        last = tick;
        pct = -1;
        u32 p = 0;
        if (g_psm && R_SUCCEEDED(psmGetBatteryChargePercentage(&p))) {
            pct = (int)p;
            PsmChargerType ct;
            chg = R_SUCCEEDED(psmGetChargerType(&ct)) && ct != PsmChargerType_Unconnected;
        }
    }
    if (charging) *charging = chg;
    return pct;
}

static bool isApp() {
    AppletType t = appletGetAppletType();
    return t == AppletType_Application || t == AppletType_SystemApplication;
}

// opened from the album we're only a library applet, so we ask the home menu to start the game. works on 11.0.0+ lang
bool platCanLaunch() { return isApp() || hosversionAtLeast(11, 0, 0); }

bool platLaunch(u64v appId, const u64v id[2]) {
    platMark("launch");
    if (isApp()) return R_SUCCEEDED(appletRequestLaunchApplication(appId, NULL));
    AccountUid uid = {{id[0], id[1]}};
    return R_SUCCEEDED(libappletRequestToLaunchApplication(appId, uid, NULL, 0, 0));
}

static std::map<int, TTF_Font*> g_fonts;
static std::map<int, std::vector<TTF_Font*>> g_fallback;

static TTF_Font* sharedFont(PlSharedFontType type, int pt) {
    if (!g_pl) return nullptr;
    PlFontData fd;
    if (R_FAILED(plGetSharedFontByType(&fd, type))) return nullptr;
    return TTF_OpenFontRW(SDL_RWFromConstMem(fd.address, fd.size), 1, pt);
}

TTF_Font* platFont(int kind, int pt) {
    int key = kind * 1000 + pt;
    auto it = g_fonts.find(key);
    if (it != g_fonts.end()) return it->second;
    const char* files[2] = {"romfs:/fonts/MPLUSRounded1c-Bold.ttf", "romfs:/fonts/MPLUSRounded1c-ExtraBold.ttf"};
    TTF_Font* f = TTF_OpenFont(files[kind ? 1 : 0], pt);
    if (!f && kind) f = TTF_OpenFont(files[0], pt);
    if (!f) {
        f = sharedFont(PlSharedFontType_Standard, pt);
        if (f) TTF_SetFontStyle(f, TTF_STYLE_BOLD);
    }
    g_fonts[key] = f;
    return f;
}

std::vector<TTF_Font*> platFallbackFonts(int pt) {
    auto& cache = g_fallback;
    auto it = cache.find(pt);
    if (it != cache.end()) return it->second;
    std::vector<TTF_Font*> v;
    if (TTF_Font* f = sharedFont(PlSharedFontType_Standard, pt)) v.push_back(f);
    if (TTF_Font* f = TTF_OpenFont("romfs:/fonts/DejaVuSans-Bold.ttf", pt)) v.push_back(f);
    for (PlSharedFontType t : {PlSharedFontType_KO, PlSharedFontType_ChineseSimplified, PlSharedFontType_ExtChineseSimplified, PlSharedFontType_ChineseTraditional})
        if (TTF_Font* f = sharedFont(t, pt)) v.push_back(f);
    cache[pt] = v;
    return v;
}

// close em before romfsExit pulls the rug, or exit() tries to flush dead font files n its a data abort. THE quit crash btw
void platFontsExit() {
    for (auto& f : g_fonts) if (f.second) TTF_CloseFont(f.second);
    for (auto& v : g_fallback) for (TTF_Font* f : v.second) if (f) TTF_CloseFont(f);
    g_fonts.clear();
    g_fallback.clear();
}

SDL_Surface* platLoadAsset(const char* rel) {
    std::string p = std::string("romfs:/") + rel;
    return IMG_Load(p.c_str());
}

std::string platWriteText(const std::string& fileName, const std::string& text) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/activity-log", 0777);
    std::string path = "sdmc:/switch/activity-log/" + fileName, tmp = path + ".tmp";
    // new file first, swap after. full card or dead battery halfway = the old one lives. platReadText checks the .tmp too
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return "";
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp.c_str()); return ""; }
    remove(path.c_str());
    return rename(tmp.c_str(), path.c_str()) == 0 ? path : "";
}

std::string platReadText(const std::string& fileName) {
    std::string path = "sdmc:/switch/activity-log/" + fileName;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) f = fopen((path + ".tmp").c_str(), "rb");
    if (!f) return "";
    std::string s;
    char buf[1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f);
    return s;
}

static bool g_audio = false, g_sfxMuted = false;
static int g_rate = 0;
static Mix_Chunk* g_chunk[3] = {nullptr, nullptr, nullptr};

static bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

// mixer 2.0.4 wont take mp3 as a sound effect (ang arte), so we decode it n hand over raw pcm in the device's own format
static Mix_Chunk* mp3Chunk(const std::string& path) {
    mpg123_init();
    int err = 0;
    mpg123_handle* h = mpg123_new(NULL, &err);
    if (!h) return nullptr;
    long rate = 0;
    int ch = 0, enc = 0;
    std::vector<Uint8> pcm;
    if (mpg123_open(h, path.c_str()) == MPG123_OK && mpg123_getformat(h, &rate, &ch, &enc) == MPG123_OK) {
        mpg123_format_none(h);
        mpg123_format(h, rate, ch, MPG123_ENC_SIGNED_16);
        unsigned char buf[16384];
        for (;;) {
            size_t got = 0;
            int r = mpg123_read(h, buf, sizeof(buf), &got);
            pcm.insert(pcm.end(), buf, buf + got);
            if (r != MPG123_OK && r != MPG123_NEW_FORMAT) break;
        }
        mpg123_close(h);
    }
    mpg123_delete(h);
    if (pcm.empty() || rate <= 0 || ch <= 0) return nullptr;

    int frq = 0, chn = 0;
    Uint16 fmt = 0;
    Mix_QuerySpec(&frq, &fmt, &chn);
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, AUDIO_S16SYS, (Uint8)ch, (int)rate, fmt, (Uint8)chn, frq) < 0) return nullptr;
    cvt.len = (int)pcm.size();
    cvt.buf = (Uint8*)SDL_malloc((size_t)cvt.len * cvt.len_mult);
    if (!cvt.buf) return nullptr;
    memcpy(cvt.buf, pcm.data(), pcm.size());
    if (cvt.needed) SDL_ConvertAudio(&cvt);
    else cvt.len_cvt = cvt.len;
    Mix_Chunk* c = Mix_QuickLoad_RAW(cvt.buf, (Uint32)cvt.len_cvt);
    if (!c) { SDL_free(cvt.buf); return nullptr; }
    c->allocated = 1;
    return c;
}

static Mix_Chunk* loadSfx(const char* name) {
    std::string base = std::string("romfs:/sfx/") + name;
    for (const char* ext : {".wav", ".ogg"})
        if (exists(base + ext))
            if (Mix_Chunk* c = Mix_LoadWAV((base + ext).c_str())) return c;
    if (exists(base + ".mp3")) {
        if (Mix_Chunk* c = mp3Chunk(base + ".mp3")) return c;
        return Mix_LoadWAV((base + ".mp3").c_str());
    }
    return nullptr;
}

void platSfxInit() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
    Mix_Init(MIX_INIT_MP3);
    if (Mix_OpenAudio(48000, AUDIO_S16SYS, 2, 1024) != 0) return;
    g_audio = true;
    int hz = 0, ch = 0;
    Uint16 fmt = 0;
    if (Mix_QuerySpec(&hz, &fmt, &ch) && fmt == AUDIO_S16SYS && ch == 2) g_rate = hz;
    Mix_AllocateChannels(8);
    static const char* names[3] = {"hover", "select", "play"};
    for (int i = 0; i < 3; i++) g_chunk[i] = loadSfx(names[i]);
    Mix_Volume(0, MIX_MAX_VOLUME * 6 / 10);
}

void platSfx(int which) {
    if (!g_audio || g_sfxMuted || which < 0 || which > 2) return;
    if (g_chunk[which]) Mix_PlayChannel(which, g_chunk[which], 0);
}

void platSfxMute(bool m) { g_sfxMuted = m; }

static Mix_Music* g_song = nullptr;
static bool g_songOn = false;
static std::vector<std::string> g_tracks;

std::vector<std::string> platMusicList() {
    if (!g_tracks.empty()) return g_tracks;
    if (DIR* d = opendir("romfs:/music")) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.size() > 4 && strcasecmp(n.c_str() + n.size() - 4, ".mp3") == 0) g_tracks.push_back(n.substr(0, n.size() - 4));
        }
        closedir(d);
    }
    std::sort(g_tracks.begin(), g_tracks.end());
    return g_tracks;
}

// mixer 2.0.4 cant say how long a song is either. vbr files carry a frame count (Xing/Info), the rest is size / bitrate
float platMusicSeconds(int i) {
    if (i < 0 || i >= (int)g_tracks.size()) return 0;
    FILE* f = fopen(("romfs:/music/" + g_tracks[i] + ".mp3").c_str(), "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> b(65536);
    size_t n = fread(b.data(), 1, b.size(), f);
    fclose(f);
    size_t p = 0;
    if (n > 10 && !memcmp(b.data(), "ID3", 3)) p = 10 + ((b[6] & 127) << 21 | (b[7] & 127) << 14 | (b[8] & 127) << 7 | (b[9] & 127));
    long tagEnd = (long)p;
    if (p >= n) {
        f = fopen(("romfs:/music/" + g_tracks[i] + ".mp3").c_str(), "rb");
        if (!f) return 0;
        fseek(f, (long)p, SEEK_SET);
        n = fread(b.data(), 1, b.size(), f);
        fclose(f);
        p = 0;
    } else tagEnd = 0;
    static const int BR1[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
    static const int BR2[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
    static const int SR[3] = {44100, 48000, 32000};
    for (; p + 4 < n; p++) {
        if (b[p] != 0xFF || (b[p + 1] & 0xE0) != 0xE0) continue;
        int ver = (b[p + 1] >> 3) & 3, layer = (b[p + 1] >> 1) & 3, bri = b[p + 2] >> 4, sri = (b[p + 2] >> 2) & 3;
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;
        bool v1 = ver == 3;
        int sr = SR[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
        int kbps = v1 ? BR1[bri] : BR2[bri];
        bool mono = (b[p + 3] >> 6) == 3;
        int spf = v1 ? 1152 : 576;
        size_t x = p + 4 + (v1 ? (mono ? 17 : 32) : (mono ? 9 : 17));
        if (x + 12 < n && (!memcmp(&b[x], "Xing", 4) || !memcmp(&b[x], "Info", 4)) && (b[x + 7] & 1)) {
            unsigned frames = b[x + 8] << 24 | b[x + 9] << 16 | b[x + 10] << 8 | b[x + 11];
            return (float)frames * spf / sr;
        }
        return (size - tagEnd - (long)p) * 8.f / (kbps * 1000.f);
    }
    return 0;
}

bool platMusicOpen(int i) {
    if (!g_audio || i < 0 || i >= (int)g_tracks.size()) return false;
    Mix_HaltMusic();
    if (g_song) Mix_FreeMusic(g_song);
    g_songOn = false;
    g_song = Mix_LoadMUS(("romfs:/music/" + g_tracks[i] + ".mp3").c_str());
    return g_song != nullptr;
}
void platMusicStart() {
    if (!g_song) return;
    g_songOn = Mix_PlayMusic(g_song, 1) == 0;
}
void platMusicPause(bool p) {
    if (!g_songOn) return;
    if (p) Mix_PauseMusic();
    else Mix_ResumeMusic();
}
bool platMusicEnded() { return g_songOn && !Mix_PlayingMusic(); }
void platMusicVolume(float v) { if (g_audio) Mix_VolumeMusic((int)(MIX_MAX_VOLUME * std::min(1.f, std::max(0.f, v)) + .5f)); }

static std::atomic<u64> g_until{~0ULL};
void platSfxExit() {
    clipClose(true);
    filmClose(true);
    platCutStop();
    g_until = armGetSystemTick() + armNsToTicks(3000000000ULL);
    cutStop(true);
    if (!g_audio) return;
    Mix_SetPostMix(nullptr, nullptr);
    Mix_HaltChannel(-1);
    Mix_HaltMusic();
    if (g_song) Mix_FreeMusic(g_song);
    g_song = nullptr;
    for (int i = 0; i < 3; i++)
        if (g_chunk[i]) Mix_FreeChunk(g_chunk[i]);
    Mix_CloseAudio();
    Mix_Quit();
    g_audio = false;
    g_rate = 0;
}

static bool saneUtf8(const char* s, size_t n) {
    size_t i = 0;
    while (i < n && s[i]) {
        unsigned char c = (unsigned char)s[i];
        size_t k = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!k || i + k > n) return false;
        if (k == 1 && c < 0x20) return false;
        for (size_t j = 1; j < k; j++) if (((unsigned char)s[i + j] >> 6) != 2) return false;
        i += k;
    }
    return i > 0;
}

// fw 21+ zips the titles of some games, so lang[] is alien runes till u unpack it. byte 0x3215 == 1 means zipped
// starts w/ a u16 size, then raw deflate (no zlib header, hence the -15). unpacks to 32 entries, not 16. sana all
static void unpackTitles(NacpStruct* nacp) {
    u8* raw = (u8*)nacp;
    if (raw[0x3215] != 1) return;
    u16 csz = 0;
    memcpy(&csz, raw, sizeof(csz));
    std::vector<NacpLanguageEntry> out(32);
    memset(out.data(), 0, out.size() * sizeof(NacpLanguageEntry));
    bool ok = false;
    if (csz && csz <= 0x2FFE) {
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, -15) == Z_OK) {
            zs.next_in = raw + 2;
            zs.avail_in = csz;
            zs.next_out = (Bytef*)out.data();
            zs.avail_out = (uInt)(out.size() * sizeof(NacpLanguageEntry));
            int r = inflate(&zs, Z_FINISH);
            ok = (r == Z_STREAM_END || r == Z_OK) && zs.total_out > 0;
            inflateEnd(&zs);
        }
    }
    memset(nacp->lang, 0, sizeof(nacp->lang));
    raw[0x3215] = 0;
    if (!ok) return;
    memcpy(nacp->lang, out.data(), sizeof(nacp->lang));
    bool any = false;
    for (int i = 0; i < 16; i++) if (nacp->lang[i].name[0]) any = true;
    if (!any)
        for (int i = 16; i < 32; i++)
            if (out[i].name[0]) { nacp->lang[0] = out[i]; break; }
}

static std::string titleOf(NacpStruct* nacp) {
    unpackTitles(nacp);
    NacpLanguageEntry* e = NULL;
    if (R_SUCCEEDED(nacpGetLanguageEntry(nacp, &e)) && e && saneUtf8(e->name, sizeof(e->name)))
        return std::string(e->name, strnlen(e->name, sizeof(e->name)));
    for (int i = 0; i < 16; i++)
        if (saneUtf8(nacp->lang[i].name, sizeof(nacp->lang[i].name)))
            return std::string(nacp->lang[i].name, strnlen(nacp->lang[i].name, sizeof(nacp->lang[i].name)));
    return "";
}

struct App { u64 id = 0; std::string name; bool named = false; SDL_Surface* icon = nullptr; };

// cache first, cuz on fw 20+ the Storage path is slowww n the home menu already cached basically everything
static bool appInfo(App& a, NsApplicationControlData* ctrl, bool cacheOnly) {
    char idbuf[24];
    snprintf(idbuf, sizeof(idbuf), "%016llX", (unsigned long long)a.id);
    a.name = idbuf;
    u64 size = 0;
    if (!ctrl) return false;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_CacheOnly, a.id, ctrl, sizeof(NsApplicationControlData), &size)) &&
        (cacheOnly || R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, a.id, ctrl, sizeof(NsApplicationControlData), &size)))) return false;
    if (size > sizeof(NacpStruct)) a.icon = IMG_Load_RW(SDL_RWFromConstMem(ctrl->icon, (int)(size - sizeof(NacpStruct))), 1);
    std::string t = titleOf(&ctrl->nacp);
    if (t.empty()) return false;
    a.name = t;
    return a.named = true;
}

static std::vector<App> loadApps(const std::function<void(float)>& progress, const std::function<bool(u64v)>& known) {
    std::vector<App> apps;
    NsApplicationControlData* ctrl = (NsApplicationControlData*)malloc(sizeof(NsApplicationControlData));
    std::vector<NsApplicationRecord> recs;
    NsApplicationRecord buf[64];
    s32 offset = 0;
    while (true) {
        s32 count = 0;
        if (R_FAILED(nsListApplicationRecord(buf, 64, offset, &count)) || count <= 0) break;
        for (s32 i = 0; i < count; i++) recs.push_back(buf[i]);
        offset += count;
    }
    for (size_t i = 0; i < recs.size(); i++) {
        App a;
        a.id = recs[i].application_id;
        if (known(a.id)) a.named = true;
        else appInfo(a, ctrl, false);
        apps.push_back(a);
        progress(0.1f + 0.4f * (i + 1) / std::max<size_t>(1, recs.size()));
    }
    free(ctrl);
    return apps;
}

// the play log keeps every id w/ its two halves swapped. ewan ko rin
static u64 swapWords(const u32* w) { return ((u64)w[0] << 32) | w[1]; }

static bool sameUid(const AccountUid& a, const AccountUid& b) { return a.uid[0] == b.uid[0] && a.uid[1] == b.uid[1]; }
static AccountUid uidOf(const PdmPlayEvent& e) { AccountUid u; u.uid[0] = swapWords(&e.event_data.account.uid[0]); u.uid[1] = swapWords(&e.event_data.account.uid[2]); return u; }

struct LogDump {
    FILE* f = nullptr;
    std::vector<AccountUid> who;
    LogDump() {
        if (!exists("sdmc:/switch/activity-log/debug_log")) return;
        f = fopen("sdmc:/switch/activity-log/play-log.csv", "wb");
        if (!f) return;
        setvbuf(f, NULL, _IOFBF, 0x10000);
        u32 v = hosversionGet();
        u64 un = 0, nn = 0;
        timeGetCurrentTime(TimeType_UserSystemClock, &un);
        timeGetCurrentTime(TimeType_NetworkSystemClock, &nn);
        fprintf(f, "app %s, firmware %u.%u.%u, now user %llu net %llu\nindex,type,event,id,applet,policy,user,net,steady\n", APP_VERSION_STR,
                HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), (unsigned long long)un, (unsigned long long)nn);
    }
    ~LogDump() { if (f) fclose(f); }
    int user(const AccountUid& u) {
        for (size_t i = 0; i < who.size(); i++) if (sameUid(who[i], u)) return (int)i + 1;
        who.push_back(u);
        return (int)who.size();
    }
    void row(s32 idx, const PdmPlayEvent& e) {
        if (!f) return;
        const char* type = "?";
        char id[24] = "";
        int ev = -1, applet = -1, policy = -1;
        if (e.play_event_type == PdmPlayEventType_Applet) {
            type = "game"; ev = e.event_data.applet.event_type; applet = e.event_data.applet.applet_id; policy = e.event_data.applet.log_policy;
            snprintf(id, sizeof(id), "%016llX", (unsigned long long)swapWords(e.event_data.applet.program_id));
        } else if (e.play_event_type == PdmPlayEventType_Account) {
            type = "user"; ev = e.event_data.account.type;
            snprintf(id, sizeof(id), "u%d", user(uidOf(e)));
        } else if (e.play_event_type == PdmPlayEventType_PowerStateChange) { type = "power"; ev = e.event_data.power_state_change.value; }
        else if (e.play_event_type == PdmPlayEventType_OperationModeChange) { type = "dock"; ev = e.event_data.operation_mode_change.value; }
        else if (e.play_event_type == PdmPlayEventType_Initialize) type = "init";
        fprintf(f, "%d,%s,%d,%s,%d,%d,%lld,%lld,%lld\n", (int)idx, type, ev, id, applet, policy, (long long)e.timestamp_user, (long long)e.timestamp_network, (long long)e.timestamp_steady);
    }
    void totals(const std::vector<PlayTotal>& t, bool popups) {
        if (!f) return;
        fprintf(f, "popups count,%d\n", popups);
        for (auto& x : t) fprintf(f, "total,u%d,%016llX,%lld\n", user(AccountUid{{x.uid[0], x.uid[1]}}), (unsigned long long)x.app, (long long)x.secs);
    }
};

static void toPlay(const PdmPlayEvent& e, PlayEvent& p) {
    p.kind = PK_ALIVE;
    p.at.user = (i64)e.timestamp_user;
    p.at.net = (i64)e.timestamp_network;
    p.at.steady = (i64)e.timestamp_steady;
    if (e.play_event_type == PdmPlayEventType_Applet) {
        const auto& a = e.event_data.applet;
        if (a.applet_id == AppletId_SystemAppletMenu && a.event_type == PdmAppletEventType_InFocus) { p.kind = PK_HOME; return; }
        // real games only, n only the entries nintendo counts for its own totals
        if (a.applet_id != AppletId_application || a.log_policy != PdmPlayLogPolicy_All) return;
        p.app = swapWords(a.program_id);
        switch (a.event_type) {
            case PdmAppletEventType_Launch: p.kind = PK_LAUNCH; break;
            case PdmAppletEventType_InFocus: p.kind = PK_FOCUS; break;
            // two kinds of out of focus: the plain one = keyboard n friends on top, the 4 = home or sleep
            case PdmAppletEventType_OutOfFocus: p.kind = PK_COVER; break;
            case PdmAppletEventType_OutOfFocus4: p.kind = PK_BLUR; break;
            case PdmAppletEventType_Exit: case PdmAppletEventType_Exit5: case PdmAppletEventType_Exit6: p.kind = PK_EXIT; break;
        }
    } else if (e.play_event_type == PdmPlayEventType_Account) {
        if (e.event_data.account.type > 1) return;
        AccountUid u = uidOf(e);
        p.uid[0] = u.uid[0];
        p.uid[1] = u.uid[1];
        p.kind = e.event_data.account.type ? PK_LOGOUT : PK_LOGIN;
    } else if (e.play_event_type == PdmPlayEventType_PowerStateChange) {
        // anything past 3 = half awake in the middle of the night to update stuff, nobody's playing
        static const int k[4] = {PK_BOOT, PK_OFF, PK_SLEEP, PK_WAKE};
        if (e.event_data.power_state_change.value <= 3) p.kind = k[e.event_data.power_state_change.value];
    } else if (e.play_event_type == PdmPlayEventType_Initialize) p.kind = PK_BOOT;
}

struct Sessions { std::vector<PlayStretch> strict, thru; };
static Sessions loadSessions(const std::function<void(float)>& progress, LogDump& dump) {
    s32 total = 0, first = 0, last = 0;
    if (R_FAILED(pdmqryGetAvailablePlayEventRange(&total, &first, &last))) total = first = last = 0;
    std::vector<PdmPlayEvent> ev(512);
    PlayLog strict(false), thru(true);
    s32 idx = 0, got = 0, bite = 512, hop = 1, end = std::max(total, last + 1);
    // the range is just a hint. positions count from 0, n "first" is plan b kasi on some firmwares that number goes nowhere
    bool zero = first <= 0;
    for (int t = 0; t < 3 && !zero; t++) {
        if (t) svcSleepThread(50000000ULL);
        zero = R_SUCCEEDED(pdmqryQueryPlayEvent(0, ev.data(), 1, &got)) && got > 0;
    }
    if (!zero) { idx = first; end = std::max(end, first + total); }
    while (true) {
        bool ok = false;
        // oldest first, so giving up on a hiccup eats the NEWEST days. retry, smaller bites, then hop over the rotten entry
        for (int t = 0; t < (bite == 512 ? 3 : 1) && !ok; t++) {
            if (t) svcSleepThread(50000000ULL);
            got = 0;
            ok = R_SUCCEEDED(pdmqryQueryPlayEvent(idx, ev.data(), bite, &got)) && (got > 0 || idx >= total);   // "here u go: nothing" halfway thru isnt ok
        }
        if (!ok) {
            if (idx >= end) break;
            if (bite > 1) { bite = bite > 16 ? 16 : 1; continue; }
            strict.add(PlayEvent());
            thru.add(PlayEvent());
            idx += hop;
            hop = std::min(hop * 2, 512);
            continue;
        }
        if (got <= 0) break;
        for (s32 i = 0; i < got; i++) {
            PlayEvent p;
            dump.row(idx + i, ev[i]);
            toPlay(ev[i], p);
            strict.add(p);
            thru.add(p);
        }
        idx += got;
        hop = 1;
        if (bite < 512) bite = bite == 1 ? 16 : 512;
        progress(0.5f + 0.45f * std::min(1.f, (float)idx / (float)std::max<s32>(1, end)));
    }
    return Sessions{strict.finish(), thru.finish()};
}

static const std::string CUTDIR = "sdmc:/switch/activity-log/clips", CUTS = CUTDIR + "/";
static std::vector<CapsAlbumEntry> g_album;
static std::set<std::string> g_cuts;
static std::mutex g_albumM;
static void readAlbum() {
    static std::mutex one;
    std::lock_guard<std::mutex> only(one);
    if (!g_caps) return;
    std::vector<CapsAlbumEntry> all;
    bool bad = false;
    const u8 both = CapsAlbumFileContentsFlag_ScreenShot | CapsAlbumFileContentsFlag_Movie;
    bool ex = hosversionAtLeast(5, 0, 0);
    for (CapsAlbumStorage st : {CapsAlbumStorage_Nand, CapsAlbumStorage_Sd}) {
        bool mounted = false;
        if (R_FAILED(capsaIsAlbumMounted(st, &mounted))) bad = true;
        if (!mounted) continue;
        u64 n = 0, got = 0;
        if (R_FAILED(ex ? capsaGetAlbumFileCountEx0(st, both, &n) : capsaGetAlbumFileCount(st, &n))) { bad = true; continue; }
        if (!n) continue;
        n = std::min<u64>(n, 30000);
        std::vector<CapsAlbumEntry> buf(n);
        if (R_SUCCEEDED(ex ? capsaGetAlbumFileListEx0(st, both, &got, buf.data(), n) : capsaGetAlbumFileList(st, &got, buf.data(), n)))
            all.insert(all.end(), buf.begin(), buf.begin() + std::min(got, n));
        else bad = true;
    }
    std::lock_guard<std::mutex> lk(g_albumM);
    if (!bad || all.size() > g_album.size()) g_album.swap(all);
}

static void readCuts() {
    static bool swept = false;
    std::vector<std::string> half;
    std::lock_guard<std::mutex> lk(g_albumM);
    g_cuts.clear();
    if (DIR* d = opendir(CUTDIR.c_str())) {
        while (dirent* e = readdir(d)) {
            CutFile c;
            std::string p = CUTS + e->d_name;
            if (cutRead(CUTS, p, c)) g_cuts.insert(p);
            else if (!swept && cutHalf(CUTS, p)) half.push_back(p);
        }
        closedir(d);
    }
    for (auto& p : half) remove(p.c_str());
    swept = true;
}

static CapsAlbumFileId shotId(const AlbumShot& s) { CapsAlbumFileId f; memcpy(&f, s.id, sizeof(f)); return f; }
static AlbumShot shotOf(const CapsAlbumFileId& f) {
    AlbumShot s;
    s.video = f.content == CapsAlbumFileContents_Movie || f.content == CapsAlbumFileContents_ExtraMovie;
    const CapsAlbumFileDateTime& d = f.datetime;
    s.t = civilDays(d.year, d.month, d.day) * 86400 + d.hour * 3600 + d.minute * 60 + d.second;
    memcpy(s.id, &f, std::min(sizeof(s.id), sizeof(f)));
    return s;
}

struct Task {
    AlbumShot mine, theirs;
    std::string src, log;
    double len = 0;
    u64 since = 0;
    bool seen = false;
    std::atomic<bool> ours{false}, album{false}, gone{false}, told{false};
};
static std::shared_ptr<Task> g_task;

static double since(u64 tick) { return armTicksToNs(armGetSystemTick() - tick) / 1e9; }
static std::string code(Result rc) {
    char s[32];
    snprintf(s, sizeof(s), "%04u-%04u", 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
    return R_SUCCEEDED(rc) ? "ok" : s;
}
static void tell(Task& t, const std::string& how) {
    if (t.told.exchange(true) || !exists("sdmc:/switch/activity-log/debug_log")) return;
    FILE* f = fopen("sdmc:/switch/activity-log/cut-log.txt", "ab");
    if (!f) return;
    u32 v = hosversionGet();
    fprintf(f, "app %s, firmware %u.%u.%u, %s: %s", APP_VERSION_STR, HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), t.mine.path.c_str() + CUTS.size(), t.log.c_str());
    if (t.ours) fprintf(f, "%sour own %s in %.1fs", t.log.empty() ? "" : ", then ", how.c_str(), since(t.since));
    fprintf(f, "\n");
    fclose(f);
}
static void cutSeen(int state) {
    if (!g_task || g_task->seen || state == CUT_BUSY) return;
    Task& t = *g_task;
    t.seen = true;
    if (state == CUT_DONE) { std::lock_guard<std::mutex> lk(g_albumM); g_cuts.insert(t.mine.path); }
    if (t.ours || t.album) tell(t, state == CUT_DONE ? "ok" : state == CUT_FAILED ? "failed" + cutWhy() : "stopped");
}

std::vector<AlbumShot> platAlbumList(u64v appId) {
    std::vector<AlbumShot> out;
    cutSeen(cutNow().state);
    std::lock_guard<std::mutex> lk(g_albumM);
    for (auto& e : g_album)
        if (e.file_id.application_id == appId && e.file_id.content <= CapsAlbumFileContents_ExtraMovie) out.push_back(shotOf(e.file_id));
    cutList(out, CUTS, appId, g_cuts);
    return out;
}

static bool said(const char* what, Result rc) { platMark(what, rc); return R_SUCCEEDED(rc); }
// photos n videos go thru 2 different lines to the console, n i dont trust it to pick up both at once. isa isa lang
static std::mutex g_line;
template <class F> static Result ask(F f) { std::lock_guard<std::mutex> l(g_line); return f(); }
static SDL_Surface* albumLoad(const AlbumShot& s, bool thumb) {
    if (!g_caps) return nullptr;
    CapsAlbumFileId f = shotId(s);
    u64 fsz = 0;
    if (!said("photo size", ask([&] { return capsaGetAlbumFileSize(&f, &fsz); })) || !fsz) fsz = 0x80000;
    int W = thumb ? 320 : 1280, H = thumb ? 180 : 720;
    size_t isz = (size_t)W * H * 4;
    void* pix = malloc(isz);
    void* work = malloc(fsz);
    SDL_Surface* out = nullptr;
    u64 w = 0, h = 0;
    Result rc = !pix || !work ? MAKERESULT(Module_Libnx, LibnxError_OutOfMemory)
              : ask([&] { return thumb ? capsaLoadAlbumScreenShotThumbnailImage(&w, &h, &f, pix, isz, work, fsz)
                                       : capsaLoadAlbumScreenShotImage(&w, &h, &f, pix, isz, work, fsz); });
    if (said("photo", rc) && w && h && w * h * 4 <= isz) {
        out = SDL_CreateRGBSurfaceWithFormat(0, (int)w, (int)h, 32, SDL_PIXELFORMAT_RGBA32);
        if (out)
            for (u64 y = 0; y < h; y++) memcpy((Uint8*)out->pixels + y * out->pitch, (Uint8*)pix + y * w * 4, w * 4);
    }
    free(work);
    free(pix);
    return out;
}
static SDL_Surface* albumJpeg(const AlbumShot& s) {
    std::vector<u8> b(0x20000);
    CapsAlbumFileId f = shotId(s);
    u64 n = 0;
    if (!g_caps || !said("small jpeg", ask([&] { return capsaLoadAlbumFileThumbnail(&f, &n, b.data(), b.size()); })) || !n) return nullptr;
    return IMG_Load_RW(SDL_RWFromConstMem(b.data(), (int)std::min<u64>(n, b.size())), 1);
}

// the console only hands out clips in whole 256k blocks. sound n picture live in different ones, so 3 stay in memory
struct Clip {
    static const u64 BLK = 0x40000;
    inline static std::mutex door;
    inline static int in = 0;
    u64 st = 0, size = 0;
    bool ok = false;
    struct { u64 at = ~0ULL; std::vector<u8> b; } blk[3];
    int turn = 0;
    // libnx sets up its movie stuff on the first open n doesnt expect 2 of us at once. n the console says no to a 5th one, so pila muna till one of ours closes
    explicit Clip(const AlbumShot& s) {
        CapsAlbumFileId f = shotId(s);
        const u64 end = armGetSystemTick() + armNsToTicks(400000000ULL);
        while (g_caps && hosversionAtLeast(4, 0, 0)) {
            {
                std::lock_guard<std::mutex> lk(door);
                ok = said("video open", ask([&] { return capsaOpenAlbumMovieStream(&st, &f); }));
                in += ok;
                if (ok || !in || armGetSystemTick() > end) break;
            }
            svcSleepThread(30000000ULL);
        }
        if (ok && (!said("video size", ask([&] { return capsaGetAlbumMovieStreamSize(st, &size); })) || size > 1ULL << 31)) size = 0;
    }
    ~Clip() {
        if (!ok) return;
        said("video closed", ask([&] { return capsaCloseAlbumMovieStream(st); }));
        std::lock_guard<std::mutex> lk(door);
        in--;
    }
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;
    bool read(u64 off, void* out, size_t n) {
        if (!ok || off > size || n > size - off) return false;
        u8* o = (u8*)out;
        while (n) {
            u64 b = off / BLK * BLK, got = 0;
            int i = 0;
            while (i < 3 && blk[i].at != b) i++;
            if (i == 3) {
                i = turn = (turn + 1) % 3;
                blk[i].at = ~0ULL;
                try { blk[i].b.resize(BLK); } catch (...) { return false; }
                Result rc = ask([&] { return capsaReadMovieDataFromAlbumMovieReadStream(st, (s64)b, blk[i].b.data(), BLK, &got); });
                if (R_FAILED(rc)) return said("video read", rc);
                blk[i].at = b;
            }
            size_t k = std::min<size_t>(n, (size_t)(BLK - (off - b)));
            memcpy(o, &blk[i].b[off - b], k);
            o += k; off += k; n -= k;
        }
        return true;
    }
    SDL_Surface* still() {
        u64 n = 0, got = 0;
        if (!ok || !said("still size", ask([&] { return capsaGetAlbumMovieReadStreamImageDataSize(st, &n); })) || !n || n > 0x400000) return nullptr;
        std::vector<u8> b(n);
        if (!said("still", ask([&] { return capsaReadImageDataFromAlbumMovieReadStream(st, 0, b.data(), b.size(), &got); })) || !got) return nullptr;
        return IMG_Load_RW(SDL_RWFromConstMem(b.data(), (int)std::min<u64>(got, n)), 1);
    }
};

struct AlbumClip : ClipFile {
    Clip c;
    explicit AlbumClip(const AlbumShot& s) : c(s) {}
    int64_t size() override { return c.ok ? (int64_t)c.size : 0; }
    bool read(int64_t off, void* out, size_t n) override { return c.read((u64)off, out, n); }
};
static std::function<std::unique_ptr<ClipFile>()> opener(const AlbumShot& s) {
    return [s]() -> std::unique_ptr<ClipFile> { return s.path.empty() ? std::unique_ptr<ClipFile>(new AlbumClip(s)) : cutOpen(s.path); };
}
float platVideoSeconds(const AlbumShot& s) { return mp4Seconds(*opener(s)()); }

static bool g_clip = false;
static std::string g_clipPath, g_filmPath;
static void SDLCALL clipSound(void*, Uint8* s, int len) { clipMix((int16_t*)s, len / 4); }
enum { AWAKE_CLIP = 1, AWAKE_CUT = 2 };
static void stayAwake(int who, bool on) {
    static int was = 0;
    int now = on ? was | who : was & ~who;
    if (!now != !was) appletSetMediaPlaybackState(now != 0);
    was = now;
}
void platClipOpen(const AlbumShot& s) {
    static bool hooked = false;
    platMark("clip");
    platClipClose();
    if (g_rate && !hooked) { hooked = true; Mix_SetPostMix(clipSound, nullptr); }
    clipOpen(opener(s), g_rate);
    g_clip = true;
    g_clipPath = s.path;
}
void platClipClose() {
    if (!g_clip) return;
    g_clip = false;
    clipClose(false);
    stayAwake(AWAKE_CLIP, false);
}
void platClipPause(bool p) { clipPause(p); }
void platClipSeek(float sec) { clipSeek(sec); }
void platClipScrub(float sec) { clipScrub(sec); }
ClipNow platClipNow() {
    ClipNow n = clipNow();
    stayAwake(AWAKE_CLIP, n.state == CLIP_LOADING || n.state == CLIP_PLAYING);
    return n;
}
SDL_Texture* platClipTex(SDL_Renderer* r) { return clipTexture(r); }

void platFilmOpen(const AlbumShot& s, int w, int h, float at) {
    platMark("film");
    filmOpen(opener(s), w, h, at);
    g_filmPath = s.path;
}
void platFilmClose() { filmClose(false); }
int platFilmCount() { return filmCount(); }
SDL_Texture* platFilmTex(SDL_Renderer* r, int i) { return filmTexture(r, i); }

// same steps as grcTrimGameMovie in libnx. but that one waits FOREVER when the recorder is busy, n it frees the 32mb while the console might still have it = crash. so may sarili tayo, n if that memory never comes back then sayang, its just gone
static bool consoleCut(const AlbumShot& s, int from, int to, Task& t) {
    const u64 t0 = armGetSystemTick(), SEC = 1000000000ULL;
    to = std::min(to, (int)(platVideoSeconds(s) * 2 + .1f));
    t.log = "console not asked";
    if (from < 0 || from >= to) return false;
    const CapsAlbumFileId src = shotId(s);
    GrcGameMovieId id;
    memset(&id, 0, sizeof(id));
    id.file_id = src;
    const struct { s32 from, to; GrcGameMovieId id; } what = {from, to, id};
    const struct { s32 w, h; } size = {1280, 720};
    TransferMemory mem;
    Service srv;
    Event over;
    memset(&mem, 0, sizeof(mem));
    memset(&srv, 0, sizeof(srv));
    memset(&over, 0, sizeof(over));
    Handle h = INVALID_HANDLE;
    Result rc = 0;
    std::string steps;
    auto did = [&](const char* step, Result r) {
        steps += (steps.empty() ? "" : ", ") + (step + (" " + code(r)));
        return R_SUCCEEDED(rc = r);
    };
    auto late = [&](double secs) { return since(t0) > secs || armGetSystemTick() > g_until; };

    SDL_Surface* pic = filmStill(opener(s), from * .5, size.w, size.h);
    const bool hold = hosversionAtLeast(5, 0, 0) && !t.gone && did("reserve", appletReserveResourceForMovieOperation());
    bool ok = R_SUCCEEDED(rc) && !t.gone && did("memory", tmemCreate(&mem, 0x2000000, Perm_None));
    if (ok) {
        while (R_VALUE(rc = appletCreateGameMovieTrimmer(&srv, &mem)) == MAKERESULT(212, 4) && !late(4) && !t.gone) svcSleepThread(SEC / 10);
        ok = did("create", rc);
    }
    if (ok && pic) did("picture", serviceDispatchIn(&srv, 20, size,
        .buffer_attrs = { SfBufferAttr_HipcMapTransferAllowsNonSecure | SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { pic->pixels, (size_t)size.w * size.h * 4 } }));
    ok = ok && did("event", serviceDispatch(&srv, 10, .out_handle_attrs = { SfOutHandleAttr_HipcCopy }, .out_handles = &h));
    if (ok) eventLoadRemote(&over, h, false);
    if (ok && !t.gone && did("begin", serviceDispatchIn(&srv, 1, what))) {
        while (R_VALUE(rc = eventWait(&over, SEC / 10)) == KERNELRESULT(TimedOut) && !late(30)) {}
        ok = did("wait", rc) && did("end", serviceDispatchOut(&srv, 2, id));
    } else ok = false;
    eventClose(&over);
    serviceClose(&srv);
    tmemCloseHandle(&mem);
    for (int i = 0; mem.src_addr && i < 40; i++) {
        MemoryInfo m;
        u32 page = 0;
        if (R_SUCCEEDED(svcQueryMemory(&m, &page, (u64)mem.src_addr)) && m.perm == Perm_Rw) tmemClose(&mem);
        else svcSleepThread(SEC / 40);
    }
    if (hold) appletUnreserveResourceForMovieOperation();
    if (pic) SDL_FreeSurface(pic);

    bool found = false;
    for (int i = 0; ok && !found && i < 5 && g_until == ~0ULL; i++) {
        if (i) svcSleepThread(SEC / 5);
        readAlbum();
        std::lock_guard<std::mutex> lk(g_albumM);
        for (auto& e : g_album) {
            const CapsAlbumFileId& f = e.file_id;
            if (f.application_id != id.file_id.application_id || memcmp(&f.datetime, &id.file_id.datetime, sizeof(f.datetime)) || !memcmp(&f, &src, sizeof(f))) continue;
            t.theirs = shotOf(f);
            found = t.theirs.video;
        }
    }
    if (found) t.len = platVideoSeconds(t.theirs);
    if (found && t.len <= 0) t.len = (to - from) * .5;
    char took[48];
    snprintf(took, sizeof(took), " in %.1fs (", since(t0));
    t.log = "console " + std::string(found ? "ok" : R_FAILED(rc) ? code(rc) : ok ? g_until == ~0ULL ? "ok but its not in the album" : "ok but the app closed" : "stopped") + took + steps + ")";
    return found;
}

void platCutStart(const AlbumShot& s, int from, int to) {
    platMark("cut", from);
    platCutStop();
    CutFile c;
    if (!cutRead(CUTS, s.path, c)) { c.t = s.t; c.app = shotId(s).application_id; }
    auto t = std::make_shared<Task>();
    t->mine = cutShot(CUTS, cutFree(CUTS, c));
    t->src = s.path;
    t->since = armGetSystemTick();
    t->ours = isApp() || !g_caps || !s.video || !s.path.empty() || hosversionBefore(4, 0, 0);
    g_task = t;
    cutStart([t, s, from, to]() -> std::unique_ptr<ClipFile> {
        if (!t->ours) {
            const bool ok = consoleCut(s, from, to, *t);
            t->since = armGetSystemTick();
            (ok ? t->album : t->ours) = true;
            if (t->gone) tell(*t, "stopped");
            if (ok || t->gone) return nullptr;
        }
        mkdir("sdmc:/switch", 0777);
        mkdir("sdmc:/switch/activity-log", 0777);
        mkdir(CUTDIR.c_str(), 0777);
        return opener(s)();
    }, from * .5, to * .5, t->mine.path);
}
CutNow platCutNow() {
    CutNow n = cutNow();
    if (!g_task) return n;
    Task& t = *g_task;
    if (n.state == CUT_BUSY && !t.ours) n.part = -1;
    cutSeen(n.state);
    if (n.state == CUT_DONE) n.shot = t.mine;
    if (n.state == CUT_FAILED && t.album) { n.state = CUT_DONE; n.part = 1; n.len = t.len; n.album = true; n.shot = t.theirs; }
    stayAwake(AWAKE_CUT, n.state == CUT_BUSY);
    return n;
}
void platCutStop() {
    if (!g_task) return;
    g_task->gone = true;
    cutSeen(cutStop(false) ? CUT_DONE : CUT_IDLE);
    g_task.reset();
    stayAwake(AWAKE_CUT, false);
}
bool platCutDelete(const AlbumShot& s) {
    CutFile c;
    const int st = cutNow().state;
    if (!cutRead(CUTS, s.path, c) || (st == CUT_BUSY && g_task && g_task->src == s.path)) return false;
    cutSeen(st);
    if (g_clip && g_clipPath == s.path) { platClipClose(); clipClose(true); }
    if (g_filmPath == s.path) filmClose(true);
    bool gone = false;
    for (int i = 0; i < 50 && !gone; i++) {
        if (i) svcSleepThread(20000000ULL);
        gone = !remove(s.path.c_str()) || !exists(s.path);
    }
    if (gone) { std::lock_guard<std::mutex> lk(g_albumM); g_cuts.erase(s.path); }
    return gone;
}

SDL_Surface* platAlbumThumb(const AlbumShot& s) {
    if (!s.path.empty()) return filmStill(opener(s), 0, 320, 180);
    SDL_Surface* o = s.video ? nullptr : albumLoad(s, true);
    return o ? o : albumJpeg(s);
}
SDL_Surface* platAlbumImage(const AlbumShot& s) {
    if (!s.path.empty()) return filmStill(opener(s), 0, 1280, 720);
    SDL_Surface* o = nullptr;
    if (s.video) { Clip c(s); o = c.still(); }
    else o = albumLoad(s, false);
    return o ? o : platAlbumThumb(s);
}

std::vector<RawUser> platLoadUsers(const std::function<void(float)>& progress, const std::function<bool(u64v)>& known) {
    std::vector<RawUser> users;
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 total = 0;
    if (R_FAILED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &total))) return users;
    progress(0.05f);
    platMark("load: album");
    readAlbum();
    readCuts();
    platMark("load: games");

    std::vector<App> apps = loadApps(progress, known);
    platMark("load: play log");
    LogDump dump;
    Sessions ses = loadSessions(progress, dump);
    std::vector<PlayTotal> totals;

    // deleted games fall off the console's list but the log never forgets. home menu still knows the name? then it stays
    std::set<u64> have;
    for (auto& a : apps) have.insert(a.id);
    // games made of a few programs log whichever one is running, only the last 3 digits change. still the same game bro
    for (auto* l : {&ses.strict, &ses.thru})
        for (auto& p : *l) if (!have.count(p.s.app) && have.count(p.s.app & ~0xFFFULL)) p.s.app &= ~0xFFFULL;
    if (NsApplicationControlData* ctrl = (NsApplicationControlData*)malloc(sizeof(NsApplicationControlData))) {
        for (auto& p : ses.thru) {
            App a;
            a.id = p.s.app;
            if (!have.insert(a.id).second) continue;
            if (known(a.id)) a.named = true;
            else if (!appInfo(a, ctrl, true)) { if (a.icon) SDL_FreeSurface(a.icon); continue; }
            apps.push_back(a);
        }
        free(ctrl);
    }

    std::set<std::array<u64v, 3>> played;
    for (auto& p : ses.thru) played.insert({{p.uid[0], p.uid[1], p.s.app}});
    int again = 20;
    u64 now = 0, netNow = 0;
    timeGetCurrentTime(TimeType_Default, &now);
    timeGetCurrentTime(TimeType_NetworkSystemClock, &netNow);
    // clock was on 2060 for a bit? nintendo's own clock wrote the real date down too, so that one wins
    // a date in the PAST is harder to tell tho, so there it only wins if both clocks agree today
    auto when = [now, netNow](u64 user, u64 net) {
        const u64 bday = (u64)SWITCH_BDAY;
        bool synced = netNow >= bday && std::llabs((i64)now - (i64)netNow) <= 3600;
        bool off = user > now + 86400 || user < bday || (synced && std::llabs((i64)user - (i64)net) > 6 * 3600);
        return (i64)(now && net >= bday && off ? net : user);
    };
    for (s32 i = 0; i < total; i++) {
        RawUser u;
        u.name = "User " + std::to_string(i + 1);
        u.uid[0] = uids[i].uid[0];
        u.uid[1] = uids[i].uid[1];
        AccountProfile prof;
        if (R_SUCCEEDED(accountGetProfile(&prof, uids[i]))) {
            AccountProfileBase base;
            memset(&base, 0, sizeof(base));
            if (R_SUCCEEDED(accountProfileGet(&prof, NULL, &base)) && base.nickname[0])
                u.name = std::string(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
            u32 isz = 0;
            if (R_SUCCEEDED(accountProfileGetImageSize(&prof, &isz)) && isz > 0) {
                void* img = malloc(isz);
                u32 real = 0;
                if (img && R_SUCCEEDED(accountProfileLoadImage(&prof, img, isz, &real)) && real > 0)
                    u.avatar = IMG_Load_RW(SDL_RWFromConstMem(img, (int)real), 1);
                free(img);
            }
            accountProfileClose(&prof);
        }
        for (auto& a : apps) {
            PdmPlayStatistics ps;
            auto ask = [&] {
                memset(&ps, 0, sizeof(ps));
                return R_SUCCEEDED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(a.id, uids[i], false, &ps));
            };
            bool ok = ask();
            // no answer but the log swears they played it? ask again, sayang naman if a whole game goes missing
            for (; !ok && again > 0 && played.count({{u.uid[0], u.uid[1], a.id}}); again--) { svcSleepThread(50000000ULL); ok = ask(); }
            if (!ok || (ps.playtime == 0 && ps.total_launches == 0)) continue;
            RawGame g;
            g.id = a.id;
            g.name = a.name;
            g.playNs = ps.playtime;
            g.launches = ps.total_launches;
            g.first = when(ps.first_timestamp_user, ps.first_timestamp_network);
            g.last = when(ps.last_timestamp_user, ps.last_timestamp_network);
            g.named = a.named;
            g.icon = a.icon;
            u.games.push_back(g);
            totals.push_back(PlayTotal{{u.uid[0], u.uid[1]}, a.id, (i64)(ps.playtime / 1000000000ULL)});
        }
        users.push_back(u);
    }
    bool popups = popupsCount(ses.strict, ses.thru, totals);
    dump.totals(totals, popups);
    for (auto& u : users)
        for (auto& p : popups ? ses.thru : ses.strict)
            if (p.uid[0] == u.uid[0] && p.uid[1] == u.uid[1])
                for (auto& g : u.games) if (g.id == p.s.app) { u.sessions.push_back(p.s); break; }
    for (auto& a : apps) {
        bool used = false;
        for (auto& u : users) for (auto& g : u.games) if (g.icon == a.icon) used = true;
        if (!used && a.icon) SDL_FreeSurface(a.icon);
    }
    progress(1.0f);
    return users;
}
#endif
