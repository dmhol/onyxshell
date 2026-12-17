#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Фон з обкладинки гри: середина картинки 16:9, зменшена й сильно розмита. Рахується один раз на процесорі у фоновому потоці,
// на екран розтягується звичайною інтерполяцією — відеокарті це коштує одну вибірку на піксель.
namespace coverblur {
constexpr int BW = 96, BH = 54;

inline std::vector<uint8_t> make(const uint8_t* px, int w, int h) {
    const int cw = std::min(w, h * 16 / 9), ch = std::min(h, std::max(1, cw * 9 / 16)), ox = (w - cw) / 2, oy = (h - ch) / 2;
    std::vector<float> a(size_t(BW) * BH * 3), b(a.size());
    for (int y = 0; y < BH; y++) {
        const int y0 = y * ch / BH, y1 = std::max(y0 + 1, (y + 1) * ch / BH);
        for (int x = 0; x < BW; x++) {
            const int x0 = x * cw / BW, x1 = std::max(x0 + 1, (x + 1) * cw / BW);
            float sum[3] = {};
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const uint8_t* p = px + (size_t(oy + yy) * w + ox + xx) * 4;
                    for (int c = 0; c < 3; c++) sum[c] += p[c];
                }
            for (int c = 0; c < 3; c++) a[(size_t(y) * BW + x) * 3 + c] = sum[c] / float((y1 - y0) * (x1 - x0));
        }
    }
    // Три проходи усереднення вздовж кожної осі — майже гаусове розмиття
    constexpr int R = 4;
    auto pass = [](const std::vector<float>& in, std::vector<float>& out, int len, int lines, int step, int jump) {
        for (int l = 0; l < lines; l++)
            for (int c = 0; c < 3; c++) {
                auto at = [&](int i) { return in[size_t(l * jump + std::clamp(i, 0, len - 1) * step) * 3 + c]; };
                float s = 0;
                for (int i = -R; i <= R; i++) s += at(i);
                for (int i = 0; i < len; i++) {
                    out[size_t(l * jump + i * step) * 3 + c] = s / (2 * R + 1);
                    s += at(i + R + 1) - at(i - R);
                }
            }
    };
    for (int k = 0; k < 3; k++) { pass(a, b, BW, BH, 1, BW); pass(b, a, BH, BW, BW, 1); }
    std::vector<uint8_t> out(size_t(BW) * BH * 4);
    for (size_t i = 0; i < size_t(BW) * BH; i++) {
        // усереднення робить кольори блякліші — повертаємо насиченість
        const float y = a[i * 3] * .3f + a[i * 3 + 1] * .59f + a[i * 3 + 2] * .11f;
        for (int c = 0; c < 3; c++) out[i * 4 + c] = uint8_t(std::clamp(y + (a[i * 3 + c] - y) * 1.4f + .5f, 0.f, 255.f));
        out[i * 4 + 3] = 255;
    }
    return out;
}
} // namespace coverblur
