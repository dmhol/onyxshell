#pragma once
#include <string>

// Мова інтерфейсу. Ключ — сам український рядок: T("Назад") повертає його переклад для вибраної мови.
namespace i18n {
    enum Lang { Uk = 0, En = 1, Count = 2 };
    void set(int lang);
    int  get();
    const char* tr(const char* uk);                       // невідомий рядок повертається як є
    std::string fmt(const char* uk, ...);                 // переклад шаблону + printf
    const char* name(int lang);                           // назва мови її ж мовою
}

#define T(s) i18n::tr(s)
