// all main thread, only filmStill n the file stuff at the bottom can run anywhere. the real work happens on their own threads, each w/ its own open file
#pragma once
#include "clip.h"

#include <set>

// one picture per second. at = the second ur looking at, around there comes first
void filmOpen(std::function<std::unique_ptr<ClipFile>()> open, int w, int h, double at = 0);
void filmClose(bool wait);
int filmCount();
SDL_Texture* filmTexture(SDL_Renderer* r, int i);
SDL_Surface* filmStill(std::function<std::unique_ptr<ClipFile>()> open, double sec, int w, int h);

// same seconds as clipNow. starts on a full picture if one is 2 frames away or less, n the frame at `to` is already out. so 2 to 5 = 3 seconds, give or take a blink
void cutStart(std::function<std::unique_ptr<ClipFile>()> open, double from, double to, const std::string& path);
CutNow cutNow();
std::string cutWhy();      // where it died, only the log cares
bool cutStop(bool wait);   // true = too late, it was done already so the file stays

struct CutFile { i64 t = 0; u64v app = 0; int n = 0; };
bool cutRead(const std::string& dir, const std::string& path, CutFile& c);
bool cutHalf(const std::string& dir, const std::string& path);
CutFile cutFree(const std::string& dir, CutFile c);
AlbumShot cutShot(const std::string& dir, const CutFile& c);
void cutList(std::vector<AlbumShot>& v, const std::string& dir, u64v app, const std::set<std::string>& paths);
std::unique_ptr<ClipFile> cutOpen(const std::string& path);
float mp4Seconds(ClipFile& f);
i64 civilDays(int y, int m, int d);
