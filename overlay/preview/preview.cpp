// Перегляд onyxoverlay на ПК: той самий код (source/main.cpp, source/gfx.cpp) з заглушками системних функцій (host/switch.h).
// Кадри пишуться в out/*.rgba (сирі RGBA 520×720); preview.py кладе їх на фон гри й зберігає PNG.
// Збирати: python preview/preview.py (викликає компілятор Visual Studio).
#include "host/switch.h"
#include <string>
#include <chrono>

inline void* framebufferBegin(Framebuffer* fb, u32* stride) {
    static u8 aux[1280 * 720 * 4];
    if (fb && fb->w != 1280) { *stride = fb->w * 4; return aux; }
    *stride = getenv("ONYX_FALLBACK") ? 1280 * 2 : 1280 * 4;
    return host::fb;
}

#define main overlay_main
#include "../source/gfx.cpp"
#include "../source/main.cpp"
#undef main

extern "C" { u64 __nx_vi_layer_id = 0; char* fake_heap_start = nullptr; char* fake_heap_end = nullptr; }

// Шар на консолі блочно-лінійний (так само пише gfx.cpp): розгортаємо в звичайні рядки перед збереженням.
// Повертає розгорнуту копію кадру (сам буфер не чіпає: оверлей дописує в нього лише смугу панелі)
static const u8* unswizzle(u32 bpp) {
    const u32 stride = 1280 * bpp, wb = stride >> 6;
    static u8 lin[1280 * 720 * 4];
    for (u32 y = 0; y < 720; y++)
        for (u32 x = 0; x < stride; x += 16) {
            const u32 gob = ((y >> 7) * wb + (x >> 6)) * 16 + ((y >> 3) & 15);
            const u32 xi = x & 63, yi = y & 7;
            const u32 off = ((xi >> 5) << 8) | ((yi >> 1) << 6) | (((xi >> 4) & 1) << 5) | ((yi & 1) << 4);
            memcpy(lin + y * stride + x, host::fb + gob * 512 + off, 16);
        }
    return lin;
}

static void dump(const char* name) {
    const u8* lin = unswizzle(getenv("ONYX_FALLBACK") ? 2 : 4);
    std::string p = std::string("out/") + name + ".rgba";
    if (getenv("ONYX_FALLBACK")) {                                         // запасний шлях: кадр 1280×720 RGBA4444
        p = std::string("out/fb_") + name + ".rgba4444";
        if (FILE* f = fopen(p.c_str(), "wb")) { fwrite(lin, 1, size_t(1280) * 720 * 2, f); fclose(f); }
        return;
    }
    if (FILE* f = fopen(p.c_str(), "wb")) { fwrite(lin, 1, size_t(1280) * 720 * 4, f); fclose(f); }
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
    auto open = [] { ui = Ui{}; ui.slide = { 1, 0 }; refresh();
                     ui.autoFill = ui.autoB; ui.planeFill = ui.plane; ui.brightShown = ui.bright; ui.volShown = ui.vol; };

    gfx::setLayerX(LX);                                                      // як show() в оверлеї
    open(); settle([](float dt) { draw(dt); }); dump("1_quick");
    if (getenv("ONYX_BENCH")) {                                              // заміри: скільки займає кадр і з чого він складається
        auto ms = [](auto f) { auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 200; i++) f(); return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 200; };
        const double full = ms([] { draw(.016f); });
        const double out = ms([] { gfx::end(); });
        const double clr = ms([] { gfx::begin(); });
        printf("bench: draw() %.3f ms, of which end() %.3f ms, begin() %.3f ms, drawing %.3f ms\n", full, out, clr, full - out - clr);
        vui = {}; vui.on = true; vui.kind = 0; vui.level = 7; vui.max = 15; vui.slide = { 1, 0 }; vui.shown = 7 / 15.f;
        gfx::setLayerX((1280 - gfx::W) / 2.f);
        const double osdMs = ms([] { drawOsd(.016f); });
        static u8 movie[270 * 80 * 4]; for (auto& b : movie) b = 200;
        const double spl = ms([] { gfx::splashFrame(1.f, nullptr, 0, 0, 0, 0, 0, movie, 270, 80, 982, 626, 1.f); });
        printf("bench: osd %.3f ms, splash frame %.3f ms\n", osdMs, spl);
        gfx::setLayerX(LX);
    }
    press(HidNpadButton_AnyRight); settle([](float dt) { draw(dt); }); dump("2_focus_tile");
    press(HidNpadButton_AnyLeft);
    press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown); press(HidNpadButton_AnyDown);
    settle([](float dt) { draw(dt); }); dump("4_brightness_focus");
    press(HidNpadButton_AnyDown); press(HidNpadButton_AnyRight);
    settle([](float dt) { draw(dt); }); dump("6_power_button");
    ui.power = true; ui.prow = 0; ui.ringInit = false; settle([](float dt) { drawPower(dt); }); dump("8_power");
    gfx::setLayerX((1280 - gfx::W) / 2.f);                                   // як osd() в оверлеї
    vui = {}; vui.on = true; vui.kind = 0; vui.level = 7; vui.max = 15; vui.slide = { 1, 0 }; vui.shown = 7 / 15.f;
    settle([](float dt) { drawOsd(dt); }); dump("9_volume");
    vui.kind = 1; vui.icon = 0; vui.text = "Знімок збережено"; settle([](float dt) { drawOsd(dt); }); dump("10_toast");
    gfx::setLayerX((1280 - gfx::W) / 2.f);                                   // як повідомлення 55 в оверлеї
    gfx::clearShown();
    lui = {}; lui.on = true; lui.t0 = armGetSystemTick(); lui.fade = { 0, 0 };
    settle([](float dt) { drawLaunch(dt); }, 3); dump("11_launch_a_apart");          // ~0,05 с: половинки розсунуті
    settle([](float dt) { drawLaunch(dt); }, 37); dump("11_launch_b_snap");          // ~0,64 с: клацнули
    settle([](float dt) { drawLaunch(dt); }, 188); dump("11_launch_c_part");         // ~3,65 с: розходяться перед наступним «клац»
    gfx::setLayerX(LX);                                                      // стани батареї в рядку статусу
    host::pct = 9;   open(); settle([](float dt) { draw(dt); }, 20); dump("12_battery_low");
    host::pct = 64; host::charger = true; open(); settle([](float dt) { draw(dt); }, 20); dump("13_battery_charging");
    host::pct = 100; open(); settle([](float dt) { draw(dt); }, 20); dump("14_battery_full");
    printf("ok\n");
    return 0;
}
