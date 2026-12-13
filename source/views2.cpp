#include "app.h"

#include <algorithm>
#include <cstdio>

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
}
static void dashH(float x0, float x1, float y, Col c) { for (float x = x0; x < x1; x += 9) rrect(x, y - 1, std::min(5.f, x1 - x), 2, 1, c); }

// =================================================================== records
struct Bucket { std::string lab, lng; int mins = 0; std::map<int, int> per; int played = 0, n = 0; };
static std::vector<Bucket> REC;
static const char* SCALES[3] = {"Days", "Months", "Years"};

static void recBuild() {
    // months/years mode loops every day of the year thru gmtime, doing that 60x a sec was lowkey wasteful
    static int kU = -1, kS = -1;
    if (kU == gUi && kS == S.rs && !REC.empty()) {
        if (S.rb < 0 || S.rb >= (int)REC.size()) S.rb = (int)REC.size() - 1;
        return;
    }
    kU = gUi; kS = S.rs;
    REC.clear();
    User& u = U();
    int N = (int)u.days.size();
    auto add = [&](Bucket& b, const Day& d) {
        b.mins += d.tot; b.n++;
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
        int y0 = tmL(u.days.front().t).tm_year + 1900, y1 = tmL(gToday).tm_year + 1900;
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

    int n = (int)REC.size(), mx = 1, tot = 0;
    for (auto& b : REC) { mx = std::max(mx, b.mins); tot += b.mins; }
    float avg = (float)tot / n;
    const float top = VY + 72, bot = VY + 288, slot = VW / n, bw = std::min(slot * .74f, 90.f);
    for (int i = 0; i < n; i++) {
        float cx = VX + slot * (i + .5f), x = cx - bw / 2;
        bool sel = i == S.rb;
        if (sel) { rrect(x - 4, top - 6, bw + 8, bot - top + 12, 10, withA(WHITE, .9f)); rring(x - 4, top - 6, bw + 8, bot - top + 12, 10, 3, hexc(0xa78bfa)); }
        std::vector<std::pair<int, int>> segs(REC[i].per.begin(), REC[i].per.end());
        std::sort(segs.begin(), segs.end(), [](auto& a, auto& b) { return a.second > b.second; });
        float y = bot;
        for (auto& s : segs) {
            float h = (bot - top) * s.second / mx;
            if (h < 1) continue;
            Col c = u.games[s.first].col;
            if (!sel) c = mixc(c, WHITE, .45f);
            rrect(x, y - h, bw, std::max(2.f, h - 2), std::min(6.f, bw / 3), c);
            y -= h;
        }
        text(REC[i].lab, 12, 1, cx, bot + 10, hexc(sel ? INK : 0xaab1bc), 1);
        int k = i;
        addHit(x - 4, top, bw + 8, bot - top + 30, [k] { S.rb = k; });
    }
    float ay = bot - (bot - top) * avg / mx;
    dashH(VX, VX + VW, ay, hexc(0xb9c0ca));
    std::string al = "Average " + dur((int)std::lround(avg));
    float aw = textW(al, 12, 1) + 16;
    rrect(VX + VW - aw - 4, ay - 11, aw, 22, 11, withA(WHITE, .95f));
    text(al, 12, 1, VX + VW - aw / 2 - 4, ay - lineH(12, 1) * .5f, hexc(MUTE), 1);

    const float cy = VY + 338, ch = 174;
    card(VX, cy, 268, ch);
    text(sb.lng, 13, 1, VX + 20, cy + 22, hexc(MUTE));
    text(dur(sb.mins), 36, 1, VX + 20, cy + 44, hexc(INK));
    if (sb.mins) text(S.rs == 0 ? "Played this day" : std::to_string(sb.played) + " of " + std::to_string(sb.n) + " days played", 13, 1, VX + 20, cy + 100, hexc(MUTE));
    else text(EMO.at("sleep"), 15, 1, VX + 20, cy + 100, hexc(MUTE));

    card(VX + 284, cy, 554, ch);
    text("Games played", 13, 1, VX + 304, cy + 22, hexc(MUTE));
    if (list.empty()) text(EMO.at("sleep"), 16, 1, VX + 304, cy + 70, hexc(MUTE));
    for (int i = 0; i < (int)list.size() && i < 4; i++) {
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
    std::string V[4] = {dur(tot), dur((int)std::lround(avg)), REC[bi].mins ? REC[bi].lng : "–", num(played)};
    for (int i = 0; i < 4; i++) {
        float fx = VX + 874 + (i % 2) * 152, fy = cy + 22 + (i / 2) * 64;
        text(L[i], 13, 1, fx, fy, hexc(MUTE), 0, 145);
        text(V[i], 17, 1, fx, fy + 20, hexc(INK), 0, 148);
    }
}

// =================================================================== calendar
static const Uint32 HEAT[5] = {0xfde9c4, 0xfbd796, 0xf8bf4f, 0xee9a1a, 0xc25a0c};
static int heatLv(int m) { return m < 30 ? 0 : m < 60 ? 1 : m < 120 ? 2 : m < 240 ? 3 : 4; }

static void calClamp() {
    int N = (int)U().days.size();
    if (S.cd < 0 || S.cd >= N) S.cd = N - 1;
    if (S.cs == 2) S.cd = std::max(N - 30, S.cd);
}

void calPress(int b) {
    calClamp();
    int N = (int)U().days.size();
    if (b == B_Y) { S.cs = (S.cs + 1) % 3; static const char* n[3] = {"Month", "Year ring", "Time of day"}; toast(n[S.cs]); }
    else if (b == B_LEFT) S.cd--;
    else if (b == B_RIGHT) S.cd++;
    else if (b == B_UP && S.cs != 2) S.cd -= 7;
    else if (b == B_DOWN && S.cs != 2) S.cd += 7;
    S.cd = std::max(0, std::min(N - 1, S.cd));
    calClamp();
}

// day cell fills up like a lil glass of water the more u played. the wobbly top is just a sine wave, nothing crazy
static void liquidCell(float x, float y, float w, float h, int mins, bool dim, int dayNum, bool sel, int seed) {
    rrect(x, y, w, h, 8, withA(WHITE, dim ? .35f : .75f));
    if (mins > 0 && !dim) {
        Col c = hexc(HEAT[heatLv(mins)]);
        float f = clampf(.22f + .78f * mins / 300.f, .22f, 1.f), fh = h * f;
        float top = y + h - fh;
        clip(x, y, w, h);
        rrect(x, top + 5, w, fh - 5, 8, c);
        const int SEG = 16;
        for (int i = 0; i < SEG; i++) {
            float x0 = x + w * i / SEG, x1 = x + w * (i + 1) / SEG;
            float ph = gT * 1.6f + seed * .7f;
            float y0 = top + 3 + std::sin(ph + i * .55f) * 2.6f, y1 = top + 3 + std::sin(ph + (i + 1) * .55f) * 2.6f;
            quad(x0, y0, x1, y1, x1, top + 6, x0, top + 6, c);
        }
        noclip();
    }
    bool darkText = mins > 0 && heatLv(mins) >= 3 && !dim;
    if (sel) {
        circle(x + 15, y + 15, 10, hexc(0x8b5cf6));
        text(std::to_string(dayNum), 12, 1, x + 15, y + 15 - lineH(12, 1) * .5f, WHITE, 1);
    } else text(std::to_string(dayNum), 13, 1, x + 10, y + 7, darkText ? withA(WHITE, .9f) : hexc(dim ? 0xb8bec8 : MUTE));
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
        bool inMonth = tmL(t).tm_mon == st.tm_mon, future = t > gToday, valid = di >= 0 && di < N;
        int mins = valid ? u.days[di].tot : 0;
        bool s = di == S.cd;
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

static void calRing() {
    User& u = U();
    int N = (int)u.days.size();
    const float cx = VX + 382, cy = VY + 278, r0 = 88;
    int from = std::max(0, N - 365);
    for (float a = 0; a < 6.283f; a += .07f) circle(cx + std::cos(a) * (r0 - 4), cy + std::sin(a) * (r0 - 4), 1.2f, hexc(0xcfd5de));
    for (int i = from; i < N; i++) {
        Day& d = u.days[i];
        struct tm t = tmL(d.t);
        float a = (-90 + t.tm_yday / 365.f * 360) * 3.14159f / 180;
        float ca = std::cos(a), sa = std::sin(a);
        if (!d.tot) { circle(cx + ca * (r0 + 4), cy + sa * (r0 + 4), 1.2f, hexc(0xd6dbe2)); continue; }
        int top = d.per.begin()->first, tm = 0;
        for (auto& kv : d.per) if (kv.second > tm) { tm = kv.second; top = kv.first; }
        float len = 10 + std::min(1.f, d.tot / 300.f) * 150;
        bool s = i == S.cd;
        line(cx + ca * (r0 + 2), cy + sa * (r0 + 2), cx + ca * (r0 + 2 + len), cy + sa * (r0 + 2 + len), s ? 4.5f : 2.4f, withA(u.games[top].col, s ? 1 : .8f));
    }
    {
        struct tm t = tmL(u.days[S.cd].t);
        float a = (-90 + t.tm_yday / 365.f * 360) * 3.14159f / 180;
        circle(cx + std::cos(a) * (r0 - 4), cy + std::sin(a) * (r0 - 4), 6, hexc(0x8b5cf6));
        circle(cx + std::cos(a) * (r0 - 4), cy + std::sin(a) * (r0 - 4), 2.5f, WHITE);
    }
    struct tm nowt = tmL(gToday);
    for (int k = 0; k < 12; k++) {
        float a = (-90 + (k * 30.4f + 15) / 365.f * 360) * 3.14159f / 180;
        bool cur = k == nowt.tm_mon;
        text(MON3[k], 13, 1, cx + std::cos(a) * 232, cy + std::sin(a) * 232 - lineH(13, 1) * .5f, hexc(cur ? INK : MUTE), 1);
    }
    Day& d = u.days[S.cd];
    text(dLong(d.t), 12, 1, cx, cy - 26, hexc(MUTE), 1);
    text(dur(d.tot), 26, 1, cx, cy - 6, hexc(INK), 1);
}

static void calClock() {
    User& u = U();
    int N = (int)u.days.size();
    const float x0 = VX + 52, x1 = VX + 736, y0 = VY + 74, y1 = VY + 468;
    int from = std::max(0, N - 30), n = N - from;
    float colW = (x1 - x0) / 30;
    rrect(x0, y0, x1 - x0, y1 - y0, 8, withA(WHITE, .5f));
    rrect(x0, y0, x1 - x0, (y1 - y0) * 6 / 24, 8, hexc(0xe6eaf2, 200));
    rrect(x0, y0 + (y1 - y0) * 22 / 24, x1 - x0, (y1 - y0) * 2 / 24, 8, hexc(0xe6eaf2, 200));
    for (int h = 0; h <= 24; h += 6) {
        float y = y0 + (y1 - y0) * h / 24;
        char b[8]; snprintf(b, sizeof(b), "%02d:00", h);
        text(b, 12, 1, x0 - 10, y - lineH(12, 1) * .5f, hexc(MUTE), 2);
        if (h && h < 24) dashH(x0, x1, y, hexc(0xd5dbe3));
    }
    for (int k = 0; k < n; k++) {
        int i = from + k;
        float cx = x0 + colW * (k + .5f);
        bool s = i == S.cd;
        if (s) { rrect(cx - colW / 2 + 1, y0 - 4, colW - 2, y1 - y0 + 8, 8, withA(WHITE, .9f)); rring(cx - colW / 2 + 1, y0 - 4, colW - 2, y1 - y0 + 8, 8, 3, hexc(0xa78bfa)); }
        for (auto& sp : u.days[i].spans) {
            float ya = y0 + (y1 - y0) * sp.a / 1440.f, yb = y0 + (y1 - y0) * sp.b / 1440.f;
            rrect(cx - colW * .3f, ya, colW * .6f, std::max(4.f, yb - ya), 4, u.games[sp.game].col);
        }
        struct tm t = tmL(u.days[i].t);
        text(std::to_string(t.tm_mday), 11, 1, cx, y1 + 8, hexc(s ? INK : MUTE), 1);
        if (t.tm_wday == 1) text("Mon", 10, 1, cx, y1 + 24, hexc(0xaab1bc), 1);
        addHit(cx - colW / 2, y0, colW, y1 - y0 + 30, [i] { S.cd = i; });
    }
}

void calDraw(float) {
    calClamp();
    User& u = U();
    Day& d = u.days[S.cd];
    setTitle(dLong(d.t), d.tot ? dur(d.tot) : "");
    int top = -1, tm = 0;
    for (auto& kv : d.per) if (kv.second > tm) { tm = kv.second; top = kv.first; }
    setAcc(top >= 0 ? u.games[top].col : u.col);
    static const char* TT[3] = {"", "Last 12 months", "When you play"};
    header("cal", S.cs == 0 ? monthYear(d.t) : TT[S.cs]);
    seg(708, VY + 6, {"Month", "Year ring", "Time of day"}, S.cs, [](int i) { S.cs = i; });
    rightHint("Y", "Change view");
    if (S.cs == 0) calMonth(); else if (S.cs == 1) calRing(); else calClock();

    const float rx = VX + 804, rw = 388;
    card(rx, VY + 66, rw, 286);
    text(dLong(d.t), 13, 1, rx + 20, VY + 88, hexc(MUTE));
    text(dur(d.tot), 36, 1, rx + 20, VY + 108, hexc(INK));
    if (!d.tot) { text(EMO.at("sleep"), 18, 1, rx + 20, VY + 168, hexc(MUTE)); text("No play this day", 14, 1, rx + 20, VY + 198, hexc(MUTE)); }
    float ly = VY + 164;
    if (S.cs == 2) {
        for (size_t i = 0; i < d.spans.size() && i < 6; i++) {
            Game& g = u.games[d.spans[i].game];
            circle(rx + 26, ly + 10, 5, g.col);
            text(g.name, 14, 1, rx + 54, ly + 2, hexc(INK), 0, rw - 180);
            text(hm(d.spans[i].a) + "–" + hm(d.spans[i].b), 13, 1, rx + rw - 20, ly + 3, hexc(MUTE), 2);
            ly += 30;
        }
    } else {
        std::vector<std::pair<int, int>> l(d.per.begin(), d.per.end());
        std::sort(l.begin(), l.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t i = 0; i < l.size() && i < 6; i++) {
            Game& g = u.games[l[i].first];
            circle(rx + 26, ly + 10, 5, g.col);
            text(g.name, 14, 1, rx + 54, ly + 2, hexc(INK), 0, rw - 160);
            text(dur(l[i].second), 13, 1, rx + rw - 20, ly + 3, hexc(MUTE), 2);
            ly += 30;
        }
    }
    int N = (int)u.days.size(), from = std::max(0, N - 365), played = 0, tot = 0, longest = 0, run = 0;
    for (int i = from; i < N; i++) { if (u.days[i].tot) { played++; tot += u.days[i].tot; } }
    for (int i = 0; i < N; i++) { run = u.days[i].tot ? run + 1 : 0; longest = std::max(longest, run); }
    int cur = 0, i = N - 1;
    if (i >= 0 && !u.days[i].tot) i--;
    while (i >= 0 && u.days[i].tot) { cur++; i--; }
    std::string L[4] = {"Days played", "Current streak " + EMO.at("streak"), "Longest streak", "Daily average"};
    std::string V[4] = {std::to_string(played) + " / " + std::to_string(N - from), std::to_string(cur) + (cur == 1 ? " day" : " days"),
                        std::to_string(longest) + (longest == 1 ? " day" : " days"), dur(played ? tot / played : 0)};
    for (int k = 0; k < 4; k++) {
        float x = rx + (k % 2) * (rw / 2 + 5), y = VY + 364 + (k / 2) * 80, w = rw / 2 - 5;
        card(x, y, w, 70, 12);
        text(L[k], 13, 1, x + 16, y + 14, hexc(MUTE), 0, w - 24);
        text(V[k], 19, 1, x + 16, y + 36, hexc(INK));
    }
}

// =================================================================== about
struct Link { const char* ic; Uint32 a, b; const char* t; const char* s; const char* q; bool ph; };
static const Link LINKS[4] = {
    {"code", 0x64748b, 0x1e293b, "Source code", "github.com/Jideeh1/NX-Activity-Log", "The project repository", false},
    {"coffee", 0xff9a76, 0xe5483a, "Support on Ko-fi", "ko-fi.com/jideeh", "Buy Jideeh a coffee", false},
    {"total", 0xc084fc, 0x6d28d9, "Inspired by iiSU", "github.com/iisu-network/iiSU", "UI and UX inspiration", false},
    {"rec", 0x5ec8ff, 0x1d6fd6, "NX Activity Log", "github.com/tallbl0nde/NX-Activity-Log", "Play data reference, by tallbl0nde", false}};
static float qrFlash = -10;
static void showQR() { qrFlash = gT; toast("Scan the QR code with your phone " + EMO.at("hi")); }

void abPress(int b) {
    if (b == B_LEFT && S.ab % 2) S.ab--;
    else if (b == B_RIGHT && S.ab % 2 == 0) S.ab++;
    else if (b == B_UP && S.ab > 1) S.ab -= 2;
    else if (b == B_DOWN && S.ab < 2) S.ab += 2;
    else if (b == B_A) showQR();
    if (b >= B_LEFT && b <= B_DOWN) qrFlash = -10;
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
