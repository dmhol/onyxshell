#pragma once
#include <SDL.h>
#include <string>
#include <functional>
#include <cstdint>
#include <algorithm>
#include "nanovg/nanovg.h"

// Шрифти й іконки вбудовані в romfs самої onyxshell.nro.
#define NXS_RES "romfs:/"

struct Color { Uint8 r, g, b, a; };
inline Color rgb(uint32_t hex, Uint8 a = 255) { return { Uint8(hex >> 16), Uint8(hex >> 8), Uint8(hex), a }; }
inline Color withA(Color c, float a) { c.a = Uint8(std::clamp(a, 0.f, 1.f) * c.a); return c; }
// Той самий колір зі зсувом відтінку (градуси) і яскравості (множник значення HSV): для переливу рамки фокуса.
inline Color hueShift(Color c, float deg, float val = 1.f) {
    float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
    const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
    float h = 0;
    if (d > 1e-5f) h = mx == r ? std::fmod((g - b) / d, 6.f) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
    h = std::fmod(h * 60 + deg + 720.f, 360.f);
    const float s = mx > 0 ? d / mx : 0, v = std::min(1.f, mx * val);
    const float C = v * s, X = C * (1 - std::fabs(std::fmod(h / 60, 2.f) - 1)), m = v - C;
    float rr = 0, gg = 0, bb = 0;
    if (h < 60) { rr = C; gg = X; } else if (h < 120) { rr = X; gg = C; } else if (h < 180) { gg = C; bb = X; }
    else if (h < 240) { gg = X; bb = C; } else if (h < 300) { rr = X; bb = C; } else { rr = C; bb = X; }
    return { Uint8((rr + m) * 255 + .5f), Uint8((gg + m) * 255 + .5f), Uint8((bb + m) * 255 + .5f), c.a };
}
inline Color mix(Color a, Color b, float t) {
    auto l = [t](Uint8 x, Uint8 y) { return Uint8(x + (y - x) * t); };
    return { l(a.r, b.r), l(a.g, b.g), l(a.b, b.b), l(a.a, b.a) };
}

// Графіка на NanoVG поверх OpenGL: усе векторне згладжене, рух на частки пікселя.
namespace gfx {
    extern NVGcontext* vg;
    constexpr int W = 1280, H = 720;

    bool init();
    void shutdown();
    void suspend();   // зняти вікно, контекст GPU, шрифти й картинки (перед Альбомом)
    bool resume();    // підняти знову; усі старі Image недійсні
    bool ready();     // графіка зараз є
    void beginFrame();
    void setUnderlay(std::function<void()> f);   // малювати до NanoVG (шейдерний фон)
    void drawTopo(float t);                       // фон «Топографія» шейдером
    bool topoAvailable();
    void endFrame();

    enum Weight { Regular = 0, Medium = 1, Semi = 2 };
    enum Align { Left = 0, Center = 1, Right = 2 };

    int  textWidth(const std::string& s, int size, Weight w);
    void text(const std::string& s, int size, Weight w, float x, float y, Color c, Align a = Left, int maxw = 0);
    std::string ellipsize(const std::string& s, int size, Weight w, int maxw);
    void textMid(const std::string& s, int size, Weight w, float x, float cy, Color c, Align a = Left, int maxw = 0);   // cy — центр рядка
    void textCentered(const std::string& s, int size, Weight w, float cx, float cy, Color c);   // точно по центру видимих літер

    void fillRect(float x, float y, float w, float h, Color c);
    void fillRound(float x, float y, float w, float h, float r, Color c);
    void strokeRound(float x, float y, float w, float h, float r, float t, Color c);   // лінія всередину
    void fillCircle(float cx, float cy, float r, Color c);
    void strokeCircle(float cx, float cy, float r, float t, Color c);
    void line(float x1, float y1, float x2, float y2, float t, Color c);
    void polyline(const float* xy, int n, float t, Color c);
    void polygon(const float* xy, int n, Color c);
    void radial(float cx, float cy, float r, Color inner, bool additive);
    void scissor(float x, float y, float w, float h);
    void resetScissor();

    struct Image { int id = 0, w = 0, h = 0; uint32_t tone = 0; explicit operator bool() const { return id != 0; } };   // tone — яскравий колір картинки (для акценту від гри)
    Image imageFromMemory(const void* data, size_t size, bool nearest = false);
    Image imageFromFile(const char* path, bool nearest = false);
    Image imageBlurredFromMemory(const void* data, size_t size);   // розмита копія (16×16, плавно розтягується)
    Image imageRGBA(int w, int h, const uint8_t* rgba, bool nearest);
    void  updateImage(const Image& img, const uint8_t* rgba);
    void  freeImage(Image& img);
    void  image(const Image& img, float x, float y, float w, float h, float radius = 0, float alpha = 1);
    void  imageTint(const Image& img, float x, float y, float w, float h, Color tint);   // для білих іконок
    void  imageCover(const Image& img, float alpha = 1);                                   // на весь екран
}
