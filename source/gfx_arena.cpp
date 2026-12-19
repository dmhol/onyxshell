// Графічна ділянка пам'яті: відеокарта (пули deko3d — кадрові буфери, текстури, команди) живе тут, а не в купі меню.
// Купа newlib лише росте, тож звільнене в ній системі не повертається; ці сторінки ж беремо svcMapPhysicalMemory
// і віддаємо svcUnmapPhysicalMemory, коли меню відпускає графіку (перед важким системним вікном, як Альбом).
// Виділення — поступове (блоки пулів живуть до gfx::shutdown), звільнення — лише все разом (gfxArenaRelease).
#include <switch.h>
#include "gfx_arena.hpp"
#include <cstdio>

namespace {
constexpr u64 RESERVE = 256ull << 20;        // адреси під ділянку; самі сторінки беруться в міру потреби
constexpr u64 STEP = 2ull << 20;             // беремо сторінки шматками по 2 МБ
u64 base = 0, used = 0, mapped = 0, peak = 0;
// для журналу: що сталось з останнім виділенням (ділянка лишалась порожньою — треба знати, на якому кроці)
u64 aliasAddr = 0, aliasSize = 0; u32 calls = 0, served = 0; Result lastRc = 0; const char* lastFail = "";

// Вільний проміжок в області псевдонімів (svcMapPhysicalMemory працює лише там)
bool reserve() {
    if (base) return true;
    u64 a = 0, s = 0;
    if (R_FAILED(lastRc = svcGetInfo(&a, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0)) ||
        R_FAILED(lastRc = svcGetInfo(&s, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0))) { lastFail = "alias info"; return false; }
    aliasAddr = a; aliasSize = s;
    virtmemLock();
    for (u64 addr = a; addr + RESERVE <= a + s;) {
        MemoryInfo mi{}; u32 pi = 0;
        if (R_FAILED(svcQueryMemory(&mi, &pi, addr))) break;
        const u64 end = mi.addr + mi.size;
        if (mi.type == MemType_Unmapped && end >= addr + RESERVE) { base = addr; break; }
        addr = end;
    }
    virtmemUnlock();
    if (!base) lastFail = "no free range in alias region";
    return base != 0;
}
}

extern "C" void* onyxGpuStorage(uint32_t size, uint32_t align) {
    calls++;
    if (!align) align = 0x1000;
    if (!reserve()) return nullptr;
    const u64 off = (used + align - 1) & ~u64(align - 1);
    if (off + size > RESERVE) { lastFail = "range full"; return nullptr; }   // не влазить — deko3d візьме з купи (як раніше)
    const u64 need = (off + size + STEP - 1) & ~(STEP - 1);
    if (need > mapped) {
        if (R_FAILED(lastRc = svcMapPhysicalMemory((void*)(base + mapped), need - mapped))) { lastFail = "map physical memory"; return nullptr; }
        mapped = need;
    }
    used = off + size; served++;
    if (mapped > peak) peak = mapped;
    return (void*)(base + off);
}

// Віддати всі сторінки системі. Лише коли жодного блоку deko3d уже немає (після gfx::shutdown).
u64 gfxArenaRelease() {
    const u64 was = mapped;
    if (mapped && R_FAILED(svcUnmapPhysicalMemory((void*)base, mapped))) return 0;
    mapped = used = 0;
    return was;
}
u64 gfxArenaMapped() { return mapped; }
void gfxArenaDescribe(char* out, unsigned size) {
    snprintf(out, size, "calls %u, served %u, alias 0x%lX+0x%lX, base 0x%lX, last fail \"%s\" rc 0x%X",
             unsigned(calls), unsigned(served), (unsigned long)aliasAddr, (unsigned long)aliasSize, (unsigned long)base, lastFail, unsigned(lastRc));
}
