#pragma once
// Значки onyxshell одним стилем (лінія з заокругленими кінцями, як у Switch 2) — векторні й спільні:
// лаунчер малює їх через nanovg, onyxoverlay — своїм рушієм. Опис — у сітці 24×24, центр (12, 12).
// Рушій дає «перо» (Pen); icons::draw перетворює координати сітки в екранні (центр, розмір) і кличе його.
#include <cmath>
#include <initializer_list>
#include <utility>

namespace icons {

enum Id { Album, Search, Controller, Settings, Homebrew, Power, Wifi, Bluetooth, Plane, Speaker, Sun, Moon, Restart, Kefir, COUNT };

constexpr float W = 2.4f;                 // товщина лінії в сітці 24×24

struct Pen {
    virtual ~Pen() = default;
    virtual void poly(const float* xy, int n, float w, bool closed) = 0;          // ламана, кінці й стики заокруглені
    virtual void arc(float cx, float cy, float r, float a0, float a1, float w) = 0; // дуга за годинниковою, кути в радіанах, a0 < a1
    virtual void dot(float cx, float cy, float r) = 0;                             // зафарбоване коло
    virtual void bar(float x0, float y0, float x1, float y1, float w) = 0;         // відрізок з рівними кінцями
};

namespace detail {
struct T {                                 // сітка 24×24 → екран
    Pen& p; float cx, cy, k;
    float X(float x) const { return cx + (x - 12) * k; }
    float Y(float y) const { return cy + (y - 12) * k; }
    void poly(std::initializer_list<float> v, bool closed = false, float w = W) const {
        float b[64]; int n = 0;
        for (auto it = v.begin(); it != v.end() && n < 64; it += 2, n += 2) { b[n] = X(*it); b[n + 1] = Y(*(it + 1)); }
        p.poly(b, n / 2, w * k, closed);
    }
    void polyv(const float* v, int pts, bool closed = false, float w = W) const {
        float b[128]; for (int i = 0; i < pts && i < 64; i++) { b[2 * i] = X(v[2 * i]); b[2 * i + 1] = Y(v[2 * i + 1]); }
        p.poly(b, pts, w * k, closed);
    }
    void arc(float x, float y, float r, float d0, float d1, float w = W) const {   // кути в градусах
        p.arc(X(x), Y(y), r * k, d0 * float(M_PI) / 180, d1 * float(M_PI) / 180, w * k);
    }
    void ring(float x, float y, float r, float w = W) const { arc(x, y, r, 0, 360, w); }
    void dot(float x, float y, float r) const { p.dot(X(x), Y(y), r * k); }
    void bar(float x0, float y0, float x1, float y1, float w = W) const { p.bar(X(x0), Y(y0), X(x1), Y(y1), w * k); }
};
}  // namespace detail

// size — розмір значка на екрані (сторона квадрата сітки 24×24)
inline void draw(Pen& pen, Id id, float cx, float cy, float size) {
    const detail::T t{ pen, cx, cy, size / 24.f };
    switch (id) {
    case Album:
        t.poly({ 3, 7, 3, 17, 4.5f, 19.5f, 19.5f, 19.5f, 21, 17, 21, 7, 19.5f, 4.5f, 4.5f, 4.5f }, true);
        t.poly({ 6.5f, 16.5f, 10, 11.5f, 13, 15, 15, 12.5f, 17.5f, 16.5f });
        t.dot(16, 8.5f, 1.6f);
        break;
    case Search:
        t.ring(10.5f, 10.5f, 6); t.poly({ 15, 15, 20, 20 });
        break;
    case Controller: {                     // нахилений Joy-Con: капсула, хрестовина й кнопки
        const float c = std::cos(-40 * float(M_PI) / 180), s = std::sin(-40 * float(M_PI) / 180);
        auto R = [&](float x, float y, float& ox, float& oy) { x -= 12; y -= 12; ox = 12 + x * c - y * s; oy = 12 + x * s + y * c; };
        float v[2 * 34]; int n = 0;
        for (int a = 90; a <= 270; a += 12) { float ox, oy; R(7.5f + 4.5f * std::cos(a * float(M_PI) / 180), 12 + 4.5f * std::sin(a * float(M_PI) / 180), ox, oy); v[n++] = ox; v[n++] = oy; }
        for (int a = -90; a <= 90; a += 12) { float ox, oy; R(16.5f + 4.5f * std::cos(a * float(M_PI) / 180), 12 + 4.5f * std::sin(a * float(M_PI) / 180), ox, oy); v[n++] = ox; v[n++] = oy; }
        t.polyv(v, n / 2, true);
        float ax, ay, bx, by;
        R(6, 12, ax, ay); R(9, 12, bx, by); t.poly({ ax, ay, bx, by }, false, W * .85f);
        R(7.5f, 10.5f, ax, ay); R(7.5f, 13.5f, bx, by); t.poly({ ax, ay, bx, by }, false, W * .85f);
        for (auto pt : { std::pair<float, float>{ 15.5f, 10.6f }, { 15.5f, 13.4f }, { 17.2f, 12 } }) { R(pt.first, pt.second, ax, ay); t.dot(ax, ay, 1); }
        break;
    }
    case Settings:                         // порожнє кільце й вісім коротких променів з рівними кінцями (шестірня Switch 2)
        t.ring(12, 12, 7, W * .85f);
        for (int i = 0; i < 8; i++) {
            const float a = (i * 45 - 90) * float(M_PI) / 180;
            t.bar(12 + 7 * std::cos(a), 12 + 7 * std::sin(a), 12 + 10.2f * std::cos(a), 12 + 10.2f * std::sin(a), W * .85f);
        }
        break;
    case Homebrew:
        t.poly({ 5, 7.5f, 10, 12, 5, 16.5f }); t.poly({ 13, 17, 19, 17 });
        break;
    case Power:
        t.arc(12, 12.8f, 7.6f, -55, 235); t.poly({ 12, 3.6f, 12, 11 });
        break;
    case Wifi:
        for (int i = 1; i <= 3; i++) t.arc(12, 18, 4.3f * i + 1.2f, -135, -45);
        t.dot(12, 18, 1.7f);
        break;
    case Bluetooth:
        t.poly({ 6.5f, 7.5f, 17, 16.5f, 12, 21, 12, 3, 17, 7.5f, 6.5f, 16.5f });
        break;
    case Plane:                            // силует контуром: заокруглений ніс, стрілоподібні крила, хвіст
        t.poly({ 12, 2.4f, 13.5f, 4.4f, 13.5f, 9.2f, 21, 13.4f, 21, 15.6f, 13.5f, 13.4f, 13.5f, 18, 16, 19.9f, 16, 21.4f, 12, 20.3f,
                 8, 21.4f, 8, 19.9f, 10.5f, 18, 10.5f, 13.4f, 3, 15.6f, 3, 13.4f, 10.5f, 9.2f, 10.5f, 4.4f }, true, W * .85f);
        break;
    case Speaker:
        t.poly({ 3.5f, 9.5f, 7, 9.5f, 11.5f, 5.5f, 11.5f, 18.5f, 7, 14.5f, 3.5f, 14.5f }, true);
        t.arc(12, 12, 4.4f, -40, 40); t.arc(12, 12, 8, -45, 45);
        break;
    case Sun:
        t.ring(12, 12, 4);
        for (int i = 0; i < 8; i++) {
            const float a = i * 45 * float(M_PI) / 180;
            t.poly({ 12 + 7 * std::cos(a), 12 + 7 * std::sin(a), 12 + 9.2f * std::cos(a), 12 + 9.2f * std::sin(a) });
        }
        break;
    case Moon: {                           // серп: дуга великого кола поза вирізом і дуга кола-вирізу всередині
        const float x1 = 12, y1 = 12, r1 = 8.4f, x2 = 16.6f, y2 = 7.6f, r2 = 6.6f;
        const float dx = x2 - x1, dy = y2 - y1, d = std::sqrt(dx * dx + dy * dy);
        const float a = (r1 * r1 - r2 * r2 + d * d) / (2 * d), h = std::sqrt(std::fmax(0.f, r1 * r1 - a * a));
        const float mx = x1 + a * dx / d, my = y1 + a * dy / d;
        const float px = mx - h * dy / d, py = my + h * dx / d, qx = mx + h * dy / d, qy = my - h * dx / d;   // точки перетину
        float v[2 * 60]; int n = 0;
        float a0 = std::atan2(py - y1, px - x1), a1 = std::atan2(qy - y1, qx - x1);
        while (a1 <= a0) a1 += 2 * float(M_PI);                       // від p до q за годинниковою — довгою дугою поза вирізом
        for (int i = 0; i <= 36; i++) { const float t2 = a0 + (a1 - a0) * i / 36; v[n++] = x1 + r1 * std::cos(t2); v[n++] = y1 + r1 * std::sin(t2); }
        float b0 = std::atan2(qy - y2, qx - x2), b1 = std::atan2(py - y2, px - x2);
        while (b1 >= b0) b1 -= 2 * float(M_PI);                       // назад від q до p проти годинникової — короткою дугою всередині
        for (int i = 1; i < 22; i++) { const float t2 = b0 + (b1 - b0) * i / 22; v[n++] = x2 + r2 * std::cos(t2); v[n++] = y2 + r2 * std::sin(t2); }
        t.polyv(v, n / 2, true);
        break;
    }
    case Restart: {                        // дуга майже по колу, розрив угорі, стрілка на кінці дивиться за годинниковою (↻)
        t.arc(12, 12.5f, 7.6f, -40, 258);
        const float e = 258 * float(M_PI) / 180, nx = std::cos(e), ny = std::sin(e);
        const float tx = -ny, ty = nx;                                 // дотична за годинниковою
        const float ex = 12 + 7.6f * nx + tx * 1.6f, ey = 12.5f + 7.6f * ny + ty * 1.6f;   // вістря трохи попереду кінця дуги
        t.poly({ ex - tx * 3.6f + nx * 3.2f, ey - ty * 3.6f + ny * 3.2f, ex, ey, ex - tx * 3.6f - nx * 3.2f, ey - ty * 3.6f - ny * 3.2f });
        break;
    }
    case Kefir:                            // літера K (Kefir Hub замість hbmenu)
        t.poly({ 7, 4, 7, 20 }); t.poly({ 17.5f, 4, 7.6f, 13.2f }); t.poly({ 10.6f, 10.6f, 17.5f, 20 });
        break;
    default: break;
    }
}

}  // namespace icons
