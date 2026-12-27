#include "app.h"

#include <algorithm>
#include <cstdio>

static float midY(float y, float h, int pt, int kind = 1) { return y + h / 2 - lineH(pt, kind) * .5f; }

static Anim detIn, detStep;
static int detGi = 0;

void openDet(int gi, const std::vector<int>& list) {
    if (list.empty()) return;
    platMark("game", gi);
    S.dl = list;
    S.di = 0;
    for (int i = 0; i < (int)list.size(); i++) if (list[i] == gi) S.di = i;
    S.det = true;
    S.df = 0;
    detGi = gi;
    detIn.t = 1;
    detStep.set(0);
}
void closeDet() { S.det = false; S.hist = false; S.alb = false; S.av = false; detIn.t = 0; }
// no fade on purpose: game list got swapped (other user, refresh) n fading out drew old indexes on the new one. crash agad
void dropDet() { closeDet(); detIn.set(0); detStep.set(0); S.dl.clear(); detGi = 0; histDrop(); }
int detGame() { return detGi; }
float detShown() { return clampf(detIn.v, 0, 1); }
void detRebind(int gi, const std::vector<u64v>& ids) {
    S.dl.clear();
    S.di = 0;
    detGi = gi;
    for (u64v id : ids)
        for (int i = 0; i < (int)U().games.size(); i++)
            if (U().games[i].id == id) { if (i == gi) S.di = (int)S.dl.size(); S.dl.push_back(i); }
}
static void stepDet(int d) {
    int n = (int)S.dl.size();
    if (n < 2) return;
    S.di = (S.di + d + n) % n;
    detGi = S.dl[S.di];
    detStep.set((float)d);
    detStep.t = 0;
}

static void detAct() {
    if (S.df == 0) launchGame(detGi);
    else if (S.df == 1) openAlb();
    else openHist(0);
}

void detPress(int b) {
    if (S.hist) return histPress(b);
    if (S.alb) return albPress(b);
    if (b == B_Y) return openHist(-1);
    if (b == B_LEFT) S.df = (S.df + 2) % 3;
    else if (b == B_RIGHT) S.df = (S.df + 1) % 3;
    else if (b == B_B) closeDet();
    else if (b == B_UP) stepDet(-1);
    else if (b == B_DOWN) stepDet(1);
    else if (b == B_A) detAct();
    else if (b == B_X) exportCsv();
    else if (b == B_MINUS || b == B_STICK) openPick();
    else if (b == B_PLUS) { closeDet(); S.bye = true; }
    else if (b == B_L || b == B_R) { closeDet(); setView(S.view + (b == B_R ? 1 : -1)); }
}

void detDraw(float dt) {
    detIn.step(dt, 11);
    detStep.step(dt, 10);
    if (detIn.v < .01f && !S.det) return;
    User& u = U();
    int gn = (int)u.games.size();
    if (detGi < 0 || detGi >= gn) { dropDet(); return; }
    Game& g = u.games[detGi];
    float k = clampf(detIn.v, 0, 1), sa = gAlpha;
    gAlpha = k;
    if (S.det) { setTitle(g.name, dur(g.mins)); setAcc(g.col); }

    rrect(0, 0, 1280, 720, 0, hexc(0xf1f3f8));
    glow(160, 120, 480, withA(g.col, .45f));
    glow(1180, 680, 400, withA(hexc(0xa5f3fc), .5f));
    float oy = (1 - easeOut(k)) * 20;

    int n = (int)S.dl.size();
    float sh = detStep.v * 140;
    if (n > 1) {
        Game& pv = u.games[std::min(S.dl[(S.di + n - 1) % n], gn - 1)];
        Game& nx = u.games[std::min(S.dl[(S.di + 1) % n], gn - 1)];
        float sa2 = gAlpha;
        gAlpha = k * .9f;
        framed(pv.icon, pv.col, pv.ini, 126, 82 + sh + oy, 116, 116, 10);
        framed(nx.icon, nx.col, nx.ini, 126, 514 + sh + oy, 116, 116, 10);
        gAlpha = sa2;
        addHit(126, 82, 116, 116, [] { stepDet(-1); });
        addHit(126, 514, 116, 116, [] { stepDet(1); });
    }
    framed(g.icon, g.col, g.ini, 50, 222 + sh * .3f + oy, 268, 268, 16, 6);
    focusRing(50, 222 + sh * .3f + oy, 268, 268, 16);
    medalsFor(detGi, 332, 208 + oy, 54, true);

    float cx = 358, y = 92 + oy;
    int rank = detGi + 1;
    text(u.name + "'s play sheet" + (rank == 1 ? "  " + EMO.at("crown") : ""), 13, 1, cx, y, hexc(MUTE));
    text(g.name, 40, 1, cx, y + 16, hexc(INK), 0, 520);
    float py = y + 82;
    float lw = textW("Playtime:", 15, 1), dw = textW(dur(g.mins), 15, 1), tw = dw + 28;
    float pw = 16 + lw + 12 + tw + 5;
    rrect(cx, py, pw, 38, 19, WHITE);
    rring(cx, py, pw, 38, 19, 2.5f, hexc(INK));
    text("Playtime:", 15, 1, cx + 16, midY(py, 38, 15), hexc(INK));
    float tx = cx + pw - 5 - tw;
    rrect(tx, py + 5, tw, 28, 14, hexc(INK));
    text(dur(g.mins), 15, 1, tx + 14, midY(py, 38, 15), WHITE);
    float plw = textW("Play", 17, 1), bh = 38, bw = 18 + 13 + 9 + plw + 12 + 21 + 9;
    float bx = cx + pw + 12, bmid = py + bh / 2;
    shadow(bx, py, bw, bh, 19, 10, 4, .2f);
    rgrad(bx, py, bw, bh, 19, hexc(0x34d399), hexc(0x10b981), 0);
    rring(bx, py, bw, bh, 19, 2, withA(WHITE, .35f));
    tri(bx + 18, bmid - 7, bx + 18, bmid + 7, bx + 31, bmid, WHITE);
    text("Play", 17, 1, bx + 40, midY(py, bh, 17), WHITE);
    btGlyph("A", bx + bw - 30, bmid - 10.5f, withA(WHITE, .9f));
    addHit(bx, py, bw, bh, [] { S.df = 0; launchGame(detGi); });
    if (S.df == 0) focusRing(bx, py, bw, bh, 19, 5);
    int nShots = albCount(g.id);
    std::string cnt = nShots < 0 ? "…" : std::to_string(nShots);
    float alw = textW("Album", 16, 1), cnw = textW(cnt, 12, 1) + 14;
    float ax = bx + bw + 14, aw = 16 + 18 + 9 + alw + 10 + cnw + 8;
    shadow(ax, py, aw, bh, 19, 10, 4, .08f);
    rrect(ax, py, aw, bh, 19, WHITE);
    rring(ax, py, aw, bh, 19, 2, hexc(0xe3e7ec));
    photoGlyph(ax + 16, bmid - 7.5f, 18, 15, hexc(INK));
    text("Album", 16, 1, ax + 43, midY(py, bh, 16), hexc(INK));
    rrect(ax + aw - 8 - cnw, py + 9, cnw, 20, 10, hexc(0xf3f0ff));
    text(cnt, 12, 1, ax + aw - 8 - cnw / 2, midY(py + 9, 20, 12), hexc(0x7c3aed), 1);
    addHit(ax, py, aw, bh, [] { S.df = 1; openAlb(); });
    if (S.df == 1) focusRing(ax, py, aw, bh, 19, 5);

    float cy = 232 + oy, cwid = 164;
    std::string L1[3] = {"Launches", "Average per launch", "Share of all play"};
    char share[16];
    snprintf(share, sizeof(share), "%.1f%%", u.totMins ? 100.f * g.mins / u.totMins : 0.f);
    std::string V1[3] = {num(g.launches), g.launches ? dur(g.mins / (int)g.launches) : "–", share};
    for (int i = 0; i < 3; i++) {
        float x = cx + i * (cwid + 12);
        card(x, cy, cwid, 70, 12);
        text(L1[i], 13, 1, x + 16, cy + 14, hexc(MUTE));
        text(V1[i], 20, 1, x + 16, cy + 34, hexc(INK));
    }
    float fy = cy + 86;
    for (int i = 0; i < 2; i++) {
        float x = cx + i * 264, w = 252;
        i64 t = i ? g.last : g.first;
        card(x, fy, w, 88, 12);
        icon(i ? "cal" : "home", x + 16, fy + 28, 30);
        text(i ? "Last played" : "First played", 13, 1, x + 56, fy + 14, hexc(MUTE));
        text(t ? dShort(t) : "–", 16, 1, x + 56, fy + 34, hexc(INK));
        text(t ? ago(t) : "", 12, 1, x + 56, fy + 58, hexc(MUTE));
    }
    float ly = fy + 102, lwid = 516, lh = 178;
    card(cx, ly, lwid, lh, 14);
    int N = (int)u.days.size(), days = 0, tot = 0, mx = 30;
    std::vector<int> m14(14, 0);
    for (int i = 0; i < 14; i++) {
        int di = N - 14 + i;
        if (di < 0) continue;
        auto f = u.days[di].per.find(detGi);
        m14[i] = f == u.days[di].per.end() ? 0 : f->second;
        if (m14[i]) { days++; tot += m14[i]; }
        mx = std::max(mx, m14[i]);
    }
    const float said = text("Last 14 days · " + std::to_string(days) + (days == 1 ? " day, " : " days, ") + dur(tot) + (days ? "" : "  " + EMO.at("sleep")), 12, 1, cx + 20, ly + 18, hexc(MUTE));
    const int row = detGi < (int)streaks().gnow.size() ? streaks().gnow[detGi] : 0;
    if (row > 1) {
        icon("week", cx + 32 + said, ly + 15, 17);
        text(std::to_string(row) + " in a row", 12, 1, cx + 53 + said, ly + 18, hexc(0xd9670b));
    }
    {
        float hlw = textW("Full history", 12, 1);
        Col hc = hexc(S.df == 2 ? 0x7c3aed : MUTE);
        text("Full history", 12, 1, cx + lwid - 20 - 10, ly + 18, hc, 2);
        tri(cx + lwid - 24, ly + 20, cx + lwid - 24, ly + 30, cx + lwid - 18, ly + 25, hc);
        if (S.df == 2) { btGlyph("A", cx + lwid - 30 - hlw - 30, ly + 14, hexc(0x7c3aed)); focusRing(cx, ly, lwid, lh, 14, 5); }
        addHit(cx, ly, lwid, lh, [] { S.df = 2; openHist(0); });
    }
    static const char* WL[7] = {"S", "M", "T", "W", "T", "F", "S"};
    for (int i = 0; i < 14; i++) {
        float x = cx + 34 + i * 34.5f, base = ly + lh - 40;
        if (m14[i]) { float r = 5 + 13 * std::sqrt((float)m14[i] / mx); circle(x, base - r, r, g.col); }
        else circle(x, base - 4, 3.5f, hexc(0xd6dbe2));
        int di = N - 14 + i;
        if (di >= 0) text(WL[tmL(u.days[di].t).tm_wday], 11, 1, x, base + 10, hexc(MUTE), 1);
    }

    float rx = 898, rw = 328, ry = 88 + oy;
    card(rx, ry, rw, 194, 14);
    text("Ranking", 13, 1, rx + 20, ry + 20, hexc(MUTE));
    for (int row = 0; row < 2; row++) {
        float yy = ry + 50 + row * 70;
        int r = row ? weekRankOf(detGi) : rank;
        if (r && r <= 3) medal(row ? "week" : "total", r, rx + 20, yy, 48, std::sin(gT * 3.2f) * 4);
        else {
            circle(rx + 44, yy + 24, 26, WHITE);
            rring(rx + 18, yy - 2, 52, 52, 26, 3, hexc(0xe3e7ec));
            text(r ? "#" + std::to_string(r) : "—", 16, 1, rx + 44, yy + 24 - lineH(16, 1) * .5f, hexc(r ? MUTE : 0xc3c9d1), 1);
        }
        if (row == 0) {
            text("#" + std::to_string(rank) + " of " + std::to_string(u.games.size()), 17, 1, rx + 96, yy + 4, hexc(INK));
            text("all time", 12, 1, rx + 96, yy + 28, hexc(MUTE));
        } else if (r) {
            text("#" + std::to_string(r) + " this week", 17, 1, rx + 96, yy + 4, hexc(INK));
            text("by play time", 12, 1, rx + 96, yy + 28, hexc(MUTE));
        } else {
            text("Not played this week", 17, 1, rx + 96, yy + 4, hexc(INK));
            text(EMO.at("sleep"), 12, 1, rx + 96, yy + 28, hexc(MUTE));
        }
    }
    float my = ry + 212, mh = 256;
    card(rx, my, rw, mh, 14);
    text("Play by month", 13, 1, rx + 20, my + 20, hexc(MUTE));
    struct tm nt = tmL(gToday);
    std::vector<int> mm(12, 0);
    int bestDay = 0, played = 0;
    i64 bestDayT = 0;
    for (auto& d : u.days) {
        auto f = d.per.find(detGi);
        if (f == d.per.end()) continue;
        played++;
        if (f->second > bestDay) { bestDay = f->second; bestDayT = d.t; }
        struct tm t = tmL(d.t);
        int back = (nt.tm_year - t.tm_year) * 12 + nt.tm_mon - t.tm_mon;
        if (back >= 0 && back < 12) mm[11 - back] += f->second;
    }
    int mmx = 1, bm = 0;
    for (int i = 0; i < 12; i++) { mmx = std::max(mmx, mm[i]); if (mm[i] > mm[bm]) bm = i; }
    static const char* ML[12] = {"J", "F", "M", "A", "M", "J", "J", "A", "S", "O", "N", "D"};
    for (int i = 0; i < 12; i++) {
        float bh = 120.f * mm[i] / mmx, x = rx + 20 + i * 24.3f, base = my + 176;
        rrect(x, base - std::max(3.f, bh), 18, std::max(3.f, bh), 4, mm[i] ? mixc(g.col, WHITE, i == 11 ? 0 : .2f) : hexc(0xe3e7ec));
        int mon = (nt.tm_mon - 11 + i + 24) % 12;
        text(ML[mon], 11, 1, x + 9, base + 6, hexc(MUTE), 1);
    }
    static const char* MN[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int bmon = (nt.tm_mon - 11 + bm + 24) % 12;
    std::string F[3] = {mm[bm] ? std::string(MN[bmon]) : "–", bestDay ? dShort(bestDayT) : "–", num(played)};
    std::string FL[3] = {"Best month", "Best day", "Days played"};
    for (int i = 0; i < 3; i++) {
        float x = rx + 20 + i * 104;
        text(FL[i], 12, 1, x, my + 208, hexc(MUTE));
        text(F[i], 14, 1, x, my + 226, hexc(INK), 0, 100);
    }

    static const char* AL[3] = {"Play", "Album", "History"};
    std::vector<std::pair<std::string, std::string>> H = {{"A", AL[S.df]}, {"B", "Back"}, {"◀▶", "Select"}, {"▲▼", "Games"}, {"Y", "History"}, {"X", "Export"}};
    float hw = 32;
    for (auto& h : H) hw += 27 + textW(h.second, 14, 1) + 18;
    float hx = 1252 - hw + 18, hy = 658;
    shadow(1252 - hw, hy, hw, 44, 18, 14, 4, .06f);
    rrect(1252 - hw, hy, hw, 44, 18, withA(WHITE, .85f));
    rring(1252 - hw, hy, hw, 44, 18, 2, WHITE);
    for (auto& h : H) {
        float iw = hintItem(h.first, h.second, hx, hy + 11.5f, hexc(INK));
        std::string kk = h.first;
        addHit(hx, hy, iw, 44, [kk] { detPress(kk == "A" ? B_A : kk == "B" ? B_B : kk == "X" ? B_X : kk == "Y" ? B_Y : kk == "◀▶" ? B_RIGHT : B_DOWN); });
        hx += iw + 18;
    }
    gAlpha = sa;
}

static Anim pickIn;
static const char* PEMO[6] = {"(=^･ω･^=)", "(っ˘ω˘ς)", "ヽ(＾▽＾)ノ", "(｡･ω･)ﾉﾞ", "(≧▽≦)", "(*￣▽￣)ﾉ"};

// 8 white copies for the halo + a soft shadow, or nobody can read it on top of the blur
static void softText(const std::string& s, int pt, float x, float y, Col c, int align, float maxW = 0) {
    float sa = gAlpha;
    gAlpha = sa * .16f;
    text(s, pt, 1, x, y + 3, hexc(0x1f2330), align, maxW);
    gAlpha = sa * .55f;
    for (int i = 0; i < 8; i++) text(s, pt, 1, x + std::cos(i * .785f) * 2, y + std::sin(i * .785f) * 2, WHITE, align, maxW);
    gAlpha = sa;
    text(s, pt, 1, x, y, c, align, maxW);
}
float pickShown() { return pickIn.v; }
void openPick() { platMark("user list"); S.pick = true; S.pickSel = gUi; pickIn.t = 1; requestBlur(); }
void pickPress(int b) {
    int n = (int)gUsers.size();
    if (b == B_LEFT && S.pickSel > 0) S.pickSel--;
    else if (b == B_RIGHT && S.pickSel < n - 1) S.pickSel++;
    else if (b == B_B && gUsers.size() > 0) { S.pick = false; pickIn.t = 0; }
    else if (b == B_A) {
        bool changed = gUi != S.pickSel;
        gUi = S.pickSel;
        S.pick = false;
        pickIn.t = 0;
        if (changed) {
            S.rk = 0; S.back = 0; S.rb = -1; S.cd = -1; S.ss = 0;
            ovReset();
            dropDet();
            setView(S.view);
            toast("Hi, " + U().name + "! " + EMO.at("hi"));
        }
    }
}
void pickDraw(float dt) {
    pickIn.step(dt, 11);
    if (pickIn.v < .01f) return;
    float k = clampf(pickIn.v, 0, 1), sa = gAlpha;
    gAlpha = k;
    if (gBlurTex) {
        img(gBlurTex, 0, 0, 1280, 720);
        rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .45f));
    } else rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .93f));
    softText("Who's checking in?", 36, 640, 178, hexc(INK), 1);
    softText(EMO.at("hi"), 17, 640, 236, hexc(MUTE), 1);
    int n = (int)gUsers.size();
    float sp = std::min(240.f, 1080.f / std::max(1, n - 1)), x0 = 640 - (n - 1) * sp / 2;   // 8 users max on a switch, dapat kasya lahat
    for (int i = 0; i < n; i++) {
        User& u = gUsers[i];
        bool sel = i == S.pickSel;
        float cx = x0 + i * sp, cy = 364 - (sel ? 3 : 0);
        shadow(cx - 56, cy - 56, 112, 112, 56, 14, 6, .16f);
        if (u.avatar) img(u.avatar, cx - 56, cy - 56, 112, 112, sel ? 1 : .85f);
        else {
            circle(cx, cy, 56, mixc(u.col, WHITE, sel ? 0 : .25f));
            text(firstChar(u.name), 46, 1, cx, cy - lineH(46, 1) * .5f, WHITE, 1);
        }
        rring(cx - 56, cy - 56, 112, 112, 56, 4, WHITE);
        if (sel) focusRing(cx - 56, cy - 56, 112, 112, 56, 6);
        softText(u.name, 20, cx, cy + 74, hexc(sel ? INK : MUTE), 1, std::min(220.f, sp - 14));
        softText(dur(u.totMins) + " played", 13, cx, cy + 104, hexc(MUTE), 1);
        softText(PEMO[i % 6], 14, cx, cy + 128, hexc(MUTE), 1);
        int idx = i;
        float hw = std::min(100.f, sp / 2);
        addHit(cx - hw, cy - 70, hw * 2, 220, [idx] { S.pickSel = idx; pickPress(B_A); });
    }
    float hw = 0;
    std::vector<std::pair<std::string, std::string>> H = {{"◀▶", "Choose"}, {"A", "Select"}, {"B", "Cancel"}};
    for (auto& h : H) hw += 27 + textW(h.second, 14, 1) + 22;
    float hx = 640 - hw / 2;
    shadow(hx - 20, 628, hw + 18, 46, 23, 14, 4, .08f);
    rrect(hx - 20, 628, hw + 18, 46, 23, withA(WHITE, .85f));
    rring(hx - 20, 628, hw + 18, 46, 23, 2, WHITE);
    for (auto& h : H) {
        float iw = hintItem(h.first, h.second, hx, 640, hexc(INK));
        int b = h.first == "A" ? B_A : B_B;
        if (h.first != "◀▶") addHit(hx - 8, 628, iw + 16, 46, [b] { pickPress(b); });
        hx += iw + 22;
    }
    gAlpha = sa;
}

static float launchT = -1;
static int launchGi = 0;
void launchGame(int gi) {
    if (!platCanLaunch()) {
        toast("Starting games from here needs firmware 11.0.0 or newer " + EMO.at("none"));
        return;
    }
    launchGi = gi;
    launchT = 0;
    S.launching = true;
    sfxOnce(SFX_PLAY);
}
void launchDraw(float dt) {
    if (launchT < 0) return;
    launchT += dt;
    User& u = U();
    Game& g = u.games[launchGi];
    float k = easeOut(launchT / .35f), sa = gAlpha;
    gAlpha = k;
    rrect(0, 0, 1280, 720, 0, hexc(0xf6f7fb));
    glow(640, 320, 420, withA(g.col, .35f));
    float s = 220 * (.85f + .15f * easeOut(launchT / .6f));
    framed(g.icon, g.col, g.ini, 640 - s / 2, 250 - s / 2, s, s, 18, 6);
    text(g.name, 32, 1, 640, 390, hexc(INK), 1, 900);
    text(launchT < 1.5f ? EMO.at("fire") + " Starting…" : EMO.at("yay") + " Have fun!", 17, 1, 640, 440, hexc(MUTE), 1);
    rrect(530, 484, 220, 8, 4, hexc(0xe3e7ec));
    rgrad(530, 484, 220 * easeOut(clampf((launchT - .2f) / 1.3f, 0, 1)), 8, 4, hexc(0x34d399), hexc(0x22d3ee), 2);
    gAlpha = sa;
    if (launchT > 1.8f && S.launching) {
        S.launching = false;
        if (platLaunch(g.id, u.uid)) quitApp();
        else { launchT = -1; toast("Couldn't start the game " + EMO.at("none")); }
    }
}
