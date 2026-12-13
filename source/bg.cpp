#include "bg.hpp"
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <algorithm>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}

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
            Kind k = hasExt(n, { ".png", ".jpg", ".jpeg", ".webp", ".bmp" }) ? Image
                   : hasExt(n, { ".gif", ".mp4", ".webm", ".mkv", ".mov", ".m4v" }) ? Video : Solid;
            if (k == Solid) continue;
            files.push_back({ "file:" + n, n, k, 0x000000, std::string(kDir) + "/" + n });
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a.name < b.name; });
    v.insert(v.end(), files.begin(), files.end());
    return v;
}

// ---------------- відео / GIF через ffmpeg ----------------
namespace video {
    static std::thread th;
    static std::atomic<bool> stop{ false }, paused{ false };
    static std::mutex mx;
    static std::vector<uint8_t> rgba;
    static int w = 0, h = 0;
    static bool fresh = false, pixel = false;
    static gfx::Image img;

    static void run(std::string path) {
        using clock = std::chrono::steady_clock;
        while (!stop) {                                   // зовнішній цикл = петля відео (відкриваємо файл заново)
            AVFormatContext* fmt = nullptr;
            if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return;
            if (avformat_find_stream_info(fmt, nullptr) < 0) { avformat_close_input(&fmt); return; }
            const AVCodec* dec = nullptr;
            int si = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
            if (si < 0 || !dec) { avformat_close_input(&fmt); return; }
            AVCodecContext* cc = avcodec_alloc_context3(dec);
            avcodec_parameters_to_context(cc, fmt->streams[si]->codecpar);
            cc->thread_count = 3;
            if (avcodec_open2(cc, dec, nullptr) < 0) { avcodec_free_context(&cc); avformat_close_input(&fmt); return; }

            // не більше 1280×720; маленьке (піксель-арт) лишаємо як є і масштабуємо «по пікселях» уже на екрані
            int ow = cc->width, oh = cc->height;
            if (ow > 1280 || oh > 720) { float s = std::min(1280.f / ow, 720.f / oh); ow = int(ow * s); oh = int(oh * s); }
            ow = std::max(2, ow); oh = std::max(2, oh);
            if (ow <= 0 || oh <= 0) { avcodec_free_context(&cc); avformat_close_input(&fmt); return; }
            bool isPixel = cc->width <= 640;

            SwsContext* sws = nullptr;
            AVPixelFormat swsFmt = AV_PIX_FMT_NONE;
            AVPacket* pkt = av_packet_alloc();
            AVFrame* fr = av_frame_alloc();
            AVFrame* out = av_frame_alloc();
            out->format = AV_PIX_FMT_RGBA; out->width = ow; out->height = oh;
            av_frame_get_buffer(out, 32);
            double tb = av_q2d(fmt->streams[si]->time_base), first = -1;
            auto start = clock::now();

            while (!stop && av_read_frame(fmt, pkt) >= 0) {
                if (pkt->stream_index == si && avcodec_send_packet(cc, pkt) >= 0) {
                    while (!stop && avcodec_receive_frame(cc, fr) >= 0) {
                        if (!sws || swsFmt != AVPixelFormat(fr->format)) {
                            sws_freeContext(sws);
                            swsFmt = AVPixelFormat(fr->format);
                            sws = sws_getContext(fr->width, fr->height, swsFmt, ow, oh, AV_PIX_FMT_RGBA,
                                                 isPixel ? SWS_POINT : SWS_BILINEAR, nullptr, nullptr, nullptr);
                        }
                        if (!sws) continue;
                        sws_scale(sws, fr->data, fr->linesize, 0, fr->height, out->data, out->linesize);

                        double pts = fr->best_effort_timestamp == AV_NOPTS_VALUE ? 0 : fr->best_effort_timestamp * tb;
                        if (first < 0) first = pts;
                        auto due = start + std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(pts - first));
                        while (!stop && (paused || clock::now() < due)) {
                            if (paused) { auto p0 = clock::now(); std::this_thread::sleep_for(std::chrono::milliseconds(50)); start += clock::now() - p0; due += clock::now() - p0; }
                            else std::this_thread::sleep_for(std::min<clock::duration>(due - clock::now(), std::chrono::milliseconds(20)));
                        }
                        std::lock_guard<std::mutex> lk(mx);
                        w = ow; h = oh; pixel = isPixel;
                        rgba.resize(size_t(ow) * oh * 4);
                        for (int y = 0; y < oh; y++) memcpy(&rgba[size_t(y) * ow * 4], out->data[0] + size_t(y) * out->linesize[0], size_t(ow) * 4);
                        fresh = true;
                    }
                }
                av_packet_unref(pkt);
            }
            sws_freeContext(sws);
            av_frame_free(&out); av_frame_free(&fr); av_packet_free(&pkt);
            avcodec_free_context(&cc);
            avformat_close_input(&fmt);
        }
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
    } else if (kind == Stars && stars.empty()) {
        for (int i = 0; i < 150; i++)
            stars.push_back({ float(rand() % 1280), float(rand() % 720), (rand() % 100) / 70.f + .3f, (rand() % 100) / 16.f + 2, (rand() % 628) / 100.f });
    }
}

bool active() { return kind != Solid; }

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
    case Image: gfx::imageCover(image); break;
    case Video: video::draw(1.f); break;
    default: break;
    }
}

void shutdown() {
    video::close();
    gfx::freeImage(image);
}

} // namespace bg
