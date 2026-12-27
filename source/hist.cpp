#include "album.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

static float midY(float y, float h, int pt, int kind = 1) { return y + h / 2 - lineH(pt, kind) * .5f; }
static void dashH(float x0, float x1, float y, Col c) { dashRow(x0, x1, y, 9, 5, c); }
static void emptyBox(const std::string& emo, const std::string& msg, float cx, float cy) {
    text(emo, 26, 1, cx, cy - 34, hexc(MUTE), 1);
    text(msg, 16, 1, cx, cy + 6, hexc(MUTE), 1);
}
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
static void backdrop() {
    if (gBlurTex) {
        img(gBlurTex, 0, 0, 1280, 720);
        rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .45f));
    } else rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .93f));
}
std::string plural(int n, const std::string& w) { return std::to_string(n) + " " + w + (n == 1 ? "" : "s"); }
static const char* MON3[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

struct HBucket { i64 t; int mins = 0, days = 0, sess = 0, a = 1440, z = 0; };
static std::vector<HBucket> histAll, histRank;
static std::string histKey;
static i64 histSelT = -1;
static Anim histA, histPan, histGrow;
static const char* HSCALE[4] = {"Days", "Weeks", "Months", "Years"};
static const char* HSORT[3] = {"Timeline", "Most played", "Least played"};
static const char* HUNIT[4] = {"day", "week", "month", "year"};
static const int HVIS[4] = {30, 26, 24, 10};

static i64 bucketOf(i64 t, int s) {
    struct tm m = tmL(t);
    if (s == 0) return t;
    if (s == 1) return t - (i64)((m.tm_wday + 6) % 7) * 86400;
    return dateL(m.tm_year + 1900, s == 2 ? m.tm_mon + 1 : 1, 1);
}
static i64 bucketNext(i64 t, int s) {
    if (s < 2) return t + (s ? 7 : 1) * 86400;
    struct tm m = tmL(t);
    return s == 2 ? dateL(m.tm_year + 1900, m.tm_mon + 2, 1) : dateL(m.tm_year + 1901, 1, 1);
}
static std::vector<HBucket>& histList() { return S.ho ? histRank : histAll; }
static Anim albA, albScroll;
void histDrop() { histA.set(0); albA.set(0); playDrop(); }
float histShown() { return histA.v; }
float albShown() { return albA.v; }

void openHist(int scale) {
    platMark("history");
    S.hist = true;
    S.ho = 0;
    histKey.clear();
    histSelT = -1;
    histGrow.set(0);
    requestBlur();
    if (scale >= 0) S.hs = scale;
}
static void histPick(int i) {
    auto& L = histList();
    if (L.empty()) return;
    S.hi = std::max(0, std::min(i, (int)L.size() - 1));
    histSelT = L[S.hi].t;
}
// keep the exact day while the picked bar still has it. rounding down every zoom made years > days > years land on last year, grabe
static void histHold() {
    auto& L = histList();
    if (!L.empty() && (histSelT < 0 || bucketOf(histSelT, S.hs) != L[S.hi].t)) histSelT = L[S.hi].t;
}

static void histBuild() {
    int gi = detGame();
    char kb[96];
    snprintf(kb, sizeof(kb), "%d|%d|%d|%d|%d", gDataGen, gUi, gi, S.hs, S.ho);
    if (histKey == kb) return;
    int oldGi = -1, oldHs = -1;
    if (!histKey.empty()) { int a, b, c, d, e; if (sscanf(histKey.c_str(), "%d|%d|%d|%d|%d", &a, &b, &c, &d, &e) == 5) { oldGi = c; oldHs = d; } }
    if (oldGi != gi || oldHs != S.hs) histGrow.set(0);
    histKey = kb;
    std::map<i64, HBucket> m;
    i64 first = -1, late = -1;
    for (auto& d : U().days) {
        i64 k = bucketOf(d.t, S.hs), was = late;
        late = -1;
        auto f = d.per.find(gi);
        if (f == d.per.end() || !f->second) continue;
        if (first < 0) first = k;
        HBucket& b = m.emplace(k, HBucket{k}).first->second;
        b.mins += f->second;
        b.days++;
        for (auto& sp : d.spans)
            if (sp.game == gi) {
                if (sp.a || was != k) b.sess++;   // 11pm to 1am is one session not two. unless midnight starts a new bar, then both bars get it
                if (sp.b >= 1440) late = k;
                b.a = std::min(b.a, sp.a); b.z = std::max(b.z, sp.b);
            }
    }
    histAll.clear();
    if (first >= 0)
        for (i64 t = first, end = bucketOf(gToday, S.hs); t <= end; t = bucketNext(t, S.hs)) {
            auto f = m.find(t);
            histAll.push_back(f != m.end() ? f->second : HBucket{t});
        }
    histRank.clear();
    for (auto& b : histAll) if (b.mins) histRank.push_back(b);
    std::stable_sort(histRank.begin(), histRank.end(), [](const HBucket& a, const HBucket& b) {
        if (a.mins != b.mins) return S.ho == 2 ? a.mins < b.mins : a.mins > b.mins;
        return a.t > b.t;
    });
    auto& L = histList();
    i64 want = histSelT < 0 ? -1 : bucketOf(histSelT, S.hs);
    int i = -1;
    if (want >= 0) for (int j = 0; j < (int)L.size(); j++) if (L[j].t == want) { i = j; break; }
    if (i < 0) {
        if (S.ho) i = 0;
        else if (want < 0) { i = (int)L.size() - 1; while (i > 0 && !L[i].mins) i--; }
        else { i = 0; for (int j = 0; j < (int)L.size(); j++) if (L[j].t <= want) i = j; }
    }
    S.hi = std::max(0, std::min(i, std::max(0, (int)L.size() - 1)));
    int V = HVIS[S.hs];
    histPan.set(clampf(S.ho ? S.hi - 1 : S.hi - V + 3, 0, std::max(0, (int)L.size() - V)));
}

static std::string histLabel(const HBucket& b) {
    if (S.hs == 0) return dLong(b.t);
    if (S.hs == 1) return "Week of " + dShort(b.t);
    if (S.hs == 2) return monthYear(b.t);
    return std::to_string(tmL(b.t).tm_year + 1900);
}
static std::string histSub(const HBucket& b) {
    if (!b.mins) return "Not played";
    if (S.hs == 0) return plural(b.sess, "session") + " · " + hm(b.a) + "–" + hm(b.z);
    return plural(b.days, "day") + " played · " + plural(b.sess, "session");
}

static void histToCal() {
    auto& L = histList();
    if (L.empty()) return;
    i64 t = L[S.hi].t;
    int hs = S.hs;
    int di = std::max(0, std::min(dayIndex(t), (int)U().days.size() - 1));
    closeDet();
    setView(3);
    S.cd = di;
    if (hs == 0) { S.cs = 1; S.rz = 3; }
    else if (hs == 1) { S.cs = 1; S.rz = 2; }
    else if (hs == 2) S.cs = 0;
    else { S.cs = 1; S.rz = 0; }
}

void histPress(int b) {
    histBuild();
    int V = HVIS[S.hs];
    if (b == B_B) S.hist = false;
    else if (b == B_LEFT) histPick(S.hi - 1);
    else if (b == B_RIGHT) histPick(S.hi + 1);
    else if (b == B_L || b == B_R) histPick(S.hi + (b == B_R ? V : -V));
    else if (b == B_UP && S.hs > 0) { histHold(); S.hs--; }
    else if (b == B_DOWN && S.hs < 3) { histHold(); S.hs++; }
    else if (b == B_Y) {
        histHold();
        S.ho = (S.ho + 1) % 3;
        std::string s = HSORT[S.ho];
        for (auto& c : s) c = (char)tolower(c);
        toast("Sorted by " + s);
    } else if (b == B_A) histToCal();
}

static int niceMax(int v) {
    static const int steps[] = {15, 30, 60, 120, 180, 240, 360, 480, 600, 900, 1200, 1800, 2400, 3000, 6000, 12000, 24000, 60000};
    for (int s : steps) if (s * 4 >= v) return s;
    return (int)std::ceil(v / 4.0 / 60000) * 60000;
}

void histDraw(float dt) {
    histA.t = S.hist && S.det ? 1.f : 0.f;
    histA.step(dt, 11);
    if (histA.v < .01f) return;
    histBuild();
    User& u = U();
    int gi = detGame();
    if (gi >= (int)u.games.size()) return;
    Game& g = u.games[gi];
    auto& L = histList();
    int n = (int)L.size(), V = HVIS[S.hs];
    bool live = S.hist;
    float k = clampf(histA.v, 0, 1), sa = gAlpha;
    gAlpha *= k;
    backdrop();
    if (live) addHit(0, 0, 1280, 720, [] { S.hist = false; });
    const float W = 1060, H = 628, X = 640 - W / 2, Y = 46 + (1 - easeOut(k)) * 20;
    shadow(X, Y, W, H, 24, 30, 12, .16f);
    rrect(X, Y, W, H, 24, withA(WHITE, .95f));
    rring(X, Y, W, H, 24, 2.5f, WHITE);
    if (live) addHit(X, Y, W, H, [] {});
    framed(g.icon, g.col, g.ini, X + 28, Y + 24, 56, 56, 10, 3);
    text("Play history", 24, 1, X + 100, Y + 24, hexc(INK));
    text(g.name, 14, 1, X + 100, Y + 58, hexc(MUTE), 0, 360);
    float sw = 8;
    for (auto s : HSCALE) sw += textW(s, 14, 1) + 30;
    seg(X + W - 30 - sw / 2, Y + 30, {HSCALE[0], HSCALE[1], HSCALE[2], HSCALE[3]}, S.hs, [](int i) { histHold(); S.hs = i; });
    btGlyph("▲▼", X + W - 30 - sw - 30, Y + 41.5f, hexc(MUTE));

    int tot = 0, cnt = 0;
    const HBucket* best = nullptr;
    for (auto& b : histAll) if (b.mins) { tot += b.mins; cnt++; if (!best || b.mins > best->mins) best = &b; }
    float avg = cnt ? (float)tot / cnt : 0;
    float SY = Y + 98;
    std::string cl[4] = {"Total", std::string("Average ") + HUNIT[S.hs], std::string("Best ") + HUNIT[S.hs], plural(cnt, HUNIT[S.hs]) + " with play"};
    std::string cv[4] = {dur(tot), dur((int)std::lround(avg)), best ? dur(best->mins) : "–", best ? "Best: " + histLabel(*best) : "–"};
    float SW = W - 56, cw[5] = {SW * .17f, SW * .19f, SW * .17f, SW * .27f, SW * .2f};
    rrect(X + 28, SY, SW, 58, 14, hexc(0xf5f6fa));
    float cx = X + 28;
    for (int i = 0; i < 4; i++) {
        if (i) rrect(cx, SY + 14, 2, 30, 1, hexc(0xd3d9e1));
        text(cl[i], 12, 1, cx + 18, SY + 10, hexc(MUTE), 0, cw[i] - 30);
        text(cv[i], i == 3 ? 14 : 18, 1, cx + 18, SY + (i == 3 ? 31 : 28), hexc(INK), 0, cw[i] - 30);
        cx += cw[i];
    }
    rrect(cx, SY + 14, 2, 30, 1, hexc(0xd3d9e1));
    btGlyph("Y", cx + 18, SY + 18.5f, hexc(INK));
    text("Sort", 12, 1, cx + 48, SY + 10, hexc(MUTE));
    text(HSORT[S.ho], 15, 1, cx + 48, SY + 28, hexc(S.ho ? 0x7c3aed : INK));
    if (live) addHit(cx, SY, cw[4], 58, [] { histPress(B_Y); });

    const float GX = X + 28, GY = SY + 74, GW = W - 56, GH = 286, px0 = GX + 64, px1 = GX + GW - 34, top = GY + 46, bot = GY + GH - 54;
    rrect(GX, GY, GW, GH, 16, hexc(0xf7f8fb));
    if (!n) emptyBox(EMO.at("sleep"), "No sessions recorded for this game", 640, GY + GH / 2);
    int mx = 1;
    for (auto& b : L) mx = std::max(mx, b.mins);
    int step = niceMax(mx);
    float ymax = step * 4.f;
    histGrow.t = 1;
    histGrow.step(dt, 7);
    float grow = easeOut(clampf(histGrow.v, 0, 1));
    for (int i = 0; i <= 4; i++) {
        float y = bot - (bot - top) * i / 4;
        if (i) dashH(px0, px1, y, hexc(0xe2e6ec));
        else rrect(px0, y - 1, px1 - px0, 2, 1, hexc(0xd5dbe3));
        int v = step * i;
        text(!v ? "0" : v % 60 ? dur(v) : num(v / 60) + "h", 11, 1, px0 - 12, y - lineH(11, 1) * .5f, hexc(MUTE), 2);
    }
    if (avg > 0 && !S.ho) {
        float ay = bot - (bot - top) * avg / ymax * grow;
        dashRow(px0, px1, ay, 12, 6, withA(g.col, .55f));
        text("avg", 11, 1, px1 + 4, ay - lineH(11, 1) * .5f, mixc(g.col, hexc(INK), .3f));
    }
    if (n) {
        float slot = (px1 - px0) / V;
        float st = histPan.t;
        if (S.hi < st + 1) st = S.hi - 1.f;
        if (S.hi > st + V - 2) st = (float)(S.hi - V + 2);
        histPan.t = clampf(st, 0, (float)std::max(0, n - V));
        histPan.step(dt, 12);
        float pan = histPan.v, bw = std::min(34.f, slot * .64f);
        int lstep = std::max(1, (int)std::ceil(46 / slot));
        clip(px0 - 4, top - 60, px1 - px0 + 8, bot - top + 60 + 48);
        int lastMon = -1;
        struct Mark { float x; int y, m; };
        std::vector<Mark> marks;
        float selX = -1, selTop = 0;
        for (int i = std::max(0, (int)std::floor(pan) - 1); i < std::min(n, (int)std::ceil(pan + V) + 1); i++) {
            const HBucket& b = L[i];
            float x = px0 + (i - pan + .5f) * slot, h = (bot - top) * b.mins / ymax * grow;
            bool on = i == S.hi;
            if (on) rrect(x - slot / 2 + 2, top - 8, slot - 4, bot - top + 8, 8, withA(g.col, .1f));
            if (b.mins) {
                float hh = std::max(4.f, h), r = std::min(8.f, bw / 2);
                Col lo = on ? g.col : mixc(g.col, WHITE, .38f);
                if (on) shadow(x - bw / 2, bot - hh, bw, hh, r, 10, 3, .18f);
                rgrad(x - bw / 2, bot - hh, bw, hh, r, on ? mixc(g.col, WHITE, .15f) : mixc(g.col, WHITE, .5f), lo, 0);
                rrect(x - bw / 2, bot - std::min(hh, r), bw, std::min(hh, r), 0, lo);
                if (on) { selX = x; selTop = bot - hh; }
            } else {
                rrect(x - std::min(5.f, bw / 2), bot - 3, std::min(10.f, bw), 3, 1.5f, hexc(on ? 0xa6aebb : 0xdde2e8));
                if (on) { selX = x; selTop = bot - 3; }
            }
            if (S.ho && i < 3 && b.mins) medal("total", i + 1, x - 12, bot - h - 30, 24);
            struct tm tm = tmL(b.t);
            if (S.ho) {
                // #100 beside #101 dont fit, kaya salitan. the picked one gets the space
                std::string lab = "#" + std::to_string(i + 1);
                if (on || textW(lab, 11, 1) + 5 < slot || (i % 2 == 0 && std::abs(i - S.hi) != 1)) text(lab, 11, 1, x, bot + 8, hexc(on ? INK : MUTE), 1);
            } else {
                std::string lab = S.hs < 2 ? std::to_string(tm.tm_mday) : S.hs == 2 ? MON3[tm.tm_mon] : std::to_string(tm.tm_year + 1900);
                if (i % lstep == 0 || on) text(lab, 11, 1, x, bot + 8, hexc(on ? INK : MUTE), 1);
                int grp = S.hs < 2 ? (tm.tm_year + 1900) * 12 + tm.tm_mon : S.hs == 2 ? tm.tm_year + 1900 : -1;
                if (grp >= 0 && grp != lastMon) marks.push_back({std::max(px0, x - slot / 2 + 2), tm.tm_year + 1900, tm.tm_mon});
                lastMon = grp;
            }
            if (live) addHit(x - slot / 2, top - 40, slot, bot - top + 76, [i] { if (S.hi == i) histToCal(); else histPick(i); });
        }
        bool yearSaid = false;
        for (size_t i = 0; i < marks.size(); i++) {
            const Mark& m = marks[i];
            std::string s = S.hs == 2 ? std::to_string(m.y) : MON3[m.m] + (m.m && yearSaid ? "" : " " + std::to_string(m.y));
            if (m.x + textW(s, 11, 1) + 8 > (i + 1 < marks.size() ? marks[i + 1].x : px1 + 12)) continue;
            text(s, 11, 1, m.x, bot + 26, hexc(0x9aa2ae));
            yearSaid = true;
        }
        noclip();
        if (selX >= 0) {
            const HBucket& b = L[S.hi];
            std::string l1 = histLabel(b), l2 = b.mins ? dur(b.mins) : "No play";
            float tw = std::max(textW(l1, 12, 1), textW(l2, 16, 1)) + 28;
            float bx = clampf(selX - tw / 2, GX + 8, GX + GW - 8 - tw), by = std::max(GY + 6, selTop - 62);
            float tipx = clampf(selX, bx + 14, bx + tw - 14);
            shadow(bx, by, tw, 50, 12, 10, 3, .12f);
            rrect(bx, by, tw, 50, 12, hexc(INK));
            tri(tipx - 6, by + 50, tipx + 6, by + 50, tipx, by + 56, hexc(INK));
            text(l1, 12, 1, bx + 14, by + 8, withA(WHITE, .7f), 0, tw - 20);
            text(l2, 16, 1, bx + 14, by + 25, WHITE);
        }
        if (n > V) {
            float tw2 = px1 - px0, kw = std::max(30.f, tw2 * V / n), kx = px0 + (tw2 - kw) * pan / std::max(1, n - V);
            rrect(px0, GY + GH - 12, tw2, 4, 2, hexc(0xe6e9ee));
            rrect(kx, GY + GH - 12, kw, 4, 2, withA(g.col, .8f));
        }
    }

    float DY = GY + GH + 14, DH = Y + H - 58 - DY;
    if (n) {
        const HBucket& b = L[S.hi];
        rrect(X + 28, DY, W - 56, DH, 14, hexc(0xf5f6fa));
        text(histLabel(b), 19, 1, X + 46, DY + 14, hexc(INK), 0, 400);
        text(histSub(b), 13, 1, X + 46, DY + 44, hexc(MUTE), 0, 400);
        text(b.mins ? dur(b.mins) : "–", 28, 1, X + W - 46, DY + 12, hexc(INK), 2);
        if (b.mins && avg > 0) {
            int p = (int)std::lround((b.mins / avg - 1) * 100);
            bool up = p >= 0;
            std::string s = (up ? "+" : "") + std::to_string(p) + "% vs avg";
            float w2 = textW(s, 12, 1) + 20;
            rrect(X + W - 46 - w2, DY + 52, w2, 22, 11, hexc(up ? 0xdcfce7 : 0xfee2e2));
            text(s, 12, 1, X + W - 46 - w2 / 2, DY + 63 - lineH(12, 1) * .5f, hexc(up ? 0x15803d : 0xb91c1c), 1);
        }
        float mx0 = X + 470, mw = 330, my = DY + 26;
        if (S.hs == 0) {
            rrect(mx0, my, mw, 16, 8, hexc(0xe6e9ee));
            int di = dayIndex(b.t);
            if (di >= 0 && di < (int)u.days.size())
                for (auto& sp : u.days[di].spans)
                    if (sp.game == gi) rrect(mx0 + mw * sp.a / 1440, my, std::max(5.f, mw * (sp.b - sp.a) / 1440), 16, 5, g.col);
            for (int h : {0, 6, 12, 18, 24}) {
                char hb[4];
                snprintf(hb, sizeof(hb), "%02d", h);
                text(hb, 10, 1, mx0 + mw * h / 24, my + 22, hexc(MUTE), 1);
            }
        } else if (S.hs == 1) {
            static const char* WK[7] = {"M", "T", "W", "T", "F", "S", "S"};
            for (int i = 0; i < 7; i++) {
                int di = dayIndex(b.t + (i64)i * 86400), v = 0;
                if (di >= 0 && di < (int)u.days.size()) { auto f = u.days[di].per.find(gi); if (f != u.days[di].per.end()) v = f->second; }
                float x = mx0 + i * (mw / 7) + mw / 14;
                float hh = v ? 4 + 26 * std::min(1.f, v / std::max(60.f, b.mins / 2.f)) : 3;
                rrect(x - 9, my + 28 - hh, 18, hh, 4, v ? g.col : hexc(0xdde2e8));
                text(WK[i], 10, 1, x, my + 32, hexc(MUTE), 1);
            }
        } else text(std::to_string((int)std::lround(100.0 * b.mins / std::max({1, tot, g.mins}))) + "% of all your time in this game", 13, 1, mx0, my + 6, hexc(MUTE));
    }

    float fy = Y + H - 42;
    text("Pick a bar, A opens it in the calendar", 13, 1, X + 30, fy - lineH(13, 1) * .5f + 10, hexc(MUTE));
    std::vector<std::pair<std::string, std::string>> Hn = {{"◀▶", "Move"}, {"▲▼", "Range"}, {"Y", "Sort"}, {"A", "Calendar"}, {"B", "Back"}};
    float hw = 0;
    for (auto& h : Hn) hw += 27 + textW(h.second, 14, 1) + 22;
    float hx = X + W - 30 - hw + 22;
    for (auto& h : Hn) {
        float iw = hintItem(h.first, h.second, hx, fy, hexc(INK));
        std::string kk = h.first;
        if (live) addHit(hx, fy - 4, iw, 30, [kk] { histPress(kk == "Y" ? B_Y : kk == "B" ? B_B : kk == "A" ? B_A : kk == "◀▶" ? B_RIGHT : B_DOWN); });
        hx += iw + 22;
    }
    gAlpha = sa;
}

static std::map<u64v, std::vector<SnapP>> gShots;
static u64v gAlbId = 0;
static const float ALBW = 1060, THUMBW = (ALBW - 56 - 40) / 3;

static std::vector<SnapP>& shotsFor(u64v id) {
    auto it = gShots.find(id);
    if (it != gShots.end()) return it->second;
    std::vector<SnapP>& v = gShots[id];
    for (auto& s : platAlbumList(id)) { v.push_back(std::make_shared<Snap>()); v.back()->shot = s; }
    return v;
}
int albCount(u64v id) { return (int)shotsFor(id).size(); }
std::vector<SnapP>& albList() { return shotsFor(gAlbId); }
static bool sameShot(const AlbumShot& a, const AlbumShot& b) { return !memcmp(a.id, b.id, sizeof(a.id)); }
int albFind(const AlbumShot& s) {
    std::vector<SnapP>& v = albList();
    for (int i = 0; i < (int)v.size(); i++) if (sameShot(v[i]->shot, s)) return i;
    return -1;
}

// album pics get their own thread cuz every jpeg off the sd card froze the whole app. it just decodes, textures r main thread only
// every frame the page leaves a new wish list, most wanted first, n the thread grabs whatevers on top
struct Job { int kind = -1, gen = 0; AlbumShot shot; SDL_Surface* pic = nullptr; float secs = 0; };
static std::mutex albMx;
static std::condition_variable albCv;
static std::thread albTh;
static std::deque<Job> albWant;
static std::vector<Job> albDone, albWish;
static Job albBusy;
static std::vector<SnapP> albBig, albKeep;
static int albGen = 0;
static bool albQuit = false;

static bool sameJob(const Job& a, const Job& b) { return a.kind == b.kind && a.gen == b.gen && sameShot(a.shot, b.shot); }
static void doJob(Job& j) {
    platMark(j.kind == J_LEN ? "album: video length" : j.kind == J_BIG ? "album: big picture" : j.shot.video ? "album: video thumb" : "album: photo thumb");
    try {
        if (j.kind == J_LEN) { j.secs = platVideoSeconds(j.shot); return; }
        SDL_Surface* s = j.kind == J_BIG ? platAlbumImage(j.shot) : platAlbumThumb(j.shot);
        if (s && s->format->format != SDL_PIXELFORMAT_RGBA32) { j.pic = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_RGBA32, 0); SDL_FreeSurface(s); }
        else j.pic = s;
    } catch (...) {}   // out of memory = no picture, not no app
    platMark("album: got it", j.kind == J_LEN ? (int)j.secs : j.pic != nullptr);
}
static void albWorker() {
    std::unique_lock<std::mutex> l(albMx);
    for (;;) try {
        albCv.wait(l, [] { return albQuit || (!albWant.empty() && albDone.size() < 4); });
        if (albQuit) return;
        Job j = std::move(albWant.front());
        albWant.pop_front();
        albBusy = j;
        l.unlock();
        doJob(j);
        l.lock();
        albBusy.kind = -1;
        if (j.gen == albGen) albDone.push_back(j);
        else if (j.pic) SDL_FreeSurface(j.pic);
    } catch (...) { albBusy.kind = -1; }
}
// cant stop a pic thats mid load, so albGen goes up n whatever comes back w/ the old number = basura
void albVoid() {
    std::lock_guard<std::mutex> l(albMx);
    albGen++;
    albWant.clear();
    for (auto& j : albDone) if (j.pic) SDL_FreeSurface(j.pic);
    albDone.clear();
}
static void albDrop() {
    albVoid();
    for (auto& kv : gShots) for (auto& p : kv.second) { Snap::drop(p->tex); Snap::drop(p->big); p->tried = p->bigTried = false; }
    albBig.clear();
    albKeep.clear();
}
// a refresh can add or lose photos so the pick goes by id. same spot in the list could be a whole other pic by now
void albForget() {
    std::map<u64v, std::vector<SnapP>> was;
    was.swap(gShots);
    auto it = was.find(gAlbId);
    if (it == was.end()) return;
    std::map<std::string, SnapP> old;
    for (auto& p : it->second) old[std::string((const char*)p->shot.id, sizeof(p->shot.id))] = p;
    std::vector<SnapP>& v = gShots[gAlbId];
    for (auto& s : platAlbumList(gAlbId)) {
        SnapP& p = old[std::string((const char*)s.id, sizeof(s.id))];
        if (!p) p = std::make_shared<Snap>();
        p->shot = s;
        if (!p->tex) p->tried = false;
        if (!p->big) p->bigTried = false;
        if (p->secs <= 0) p->secs = -1;
        v.push_back(p);
    }
    if (S.alb && S.ai < (int)it->second.size()) for (int i = 0; i < (int)v.size(); i++) if (v[i] == it->second[S.ai]) { S.ai = i; break; }
    playForget();
}
void albStop() {
    playDrop();
    { std::lock_guard<std::mutex> l(albMx); albQuit = true; }
    albCv.notify_all();
    if (albTh.joinable()) albTh.join();
    albDrop();
    gShots.clear();
}

void albAsk(int kind, const SnapP& p) {
    if (kind == J_THUMB ? p->tried : kind == J_BIG ? p->bigTried : !p->shot.video || p->secs >= 0) return;
    Job j;
    j.kind = kind;
    j.gen = albGen;
    j.shot = p->shot;
    for (auto& w : albWish) if (sameJob(w, j)) return;
    albWish.push_back(j);
}
// 4 megs each, so 3 of em exist, tops. v = most wanted first, whoever isnt in there gets evicted
void albBigs(const SnapP* v, int n) {
    albKeep.assign(v, v + n);
    if (n) return;
    for (auto& p : albBig) { Snap::drop(p->big); p->bigTried = false; }
    albBig.clear();
}
static int bigRank(const SnapP& p) { return (int)(std::find(albKeep.begin(), albKeep.end(), p) - albKeep.begin()); }
static void gotBig(const SnapP& p, SDL_Texture* t) {
    if (bigRank(p) >= std::min(3, (int)albKeep.size())) { if (t) SDL_DestroyTexture(t); return; }
    while (albBig.size() >= 3) {
        auto w = std::max_element(albBig.begin(), albBig.end(), [](const SnapP& a, const SnapP& b) { return bigRank(a) < bigRank(b); });
        Snap::drop((*w)->big);
        (*w)->bigTried = false;
        albBig.erase(w);
    }
    p->big = t;
    p->bigTried = true;
    if (t) albBig.push_back(p);
}
void albWork(int mid, int room) {
    static bool noThread = false;
    if (!albTh.joinable() && !noThread) { try { albDone.reserve(8); albTh = std::thread(albWorker); } catch (...) { noThread = true; } }
    std::vector<SnapP>& v = albList();
    const int n = (int)v.size();
    for (int k = 0; k < 2; k++) {
        Job j;
        {
            std::lock_guard<std::mutex> l(albMx);
            if (albDone.empty()) break;
            j = albDone.front();
            albDone.erase(albDone.begin());
        }
        // this frame asked for it before it knew it was done. leave the wish in n every single pic gets loaded twice, sayang
        albWish.erase(std::remove_if(albWish.begin(), albWish.end(), [&](const Job& w) { return sameJob(w, j); }), albWish.end());
        SDL_Texture* t = j.pic ? texFromSurface(j.pic, true) : nullptr;
        const int i = albFind(j.shot);
        if (i >= 0 && j.kind == J_LEN) v[i]->secs = std::max(0.f, j.secs);
        else if (i >= 0 && j.kind == J_THUMB && !v[i]->tried) { Snap::drop(v[i]->tex); v[i]->tex = t; v[i]->tried = true; }
        else if (i >= 0 && j.kind == J_BIG && !v[i]->bigTried) gotBig(v[i], t);
        else if (t) SDL_DestroyTexture(t);
        if (j.kind == J_BIG) break;
    }
    for (int i = 0; i < n; i++) {
        const int d = std::abs(i - mid);
        if (std::min(d, n - d) > room && v[i]->tex && !v[i]->keep) { Snap::drop(v[i]->tex); v[i]->tried = false; }
        v[i]->keep = false;
    }
    if (noThread) {
        if (!albWish.empty()) { doJob(albWish.front()); albDone.push_back(albWish.front()); }
        albWish.clear();
        return;
    }
    {
        std::lock_guard<std::mutex> l(albMx);
        albWant.clear();
        for (auto& j : albWish) if (!sameJob(j, albBusy) && std::none_of(albDone.begin(), albDone.end(), [&](const Job& d) { return sameJob(d, j); })) albWant.push_back(j);
    }
    if (!albWish.empty()) albCv.notify_one();
    albWish.clear();
}

void openAlb() {
    u64v id = U().games[detGame()].id;
    if (gAlbId != id) albDrop();
    gAlbId = id;
    platMark("album", albCount(id));
    S.alb = true; S.ai = 0; S.av = false;
    albScroll.set(0);
    requestBlur();
}

void albPress(int b) {
    if (S.av) return playPress(b);
    if (b == B_B) { S.alb = false; return; }
    const int n = albCount(U().games[detGame()].id);
    if (!n) return;
    S.ai = std::max(0, std::min(S.ai, n - 1));
    if (b == B_A) playOpen();
    else if (b == B_LEFT && S.ai > 0) S.ai--;
    else if (b == B_RIGHT && S.ai < n - 1) S.ai++;
    else if (b == B_UP && S.ai >= 3) S.ai -= 3;
    else if (b == B_DOWN && S.ai / 3 < (n - 1) / 3) S.ai = std::min(S.ai + 3, n - 1);
}

void photoGlyph(float x, float y, float w, float h, Col c) {
    rring(x, y, w, h, 3, 1.6f, c);
    tri(x + 2.5f, y + h - 2.5f, x + w * .42f, y + h * .42f, x + w * .7f, y + h - 2.5f, c);
    circle(x + w * .72f, y + h * .32f, 1.8f, c);
}
std::string mss(float t) {
    char s[16];
    snprintf(s, sizeof(s), "%d:%02d", (int)t / 60, (int)t % 60);
    return s;
}
static void clipTag(float xr, float yb, float secs) {
    int t = (int)std::lround(secs);
    std::string s = t > 0 ? mss((float)t) : "";
    float w = t > 0 ? 38 + textW(s, 13, 1) : 32, x = xr - w, y = yb - 26;
    rrect(x, y, w, 26, 9, hexc(0x0d0f14, 200));
    tri(x + 11, y + 7.5f, x + 11, y + 18.5f, x + 20.5f, y + 13, WHITE);
    text(s, 13, 1, x + 27, midY(y, 26, 13), WHITE);
}

void albDraw(float dt) {
    albA.t = S.alb && S.det ? 1.f : 0.f;
    albA.step(dt, 11);
    User& u = U();
    int gi = detGame();
    if (albA.v < .01f || gi >= (int)u.games.size()) return playDraw(dt);
    Game& g = u.games[gi];
    if (gAlbId != g.id) { albDrop(); gAlbId = g.id; }
    std::vector<SnapP>& sh = albList();
    const int n = (int)sh.size(), rows = (n + 2) / 3;
    S.ai = std::max(0, std::min(S.ai, n - 1));
    // past 6 it gets taller so row 3 peeks out, para alam mong may kasunod pa
    const float tw = THUMBW, th = tw * 9 / 16, rowH = th + 20, LH = n > 6 ? 454 : rowH * 2 - 20;
    albScroll.t = clampf((S.ai / 3) * rowH - (LH - rowH) / 2, 0, std::max(0.f, rows * rowH - 20 - LH));
    if (playShown() > .999f) { albScroll.v = albScroll.t; return playDraw(dt); }
    albScroll.step(dt, 12);
    bool live = S.alb && !S.av;
    float k = clampf(albA.v, 0, 1), sa = gAlpha;
    gAlpha *= k;
    backdrop();
    if (live) addHit(0, 0, 1280, 720, [] { S.alb = false; });
    const float W = ALBW, H = LH + 174, X = 640 - W / 2, Y = 360 - H / 2 + (1 - easeOut(k)) * 20;
    shadow(X, Y, W, H, 24, 30, 12, .16f);
    rrect(X, Y, W, H, 24, withA(WHITE, .95f));
    rring(X, Y, W, H, 24, 2.5f, WHITE);
    if (live) addHit(X, Y, W, H, [] {});
    framed(g.icon, g.col, g.ini, X + 28, Y + 24, 56, 56, 10, 3);
    text("Album", 24, 1, X + 100, Y + 24, hexc(INK));
    text(g.name, 14, 1, X + 100, Y + 58, hexc(MUTE), 0, 600);

    const float GX = X + 28, GY = Y + 104;
    if (!n) {
        emptyBox(EMO.at("none"), "No photos or videos of this game yet", 640, Y + 300);
        text("Press Capture while you play, or hold it for a video, and they show up here", 13, 1, 640, Y + 340, hexc(MUTE), 1);
    }
    if (live) {
        // whats on screen first, then a row under n a row above so its already there whichever way u scroll
        const int r0 = std::max(0, (int)(albScroll.v / rowH)), r1 = (int)((albScroll.v + LH) / rowH) + 1;
        const int from = std::min(n, r0 * 3), seen = std::min(n, r1 * 3), to = std::min(n, seen + 3);
        for (int i = from; i < seen; i++) albAsk(J_THUMB, sh[i]);
        for (int i = from; i < seen; i++) albAsk(J_LEN, sh[i]);
        for (int i = seen; i < to; i++) albAsk(J_THUMB, sh[i]);
        for (int i = std::max(0, from - 3); i < from; i++) albAsk(J_THUMB, sh[i]);
        albWork((from + to) / 2, (to - from) / 2 + 7);
    }
    clip(X + 10, GY - 10, W - 20, LH + 20);
    for (int i = 0; i < n; i++) {
        float x = GX + (i % 3) * (tw + 20), y = GY + (i / 3) * rowH - albScroll.v;
        if (y > GY + LH + 10 || y + rowH < GY - 10) continue;
        bool on = i == S.ai;
        const Snap& p = *sh[i];
        shadow(x, y, tw, th, 12, 12, 4, on ? .18f : .08f);
        if (p.tex) roundCover(p.tex, x, y, tw, th, 12);
        else {
            rrect(x, y, tw, th, 12, hexc(0xeef1f5, (Uint8)(p.tried ? 255 : 120 + 80 * std::sin(gT * 4 + i))));
            if (p.tried) photoGlyph(x + tw / 2 - 16, y + th / 2 - 12, 32, 24, hexc(0xc3cad4));
        }
        rring(x, y, tw, th, 12, 2, withA(WHITE, .8f));
        if (p.shot.video) clipTag(x + tw - 10, y + th - 10, p.secs);
        if (on) focusRing(x, y, tw, th, 12, 5);
        if (live) addHit(x, y, tw, th, [i] { if (S.ai == i) albPress(B_A); else S.ai = i; });
    }
    noclip();

    float fy = Y + H - 42;
    text("From your Album, sorted newest first", 13, 1, X + 30, fy - lineH(13, 1) * .5f + 10, hexc(MUTE));
    std::vector<std::pair<std::string, std::string>> Hn = {{"A", n && sh[S.ai]->shot.video ? "Play" : "View"}, {"✥", "Move"}, {"B", "Back"}};
    float hw = 0;
    for (auto& h : Hn) hw += 27 + textW(h.second, 14, 1) + 22;
    float hx = X + W - 30 - hw + 22;
    for (auto& h : Hn) {
        float iw = hintItem(h.first, h.second, hx, fy, hexc(INK));
        std::string kk = h.first;
        if (live) addHit(hx, fy - 4, iw, 30, [kk] { albPress(kk == "A" ? B_A : kk == "B" ? B_B : B_RIGHT); });
        hx += iw + 22;
    }
    playDraw(dt);
    gAlpha = sa;
}
