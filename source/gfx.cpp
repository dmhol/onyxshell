#include "gfx.hpp"
#include <algorithm>
#include <string>
#include <vector>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <SDL_image.h>
#include <glad/glad.h>
#define NANOVG_GL3_IMPLEMENTATION
#include "nanovg/nanovg_gl.h"
#include <cmath>
#include <cstring>
#include <cstdio>

namespace gfx {

NVGcontext* vg = nullptr;
static SDL_Window* window = nullptr;
static SDL_GLContext glctx = nullptr;
static int fonts[3] = { -1, -1, -1 };

static inline NVGcolor C(Color c) { return nvgRGBA(c.r, c.g, c.b, c.a); }

static bool tryContext(int major, int minor) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
    glctx = SDL_GL_CreateContext(window);
    return glctx != nullptr;
}

bool init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) return false;
    IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP);
    // повні 8 біт на канал (без цього бувають смуги й «зерно» на темних кольорах) + трафарет для NanoVG
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("onyxshell", 0, 0, W, H, SDL_WINDOW_OPENGL);
    if (!window) return false;
    if (!tryContext(4, 3) && !tryContext(3, 3)) return false;
    SDL_GL_MakeCurrent(window, glctx);
    SDL_GL_SetSwapInterval(1);
    if (!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) return false;
    glDisable(GL_DITHER);   // змішування кольорів «шумом»: на 16-бітному буфері дає саме таке зерно
    vg = nvgCreateGL3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!vg) return false;
    fonts[Regular] = nvgCreateFont(vg, "regular", NXS_RES "fonts/Onest-Regular.ttf");
    fonts[Medium]  = nvgCreateFont(vg, "medium",  NXS_RES "fonts/Onest-Medium.ttf");
    fonts[Semi]    = nvgCreateFont(vg, "semi",    NXS_RES "fonts/Onest-SemiBold.ttf");
    return fonts[Regular] >= 0;
}

void shutdown() {
    if (vg) nvgDeleteGL3(vg);
    vg = nullptr;
    if (glctx) SDL_GL_DeleteContext(glctx);
    if (window) SDL_DestroyWindow(window);
    IMG_Quit();
    SDL_Quit();
}

void beginFrame() {
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glDisable(GL_DITHER);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    nvgBeginFrame(vg, W, H, 1.f);
}

void endFrame() {
    nvgEndFrame(vg);
    SDL_GL_SwapWindow(window);
}

// ---------- текст ----------
static void setFont(int size, Weight w) {
    nvgFontFaceId(vg, fonts[w] >= 0 ? fonts[w] : fonts[Regular]);
    nvgFontSize(vg, float(size));
}

int textWidth(const std::string& s, int size, Weight w) {
    if (s.empty()) return 0;
    setFont(size, w);
    return int(std::ceil(nvgTextBounds(vg, 0, 0, s.c_str(), nullptr, nullptr)));
}

std::string ellipsize(const std::string& s, int size, Weight w, int maxw) {
    if (maxw <= 0 || textWidth(s, size, w) <= maxw) return s;
    std::string t = s;
    while (!t.empty()) {
        size_t i = t.size() - 1;
        while (i > 0 && (Uint8(t[i]) & 0xC0) == 0x80) i--;
        t.erase(i);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (textWidth(t + "…", size, w) <= maxw) return t + "…";
    }
    return "…";
}

void text(const std::string& s0, int size, Weight w, float x, float y, Color c, Align a, int maxw) {
    if (s0.empty() || c.a == 0) return;
    const std::string s = maxw > 0 ? ellipsize(s0, size, w, maxw) : s0;
    setFont(size, w);
    int al = NVG_ALIGN_TOP | (a == Center ? NVG_ALIGN_CENTER : a == Right ? NVG_ALIGN_RIGHT : NVG_ALIGN_LEFT);
    nvgTextAlign(vg, al);
    nvgFillColor(vg, C(c));
    nvgText(vg, std::round(x), std::round(y), s.c_str(), nullptr);
}

// Текст, вирівняний по вертикалі за центром великих літер (cap height Onest = 0.707 em),
// а не за верхом рядка — тоді підписи стоять рівно по центру іконок і кнопок.
void textMid(const std::string& s0, int size, Weight w, float x, float cy, Color c, Align a, int maxw) {
    if (s0.empty() || c.a == 0) return;
    const std::string s = maxw > 0 ? ellipsize(s0, size, w, maxw) : s0;
    setFont(size, w);
    nvgTextAlign(vg, NVG_ALIGN_BASELINE | (a == Center ? NVG_ALIGN_CENTER : a == Right ? NVG_ALIGN_RIGHT : NVG_ALIGN_LEFT));
    nvgFillColor(vg, C(c));
    nvgText(vg, std::round(x), std::round(cy + size * 0.3535f), s.c_str(), nullptr);
}

// Центр за висотою великих літер (0.707 em в Onest): межі рядка NanoVG включають простір під хвостики,
// тому центрування за ними піднімало літеру вище кружка.
void textCentered(const std::string& s, int size, Weight w, float cx, float cy, Color c) {
    // перевірено на знімку з консолі: за висотою великих літер гліф стає по центру з точністю до пів пікселя
    textMid(s, size, w, cx, cy, c, Center, 0);
}

// ---------- фігури ----------
void fillRect(float x, float y, float w, float h, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg); nvgRect(vg, x, y, w, h); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void fillRound(float x, float y, float w, float h, float r, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg); nvgRoundedRect(vg, x, y, w, h, std::min(r, std::min(w, h) / 2)); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void strokeRound(float x, float y, float w, float h, float r, float t, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x + t / 2, y + t / 2, w - t, h - t, std::max(0.f, std::min(r - t / 2, std::min(w - t, h - t) / 2)));
    nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void fillCircle(float cx, float cy, float r, Color c) {
    if (c.a == 0) return;
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void strokeCircle(float cx, float cy, float r, float t, Color c) {
    if (c.a == 0) return;
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r - t / 2); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void line(float x1, float y1, float x2, float y2, float t, Color c) {
    nvgBeginPath(vg); nvgMoveTo(vg, x1, y1); nvgLineTo(vg, x2, y2);
    nvgLineCap(vg, NVG_ROUND); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void polyline(const float* xy, int n, float t, Color c) {
    if (n < 2) return;
    nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
    for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
    nvgLineJoin(vg, NVG_ROUND); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void polygon(const float* xy, int n, Color c) {
    if (n < 3) return;
    nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
    for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
    nvgClosePath(vg); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void radial(float cx, float cy, float r, Color inner, bool additive) {
    if (additive) nvgGlobalCompositeOperation(vg, NVG_LIGHTER);
    Color outer = inner; outer.a = 0;
    NVGpaint p = nvgRadialGradient(vg, cx, cy, 0, r, C(inner), C(outer));
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r); nvgFillPaint(vg, p); nvgFill(vg);
    if (additive) nvgGlobalCompositeOperation(vg, NVG_SOURCE_OVER);
}

void scissor(float x, float y, float w, float h) { nvgScissor(vg, x, y, w, h); }
void resetScissor() { nvgResetScissor(vg); }

// ---------- картинки ----------
Image imageRGBA(int w, int h, const uint8_t* rgba, bool nearest) {
    Image img;
    img.id = nvgCreateImageRGBA(vg, w, h, nearest ? NVG_IMAGE_NEAREST : 0, rgba);
    img.w = w; img.h = h;
    if (!img.id) img = {};
    return img;
}

void updateImage(const Image& img, const uint8_t* rgba) { if (img.id) nvgUpdateImage(vg, img.id, rgba); }
void freeImage(Image& img) { if (img.id) nvgDeleteImage(vg, img.id); img = {}; }

// Колір картинки для акценту: середнє з вагою за насиченістю, потім підняти яскравість і насиченість,
// щоб колір годився для рамки фокуса на чорному тлі.
static uint32_t vividTone(const uint8_t* px, int w, int h) {
    double r = 0, g = 0, b = 0, wsum = 0;
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 4) {
            const uint8_t* p = px + (size_t(y) * w + x) * 4;
            int mx = std::max({ p[0], p[1], p[2] }), mn = std::min({ p[0], p[1], p[2] });
            double sat = mx ? double(mx - mn) / mx : 0, wt = sat * sat * (mx / 255.0) + 1e-4;
            r += p[0] * wt; g += p[1] * wt; b += p[2] * wt; wsum += wt;
        }
    if (wsum <= 0) return 0xece8e1;
    r /= wsum; g /= wsum; b /= wsum;
    double mx = std::max({ r, g, b }), mn = std::min({ r, g, b });
    if (mx < 1) return 0xece8e1;
    double sat = (mx - mn) / mx;
    if (sat < .18) return 0xece8e1;                           // майже сіра картинка — нейтральний світлий
    double s = std::max(sat, .55), v = 235;                   // насиченість не нижче 55 %, яскравість висока
    auto ch = [&](double c) { double t = (c - mn) / (mx - mn + 1e-6); return int(v * (1 - s) + v * s * t); };
    return uint32_t(ch(r)) << 16 | uint32_t(ch(g)) << 8 | uint32_t(ch(b));
}

static Image fromSurface(SDL_Surface* src, bool nearest) {
    if (!src) return {};
    SDL_Surface* s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(src);
    if (!s) return {};
    Image img;
    if (s->pitch == s->w * 4) { img = imageRGBA(s->w, s->h, (const uint8_t*)s->pixels, nearest); img.tone = vividTone((const uint8_t*)s->pixels, s->w, s->h); }
    else {
        std::string buf(size_t(s->w) * s->h * 4, '\0');
        for (int y = 0; y < s->h; y++) memcpy(&buf[size_t(y) * s->w * 4], (Uint8*)s->pixels + y * s->pitch, size_t(s->w) * 4);
        img = imageRGBA(s->w, s->h, (const uint8_t*)buf.data(), nearest);
        img.tone = vividTone((const uint8_t*)buf.data(), s->w, s->h);
    }
    SDL_FreeSurface(s);
    return img;
}

Image imageFromMemory(const void* data, size_t size, bool nearest) {
    SDL_RWops* rw = SDL_RWFromConstMem(data, int(size));
    return rw ? fromSurface(IMG_Load_RW(rw, 1), nearest) : Image{};
}

Image imageFromFile(const char* path, bool nearest) { return fromSurface(IMG_Load(path), nearest); }

void image(const Image& img, float x, float y, float w, float h, float radius, float alpha) {
    if (!img.id || w <= 0 || h <= 0) return;
    NVGpaint p = nvgImagePattern(vg, x, y, w, h, 0, img.id, std::clamp(alpha, 0.f, 1.f));
    nvgBeginPath(vg);
    if (radius > 0) nvgRoundedRect(vg, x, y, w, h, radius); else nvgRect(vg, x, y, w, h);
    nvgFillPaint(vg, p); nvgFill(vg);
}

void imageTint(const Image& img, float x, float y, float w, float h, Color tint) {
    if (!img.id) return;
    NVGpaint p = nvgImagePattern(vg, x, y, w, h, 0, img.id, 1.f);
    p.innerColor = p.outerColor = C(tint);
    nvgBeginPath(vg); nvgRect(vg, x, y, w, h); nvgFillPaint(vg, p); nvgFill(vg);
}

void imageCover(const Image& img, float alpha) {
    if (!img.id || img.w <= 0 || img.h <= 0) return;
    float s = std::max(float(W) / img.w, float(H) / img.h), dw = img.w * s, dh = img.h * s;
    NVGpaint p = nvgImagePattern(vg, (W - dw) / 2, (H - dh) / 2, dw, dh, 0, img.id, std::clamp(alpha, 0.f, 1.f));
    nvgBeginPath(vg); nvgRect(vg, 0, 0, W, H); nvgFillPaint(vg, p); nvgFill(vg);
}

} // namespace gfx
