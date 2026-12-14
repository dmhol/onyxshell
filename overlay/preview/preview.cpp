// Перегляд onyxoverlay на ПК: той самий код (source/main.cpp, source/gfx.cpp) з заглушками системних функцій (host/switch.h).
// Кадри пишуться в out/*.rgba (сирі RGBA 520×720); preview.py кладе їх на фон гри й зберігає PNG.
// Збирати: python preview/preview.py (викликає компілятор Visual Studio).
#include "host/switch.h"
#include <string>

inline void* framebufferBegin(Framebuffer* fb, u32* stride) {
    static u8 aux[1280 * 720 * 4];
    if (fb && fb->w != 1280) { *stride = fb->w * 4; return aux; }
    *stride = getenv("ONYX_FALLBACK") ? 1280 * 2 : 1280 * 4;
    return host::fb;
}

#define main overlay_main
#include "../source/gfx.cpp"
#include "../source/main.cpp"
#include "../source/splash.cpp"
#undef main

extern "C" { u64 __nx_vi_layer_id = 0; char* fake_heap_start = nullptr; char* fake_heap_end = nullptr; }

// Шар на консолі блочно-лінійний (так само пише gfx.cpp): розгортаємо в звичайні рядки перед збереженням.
static void unswizzle(u32 bpp) {
    const u32 stride = 1280 * bpp, wb = stride >> 6;
    static u8 lin[1280 * 720 * 4];
    for (u32 y = 0; y < 720; y++)
        for (u32 x = 0; x < stride; x += 16) {
            const u32 gob = ((y >> 7) * wb + (x >> 6)) * 16 + ((y >> 3) & 15);
            const u32 xi = x & 63, yi = y & 7;
            const u32 off = ((xi >> 5) << 8) | ((yi >> 1) << 6) | (((xi >> 4) & 1) << 5) | ((yi & 1) << 4);
            memcpy(lin + y * stride + x, host::fb + gob * 512 + off, 16);
        }
    memcpy(host::fb, lin, size_t(stride) * 720);
}

static void dump(const char* name) {
    unswizzle(getenv("ONYX_FALLBACK") ? 2 : 4);
    std::string p = std::string("out/") + name + ".rgba";
    if (getenv("ONYX_FALLBACK")) {                                         // запасний шлях: кадр 1280×720 RGBA4444
        p = std::string("out/fb_") + name + ".rgba4444";
        if (FILE* f = fopen(p.c_str(), "wb")) { fwrite(host::fb, 1, size_t(1280) * 720 * 2, f); fclose(f); }
        return;
    }
    if (FILE* f = fopen(p.c_str(), "wb")) { fwrite(host::fb, 1, size_t(1280) * 720 * 4, f); fclose(f); }
}
// кілька «кадрів» по 16 мс — пружини доходять до кінця
static void settle(void (*frame)(float), int n = 120) { for (int i = 0; i < n; i++) { host::extraNs += 16'000'000ULL; frame(.016f); } }
static void press(u64 k) { host::fakeDown = k; handleButtons(k); }

int main(int argc, char** argv) {
    if (argc > 1) if (FILE* f = fopen(argv[1], "rb")) {                       // обкладинка гри — будь-який JPEG
        fseek(f, 0, SEEK_END); host::iconSize = size_t(ftell(f)); fseek(f, 0, SEEK_SET);
        host::iconJpg = (unsigned char*)malloc(host::iconSize); fread(host::iconJpg, 1, host::iconSize, f); fclose(f);
    }
    __appInit();                                                             // служби (заглушки) — як на консолі
    if (!gfx::init()) { fprintf(stderr, "gfx init failed\n"); return 1; }
    printf("gfx: %s%s\n", gfx::g_why, gfx::g_fullLayer ? " (applet layer)" : "");
    ACCENT = rgb(0x6b9bff);
    auto open = [] { ui = Ui{}; ui.slide = { 1, 0 }; ui.game = gameInfo(); refresh();
                     ui.notifs = { { "2 хв", "Знімок збережено" }, { "14 хв", "Контролер під'єднано" }, { "1 год", "Оновлення завантажено" } };
                     for (int i = 0; i < TILES; i++) ui.tileFill[i] = tileOn(i) ? 1.f : 0.f; ui.autoFill = ui.autoB; ui.brightShown = ui.bright; ui.volShown = ui.vol; };

    gfx::setLayerX(LX);                                                      // як show() в оверлеї
    open(); settle([](float dt) { draw(dt); }); dump("1_quick");
    press(HidNpadButton_AnyRight); settle([](float dt) { draw(dt); }); dump("2_focus_close");
    press(HidNpadButton_A); settle([](float dt) { draw(dt); }); dump("3_confirm");
    press(HidNpadButton_B);
    press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown);
    settle([](float dt) { draw(dt); }); dump("4_brightness_focus");
    press(HidNpadButton_R); settle([](float dt) { draw(dt); }); dump("5_notifications");
    press(HidNpadButton_AnyLeft); press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown);
    settle([](float dt) { draw(dt); }); dump("6_rail_power");
    host::hasGame = false; open(); settle([](float dt) { draw(dt); }); dump("7_no_game");
    ui.power = true; ui.prow = 0; ui.ringInit = false; settle([](float dt) { drawPower(dt); }); dump("8_power");
    gfx::setLayerX((1280 - gfx::W) / 2.f);                                   // як osd() в оверлеї
    vui = {}; vui.on = true; vui.kind = 0; vui.level = 7; vui.max = 15; vui.slide = { 1, 0 }; vui.shown = 7 / 15.f;
    settle([](float dt) { drawOsd(dt); }); dump("9_volume");
    vui.kind = 1; vui.icon = 0; vui.text = "Знімок збережено"; settle([](float dt) { drawOsd(dt); }); dump("10_toast");
    host::hasGame = true;
    gfx::setLayerX((1280 - gfx::W) / 2.f);                                   // як повідомлення 55 в оверлеї
    gfx::clearShown();
    lui = {}; lui.on = true; lui.t0 = armGetSystemTick(); lui.fade = { 0, 0 };
    settle([](float dt) { drawLaunch(dt); }, 40); dump("11_launch");
    printf("ok\n");
    return 0;
}
