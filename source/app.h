#pragma once
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"   // make passes the real one in from the Makefile
#endif
#include "gfx.h"
#include "platform.h"

#include <cmath>
#include <ctime>
#include <functional>
#include <map>
#include <string>
#include <vector>

static const Uint32 INK = 0x3f4450, MUTE = 0x8e96a3, LINEC = 0xdde2e8;
static const Col WHITE{255, 255, 255, 255};

struct Game {
    u64v id = 0;
    std::string name, ini;
    int mins = 0;
    uint32_t launches = 0;
    i64 first = 0, last = 0;        // these r LOCAL seconds btw, offset already baked in
    SDL_Texture* icon = nullptr;
    Col col{140, 120, 255, 255};
};
struct Span { int game; int a, b; };   // minutes since local midnight
struct Day {
    i64 t = 0;
    int tot = 0;
    std::map<int, int> per;
    std::vector<Span> spans;
};
struct User {
    std::string name;
    SDL_Texture* avatar = nullptr;
    Col col{139, 92, 246, 255};
    std::vector<Game> games;           // most played first. rankOf() literally relies on this so dont touch
    std::vector<Day> days;             // oldest -> today, one per day, no gaps
    int totMins = 0;
    long launches = 0;
};

extern std::vector<User> gUsers;
extern int gUi;
inline User& U() { return gUsers[gUi]; }
extern i64 gToday;
extern i64 gNowL;

std::string dur(int mins);
std::string num(long n);
std::string dShort(i64 l);
std::string dLong(i64 l);
std::string monthYear(i64 l);
std::string ago(i64 l);
std::string hm(int minutes);
struct tm tmL(i64 l);
i64 dayStart(i64 l);
int dayIndex(i64 l);

struct Anim {
    float v = 0, t = 0;
    void set(float x) { v = t = x; }
    void step(float dt, float k = 12) { v += (t - v) * (1 - std::exp(-k * dt)); }   // framerate-proof ease, no matter the dt
};
float easeOut(float t);
float clampf(float v, float a, float b);

void icon(const std::string& k, float x, float y, float size, float alpha = 1, float angle = 0);
void medal(const char* type, int n, float x, float y, float size, float swing = 0);
void btGlyph(const std::string& k, float x, float y, Col c);
float hintItem(const std::string& k, const std::string& label, float x, float y, Col c);
void card(float x, float y, float w, float h, float r = 16, float alpha = .86f);
void toast(const std::string& msg);
void setTitle(const std::string& t, const std::string& sub = "");
void setAcc(Col c);
void addHit(float x, float y, float w, float h, std::function<void()> fn);
void medalsFor(int gi, float rightX, float topY, float size, bool sel);

extern const std::map<std::string, std::string> EMO;
extern float gT;

int rankOf(int gi);
int weekRankOf(int gi);
struct PerStat { int g; int mins; int cnt; i64 last; i64 first; };
std::vector<PerStat> perStats(int p);  // p: 0 today, 1 week, 2 month, 3 year, 4 all time
i64 perStart(int p);

struct UiState {
    int view = 0;                 // 0 overview 1 ranking 2 records 3 calendar 4 about
    bool grid = false;
    int of = -1;
    int per = 1, sort = 0, rk = 0;
    int rs = 0, rb = -1;
    int cs = 0, cd = -1;
    int ab = 0;
    bool det = false;
    bool hist = false;            // play history overlay on the game sheet
    int hs = 0, ho = 0, hi = 0;   // history scale (days/weeks/months/years), sort, picked bar
    int df = 0;                   // sheet focus: 0 play, 1 album, 2 the 14 day card
    bool alb = false, av = false; // album overlay + its full screen viewer
    int ai = 0;
    int rz = 0;                   // year ring zoom: 0 year 1 month 2 week 3 day
    std::vector<int> dl;
    int di = 0;
    bool pick = false;
    int pickSel = 0;
    bool bye = false;
    bool boot = true;
    bool launching = false;
};
extern UiState S;
extern Col gAcc;
extern int gDataGen;                   // bumps when the user changes so cached tables know they're stale
extern SDL_Texture* gBlurTex;

void ovDraw(float dt);   void ovPress(int b);   void ovReset();
void rkDraw(float dt);   void rkPress(int b);
void recDraw(float dt);  void recPress(int b);
void calDraw(float dt);  void calPress(int b);
void abDraw(float dt);   void abPress(int b);
void detDraw(float dt);  void detPress(int b);  void openDet(int gi, const std::vector<int>& list);
void closeDet();
int detGame();
void detRebind(int gi);
void histDraw(float dt); void histPress(int b); void openHist(int scale);
void albDraw(float dt);  void albPress(int b);  void openAlb();
void albForget();
int albCount(u64v id);
void photoGlyph(float x, float y, float w, float h, Col c);
void calShiftMonth(int dm);
void ovScrollBy(float dy);
void ovPage(int d);
bool ovHasItems();
void rkScrollBy(float dy);
void refreshData();
extern float gRefreshT;
std::string plural(int n, const std::string& w);
void pickDraw(float dt); void pickPress(int b); void openPick();
void launchDraw(float dt); void launchGame(int gi);
void setView(int v);
void exportCsv();
std::vector<std::pair<std::string, std::string>> viewHints(bool right);
void quitApp();
void requestBlur();
void appPress(int btn);
void appTap(float x, float y);
void sfxOnce(int which);
void pill(float x, float y, float w, float h, float r = 18);
void keyChip(const std::string& k, float x, float y);

extern const float MINI_W, MINI_H;
bool updOpen();
bool updPress(int b);
void updDraw(float dt);
std::vector<long> updSig();
void musicInit();
void savePrefs();
void musicTick(float dt);
void musicMini(float x, float y);
void musicBarDraw(float dt);
void musicListDraw(float dt);
bool musicPress(int b);          // true = the player ate the button
bool musicBarOpen();
bool musicListOpen();
std::vector<long> musicSig();
