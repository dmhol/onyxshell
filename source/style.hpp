#pragma once
#include <cmath>
// Дизайн-код onyxshell і onyxoverlay: спільні розміри, щоб усе виглядало однаково.
//
// Радіуси кутів — лише чотири варіанти:
//   R_S    = 12  — елементи всередині: картки, рядки, кнопки-плитки, обкладинки ігор, значки в картках
//   R_M    = 20  — поверхні: панель керування, панель оверлея, обкладинка у вікні
//   R_L    = 28  — вікна (діалоги) поверх усього
//   pill(h)      — висота / 2: перемикачі, доріжки повзунків, кнопки-«пігулки», аватари, кола
// Рамка фокуса має радіус елемента + свій відступ і товщину FOCUS_W (однакова всюди).
// Дрібні піктограми (батарея, Joy-Con, хрестик) малюються своїми розмірами — це не поверхні.
// Текст головного екрана — три рівні: 22 — назва вибраної гри в одному ряду; 18 — вкладки, годинник, назва в сітці,
// написи порожньої вкладки; 15 — підказки, «Грає», «острів», L / R. Літери в кружечках кнопок (12–13) — це значки.
// Кольори — як у темній темі Switch 2: нейтральні сірі без градієнтів, однакові в оболонці й в оверлеї.
//   BG       — екран чи панель (налаштування, панель оверлея); ROW — рядок / картка на ньому, ROW_HI — натиснута кнопка
//   DIALOG   — вікно поверх усього; DIALOG_HI — натиснута кнопка у вікні; SEP / SEP_DIALOG — тонкі розділювачі
//   TRACK    — доріжка повзунка чи вимкнений перемикач; INK, INK2, INK3 — текст і значки (головне, другорядне, підказки)
namespace style {
constexpr unsigned C_BG = 0x282828, C_ROW = 0x383838, C_ROW_HI = 0x4a4a4a, C_DIALOG = 0x2f2f2f, C_DIALOG_HI = 0x3d3d3d;
constexpr unsigned C_SEP = 0x343434, C_SEP_DIALOG = 0x474747, C_TRACK = 0x5a5a5a;
constexpr unsigned C_INK = 0xf2f2f2, C_INK2 = 0xbdbdbd, C_INK3 = 0x8c8c8c, C_INK_DARK = 0x1c1c1c;
// Рядок статусу (годинник, Wi-Fi, відсоток, батарея) — однаковий у лаунчері, на екрані блокування й в оверлеї
constexpr unsigned C_BAT_LOW = 0xe5534b, C_BAT_CHARGE = 0x5ccf5a, C_ICON_DIM = 0x4a4743;
constexpr float R_S = 12, R_M = 20, R_L = 28;
constexpr float FOCUS_W = 4;
// Перелив рамки фокуса (як на Switch 2) з кольору акценту: основний градієнт між двома зсувами відтінку,
// світліший відблиск поверх під іншим кутом. Однаково в оболонці й оверлеї.
constexpr float SHIMMER_A0 = 35, SHIMMER_A1 = -10, SHIMMER_H0 = 85, SHIMMER_H1 = -40, SHIMMER_HV = 1.25f, SHIMMER_HA = .55f;
// Той самий колір 0xRRGGBB зі зсувом відтінку (градуси) і множником яскравості (значення HSV)
inline unsigned hueShift(unsigned hex, float deg, float val = 1.f) {
    float r = ((hex >> 16) & 255) / 255.f, g = ((hex >> 8) & 255) / 255.f, b = (hex & 255) / 255.f;
    const float mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b), d = mx - mn;
    float h = 0;
    if (d > 1e-5f) h = mx == r ? std::fmod((g - b) / d, 6.f) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
    h = std::fmod(h * 60 + deg + 720.f, 360.f);
    const float s = mx > 0 ? d / mx : 0, v = mx * val > 1 ? 1 : mx * val;
    const float C = v * s, X = C * (1 - std::fabs(std::fmod(h / 60, 2.f) - 1)), m = v - C;
    float rr = 0, gg = 0, bb = 0;
    if (h < 60) { rr = C; gg = X; } else if (h < 120) { rr = X; gg = C; } else if (h < 180) { gg = C; bb = X; }
    else if (h < 240) { gg = X; bb = C; } else if (h < 300) { rr = X; bb = C; } else { rr = C; bb = X; }
    auto q = [](float f) { return unsigned(f * 255 + .5f); };
    return (q(rr + m) << 16) | (q(gg + m) << 8) | q(bb + m);
}
constexpr float pill(float h) { return h / 2; }
}
