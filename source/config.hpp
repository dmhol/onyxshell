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
    static constexpr int ACCENT_MAX = 7;                     // останній номер у ui::ACCENTS
    int accent = 5;        // 5 — від гри (як на Xbox)
    bool wheel = true;     // різнокольорова рамка фокуса (style::Wheel)
    std::string background = "gray";
    int dim = 50;          // затемнення фону, %
    int sort = 1;          // бібліотека (Y): 0 — за назвою, 1 — останній запуск (типово: важливе попереду), 2 — час у грі
    bool quickMusic = true;     // вкладки швидкого меню (довге утримання HOME): «Музика» і «Bluetooth»; оверлей читає це сам
    bool quickBt = true;
    bool haptics = true;
    bool sounds = true;
    bool lockScreen = true;     // екран блокування після ввімкнення і сну (як «Блокування HOME-меню» у стоку)
    bool saveCopies = false;    // копія збереження після закриття гри, якщо воно змінилося
    bool overclock = true;      // sys-clk з Kefir; вимкнений стан повторюємо після кожного ввімкнення консолі
    int saveDays = 3;           // скільки останніх днів гри тримати: 1, 3 чи 7
    bool developer = false;
    bool bridgeEnabled = false;
    bool bridgeTrust = false;       // сполучений ПК пише файли, ставить збірки й перезавантажує без згоди на консолі
    // Бібліотека (вона ж головний екран)
    std::string mainTab = "all";    // головна вкладка: all / homebrew / c:<назва колекції>
    bool showHomebrewTab = false;
    bool libHoriz = true;           // прокрутка: горизонтальна (типово — один ряд, як колишній головний) чи вертикальна
    int libRows = 1;                // рядків у горизонтальній прокрутці: 1–3
    int libSize = 2;                // розмір плиток: 0 — малі, 1 — звичайні, 2 — великі (типово)
    bool roundedTiles = true;
    // свій вигляд вкладки (ключ як у mainTab): код = горизонтальна·100 + рядки·10 + розмір; немає запису — як вище
    std::vector<std::pair<std::string,int>> looks;
    std::vector<std::pair<std::string,std::string>> tabBgs;   // свій фон вкладки: ключ вкладки — id фону; немає запису — background
    std::vector<std::string> tabOrder;   // порядок вкладок (ключі як у mainTab); порожньо — звичайний
    std::string user;           // вибраний профіль (hex; після ввімкнення консолі — останній, хто грав)
    unsigned preset = 0;        // позначка файлу налаштувань, який уже застосовано (preset.hpp)
    int lang = 0;          // мова оболонки: 0 — українська, 1 — English

    static constexpr const char* kPath = "sdmc:/config/onyxshell/config.ini";

    static bool split(const char* line, std::string& k, std::string& v) {   // «ключ=значення» без кінця рядка
        const char* eq = strchr(line, '=');
        if (!eq) return false;
        k.assign(line, eq); v = eq + 1;
        while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.pop_back();
        return true;
    }

    // Лише для цієї консолі: у файл експорту не потрапляє, а з чужого файлу не береться (зокрема доступ Onyx Bridge)
    static bool personal(const std::string& k) { return k == "developer" || k == "bridge" || k == "bridgetrust" || k == "user" || k == "preset" || k == "overclock"; }

    void set(const std::string& k, const std::string& v) {
        if (k == "accent") accent = std::clamp(atoi(v.c_str()), 0, ACCENT_MAX);
        else if (k == "wheel") wheel = v == "1";
        else if (k == "background") background = v;
        else if (k == "dim") dim = std::clamp(atoi(v.c_str()), 0, 90);
        else if (k == "sort") sort = std::clamp(atoi(v.c_str()), 0, 2);
        else if (k == "qmusic") quickMusic = v == "1";
        else if (k == "qbt") quickBt = v == "1";
        else if (k == "haptics") haptics = v == "1";
        else if (k == "sounds") sounds = v == "1";
        else if (k == "lock") lockScreen = v == "1";
        else if (k == "savecopies") saveCopies = v == "1";
        else if (k == "savedays") { const int d = atoi(v.c_str()); saveDays = d == 1 || d == 7 ? d : 3; }
        else if (k == "overclock") overclock = v != "0";
        else if (k == "developer") developer = v == "1";
        else if (k == "bridge") bridgeEnabled = v == "1";
        else if (k == "bridgetrust") bridgeTrust = v == "1";
        else if (k == "lang") lang = std::clamp(atoi(v.c_str()), 0, 1);
        else if (k == "maintab") mainTab = v;
        else if (k == "homebrewtab") showHomebrewTab = v == "1";
        else if (k == "libhoriz") libHoriz = v == "1";
        else if (k == "librows") libRows = std::clamp(atoi(v.c_str()), 1, 3);
        else if (k == "libsize") libSize = std::clamp(atoi(v.c_str()), 0, 2);
        else if (k == "roundedtiles") roundedTiles = v != "0";
        else if (k == "look") {                       // look=код|вкладка
            const size_t bar = v.find('|');
            if (bar != std::string::npos) { const int c = atoi(v.c_str()); looks.push_back({ v.substr(bar + 1), (c >= 100 ? 100 : 0) + std::clamp(c / 10 % 10, 1, 3) * 10 + std::clamp(c % 10, 0, 2) }); }
        }
        else if (k == "tabbg") {                      // tabbg=фон|вкладка (у назві файла «|» бути не може)
            const size_t bar = v.find('|');
            if (bar != std::string::npos) tabBgs.push_back({ v.substr(bar + 1), v.substr(0, bar) });
        }
        else if (k == "taborder") tabOrder.push_back(v);   // по рядку на вкладку, зліва направо
        else if (k == "user") user = v;
        else if (k == "preset") preset = unsigned(strtoul(v.c_str(), nullptr, 16));
    }

    bool load() {                // false — файлу ще немає
        FILE* f = fopen(kPath, "r");
        if (!f) return false;
        char line[512];
        std::string k, v;
        while (fgets(line, sizeof line, f)) if (split(line, k, v)) set(k, v);
        fclose(f);
        return true;
    }

    std::string text(bool own) const {                       // own — разом із тим, що стосується лише цієї консолі (personal)
        std::string s;
        auto put = [&s](const char* k, const std::string& v) { s += std::string(k) + "=" + v + "\n"; };
        auto num = [&put](const char* k, int v) { put(k, std::to_string(v)); };
        num("accent", accent); num("wheel", wheel); put("background", background); num("dim", dim); num("sort", sort);
        num("haptics", haptics); num("sounds", sounds); num("lock", lockScreen); num("lang", lang);
        put("maintab", mainTab); num("homebrewtab", showHomebrewTab);
        num("libhoriz", libHoriz); num("librows", libRows); num("libsize", libSize);
        num("roundedtiles", roundedTiles);
        num("qmusic", quickMusic); num("qbt", quickBt);
        num("savecopies", saveCopies); num("savedays", saveDays);
        for (const auto& [tab, code] : looks) put("look", std::to_string(code) + "|" + tab);
        for (const auto& [tab, id] : tabBgs) put("tabbg", id + "|" + tab);
        for (const auto& tab : tabOrder) put("taborder", tab);
        if (!own) return s;
        if (!overclock) num("overclock", 0);
        if (developer) num("developer", 1);
        if (developer && bridgeEnabled) num("bridge", 1);
        if (developer && bridgeTrust) num("bridgetrust", 1);
        if (!user.empty()) put("user", user);
        if (preset) { char hex[12]; snprintf(hex, sizeof hex, "%x", preset); put("preset", hex); }
        return s;
    }

    void save() const {
        mkdir("sdmc:/config", 0777);
        mkdir("sdmc:/config/onyxshell", 0777);
        mkdir("sdmc:/config/onyxshell/backgrounds", 0777);
        FILE* f = fopen(kPath, "w");
        if (!f) return;
        const std::string s = text(true);
        fwrite(s.data(), 1, s.size(), f);
        fclose(f);
    }
};
