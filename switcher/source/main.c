// onyxshell у hbmenu: повертає onyxshell замість стандартного HOME-меню (разом з оверлеєм і onyxloader)
// і перезавантажує консоль. Текст англійською: вбудований шрифт консолі libnx — лише латиниця.
#include <switch.h>
#include "homeswitch.h"
#include "recovery.h"

int main(void) {
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad; padInitializeDefault(&pad);

    const bool complete = recoveryComplete();
    const bool ready = !complete && R_SUCCEEDED(romfsInit());
    printf("\n  onyxshell\n\n");
    if (complete) printf("  onyxshell is already the HOME menu.\n\n  B  Exit\n");
    else if (ready) printf("  Some components are disabled or missing.\n\n  A  Restore onyxshell and restart\n  B  Exit\n");
    else printf("  Recovery files unavailable.\n\n  B  Exit\n");
    consoleUpdate(NULL);

    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 k = padGetButtonsDown(&pad);
        if (k & (HidNpadButton_B | HidNpadButton_Plus)) break;
        if ((k & HidNpadButton_A) && ready) {
            if (recoverShell()) {
                printf("\n  Done. Restarting...\n"); consoleUpdate(NULL);
                svcSleepThread(1000000000ULL);
                if (R_SUCCEEDED(bpcInitialize())) bpcRebootSystem();
            }
            printf("\n  Could not switch: check the SD card.\n"); consoleUpdate(NULL);
        }
        consoleUpdate(NULL);
    }
    if (ready) romfsExit();
    consoleExit(NULL);
    return 0;
}
