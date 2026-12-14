#include "sound.hpp"
#include <switch.h>
#include <SDL.h>
#include "sys.hpp"
#include <unistd.h>
#include <vector>
#include <string>
#include <map>
#include <cstring>
#include <cstdio>
#include <algorithm>

namespace snd {

// ---------------- розбір BFSAR (звуковий архів Nintendo) ----------------
namespace {
struct Archive {
    const uint8_t* d = nullptr; size_t n = 0; bool bad = false;
    bool ok(size_t o, size_t len) { if (o + len > n || o > n) { bad = true; return false; } return true; }
    uint8_t  u8(size_t o)  { return ok(o, 1) ? d[o] : 0; }
    uint16_t u16(size_t o) { uint16_t v = 0; if (ok(o, 2)) memcpy(&v, d + o, 2); return v; }
    uint32_t u32(size_t o) { uint32_t v = 0; if (ok(o, 4)) memcpy(&v, d + o, 4); return v; }
    int32_t  s32(size_t o) { return int32_t(u32(o)); }
    bool magic(size_t o, const char* m) { return ok(o, 4) && memcmp(d + o, m, 4) == 0; }

    std::map<uint16_t, size_t> sections(size_t base) {
        std::map<uint16_t, size_t> s;
        uint16_t cnt = u16(base + 0x10);
        for (int i = 0; i < cnt && i < 16; i++) s[u16(base + 0x14 + i * 12)] = base + u32(base + 0x14 + i * 12 + 4);
        return s;
    }
    std::vector<std::pair<uint16_t, size_t>> table(size_t o) {
        std::vector<std::pair<uint16_t, size_t>> t;
        uint32_t cnt = u32(o);
        if (cnt > 4096) { bad = true; return t; }
        for (uint32_t i = 0; i < cnt; i++) t.push_back({ u16(o + 4 + i * 8), size_t(int64_t(o) + s32(o + 8 + i * 8)) });
        return t;
    }
};

struct Pcm { std::vector<int16_t> lr; };   // стерео, 48 кГц

static void decodeDsp(Archive& a, size_t off, const int16_t* coefs, uint32_t frames, std::vector<int16_t>& out) {
    int h1 = 0, h2 = 0;
    size_t o = off;
    while (out.size() < frames) {
        uint8_t ps = a.u8(o++);
        int scale = 1 << (ps & 15), c1 = coefs[(ps >> 4) * 2], c2 = coefs[(ps >> 4) * 2 + 1];
        for (int k = 0; k < 14 && out.size() < frames; k++) {
            uint8_t b = a.u8(o + k / 2);
            int nib = (k % 2 == 0) ? (b >> 4) : (b & 15);
            if (nib >= 8) nib -= 16;
            int s = (((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2) >> 11;
            s = std::clamp(s, -32768, 32767);
            out.push_back(int16_t(s));
            h2 = h1; h1 = s;
        }
        o += 7;
        if (a.bad) return;
    }
}

static bool decodeFwav(Archive& a, size_t o, Pcm& pcm) {
    if (!a.magic(o, "FWAV")) return false;
    auto s = a.sections(o);
    if (!s.count(0x7000) || !s.count(0x7001)) return false;
    size_t inf = s[0x7000] + 8, data = s[0x7001] + 8;
    uint8_t enc = a.u8(inf);
    uint32_t rate = a.u32(inf + 4), frames = a.u32(inf + 12);
    if (rate != 48000 || frames == 0 || frames > 48000 * 10) return false;
    std::vector<std::vector<int16_t>> ch;
    for (auto [t, co] : a.table(inf + 0x14)) {
        size_t samples = data + a.s32(co + 4);
        std::vector<int16_t> v;
        if (enc == 1) {                       // PCM16
            if (!a.ok(samples, frames * 2)) return false;
            v.resize(frames);
            memcpy(v.data(), a.d + samples, frames * 2);
        } else if (enc == 2) {                // DSP-ADPCM
            if (a.u16(co + 8) != 0x0300) return false;
            size_t ci = co + a.s32(co + 12);
            int16_t coefs[16];
            for (int i = 0; i < 16; i++) coefs[i] = int16_t(a.u16(ci + i * 2));
            decodeDsp(a, samples, coefs, frames, v);
        } else return false;
        ch.push_back(std::move(v));
        if (ch.size() == 2) break;
    }
    if (ch.empty() || a.bad) return false;
    pcm.lr.resize(size_t(frames) * 2);
    for (uint32_t i = 0; i < frames; i++) {
        pcm.lr[i * 2]     = ch[0][i];
        pcm.lr[i * 2 + 1] = ch.size() > 1 ? ch[1][i] : ch[0][i];
    }
    return true;
}

struct Loader {
    Archive a;
    std::vector<std::string> names;
    std::map<uint32_t, size_t> files;      // fileId -> зсув у файлі
    std::vector<uint32_t> wars;            // індекс хвильового архіву -> fileId
    struct Snd { uint32_t fid; uint16_t type; size_t detail; };
    std::map<std::string, Snd> sounds;

    bool parse() {
        if (!a.magic(0, "FSAR")) return false;
        auto S = a.sections(0);
        if (!S.count(0x2000) || !S.count(0x2001) || !S.count(0x2002)) return false;
        size_t STRG = S[0x2000], INFO = S[0x2001], FILE = S[0x2002];
        size_t tbl = STRG + 8 + a.s32(STRG + 8 + 4);
        uint32_t cnt = a.u32(tbl);
        for (uint32_t i = 0; i < cnt && i < 4096 && !a.bad; i++) {
            size_t e = tbl + 4 + i * 12, so = tbl + a.s32(e + 4);
            uint32_t sz = a.u32(e + 8);
            names.push_back(a.ok(so, sz) && sz ? std::string((const char*)a.d + so, sz - 1) : std::string());
        }
        size_t ib = INFO + 8;
        std::map<uint16_t, size_t> R;
        for (int i = 0; i < 8; i++) R[a.u16(ib + i * 8)] = ib + a.s32(ib + i * 8 + 4);
        if (!R.count(0x2100) || !R.count(0x2106) || !R.count(0x2105) || !R.count(0x2103)) return false;
        uint32_t fid = 0;
        for (auto [t, o] : a.table(R[0x2106])) {
            if (a.u16(o) == 0x220c) {
                size_t L = o + a.s32(o + 4);
                int32_t ro = a.s32(L + 4); uint32_t size = a.u32(L + 8);
                if (ro != -1 && size != 0xffffffff) files[fid] = FILE + 8 + ro;
            }
            fid++;
        }
        for (auto [t, o] : a.table(R[0x2105])) {           // файли, вкладені в групи (FGRP)
            uint32_t g = a.u32(o);
            if (!files.count(g) || !a.magic(files[g], "FGRP")) continue;
            auto gs = a.sections(files[g]);
            if (!gs.count(0x7800) || !gs.count(0x7801)) continue;
            size_t gi = gs[0x7800] + 8, gf = gs[0x7801] + 8;
            for (auto [tt, eo] : a.table(gi)) {
                uint32_t f = a.u32(eo); int32_t ro = a.s32(eo + 8); uint32_t sz = a.u32(eo + 12);
                if (ro != -1 && sz && sz != 0xffffffff && !files.count(f)) files[f] = gf + ro;
            }
        }
        for (auto [t, o] : a.table(R[0x2103])) wars.push_back(a.u32(o));
        for (auto [t, o] : a.table(R[0x2100])) {
            uint32_t flags = a.u32(o + 20);
            if (!(flags & 1)) continue;
            uint32_t sid = a.u32(o + 24);
            if (sid >= names.size()) continue;
            sounds[names[sid]] = { a.u32(o), a.u16(o + 12), o + a.s32(o + 16) };
        }
        return !a.bad;
    }

    bool load(const std::string& name, Pcm& pcm) {
        auto it = sounds.find(name);
        if (it == sounds.end() || it->second.type != 0x2202 || !files.count(it->second.fid)) return false;
        uint32_t wsdIndex = a.u32(it->second.detail);
        size_t fo = files[it->second.fid];
        if (!a.magic(fo, "FWSD")) return false;
        auto ws = a.sections(fo);
        if (!ws.count(0x6800)) return false;
        size_t inf = ws[0x6800] + 8, idt = inf + a.s32(inf + 4), wdt = inf + a.s32(inf + 12);
        auto wd = a.table(wdt);
        if (wsdIndex >= wd.size()) return false;
        size_t w = wd[wsdIndex].second, nt = w + a.s32(w + 20);
        auto notes = a.table(nt);
        if (notes.empty()) return false;
        uint32_t waveIdIndex = a.u32(notes[0].second);
        if (waveIdIndex >= a.u32(idt)) return false;
        uint32_t arc = a.u32(idt + 4 + waveIdIndex * 8) & 0xffffff, widx = a.u32(idt + 8 + waveIdIndex * 8);
        if (arc >= wars.size() || !files.count(wars[arc])) return false;
        size_t wo = files[wars[arc]];
        if (!a.magic(wo, "FWAR")) return false;
        auto wsec = a.sections(wo);
        if (!wsec.count(0x6800) || !wsec.count(0x6801)) return false;
        size_t wi = wsec[0x6800] + 8, wf = wsec[0x6801] + 8;
        if (widx >= a.u32(wi)) return false;
        return decodeFwav(a, wf + a.s32(wi + 4 + widx * 12 + 4), pcm) && !a.bad;
    }
};

const char* kNames[Count] = { "SeGameIconFocus", "SeGameIconDecide", "SeGameIconLimit", "SeBtnFocus", "SeBtnDecide",
                              "SeFooterDecideBack", "SeToggleBtnOn", "SeToggleBtnOff", "SeSliderTickOver",
                              "SeDialogOpen", "SeKeyError", "SeTouch", "SeGameIconScroll",
                              "SeAlbumBtnFocus", "SeAppletBtnFocus", "StartupAlbum", "StartupController", "StartupSet",
                              "StartupSleep", "StartupMenu_Game", "StartupMenu_Ent", "StartupMenu_Applet", "SeGameIconDecideSupend", "EntAlbum", "EntController",
                              "StartupFlc", "EntFlc", "SeFlcIconDecide", "SeNtfInImage", "SeAccountFocus", "SeAccountDecide", "SeNaviFocus", "Se_EntLockInMain",
                              "SeUnlockKeyL", "SeUnlockKeyR", "SeUnlockKeyZL", "SeUnlockKeyZR", "SeUnlockStickL", "SeUnlockStickR",
                              "SeUnlockPlus", "SeUnlockMinus", "SeUnlockHome", "SeUnlockFocusTouch", "SeUnlockReset", "SeUnlock" };

Pcm pcms[Count];
SDL_AudioDeviceID dev = 0;
bool enabled = true;

struct Voice { const int16_t* d = nullptr; size_t len = 0, pos = 0; };
Voice voices[8];

void mix(void*, Uint8* stream, int bytes) {
    int16_t* out = (int16_t*)stream;
    int n = bytes / 2;
    // накладаємо всі активні голоси з обмеженням
    for (int i = 0; i < n; i++) {
        int acc = 0;
        for (auto& v : voices) if (v.d && v.pos + i < v.len) acc += v.d[v.pos + i];
        out[i] = int16_t(std::clamp(acc, -32768, 32767));
    }
    for (auto& v : voices) if (v.d) { v.pos += n; if (v.pos >= v.len) v = {}; }
}
} // namespace

bool openDevice();

bool init() {
    std::vector<uint8_t> buf;
    // під ядром onyxcore: архів звуків стандартного меню ядро кладе на SD (свій romfs відкрити може лише qlaunch)
    if (FILE* f = fopen("sdmc:/config/onyxshell/cache/qlaunch.bfsar", "rb")) {
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz > 0 && sz < 16 * 1024 * 1024) { buf.resize(sz); if (fread(buf.data(), 1, sz, f) != size_t(sz)) buf.clear(); }
        fclose(f);
    }
    if (buf.empty()) { sys::log("sound: no cached qlaunch.bfsar"); return false; }

    Loader L; L.a.d = buf.data(); L.a.n = buf.size();
    if (!L.parse()) { sys::log("sound: archive parse failed"); return false; }
    int loaded = 0;
    for (int i = 0; i < Count; i++) { L.a.bad = false; if (L.load(kNames[i], pcms[i])) loaded++; else { pcms[i].lr.clear(); sys::log("sound: %s not found", kNames[i]); } }
    sys::log("sound: %d of %d loaded", loaded, int(Count));
    if (!loaded) return false;

    // Звуки для onyxoverlay (панель керування): маленький файл лише з потрібними — архів цілком оверлею не вмістити в пам'ять.
    // Формат: «OSND», u32 кількість; далі для кожного: u32 номер (snd::Id), u32 кадрів, кадри стерео s16 48 кГц.
    {
        const char* path = "sdmc:/config/onyxshell/cache/ovl_sounds.bin";
        if (access(path, F_OK) != 0)
            if (FILE* f = fopen(path, "wb")) {
                const Id want[] = { Focus, Decide, Back, ToggleOn, ToggleOff, SliderTick, Limit, NtfIn, DialogOpen, NaviFocus };
                const uint32_t n = sizeof want / sizeof want[0];
                fwrite("OSND", 1, 4, f); fwrite(&n, 4, 1, f);
                for (Id id : want) {
                    const uint32_t idv = uint32_t(id), frames = uint32_t(pcms[id].lr.size() / 2);
                    fwrite(&idv, 4, 1, f); fwrite(&frames, 4, 1, f);
                    if (frames) fwrite(pcms[id].lr.data(), 2, frames * 2, f);
                }
                fclose(f);
                sys::log("sound: overlay sounds written");
            }
    }

    return openDevice();
}

static bool loadedOk = false;
bool openDevice() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) { sys::log("sound: SDL audio init failed: %s", SDL_GetError()); return false; }
    SDL_AudioSpec want{}, have{};
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = mix;
    dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev || have.freq != 48000 || have.channels != 2 || have.format != AUDIO_S16SYS) {
        sys::log("sound: device %u freq %d ch %d fmt 0x%X: %s", unsigned(dev), have.freq, int(have.channels), unsigned(have.format), SDL_GetError());
        if (dev) SDL_CloseAudioDevice(dev);
        dev = 0;
        return false;
    }
    sys::log("sound: device open");
    SDL_PauseAudioDevice(dev, 0);
    loadedOk = true;
    return true;
}

// На час Альбому звук закриваємо (звільняємо аудіосесію), потім відкриваємо знову.
void suspend() {
    if (!dev) return;
    SDL_CloseAudioDevice(dev);
    dev = 0;
    for (auto& v : voices) v = {};
}
void resume() { if (loadedOk && !dev) openDevice(); }

void play(Id id) {
    if (id >= 0 && id < Count && (!strncmp(kNames[id], "Startup", 7) || !strncmp(kNames[id], "Ent", 3)))
        sys::log("sound %s", kNames[id]);                    // звуки відкриття/входу — у журнал (звіряти зі стандартним меню); рух фокусу — ні
    if (!dev || !enabled || id < 0 || id >= Count || pcms[id].lr.empty()) return;
    SDL_LockAudioDevice(dev);
    Voice* slot = &voices[0];
    for (auto& v : voices) { if (!v.d) { slot = &v; break; } if (v.pos > slot->pos) slot = &v; }
    *slot = { pcms[id].lr.data(), pcms[id].lr.size(), 0 };
    SDL_UnlockAudioDevice(dev);
}

void setEnabled(bool on) { enabled = on; }

void shutdown() {
    if (dev) SDL_CloseAudioDevice(dev);
    dev = 0;
}

} // namespace snd
