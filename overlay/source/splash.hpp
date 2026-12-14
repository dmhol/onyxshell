// Екран запуску гри: файли логотипів гри (NintendoLogo.png і StartupMovie.gif) отримуються й розбираються у фоновому потоці.
// Система віддає їх повільно (2–2,5 с), тож головний цикл оверлея на них не чекає. Отримані файли кешуються на SD
// (config/onyxshell/logos/<програма>.png / .gif / .tag): з другого запуску тієї ж гри логотипи з'являються одразу.
// GIF розбирається один раз заздалегідь: кожен кадр зберігається як латка — лише прямокутник, що змінився відносно попереднього,
// тож під час показу кадр — це копіювання кількох рядків, без розпаковування.
#pragma once
#include <switch.h>

namespace splash {

struct Image { u8* px = nullptr; int w = 0, h = 0; };          // RGBA8, звичайна (не помножена) прозорість

struct Patch { u16 x, y, w, h; u32 off; u32 delayMs; };        // off — зсув пікселів латки в Movie::pool

struct Movie {
    int w = 0, h = 0;
    u8* pool = nullptr; size_t poolSize = 0;                     // пікселі всіх латок підряд (RGBA8)
    Patch* fr = nullptr; int n = 0;                              // кадри; fr[0] — відносно порожнього (прозорого) полотна
    int loops = -1;                                              // -1 — без блоку NETSCAPE (раз), 0 — без кінця, n — повторів
    void apply(int i, u8* canvas, int stridePx = 0) const;       // наклеїти латку кадру i на полотно (шириною stridePx або w)
};

struct Result {
    u64 app = 0;
    u8 logoType = 2;                                             // NACP LogoType: 0 LicensedBy, 1 DistributedBy, 2 Nintendo
    Image logo;
    Movie movie;
    bool logoCached = false, movieCached = false;
    u32 msLogo = 0, msMovie = 0, msDecode = 0;                   // час отримання файлів і розбору GIF — для журналу
};

void start(u64 app);       // почати фонове завантаження (або поставити в чергу); повторний виклик для тієї ж програми нічого не робить
void update();             // щокадру з головного потоку: прибрати завершений потік і запустити відкладений запит
Result* take();            // готовий результат (власність переходить до викликача) або nullptr, поки потік працює
void drop();               // результат більше не потрібен (екран запуску закрито): звільнити, щойно потік завершиться
void release(Result* r);   // звільнити результат, взятий через take()

}
