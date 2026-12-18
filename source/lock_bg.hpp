#pragma once
#include <switch.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Фон меню для екрана блокування onyxoverlay: один готовий кадр 1280×720. Пам'яті в оверлея обмаль (RGBA зайняв би 3,5 МБ),
// тому яскравість зберігаємо повною, а колір — у чверть роздільності: лінії чіткі, разом близько 1 МБ.
namespace lockbg {
#ifndef LOCK_BG_PATH                                         // ПК-перегляд оверлея підставляє свій файл
#define LOCK_BG_PATH "sdmc:/config/onyxshell/cache/lock_bg.bin"
#endif
constexpr int W = 1280, H = 720, Q = 4, CW = W / Q, CH = H / Q;
constexpr size_t SIZE = size_t(W) * H + 2 * size_t(CW) * CH;
struct Header { char magic[4]; char sig[92]; };              // sig — що намальовано (фон, затемнення, колір): не переписувати те саме

inline bool isFor(const std::string& sig) {
    FILE* f = fopen(LOCK_BG_PATH, "rb");
    if (!f) return false;
    Header h{}; const bool ok = fread(&h, 1, sizeof h, f) == sizeof h && !memcmp(h.magic, "OLB1", 4) && !strncmp(h.sig, sig.c_str(), sizeof h.sig - 1);
    fclose(f);
    return ok;
}
// px — RGBA W×H, рядки знизу вгору (як віддає gfx::endHidden)
inline void write(const std::string& sig, const u8* px) {
    std::vector<u8> out(SIZE);
    u8 *Y = out.data(), *U = Y + size_t(W) * H, *V = U + size_t(CW) * CH;
    auto c8 = [](int v) { return u8(std::clamp(v, 0, 255)); };
    for (int by = 0; by < CH; by++)
        for (int bx = 0; bx < CW; bx++) {
            int r = 0, g = 0, b = 0;
            for (int y = by * Q; y < (by + 1) * Q; y++) {
                const u8* s = px + (size_t(H - 1 - y) * W + bx * Q) * 4;
                for (int x = 0; x < Q; x++, s += 4) {
                    r += s[0]; g += s[1]; b += s[2];
                    Y[size_t(y) * W + bx * Q + x] = u8((77 * s[0] + 150 * s[1] + 29 * s[2] + 128) >> 8);
                }
            }
            U[by * CW + bx] = c8(128 + ((-43 * r - 85 * g + 128 * b) / (Q * Q) + 128) / 256);
            V[by * CW + bx] = c8(128 + ((128 * r - 107 * g - 21 * b) / (Q * Q) + 128) / 256);
        }
    Header h{}; memcpy(h.magic, "OLB1", 4); strncpy(h.sig, sig.c_str(), sizeof h.sig - 1);
    remove(LOCK_BG_PATH);
    if (FILE* f = fopen(LOCK_BG_PATH, "wb")) {
        const bool ok = fwrite(&h, 1, sizeof h, f) == sizeof h && fwrite(out.data(), 1, SIZE, f) == SIZE;
        fclose(f);
        if (!ok) remove(LOCK_BG_PATH);
    }
}
inline bool read(u8* data) {                                  // data — SIZE байтів
    FILE* f = fopen(LOCK_BG_PATH, "rb");
    if (!f) return false;
    Header h{};
    const bool ok = fread(&h, 1, sizeof h, f) == sizeof h && !memcmp(h.magic, "OLB1", 4) && fread(data, 1, SIZE, f) == SIZE;
    fclose(f);
    return ok;
}
inline void row(const u8* data, int y, u32* out) {            // рядок у RGB (старший байт — нуль)
    const u8 *Y = data + size_t(y) * W, *U = data + size_t(W) * H + size_t(y / Q) * CW, *V = U + size_t(CW) * CH;
    for (int bx = 0; bx < CW; bx++) {
        const int u = U[bx] - 128, v = V[bx] - 128, dr = (359 * v + 128) >> 8, dg = (-88 * u - 183 * v + 128) >> 8, db = (454 * u + 128) >> 8;
        for (int x = 0; x < Q; x++) {
            const int l = *Y++;
            *out++ = u32(std::clamp(l + dr, 0, 255)) | u32(std::clamp(l + dg, 0, 255)) << 8 | u32(std::clamp(l + db, 0, 255)) << 16;
        }
    }
}
}
