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
static std::unordered_map<std::string, int> g_w;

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
    // textures stay a whole minute (4 secs if theres 1000+) cuz flipping pages rebaked everything u saw 5 secs ago. ram's cheap, a57s arent
    int keep = g_cache.size() > 1000 ? 240 : 3600;
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (g_frame - it->second.used > keep) {
            SDL_DestroyTexture(it->second.t);
            it = g_cache.erase(it);
        } else ++it;
    }
    if (g_fit.size() > 1500) g_fit.clear();
    if (g_w.size() > 4000) g_w.clear();
}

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
    if (!t) return nullptr;   // out of memory or whatever. never cache a null, the next frame gets to try again
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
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

// one small white mask per radius, cut in 9 so only the flat parts stretch. a mask per exact size meant anything changing width
// got rebaked on the cpu EVERY frame, n thats frame drop city. sides too short to cut in 3 just keep their exact length
struct Side { int px; bool cut; };
static Side side(float len, int S) { return len >= S ? Side{S, true} : Side{std::max(1, (int)std::lround(len)), false}; }

static void nine(SDL_Texture* t, int C, Side a, Side b, float x, float y, float w, float h, Col c, bool hollow = false) {
    if (!t) return;
    tint(t, c);
    float xs[4] = {x, x + C, x + w - C, x + w}, ys[4] = {y, y + C, y + h - C, y + h};
    int us[4] = {0, C, C + 1, a.px}, vs[4] = {0, C, C + 1, b.px};
    if (!a.cut) { xs[1] = xs[2] = x + w; us[1] = us[2] = a.px; }
    if (!b.cut) { ys[1] = ys[2] = y + h; vs[1] = vs[2] = b.px; }
    for (int iy = 0; iy < 3; iy++)
        for (int ix = 0; ix < 3; ix++) {
            if (hollow && ix == 1 && iy == 1) continue;
            float dw = xs[ix + 1] - xs[ix], dh = ys[iy + 1] - ys[iy];
            if (dw <= 0 || dh <= 0) continue;
            SDL_Rect src{us[ix], vs[iy], us[ix + 1] - us[ix], vs[iy + 1] - vs[iy]};
            SDL_FRect d{xs[ix], ys[iy], dw, dh};
            SDL_RenderCopyF(gR, t, &src, &d);
        }
}

static SDL_Color sc(Col c);
template <class F> static void slice(SDL_Texture* t, int C, Side a, Side b, float x, float y, float w, float h, int parts, bool hollow, F at, float s = 1) {
    float px[80], pu[80], py[80], pv[80];
    auto cuts = [&](Side o, float len, float* p, float* u, int& lo, int& hi) {
        float e[4] = {0, C * s, len - C * s, len}, q[4] = {0, (float)C / o.px, (C + 1.f) / o.px, 1};
        int n = 0, segs = 3;
        if (!o.cut) { e[1] = len; q[1] = 1; segs = 1; }
        lo = hi = 0;
        p[n] = 0; u[n++] = 0;
        for (int k = 0; k < segs; k++) {
            int m = std::max(1, std::min(parts, (int)std::ceil((e[k + 1] - e[k]) / 12)));
            for (int i = 1; i <= m; i++) { p[n] = e[k] + (e[k + 1] - e[k]) * i / m; u[n++] = std::min(1.f, q[k] + (q[k + 1] - q[k]) * i / m); }
            if (o.cut && k == 0) lo = n - 1;
            if (o.cut && k == 1) hi = n - 1;
        }
        return n;
    };
    int xl, xh, yl, yh, nx = cuts(a, w, px, pu, xl, xh), ny = cuts(b, h, py, pv, yl, yh);
    static std::vector<SDL_Vertex> v;
    static std::vector<int> id;
    v.clear(); id.clear();
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) v.push_back(SDL_Vertex{SDL_FPoint{x + px[i], y + py[j]}, sc(at(px[i], py[j])), SDL_FPoint{pu[i], pv[j]}});
    for (int j = 0; j + 1 < ny; j++)
        for (int i = 0; i + 1 < nx; i++) {
            if (hollow && i >= xl && i < xh && j >= yl && j < yh) continue;
            int k = j * nx + i;
            id.insert(id.end(), {k, k + 1, k + nx, k + 1, k + nx + 1, k + nx});
        }
    SDL_RenderGeometry(gR, t, v.data(), (int)v.size(), id.data(), (int)id.size());
}

static std::string k4(const char* p, int a, int b, int c, int d = 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s%d_%d_%d_%d", p, a, b, c, d);
    return buf;
}
static SDL_Texture* mask(int R, Side a, Side b) {
    return bake(k4("nr", R, a.px, b.px), a.px, b.px, [&](int px, int py) {
        return Col{255, 255, 255, (Uint8)(255 * clamp01(.5f - sdRR(px + .5f, py + .5f, (float)a.px, (float)b.px, (float)R)))};
    });
}
static SDL_Texture* ringMask(int R, float thick, Side a, Side b) {
    return bake(k4("ni", R, (int)std::lround(thick * 10), a.px, b.px), a.px, b.px, [&](int px, int py) {
        float d = sdRR(px + .5f, py + .5f, (float)a.px, (float)b.px, (float)R);
        return Col{255, 255, 255, (Uint8)(255 * clamp01(.5f - d) * clamp01(.5f + d + thick))};
    });
}

void rrect(float x, float y, float w, float h, float r, Col c) {
    if (w < 1 || h < 1 || c.a == 0) return;
    if (r < .5f) {
        SDL_SetRenderDrawColor(gR, c.r, c.g, c.b, (Uint8)(c.a * gAlpha));
        SDL_FRect d{x, y, w, h};
        SDL_RenderFillRectF(gR, &d);
        return;
    }
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), C = R + 2;
    Side a = side(w, 2 * C + 1), b = side(h, 2 * C + 1);
    nine(mask(R, a, b), C, a, b, x, y, w, h, c);
}

void rgrad(float x, float y, float w, float h, float r, Col a, Col b, int dir) {
    if (w < 1 || h < 1) return;
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), C = R + 2;
    float vx = dir == 0 ? 0 : dir == 2 ? 1 : .5f, vy = dir == 0 ? 1 : dir == 2 ? 0 : .866f, len = std::max(1.f, w * vx + h * vy);
    Side sx = side(w, 2 * C + 1), sy = side(h, 2 * C + 1);
    slice(R ? mask(R, sx, sy) : nullptr, C, sx, sy, x, y, w, h, 1, false, [&](float px, float py) { return mixc(a, b, (px * vx + py * vy) / len); });
}

void rring(float x, float y, float w, float h, float r, float thick, Col c) {
    if (w < 1 || h < 1) return;
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), C = std::max(R, (int)std::ceil(thick)) + 2;
    Side a = side(w, 2 * C + 1), b = side(h, 2 * C + 1);
    nine(ringMask(R, thick, a, b), C, a, b, x, y, w, h, c, true);
}

static float appAt(float u, float v, int dir) { return dir == 0 ? v : dir == 2 ? u : (u + v) / 2; }
static Col appCol(float t) {
    static const Col s[3] = {hexc(0xc084fc), hexc(0x60a5fa), hexc(0x22d3ee)};
    t = clamp01(t) * 2;
    return t < 1 ? mixc(s[0], s[1], t) : mixc(s[1], s[2], t - 1);
}
void rapp(float x, float y, float w, float h, float r, int dir) {
    if (w < 1 || h < 1) return;
    int R = (int)std::lround(std::min(r, std::min(w, h) * .5f)), C = R + 2;
    Side sx = side(w, 2 * C + 1), sy = side(h, 2 * C + 1);
    slice(R ? mask(R, sx, sy) : nullptr, C, sx, sy, x, y, w, h, 24, false, [&](float px, float py) { return appCol(appAt(px / w, py / h, dir)); });
}

void focusRing(float x, float y, float w, float h, float r, float gap, float a) {
    float W = w + gap * 2, H = h + gap * 2, len = W * .5f + H * .866f;
    int R = (int)std::lround(std::min(r + gap, std::min(W, H) * .5f)), C = std::max(R, 4) + 2;
    Side sx = side(W, 2 * C + 1), sy = side(H, 2 * C + 1);
    SDL_Texture* t = ringMask(R, 4, sx, sy);
    if (!t) return;
    slice(t, C, sx, sy, x - gap, y - gap, W, H, 24, true, [&](float px, float py) {
        Col c = appCol((px * .5f + py * .866f) / len);
        c.a = (Uint8)(255 * a);
        return c;
    });
}

void shadow(float x, float y, float w, float h, float r, float blur, float dy, float alpha) {
    int R = (int)std::lround(r), B = (int)std::lround(blur), C = B + R + 2;
    Side a = side(w, 2 * (R + 2) + 1), b = side(h, 2 * (R + 2) + 1);
    int iw = a.px, ih = b.px;
    a.px += 2 * B; b.px += 2 * B;
    SDL_Texture* t = bake(k4("ns", R, B, iw, ih), a.px, b.px, [&](int px, int py) {
        float v = 1.f - clamp01((sdRR(px + .5f - B, py + .5f - B, (float)iw, (float)ih, (float)R) + B * .25f) / (B * 1.25f));
        return Col{0, 0, 0, (Uint8)(255 * v * v * (3 - 2 * v))};
    });
    nine(t, C, a, b, x - B, y - B + dy, w + 2 * B, h + 2 * B, Col{255, 255, 255, (Uint8)(255 * alpha)});
}

// box-shadow from css, a real gaussian. blur has no detail left in it, so it bakes tiny (s pixels per texel) n gets stretched
void lift(float x, float y, float w, float h, float r, float blur, float dy, float a) {
    if (w < 1 || h < 1 || a <= 0) return;
    const float s = std::max(1.f, blur / 8), sig = blur / 2 / s;
    const int B = (int)std::ceil(sig * 3), R = std::max(1, (int)std::lround(std::min(r, std::min(w, h) / 2) / s));
    Side sx = side(w / s, 2 * (B + R) + 1), sy = side(h / s, 2 * (B + R) + 1);
    const int iw = sx.px, ih = sy.px, W = sx.px += 2 * B, H = sy.px += 2 * B;
    static std::vector<float> f, g;
    SDL_Texture* t = bake(k4("nl", R * 100 + (int)std::lround(sig * 10), iw, ih), W, H, [&](int px, int py) {
        if (!px && !py) {
            float k[16], sum = 0;
            for (int d = 0; d <= B; d++) sum += (k[d] = std::exp(-d * d / (2 * sig * sig))) * (d ? 2 : 1);
            f.assign(W * H, 0); g.assign(W * H, 0);
            for (int v = 0; v < ih; v++)
                for (int u = 0; u < iw; u++) {
                    const float on = clamp01(.5f - sdRR(u + .5f, v + .5f, (float)iw, (float)ih, std::min((float)R, std::min(iw, ih) / 2.f))) / (sum * sum);
                    for (int d = -B; d <= B; d++) f[(v + B) * W + u + B + d] += on * k[std::abs(d)];
                }
            for (int v = B; v < B + ih; v++) for (int d = -B; d <= B; d++) for (int u = 0; u < W; u++) g[(v + d) * W + u] += f[v * W + u] * k[std::abs(d)];
        }
        return Col{255, 255, 255, (Uint8)(255 * clamp01(g[py * W + px]) + .5f)};
    });
    const Col c = hexc(0x141828, (Uint8)(255 * std::min(1.f, a)));
    if (t) slice(t, 2 * B + R, sx, sy, x - B * s, y - B * s + dy, w + 2 * B * s, h + 2 * B * s, 1, false, [&](float, float) { return c; }, s);
}

void dashRow(float x0, float x1, float y, float step, float len, Col c) {
    SDL_Texture* t = mask(1, Side{(int)len, false}, Side{2, false});
    if (!t) return;
    tint(t, c);
    for (float x = x0; x < x1; x += step) { SDL_FRect d{x, y - 1, std::min(len, x1 - x), 2}; SDL_RenderCopyF(gR, t, nullptr, &d); }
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

static const float PI = 3.14159265f;
static int arcN(float r, float ang) { return std::max(1, (int)std::ceil(ang * std::sqrt(r))); }   // never more than an 8th of a pixel off
// lines w/ soft edges, the whole line in ONE mesh. round ends on their own overlap the line n thats a dark spot once it fades
struct Pen {
    inline static std::vector<SDL_Vertex> v;
    inline static std::vector<int> id;
    float in, out;
    SDL_Color c;
    const Box* g;
    int dir, last = -1;
    Pen(float thick, Col col, const Box* grad = nullptr, int way = 1) : in(std::max(0.f, thick / 2 - .5f)), out(thick / 2 + .5f), c(sc(col)), g(grad), dir(way) { v.clear(); id.clear(); }
    int put(float x, float y, bool on) {
        SDL_Color k = g ? sc(appCol(appAt((x - g->x) / g->w, (y - g->y) / g->h, dir))) : c;
        if (!on) k.a = 0;
        v.push_back(SDL_Vertex{SDL_FPoint{x, y}, k, SDL_FPoint{0, 0}});
        return (int)v.size() - 1;
    }
    void four(int a, int b, int p, int q) { id.insert(id.end(), {a, b, p, b, q, p}); }
    void join(int k) {
        for (int i = 0; last >= 0 && i < 3; i++) four(last + i, last + i + 1, k + i, k + i + 1);
        last = k;
    }
    int slice(float x, float y, float nx, float ny) {
        const int k = put(x + nx * out, y + ny * out, false);
        put(x + nx * in, y + ny * in, true); put(x - nx * in, y - ny * in, true); put(x - nx * out, y - ny * out, false);
        join(k);
        return k;
    }
    void cap(int k, float x, float y, float nx, float ny, float way) {
        const int n = arcN(out, PI);
        for (int i = 1, s = k, f = k + 1; i <= n; i++) {
            const float ca = std::cos(PI * i / n), sa = std::sin(PI * i / n) * way, dx = nx * ca - ny * sa, dy = ny * ca + nx * sa;
            const int s2 = i == n ? k + 3 : put(x + dx * out, y + dy * out, false), f2 = i == n ? k + 2 : put(x + dx * in, y + dy * in, true);
            four(s, f, s2, f2);
            if (i > 1) id.insert(id.end(), {k + 1, f, f2});
            s = s2; f = f2;
        }
    }
    void draw() { SDL_RenderGeometry(gR, nullptr, v.data(), (int)v.size(), id.data(), (int)id.size()); }
};

void arcStroke(float cx, float cy, float r, float a0, float a1, float thick, Col c, bool round) {
    if (c.a == 0 || (a1 <= a0 && !round)) return;
    Pen p(thick, c);
    a1 = std::max(a0, a1);
    const bool shut = a1 - a0 > 2 * PI - .001f;
    const int n = arcN(r + p.out, a1 - a0);
    for (int i = 0; i <= n - shut; i++) {
        const float a = a0 + (a1 - a0) * i / n, ca = std::cos(a), sa = std::sin(a), x = cx + ca * r, y = cy + sa * r;
        const int k = p.slice(x, y, ca, sa);
        if (round && !shut && !i) p.cap(k, x, y, ca, sa, -1);
        if (round && !shut && i == n) p.cap(k, x, y, ca, sa, 1);
    }
    if (shut) p.join(0);
    p.draw();
}
void softLine(float x1, float y1, float x2, float y2, float thick, Col c) {
    const float dx = x2 - x1, dy = y2 - y1, l = std::max(.001f, std::sqrt(dx * dx + dy * dy)), nx = dy / l, ny = -dx / l;
    Pen p(thick, c);
    p.cap(p.slice(x1, y1, nx, ny), x1, y1, nx, ny, -1);
    p.cap(p.slice(x2, y2, nx, ny), x2, y2, nx, ny, 1);
    p.draw();
}
void softTri(float x1, float y1, float x2, float y2, float x3, float y3, float rad, Col c) {
    const float X[3] = {x1, x2, x3}, Y[3] = {y1, y2, y3}, way = (x2 - x1) * (y3 - y1) - (y2 - y1) * (x3 - x1) > 0 ? 1.f : -1.f;
    Pen p(rad * 2, c);
    const int n = arcN(p.out, 2.1f) + 1, all = 3 * (n + 1);
    for (int i = 0; i < 3; i++) {
        const int b = (i + 2) % 3, f = (i + 1) % 3;
        const float a0 = std::atan2(Y[i] - Y[b], X[i] - X[b]) - way * PI / 2;
        float turn = (std::atan2(Y[f] - Y[i], X[f] - X[i]) - way * PI / 2 - a0) * way;
        if (turn < 0) turn += 2 * PI;
        for (int k = 0; k <= n; k++) {
            const float a = a0 + way * turn * k / n, ca = std::cos(a), sa = std::sin(a);
            p.put(X[i] + ca * p.in, Y[i] + sa * p.in, true);
            p.put(X[i] + ca * p.out, Y[i] + sa * p.out, false);
        }
    }
    for (int i = 0; i < all; i++) {
        const int a = i * 2, b = (i + 1) % all * 2;
        p.four(a, a + 1, b, b + 1);
        if (i > 1) p.id.insert(p.id.end(), {0, a - 2, a});
    }
    p.draw();
}
void appFrame(float x, float y, float w, float h, float r, float side, float top, float hole) {
    if (w < 1 || h < 1) return;
    const Box g{x, y, w, h, 0};
    Pen p(1, hexc(0xffffff), &g, 2);
    hole = std::max(.5f, std::min(hole, std::min(w / 2 - side, h / 2 - top)));
    const int n = arcN(r + .5f, PI / 2);
    auto row = [&](float ax, float ay, float ra, float bx, float by, float rb, float nx, float ny) {
        const int k = p.put(ax + nx * (ra + .5f), ay + ny * (ra + .5f), false);
        p.put(ax + nx * (ra - .5f), ay + ny * (ra - .5f), true); p.put(bx + nx * (rb + .5f), by + ny * (rb + .5f), true); p.put(bx + nx * (rb - .5f), by + ny * (rb - .5f), false);
        p.join(k);
    };
    for (int k = 0; k < 4; k++) {
        const bool R = k < 2, D = k == 1 || k == 2;
        if (k == 0 || k == 2) row(x + w / 2, D ? y + h : y, 0, x + w / 2, D ? y + h - top : y + top, 0, 0, D ? 1.f : -1.f);   // one extra slice halfway, the blue lives there. w/o it purple walks straight into cyan
        for (int i = 0; i <= n; i++) {
            const float a = (k - 1 + (float)i / n) * PI / 2;
            row(R ? x + w - r : x + r, D ? y + h - r : y + r, r, R ? x + w - side - hole : x + side + hole, D ? y + h - top - hole : y + top + hole, hole, std::cos(a), std::sin(a));
        }
    }
    p.join(0);
    p.draw();
}

float ringLong(const Box& b) { return 2 * (b.w + b.h) + (2 * PI - 8) * b.r; }
static SDL_FPoint ringAt(const Box& b, float l, float& nx, float& ny) {
    const float q = PI * b.r / 2, a = b.w / 2 - b.r, d = b.h - 2 * b.r, R = b.x + b.w - b.r, D = b.y + b.h - b.r;
    auto arc = [&](float cx, float cy, float v) { v += l / b.r; nx = std::cos(v); ny = std::sin(v); return SDL_FPoint{cx + b.r * nx, cy + b.r * ny}; };
    auto flat = [&](float x, float y, float u, float v) { nx = u; ny = v; return SDL_FPoint{x, y}; };
    if (l <= a) return flat(b.x + b.w / 2 + l, b.y, 0, -1);
    if ((l -= a) <= q) return arc(R, b.y + b.r, -PI / 2);
    if ((l -= q) <= d) return flat(b.x + b.w, b.y + b.r + l, 1, 0);
    if ((l -= d) <= q) return arc(R, D, 0);
    if ((l -= q) <= 2 * a) return flat(R - l, b.y + b.h, 0, 1);
    if ((l -= 2 * a) <= q) return arc(b.x + b.r, D, PI / 2);
    if ((l -= q) <= d) return flat(b.x, D - l, -1, 0);
    if ((l -= d) <= q) return arc(b.x + b.r, b.y + b.r, PI);
    return flat(b.x + b.r + l - q, b.y, 0, -1);
}
SDL_FPoint ringSpot(const Box& b, float s) { float nx, ny; return ringAt(b, clamp01(s) * ringLong(b), nx, ny); }
float ringNear(const Box& o, float px, float py) {
    const float r = o.r, q = PI * r / 2, a = o.w / 2 - r, b = o.h / 2 - r, dx = px - o.x - o.w / 2, dy = py - o.y - o.h / 2, qx = std::fabs(dx) - a, qy = std::fabs(dy) - b;
    const float all = 4 * (a + b + q), sx = std::max(-a, std::min(a, dx)), sy = std::max(-b, std::min(b, dy));
    float l;
    if (qx > 0 && qy > 0) {
        const float v = r * std::atan2(qy, qx);
        l = dy < 0 ? (dx > 0 ? a + q - v : 3 * a + 3 * q + 4 * b + v) : dx > 0 ? a + q + 2 * b + v : 3 * a + 3 * q + 2 * b - v;
    } else if (qx > qy) l = dx > 0 ? a + q + b + sy : 3 * a + 3 * q + 3 * b - sy;
    else l = dy > 0 ? 2 * a + 2 * q + 2 * b - sx : sx < 0 ? sx + all : sx;
    return l / all;
}
static void ringMesh(const Box& b, Pen p, float part, float from) {
    const float all = ringLong(b), q = PI * b.r / 2, a = b.w / 2 - b.r, d = b.h - 2 * b.r, L[8] = {q, d, q, 2 * a, q, d, q, 2 * a};
    const bool shut = part >= 1;
    const float l0 = shut ? 0 : from * all, l1 = shut ? all : l0 + std::max(.01f, part * all);
    const int n = arcN(b.r + p.out, PI / 2);
    auto cut = [&](float l, float cap) {
        float nx, ny;
        const SDL_FPoint s = ringAt(b, l > all ? l - all : l, nx, ny);
        const int k = p.slice(s.x, s.y, nx, ny);
        if (cap != 0 && !shut) p.cap(k, s.x, s.y, nx, ny, cap);
    };
    cut(l0, -1);
    float at = a;
    for (int k = 0; k < 18 && at < l1; at += L[k++ % 8])
        for (int i = 0, m = k % 2 ? 1 : n; i < m; i++) { const float l = at + L[k % 8] * i / m; if (l > l0 + .01f && l < l1 - .01f) cut(l, 0); }
    if (shut) p.join(0); else cut(l1, 1);
    p.draw();
}
void ringBar(const Box& b, float th, Col c, float part, float from) { if (c.a) ringMesh(b, Pen(th, c), part, from); }
void ringBar(const Box& b, float th, std::nullptr_t, float part, float from) { ringMesh(b, Pen(th, hexc(0xffffff), &b), part, from); }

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

// round corners come from the shape, a clip is 30 new pics a sec. outer ring fades or its minecraft.
// n clamp the uvs, sdl throws the WHOLE mesh away over one 1.0000001. ask me how i know
static void roundTex(SDL_Texture* t, float x, float y, float w, float h, float r, float cu, float cv) {
    static std::vector<SDL_Vertex> v;
    static std::vector<int> id;
    v.clear(); id.clear();
    const int N = arcN(r + .5f, PI / 2), P = 4 * (N + 1);
    SDL_Color on = sc(hexc(0xffffff)), off = on;
    off.a = 0;
    auto add = [&](float px, float py, SDL_Color c) { v.push_back(SDL_Vertex{SDL_FPoint{px, py}, c, SDL_FPoint{clamp01(cu + clamp01((px - x) / w) * (1 - 2 * cu)), clamp01(cv + clamp01((py - y) / h) * (1 - 2 * cv))}}); };
    add(x + w / 2, y + h / 2, on);
    for (int k = 0; k < 4; k++)
        for (int i = 0; i <= N; i++) {
            const float a = (k + (float)i / N) * PI / 2, ca = std::cos(a), sa = std::sin(a), cx = k == 0 || k == 3 ? x + w - r : x + r, cy = k < 2 ? y + h - r : y + r;
            add(cx + ca * (r - .5f), cy + sa * (r - .5f), on);
            add(cx + ca * (r + .5f), cy + sa * (r + .5f), off);
        }
    for (int i = 0; i < P; i++) {
        const int a = 1 + i * 2, b = 1 + (i + 1) % P * 2;
        id.insert(id.end(), {0, a, b, a, a + 1, b, b, a + 1, b + 1});
    }
    SDL_RenderGeometry(gR, t, v.data(), (int)v.size(), id.data(), (int)id.size());
}
void roundCover(SDL_Texture* t, float x, float y, float w, float h, float r) {
    int tw = 0, th = 0;
    if (!t || w < 1 || h < 1 || SDL_QueryTexture(t, nullptr, nullptr, &tw, &th) || tw < 1 || th < 1) return;
    const float s = std::max(w / tw, h / th);
    roundTex(t, x, y, w, h, std::max(.5f, std::min(r, std::min(w, h) / 2)), (1 - w / (s * tw)) / 2, (1 - h / (s * th)) / 2);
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
    if (!o) { SDL_FreeSurface(s); return nullptr; }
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

int ascOf(int pt, int kind) {
    TTF_Font* f = platFont(kind, pt);
    return f ? TTF_FontAscent(f) : pt;
}

// fallback fonts (kaomoji, hangul...) r chonky, so they dont get opened till some glyph really needs em
struct Run { TTF_Font* f; std::string t; };
static std::vector<Run> splitRuns(const std::string& s, int pt, TTF_Font* main) {
    std::vector<TTF_Font*> fb;
    bool got = false;
    std::vector<size_t> offs;
    std::vector<Uint32> cps = decode(s, &offs);
    std::vector<Run> runs;
    for (size_t i = 0; i < cps.size(); i++) {
        TTF_Font* f = main;
        if (cps[i] > 32 && !TTF_GlyphIsProvided32(main, cps[i])) {
            if (!got) { fb = platFallbackFonts(pt); got = true; }
            for (TTF_Font* x : fb) if (x && TTF_GlyphIsProvided32(x, cps[i])) { f = x; break; }
        }
        if (cps[i] == 32 && !runs.empty()) f = runs.back().f;
        std::string ch = s.substr(offs[i], offs[i + 1] - offs[i]);
        if (!runs.empty() && runs.back().f == f) runs.back().t += ch;
        else runs.push_back(Run{f, ch});
    }
    return runs;
}

static CacheTex* textTex(const std::string& s, int pt, int kind) {
    char kb[24];
    snprintf(kb, sizeof(kb), "t%d_%d|", kind, pt);
    std::string key = kb + s;
    auto it = g_cache.find(key);
    if (it != g_cache.end()) { it->second.used = g_frame; return &it->second; }
    TTF_Font* main = platFont(kind, pt);
    if (!main || s.empty()) return nullptr;
    std::vector<Run> runs = splitRuns(s, pt, main);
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
    if (!c.t) return nullptr;
    c.w = W; c.h = H; c.used = g_frame;
    c.yoff = (float)(TTF_FontAscent(main) - asc);
    g_cache[key] = c;
    return &g_cache[key];
}

float textW(const std::string& s, int pt, int kind) {
    if (s.empty()) return 0;
    char kb[24];
    snprintf(kb, sizeof(kb), "t%d_%d|", kind, pt);
    std::string key = kb + s;
    auto c = g_cache.find(key);
    if (c != g_cache.end()) return (float)c->second.w;
    auto it = g_w.find(key);
    if (it != g_w.end()) return (float)it->second;
    TTF_Font* main = platFont(kind, pt);
    if (!main) return 0;
    int W = 0;
    for (auto& r : splitRuns(s, pt, main)) { int w = 0, h = 0; TTF_SizeUTF8(r.f, r.t.c_str(), &w, &h); W += w; }
    return (float)(g_w[key] = W);
}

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
        // measure the same runs we draw. the main font alone thinks every hangul is a skinny lil box n says "kasya yan"
        if (TTF_Font* f = platFont(kind, pt)) {
            int w = 0;
            for (auto& r : splitRuns(t + "…", pt, f)) { int rw = 0, rh = 0; TTF_SizeUTF8(r.f, r.t.c_str(), &rw, &rh); w += rw; }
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

static bool g_slide = false;
static SDL_Rect g_base{0, 0, 1280, 720};

void clip(float x, float y, float w, float h) {
    SDL_Rect r{(int)x, (int)y, std::max(0, (int)w), std::max(0, (int)h)}, o;
    if (g_slide && !SDL_IntersectRect(&r, &g_base, &o)) o = SDL_Rect{0, 0, 0, 0};
    SDL_RenderSetClipRect(gR, g_slide ? &o : &r);
}
void noclip() { SDL_RenderSetClipRect(gR, g_slide ? &g_base : nullptr); }
SDL_FRect clipBox() {
    SDL_Rect r{0, 0, 1280, 720};
    if (SDL_RenderIsClipEnabled(gR)) SDL_RenderGetClipRect(gR, &r);
    return SDL_FRect{(float)r.x, (float)r.y, (float)r.w, (float)r.h};
}

// moving the viewport moves the whole page for free. clip rects move w/ it tho, so the box gets pushed back to stay put on screen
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

static SDL_Texture* target(int w, int h) {
    SDL_Texture* t = SDL_CreateTexture(gR, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

SDL_Texture* dotSheet(float rad, Col c) {
    SDL_Surface* s = newSurf(1280, 720);
    if (!s) return nullptr;
    const int R = (int)std::ceil(rad) + 1;
    for (int i = 0; i < 53 * 30; i++)
        for (int y = -R; y < R; y++)
            for (int x = -R; x < R; x++) {
                const float a = clamp01(rad + .5f - std::sqrt((x + .5f) * (x + .5f) + (y + .5f) * (y + .5f)));
                if (a > 0) put(s, 12 + i % 53 * 24 + x, 12 + i / 53 * 24 + y, withA(c, a));
            }
    return texFromSurface(s, true);
}

// the light a picture throws on the wall. shrink it to 32x18, blur n pump the colors by hand, stretch it back
static const int LW = 32, LH = 20, LP = 18;
static struct Lit {
    SDL_Texture *small[5] = {nullptr}, *out = nullptr;
    float k[7], ax[LW], ay[LH], goal[LW * LH * 3], now[LW * LH * 3];
    bool fresh = true;
    Lit() {
        float sum = 0;
        for (int i = 0; i < 7; i++) { k[i] = std::exp(-i * i / 6.48f); sum += i ? 2 * k[i] : k[i]; }
        for (float& v : k) v /= sum;
        auto edge = [&](float* o, int n, int m) { for (int x = 0; x < n; x++) { o[x] = 0; for (int d = -6; d <= 6; d++) if (x + d >= 0 && x + d < m) o[x] += k[std::abs(d)]; } };
        edge(ax, LW, LW); edge(ay, LH, LP);
        std::fill(goal, goal + LW * LH * 3, 242.f); std::fill(now, now + LW * LH * 3, 242.f);
    }
} lit;
void litTake(SDL_Texture* t, bool atOnce) {
    static Uint8 p[LW * LP * 4];
    static float tmp[LW * LP * 3];
    for (int i = 0; i < 5; i++)
        if (!lit.small[i] && !(lit.small[i] = target(LW << (4 - i), LP << (4 - i)))) return;
    SDL_Texture* prev = SDL_GetRenderTarget(gR);
    SDL_BlendMode was = SDL_BLENDMODE_BLEND;
    SDL_GetTextureBlendMode(t, &was);
    for (int i = 0; i < 5; i++) {
        SDL_Texture* s = i ? lit.small[i - 1] : t;
        SDL_SetRenderTarget(gR, lit.small[i]);
        SDL_SetTextureBlendMode(s, SDL_BLENDMODE_NONE);
        SDL_SetTextureColorMod(s, 255, 255, 255);
        SDL_SetTextureAlphaMod(s, 255);
        SDL_RenderCopy(gR, s, nullptr, nullptr);
    }
    const bool ok = SDL_RenderReadPixels(gR, nullptr, SDL_PIXELFORMAT_RGBA32, p, LW * 4) == 0;
    SDL_SetRenderTarget(gR, prev);
    SDL_SetTextureBlendMode(t, was);
    if (!ok) return;
    for (int y = 0; y < LP; y++)
        for (int x = 0; x < LW; x++)
            for (int c = 0; c < 3; c++) {
                float s = 0;
                for (int d = std::max(-6, -x); d <= 6 && x + d < LW; d++) s += lit.k[std::abs(d)] * p[(y * LW + x + d) * 4 + c];
                tmp[(y * LW + x) * 3 + c] = s;
            }
    const float bg[3] = {241, 243, 248};
    for (int y = 0; y < LH; y++)
        for (int x = 0; x < LW; x++) {
            const float a = lit.ax[x] * lit.ay[y];
            float v[3] = {0, 0, 0};
            for (int c = 0; c < 3; c++)
                for (int d = std::max(-6, -y); d <= 6 && y + d < LP; d++) v[c] += lit.k[std::abs(d)] * tmp[((y + d) * LW + x) * 3 + c] / a;
            const float g = .213f * v[0] + .715f * v[1] + .072f * v[2];
            for (int c = 0; c < 3; c++) lit.goal[(y * LW + x) * 3 + c] = bg[c] + (std::min(255.f, std::max(0.f, std::min(255.f, g + 1.8f * (v[c] - g))) * 1.35f) - bg[c]) * a * .62f;
        }
    if (atOnce) std::copy(lit.goal, lit.goal + LW * LH * 3, lit.now);
    lit.fresh = true;
}
void litDraw(float dt) {
    static Uint8 d[LW * LH * 4];
    if (!lit.out && (lit.out = SDL_CreateTexture(gR, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, LW, LH))) SDL_SetTextureScaleMode(lit.out, SDL_ScaleModeLinear);
    if (gAlpha < 1 || !lit.out) rrect(0, 0, 1280, 720, 0, hexc(0xf1f3f8));
    const float k = 1 - std::exp(-7 * dt);
    bool far = lit.fresh;
    for (int i = 0; i < LW * LH * 3; i++) {
        const float v = lit.goal[i] - lit.now[i];
        far |= std::fabs(v) > .3f;
        lit.now[i] += v * k;
        d[i / 3 * 4 + i % 3] = (Uint8)(lit.now[i] + .5f);
        d[i / 3 * 4 + 3] = 255;
    }
    if (far && lit.out) SDL_UpdateTexture(lit.out, nullptr, d, LW * 4);
    lit.fresh = false;
    SDL_SetTextureBlendMode(lit.out, gAlpha < 1 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    img(lit.out, -16, -106, 1312, 860);
}

// poor mans gaussian: shrink it to 80x45 n let linear scaling smear it back up. no shaders, n once per popup lang naman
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
