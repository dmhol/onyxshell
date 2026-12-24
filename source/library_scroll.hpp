#pragma once
#include <algorithm>
#include <cmath>

namespace ui {

// Спільна геометрія сітки бібліотеки для малювання, кнопок, повзунка й сенсорного вводу (1280 × 720).
// Розкладка залежить від налаштувань (configure): вертикальна прокрутка — сітка гортається вниз, «columns» плиток у ряд;
// горизонтальна — «rows» рядків, гортається вбік «екранами»: на екрані плитки йдуть рядками зліва направо, як на домашньому
// екрані телефона, далі — наступний екран праворуч. Назва — лише під вибраною плиткою (в одному рядку — над нею).
struct LibraryScroll {
    static constexpr float top = 96, bottom = 592;       // видима зона сітки: від верхнього рядка (у ньому й вкладки) до доку
    static constexpr float barBottom = 64;              // низ верхнього рядка
    static constexpr float left = 64, right = 1216;      // поля, як у верхнього рядка
    static constexpr float x = 1240, track = bottom - top - 40;
    static inline bool horizontal = false;
    static inline int columns = 6, rows = 1, pageCols = 1;   // pageCols — стовпців на екрані (горизонтальна)
    static inline float tile = 168, gap = 24, step = 216, first = 172;   // step — крок рядка (вертикально) чи стовпця (горизонтально)
    static inline float rowStep = 208;                  // горизонтально: крок рядка на екрані
    static constexpr float rowGrow = 256.f / 216.f;     // один рядок: вибрана більша, як на колишньому головному екрані

    // nRows: горизонтально 1–3 — рядки, 6 — сітка на всю ширину; вертикально nRows не важить — 8 / 6 / 5 у ряд
    static void configure(bool horiz, int nRows, int size) {
        horizontal = horiz;
        size = std::clamp(size, 0, 2);
        if (horiz && nRows == 6) {                         // сітка: 8 / 6 / 5 плиток у ряд, 3 / 2 / 2 ряди, назва під вибраною — цілком на екрані
            static constexpr int cols[3] = { 8, 6, 5 }, lines[3] = { 3, 2, 2 };
            constexpr float from = top + 12, name = 44;  // name — місце під назву вибраної
            pageCols = cols[size]; rows = lines[size]; columns = 0;
            tile = std::min((right - left - 24 * (pageCols - 1)) / pageCols, (bottom - from) / rows - name);
            gap = (right - left - pageCols * tile) / (pageCols - 1);
            step = tile + gap; rowStep = tile + name;
            first = from + (bottom - from - rows * rowStep) / 2;
            return;
        }
        if (!horiz) {                                      // 8 / 6 / 5 у ряд на всю ширину між полями
            static constexpr int cols[3] = { 8, 6, 5 };
            static constexpr float gaps[3] = { 18, 24, 28 };
            columns = cols[size]; rows = 0; gap = gaps[size];
            tile = (right - left - gap * (columns - 1)) / columns;
            step = tile + 44;                              // місце під назву вибраної
            first = top + 18;
        } else {
            rows = std::clamp(nRows, 1, 3); columns = 0;
            static constexpr float sizes[3][3] = { { 200, 236, 268 }, { 150, 170, 190 }, { 100, 112, 124 } };
            tile = sizes[rows - 1][size];
            gap = rows == 1 ? 28 : 20;
            step = tile + gap;
            pageCols = rows == 1 ? 1 : std::max(1, int((right - left + gap) / step));
            if (rows > 1) {                                // стовпці — на всю ширину: інакше праворуч видно цілий стовпець сусіднього екрана
                gap = (right - left - pageCols * tile) / (pageCols - 1);
                step = tile + gap;
            }
            rowStep = tile + 40;
            // блок рядків — по центру видимої зони; в одному рядку плитка стоїть ближче до низу, назва — над нею
            const float block = rows * rowStep - 40 + 30;
            // один ряд: блок «назва + збільшена вибрана плитка» — рівно посередині між верхнім рядком і доком
            const float rowBlock = tile * rowGrow + 62, rowBottom = (barBottom + bottom) / 2 + rowBlock / 2;
            first = rows == 1 ? rowBottom - tile : barBottom + std::max(14.f, (bottom - barBottom - block) / 2);   // 2–3 ряди — теж рівно між верхнім рядком і доком
        }
    }
    // позиція картки: лівий верхній кут без прокрутки
    // горизонтальна: екран — pageCols × rows плиток, усередині рядками
    static int perPage() { return pageCols * rows; }
    static int pageOf(int i) { return i / perPage(); }
    static int colOf(int i) { return pageOf(i) * pageCols + i % perPage() % pageCols; }
    static int rowOf(int i) { return i % perPage() / pageCols; }
    static int at(int col, int row) { return col / pageCols * perPage() + row * pageCols + col % pageCols; }   // може бути ≥ count
    static float pageX(int i) { return pageOf(i) * pageCols * step; }      // прокрутка, з якою екран картки стоїть від лівого поля
    static float cellX(int i) { return horizontal ? left + colOf(i) * step : left + (i % columns) * (tile + gap); }
    static float cellY(int i) { return horizontal ? first + rowOf(i) * rowStep : first + (i / columns) * step; }
    static int lineOf(int i) { return horizontal ? colOf(i) : i / columns; }   // номер стовпця / рядка вздовж прокрутки

    int count;
    float limit, thumb;

    explicit LibraryScroll(int n) : count(n) {
        if (horizontal) {
            if (rows == 1) limit = std::max(0.f, n * step - gap - (right - left) + tile * (rowGrow - 1));   // в одному рядку вибрана ширша
            else limit = n > 0 ? pageX(n - 1) : 0.f;       // останній екран теж стає від лівого поля
        } else {
            const int lines = (n + columns - 1) / columns;
            limit = std::max(0.f, first + lines * step + 10 - bottom);
        }
        thumb = std::max(48.f, track * track / (track + limit));
    }
    // Горизонтально: скільки екранів і на якому з них прокрутка (дробове — між двома). Один рядок їде по плитці, екран у ньому — скільки їх видно
    int pages() const { return rows == 1 ? limit > 0 ? 1 + int(std::ceil(limit / (right - left))) : 1 : count > 0 ? pageOf(count - 1) + 1 : 1; }
    float pageAt(float offset) const { return limit > 0 ? std::clamp(offset / limit, 0.f, 1.f) * (pages() - 1) : 0.f; }
    bool hit(float px, float py) const {
        // Повзунок — лише у вертикальній прокрутці, поза картками і смугою системного жесту (останні 24 px).
        return !horizontal && limit > 0 && std::fabs(px - x) <= 22 && py >= top && py <= top + track;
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
    // Яку картку вибрати після свайпа, що зупиниться на offset. Горизонтальна прокрутка сама стає за вибраною карткою, тож
    // вибираємо ту, з якою вона зупиниться найближче; вертикальна лишає фокус у тому самому стовпці на видимій картці.
    int visibleIndex(int index, float offset) const {
        if (count <= 0) return 0;
        if (horizontal) {
            if (rows == 1) {
                const int last = std::min(count - 1, int(std::ceil(limit / step)));   // з нею (і всіма правіше) ряд стоїть у самому кінці
                const int c = std::clamp(int(std::lround(offset / step)), 0, last);
                if (std::fabs(limit - offset) <= std::fabs(c * step - offset)) return std::max(index, last);
                return c;
            }
            const int page = std::clamp(int(std::lround(offset / (pageCols * step))), std::max(0, pageOf(index) - 1),
                                        std::min(pageOf(count - 1), pageOf(index) + 1));   // за один свайп — щонайбільше сусідній екран
            return std::min(count - 1, page * perPage() + index % perPage());
        }
        const int lo = std::max(0, int(std::ceil((offset + top + 12 - first) / step)));
        const int hi = std::max(lo, int(std::floor((offset + bottom - 10 - first - step) / step)));
        const int r = std::clamp(index / columns, lo, hi);
        return std::min(count - 1, r * columns + index % columns);
    }
};

} // namespace ui
