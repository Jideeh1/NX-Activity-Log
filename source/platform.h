// the ui only ever talks to sdl + whatever's in here. switch stuff lives in platform_switch.cpp,
// the pc test harness lives in desktop/. keep it that way or it's cooked fr
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

typedef int64_t  i64;
typedef uint64_t u64v;

struct Session {        // utc posix seconds, NOT local. ts burned me once already
    u64v app = 0;
    i64  start = 0, end = 0;
};

struct RawGame {
    u64v id = 0;
    std::string name;
    u64v playNs = 0;
    uint32_t launches = 0;
    i64  first = 0, last = 0;
    SDL_Surface* icon = nullptr;  // shared between users, so don't go freeing it per game lol
};

struct RawUser {
    std::string name;
    SDL_Surface* avatar = nullptr;
    std::vector<RawGame> games;
    std::vector<Session> sessions;
};

bool platInit();
void platExit();
bool platRunning();

std::vector<RawUser> platLoadUsers(const std::function<void(float)>& progress);

int platUtcOffset();
i64 platNow();
int platBattery(bool* charging);

bool platCanLaunch();
bool platLaunch(u64v appId, int user);   // user = index into what platLoadUsers gave back

TTF_Font* platFont(int kind, int pt);
std::vector<TTF_Font*> platFallbackFonts(int pt);
void platFontsExit();                    // before TTF_Quit, or exit() trips over font files on a romfs thats already gone

SDL_Surface* platLoadAsset(const char* rel);
std::string platWriteText(const std::string& fileName, const std::string& text);

// album: screenshots of one game. t = local seconds (the album stamps em in console time already).
// id is the raw CapsAlbumFileId, ui doesnt care whats inside
struct AlbumShot { i64 t = 0; unsigned char id[32] = {0}; };
std::vector<AlbumShot> platAlbumList(u64v appId);   // newest first
SDL_Surface* platAlbumThumb(const AlbumShot& s);     // 320x180, rgba
SDL_Surface* platAlbumImage(const AlbumShot& s);     // 1280x720, rgba

enum Sfx { SFX_HOVER = 0, SFX_SELECT = 1, SFX_PLAY = 2 };
void platSfxInit();
void platSfx(int which);
void platSfxExit();
void platSfxMute(bool m);

// background music. tracks = every mp3 in romfs:/music, sorted by name. the app does its own fades by
// poking the volume every frame, the platform side just opens/plays/pauses
std::vector<std::string> platMusicList();    // file names w/o ".mp3"
float platMusicSeconds(int i);               // length from the mp3 header, 0 if it cant tell
bool platMusicOpen(int i);                   // stops the old one + loads this one. doesnt play yet
void platMusicStart();                       // from the top, once
void platMusicPause(bool p);
bool platMusicEnded();                       // started, and now it's over
void platMusicVolume(float v);               // 0..1

std::string platReadText(const std::string& fileName);

// self update from the github releases. the check runs on its own thread, the ui just polls platUpdateInfo()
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
void platUpdateFinish();     // in platExit, swaps the downloaded nro in once nothing reads the old one   // same folder platWriteText saves to, "" if missing

enum Btn { B_A = 0, B_B = 1, B_X = 2, B_Y = 3, B_L = 6, B_R = 7, B_ZL = 8, B_ZR = 9, B_PLUS = 10, B_MINUS = 11,
           B_LEFT = 12, B_UP = 13, B_RIGHT = 14, B_DOWN = 15 };

#ifndef __SWITCH__
bool deskStep(SDL_Renderer* r, int frame);
void appPress(int btn);
void appTap(float x, float y);
#endif
