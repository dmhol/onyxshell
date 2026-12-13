#include <switch.h>
#include "gfx.hpp"
#include "sys.hpp"
#include <cstdio>
#include <unistd.h>

int runApp();

#ifdef NXS_QLAUNCH
// HOME-меню ділить пам'ять із системними вікнами (Альбом/hbmenu, клавіатура, профілі, контролери).
// libnx за замовчуванням забирає під купу все доступне — тут беремо фіксовано: пік у .nro 115 МБ + запас.
extern "C" { size_t __nx_heap_size = 176 * 1024 * 1024; }
// Ми — системне HOME-меню. Без цього libnx відкриває проксі звичайної гри, і am на старті падає (2128-0100).
extern "C" { AppletType __nx_applet_type = AppletType_SystemApplet; }
#endif

int main(int, char**) {
    romfsInit();
    // оболонка звалась nxshell: налаштування, фони й лог переїжджають у нову папку
    if (access("sdmc:/config/onyxshell", F_OK) != 0 && access("sdmc:/config/nxshell", F_OK) == 0)
        rename("sdmc:/config/nxshell", "sdmc:/config/onyxshell");
    sys::init();
    int rc = 1;
    if (gfx::init()) rc = runApp();
    gfx::shutdown();
    sys::exit();
    romfsExit();
    return rc;
}
