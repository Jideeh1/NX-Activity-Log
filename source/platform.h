// the ui only talks to sdl + whats in here. console stuff goes in platform_switch.cpp, pc stuff in desktop/. wag paghaluin
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

typedef int64_t  i64;
typedef uint64_t u64v;

struct Session {        // utc posix seconds, NOT local. same w/ first/last in RawGame n platNow(). ts burned me once already
    u64v app = 0;
    i64  start = 0, end = 0;
};

struct RawGame {
    u64v id = 0;
    std::string name;
    u64v playNs = 0;
    uint32_t launches = 0;
    i64  first = 0, last = 0;
    bool named = true;
    SDL_Surface* icon = nullptr;  // every user shares this one. free it per game n ur freeing it twice
};

struct RawUser {
    std::string name;
    u64v uid[2] = {0, 0};
    SDL_Surface* avatar = nullptr;
    std::vector<RawGame> games;
    std::vector<Session> sessions;
};

bool platInit();
void platExit();
bool platRunning();

// a crumb for crash.txt, so i know where it was before it died. any thread, n the text has to be a literal cuz we only keep the pointer
void platMark(const char* what, int n = 0);
bool platCrashed();                      // once, first thing in main. true = the last run died n left a note

// runs on a loading thread, both callbacks too. known(id) = u already have its name + icon, so those come back empty
std::vector<RawUser> platLoadUsers(const std::function<void(float)>& progress, const std::function<bool(u64v)>& known);

// seconds to ADD for local time on THAT date (summer time is a thing). main thread only, cached till platClockReset
int platUtcOffset(i64 utc);
void platClockReset();
i64 platNow();
int platBattery(bool* charging);

bool platCanLaunch();
bool platLaunch(u64v appId, const u64v uid[2]);

TTF_Font* platFont(int kind, int pt);
std::vector<TTF_Font*> platFallbackFonts(int pt);
void platFontsExit();                    // BEFORE TTF_Quit n platExit, or exit() trips over font files on a romfs thats already gone

SDL_Surface* platLoadAsset(const char* rel);
std::string platWriteText(const std::string& fileName, const std::string& text);

// t is LOCAL seconds here, cuz the album already stamps em in console time. id = raw CapsAlbumFileId, dont peek (our own cuts say so in the spare bytes). path = only those have one
struct AlbumShot { i64 t = 0; bool video = false; unsigned char id[32] = {0}; std::string path; };
// newest first, n only what the last platLoadUsers saw plus whatever u cut since. the other 3 get called from the album's own loading thread
std::vector<AlbumShot> platAlbumList(u64v appId);
SDL_Surface* platAlbumThumb(const AlbumShot& s);
SDL_Surface* platAlbumImage(const AlbumShot& s);
float platVideoSeconds(const AlbumShot& s);

enum { CLIP_OFF = 0, CLIP_LOADING, CLIP_PLAYING, CLIP_PAUSED, CLIP_ENDED, CLIP_FAILED };
struct ClipNow {
    int state = CLIP_OFF;
    float pos = 0, len = 0;
    bool busy = false;
};
void platClipOpen(const AlbumShot& s);
void platClipClose();
void platClipPause(bool p);
void platClipSeek(float sec);
void platClipScrub(float sec);
ClipNow platClipNow();
SDL_Texture* platClipTex(SDL_Renderer* r);   // call it EVERY frame ha, its what keeps the clip moving. null till theres a picture

void platFilmOpen(const AlbumShot& s, int w, int h, float at);
void platFilmClose();
int platFilmCount();
SDL_Texture* platFilmTex(SDL_Renderer* r, int i);

enum { CUT_IDLE = 0, CUT_BUSY, CUT_DONE, CUT_FAILED };
struct CutNow {
    int state = CUT_IDLE;
    float part = 0;
    double len = 0;
    bool album = false;
    AlbumShot shot;
};
// from n to r HALF seconds. part < 0 = the console's own trimmer is on it n that one never says how far, ewan. album = it landed in the real Album, else its a file of ours
void platCutStart(const AlbumShot& s, int from, int to);
CutNow platCutNow();
void platCutStop();
bool platCutDelete(const AlbumShot& s);

enum Sfx { SFX_HOVER = 0, SFX_SELECT = 1, SFX_PLAY = 2 };
void platSfxInit();
void platSfx(int which);
void platSfxExit();
void platSfxMute(bool m);

// i = index into platMusicList(), n that one has to run first or nothing opens. fades r the app's job, not ours
std::vector<std::string> platMusicList();
float platMusicSeconds(int i);
bool platMusicOpen(int i);
void platMusicStart();
void platMusicPause(bool p);
bool platMusicEnded();
void platMusicVolume(float v);

std::string platReadText(const std::string& fileName);

// check n download run on their own thread, just poll platUpdateInfo(). platExit does the Finish one, not u
enum { UPD_CHECKING = 0, UPD_NONE, UPD_AVAILABLE, UPD_DOWNLOADING, UPD_READY, UPD_FAILED };
struct UpdateInfo {
    int state = UPD_CHECKING;
    std::string tag, current, notes, err;
    float progress = 0;
};
void platSetSelfPath(const char* argv0);
void platUpdateCheck(const std::string& repo, const std::string& currentVersion);
UpdateInfo platUpdateInfo();
void platUpdateDownload();
void platUpdateFinish();

bool platPadOn(int pad);
int platPadLone(int pad);                // one joy-con held sideways: 1 left, 2 right. 0 = a pad w/ everything on it

enum Btn { B_A = 0, B_B = 1, B_X = 2, B_Y = 3, B_L = 6, B_R = 7, B_ZL = 8, B_ZR = 9, B_PLUS = 10, B_MINUS = 11,
           B_LEFT = 12, B_UP = 13, B_RIGHT = 14, B_DOWN = 15,
           B_STICK = 30 };   // we made this one up, its the stick click on a lone sideways joy-con. kulang sa buttons eh

#ifndef __SWITCH__
bool deskStep(SDL_Renderer* r, int frame);
void appPress(int btn);
void appTap(float x, float y);
#endif
