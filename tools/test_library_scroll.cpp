// Геометрія бібліотеки (source/library_scroll.hpp): g++ -std=c++20 tools/test_library_scroll.cpp -o /tmp/test_library_scroll && /tmp/test_library_scroll
// Гортання вбік: кожна картка екрана цілком видна, нічого не йде вниз за край; смужка сторінок рахує екрани.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include "../source/library_scroll.hpp"
using L = ui::LibraryScroll;

int main() {
    for (int nRows : { 1, 2, 3, 6 })
        for (int size = 0; size < 3; size++) {
            L::configure(true, nRows, size);
            assert((L::rows == 1) == (nRows == 1));       // один рядок малює drawLibRow, решту — екранами
            if (L::rows == 1) { for (int n = 0; n < 300; n++) { const L bar(n); assert(bar.pages() >= 1 && (bar.pages() > 1) == (bar.limit > 0)); } continue; }
            const float under = 36;                       // назва під вибраною плиткою: центр +24, шрифт 18
            for (int i = 0; i < 300; i++) {
                const float x = L::cellX(i) - L::pageX(i), y = L::cellY(i);
                assert(x > L::left - .5f && x + L::tile < L::right + .5f);
                assert(y >= L::barBottom + 14 && y + L::tile + under <= L::bottom + .5f);
                assert(L::at(L::colOf(i), L::rowOf(i)) == i);
                const L bar(i + 1);
                assert(bar.limit == L::pageX(i) && bar.pages() == L::pageOf(i) + 1);
                assert(std::fabs(bar.pageAt(L::pageX(i)) - L::pageOf(i)) < .01f);
                assert(bar.visibleIndex(i, bar.limit) == i);
            }
            printf("rows %d size %d: %d x %d, tile %.0f\n", nRows, size, L::pageCols, L::rows, L::tile);
        }
    puts("ok");
}
