#pragma once
// Спільне для графічного шару (gfx.cpp — deko3d) і малювання поверх NanoVG (gfx_draw.cpp).
#include "gfx.hpp"

namespace gfx {
    bool loadFonts();                                       // після створення vg
    inline NVGcolor C(Color c) { return nvgRGBA(c.r, c.g, c.b, c.a); }
}
