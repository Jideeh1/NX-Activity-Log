// pc only: knockoff SDL_ttf + SDL_image on top of freetype and libpng, so the test build compiles
// on a box that doesnt have those libs. its giving budget sdl but it works
#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_image.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <png.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

static FT_Library g_ft = nullptr;
struct _TTF_Font { FT_Face face; int asc, desc, height; };

int TTF_Init(void) { return FT_Init_FreeType(&g_ft) ? -1 : 0; }
void TTF_Quit(void) {}

TTF_Font* TTF_OpenFont(const char* file, int pt) {
    if (!g_ft) TTF_Init();
    FT_Face f;
    if (FT_New_Face(g_ft, file, 0, &f)) return nullptr;
    FT_Set_Pixel_Sizes(f, 0, pt);
    TTF_Font* t = new _TTF_Font;
    t->face = f;
    t->asc = (int)(f->size->metrics.ascender >> 6);
    t->desc = (int)(-(f->size->metrics.descender >> 6));
    t->height = (int)(f->size->metrics.height >> 6);
    return t;
}
TTF_Font* TTF_OpenFontRW(SDL_RWops*, int, int) { return nullptr; }
void TTF_SetFontStyle(TTF_Font*, int) {}
int TTF_FontHeight(const TTF_Font* f) { return f->asc + f->desc; }
int TTF_FontAscent(const TTF_Font* f) { return f->asc; }
int TTF_GlyphIsProvided32(TTF_Font* f, Uint32 ch) { return FT_Get_Char_Index(f->face, ch) != 0; }

static std::vector<Uint32> utf8(const char* s) {
    std::vector<Uint32> o;
    for (size_t i = 0; s[i];) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        Uint32 cp = n == 1 ? c : n == 2 ? (c & 31) : n == 3 ? (c & 15) : (c & 7);
        for (size_t k = 1; k < n && s[i + k]; k++) cp = (cp << 6) | (s[i + k] & 63);
        o.push_back(cp);
        i += n;
    }
    return o;
}

int TTF_SizeUTF8(TTF_Font* f, const char* text, int* w, int* h) {
    int x = 0;
    for (Uint32 cp : utf8(text)) {
        if (FT_Load_Char(f->face, cp, FT_LOAD_DEFAULT)) continue;
        x += (int)(f->face->glyph->advance.x >> 6);
    }
    if (w) *w = x;
    if (h) *h = TTF_FontHeight(f);
    return 0;
}

SDL_Surface* TTF_RenderUTF8_Blended(TTF_Font* f, const char* text, SDL_Color fg) {
    int w = 0, h = 0;
    TTF_SizeUTF8(f, text, &w, &h);
    if (w <= 0) w = 1;
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w + 2, h, 32, SDL_PIXELFORMAT_RGBA32);
    memset(s->pixels, 0, (size_t)s->pitch * s->h);
    int pen = 0;
    for (Uint32 cp : utf8(text)) {
        if (FT_Load_Char(f->face, cp, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = f->face->glyph;
        for (unsigned y = 0; y < g->bitmap.rows; y++)
            for (unsigned x = 0; x < g->bitmap.width; x++) {
                int px = pen + g->bitmap_left + (int)x, py = f->asc - g->bitmap_top + (int)y;
                if (px < 0 || py < 0 || px >= s->w || py >= s->h) continue;
                Uint8 a = g->bitmap.buffer[y * g->bitmap.pitch + x];
                Uint8* p = (Uint8*)s->pixels + py * s->pitch + px * 4;
                p[0] = fg.r; p[1] = fg.g; p[2] = fg.b; p[3] = std::max(p[3], a);
            }
        pen += (int)(g->advance.x >> 6);
    }
    return s;
}

int IMG_Init(int flags) { return flags; }
void IMG_Quit(void) {}
SDL_Surface* IMG_Load_RW(SDL_RWops*, int) { return nullptr; }

SDL_Surface* IMG_Load(const char* file) {
    png_image im;
    memset(&im, 0, sizeof(im));
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&im, file)) return nullptr;
    im.format = PNG_FORMAT_RGBA;
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, im.width, im.height, 32, SDL_PIXELFORMAT_RGBA32);
    if (!png_image_finish_read(&im, nullptr, s->pixels, s->pitch, nullptr)) { SDL_FreeSurface(s); return nullptr; }
    return s;
}

bool deskSavePng(SDL_Renderer* r, const char* path, int w, int h) {
    std::vector<Uint8> px((size_t)w * h * 4);
    if (SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_RGBA32, px.data(), w * 4)) return false;
    png_image im;
    memset(&im, 0, sizeof(im));
    im.version = PNG_IMAGE_VERSION;
    im.width = w; im.height = h; im.format = PNG_FORMAT_RGBA;
    return png_image_write_to_file(&im, path, 0, px.data(), w * 4, nullptr);
}
