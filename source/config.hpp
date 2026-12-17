#pragma once
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <sys/stat.h>
#include <vector>
#include <utility>
#include <algorithm>

// Налаштування оболонки: sdmc:/config/onyxshell/config.ini, формат key=value.
struct Config {
    int accent = 5;        // 5 — від гри (як на Xbox)
    std::string background = "topo";
    int dim = 50;          // затемнення фону, %
    int sort = 0;          // бібліотека (Y): 0 — за назвою, 1 — остання гра, 2 — час у грі
    bool haptics = true;
    bool sounds = true;
    bool lockScreen = true;     // екран блокування після ввімкнення і сну (як «Блокування HOME-меню» у стоку)
    bool dockTop = false;       // док-панель угорі (менша, між аватаром і статусом), інакше — під рядом ігор
    bool developer = false;
    bool bridgeEnabled = false;
    // Інтерфейс закривається перед кожною грою й стартує заново: що має це пережити
    std::string user;           // вибраний профіль (hex; після ввімкнення консолі — останній, хто грав)
    std::string updateShown;    // про яку нову версію вже сповістили
    int lang = 0;          // мова оболонки: 0 — українська, 1 — English
    // Що показує головний ряд (перемикається кнопкою X у бібліотеці):
    std::vector<unsigned long long> hidden;   // ігри, прибрані з головної
    std::vector<unsigned long long> shown;    // ігри, що за замовчуванням приховані (форвардер Kefir Hub), але повернуті
    std::vector<std::pair<unsigned long long, std::string>> pins;   // .nro на головній: порядок (як час запуску гри) і шлях

    static bool has(const std::vector<unsigned long long>& v, unsigned long long id) { return std::find(v.begin(), v.end(), id) != v.end(); }
    static void drop(std::vector<unsigned long long>& v, unsigned long long id) { v.erase(std::remove(v.begin(), v.end(), id), v.end()); }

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
            else if (k == "lock") lockScreen = v == "1";
            else if (k == "docktop") dockTop = v == "1";
            else if (k == "developer") developer = v == "1";
            else if (k == "bridge") bridgeEnabled = v == "1";
            else if (k == "lang") lang = atoi(v.c_str());
            else if (k == "user") user = v;
            else if (k == "updshown") updateShown = v;
            else if (k == "hide") hidden.push_back(strtoull(v.c_str(), nullptr, 16));
            else if (k == "show") shown.push_back(strtoull(v.c_str(), nullptr, 16));
            else if (k == "pin") {                        // pin=порядок|шлях
                const size_t bar = v.find('|');
                if (bar != std::string::npos) pins.push_back({ strtoull(v.substr(0, bar).c_str(), nullptr, 10), v.substr(bar + 1) });
            }
        }
        fclose(f);
    }

    void save() const {
        mkdir("sdmc:/config", 0777);
        mkdir("sdmc:/config/onyxshell", 0777);
        mkdir("sdmc:/config/onyxshell/backgrounds", 0777);
        FILE* f = fopen(kPath, "w");
        if (!f) return;
        fprintf(f, "accent=%d\nbackground=%s\ndim=%d\nsort=%d\nhaptics=%d\nsounds=%d\nlock=%d\nlang=%d\n", accent, background.c_str(), dim, sort, haptics ? 1 : 0, sounds ? 1 : 0, lockScreen ? 1 : 0, lang);
        if (dockTop) fprintf(f, "docktop=1\n");
        if (developer) fprintf(f, "developer=1\n");
        if (developer && bridgeEnabled) fprintf(f, "bridge=1\n");
        if (!user.empty()) fprintf(f, "user=%s\n", user.c_str());
        if (!updateShown.empty()) fprintf(f, "updshown=%s\n", updateShown.c_str());
        for (auto id : hidden) fprintf(f, "hide=%016llX\n", id);
        for (auto id : shown) fprintf(f, "show=%016llX\n", id);
        for (auto& p : pins) fprintf(f, "pin=%llu|%s\n", p.first, p.second.c_str());
        fclose(f);
    }
};
