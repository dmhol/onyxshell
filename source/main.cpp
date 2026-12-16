// onyxshell — інтерфейс HOME-меню. Його запускає ядро onyxcore (core/) окремим вікном через onyxloader.
#include <switch.h>
#include "gfx.hpp"
#include "sys.hpp"

extern "C" { TimeServiceType __nx_time_service_type = TimeServiceType_Menu; }
int runApp();

int main(int, char**) {
    romfsInit();                 // шрифти й іконки — у romfs самої .nro
    sys::init();                 // служби консолі + зв'язок з ядром
    int rc = 1;
    if (gfx::init()) rc = runApp();
    sys::log("exit: graphics");
    gfx::shutdown();
    sys::log("exit: services");
    sys::exit();
    romfsExit();
    return rc;
}
