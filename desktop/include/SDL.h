// bare minimum sdl2 decls for the pc test build, abi matches sdl 2.30. the switch build uses the real
// headers from devkitpro, so dont go adding stuff here expecting it to show up on console lol
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint8_t Uint8; typedef int8_t Sint8; typedef uint16_t Uint16; typedef int16_t Sint16;
typedef uint32_t Uint32; typedef int32_t Sint32; typedef uint64_t Uint64; typedef int64_t Sint64;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

typedef struct SDL_Rect { int x, y, w, h; } SDL_Rect;
typedef struct SDL_FRect { float x, y, w, h; } SDL_FRect;
typedef struct SDL_Point { int x, y; } SDL_Point;
typedef struct SDL_FPoint { float x, y; } SDL_FPoint;
typedef struct SDL_Color { Uint8 r, g, b, a; } SDL_Color;
typedef struct SDL_Vertex { SDL_FPoint position; SDL_Color color; SDL_FPoint tex_coord; } SDL_Vertex;
typedef struct SDL_PixelFormat { Uint32 format; } SDL_PixelFormat;
typedef struct SDL_BlitMap SDL_BlitMap;
typedef struct SDL_Surface {
    Uint32 flags; SDL_PixelFormat* format; int w, h; int pitch; void* pixels; void* userdata;
    int locked; void* list_blitmap; SDL_Rect clip_rect; SDL_BlitMap* map; int refcount;
} SDL_Surface;
typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_RWops SDL_RWops;
typedef struct _SDL_Joystick SDL_Joystick;
typedef Sint32 SDL_JoystickID;
typedef Sint64 SDL_TouchID;
typedef Sint64 SDL_FingerID;
typedef Sint32 SDL_Keycode;
typedef int SDL_Scancode;

typedef enum { SDL_BLENDMODE_NONE = 0, SDL_BLENDMODE_BLEND = 1, SDL_BLENDMODE_ADD = 2, SDL_BLENDMODE_MOD = 4 } SDL_BlendMode;
typedef enum { SDL_ScaleModeNearest, SDL_ScaleModeLinear, SDL_ScaleModeBest } SDL_ScaleMode;
typedef enum { SDL_FLIP_NONE = 0, SDL_FLIP_HORIZONTAL = 1, SDL_FLIP_VERTICAL = 2 } SDL_RendererFlip;

#define SDL_INIT_VIDEO 0x00000020u
#define SDL_INIT_JOYSTICK 0x00000200u
#define SDL_INIT_EVENTS 0x00004000u
#define SDL_WINDOWPOS_UNDEFINED 0x1FFF0000u
#define SDL_WINDOW_SHOWN 0x00000004
#define SDL_RENDERER_SOFTWARE 0x1
#define SDL_RENDERER_ACCELERATED 0x2
#define SDL_RENDERER_PRESENTVSYNC 0x4
#define SDL_PIXELFORMAT_ABGR8888 0x16762004u
#define SDL_PIXELFORMAT_ARGB8888 0x16362004u
#define SDL_PIXELFORMAT_RGBA8888 0x16462004u
#define SDL_PIXELFORMAT_RGBA32 SDL_PIXELFORMAT_ABGR8888
#define SDL_TEXTUREACCESS_STATIC 0
#define SDL_TEXTUREACCESS_TARGET 2
#define SDL_HINT_RENDER_SCALE_QUALITY "SDL_RENDER_SCALE_QUALITY"

typedef struct SDL_Keysym { SDL_Scancode scancode; SDL_Keycode sym; Uint16 mod; Uint32 unused; } SDL_Keysym;
typedef struct SDL_KeyboardEvent { Uint32 type, timestamp, windowID; Uint8 state, repeat, padding2, padding3; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct SDL_JoyButtonEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 button, state, padding1, padding2; } SDL_JoyButtonEvent;
typedef struct SDL_JoyAxisEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 axis, padding1, padding2, padding3; Sint16 value; Uint16 padding4; } SDL_JoyAxisEvent;
typedef struct SDL_TouchFingerEvent { Uint32 type, timestamp; SDL_TouchID touchId; SDL_FingerID fingerId; float x, y, dx, dy, pressure; Uint32 windowID; } SDL_TouchFingerEvent;
typedef union SDL_Event {
    Uint32 type; SDL_KeyboardEvent key; SDL_JoyButtonEvent jbutton; SDL_JoyAxisEvent jaxis; SDL_TouchFingerEvent tfinger; Uint8 padding[56];
} SDL_Event;
enum { SDL_QUIT = 0x100, SDL_KEYDOWN = 0x300, SDL_KEYUP = 0x301, SDL_JOYAXISMOTION = 0x600, SDL_JOYBUTTONDOWN = 0x603,
       SDL_JOYBUTTONUP = 0x604, SDL_FINGERDOWN = 0x700, SDL_FINGERUP = 0x701, SDL_FINGERMOTION = 0x702 };
#define SDLK_RETURN '\r'
#define SDLK_ESCAPE '\033'
#define SDLK_BACKSPACE '\b'
#define SDLK_RIGHT (79 | (1 << 30))
#define SDLK_LEFT (80 | (1 << 30))
#define SDLK_DOWN (81 | (1 << 30))
#define SDLK_UP (82 | (1 << 30))

int SDL_Init(Uint32 flags);
void SDL_Quit(void);
const char* SDL_GetError(void);
SDL_bool SDL_SetHint(const char* name, const char* value);
Uint32 SDL_GetTicks(void);
void SDL_Delay(Uint32 ms);
SDL_Window* SDL_CreateWindow(const char* title, int x, int y, int w, int h, Uint32 flags);
void SDL_DestroyWindow(SDL_Window* w);
SDL_Renderer* SDL_CreateRenderer(SDL_Window* w, int index, Uint32 flags);
SDL_Renderer* SDL_CreateSoftwareRenderer(SDL_Surface* s);
void SDL_DestroyRenderer(SDL_Renderer* r);
int SDL_SetRenderDrawColor(SDL_Renderer* r, Uint8, Uint8, Uint8, Uint8);
int SDL_SetRenderDrawBlendMode(SDL_Renderer* r, SDL_BlendMode m);
int SDL_RenderClear(SDL_Renderer* r);
void SDL_RenderPresent(SDL_Renderer* r);
int SDL_RenderFillRectF(SDL_Renderer* r, const SDL_FRect* rect);
int SDL_RenderCopyF(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* src, const SDL_FRect* dst);
int SDL_RenderCopyExF(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* src, const SDL_FRect* dst, double angle, const SDL_FPoint* center, SDL_RendererFlip flip);
int SDL_RenderGeometry(SDL_Renderer* r, SDL_Texture* t, const SDL_Vertex* v, int nv, const int* idx, int ni);
int SDL_RenderSetClipRect(SDL_Renderer* r, const SDL_Rect* rect);
void SDL_RenderGetClipRect(SDL_Renderer* r, SDL_Rect* rect);
SDL_bool SDL_RenderIsClipEnabled(SDL_Renderer* r);
SDL_bool SDL_IntersectRect(const SDL_Rect* a, const SDL_Rect* b, SDL_Rect* out);
int SDL_RenderSetViewport(SDL_Renderer* r, const SDL_Rect* rect);
void SDL_RenderGetViewport(SDL_Renderer* r, SDL_Rect* rect);
int SDL_RenderCopy(SDL_Renderer* r, SDL_Texture* t, const SDL_Rect* src, const SDL_Rect* dst);
SDL_Texture* SDL_CreateTexture(SDL_Renderer* r, Uint32 format, int access, int w, int h);
SDL_Texture* SDL_GetRenderTarget(SDL_Renderer* r);
int SDL_SetRenderTarget(SDL_Renderer* r, SDL_Texture* t);
int SDL_RenderReadPixels(SDL_Renderer* r, const SDL_Rect* rect, Uint32 format, void* pixels, int pitch);
SDL_Texture* SDL_CreateTextureFromSurface(SDL_Renderer* r, SDL_Surface* s);
void SDL_DestroyTexture(SDL_Texture* t);
int SDL_QueryTexture(SDL_Texture* t, Uint32* format, int* access, int* w, int* h);
int SDL_UpdateTexture(SDL_Texture* t, const SDL_Rect* rect, const void* pixels, int pitch);
int SDL_SetTextureBlendMode(SDL_Texture* t, SDL_BlendMode m);
int SDL_GetTextureBlendMode(SDL_Texture* t, SDL_BlendMode* m);
int SDL_SetTextureScaleMode(SDL_Texture* t, SDL_ScaleMode m);
int SDL_SetTextureColorMod(SDL_Texture* t, Uint8 r, Uint8 g, Uint8 b);
int SDL_SetTextureAlphaMod(SDL_Texture* t, Uint8 a);
SDL_Surface* SDL_CreateRGBSurfaceWithFormat(Uint32 flags, int w, int h, int depth, Uint32 format);
SDL_Surface* SDL_CreateRGBSurfaceWithFormatFrom(void* pixels, int w, int h, int depth, int pitch, Uint32 format);
SDL_Surface* SDL_ConvertSurfaceFormat(SDL_Surface* s, Uint32 fmt, Uint32 flags);
void SDL_FreeSurface(SDL_Surface* s);
int SDL_SetSurfaceBlendMode(SDL_Surface* s, SDL_BlendMode m);
int SDL_UpperBlit(SDL_Surface* src, const SDL_Rect* sr, SDL_Surface* dst, SDL_Rect* dr);
#define SDL_BlitSurface SDL_UpperBlit
SDL_RWops* SDL_RWFromConstMem(const void* mem, int size);
int SDL_PollEvent(SDL_Event* e);
int SDL_NumJoysticks(void);
SDL_Joystick* SDL_JoystickOpen(int index);
#ifdef __cplusplus
}
#endif
