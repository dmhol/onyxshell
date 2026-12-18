// onyxshell — інтерфейс HOME-меню. Його запускає ядро onyxcore (core/) окремим вікном через onyxloader.
#include <switch.h>
#include "gfx.hpp"
#include "sys.hpp"
#include "sound.hpp"

extern "C" { TimeServiceType __nx_time_service_type = TimeServiceType_Menu; }
int runApp();

int main(int, char**) {
    romfsInit();                 // шрифти й іконки — у romfs самої .nro
    sys::init();                 // служби консолі + зв'язок з ядром
    sys::startupMark("services");
    const int rc = runApp();     // графіку піднімає сам інтерфейс — паралельно зі звуками й списком ігор
    sys::log("exit: graphics");
    gfx::shutdown();
    sys::log("exit: services");
    sys::exit();
    const u64 t = armGetSystemTick();
    snd::shutdown();             // звук уже затух, поки закривалось решта (snd::fadeForClose)
    sys::log("exit: sound %d ms", int(armTicksToNs(armGetSystemTick() - t) / 1'000'000ULL));
    romfsExit();
    return rc;
}
