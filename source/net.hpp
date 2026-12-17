#pragma once
#include <switch.h>

// Сокети потрібні і Onyx Bridge, і перевірці оновлень: вмикаємо один раз, вимикаємо, коли обом уже не треба.
namespace net {
inline Mutex mx;
inline int users = 0;
inline bool up() {
    mutexLock(&mx);
    const bool ok = users > 0 || R_SUCCEEDED(socketInitializeDefault());
    if (ok) users++;
    mutexUnlock(&mx);
    return ok;
}
inline void down() {
    mutexLock(&mx);
    if (users > 0 && --users == 0) socketExit();
    mutexUnlock(&mx);
}
}
