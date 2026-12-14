#include "splash.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <algorithm>
#include <atomic>
#ifdef _WIN32
#include <direct.h>
inline void makeDir(const char* p) { _mkdir(p); }
#else
#include <sys/stat.h>
inline void makeDir(const char* p) { mkdir(p, 0777); }
#endif
#define STBI_NO_STDIO
#include "stb_image.h"            // реалізація — у main.cpp

void olog(const char* fmt, ...);

namespace splash {

namespace {

constexpr size_t kFileMax = 1 << 20;            // більшого файлу в розділі логотипів не буває (GIF — сотні КБ)
constexpr size_t kPoolInit = 256 << 10;         // початковий буфер латок GIF (росте через realloc за потреби)
constexpr size_t kPoolMax = 4 << 20;            // стеля на пікселі латок GIF; більше — анімацію не показуємо
constexpr int kGifMaxW = 640, kGifMaxH = 360;   // стандартна анімація 256×80; обмежуємо, щоб не вибити статичну купу
constexpr int kFramesMax = 600;
const char* kCacheDir = "sdmc:/config/onyxshell/logos";

u32 msSince(u64 t) { return u32(armTicksToNs(armGetSystemTick() - t) / 1000000ULL); }

// ---------- файли ----------
struct Blob { u8* d = nullptr; size_t n = 0; void free() { ::free(d); d = nullptr; n = 0; } };

// ns, IApplicationManagerInterface 40 GetApplicationLogoData(app, path) — так само файли бере стандартний оверлей.
Blob fetch(u64 app, const char* name) {
    Blob b;
    u8* buf = (u8*)malloc(kFileMax);
    if (!buf) { olog("splash: no memory for %s", name); return b; }
    s64 size = 0;
    char path[0x301] = {};
    strncpy(path, name, sizeof path - 1);
    ::Result rc = nsInitialize();
    if (R_SUCCEEDED(rc)) {
        Service am{};
        rc = nsGetApplicationManagerInterface(&am);
        if (R_SUCCEEDED(rc)) {
            rc = serviceDispatchInOut(&am, 40, app, size,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out, SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
                .buffers = { { buf, kFileMax }, { path, sizeof path } });
            serviceClose(&am);
        }
        nsExit();
    }
    if (R_SUCCEEDED(rc) && size > 0 && size_t(size) <= kFileMax) {
        u8* p = (u8*)realloc(buf, size_t(size));
        b.d = p ? p : buf;
        b.n = size_t(size);
    } else {
        free(buf);
        olog("splash: %s for %016lX: 0x%X, %ld bytes", name, (unsigned long)app, rc, (long)size);
    }
    return b;
}

void cachePath(char* out, size_t n, u64 app, const char* ext) { snprintf(out, n, "%s/%016lX.%s", kCacheDir, (unsigned long)app, ext); }

Blob cacheRead(u64 app, const char* ext) {
    Blob b;
    char p[96]; cachePath(p, sizeof p, app, ext);
    FILE* f = fopen(p, "rb");
    if (!f) return b;
    fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n > 0 && size_t(n) <= kFileMax && (b.d = (u8*)malloc(size_t(n)))) {
        if (fread(b.d, 1, size_t(n), f) == size_t(n)) b.n = size_t(n); else b.free();
    }
    fclose(f);
    return b;
}

void cacheWrite(u64 app, const char* ext, const Blob& b) {
    if (!b.n) return;
    makeDir(kCacheDir);
    char p[96], tmp[100]; cachePath(p, sizeof p, app, ext); snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    const bool ok = fwrite(b.d, 1, b.n, f) == b.n;
    fclose(f);
    if (ok) { remove(p); rename(tmp, p); } else remove(tmp);
}

Blob load(u64 app, const char* name, const char* ext, bool& cached, u32& ms) {
    const u64 t = armGetSystemTick();
    Blob b = cacheRead(app, ext);
    cached = b.n > 0;
    if (!cached) {
        char pNone[96]; cachePath(pNone, sizeof pNone, app, "none");
        if (FILE* nf = fopen(pNone, "rb")) { fclose(nf); cached = true; }
        else { b = fetch(app, name); cacheWrite(app, ext, b); }
    }
    ms = msSince(t);
    return b;
}

// NACP LogoType (0 LicensedByNintendo, 1 DistributedByNintendo, 2 Nintendo). Кешуємо 1 байт у .tag.
u8 loadLogoType(u64 app) {
    Blob tag = cacheRead(app, "tag");
    if (tag.n >= 1) { const u8 v = tag.d[0]; tag.free(); return v; }
    tag.free();
    u8 v = 2;
    if (NsApplicationControlData* d = (NsApplicationControlData*)malloc(sizeof(NsApplicationControlData))) {
        u64 sz = 0;
        if (R_SUCCEEDED(nsInitialize())) {
            if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, app, d, sizeof(*d), &sz)) && sz >= sizeof(NacpStruct)) {
                v = *((const u8*)&d->nacp + 0x30F0);             // NacpStruct::logo_type за зміщенням 0x30F0
                Blob b{ &v, 1 }; cacheWrite(app, "tag", b);
            }
            nsExit();
        }
        free(d);
    }
    return v;
}

// Перевід пікселя над чорним тлом у пряму прозорість: чорний фон StartupMovie.gif стає прозорим (alpha=0),
// тож під час плавної появи/зникнення поверх напівпрозорого backdrop не темніє прямокутник 256×80, а кольори на чорному точні.
inline void keyOverBlack(const u8* s, u8* d) {
    const u32 a = s[3];
    if (!a) { d[0] = d[1] = d[2] = d[3] = 0; return; }
    const u32 m = std::max({ u32(s[0]), u32(s[1]), u32(s[2]) });
    if (!m) { d[0] = d[1] = d[2] = d[3] = 0; return; }
    d[0] = u8(std::min<u32>(255, (s[0] * 255 + m / 2) / m));
    d[1] = u8(std::min<u32>(255, (s[1] * 255 + m / 2) / m));
    d[2] = u8(std::min<u32>(255, (s[2] * 255 + m / 2) / m));
    d[3] = u8((a * m + 127) / 255);
}

// ---------- GIF: власний розбір (у stb 2.10 рекурсивний LZW і плутанина з попередніми кадрами) ----------
struct Gif {
    const u8* p; const u8* e;
    bool ok = true;
    u8 get() { if (p >= e) { ok = false; return 0; } return *p++; }
    u16 get16() { const u8 a = get(); return u16(a | (get() << 8)); }
    void skip(size_t n) { if (size_t(e - p) < n) { ok = false; p = e; } else p += n; }
    void skipBlocks() { for (u8 n; ok && (n = get());) skip(n); }
};

// LZW одного кадру: дані підблоків уже зібрано підряд. Повертає false на зіпсованих даних.
bool lzw(const u8* d, size_t n, int mcs, u8* out, size_t cnt, u16* prefix, u8* suffix, u8* stack) {
    if (mcs < 1 || mcs > 11) return false;
    const int clear = 1 << mcs, eoi = clear + 1;
    for (int c = 0; c < clear; c++) { prefix[c] = 0xFFFF; suffix[c] = u8(c); }
    int size = mcs + 1, next = clear + 2, old = -1;
    u8 first = 0;
    u32 bits = 0; int nb = 0; size_t i = 0, o = 0;
    while (o < cnt) {
        while (nb < size) { if (i >= n) goto done; bits |= u32(d[i++]) << nb; nb += 8; }
        {
            const int code = int(bits & ((1u << size) - 1)); bits >>= size; nb -= size;
            if (code == clear) { size = mcs + 1; next = clear + 2; old = -1; continue; }
            if (code == eoi) break;
            if (old < 0) {
                if (code >= clear) return false;
                out[o++] = u8(code); first = u8(code); old = code;
                continue;
            }
            if (code > next || (code == next && next >= 4096)) return false;
            int sp = 0, c = code;
            if (code == next) { stack[sp++] = first; c = old; }
            while (c >= clear) { if (sp >= 4096) return false; stack[sp++] = suffix[c]; c = prefix[c]; }
            first = u8(c); stack[sp++] = first;
            while (sp && o < cnt) out[o++] = stack[--sp];
            if (next < 4096) {
                prefix[next] = u16(old); suffix[next] = first; next++;
                if (next == (1 << size) && size < 12) size++;
            }
            old = code;
        }
    }
done:
    if (o < cnt) memset(out + o, 0, cnt - o);                    // недописаний кадр (буває в реальних файлах) — решта нулями
    return o > 0;
}

// Розібрати весь GIF у латки. Полотно й «показаний» кадр — свої буфери; латка кадру — різниця між ними.
bool decodeGif(const u8* data, size_t size, Movie& mv) {
    Gif g{ data, data + size };
    if (size < 13 || memcmp(data, "GIF8", 4)) { olog("splash: gif: bad header"); return false; }
    g.skip(6);
    const int W = g.get16(), H = g.get16();
    const u8 flags = g.get(); const u8 bgIndex = g.get(); g.get();
    (void)bgIndex;
    if (W <= 0 || H <= 0 || W > kGifMaxW || H > kGifMaxH) { olog("splash: gif: size %dx%d", W, H); return false; }
    u8 gpal[256 * 3] = {}; int gpalN = 0;
    if (flags & 0x80) { gpalN = 2 << (flags & 7); for (int i = 0; i < gpalN * 3; i++) gpal[i] = g.get(); }

    const size_t px = size_t(W) * H;
    size_t poolCap = kPoolInit;
    u8* canvas = (u8*)calloc(px, 4);                             // полотно GIF за правилами (з утилізацією кадрів)
    u8* shown = (u8*)calloc(px, 4);                              // що вже «на екрані» після попередньої латки
    u8* saved = (u8*)malloc(px * 4);                             // для утилізації 3 (повернути попереднє)
    u8* idx = (u8*)malloc(px);
    u8* lzwData = (u8*)malloc(size);
    u16* prefix = (u16*)malloc(4096 * sizeof(u16)); u8* suffix = (u8*)malloc(4096); u8* stack = (u8*)malloc(4097);
    Patch* fr = (Patch*)malloc(sizeof(Patch) * kFramesMax);
    u8* pool = (u8*)malloc(poolCap);
    bool good = canvas && shown && saved && idx && lzwData && prefix && suffix && stack && fr && pool;
    if (!good) olog("splash: gif: no memory");
    size_t used = 0; int n = 0, loops = -1;
    int disposal = 0, delay = 0, transp = -1;
    while (good && g.ok) {
        const u8 b = g.get();
        if (b == 0x3B || !g.ok) break;                           // кінець файлу
        if (b == 0x21) {                                         // розширення
            const u8 label = g.get();
            if (label == 0xF9) {                                 // керування кадром
                const u8 len = g.get();
                if (len >= 4) { const u8 f = g.get(); delay = g.get16(); const u8 t = g.get(); disposal = (f >> 2) & 7; transp = (f & 1) ? t : -1; g.skip(len - 4); }
                else g.skip(len);
                g.skipBlocks();
            } else if (label == 0xFF) {                          // NETSCAPE2.0 — кількість повторів
                const u8 len = g.get();
                const bool ns = len == 11 && size_t(g.e - g.p) >= 11 && !memcmp(g.p, "NETSCAPE2.0", 11);
                g.skip(len);
                for (u8 sl; g.ok && (sl = g.get());) {
                    if (ns && sl >= 3) { const u8 id = g.get(); const u16 v = g.get16(); if (id == 1) loops = v; g.skip(sl - 3); }
                    else g.skip(sl);
                }
            } else g.skipBlocks();
            continue;
        }
        if (b != 0x2C) { olog("splash: gif: unknown block 0x%02X", b); break; }
        // кадр
        const int fx = g.get16(), fy = g.get16(), fw = g.get16(), fh = g.get16();
        const u8 lf = g.get();
        u8 lpal[256 * 3]; const u8* pal = gpal; int palN = gpalN;
        if (lf & 0x80) { palN = 2 << (lf & 7); for (int i = 0; i < palN * 3; i++) lpal[i] = g.get(); pal = lpal; }
        const int mcs = g.get();
        size_t dn = 0;
        for (u8 sl; g.ok && (sl = g.get());) { if (size_t(g.e - g.p) < sl) { g.ok = false; break; } memcpy(lzwData + dn, g.p, sl); dn += sl; g.p += sl; }
        if (!g.ok) break;
        if (fw <= 0 || fh <= 0 || n >= kFramesMax) { disposal = 0; delay = 0; transp = -1; continue; }
        const size_t cnt = size_t(fw) * fh;
        if (!lzw(lzwData, dn, mcs, idx, cnt, prefix, suffix, stack)) { olog("splash: gif: bad LZW in frame %d", n); good = false; break; }
        if (disposal == 3) memcpy(saved, canvas, px * 4);
        // наклеїти кадр на полотно (з урахуванням черезрядковості й виходу за межі)
        const bool inter = lf & 0x40;
        for (int r = 0; r < fh; r++) {
            int row = r;
            if (inter) {
                const int p1 = (fh + 7) / 8, p2 = (fh + 3) / 8, p3 = (fh + 1) / 4;
                if (r < p1) row = r * 8;
                else if (r < p1 + p2) row = (r - p1) * 8 + 4;
                else if (r < p1 + p2 + p3) row = (r - p1 - p2) * 4 + 2;
                else row = (r - p1 - p2 - p3) * 2 + 1;
            }
            const int y = fy + row;
            if (y < 0 || y >= H) continue;
            const u8* src = idx + size_t(r) * fw;
            u8* dst = canvas + (size_t(y) * W) * 4;
            for (int c = 0; c < fw; c++) {
                const int x = fx + c, k = src[c];
                if (x < 0 || x >= W || k == transp || k >= palN) continue;
                u8* o = dst + x * 4; o[0] = pal[k * 3]; o[1] = pal[k * 3 + 1]; o[2] = pal[k * 3 + 2]; o[3] = 255;
            }
        }
        // латка: прямокутник, де полотно відрізняється від показаного
        int x0 = W, y0 = H, x1 = -1, y1 = -1;
        for (int y = 0; y < H; y++) {
            const u32* a = (const u32*)(canvas + size_t(y) * W * 4); const u32* s = (const u32*)(shown + size_t(y) * W * 4);
            for (int x = 0; x < W; x++) if (a[x] != s[x]) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; y1 = y; }
        }
        const u32 ms = delay < 2 ? 100 : u32(delay) * 10;      // 0/1 сотих — як у переглядачах: 0,1 с
        if (x1 < 0) {                                            // нічого не змінилось — лише довшає попередній кадр
            if (n > 0) fr[n - 1].delayMs += ms;
            else { fr[0] = { 0, 0, 0, 0, 0, ms }; n = 1; }
        } else {
            const int pw = x1 - x0 + 1, ph = y1 - y0 + 1;
            const size_t need = size_t(pw) * ph * 4;
            if (used + need > kPoolMax) { olog("splash: gif: over %u KB at frame %d", unsigned(kPoolMax >> 10), n); good = false; break; }
            if (used + need > poolCap) {
                size_t nc = poolCap;
                while (nc < used + need) nc = std::min(kPoolMax, nc * 2);
                u8* np = (u8*)realloc(pool, nc);
                if (!np) { olog("splash: gif: pool realloc %u KB failed", unsigned(nc >> 10)); good = false; break; }
                pool = np; poolCap = nc;
            }
            for (int y = 0; y < ph; y++) {
                const u8* cs = canvas + (size_t(y0 + y) * W + x0) * 4;
                u8* pd = pool + used + size_t(y) * pw * 4;
                for (int x = 0; x < pw; x++) keyOverBlack(cs + x * 4, pd + x * 4);
                memcpy(shown + (size_t(y0 + y) * W + x0) * 4, cs, size_t(pw) * 4);
            }
            fr[n++] = { u16(x0), u16(y0), u16(pw), u16(ph), u32(used), ms };
            used += need;
        }
        // утилізація після показу
        if (disposal == 2) {
            const int cx0 = std::max(0, fx), cx1 = std::min(W, fx + fw);
            if (cx1 > cx0) for (int y = std::max(0, fy); y < std::min(H, fy + fh); y++) memset(canvas + (size_t(y) * W + cx0) * 4, 0, size_t(cx1 - cx0) * 4);
        }
        else if (disposal == 3) memcpy(canvas, saved, px * 4);
        disposal = 0; delay = 0; transp = -1;
    }
    free(canvas); free(shown); free(saved); free(idx); free(lzwData); free(prefix); free(suffix); free(stack);
    if (!good || n == 0) { free(fr); free(pool); return false; }
    mv.w = W; mv.h = H; mv.n = n; mv.loops = loops;
    Patch* fr2 = (Patch*)realloc(fr, sizeof(Patch) * n);
    mv.fr = fr2 ? fr2 : fr;
    u8* pool2 = used ? (u8*)realloc(pool, used) : pool;
    mv.pool = pool2 ? pool2 : pool;
    mv.poolSize = used;
    return true;
}

// ---------- потік ----------
Thread g_th; bool g_running = false, g_dropped = false;
u64 g_app = 0, g_pending = 0;
Result* g_res = nullptr;
std::atomic<bool> g_done{ false };

void worker(void* arg) {
    Result* r = (Result*)arg;
    olog("splash: thread start for %016lX", (unsigned long)r->app);
    r->logoType = loadLogoType(r->app);
    Blob png = load(r->app, "NintendoLogo.png", "png", r->logoCached, r->msLogo);
    if (png.n) {
        int w = 0, h = 0, c = 0;
        if (u8* px = stbi_load_from_memory(png.d, int(png.n), &w, &h, &c, 4)) {
            for (size_t i = 0, n = size_t(w) * h; i < n; i++) keyOverBlack(px + i * 4, px + i * 4);
            r->logo.px = px; r->logo.w = w; r->logo.h = h;
        }
        else olog("splash: logo png decode failed");
    }
    png.free();
    olog("splash: logo %dx%d type %u (%s, %u ms)", r->logo.w, r->logo.h, unsigned(r->logoType), r->logoCached ? "cache" : "ns", r->msLogo);
    Blob gif = load(r->app, "StartupMovie.gif", "gif", r->movieCached, r->msMovie);
    olog("splash: movie file %u bytes (%s, %u ms)", unsigned(gif.n), r->movieCached ? "cache" : "ns", r->msMovie);
    if (gif.n) {
        const u64 t = armGetSystemTick();
        const bool ok = decodeGif(gif.d, gif.n, r->movie);
        r->msDecode = msSince(t);
        u32 total = 0; for (int i = 0; i < r->movie.n; i++) total += r->movie.fr[i].delayMs;
        olog("splash: movie %s: %dx%d, %d frames, %u ms per pass, loops %d, patches %u KB, decode %u ms",
             ok ? "ok" : "FAILED", r->movie.w, r->movie.h, r->movie.n, total, r->movie.loops, unsigned(r->movie.poolSize >> 10), r->msDecode);
    }
    gif.free();
    g_done.store(true, std::memory_order_release);
}

void freeResult(Result* r) {
    if (!r) return;
    if (r->logo.px) stbi_image_free(r->logo.px);
    free(r->movie.pool); free(r->movie.fr);
    delete r;
}

void join() {
    if (!g_running) return;
    threadWaitForExit(&g_th); threadClose(&g_th);
    g_running = false;
}

} // namespace

void Movie::apply(int i, u8* canvas, int stridePx) const {
    if (i < 0 || i >= n) return;
    const int st = stridePx > 0 ? stridePx : w;
    const Patch& p = fr[i];
    for (int y = 0; y < p.h; y++) memcpy(canvas + (size_t(p.y + y) * st + p.x) * 4, pool + p.off + size_t(y) * p.w * 4, size_t(p.w) * 4);
}

void start(u64 app) {
    if (!app) return;
    update();
    if (g_running) {
        if (g_app == app) { g_dropped = false; g_pending = 0; }
        else {
            g_dropped = true;
            if (g_pending != app) { g_pending = app; olog("splash: queue %016lX after %016lX", (unsigned long)app, (unsigned long)g_app); }
        }
        return;
    }
    if (g_res) { if (g_app == app) { g_dropped = false; return; } freeResult(g_res); g_res = nullptr; }
    Result* r = new Result; r->app = app;
    g_res = r; g_app = app; g_pending = 0; g_dropped = false;
    g_done.store(false, std::memory_order_relaxed);
    // нижчий пріоритет за головний потік (40): малювання й повідомлення не чекають на розбір
    ::Result rc = threadCreate(&g_th, worker, r, nullptr, 0x10000, 44, -2);
    if (R_SUCCEEDED(rc)) {
        rc = threadStart(&g_th);
        if (R_FAILED(rc)) threadClose(&g_th);
    }
    if (R_FAILED(rc)) { olog("splash: thread create failed 0x%X", rc); freeResult(r); g_res = nullptr; return; }
    g_running = true;
}

void update() {
    if (g_running && g_done.load(std::memory_order_acquire)) join();
    if (!g_running && g_dropped && g_res) { freeResult(g_res); g_res = nullptr; g_dropped = false; }
    if (!g_running && g_pending) { const u64 next = g_pending; g_pending = 0; start(next); }
}

Result* take() {
    update();
    if (g_running || !g_res || g_dropped) return nullptr;
    Result* r = g_res; g_res = nullptr;
    return r;
}

void drop() { g_pending = 0; g_dropped = true; update(); }

void release(Result* r) { freeResult(r); }

}
