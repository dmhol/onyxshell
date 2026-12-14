#include "bg.hpp"
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <algorithm>
#include <cstdio>
#include <webp/decode.h>
#include <webp/demux.h>

namespace bg {

static Kind kind = Solid;
static gfx::Image image;

// ---------------- вибір ----------------
static bool hasExt(const std::string& n, std::initializer_list<const char*> exts) {
    std::string l = n;
    std::transform(l.begin(), l.end(), l.begin(), ::tolower);
    for (auto e : exts) { size_t k = strlen(e); if (l.size() > k && l.compare(l.size() - k, k, e) == 0) return true; }
    return false;
}

std::vector<Option> scan() {
    std::vector<Option> v = {
        // OLED: на чистому чорному пікселі вимкнені — зерна немає. Суцільні сірі фони прибрано:
        // темні й середні сірі на OLED-панелі виглядають «зернистими»
        { "topo",     "Топографія", Topo,     0x0c1720, "" },
        { "contours", "Контури",    Contours, 0x0b151d, "" },
        { "oled",     "Чорний",     Solid,    0x000000, "" },
        { "waves",    "Хвилі", Waves, 0x000000, "" },
        { "stars",    "Зорі",  Stars, 0x000000, "" },
        { "fog",      "Туман", Fog,   0x000000, "" },
    };
    std::vector<Option> files;
    if (DIR* d = opendir(kDir)) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            Kind k = hasExt(n, { ".png", ".jpg", ".jpeg", ".bmp" }) ? Image
                   : hasExt(n, { ".webp" }) ? Video : Solid;          // .webp — анімований (або звичайний) WebP
            if (k == Solid) continue;
            files.push_back({ "file:" + n, n, k, 0x000000, std::string(kDir) + "/" + n });
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a.name < b.name; });
    v.insert(v.end(), files.begin(), files.end());
    return v;
}

// ---------------- анімований WebP ----------------
namespace video {
    static std::thread th;
    static std::atomic<bool> stop{ false }, paused{ false };
    static std::mutex mx;
    static std::vector<uint8_t> rgba;
    static int w = 0, h = 0;
    static bool fresh = false, pixel = false;
    static gfx::Image img;

    // Анімований WebP: кадри декодуються по одному (WebPAnimDecoder), як раніше відео. Займає менше 1 МБ коду
    // замість ~35 МБ FFmpeg — ця пам'ять дістається Альбому та іншим системним вікнам.
    static void run(std::string path) {
        using clock = std::chrono::steady_clock;
        std::vector<uint8_t> file;
        if (FILE* f = fopen(path.c_str(), "rb")) {
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
            if (n > 0 && n < (96l << 20)) { file.resize(size_t(n)); if (fread(file.data(), 1, file.size(), f) != file.size()) file.clear(); }
            fclose(f);
        }
        if (file.empty()) return;
        WebPData data{ file.data(), file.size() };
        WebPAnimDecoderOptions opt;
        if (!WebPAnimDecoderOptionsInit(&opt)) return;
        opt.color_mode = MODE_RGBA;
        opt.use_threads = 1;
        WebPAnimDecoder* dec = WebPAnimDecoderNew(&data, &opt);
        if (!dec) return;
        WebPAnimInfo info;
        WebPAnimDecoderGetInfo(dec, &info);
        const int cw = int(info.canvas_width), ch = int(info.canvas_height);
        const bool isPixel = cw <= 640;                       // маленьке (піксель-арт) — масштабуємо «по пікселях»
        while (!stop) {                                       // петля анімації
            auto start = clock::now();
            int frames = 0;
            while (!stop && WebPAnimDecoderHasMoreFrames(dec)) {
                uint8_t* buf = nullptr; int ts = 0;
                if (!WebPAnimDecoderGetNext(dec, &buf, &ts)) break;
                frames++;
                auto due = start + std::chrono::milliseconds(ts);
                while (!stop && (paused || clock::now() < due)) {
                    if (paused) { auto p0 = clock::now(); std::this_thread::sleep_for(std::chrono::milliseconds(50)); start += clock::now() - p0; due += clock::now() - p0; }
                    else std::this_thread::sleep_for(std::min<clock::duration>(due - clock::now(), std::chrono::milliseconds(20)));
                }
                std::lock_guard<std::mutex> lk(mx);
                w = cw; h = ch; pixel = isPixel;
                rgba.assign(buf, buf + size_t(cw) * ch * 4);
                fresh = true;
            }
            if (frames <= 1) {                                // звичайна (не анімована) картинка — декодувати раз і чекати
                while (!stop) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                break;
            }
            WebPAnimDecoderReset(dec);
        }
        WebPAnimDecoderDelete(dec);
    }

    static void close() {
        stop = true;
        if (th.joinable()) th.join();
        stop = false;
        gfx::freeImage(img); fresh = false;
    }

    static void open(const std::string& path) {
        close();
        th = std::thread(run, path);
    }

    static void draw(float alpha) {
        {
            std::lock_guard<std::mutex> lk(mx);
            if (fresh) {
                if (!img || img.w != w || img.h != h) { gfx::freeImage(img); img = gfx::imageRGBA(w, h, rgba.data(), pixel); }
                else gfx::updateImage(img, rgba.data());
                fresh = false;
            }
        }
        gfx::imageCover(img, alpha);
    }
}

// ---------------- топографія ----------------
// Малюється шейдером на відеокарті до NanoVG (gfx::drawTopo): ізолінії повільно перетікають, крапок небагато.

// ---------------- вбудовані анімації ----------------
struct Star { float x, y, r, s, p; };
static std::vector<Star> stars;

static float frozenT = 0, lastT = 0;

void apply(const Option& o) {
    gfx::setUnderlay(nullptr);
    video::close();
    gfx::freeImage(image);
    kind = o.kind;
    if (kind == Image) {
        image = gfx::imageFromFile(o.path.c_str());
        if (image && image.w <= 640) { gfx::Image px = gfx::imageFromFile(o.path.c_str(), true); gfx::freeImage(image); image = px; }
        if (!image) kind = Solid;
    } else if (kind == Video) {
        video::open(o.path);
    } else if (kind == Topo) {
        gfx::setUnderlay([] { gfx::drawTopo(frozenT); });
    } else if (kind == Stars && stars.empty()) {
        for (int i = 0; i < 150; i++)
            stars.push_back({ float(rand() % 1280), float(rand() % 720), (rand() % 100) / 70.f + .3f, (rand() % 100) / 16.f + 2, (rand() % 628) / 100.f });
    }
}

bool active() { return kind != Solid; }
bool dimmable() { return kind != Solid && kind != Topo && kind != Contours; }   // «Топографія» й «Контури» вже темні — затемнення їх не чіпає

void draw(float t, Color ground, Color accent, Color ink, bool paused) {
    video::paused = paused;
    // на паузі анімація завмирає, а не стрибає вперед після повернення
    if (paused) frozenT += 0; else frozenT += t - lastT;
    lastT = t;
    float a = frozenT;

    if (kind != Contours && (kind != Topo || !gfx::topoAvailable())) gfx::fillRect(0, 0, gfx::W, gfx::H, ground);   // «Топографія» й «Контури» криють увесь екран самі
    switch (kind) {
    case Contours: {
        // Таблиця гармонік по X рахується один раз (81 точка), у кадрі — лише 42 тригонометрії замість 3402 і один спільний nvgStroke
        struct Basis { float s1[81], c1[81], s2[81], c2[81], s3[81], c3[81]; };
        static const Basis B = [] {
            Basis b{};
            for (int i = 0; i <= 80; i++) {
                const float x = i * 16.f;
                b.s1[i] = std::sin(x * .0045f); b.c1[i] = std::cos(x * .0045f);
                b.s2[i] = std::sin(x * .011f);  b.c2[i] = std::cos(x * .011f);
                b.s3[i] = std::sin(x * .023f);  b.c3[i] = std::cos(x * .023f);
            }
            return b;
        }();
        NVGcontext* vg = gfx::vg;
        NVGpaint bgp = nvgRadialGradient(vg, 640, 340, 60, 760, nvgRGBA(21, 38, 52, 255), nvgRGBA(11, 21, 29, 255));
        nvgBeginPath(vg); nvgRect(vg, 0, 0, gfx::W, gfx::H); nvgFillPaint(vg, bgp); nvgFill(vg);

        nvgBeginPath(vg);
        for (int k = 0; k < 14; k++) {
            const float baseY = -80.f + k * 68.f;
            const float p1 = k * .7f + a * .16f, p2 = -k * 1.15f - a * .11f, p3 = k * .4f + a * .2f;
            const float a1 = 58.f * std::cos(p1), b1 = 58.f * std::sin(p1);
            const float a2 = 28.f * std::cos(p2), b2 = -28.f * std::sin(p2);
            const float a3 = 11.f * std::cos(p3), b3 = 11.f * std::sin(p3);
            for (int i = 0; i <= 80; i++) {
                const float y = baseY + (B.s1[i] * a1 + B.c1[i] * b1) + (B.c2[i] * a2 + B.s2[i] * b2) + (B.s3[i] * a3 + B.c3[i] * b3);
                if (i == 0) nvgMoveTo(vg, 0.f, y); else nvgLineTo(vg, i * 16.f, y);
            }
        }
        nvgStrokeWidth(vg, 1.6f);
        nvgStrokeColor(vg, nvgRGBA(159, 179, 189, 41));
        nvgStroke(vg);
        break;
    }
    case Waves: {
        float pts[2 * 81];
        for (int k = 0; k < 7; k++) {
            for (int i = 0; i <= 80; i++) {
                float x = i * 16.f;
                pts[2 * i] = x;
                pts[2 * i + 1] = 200 + k * 55 + std::sin(x * .0035f + a * .25f + k * .9f) * 38 + std::sin(x * .009f - a * .4f + k) * 12;
            }
            gfx::polyline(pts, 81, k == 3 ? 2.5f : 1.5f, k == 3 ? withA(accent, .5f) : withA(ink, .07f + k * .012f));
        }
        break;
    }
    case Stars:
        for (auto& s : stars) {
            float y = std::fmod(s.y - a * s.s + 7200.f, 720.f), x = std::fmod(s.x + a * s.s * .3f, 1280.f);
            float al = .25f + .55f * (.5f + .5f * std::sin(a * 1.3f + s.p));
            gfx::fillCircle(x, y, s.r, withA(ink, al));
        }
        break;
    case Fog: {
        struct B { Color c; float al, fx, fy; } blobs[4] = {
            { accent, .22f, .13f, .17f }, { rgb(0xc0704f), .16f, .09f, .11f }, { ink, .07f, .07f, .05f }, { rgb(0x4fc7b0), .12f, .11f, .08f } };
        for (int k = 0; k < 4; k++) {
            float x = 640 + std::sin(a * blobs[k].fx + k * 2) * 420, y = 360 + std::cos(a * blobs[k].fy + k) * 220;
            gfx::radial(x, y, 420, withA(blobs[k].c, blobs[k].al), true);
        }
        break;
    }
    case Image: gfx::imageCover(image); break;
    case Video: video::draw(1.f); break;
    default: break;
    }
}

// після gfx::suspend() картинки недійсні — просто забуваємо їх (контекст, що їх мав, уже знищено)
void dropGpu() { image = {}; video::img = {}; }

void shutdown() {
    video::close();
    gfx::freeImage(image);
}

} // namespace bg
