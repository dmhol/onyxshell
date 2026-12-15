#pragma once
// Перемикання «onyxshell ↔ стандартне HOME-меню». Спільне для інтерфейсу, ядра й маленької програми повернення
// в hbmenu: вмикає й вимикає ВСІ наші заміни разом — HOME-меню (qlaunch), системний оверлей (onyxoverlay),
// onyxloader у слоті редактора Mii і у слоті гри Kefir Hub. Вимкнена частина лежить поруч як exefs.nsp.off.
#include <stdio.h>
#include <unistd.h>

#define HOMESW_DIR "sdmc:/atmosphere/contents/"
#define HOMESW_N 4
static const char* const homeswParts[HOMESW_N] = {
    HOMESW_DIR "0100000000001000/exefs.nsp",   // HOME-меню — головна частина: за нею визначається стан
    HOMESW_DIR "010000000000100C/exefs.nsp",   // системний оверлей
    HOMESW_DIR "0100000000001009/exefs.nsp",   // onyxloader (слот редактора Mii)
    HOMESW_DIR "05C838DF22834000/exefs.nsp",   // onyxloader у слоті гри (форвардер Kefir Hub): .nro як гра
};

static inline int homeswExists(const char* p) { return access(p, F_OK) == 0; }

// 1 — після перезавантаження стартує onyxshell, 0 — стандартне меню, -1 — onyxshell не встановлено
static inline int homeswState(void) {
    char off[160];
    if (homeswExists(homeswParts[0])) return 1;
    snprintf(off, sizeof off, "%s.off", homeswParts[0]);
    return homeswExists(off) ? 0 : -1;
}

// on = 1: усі частини, що лежать вимкненими, вмикаються; on = 0: усі ввімкнені вимикаються.
// Повертає 1, якщо головна частина (HOME-меню) після цього в потрібному стані.
static inline int homeswSet(int on) {
    for (int i = 0; i < HOMESW_N; i++) {
        char off[160];
        snprintf(off, sizeof off, "%s.off", homeswParts[i]);
        if (on) {
            if (!homeswExists(homeswParts[i]) && homeswExists(off)) rename(off, homeswParts[i]);
        } else if (homeswExists(homeswParts[i])) {
            remove(off);                                // стара вимкнена копія не завадить
            rename(homeswParts[i], off);
        }
    }
    return homeswExists(homeswParts[0]) == on;
}
