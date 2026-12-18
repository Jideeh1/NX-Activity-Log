#include "app.h"

#include <SDL_image.h>
#include <SDL_ttf.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include <thread>

std::vector<User> gUsers;
int gUi = 0;
i64 gToday = 0, gNowL = 0;
UiState S;
Col gAcc{167, 139, 250, 255};
static Col gAccT = gAcc;
float gT = 0;
int gDataGen = 0;
SDL_Texture* gBlurTex = nullptr;
static bool gQuit = false;

const std::map<std::string, std::string> EMO = {
    // only chars the console fonts actually have. no combining accents, no thai, those came out w/ weird gaps
    {"none", "(´・ω・`)"}, {"sleep", "(－ω－) zzZ"}, {"yay", "ヽ(＾▽＾)ノ"}, {"fire", "(ﾉ>ω<)ﾉ"},
    {"saved", "(*^▽^*)✧"}, {"hi", "(｡･ω･)ﾉﾞ"}, {"crown", "♛(=^･ω･^=)"}, {"wow", "(°ロ°)"}, {"cozy", "(っ˘ω˘ς)"},
    {"proud", "(≧▽≦)"}, {"bye", "(*￣▽￣)ﾉ"}, {"streak", "(ﾉ≧∀≦)ﾉ"}};

// ================================================================== helpers
static const char* MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* MONL[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char* WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// gmtime on purpose: every timestamp in here already has the console's offset added, so "utc" here = local. trust
struct tm tmL(i64 l) { time_t t = (time_t)l; struct tm r; gmtime_r(&t, &r); return r; }
i64 dayStart(i64 l) { return (l >= 0 ? l / 86400 : (l - 86399) / 86400) * 86400; }
int dayIndex(i64 l) {
    if (U().days.empty()) return -1;
    return (int)((dayStart(l) - U().days[0].t) / 86400);
}
std::string dur(int m) {
    char b[32];
    if (m >= 60) snprintf(b, sizeof(b), "%dh %02dm", m / 60, m % 60);
    else snprintf(b, sizeof(b), "%dm", m);
    return b;
}
std::string num(long n) {
    std::string s = std::to_string(n), o;
    int c = 0;
    for (int i = (int)s.size() - 1; i >= 0; i--) { o.insert(o.begin(), s[i]); if (++c % 3 == 0 && i > 0) o.insert(o.begin(), ','); }
    return o;
}
std::string dShort(i64 l) { struct tm t = tmL(l); char b[32]; snprintf(b, sizeof(b), "%d %s %d", t.tm_mday, MON[t.tm_mon], t.tm_year + 1900); return b; }
std::string dLong(i64 l) { struct tm t = tmL(l); char b[40]; snprintf(b, sizeof(b), "%s %d %s %d", WD[t.tm_wday], t.tm_mday, MON[t.tm_mon], t.tm_year + 1900); return b; }
std::string monthYear(i64 l) { struct tm t = tmL(l); char b[32]; snprintf(b, sizeof(b), "%s %d", MONL[t.tm_mon], t.tm_year + 1900); return b; }
std::string hm(int m) { char b[16]; snprintf(b, sizeof(b), "%02d:%02d", (m / 60) % 24, m % 60); return b; }
std::string ago(i64 l) {
    long d = (long)((gToday - dayStart(l)) / 86400);
    if (d < 1) return "today";
    if (d < 2) return "yesterday";
    if (d < 45) return std::to_string(d) + " days ago";
    if (d < 400) return std::to_string(d / 30) + " months ago";
    return std::to_string(d / 365) + (d < 730 ? " year ago" : " years ago");
}
float easeOut(float t) { t = clampf(t, 0, 1); return 1 - (1 - t) * (1 - t) * (1 - t); }
float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

i64 perStart(int p) {
    struct tm t = tmL(gToday);
    if (p == 0) return gToday;
    if (p == 1) return gToday - (i64)((t.tm_wday + 6) % 7) * 86400;   // weeks start monday, sorry americans
    if (p == 2) return gToday - (i64)(t.tm_mday - 1) * 86400;
    if (p == 3) return gToday - (i64)t.tm_yday * 86400;
    return 0;
}
std::vector<PerStat> perStats(int p) {
    std::vector<PerStat> out;
    User& u = U();
    if (p == 4) {
        for (int i = 0; i < (int)u.games.size(); i++)
            out.push_back(PerStat{i, u.games[i].mins, (int)u.games[i].launches, u.games[i].last, u.games[i].first});
        return out;
    }
    std::map<int, PerStat> m;
    int s = std::max(0, dayIndex(perStart(p)));
    for (int i = s; i < (int)u.days.size(); i++)
        for (auto& kv : u.days[i].per) {
            // today counts sessions instead of days, "1 day played" today is kinda useless lol
            int n = 1;
            if (p == 0) { n = 0; for (auto& sp : u.days[i].spans) if (sp.game == kv.first) n++; }
            auto it = m.find(kv.first);
            if (it == m.end()) m[kv.first] = PerStat{kv.first, kv.second, n, u.days[i].t, u.days[i].t};
            else { it->second.mins += kv.second; it->second.cnt += n; it->second.last = u.days[i].t; }
        }
    for (auto& kv : m) out.push_back(kv.second);
    return out;
}
int rankOf(int gi) { return gi + 1; }
int weekRankOf(int gi) {
    static int cacheGen = -1, cacheUser = -1;
    static std::vector<int> rank;
    if (cacheGen != gDataGen || cacheUser != gUi) {
        cacheGen = gDataGen; cacheUser = gUi;
        auto w = perStats(1);
        std::sort(w.begin(), w.end(), [](const PerStat& a, const PerStat& b) { return a.mins > b.mins; });
        rank.assign(U().games.size(), 0);
        for (size_t i = 0; i < w.size(); i++) rank[w[i].g] = (int)i + 1;
    }
    return gi >= 0 && gi < (int)rank.size() ? rank[gi] : 0;
}

// ================================================================== widgets
void icon(const std::string& k, float x, float y, float size, float alpha, float angle) {
    SDL_Texture* t = asset(("img/ic_" + k + ".png").c_str());
    img(t, x - size / 16, y - size / 16, size * 1.125f, size * 1.125f, alpha, angle);
}
void medal(const char* type, int n, float x, float y, float size, float swing) {
    char b[48];
    snprintf(b, sizeof(b), "img/md_%s%d.png", type, n);
    img(asset(b), x - size * .125f, y - size * .125f, size * 1.25f, size * 1.25f, 1, swing, .22f);
}
void medalsFor(int gi, float rightX, float topY, float size, bool sel) {
    int r = rankOf(gi), w = weekRankOf(gi);
    float sw = sel ? std::sin(gT * 3.2f) * 5 : 0;
    if (r <= 3 && r == w) { medal("both", r, rightX - size, topY, size, sw); return; }
    std::vector<std::pair<const char*, int>> m;
    if (r <= 3) m.push_back({"total", r});
    if (w && w <= 3) m.push_back({"week", w});
    float x = rightX - size * m.size() + 8 * (m.size() > 1 ? 1 : 0);
    for (auto& e : m) { medal(e.first, e.second, x, topY, size, sw); x += size - 8; }
}

void btGlyph(const std::string& k, float x, float y, Col c) {
    rring(x, y, 21, 21, 10.5f, 1.6f, c);
    float cx = x + 10.5f, cy = y + 10.5f;
    if (k == "▲") tri(cx, cy - 4.6f, cx + 4.2f, cy + 2.6f, cx - 4.2f, cy + 2.6f, c);
    else if (k == "▲▼") { tri(cx, cy - 5.6f, cx + 3.4f, cy - 1.2f, cx - 3.4f, cy - 1.2f, c); tri(cx, cy + 5.6f, cx + 3.4f, cy + 1.2f, cx - 3.4f, cy + 1.2f, c); }
    else if (k == "◀▶") { tri(cx - 6, cy, cx - 1.4f, cy - 3.6f, cx - 1.4f, cy + 3.6f, c); tri(cx + 6, cy, cx + 1.4f, cy - 3.6f, cx + 1.4f, cy + 3.6f, c); }
    else if (k == "✥") { rrect(cx - 1.6f, cy - 5.4f, 3.2f, 10.8f, 1, c); rrect(cx - 5.4f, cy - 1.6f, 10.8f, 3.2f, 1, c); }
    else if (k == "+") { rrect(cx - 1, cy - 4.4f, 2, 8.8f, 1, c); rrect(cx - 4.4f, cy - 1, 8.8f, 2, 1, c); }
    else if (k == "−") rrect(cx - 4.4f, cy - 1, 8.8f, 2, 1, c);
    else {
        // caps sit on cap height not the font's line box, so .52 instead of .5. eyeballed it, it's fine trust me
        int lh = lineH(11, 1);
        text(k, 11, 1, cx, cy - lh * .52f, c, 1);
    }
}
float hintItem(const std::string& k, const std::string& label, float x, float y, Col c) {
    btGlyph(k, x, y, c);
    return 27 + text(label, 14, 1, x + 27, y + 10.5f - lineH(14, 1) * .5f, c);
}
void card(float x, float y, float w, float h, float r, float a) {
    shadow(x, y, w, h, r, 14, 4, .06f);
    rrect(x, y, w, h, r, withA(WHITE, a));
    rring(x, y, w, h, r, 2, WHITE);
}

struct Hit { float x, y, w, h; std::function<void()> fn; };
static std::vector<Hit> gHits;
static size_t gHitFloor = 0;
void addHit(float x, float y, float w, float h, std::function<void()> fn) { gHits.push_back(Hit{x, y, w, h, fn}); }
static void dropHitsFrom(size_t n) { if (gHits.size() > n) gHits.erase(gHits.begin() + n, gHits.end()); }

static std::string gToast;
static float gToastT = -10;
void toast(const std::string& m) { gToast = m; gToastT = gT; }

static std::string gTitle, gSub;
void setTitle(const std::string& t, const std::string& s) { gTitle = t; gSub = s; }
void setAcc(Col c) { gAccT = c; }

// ================================================================== data
static const Uint32 PAL[10] = {0xff6b4a, 0x2fd4a7, 0xffc53d, 0x8b7bff, 0xff5fa8, 0x3db8ff, 0x9be22d, 0xff9440, 0xc084fc, 0xf87171};
static const Uint32 UPAL[6] = {0x8b5cf6, 0x2fd4a7, 0xff8a3d, 0x3db8ff, 0xff5fa8, 0x9be22d};

// accent = average icon colour but saturated pixels count way more, otherwise every game comes out beige lol
static Col iconColor(SDL_Surface* s, u64v id) {
    if (s) {
        SDL_Surface* c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_RGBA32, 0);
        if (c) {
            double r = 0, g = 0, b = 0, w = 0;
            for (int y = 0; y < c->h; y += 4)
                for (int x = 0; x < c->w; x += 4) {
                    Uint8* p = (Uint8*)c->pixels + y * c->pitch + x * 4;
                    int mx = std::max({p[0], p[1], p[2]}), mn = std::min({p[0], p[1], p[2]});
                    double sat = mx ? (mx - mn) / (double)mx : 0, k = .15 + sat * sat * (mx / 255.0);
                    r += p[0] * k; g += p[1] * k; b += p[2] * k; w += k;
                }
            SDL_FreeSurface(c);
            if (w > 0) {
                Col o{(Uint8)(r / w), (Uint8)(g / w), (Uint8)(b / w), 255};
                int mx = std::max({o.r, o.g, o.b});
                if (mx < 150 && mx > 0) { float f = 150.f / mx; o = Col{(Uint8)std::min(255.f, o.r * f), (Uint8)std::min(255.f, o.g * f), (Uint8)std::min(255.f, o.b * f), 255}; }
                return o;
            }
        }
    }
    u64v h = id;
    h ^= h >> 33; h *= 0xff51afd7ed558ccdULL; h ^= h >> 33;
    return hexc(PAL[h % 10]);
}
static std::string initials(const std::string& n) {
    std::string o;
    bool start = true;
    for (char c : n) {
        if (c == ' ' || c == '-' || c == ':') { start = true; continue; }
        if (start && o.size() < 2 && ((unsigned char)c < 0x80)) o += (char)toupper(c);
        start = false;
    }
    return o.empty() ? "?" : o;
}

static void buildUsers(std::vector<RawUser>& raw) {
    int off = platUtcOffset();
    gNowL = platNow() + off;
    gToday = dayStart(gNowL);
    std::map<SDL_Surface*, std::pair<SDL_Texture*, Col>> icons;
    for (size_t ui = 0; ui < raw.size(); ui++) {
        RawUser& r = raw[ui];
        User u;
        u.name = r.name;
        u.col = hexc(UPAL[ui % 6]);
        if (r.avatar) { u.avatar = circleTexture(r.avatar); SDL_FreeSurface(r.avatar); }
        for (auto& g : r.games) {
            Game x;
            x.id = g.id; x.name = g.name; x.ini = initials(g.name);
            x.mins = (int)(g.playNs / 60000000000ULL);
            x.launches = g.launches;
            x.first = g.first ? g.first + off : 0;
            x.last = g.last ? g.last + off : 0;
            auto it = icons.find(g.icon);
            if (g.icon && it == icons.end()) icons[g.icon] = {texFromSurface(g.icon, false), iconColor(g.icon, g.id)};
            x.icon = g.icon ? icons[g.icon].first : nullptr;
            x.col = g.icon ? icons[g.icon].second : iconColor(nullptr, g.id);
            u.games.push_back(x);
        }
        std::stable_sort(u.games.begin(), u.games.end(), [](const Game& a, const Game& b) { return a.mins > b.mins; });
        for (auto& g : u.games) { u.totMins += g.mins; u.launches += g.launches; }

        i64 first = gToday - 364LL * 86400;
        for (auto& s : r.sessions) first = std::min(first, dayStart(s.start + off));
        int n = (int)((gToday - first) / 86400) + 1;
        u.days.resize(n);
        for (int i = 0; i < n; i++) u.days[i].t = first + (i64)i * 86400;
        std::map<u64v, int> gi;
        for (size_t i = 0; i < u.games.size(); i++) gi[u.games[i].id] = (int)i;
        for (auto& s : r.sessions) {
            auto f = gi.find(s.app);
            if (f == gi.end()) continue;
            i64 a = s.start + off, b = s.end + off;
            // late night gaming sesh crossing midnight gets chopped so both days get their fair share
            while (a < b) {
                i64 d0 = dayStart(a), e = std::min(b, d0 + 86400);
                int di = (int)((d0 - first) / 86400);
                if (di >= 0 && di < n) {
                    int ma = (int)((a - d0) / 60), mb = (int)((e - d0) / 60), m = mb - ma;
                    if (m > 0) {
                        Day& d = u.days[di];
                        d.per[f->second] += m;
                        d.tot += m;
                        d.spans.push_back(Span{f->second, ma, mb});
                    }
                }
                a = e;
            }
        }
        gUsers.push_back(u);
    }
    for (auto& kv : icons) SDL_FreeSurface(kv.first);   // gpu has its copy now, the cpu one is dead weight
    if (gUsers.empty()) { User u; u.name = "Player"; int n = 365; u.days.resize(n); for (int i = 0; i < n; i++) u.days[i].t = gToday - (i64)(n - 1 - i) * 86400; gUsers.push_back(u); }
}

// ================================================================== export
void exportCsv() {
    User& u = U();
    std::string s = "Title,Title ID,Play time (minutes),Launches,First played,Last played\n";
    for (auto& g : u.games) {
        std::string n = g.name;
        for (auto& c : n) if (c == '"') c = '\'';
        char id[24];
        snprintf(id, sizeof(id), "%016llX", (unsigned long long)g.id);
        s += "\"" + n + "\"," + id + "," + std::to_string(g.mins) + "," + std::to_string(g.launches) + "," +
             (g.first ? dShort(g.first) : "") + "," + (g.last ? dShort(g.last) : "") + "\n";
    }
    std::string fn;
    for (char c : u.name) if (isalnum((unsigned char)c) || c == '-' || c == '_') fn += c;
    if (fn.empty()) fn = "user";
    std::string p = platWriteText("activity-log-" + fn + ".csv", s);
    toast(p.empty() ? std::string("Couldn't save the file ") + EMO.at("none") : "Saved to " + p + " " + EMO.at("saved"));
}

void quitApp() { gQuit = true; }

// ================================================================== sfx
static bool gSfxDone = false, gInTap = false;
void sfxOnce(int which) { platSfx(which); gSfxDone = true; }

// instead of sprinkling sound calls in every view we just diff the ui state before/after a press.
// something moved = hover, something happened = select. lazy? yes. works? also yes
static std::vector<long> uiSig() {
    std::vector<long> v = {S.view, S.grid, S.of, S.per, S.sort, S.rk, S.rs, S.rb, S.cs, S.cd, S.ab, S.det, S.di, S.hist, S.hs, S.ho, S.hi,
            S.df, S.alb, S.ai, S.av, S.rz, S.pick, S.pickSel, S.bye, S.launching, gUi, (long)(gToastT * 1000)};
    auto m = musicSig();
    auto up = updSig();
    m.insert(m.end(), up.begin(), up.end());
    v.insert(v.end(), m.begin(), m.end());
    return v;
}

// ================================================================== chrome
static SDL_Texture* gDots = nullptr;
static void drawBg(float dt) {
    gAcc = mixc(gAcc, gAccT, 1 - std::exp(-3 * dt));
    SDL_SetRenderDrawColor(gR, 0xf1, 0xf3, 0xf8, 255);
    SDL_RenderClear(gR);
    float d1 = std::sin(gT * .35f), d2 = std::cos(gT * .29f);
    glow(140 + d1 * 40, 100 + d2 * 30, 470, withA(gAcc, .55f));
    glow(1180 - d2 * 30, 680 - d1 * 30, 400, withA(hexc(0xa5f3fc), .6f));
    glow(700 + d2 * 40, 330 + d1 * 30, 260, withA(hexc(0xf5d0fe), .4f));
    if (!gDots) {
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_RGBA32);
        memset(s->pixels, 0, (size_t)s->pitch * s->h);
        for (int y = 12; y < 720; y += 24)
            for (int x = 12; x < 1280; x += 24)
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        float d = std::sqrt((float)(dx * dx + dy * dy));
                        Uint8 a = (Uint8)(140 * clampf(1.3f - d, 0, 1));
                        Uint8* p = (Uint8*)s->pixels + (y + dy) * s->pitch + (x + dx) * 4;
                        p[0] = 0xc3; p[1] = 0xca; p[2] = 0xd4; p[3] = a;
                    }
        gDots = texFromSurface(s, true);
    }
    img(gDots, 0, 0, 1280, 720, .9f);
}

void pill(float x, float y, float w, float h, float r) {
    shadow(x, y, w, h, r, 14, 4, .06f);
    rrect(x, y, w, h, r, withA(WHITE, .82f));
    rring(x, y, w, h, r, 2, WHITE);
}

void keyChip(const std::string& k, float x, float y) {
    float w = std::max(22.f, textW(k, 10, 1) + 8);
    rrect(x, y, w, 18, 6, WHITE);
    rring(x, y, w, 18, 6, 1.5f, hexc(0xc9cfd7));
    text(k, 10, 1, x + w / 2, y + 9 - lineH(10, 1) * .5f, hexc(MUTE), 1);
}

static void avatarAt(User& u, float x, float y, float s) {
    shadow(x, y, s, s, s / 2, 6, 2, .14f);
    if (u.avatar) img(u.avatar, x, y, s, s);
    else {
        circle(x + s / 2, y + s / 2, s / 2, u.col);
        std::string ini = u.name.substr(0, 1);
        int pt = (int)(s * .44f);
        text(ini, pt, 1, x + s / 2, y + s / 2 - lineH(pt, 1) * .5f, WHITE, 1);
    }
    rring(x, y, s, s, s / 2, std::max(2.f, s * .07f), WHITE);
}

// the refresh arrow. arc + a lil arrowhead at the end, spins while the reload runs
static void refreshIcon(float cx, float cy, float r, float ang, Col c) {
    float a0 = ang + .6f, a1 = ang + 5.3f;
    arcStroke(cx, cy, r, a0, a1, 2.4f, c, true);
    float ex = cx + std::cos(a1) * r, ey = cy + std::sin(a1) * r, tx = -std::sin(a1), ty = std::cos(a1), nx = std::cos(a1), ny = std::sin(a1);
    tri(ex + tx * 5, ey + ty * 5, ex - nx * 4.2f - tx * 1.5f, ey - ny * 4.2f - ty * 1.5f, ex + nx * 4.2f - tx * 1.5f, ey + ny * 4.2f - ty * 1.5f, c);
}

static Anim gTitleW;
static void drawTop() {
    User& u = U();
    float nw = textW(u.name, 16, 1), w = 6 + 34 + 10 + nw + 10 + 22 + 14;
    pill(24, 16, w, 46);
    avatarAt(u, 30, 22, 34);
    text(u.name, 16, 1, 74, 39 - lineH(16, 1) * .5f, hexc(INK));
    keyChip("−", 74 + nw + 10, 30);
    addHit(24, 16, w, 46, [] { openPick(); });
    if (S.det) return;
    float tw = textW(gTitle, 21, 1) + (gSub.empty() ? 0 : 10 + textW(gSub, 13, 1));
    gTitleW.t = clampf(tw + 60, 360, 560);
    float W = gTitleW.v, X = 640 - W / 2;
    pill(X, 12, W, 54);
    float avail = W - 60, sx = 640 - std::min(tw, avail) / 2;
    if (!gSub.empty()) {
        float a = text(gTitle, 21, 1, sx, 39 - lineH(21, 1) * .5f, hexc(INK), 0, avail - textW(gSub, 13, 1) - 10);
        text(gSub, 13, 1, sx + a + 10, 42 - lineH(13, 1) * .5f, hexc(MUTE));
    } else text(gTitle, 21, 1, 640, 39 - lineH(21, 1) * .5f, hexc(INK), 1, avail);
    struct tm t = tmL(platNow() + platUtcOffset());
    char clk[16], dt[16];
    snprintf(clk, sizeof(clk), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(dt, sizeof(dt), "%02d/%02d", t.tm_mon + 1, t.tm_mday);
    bool ch = false;
    int bat = platBattery(&ch);
    std::string pct = std::to_string(std::max(0, bat)) + "%";
    float cw = textW(clk, 15, 1), dw = textW(dt, 15, 1), pw = textW(pct, 15, 1);
    float sw = 14 + 22 + 12 + 2 + 12 + cw + 22 + dw + (bat >= 0 ? 22 + pw + 7 + 26 : 0) + 18, sx2 = 1256 - sw;
    bool spin = gRefreshT >= 0;
    pill(sx2, 16, sw, 46);
    // refresh lives in the status pill, w its ZL chip sitting on the edge like the dock's L/R
    if (spin) rrect(sx2 + 6, 22, 38, 34, 15, hexc(0xf3f0ff));
    refreshIcon(sx2 + 25, 39, 7.5f, spin ? (gT - gRefreshT) * 9 : 0, hexc(spin ? 0x7c3aed : INK));
    keyChip("ZL", sx2 + 14, 10);
    addHit(sx2, 10, 50, 52, [] { appPress(B_ZL); });
    float x = sx2 + 14 + 22 + 12;
    rrect(x, 30, 2, 18, 1, hexc(0xd3d9e1)); x += 14;
    text(clk, 15, 1, x, 39 - lineH(15, 1) * .5f, hexc(INK)); x += cw + 10;
    rrect(x, 30, 2, 18, 1, hexc(0xd3d9e1)); x += 12;
    text(dt, 15, 1, x, 39 - lineH(15, 1) * .5f, hexc(INK)); x += dw + 10;
    if (bat >= 0) {
        rrect(x, 30, 2, 18, 1, hexc(0xd3d9e1)); x += 12;
        text(pct, 15, 1, x, 39 - lineH(15, 1) * .5f, hexc(INK)); x += pw + 7;
        rring(x, 32, 22, 13, 3.5f, 2, hexc(INK));
        rrect(x + 22, 36, 2.5f, 5, 1, hexc(INK));
        Col fc = bat <= 15 ? hexc(0xef4444) : ch ? hexc(0x22c55e) : hexc(INK);
        rrect(x + 3.5f, 35.5f, 15 * clampf(bat / 100.f, .08f, 1), 6, 1.5f, fc);
    }
}

static Anim gDockW, gDockX, gLayA, gLayX, gLift[5];
static float gPopT = 10;
static bool gDockInit = false;
static const char* VICON[5] = {"home", "rank", "rec", "cal", "face"};

// the little gradient bar stretches while it travels (like a lil worm) then snaps back. the pill also
// eases its width when the list/grid toggles pop in on overview, so nothing teleports
static void drawBottom(float dt) {
    if (S.det) return;
    bool lay = S.view == 0;
    const float bw = 50;
    float target = 40 + 5 * bw + (lay ? 20 + 2 * bw : 0) + 40;
    if (!gDockInit) { gDockInit = true; gDockW.set(target); gDockX.set((float)S.view); gLayA.set(lay); gLayX.set(S.grid); for (int i = 0; i < 5; i++) gLift[i].set(S.view == i); }
    gDockW.t = target; gDockW.step(dt, 13);
    gDockX.t = (float)S.view; gDockX.step(dt, 12);
    gLayA.t = lay ? 1.f : 0.f; gLayA.step(dt, 14);
    gLayX.t = S.grid ? 1.f : 0.f; gLayX.step(dt, 14);
    gPopT += dt;

    float w = gDockW.v, x0 = 640 - w / 2;
    pill(x0, 638, w, 64);
    keyChip("L", x0 + 12, 632);
    keyChip("R", x0 + w - 34, 632);
    float x = x0 + 40;
    for (int i = 0; i < 5; i++) {
        bool on = S.view == i;
        gLift[i].t = on ? 1.f : 0.f;
        gLift[i].step(dt, 16);
        float pop = on && gPopT < .32f ? std::sin(3.14159f * gPopT / .32f) * .16f : 0;
        float s = 34 * (1 + pop), bx = x + i * bw;
        icon(VICON[i], bx + 8 - (s - 34) / 2, 646 - gLift[i].v * 3 - (s - 34) / 2, s);
        addHit(bx, 640, bw, 60, [i] { setView(i); });
    }
    float stretch = std::min(1.5f, std::fabs(gDockX.t - gDockX.v)), iw = bw - 24 + stretch * bw * .5f;
    float icx = x + gDockX.v * bw + bw / 2;
    rgrad(icx - iw / 2, 692, iw, 4, 2, hexc(0xc084fc), hexc(0x22d3ee), 2);

    if (gLayA.v > .01f) {
        float sa = gAlpha;
        gAlpha *= gLayA.v;
        float sx = x + 5 * bw + 10;
        rrect(sx - 1, 655, 2, 30, 1, hexc(0xd3d9e1));
        const char* L[2] = {"list", "grid"};
        for (int i = 0; i < 2; i++) {
            bool on = S.grid == (i == 1);
            float bx = sx + 10 + i * bw;
            icon(L[i], bx + 10, 650 - (on ? 1 : 0), 30, on ? 1 : .6f);
            if (lay) addHit(bx, 640, bw, 60, [i] { if (S.grid != (i == 1)) { S.grid = i == 1; savePrefs(); ovReset(); toast(S.grid ? "Grid view" : "List view"); } });
        }
        float lcx = sx + 10 + gLayX.v * bw + bw / 2;
        rgrad(lcx - (bw - 24) / 2, 692, bw - 24, 4, 2, hexc(0xc084fc), hexc(0x22d3ee), 2);
        gAlpha = sa;
    }
    {
        // now playing pill sits in the middle of the gap between the dock and the right hints, so it rides along when the dock resizes
        float mw = 0;
        for (auto& it : viewHints(true)) mw = std::max(mw, 27 + textW(it.second, 14, 1));
        float dockR = x0 + w, hintL = 1252 - (mw + 32);
        float mx = clampf((dockR + hintL) / 2 - MINI_W / 2, dockR + 12, hintL - 12 - MINI_W);
        musicMini(mx, 670 - MINI_H / 2);
    }
    for (int side = 0; side < 2; side++) {
        auto items = viewHints(side == 1);
        float mw = 0;
        for (auto& it : items) mw = std::max(mw, 27 + textW(it.second, 14, 1));
        float hw = mw + 32, hx = side ? 1252 - hw : 28, hh = 16 + items.size() * 21 + (items.size() - 1) * 4;
        hh = std::max(64.f, hh);
        pill(hx, 702 - hh, hw, hh);
        float y = 702 - hh + (hh - (items.size() * 21 + (items.size() - 1) * 4)) / 2;
        for (auto& it : items) {
            hintItem(it.first, it.second, hx + 16, y, hexc(INK));
            std::string k = it.first;
            addHit(hx, y - 2, hw, 25, [k] {
                static const std::map<std::string, int> m = {{"A", B_A}, {"B", B_B}, {"X", B_X}, {"Y", B_Y}, {"+", B_PLUS}, {"−", B_MINUS}};
                auto f = m.find(k);
                if (f != m.end()) appPress(f->second);
            });
            y += 25;
        }
    }
}

static void drawToast() {
    float a = gT - gToastT;
    if (a > 2.2f || gToast.empty()) return;
    float k = a < .25f ? easeOut(a / .25f) : a > 1.9f ? 1 - (a - 1.9f) / .3f : 1;
    float w = textW(gToast, 15, 1) + 44, y = (musicBarOpen() ? 496 : 584) + (1 - k) * 10;
    float sa = gAlpha;
    gAlpha *= clampf(k, 0, 1);
    pill(640 - w / 2, y, w, 40, 20);
    text(gToast, 15, 1, 640, y + 20 - lineH(15, 1) * .5f, hexc(INK), 1);
    gAlpha = sa;
}

// ================================================================== boot + bye
static std::atomic<bool> gLoaded(false);
static std::atomic<float> gProgress(0.f);
static std::vector<RawUser> gRaw;
static float gBootT = 0, gBootOut = -1;

static void drawLogo(float cx, float cy, float s, float a, float t) {
    float k = easeOut(t / .7f), S2 = s * 1.1667f;
    img(asset("img/logo.png"), cx - S2 / 2, cy - S2 / 2 - (1 - k) * 30, S2, S2, a * clampf(t / .35f, 0, 1));
}

static void drawBoot(float dt) {
    gBootT += dt;
    // 1.4s minimum so the logo actually gets its moment instead of flashing for 2 frames on a fast load
    if (gLoaded && gBootT > 1.4f && gBootOut < 0) {
        buildUsers(gRaw);
        gRaw.clear();
        musicInit();
        platUpdateCheck("Jideeh1/NX-Activity-Log", APP_VERSION_STR);
        gBootOut = 0;
        S.boot = false;
        ovReset();
        setView(0);
    }
    float wipe = 0;
    if (gBootOut >= 0) { gBootOut += dt; wipe = easeOut(clampf((gBootOut - .1f) / .6f, 0, 1)); if (gBootOut > .8f) { gBootOut = 99; return; } }
    float h = 720 * (1 - wipe);
    clip(0, 0, 1280, h);
    rgrad(0, 0, 1280, 720, 0, hexc(0xf6f0ff), hexc(0xe3f6ff), 1);
    float lift = wipe * 40;
    drawLogo(640, 340 - lift, 210, 1 - wipe, gBootT);
    if (!gLoaded || gBootT < 1.4f)
        for (int i = 0; i < 3; i++) {
            float p = .5f + .5f * std::sin(gT * 5 - i * .8f);
            circle(622 + i * 18, 500, 4 + p * 1.5f, withA(hexc(0xa78bfa), .35f + p * .5f));
        }
    noclip();
}

static float gByeT = -1;
static void drawBye(float dt) {
    if (!S.bye) return;
    if (gByeT < 0) gByeT = 0;
    gByeT += dt;
    float k = easeOut(gByeT / .4f);
    rrect(0, 0, 1280, 720, 0, withA(hexc(0xf6f7fb), .97f * k));
    float sa = gAlpha;
    gAlpha = k;
    text(EMO.at("bye"), 44, 1, 640, 270, hexc(INK), 1);
    text("See you next session!", 30, 1, 640, 350, hexc(INK), 1);
    gAlpha = sa;
    if (gByeT > 1.3f) quitApp();
}

// ================================================================== views + transitions
static Anim gViewIn;
static int gPrevView = -1, gSlideDir = 1;
static float gSlideT = 1;
static bool gWantBlur = false;
void requestBlur() { gWantBlur = true; }

void setView(int v) {
    int nv = (v + 5) % 5;
    if (!S.boot && nv != S.view) {
        gPrevView = S.view;
        gSlideDir = v > S.view ? 1 : -1;
        gSlideT = 0;
        gPopT = 0;
    } else {
        gPrevView = -1;
        gViewIn.set(0);
        gViewIn.t = 1;
    }
    S.view = nv;
    if (S.view == 0) ovReset();
}

static void drawView(float dt) {
    switch (S.view) {
        case 0: ovDraw(dt); break;
        case 1: rkDraw(dt); break;
        case 2: recDraw(dt); break;
        case 3: calDraw(dt); break;
        default: abDraw(dt); break;
    }
}

// old page slides + fades out one way while the new one slides in from the other side. both get drawn
// for those ~0.3s; the old one's taps get thrown away so u cant click a ghost
static void drawViews(float dt) {
    const float BX = 31, BY = 81, BW = 1218, BH = 540, D = 110;
    float sa = gAlpha;
    if (gPrevView >= 0 && gSlideT < 1) {
        gSlideT = std::min(1.f, gSlideT + dt / .34f);
        float e = easeOut(gSlideT);
        int cur = S.view;
        size_t h0 = gHits.size();
        S.view = gPrevView;
        gAlpha = clampf(1 - e * 1.5f, 0, 1);
        if (gAlpha > 0) { slideBegin(-gSlideDir * e * D, BX, BY, BW, BH); drawView(0); slideEnd(); }
        dropHitsFrom(h0);
        S.view = cur;
        gAlpha = clampf(e * 1.25f, 0, 1);
        slideBegin(gSlideDir * (1 - e) * D, BX, BY, BW, BH);
        drawView(dt);
        slideEnd();
    } else {
        gPrevView = -1;
        gViewIn.step(dt, 9);
        gAlpha = clampf(gViewIn.v * 1.4f, 0, 1);
        drawView(dt);
    }
    gAlpha = sa;
}

std::vector<std::pair<std::string, std::string>> viewHints(bool right) {
    if (S.view == 0) return right ? decltype(viewHints(true)){{"A", "Open"}, {"+", "Exit"}} : decltype(viewHints(true)){{"Y", S.grid ? "List view" : "Grid view"}, {"−", "Switch user"}};
    if (S.view == 1) return right ? decltype(viewHints(true)){{"A", "Open"}, {"X", "Export"}} : decltype(viewHints(true)){{"◀▶", "Period"}, {"Y", "Sort"}};
    if (S.view == 2) return right ? decltype(viewHints(true)){{"X", "Export"}, {"+", "Exit"}} : decltype(viewHints(true)){{"◀▶", "Move"}, {"Y", "Days, months, years"}};
    if (S.view == 3) {
        if (right) return {{"X", "Export"}, {"+", "Exit"}};
        if (S.cs == 1) return {{"◀▶", S.rz == 0 ? "Month" : "Day"}, {"▲▼", "Zoom"}};
        return {{"✥", "Move"}, {"Y", "Change view"}};
    }
    return right ? decltype(viewHints(true)){{"A", "Show QR"}, {"+", "Exit"}} : decltype(viewHints(true)){{"✥", "Choose link"}, {"−", "Switch user"}};
}

// ================================================================== input
static void pressInner(int b) {
    if (S.bye || S.launching) return;
    if (updPress(b)) return;
    if (musicPress(b)) return;
    if (S.pick) return pickPress(b);
    if (S.det) return detPress(b);
    if (b == B_ZL) return refreshData();
    if (b == B_L) return setView(S.view - 1);
    if (b == B_R) return setView(S.view + 1);
    if (b == B_MINUS) return openPick();
    if (b == B_PLUS) { S.bye = true; return; }
    if (b == B_X && S.view != 4) return exportCsv();
    switch (S.view) {
        case 0: ovPress(b); break;
        case 1: rkPress(b); break;
        case 2: recPress(b); break;
        case 3: calPress(b); break;
        default: abPress(b); break;
    }
}

void appPress(int b) {
    if (S.boot) return;
    if (gInTap) return pressInner(b);
    auto before = uiSig();
    gSfxDone = false;
    pressInner(b);
    if (gSfxDone || uiSig() == before) return;
    bool move = (b >= B_LEFT && b <= B_DOWN) || b == B_L || b == B_R || b == B_ZL;
    platSfx(move ? SFX_HOVER : SFX_SELECT);
}

// ================================================================== refresh
// ZL = reread every game's play time. the pdm read is slow-ish so it runs on a thread, the spin is so u know it heard u
float gRefreshT = -1;
static std::thread gRefreshTh;
static std::atomic<bool> gRefreshDone(false);
static std::vector<RawUser> gRefreshRaw;

void refreshData() {
    if (gRefreshT >= 0 || S.boot) return;
    gRefreshT = gT;
    gRefreshDone = false;
    gRefreshTh = std::thread([] {
        gRefreshRaw = platLoadUsers([](float) {});
        gRefreshDone = true;
    });
}

static void refreshTick() {
    if (gRefreshT < 0 || !gRefreshDone || gT - gRefreshT < .8f) return;
    if (gRefreshTh.joinable()) gRefreshTh.join();
    gRefreshT = -1;
    if (gRefreshRaw.empty()) { toast("Couldn't read play times " + EMO.at("none")); return; }
    u64v keepId = S.det ? U().games[detGame()].id : 0;
    int keepUi = gUi, keepOf = S.of;
    // old textures out first. icons r shared between users so collect them once, no double free pls
    std::set<SDL_Texture*> dead;
    for (auto& u : gUsers) {
        if (u.avatar) dead.insert(u.avatar);
        for (auto& g : u.games) if (g.icon) dead.insert(g.icon);
    }
    albForget();
    gUsers.clear();
    buildUsers(gRefreshRaw);
    gRefreshRaw.clear();
    for (SDL_Texture* t : dead) SDL_DestroyTexture(t);
    gUi = std::min(keepUi, (int)gUsers.size() - 1);
    gDataGen++;
    ovReset();
    S.of = keepOf;
    if (S.det && keepId) {
        int gi = -1;
        for (int i = 0; i < (int)U().games.size(); i++) if (U().games[i].id == keepId) gi = i;
        if (gi >= 0) detRebind(gi); else closeDet();
    }
    toast("Play times refreshed " + EMO.at("yay"));
}

// ================================================================== right stick
// calendar: month view flips months, year ring flips years, time of day goes week by week. hold it n it keeps going.
// top games + the grid scroll smooth, list overview flips pages, everywhere else it's just a held d-pad
static float gRsX = 0, gRsY = 0, gRsHold = 0;
static int gRsDir = 0, gRsFlip = 0;

static bool overlayUp() { return S.boot || S.det || S.pick || musicBarOpen() || musicListOpen() || updOpen() || S.bye || S.launching; }
static float deadz(float v) { return std::fabs(v) < .25f ? 0 : (v - (v > 0 ? .25f : -.25f)) / .75f; }

static void calStick(float dt) {
    float v = std::fabs(gRsX) >= std::fabs(gRsY) ? gRsX : -gRsY;
    int d = std::fabs(v) > .5f ? (v > 0 ? 1 : -1) : 0;
    if (!d) { gRsDir = 0; return; }
    if (d != gRsDir) { gRsDir = d; gRsHold = .45f; }
    else { gRsHold -= dt; if (gRsHold > 0) return; gRsHold = .22f; }
    auto before = uiSig();
    if (S.cs == 2) S.cd = std::max(0, std::min(S.cd + 7 * d, (int)U().days.size() - 1));
    else calShiftMonth(S.cs == 1 && S.rz == 0 ? 12 * d : d);
    if (uiSig() != before) platSfx(SFX_SELECT);
}

static void anyStick(float dt) {
    if (S.boot || S.bye || S.launching) { gRsDir = 0; return; }
    bool h = std::fabs(gRsX) >= std::fabs(gRsY);
    float v = h ? gRsX : gRsY;
    int d = std::fabs(v) > .5f ? (v > 0 ? 1 : -1) : 0;
    int key = !d ? 0 : h ? (d > 0 ? B_RIGHT : B_LEFT) : (d > 0 ? B_DOWN : B_UP);
    if (!key) { gRsDir = 0; return; }
    if (key != gRsDir) { gRsDir = key; gRsHold = .32f; }
    else { gRsHold -= dt; if (gRsHold > 0) return; gRsHold = .11f; }
    appPress(key);
}

static void stickTick(float dt) {
    bool free = !overlayUp() && gPrevView < 0;
    if (free && S.view == 3) { calStick(dt); gRsFlip = 0; return; }
    if (free && S.view == 1) {
        // top games: stick scrolls the list, doesnt touch the pick
        gRsDir = 0;
        float y = deadz(gRsY);
        if (y) rkScrollBy(-y * 900 * dt);
        return;
    }
    if (!free || S.view != 0 || !ovHasItems()) { gRsFlip = 0; anyStick(dt); return; }
    gRsDir = 0;
    if (S.grid) { float y = deadz(gRsY); if (y) ovScrollBy(-y * 900 * dt); gRsFlip = 0; return; }
    float x = std::fabs(gRsX) >= std::fabs(gRsY) ? gRsX : gRsY;
    int d = std::fabs(x) > .5f ? (x > 0 ? 1 : -1) : 0;
    if (d && d != gRsFlip) ovPage(d);
    gRsFlip = d;
}

void appTap(float x, float y) {
    if (S.boot) return;
    for (int i = (int)gHits.size() - 1; i >= (int)gHitFloor; i--) {
        Hit& h = gHits[i];
        if (x >= h.x && y >= h.y && x < h.x + h.w && y < h.y + h.h) {
            auto fn = h.fn;
            auto before = uiSig();
            gSfxDone = false;
            gInTap = true;
            fn();
            gInTap = false;
            if (!gSfxDone && uiSig() != before) platSfx(SFX_SELECT);
            return;
        }
    }
}

// ================================================================== frame
static void drawScene(float dt, size_t* viewHits) {
    drawBg(dt);
    shadow(30, 80, 1220, 542, 27, 24, 8, .07f);
    rrect(30, 80, 1220, 542, 27, withA(WHITE, .5f));
    rring(30, 80, 1220, 542, 27, 3, withA(WHITE, .95f));
    drawViews(dt);
    if (viewHits) *viewHits = gHits.size();
    detDraw(dt);
    drawTop();
    drawBottom(dt);
}

static void drawFrame(float dt) {
    gT += dt;
    gHits.clear();
    gHitFloor = 0;
    gTitleW.step(dt, 14);
    musicTick(dt);
    refreshTick();
    if (S.boot && gBootOut < 0) { drawBg(dt); drawBoot(dt); return; }
    if (gUsers.empty()) { drawBg(dt); drawBoot(dt); return; }

    if (gWantBlur) {
        gWantBlur = false;
        gBlurTex = blurCapture([] { drawScene(0, nullptr); });
        gHits.clear();
    }
    size_t viewHits = 0;
    drawScene(dt, &viewHits);
    // overlays eat taps: stuff hiding under the sheet or the picker shouldn't be clickable thru it
    if (S.det) gHitFloor = viewHits;
    if (musicBarOpen()) gHitFloor = gHits.size();
    musicBarDraw(dt);
    if (musicListOpen()) gHitFloor = gHits.size();
    musicListDraw(dt);
    if (S.hist) gHitFloor = gHits.size();
    histDraw(dt);
    if (S.alb) gHitFloor = gHits.size();
    albDraw(dt);
    if (S.pick) gHitFloor = gHits.size();
    pickDraw(dt);
    if (updOpen()) gHitFloor = gHits.size();
    updDraw(dt);
    launchDraw(dt);
    drawToast();
    drawBye(dt);
    if (gBootOut >= 0 && gBootOut < 50) drawBoot(dt);
}

int main(int argc, char** argv) {
    if (argc > 0) platSetSelfPath(argv[0]);
    if (!platInit()) {
        platExit();
        return 0;
    }
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK);
    TTF_Init();
    IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
#ifdef __SWITCH__
    SDL_Window* win = SDL_CreateWindow("Activity Log", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1280, 720, SDL_WINDOW_SHOWN);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    for (int i = 0; i < SDL_NumJoysticks() && i < 2; i++) SDL_JoystickOpen(i);
#else
    SDL_Surface* screen = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* ren = SDL_CreateSoftwareRenderer(screen);
#endif
    gfxInit(ren);
    platSfxInit();

    std::thread loader([] {
        gRaw = platLoadUsers([](float p) { gProgress = p; });
        gLoaded = true;
    });

    Uint32 last = SDL_GetTicks();
    int held = -1;
    float heldT = 0, rep = 0;
    int axisDir = -1;
    float tdx = 0, tdy = 0;
#ifndef __SWITCH__
    int frame = 0;
#endif
    while (!gQuit && platRunning()) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) gQuit = true;
            else if (e.type == SDL_JOYBUTTONDOWN) {
                int b = e.jbutton.button;
                appPress(b);
                if (b >= B_LEFT && b <= B_DOWN) { held = b; heldT = 0; rep = 0; }
            } else if (e.type == SDL_JOYBUTTONUP) {
                if (e.jbutton.button == held) held = -1;
            } else if (e.type == SDL_JOYAXISMOTION && (e.jaxis.axis == 2 || e.jaxis.axis == 3)) {
                float v = e.jaxis.value / 32767.f;
                if (e.jaxis.axis == 2) gRsX = v; else gRsY = v;
            } else if (e.type == SDL_JOYAXISMOTION && e.jaxis.axis < 2) {
                int v = e.jaxis.value, d = -1;
                if (e.jaxis.axis == 0) d = v < -16000 ? B_LEFT : v > 16000 ? B_RIGHT : -1;
                else d = v < -16000 ? B_UP : v > 16000 ? B_DOWN : -1;
                if (d != axisDir) {
                    if (d >= 0) { appPress(d); held = d; heldT = 0; rep = 0; }
                    else if (held == axisDir) held = -1;
                    axisDir = d;
                }
            } else if (e.type == SDL_FINGERDOWN) {
                tdx = e.tfinger.x; tdy = e.tfinger.y;
            } else if (e.type == SDL_FINGERUP) {
                if (std::fabs(e.tfinger.x - tdx) < .02f && std::fabs(e.tfinger.y - tdy) < .03f) appTap(e.tfinger.x * 1280, e.tfinger.y * 720);
            } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                int k = e.key.keysym.sym, b = -1;
                if (k == SDLK_LEFT) b = B_LEFT; else if (k == SDLK_RIGHT) b = B_RIGHT; else if (k == SDLK_UP) b = B_UP; else if (k == SDLK_DOWN) b = B_DOWN;
                else if (k == SDLK_RETURN || k == 'a') b = B_A; else if (k == SDLK_ESCAPE || k == 'b') b = B_B;
                else if (k == 'x') b = B_X; else if (k == 'y') b = B_Y; else if (k == 'q') b = B_L; else if (k == 'e') b = B_R;
                else if (k == '-') b = B_MINUS; else if (k == '=') b = B_PLUS; else if (k == 'r') b = B_ZL; else if (k == 'z') b = B_ZR;
                if (b >= 0) appPress(b);
            }
        }
        Uint32 now = SDL_GetTicks();
        float dt = std::min(.05f, (now - last) / 1000.f);
        last = now;
#ifndef __SWITCH__
        dt = 1 / 60.f;
#endif
        // hold a direction = wait a beat then auto repeat, like every menu ever
        if (held >= 0) {
            heldT += dt;
            if (heldT > .38f) { rep += dt; while (rep > .09f) { rep -= .09f; appPress(held); } }
        }
        if (!S.boot) stickTick(dt);
        drawFrame(dt);
        gfxFrameEnd();
#ifndef __SWITCH__
        if (!deskStep(ren, frame++)) break;
#endif
        SDL_RenderPresent(ren);
    }
    loader.join();
    if (gRefreshTh.joinable()) gRefreshTh.join();
    platSfxExit();
    SDL_DestroyRenderer(ren);
#ifdef __SWITCH__
    SDL_DestroyWindow(win);
#endif
    platFontsExit();
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
    platExit();
    return 0;
}
