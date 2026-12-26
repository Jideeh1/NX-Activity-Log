#include "app.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

struct Track { std::string title, src; Col a, b; float secs = 0; };
static std::vector<Track> gTr;
static int gCur = -1;

static struct {
    bool musicMuted = false, sfxMuted = false, launched = false;
    int vol = 70;
    int loop = 0;
    int last = -1;
    bool shuffle = false;
} P;
static std::vector<int> gHist, gFwd;

// gWant = what the user wants. the mixer only really pauses (gHwPaused) once the fade is done, all fades r by hand in musicTick
static bool gWant = false;
static bool gOpen = false;
static bool gStarted = false;
static bool gHwPaused = false;
static bool gHush = false;
static float gLevel = 0, gLevelT = 0, gRate = 1;
static float gPos = 0;

static Anim gBarA, gListA, gScroll;
static bool gBar = false, gList = false;
static int gF = 1, gSel = 0, gSeen = -1;
static float gVolPop = -1;

enum { F_PREV, F_PLAY, F_NEXT, F_SHUF, F_LOOP, F_VOL, F_LIST, F_MUS, F_SFX, F_N };

static bool gDirty = false;
static float gSaveT = 0;
void savePrefs() { gDirty = true; gSaveT = 1; }   // the real save waits a sec. holding volume kept hammering the sd card, kawawa naman
void prefsFlush() {
    if (!gDirty) return;
    gDirty = false;
    std::ostringstream o;
    o << "music_muted=" << P.musicMuted << "\nsfx_muted=" << P.sfxMuted << "\nvolume=" << P.vol << "\nloop="
      << (P.loop == 1 ? "one" : P.loop == 2 ? "off" : "all") << "\nlast=" << P.last << "\nlaunched=" << P.launched << "\ngrid=" << S.grid << "\nshuffle=" << P.shuffle << "\n";
    platWriteText("settings.txt", o.str());
}
static void loadPrefs() {
    std::istringstream in(platReadText("settings.txt"));
    std::string l;
    while (std::getline(in, l)) {
        size_t e = l.find('=');
        if (e == std::string::npos) continue;
        std::string k = l.substr(0, e), v = l.substr(e + 1);
        int n = atoi(v.c_str());
        if (k == "music_muted") P.musicMuted = n;
        else if (k == "sfx_muted") P.sfxMuted = n;
        else if (k == "volume") P.vol = std::max(0, std::min(100, n));
        else if (k == "loop") P.loop = v == "one" ? 1 : v == "off" ? 2 : 0;
        else if (k == "last") P.last = n;
        else if (k == "launched") P.launched = n;
        else if (k == "grid") S.grid = n;
        else if (k == "shuffle") P.shuffle = n;
    }
}

// song info is literally just the file name: "game - song" or "song (game)". anything else n the whole thing is the title
static Track parseTrack(const std::string& f) {
    Track t;
    t.title = f;
    size_t d = f.find(" - ");
    if (d != std::string::npos && d > 0) { t.src = f.substr(0, d); t.title = f.substr(d + 3); }
    else if (f.size() > 3 && f.back() == ')') {
        size_t o = f.rfind(" (");
        if (o != std::string::npos) { t.title = f.substr(0, o); t.src = f.substr(o + 2, f.size() - o - 3); }
    }
    static const std::map<std::string, std::pair<Uint32, Uint32>> C = {
        {"Activity Log", {0x5eead4, 0x0ea5e9}}, {"Wii Music", {0x7dd3fc, 0x2563eb}}, {"Wii Play", {0x93c5fd, 0x3b82f6}},
        {"Wii Play Motion", {0xa5b4fc, 0x4f46e5}}, {"Mii Maker", {0xfdba74, 0xf97316}}, {"Nintendo 3DS Camera", {0xcbd5e1, 0x475569}}};
    auto it = C.find(t.src);
    t.a = hexc(it != C.end() ? it->second.first : 0xc084fc);
    t.b = hexc(it != C.end() ? it->second.second : 0x22d3ee);
    return t;
}

static float vol01() { return P.vol / 100.f; }

static void fadeTo(float t, float secs) {
    gLevelT = t;
    gRate = std::fabs(t - gLevel) / std::max(.05f, secs);
}

static bool playTrack(int i, float fadeSecs) {
    gStarted = gHwPaused = false;
    gLevel = gLevelT = 0;
    platMusicVolume(0);
    // load first, THEN start at zero volume n fade up. nobody asked for a half loaded song at full blast in their ears
    gOpen = platMusicOpen(i);
    if (!gOpen) return false;
    gCur = i;
    gPos = 0;
    P.last = i;
    savePrefs();
    if (gWant && !P.musicMuted && !gHush) {
        platMusicStart();
        gStarted = true;
        fadeTo(1, fadeSecs);
    }
    return true;
}

// song wont open = try the next one over (d = which way), the one we came from goes last. all of em dead = no music, bahala na
static void go(int i, int d, float fade, std::vector<int>& pile) {
    int n = (int)gTr.size(), was = gCur;
    bool ok = false;
    for (int k = 0; k < n && !ok; k++) {
        int j = ((i + d * k) % n + n) % n;
        if (j != was || !k) ok = playTrack(j, fade);
    }
    if (!ok && was >= 0) ok = playTrack(was, fade);
    if (!ok) { gWant = false; gPos = 0; return; }
    if (was < 0 || was == gCur) return;
    pile.push_back(was);
    if (pile.size() > 50) pile.erase(pile.begin());
}

static void resume(float secs) {
    if (!gOpen) return go(std::max(0, gCur), 1, secs, gHist);
    if (!gStarted) { platMusicStart(); gStarted = true; gPos = 0; gLevel = 0; }
    if (gHwPaused) { platMusicPause(false); gHwPaused = false; }
    fadeTo(1, secs);
}

// for clips: the song fades out n picks up right where it was after. gWant stays as is kasi its not the user who paused it
void musicHush(bool on) {
    if (gHush == on) return;
    gHush = on;
    if (on) fadeTo(0, .25f);
    else if (gWant && !P.musicMuted) resume(.9f);
}

static void togglePlay() {
    if (P.musicMuted) { P.musicMuted = false; savePrefs(); gWant = true; resume(.7f); return; }
    gWant = !gWant;
    if (gWant) resume(.7f);
    else fadeTo(0, .35f);
}

static int nextIndex() {
    if (!P.shuffle || gTr.size() < 2) return gCur + 1;
    int i;
    do i = rand() % (int)gTr.size(); while (i == gCur);
    return i;
}
// shuffle: prev walks back thru what u really heard, next walks it forward again. no shuffle = plain list order
static void hop(int d, float fade) {
    std::vector<int>& from = d > 0 ? gFwd : gHist;
    int n = (int)gTr.size(), i = ((d > 0 ? nextIndex() : gCur - 1) + n) % n;
    while (!from.empty() && from.back() == gCur) from.pop_back();
    if (!from.empty() && (P.shuffle || from.back() == i)) { i = from.back(); from.pop_back(); }
    else if (d > 0) gFwd.clear();
    go(i, d, fade, d > 0 ? gHist : gFwd);
}

static void step(int d) {
    if (d < 0 && gPos > 3) return go(gCur, 1, .4f, gHist);
    gWant = gWant || !P.musicMuted;
    hop(d, .6f);
}

static void setMusicMuted(bool m) {
    P.musicMuted = m;
    savePrefs();
    if (m) fadeTo(0, .5f);
    else { gWant = true; resume(.9f); }
}

void musicInit() {
    loadPrefs();
    platSfxMute(P.sfxMuted);
    auto names = platMusicList();
    gTr.clear();
    for (size_t i = 0; i < names.size(); i++) {
        gTr.push_back(parseTrack(names[i]));
        gTr.back().secs = platMusicSeconds((int)i);
    }
    if (gTr.empty()) return;
    srand((unsigned)platNow());
    int pick = 0;
    if (!P.launched) {
        for (size_t i = 0; i < names.size(); i++)
            if (names[i] == "Activity Log - Software Library") pick = (int)i;
        P.launched = true;
    } else if (gTr.size() > 1) {
        do pick = rand() % (int)gTr.size(); while (pick == P.last);
    }
    gWant = !P.musicMuted;
    go(pick, 1, 1.8f, gHist);
}

void musicTick(float dt) {
    if (gDirty && (gSaveT -= dt) <= 0) prefsFlush();
    if (gVolPop > 0) gVolPop -= dt;
    if (gCur < 0) return;
    if (gLevel != gLevelT) {
        float d = gRate * dt;
        gLevel = gLevel < gLevelT ? std::min(gLevelT, gLevel + d) : std::max(gLevelT, gLevel - d);
    }
    if (gLevel <= 0 && gLevelT <= 0 && gStarted && !gHwPaused) { platMusicPause(true); gHwPaused = true; }
    // squared cuz a straight line fade sounds way too sudden down at the quiet end
    platMusicVolume(vol01() * gLevel * gLevel);
    if (gStarted && !gHwPaused) gPos += dt;
    if (gStarted && platMusicEnded()) {
        gStarted = false;   // mixer says "ended" every frame till the next start. we heard u the first time
        if (P.loop == 1) go(gCur, 1, .3f, gHist);
        else if (P.loop == 0) hop(1, .6f);
        else { gWant = false; gPos = 0; gLevel = gLevelT = 0; }
    }
}

bool musicBarOpen() { return gBar; }
bool musicListOpen() { return gList; }
void musicScrollBy(float dy) { gScroll.t -= dy; }
bool musicBarVisible() { return gBar || gBarA.v > .02f; }
std::vector<long> musicSig() { return {gBar, gList, gF, gSel, gCur, gWant, P.shuffle, P.loop, P.vol, P.musicMuted, P.sfxMuted, gVolPop > 0}; }

static void openList() { gList = true; gSel = std::max(0, gCur); gSeen = -1; requestBlur(); }
static void closeBar() { gBar = false; gVolPop = -1; }

static void activate(int f) {
    gF = f;
    switch (f) {
        case F_PREV: step(-1); break;
        case F_PLAY: togglePlay(); break;
        case F_NEXT: step(1); break;
        case F_SHUF: P.shuffle = !P.shuffle; savePrefs(); toast(P.shuffle ? "Shuffle on" : "Shuffle off"); break;
        case F_LOOP: P.loop = (P.loop + 1) % 3; savePrefs(); toast(P.loop == 0 ? "Loop: all songs" : P.loop == 1 ? "Loop: this song" : "Loop: off"); break;
        case F_VOL: gVolPop = gVolPop > 0 ? -1 : 2.5f; break;
        case F_LIST: openList(); break;
        case F_MUS: setMusicMuted(!P.musicMuted); toast(P.musicMuted ? "Music off" : "Music on"); break;
        case F_SFX: P.sfxMuted = !P.sfxMuted; platSfxMute(P.sfxMuted); savePrefs(); toast(P.sfxMuted ? "Sound effects off" : "Sound effects on"); break;
    }
}

static void pickSong(int i) {
    gSel = i;
    gList = false;
    if (i == gCur && gStarted) { if (!gWant || P.musicMuted) togglePlay(); return; }
    gWant = true;
    if (P.musicMuted) { P.musicMuted = false; savePrefs(); }
    if (i != gCur) gFwd.clear();
    go(i, 1, .6f, gHist);
}

bool musicPress(int b) {
    // L/R closes all this but still returns false, the page gotta change too
    if ((b == B_L || b == B_R) && (gList || gBar)) {
        gList = false;
        closeBar();
        return false;
    }
    if (gList) {
        int n = (int)gTr.size();
        if (b == B_UP && gSel > 0) gSel--;
        else if (b == B_DOWN && gSel < n - 1) gSel++;
        else if (b == B_A && n) pickSong(gSel);
        else if (b == B_B || b == B_Y) gList = false;
        return true;
    }
    if (gBar) {
        if (b == B_LEFT) { gF = std::max(0, gF - 1); gVolPop = -1; }
        else if (b == B_RIGHT) { gF = std::min(F_N - 1, gF + 1); gVolPop = -1; }
        else if ((b == B_UP || b == B_DOWN) && gF == F_VOL) {
            P.vol = std::max(0, std::min(100, P.vol + (b == B_UP ? 10 : -10)));
            gVolPop = 2.5f;
            savePrefs();
        } else if (b == B_UP && gF != F_VOL) { gF = F_VOL; gVolPop = 2.5f; }
        else if (b == B_A) activate(gF);
        else if (b == B_B || b == B_ZR) closeBar();
        else if (b == B_Y) openList();
        else if (b == B_PLUS) { closeBar(); return false; }
        return true;
    }
    if (b == B_ZR && !S.det && !S.pick && !gTr.empty()) { gBar = true; gF = F_PLAY; return true; }
    return false;
}

static void note(float x, float y, float s, Col c) {
    float r = s * .15f;
    circle(x + s * .27f, y + s * .8f, r, c);
    circle(x + s * .77f, y + s * .7f, r, c);
    rrect(x + s * .27f + r - s * .09f, y + s * .18f, s * .09f, s * .62f, 0, c);
    rrect(x + s * .77f + r - s * .09f, y + s * .1f, s * .09f, s * .6f, 0, c);
    quad(x + s * .27f + r - s * .09f, y + s * .18f, x + s * .77f + r, y + s * .08f, x + s * .77f + r, y + s * .24f, x + s * .27f + r - s * .09f, y + s * .34f, c);
}
static void cover(const Track& t, float x, float y, float s) {
    rgrad(x, y, s, s, s * .19f, t.a, t.b, 1);
    rring(x, y, s, s, s * .19f, 2, withA(WHITE, .75f));
    note(x + s * .25f, y + s * .25f, s * .5f, WHITE);
}
static void eq(float x, float y, float h, Col c, bool on) {
    for (int i = 0; i < 3; i++) {
        float k = on ? .35f + .65f * (.5f + .5f * std::sin(gT * 7 - i * 2.1f)) : .35f;
        rrect(x + i * 5, y + h * (1 - k), 3, h * k, 1.5f, c);
    }
}
static std::string mmss(float s) {
    if (s <= 0) return "–";
    char b[16];
    snprintf(b, sizeof(b), "%d:%02d", (int)s / 60, (int)s % 60);
    return b;
}
static void speaker(float cx, float cy, float s, Col c) {
    rrect(cx - s * .42f, cy - s * .14f, s * .2f, s * .28f, 1, c);
    quad(cx - s * .24f, cy - s * .14f, cx + .02f * s, cy - s * .38f, cx + .02f * s, cy + s * .38f, cx - s * .24f, cy + s * .14f, c);
}
static void glyph(int f, float cx, float cy, Col c) {
    switch (f) {
        case F_PREV:
            rrect(cx - 7, cy - 6, 2.5f, 12, 1, c);
            tri(cx - 4, cy, cx + 6, cy - 6, cx + 6, cy + 6, c);
            break;
        case F_NEXT:
            rrect(cx + 4.5f, cy - 6, 2.5f, 12, 1, c);
            tri(cx + 4, cy, cx - 6, cy - 6, cx - 6, cy + 6, c);
            break;
        case F_SHUF:
            line(cx - 8, cy - 5, cx - 4, cy - 5, 2, c); line(cx - 4, cy - 5, cx + 2, cy + 5, 2, c); line(cx + 2, cy + 5, cx + 4, cy + 5, 2, c);
            line(cx - 8, cy + 5, cx - 4, cy + 5, 2, c); line(cx - 4, cy + 5, cx + 2, cy - 5, 2, c); line(cx + 2, cy - 5, cx + 4, cy - 5, 2, c);
            tri(cx + 8.5f, cy - 5, cx + 4, cy - 8.5f, cx + 4, cy - 1.5f, c);
            tri(cx + 8.5f, cy + 5, cx + 4, cy + 1.5f, cx + 4, cy + 8.5f, c);
            break;
        case F_LOOP: {
            rring(cx - 8, cy - 6, 16, 12, 5, 2.2f, c);
            rrect(cx + 1, cy - 8, 5, 5, 0, WHITE);
            tri(cx + 6, cy - 6, cx + 1, cy - 9.5f, cx + 1, cy - 2.5f, c);
            break;
        }
        case F_VOL:
            speaker(cx - 1, cy, 20, c);
            line(cx + 4, cy - 3.5f, cx + 6, cy - 5.5f, 1.8f, c);
            line(cx + 4.5f, cy, cx + 7.5f, cy, 1.8f, c);
            line(cx + 4, cy + 3.5f, cx + 6, cy + 5.5f, 1.8f, c);
            break;
        case F_LIST:
            for (int i = 0; i < 3; i++) rrect(cx - 8, cy - 6 + i * 5.5f, i == 2 ? 9 : 14, 2.2f, 1, c);
            note(cx + 1, cy + 0.5f, 8, c);
            break;
    }
}

static float togW(const char* label) { return 7 + 17 + 5 + textW(label, 12, 1) + 5 + textW("off", 10, 1) + 10 + 9; }
static void toggleBtn(float x, float y, float h, const char* label, bool on, bool sfx) {
    float w = togW(label);
    rrect(x, y, w, h, 12, hexc(on ? 0xf3f0ff : 0xf1f3f6));
    Col c = hexc(on ? 0x6d28d9 : 0x9aa1ac);
    float ix = x + 7, cy = y + h / 2;
    if (sfx) {
        speaker(ix + 7, cy, 17, c);
        line(ix + 12, cy - 3.5f, ix + 14, cy - 5.5f, 1.6f, c);
        line(ix + 12.5f, cy, ix + 15.5f, cy, 1.6f, c);
        line(ix + 12, cy + 3.5f, ix + 14, cy + 5.5f, 1.6f, c);
    } else note(ix, cy - 8.5f, 17, c);
    float tx = ix + 17 + 5;
    tx += text(label, 12, 1, tx, cy - lineH(12, 1) * .5f, c) + 5;
    const char* st = on ? "on" : "off";
    float cw = textW(st, 10, 1) + 10;
    rrect(tx, cy - 8, cw, 16, 6, hexc(on ? 0x8b5cf6 : 0xc9cfd7));
    text(st, 10, 1, tx + cw / 2, cy - lineH(10, 1) * .5f, WHITE, 1);
}

const float MINI_W = 200, MINI_H = 52;
void musicMini(float x, float y) {
    if (gTr.empty()) return;
    const Track& t = gTr[std::max(0, gCur)];
    pill(x, y, MINI_W, MINI_H, 18);
    cover(t, x + 6, y + 6, 40);
    float mx = x + 55, mw = MINI_W - 55 - 38;
    text(t.title, 13, 1, mx, y + 9, hexc(INK), 0, mw);
    bool on = gWant && !P.musicMuted;
    float sx = mx;
    if (on) { eq(sx, y + 31, 11, hexc(0x8b5cf6), true); sx += 19; }
    std::string sub = (on ? "" : P.musicMuted ? "muted · " : "paused · ") + t.src;
    text(sub, 11, 0, sx, y + 29, hexc(MUTE), 0, mw - (sx - mx));
    keyChip("ZR", x + MINI_W - 32, y + MINI_H / 2 - 9);
    addHit(x, y, MINI_W, MINI_H, [] { if (gBar) closeBar(); else { gBar = true; gF = F_PLAY; } });
}

void musicBarDraw(float dt) {
    gBarA.t = gBar ? 1.f : 0.f;
    gBarA.step(dt, 14);
    if (gBarA.v < .02f || gTr.empty()) return;
    const Track& t = gTr[std::max(0, gCur)];
    float k = clampf(gBarA.v, 0, 1), sa = gAlpha;
    gAlpha *= k;
    if (gBar) addHit(0, 0, 1280, 720, [] { closeBar(); });

    const float BW[F_N] = {38, 46, 38, 38, 38, 38, 38, togW("Music"), togW("SFX")};
    float bw = 0;
    for (float b : BW) bw += b + 6;
    float W = 10 + 48 + 14 + 220 + 14 + bw + 2 * (2 + 12) + 6, H = 68;
    float X = 640 - W / 2, Y = 554 + (1 - easeOut(k)) * 14;
    shadow(X, Y, W, H, 20, 22, 8, .14f);
    rrect(X, Y, W, H, 20, withA(WHITE, .94f));
    rring(X, Y, W, H, 20, 2, WHITE);

    cover(t, X + 10, Y + 10, 48);
    float mx = X + 72, mw = 220;
    text(t.title, 15, 1, mx, Y + 10, hexc(INK), 0, mw);
    bool on = gWant && !P.musicMuted;
    float sx = mx;
    if (on) { eq(sx, Y + 33, 11, hexc(0x8b5cf6), true); sx += 19; }
    std::string tm = mmss(gPos) + " / " + mmss(t.secs);
    float tw = textW(tm, 12, 0);
    text(t.src, 12, 0, sx, Y + 31, hexc(MUTE), 0, mw - (sx - mx) - tw - 8);
    text(tm, 12, 0, mx + mw, Y + 31, hexc(MUTE), 2);
    rrect(mx, Y + 52, mw, 6, 3, hexc(0xeef1f5));
    float pr = t.secs > 0 ? clampf(gPos / t.secs, 0, 1) : 0;
    if (pr > 0) rgrad(mx, Y + 52, std::max(6.f, mw * pr), 6, 3, hexc(0xc084fc), hexc(0x22d3ee), 2);

    float x = mx + mw + 14, cy = Y + H / 2;
    for (int f = 0; f < F_N; f++) {
        if (f == F_SHUF || f == F_MUS) { rrect(x + 4, cy - 15, 2, 30, 1, hexc(0xd3d9e1)); x += 14; }
        float w = BW[f], h = f == F_PLAY ? 46 : 38, by = cy - h / 2;
        bool foc = gBar && gF == f;
        if (f == F_PLAY) {
            shadow(x, by, w, h, h / 2, 8, 3, .2f);
            rgrad(x, by, w, h, h / 2, hexc(0x34d399), hexc(0x10b981), 0);
            if (on) { rrect(x + 17, by + 15, 4.5f, 16, 1.5f, WHITE); rrect(x + 24.5f, by + 15, 4.5f, 16, 1.5f, WHITE); }
            else tri(x + 18, by + 14, x + 18, by + 32, x + 32, by + 23, WHITE);
        } else if (f == F_MUS || f == F_SFX) {
            toggleBtn(x, by, h, f == F_MUS ? "Music" : "SFX", f == F_MUS ? !P.musicMuted : !P.sfxMuted, f == F_SFX);
        } else {
            Col c = hexc((f == F_LOOP && P.loop == 2) || (f == F_SHUF && !P.shuffle) ? 0xb6bcc6 : INK);
            glyph(f, x + w / 2, cy, c);
            if (f == F_SHUF && P.shuffle) circle(x + w / 2, by + h - 4, 2, hexc(0x8b5cf6));
            if (f == F_LOOP && P.loop == 1) text("1", 9, 1, x + w - 6, by + 3, hexc(0x8b5cf6), 1);
        }
        if (foc) focusRing(x, by, w, h, f == F_PLAY ? h / 2 : 12, 4);
        if (f == F_VOL && (gVolPop > 0 || (foc && gBar))) {
            float px = x + w / 2 - 27, ph = 150, py = by - ph - 12;
            shadow(px, py, 54, ph, 16, 16, 6, .15f);
            rrect(px, py, 54, ph, 16, WHITE);
            text(std::to_string(P.vol), 11, 1, px + 27, py + 9, hexc(MUTE), 1);
            float tx = px + 23, ty = py + 30, th = ph - 44;
            rrect(tx, ty, 8, th, 4, hexc(0xeef1f5));
            float fh = th * vol01();
            if (fh > 0) rgrad(tx, ty + th - fh, 8, fh, 4, hexc(0x22d3ee), hexc(0x8b5cf6), 0);
            circle(tx + 4, ty + th - fh, 7, WHITE);
            rring(tx - 3, ty + th - fh - 7, 14, 14, 7, 2.5f, hexc(0x8b5cf6));
            if (gBar) addHit(px, py, 54, ph, [] {});
            for (int s = 0; s <= 10; s++) {
                float yy = ty + th - th * s / 10.f - th / 20;
                if (gBar) addHit(px, yy, 54, th / 10, [s] { P.vol = s * 10; gVolPop = 2.5f; savePrefs(); });
            }
        }
        if (gBar) addHit(x, by, w, h, [f] { activate(f); });
        x += w + 6;
    }
    gAlpha = sa;
}

void musicListDraw(float dt) {
    gListA.t = gList ? 1.f : 0.f;
    gListA.step(dt, 11);
    if (gListA.v < .01f) return;
    float k = clampf(gListA.v, 0, 1), sa = gAlpha;
    gAlpha *= k;
    if (gBlurTex) {
        img(gBlurTex, 0, 0, 1280, 720);
        rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .45f));
    } else rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .93f));
    if (gList) addHit(0, 0, 1280, 720, [] { gList = false; });

    float W = 760, H = 560, X = 260, Y = 80 + (1 - easeOut(k)) * 20;
    shadow(X, Y, W, H, 24, 30, 12, .16f);
    rrect(X, Y, W, H, 24, withA(WHITE, .9f));
    rring(X, Y, W, H, 24, 2.5f, WHITE);
    if (gList) addHit(X, Y, W, H, [] {});
    icon("rec", X + 28, Y + 26, 36);
    text("Pick a song", 28, 1, X + 76, Y + 44 - lineH(28, 1) * .5f, hexc(INK));
    text("♪(´▽｀) what are we vibing to", 14, 0, X + 76, Y + 70, hexc(MUTE));

    int n = (int)gTr.size();
    const float RH = 62, GAP = 8, LY = Y + 104, LH = H - 104 - 62;
    if (gSeen != gSel) { gSeen = gSel; gScroll.t = gSel * (RH + GAP) - (LH - RH) / 2; }
    gScroll.t = clampf(gScroll.t, 0, std::max(0.f, n * (RH + GAP) - GAP - LH + 8));
    gScroll.step(dt, 12);
    clip(X + 14, LY - 6, W - 28, LH + 10);
    for (int i = 0; i < n; i++) {
        float ry = LY + i * (RH + GAP) - gScroll.v;
        if (ry + RH < LY - 10 || ry > LY + LH + 10) continue;
        const Track& t = gTr[i];
        bool sel = i == gSel, cur = i == gCur;
        float rx = X + 28, rw = W - 56;
        if (sel) shadow(rx, ry, rw, RH, 12, 10, 3, .06f);
        rrect(rx, ry, rw, RH, 12, withA(WHITE, sel ? 1 : .72f));
        text(std::to_string(i + 1), 14, 1, rx + 20, ry + RH / 2 - lineH(14, 1) * .5f, hexc(MUTE), 1);
        cover(t, rx + 40, ry + 11, 40);
        float tx = rx + 94, tw = rw - 94 - 130;
        text(t.title, 16, 1, tx, ry + 11, hexc(INK), 0, tw);
        text(t.src, 12, 0, tx, ry + 35, hexc(MUTE), 0, tw);
        if (cur) {
            bool on = gWant && !P.musicMuted;
            eq(rx + rw - 118, ry + RH / 2 - 6, 12, hexc(0x8b5cf6), on);
            text(on ? "Now playing" : "Paused", 12, 1, rx + rw - 96, ry + RH / 2 - lineH(12, 1) * .5f, hexc(0x8b5cf6));
        } else text(mmss(t.secs), 14, 1, rx + rw - 16, ry + RH / 2 - lineH(14, 1) * .5f, hexc(MUTE), 2);
        if (sel) focusRing(rx, ry, rw, RH, 12, 4);
        if (gList && ry >= LY - RH / 2 && ry + RH <= LY + LH + RH / 2) addHit(rx, ry, rw, RH, [i] { pickSong(i); });
    }
    noclip();

    float fy = Y + H - 44;
    text(std::to_string(n) + (n == 1 ? " song" : " songs"), 14, 1, X + 30, fy - lineH(14, 1) * .5f + 10, hexc(MUTE));
    std::vector<std::pair<std::string, std::string>> Hn = {{"▲▼", "Choose"}, {"A", "Play"}, {"B", "Back"}};
    float hw = 0;
    for (auto& h : Hn) hw += 27 + textW(h.second, 14, 1) + 22;
    float hx = X + W - 30 - hw + 22;
    for (auto& h : Hn) {
        float iw = hintItem(h.first, h.second, hx, fy, hexc(INK));
        std::string kk = h.first;
        if (gList) addHit(hx, fy - 4, iw, 30, [kk] { appPress(kk == "A" ? B_A : kk == "B" ? B_B : B_DOWN); });
        hx += iw + 22;
    }
    gAlpha = sa;
}
