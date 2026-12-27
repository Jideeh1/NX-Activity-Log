#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static const float VX = 44, VY = 94, VW = 1192, VH = 514;
std::vector<std::string> wrapText(const std::string& s, int pt, int kind, float maxW);
static float midY(float y, float h, int pt, int kind = 1) { return y + h / 2 - lineH(pt, kind) * .5f; }
static const char* MON3[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

// yes this is copy pasted from views.cpp. no im not making a whole header for 3 tiny funcs, bahala na
static void seg(float cx, float y, const std::vector<std::string>& items, int sel, std::function<void(int)> on) {
    float pad = 15, w = 8;
    std::vector<float> ws;
    for (auto& s : items) { ws.push_back(textW(s, 14, 1) + pad * 2); w += ws.back(); }
    float x = cx - w / 2;
    shadow(x, y, w, 44, 14, 12, 3, .05f);
    rrect(x, y, w, 44, 14, withA(WHITE, .85f));
    rring(x, y, w, 44, 14, 2, WHITE);
    float ix = x + 4;
    for (size_t i = 0; i < items.size(); i++) {
        bool on2 = (int)i == sel;
        if (on2) { shadow(ix, y + 4, ws[i], 36, 8, 6, 2, .08f); rrect(ix, y + 4, ws[i], 36, 8, WHITE); rring(ix, y + 4, ws[i], 36, 8, 1.5f, hexc(0xe6e9ef)); }
        text(items[i], 14, 1, ix + ws[i] / 2, midY(y, 44, 14), hexc(on2 ? INK : MUTE), 1);
        int k = (int)i;
        addHit(ix, y, ws[i], 44, [on, k] { on(k); });
        ix += ws[i];
    }
}
static void header(const std::string& ic, const std::string& title) {
    icon(ic, VX + 4, VY + 8, 38);
    text(title, 30, 1, VX + 52, midY(VY + 6, 44, 30), hexc(INK), 0, 400);
}
static void rightHint(const std::string& k, const std::string& a) {
    float wa = textW(a, 13, 1), x = VX + VW - wa;
    text(a, 13, 1, x, midY(VY + 6, 44, 13), hexc(MUTE));
    btGlyph(k, x - 27, VY + 6 + 11.5f, hexc(INK));
    addHit(x - 39, VY + 6, VX + VW - x + 51, 44, [] { appPress(B_Y); });
}
static void dashH(float x0, float x1, float y, Col c) { dashRow(x0, x1, y, 9, 5, c); }
// days before the first play r just filler so the calendar gets its full year. never average over those
static int firstPlay(const User& u) {
    for (size_t i = 0; i < u.days.size(); i++) if (u.days[i].tot) return (int)i;
    return 0;
}
static int rowsFor(size_t n, int cap) { return (int)n > cap ? cap - 1 : (int)n; }
static void moreRow(size_t n, int shown, float x, float y) { if ((int)n > shown) text("+" + num((long)n - shown) + " more", 14, 1, x, y, hexc(MUTE)); }

struct Bucket { std::string lab, lng; int mins = 0; std::map<int, int> per; int played = 0, n = 0; };
static std::vector<Bucket> REC;
static const char* SCALES[3] = {"Days", "Months", "Years"};

static void recBuild() {
    static int kU = -1, kS = -1, kG = -1;
    if (kU == gUi && kS == S.rs && kG == gDataGen && !REC.empty()) {
        if (S.rb < 0 || S.rb >= (int)REC.size()) S.rb = (int)REC.size() - 1;
        return;
    }
    kU = gUi; kS = S.rs; kG = gDataGen;
    REC.clear();
    User& u = U();
    int N = (int)u.days.size();
    i64 t0 = u.days[firstPlay(u)].t;
    auto add = [&](Bucket& b, const Day& d) {
        b.mins += d.tot;
        if (d.t >= t0) b.n++;
        if (d.tot) b.played++;
        for (auto& kv : d.per) b.per[kv.first] += kv.second;
    };
    if (S.rs == 0) {
        for (int i = std::max(0, N - 30); i < N; i++) {
            Bucket b;
            b.lab = std::to_string(tmL(u.days[i].t).tm_mday);
            b.lng = dLong(u.days[i].t);
            add(b, u.days[i]);
            REC.push_back(b);
        }
    } else if (S.rs == 1) {
        struct tm t = tmL(gToday);
        for (int k = 11; k >= 0; k--) {
            int m = t.tm_mon - k, y = t.tm_year + 1900;
            while (m < 0) { m += 12; y--; }
            Bucket b;
            b.lab = MON3[m];
            char lb[32]; snprintf(lb, sizeof(lb), "%s %d", MON3[m], y); b.lng = lb;
            for (auto& d : u.days) { struct tm dt = tmL(d.t); if (dt.tm_mon == m && dt.tm_year + 1900 == y) add(b, d); }
            REC.push_back(b);
        }
    } else {
        int y0 = tmL(t0).tm_year + 1900, y1 = tmL(gToday).tm_year + 1900;
        for (auto& g : u.games) if (g.first) y0 = std::min(y0, tmL(g.first).tm_year + 1900);
        y0 = std::max(y0, y1 - 9);
        for (int y = y0; y <= y1; y++) {
            Bucket b;
            b.lab = b.lng = std::to_string(y);
            for (auto& d : u.days) if (tmL(d.t).tm_year + 1900 == y) add(b, d);
            REC.push_back(b);
        }
    }
    if (S.rb < 0 || S.rb >= (int)REC.size()) S.rb = (int)REC.size() - 1;
}

void recPress(int b) {
    recBuild();
    if (b == B_LEFT && S.rb > 0) S.rb--;
    else if (b == B_RIGHT && S.rb < (int)REC.size() - 1) S.rb++;
    else if (b == B_Y) { S.rs = (S.rs + 1) % 3; S.rb = -1; toast(SCALES[S.rs]); }
}

void recDraw(float) {
    recBuild();
    User& u = U();
    if (REC.empty()) return;
    Bucket& sb = REC[S.rb];
    std::vector<std::pair<int, int>> list(sb.per.begin(), sb.per.end());
    std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.second > b.second; });
    setTitle("Play records", sb.lng);
    setAcc(list.empty() ? u.col : u.games[list[0].first].col);
    static const char* TT[3] = {"Last 30 days", "Last 12 months", "Every year"};
    header("rec", TT[S.rs]);
    seg(666, VY + 6, {"Days", "Months", "Years"}, S.rs, [](int i) { S.rs = i; S.rb = -1; });
    rightHint("Y", "Days, months or years");

    int n = (int)REC.size(), mx = 1, tot = 0, cnt = 0;
    for (auto& b : REC) { mx = std::max(mx, b.mins); tot += b.mins; cnt += b.n > 0; }
    float avg = (float)tot / std::max(1, cnt);
    std::string al = "Average " + dur((int)std::lround(avg));
    const float aw = textW(al, 12, 1) + 16, gw = VW - aw - 8;
    const float top = VY + 72, bot = VY + 288, slot = gw / n, bw = std::min(slot * .74f, 90.f);
    for (int i = 0; i < n; i++) {
        float cx = VX + slot * (i + .5f), x = cx - bw / 2;
        bool sel = i == S.rb;
        if (sel) { rrect(x - 4, top - 6, bw + 8, bot - top + 12, 10, withA(WHITE, .9f)); rring(x - 4, top - 6, bw + 8, bot - top + 12, 10, 3, hexc(0xa78bfa)); }
        std::vector<std::pair<int, int>> segs(REC[i].per.begin(), REC[i].per.end());
        std::sort(segs.begin(), segs.end(), [](auto& a, auto& b) { return a.second > b.second; });
        float y = bot, crumbs = 0;   // too thin to see one by one, but 60 of em is still 60 hours. one gray block for everybody
        for (auto& s : segs) {
            float h = (bot - top) * s.second / mx;
            if (h < 1) { crumbs += h; continue; }
            Col c = u.games[s.first].col;
            if (!sel) c = mixc(c, WHITE, .45f);
            rrect(x, y - h, bw, std::max(2.f, h - 2), std::min(6.f, bw / 3), c);
            y -= h;
        }
        if (crumbs >= 1) rrect(x, y - crumbs, bw, std::max(2.f, crumbs - 2), std::min(6.f, bw / 3), mixc(hexc(0xc9cfd7), WHITE, sel ? 0 : .45f));
        text(REC[i].lab, 12, 1, cx, bot + 10, hexc(sel ? INK : 0xaab1bc), 1);
        int k = i;
        addHit(x - 4, top, bw + 8, bot - top + 30, [k] { S.rb = k; });
    }
    float ay = bot - (bot - top) * avg / mx;
    dashH(VX + slot * (n - cnt), VX + gw + 8, ay, hexc(0xb9c0ca));
    rrect(VX + VW - aw, ay - 11, aw, 22, 11, withA(WHITE, .95f));
    text(al, 12, 1, VX + VW - aw / 2, ay - lineH(12, 1) * .5f, hexc(MUTE), 1);

    const float cy = VY + 338, ch = 174;
    card(VX, cy, 268, ch);
    text(sb.lng, 13, 1, VX + 20, cy + 22, hexc(MUTE));
    text(dur(sb.mins), 36, 1, VX + 20, cy + 44, hexc(INK));
    if (sb.mins) text(S.rs == 0 ? "Played this day" : std::to_string(sb.played) + " of " + std::to_string(sb.n) + " days played", 13, 1, VX + 20, cy + 100, hexc(MUTE));
    else text(EMO.at("sleep"), 15, 1, VX + 20, cy + 100, hexc(MUTE));

    card(VX + 284, cy, 554, ch);
    text("Games played", 13, 1, VX + 304, cy + 22, hexc(MUTE));
    if (list.empty()) text(EMO.at("sleep"), 16, 1, VX + 304, cy + 70, hexc(MUTE));
    int show = rowsFor(list.size(), 4);
    moreRow(list.size(), show, VX + 354, cy + 48 + show * 28);
    for (int i = 0; i < show; i++) {
        float ry = cy + 46 + i * 28;
        Game& g = u.games[list[i].first];
        if (i < 3) medal("total", i + 1, VX + 302, ry - 2, 24);
        else text(std::to_string(i + 1), 13, 1, VX + 314, ry + 2, hexc(MUTE), 1);
        circle(VX + 340, ry + 10, 5, g.col);
        text(g.name, 14, 1, VX + 354, ry + 2, hexc(INK), 0, 340);
        text(dur(list[i].second), 14, 1, VX + 818, ry + 2, hexc(INK), 2);
    }

    card(VX + 854, cy, 338, ch);
    int bi = 0;
    for (int i = 0; i < n; i++) if (REC[i].mins > REC[bi].mins) bi = i;
    int played = 0;
    for (auto& b : REC) played += b.played;
    const char* unit = S.rs == 0 ? "day" : S.rs == 1 ? "month" : "year";
    std::string L[4] = {"Total shown", std::string("Average per ") + unit, std::string("Best ") + unit, "Days played"};
    std::string best = REC[bi].mins ? REC[bi].lng : "–";
    if (REC[bi].mins && !S.rs) best.resize(best.size() - 5);
    std::string V[4] = {dur(tot), dur((int)std::lround(avg)), best, num(played)};
    for (int i = 0; i < 4; i++) {
        float fx = VX + 874 + (i % 2) * 152, fy = cy + 22 + (i / 2) * 64;
        text(L[i], 13, 1, fx, fy, hexc(MUTE), 0, 145);
        text(V[i], 17, 1, fx, fy + 20, hexc(INK), 0, 148);
    }
}

static const Uint32 HEAT[5] = {0xfde9c4, 0xfbd796, 0xf8bf4f, 0xee9a1a, 0xc25a0c};
static int heatLv(int m) { return m < 30 ? 0 : m < 60 ? 1 : m < 120 ? 2 : m < 240 ? 3 : 4; }

static void calClamp() {
    int N = (int)U().days.size();
    if (S.cd < 0 || S.cd >= N) S.cd = N - 1;
}

// m0 counts from 0 n can overflow either way. no timezones, everything in here is local time pretending to be utc
static i64 ymd(int y, int m0, int d) {
    y += m0 >= 0 ? m0 / 12 : (m0 - 11) / 12;
    m0 = ((m0 % 12) + 12) % 12;
    int m = m0 + 1;
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (era * 146097 + (i64)doe - 719468) * 86400;
}
static int monthDays(int y, int m0) { return (int)((ymd(y, m0 + 1, 1) - ymd(y, m0, 1)) / 86400); }

void calShiftMonth(int dm) {
    User& u = U();
    calClamp();
    struct tm t = tmL(u.days[S.cd].t);
    int y = t.tm_year + 1900, nd = monthDays(y, t.tm_mon + dm);
    S.cd = std::max(0, std::min(dayIndex(ymd(y, t.tm_mon + dm, std::min(t.tm_mday, nd))), (int)u.days.size() - 1));
}

const int GOALS[8] = {3, 7, 14, 30, 50, 100, 200, 365};
static const int SROWS = 5, SGAMES = 3;

const Streaks& streaks() {
    static Streaks s;
    static int kU = -1, kG = -1;
    static i64 kD = -1;
    if (kU == gUi && kG == gDataGen && kD == gToday) return s;
    kU = gUi; kG = gDataGen; kD = gToday;
    s = Streaks();
    std::fill(s.hit, s.hit + 8, -1);
    const User& u = U();
    const int N = (int)u.days.size(), G = (int)u.games.size();
    std::vector<DayRun> run(G), top(G);
    DayRun r;
    for (int i = 0; i < N; i++) {
        const Day& d = u.days[i];
        if (d.tot > 0) {
            if (!r.n++) r.a = i;
            for (int k = 0; k < 8; k++) if (r.n == GOALS[k] && s.hit[k] < 0) s.hit[k] = i;
        }
        for (auto& p : d.per) {
            if (p.second <= 0 || p.first < 0 || p.first >= G) continue;
            DayRun& g = run[p.first];
            if (g.n && g.a + g.n == i) g.n++;
            else g = DayRun{i, 1, p.first};
            if (g.n >= top[p.first].n) top[p.first] = g;
        }
        // nothing played today yet doesnt kill the streak, may oras pa
        if (i == N - 1) { s.now = r.n; s.today = d.tot > 0; }
        if (i == N - 1 || d.tot <= 0) {
            s.top = std::max(s.top, r.n);
            if (r.n > 1) s.best.push_back(r);
            r.n = 0;
        }
    }
    for (int g = 0; g < G; g++) {
        s.gnow.push_back(run[g].n && run[g].a + run[g].n >= N - 1 ? run[g].n : 0);
        if (top[g].n > 1) s.games.push_back(top[g]);
    }
    auto longer = [](const DayRun& a, const DayRun& b) { return a.n != b.n ? a.n > b.n : a.a > b.a; };
    std::stable_sort(s.best.begin(), s.best.end(), longer);
    std::stable_sort(s.games.begin(), s.games.end(), longer);
    return s;
}

// a streak = the day it started (stays put while it grows), a game = its id. ids are sobrang laki next to any date so one number does both
u64v ssPicked() {
    const Streaks& s = streaks();
    const int n = std::min(SROWS, (int)s.best.size());
    if (S.ss < n) return U().days[s.best[S.ss].a].t;
    return S.ss - n < (int)s.games.size() ? U().games[s.games[S.ss - n].gi].id : 0;
}
void ssPick(u64v id) {
    const Streaks& s = streaks();
    const int n = std::min(SROWS, (int)s.best.size()), g = std::min(SGAMES, (int)s.games.size());
    S.ss = 0;
    for (int i = 0; i < n; i++) if ((u64v)U().days[s.best[i].a].t == id) S.ss = i;
    for (int i = 0; i < g; i++) if (U().games[s.games[i].gi].id == id) S.ss = n + i;
}

static void streakPress(int b) {
    const Streaks& s = streaks();
    const int n = std::min(SROWS, (int)s.best.size()), g = std::min(SGAMES, (int)s.games.size());
    if (b == B_UP) S.ss--;
    else if (b == B_DOWN) S.ss++;
    S.ss = std::max(0, std::min(S.ss, n + g - 1));
    if (b != B_A || !(n + g)) return;
    if (S.ss < n) { S.cs = 0; S.cd = s.best[S.ss].a + s.best[S.ss].n - 1; return; }
    std::vector<int> l;
    for (int i = 0; i < g; i++) l.push_back(s.games[i].gi);
    openDet(l[S.ss - n], l);
}

void calPress(int b) {
    calClamp();
    int N = (int)U().days.size();
    if (b == B_Y) { S.cs = (S.cs + 1) % 4; static const char* n[4] = {"Month", "Year ring", "Time of day", "Streaks"}; toast(n[S.cs]); }
    else if (S.cs == 3) streakPress(b);
    else if (S.cs == 1 && (b == B_UP || b == B_DOWN)) { S.rz = std::max(0, std::min(3, S.rz + (b == B_UP ? 1 : -1))); return; }
    else if (S.cs == 1 && S.rz == 0 && (b == B_LEFT || b == B_RIGHT)) calShiftMonth(b == B_RIGHT ? 1 : -1);
    else if (b == B_LEFT) S.cd--;
    else if (b == B_RIGHT) S.cd++;
    else if (b == B_UP) S.cd -= 7;
    else if (b == B_DOWN) S.cd += 7;
    S.cd = std::max(0, std::min(N - 1, S.cd));
}

static float rrInset(float dx, float r) {
    if (dx >= r) return 0;
    float k = r - dx;
    return r - std::sqrt(std::max(0.f, r * r - k * k));
}

// water n wave r ONE strip, cut to the rounded corners column by column. split em up n the seams come back
static void liquidCell(float x, float y, float w, float h, int mins, bool dim, int dayNum, bool sel, int seed) {
    rrect(x, y, w, h, 8, withA(WHITE, dim ? .35f : .75f));
    float wet = y + h;
    if (mins > 0 && !dim) {
        Col c = hexc(HEAT[heatLv(mins)]);
        float f = clampf(.22f + .78f * mins / 300.f, .22f, 1.f), top = y + h - h * f, ph = gT * 1.6f + seed * .7f;
        auto wave = [&](float t) { return top + 3 + std::sin(ph + t * 16 * .55f) * 2.6f; };
        const int n = std::max(16, (int)std::ceil(w / 2));
        float xs[160], tp[160], bt[160];
        int m = std::min(n, 159);
        for (int i = 0; i <= m; i++) {
            float t = (float)i / m, xx = x + w * t, in = rrInset(std::min(xx - x, x + w - xx), 8);
            xs[i] = xx;
            tp[i] = std::max(y + in, wave(t));
            bt[i] = y + h - in;
        }
        strip(xs, tp, bt, m + 1, c);
        wet = std::round(wave(18 / w));
    }
    bool darkText = mins > 0 && heatLv(mins) >= 3 && !dim;
    const std::string dn = std::to_string(dayNum);
    const Col dry = hexc(dim ? 0xb8bec8 : MUTE);
    if (sel) {
        circle(x + 15, y + 15, 10, hexc(0x8b5cf6));
        text(dn, 12, 1, x + 15, y + 15 - lineH(12, 1) * .5f, WHITE, 1);
    } else if (!darkText || wet > y + 24) text(dn, 13, 1, x + 10, y + 7, dry);
    else {
        // white on the dry part was basically invisible, so only the half thats under water goes white
        clip(0, 0, 1280, wet);
        text(dn, 13, 1, x + 10, y + 7, dry);
        clip(0, wet, 1280, 720);
        text(dn, 13, 1, x + 10, y + 7, withA(WHITE, .9f));
        noclip();
    }
    if (mins > 0 && !dim) text(dur(mins), 13, 1, x + w - 9, y + h - 9 - lineH(13, 1), darkText ? WHITE : hexc(INK), 2);
}

static void calMonth() {
    User& u = U();
    int N = (int)u.days.size();
    i64 sel = u.days[S.cd].t;
    struct tm st = tmL(sel);
    i64 first = sel - (i64)(st.tm_mday - 1) * 86400;
    int lead = (tmL(first).tm_wday + 6) % 7;
    i64 g0 = first - (i64)lead * 86400;
    const float gx = VX, gy = VY + 86, gw = 764, cw = (gw - 6 * 7) / 7, chh = 52, gap = 8.5f;
    static const char* WD[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    for (int c = 0; c < 7; c++) text(WD[c], 12, 1, gx + c * (cw + 7) + cw / 2, VY + 66, hexc(MUTE), 1);
    float selx = 0, sely = 0;
    for (int i = 0; i < 42; i++) {
        i64 t = g0 + (i64)i * 86400;
        int di = (int)((t - u.days[0].t) / 86400);
        float x = gx + (i % 7) * (cw + 7), y = gy + (i / 7) * (chh + gap);
        bool inMonth = tmL(t).tm_mon == st.tm_mon, future = t > gToday, valid = t >= u.days[0].t && di >= 0 && di < N;
        int mins = valid ? u.days[di].tot : 0;
        bool s = valid && di == S.cd;
        liquidCell(x, y, cw, chh, mins, !inMonth || future || !valid, tmL(t).tm_mday, s, i);
        if (s) { selx = x; sely = y; }
        if (valid && !future) addHit(x, y, cw, chh, [di] { S.cd = di; });
    }
    focusRing(selx, sely, cw, chh, 8, 5);
    float ly = VY + VH - 58;
    card(gx, ly, gw, 56, 12);
    text("Playtime (per day)", 13, 1, gx + 20, midY(ly, 56, 13), hexc(MUTE));
    rrect(gx + 164, ly + 14, 2, 28, 1, hexc(0xe3e7ec));
    static const char* LL[5] = {"< 30m", "30m – 1h", "1h – 2h", "2h – 4h", "≥ 4h"};
    for (int i = 0; i < 5; i++) {
        float lx = gx + 200 + i * 118;
        rrect(lx, ly + 14, 62, 10, 4, hexc(HEAT[i]));
        text(LL[i], 12, 1, lx + 31, ly + 30, hexc(MUTE), 1);
    }
}

static const char* RZ[4] = {"Year", "Month", "Week", "Day"};
static const char* MONL[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char* WD3[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const float PI_ = 3.14159265f;
// own palette for the ring, the icon colors were genuinely all brownish red. parang lupa
static const Uint32 RPAL[18] = {0x8b5cf6, 0x22d3ee, 0xf472b6, 0xf59e0b, 0x34d399, 0x60a5fa, 0xfb7185, 0xa3e635, 0xc084fc,
                                0x2dd4bf, 0xfb923c, 0x818cf8, 0xfacc15, 0x4ade80, 0xe879f9, 0x38bdf8, 0xf87171, 0x94a3b8};
static Col rc(int gi) { return hexc(RPAL[gi % 18]); }
static float ang(int i, int n) { return (-90 + (i + .5f) / n * 360) * PI_ / 180; }
static std::vector<std::pair<int, int>> sortedPer(const Day& d) {
    std::vector<std::pair<int, int>> l(d.per.begin(), d.per.end());
    std::stable_sort(l.begin(), l.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.second > b.second; });
    return l;
}
static void stackSeg(float cx, float cy, float a, float hw, float r0, const Day& d, float len, bool sel) {
    float sc = d.tot ? len / d.tot : 0, r = r0;
    for (auto& gm : sortedPer(d)) {
        float l = gm.second * sc;
        sector(cx, cy, r, r + l, a - hw, a + hw, withA(rc(gm.first), sel ? 1 : .78f));
        r += l;
    }
}
static std::string ringTitle(const Day& d) {
    struct tm st = tmL(d.t);
    if (S.rz == 0) return std::to_string(st.tm_year + 1900);
    if (S.rz == 1) return monthYear(d.t);
    if (S.rz == 2) return "Week of " + dShort(d.t - (i64)((st.tm_wday + 6) % 7) * 86400);
    return dLong(d.t);
}
static void ringHit(float cx, float cy, float r0, float r1, int i0, int n) {
    addHit(cx - r1, cy - r1, r1 * 2, r1 * 2, [=] {
        float dx = gTapX - cx, dy = gTapY - cy, r = std::sqrt(dx * dx + dy * dy), a = std::atan2(dx, -dy) / (PI_ * 2);
        int i = i0 + std::min(n - 1, (int)((a < 0 ? a + 1 : a) * n));
        if (r >= r0 && r <= r1 && i >= 0 && i < (int)U().days.size()) S.cd = i;
    });
}
static int nowMin() { return std::max(0, std::min(1439, (int)((nowL() - gToday) / 60))); }

static void ringYear(User& u, float cx, float cy, const struct tm& st) {
    const float r0 = 70, R = 104;
    int y = st.tm_year + 1900, N = (int)u.days.size();
    int from = std::max(0, dayIndex(ymd(y, 0, 1))), to = std::min(N - 1, dayIndex(ymd(y, 11, 31)));
    const float yl = (float)((ymd(y + 1, 0, 1) - ymd(y, 0, 1)) / 86400);
    auto ya = [yl](float yd) { return (-90 + yd / yl * 360) * PI_ / 180; };
    float hw = PI_ / yl * .8f;
    float m0 = (float)((ymd(y, st.tm_mon, 1) - ymd(y, 0, 1)) / 86400), m1 = m0 + monthDays(y, st.tm_mon);
    sector(cx, cy, r0 - 2, r0 + R + 4, ya(m0) - hw, ya(m1) - hw, hexc(0xede9fe, 200));
    arcStroke(cx, cy, r0 - 4, 0, PI_ * 2, 2, hexc(0xe3e7ec));
    ringHit(cx, cy, r0 - 10, r0 + R + 8, dayIndex(ymd(y, 0, 1)), (int)yl);
    for (int i = from; i <= to && i >= 0; i++) {
        const Day& dd = u.days[i];
        if (!dd.tot) continue;
        float a = ya((float)tmL(dd.t).tm_yday) + hw;
        stackSeg(cx, cy, a, hw, r0, dd, 6 + std::min(1.f, dd.tot / 300.f) * R, i == S.cd);
    }
    for (int k = 0; k < 12; k++) {
        float a = ya((float)((ymd(y, k, 1) - ymd(y, 0, 1)) / 86400));
        line(cx + std::cos(a) * (r0 - 8), cy + std::sin(a) * (r0 - 8), cx + std::cos(a) * (r0 - 2), cy + std::sin(a) * (r0 - 2), 1.5f, hexc(0xc9cfd7));
        float b = ya((float)((ymd(y, k, 15) - ymd(y, 0, 1)) / 86400)), lx = cx + std::cos(b) * (r0 + R + 26), ly = cy + std::sin(b) * (r0 + R + 26);
        bool on = k == st.tm_mon;
        if (on) rrect(lx - 22, ly - 12, 44, 24, 12, hexc(0x8b5cf6));
        text(MON3[k], 12, 1, lx, ly - lineH(12, 1) * .5f, on ? WHITE : hexc(MUTE), 1);
        int md = std::min(st.tm_mday, 28);
        addHit(lx - 24, ly - 15, 48, 30, [y, k, md] { S.cd = std::max(0, std::min(dayIndex(ymd(y, k, md)), (int)U().days.size() - 1)); });
    }
    float a = ya((float)st.tm_yday) + hw;
    circle(cx + std::cos(a) * (r0 - 12), cy + std::sin(a) * (r0 - 12), 5, hexc(0x8b5cf6));
    int mt = 0;
    for (int i = std::max(0, from); i <= to; i++) if (tmL(u.days[i].t).tm_mon == st.tm_mon) mt += u.days[i].tot;
    text(MONL[st.tm_mon], 13, 1, cx, cy - 40, hexc(MUTE), 1);
    text(dur(mt), 24, 1, cx, cy - 18, hexc(INK), 1);
    text(std::to_string(y), 12, 1, cx, cy + 18, hexc(MUTE), 1);
}

static void ringMonth(User& u, float cx, float cy, const Day& d, const struct tm& st) {
    const float r0 = 76, R = 98;
    int nd = monthDays(st.tm_year + 1900, st.tm_mon), N = (int)u.days.size();
    i64 first = d.t - (i64)(st.tm_mday - 1) * 86400;
    float hw = PI_ / nd * .78f;
    arcStroke(cx, cy, r0 - 4, 0, PI_ * 2, 2, hexc(0xe3e7ec));
    ringHit(cx, cy, r0 - 10, r0 + R + 34, dayIndex(first), nd);
    for (int i = 0; i < nd; i++) {
        i64 t = first + (i64)i * 86400;
        int di = dayIndex(t);
        float a = ang(i, nd), ca = std::cos(a), sa = std::sin(a);
        bool s = di == S.cd, ok = t >= u.days[0].t && di >= 0 && di < N && t <= gToday;
        if (s) sector(cx, cy, r0 - 2, r0 + R + 6, a - hw - .02f, a + hw + .02f, hexc(0xede9fe, 220));
        if (ok && u.days[di].tot) stackSeg(cx, cy, a, hw, r0, u.days[di], 6 + std::min(1.f, u.days[di].tot / 300.f) * R, s);
        else sector(cx, cy, r0, r0 + 4, a - hw, a + hw, hexc(ok ? 0xdde2e8 : 0xeef0f3));
        bool show = s || i == 0 || (i + 1) % 5 == 0 || t == gToday;
        float lx = cx + ca * (r0 + R + 20), ly = cy + sa * (r0 + R + 20);
        if (s) circle(lx, ly, 12, hexc(0x8b5cf6));
        if (show) text(std::to_string(i + 1), 11, 1, lx, ly - lineH(11, 1) * .5f, s ? WHITE : hexc(ok ? MUTE : 0xc8cdd5), 1);
    }
    text(std::string(WD3[st.tm_wday]) + " " + std::to_string(st.tm_mday) + " " + MON3[st.tm_mon], 13, 1, cx, cy - 40, hexc(MUTE), 1);
    text(dur(d.tot), 24, 1, cx, cy - 18, hexc(INK), 1);
    text(plural((int)d.spans.size(), "session"), 12, 1, cx, cy + 18, hexc(MUTE), 1);
}

static void ringWeek(User& u, float cx, float cy, const Day& d, const struct tm& st) {
    const float r0 = 58, R = 100, hw = PI_ / 7 * .86f;
    static const char* WK[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    i64 mon = d.t - (i64)((st.tm_wday + 6) % 7) * 86400;
    int wt = 0, N = (int)u.days.size();
    for (int i = 0; i < 7; i++) {
        i64 t = mon + (i64)i * 86400;
        int di = dayIndex(t);
        float a = ang(i, 7), ca = std::cos(a), sa = std::sin(a);
        bool s = di == S.cd, ok = t >= u.days[0].t && di >= 0 && di < N && t <= gToday;
        int tot = ok ? u.days[di].tot : 0;
        sector(cx, cy, r0, r0 + R, a - hw, a + hw, s ? hexc(0xede9fe) : hexc(0xf1f3f7, ok ? 255 : 120));
        if (tot) { wt += tot; stackSeg(cx, cy, a, hw, r0, u.days[di], 6 + std::min(1.f, tot / 300.f) * (R - 6), s); }
        float lx = cx + ca * (r0 + R + 30), ly = cy + sa * (r0 + R + 30);
        if (s) rrect(lx - 30, ly - 21, 60, 42, 12, hexc(0x8b5cf6));
        text(WK[i], 13, 1, lx, ly - 17, s ? WHITE : hexc(ok ? INK : 0xc8cdd5), 1);
        text(tot ? dur(tot) : std::to_string(tmL(t).tm_mday), 11, 1, lx, ly + 1, s ? withA(WHITE, .9f) : hexc(MUTE), 1);
        if (ok) {
            addHit(lx - 32, ly - 24, 64, 48, [di] { S.cd = di; });
            addHit(cx + ca * (r0 + R / 2) - 30, cy + sa * (r0 + R / 2) - 30, 60, 60, [di] { S.cd = di; });
        }
    }
    text("Week", 12, 1, cx, cy - 24, hexc(MUTE), 1);
    text(dur(wt), 20, 1, cx, cy - 4, hexc(INK), 1);
}

static void ringDay(float cx, float cy, const Day& d) {
    const float R = 128;
    auto am = [](float m) { return -PI_ / 2 + m / 1440 * PI_ * 2; };
    arcStroke(cx, cy, R, 0, PI_ * 2, 30, hexc(0xf1f3f7));
    arcStroke(cx, cy, R + 23, am(0), am(360), 4, hexc(0xc7d2fe));
    arcStroke(cx, cy, R + 23, am(1320), am(1440), 4, hexc(0xc7d2fe));
    arcStroke(cx, cy, R + 23, am(360), am(1080), 4, hexc(0xfde68a));
    for (int h = 0; h < 24; h++) {
        float a = am(h * 60.f), lx = cx + std::cos(a) * (R + 44), ly = cy + std::sin(a) * (R + 44);
        if (h % 3 == 0) {
            char b[4];
            snprintf(b, sizeof(b), "%02d", h);
            text(b, 12, 1, lx, ly - lineH(12, 1) * .5f, hexc(h % 6 ? 0xaab1bc : MUTE), 1);
        } else circle(lx, ly, 1.5f, hexc(0xd0d6de));
    }
    for (auto& sp : d.spans) {
        // round ends stick out 27 min on both sides, so pull em in. too short for round ends = square ones
        float a = std::min(am((float)sp.a), am(1440) - .03f), b = std::max(am((float)sp.b), a + .03f), in = 15 / R;
        bool fits = b - a > in * 2;
        if (!fits) in = 0;
        arcStroke(cx, cy, R, a + in, b - in, 30, rc(sp.game), fits);
    }
    if (d.t == gToday) {
        float a = am((float)nowMin());
        line(cx + std::cos(a) * (R - 22), cy + std::sin(a) * (R - 22), cx + std::cos(a) * (R + 22), cy + std::sin(a) * (R + 22), 2.5f, hexc(0xef4444));
        circle(cx + std::cos(a) * (R + 22), cy + std::sin(a) * (R + 22), 4, hexc(0xef4444));
    }
    text(std::string(WD3[tmL(d.t).tm_wday]) + " " + dShort(d.t), 13, 1, cx, cy - 40, hexc(MUTE), 1);
    text(dur(d.tot), 24, 1, cx, cy - 18, hexc(INK), 1);
    text(plural((int)d.spans.size(), "session"), 12, 1, cx, cy + 18, hexc(MUTE), 1);
}

static Anim gRingA;
static int ringLastZ = -1;
static void calRing(float dt) {
    User& u = U();
    const Day& d = u.days[S.cd];
    struct tm st = tmL(d.t);
    const float cx = VX + 382, cy = VY + 308;
    if (ringLastZ != S.rz) { ringLastZ = S.rz; gRingA.set(0); }
    gRingA.t = 1;
    gRingA.step(dt, 12);
    float sa0 = gAlpha;
    gAlpha *= .3f + .7f * easeOut(gRingA.v);
    if (S.rz == 0) ringYear(u, cx, cy, st);
    else if (S.rz == 1) ringMonth(u, cx, cy, d, st);
    else if (S.rz == 2) ringWeek(u, cx, cy, d, st);
    else ringDay(cx, cy, d);
    gAlpha = sa0;
    float w = 8;
    for (auto z : RZ) w += textW(z, 14, 1) + 30;
    btGlyph("▲▼", VX + 4, VY + 70.5f, hexc(MUTE));
    seg(VX + 34 + w / 2, VY + 59, {RZ[0], RZ[1], RZ[2], RZ[3]}, S.rz, [](int i) { S.rz = i; });
}

static void calClock() {
    User& u = U();
    // 91 = 13 whole weeks, so every weekday gets the same number of turns
    int N = (int)u.days.size(), from = std::max(0, N - 91);
    const Day& sel = u.days[S.cd];
    static int H[7][24];
    static int cacheGen = -1, cacheUser = -1;
    static int tot = 0, night = 0, morning = 0, noon = 0;
    if (cacheGen != gDataGen || cacheUser != gUi) {
        cacheGen = gDataGen; cacheUser = gUi;
        memset(H, 0, sizeof(H));
        tot = night = morning = noon = 0;
        for (int i = from; i < N; i++) {
            int w = (tmL(u.days[i].t).tm_wday + 6) % 7;
            for (auto& sp : u.days[i].spans)
                for (int m = sp.a; m < sp.b; m++) {
                    int h = (m / 60) % 24;
                    H[w][h]++; tot++;
                    if (h >= 21 || h < 5) night++;
                    else if (h < 12) morning++;
                    else if (h < 18) noon++;
                }
        }
    }
    int mx = 1, pw = 0, ph = 0, dayTot[7] = {0};
    for (int w = 0; w < 7; w++)
        for (int h = 0; h < 24; h++) {
            dayTot[w] += H[w][h];
            if (H[w][h] > mx) { mx = H[w][h]; pw = w; ph = h; }
        }
    static const char* WK[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    const float x0 = VX + 46, x1 = VX + 744, y0 = VY + 116, cw = (x1 - x0) / 24, chh = 24, gap = 3;
    text("Last 13 weeks", 13, 1, x1, VY + 70, hexc(MUTE), 2);
    for (int h = 0; h < 24; h += 3) {
        char b[8];
        snprintf(b, sizeof(b), "%02d:00", h);
        text(b, 11, 1, x0 + h * cw + 2, y0 - 20, hexc(MUTE));
    }
    int sw = (tmL(sel.t).tm_wday + 6) % 7;
    for (int w = 0; w < 7; w++) {
        float y = y0 + w * (chh + gap);
        text(WK[w], 12, 1, x0 - 10, midY(y, chh, 12), hexc(w == sw ? 0x7c3aed : MUTE), 2);
        for (int h = 0; h < 24; h++) {
            float v = (float)H[w][h] / mx, x = x0 + h * cw;
            rrect(x + 1.5f, y, cw - 3, chh, 6, v > 0 ? mixc(hexc(0xede9fe), hexc(0x7c3aed), std::pow(v, .7f)) : hexc(0xf1f3f7));
        }
    }
    if (tot) rring(x0 + ph * cw - 1, y0 + pw * (chh + gap) - 2.5f, cw + 2, chh + 5, 8, 2.5f, hexc(INK));
    int busiest = 0;
    for (int w = 1; w < 7; w++) if (dayTot[w] > dayTot[busiest]) busiest = w;
    float sy = y0 + 7 * (chh + gap) + 12;
    int eve = tot - night - morning - noon, most = std::max({night, morning, noon, eve});
    std::string fl[3] = {"Peak time", "Busiest day", "You are"};
    std::string fv[3] = {tot ? std::string(WK[pw]) + " " + hm(ph * 60) + "–" + hm(ph * 60 + 60) : "–", tot ? WK[busiest] : "–",
                         !tot ? "–" : most == night ? "A night owl" : most == morning ? "An early bird" : most == noon ? "An afternoon player" : "An evening player"};
    for (int i = 0; i < 3; i++) {
        float fx = x0 + i * 230;
        if (i) rrect(fx - 16, sy + 6, 2, 30, 1, hexc(0xd3d9e1));
        text(fl[i], 12, 1, fx, sy + 2, hexc(MUTE));
        text(fv[i], 16, 1, fx, sy + 20, hexc(INK), 0, 210);
    }
    float by = VY + VH - 66, bx0 = x0, bw = x1 - x0;
    card(VX, by - 30, 764, 96, 12);
    text(dLong(sel.t), 13, 1, VX + 20, by - 18, hexc(INK));
    text(sel.tot ? dur(sel.tot) : "No play", 13, 1, VX + 744, by - 18, hexc(MUTE), 2);
    rrect(bx0, by + 6, bw, 22, 8, hexc(0xf1f3f7));
    for (auto& sp : sel.spans) {
        float len = std::max(6.f, bw * (sp.b - sp.a) / 1440);
        rrect(std::min(bx0 + bw * sp.a / 1440, bx0 + bw - len), by + 6, len, 22, 6, rc(sp.game));
    }
    for (int h = 0; h <= 24; h += 6) {
        char b[4];
        snprintf(b, sizeof(b), "%02d", h);
        text(b, 10, 1, bx0 + bw * h / 24, by + 34, hexc(MUTE), 1);
    }
    if (sel.t == gToday) rrect(bx0 + bw * nowMin() / 1440 - 1, by + 2, 2.5f, 30, 1, hexc(0xef4444));
}

static std::string runText(i64 a, i64 b) {
    const struct tm x = tmL(a), y = tmL(b);
    std::string s = std::to_string(x.tm_mday);
    if (x.tm_mon != y.tm_mon || x.tm_year != y.tm_year) s += std::string(" ") + MON3[x.tm_mon];
    if (x.tm_year != y.tm_year) s += " " + std::to_string(x.tm_year + 1900);
    return s + " – " + dShort(b);
}
static void flameDot(float cx, float cy, float r) { rgrad(cx - r, cy - r, r * 2, r * 2, r, hexc(0xfcc04a), hexc(0xf0701c), 1); }

static void calStreaks() {
    const Streaks& s = streaks();
    User& u = U();
    const int N = (int)u.days.size(), rows = std::min(SROWS, (int)s.best.size()), gs = std::min(SGAMES, (int)s.games.size());
    S.ss = std::max(0, std::min(S.ss, rows + gs - 1));
    setTitle(s.now ? plural(s.now, "day") + " in a row" : "Streaks", s.now && !s.today ? "play today to keep it" : "");
    setAcc(hexc(0xf59e0b));
    header("week", "Streaks");
    const float x = VX, y = VY + 66, w = 764, h = 222;
    card(x, y, w, h);
    glow(x + 86, y + 112, 120, withA(hexc(0xffc27a), s.today ? .45f : .15f));
    icon("week", x + 30, y + 54, 112, s.today ? 1 : .4f, s.today ? std::sin(gT * 2.4f) * 2.5f : 0);
    text(std::to_string(s.now), 68, 1, x + 166, y + 66 - lineH(68, 1) * .5f + 14, hexc(INK));
    text(s.now == 1 ? "day in a row" : "days in a row", 19, 1, x + 168, y + 128, hexc(INK));
    text(s.today ? "Today counts already" : s.now ? "Play today to keep it going" : "Play today to start one", 13, 1, x + 168, y + 160, hexc(MUTE));

    const float wx = x + 404, step = 48, cy = y + 118;
    const i64 mon = perStart(1);
    static const char* WD[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    auto played = [&](int i) { const int k = N - 1 - (int)((gToday - mon) / 86400) + i; return k >= 0 && k < N && u.days[k].tot > 0; };
    int cnt = 0;
    for (int i = 0; i < 7; i++) cnt += played(i);
    text("This week", 13, 1, wx, y + 30, hexc(MUTE));
    text(plural(cnt, "day"), 13, 1, wx + step * 7 - 12, y + 30, hexc(INK), 2);
    for (int i = 0; i < 6; i++) if (played(i) && played(i + 1)) rrect(wx + 18 + i * step, cy - 7, step, 14, 0, hexc(0xfddcab));
    for (int i = 0; i < 7; i++) {
        const float cx = wx + 18 + i * step;
        const i64 t = mon + (i64)i * 86400;
        text(WD[i], 12, 1, cx, y + 68, hexc(t == gToday ? INK : MUTE), 1);
        if (played(i)) {
            flameDot(cx, cy, 18);
            softLine(cx - 7, cy + .5f, cx - 2, cy + 5.5f, 3.4f, WHITE);
            softLine(cx - 2, cy + 5.5f, cx + 7.5f, cy - 5, 3.4f, WHITE);
        } else if (t > gToday) circle(cx, cy, 4, hexc(0xd6dbe2));
        else {
            circle(cx, cy, 18, t == gToday ? WHITE : hexc(0xeef1f5));
            if (t == gToday) rring(cx - 18, cy - 18, 36, 36, 18, 2.5f, hexc(0xf5a524));
        }
        text(std::to_string(tmL(t).tm_mday), 12, 1, cx, y + 148, hexc(t == gToday ? INK : MUTE), 1);
    }

    const float y2 = y + h + 12, my = y2 + 106, mx = x + 84, ms = 90;
    card(x, y2, w, VY + VH - y2);
    int nx = 0;
    while (nx < 8 && GOALS[nx] <= s.now) nx++;
    text("Milestones", 13, 1, x + 24, y2 + 20, hexc(MUTE));
    if (nx < 8) text(plural(GOALS[nx] - s.now, "more day") + " until " + std::to_string(GOALS[nx]), 13, 1, x + w - 24, y2 + 20, hexc(INK), 2);
    const float from = nx ? mx + (nx - 1) * ms : x + 24, base = nx ? GOALS[nx - 1] : 0;
    const float to = nx > 7 ? mx + 7 * ms : from + (mx + nx * ms - from) * (s.now - base) / (GOALS[nx] - base);
    rrect(x + 24, my - 4, mx + 7 * ms - x - 24, 8, 4, hexc(0xeceff4));
    if (s.now) rgrad(x + 24, my - 4, std::max(8.f, to - x - 24), 8, 4, hexc(0xfcc04a), hexc(0xf0701c), 2);
    for (int k = 0; k < 8; k++) {
        const float cx = mx + k * ms;
        const bool got = s.hit[k] >= 0;
        circle(cx, my, 31, WHITE);
        if (got) flameDot(cx, my, k == nx ? 22 : 28);
        if (!got || k == nx) rring(cx - 28, my - 28, 56, 56, 28, 3, hexc(k == nx ? 0xf8bf4f : 0xe3e7ec));
        const int pt = GOALS[k] > 99 ? 17 : 20;
        text(std::to_string(GOALS[k]), pt, 1, cx, my - lineH(pt, 1) * .5f, got ? WHITE : hexc(k == nx ? INK : 0xb8bec8), 1);
        if (!got) continue;
        text(dShort(u.days[s.hit[k]].t), 12, 1, cx, my + 42, hexc(INK), 1);
        text(ago(u.days[s.hit[k]].t), 11, 1, cx, my + 61, hexc(MUTE), 1);
    }

    const float rx = VX + 804, rw = 388;
    card(rx, y, rw, 286);
    text("Longest streaks", 13, 1, rx + 20, y + 20, hexc(MUTE));
    if (!rows) {
        text(EMO.at("sleep"), 22, 1, rx + rw / 2, y + 112, hexc(MUTE), 1);
        text("Two days in a row and it starts", 14, 1, rx + rw / 2, y + 150, hexc(MUTE), 1);
    }
    for (int i = 0; i < rows; i++) {
        const DayRun& r = s.best[i];
        const float bx = rx + 14, by = y + 48 + i * 46, bw = rw - 28;
        rrect(bx, by, std::max(70.f, bw * r.n / s.best[0].n), 38, 9, hexc(0xfff0d9));
        const float tw = text(plural(r.n, "day"), 16, 1, bx + 14, midY(by, 38, 16), hexc(INK));
        if (r.a + r.n >= N - 1) icon("week", bx + 22 + tw, by + 10, 18, r.a + r.n == N ? 1 : .4f);
        text(runText(u.days[r.a].t, u.days[r.a + r.n - 1].t), 13, 1, bx + bw - 14, midY(by, 38, 13), hexc(MUTE), 2);
        if (S.ss == i) focusRing(bx, by, bw, 38, 9, 4);
        addHit(bx, by - 4, bw, 46, [i] { if (S.ss == i) streakPress(B_A); else S.ss = i; });
    }
    const float gy = VY + 364;
    card(rx, gy, rw, 150);
    text("Same game every day", 13, 1, rx + 20, gy + 14, hexc(MUTE));
    if (!gs) text("Nothing yet", 14, 1, rx + 20, gy + 48, hexc(MUTE));
    for (int i = 0; i < gs; i++) {
        const DayRun& r = s.games[i];
        const Game& g = u.games[r.gi];
        const float bx = rx + 14, by = gy + 38 + i * 35;
        if (g.icon) roundCover(g.icon, bx + 6, by + 3, 26, 26, 6); else rrect(bx + 6, by + 3, 26, 26, 6, g.col);
        const float tw = textW(plural(r.n, "day"), 14, 1);
        text(plural(r.n, "day"), 14, 1, bx + rw - 42, midY(by, 32, 14), hexc(INK), 2);
        if (r.a + r.n >= N - 1) icon("week", bx + rw - 42 - tw - 22, by + 8, 16, r.a + r.n == N ? 1 : .4f);
        text(g.name, 14, 1, bx + 42, midY(by, 32, 14), hexc(INK), 0, rw - 110 - tw);
        if (S.ss == rows + i) focusRing(bx, by, rw - 28, 32, 9, 3);
        addHit(bx, by - 1, rw - 28, 35, [rows, i] { if (S.ss == rows + i) streakPress(B_A); else S.ss = rows + i; });
    }
}

void calDraw(float dt) {
    calClamp();
    User& u = U();
    Day& d = u.days[S.cd];
    seg(708, VY + 6, {"Month", "Year ring", "Time of day", "Streaks"}, S.cs, [](int i) { S.cs = i; });
    rightHint("Y", "Change view");
    if (S.cs == 3) return calStreaks();
    setTitle(dLong(d.t), d.tot ? dur(d.tot) : "");
    int top = -1, tm = 0;
    for (auto& kv : d.per) if (kv.second > tm) { tm = kv.second; top = kv.first; }
    setAcc(top >= 0 ? u.games[top].col : u.col);
    header("cal", S.cs == 0 ? monthYear(d.t) : S.cs == 1 ? ringTitle(d) : "When you play");
    if (S.cs == 0) calMonth(); else if (S.cs == 1) calRing(dt); else calClock();

    const float rx = VX + 804, rw = 388;
    card(rx, VY + 66, rw, 286);
    text(dLong(d.t), 13, 1, rx + 20, VY + 88, hexc(MUTE));
    text(dur(d.tot), 36, 1, rx + 20, VY + 108, hexc(INK));
    if (!d.tot) { text(EMO.at("sleep"), 18, 1, rx + 20, VY + 168, hexc(MUTE)); text("No play this day", 14, 1, rx + 20, VY + 198, hexc(MUTE)); }
    float ly = VY + 164;
    if (S.cs == 2 || (S.cs == 1 && S.rz == 3)) {
        int show = rowsFor(d.spans.size(), 6);
        for (int i = 0; i < show; i++) {
            Game& g = u.games[d.spans[i].game];
            circle(rx + 26, ly + 10, 5, rc(d.spans[i].game));
            text(g.name, 14, 1, rx + 54, ly + 2, hexc(INK), 0, rw - 180);
            text(hm(d.spans[i].a) + "–" + hm(d.spans[i].b), 13, 1, rx + rw - 20, ly + 3, hexc(MUTE), 2);
            ly += 30;
        }
        moreRow(d.spans.size(), show, rx + 54, ly + 2);
    } else {
        std::vector<std::pair<int, int>> l(d.per.begin(), d.per.end());
        std::sort(l.begin(), l.end(), [](auto& a, auto& b) { return a.second > b.second; });
        int show = rowsFor(l.size(), 6);
        for (int i = 0; i < show; i++) {
            Game& g = u.games[l[i].first];
            circle(rx + 26, ly + 10, 5, S.cs ? rc(l[i].first) : g.col);
            text(g.name, 14, 1, rx + 54, ly + 2, hexc(INK), 0, rw - 160);
            text(dur(l[i].second), 13, 1, rx + rw - 20, ly + 3, hexc(MUTE), 2);
            ly += 30;
        }
        moreRow(l.size(), show, rx + 54, ly + 2);
    }
    int N = (int)u.days.size(), from = std::max(firstPlay(u), N - 365), played = 0, tot = 0;
    for (int i = from; i < N; i++) { if (u.days[i].tot) { played++; tot += u.days[i].tot; } }
    std::string L[4] = {"Days played", "Current streak " + EMO.at("streak"), "Longest streak", "Per day played"};
    std::string V[4] = {std::to_string(played) + " / " + std::to_string(N - from), plural(streaks().now, "day"), plural(streaks().top, "day"), dur(played ? tot / played : 0)};
    for (int k = 0; k < 4; k++) {
        float x = rx + (k % 2) * (rw / 2 + 5), y = VY + 364 + (k / 2) * 80, w = rw / 2 - 5;
        card(x, y, w, 70, 12);
        text(L[k], 13, 1, x + 16, y + 14, hexc(MUTE), 0, w - 24);
        text(V[k], 19, 1, x + 16, y + 36, hexc(INK));
        if (k == 1 || k == 2) addHit(x, y, w, 70, openStreaks);
    }
}

struct Link { const char* ic; Uint32 a, b; const char* t; const char* s; const char* q; bool ph; };
static const Link LINKS[4] = {
    {"code", 0x64748b, 0x1e293b, "Source code", "github.com/Jideeh1/NX-Activity-Log", "The project repository", false},
    {"coffee", 0xff9a76, 0xe5483a, "Support on Ko-fi", "ko-fi.com/jideeh", "Buy Jideeh a coffee", false},
    {"total", 0xc084fc, 0x6d28d9, "Inspired by iiSU", "github.com/iisu-network/iiSU", "UI and UX inspiration", false},
    {"rec", 0x5ec8ff, 0x1d6fd6, "NX Activity Log", "github.com/tallbl0nde/NX-Activity-Log", "Play data reference, by tallbl0nde", false}};
static float qrFlash = -1000;
static void showQR() { qrFlash = gT; toast("Scan the QR code with your phone " + EMO.at("hi")); }

void abPress(int b) {
    if (b == B_LEFT && S.ab % 2) S.ab--;
    else if (b == B_RIGHT && S.ab % 2 == 0) S.ab++;
    else if (b == B_UP && S.ab > 1) S.ab -= 2;
    else if (b == B_DOWN && S.ab < 2) S.ab += 2;
    else if (b == B_A) showQR();
    if (b >= B_LEFT && b <= B_DOWN) qrFlash = -1000;
}

void abDraw(float) {
    const Link& L = LINKS[S.ab];
    setTitle("About", std::string("Activity Log v") + APP_VERSION_STR);
    setAcc(hexc(L.b));
    float x = VX, y = VY, w = 348, h = VH;
    card(x, y, w, h, 12);
    glow(x + w / 2, y + 10, 200, withA(hexc(0xbfe6ff), .6f));
    img(asset("img/logo.png"), x + w / 2 - 61, y + 22, 122, 122);
    text("Activity Log", 27, 1, x + w / 2, y + 150, hexc(INK), 1);
    static const std::string ver = std::string("v") + APP_VERSION_STR;
    const char* chips[3] = {ver.c_str(), "Homebrew", "NRO"};
    float cw[3], tw = 0;
    for (int i = 0; i < 3; i++) { cw[i] = textW(chips[i], 12, 1) + 20; tw += cw[i] + (i ? 6 : 0); }
    float cx = x + w / 2 - tw / 2;
    for (int i = 0; i < 3; i++) {
        rrect(cx, y + 194, cw[i], 24, 6, i ? hexc(0xeef2f7) : hexc(0xefe7fd));
        text(chips[i], 12, 1, cx + cw[i] / 2, midY(y + 194, 24, 12), i ? hexc(MUTE) : hexc(0x7c3aed), 1);
        cx += cw[i] + 6;
    }
    auto lines = wrapText("See where your play time goes: your most-played games, weekly favourites, records and a calendar of every session.", 14, 1, w - 56);
    float ty = y + 234;
    for (auto& l : lines) { text(l, 14, 1, x + w / 2, ty, hexc(MUTE), 1); ty += 22; }
    text(EMO.at("cozy"), 14, 1, x + w / 2, ty + 2, hexc(MUTE), 1);
    float dy = y + h - 112;
    rrect(x + 20, dy, w - 40, 92, 8, hexc(0xf4f6fa));
    rgrad(x + 34, dy + 17, 58, 58, 29, hexc(0xc084fc), hexc(0x22d3ee), 1);
    rring(x + 34, dy + 17, 58, 58, 29, 3, WHITE);
    text("J", 26, 1, x + 63, dy + 46 - lineH(26, 1) * .5f, WHITE, 1);
    text("Made by", 13, 1, x + 106, dy + 14, hexc(MUTE));
    text("Jideeh", 21, 1, x + 106, dy + 32, hexc(INK));
    icon("code", x + 106, dy + 64, 16);
    text("github.com/Jideeh1", 13, 1, x + 128, dy + 63, hexc(MUTE));

    float gx = VX + 362, gy = VY, lw = (1236 - 290 - 12 - gx - 12) / 2, lh = (VH - 56 - 12) / 2;
    for (int i = 0; i < 4; i++) {
        const Link& k = LINKS[i];
        float lx = gx + (i % 2) * (lw + 12), ly = gy + (i / 2) * (lh + 12);
        bool sel = i == S.ab;
        shadow(lx, ly, lw, lh, 8, 12, 5, .16f);
        rgrad(lx, ly, lw, lh, 8, hexc(k.a), hexc(k.b), 1);
        rgrad(lx, ly, lw, lh * .45f, 8, hexc(0xffffff, 60), hexc(0xffffff, 0), 0);
        icon(k.ic, lx + lw - 56, ly + 16, 40);
        float by = ly + lh - 18;
        text(k.s, 12, 1, lx + 18, by - lineH(12, 1), withA(WHITE, .9f), 0, lw - 36);
        by -= lineH(12, 1) + 2;
        text(k.t, 19, 1, lx + 18, by - lineH(19, 1), WHITE, 0, lw - 36);
        by -= lineH(19, 1) + 4;
        if (k.ph) {
            float pw = textW("placeholder", 11, 1) + 14;
            rrect(lx + 18, by - 20, pw, 18, 6, withA(WHITE, .92f));
            text("placeholder", 11, 1, lx + 18 + pw / 2, by - 11 - lineH(11, 1) * .5f, hexc(k.b), 1);
        }
        if (sel) focusRing(lx, ly, lw, lh, 8);
        int idx = i;
        addHit(lx, ly, lw, lh, [idx] { S.ab = idx; showQR(); });
    }
    float qx = 1236 - 290 + 12, qy = VY, qw = 278, qh = VH - 56;
    float fl = gT - qrFlash, on = fl >= 0 && fl < 60 ? 1 : 0;
    card(qx, qy, qw, qh, 12);
    if (on) rring(qx - 3, qy - 3, qw + 6, qh + 6, 15, 3, hexc(L.b));
    rrect(qx, qy, qw, 40, 12, mixc(hexc(L.a), WHITE, .86f));
    rrect(qx, qy + 28, qw, 12, 0, mixc(hexc(L.a), WHITE, .86f));
    text(L.t, 14, 1, qx + qw / 2, midY(qy, 40, 14), mixc(hexc(L.b), hexc(0), .2f), 1);
    float nudge = on ? (1 - easeOut(fl / .5f)) * 4 : 0;
    rrect(qx + qw / 2 - 93, qy + 58 + nudge, 186, 186, 8, WHITE);
    rring(qx + qw / 2 - 93, qy + 58 + nudge, 186, 186, 8, 2, hexc(0xeef1f4));
    char qn[24]; snprintf(qn, sizeof(qn), "img/qr%d.png", S.ab);
    img(asset(qn), qx + qw / 2 - 85, qy + 66 + nudge, 170, 170);
    text(L.q, 15, 1, qx + qw / 2, qy + 260, hexc(INK), 1, qw - 24);
    text("Scan with your phone", 12, 1, qx + qw / 2, qy + 286, hexc(MUTE), 1, qw - 20);
    if (on) text("↑ Scan this with your phone", 12, 1, qx + qw / 2, qy + 310, hexc(L.b), 1);
    float fy = VY + VH - 44;
    rrect(gx, fy, 1236 - gx, 44, 8, withA(WHITE, .78f));
    rring(gx, fy, 1236 - gx, 44, 8, 2, WHITE);
    text("Built with libnx · Homebrew for custom firmware · Not affiliated with Nintendo", 13, 1, gx + 18, midY(fy, 44, 13), hexc(MUTE));
    text(EMO.at("yay") + " thanks for playing!", 13, 1, 1236 - 18, midY(fy, 44, 13), hexc(MUTE), 2);
}
