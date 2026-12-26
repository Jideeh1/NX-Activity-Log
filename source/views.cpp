#include "app.h"

#include <algorithm>
#include <array>
#include <cstdio>

static const float VX = 44, VY = 94, VW = 1192, VH = 514;

std::vector<std::string> wrapText(const std::string& s, int pt, int kind, float maxW) {
    std::vector<std::string> lines;
    std::string cur, word;
    auto flush = [&] {
        std::string t = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && textW(t, pt, kind) > maxW) { lines.push_back(cur); cur = word; }
        else cur = t;
        word.clear();
    };
    for (char c : s) { if (c == ' ') { if (!word.empty()) flush(); } else word += c; }
    if (!word.empty()) flush();
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

static float midY(float y, float h, int pt, int kind = 1) { return y + h / 2 - lineH(pt, kind) * .5f; }

static float segW(const std::vector<std::string>& items) {
    float w = 8;
    for (auto& s : items) w += textW(s, 14, 1) + 30;
    return w;
}
static void barBox(float x, float y, float w) {
    shadow(x, y, w, 44, 14, 12, 3, .05f);
    rrect(x, y, w, 44, 14, withA(WHITE, .85f));
    rring(x, y, w, 44, 14, 2, WHITE);
}
static void tabs(float x, float y, const std::vector<std::string>& items, int sel, std::function<void(int)> on) {
    std::vector<float> ws;
    for (auto& s : items) ws.push_back(textW(s, 14, 1) + 30);
    barBox(x, y, segW(items));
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
static void arrowKey(float x, float y, int d, bool can) {
    float sa = gAlpha;
    if (!can) gAlpha *= .4f;
    rrect(x, y, 20, 18, 6, WHITE); rring(x, y, 20, 18, 6, 1.5f, hexc(0xc9cfd7));
    float cx = x + 10, cy = y + 9;
    tri(cx + d * 4, cy, cx - d * 3, cy - 4.5f, cx - d * 3, cy + 4.5f, hexc(MUTE));
    gAlpha = sa;
}

static void header(const std::string& ic, const std::string& title) {
    icon(ic, VX + 4, VY + 8, 38);
    text(title, 30, 1, VX + 52, midY(VY + 6, 44, 30), hexc(INK), 0, 380);
}
static void rightHint(const std::string& k, const std::string& a, const std::string& b) {
    float wb = textW(b, 13, 1), wa = textW(a, 13, 1);
    float x = VX + VW - wb;
    text(b, 13, 1, x, midY(VY + 6, 44, 13), hexc(INK));
    x -= wa + 6;
    text(a, 13, 1, x, midY(VY + 6, 44, 13), hexc(MUTE));
    btGlyph(k, x - 27, VY + 6 + 11.5f, hexc(INK));
    addHit(x - 39, VY + 6, VX + VW - x + 51, 44, [] { appPress(B_Y); });
}

static void emptyBox(const std::string& emo, const std::string& msg, float cx, float cy) {
    text(emo, 26, 1, cx, cy - 34, hexc(MUTE), 1);
    text(msg, 16, 1, cx, cy + 6, hexc(MUTE), 1);
}

struct OvItem { int type; int gi; float x, y, w, h; int page; };   // type: 0 game, 1 jump back in, 2 total, 3 week. magic numbers go brrr
static std::vector<OvItem> ovItems;
static Anim ovPanX, ovPanY;
static int ovPages = 1;

// {col, row, w, h} on a 5x2 grid. they take turns so it doesnt look like a spreadsheet, biggest spot = most played of that block
static const int MOS[4][7][4] = {
    {{1, 1, 2, 2}, {3, 1, 1, 1}, {4, 1, 1, 1}, {5, 1, 1, 2}, {3, 2, 2, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    {{1, 1, 1, 1}, {2, 1, 1, 2}, {3, 1, 1, 1}, {4, 1, 2, 1}, {1, 2, 1, 1}, {3, 2, 1, 1}, {4, 2, 2, 1}},
    {{1, 1, 1, 2}, {2, 1, 2, 1}, {4, 1, 2, 2}, {2, 2, 1, 1}, {3, 2, 1, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    {{1, 1, 2, 1}, {3, 1, 1, 2}, {4, 1, 1, 1}, {5, 1, 1, 1}, {1, 2, 1, 1}, {2, 2, 1, 1}, {4, 2, 2, 1}}};
static const int MOSN[4] = {5, 7, 5, 7};

static int lastPlayed() {
    User& u = U();
    int b = -1;
    for (int i = 0; i < (int)u.games.size(); i++) if (b < 0 || u.games[i].last > u.games[b].last) b = i;
    return b;
}

static void ovLayout() {
    ovItems.clear();
    ovPages = 1;
    User& u = U();
    int n = (int)u.games.size();
    if (!n) return;
    if (!S.grid) {
        float PW = VW - 20, H = VH - 34 - 24, cw = (PW - 3 * 18) / 4, ch = (H - 2 * 20) / 3;
        struct Pre { int type, gi, span; };
        std::vector<Pre> pre;
        int last = lastPlayed();
        if (last >= 0) pre.push_back({1, last, 2});
        pre.push_back({2, -1, 1});
        pre.push_back({3, -1, 1});
        for (int i = 0; i < n; i++) if (i != last) pre.push_back({0, i, 1});
        int page = 0, cap = 0, cell = 0;
        for (auto& p : pre) {
            if (cap + p.span > 12) { page++; cap = 0; cell = 0; }
            int c = cell % 4, r = cell / 4;
            OvItem it{p.type, p.gi, VX + 10 + page * (PW + 40) + c * (cw + 18), VY + 12 + r * (ch + 20), p.span * cw + (p.span - 1) * 18, ch, page};
            ovItems.push_back(it);
            cell += p.span; cap += p.span;
        }
        ovPages = page + 1;
    } else {
        float cw = (VW - 20 - 4 * 20) / 5, rh = 146, gap = 20;
        int gi = 0, blk = 0;
        while (gi < n) {
            int t = blk % 4, cnt = MOSN[t];
            std::vector<std::array<int, 4>> slots;
            if (n - gi < cnt) for (int k = 0; k < n - gi; k++) slots.push_back({1 + k % 5, 1 + k / 5, 1, 1});
            else for (int k = 0; k < cnt; k++) slots.push_back({MOS[t][k][0], MOS[t][k][1], MOS[t][k][2], MOS[t][k][3]});
            std::stable_sort(slots.begin(), slots.end(), [](const std::array<int, 4>& a, const std::array<int, 4>& b) {
                if (a[2] * a[3] != b[2] * b[3]) return a[2] * a[3] > b[2] * b[3];
                if (a[1] != b[1]) return a[1] < b[1];
                return a[0] < b[0];
            });
            for (auto& s : slots) {
                if (gi >= n) break;
                float x = VX + 10 + (s[0] - 1) * (cw + gap), y = VY + 8 + (blk * 2 + s[1] - 1) * (rh + gap);
                ovItems.push_back(OvItem{0, gi, x, y, s[2] * cw + (s[2] - 1) * gap, s[3] * rh + (s[3] - 1) * gap, 0});
                gi++;
            }
            blk++;
        }
    }
}

void ovReset() {
    if (gUsers.empty()) return;
    ovLayout();
    S.of = 0;
    ovPanX.set(0); ovPanY.set(0);
}

void ovKeep(bool save) {
    static int type = -1;
    static u64v id = 0;
    if (save) {
        bool ok = S.of >= 0 && S.of < (int)ovItems.size() && ovItems[S.of].gi < (int)U().games.size();
        type = ok ? ovItems[S.of].type : -1;
        id = ok && ovItems[S.of].gi >= 0 ? U().games[ovItems[S.of].gi].id : 0;
        return;
    }
    ovLayout();
    S.of = std::max(0, std::min(S.of, (int)ovItems.size() - 1));
    for (int i = 0; i < (int)ovItems.size(); i++)
        if (type >= 2 ? ovItems[i].type == type : type == 1 ? ovItems[i].type == 1 : type == 0 && ovItems[i].gi >= 0 && U().games[ovItems[i].gi].id == id) S.of = i;
}

static void ovSelect() {
    if (ovItems.empty()) { setTitle("Overview"); setAcc(U().col); return; }
    S.of = std::max(0, std::min(S.of, (int)ovItems.size() - 1));
    OvItem& it = ovItems[S.of];
    User& u = U();
    if (it.type <= 1) { setTitle(u.games[it.gi].name, dur(u.games[it.gi].mins)); setAcc(u.games[it.gi].col); }
    else if (it.type == 2) { setTitle("Your play time", dur(u.totMins)); setAcc(u.col); }
    else { setTitle("Top this week"); setAcc(u.col); }
    if (!S.grid) ovPanX.t = -it.page * (VW - 20 + 40);
    else {
        float top = it.y + ovPanY.t, bot = top + it.h;
        if (top < VY + 8) ovPanY.t += VY + 8 - top;
        if (bot > VY + VH - 8) ovPanY.t -= bot - (VY + VH - 8);
    }
}

static void ovMove(int b) {
    if (ovItems.empty()) return;
    OvItem& a = ovItems[S.of];
    float ax = a.x + a.w / 2, ay = a.y + a.h / 2, bs = 1e9;
    int best = -1;
    for (int i = 0; i < (int)ovItems.size(); i++) {
        if (i == S.of) continue;
        OvItem& e = ovItems[i];
        if (!S.grid && e.page != a.page && (b == B_UP || b == B_DOWN)) continue;
        // edge to edge. kawawa yung wide tiles when it was middle to middle, the small neighbor always won n u could never pick em
        float dx = e.x + e.w / 2 - ax, dy = e.y + e.h / 2 - ay, m, c;
        float gx = std::max(0.f, std::max(e.x - a.x - a.w, a.x - e.x - e.w)), gy = std::max(0.f, std::max(e.y - a.y - a.h, a.y - e.y - e.h));
        if (b == B_LEFT || b == B_RIGHT) { if (!gx || (dx > 0) != (b == B_RIGHT)) continue; m = gx; c = gy + std::fabs(dy) * .1f; }
        else { if (!gy || (dy > 0) != (b == B_DOWN)) continue; m = gy; c = gx + std::fabs(dx) * .1f; }
        float sc = m + c * 2.2f;   // sideways drift costs extra so pressing down actually goes DOWN, not diagonal into narnia
        if (sc < bs) { bs = sc; best = i; }
    }
    if (best >= 0) S.of = best;
}

static void setPer(int p);
static void ovAct() {
    if (ovItems.empty()) return;
    OvItem& it = ovItems[S.of];
    if (it.type <= 1) {
        std::vector<int> all;
        for (int i = 0; i < (int)U().games.size(); i++) all.push_back(i);
        openDet(it.gi, all);
    } else if (it.type == 3) { setPer(1); setView(1); }
    else { setPer(4); setView(1); }
}

bool ovHasItems() { return !ovItems.empty(); }
void ovScrollBy(float dy) {
    if (ovItems.empty()) return;
    float bot = 0;
    for (auto& it : ovItems) bot = std::max(bot, it.y + it.h);
    float lo = std::min(0.f, VY + VH - 8 - bot);
    ovPanY.t = clampf(ovPanY.t + dy, lo, 0);
    OvItem& a = ovItems[S.of];
    float top = VY + 8, btm = VY + VH - 8;
    if (a.y + ovPanY.t >= top - 1 && a.y + a.h + ovPanY.t <= btm + 1) return;
    // pick is off screen n ovSelect would drag the page right back to it, so grab one that shows. 1e4 = the end we're heading to
    float ax = a.x + a.w / 2, ay = a.y + a.h / 2 + (dy < 0 ? 1e4f : -1e4f), bs = 1e12f;
    int best = -1;
    for (int i = 0; i < (int)ovItems.size(); i++) {
        OvItem& e = ovItems[i];
        if (e.y + ovPanY.t < top - 1 || e.y + e.h + ovPanY.t > btm + 1) continue;
        float d = std::fabs(e.x + e.w / 2 - ax) * 3 + std::fabs(e.y + e.h / 2 - ay);
        if (d < bs) { bs = d; best = i; }
    }
    if (best >= 0 && best != S.of) { S.of = best; platSfx(SFX_HOVER); }
}
void ovPage(int d) {
    if (ovItems.empty()) return;
    int p = ovItems[S.of].page, np = std::max(0, std::min(p + d, ovPages - 1));
    if (np == p) return;
    for (int i = 0; i < (int)ovItems.size(); i++) if (ovItems[i].page == np) { S.of = i; break; }
    platSfx(SFX_HOVER);
}

void ovPress(int b) {
    if (b >= B_LEFT && b <= B_DOWN) ovMove(b);
    else if (b == B_A) ovAct();
    else if (b == B_Y) { S.grid = !S.grid; savePrefs(); ovReset(); toast(S.grid ? "Grid view" : "List view"); }
}

static void tileGame(const OvItem& it, bool sel) {
    Game& g = U().games[it.gi];
    float x = it.x, y = it.y, w = it.w, h = it.h, r = 10;
    if (sel) { float s = 1.015f; x -= w * (s - 1) / 2; y -= h * (s - 1) / 2; w *= s; h *= s; }
    framed(g.icon, g.col, g.ini, x, y, w, h, r);
    if (sel) focusRing(x, y, w, h, r);
    medalsFor(it.gi, x + w + 10, y - 12, 38, sel);
}

static void tileJump(const OvItem& it, bool sel) {
    Game& g = U().games[it.gi];
    float x = it.x, y = it.y, w = it.w, h = it.h, r = 10;
    if (sel) { float s = 1.015f; x -= w * (s - 1) / 2; y -= h * (s - 1) / 2; w *= s; h *= s; }
    shadow(x, y, w, h, r, 12, 5, .10f);
    rrect(x, y, w, h, r, WHITE);
    rgrad(x + 5, y + 5, w - 10, h - 10, 5, mixc(g.col, WHITE, .25f), mixc(g.col, hexc(0), .4f), 1);
    float s = h - 10;
    if (g.icon) imgCover(g.icon, x + 5, y + 5, s, s);
    else text(g.ini, (int)(s * .45f), 1, x + 18, y + h - 10 - lineH((int)(s * .45f), 1), hexc(0, 110));
    float tx = x + 5 + s + 18, tw = w - s - 40;
    text("Last played " + ago(g.last), 12, 1, tx, y + 18, withA(WHITE, .9f));
    text(g.name, 22, 1, tx, y + 36, WHITE, 0, tw);
    text(dur(g.mins) + " played", 13, 1, tx, y + 66, withA(WHITE, .9f));
    float pw = textW("Jump back in!", 14, 1) + 27 + 28;
    float px = x + w - 10 - pw, py = y + h - 10 - 34;
    rrect(px, py, pw, 34, 12, withA(WHITE, .92f));
    hintItem("A", "Jump back in!", px + 14, py + 6.5f, hexc(INK));
    rring(x, y, w, h, r, 5, WHITE);
    if (sel) focusRing(x, y, w, h, r);
    medalsFor(it.gi, x + w + 10, y - 12, 38, sel);
}

static void tileStat(const OvItem& it, bool sel) {
    User& u = U();
    float x = it.x, y = it.y, w = it.w, h = it.h, r = 10;
    if (sel) { float s = 1.015f; x -= w * (s - 1) / 2; y -= h * (s - 1) / 2; w *= s; h *= s; }
    shadow(x, y, w, h, r, 12, 5, .10f);
    rgrad(x, y, w, h, r, WHITE, hexc(0xeef2f7), 0);
    float px = x + 20;
    if (it.type == 2) {
        float cy = y + h / 2 - 40;
        icon("total", px, cy + 1, 18);
        text("Total play time", 13, 1, px + 24, cy, hexc(MUTE));
        text(u.totMins < 60 ? dur(u.totMins) : num(u.totMins / 60) + "h", 40, 1, px, cy + 18, hexc(INK));
        text(std::to_string(u.games.size()) + " games · " + num(u.launches) + " launches", 13, 1, px, cy + 66, hexc(MUTE));
        if (u.totMins >= 6000) text(EMO.at("proud"), 15, 1, x + w - 18, cy + 66, hexc(MUTE), 2);
    } else {
        auto wk = perStats(1);
        std::stable_sort(wk.begin(), wk.end(), [](const PerStat& a, const PerStat& b) { return a.mins > b.mins; });
        float cy = y + 22;
        icon("week", px, cy + 1, 18);
        text("Top this week", 13, 1, px + 24, cy, hexc(MUTE));
        if (wk.empty()) { text(EMO.at("sleep"), 15, 1, px, cy + 34, hexc(MUTE)); text("Nothing played this week", 13, 1, px, cy + 60, hexc(MUTE)); }
        for (int i = 0; i < (int)wk.size() && i < 3; i++) {
            float ry = cy + 28 + i * 28;
            medal("week", i + 1, px - 2, ry - 2, 24);
            text(u.games[wk[i].g].name, 13, 1, px + 30, ry + 2, hexc(INK), 0, w - 130);
            text(dur(wk[i].mins), 13, 1, x + w - 18, ry + 2, hexc(MUTE), 2);
        }
    }
    rring(x, y, w, h, r, 5, WHITE);
    if (sel) focusRing(x, y, w, h, r);
}

static void tileMosaic(const OvItem& it, bool sel) {
    Game& g = U().games[it.gi];
    float x = it.x, y = it.y + (sel ? -2 : 0), w = it.w, h = it.h, r = 10;
    shadow(x, y, w, h, r, 14, 6, .12f);
    rrect(x, y, w, h, r, WHITE);
    if (g.icon) imgCover(g.icon, x + 5, y + 5, w - 10, h - 10);
    else {
        rgrad(x + 5, y + 5, w - 10, h - 10, 5, mixc(g.col, WHITE, .1f), mixc(g.col, hexc(0x15151c), .55f), 1);
        int pt = (int)std::min(h * .7f, w * .45f);
        text(g.ini, pt, 1, x + w - 8, y + h - lineH(pt, 1) * .82f, hexc(0, 40), 2);
    }
    rring(x, y, w, h, r, 5, WHITE);
    if (sel) focusRing(x, y, w, h, r);
    medalsFor(it.gi, x + w + 10, y - 12, 38, sel);
}

void ovDraw(float dt) {
    if (ovItems.empty() && !U().games.empty()) ovLayout();
    ovSelect();
    ovPanX.step(dt, 10); ovPanY.step(dt, 10);
    if (U().games.empty()) { emptyBox(EMO.at("none"), "No play records yet", 640, 350); return; }
    clip(34, 84, 1212, 534);
    float px = ovPanX.v, py = ovPanY.v;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < (int)ovItems.size(); i++) {
            bool sel = i == S.of;
            if ((pass == 1) != sel) continue;
            OvItem it = ovItems[i];
            it.x += px; it.y += py;
            if (it.x > 1300 || it.x + it.w < -20 || it.y > 760 || it.y + it.h < 40) continue;
            if (S.grid) tileMosaic(it, sel);
            else if (it.type == 0) tileGame(it, sel);
            else if (it.type == 1) tileJump(it, sel);
            else tileStat(it, sel);
            int k = i;
            addHit(it.x, it.y, it.w, it.h, [k] { if (S.of == k) ovAct(); else S.of = k; });
        }
    if (!S.grid) {
        float PW = VW - 20, H = VH - 34 - 24, cw = (PW - 3 * 18) / 4, ch = (H - 2 * 20) / 3;
        int lastPageCells = 0;
        for (auto& it : ovItems) if (it.page == ovPages - 1) lastPageCells += it.w > cw * 1.5f ? 2 : 1;
        for (int c = lastPageCells; c < 12; c++) {
            float x = VX + 10 + (ovPages - 1) * (PW + 40) + (c % 4) * (cw + 18) + px, y = VY + 12 + (c / 4) * (ch + 20);
            if (x > 1300) continue;
            rring(x, y, cw, ch, 10, 2.5f, withA(hexc(0xd3d9e1), .8f));
        }
    }
    noclip();
    if (!S.grid && ovPages > 1) {
        float w = ovPages * 18 + 12 + 28, x = 640 - w / 2, y = VY + VH - 36;
        rrect(x, y, w, 28, 14, withA(WHITE, .85f));
        int cur = ovItems[S.of].page;
        float dx = x + 14;
        for (int p = 0; p < ovPages; p++) {
            addHit(dx - 4, y, p == cur ? 30 : 18, 28, [p] { for (int i = 0; i < (int)ovItems.size(); i++) if (ovItems[i].page == p) { S.of = i; return; } });
            if (p == cur) { rgrad(dx, y + 9, 22, 10, 5, hexc(0xc084fc), hexc(0x22d3ee), 2); dx += 30; }
            else { circle(dx + 5, y + 14, 5, hexc(0xd3d9e0)); dx += 18; }
        }
    }
}

static std::vector<PerStat> ranked;
static Anim rkY, rkIn;
static int rkDir = 1;
static std::string rkFollow;
void rkScrollBy(float dy) { rkY.t += dy; }
static std::string noYear(const std::string& s) { size_t p = s.rfind(' '); return s.substr(0, p); }
static std::string perName(int p, int back) {
    static const char* NOW[5] = {"Today", "This week", "This month", "This year", "All time"};
    if (p > 3 || !back) return NOW[p];
    i64 a = perStart(p, back), z = perStart(p, back - 1) - 86400;
    struct tm x = tmL(a), y = tmL(z);
    if (p == 3) return std::to_string(x.tm_year + 1900);
    if (p == 2) return monthYear(a);
    if (back == 1) return p ? "Last week" : "Yesterday";
    bool now = y.tm_year == tmL(gToday).tm_year;
    if (p == 0) return now ? noYear(dLong(a)) : dLong(a);
    return (x.tm_mon == y.tm_mon ? std::to_string(x.tm_mday) : noYear(dShort(a))) + " – " + (now ? noYear(dShort(z)) : dShort(z));
}
static std::string sortName(int i) {
    static const char* a[4] = {"Play time", "Launches", "Last played", "First played"};
    if (i == 1 && S.per == 0) return "Sessions";
    if (i == 1 && S.per != 4) return "Days played";
    return a[i];
}
static void rkBuild() {
    static int kU = -1, kP = -1, kS = -1, kG = -1, kB = -1;
    if (kU == gUi && kP == S.per && kS == S.sort && kG == gDataGen && kB == S.back) return;
    kU = gUi; kP = S.per; kS = S.sort; kG = gDataGen; kB = S.back;
    ranked = perStats(S.per, S.back);
    ranked.erase(std::remove_if(ranked.begin(), ranked.end(), [](const PerStat& p) { return p.mins <= 0 && S.per != 4; }), ranked.end());
    std::stable_sort(ranked.begin(), ranked.end(), [](const PerStat& a, const PerStat& b) {
        if (S.sort == 1 && a.cnt != b.cnt) return a.cnt > b.cnt;
        if (S.sort == 2 && a.last != b.last) return a.last > b.last;
        if (S.sort == 3 && a.first != b.first) return a.first < b.first;
        return a.mins > b.mins;
    });
}
u64v rkPicked() { rkBuild(); return S.rk >= 0 && S.rk < (int)ranked.size() && ranked[S.rk].g < (int)U().games.size() ? U().games[ranked[S.rk].g].id : 0; }
void rkPick(u64v id) {
    rkBuild();
    for (int i = 0; i < (int)ranked.size(); i++) if (id && U().games[ranked[i].g].id == id) { S.rk = i; return; }
    S.rk = std::max(0, std::min(S.rk, (int)ranked.size() - 1));
}
static void setPer(int p) { S.per = (p + 5) % 5; S.back = 0; S.rk = 0; rkY.set(0); }
static void rkGo(int back) {
    rkDir = back > S.back ? -1 : 1;
    S.back = back;
    S.rk = 0;
    rkY.set(0);
    rkIn.set(0);
}
bool rkStep(int d) {
    int b = std::max(0, std::min(S.back - d, perOldest(S.per)));
    if (S.per > 3 || b == S.back) return false;
    rkGo(b);
    return true;
}

void rkPress(int b) {
    rkBuild();
    S.rk = std::max(0, std::min(S.rk, (int)ranked.size() - 1));
    if (b == B_LEFT) setPer(S.per - 1);
    else if (b == B_RIGHT) setPer(S.per + 1);
    else if (b == B_UP && S.rk > 0) S.rk--;
    else if (b == B_DOWN && S.rk < (int)ranked.size() - 1) S.rk++;
    else if (b == B_Y) {
        int id = ranked.empty() ? -1 : ranked[S.rk].g;
        S.sort = (S.sort + 1) % 4;
        rkBuild();
        S.rk = 0;
        for (int i = 0; i < (int)ranked.size(); i++) if (ranked[i].g == id) S.rk = i;
        toast("Sorted by " + sortName(S.sort));
    } else if (b == B_B && S.back) rkGo(0);
    else if (b == B_A && !ranked.empty()) {
        std::vector<int> l;
        for (auto& r : ranked) l.push_back(r.g);
        openDet(ranked[S.rk].g, l);
    }
}

void rkDraw(float dt) {
    rkBuild();
    User& u = U();
    S.rk = std::max(0, std::min(S.rk, (int)ranked.size() - 1));
    static const char* PW[4] = {"today", "this week", "this month", "this year"};
    std::string when = S.per > 3 ? "" : !S.back ? PW[S.per] : S.per == 0 ? (S.back == 1 ? "yesterday" : "that day") : S.per == 1 ? (S.back == 1 ? "last week" : "that week") : S.per == 2 ? "that month" : "that year";
    i64 from = perStart(S.per, S.back), to = perStart(S.per, S.back - 1) - 86400;
    if (S.per > 3) setTitle("Top games of all time");
    else if (!S.back) setTitle("Top games " + when, S.per ? dShort(from) + " to today" : dShort(gToday));
    else if (S.per > 1) setTitle("Top games of " + perName(S.per, S.back));
    else setTitle("Top games " + (S.back == 1 ? when : S.per ? "of the week" : "of the day"), S.per ? dShort(from) + " to " + dShort(to) : dLong(from));
    setAcc(ranked.empty() ? u.col : u.games[ranked[S.rk].g].col);
    header(S.per <= 1 ? "week" : "rank", "Top games");
    {
        const std::vector<std::string> T = {"Day", "Week", "Month", "Year", "All time"};
        const float hy = VY + 6, tw = segW(T), sw = 252, x0 = 650 - (tw + 12 + sw) / 2, sx = x0 + tw + 12;
        tabs(x0, hy, T, S.per, [](int i) { setPer(i); });
        barBox(sx, hy, sw);
        if (S.per > 3) {
            i64 f = 0;
            for (auto& g : u.games) if (g.first && (!f || g.first < f)) f = g.first;
            text(f ? "Since " + dShort(f) : "Everything", 14, 1, sx + sw / 2, midY(hy, 44, 14), hexc(MUTE), 1);
        } else {
            bool older = S.back < perOldest(S.per), newer = S.back > 0;
            arrowKey(sx + 12, hy + 13, -1, older);
            arrowKey(sx + sw - 32, hy + 13, 1, newer);
            text(perName(S.per, S.back), 14, 1, sx + sw / 2, midY(hy, 44, 14), hexc(S.back ? 0x7c3aed : INK), 1, sw - 80);
            float cw = std::max(22.f, textW("R stick", 10, 1) + 8);
            keyChip("R stick", sx + sw / 2 - cw / 2, hy - 9);
            addHit(sx + 44, hy, sw - 88, 44, [] { if (S.back) rkGo(0); });
            addHit(sx, hy, 48, 44, [] { rkStep(-1); });
            addHit(sx + sw - 48, hy, 48, 44, [] { rkStep(1); });
        }
    }
    rightHint("Y", "Sorted by", sortName(S.sort));

    const float cR = 16, cC = 88, cT = 152, cB = 556, cBW = 228, cP = 886, cN = 1016, cL = VW - 18;
    float hy = VY + 66;
    text("Rank", 12, 1, VX + cR, hy, hexc(MUTE));
    text("Title", 12, 1, VX + cT, hy, hexc(MUTE));
    text("Share of play", 12, 1, VX + cB, hy, hexc(MUTE));
    text("Play time", 12, 1, VX + cP, hy, hexc(MUTE), 1);
    text(S.per == 4 ? "Launches" : S.per == 0 ? "Sessions" : "Days played", 12, 1, VX + cN, hy, hexc(MUTE), 1);
    text(S.sort == 3 ? "First played" : "Last played", 12, 1, VX + cL, hy, hexc(MUTE), 2);
    rkIn.t = 1;
    rkIn.step(dt, 14);
    float in = clampf(rkIn.v, 0, 1), sa = gAlpha, dx = (1 - in) * 28 * rkDir;
    if (ranked.empty()) { gAlpha *= in; emptyBox(EMO.at("sleep"), "Nothing played " + (S.per > 3 ? "yet" : when), 640 + dx, 380); gAlpha = sa; return; }

    const float top = VY + 92, rowH = 62, gap = 8, viewH = VY + VH - 4 - top;
    float selTop = S.rk * (rowH + gap);
    // only chase the pick when it changes, the rest of the time the right stick can scroll wherever it wants
    std::string fk = std::to_string(S.rk) + "|" + std::to_string(S.per) + "|" + std::to_string(S.sort) + "|" + std::to_string(S.back) + "|" + std::to_string(gUi);
    if (rkFollow != fk) {
        rkFollow = fk;
        if (selTop + rkY.t < 0) rkY.t = -selTop;
        if (selTop + rowH + rkY.t > viewH) rkY.t = viewH - selTop - rowH;
    }
    rkY.t = clampf(rkY.t, std::min(0.f, viewH - ranked.size() * (rowH + gap) + gap), 0);
    rkY.step(dt, 14);
    int mx = 1;
    for (auto& r : ranked) mx = std::max(mx, r.mins);
    clip(VX - 10, top - 10, VW + 20, viewH + 10);
    gAlpha *= in;
    for (int i = 0; i < (int)ranked.size(); i++) {
        float y = top + i * (rowH + gap) + rkY.v;
        if (y > 720 || y + rowH < 0) continue;
        bool sel = i == S.rk;
        Game& g = u.games[ranked[i].g];
        float x = VX + dx, w = VW;
        if (sel) shadow(x, y, w, rowH, 10, 10, 3, .06f);
        rrect(x, y, w, rowH, 10, withA(WHITE, sel ? 1 : .72f));
        if (sel) focusRing(x + 3, y + 3, w - 6, rowH - 6, 8, 3);
        int rank = i + 1;
        if (S.sort == 0 && rank <= 3) medal(S.per <= 1 ? "week" : "total", rank, x + cR + 14, y + 13, 34, sel ? std::sin(gT * 3.2f) * 5 : 0);
        else text(std::to_string(rank), 17, 1, x + cR + 32, midY(y, rowH, 17), hexc(MUTE), 1);
        framed(g.icon, g.col, g.ini, x + cC, y + 9, 44, 44, 6, 3);
        text(g.name, 16, 1, x + cT, midY(y, rowH, 16), hexc(INK), 0, cB - cT - 30);
        rrect(x + cB, y + rowH / 2 - 6, cBW, 12, 6, hexc(0xeef1f5));
        rgrad(x + cB, y + rowH / 2 - 6, std::max(12.f, cBW * ranked[i].mins / mx), 12, 6, mixc(g.col, WHITE, .2f), g.col, 2);
        text(dur(ranked[i].mins), 15, 1, x + cP, midY(y, rowH, 15), hexc(INK), 1);
        text(num(ranked[i].cnt), 15, 1, x + cN, midY(y, rowH, 15), hexc(INK), 1);
        i64 l = ranked[i].last, f = ranked[i].first;
        // one single day shows the clock, "today" 8 times in a row helps nobody. +1 kasi last sits 1 sec before the real end
        std::string lab = S.sort == 3 ? (f ? dShort(f) : "–") : S.per == 0 ? hm((int)((l + 1 - dayStart(l)) / 60)) : S.back ? dShort(l) : ago(l);
        text(lab, 15, 1, x + cL, midY(y, rowH, 15), hexc(INK), 2);
        int k = i;
        addHit(x, y, w, rowH, [k] { if (S.rk == k) { std::vector<int> l; for (auto& r : ranked) l.push_back(r.g); openDet(ranked[k].g, l); } else S.rk = k; });
    }
    gAlpha = sa;
    noclip();
}
