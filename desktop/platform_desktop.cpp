// pc version of the platform layer. fake library + a lil script runner so we can screenshot stuff w/o a switch
#ifndef __SWITCH__
#include "../source/platform.h"
#include <SDL_image.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <sstream>

static i64 g_now = 0;
bool platInit() {
    // "now" is frozen at 8 dec 2026 22:45 (utc+8) so screenshots match every run. time travel but make it deterministic
    g_now = 1796741100;
    return true;
}
void platExit() {}
bool platRunning() { return true; }
int platUtcOffset(i64) { return 8 * 3600; }
void platClockReset() {}
i64 platNow() { return g_now; }
int platBattery(bool* c) { if (c) *c = false; return 76; }
bool platCanLaunch() { return true; }
bool platLaunch(u64v, const u64v*) { return true; }
bool platPadOn(int) { return true; }
int platPadLone(int) { return 0; }
void platFontsExit() {}
void platSetSelfPath(const char*) {}
void platUpdateCheck(const std::string&, const std::string&) {}
UpdateInfo platUpdateInfo() { UpdateInfo i; i.state = UPD_NONE; return i; }
void platUpdateDownload() {}
void platUpdateFinish() {}
std::vector<AlbumShot> platAlbumList(u64v) { return {}; }
void platMark(const char*, int) {}
bool platCrashed() { return false; }
SDL_Surface* platAlbumThumb(const AlbumShot&) { return nullptr; }
SDL_Surface* platAlbumImage(const AlbumShot&) { return nullptr; }
float platVideoSeconds(const AlbumShot&) { return 0; }
void platClipOpen(const AlbumShot&) {}
void platClipClose() {}
void platClipPause(bool) {}
void platClipSeek(float) {}
void platClipScrub(float) {}
ClipNow platClipNow() { return ClipNow(); }
SDL_Texture* platClipTex(SDL_Renderer*) { return nullptr; }
void platFilmOpen(const AlbumShot&, int, int, float) {}
void platFilmClose() {}
int platFilmCount() { return 0; }
SDL_Texture* platFilmTex(SDL_Renderer*, int) { return nullptr; }
void platCutStart(const AlbumShot&, int, int) {}
CutNow platCutNow() { return CutNow(); }
void platCutStop() {}
bool platCutDelete(const AlbumShot&) { return false; }
void platSfxInit() {}
void platSfx(int) {}
void platSfxExit() {}
void platSfxMute(bool) {}
// no audio on the pc build, just enough of a fake player so the bar + song list have smth to show
std::vector<std::string> platMusicList() {
    return {"Activity Log - Software Library", "Credits (Wii Play Motion)", "Menu 01 (Wii Music)", "Menu 02 (Wii Music)",
            "Mii Maker - Finalize Face", "Mii Maker - Main Theme", "Mii Maker - Processing Face",
            "Nintendo 3DS Camera - Slideshow (Funk)", "Nintendo 3DS Camera - Slideshow (Jazz)", "Title (Wii Play)"};
}
float platMusicSeconds(int i) { return 95.f + i * 17; }
bool platMusicOpen(int) { return true; }
void platMusicStart() {}
void platMusicPause(bool) {}
bool platMusicEnded() { return false; }
void platMusicVolume(float) {}
std::string platReadText(const std::string& name) {
    std::ifstream in("/tmp/" + name);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static std::map<int, TTF_Font*> g_f;
TTF_Font* platFont(int kind, int pt) {
    int key = kind * 1000 + pt;
    if (g_f.count(key)) return g_f[key];
    const char* fs[2] = {"/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-Bold.ttf",
                         "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-ExtraBold.ttf"};
    TTF_Font* f = TTF_OpenFont(fs[kind ? 1 : 0], pt);
    if (!f) f = TTF_OpenFont("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", pt);
    return g_f[key] = f;
}
std::vector<TTF_Font*> platFallbackFonts(int pt) {
    static std::map<int, std::vector<TTF_Font*>> c;
    if (c.count(pt)) return c[pt];
    std::vector<TTF_Font*> v;
    if (TTF_Font* f = TTF_OpenFont("romfs/fonts/DejaVuSans-Bold.ttf", pt)) v.push_back(f);
    if (TTF_Font* f = TTF_OpenFont("/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf", pt)) v.push_back(f);
    return c[pt] = v;
}
SDL_Surface* platLoadAsset(const char* rel) {
    std::string p = std::string("romfs/") + rel;
    return IMG_Load(p.c_str());
}
std::string platWriteText(const std::string& name, const std::string& text) {
    std::string p = "/tmp/" + name;
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return "";
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
    return p;
}

// made up library, none of these hours r real, relax ka lang
static i64 T(const char* s) {
    struct tm t; memset(&t, 0, sizeof(t));
    sscanf(s, "%d-%d-%d %d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min);
    t.tm_year -= 1900; t.tm_mon -= 1;
    return (i64)timegm(&t) - 8 * 3600;
}
static RawGame G(u64v id, const char* n, int mins, int l, const char* a, const char* b) {
    RawGame g; g.id = id; g.name = n; g.playNs = (u64v)mins * 60000000000ULL; g.launches = l; g.first = T(a); g.last = T(b);
    return g;
}
static uint32_t rs = 1;
static double rnd() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (rs % 100000) / 100000.0; }

static void sessionsFor(RawUser& u, uint32_t seed) {
    rs = seed;
    i64 day0 = (g_now + 8 * 3600) / 86400 * 86400 - 8 * 3600;
    double tot = 0;
    for (auto& g : u.games) tot += g.playNs / 6e10;
    for (int d = 0; d < 730; d++) {
        i64 day = day0 - (i64)d * 86400;
        if (rnd() < (d < 30 ? .35 : .45)) continue;
        int n = 1 + (int)(rnd() * 2.4);
        double hour = 9 + rnd() * 10;
        for (int k = 0; k < n; k++) {
            double pick = rnd() * tot, acc = 0;
            const RawGame* gg = &u.games[0];
            for (auto& g : u.games) { acc += g.playNs / 6e10; if (acc >= pick) { gg = &g; break; } }
            if (day < gg->first - 86400 || day > gg->last + 86400 * 2) continue;
            int mins = 15 + (int)(rnd() * rnd() * 160);
            Session s; s.app = gg->id; s.start = day + (i64)(hour * 3600); s.end = s.start + mins * 60;
            if (s.end > g_now) continue;
            u.sessions.push_back(s);
            hour += mins / 60.0 + .3 + rnd() * 3;
            if (hour > 23.4) break;
        }
    }
}

std::vector<RawUser> platLoadUsers(const std::function<void(float)>& progress, const std::function<bool(u64v)>& known) {
    std::vector<RawUser> us(3);
    us[0].name = "Jideeh";
    us[0].games = {
        G(0x0100A3D008C5C000, "Starfall Odyssey", 8412, 312, "2023-02-11 19:04", "2026-12-07 22:41"),
        G(0x01006F8002326000, "Harbor Town Farming", 5233, 204, "2023-06-02 09:15", "2026-12-08 07:58"),
        G(0x0100E95004038000, "Kart Rally Turbo", 3017, 451, "2022-12-25 10:30", "2026-11-30 20:12"),
        G(0x0100F2C0115B6000, "Legend of the Ember Isles", 2890, 97, "2024-05-12 14:00", "2026-10-21 23:55"),
        G(0x01003BC0000A0000, "Paint Splash Arena", 1964, 388, "2023-01-08 16:22", "2026-12-05 18:40"),
        G(0x0100B7D0022EE000, "Dungeon Crawl Deluxe", 1502, 61, "2024-08-30 21:10", "2026-09-14 01:20"),
        G(0x010028600EBDA000, "Cozy Island Getaway", 1488, 140, "2023-03-20 08:00", "2026-12-01 08:35"),
        G(0x0100000000010000, "Pixel Plumber Quest", 1210, 83, "2022-12-26 11:45", "2026-08-03 15:05"),
        G(0x01009B90006DC000, "Mech Brawlers 2", 944, 72, "2025-01-14 19:30", "2026-11-11 21:50"),
        G(0x0100C1F0051B6000, "Rhythm Garden", 732, 164, "2024-02-02 17:00", "2026-11-28 17:44"),
        G(0x01002DA013484000, "Tiny Tactics", 605, 38, "2025-06-18 22:05", "2026-07-30 23:59"),
        G(0x0100D870045B6000, "Sky Courier", 488, 44, "2025-03-09 13:12", "2026-06-22 14:30"),
        G(0x0100EC7012ED6000, "Puzzle Lantern", 367, 59, "2024-11-01 20:00", "2026-11-20 19:10"),
        G(0x01004AB00A260000, "Wild Wheels Offroad", 301, 27, "2023-09-15 18:40", "2025-12-24 10:05"),
        G(0x0100A5C00D162000, "Haunted Manor Mysteries", 255, 19, "2025-10-31 21:00", "2026-01-02 00:40"),
        G(0x01008DB008C2C000, "Pocket Critters Arena", 190, 22, "2024-12-20 15:30", "2025-09-09 16:00"),
        G(0x0100F8F0000A2000, "Space Garden Builder", 122, 11, "2026-02-14 12:00", "2026-03-01 13:20"),
        G(0x01006A800016E000, "Brawl Arena Ultimate Championship Edition", 96, 30, "2023-07-04 19:00", "2026-04-18 22:15"),
        G(0x0100D2F00D5C0000, "Snow Peak Snowboard", 54, 6, "2026-01-20 10:00", "2026-01-27 11:30"),
        G(0x0100E66006406000, "Ninja Run", 38, 9, "2025-05-05 17:20", "2025-05-19 17:45"),
        G(0x010041F0128AE000, "Word Garden", 21, 4, "2026-11-02 07:30", "2026-11-03 07:50"),
        G(0x0100ABF008968000, "Cat Café Tycoon", 14, 2, "2026-11-25 22:10", "2026-11-26 22:30")};
    us[1].name = "Deia";
    us[1].games = {
        G(0x01006F8002326000, "Harbor Town Farming", 11905, 522, "2023-04-01 08:20", "2026-12-08 16:02"),
        G(0x010028600EBDA000, "Cozy Island Getaway", 6230, 610, "2023-03-20 09:00", "2026-12-07 09:30"),
        G(0x0100C1F0051B6000, "Rhythm Garden", 845, 190, "2024-02-03 18:00", "2026-12-03 18:20"),
        G(0x0100ABF008968000, "Cat Café Tycoon", 520, 40, "2026-11-01 20:00", "2026-12-06 21:15"),
        G(0x0100E95004038000, "Kart Rally Turbo", 412, 98, "2023-01-01 13:00", "2026-10-12 19:40"),
        G(0x010041F0128AE000, "Word Garden", 133, 31, "2026-10-15 07:00", "2026-12-08 07:10")};
    us[2].name = "Moya";
    us[2].games = {
        G(0x01009B90006DC000, "Mech Brawlers 2", 3120, 265, "2025-01-20 18:00", "2026-12-08 21:30"),
        G(0x0100E95004038000, "Kart Rally Turbo", 2240, 402, "2023-05-14 16:00", "2026-12-06 20:05"),
        G(0x0100F2C0115B6000, "Legend of the Ember Isles", 1875, 70, "2024-06-01 20:00", "2026-11-29 23:10"),
        G(0x0100E66006406000, "Ninja Run", 690, 151, "2025-05-07 17:00", "2026-12-04 17:40"),
        G(0x01002DA013484000, "Tiny Tactics", 415, 26, "2025-07-02 21:00", "2026-10-18 22:30"),
        G(0x0100D2F00D5C0000, "Snow Peak Snowboard", 160, 14, "2026-01-21 10:00", "2026-02-15 11:00"),
        G(0x0100A5C00D162000, "Haunted Manor Mysteries", 95, 8, "2025-10-30 21:00", "2025-11-03 23:00")};
    for (int i = 0; i < 3; i++) {
        us[i].uid[0] = i + 1;
        sessionsFor(us[i], 1234 + i * 77);
        for (auto& g : us[i].games) if (known(g.id)) g.name.clear();
        progress((i + 1) / 3.f);
    }
    return us;
}

// ACTLOG_SCRIPT = a file w/ lines like "wait 30", "press A", "tap 640 360", "shot /tmp/a.png". then the app plays itself, parang multo
bool deskSavePng(SDL_Renderer* r, const char* path, int w, int h);
static std::vector<std::string> g_lines;
static size_t g_pc = 0;
static int g_wait = 0;
bool deskStep(SDL_Renderer* r, int frame) {
    if (frame == 0) {
        const char* p = getenv("ACTLOG_SCRIPT");
        std::ifstream in(p ? p : "");
        std::string l;
        while (std::getline(in, l)) if (!l.empty()) g_lines.push_back(l);
    }
    if (g_wait > 0) { g_wait--; return true; }
    while (g_pc < g_lines.size()) {
        std::istringstream ss(g_lines[g_pc++]);
        std::string cmd, a;
        ss >> cmd;
        if (cmd == "wait") { ss >> g_wait; return true; }
        if (cmd == "shot") { ss >> a; deskSavePng(r, a.c_str(), 1280, 720); continue; }
        if (cmd == "tap") { float x, y; ss >> x >> y; appTap(x, y); continue; }
        if (cmd == "press") {
            ss >> a;
            static const std::map<std::string, int> m = {{"A", B_A}, {"B", B_B}, {"X", B_X}, {"Y", B_Y}, {"L", B_L}, {"R", B_R},
                {"+", B_PLUS}, {"-", B_MINUS}, {"Left", B_LEFT}, {"Right", B_RIGHT}, {"Up", B_UP}, {"Down", B_DOWN}};
            auto it = m.find(a);
            if (it != m.end()) appPress(it->second);
            g_wait = 8;
            return true;
        }
        if (cmd == "quit") return false;
    }
    return g_pc < g_lines.size() || g_lines.empty() ? true : false;
}
#endif
