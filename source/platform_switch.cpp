#ifdef __SWITCH__
#include "platform.h"

#include <switch.h>
#include <SDL_image.h>
#include <SDL_mixer.h>
#include <zlib.h>
#include <mpg123.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <sys/stat.h>
#include <dirent.h>
#include <strings.h>
#include <vector>

static bool g_pl = false, g_romfs = false, g_psm = false, g_caps = false;
static int  g_utcOffset = 0;

bool platInit() {
    g_romfs = R_SUCCEEDED(romfsInit());
    g_pl = R_SUCCEEDED(plInitialize(PlServiceType_User));
    g_psm = R_SUCCEEDED(psmInitialize());
    g_caps = R_SUCCEEDED(capsaInitialize());

    Result rc = accountInitialize(AccountServiceType_Application);
    if (R_FAILED(rc)) rc = accountInitialize(AccountServiceType_System);
    if (R_FAILED(rc)) return false;
    if (R_FAILED(nsInitialize())) return false;
    if (R_FAILED(pdmqryInitialize())) return false;

    u64 now = 0;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_Default, &now))) {
        TimeCalendarTime cal;
        TimeCalendarAdditionalInfo info;
        memset(&info, 0, sizeof(info));
        if (R_SUCCEEDED(timeToCalendarTimeWithMyRule(now, &cal, &info))) g_utcOffset = info.offset;
    }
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
}

bool platRunning() { return appletMainLoop(); }

int platUtcOffset() { return g_utcOffset; }

// the ui asks for the time + battery literally every frame. thats 3 ipc calls x 60fps for a clock
// that changes once a minute. nah. we cache it for a sec, nobody's gonna notice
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

static std::vector<AccountUid> g_uids;

static bool isApp() {
    AppletType t = appletGetAppletType();
    return t == AppletType_Application || t == AppletType_SystemApplication;
}

// opened from the album we're a library applet, which cant start games itself. but on 11.0.0+ we can ask
// the home menu to do it for us thru the general channel. so no more holding R on a game, yey
bool platCanLaunch() { return isApp() || hosversionAtLeast(11, 0, 0); }

bool platLaunch(u64v appId, int user) {
    if (isApp()) return R_SUCCEEDED(appletRequestLaunchApplication(appId, NULL));
    AccountUid uid = {};
    if (user >= 0 && user < (int)g_uids.size()) uid = g_uids[user];
    return R_SUCCEEDED(libappletRequestToLaunchApplication(appId, uid, NULL, 0, 0));
}

// ------------------------------------------------------------------ fonts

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
    if (TTF_Font* f = sharedFont(PlSharedFontType_KO, pt)) v.push_back(f);
    if (TTF_Font* f = sharedFont(PlSharedFontType_ChineseSimplified, pt)) v.push_back(f);
    cache[pt] = v;
    return v;
}

// this was THE quit crash: ttf keeps the romfs font files open, romfsExit pulls the rug, then exit() tries
// to flush them and boom, data abort. close em ourselves while everything still exists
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
    std::string path = "sdmc:/switch/activity-log/" + fileName;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return "";
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
    return path;
}

std::string platReadText(const std::string& fileName) {
    FILE* f = fopen(("sdmc:/switch/activity-log/" + fileName).c_str(), "rb");
    if (!f) return "";
    std::string s;
    char buf[1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f);
    return s;
}

// ------------------------------------------------------------------ sfx + music

static bool g_audio = false, g_sfxMuted = false;
static Mix_Chunk* g_chunk[3] = {nullptr, nullptr, nullptr};

static bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

// mixer 2.0.4 only takes wav/ogg as a chunk, NOT mp3. so we decode the mp3 ourselves w/ mpg123 (already
// linked for the music anyway) and hand the mixer raw pcm in whatever format the device runs at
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
    c->allocated = 1;   // so Mix_FreeChunk frees our buffer too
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
    Mix_AllocateChannels(8);
    static const char* names[3] = {"hover", "select", "play"};
    for (int i = 0; i < 3; i++) g_chunk[i] = loadSfx(names[i]);
    Mix_Volume(0, MIX_MAX_VOLUME * 6 / 10);
}

void platSfx(int which) {
    if (!g_audio || g_sfxMuted || which < 0 || which > 2) return;
    if (g_chunk[which]) Mix_PlayChannel(which, g_chunk[which], 0);   // own channel each, so hover spam just restarts itself instead of stacking into soup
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

// mixer 2.0.4 cant tell us how long a song is, so we read it off the first frame ourselves.
// vbr files carry a Xing/Info frame count, cbr ones we just do size / bitrate. close enough for a progress bar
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
    if (p >= n) {   // tag bigger than what we read (embedded cover art lol), grab the bit after it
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
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;   // layer 3 only, anything else is a false sync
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

void platSfxExit() {
    if (!g_audio) return;
    Mix_HaltChannel(-1);
    Mix_HaltMusic();
    if (g_song) Mix_FreeMusic(g_song);
    g_song = nullptr;
    for (int i = 0; i < 3; i++)
        if (g_chunk[i]) Mix_FreeChunk(g_chunk[i]);
    Mix_CloseAudio();
    Mix_Quit();
    g_audio = false;
}

// ------------------------------------------------------------------ data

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

// hos 21+ said "what if the game titles were zipped". so for some games (botw w/ the switch 2 update, etc)
// lang[] is just raw deflate garbage and you get alien runes on screen. byte 0x3215 == 1 means compressed:
// u16 size at the very start, then raw deflate (no zlib header, hence -15), unpacks to 32 entries not 16.
// we inflate it back into the normal 16 slots so nacpGetLanguageEntry works like nothing happened. sana all ganon kadali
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

struct App { u64 id; std::string name; SDL_Surface* icon; };

static std::vector<App> loadApps(const std::function<void(float)>& progress) {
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
        a.icon = nullptr;
        char idbuf[24];
        snprintf(idbuf, sizeof(idbuf), "%016llX", (unsigned long long)a.id);
        a.name = idbuf;
        u64 size = 0;
        // cache first cuz on fw 20+ the Storage path is slowww. home menu already cached basically everything
        bool got = ctrl && (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_CacheOnly, a.id, ctrl, sizeof(NsApplicationControlData), &size)) ||
                            R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, a.id, ctrl, sizeof(NsApplicationControlData), &size)));
        if (got) {
            std::string t = titleOf(&ctrl->nacp);
            if (!t.empty()) a.name = t;
            if (size > sizeof(NacpStruct)) {
                size_t isz = size - sizeof(NacpStruct);
                a.icon = IMG_Load_RW(SDL_RWFromConstMem(ctrl->icon, (int)isz), 1);
            }
        }
        apps.push_back(a);
        progress(0.1f + 0.4f * (i + 1) / std::max<size_t>(1, recs.size()));
    }
    free(ctrl);
    return apps;
}

static u64 swapWords(const u32* w) { return ((u64)w[0] << 32) | w[1]; }

static bool sameUid(const AccountUid& a, const AccountUid& b) { return a.uid[0] == b.uid[0] && a.uid[1] == b.uid[1]; }

// pdm only gives a flat event log, so we play detective: who signed in, which game got focus, when it lost focus.
// a "session" = in focus -> out of focus/exit/sleep. anything over 16h is the log being weird, we yeet it
static std::vector<std::pair<AccountUid, Session>> loadSessions(const std::function<void(float)>& progress) {
    std::vector<std::pair<AccountUid, Session>> out;
    s32 total = 0, first = 0, last = 0;
    if (R_FAILED(pdmqryGetAvailablePlayEventRange(&total, &first, &last)) || total <= 0) return out;

    const s32 CHUNK = 512;
    PdmPlayEvent* ev = (PdmPlayEvent*)malloc(sizeof(PdmPlayEvent) * CHUNK);
    if (!ev) return out;

    std::vector<AccountUid> open;
    bool active = false;
    Session cur;
    std::vector<AccountUid> curUsers;
    // sleep mid game -> wake up. pdm logs the power change but the game never gets a fresh "in focus",
    // so everything after waking used to just vanish (thats where ur missing minutes went). we remember
    // what was on screen when it slept and pick it back up on the next power event w/ the other value
    bool napping = false;
    Session napSes;
    std::vector<AccountUid> napUsers;
    u8 napVal = 0;

    auto finish = [&](i64 t) {
        if (!active) return;
        active = false;
        cur.end = t;
        if (cur.end > cur.start && cur.end - cur.start < 16 * 3600)
            for (auto& u : curUsers) out.push_back({u, cur});
    };

    s32 idx = first;
    while (idx <= last) {
        s32 got = 0;
        if (R_FAILED(pdmqryQueryPlayEvent(idx, ev, CHUNK, &got)) || got <= 0) break;
        for (s32 i = 0; i < got; i++) {
            const PdmPlayEvent& e = ev[i];
            i64 t = (i64)e.timestamp_user;
            if (e.play_event_type == PdmPlayEventType_Account) {
                AccountUid u;
                u.uid[0] = swapWords(&e.event_data.account.uid[0]);
                u.uid[1] = swapWords(&e.event_data.account.uid[2]);
                u8 type = e.event_data.account.type;
                if (type == 0) {
                    bool have = false;
                    for (auto& o : open) if (sameUid(o, u)) have = true;
                    if (!have) open.push_back(u);
                    if (active) {
                        bool in = false;
                        for (auto& o : curUsers) if (sameUid(o, u)) in = true;
                        if (!in) curUsers.push_back(u);
                    }
                } else if (type == 1) {
                    open.erase(std::remove_if(open.begin(), open.end(), [&](const AccountUid& o) { return sameUid(o, u); }), open.end());
                }
            } else if (e.play_event_type == PdmPlayEventType_Applet) {
                if (e.event_data.applet.applet_id != 0x01) continue;
                napping = false;
                u64 pid = swapWords(e.event_data.applet.program_id);
                u8 et = e.event_data.applet.event_type;
                if (et == 0 || et == 2) {
                    if (active && cur.app == pid) continue;
                    finish(t);
                    if (open.empty()) continue;
                    active = true;
                    cur = Session();
                    cur.app = pid;
                    cur.start = t;
                    curUsers = open;
                } else {
                    if (active && cur.app == pid) finish(t);
                    if (et == 1 || et == 5 || et == 6) open.clear();
                }
            } else if (e.play_event_type == PdmPlayEventType_PowerStateChange) {
                u8 v = e.event_data.power_state_change.value;
                if (active) {
                    napping = true;
                    napSes = cur;
                    napUsers = curUsers;
                    napVal = v;
                    finish(t);
                } else if (napping && v != napVal) {
                    napping = false;
                    active = true;
                    cur = Session();
                    cur.app = napSes.app;
                    cur.start = t;
                    curUsers = napUsers;
                }
            } else if (e.play_event_type == PdmPlayEventType_Initialize) {
                finish(t);
                napping = false;
            }
        }
        idx += got;
        progress(0.5f + 0.45f * (float)(idx - first) / (float)std::max<s32>(1, last - first));
    }
    free(ev);
    return out;
}

// ------------------------------------------------------------------ album

// the whole album gets listed once (nand + sd) n then filtered per game. listing is one ipc call per storage, ez
static std::vector<CapsAlbumEntry> g_album;
static bool g_albumRead = false;

static i64 civilDays(int y, int m, int d) {
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (i64)doe - 719468;
}

std::vector<AlbumShot> platAlbumList(u64v appId) {
    std::vector<AlbumShot> out;
    if (!g_caps) return out;
    if (!g_albumRead) {
        g_albumRead = true;
        for (CapsAlbumStorage st : {CapsAlbumStorage_Nand, CapsAlbumStorage_Sd}) {
            bool mounted = false;
            if (R_FAILED(capsaIsAlbumMounted(st, &mounted)) || !mounted) continue;
            u64 n = 0;
            if (R_FAILED(capsaGetAlbumFileCount(st, &n)) || !n) continue;
            std::vector<CapsAlbumEntry> buf(n);
            u64 got = 0;
            if (R_SUCCEEDED(capsaGetAlbumFileList(st, &got, buf.data(), n))) g_album.insert(g_album.end(), buf.begin(), buf.begin() + std::min(got, n));
        }
    }
    for (auto& e : g_album) {
        const CapsAlbumFileId& f = e.file_id;
        if (f.application_id != appId) continue;
        if (f.content != CapsAlbumFileContents_ScreenShot && f.content != CapsAlbumFileContents_ExtraScreenShot) continue;
        AlbumShot s;
        // album stamps r already console local time, so this is our "local seconds" straight up
        const CapsAlbumFileDateTime& d = f.datetime;
        s.t = civilDays(d.year, d.month, d.day) * 86400 + d.hour * 3600 + d.minute * 60 + d.second;
        memcpy(s.id, &f, std::min(sizeof(s.id), sizeof(f)));
        out.push_back(s);
    }
    std::stable_sort(out.begin(), out.end(), [](const AlbumShot& a, const AlbumShot& b) { return a.t > b.t; });
    return out;
}

static SDL_Surface* albumLoad(const AlbumShot& s, bool thumb) {
    if (!g_caps) return nullptr;
    CapsAlbumFileId f;
    memcpy(&f, s.id, sizeof(f));
    u64 fsz = 0;
    if (R_FAILED(capsaGetAlbumFileSize(&f, &fsz)) || !fsz) fsz = 0x80000;
    int W = thumb ? 320 : 1280, H = thumb ? 180 : 720;
    size_t isz = (size_t)W * H * 4;
    void* pix = malloc(isz);
    void* work = malloc(fsz);
    SDL_Surface* out = nullptr;
    u64 w = 0, h = 0;
    Result rc = pix && work ? (thumb ? capsaLoadAlbumScreenShotThumbnailImage(&w, &h, &f, pix, isz, work, fsz)
                                     : capsaLoadAlbumScreenShotImage(&w, &h, &f, pix, isz, work, fsz))
                            : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    if (R_SUCCEEDED(rc) && w && h && w * h * 4 <= isz) {
        out = SDL_CreateRGBSurfaceWithFormat(0, (int)w, (int)h, 32, SDL_PIXELFORMAT_RGBA32);
        if (out)
            for (u64 y = 0; y < h; y++) memcpy((Uint8*)out->pixels + y * out->pitch, (Uint8*)pix + y * w * 4, w * 4);
    }
    free(work);
    free(pix);
    return out;
}
SDL_Surface* platAlbumThumb(const AlbumShot& s) { return albumLoad(s, true); }
SDL_Surface* platAlbumImage(const AlbumShot& s) { return albumLoad(s, false); }

std::vector<RawUser> platLoadUsers(const std::function<void(float)>& progress) {
    std::vector<RawUser> users;
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 total = 0;
    if (R_FAILED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &total))) return users;
    progress(0.05f);

    g_uids.assign(uids, uids + std::max<s32>(0, total));
    std::vector<App> apps = loadApps(progress);
    auto sessions = loadSessions(progress);

    for (s32 i = 0; i < total; i++) {
        RawUser u;
        u.name = "User " + std::to_string(i + 1);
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
            memset(&ps, 0, sizeof(ps));
            if (R_FAILED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(a.id, uids[i], false, &ps))) continue;
            if (ps.playtime == 0 && ps.total_launches == 0) continue;
            RawGame g;
            g.id = a.id;
            g.name = a.name;
            g.playNs = ps.playtime;
            g.launches = ps.total_launches;
            g.first = (i64)ps.first_timestamp_user;
            g.last = (i64)ps.last_timestamp_user;
            g.icon = a.icon;
            u.games.push_back(g);
        }
        for (auto& s : sessions)
            if (sameUid(s.first, uids[i])) {
                for (auto& g : u.games) if (g.id == s.second.app) { u.sessions.push_back(s.second); break; }
            }
        users.push_back(u);
    }
    // icons nobody played don't need to sit in ram doing nothing
    for (auto& a : apps) {
        bool used = false;
        for (auto& u : users) for (auto& g : u.games) if (g.icon == a.icon) used = true;
        if (!used && a.icon) SDL_FreeSurface(a.icon);
    }
    progress(1.0f);
    return users;
}
#endif
