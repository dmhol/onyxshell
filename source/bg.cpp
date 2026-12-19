#include "bg.hpp"
#include <thread>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <SDL_image.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include "i18n.hpp"

namespace bg {

static Kind kind = Solid;
static gfx::Image image;
static gfx::Image cover, coverOld;
static float coverFade = 1;
static bool coverFresh = false;

// ---------------- вибір ----------------
static bool hasExt(const std::string& n, std::initializer_list<const char*> exts) {
    std::string l = n;
    std::transform(l.begin(), l.end(), l.begin(), ::tolower);
    for (auto e : exts) { size_t k = strlen(e); if (l.size() > k && l.compare(l.size() - k, k, e) == 0) return true; }
    return false;
}

std::string albumFileName(const CapsAlbumFileDateTime& d) {
    char b[48];
    snprintf(b, sizeof b, "album-%04u%02u%02u-%02u%02u%02u-%u.jpg", d.year, d.month, d.day, d.hour, d.minute, d.second, d.id);
    return b;
}

// Імпортований знімок «album-20261217-140312-0.jpg» показується як «Знімок 17.12.2026, 14:03»; інші файли — без розширення
std::string displayName(const std::string& file) {
    unsigned y, mo, d, h, mi, s;
    if (sscanf(file.c_str(), "album-%4u%2u%2u-%2u%2u%2u", &y, &mo, &d, &h, &mi, &s) == 6) {
        char b[64]; snprintf(b, sizeof b, "%s %02u.%02u.%04u, %02u:%02u", T("Знімок"), d, mo, y, h, mi);
        return b;
    }
    const size_t dot = file.rfind('.');
    return dot == std::string::npos || dot == 0 ? file : file.substr(0, dot);
}

std::vector<Option> scan() {
    std::vector<Option> v = {
        // OLED: на чистому чорному пікселі вимкнені — зерна немає. Суцільні сірі фони прибрано:
        // темні й середні сірі на OLED-панелі виглядають «зернистими»
        { "topo",     "Топографія", Topo,     0x0c1720, "" },
        { "cover",    "Обкладинка гри", Cover, 0x000000, "" },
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
            files.push_back({ "file:" + n, displayName(n), k, 0x000000, std::string(kDir) + "/" + n });
        }
        closedir(d);
    }
    // знімки з Альбому — за часом, новіші першими; решта — за назвою
    std::sort(files.begin(), files.end(), [](auto& a, auto& b) {
        const bool sa = a.id.rfind("file:album-", 0) == 0, sb = b.id.rfind("file:album-", 0) == 0;
        if (sa != sb) return sa;
        return sa ? a.id > b.id : a.name < b.name;
    });
    v.insert(v.end(), files.begin(), files.end());
    return v;
}

// Файл фону цілком у пам'ять (не більше 96 МБ)
static std::vector<uint8_t> readFile(const std::string& path) {
    std::vector<uint8_t> file;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        if (n > 0 && n < (96l << 20)) { file.resize(size_t(n)); if (fread(file.data(), 1, file.size(), f) != file.size()) file.clear(); }
        fclose(f);
    }
    return file;
}

// ---------------- анімований WebP ----------------
namespace video {
    static std::thread th;
    static std::atomic<bool> stop{ false }, paused{ false };
    static std::mutex ctlMx; static std::condition_variable ctl;   // зміна stop / paused: потік спить, а не перепитує
    static std::mutex mx;
    static std::vector<uint8_t> rgba;
    static int w = 0, h = 0;
    static bool fresh = false, pixel = false;
    static gfx::Image img;

    // Анімований WebP: кадри декодуються по одному (WebPAnimDecoder), як раніше відео. Займає менше 1 МБ коду
    // замість ~35 МБ FFmpeg — ця пам'ять дістається Альбому та іншим системним вікнам.
    static void run(std::string path) {
        using clock = std::chrono::steady_clock;
        std::vector<uint8_t> file = readFile(path);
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
                    if (paused) {
                        const auto p0 = clock::now();
                        { std::unique_lock<std::mutex> lk(ctlMx); ctl.wait(lk, [] { return stop || !paused; }); }
                        const auto d = clock::now() - p0; start += d; due += d;
                    }
                    else std::this_thread::sleep_for(std::min<clock::duration>(due - clock::now(), std::chrono::milliseconds(20)));
                }
                std::lock_guard<std::mutex> lk(mx);
                w = cw; h = ch; pixel = isPixel;
                rgba.assign(buf, buf + size_t(cw) * ch * 4);
                fresh = true;
            }
            if (frames <= 1) {                                // звичайна (не анімована) картинка — декодувати раз і чекати
                std::unique_lock<std::mutex> lk(ctlMx); ctl.wait(lk, [] { return stop.load(); });
                break;
            }
            WebPAnimDecoderReset(dec);
        }
        WebPAnimDecoderDelete(dec);
    }

    static void setPaused(bool on) {                           // кличеться щокадру: будити лише на зміну
        if (paused == on) return;
        { std::lock_guard<std::mutex> lk(ctlMx); paused = on; }
        ctl.notify_all();
    }

    static void close() {
        { std::lock_guard<std::mutex> lk(ctlMx); stop = true; }
        ctl.notify_all();
        if (th.joinable()) th.join();
        stop = false;
        gfx::freeImage(img); fresh = false;
    }

    static void open(const std::string& path) {
        close();
        th = std::thread(run, path);
    }

    static bool draw(float alpha) {                            // false — першого кадру ще немає
        {
            std::lock_guard<std::mutex> lk(mx);
            if (fresh) {
                if (!img || img.w != w || img.h != h) { gfx::freeImage(img); img = gfx::imageRGBA(w, h, rgba.data(), pixel); }
                else gfx::updateImage(img, rgba.data());
                fresh = false;
            }
        }
        gfx::imageCover(img, alpha);
        return bool(img);
    }
}

// ---------------- топографія ----------------
// Малюється шейдером на відеокарті до NanoVG (gfx::drawTopo): ізолінії повільно перетікають, крапок небагато.

// ---------------- вбудовані анімації ----------------
struct Star { float x, y, r, s, p; };
static std::vector<Star> stars;

static float frozenT = 0, lastT = 0;
static void initStars();

// Останні фони-файли лишаються текстурами: L / R між вкладками не читає їх із SD щоразу (до 8 МБ кожен)
constexpr size_t KEEP = 3;
struct Kept { std::string id; gfx::Image img; };
static std::vector<Kept> kept;                               // найсвіжіший — перший
static std::string imageId;                                  // чия картинка зараз в image

static bool isKept(const std::string& id) { return std::any_of(kept.begin(), kept.end(), [&](const Kept& k) { return k.id == id; }); }
static gfx::Image takeKept(const std::string& id) {
    for (auto it = kept.begin(); it != kept.end(); ++it) if (it->id == id) { const gfx::Image img = it->img; kept.erase(it); return img; }
    return {};
}
static void keepImage(const std::string& next) {             // фон іде з екрана — у кеш; той самий файл перечитано — стара копія зайва
    if (image && !imageId.empty() && imageId != next && !isKept(imageId)) kept.insert(kept.begin(), { imageId, image });
    else gfx::freeImage(image);
    image = {}; imageId.clear();
    while (kept.size() > KEEP) { gfx::freeImage(kept.back().img); kept.pop_back(); }
}
void dropCache() { for (auto& k : kept) gfx::freeImage(k.img); kept.clear(); }
void graphicsReset() {
    kept.clear(); image = {}; imageId.clear(); cover = {}; coverOld = {}; coverFade = 1;
    { std::lock_guard<std::mutex> lk(video::mx); video::img = {}; video::fresh = !video::rgba.empty(); }   // кадр відео — заново на першому малюванні
}

static void start(const Option& o, const gfx::Image& ready) {
    gfx::setUnderlay(nullptr);
    video::close();
    keepImage(o.id);
    gfx::freeImage(cover); gfx::freeImage(coverOld); coverFade = 1;
    kind = o.kind;
    coverFresh = kind == Cover;
    image = ready;                                           // картинка; у WebP — перший кадр, поки потік не дасть свій
    if (image) imageId = o.id;
    if (kind == Image) {
        if (!image) kind = Solid;
    } else if (kind == Video) {
        video::open(o.path);
    } else if (kind == Topo) {
        gfx::setUnderlay([] { gfx::drawTopo(frozenT); });
    } else if (kind == Stars) {
        initStars();
    }
}

static bool isFile(const Option& o) { return o.kind == Image || o.kind == Video; }
// маленьке (піксель-арт) — масштабуємо «по пікселях»
static gfx::Image upload(int w, int h, const std::vector<uint8_t>& px) { return px.empty() ? gfx::Image{} : gfx::imageRGBA(w, h, px.data(), w <= 640); }
constexpr int FILE_W = 1920, FILE_H = 1080;                  // більші файли зменшуються: екран не більший за 1080p

void apply(const Option& o) {
    gfx::Image img = takeKept(o.id);
    if (!img && o.kind == Image) {
        int w = 0, h = 0; std::vector<uint8_t> px;
        filePixels(o, FILE_W, FILE_H, w, h, px);
        img = upload(w, h, px);
    }
    start(o, img);
}

namespace next {
    static std::thread th;
    static std::atomic<bool> busy{ false };
    static Option opt;
    static int w = 0, h = 0;
    static std::vector<uint8_t> px;
}

bool prepare(const Option& o) {
    if (next::busy) return false;
    if (next::th.joinable()) next::th.join();
    next::opt = o; next::w = next::h = 0; next::px.clear();
    if (isFile(o) && !isKept(o.id)) {
        next::busy = true;
        next::th = std::thread([] { filePixels(next::opt, FILE_W, FILE_H, next::w, next::h, next::px); next::busy = false; });
    }
    return true;
}
bool prepared() { return !next::busy; }
void applyPrepared() {
    if (next::th.joinable()) next::th.join();
    gfx::Image img = takeKept(next::opt.id);
    if (!img) img = upload(next::w, next::h, next::px);
    start(next::opt, img);
    next::px = {};
}

void pause() { video::setPaused(true); }
bool coverWanted() { return kind == Cover && coverFade >= 1; }
bool coverReset() { const bool r = coverFresh; coverFresh = false; return r; }
void setCover(const gfx::Image& img) { gfx::freeImage(coverOld); coverOld = cover; cover = img; coverFade = 0; }

bool active() { return kind != Solid; }
bool dimmable() { return kind != Solid && kind != Topo && kind != Contours; }   // «Топографія» й «Контури» вже темні — затемнення їх не чіпає

static void initStars() {
    if (!stars.empty()) return;
    for (int i = 0; i < 150; i++)
        stars.push_back({ float(rand() % 1280), float(rand() % 720), (rand() % 100) / 70.f + .3f, (rand() % 100) / 16.f + 2, (rand() % 628) / 100.f });
}

// Розмита обкладинка, що повільно «тече»: два збільшені шари тієї самої картинки пливуть і похитуються назустріч один одному,
// другий — догори дном і напівпрозорий, тож кольори весь час переливаються. Це лише дві вибірки з крихітної текстури на піксель.
// Запас масштабу перекриває найбільший зсув і нахил, тому країв картинки не видно.
static void coverFlow(const gfx::Image& img, float a, float alpha) {
    if (!img || alpha <= 0) return;
    auto layer = [&](float scale, float angle, float dx, float dy, float al) {
        NVGcontext* vg = gfx::vg;
        const float w = gfx::W * scale, h = gfx::H * scale;
        nvgSave(vg);
        nvgTranslate(vg, gfx::W / 2.f + dx, gfx::H / 2.f + dy);
        nvgRotate(vg, angle);
        gfx::image(img, -w / 2, -h / 2, w, h, 0, al);
        nvgRestore(vg);
    };
    layer(1.95f, .28f * std::sin(a * .12f), 270 * std::sin(a * .19f), 70 * std::cos(a * .23f), alpha);
    layer(2.2f, float(M_PI) + .28f * std::sin(a * .10f + 1), 320 * std::sin(a * .16f), 110 * std::sin(a * .21f + 2), alpha * .38f);
}

// Вбудовані анімації в координатах 1280×720 — і для екрана, і для мініатюр у виборі фону
static void drawKind(Kind kind, float a, Color accent, Color ink) {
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
    case Cover:
        if (!cover) {                                         // обкладинки ще немає (і для мініатюри у виборі фону) — м'яке світло акценту
            gfx::radial(420, 300, 620, withA(accent, .34f), false);
            gfx::radial(980, 470, 520, withA(accent, .20f), false);
            break;
        }
        if (coverFade < 1) coverFlow(coverOld, a, 1);
        coverFlow(cover, a, coverFade * coverFade * (3 - 2 * coverFade));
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
    default: break;
    }
}

static void paint(Color ground, Color accent, Color ink);

void draw(float t, Color ground, Color accent, Color ink, bool paused) {
    video::setPaused(paused);
    if (coverFade < 1) {
        coverFade = std::min(1.f, coverFade + std::max(0.f, t - lastT) / .35f);
        if (coverFade >= 1) gfx::freeImage(coverOld);
    }
    // на паузі анімація завмирає, а не стрибає вперед після повернення
    if (paused) frozenT += 0; else frozenT += t - lastT;
    lastT = t;
    paint(ground, accent, ink);
}

static void paint(Color ground, Color accent, Color ink) {
    if (kind != Contours && (kind != Topo || !gfx::topoAvailable())) gfx::fillRect(0, 0, gfx::W, gfx::H, ground);   // «Топографія» й «Контури» криють увесь екран самі
    if (kind == Image) gfx::imageCover(image);
    else if (kind == Video) {
        if (!video::draw(1.f)) gfx::imageCover(image);
    }
    else drawKind(kind, frozenT, accent, ink);
}

gfx::Image snapshot(int w, int h, Color ground, Color accent, Color ink, const std::function<void()>& over) {
    std::function<void()> under;
    if (kind == Topo) under = [] { gfx::drawTopoRaw(frozenT); };
    return gfx::renderThumb(w, h, under, [&] { paint(ground, accent, ink); over(); });
}

gfx::Image builtinThumb(const Option& o, int w, int h, Color accent, Color ink) {
    if (o.kind == Image || o.kind == Video) return {};
    if (o.kind == Stars) initStars();
    const float a = 14.f;                                    // мить анімації, на якій усе вже «розійшлося»
    std::function<void()> under;
    if (o.kind == Topo) under = [a] { gfx::drawTopoRaw(a); };
    return gfx::renderThumb(w, h, under, [&] {
        if (o.kind != Contours && o.kind != Topo) gfx::fillRect(0, 0, gfx::W, gfx::H, rgb(o.ground));
        drawKind(o.kind, a, accent, ink);
    });
}

// Зменшити RGBA так, щоб покривало tw×th (середнє по блоках — без «зерна»)
static void shrink(int& w, int& h, std::vector<uint8_t>& px, int tw, int th) {
    const float s = std::max(float(tw) / w, float(th) / h);
    if (s >= 1.f) return;
    const int nw = std::max(1, int(w * s + .5f)), nh = std::max(1, int(h * s + .5f));
    std::vector<uint8_t> out(size_t(nw) * nh * 4);
    for (int y = 0; y < nh; y++) {
        const int y0 = y * h / nh, y1 = std::max(y0 + 1, (y + 1) * h / nh);
        for (int x = 0; x < nw; x++) {
            const int x0 = x * w / nw, x1 = std::max(x0 + 1, (x + 1) * w / nw);
            unsigned acc[4] = {}, n = 0;
            for (int yy = y0; yy < y1; yy++) {
                const uint8_t* p = px.data() + (size_t(yy) * w + x0) * 4;
                for (int xx = x0; xx < x1; xx++, p += 4) { acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; acc[3] += p[3]; n++; }
            }
            uint8_t* o = &out[(size_t(y) * nw + x) * 4];
            for (int c = 0; c < 4; c++) o[c] = uint8_t(acc[c] / n);
        }
    }
    w = nw; h = nh; px.swap(out);
}

bool filePixels(const Option& o, int tw, int th, int& w, int& h, std::vector<uint8_t>& px) {
    w = h = 0; px.clear();
    if (o.kind == Video) {                                   // WebP: перший кадр (звичайний WebP — він же єдиний)
        const std::vector<uint8_t> file = readFile(o.path);
        if (file.empty()) return false;
        WebPData data{ file.data(), file.size() };
        WebPAnimDecoderOptions opt;
        if (!WebPAnimDecoderOptionsInit(&opt)) return false;
        opt.color_mode = MODE_RGBA;
        WebPAnimDecoder* dec = WebPAnimDecoderNew(&data, &opt);
        if (!dec) return false;
        WebPAnimInfo info; WebPAnimDecoderGetInfo(dec, &info);
        uint8_t* buf = nullptr; int ts = 0;
        if (WebPAnimDecoderGetNext(dec, &buf, &ts)) {
            w = int(info.canvas_width); h = int(info.canvas_height);
            px.assign(buf, buf + size_t(w) * h * 4);
        }
        WebPAnimDecoderDelete(dec);
    } else if (o.kind == Image) {
        SDL_Surface* src = IMG_Load(o.path.c_str());
        if (!src) return false;
        SDL_Surface* s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0);
        SDL_FreeSurface(src);
        if (!s) return false;
        w = s->w; h = s->h; px.resize(size_t(w) * h * 4);
        for (int y = 0; y < h; y++) memcpy(&px[size_t(y) * w * 4], (uint8_t*)s->pixels + y * s->pitch, size_t(w) * 4);
        SDL_FreeSurface(s);
    }
    if (px.empty()) return false;
    shrink(w, h, px, tw, th);
    return true;
}

} // namespace bg
