#pragma once
// Значки onyxshell одним стилем (лінія з заокругленими кінцями, як у Switch 2) — векторні й спільні:
// лаунчер малює їх через nanovg, onyxoverlay — своїм рушієм. Опис — у сітці 24×24, центр (12, 12).
// Рушій дає «перо» (Pen); icons::draw перетворює координати сітки в екранні (центр, розмір) і кличе його.
#include <cmath>
#include <initializer_list>
#include <utility>

namespace icons {

enum Id { Album, Search, Controller, Settings, Homebrew, Power, Wifi, Bluetooth, Plane, Speaker, Sun, Moon, Restart, Kefir,
          Joycons, Person, Amiibo, HomeScreen, COUNT };

constexpr float W = 2.4f;                 // товщина лінії в сітці 24×24

struct Pen {
    virtual ~Pen() = default;
    virtual void poly(const float* xy, int n, float w, bool closed) = 0;          // ламана, кінці й стики заокруглені
    virtual void arc(float cx, float cy, float r, float a0, float a1, float w) = 0; // дуга за годинниковою, кути в радіанах, a0 < a1
    virtual void dot(float cx, float cy, float r) = 0;                             // зафарбоване коло
    virtual void bar(float x0, float y0, float x1, float y1, float w) = 0;         // відрізок з рівними кінцями
    virtual void fill(const float* xy, int n) = 0;                                 // суцільний многокутник (може бути увігнутим)
    // кілька контурів разом; hole[i] — контур вирізає отвір (як fill-rule evenodd у SVG)
    virtual void fillPaths(const float* xy, const int* counts, const bool* hole, int nc) = 0;
};

// Контур із SVG як ламана (криві Безьє — короткими відрізками): оп-коди 0 M x y, 1 C c1x c1y c2x c2y x y, 2 L x y; -1 — кінець.
// Точки переводяться з координат SVG: x' = ox + x·k, y' = oy + y·k.
inline int svgPath(const float* d, float ox, float oy, float k, float* v, int cap) {
    int n = 0; float px = 0, py = 0;
    for (int i = 0; d[i] >= 0;) {
        const int op = int(d[i]);
        if (op == 0 || op == 2) { px = d[i + 1]; py = d[i + 2]; if (n + 2 <= cap) { v[n++] = ox + px * k; v[n++] = oy + py * k; } i += 3; }
        else {
            for (int s2 = 1; s2 <= 8 && n + 2 <= cap; s2++) {
                const float u = s2 / 8.f, m = 1 - u;
                const float x = m * m * m * px + 3 * m * m * u * d[i + 1] + 3 * m * u * u * d[i + 3] + u * u * u * d[i + 5];
                const float y = m * m * m * py + 3 * m * m * u * d[i + 2] + 3 * m * u * u * d[i + 4] + u * u * u * d[i + 6];
                v[n++] = ox + x * k; v[n++] = oy + y * k;
            }
            px = d[i + 5]; py = d[i + 6]; i += 7;
        }
    }
    return n / 2;
}

// Заокруглений прямокутник як многокутник (кути — по 6 відрізків); повертає кількість точок
inline int rrect(float x, float y, float w, float h, float r, float* v) {
    int n = 0;
    const float cxs[4] = { x + w - r, x + w - r, x + r, x + r }, cys[4] = { y + r, y + h - r, y + h - r, y + r };
    for (int c = 0; c < 4; c++)
        for (int i = 0; i <= 6; i++) {
            const float a = (-90 + c * 90 + i * 15) * float(M_PI) / 180;
            v[n++] = cxs[c] + r * std::cos(a); v[n++] = cys[c] + r * std::sin(a);
        }
    return n / 2;
}

// Батарея — за стоковим значком (SVG 54×32: рамка товщиною 4, «носик», заливка рівня 32×16). (x, y) — лівий верхній кут,
// h — висота; повертає ширину. Кольори задають пера: рамка й носик — frame, рівень — level, блискавка (зарядка) — boltEdge / bolt.
inline float battery(Pen& frame, Pen& level, Pen* bolt, Pen* boltEdge, float x, float y, float h, float pct) {
    const float k = h / 32;
    float v[2 * 32];
    frame.poly(v, rrect(x + 2 * k, y + 2 * k, 44 * k, 28 * k, 3 * k, v), 4 * k, true);
    {   // носик: прямий лівий край, заокруглені праві кути
        int n = 0; v[n++] = x + 48 * k; v[n++] = y + 10 * k;
        for (int i = 0; i <= 6; i++) { const float a = (-90 + i * 15) * float(M_PI) / 180; v[n++] = x + 52 * k + 2 * k * std::cos(a); v[n++] = y + 12 * k + 2 * k * std::sin(a); }
        for (int i = 0; i <= 6; i++) { const float a = (i * 15) * float(M_PI) / 180; v[n++] = x + 52 * k + 2 * k * std::cos(a); v[n++] = y + 20 * k + 2 * k * std::sin(a); }
        v[n++] = x + 48 * k; v[n++] = y + 22 * k;
        frame.fill(v, n / 2);
    }
    const float p = pct < 0 ? 0 : pct > 1 ? 1 : pct, lw = 32 * k * p;
    if (lw > .5f) level.fill(v, rrect(x + 8 * k, y + 8 * k, lw < 4 * k ? 4 * k : lw, 16 * k, 2 * k, v));
    if (bolt) {                                                    // блискавка по центру, з темною обвідкою
        static const float b[] = { 1.6f, -6.4f, -4.6f, .6f, -.6f, .6f, -1.8f, 6.4f, 4.6f, -.9f, .3f, -.9f };
        const float bx = x + 24 * k, by = y + 16 * k, s = k * 1.55f;
        float w2[12];
        if (boltEdge) { for (int i = 0; i < 6; i++) { w2[2 * i] = bx + b[2 * i] * s; w2[2 * i + 1] = by + b[2 * i + 1] * s; } boltEdge->poly(w2, 6, 3.2f * k, true); boltEdge->fill(w2, 6); }
        for (int i = 0; i < 6; i++) { w2[2 * i] = bx + b[2 * i] * s; w2[2 * i + 1] = by + b[2 * i + 1] * s; }
        bolt->fill(w2, 6);
    }
    return 54 * k;
}

// Те саме для шляху з кількома контурами (оп-код 3 — кінець контуру): заповнює counts, повертає кількість контурів.
// hole[i] — контур лежить усередині непарної кількості інших (правило evenodd).
inline int svgContours(const float* d, float ox, float oy, float k, float* v, int cap, int* counts, bool* hole, int maxc) {
    int n = 0, nc = 0, start = 0; float px = 0, py = 0;
    for (int i = 0; d[i] >= 0;) {
        const int op = int(d[i]);
        if (op == 3) { if (nc < maxc && n > start) counts[nc++] = (n - start) / 2; start = n; i += 1; continue; }
        if (op == 0 || op == 2) { px = d[i + 1]; py = d[i + 2]; if (n + 2 <= cap) { v[n++] = ox + px * k; v[n++] = oy + py * k; } i += 3; }
        else {
            for (int s2 = 1; s2 <= 6 && n + 2 <= cap; s2++) {
                const float u = s2 / 6.f, m = 1 - u;
                v[n++] = ox + (m * m * m * px + 3 * m * m * u * d[i + 1] + 3 * m * u * u * d[i + 3] + u * u * u * d[i + 5]) * k;
                v[n++] = oy + (m * m * m * py + 3 * m * m * u * d[i + 2] + 3 * m * u * u * d[i + 4] + u * u * u * d[i + 6]) * k;
            }
            px = d[i + 5]; py = d[i + 6]; i += 7;
        }
    }
    if (n > start && nc < maxc) counts[nc++] = (n - start) / 2;
    int off[16] = {}; for (int c = 1; c < nc && c < 16; c++) off[c] = off[c - 1] + counts[c - 1];
    for (int c = 0; c < nc; c++) {                                 // глибина вкладення першої точки контуру
        const float tx = v[2 * off[c]], ty = v[2 * off[c] + 1]; int depth = 0;
        for (int o = 0; o < nc; o++) {
            if (o == c) continue;
            bool in = false; const float* q = v + 2 * off[o]; const int m = counts[o];
            for (int a = 0, b = m - 1; a < m; b = a++)
                if ((q[2 * a + 1] > ty) != (q[2 * b + 1] > ty) && tx < (q[2 * b] - q[2 * a]) * (ty - q[2 * a + 1]) / (q[2 * b + 1] - q[2 * a + 1]) + q[2 * a]) in = !in;
            depth += in;
        }
        hole[c] = depth % 2 == 1;
    }
    return nc;
}

// Wi-Fi — за стоковим значком (SVG 45×32): три суцільні частини. part: 0 — нижній сектор, 1 — середня дуга, 2 — зовнішня.
// Рядок статусу малює частини окремо: світиться стільки, скільки рівнів сигналу.
inline void wifiPart(Pen& pen, int part, float cx, float cy, float size) {
    // контури: оп-коди 0 M x y, 1 C c1x c1y c2x c2y x y, 2 L x y
    static const float outer[] = { 0, 44.3912f, 11.9298f,
        1, 41.7311f, 8.25949f, 38.3744f, 5.28726f, 34.5607f, 3.22545f,   1, 30.747f, 1.16365f, 26.5706f, .0631683f, 22.3298f, .00264011f,
        1, 18.089f, -.057888f, 13.8885f, .923029f, 10.0284f, 2.87531f,    1, 6.16837f, 4.82759f, 2.744f, 7.70304f, 0, 11.2962f,
        2, 3.20248f, 14.3155f,
        1, 5.54632f, 11.2463f, 8.4713f, 8.79023f, 11.7684f, 7.12266f,     1, 15.0656f, 5.45509f, 18.6535f, 4.61722f, 22.2759f, 4.66893f,
        1, 25.8982f, 4.72063f, 29.4656f, 5.66062f, 32.7231f, 7.42174f,    1, 35.9806f, 9.18287f, 38.8478f, 11.7217f, 41.1199f, 14.8567f, -1 };
    static const float middle[] = { 0, 36.944f, 19.0959f,
        1, 35.1437f, 16.5436f, 32.8579f, 14.465f, 30.2501f, 13.009f,      1, 27.6423f, 11.553f, 24.7771f, 10.7556f, 21.8596f, 10.6737f,
        1, 18.942f, 10.5919f, 16.0442f, 11.2277f, 13.3737f, 12.5357f,     1, 10.7031f, 13.8436f, 8.32579f, 15.7914f, 6.41188f, 18.2395f,
        2, 9.33265f, 21.0585f,
        1, 10.8726f, 19.0887f, 12.7854f, 17.5215f, 14.9341f, 16.4692f,    1, 17.0829f, 15.4168f, 19.4144f, 14.9052f, 21.7619f, 14.971f,
        1, 24.1094f, 15.0369f, 26.4148f, 15.6785f, 28.513f, 16.85f,       1, 30.6112f, 18.0215f, 32.4504f, 19.694f, 33.8989f, 21.7476f, -1 };
    static const float wedge[] = { 0, 28.7481f, 24.4575f,
        1, 27.8567f, 23.467f, 26.7984f, 22.6813f, 25.6337f, 22.1453f,     1, 24.4689f, 21.6092f, 23.2206f, 21.3333f, 21.9599f, 21.3333f,
        1, 20.6992f, 21.3333f, 19.4508f, 21.6092f, 18.2861f, 22.1453f,    1, 17.1214f, 22.6813f, 16.0631f, 23.467f, 15.1717f, 24.4575f,
        2, 21.9599f, 32, -1 };
    const float* d = part == 0 ? wedge : part == 1 ? middle : outer;
    const float k = size / 24.f * 22.f / 45.f;                    // 45×32 у сітці 22 завширшки, по центру
    float v[2 * 96];
    pen.fill(v, svgPath(d, cx - 22.5f * k, cy - 16 * k, k, v, 2 * 96));
}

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
    case Album: {                          // Альбом — за стоковим значком (SVG 57×42, лінія 5): рамка й «гори» з двох арок
        static const float frame[] = { 0, 47.5f, 2.5f, 2, 7.5f, 2.5f, 1, 4.73858f, 2.5f, 2.5f, 4.73858f, 2.5f, 7.5f, 2, 2.5f, 34.5f,
            1, 2.5f, 37.2614f, 4.73858f, 39.5f, 7.5f, 39.5f, 2, 49.5f, 39.5f, 1, 52.2614f, 39.5f, 54.5f, 37.2614f, 54.5f, 34.5f,
            2, 54.5f, 7.5f, 1, 54.5f, 4.73858f, 52.2614f, 2.5f, 49.5f, 2.5f, 2, 48, 2.5f, -1 };
        static const float hills[] = { 0, 14.5f, 37.5f, 2, 14.5f, 20.5f, 1, 14.5f, 16.634f, 17.634f, 13.5f, 21.5f, 13.5f,
            1, 25.366f, 13.5f, 28.5f, 16.634f, 28.5f, 20.5f, 2, 28.5f, 30, 1, 28.5f, 25.8579f, 31.8579f, 22.5f, 36, 22.5f,
            1, 40.1421f, 22.5f, 43.5f, 25.8579f, 43.5f, 30, 2, 43.5f, 37.5f, -1 };
        const float k = size / 24.f * 22.f / 57.f;                // 57×42 у сітці 22 завширшки, по центру
        float v[2 * 96];
        int n = svgPath(frame, cx - 28.5f * k, cy - 21 * k, k, v, 2 * 96); pen.poly(v, n, 5 * k, true);
        n = svgPath(hills, cx - 28.5f * k, cy - 21 * k, k, v, 2 * 96);     pen.poly(v, n, 5 * k, false);
        break;
    }
    case Search:
        t.ring(10.5f, 10.5f, 6); t.poly({ 15, 15, 20, 20 });
        break;
    case Controller: {                     // контролер — точна геометрія зі стокового значка (SVG 66×66, лінія 5), перерахована в сітку 24
        // контур: відрізки й кубічні криві Безьє (координати SVG)
        static const float seg[][8] = {   // {x0,y0,c1x,c1y,c2x,c2y,x1,y1}; пряма — коли контрольні точки збігаються з кінцями
            { 45.3905f, 3.0856f, 46.1715f, 2.30455f, 47.4379f, 2.30455f, 48.2189f, 3.0856f },
            { 48.2189f, 3.0856f, 48.2189f, 3.0856f, 53.8758f, 8.74245f, 53.8758f, 8.74245f },
            { 53.8758f, 8.74245f, 60.1241f, 14.9908f, 60.1241f, 25.1215f, 53.8758f, 31.3699f },
            { 53.8758f, 31.3699f, 53.8758f, 31.3699f, 31.3697f, 53.876f, 31.3697f, 53.876f },
            { 31.3697f, 53.876f, 25.1213f, 60.1243f, 14.9906f, 60.1244f, 8.74224f, 53.876f },
            { 8.74224f, 53.876f, 8.74224f, 53.876f, 3.08539f, 48.2191f, 3.08539f, 48.2191f },
            { 3.08539f, 48.2191f, 2.30434f, 47.4381f, 2.30434f, 46.1717f, 3.08539f, 45.3907f },
            { 3.08539f, 45.3907f, 3.08539f, 45.3907f, 45.3905f, 3.0856f, 45.3905f, 3.0856f } };
        const float q = 24.f / 66;
        float v[2 * 64]; int n = 0;
        for (auto& g : seg) {
            const bool straight = g[2] == g[0] && g[3] == g[1] && g[4] == g[6] && g[5] == g[7];
            const int steps = straight ? 1 : 10;
            for (int k = 0; k < steps && n < 2 * 63; k++) {
                const float u = float(k) / steps, m = 1 - u;
                const float x = m * m * m * g[0] + 3 * m * m * u * g[2] + 3 * m * u * u * g[4] + u * u * u * g[6];
                const float y = m * m * m * g[1] + 3 * m * m * u * g[3] + 3 * m * u * u * g[5] + u * u * u * g[7];
                v[n++] = x * q; v[n++] = y * q;
            }
        }
        t.polyv(v, n / 2, true, 5 * q);
        t.dot(26.2988f * q, 40.5623f * q, 5.29036f * q);                                 // стік
        for (auto pt : { std::pair<float, float>{ 45.3906f, 21.4697f }, { 45.3906f, 29.955f }, { 36.9062f, 29.955f }, { 36.9062f, 21.4697f } })
            t.dot(pt.first * q, pt.second * q, 3 * q);                                    // кнопки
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
        for (int p = 0; p < 3; p++) wifiPart(pen, p, cx, cy, size);
        break;
    case Bluetooth:
        t.poly({ 6.5f, 7.5f, 17, 16.5f, 12, 21, 12, 3, 17, 7.5f, 6.5f, 16.5f });
        break;
    case Plane:                            // як у статус-барі: фюзеляж, крила й хвіст однією товщиною лінії
        t.poly({ 12, 2.5f, 12, 18.5f });
        t.poly({ 2, 14.5f, 12, 8.5f, 22, 14.5f });
        t.poly({ 7.5f, 21.5f, 12, 18.f, 16.5f, 21.5f });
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
    case Joycons: {                        // пара Joy-Con (розділ «Оболонка»): лівий контуром зі стіком, правий суцільний з кнопкою; SVG 36×36
        static const float d[] = { 0, 5.554f, 10.7f, 1, 5.554f, 11.14f, 5.64f, 11.58f, 5.809f, 11.98f, 1, 5.977f, 12.39f, 6.224f, 12.76f, 6.536f, 13.07f, 1, 6.847f, 13.38f, 7.217f, 13.63f, 7.624f, 13.8f, 1, 8.031f, 13.97f, 8.467f, 14.05f, 8.907f, 14.05f, 1, 9.797f, 14.05f, 10.65f, 13.7f, 11.28f, 13.07f, 1, 11.91f, 12.44f, 12.26f, 11.59f, 12.26f, 10.7f, 1, 12.26f, 10.26f, 12.17f, 9.825f, 12.01f, 9.418f, 1, 11.84f, 9.011f, 11.59f, 8.641f, 11.28f, 8.33f, 1, 10.97f, 8.019f, 10.6f, 7.771f, 10.19f, 7.603f, 1, 9.784f, 7.434f, 9.347f, 7.348f, 8.907f, 7.348f, 1, 8.467f, 7.348f, 8.031f, 7.434f, 7.624f, 7.603f, 1, 7.217f, 7.771f, 6.847f, 8.019f, 6.536f, 8.33f, 1, 6.224f, 8.641f, 5.977f, 9.011f, 5.809f, 9.418f, 1, 5.64f, 9.825f, 5.554f, 10.26f, 5.554f, 10.7f, 3, 0, 26.52f, 1.46e-06f, 2, 21.01f, 1.46e-06f, 1, 20.98f, -5.609e-05f, 20.95f, 0.005913f, 20.92f, 0.01757f, 1, 20.89f, 0.02923f, 20.86f, 0.04634f, 20.84f, 0.06793f, 1, 20.82f, 0.08952f, 20.8f, 0.1152f, 20.79f, 0.1434f, 1, 20.78f, 0.1716f, 20.77f, 0.2019f, 20.77f, 0.2324f, 2, 20.77f, 35.41f, 1, 20.77f, 35.55f, 20.89f, 35.67f, 21.03f, 35.67f, 2, 26.52f, 35.67f, 1, 31.58f, 35.67f, 35.67f, 31.58f, 35.67f, 26.52f, 2, 35.67f, 9.146f, 1, 35.67f, 4.095f, 31.58f, 1.46e-06f, 26.52f, 1.46e-06f, 3, 0, 27.83f, 23.23f, 1, 27.36f, 23.23f, 26.89f, 23.13f, 26.45f, 22.95f, 1, 26.01f, 22.77f, 25.62f, 22.5f, 25.28f, 22.17f, 1, 24.95f, 21.83f, 24.68f, 21.44f, 24.5f, 21.f, 1, 24.32f, 20.56f, 24.22f, 20.09f, 24.22f, 19.62f, 1, 24.23f, 18.67f, 24.62f, 17.76f, 25.29f, 17.09f, 1, 25.97f, 16.43f, 26.88f, 16.05f, 27.83f, 16.05f, 1, 28.78f, 16.05f, 29.69f, 16.43f, 30.37f, 17.09f, 1, 31.04f, 17.76f, 31.43f, 18.67f, 31.44f, 19.62f, 1, 31.44f, 20.58f, 31.06f, 21.49f, 30.38f, 22.17f, 1, 29.7f, 22.85f, 28.79f, 23.23f, 27.83f, 23.23f, 3, 0, 16.94f, 1.46e-06f, 2, 9.146f, 1.46e-06f, 1, 4.095f, 1.46e-06f, 0, 4.095f, 0, 9.146f, 2, 0, 26.52f, 1, 0, 31.58f, 4.095f, 35.67f, 9.146f, 35.67f, 2, 16.94f, 35.67f, 1, 17.01f, 35.67f, 17.08f, 35.64f, 17.13f, 35.59f, 1, 17.18f, 35.54f, 17.2f, 35.48f, 17.2f, 35.41f, 2, 17.2f, 0.2612f, 1, 17.2f, 0.2268f, 17.2f, 0.1928f, 17.18f, 0.161f, 1, 17.17f, 0.1293f, 17.15f, 0.1005f, 17.13f, 0.0762f, 1, 17.1f, 0.05193f, 17.07f, 0.03271f, 17.04f, 0.01964f, 1, 17.01f, 0.006561f, 16.98f, -0.0001135f, 16.94f, 1.46e-06f, 3, 0, 14.33f, 32.8f, 2, 9.146f, 32.8f, 1, 7.471f, 32.8f, 5.896f, 32.14f, 4.712f, 30.96f, 1, 4.128f, 30.38f, 3.665f, 29.69f, 3.35f, 28.93f, 1, 3.034f, 28.16f, 2.873f, 27.35f, 2.876f, 26.52f, 2, 2.876f, 9.146f, 1, 2.876f, 7.471f, 3.528f, 5.896f, 4.712f, 4.713f, 1, 5.293f, 4.128f, 5.984f, 3.665f, 6.745f, 3.35f, 1, 7.506f, 3.035f, 8.322f, 2.874f, 9.146f, 2.876f, 2, 14.33f, 2.876f, 2, 14.33f, 32.8f, 3, -1 };
        const float k = size / 24.f * 21.f / 36.f;
        float v[2 * 200]; int counts[8]; bool hole[8];
        const int nc = svgContours(d, cx - 18 * k, cy - 18 * k, k, v, 2 * 200, counts, hole, 8);
        pen.fillPaths(v, counts, hole, nc);
        break;
    }
    case Person:                           // профіль: голова й плечі
        t.ring(12, 8.4f, 4.1f);
        t.arc(12, 21.5f, 7.6f, 180, 360);
        break;
    case Amiibo:                           // amiibo: подвійне кільце (мітка NFC)
        t.ring(12, 12, 8.6f); t.ring(12, 12, 3.6f);
        break;
    case HomeScreen: {                     // HOME-меню: екран і ряд плиток, середня — вибрана
        float v[2 * 32]; int n = rrect(t.X(2.6f), t.Y(4.6f), 18.8f * t.k, 14.8f * t.k, 3 * t.k, v);
        pen.poly(v, n, 2.2f * t.k, true);
        n = rrect(t.X(5.6f), t.Y(10.6f), 3.4f * t.k, 3.4f * t.k, .9f * t.k, v); pen.fill(v, n);
        n = rrect(t.X(10.1f), t.Y(9.8f), 4.6f * t.k, 4.6f * t.k, 1.1f * t.k, v); pen.fill(v, n);
        n = rrect(t.X(15.8f), t.Y(10.6f), 3.4f * t.k, 3.4f * t.k, .9f * t.k, v); pen.fill(v, n);
        break;
    }
    case Kefir:                            // літера K (Kefir Hub замість hbmenu)
        t.poly({ 7, 4, 7, 20 }); t.poly({ 17.5f, 4, 7.6f, 13.2f }); t.poly({ 10.6f, 10.6f, 17.5f, 20 });
        break;
    default: break;
    }
}

}  // namespace icons
