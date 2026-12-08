// fake SDL_ttf, freetype does the heavy lifting in shim.cpp
#pragma once
#include "SDL.h"
typedef struct _TTF_Font TTF_Font;
#define TTF_STYLE_BOLD 0x01
int TTF_Init(void);
void TTF_Quit(void);
TTF_Font* TTF_OpenFont(const char* file, int ptsize);
TTF_Font* TTF_OpenFontRW(SDL_RWops* src, int freesrc, int ptsize);
void TTF_SetFontStyle(TTF_Font* f, int style);
int TTF_FontHeight(const TTF_Font* f);
int TTF_FontAscent(const TTF_Font* f);
int TTF_GlyphIsProvided32(TTF_Font* f, Uint32 ch);
int TTF_SizeUTF8(TTF_Font* f, const char* text, int* w, int* h);
SDL_Surface* TTF_RenderUTF8_Blended(TTF_Font* f, const char* text, SDL_Color fg);
