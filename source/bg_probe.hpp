#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
// Свій фон ще до розпаковки: формат, розміри й скільки пам'яті він забере — лише із заголовка файла. Меню живе в HOME-процесі
// з невеликою купою, і картинка, що в неї не влазить, поклала б усю консоль. Формат — за вмістом, а не за назвою.
namespace bgprobe {

struct Info {
    enum Type { Unknown, Jpeg, Png, Bmp, Webp } type = Unknown;
    int w = 0, h = 0;
    bool animated = false;
    float extra = 0;         // байтів на піксель понад сам кадр: прогресивний JPEG тримає коефіцієнти, WebP — робочий буфер
    uint64_t bytes = 0;      // розмір файла
};

constexpr uint64_t BUDGET = 34ull << 20;                     // найбільше, що може забрати один фон
constexpr int SIDE_MAX = 8192;                               // довша сторона: текстура відеокарти й довгі вузькі смужки
constexpr int FULL_W = 1920, FULL_H = 1080;                  // більші картинки зменшуються до екрана

inline void fit(int w, int h, int tw, int th, int& nw, int& nh) {   // зменшити так, щоб покривало tw×th; менші — як є
    const float s = std::max(float(tw) / w, float(th) / h);
    nw = s >= 1.f ? w : std::max(1, int(w * s + .5f)); nh = s >= 1.f ? h : std::max(1, int(h * s + .5f));
}

inline bool probe(const char* path, Info& o) {
    o = {};
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t b[64] = {};
    const size_t n = fread(b, 1, sizeof b, f);
    fseek(f, 0, SEEK_END); const long end = ftell(f); o.bytes = end > 0 ? uint64_t(end) : 0;
    auto be16 = [](const uint8_t* p) { return p[0] << 8 | p[1]; };
    auto be32 = [](const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; };
    auto le24 = [](const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16; };
    auto le32 = [](const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; };
    int64_t w = 0, h = 0;
    if (n >= 24 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8) && !memcmp(b + 12, "IHDR", 4)) {
        o.type = Info::Png; w = be32(b + 16); h = be32(b + 20);
    } else if (n >= 26 && b[0] == 'B' && b[1] == 'M') {
        o.type = Info::Bmp; w = int32_t(le32(b + 18)); h = int32_t(le32(b + 22)); if (h < 0) h = -h;
    } else if (n >= 30 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) {
        o.type = Info::Webp; o.extra = 4;
        if (!memcmp(b + 12, "VP8X", 4)) { o.animated = b[20] & 2; w = le24(b + 24) + 1; h = le24(b + 27) + 1; }
        else if (!memcmp(b + 12, "VP8L", 4)) { const uint32_t v = le32(b + 21); w = (v & 0x3fff) + 1; h = (v >> 14 & 0x3fff) + 1; }
        else if (!memcmp(b + 12, "VP8 ", 4)) { w = (b[26] | b[27] << 8) & 0x3fff; h = (b[28] | b[29] << 8) & 0x3fff; }
    } else if (n >= 4 && b[0] == 0xff && b[1] == 0xd8) {     // JPEG: перебрати блоки до SOF
        o.type = Info::Jpeg;
        long at = 2;
        for (int guard = 0; guard < 512; guard++) {
            uint8_t s[24] = {};
            if (fseek(f, at, SEEK_SET) || fread(s, 1, 4, f) != 4 || s[0] != 0xff) break;
            if (s[1] == 0xff) { at++; continue; }            // заповнювач перед маркером
            if (s[1] == 0x01 || (s[1] >= 0xd0 && s[1] <= 0xd8)) { at += 2; continue; }
            const int len = be16(s + 2);
            if (len < 2 || s[1] == 0xd9 || s[1] == 0xda) break;
            if (s[1] >= 0xc0 && s[1] <= 0xcf && s[1] != 0xc4 && s[1] != 0xc8 && s[1] != 0xcc) {
                if (len < 11 || fread(s + 4, 1, 20, f) < 9) break;
                h = be16(s + 5); w = be16(s + 7);
                const int comps = std::min<int>(s[9], 4);
                if (s[1] != 0xc0 && s[1] != 0xc1) {          // прогресивний: усі коефіцієнти (по 2 байти) лежать у пам'яті разом
                    int sum = 0, hm = 1, vm = 1;
                    for (int c = 0; c < comps && 11 + c * 3 < 24; c++) { const int hv = s[11 + c * 3]; sum += (hv >> 4) * (hv & 15); hm = std::max(hm, hv >> 4); vm = std::max(vm, hv & 15); }
                    o.extra = 2.f * sum / (hm * vm);
                }
                break;
            }
            at += 2 + len;
        }
    }
    fclose(f);
    if (w <= 0 || h <= 0 || w > 1 << 24 || h > 1 << 24) return false;
    o.w = int(w); o.h = int(h);
    return true;
}

// Найбільше пам'яті під час розпаковки й зменшення до tw×th
inline uint64_t decodeBytes(const Info& i, int tw, int th) {
    int nw, nh; fit(i.w, i.h, tw, th, nw, nh);
    const uint64_t px = uint64_t(i.w) * i.h, out = uint64_t(nw) * nh * 4;
    if (i.animated) return i.bytes + px * 8 + out;           // декодер анімації тримає два полотна
    const uint64_t frame = px * (i.type == Info::Jpeg ? 3 : 4) + uint64_t(px * double(i.extra));
    return frame + out + (i.type == Info::Webp ? i.bytes : 0);
}
// Скільки тримає анімація, поки грає: файл, два полотна й готовий кадр
inline uint64_t playBytes(const Info& i) { return i.bytes + uint64_t(i.w) * i.h * 12; }

// Найбільше за весь час: розпакувати на екран і, якщо це анімація, грати
inline uint64_t peakBytes(const Info& i) { return std::max(decodeBytes(i, FULL_W, FULL_H), i.animated ? playBytes(i) : 0); }

inline bool allowed(const Info& i) {
    if (i.w <= 0 || i.h <= 0 || i.w > SIDE_MAX || i.h > SIDE_MAX) return false;
    return peakBytes(i) <= BUDGET;
}
}
