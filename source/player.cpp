#include "album.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

enum { K_NEAR, K_OVER, K_WORD };
enum { L_FINE, L_OPENING, L_BROKEN };
static const float FILMX = 150, FILMW = 144, FILMH = 81, GRIP = 20;
static const Uint32 SOFT = 0x666d7a;

namespace {
struct View { Box clip, card, ring, row; float line[2], k[3]; };
const View PVIEW[4] = {
    {{198, 39, 884, 497, 21}, {186, 27, 908, 597, 32}, {181.5f, 22.5f, 917, 606, 36.5f}, {186, 536, 908, 84, 32}, {177, 926}, {1, 0, 0}},
    {{0, 0, 1280, 720, 0}, {0, 0, 1280, 720, 0}, {24.5f, 24.5f, 1231, 671, 25.5f}, {186, 602, 908, 74, 28}, {177, 926}, {0, 1, 0}},
    {{49, 61, 786, 442, 19}, {37, 49, 810, 542, 32}, {32.5f, 44.5f, 819, 551, 36.5f}, {37, 503, 810, 84, 32}, {28, 1224}, {0, 0, 1}},
    {{264, 28, 752, 423, 18}, {254, 18, 772, 443, 28}, {249.5f, 13.5f, 781, 452, 32.5f}, {186, 635, 908, 84, 32}, {177, 926}, {0, 0, 0}}};
struct Fader { float o = 0, m = 1, o0 = 0, m0 = 1, to = 0, t = 9; };
struct Face { SnapP p; float o = 1; bool kept = false; };
struct Gone { SnapP p; bool kept = false, gone = false; int at = 0; };
struct Mate { SnapP p, old; float o = 1; };
struct Drag { int grab = 0; bool on = false; float x = 0, y = 0, dx = 0, t = 0, film = 0, lo = 0, hi = 0; };
struct Slip { float ring = 0, film = 0, a = 0, b = 0; };
struct Roll { SnapP p; SDL_Texture* tex = nullptr; bool on = false, failed = false, paused = false, scrub = false; };

struct Fresh {
    SnapP p, reel;
    int gen = -1, ui = -1, gi = -1, home = PV_PLAYER;
    View g = PVIEW[0], from = PVIEW[0];
    float u = 1, t = 0, late = 0, sad = 0, pc = 0;
    bool on = true, all = false, wait = false, knob = false, spin = false, bad = false;
    int to = 0;
    float row = 0, r0 = 0, v = 1;
    bool sliding = false, moving = false, idle = false, woke = false, pull = false;
    Gone old;
    std::vector<Face> deck;
    std::vector<SnapP> shy;
    float quiet = 0;
    Drag drag;
    Slip slip;
    float a = 0, b = 0, since = 0, done = 0, stick = 0;
    bool was = true, saving = false, failed = false, whole = false, noL = false, noR = false;
    float fx = 0, fa = 0, fb = 0, fm = 640, ft = 0;
    int kept = 0;
    std::vector<Mate> four;
    std::vector<i64> dots;
    double at = 0, at0 = 0;
    float k = 1, note = 0, flash = 0, ask = 0, lit = 0, litT = -1;
    const char* said = "";
    bool good = true;
    SDL_Texture* litPic = nullptr;
    int litMore = 0;
};
struct : Fresh {
    Anim show;
    bool hush = false, live = false;
    struct { Fader rest, skip, play, roll, pills, exit, tool, reel, mark, side, toast, mine, info[3]; } f;
    struct { float ctl = 1, ring = 0, bad = 0, hold = 0, lift = 0, all = 0, word = 0, ask = 0, cut = 1, L = 1, R = 1, save = 1; } r;
} V;
}

static Roll gRoll;
static SDL_Texture* gKept = nullptr;
static int gStamp = 0;

float playShown() { return V.show.v; }
static float jsRound(float v) { return std::floor(v + .5f); }
static float playLen(const Snap& p) { return p.shot.video ? std::max(0.f, p.secs) : 5; }
static bool playMine() { return gRoll.on && gRoll.p == V.p; }
static int playLoad() { return !V.p->shot.video ? L_FINE : !playMine() ? L_OPENING : gRoll.failed ? L_BROKEN : gRoll.tex ? L_FINE : L_OPENING; }
static bool playStill() { return !V.p->shot.video && !V.all; }
static int playTouch() { return V.drag.grab > G_SWIPE ? V.drag.grab : 0; }
static float halfT(float t) { return clampf(jsRound(t * 2) / 2, 0, playLen(*V.p)); }
static float snapT(float t) { return jsRound(t * FILMX) / FILMX; }
static int wrap(int i, int n) { return (i % n + n) % n; }
static SDL_Texture* picOf(const Snap& p) { return p.big ? p.big : p.tex; }
static bool lost(const Snap& p) { return p.tried && p.bigTried && !picOf(p); }
std::vector<long> playSig() {
    if (!S.av) return {};
    std::vector<long> v = {S.pv, V.all, V.ask > 0, V.saving, V.failed, (long)albList().size()};
    if (S.pv == PV_CUT) v.insert(v.end(), {(long)(V.a * 1000), (long)(V.b * 1000), (long)(V.t * 1000)});
    return v;
}
static void say(const char* s, bool good) { V.said = s; V.good = good; V.note = 2; }
static void hide(const SnapP& p) { p->seen = 0; V.shy.push_back(p); }

static void copyTex(SDL_Texture* from, SDL_Texture*& to) {
    int w = 0, h = 0, w2 = 0, h2 = 0;
    SDL_QueryTexture(from, nullptr, nullptr, &w, &h);
    if (to) SDL_QueryTexture(to, nullptr, nullptr, &w2, &h2);
    if (w != w2 || h != h2) {
        Snap::drop(to);
        to = SDL_CreateTexture(gR, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
        if (!to) return;
        SDL_SetTextureScaleMode(to, SDL_ScaleModeLinear);
        SDL_SetTextureBlendMode(to, SDL_BLENDMODE_BLEND);
    }
    SDL_Texture* was = SDL_GetRenderTarget(gR);
    if (SDL_SetRenderTarget(gR, to)) return Snap::drop(to);
    SDL_SetRenderDrawColor(gR, 0, 0, 0, 255);
    SDL_RenderClear(gR);
    SDL_SetTextureColorMod(from, 255, 255, 255);
    SDL_SetTextureAlphaMod(from, 255);
    SDL_RenderCopy(gR, from, nullptr, nullptr);
    SDL_SetRenderTarget(gR, was);
}
// a closed clip leaves its last picture behind till the next one has its own. n that one only opens once the slide is done, so no copy needed
static bool freeze() {
    if (!playMine() || !gRoll.tex) return false;
    gKept = gRoll.tex;
    return true;
}
static void clipStop() {
    if (gRoll.on) platClipClose();
    gRoll = Roll();
}
static void clipStart(const SnapP& p, bool play) {
    clipStop();
    platClipOpen(p->shot);
    platClipPause(!play);
    gRoll.p = p;
    gRoll.on = true;
    gRoll.paused = !play;
}

static const Moment& momOf(Snap& p) {
    if (p.stamp != gStamp) { p.stamp = gStamp; p.m = momentOf(U(), detGame(), p.shot.t); }
    return p.m;
}
static bool sameNight(Snap& q) {
    const Moment& m = momOf(*V.p);
    return m.known && q.shot.t > m.a - 121 && q.shot.t < m.b + 121 && momOf(q).known && q.m.a == m.a;
}
static void playDeal(bool fresh) {
    auto far = [](const SnapP& q) { return std::llabs(q->shot.t - V.p->shot.t); };
    auto in = [](const std::vector<SnapP>& v, const SnapP& q) { return std::find(v.begin(), v.end(), q) != v.end(); };
    std::vector<SnapP> want, now;
    for (auto& q : albList()) if (q != V.p && (momOf(*V.p).known ? sameNight(*q) : far(q) < 10800)) want.push_back(q);
    std::stable_sort(want.begin(), want.end(), [&](const SnapP& x, const SnapP& y) { return far(x) < far(y); });
    if (want.size() > 4) want.resize(4);
    for (auto& e : V.four) now.push_back(e.p);
    if (fresh || want.size() != now.size() || std::none_of(want.begin(), want.end(), [&](const SnapP& q) { return in(now, q); })) {
        std::stable_sort(want.begin(), want.end(), [](const SnapP& x, const SnapP& y) { return x->shot.t < y->shot.t; });
        V.four.clear();
        for (auto& q : want) V.four.push_back(Mate{q});
        return;
    }
    size_t i = 0;
    for (auto& e : V.four) {
        if (in(want, e.p)) continue;
        while (in(now, want[i])) i++;
        e = Mate{want[i++], e.p, 0};
    }
}
static void playDots() {
    V.dots.clear();
    if (momOf(*V.p).known) for (auto& q : albList()) if (sameNight(*q)) V.dots.push_back(q->shot.t);
}
static void playTimes() {
    if (V.gen == gDataGen && V.ui == gUi && V.gi == detGame()) return;
    V.gen = gDataGen; V.ui = gUi; V.gi = detGame();
    gStamp++;
    V.at = (double)V.p->shot.t;
    V.k = 1;
    playDots();
    if (S.pv == PV_DETAILS) playDeal(true);
}

static void playFades(float q);
static void playSlide() { V.r0 = V.row; V.v = 0; V.sliding = true; }
static void cutDrop() {
    if (!V.saving) return;
    V.saving = false;
    platCutStop();
    albForget();
}
static void playClear() {
    cutDrop();
    clipStop();
    platFilmClose();
    for (auto& p : V.shy) p->seen = 1;
    static_cast<Fresh&>(V) = Fresh();
}
void playOpen() {
    playClear();
    auto& l = albList();
    if (l.empty()) return;
    S.ai = std::max(0, std::min(S.ai, (int)l.size() - 1));
    platMark("player", S.ai);
    S.av = true;
    S.pv = PV_PLAYER;
    V.p = l[S.ai];
    V.to = S.ai;
    V.row = (float)S.ai;
    V.deck = {Face{V.p}};
    playTimes();
    playFades(9);
    if (V.p->shot.video) clipStart(V.p, true);
}
static void playGo(int v) {
    if (v == S.pv) return;
    if (S.pv == PV_PLAYER || S.pv == PV_DETAILS) V.home = S.pv;
    V.from = V.g;
    V.u = V.u == 1 && (v == PV_CUT || S.pv == PV_CUT) ? -.2f : 0;
    V.quiet = V.since = V.ask = 0;
    V.idle = V.pull = false;
    if (V.row != V.to && (V.drag.on || !V.sliding)) playSlide();
    V.drag = Drag();
    S.pv = v;
    if (v == PV_DETAILS) playDeal(true);
    cutDrop();
}
static void playBack() {
    const bool cut = S.pv == PV_CUT;
    if (S.pv == PV_PLAYER) { S.av = V.flash > 0; return; }
    playGo(S.pv == PV_DETAILS ? PV_PLAYER : V.home);
    if (cut) V.on = V.was;
}
static void playWake() { V.quiet = 0; V.idle = false; }
static void playSeek(float t) {
    if (playMine() && !gRoll.failed) platClipSeek(t);
    gRoll.scrub = false;
}
static void playJump(float t) {
    const float v = clampf(t, 0, playLen(*V.p));
    V.slip.ring += V.t - v;
    V.slip.film += V.t - v;
    V.stick = 0;
    V.t = v;
    playSeek(v);
}
static void playStep(int k);
static void playToggle() {
    const bool on = !V.on;
    if (playStill() || V.saving) return;
    if (playLoad() == L_BROKEN) { clipStart(V.p, true); V.on = true; return; }
    if (on && S.pv == PV_CUT) { if (V.t < V.a - .001f || V.t > V.b - .05f) playJump(V.a); }
    else if (on && !playLoad() && V.t >= playLen(*V.p)) { if (V.all) playStep(1); else playJump(0); }
    V.on = on;
}
static void playAll() {
    if (albList().size() < 2) return;
    const bool done = V.p->shot.video && V.t >= playLen(*V.p) && !playLoad();
    V.all = !V.all;
    if (!V.all) return;
    if (!V.p->shot.video) V.t = 0;
    V.on = true;
    if (done) playStep(1);
}
static void playSet(int j) {
    const SnapP was = V.p;
    clipStop();
    S.ai = j;
    V.p = albList()[j];
    playTimes();
    playDots();
    V.t = V.late = V.sad = V.slip.ring = V.ask = 0;
    const Moment &a = momOf(*was), &b = momOf(*V.p);
    V.at0 = a.known && b.known && a.a == b.a ? V.at : (double)V.p->shot.t;
    V.k = 0;
    V.drag = Drag();
    V.moving = V.on = true;
    if (S.pv == PV_DETAILS) playDeal(false);
}
static void playShow(int j, int k) {
    auto& l = albList();
    if (j < 0 || j >= (int)l.size() || l[j] == V.p) return;
    const SnapP p = l[j];
    platMark(p->shot.video ? "next: a video" : "next: a photo", j);
    const bool kept = freeze();
    if (k) {
        V.old = Gone{V.p, kept, false, V.to};
        V.deck = {Face{p}};
        V.to += k;
        playSlide();
    } else {
        bool in = false;
        for (auto& c : V.deck) {
            if (c.p == V.p) c.kept = kept; else if (c.p == p) c.kept = false;
            in |= c.p == p;
        }
        if (!in) V.deck.push_back(Face{p, 0});
        V.row = (float)(V.to = j);
        V.sliding = false;
        V.old = Gone();
    }
    playSet(j);
    platMark("next: done", V.moving);
}
static void playStep(int k) {
    const int n = (int)albList().size();
    if (n > 1) playShow(wrap(S.ai + k, n), S.pv < PV_DETAILS ? k : 0);
}
static void playDelete() {
    if (V.p->shot.path.empty() || (S.pv != PV_PLAYER && S.pv != PV_DETAILS)) return;
    if (V.ask <= 0) { V.ask = 3; return; }
    auto& l = albList();
    const SnapP p = V.p;
    const bool kept = freeze(), gone = platCutDelete(p->shot);
    clipStop();
    V.ask = 0;
    if (!gone) { V.t = 0; say("Couldn't delete it", false); return; }
    albVoid();
    const int i = albFind(p->shot);
    if (i >= 0) l.erase(l.begin() + i);
    if (l.empty()) { S.av = false; return; }
    const int j = std::max(0, i) % (int)l.size();
    if (l.size() < 2) V.all = false;
    if (S.pv == PV_PLAYER) {
        V.old = Gone{p, kept, true, j - 1};
        V.deck = {Face{l[j]}};
        V.to = j;
        V.row = j - 1.f;
        playSlide();
    } else {
        V.deck = {Face{p, 1, kept}, Face{l[j], 0}};
        V.row = (float)(V.to = j);
        V.sliding = false;
    }
    playSet(j);
    if (S.pv == PV_DETAILS) playDeal(true);
}
// refresh or a new cut: same pic, new spot. move the whole row over w/ it so on screen literally nothing happens
void playForget() {
    if (!S.av || !V.p) return;
    const int j = albFind(V.p->shot), d = j - V.to;
    if (j < 0) { S.av = false; return; }
    S.ai = j;
    V.to += d; V.old.at += d;
    V.row += d; V.r0 += d;
    if (albList().size() < 2) V.all = false;
    V.gen = -1;
}
void playDrop() {
    playClear();
    albBigs(nullptr, 0);
    gKept = nullptr;
    V.show.set(0);
    if (V.hush) musicHush(V.hush = false);
}

static void cutOpen() {
    const SnapP& p = V.p;
    if (S.pv == PV_CUT || !p->shot.video || playLen(*p) < 1 || playLoad() || V.sliding || V.drag.grab) return;
    V.t = snapT(V.t);
    V.a = halfT(V.t - 3);
    V.b = halfT(V.t + 3);
    V.slip = Slip();
    V.stick = 0;
    V.was = V.on;
    V.on = V.failed = false;
    V.reel = p;
    platFilmOpen(p->shot, (int)FILMW * 2, (int)FILMH * 2, V.t);
    playGo(PV_CUT);
}
static void cutTrim(int k) {
    const float v = halfT(V.t), wide = V.b - V.a, len = playLen(*V.p);
    if (V.saving || V.drag.grab > G_FILM || (k == G_A ? v > len - 1 : v < 1)) return;
    float a = k == G_A ? v : V.a, b = k == G_A ? V.b : v;
    if (b - a < 1) { if (k == G_A) b = std::min(len, a + wide); else a = std::max(0.f, b - wide); }
    V.slip.a += V.a - a;
    V.slip.b += V.b - b;
    V.a = a;
    V.b = b;
    playJump(v);
}
static void cutNudge(int d) {
    if (V.saving) return;
    V.on = false;
    playJump(d > 0 ? std::floor(V.t * 2 + 1.01f) / 2 : std::ceil(V.t * 2 - 1.01f) / 2);
}
static void cutSave() {
    if (V.since < .6f || V.saving || V.whole) return;
    if (V.drag.grab) playUp(true, true);
    V.done = 0;
    V.on = V.failed = false;
    V.saving = true;
    platCutStart(V.p->shot, (int)std::lround(halfT(V.a) * 2), (int)std::lround(halfT(V.b) * 2));
}
static void cutKeep(const CutNow& c) {
    SDL_Texture *film = platFilmTex(gR, (int)std::lround(V.a)), *pic = nullptr;
    if (film) copyTex(film, pic);   // blurry stand in for the new one till its real pic is loaded. the flash hides the crime
    const SnapP was = V.p;
    V.saving = false;
    platCutStop();
    albForget();
    playGo(PV_PLAYER);
    say(c.album ? "Saved in your Album" : "Saved on the SD card", true);
    const int i = albFind(c.shot);
    if (i < 0 || !S.av) return Snap::drop(pic);
    const SnapP p = albList()[i];
    if (c.len > 0) p->secs = (float)c.len;
    if (p->tex) Snap::drop(pic); else p->tex = pic;
    hide(was);
    V.deck = {Face{p, 0}};
    V.row = (float)(V.to = i);
    V.sliding = false;
    V.old = Gone();
    V.flash = .59f;
    playSet(i);
}

static float playReach() { return V.g.clip.w * (.875f + V.g.k[K_OVER] / 8) + 57 - 33 * V.g.k[K_OVER]; }
static float playPull() { return V.drag.grab == G_SWIPE && V.drag.on ? clampf(V.drag.dx / playReach(), -1, 1) : 0; }
bool playDown(int grab, float x, float y) {
    V.woke = V.idle;
    playWake();
    if (!V.p || !grab || V.drag.grab || V.saving) return false;
    const float len = std::max(.1f, playLen(*V.p)), film = V.t + V.slip.film;
    Drag d;
    d.grab = grab;
    d.x = x; d.y = y;
    if (grab == G_SWIPE) {
        if (albList().size() < 2 || S.pv > PV_FULL) return false;
        V.drag = d;
        return true;
    }
    if (grab == G_RING) {
        if (V.moving || playLoad()) return false;
        const SDL_FPoint k = ringSpot(V.g.ring, V.t / len);
        d.on = std::hypot(x - k.x, y - k.y) > 20;
        V.drag = d;
        if (d.on) playJump(ringNear(V.g.ring, x, y) * len);
        return true;
    }
    if (S.pv != PV_CUT) return false;
    V.on = V.pull = false;
    if (grab == G_FILM) {
        d.on = V.slip.film != 0;
        d.t = V.t = clampf(film, 0, len);
        V.slip.film = V.stick = 0;
    } else {
        d.t = V.t = grab == G_A ? V.a : V.b;
        d.film = film;
        d.lo = grab == G_A ? 0 : V.a + 1;
        d.hi = grab == G_A ? V.b - 1 : len;
        V.slip.film = film - V.t;
    }
    V.drag = d;
    return true;
}
void playMove(float x, float y) {
    Drag& d = V.drag;
    if (!d.grab) return;
    if (d.grab == G_SWIPE) {
        d.dx = x - d.x;
        if (std::fabs(d.dx) > 6) d.on = true;
        if (!V.sliding) V.row = V.to - playPull();
    } else if (d.grab == G_RING) {
        if (d.on || std::hypot(x - d.x, y - d.y) >= 3) { d.x = x; d.y = y; d.on = true; }
    } else if (d.grab == G_FILM) {
        const float t = d.t - (x - d.x) / FILMX, v = clampf(t, 0, playLen(*V.p));
        if (std::fabs(x - d.x) >= 3) d.on = true;
        V.t = snapT(v);
        V.slip.film = (t - v) * .22f;
    } else {
        V.t = clampf(snapT(d.t + (x - d.x) / FILMX), d.lo, d.hi);
        (d.grab == G_A ? V.a : V.b) = V.t;
        V.slip.film = d.film - V.t;
    }
}
bool playUp(bool mine, bool lostIt) {
    const Drag d = V.drag;
    const bool woke = V.woke;
    V.woke = false;
    if (!mine) return woke;
    if (!d.grab) return true;
    V.drag = Drag();
    if (d.grab == G_SWIPE) {
        if (!d.on) return woke;
        if (!lostIt && std::fabs(d.dx) > 60) playStep(d.dx < 0 ? 1 : -1); else playSlide();
        return true;
    }
    if (d.grab > G_FILM) {
        const float v = clampf(halfT(V.t), d.lo, d.hi);
        (d.grab == G_A ? V.slip.a : V.slip.b) += V.t - v;
        V.slip.film += V.t - v;
        V.t = (d.grab == G_A ? V.a : V.b) = v;
    }
    if (d.on || d.grab != G_RING) playSeek(V.t);
    return true;
}
void playStick(float x, float dt) {
    if (!V.p || !x || V.saving || V.drag.grab) {
        if (V.pull) playSeek(V.t);
        V.pull = false;
        return;
    }
    V.on = false;
    V.pull = true;
    V.stick = 0;
    V.t = clampf(V.t + x * std::fabs(x) * 3 * dt, 0, playLen(*V.p));
}
void playPress(int b) {
    const bool cut = S.pv == PV_CUT;
    if (!V.p) { S.av = false; return; }
    playWake();
    if (b == B_A) playToggle();
    else if (b == B_B) playBack();
    else if (b == B_L || b == B_R) {
        if (cut) cutTrim(b == B_L ? G_A : G_B);
        else if (V.p->shot.video && !V.sliding && !playLoad()) playJump(V.t + (b == B_L ? -5 : 5));
    } else if (b == B_LEFT || b == B_RIGHT) { if (cut) cutNudge(b == B_LEFT ? -1 : 1); else playStep(b == B_LEFT ? -1 : 1); }
    else if (b == B_X) { if (cut) cutSave(); else cutOpen(); }
    else if (cut) return;
    else if (b == B_Y) playGo(S.pv == PV_DETAILS ? PV_PLAYER : PV_DETAILS);
    else if (b == B_ZR) { if (S.pv == PV_FULL) playBack(); else playGo(PV_FULL); }
    else if (b == B_MINUS) playAll();
    else if (b == B_ZL) playDelete();
}

static void fadeStep(Fader& f, float to, float dt, float wait = 0, float out = .13f) {
    if (f.to != to) { f.o0 = f.o; f.m0 = f.m; f.to = to; f.t = 0; }
    f.t += dt;
    const float t = to ? f.t - wait - .06f : f.t;
    f.o = f.o0 + (to - f.o0) * easeSoft(t / (to ? .26f : out));
    f.m = f.m0 + ((to ? 0 : 1) - f.m0) * (to ? easeBox(t / .4f) : easeSoft(t / .24f));
}
struct Tall { float h[3]; };
static Tall infoTall() { return Tall{{momOf(*V.p).known ? 188.f : 0, 86, V.four.size() > 2 ? 258.f : V.four.size() ? 156.f : 0}}; }
static void playFades(float q) {
    const Snap& p = *V.p;
    auto& f = V.f;
    auto& r = V.r;
    const int v = S.pv, load = playLoad();
    const bool clip = p.shot.video, cut = v == PV_CUT, still = playStill(), gone = cut || (V.idle && (V.on || still));
    const Tall tall = infoTall();
    fadeStep(f.rest, !cut, q, .16f, .08f);
    fadeStep(f.skip, cut || !clip || load == L_BROKEN ? 0 : load && V.wait ? .36f : 1, q, .16f, .08f);
    fadeStep(f.play, !still, q);
    fadeStep(f.roll, v == PV_FULL && albList().size() > 1, q);
    fadeStep(f.pills, v == PV_PLAYER || v == PV_DETAILS, q, .06f);
    fadeStep(f.exit, v == PV_FULL && !V.idle, q);
    fadeStep(f.tool, cut, q, .18f);
    fadeStep(f.reel, cut, q, .14f, .1f);
    fadeStep(f.mark, cut, q, .24f, .1f);
    fadeStep(f.side, cut, q, .12f);
    fadeStep(f.toast, V.note > 0 && v != PV_FULL, q, .12f);
    fadeStep(f.mine, !p.shot.path.empty(), q);
    for (int i = 0; i < 3; i++) fadeStep(f.info[i], v == PV_DETAILS && tall.h[i] > 0, q, .04f + .04f * i, .08f);
    r.ctl = ramp(r.ctl, V.idle ? 0 : 1, q / (V.idle ? .45f : .18f));
    r.ring = ramp(r.ring, V.moving || gone ? 0 : 1, q / (V.idle ? .45f : V.moving || gone ? .1f : .24f));
    r.bad = ramp(r.bad, !V.moving && (load == L_BROKEN || (!clip && lost(p))), q / .2f);
    r.hold = ramp(r.hold, playTouch() || V.pull, q / .18f);
    r.lift = ramp(r.lift, v == PV_FULL, q / .18f);
    r.all = ramp(r.all, V.all, q / .24f);
    r.word = ramp(r.word, v == PV_DETAILS, q / .24f);
    r.ask = ramp(r.ask, V.ask > 0, q / .24f);
    r.cut = ramp(r.cut, !clip || playLen(p) < 1 || load == L_BROKEN || V.wait ? .36f : 1, q * 3.2f);
    r.L = ramp(r.L, V.noL ? .36f : 1, q * 4.3f);
    r.R = ramp(r.R, V.noR ? .36f : 1, q * 4.3f);
    r.save = ramp(r.save, V.whole || V.since < .6f ? .36f : 1, q * 3.2f);
}
static void playAsk(bool rush) {
    auto& l = albList();
    const int n = (int)l.size(), at = S.ai;
    auto near = [&](int d) -> const SnapP& { return l[wrap(at + d, n)]; };
    const SnapP bigs[4] = {V.p, near(1), near(-1), V.deck[0].p};
    albBigs(bigs, 4);
    for (int d : {0, 1, -1}) albAsk(J_THUMB, near(d));
    albAsk(J_BIG, V.p);
    for (auto& e : V.four) e.p->keep = true;
    if (!rush && S.pv != PV_CUT) {
        for (int d : {1, -1}) albAsk(J_BIG, near(d));
        for (int d : {0, 1, -1}) albAsk(J_LEN, near(d));
        for (int d : {2, -2}) { albAsk(J_THUMB, near(d)); albAsk(J_LEN, near(d)); }
        if (S.pv == PV_DETAILS) for (auto& e : V.four) { albAsk(J_THUMB, e.p); albAsk(J_LEN, e.p); }
        for (int d = 3; d < 7; d++) for (int s : {1, -1}) albAsk(J_THUMB, near(d * s));
    }
    albWork(at, 12);
}
static void playTick(float dt) {
    playTimes();
    auto& l = albList();
    const int n = (int)l.size();
    const SnapP hold = V.p;
    Snap& p = *hold;
    const bool cut = S.pv == PV_CUT;
    float len = std::max(.1f, playLen(p));
    if (V.u < 1) {
        V.u = std::min(1.f, V.u + dt / .42f);
        const float e = easeBox(V.u), *a = &V.from.clip.x, *b = &PVIEW[S.pv].clip.x;
        for (size_t i = 0; i < sizeof(View) / sizeof(float); i++) (&V.g.clip.x)[i] = e == 1 ? b[i] : a[i] + (b[i] - a[i]) * e;
    }
    if (V.sliding) {
        V.v = std::min(1.f, V.v + dt / .36f);
        V.row = V.r0 + (V.to - V.r0) * easeBox(V.v) - playPull();
        if (V.v == 1) {
            if (V.old.p && V.old.gone) hide(l[wrap(V.old.at, n)]);
            V.sliding = false;
            V.row = (V.to = S.ai) - playPull();
            V.old = Gone();
        }
    }
    auto inDeck = [](const SnapP& q) { return std::any_of(V.deck.begin(), V.deck.end(), [&](const Face& c) { return c.p == q; }); };
    if (V.deck.size() > 1 || V.deck[0].o < 1) {
        const size_t me = std::find_if(V.deck.begin(), V.deck.end(), [](const Face& c) { return c.p == V.p; }) - V.deck.begin();
        for (size_t j = 0; j < V.deck.size(); j++) V.deck[j].o = clampf(V.deck[j].o + (j > me ? -dt : dt) / .22f, 0, 1);
        const bool full = me < V.deck.size() && V.deck[me].o == 1;
        std::vector<Face> stay;
        for (size_t j = 0; j < V.deck.size(); j++) {
            if (j < me ? !full : j == me || V.deck[j].o > 0) stay.push_back(V.deck[j]);
            else hide(V.deck[j].p);
        }
        V.deck.swap(stay);
    }
    for (size_t i = 0; i < V.shy.size();) {
        Snap& s = *V.shy[i];
        if (s.seen < 1 && !inDeck(V.shy[i])) s.seen = std::min(1.f, s.seen + dt / .24f);
        if (s.seen < 1) i++; else V.shy.erase(V.shy.begin() + i);
    }
    for (auto& e : V.four) e.o = std::min(1.f, e.o + dt / .25f);
    if (V.k < 1) { V.k = std::min(1.f, V.k + dt / .35f); V.at = V.at0 + ((double)p.shot.t - V.at0) * easeOut(V.k); }
    const Drag& d = V.drag;
    const int grab = playTouch();
    for (float* s : {&V.slip.ring, &V.slip.film, &V.slip.a, &V.slip.b}) {
        if (s == &V.slip.film && grab > G_RING) continue;
        *s *= std::exp(-15 * dt);
        if (std::fabs(*s) < .003f) *s = 0;
    }
    if (grab > G_FILM) V.stick += (1 - V.stick) * (1 - std::exp(-22 * dt)); else if (!V.slip.film) V.stick = 0;
    if (grab == G_RING && d.on) {
        const float s = V.t / len, w = ringNear(V.g.ring, d.x, d.y), k = w - s > .5f ? 0 : w - s < -.5f ? 1 : w;
        V.t = clampf(s + clampf(k - s, -3 * dt, 3 * dt), 0, 1) * len;
    }
    V.moving = V.sliding || (d.grab == G_SWIPE && d.on) || V.deck.size() > 1 || V.deck[0].o < 1;
    const bool busy = V.sliding || grab || d.on;
    bool slow = false, over = false;
    float shown = -1;
    if (p.shot.video) {
        if (!playMine() && !busy && !V.moving) clipStart(hold, V.on);
        if (playMine()) {
            const bool scrub = (grab > G_FILM || (grab && d.on) || V.pull) && !gRoll.failed;
            if (scrub) platClipScrub(V.t); else if (gRoll.scrub) playSeek(V.t);
            gRoll.scrub = scrub;
            gRoll.tex = platClipTex(gR);
            const ClipNow now = platClipNow();
            gRoll.failed = now.state == CLIP_FAILED;
            over = now.state == CLIP_ENDED;
            if (now.len > 0 && now.len != p.secs) len = std::max(.1f, p.secs = now.len);
            const bool run = V.on && !busy && !gRoll.failed && !over;
            if (run == gRoll.paused) { gRoll.paused = !run; platClipPause(!run); }
            // it cant jump past the last tenth, so near the end the knob only goes forward. seeing it hop back drives me nuts
            if (run && gRoll.tex) V.t = std::min(len, now.pos > len - .12f ? std::max(V.t, now.pos) : now.pos);
            slow = !gRoll.failed && !over && (!gRoll.tex || (run && now.busy));
            shown = now.pos;
        }
    } else {
        if (V.on && V.all && !busy) V.t = std::min(len, V.t + dt);
        over = V.t >= len;
    }
    const int load = playLoad();
    V.late = slow ? V.late + dt : 0;
    V.wait = V.late > .25f;
    V.sad = load == L_BROKEN ? V.sad + dt : 0;
    if (load == L_BROKEN) V.on = V.idle = false;
    if (!V.moving) {
        V.pc = playStill() ? 1 : clampf((V.t + V.slip.ring) / len, 0, 1);
        V.bad = load == L_BROKEN;
        V.spin = V.wait;
        V.knob = p.shot.video && !V.bad && !V.spin;
    }
    if (S.pv == PV_FULL && !V.idle && !busy && !load && !V.wait && (V.quiet += dt) > 2.6f) V.idle = true;
    V.note -= dt; V.flash -= dt; V.ask -= dt;
    if (cut) {
        const float v = halfT(V.t);
        V.since += dt;
        V.fx = 640 - (V.t + V.slip.film) * FILMX;
        V.fa = (V.a + V.slip.a) * FILMX;
        V.fb = (V.b + V.slip.b) * FILMX;
        V.fm = 640 - V.slip.film * V.stick * FILMX;
        V.ft = V.t;
        V.kept = (int)jsRound((halfT(V.b) - halfT(V.a)) * 10);
        V.whole = V.kept == (int)jsRound(len * 10);
        V.noL = V.saving || v > len - 1;
        V.noR = V.saving || v < 1;
    } else if (V.reel && V.f.reel.o < .01f) { platFilmClose(); V.reel.reset(); }
    playFades(dt);
    playAsk(V.sliding || load == L_OPENING);
    SDL_Texture* pic = playMine() && gRoll.tex ? gRoll.tex : picOf(p);
    if (pic && (pic != V.litPic || shown != V.litT)) V.litMore = 3;
    if (pic && (V.lit -= dt) <= 0 && V.litMore > 0) { litTake(pic, !V.litPic); V.lit = .2f; V.litPic = pic; V.litT = shown; V.litMore--; }
    if (V.saving) {
        const CutNow c = platCutNow();
        if (c.state == CUT_DONE) return cutKeep(c);
        if (c.state == CUT_BUSY) V.done = c.part;
        else { V.failed = true; V.saving = false; platCutStop(); }
    }
    if (V.sad > 3 && V.all && S.ai < n - 1) return playStep(1);
    if (!V.on || busy || load || !(p.shot.video || V.all)) return;
    if (cut) { if (over || V.t >= V.b) playJump(V.a); return; }
    if (!over) return;
    V.t = len;
    if (std::fabs(V.slip.ring) < .01f * len) { if (V.all && S.ai < n - 1) playStep(1); else V.on = false; }
}

static float write(const std::string& s, int pt, int kind, float x, float base, Col c, int align = 0, float maxW = 0) { return text(s, pt, kind, x, base - ascOf(pt, kind), c, align, maxW); }
static void hit(float x, float y, float w, float h, std::function<void()> fn, int grab = 0) { if (V.live) addHit(x, y, w, h, std::move(fn), grab); }
static void press(float x, float y, float w, float h, int b) { hit(x, y, w, h, [b] { playPress(b); }); }
static void panel(float x, float y, float w, float h, float r, float a, float blur, float dy, float sh) {
    lift(x, y, w, h, r, blur, dy, sh);
    rrect(x, y, w, h, r, withA(WHITE, a));
    rring(x, y, w, h, r, 2, WHITE);
}
static void pillBox(float x, float y, float w) { panel(x, y, w, 46, 18, .92f, 14, 4, .12f); }
static float keyW(const std::string& k) { return k.empty() ? 0 : k == "L" || k == "R" ? 26 : k.size() == 2 ? 31 : k == "Stick" ? textW(k, 12, 1) + 16 : 23; }
static void padKey(const std::string& k, float x, float cy, Col c) {
    const float w = keyW(k), y = cy + .5f;
    if (!w) return;
    rring(x, cy - 11, w, 23, w > 23 ? 8 : 11.5f, 1.7f, c);
    if (k == "◀▶") {
        softTri(x + 5.2f, y, x + 9.6f, y - 3.4f, x + 9.6f, y + 3.4f, 0, c);
        softTri(x + 17.8f, y, x + 13.4f, y - 3.4f, x + 13.4f, y + 3.4f, 0, c);
    } else if (k == "−" || k == "+") {
        rrect(x + 6.3f, y - 1.1f, 10.4f, 2.2f, 1.1f, c);
        if (k == "+") rrect(x + 10.4f, y - 5.2f, 2.2f, 10.4f, 1.1f, c);
    } else write(k, 12, 1, x + w / 2, cy + 4, c, 1);
}
static void chip(const std::string& k, float x, float y, float w, float h, float r) {
    rrect(x, y, w, h, r, WHITE);
    rring(x, y, w, h, r, 1.5f, hexc(0xc9cfd7));
    write(k, 12, 1, x + w / 2, y + h / 2 + 4, hexc(SOFT), 1);
}
static void playGlyph(float x, float y, float k, float rad, Col c) { softTri(x + 1.6f * k, y + 1.8f * k, x + 1.6f * k, y + 14.2f * k, x + 12.2f * k, y + 8 * k, rad, c); }
static void photoIcon(float x, float y, float k, Col c) {
    static const float P[10] = {2.6f, 10.4f, 5.6f, 7.5f, 7.5f, 9.2f, 10, 6.2f, 12.6f, 9.2f};
    rring(x, y, 15 * k, 13 * k, 3.5f * k, 1.65f * k, c);
    circle(x + 4.8f * k, y + 4.7f * k, 1.25f * k, c);
    for (int i = 0; i < 8; i += 2) softLine(x + P[i] * k, y + P[i + 1] * k, x + P[i + 2] * k, y + P[i + 3] * k, 1.65f * k, c);
}
static std::string tenths(float t) { const int n = (int)std::floor(t * 10 + .001f); return mss(n / 10.f + .01f) + "." + std::to_string(n % 10); }
static std::string roundly(float t) { return (int)jsRound(t * 10) % 10 == 5 ? tenths(t) : mss(jsRound(t)); }
static std::string minuteOf(double t) { const i64 l = (i64)t; return hm((int)((l - dayStart(l) + 30) / 60)); }

static void playSlot(const Snap& p, SDL_Texture* pic, SDL_Texture* old, float keep, float d, float op) {
    const Box& c = V.g.clip;
    const float over = V.g.k[K_OVER], a = std::min(1.f, std::fabs(d)), e = a * (1 - over), w = c.w * (1 - e / 4), h = c.h * (1 - e / 4), r = c.r + (16 - c.r) * e, sa = gAlpha;
    const float x = c.x + c.w / 2 + (d > 0 ? 1 : d < 0 ? -1 : 0) * (playReach() * a + (c.w * (.75f + over / 4) + 24) * (std::fabs(d) - a)) - w / 2, y = c.y + c.h / 2 - h / 2;
    if (op < .004f || x > 1280 || x + w < 0) return;
    gAlpha = sa * op;
    if (e > 0) lift(x, y, w, h, r, 30, 12, .2f * e);
    auto cover = [&](SDL_Texture* t) { if (r < .5f) imgCover(t, x, y, w, h); else roundCover(t, x, y, w, h, r); };
    if (pic) cover(pic);
    else {
        rrect(x, y, w, h, r, hexc(0xe6eaf0));
        photoGlyph(x + w / 2 - 24, y + h / 2 - 18, 48, 36, hexc(0xc3cad4, (Uint8)(lost(p) ? 255 : 120 + 80 * std::sin(gT * 4))));
    }
    if (old && keep > 0) { gAlpha = sa * op * keep; cover(old); gAlpha = sa * op; }
    if (e > 0) rrect(x, y, w, h, r, hexc(0xf1f3f8, (Uint8)(66 * e)));
    if (e > 0 && p.shot.video) {
        const float len = playLen(p);
        const std::string s = len > 0 ? mss(jsRound(len)) : "";
        const float tw = s.empty() ? 28 : 36 + textW(s, 14, 1), k = 29 * w / 1280, tx = d > 0 ? x + k : x + w - k - tw, ty = y + h - k - 27;
        gAlpha = sa * op * e;
        rrect(tx, ty, tw, 27, 9, hexc(0x0d0f14, 204));
        playGlyph(tx + 9.3f, ty + 7.6f, .74f, .74f, WHITE);
        write(s, 14, 1, tx + 25.4f, ty + 18.5f, WHITE);
    }
    gAlpha = sa;
    const int side = (int)jsRound(d);
    hit(x, y, w, h, [side] {
        if (V.sliding) return;
        if (!side) playToggle(); else if (S.pv == PV_PLAYER) playStep(side);
    }, G_SWIPE);
}
static void playSlots() {
    auto& l = albList();
    const int n = (int)l.size();
    const float near = S.pv == PV_FULL && V.moving ? 1 : clampf(V.g.k[K_NEAR] * 2 - 1, 0, 1);
    if (V.sliding && S.pv < PV_DETAILS) hit(0, V.g.clip.y, 1280, V.g.clip.h, [] {}, G_SWIPE);
    for (int i = (int)std::ceil(V.row - 1.6f); i <= V.row + 1.6f; i++) {
        const float d = i - V.row, far = std::min(1.f, std::fabs(d));
        const bool out = V.old.p && V.old.at == i;
        if (i == V.to || (!out && n < 2)) continue;
        const SnapP& p = out ? V.old.p : l[wrap(i, n)];
        if (!out && p != V.p && std::any_of(V.deck.begin(), V.deck.end(), [&](const Face& c) { return c.p == p; })) continue;
        playSlot(*p, picOf(*p), out && V.old.kept ? gKept : nullptr, S.pv == PV_FULL ? 1 : 1 - V.v, d, (out && V.old.gone ? 1 - far : p->seen) * (1 - (1 - near) * far));
    }
    for (auto& c : V.deck) {
        const bool me = c.p == V.p;
        playSlot(*c.p, me && playMine() && gRoll.tex ? gRoll.tex : !me && c.kept ? gKept : picOf(*c.p), nullptr, 0, me ? V.to - V.row : 0, c.o);
    }
}
static void playBox() {
    const Box& c = V.g.clip;
    const Fader& f = V.f.toast;
    const float sa = gAlpha;
    if (V.flash > 0) rrect(c.x, c.y, c.w, c.h, c.r, withA(WHITE, .94f * (1 - easeSoft(1 - V.flash * 2))));
    if (f.o > .01f) {
        const float in = V.good ? 41.f : 18, tw = in + 18 + textW(V.said, 15, 1), x = c.x + c.w - 14 - tw, y = c.y + 14 - 12 * f.m;
        gAlpha = sa * f.o;
        lift(x, y, tw, 42, 21, 20, 6, .26f);
        rrect(x, y, tw, 42, 21, WHITE);
        if (V.good) {
            rapp(x + 10, y + 10, 22, 22, 11);
            softLine(x + 17, y + 21.4f, x + 19.8f, y + 24.2f, 2.4f, WHITE);
            softLine(x + 19.8f, y + 24.2f, x + 25, y + 18.6f, 2.4f, WHITE);
        }
        write(V.said, 15, 1, x + in, y + 26, hexc(INK));
    }
    if (V.r.bad > .01f) {
        const std::string s = V.p->shot.video && V.p->shot.path.empty() ? "Can't play this one here, try Album on the HOME Menu" : "Couldn't open this one " + EMO.at("none");
        const float tw = textW(s, 16, 1) + 44, x = c.x + c.w / 2, y = c.y + c.h / 2;
        gAlpha = sa * V.r.bad;
        lift(x - tw / 2, y - 23, tw, 46, 23, 20, 6, .26f);
        rrect(x - tw / 2, y - 23, tw, 46, 23, WHITE);
        write(s, 16, 1, x, y + 5.5f, hexc(INK), 1);
    }
    gAlpha = sa;
}
static void playRing() {
    const Box& b = V.g.ring;
    const float over = V.g.k[K_OVER], sa = gAlpha, x = b.x, y = b.y, w = b.w, h = b.h;
    if (V.r.ring > .01f) {
        gAlpha = sa * V.r.ring;
        if (over > 0) ringBar(b, 15, hexc(0xffffff, (Uint8)(242 * over)));
        ringBar(b, 9, hexc(0xdfe4ea));
        if (V.spin) ringBar(b, 9, nullptr, .12f, std::fmod(std::max(0.f, V.late - .25f) / 1.2f, 1.f)); else if (!V.bad && V.pc > 0) ringBar(b, 9, nullptr, V.pc);
        if (V.knob) {
            const SDL_FPoint k = ringSpot(b, V.pc);
            const float r = 13 * (1 + .3f * easeBox(V.r.hold));
            lift(k.x - r, k.y - r, r * 2, r * 2, r, 9, 2, .36f);
            circle(k.x, k.y, r, WHITE);
        }
        gAlpha = sa;
    }
    if (S.pv == PV_CUT || !V.p->shot.video || playLoad() || (V.idle && V.on)) return;
    hit(x - 36, y - 36, w + 72, 72, [] {}, G_RING);
    hit(x - 36, y + h - 36, w + 72, 72, [] {}, G_RING);
    hit(x - 36, y + 36, 72, h - 72, [] {}, G_RING);
    hit(x + w - 36, y + 36, 72, h - 72, [] {}, G_RING);
}
static void skipButton(float x, float y, bool fwd) {
    const float k = V.f.skip.o, s = 1.0625f, X = x + 8, Y = y + 8, a = fwd ? 0 : 3.94f, cx = fwd ? x + 32 : x - 6;
    const Col c = mixc(WHITE, hexc(INK), k);
    auto at = [&](float v) { return X + (fwd ? 32 - v : v) * s; };
    circle(x + 25, y + 25, 25, WHITE);
    rring(x, y, 50, 50, 25, 2, mixc(WHITE, hexc(0xdde2e8), k));
    arcStroke(X + 16 * s, Y + 16.39f * s, 10.6f * s, a, a + 5.485f, 2.4f * s, c, true);
    rrect(at(8.2f) - 1.2f * s, Y + 2.8f * s, 2.4f * s, 7.4f * s, 1.2f * s, c);
    rrect(std::min(at(7), at(14.4f)), Y + 7.8f * s, 7.4f * s, 2.4f * s, 1.2f * s, c);
    write("5", 15, 1, x + 25, y + 30.5f, c, 1);
    rrect(cx, y + 32, 24, 21, 7, WHITE);
    rring(cx, y + 32, 24, 21, 7, 1.5f, mixc(WHITE, hexc(0xc9cfd7), k));
    write(padName(fwd ? B_R : B_L), 12, 1, cx + 12, y + 46.5f, mixc(WHITE, hexc(SOFT), k), 1);
    if (V.f.skip.to == 1 && !V.idle) press(x - 6, y - 2, 62, 57, fwd ? B_R : B_L);
}
static void playRow(const Game& g) {
    const Box& b = V.g.row;
    const Snap& p = *V.p;
    const int n = (int)albList().size();
    const float cy = b.y + (b.h - 4) / 2, mid = b.x + b.w / 2, sa = gAlpha, room = b.w / 2 - 210, x = b.x, R = b.x + b.w - 26;
    gAlpha = sa * V.r.ctl * V.f.rest.o;
    if (gAlpha > .005f) {
        if (g.icon) roundCover(g.icon, x + 24, cy - 24, 48, 48, 13); else rrect(x + 24, cy - 24, 48, 48, 13, g.col);
        write(g.name, 17, 1, x + 84, cy - 3, hexc(INK), 0, room);
        write(dLong(p.shot.t) + ", " + hm((int)((p.shot.t - dayStart(p.shot.t)) / 60)), 14, 0, x + 84, cy + 17, hexc(SOFT), 0, room);
        const float len = playLen(p), top = V.bad ? cy - 9.5f : cy - (n > 1 ? 22.5f : 13), up = top - 3 * easeBox(V.r.lift), ny = V.bad ? top : top + 26;
        if (!p.shot.video) photoIcon(R - 24, up + 2.6f, 1.6f, hexc(INK));
        else if (!V.bad) {
            const std::string all = "/ " + (len > 0 ? mss(jsRound(len)) : "–"), now = mss(len > 0 && V.t >= len ? jsRound(len) : V.t) + " ";
            write(all, 21, 1, R, up + 21, hexc(SOFT), 2);
            write(now, 21, 1, R - textW(now + all, 21, 1), up + 21, hexc(INK));
        }
        if (n > 1) {
            const Fader& f = V.f.roll;
            const std::string nth = std::to_string(S.ai + 1) + " of " + std::to_string(n);
            const float nw = textW(nth, 14, 0), gx = R - nw - 31;
            write(nth, 14, 0, R, ny + 15, hexc(SOFT), 2);
            if (f.o > .01f) {
                gAlpha *= f.o;
                padKey("◀▶", gx, ny + 10, hexc(INK));
                if (f.to && !V.idle) press(gx - 12, ny - 12, nw + 55, 44, B_RIGHT);
            }
        }
    }
    gAlpha = sa * V.r.ctl * std::min(1.f, V.f.skip.o * 3);
    if (V.f.skip.o > .01f) { skipButton(mid - 99, cy - 25, false); skipButton(mid + 49, cy - 25, true); }
    gAlpha = sa;
}
static void playButton() {
    const Box& b = V.g.row;
    const Fader& f = V.f.play;
    const float x = b.x + b.w / 2 - 31, y = b.y + (b.h - 4) / 2 - 31, sa = gAlpha;
    gAlpha = sa * V.r.ctl * f.o * (V.saving ? .36f : 1);
    if (gAlpha > .005f) {
        circle(x + 31, y + 31, 31, hexc(INK));
        if (V.on && !V.bad && !playStill()) { rrect(x + 22.9f, y + 21.1f, 5.85f, 19.8f, 2.34f, WHITE); rrect(x + 33.25f, y + 21.1f, 5.85f, 19.8f, 2.34f, WHITE); }
        else softTri(x + 26.5f, y + 22.6f, x + 26.5f, y + 40.3f, x + 40.5f, y + 31.5f, 1.35f, WHITE);
        chip("A", x + 43, y + 41, 25, 25, 12.5f);
        if (f.to && !V.idle && !V.saving) press(x, y, 68, 66, B_A);
    }
    gAlpha = sa;
}
static void playTag(float x, float y, float secs) {
    const std::string s = secs > 0 ? mss(jsRound(secs)) : "";
    const float w = s.empty() ? 24 : 30 + textW(s, 14, 1);
    rrect(x - w, y - 24, w, 24, 8, hexc(0x1c1f26, 235));
    softTri(x - w + 8.8f, y - 15.8f, x - w + 8.8f, y - 8.3f, x - w + 15.2f, y - 12, .86f, WHITE);
    write(s, 14, 1, x - w + 22, y - 7, WHITE);
}
static void playInfo(const Game& g) {
    const Snap& p = *V.p;
    const Moment& m = momOf(*V.p);
    const Tall tall = infoTall();
    const float sa = gAlpha;
    const Col ink = hexc(INK), soft = hexc(SOFT);
    float y = 327;
    for (float h : tall.h) if (h) y -= (h + 14) / 2;
    for (int i = 0; i < 3; i++) {
        const Fader& f = V.f.info[i];
        const float x = 880 + 48 * f.m, X = x + 20, top = y;
        if (!tall.h[i]) continue;
        y += tall.h[i] + 14;
        if (f.o < .01f) continue;
        gAlpha = sa * f.o;
        panel(x, top, 372, tall.h[i], 20, .94f, 20, 6, .1f);
        if (i == 1) {
            write(m.known ? "This far in" : "Played in total", 15, 0, X, top + 33, soft);
            write("First played", 15, 0, X + 172, top + 33, soft);
            write(dur(std::max(0, m.sofar - (m.known ? (int)std::lround(((double)p.shot.t - V.at) / 60) : 0))), 22, 1, X, top + 61, ink);
            write(g.first ? dShort(g.first) : "–", 22, 1, X + 172, top + 61, ink);
        } else if (i == 0) {
            auto at = [&](double t) { return X + 332 * (.2f + .6f * clampf((float)((t - m.a) / std::max<i64>(60, m.b - m.a)), 0, 1)); };
            const std::string s = minuteOf(std::floor(V.at / 60) * 60);
            const float mx = at(V.at), l = mx - (21 + textW(s, 15, 1)) / 2;
            write("You played", 15, 0, X, top + 30, soft);
            write("in one session", 15, 0, X + 9 + write(dur(m.played), 34, 1, X, top + 70, ink), top + 70, soft);
            rrect(X, top + 128, 332, 14, 7, hexc(0xe3e7ed));
            rrect(X + 66.4f, top + 128, 199.2f, 14, 7, hexc(0xcdb4fb));
            for (i64 t : V.dots) circle(at((double)t), top + 135, 4, WHITE);
            write(minuteOf((double)m.a), 14, 0, X + 66.4f, top + 163, soft, 1);
            write(minuteOf((double)m.b), 14, 0, X + 265.6f, top + 163, soft, 1);
            lift(mx - 42, top + 88, 84, 30, 15, 12, 4, .2f);
            softTri(mx - 7, top + 117, mx + 7, top + 117, mx, top + 124.6f, 0, ink);
            rrect(mx - 42, top + 88, 84, 30, 15, ink);
            if (p.shot.video) softTri(l + 4, top + 98.9f, l + 4, top + 107.1f, l + 11, top + 103, .95f, WHITE); else photoIcon(l, top + 96.5f, 1, WHITE);
            write(s, 15, 1, l + 21, top + 108, WHITE);
            lift(mx - 10, top + 125, 20, 20, 10, 7, 2, .36f);
            circle(mx, top + 135, 10, WHITE);
            circle(mx, top + 135, 5, ink);
        } else {
            write(m.known ? "From the same session" : "Around the same time", 15, 0, X, top + 30, soft);
            for (int j = 0; j < (int)V.four.size(); j++) {
                const Mate& e = V.four[j];
                const float bx = X + j % 2 * 172, by = top + 46 + (j >> 1) * 102;
                for (int k = e.o < 1 ? 0 : 1; k < 2; k++) {
                    const SnapP& q = k ? e.p : e.old;
                    if (!q) continue;
                    gAlpha = sa * f.o * (k ? e.o : 1);
                    if (SDL_Texture* t = q->tex ? q->tex : q->big) roundCover(t, bx, by, 160, 90, 12); else rrect(bx, by, 160, 90, 12, hexc(0xe3e7ed));
                    if (q->shot.video) playTag(bx + 153, by + 83, playLen(*q));
                }
                gAlpha = sa * f.o;
                if (f.to) hit(bx, by, 160, 90, [j] { if (j < (int)V.four.size()) playShow(albFind(V.four[j].p->shot), 0); });
            }
        }
    }
    gAlpha = sa;
}
static float keyRoom(int b) { const float w = keyW(padName(b)); return w ? w + 8 : 0; }
static float word(int b, float w) { return 18 + keyRoom(b) + w; }
static void playLine() {
    const Fader &f = V.f.pills, &D = V.f.mine;
    if (f.o < .01f) return;
    const float y = 656 + 36 * f.m, cy = y + 23, sa = gAlpha, k = V.r.word, ask = V.r.ask;
    const Col ink = hexc(INK);
    const bool many = albList().size() > 1;
    auto tw = [](const char* s) { return textW(s, 15, 1); };
    auto say2 = [&](int b, float x, const char* s, float w, float a, bool on) {
        padKey(padName(b), x + 9, cy, withA(ink, a));
        write(s, 15, 1, x + 9 + keyRoom(b), cy + 5, withA(ink, a));
        w = word(b, w);
        if (on && f.to) press(x, y, w, 46, b);
        return x + w + 2;
    };
    const float dw = tw("Details") + (tw("Hide details") - tw("Details")) * V.g.k[K_WORD], qw = tw("Delete") + (tw("Press again to delete") - tw("Delete")) * easeBox(ask);
    const float left = 14 + word(B_Y, dw) + 2 + word(B_X, tw("Cut")) + 2 + word(B_ZR, tw("Full screen")) + (many ? 2 + word(B_MINUS, tw("Play them all")) + 62 : 0);
    const float right = 18 + word(B_B, tw("Back")) + (many ? 2 + word(B_RIGHT, tw("Browse")) : 0), mine = 14 + word(B_ZL, qw);
    const float need = D.o > .01f ? std::max(0.f, left + right + mine + 32 - V.g.line[1]) * ask : 0, x0 = V.g.line[0] - need / 2, x1 = V.g.line[0] + V.g.line[1] + need / 2;
    gAlpha = sa * f.o;
    pillBox(x0, y, left);
    float x = x0 + 7;
    const float dx = x + 9 + keyRoom(B_Y);
    x = say2(B_Y, x, "", dw, 1, true);
    write("Details", 15, 1, dx, cy + 5, withA(ink, 1 - clampf(k * 3, 0, 1)));
    write("Hide details", 15, 1, dx, cy + 5, withA(ink, clampf(k * 1.5f - .5f, 0, 1)));
    x = say2(B_X, x, "Cut", tw("Cut"), V.r.cut, true);
    x = say2(B_ZR, x, "Full screen", tw("Full screen"), 1, true);
    if (many) {
        const float s = say2(B_MINUS, x, "Play them all", tw("Play them all"), 1, false) + 3, kx = s + 14 + 20 * easeBox(V.r.all);
        rrect(s, cy - 14, 48, 28, 14, hexc(0xa9b1bd));
        gAlpha *= V.r.all;
        if (V.r.all > 0) rapp(s, cy - 14, 48, 28, 14, 2);
        gAlpha = sa * f.o;
        lift(kx - 11, cy - 11, 22, 22, 11, 4, 1, .3f);
        circle(kx, cy, 11, WHITE);
        if (f.to) press(x, y, s + 57 - x, 46, B_MINUS);
    }
    pillBox(x1 - right, y, right);
    x = x1 - right + 7;
    if (many) x = say2(B_RIGHT, x, "Browse", tw("Browse"), 1, true);
    say2(B_B, x, "Back", tw("Back"), 1, true);
    if (D.o > .01f) {
        const float mx = (x0 + left + x1 - right - mine) / 2, qx = mx + 16 + keyRoom(B_ZL);
        gAlpha = sa * f.o * D.o;
        pillBox(mx, y, mine);
        say2(B_ZL, mx + 7, "", qw, 1, D.to > 0);
        write("Delete", 15, 1, qx, cy + 5, withA(ink, 1 - clampf(ask * 3, 0, 1)));
        write("Press again to delete", 15, 1, qx, cy + 5, withA(ink, clampf(ask * 1.5f - .5f, 0, 1)));
    }
    gAlpha = sa;
}
static void playSides() {
    const Fader& f = V.f.side;
    if (f.o < .01f || !V.reel) return;
    const float l = 28 - 40 * f.m, r = 1059 + 40 * f.m, X = r + 16, sa = gAlpha;
    const Col ink = hexc(INK), soft = hexc(SOFT);
    gAlpha = sa * f.o;
    panel(l, 174, 193, 132, 20, .94f, 20, 6, .1f);
    write("New length", 15, 0, l + 96.5f, 213, soft, 1);
    write(tenths(V.kept / 10.f), 34, 1, l + 96.5f, 253, ink, 1);
    write("of " + roundly(playLen(*V.reel)), 15, 0, l + 96.5f, 277, soft, 1);
    panel(r, 174, 193, 132, 20, .94f, 20, 6, .1f);
    rrect(X, 190, 161, 52, 26, mixc(WHITE, ink, V.r.save));
    if (V.saving) {
        const Box b{X + 3.5f, 193.5f, 154, 45, 22.5f};
        ringBar(b, 4, withA(WHITE, .22f));
        if (V.done < 0) ringBar(b, 4, nullptr, .2f, std::fmod(gT / 1.2f, 1.f)); else if (V.done > 0) ringBar(b, 4, nullptr, std::min(1.f, V.done));
        write("Saving", 18, 1, X + 80.5f, 222, WHITE, 1);
    } else {
        const float w = textW("Save", 18, 1), x = jsRound(X + 80.5f - (35 + w) / 2);
        rring(x, 203, 25, 25, 12.5f, 1.7f, WHITE);
        write("X", 12, 1, x + 12.5f, 219.5f, WHITE, 1);
        write("Save", 18, 1, x + 35, 222, WHITE);
        if (f.to) press(X, 190, 161, 52, B_X);
    }
    write(V.failed ? "Couldn't save it." : "Saves as a new video.", 14, 0, r + 96.5f, 267.5f, soft, 1);
    write(V.failed ? "Is the SD card full?" : "The first one stays.", 14, 0, r + 96.5f, 286.5f, soft, 1);
    gAlpha = sa;
}
static void playTools() {
    const Fader& f = V.f.tool;
    if (f.o < .01f) return;
    const Box& b = V.g.row;
    const float mid = b.x + b.w / 2, dy = 24 * f.m, y = 652 + dy, cy = y + 23, ry = b.y + (b.h - 4) / 2 - 23 + dy, sa = gAlpha;
    const Col ink = hexc(INK), c = withA(ink, V.saving ? .36f : 1), cl = withA(ink, V.r.L), cr = withA(ink, V.r.R);
    const std::string L = padName(B_L), R = padName(B_R);
    gAlpha = sa * f.o;
    const float hw = textW("Half a second", 15, 1), w = 134 + hw + textW("Pull the film", 15, 1), sx = 95 + hw;
    pillBox(28, y, w);
    padKey("◀▶", 44, cy, c);
    write("Half a second", 15, 1, 75, cy + 5, c);
    rring(sx + 9.1f, cy - 10.9f, 21.8f, 21.8f, 10.9f, 1.8f, c);
    circle(sx + 20, cy, 5, c);
    softTri(sx + 6.4f, cy - 3.8f, sx + 6.4f, cy + 3.8f, sx + 2, cy, .7f, c);
    softTri(sx + 33.6f, cy - 3.8f, sx + 33.6f, cy + 3.8f, sx + 38, cy, .7f, c);
    write("Pull the film", 15, 1, sx + 49, cy + 5, c);
    const float ew = 66 + textW("Cancel", 15, 1), lw = 43 + keyW(L) + textW("Start here", 15, 1), rw = 43 + keyW(R) + textW("End here", 15, 1);
    pillBox(1252 - ew, y, ew);
    padKey("B", 1267 - ew, cy, ink);
    write("Cancel", 15, 1, 1298 - ew, cy + 5, ink);
    pillBox(mid - 49 - lw, ry, lw);
    padKey(L, mid - 34 - lw, ry + 23, cl);
    write("Start here", 15, 1, mid - 26 - lw + keyW(L), ry + 28, cl);
    pillBox(mid + 49, ry, rw);
    padKey(R, mid + 64, ry + 23, cr);
    write("End here", 15, 1, mid + 72 + keyW(R), ry + 28, cr);
    if (f.to) {
        press(1252 - ew, y, ew, 46, B_B);
        if (!V.saving) press(28, y, hw + 65, 46, B_RIGHT);
        press(mid - 49 - lw, ry, lw, 46, B_L);
        press(mid + 49, ry, rw, 46, B_R);
    }
    gAlpha = sa;
}
static void playReel() {
    const Fader &f = V.f.reel, &m = V.f.mark;
    if (f.o < .01f || !V.reel) return;
    const float y = 500 + 24 * f.m, len = playLen(*V.reel), x0 = V.fx, x1 = x0 + len * FILMX, a = x0 + V.fa, b = x0 + V.fb, l = std::max(x0, -40.f), r = std::min(x1, 1320.f), sa = gAlpha;
    const Col hole = hexc(0xd7dde5), veil = withA(WHITE, .64f);
    gAlpha = sa * f.o;
    lift(l, y, r - l, 125, 16, 26, 8, .16f);
    rrect(l, y, r - l, 125, 16, WHITE);
    for (float x = x0 + 7 + 25 * std::max(0.f, std::ceil((-17 - x0) / 25)); x < std::min(1280.f, x1 - 9); x += 25) { rrect(x, y + 7, 10, 8, 3, hole); rrect(x, y + 110, 10, 8, 3, hole); }
    for (int s = std::max(0, (int)std::floor(-x0 / FILMX)); s < len && x0 + s * FILMX < 1280; s++) {
        const float x = x0 + s * FILMX + 3, w = std::min(1.f, len - s) * FILMX - 6;
        if (w < 1) break;
        if (SDL_Texture* t = platFilmTex(gR, s)) roundCover(t, x, y + 22, w, FILMH, 8); else rrect(x, y + 22, w, FILMH, 8, hexc(0xdfe4ea));
    }
    if (a > l) rrect(l, y, a - l, 125, 16, veil);
    if (b < r) rrect(b, y, r - b, 125, 16, veil);
    const bool on = f.to && !V.saving;
    if (on) hit(0, y - 8, 1280, 141, [] {}, G_FILM);
    appFrame(a - GRIP, y - 6, b - a + GRIP * 2, 137, 14, GRIP, 6, 8);
    rrect(a - 12, y + 43.5f, 4, 38, 2, WHITE);
    rrect(b + 8, y + 43.5f, 4, 38, 2, WHITE);
    if (on) { hit(a - 52, y - 8, 72, 141, [] {}, G_A); hit(b - 20, y - 8, 72, 141, [] {}, G_B); }
    const float my = y - 14 * m.m, k = 1 + .14f * easeBox(V.r.hold), px = clampf(V.fm, 60, 1220);
    gAlpha = sa * f.o * m.o;
    lift(V.fm - 5, my - 10, 10, 147, 5, 12, 3, .34f);
    rrect(V.fm - 5, my - 10, 10, 147, 5, WHITE);
    rapp(V.fm - 3, my - 8, 6, 143, 3, 0);
    lift(px - 40 * k, my - 1.5f - 14.5f * k, 80 * k, 29 * k, 14.5f * k, 12, 4, .24f);
    rrect(px - 40 * k - 2, my - 3.5f - 14.5f * k, 80 * k + 4, 29 * k + 4, 14.5f * k + 2, WHITE);
    rrect(px - 40 * k, my - 1.5f - 14.5f * k, 80 * k, 29 * k, 14.5f * k, hexc(INK));
    write(tenths(V.ft), (int)jsRound(17 * k), 1, px, my + 5, WHITE, 1);
    gAlpha = sa;
}
static void playExit() {
    const Fader& f = V.f.exit;
    if (f.o < .01f) return;
    const float w = 66 + textW("Exit full screen", 15, 1), x = 1234 - w, y = 46 - (S.pv == PV_FULL ? 0 : 28 * f.m), sa = gAlpha;
    gAlpha = sa * f.o;
    panel(x, y, w, 46, 18, .94f, 20, 6, .24f);
    padKey("B", x + 15, y + 23, hexc(INK));
    write("Exit full screen", 15, 1, x + 46, y + 28, hexc(INK));
    if (f.to) press(x, y, w, 46, B_B);
    gAlpha = sa;
}
void playDraw(float dt) {
    static SDL_Texture* dots = nullptr;
    const std::vector<Game>& gs = U().games;
    const int gi = detGame();
    if (S.av && (!V.p || gi >= (int)gs.size() || albList().empty())) S.av = false;
    const bool open = S.av && S.alb && S.det;
    V.show.t = open ? 1.f : 0.f;
    V.show.step(dt, 14);
    if (open) playTick(dt);
    else if (V.p) {
        cutDrop();
        if (gRoll.on) platClipPause(true);
        V.drag = Drag();
        if (V.show.v < .02f) return playDrop();
    }
    V.live = S.av && open;
    const bool hush = open && V.p->shot.video && (playMine() ? platClipNow().state < CLIP_ENDED : V.hush);
    if (hush != V.hush) musicHush(V.hush = hush);
    if (V.show.v < .01f || !V.p || gi >= (int)gs.size()) return;
    const Box c = V.g.card, b = V.g.row;
    const float over = V.g.k[K_OVER], sa = gAlpha;
    gAlpha = sa * clampf(V.show.v * 1.04f - .02f, 0, 1);
    hit(0, 0, 1280, 720, [] {});
    if (over < 1) {
        litDraw(dt);
        if (!dots) dots = dotSheet(1.6f, Col{255, 255, 255, 128});
        img(dots, 0, 0, 1280, 720);
        playInfo(gs[gi]);
        const float s2 = gAlpha;
        gAlpha *= 1 - clampf(over * 4, 0, 1);
        lift(c.x, c.y, c.w, c.h, c.r, 60, 22, .24f);
        rrect(c.x, c.y, c.w, c.h, c.r, WHITE);
        gAlpha = s2;
    }
    playSlots();
    playBox();
    if (over > 0) {
        const float s2 = gAlpha;
        gAlpha *= V.r.ctl * clampf(over * 6, 0, 1);
        lift(b.x, b.y, b.w, b.h, b.r, 34, 10, over * .3f);
        rrect(b.x, b.y, b.w, b.h, b.r, WHITE);
        gAlpha = s2;
    }
    playRing();
    playRow(gs[gi]);
    playSides();
    playLine();
    playTools();
    playReel();
    playExit();
    playButton();
    gAlpha = sa;
}
