#pragma once
#include "app.h"

#include <memory>

// hist.cpp owns these, player.cpp just holds on to a few. a refresh keeps the same Snap for the same file, so nobody's left holding a ghost
struct Snap {
    AlbumShot shot;
    SDL_Texture *tex = nullptr, *big = nullptr;
    bool tried = false, bigTried = false, keep = false;
    float secs = -1, seen = 1;
    Moment m;
    int stamp = 0;
    ~Snap() { drop(tex); drop(big); }
    static void drop(SDL_Texture*& t) { if (t) SDL_DestroyTexture(t); t = nullptr; }
};
typedef std::shared_ptr<Snap> SnapP;

std::vector<SnapP>& albList();
int albFind(const AlbumShot& s);
enum { J_THUMB, J_BIG, J_LEN };
void albAsk(int kind, const SnapP& p);
void albBigs(const SnapP* v, int n);
void albWork(int mid, int room);
void albVoid();
void playForget();
void playDrop();
std::string mss(float t);
