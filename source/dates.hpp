#pragma once
#include <string>

// Дата словами — однаково в меню й на екрані блокування, який після сну показує onyxoverlay
namespace dates {
inline std::string line(bool english, int wday, int month, int day) {   // wday: 0 — неділя; month: 1–12
    static const char* WD[7] = { "Неділя", "Понеділок", "Вівторок", "Середа", "Четвер", "П'ятниця", "Субота" };
    static const char* MO[12] = { "січня", "лютого", "березня", "квітня", "травня", "червня", "липня", "серпня", "вересня", "жовтня", "листопада", "грудня" };
    static const char* WD_EN[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* MO_EN[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    const int w = wday % 7, m = (month + 11) % 12;
    return english ? std::string(WD_EN[w]) + ", " + MO_EN[m] + " " + std::to_string(day) : std::string(WD[w]) + ", " + std::to_string(day) + " " + MO[m];
}
}
