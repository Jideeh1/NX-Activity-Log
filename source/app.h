#pragma once
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"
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
struct Span { int game; int a, b, m; };   // minutes since local midnight. yes MINUTES, first n last up there r seconds. ewan ko ba. m = how many of em u really played
struct Day {
    i64 t = 0;
    int tot = 0;
    std::map<int, int> per;
    std::vector<Span> spans;
};
struct User {
    std::string name;
    u64v uid[2] = {0, 0};
    SDL_Texture* avatar = nullptr;
    Col col{139, 92, 246, 255};
    // games = most played first, days = oldest to today w/ NO gaps. rankOf() n dayIndex() just do math on that, touch it n theyre cooked
    std::vector<Game> games;
    std::vector<Day> days;
    int totMins = 0;
    long launches = 0;
};

extern std::vector<User> gUsers;
extern int gUi;
inline User& U() { return gUsers[gUi]; }
extern i64 gToday;
i64 nowL();

std::string dur(int mins);
std::string num(long n);
std::string dShort(i64 l);
std::string dLong(i64 l);
std::string monthYear(i64 l);
std::string ago(i64 l);
std::string firstChar(const std::string& s);
std::string hm(int minutes);
struct tm tmL(i64 l);
i64 dayStart(i64 l);
int dayIndex(i64 l);
i64 dateL(int y, int m, int d);        // midnight of that date, math by howard hinnant. month 0 = december before, 13 = january after

struct Anim {
    float v = 0, t = 0;
    void set(float x) { v = t = x; }
    void step(float dt, float k = 12) { v += (t - v) * (1 - std::exp(-k * dt)); }
};
float easeOut(float t);
float easeSoft(float t);
float easeBox(float u);
float ramp(float v, float to, float by);
float clampf(float v, float a, float b);

void icon(const std::string& k, float x, float y, float size, float alpha = 1, float angle = 0);
void medal(const char* type, int n, float x, float y, float size, float swing = 0);
void btGlyph(const std::string& k, float x, float y, Col c);
float hintItem(const std::string& k, const std::string& label, float x, float y, Col c);
void card(float x, float y, float w, float h, float r = 16, float alpha = .86f);
void toast(const std::string& msg, float secs = 2.2f);
void setTitle(const std::string& t, const std::string& sub = "");
void setAcc(Col c);
void addHit(float x, float y, float w, float h, std::function<void()> fn, int grab = 0);
extern float gTapX, gTapY;
std::string padName(int b);            // whats printed on that button, on the pad u touched last. "" = that pad doesnt have one
void medalsFor(int gi, float rightX, float topY, float size, bool sel);

extern const std::map<std::string, std::string> EMO;
extern float gT;

int rankOf(int gi);
int weekRankOf(int gi);
struct PerStat { int g; int mins; int cnt; i64 last; i64 first; };
// p: 0 day, 1 week, 2 month, 3 year, 4 all time. back = how many of em ago, 0 is the one we're in
std::vector<PerStat> perStats(int p, int back = 0);
i64 perStart(int p, int back = 0);
int perBack(int p, i64 day);
int perOldest(int p);

// days in a row. a = first day (spot in User::days), n = how many, gi = that game only, -1 = any
struct DayRun { int a = -1, n = 0, gi = -1; };
extern const int GOALS[8];
struct Streaks {
    int now = 0, top = 0;
    bool today = false;
    std::vector<DayRun> best, games;
    std::vector<int> gnow;
    int hit[8];                        // the day each goal happened for the first time, -1 = still waiting
};
const Streaks& streaks();
void openStreaks();

struct Whole { i64 a = 0, b = 0; int m = 0; };
Whole wholeSpan(const User& u, int gi, int i, const Span& s);
struct Moment { bool known = false; i64 a = 0, b = 0; int played = 0, sofar = 0; };
Moment momentOf(const User& u, int gi, i64 t);

// of = overview, rk = ranking, rs rb = records, cs cd rz ss = calendar, ab = about, same order as view 0 to 4. df dl di = game sheet, hs ho hi = history, av ai = album. vowels cost extra
struct UiState {
    int view = 0;
    bool grid = false;
    int of = -1;
    int per = 1, sort = 0, rk = 0;
    int back = 0;
    int rs = 0, rb = -1;
    int cs = 0, cd = -1, ss = 0;
    int ab = 0;
    bool det = false;
    bool hist = false;
    int hs = 0, ho = 0, hi = 0;
    int df = 0;
    bool alb = false, av = false;
    int ai = 0, pv = 0;
    int rz = 0;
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
extern int gDataGen;                   // goes up on every refresh so cached tables know theyre stale. switching users doesnt bump it, so check gUi din
extern SDL_Texture* gBlurTex;

void ovDraw(float dt);   void ovPress(int b);   void ovReset();
void rkDraw(float dt);   void rkPress(int b);
void ovKeep(bool save);
u64v rkPicked();         void rkPick(u64v id);
void recDraw(float dt);  void recPress(int b);
void calDraw(float dt);  void calPress(int b);
u64v ssPicked();         void ssPick(u64v id);
void abDraw(float dt);   void abPress(int b);
void detDraw(float dt);  void detPress(int b);  void openDet(int gi, const std::vector<int>& list);
void closeDet();
void dropDet();
float detShown();  float pickShown();  float histShown();  float albShown();  float updShown();
void histDrop();
int detGame();
void detRebind(int gi, const std::vector<u64v>& ids);
void histDraw(float dt); void histPress(int b); void openHist(int scale);
void albDraw(float dt);  void albPress(int b);  void openAlb();
void albForget();
void albStop();
int albCount(u64v id);
enum { PV_PLAYER = 0, PV_FULL, PV_DETAILS, PV_CUT };
enum { G_SWIPE = 1, G_RING, G_FILM, G_A, G_B };
void playOpen();         void playDraw(float dt);   void playPress(int b);
float playShown();
std::vector<long> playSig();
bool playDown(int grab, float x, float y);          // true = that finger is ours now, n playMove n playUp get the rest of it
void playMove(float x, float y);
bool playUp(bool mine, bool lost = false);          // true = dont count it as a tap
void playStick(float x, float dt);
void photoGlyph(float x, float y, float w, float h, Col c);
void calShiftMonth(int dm);
void ovScrollBy(float dy);
void ovPage(int d);
bool ovHasItems();
void rkScrollBy(float dy);
bool rkStep(int d);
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
void prefsFlush();
void musicTick(float dt);
void musicHush(bool on);
void musicMini(float x, float y);
void musicBarDraw(float dt);
void musicListDraw(float dt);
bool musicPress(int b);
bool musicBarOpen();
bool musicListOpen();
void musicScrollBy(float dy);
bool musicBarVisible();
std::vector<long> musicSig();
