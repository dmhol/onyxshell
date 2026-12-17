// Звуки панелі керування — ті самі системні звуки, що й в onyxshell. onyxshell після завантаження архіву записує
// маленький файл із потрібними звуками (config/onyxshell/cache/ovl_sounds.bin); тут він читається й грається через audout.
// Програвач — короткий потік: кожні 10 мс змішує активні звуки (кілька одночасно, як у меню).
#pragma once
#include <switch.h>
#include <atomic>
#include "music.hpp"
#include "../../source/power_fade.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
#include <malloc.h>
#include "../../source/sound.hpp"

namespace osnd {
constexpr int FRAMES = 480, BUFS = 5;                             // 10 мс на буфер, 48 кГц стерео
constexpr size_t BUF_BYTES = (FRAMES * 4 + 0xFFF) & ~size_t(0xFFF);

struct Clip { int id = -1; std::vector<s16> lr; };
inline std::vector<Clip> g_clips;
inline bool g_ok = false, g_enabled = true, audioUp = false;
inline std::atomic<bool> g_run{false};
inline PowerFade fade;
inline u64 stopAt = 0;
inline Thread g_thread;
inline Mutex g_mx;
struct Voice { const s16* d = nullptr; size_t len = 0, pos = 0; };
inline Voice g_voices[6];
inline AudioOutBuffer g_buf[BUFS];
inline s16* g_mem[BUFS];

inline u64 lastUse = 0;                          // коли щось звучало востаннє (закриття аудіо за бездіяльністю)
inline void touch() { lastUse = armGetSystemTick(); }

inline void fill(s16* out) {
    memset(out, 0, FRAMES * 4);
    mutexLock(&g_mx);
    for (auto& v : g_voices) {
        if (!v.d) continue;
        const size_t n = std::min<size_t>(FRAMES, (v.len - v.pos) / 2);
        for (size_t i = 0; i < n * 2; i++) {
            const int m = out[i] + v.d[v.pos + i];
            out[i] = s16(m > 32767 ? 32767 : m < -32768 ? -32768 : m);
        }
        v.pos += n * 2;
        if (v.pos >= v.len) v = {};
    }
    music::mix(out, FRAMES);
    fade.mix(out, FRAMES);
    mutexUnlock(&g_mx);
}

inline void loop(void*) {
    for (int i = 0; i < BUFS; i++) { fill(g_mem[i]); audoutAppendAudioOutBuffer(&g_buf[i]); }
    while (g_run) {
        AudioOutBuffer* done = nullptr; u32 cnt = 0;
        if (R_FAILED(audoutWaitPlayFinish(&done, &cnt, 100'000'000ULL)) || !done) continue;
        if (!g_run) break;
        fill((s16*)done->buffer);
        audoutAppendAudioOutBuffer(done);
    }
}

// Можна викликати повторно: оверлей стартує раніше за onyxshell, і файлу звуків на першому старті ще немає.
inline void loadClips() {
    FILE* f = fopen("sdmc:/config/onyxshell/cache/ovl_sounds.bin", "rb");
    if (!f) return;
    char magic[4]; u32 n = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "OSND", 4) || fread(&n, 4, 1, f) != 1 || n > 32) { fclose(f); return; }
    for (u32 i = 0; i < n; i++) {
        u32 id = 0, frames = 0;
        if (fread(&id, 4, 1, f) != 1 || fread(&frames, 4, 1, f) != 1 || frames > 48000 * 3) break;
        Clip c; c.id = int(id); c.lr.resize(frames * 2);
        if (frames && fread(c.lr.data(), 2, frames * 2, f) != frames * 2) break;
        g_clips.push_back(std::move(c));
    }
    fclose(f);
}

inline bool init(bool forMusic=false) {
    if (g_ok) { if (g_clips.empty()) loadClips(); return true; }
    if (g_clips.empty()) loadClips();
    if (g_clips.empty() && !forMusic) return false;
    fade = {};                                  // аудіовихід відкриваємо один раз
    if (!audioUp) {
        if (R_FAILED(audoutInitialize())) return false;
        if (R_FAILED(audoutStartAudioOut())) { audoutExit(); return false; }
        audioUp = true;
    }
    for (int i = 0; i < BUFS; i++) {
        if (!g_mem[i]) g_mem[i] = (s16*)memalign(0x1000, BUF_BYTES);   // повторний виклик не виділяє наново
        if (!g_mem[i]) return false;
        g_buf[i] = AudioOutBuffer{};
        g_buf[i].buffer = g_mem[i]; g_buf[i].buffer_size = BUF_BYTES; g_buf[i].data_size = FRAMES * 4; g_buf[i].data_offset = 0;
    }
    mutexInit(&g_mx);
    g_run = true;
    if (R_FAILED(threadCreate(&g_thread, loop, nullptr, nullptr, 0x4000, 0x26, -2)) || R_FAILED(threadStart(&g_thread))) { g_run = false; return false; }
    g_ok = true;
    touch();
    return true;
}

inline void fadeForPower() {
    if (!g_ok) return;
    mutexLock(&g_mx); fade.start(130); mutexUnlock(&g_mx);
    stopAt = armGetSystemTick() + armNsToTicks(250000000);
}

// Закрити аудіовихід повністю (потік, сесію). init() відкриє знову, коли знадобиться.
inline void closeAudio() {
    if (!g_ok && !audioUp) return;
    if (g_ok) { g_run = false; threadWaitForExit(&g_thread); threadClose(&g_thread); }
    if (audioUp) { audoutStopAudioOut(); audoutExit(); }
    audioUp = g_ok = false;
    for (auto& v : g_voices) v = {};
}

inline void tickPower() {
    if (!stopAt || armGetSystemTick() < stopAt) return;
    stopAt = 0;
    music::pause();
    closeAudio();
}

// Аудіовихід тримаємо відкритим, лише поки щось може звучати (панель, музика). Відкритий постійно, він заважав
// системі призупинити й відновити звук гри під час сну — після пробудження гра не поверталась, звук зникав.
inline void closeIfIdle(bool busy) {
    if (!g_ok) return;
    if (busy) { touch(); return; }
    if (armTicksToNs(armGetSystemTick() - lastUse) > 2'000'000'000ULL) closeAudio();
}

inline void play(snd::Id id) {
    if (!g_enabled) return;
    if (!g_ok && !init()) return;                 // аудіовихід закрили за бездіяльністю — відкрити знову
    touch();
    for (auto& c : g_clips)
        if (c.id == int(id) && !c.lr.empty()) {
            mutexLock(&g_mx);
            Voice* slot = &g_voices[0];
            for (auto& v : g_voices) if (!v.d) { slot = &v; break; }
            *slot = { c.lr.data(), c.lr.size(), 0 };
            mutexUnlock(&g_mx);
            return;
        }
}
}  // namespace osnd
