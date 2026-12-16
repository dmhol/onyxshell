#pragma once
#include <algorithm>
#include <cmath>

namespace ui {

// Спільна геометрія для сітки, повзунка й сенсорного вводу (1280 × 720).
struct LibraryScroll {
    static constexpr int columns = 6;
    static constexpr float first = 112, row = 216, top = 96, bottom = 650;
    static constexpr float x = 1234, track = bottom - top;
    int count;
    float limit, thumb;

    explicit LibraryScroll(int n) : count(n) {
        const int rows = (n + columns - 1) / columns;
        limit = std::max(0.f, first + rows * row + 20 - bottom);
        thumb = std::max(48.f, track * track / (track + limit));
    }
    bool hit(float px, float py) const {
        // Поза картками і смугою системного жесту (останні 24 px).
        return limit > 0 && std::fabs(px - x) <= 22 && py >= top && py <= bottom;
    }
    float thumbY(float offset) const {
        return limit > 0 ? top + (track - thumb) * std::clamp(offset / limit, 0.f, 1.f) : top;
    }
    float grab(float y, float offset) const {
        const float dy = y - thumbY(offset);
        return dy >= 0 && dy <= thumb ? dy : thumb * .5f;
    }
    float fromTouch(float y, float grip) const {
        if (limit <= 0) return 0;
        return limit * std::clamp((y - top - grip) / (track - thumb), 0.f, 1.f);
    }
    // Після свайпа фокус залишається в тій самій колонці на видимій картці.
    int visibleIndex(int index, float offset) const {
        if (count <= 0) return 0;
        const int lo = std::max(0, int(std::ceil((offset + top + 12 - first) / row)));
        const int hi = int(std::floor((offset + bottom - 10 - first - row) / row));
        const int r = std::clamp(index / columns, lo, hi);
        return std::min(count - 1, r * columns + index % columns);
    }
};

} // namespace ui
