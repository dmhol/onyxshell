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
        { "topo",     "Топографія", Topo, 0x0c1720, "" },
        { "oled",     "Чорний", Solid, 0x000000, "" },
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
// Свій фон у дусі дашборду Xbox: темне синьо-сіре тло, тонкі ізолінії (як на топографічній мапі), розсип крапок.
// Генерується один раз у текстуру 1280×720, у роботі процесор не навантажує.
static gfx::Image topo;

static float th01(int x, int y, int s) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(s) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
static float tnoise(float x, float y, int s) {
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = th01(xi, yi, s), b = th01(xi + 1, yi, s), c = th01(xi, yi + 1, s), d = th01(xi + 1, yi + 1, s);
    float t = a + (b - a) * fx, u = c + (d - c) * fx;
    return t + (u - t) * fy;
}
static float tfield(float x, float y) {
    return tnoise(x / 330.f, y / 330.f, 7) * .62f + tnoise(x / 150.f, y / 150.f, 11) * .28f + tnoise(x / 70.f, y / 70.f, 13) * .10f;
}

static void makeTopo() {
    if (topo) return;
    constexpr int W = 1280, H = 720;
    constexpr float LEVELS = 14.f;                           // скільки ізоліній на весь діапазон висот
    std::vector<uint8_t> px(size_t(W) * H * 4);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float v = tfield(float(x), float(y));
            float gx = tfield(x + 1.f, float(y)) - v, gy = tfield(float(x), y + 1.f) - v;
            float g = std::sqrt(gx * gx + gy * gy) * LEVELS + 1e-5f;
            float f = v * LEVELS - std::floor(v * LEVELS);
            float dpx = std::min(f, 1 - f) / g;               // відстань до найближчої ізолінії в пікселях
            float lineA = std::clamp(1.2f - dpx, 0.f, 1.f) * .30f;
            // тло: темний синьо-сірий з легким градієнтом і затемненням до країв
            float nx = (x - W / 2.f) / (W / 2.f), ny = (y - H / 2.f) / (H / 2.f);
            float vig = std::clamp(1.f - .35f * (nx * nx * .6f + ny * ny), .55f, 1.f);
            float br = (.92f + .08f * (1 - float(y) / H)) * vig;
            float r = 19 * br, gg = 33 * br, b = 45 * br;      // синьо-сіре тло, світліше за чорне
            r += (159 - r) * lineA; gg += (179 - gg) * lineA; b += (189 - b) * lineA;
            uint8_t* p = &px[(size_t(y) * W + x) * 4];
            p[0] = uint8_t(r); p[1] = uint8_t(gg); p[2] = uint8_t(b); p[3] = 255;
        }
    for (int i = 0; i < 260; i++) {                           // розсип дрібних крапок
        int cx = int(th01(i, 1, 99) * W), cy = int(th01(i, 2, 99) * H);
        float rad = .8f + th01(i, 3, 99) * 1.6f, a = .25f + th01(i, 4, 99) * .35f;
        for (int yy = int(cy - rad - 1); yy <= int(cy + rad + 1); yy++)
            for (int xx = int(cx - rad - 1); xx <= int(cx + rad + 1); xx++) {
                if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
                float d = std::sqrt(float((xx - cx) * (xx - cx) + (yy - cy) * (yy - cy)));
                float k = std::clamp(rad + .5f - d, 0.f, 1.f) * a;
                uint8_t* p = &px[(size_t(yy) * W + xx) * 4];
                p[0] = uint8_t(p[0] + (200 - p[0]) * k); p[1] = uint8_t(p[1] + (212 - p[1]) * k); p[2] = uint8_t(p[2] + (218 - p[2]) * k);
            }
    }
    topo = gfx::imageRGBA(W, H, px.data(), false);
}

// ---------------- вбудовані анімації ----------------
struct Star { float x, y, r, s, p; };
static std::vector<Star> stars;

static float frozenT = 0, lastT = 0;

void apply(const Option& o) {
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
        makeTopo();
        if (!topo) kind = Solid;
    } else if (kind == Stars && stars.empty()) {
        for (int i = 0; i < 150; i++)
            stars.push_back({ float(rand() % 1280), float(rand() % 720), (rand() % 100) / 70.f + .3f, (rand() % 100) / 16.f + 2, (rand() % 628) / 100.f });
    }
}

bool active() { return kind != Solid; }
bool dimmable() { return kind != Solid && kind != Topo; }   // «Топографія» вже темна — затемнення її не чіпає

void draw(float t, Color ground, Color accent, Color ink, bool paused) {
    video::paused = paused;
    // на паузі анімація завмирає, а не стрибає вперед після повернення
    if (paused) frozenT += 0; else frozenT += t - lastT;
    lastT = t;
    float a = frozenT;

    gfx::fillRect(0, 0, gfx::W, gfx::H, ground);
    switch (kind) {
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
    case Topo: gfx::imageCover(topo); break;
    case Image: gfx::imageCover(image); break;
    case Video: video::draw(1.f); break;
    default: break;
    }
}

void shutdown() {
    video::close();
    gfx::freeImage(image);
    gfx::freeImage(topo);
}

} // namespace bg
