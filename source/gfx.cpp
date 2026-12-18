#include "gfx.h"
#include "platform.h"

#include <SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <vector>

SDL_Renderer* gR = nullptr;
float gAlpha = 1.f;

static int g_frame = 0;

struct CacheTex { SDL_Texture* t = nullptr; int w = 0, h = 0, used = 0; float yoff = 0; };
static std::unordered_map<std::string, CacheTex> g_cache;
static std::unordered_map<std::string, SDL_Texture*> g_assets;
static std::unordered_map<std::string, std::string> g_fit;

Col hexc(Uint32 rgb, Uint8 a) { return Col{(Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, a}; }
Col mixc(Col a, Col b, float t) {
    t = std::max(0.f, std::min(1.f, t));
    return Col{(Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t), (Uint8)(a.b + (b.b - a.b) * t),
               (Uint8)(a.a + (b.a - a.a) * t)};
}
Col withA(Col c, float a) { c.a = (Uint8)std::max(0.f, std::min(255.f, c.a * a)); return c; }

void gfxInit(SDL_Renderer* r) {
    gR = r;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

void gfxFrameEnd() {
    g_frame++;
    if (g_frame % 120) return;
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (g_frame - it->second.used > 240) {
            SDL_DestroyTexture(it->second.t);
            it = g_cache.erase(it);
        } else ++it;
    }
    if (g_fit.size() > 1500) g_fit.clear();
}

// ------------------------------------------------------------ shape baking

static float sdRR(float px, float py, float w, float h, float r) {
    float qx = std::fabs(px - w * .5f) - (w * .5f - r), qy = std::fabs(py - h * .5f) - (h * .5f - r);
    float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
}
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static SDL_Surface* newSurf(int w, int h) {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, std::max(1, w), std::max(1, h), 32, SDL_PIXELFORMAT_RGBA32);
    if (s) memset(s->pixels, 0, (size_t)s->pitch * s->h);
    return s;
}
static inline void put(SDL_Surface* s, int x, int y, Col c) {
    Uint8* p = (Uint8*)s->pixels + y * s->pitch + x * 4;
    p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
}

static SDL_Texture* bake(const std::string& key, int w, int h, const std::function<Col(int, int)>& fn) {
    auto it = g_cache.find(key);
    if (it != g_cache.end()) { it->second.used = g_frame; return it->second.t; }
    SDL_Surface* s = newSurf(w, h);
    if (!s) return nullptr;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) put(s, x, y, fn(x, y));
    SDL_Texture* t = SDL_CreateTextureFromSurface(gR, s);
    SDL_FreeSurface(s);
    if (t) { SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear); }
    CacheTex c; c.t = t; c.w = w; c.h = h; c.used = g_frame;
    g_cache[key] = c;
    return t;
}

static void tint(SDL_Texture* t, Col c) {
    SDL_SetTextureColorMod(t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t, (Uint8)(c.a * gAlpha));
}

static void drawTex(SDL_Texture* t, float x, float y, float w, float h, Col c) {
    if (!t) return;
    tint(t, c);
    SDL_FRect d{x, y, w, h};
    SDL_RenderCopyF(gR, t, nullptr, &d);
}

// the old way baked one texture per exact size, so anything that animated its width (title pill, dock...)
// was cooking a fresh sdf texture on the cpu EVERY frame. on the switch's a57s that's frame drop city.
// sdf shapes are flat along the straight edges tho, so bake one small square per radius and 9-slice it.
// one texture, any size, basically free. based
static void nine(SDL_Texture* t, int C, int S, float x, float y, float w, float h, Col c, bool hollow = false) {
    if (!t) return;
    tint(t, c);
    float xs[4] = {x, x + C, x + w - C, x + w}, ys[4] = {y, y + C, y + h - C, y + h};
    int ss[4] = {0, C, C + 1, S};
    for (int iy = 0; iy < 3; iy++)
        for (int ix = 0; ix < 3; ix++) {
            if (hollow && ix == 1 && iy == 1) continue;
            float dw = xs[ix + 1] - xs[ix], dh = ys[iy + 1] - ys[iy];
            if (dw <= 0 || dh <= 0) continue;
            SDL_Rect src{ss[ix], ss[iy], ss[ix + 1] - ss[ix], ss[iy + 1] - ss[iy]};
            SDL_FRect d{xs[ix], ys[iy], dw, dh};
            SDL_RenderCopyF(gR, t, &src, &d);
        }
}

static std::string k4(const char* p, int a, int b, int c, int d = 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s%d_%d_%d_%d", p, a, b, c, d);
    return buf;
}

void rrect(float x, float y, float w, float h, float r, Col c) {
    if (w < 1 || h < 1 || c.a == 0) return;
    if (r < .5f) {
        SDL_SetRenderDrawColor(gR, c.r, c.g, c.b, (Uint8)(c.a * gAlpha));
        SDL_FRect d{x, y, w, h};
        SDL_RenderFillRectF(gR, &d);
        return;
    }
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), C = R + 2, S = 2 * C + 1;
    if (w >= S && h >= S) {
        SDL_Texture* t = bake(k4("nr", R, 0, 0), S, S, [&](int px, int py) {
            return Col{255, 255, 255, (Uint8)(255 * clamp01(.5f - sdRR(px + .5f, py + .5f, (float)S, (float)S, (float)R)))};
        });
        nine(t, C, S, x, y, w, h, c);
        return;
    }
    int W = (int)std::lround(w), H = (int)std::lround(h);
    SDL_Texture* t = bake(k4("rr", W, H, R), W, H, [&](int px, int py) {
        return Col{255, 255, 255, (Uint8)(255 * clamp01(.5f - sdRR(px + .5f, py + .5f, (float)W, (float)H, (float)R)))};
    });
    drawTex(t, x, y, w, h, c);
}

void rgrad(float x, float y, float w, float h, float r, Col a, Col b, int dir) {
    if (w < 1 || h < 1) return;
    int W = (int)std::lround(w), H = (int)std::lround(h);
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f));
    char key[96];
    snprintf(key, sizeof(key), "rg%d_%d_%d_%d_%02x%02x%02x%02x_%02x%02x%02x%02x", W, H, R, dir, a.r, a.g, a.b, a.a, b.r, b.g, b.b, b.a);
    float vx = dir == 0 ? 0 : dir == 2 ? 1 : .5f, vy = dir == 0 ? 1 : dir == 2 ? 0 : .866f;
    float lo = std::min({0.f, W * vx, H * vy, W * vx + H * vy}), hi = std::max({0.f, W * vx, H * vy, W * vx + H * vy});
    SDL_Texture* t = bake(key, W, H, [&](int px, int py) {
        float d = sdRR(px + .5f, py + .5f, (float)W, (float)H, (float)R);
        float tt = ((px + .5f) * vx + (py + .5f) * vy - lo) / std::max(1.f, hi - lo);
        Col c = mixc(a, b, tt);
        c.a = (Uint8)(c.a * clamp01(.5f - d));
        return c;
    });
    drawTex(t, x, y, w, h, Col{255, 255, 255, 255});
}

void rring(float x, float y, float w, float h, float r, float thick, Col c) {
    if (w < 1 || h < 1) return;
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), T = (int)std::lround(thick * 10);
    int C = std::max(R, (int)std::ceil(thick)) + 2, S = 2 * C + 1;
    auto ring = [&](float d) { return Col{255, 255, 255, (Uint8)(255 * clamp01(.5f - d) * clamp01(.5f + d + thick))}; };
    if (w >= S && h >= S) {
        SDL_Texture* t = bake(k4("ni", R, T, 0), S, S, [&](int px, int py) { return ring(sdRR(px + .5f, py + .5f, (float)S, (float)S, (float)R)); });
        nine(t, C, S, x, y, w, h, c, true);
        return;
    }
    int W = (int)std::lround(w), H = (int)std::lround(h);
    SDL_Texture* t = bake(k4("ri", W, H, R, T), W, H, [&](int px, int py) { return ring(sdRR(px + .5f, py + .5f, (float)W, (float)H, (float)R)); });
    drawTex(t, x, y, w, h, c);
}

void focusRing(float x, float y, float w, float h, float r, float gap, float a) {
    float X = x - gap, Y = y - gap, W0 = w + gap * 2, H0 = h + gap * 2, R0 = r + gap;
    int W = (int)std::lround(W0), H = (int)std::lround(H0), R = (int)std::lround(R0);
    const Col s[3] = {hexc(0xc084fc), hexc(0x60a5fa), hexc(0x22d3ee)};
    SDL_Texture* t = bake(k4("fr", W, H, R), W, H, [&](int px, int py) {
        float d = sdRR(px + .5f, py + .5f, (float)W, (float)H, (float)R);
        float cov = clamp01(.5f - d) * clamp01(.5f + d + 4.f);
        float tt = clamp01((px * .5f + py * .866f) / (W * .5f + H * .866f)) * 2.f;
        Col c = tt < 1 ? mixc(s[0], s[1], tt) : mixc(s[1], s[2], tt - 1);
        c.a = (Uint8)(255 * cov);
        return c;
    });
    drawTex(t, X, Y, W0, H0, Col{255, 255, 255, (Uint8)(255 * a)});
}

void shadow(float x, float y, float w, float h, float r, float blur, float dy, float alpha) {
    int R = (int)std::lround(r), B = (int)std::lround(blur);
    auto fall = [&](float d) {
        float v = 1.f - clamp01((d + B * .25f) / (B * 1.25f));
        v = v * v * (3 - 2 * v);
        return Col{0, 0, 0, (Uint8)(255 * v)};
    };
    Col tc{255, 255, 255, (Uint8)(255 * alpha)};
    int s = 2 * (R + 2) + 1, C = B + R + 2, S = s + 2 * B;
    if (B > 0 && w >= s && h >= s) {
        SDL_Texture* t = bake(k4("ns", R, B, 0), S, S, [&](int px, int py) { return fall(sdRR(px + .5f - B, py + .5f - B, (float)s, (float)s, (float)R)); });
        nine(t, C, S, x - B, y - B + dy, w + 2 * B, h + 2 * B, tc);
        return;
    }
    int W = (int)std::lround(w + blur * 2), H = (int)std::lround(h + blur * 2);
    if (W < 2 || H < 2) return;
    SDL_Texture* t = bake(k4("sh", (int)std::lround(w), (int)std::lround(h), R, B), W, H, [&](int px, int py) {
        return fall(sdRR(px + .5f - B, py + .5f - B, std::lround(w), std::lround(h), (float)R));
    });
    drawTex(t, x - B, y - B + dy, (float)W, (float)H, tc);
}

void circle(float cx, float cy, float rad, Col c) { rrect(cx - rad, cy - rad, rad * 2, rad * 2, rad, c); }

static SDL_Color sc(Col c) { return SDL_Color{c.r, c.g, c.b, (Uint8)(c.a * gAlpha)}; }

void tri(float x1, float y1, float x2, float y2, float x3, float y3, Col c) {
    SDL_Vertex v[3];
    SDL_Color col = sc(c);
    v[0] = SDL_Vertex{SDL_FPoint{x1, y1}, col, SDL_FPoint{0, 0}};
    v[1] = SDL_Vertex{SDL_FPoint{x2, y2}, col, SDL_FPoint{0, 0}};
    v[2] = SDL_Vertex{SDL_FPoint{x3, y3}, col, SDL_FPoint{0, 0}};
    SDL_RenderGeometry(gR, nullptr, v, 3, nullptr, 0);
}
void quad(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, Col c) {
    SDL_Vertex v[4];
    SDL_Color col = sc(c);
    v[0] = SDL_Vertex{SDL_FPoint{x1, y1}, col, SDL_FPoint{0, 0}};
    v[1] = SDL_Vertex{SDL_FPoint{x2, y2}, col, SDL_FPoint{0, 0}};
    v[2] = SDL_Vertex{SDL_FPoint{x3, y3}, col, SDL_FPoint{0, 0}};
    v[3] = SDL_Vertex{SDL_FPoint{x4, y4}, col, SDL_FPoint{0, 0}};
    static const int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(gR, nullptr, v, 4, idx, 6);
}

void line(float x1, float y1, float x2, float y2, float thick, Col c) {
    float dx = x2 - x1, dy = y2 - y1, l = std::sqrt(dx * dx + dy * dy);
    if (l < .01f) return;
    float nx = -dy / l * thick * .5f, ny = dx / l * thick * .5f;
    quad(x1 + nx, y1 + ny, x2 + nx, y2 + ny, x2 - nx, y2 - ny, x1 - nx, y1 - ny, c);
}

void sector(float cx, float cy, float r0, float r1, float a0, float a1, Col c) {
    if (r1 - r0 < .3f || a1 <= a0 || c.a == 0) return;
    int n = std::max(1, (int)std::ceil((a1 - a0) * r1 / 6.f));
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    SDL_Color col = sc(c);
    for (int i = 0; i <= n; i++) {
        float a = a0 + (a1 - a0) * i / n, ca = std::cos(a), sa = std::sin(a);
        v.push_back(SDL_Vertex{SDL_FPoint{cx + ca * r1, cy + sa * r1}, col, SDL_FPoint{0, 0}});
        v.push_back(SDL_Vertex{SDL_FPoint{cx + ca * r0, cy + sa * r0}, col, SDL_FPoint{0, 0}});
        if (i) { int k = i * 2; idx.insert(idx.end(), {k - 2, k - 1, k, k - 1, k + 1, k}); }
    }
    SDL_RenderGeometry(gR, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
}
void arcStroke(float cx, float cy, float r, float a0, float a1, float thick, Col c, bool round) {
    sector(cx, cy, r - thick / 2, r + thick / 2, a0, a1, c);
    if (round) {
        circle(cx + std::cos(a0) * r, cy + std::sin(a0) * r, thick / 2, c);
        circle(cx + std::cos(a1) * r, cy + std::sin(a1) * r, thick / 2, c);
    }
}
void strip(const float* xs, const float* top, const float* bot, int n, Col c) {
    if (n < 2) return;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    SDL_Color col = sc(c);
    for (int i = 0; i < n; i++) {
        v.push_back(SDL_Vertex{SDL_FPoint{xs[i], top[i]}, col, SDL_FPoint{0, 0}});
        v.push_back(SDL_Vertex{SDL_FPoint{xs[i], std::max(top[i], bot[i])}, col, SDL_FPoint{0, 0}});
        if (i) { int k = i * 2; idx.insert(idx.end(), {k - 2, k - 1, k, k - 1, k + 1, k}); }
    }
    SDL_RenderGeometry(gR, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
}

void glow(float cx, float cy, float rad, Col c) {
    SDL_Texture* t = bake("glow", 128, 128, [](int px, int py) {
        float dx = (px + .5f - 64) / 64.f, dy = (py + .5f - 64) / 64.f, d = std::sqrt(dx * dx + dy * dy);
        float v = std::exp(-d * d * 3.2f) * clamp01((1 - d) * 4);
        return Col{255, 255, 255, (Uint8)(255 * v)};
    });
    drawTex(t, cx - rad, cy - rad, rad * 2, rad * 2, c);
}

// ------------------------------------------------------------------ images

SDL_Texture* texFromSurface(SDL_Surface* s, bool freeSurface) {
    if (!s) return nullptr;
    SDL_Texture* t = SDL_CreateTextureFromSurface(gR, s);
    if (t) { SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear); }
    if (freeSurface) SDL_FreeSurface(s);
    return t;
}

SDL_Texture* asset(const char* name) {
    auto it = g_assets.find(name);
    if (it != g_assets.end()) return it->second;
    SDL_Texture* t = texFromSurface(platLoadAsset(name), true);
    g_assets[name] = t;
    return t;
}

void img(SDL_Texture* t, float x, float y, float w, float h, float alpha, float angle, float pivotY) {
    if (!t) return;
    SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureAlphaMod(t, (Uint8)(255 * std::max(0.f, std::min(1.f, alpha * gAlpha))));
    SDL_FRect d{x, y, w, h};
    if (angle != 0) {
        SDL_FPoint c{w * .5f, h * pivotY};
        SDL_RenderCopyExF(gR, t, nullptr, &d, angle, &c, SDL_FLIP_NONE);
    } else SDL_RenderCopyF(gR, t, nullptr, &d);
}

void imgCover(SDL_Texture* t, float x, float y, float w, float h, float alpha) {
    if (!t) return;
    int tw = 0, th = 0;
    SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
    float s = std::max(w / tw, h / th);
    float sw = w / s, sh = h / s;
    SDL_Rect src{(int)((tw - sw) * .5f), (int)((th - sh) * .5f), (int)sw, (int)sh};
    SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureAlphaMod(t, (Uint8)(255 * std::max(0.f, std::min(1.f, alpha * gAlpha))));
    SDL_FRect d{x, y, w, h};
    SDL_RenderCopyF(gR, t, &src, &d);
}

void framed(SDL_Texture* t, Col fb, const std::string& ini, float x, float y, float w, float h, float r, float b) {
    shadow(x, y, w, h, r, 12, 5, .10f);
    rring(x - 1.5f, y - 1.5f, w + 3, h + 3, r + 1.5f, 1.5f, hexc(0xdde2e8));
    rrect(x, y, w, h, r, hexc(0xffffff));
    if (t) imgCover(t, x + b, y + b, w - 2 * b, h - 2 * b);
    else {
        rgrad(x + b, y + b, w - 2 * b, h - 2 * b, std::max(0.f, r - b), mixc(fb, hexc(0xffffff), .15f), mixc(fb, hexc(0x000000), .35f), 1);
        int pt = (int)std::max(12.f, std::min(w, h) * .3f);
        text(ini, pt, 1, x + b + std::min(w, h) * .08f, y + h - b - lineH(pt, 1) * .95f, hexc(0x000000, 120));
    }
    rring(x, y, w, h, r, b, hexc(0xffffff));
}

SDL_Texture* circleTexture(SDL_Surface* src) {
    if (!src) return nullptr;
    SDL_Surface* s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0);
    if (!s) return nullptr;
    int n = std::min(s->w, s->h);
    SDL_Surface* o = newSurf(n, n);
    int ox = (s->w - n) / 2, oy = (s->h - n) / 2;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            Uint8* p = (Uint8*)s->pixels + (y + oy) * s->pitch + (x + ox) * 4;
            float dx = x + .5f - n * .5f, dy = y + .5f - n * .5f, d = std::sqrt(dx * dx + dy * dy) - n * .5f;
            put(o, x, y, Col{p[0], p[1], p[2], (Uint8)(p[3] * clamp01(.5f - d))});
        }
    SDL_FreeSurface(s);
    return texFromSurface(o, true);
}

// ------------------------------------------------------------------- text

static std::vector<Uint32> decode(const std::string& s, std::vector<size_t>* offs = nullptr) {
    std::vector<Uint32> cps;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        Uint32 cp = n == 1 ? c : n == 2 ? (c & 31) : n == 3 ? (c & 15) : (c & 7);
        for (size_t k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 63);
        if (offs) offs->push_back(i);
        cps.push_back(cp);
        i += n;
    }
    if (offs) offs->push_back(s.size());
    return cps;
}

int lineH(int pt, int kind) {
    TTF_Font* f = platFont(kind, pt);
    return f ? TTF_FontHeight(f) : pt;
}

// glyphs the main font doesn't have (kaomoji, hangul, etc) get split into runs and rendered w/ a fallback font
static CacheTex* textTex(const std::string& s, int pt, int kind) {
    char kb[24];
    snprintf(kb, sizeof(kb), "t%d_%d|", kind, pt);
    std::string key = kb + s;
    auto it = g_cache.find(key);
    if (it != g_cache.end()) { it->second.used = g_frame; return &it->second; }
    TTF_Font* main = platFont(kind, pt);
    if (!main || s.empty()) return nullptr;
    std::vector<TTF_Font*> fb = platFallbackFonts(pt);

    std::vector<size_t> offs;
    std::vector<Uint32> cps = decode(s, &offs);
    struct Run { TTF_Font* f; std::string t; };
    std::vector<Run> runs;
    for (size_t i = 0; i < cps.size(); i++) {
        TTF_Font* f = main;
        if (cps[i] > 32 && !TTF_GlyphIsProvided32(main, cps[i]))
            for (TTF_Font* x : fb) if (x && TTF_GlyphIsProvided32(x, cps[i])) { f = x; break; }
        if (cps[i] == 32 && !runs.empty()) f = runs.back().f;
        std::string ch = s.substr(offs[i], offs[i + 1] - offs[i]);
        if (!runs.empty() && runs.back().f == f) runs.back().t += ch;
        else runs.push_back(Run{f, ch});
    }
    std::vector<SDL_Surface*> ss;
    int asc = TTF_FontAscent(main), W = 0, H = 0;
    for (auto& r : runs) asc = std::max(asc, TTF_FontAscent(r.f));
    for (auto& r : runs) {
        SDL_Surface* rs = TTF_RenderUTF8_Blended(r.f, r.t.c_str(), SDL_Color{255, 255, 255, 255});
        ss.push_back(rs);
        if (rs) { W += rs->w; H = std::max(H, asc - TTF_FontAscent(r.f) + rs->h); }
    }
    SDL_Surface* o = newSurf(W, H);
    int x = 0;
    for (size_t i = 0; i < ss.size(); i++) {
        if (!ss[i]) continue;
        SDL_SetSurfaceBlendMode(ss[i], SDL_BLENDMODE_NONE);
        SDL_Rect d{x, asc - TTF_FontAscent(runs[i].f), ss[i]->w, ss[i]->h};
        SDL_BlitSurface(ss[i], nullptr, o, &d);
        x += ss[i]->w;
        SDL_FreeSurface(ss[i]);
    }
    CacheTex c;
    c.t = texFromSurface(o, true);
    c.w = W; c.h = H; c.used = g_frame;
    c.yoff = (float)(TTF_FontAscent(main) - asc);
    g_cache[key] = c;
    return &g_cache[key];
}

float textW(const std::string& s, int pt, int kind) {
    CacheTex* c = textTex(s, pt, kind);
    return c ? (float)c->w : 0.f;
}

// this used to binary search w/ TTF_SizeUTF8 on every long title EVERY frame. now it remembers. ez
static std::string fitText(const std::string& s, int pt, int kind, float maxW) {
    if (maxW <= 0 || textW(s, pt, kind) <= maxW) return s;
    char kb[40];
    snprintf(kb, sizeof(kb), "%d_%d_%d|", kind, pt, (int)maxW);
    std::string key = kb + s;
    auto hit = g_fit.find(key);
    if (hit != g_fit.end()) return hit->second;
    std::vector<size_t> offs;
    std::vector<Uint32> cps = decode(s, &offs);
    int lo = 0, hi = (int)cps.size();
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        std::string t = s.substr(0, offs[mid]);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (TTF_Font* f = platFont(kind, pt)) {
            int w = 0, h = 0;
            TTF_SizeUTF8(f, (t + "…").c_str(), &w, &h);
            if (w <= maxW) lo = mid; else hi = mid - 1;
        } else break;
    }
    std::string t = s.substr(0, offs[lo]);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return g_fit[key] = t + "…";
}

float text(const std::string& s0, int pt, int kind, float x, float y, Col c, int align, float maxW) {
    if (s0.empty()) return 0;
    const std::string s = maxW > 0 ? fitText(s0, pt, kind, maxW) : s0;
    CacheTex* t = textTex(s, pt, kind);
    if (!t || !t->t) return 0;
    float dx = align == 1 ? -t->w * .5f : align == 2 ? -(float)t->w : 0;
    drawTex(t->t, std::round(x + dx), std::round(y + t->yoff), (float)t->w, (float)t->h, c);
    return (float)t->w;
}

// ------------------------------------------------------------------- clip + slide

static bool g_slide = false;
static SDL_Rect g_base{0, 0, 1280, 720};

void clip(float x, float y, float w, float h) {
    SDL_Rect r{(int)x, (int)y, (int)w, (int)h}, o;
    if (g_slide && !SDL_IntersectRect(&r, &g_base, &o)) o = SDL_Rect{0, 0, 0, 0};
    SDL_RenderSetClipRect(gR, g_slide ? &o : &r);
}
void noclip() { SDL_RenderSetClipRect(gR, g_slide ? &g_base : nullptr); }

// viewport offset = whole page moves without touching a single draw call. clip rects are viewport-relative
// so the box has to be shifted back the other way to stay put on screen
void slideBegin(float dx, float bx, float by, float bw, float bh) {
    int ix = (int)std::lround(dx);
    SDL_Rect vp{ix, 0, 1280, 720};
    SDL_RenderSetViewport(gR, &vp);
    g_base = SDL_Rect{(int)bx - ix, (int)by, (int)bw, (int)bh};
    g_slide = true;
    SDL_RenderSetClipRect(gR, &g_base);
}
void slideEnd() {
    g_slide = false;
    SDL_RenderSetViewport(gR, nullptr);
    SDL_RenderSetClipRect(gR, nullptr);
}

// ------------------------------------------------------------------- blur

static SDL_Texture* target(int w, int h) {
    SDL_Texture* t = SDL_CreateTexture(gR, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

// poor man's gaussian: halve it down to 80x45 with linear filtering, then let linear upscaling smear it back.
// all gpu, no shaders needed, looks lowkey expensive. only runs once when the picker opens anyway
SDL_Texture* blurCapture(const std::function<void()>& scene) {
    static SDL_Texture* chain[6] = {nullptr};
    static const int SZ[6][2] = {{1280, 720}, {640, 360}, {320, 180}, {160, 90}, {80, 45}, {320, 180}};
    if (!chain[0])
        for (int i = 0; i < 6; i++) chain[i] = target(SZ[i][0], SZ[i][1]);
    for (int i = 0; i < 6; i++) if (!chain[i]) return nullptr;
    SDL_Texture* prev = SDL_GetRenderTarget(gR);
    SDL_SetRenderTarget(gR, chain[0]);
    SDL_SetRenderDrawColor(gR, 0xf1, 0xf3, 0xf8, 255);
    SDL_RenderClear(gR);
    scene();
    noclip();
    for (int i = 1; i < 6; i++) {
        SDL_SetRenderTarget(gR, chain[i]);
        SDL_SetTextureBlendMode(chain[i - 1], SDL_BLENDMODE_NONE);
        SDL_SetTextureColorMod(chain[i - 1], 255, 255, 255);
        SDL_SetTextureAlphaMod(chain[i - 1], 255);
        SDL_RenderCopy(gR, chain[i - 1], nullptr, nullptr);
    }
    SDL_SetRenderTarget(gR, prev);
    SDL_SetTextureBlendMode(chain[5], SDL_BLENDMODE_BLEND);
    return chain[5];
}
