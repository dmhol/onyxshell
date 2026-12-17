#pragma once
#include <cstdio>
#include <string>
#include <sys/stat.h>

// Журнали лише дописуються. Раз на старті консолі завеликий стає попереднім (.old.log), а старіший за нього зникає,
// тож на картці щонайбільше близько двох меж на журнал і завжди є історія про останні запуски.
inline void rotateLog(const char* name) {
    constexpr long LIMIT = 512 * 1024;
    const std::string base = std::string("sdmc:/config/onyxshell/") + name, now = base + ".log", old = base + ".old.log";
    struct stat st;
    if (stat(now.c_str(), &st) != 0 || st.st_size < LIMIT) return;
    remove(old.c_str());
    rename(now.c_str(), old.c_str());
}
