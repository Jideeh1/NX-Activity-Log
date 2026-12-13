// the "new version is out" popup. the actual downloading lives in update_switch.cpp
#include "app.h"

#include <sstream>

static Anim gA;
static bool gGone = false, gBlurred = false, gFailToast = false;
static int gSel = 0;

static bool wantsUp(const UpdateInfo& i) {
    return !gGone && (i.state == UPD_AVAILABLE || i.state == UPD_DOWNLOADING || i.state == UPD_READY);
}
bool updOpen() { return !S.boot && wantsUp(platUpdateInfo()); }
std::vector<long> updSig() { return {platUpdateInfo().state, gSel, gGone}; }

bool updPress(int b) {
    UpdateInfo i = platUpdateInfo();
    if (!updOpen()) return false;
    if (i.state == UPD_AVAILABLE) {
        if (b == B_LEFT || b == B_RIGHT) gSel = b == B_LEFT ? 0 : 1;
        else if (b == B_A) { if (gSel == 0) platUpdateDownload(); else gGone = true; }
        else if (b == B_B) gGone = true;
    } else if (i.state == UPD_READY) {
        if (b == B_A) S.bye = true;
        else if (b == B_B) { gGone = true; toast("It'll install next time you close the app " + EMO.at("saved")); }
    }
    return true;   // popup up = it gets every button, downloading included
}

// github notes are markdown, we just want a few plain lines out of em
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
    bool on = updOpen();
    if (on && !gBlurred) { gBlurred = true; requestBlur(); }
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
    std::string title = i.state == UPD_READY ? "Update downloaded!" : i.state == UPD_DOWNLOADING ? "Downloading update…" : "Update available!";
    text(title, 26, 1, X + 108, Y + 30, hexc(INK));
    text(i.tag + " is out · you have v" + i.current, 14, 1, X + 108, Y + 66, hexc(MUTE));
    float y = Y + 112;
    for (auto& l : notes) { text("• " + l, 14, 0, X + 36, y, hexc(INK), 0, W - 72); y += 26; }
    y = Y + H - 76;
    if (i.state == UPD_AVAILABLE) {
        button(X + W - 36 - 160 - 14 - 200, y, 200, "Update now", true, gSel == 0, [] { gSel = 0; updPress(B_A); });
        button(X + W - 36 - 160, y, 160, "Later", false, gSel == 1, [] { gSel = 1; updPress(B_A); });
        text(EMO.at("yay"), 15, 1, X + 36, y + 23 - lineH(15, 1) * .5f, hexc(MUTE));
    } else if (i.state == UPD_DOWNLOADING) {
        float p = clampf(i.progress, 0, 1);
        rrect(X + 36, y + 12, W - 72, 12, 6, hexc(0xeef1f5));
        if (p > 0) rgrad(X + 36, y + 12, std::max(12.f, (W - 72) * p), 12, 6, hexc(0xc084fc), hexc(0x22d3ee), 2);
        text(std::to_string((int)(p * 100)) + "%", 14, 1, X + W - 36, y + 34, hexc(MUTE), 2);
        text("Hang tight, don't close the app " + EMO.at("cozy"), 14, 1, X + 36, y + 34, hexc(MUTE));
    } else {
        text("It installs when Activity Log closes.", 14, 1, X + 36, y + 23 - lineH(14, 1) * .5f, hexc(MUTE));
        button(X + W - 36 - 200, y, 200, "Close now", true, true, [] { updPress(B_A); });
    }
    gAlpha = sa;
}
