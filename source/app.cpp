#include "app.h"

#include <SDL_image.h>
#include <SDL_ttf.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <sstream>
#include <thread>

std::vector<User> gUsers;
int gUi = 0;
i64 gToday = 0;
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

static const char* MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* MONL[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char* WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// gmtime on purpose, wag gawing localtime. every timestamp in here already has the console's offset added, so "utc" here = local
struct tm tmL(i64 l) { time_t t = (time_t)l; struct tm r; gmtime_r(&t, &r); return r; }
i64 dayStart(i64 l) { return (l >= 0 ? l / 86400 : (l - 86399) / 86400) * 86400; }
int dayIndex(i64 l) {
    if (U().days.empty()) return -1;
    return (int)((dayStart(l) - U().days[0].t) / 86400);
}
i64 dateL(int y, int m, int d) {
    y += (m - 1) / 12;
    m = (m - 1) % 12 + 1;
    if (m < 1) { m += 12; y--; }
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (era * 146097 + (i64)doe - 719468) * 86400;
}
std::string firstChar(const std::string& s) {
    size_t n = s.empty() ? 0 : 1;
    while (n < s.size() && ((unsigned char)s[n] & 0xC0) == 0x80) n++;
    return s.substr(0, n);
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
    if (!l) return "–";
    long d = (long)((gToday - dayStart(l)) / 86400);
    if (d < 0) return dShort(l);
    if (d < 1) return "today";
    if (d < 2) return "yesterday";
    if (d < 60) return std::to_string(d) + " days ago";
    if (d < 365) return std::to_string(d / 30) + " months ago";
    return std::to_string(d / 365) + (d < 730 ? " year ago" : " years ago");
}
float easeOut(float t) { t = clampf(t, 0, 1); return 1 - (1 - t) * (1 - t) * (1 - t); }
float easeSoft(float t) { t = clampf(t, 0, 1); return 1 - (1 - t) * (1 - t); }
float easeBox(float u) {
    if (u <= 0 || u >= 1) return clampf(u, 0, 1);
    float a = 0, b = 1, s = u;
    for (int k = 0; k < 14; k++) { (.6f * (1 - s) * s + s * s * s < u ? a : b) = s; s = (a + b) / 2; }
    return 2.4f * (1 - s) * (1 - s) * s + 3 * (1 - s) * s * s + s * s * s;
}
float ramp(float v, float to, float by) { return v < to ? std::min(to, v + by) : std::max(to, v - by); }
float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

i64 perStart(int p, int back) {
    struct tm t = tmL(gToday);
    if (p == 0) return gToday - (i64)back * 86400;
    if (p == 1) return gToday - ((t.tm_wday + 6) % 7 + 7LL * back) * 86400;
    if (p == 2) return dateL(t.tm_year + 1900, t.tm_mon + 1 - back, 1);
    if (p == 3) return dateL(t.tm_year + 1900 - back, 1, 1);
    return 0;
}
int perBack(int p, i64 day) {
    struct tm a = tmL(gToday), b = tmL(day);
    if (p == 0) return (int)((gToday - dayStart(day)) / 86400);
    if (p == 1) return (int)((perStart(1) - dayStart(day) + 6 * 86400) / (7 * 86400));
    if (p == 2) return (a.tm_year - b.tm_year) * 12 + a.tm_mon - b.tm_mon;
    if (p == 3) return a.tm_year - b.tm_year;
    return 0;
}
int perOldest(int p) {
    static int gen = -1, user = -1;
    static i64 first = 0;
    if (gen != gDataGen || user != gUi || first > gToday) {
        gen = gDataGen; user = gUi;
        first = gToday;
        for (auto& d : U().days) if (d.tot) { first = d.t; break; }
    }
    return std::max(0, perBack(p, first));
}
std::vector<PerStat> perStats(int p, int back) {
    std::vector<PerStat> out;
    User& u = U();
    if (p == 4) {
        for (int i = 0; i < (int)u.games.size(); i++)
            out.push_back(PerStat{i, u.games[i].mins, (int)u.games[i].launches, u.games[i].last, u.games[i].first});
        return out;
    }
    std::map<int, PerStat> m;
    int s = std::max(0, dayIndex(perStart(p, back))), e = std::min((int)u.days.size(), dayIndex(perStart(p, back - 1)));
    for (int i = s; i < e; i++)
        for (auto& kv : u.days[i].per) {
            int n = 0, end = 1;
            for (auto& sp : u.days[i].spans) if (sp.game == kv.first) { n++; end = std::max(end, sp.b); }
            PerStat& x = m.emplace(kv.first, PerStat{kv.first, 0, 0, 0, u.games[kv.first].first}).first->second;
            x.mins += kv.second;
            x.cnt += p == 0 ? n : 1;
            x.last = u.days[i].t + end * 60 - 1;
        }
    for (auto& kv : m) out.push_back(kv.second);
    return out;
}
// the log cuts everybody at midnight, this glues it back. puyat is still one session
Whole wholeSpan(const User& u, int gi, int i, const Span& s) {
    const std::vector<Day>& ds = u.days;
    Whole w{ds[i].t + s.a * 60, ds[i].t + s.b * 60, s.m};
    const Span* q = &s;
    for (int d = i - 1, gap = s.a; d >= 0 && q; d--) {
        q = nullptr;
        for (auto& e : ds[d].spans) if (e.game == gi && gap + 1440 - e.b <= 10) q = &e;
        if (q) { w.a = ds[d].t + q->a * 60; w.m += q->m; gap = q->a; }
    }
    q = &s;
    for (int d = i + 1, gap = 1440 - s.b; d < (int)ds.size() && q; d++) {
        q = nullptr;
        for (auto& e : ds[d].spans) if (!q && e.game == gi && gap + e.a <= 10) q = &e;
        if (q) { w.b = ds[d].t + q->b * 60; w.m += q->m; gap = 1440 - q->b; }
    }
    return w;
}
Moment momentOf(const User& u, int gi, i64 t) {
    static std::vector<int> left;
    static const User* who = nullptr;
    static int gen = -1, game = -1;
    const std::vector<Day>& ds = u.days;
    const int n = (int)ds.size(), mins = u.games[gi].mins;
    Moment o;
    o.sofar = mins;
    if (!n) return o;
    const int at = (int)std::max<i64>(-2, std::min<i64>(n + 1, (dayStart(t) - ds[0].t) / 86400)), i0 = std::max(0, at - 1), i1 = std::min(n - 1, at + 1);
    i64 far = 121;
    for (int i = i0; i <= i1; i++)
        for (auto& s : ds[i].spans) {
            i64 d = std::max({ds[i].t + s.a * 60 - t, t - ds[i].t - s.b * 60, (i64)0});
            if (s.game != gi || d >= far) continue;
            far = d;
            Whole w = wholeSpan(u, gi, i, s);
            o.known = true;
            o.a = w.a; o.b = w.b; o.played = w.m;
        }
    if (!o.known) return o;
    if (who != &u || gen != gDataGen || game != gi || (int)left.size() != n + 1) {
        who = &u; gen = gDataGen; game = gi;
        left.assign(n + 1, 0);
        for (int i = n - 1; i >= 0; i--) { auto f = ds[i].per.find(gi); left[i] = left[i + 1] + (f != ds[i].per.end() ? f->second : 0); }
    }
    float after = (float)left[i1 + 1];
    for (int i = i0; i <= i1; i++)
        for (auto& s : ds[i].spans) if (s.game == gi) after += s.m * std::max(0.f, s.b - std::max((float)s.a, (t - ds[i].t) / 60.f)) / (s.b - s.a);
    int in = std::min(o.played, std::max(0, (int)std::lround((t - o.a) / 60.f)));
    o.sofar = std::min(mins, std::max(in, (int)std::lround(mins - after)));
    return o;
}

int rankOf(int gi) { return gi + 1; }
int weekRankOf(int gi) {
    static int cacheGen = -1, cacheUser = -1;
    static std::vector<int> rank;
    if (cacheGen != gDataGen || cacheUser != gUi) {
        cacheGen = gDataGen; cacheUser = gUi;
        auto w = perStats(1);
        std::stable_sort(w.begin(), w.end(), [](const PerStat& a, const PerStat& b) { return a.mins > b.mins; });
        rank.assign(U().games.size(), 0);
        for (size_t i = 0; i < w.size(); i++) rank[w[i].g] = (int)i + 1;
    }
    return gi >= 0 && gi < (int)rank.size() ? rank[gi] : 0;
}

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

struct Hit { float x, y, w, h, slide; std::function<void()> fn; int grab; };
static std::vector<Hit> gHits;
static size_t gHitFloor = 0;
float gTapX = 0, gTapY = 0;
// only the part u can really see is tappable. a row scrolled halfway out used to eat taps meant for whatever's above it
void addHit(float x, float y, float w, float h, std::function<void()> fn, int grab) {
    SDL_FRect c = clipBox();
    SDL_Rect vp;
    SDL_RenderGetViewport(gR, &vp);
    float x1 = std::min(x + w, c.x + c.w), y1 = std::min(y + h, c.y + c.h);
    x = std::max(x, c.x); y = std::max(y, c.y);
    if (x1 > x && y1 > y) gHits.push_back(Hit{x + vp.x, y + vp.y, x1 - x, y1 - y, (float)vp.x, fn, grab});
}
static void dropHitsFrom(size_t n) { if (gHits.size() > n) gHits.erase(gHits.begin() + n, gHits.end()); }

static std::string gToast;
static float gToastT = -10, gToastFor = 2.2f;
void toast(const std::string& m, float secs) { gToast = m; gToastT = gT; gToastFor = secs; }

static std::string gTitle, gSub;
void setTitle(const std::string& t, const std::string& s) { gTitle = t; gSub = s; }
void setAcc(Col c) { gAccT = c; }

static const Uint32 PAL[10] = {0xff6b4a, 0x2fd4a7, 0xffc53d, 0x8b7bff, 0xff5fa8, 0x3db8ff, 0x9be22d, 0xff9440, 0xc084fc, 0xf87171};
static const Uint32 UPAL[6] = {0x8b5cf6, 0x2fd4a7, 0xff8a3d, 0x3db8ff, 0xff5fa8, 0x9be22d};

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

// names n icons stay in here kasi digging up 200 of em again was the slow part of a refresh. Games only borrow the icon, so dont destroy it there
struct Known { std::string name; bool named = false; SDL_Texture* icon = nullptr; Col col{140, 120, 255, 255}; };
static std::map<u64v, Known> gKnown;
static std::set<u64v> knownIds() {
    std::set<u64v> s;
    for (auto& k : gKnown) if (k.second.named) s.insert(k.first);
    return s;
}

i64 nowL() { i64 t = platNow(); return t + platUtcOffset(t); }
static i64 toLocal(i64 utc) { return utc ? utc + platUtcOffset(utc) : 0; }

static void buildDays(User& u, const std::vector<Session>& ss) {
    // all[]: a n b = local timestamps, secs = the hour that got skipped or done twice when the clocks changed. parts[]: seconds since that day's midnight. same struct, sorry na
    struct Part { int game; i64 a, b, secs, utc; };
    std::map<u64v, int> gi;
    for (size_t i = 0; i < u.games.size(); i++) gi[u.games[i].id] = (int)i;
    std::vector<Part> all;
    for (auto& s : ss) {
        auto f = gi.find(s.app);
        if (f == gi.end() || s.end <= s.start) continue;
        i64 a = toLocal(s.start), b = std::max(a + 1, toLocal(s.end));
        all.push_back(Part{f->second, a, b, s.end - s.start - (b - a), s.start});
    }
    std::stable_sort(all.begin(), all.end(), [](const Part& x, const Part& y) { return x.a < y.a; });

    i64 first = gToday - 364LL * 86400;
    if (!all.empty()) first = std::min(first, dayStart(all[0].a));
    int n = (int)((gToday - first) / 86400) + 1;
    u.days.resize(n);
    for (int i = 0; i < n; i++) u.days[i].t = first + (i64)i * 86400;

    std::vector<std::vector<Part>> parts(n);
    for (auto& p : all) {
        i64 a = p.a;
        while (a < p.b) {
            i64 d0 = dayStart(a), e = std::min(p.b, d0 + 86400), secs = e - a, u = p.utc + e - p.a;
            if (p.secs && (e == p.b || toLocal(u - 1) >= e || toLocal(u) < e)) { secs += p.secs; p.secs = 0; }   // some places change it at midnight, kaya two looks
            int di = (int)((d0 - first) / 86400);
            if (di >= 0 && di < n) {
                auto& l = parts[di];
                // back in the same game within 10 mins = still the same session, checking ur messages isnt a new one
                if (!l.empty() && l.back().game == p.game && a - d0 - l.back().b <= 600) { l.back().b = std::max(l.back().b, e - d0); l.back().secs += secs; }
                else l.push_back(Part{p.game, a - d0, e - d0, secs, 0});
            }
            a = e;
        }
    }

    // minutes come off a running total, so leftover seconds roll into the next day instead of vanishing. any range = a minute off per game, tops
    std::vector<i64> sum(u.games.size(), 0), given(u.games.size(), 0);
    for (int i = 0; i < n; i++) {
        Day& d = u.days[i];
        std::map<int, i64> best;
        for (auto& p : parts[i]) { sum[p.game] += p.secs; best[p.game] = std::max(best[p.game], p.secs); }
        for (auto& kv : best) {
            int m = (int)(sum[kv.first] / 60 - given[kv.first]);
            if (m <= 0) continue;
            given[kv.first] += m;
            d.per[kv.first] = m;
            d.tot += m;
        }
        // under a minute doesnt count as a session, except a game's longest one. otherwise the day goes "1m played, 0 sessions"
        for (auto& p : parts[i]) {
            i64& b = best[p.game];
            if (!d.per.count(p.game) || (p.secs < 60 && p.secs != b)) continue;
            if (p.secs == b) b = -1;
            int ma = (int)(p.a / 60), mb = std::max(ma + 1, (int)(p.b / 60)), m = (int)((p.secs + 30) / 60);
            d.spans.push_back(Span{p.game, ma, mb, std::max(1, p.secs > p.b - p.a ? m : std::min(mb - ma, m))});
        }
    }
}

static void buildUsers(std::vector<RawUser>& raw) {
    platClockReset();
    gToday = dayStart(nowL());
    std::set<u64v> met;
    for (size_t ui = 0; ui < raw.size(); ui++) {
        RawUser& r = raw[ui];
        User u;
        u.name = r.name;
        u.uid[0] = r.uid[0]; u.uid[1] = r.uid[1];
        u.col = hexc(UPAL[ui % 6]);
        if (r.avatar) { u.avatar = circleTexture(r.avatar); SDL_FreeSurface(r.avatar); }
        u64v ns = 0;
        for (auto& g : r.games) {
            Known& k = gKnown[g.id];
            if (met.insert(g.id).second && !g.name.empty()) {   // every user points at the SAME icon n the first one frees it, so isang beses lang dapat
                k.name = g.name;
                k.named = g.named;
                k.col = iconColor(g.icon, g.id);
                if (g.icon) {
                    if (k.icon) SDL_DestroyTexture(k.icon);
                    k.icon = texFromSurface(g.icon, true);
                }
            }
            Game x;
            x.id = g.id; x.name = k.name; x.ini = initials(k.name);
            x.icon = k.icon; x.col = k.col;
            x.mins = (int)(g.playNs / 60000000000ULL);
            ns += g.playNs;
            x.launches = g.launches;
            x.first = toLocal(g.first);
            x.last = toLocal(g.last);
            u.games.push_back(x);
        }
        std::stable_sort(u.games.begin(), u.games.end(), [](const Game& a, const Game& b) { return a.mins > b.mins; });
        u.totMins = (int)(ns / 60000000000ULL);
        for (auto& g : u.games) u.launches += g.launches;

        buildDays(u, r.sessions);
        gUsers.push_back(std::move(u));
    }
    if (gUsers.empty()) { User u; u.name = "Player"; int n = 365; u.days.resize(n); for (int i = 0; i < n; i++) u.days[i].t = gToday - (i64)(n - 1 - i) * 86400; gUsers.push_back(u); }
}

void exportCsv() {
    User& u = U();
    std::string s = "\xEF\xBB\xBFTitle,Title ID,Play time (minutes),Launches,First played,Last played\n";   // w/o those 3 bytes excel turns Pokémon into soup
    for (auto& g : u.games) {
        std::string n = g.name;
        for (auto& c : n) if (c == '"') c = '\'';
        char id[24];
        snprintf(id, sizeof(id), "%016llX", (unsigned long long)g.id);
        s += "\"" + n + "\"," + id + "," + std::to_string(g.mins) + "," + std::to_string(g.launches) + "," +
             (g.first ? dShort(g.first) : "") + "," + (g.last ? dShort(g.last) : "") + "\n";
    }
    auto plain = [](const std::string& s) { std::string o; for (char c : s) if (isalnum((unsigned char)c) || c == '-' || c == '_') o += c; return o; };
    auto low = [](std::string s) { for (auto& c : s) c = (char)tolower(c); return s; };
    std::string fn = plain(u.name);
    bool twin = fn.empty();
    for (auto& o : gUsers) if (&o != &u && low(plain(o.name)) == low(fn)) twin = true;
    if (twin) fn = (fn.empty() ? "user" : fn) + "-" + std::to_string(gUi + 1);
    std::string p = platWriteText("activity-log-" + fn + ".csv", s);
    toast(p.empty() ? std::string("Couldn't save the file ") + EMO.at("none") : "Saved to " + p + " " + EMO.at("saved"));
}

void quitApp() { gQuit = true; }

static bool gSfxDone = false, gInTap = false;
void sfxOnce(int which) { platSfx(which); gSfxDone = true; }

// instead of a sound call in every view we diff this before n after a press. new ui state goes in here too or its silent. lazy? yes. works? also yes
// getting a txt off an sd card when ur not home, ay nako. so the crash note goes on screen n one phone pic of it is the whole bug report
static std::vector<std::string> gNote[2];
static bool noteOpen() {
    const std::string all = platReadText("crash.txt");
    if (all.size() > 5 && !all.compare(all.size() - 5, 5, "seen\n")) return false;
    std::istringstream in(all);
    std::string l;
    int c = 0;
    while (std::getline(in, l) && l.compare(0, 3, "x0 ")) {
        if (!l.compare(0, 10, "last steps")) c = 1;
        else if (!l.compare(0, 9, "came from")) c = 0;
        if (!l.empty()) gNote[c].push_back(l);
    }
    if (gNote[1].size() > 30) gNote[1].erase(gNote[1].begin() + 1, gNote[1].end() - 29);
    if (gNote[0].size() > 30) gNote[0].resize(30);
    return !gNote[0].empty();
}
static bool noteUp() { return !gNote[0].empty(); }
static void noteClose() {
    platWriteText("crash.txt", platReadText("crash.txt") + "\nseen\n");
    for (auto& c : gNote) c.clear();
}
static void noteDraw(float) {
    if (!noteUp()) return;
    rrect(0, 0, 1280, 720, 0, hexc(0xf3f4f8));
    addHit(0, 0, 1280, 720, noteClose);
    text("It crashed last time, sorry", 26, 1, 60, 24, hexc(INK));
    text("A photo of this page shows what went wrong. It's also in /switch/activity-log/crash.txt", 14, 1, 60, 60, hexc(MUTE));
    hintItem("A", "OK", 1156, 36, hexc(INK));
    rrect(40, 94, 1200, 602, 22, WHITE);
    for (int c = 0; c < 2; c++)
        for (size_t i = 0; i < gNote[c].size(); i++) text(gNote[c][i], 14, 1, c ? 690 : 64, 106 + 19.2f * i, hexc(INK), 0, c ? 530 : 606);
}

static std::vector<long> uiSig() {
    std::vector<long> v = {S.view, S.grid, S.of, S.per, S.back, S.sort, S.rk, gRefreshT >= 0, S.rs, S.rb, S.cs, S.cd, S.ss, S.ab, S.det, S.di, S.hist, S.hs, S.ho, S.hi,
            S.df, S.alb, S.ai, S.av, S.rz, S.pick, S.pickSel, S.bye, S.launching, gUi, (long)(gToastT * 1000), noteUp()};
    auto m = musicSig();
    auto up = updSig(), pl = playSig();
    m.insert(m.end(), up.begin(), up.end());
    m.insert(m.end(), pl.begin(), pl.end());
    v.insert(v.end(), m.begin(), m.end());
    return v;
}

static SDL_Texture* gDots = nullptr;
static void drawBg(float dt) {
    // floats, cuz whole numbers round themselves to a stop before they ever get to the right colour
    static float tint[3] = {(float)gAcc.r, (float)gAcc.g, (float)gAcc.b};
    const float want[3] = {(float)gAccT.r, (float)gAccT.g, (float)gAccT.b}, q = 1 - std::exp(-3 * dt);
    for (int i = 0; i < 3; i++) tint[i] += (want[i] - tint[i]) * q;
    gAcc = Col{(Uint8)std::lround(tint[0]), (Uint8)std::lround(tint[1]), (Uint8)std::lround(tint[2]), 255};
    SDL_SetRenderDrawColor(gR, 0xf1, 0xf3, 0xf8, 255);
    SDL_RenderClear(gR);
    float d1 = std::sin(gT * .35f), d2 = std::cos(gT * .29f);
    glow(140 + d1 * 40, 100 + d2 * 30, 470, withA(gAcc, .55f));
    glow(1180 - d2 * 30, 680 - d1 * 30, 400, withA(hexc(0xa5f3fc), .6f));
    glow(700 + d2 * 40, 330 + d1 * 30, 260, withA(hexc(0xf5d0fe), .4f));
    SDL_Surface* s = gDots ? nullptr : SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_RGBA32);
    if (s) {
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
        std::string ini = firstChar(u.name);
        int pt = (int)(s * .44f);
        text(ini, pt, 1, x + s / 2, y + s / 2 - lineH(pt, 1) * .5f, WHITE, 1);
    }
    rring(x, y, s, s, s / 2, std::max(2.f, s * .07f), WHITE);
}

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
    float sheet = detShown(), sa = gAlpha;
    if (S.det && sheet > .99f) return;
    size_t hits = gHits.size();
    gAlpha *= 1 - sheet;
    const Streaks& st = streaks();
    float end = 0;
    if (st.now > 1) {
        const std::string n = std::to_string(st.now);
        const float fx = 24 + w + 10, fw = 43 + textW(n, 16, 1) + 16;
        end = fx + fw;
        pill(fx, 16, fw, 46);
        icon("week", fx + 12, 26, 26, st.today ? 1 : .4f);
        text(n, 16, 1, fx + 43, 39 - lineH(16, 1) * .5f, hexc(st.today ? INK : MUTE));
        addHit(fx, 16, fw, 46, openStreaks);
    }
    float tw = textW(gTitle, 21, 1) + (gSub.empty() ? 0 : 10 + textW(gSub, 13, 1));
    // long name + flame + long title dont all fit up here, so the title's the one that shrinks. sorry na
    gTitleW.t = clampf(tw + 60, 360, std::max(360.f, std::min(560.f, 2 * (630 - end))));
    float W = gTitleW.v, X = 640 - W / 2;
    pill(X, 12, W, 54);
    // fit to the width its GOING to, not the one it has rn, or the title goes "Diablo I…" the whole time the pill's still growing
    float avail = gTitleW.t - 60, sx = 640 - std::min(tw, avail) / 2;
    clip(X + 8, 12, W - 16, 54);
    if (!gSub.empty()) {
        float a = text(gTitle, 21, 1, sx, 39 - lineH(21, 1) * .5f, hexc(INK), 0, avail - textW(gSub, 13, 1) - 10);
        text(gSub, 13, 1, sx + a + 10, 42 - lineH(13, 1) * .5f, hexc(MUTE));
    } else text(gTitle, 21, 1, 640, 39 - lineH(21, 1) * .5f, hexc(INK), 1, avail);
    noclip();
    struct tm t = tmL(nowL());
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
    if (S.det) dropHitsFrom(hits);
    gAlpha = sa;
}

static Anim gDockW, gDockX, gLayA, gLayX, gLift[5];
static float gPopT = 10;
static bool gDockInit = false;
static const char* VICON[5] = {"home", "rank", "rec", "cal", "face"};

static void drawBottom(float dt) {
    float sheet = detShown(), sa0 = gAlpha;
    if (S.det && sheet > .99f) return;
    size_t hits = gHits.size();
    gAlpha *= 1 - sheet;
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
        bool tight = items.size() > 2;
        float gp = tight ? 2 : 4, th = items.size() * 21 + (items.size() - 1) * gp;
        float hw = mw + 32, hx = side ? 1252 - hw : 28, hh = std::max(64.f, th + (tight ? 12 : 16));
        pill(hx, 702 - hh, hw, hh);
        float y = 702 - (hh + th) / 2;
        for (auto& it : items) {
            hintItem(it.first, it.second, hx + 16, y, hexc(INK));
            std::string k = it.first;
            addHit(hx, y - gp / 2, hw, 21 + gp, [k] {
                static const std::map<std::string, int> m = {{"A", B_A}, {"B", B_B}, {"X", B_X}, {"Y", B_Y}, {"+", B_PLUS}, {"−", B_MINUS}};
                auto f = m.find(k);
                if (f != m.end()) appPress(f->second);
            });
            y += 21 + gp;
        }
    }
    if (S.det) dropHitsFrom(hits);
    gAlpha = sa0;
}

static void drawToast() {
    float a = gT - gToastT;
    if (a > gToastFor || gToast.empty()) return;
    float k = a < .25f ? easeOut(a / .25f) : a > gToastFor - .3f ? (gToastFor - a) / .3f : 1;
    float w = textW(gToast, 15, 1) + 44, y = (S.av ? 396 : musicBarVisible() ? 496 : 584) + (1 - k) * 10;
    float sa = gAlpha;
    gAlpha *= clampf(k, 0, 1);
    pill(640 - w / 2, y, w, 40, 20);
    text(gToast, 15, 1, 640, y + 20 - lineH(15, 1) * .5f, hexc(INK), 1);
    gAlpha = sa;
}

static std::atomic<bool> gLoaded(false);
static std::atomic<float> gProgress(0.f);
static std::vector<RawUser> gRaw;
static float gBootT = 0, gBootOut = -1;

static void drawLogo(float cx, float cy, float s, float a, float t) {
    float k = easeOut(t / .7f), S2 = s * 1.1667f;
    img(asset("img/logo.png"), cx - S2 / 2, cy - S2 / 2 - (1 - k) * 30, S2, S2, a * clampf(t / .35f, 0, 1));
}

static void streakHi() {
    if (gUsers.empty()) return;
    const Streaks& s = streaks();
    if (s.today && std::find(GOALS, GOALS + 8, s.now) != GOALS + 8) toast(std::to_string(s.now) + " days in a row! " + EMO.at("streak"));
}
static void drawBoot(float dt) {
    gBootT += dt;
    if (gLoaded && gBootT > 1.4f && gBootOut < 0) {
        buildUsers(gRaw);
        gRaw.clear();
        platMark("loaded", (int)gUsers.size());
        musicInit();
        platUpdateCheck("Jideeh1/NX-Activity-Log", APP_VERSION_STR);
        gBootOut = 0;
        S.boot = false;
        ovReset();
        setView(0);
    }
    float wipe = 0;
    if (gBootOut >= 0) { gBootOut += dt; wipe = easeOut(clampf((gBootOut - .1f) / .6f, 0, 1)); if (gBootOut > .8f) { gBootOut = 99; if (!noteOpen()) streakHi(); return; } }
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

static Anim gViewIn;
static int gPrevView = -1, gSlideDir = 1;
static float gSlideT = 1;
static bool gWantBlur = false;
void requestBlur() { gWantBlur = true; }

void setView(int v) {
    int nv = (v + 5) % 5;
    platMark("page", nv);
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
void openStreaks() {
    S.cs = 3;
    S.ss = 0;
    if (S.view != 3) setView(3);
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
        // old page is still on screen while it slides out, but its taps dont count. bawal i-click yung multo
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
    if (S.view == 0) {
        if (!right) return {{"Y", S.grid ? "List view" : "Grid view"}, {"−", "Switch user"}};
        return ovHasItems() ? decltype(viewHints(true)){{"A", "Open"}, {"+", "Exit"}} : decltype(viewHints(true)){{"+", "Exit"}};
    }
    if (S.view == 1) {
        static const char* NOW[4] = {"Today", "This week", "This month", "This year"};
        if (right) return rkPicked() ? decltype(viewHints(true)){{"A", "Open"}, {"X", "Export"}, {"+", "Exit"}} : decltype(viewHints(true)){{"X", "Export"}, {"+", "Exit"}};
        return {{"◀▶", "Period"}, S.back ? std::make_pair(std::string("B"), std::string(NOW[S.per])) : std::make_pair(std::string("Y"), std::string("Sort"))};
    }
    if (S.view == 2) return right ? decltype(viewHints(true)){{"X", "Export"}, {"+", "Exit"}} : decltype(viewHints(true)){{"◀▶", "Move"}, {"Y", "Days, months, years"}};
    if (S.view == 3) {
        if (right) return {{"X", "Export"}, {"+", "Exit"}};
        if (S.cs == 1) return {{"◀▶", S.rz == 0 ? "Month" : "Day"}, {"▲▼", "Zoom"}};
        if (S.cs == 3) return streaks().top > 1 ? decltype(viewHints(true)){{"▲▼", "Select"}, {"A", "Open"}} : decltype(viewHints(true)){{"Y", "Change view"}, {"−", "Switch user"}};
        return {{"✥", "Move"}, {"Y", "Change view"}};
    }
    return right ? decltype(viewHints(true)){{"A", "Show QR"}, {"+", "Exit"}} : decltype(viewHints(true)){{"✥", "Choose link"}, {"−", "Switch user"}};
}

static int gPad = 0;
// a lone sideways joy-con: sdl calls SL SR "zl zr" n the stick click "+", so bumping the stick used to close the app. rip
static int padButton(int pad, int b) {
    int lone = platPadLone(pad);
    if (!lone) return b;
    if (b == B_ZL) return B_L;
    if (b == B_ZR) return B_R;
    if (b == B_PLUS) return B_STICK;
    if (b == B_MINUS && lone == 2) return B_PLUS;
    return b;
}
std::string padName(int b) {
    int lone = platPadLone(platPadOn(gPad) ? gPad : !gPad);
    if (b == B_L || b == B_R) return std::string(lone ? "S" : "") + (b == B_L ? "L" : "R");
    if (b == B_ZL) return lone ? "" : "ZL";
    if (b == B_ZR) return lone ? "Stick" : "ZR";
    if (b == B_MINUS) return lone == 2 ? "+" : "−";
    if (b == B_PLUS) return lone == 1 ? "" : "+";
    return b == B_A ? "A" : b == B_B ? "B" : b == B_X ? "X" : b == B_Y ? "Y" : "◀▶";
}

static void pressInner(int b) {
    if (S.bye || S.launching) return;
    if (noteUp()) { if (b == B_A || b == B_B) noteClose(); return; }
    if (updPress(b)) return;
    if (musicPress(b)) return;
    if (S.pick) return pickPress(b);
    if (S.av && b == B_STICK) b = B_ZR;
    if (S.av && b == B_PLUS && platPadLone(gPad) == 2) b = B_MINUS;
    if (S.det) return detPress(b);
    if (b == B_ZL) return refreshData();
    if (b == B_L) return setView(S.view - 1);
    if (b == B_R) return setView(S.view + 1);
    // lone sideways joy-con: no right stick n only one of + −, so the stick click fills in
    if (b == B_STICK && S.view == 1) { rkStep(-1); return; }
    if (b == B_MINUS || b == B_STICK) return openPick();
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
    gHits.clear();   // everything might have moved just now, taps gotta wait for the next frame
    if (gSfxDone || uiSig() == before) return;
    bool move = (b >= B_LEFT && b <= B_DOWN) || b == B_L || b == B_R || b == B_ZL;
    platSfx(move ? SFX_HOVER : SFX_SELECT);
}

float gRefreshT = -1;
static std::thread gRefreshTh;
static std::atomic<bool> gRefreshDone(false);
static std::vector<RawUser> gRefreshRaw;
static bool gRefreshQuiet = false;
static std::atomic<bool> gStop(false);

static void startRefresh(bool quiet) {
    if (gRefreshT >= 0 || S.boot) return;
    platMark("refresh", quiet);
    gRefreshT = gT;
    gRefreshDone = false;
    gRefreshQuiet = quiet;
    try {
        gRefreshTh = std::thread([known = knownIds()] {
            try { gRefreshRaw = platLoadUsers([](float) {}, [&](u64v id) { return gStop || known.count(id) > 0; }); }
            catch (...) { gRefreshRaw.clear(); }
            gRefreshDone = true;
        });
    } catch (...) { gRefreshDone = true; }
}
void refreshData() { startRefresh(false); }

static void dayTick() {
    static float tried = -100, zone = 0;
    if (gT - zone > 60) { zone = gT; platClockReset(); }
    if (S.boot || gRefreshT >= 0 || gT - tried < 60 || dayStart(nowL()) == gToday) return;
    tried = gT;
    startRefresh(true);
}

static void refreshTick() {
    if (gRefreshT < 0 || !gRefreshDone || gT - gRefreshT < .8f) return;
    if (S.launching) return;   // that screen still holds a game from the old list, patapusin muna
    if (gRefreshTh.joinable()) gRefreshTh.join();
    gRefreshT = -1;
    // had days before, got none now? the console just didnt feel like opening the log. old numbers beat "0m today"
    bool had = false, got = false;
    for (auto& u : gUsers) for (auto& d : u.days) had |= d.tot > 0;
    for (auto& r : gRefreshRaw) got |= !r.sessions.empty();
    if (gRefreshRaw.empty() || (had && !got)) {
        std::set<SDL_Surface*> pics;
        for (auto& r : gRefreshRaw) { pics.insert(r.avatar); for (auto& g : r.games) pics.insert(g.icon); }
        for (SDL_Surface* s : pics) SDL_FreeSurface(s);
        gRefreshRaw.clear();
        if (!gRefreshQuiet) toast("Couldn't read play times " + EMO.at("none"));
        return;
    }
    // remember everything by id / date. indexes mean nothing once the lists get rebuilt
    u64v keepId = S.det && detGame() < (int)U().games.size() ? U().games[detGame()].id : 0;
    std::vector<u64v> keepList;
    if (S.det) for (int i : S.dl) if (i < (int)U().games.size()) keepList.push_back(U().games[i].id);
    u64v uid[2] = {U().uid[0], U().uid[1]}, rkId = rkPicked(), ssId = ssPicked();
    i64 keepDay = S.cd >= 0 && S.cd < (int)U().days.size() && U().days[S.cd].t != gToday ? U().days[S.cd].t : -1;
    int keepUi = gUi;
    i64 keepFrom = perStart(S.per, S.back), was = gToday;
    ovKeep(true);
    for (auto& u : gUsers) if (u.avatar) SDL_DestroyTexture(u.avatar);
    albForget();
    gUsers.clear();
    buildUsers(gRefreshRaw);
    gRefreshRaw.clear();
    gUi = std::min(keepUi, (int)gUsers.size() - 1);
    for (int i = 0; i < (int)gUsers.size(); i++) if ((uid[0] || uid[1]) && gUsers[i].uid[0] == uid[0] && gUsers[i].uid[1] == uid[1]) gUi = i;
    S.pickSel = std::max(0, std::min(S.pickSel, (int)gUsers.size() - 1));
    gDataGen++;
    if (gToday != was) {
        S.rb = -1;
        if (S.back) S.back = std::max(0, std::min(perBack(S.per, keepFrom), perOldest(S.per)));
    }
    ovKeep(false);
    rkPick(rkId);
    ssPick(ssId);
    S.cd = keepDay < 0 ? -1 : std::max(0, dayIndex(keepDay));
    int gi = -1;
    for (int i = 0; i < (int)U().games.size(); i++) if (keepId && U().games[i].id == keepId) gi = i;
    if (S.det && gi >= 0) detRebind(gi, keepList); else dropDet();
    if (!gRefreshQuiet) toast("Play times refreshed " + EMO.at("yay"));
}

static float gRsX = 0, gRsY = 0, gRsHold = 0;
static int gRsDir = -1;
static bool gRsFree = true;

static bool overlayUp() { return S.boot || noteUp() || S.det || S.pick || musicBarOpen() || musicListOpen() || updOpen() || S.bye || S.launching; }
// new popup = new bit in here. once this changes, a direction ur still holding stops counting till u let go, or it flies thru stuff u just opened
static int screenNow() {
    return S.view | S.det << 3 | S.hist << 4 | S.alb << 5 | S.av << 6 | S.pick << 7 | musicBarOpen() << 8 | musicListOpen() << 9 | updOpen() << 10 | (S.bye || S.launching) << 11 | S.pv << 12 | noteUp() << 16;
}
// easier to keep a direction than to start one, n the held axis gets a head start. w/o that diagonals flip flop n a wobbly thumb = 10 presses
static int stickDir(float x, float y, int cur) {
    float ax = std::fabs(x), ay = std::fabs(y);
    if (std::max(ax, ay) < (cur >= 0 ? .35f : .5f)) return -1;
    if (cur == B_LEFT || cur == B_RIGHT) ax *= 1.3f;
    else if (cur >= 0) ay *= 1.3f;
    return ax >= ay ? (x < 0 ? B_LEFT : B_RIGHT) : (y < 0 ? B_UP : B_DOWN);
}
static float deadz(float v) { return std::fabs(v) < .25f ? 0 : (v - (v > 0 ? .25f : -.25f)) / .75f; }

static int rsStep(float dt, float wait, float every) {
    int d = stickDir(gRsX, gRsY, gRsDir);
    if (d != gRsDir) { gRsDir = d; gRsHold = wait; return d; }
    if (d < 0 || (gRsHold -= dt) > 0) return -1;
    gRsHold = every;
    return d;
}

static void calStick(float dt) {
    int k = rsStep(dt, .45f, .22f);
    if (k < 0) return;
    int d = k == B_RIGHT || k == B_UP ? 1 : -1;
    auto before = uiSig();
    if (S.cs == 3) calPress(k);
    else if (S.cs == 2) S.cd = std::max(0, std::min(S.cd + 7 * d, (int)U().days.size() - 1));
    else calShiftMonth(S.cs == 1 && S.rz == 0 ? 12 * d : d);
    if (uiSig() != before) platSfx(SFX_SELECT);
}

static void stickTick(float dt) {
    if (!gRsFree) gRsFree = std::max(std::fabs(gRsX), std::fabs(gRsY)) < .35f;
    if (!gRsFree || S.boot || S.bye || S.launching || (gPrevView >= 0 && !S.det)) { gRsDir = -1; return; }
    bool page = !overlayUp();
    if (page && S.view == 3) return calStick(dt);
    if (page && S.view == 1) {
        int k = rsStep(dt, .45f, .2f);
        if (k == B_LEFT || k == B_RIGHT) { if (rkStep(k == B_RIGHT ? 1 : -1)) platSfx(SFX_HOVER); }
        float y = gRsDir == B_LEFT || gRsDir == B_RIGHT ? 0 : deadz(gRsY);
        if (y) rkScrollBy(-y * 900 * dt);
        return;
    }
    if (page && S.view == 0 && ovHasItems()) {
        if (S.grid) { gRsDir = -1; float y = deadz(gRsY); if (y) ovScrollBy(-y * 900 * dt); return; }
        int k = rsStep(dt, 1e9f, 1e9f);
        if (k >= 0) ovPage(k == B_RIGHT || k == B_DOWN ? 1 : -1);
        return;
    }
    if (S.av && S.pv == PV_CUT) return playStick(deadz(gRsX), dt);
    int k = rsStep(dt, .32f, .11f);
    if (k >= 0) appPress(k);
}

static void dragBy(float dy) {
    if (musicListOpen() && !updOpen() && !S.bye) return musicScrollBy(dy);
    if (overlayUp()) return;
    if (S.view == 1) rkScrollBy(dy);
    else if (S.view == 0 && S.grid) ovScrollBy(dy);
}

static const Hit* hitAt(float x, float y) {
    for (int i = (int)gHits.size() - 1; i >= (int)gHitFloor; i--) {
        const Hit& h = gHits[i];
        if (x >= h.x && y >= h.y && x < h.x + h.w && y < h.y + h.h) return &h;
    }
    return nullptr;
}
void appTap(float x, float y) {
    if (S.boot || S.bye || S.launching) return;
    const Hit* h = hitAt(x, y);
    if (!h) return;
    auto fn = h->fn;
    gTapX = x - h->slide; gTapY = y;
    auto before = uiSig();
    gSfxDone = false;
    gInTap = true;
    fn();
    gInTap = false;
    gHits.clear();
    if (!gSfxDone && uiSig() != before) platSfx(SFX_SELECT);
}

static void drawScene(float dt) {
    drawBg(dt);
    if (!S.det || detShown() < .999f) {
        shadow(30, 80, 1220, 542, 27, 24, 8, .07f);
        rrect(30, 80, 1220, 542, 27, withA(WHITE, .5f));
        rring(30, 80, 1220, 542, 27, 3, withA(WHITE, .95f));
        drawViews(dt);
    }
    size_t under = gHits.size();
    if (S.det) gHitFloor = under;
    detDraw(dt);
    if (!S.det) dropHitsFrom(under);
    drawTop();
    drawBottom(dt);
}

// open = it eats every tap, even the ones that miss. fading away = none, no ghost buttons
static void layer(bool open, void (*draw)(float), float dt) {
    size_t under = gHits.size();
    if (open) gHitFloor = under;
    draw(dt);
    if (!open) dropHitsFrom(under);
}

static void drawFrame(float dt) {
    gT += dt;
    gHits.clear();
    gHitFloor = 0;
    gTitleW.step(dt, 14);
    musicTick(dt);
    refreshTick();
    dayTick();
    if (S.boot && gBootOut < 0) { drawBg(dt); drawBoot(dt); return; }
    if (gUsers.empty()) { drawBg(dt); drawBoot(dt); return; }

    if (gWantBlur) {
        gWantBlur = false;
        gBlurTex = blurCapture([] { drawScene(0); });
        gHits.clear();
        gHitFloor = 0;
    }
    bool hidden = gBlurTex && ((S.hist && histShown() > .999f) || (S.alb && albShown() > .999f) || (S.pick && pickShown() > .999f) || (updOpen() && updShown() > .999f));
    if (hidden) { SDL_SetRenderDrawColor(gR, 0xf1, 0xf3, 0xf8, 255); SDL_RenderClear(gR); }
    else drawScene(dt);
    layer(musicBarOpen(), musicBarDraw, dt);
    layer(musicListOpen(), musicListDraw, dt);
    layer(S.det && S.hist, histDraw, dt);
    layer(S.det && S.alb, albDraw, dt);
    layer(S.pick, pickDraw, dt);
    layer(updOpen(), updDraw, dt);
    layer(noteUp(), noteDraw, dt);
    launchDraw(dt);
    drawToast();
    drawBye(dt);
    if (gBootOut >= 0 && gBootOut < 50) drawBoot(dt);
}

int main(int argc, char** argv) {
    if (argc > 0) platSetSelfPath(argv[0]);
    platCrashed();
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
        try { gRaw = platLoadUsers([](float p) { gProgress = p; }, [](u64v) { return gStop.load(); }); }
        catch (...) { gRaw.clear(); }
        gLoaded = true;
    });

    Uint32 last = SDL_GetTicks();
    int held = -1, heldPad = 0, axisDir = -1, wasOn = -1;
    float heldT = 0, rep = 0;
    float pads[2][4] = {{0}};
    struct Finger { float x0, y0, y; bool drag, play, grab; };
    std::map<SDL_FingerID, Finger> fingers;
    auto letGo = [&] { for (auto& f : fingers) if (f.second.play) playUp(f.second.grab, true); fingers.clear(); };
#ifndef __SWITCH__
    int frame = 0;
#endif
    while (!gQuit && platRunning()) {
        // console was asleep = whatever finger was on it is long gone, dont let it finish that tap a day later
        if (SDL_GetTicks() - last > 1000) letGo();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) gQuit = true;
            else if (e.type == SDL_JOYBUTTONDOWN) {
                int p = e.jbutton.which == 1, b = padButton(p, e.jbutton.button);
                gPad = p;
                if (b >= 0) appPress(b);
                if (b >= B_LEFT && b <= B_DOWN) { held = b; heldPad = p; heldT = 0; rep = 0; }
            } else if (e.type == SDL_JOYBUTTONUP) {
                if (padButton(e.jbutton.which == 1, e.jbutton.button) == held) held = -1;
            } else if (e.type == SDL_JOYAXISMOTION && e.jaxis.axis < 4) {
                pads[e.jaxis.which == 1][e.jaxis.axis] = e.jaxis.value / 32767.f;
            } else if (e.type == SDL_FINGERDOWN) {
                const float x = e.tfinger.x * 1280, y = e.tfinger.y * 720;
                const Hit* h = S.av ? hitAt(x, y) : nullptr;
                if (fingers.count(e.tfinger.fingerId)) letGo();
                const bool grab = S.av && playDown(h ? h->grab : 0, x, y);
                if (grab) for (auto& f : fingers) if (f.second.grab) { f.second.grab = false; f.second.drag = true; }
                fingers[e.tfinger.fingerId] = Finger{e.tfinger.x, e.tfinger.y, e.tfinger.y, false, S.av, grab};
            } else if (e.type == SDL_FINGERMOTION || e.type == SDL_FINGERUP) {
                auto f = fingers.find(e.tfinger.fingerId);
                if (f == fingers.end()) continue;
                Finger& g = f->second;
                if (g.grab) playMove(e.tfinger.x * 1280, e.tfinger.y * 720);
                else if (std::fabs(e.tfinger.x - g.x0) >= .02f || std::fabs(e.tfinger.y - g.y0) >= .03f) g.drag = true;
                if (g.drag) { dragBy((e.tfinger.y - g.y) * 720); g.y = e.tfinger.y; }
                if (e.type == SDL_FINGERUP) {
                    Finger was = g;
                    fingers.erase(f);
                    if (was.play && playUp(was.grab)) continue;
                    if (!was.drag) appTap(e.tfinger.x * 1280, e.tfinger.y * 720);
                }
            } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                int k = e.key.keysym.sym, b = -1;
                if (k == SDLK_LEFT) b = B_LEFT; else if (k == SDLK_RIGHT) b = B_RIGHT; else if (k == SDLK_UP) b = B_UP; else if (k == SDLK_DOWN) b = B_DOWN;
                else if (k == SDLK_RETURN || k == 'a') b = B_A; else if (k == SDLK_ESCAPE || k == 'b') b = B_B;
                else if (k == 'x') b = B_X; else if (k == 'y') b = B_Y; else if (k == 'q') b = B_L; else if (k == 'e') b = B_R;
                else if (k == '-') b = B_MINUS; else if (k == '=') b = B_PLUS; else if (k == 'r') b = B_ZL; else if (k == 'z') b = B_ZR;
                if (b >= 0) appPress(b);
            }
        }
        // controller fell asleep or got yanked = nobody ever tells us the button came back up, so let go of everything for it
        for (int p = 0; p < 2; p++)
            if (!platPadOn(p)) { for (float& v : pads[p]) v = 0; if (heldPad == p) held = -1; }
        auto stick = [&](int a) { return std::fabs(pads[0][a]) >= std::fabs(pads[1][a]) ? pads[0][a] : pads[1][a]; };
        gRsX = stick(2); gRsY = stick(3);
        // left stick gets read once a frame w/ BOTH axes, not per event. a wobble on the other axis used to "let go" n press again = machine gun menu
        {
            int d = stickDir(stick(0), stick(1), axisDir);
            if (d != axisDir) {
                if (held == axisDir) held = -1;
                if (d >= 0) { appPress(d); held = d; heldPad = std::fabs(pads[1][d == B_LEFT || d == B_RIGHT ? 0 : 1]) > .35f; heldT = 0; rep = 0; }
                axisDir = d;
            }
        }
        if (wasOn != screenNow()) { wasOn = screenNow(); held = -1; gRsFree = false; }
        Uint32 now = SDL_GetTicks();
        float dt = std::min(.05f, (now - last) / 1000.f);
        last = now;
#ifndef __SWITCH__
        dt = 1 / 60.f;
#endif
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
    // save first, the console might only give us 15s. threads n fonts gotta be done before platExit pulls the plug on everything. shuffle this n bahala ka na
    platMark("closing");
    gStop = true;
    prefsFlush();
    albStop();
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
