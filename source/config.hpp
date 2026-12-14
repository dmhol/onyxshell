#pragma once
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <sys/stat.h>

// Налаштування оболонки: sdmc:/config/onyxshell/config.ini, формат key=value.
struct Config {
    int accent = 5;        // 5 — від гри (як на Xbox)
    std::string background = "topo";
    int dim = 50;          // затемнення фону, %
    int sort = 0;          // бібліотека (Y): 0 — за назвою, 1 — остання гра, 2 — час у грі
    bool haptics = true;
    bool sounds = true;
    int lang = 0;          // мова оболонки: 0 — українська, 1 — English

    static constexpr const char* kPath = "sdmc:/config/onyxshell/config.ini";

    void load() {
        FILE* f = fopen(kPath, "r");
        if (!f) return;
        char line[512];
        while (fgets(line, sizeof line, f)) {
            char* eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            std::string k = line, v = eq + 1;
            while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.pop_back();
            if (k == "accent") accent = atoi(v.c_str());
            else if (k == "background") background = v;
            else if (k == "dim") dim = atoi(v.c_str());
            else if (k == "sort") sort = atoi(v.c_str());
            else if (k == "haptics") haptics = v == "1";
            else if (k == "sounds") sounds = v == "1";
            else if (k == "lang") lang = atoi(v.c_str());
        }
        fclose(f);
    }

    void save() const {
        mkdir("sdmc:/config", 0777);
        mkdir("sdmc:/config/onyxshell", 0777);
        mkdir("sdmc:/config/onyxshell/backgrounds", 0777);
        FILE* f = fopen(kPath, "w");
        if (!f) return;
        fprintf(f, "accent=%d\nbackground=%s\ndim=%d\nsort=%d\nhaptics=%d\nsounds=%d\nlang=%d\n", accent, background.c_str(), dim, sort, haptics ? 1 : 0, sounds ? 1 : 0, lang);
        fclose(f);
    }
};
