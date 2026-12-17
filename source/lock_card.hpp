#pragma once
#include <switch.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Картка гри для екрана блокування onyxoverlay: меню готує її перед запуском гри, оверлей лише читає —
// розпаковувати обкладинку йому ні чим і ніде (пам'яті обмаль).
namespace lockcard {
#ifndef LOCK_CARD_PATH                                                       // ПК-перегляд оверлея підставляє свій файл
#define LOCK_CARD_PATH "sdmc:/config/onyxshell/cache/lock_game.bin"
#endif
constexpr const char* kPath = LOCK_CARD_PATH;
constexpr int S = 116;
struct Header { char magic[4]; u32 size; u64 title, key; char name[256]; };   // key розрізняє .nro: слот у них спільний

inline bool readHeader(FILE* f, Header& h) {
    if (fread(&h, 1, sizeof h, f) != sizeof h || memcmp(h.magic, "OLK1", 4) || h.size != S) return false;
    h.name[sizeof h.name - 1] = 0;
    return true;
}
inline bool isFor(u64 title, u64 key) {
    FILE* f = fopen(kPath, "rb");
    if (!f) return false;
    Header h; const bool ok = readHeader(f, h) && h.title == title && h.key == key;
    fclose(f);
    return ok;
}
// px — обкладинка RGBA w×h; зменшується усередненням
inline void write(u64 title, u64 key, const std::string& name, const u8* px, int w, int h) {
    Header hd{}; memcpy(hd.magic, "OLK1", 4); hd.size = S; hd.title = title; hd.key = key;
    size_t n = name.size() < sizeof hd.name - 1 ? name.size() : sizeof hd.name - 1;
    while (n < name.size() && n > 0 && (u8(name[n]) & 0xC0) == 0x80) n--;      // не різати символ UTF-8
    memcpy(hd.name, name.data(), n);
    std::vector<u8> out(size_t(S) * S * 4);
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            const int x0 = x * w / S, x1 = x0 + 1 > (x + 1) * w / S ? x0 + 1 : (x + 1) * w / S;
            const int y0 = y * h / S, y1 = y0 + 1 > (y + 1) * h / S ? y0 + 1 : (y + 1) * h / S;
            unsigned a[4] = {}, c = 0;
            for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++, c++) for (int k = 0; k < 4; k++) a[k] += px[(size_t(yy) * w + xx) * 4 + k];
            for (int k = 0; k < 4; k++) out[(size_t(y) * S + x) * 4 + k] = u8(a[k] / c);
        }
    if (FILE* f = fopen(kPath, "wb")) {
        fwrite(&hd, 1, sizeof hd, f); fwrite(out.data(), 1, out.size(), f);
        fclose(f);
    }
}
inline bool read(u64 title, std::string& name, u8* rgba) {                      // rgba — S×S×4
    FILE* f = fopen(kPath, "rb");
    if (!f) return false;
    Header h;
    const bool ok = readHeader(f, h) && h.title == title && fread(rgba, 1, size_t(S) * S * 4, f) == size_t(S) * S * 4;
    fclose(f);
    if (ok) name = h.name;
    return ok;
}
}
