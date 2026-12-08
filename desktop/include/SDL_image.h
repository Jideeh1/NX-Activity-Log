// fake SDL_image, png only. the real work is in shim.cpp
#pragma once
#include "SDL.h"
#define IMG_INIT_JPG 1
#define IMG_INIT_PNG 2
int IMG_Init(int flags);
void IMG_Quit(void);
SDL_Surface* IMG_Load(const char* file);
SDL_Surface* IMG_Load_RW(SDL_RWops* src, int freesrc);
