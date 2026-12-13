#include <switch.h>
#include "gfx.hpp"
#include "sys.hpp"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

int runApp();

#ifdef NXS_QLAUNCH
// Ми — системне HOME-меню. Без цього libnx відкриває проксі звичайної гри, і am на старті падає (2128-0100).
extern "C" { AppletType __nx_applet_type = AppletType_SystemApplet; }

// Купа: HOME-меню ділить пам'ять із системними вікнами (Альбом/hbmenu, клавіатура, профілі, контролери).
// libnx за замовчуванням забирає все доступне. Беремо 144 МБ (пік — ~115 МБ + запас; менше — більше пам'яті Альбому й іншим системним вікнам),
// але не більше, ніж система реально дала процесу, щоб не впасти ще до першого кадру.
static u64 g_heapWant = 144ull << 20, g_heapGot = 0, g_memTotal = 0, g_memUsed = 0;
extern "C" {
extern char* fake_heap_start;
extern char* fake_heap_end;
void __libnx_initheap(void) {
    svcGetInfo(&g_memTotal, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_memUsed, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    const u64 margin = 8ull << 20;
    u64 avail = g_memTotal > g_memUsed + margin ? (g_memTotal - g_memUsed - margin) & ~0x1FFFFFull : 0;
    u64 size = g_heapWant < avail ? g_heapWant : avail;
    void* addr = nullptr;
    while (size >= (32ull << 20) && R_FAILED(svcSetHeapSize(&addr, size))) size -= 16ull << 20;
    g_heapGot = addr ? size : 0;
    fake_heap_start = (char*)addr;
    fake_heap_end = (char*)addr + g_heapGot;
}
}

// Запобіжник: HOME-меню не має права завершитися (am падає), а падіння на старті не має зациклити консоль.
// Лічильник стартів: +1 на кожному запуску, 0 — коли меню пропрацювало кілька секунд (sys::bootOk()).
// Два невдалі старти поспіль — вимикаємо заміну й перезавантажуємось у стандартне меню.
static const char* kGuard = "sdmc:/config/onyxshell/boot_guard";

static void fallBackToStockMenu(const char* why) {
    sys::log("FALLBACK to stock HOME menu: %s", why);
    sys::useOriginalHome();
    FILE* f = fopen(kGuard, "w"); if (f) { fputs("0", f); fclose(f); }
    if (R_SUCCEEDED(bpcInitialize())) bpcRebootSystem();
    for (;;) svcSleepThread(1000000000ull);              // ніколи не виходимо
}

static void bootGuard() {
    int n = 0;
    if (FILE* f = fopen(kGuard, "r")) { if (fscanf(f, "%d", &n) != 1) n = 0; fclose(f); }
    if (n >= 2) fallBackToStockMenu("two failed starts in a row");
    if (FILE* f = fopen(kGuard, "w")) { fprintf(f, "%d", n + 1); fclose(f); }
}
#endif

int main(int, char**) {
    romfsInit();
    // оболонка звалась nxshell: налаштування, фони й лог переїжджають у нову папку
    if (access("sdmc:/config/onyxshell", F_OK) != 0 && access("sdmc:/config/nxshell", F_OK) == 0)
        rename("sdmc:/config/nxshell", "sdmc:/config/onyxshell");
#ifdef NXS_QLAUNCH
    bootGuard();
#endif
    sys::init();
#ifdef NXS_QLAUNCH
    sys::log("start: memory limit %lu MB, used at start %lu MB, heap %lu of %lu MB",
             (unsigned long)(g_memTotal >> 20), (unsigned long)(g_memUsed >> 20),
             (unsigned long)(g_heapGot >> 20), (unsigned long)(g_heapWant >> 20));
#endif
    int rc = 1;
    if (gfx::init()) rc = runApp();
#ifdef NXS_QLAUNCH
    fallBackToStockMenu(rc == 1 ? "graphics init failed" : "menu loop ended");   // HOME-меню не завершується
#endif
    gfx::shutdown();
    sys::exit();
    romfsExit();
    return rc;
}
