#pragma once
#include <SDL.h>
#include <cstddef>
#include <functional>
#include <string>

struct Col { Uint8 r, g, b, a; };
Col hexc(Uint32 rgb, Uint8 a = 255);
Col mixc(Col a, Col b, float t);
Col withA(Col c, float a);

extern SDL_Renderer* gR;
extern float gAlpha;

void gfxInit(SDL_Renderer* r);
void gfxFrameEnd();

void rrect(float x, float y, float w, float h, float r, Col c);
void rgrad(float x, float y, float w, float h, float r, Col a, Col b, int dir = 1);   // dir 0 down, 1 diagonal, 2 right. shoulda been an enum, i know
void rring(float x, float y, float w, float h, float r, float thick, Col c);
void focusRing(float x, float y, float w, float h, float r, float gap = 7, float a = 1);
void shadow(float x, float y, float w, float h, float r, float blur, float dy, float alpha);
void circle(float cx, float cy, float rad, Col c);
void dashRow(float x0, float x1, float y, float step, float len, Col c);
void tri(float x1, float y1, float x2, float y2, float x3, float y3, Col c);
void quad(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, Col c);
void line(float x1, float y1, float x2, float y2, float thick, Col c);
void glow(float cx, float cy, float rad, Col c);
void sector(float cx, float cy, float r0, float r1, float a0, float a1, Col c);
void arcStroke(float cx, float cy, float r, float a0, float a1, float thick, Col c, bool round = false);
void strip(const float* xs, const float* top, const float* bot, int n, Col c);
void lift(float x, float y, float w, float h, float r, float blur, float dy, float a);
void softLine(float x1, float y1, float x2, float y2, float thick, Col c);
void softTri(float x1, float y1, float x2, float y2, float x3, float y3, float rad, Col c);
void rapp(float x, float y, float w, float h, float r, int dir = 1);
void appFrame(float x, float y, float w, float h, float r, float side, float top, float hole);

struct Box { float x, y, w, h, r; };   // for the ring its the MIDDLE of the line. 0 is top center n it goes clockwise to 1
float ringLong(const Box& b);
void ringBar(const Box& b, float thick, Col c, float part = 1, float from = 0);
void ringBar(const Box& b, float thick, std::nullptr_t, float part = 1, float from = 0);   // null = the app's own colours
SDL_FPoint ringSpot(const Box& b, float s);
float ringNear(const Box& b, float px, float py);

SDL_Texture* texFromSurface(SDL_Surface* s, bool freeSurface);
SDL_Texture* asset(const char* name);
void img(SDL_Texture* t, float x, float y, float w, float h, float alpha = 1, float angle = 0, float pivotY = 0.5f);
void imgCover(SDL_Texture* t, float x, float y, float w, float h, float alpha = 1);
void roundCover(SDL_Texture* t, float x, float y, float w, float h, float r);
void framed(SDL_Texture* t, Col fallback, const std::string& initials, float x, float y, float w, float h, float r, float border = 5);
SDL_Texture* circleTexture(SDL_Surface* s);

float text(const std::string& s, int pt, int kind, float x, float y, Col c, int align = 0, float maxW = 0);   // kind 0 bold 1 xbold, align 0 L 1 C 2 R
float textW(const std::string& s, int pt, int kind);
int   lineH(int pt, int kind);
int   ascOf(int pt, int kind);

void clip(float x, float y, float w, float h);
void noclip();
SDL_FRect clipBox();
void slideBegin(float dx, float bx, float by, float bw, float bh);
void slideEnd();

SDL_Texture* blurCapture(const std::function<void()>& scene);
SDL_Texture* dotSheet(float rad, Col c);
void litTake(SDL_Texture* t, bool atOnce);
void litDraw(float dt);
