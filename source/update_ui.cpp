#include "app.h"

#include <sstream>

static Anim gA;
float updShown() { return gA.v; }
static bool gGone = false, gHid = false, gFailToast = false;
static int gSel = 0;
static int gUp = 0;
static float gUpT = 0;

static bool wantsUp(const UpdateInfo& i) {
    return !S.boot && !S.av && !gGone && (i.state == UPD_AVAILABLE || (i.state == UPD_DOWNLOADING && !gHid) || i.state == UPD_READY);
}
bool updOpen() { return wantsUp(platUpdateInfo()); }
std::vector<long> updSig() { return {platUpdateInfo().state, gSel, gGone, gHid}; }

// it pops up whenever it feels like it n people mash A, so the first half sec doesnt count
static bool tooSoon(const UpdateInfo& i) {
    int up = !wantsUp(i) ? 0 : i.state == UPD_READY ? 2 : 1;
    if (up != gUp) {
        if (!gUp) requestBlur();
        if (up) gSel = 0;
        gUp = up;
        gUpT = gT;
    }
    return gT - gUpT < .5f;
}

bool updPress(int b) {
    UpdateInfo i = platUpdateInfo();
    if (!wantsUp(i)) return false;
    if (tooSoon(i)) return true;
    bool ready = i.state == UPD_READY;
    if (i.state == UPD_DOWNLOADING) {
        if (b == B_B) { gHid = true; toast("Still downloading, it'll pop up when it's done " + EMO.at("cozy")); }
    } else if (b == B_LEFT || b == B_RIGHT) gSel = b == B_LEFT ? 0 : 1;
    else if (b == B_A && gSel == 0) { if (ready) S.bye = true; else platUpdateDownload(); }
    else if (b == B_A || b == B_B) {
        gGone = true;
        if (ready) toast("It'll install next time you close the app " + EMO.at("saved"));
    }
    return true;
}
static void tapBtn(int s) {
    if (tooSoon(platUpdateInfo())) return;
    gSel = s;
    updPress(B_A);
}

static std::vector<std::string> noteLines(const std::string& md, size_t maxN) {
    std::vector<std::string> out;
    std::istringstream in(md);
    std::string l;
    while (std::getline(in, l) && out.size() < maxN) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        size_t a = l.find_first_not_of(" #*->\t");
        if (a == std::string::npos) continue;
        l = l.substr(a);
        std::string c;
        for (char ch : l) if (ch != '*' && ch != '`') c += ch;
        out.push_back(c);
    }
    return out;
}

static void button(float x, float y, float w, const std::string& label, bool primary, bool sel, std::function<void()> fn) {
    const float h = 46;
    shadow(x, y, w, h, 23, 10, 4, primary ? .2f : .08f);
    if (primary) rgrad(x, y, w, h, 23, hexc(0x34d399), hexc(0x10b981), 0);
    else rrect(x, y, w, h, 23, WHITE);
    rring(x, y, w, h, 23, 2, primary ? withA(WHITE, .35f) : hexc(LINEC));
    text(label, 17, 1, x + w / 2, y + h / 2 - lineH(17, 1) * .5f, primary ? WHITE : hexc(INK), 1);
    if (sel) focusRing(x, y, w, h, 23, 5);
    addHit(x, y, w, h, fn);
}

void updDraw(float dt) {
    UpdateInfo i = platUpdateInfo();
    if (i.state == UPD_FAILED && !gFailToast && !gGone) {
        gFailToast = true;
        gGone = true;
        if (!i.err.empty()) toast("Update failed: " + i.err + " " + EMO.at("none"));
    }
    tooSoon(i);
    bool on = gUp;
    static int st = UPD_AVAILABLE;   // stuck on the last state so it doesnt change its words while its fading out
    if (on) st = i.state;
    gA.t = on ? 1.f : 0.f;
    gA.step(dt, 11);
    if (gA.v < .01f) return;
    float k = clampf(gA.v, 0, 1), sa = gAlpha;
    gAlpha *= k;
    if (gBlurTex) {
        img(gBlurTex, 0, 0, 1280, 720);
        rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .45f));
    } else rrect(0, 0, 1280, 720, 0, withA(hexc(0xf3f4f8), .93f));
    if (on) addHit(0, 0, 1280, 720, [] {});

    auto notes = noteLines(i.notes, 5);
    float W = 640, H = 236 + notes.size() * 26;
    float X = 640 - W / 2, Y = 360 - H / 2 + (1 - easeOut(k)) * 20;
    shadow(X, Y, W, H, 24, 30, 12, .16f);
    rrect(X, Y, W, H, 24, withA(WHITE, .94f));
    rring(X, Y, W, H, 24, 2.5f, WHITE);
    img(asset("img/logo.png"), X + 28, Y + 24, 64, 64);
    bool ready = st == UPD_READY;
    std::string title = ready ? "Update downloaded!" : st == UPD_DOWNLOADING ? "Downloading update…" : "Update available!";
    text(title, 26, 1, X + 108, Y + 30, hexc(INK));
    text(i.tag + (ready ? " installs when Activity Log closes" : " is out · you have v" + i.current), 14, 1, X + 108, Y + 66, hexc(MUTE));
    float y = Y + 112;
    for (auto& l : notes) { text("• " + l, 14, 0, X + 36, y, hexc(INK), 0, W - 72); y += 26; }
    y = Y + H - 76;
    if (st == UPD_DOWNLOADING) {
        float hw = 27 + textW("Hide", 14, 1), hx = X + W - 36 - hw;
        hintItem("B", "Hide", hx, Y + 34, hexc(MUTE));
        addHit(hx - 24, Y + 12, hw + 48, 65, [] { updPress(B_B); });
        float p = clampf(i.progress, 0, 1);
        rrect(X + 36, y + 12, W - 72, 12, 6, hexc(0xeef1f5));
        if (p > 0) rgrad(X + 36, y + 12, std::max(12.f, (W - 72) * p), 12, 6, hexc(0xc084fc), hexc(0x22d3ee), 2);
        text(std::to_string((int)(p * 100)) + "%", 14, 1, X + W - 36, y + 34, hexc(MUTE), 2);
        text("Hang tight, don't close the app " + EMO.at("cozy"), 14, 1, X + 36, y + 34, hexc(MUTE));
    } else {
        button(X + W - 36 - 160 - 14 - 200, y, 200, ready ? "Close now" : "Update now", true, gSel == 0, [] { tapBtn(0); });
        button(X + W - 36 - 160, y, 160, "Later", false, gSel == 1, [] { tapBtn(1); });
        text(EMO.at(ready ? "saved" : "yay"), 15, 1, X + 36, y + 23 - lineH(15, 1) * .5f, hexc(MUTE));
    }
    gAlpha = sa;
}
