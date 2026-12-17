#pragma once
// Обмін між onyxcore (ядро на місці qlaunch, без екрана) та інтерфейсом (вікно через onyxloader).
// Кожне повідомлення — одне «сховище» am фіксованого розміру.
#include <switch.h>

namespace homeipc {
constexpr u32 MAGIC = 0x58594E4F;   // "ONYX"
enum Kind : u32 {
    // система -> інтерфейс
    Init       = 1,     // a: id запущеної гри (0 — немає), b: прапорці, c: для FlagGameFailed — id гри, для FlagStartFailed — код помилки
    AmEvent    = 2,     // a: повідомлення am (1, 2, 20, 21, 22, 23, 24, 26), 1005 вимкнути / 1006 перезавантажити,
                        //    від onyxoverlay: 1010 відкрити налаштування, 1011 меню живлення, 1012 контролери; 1013 — екран накрито, можна закриватись
    GameExited = 3,     // a: id гри, b: причина
    Reply      = 4,     // a: результат команди
    // інтерфейс -> система
    Ready      = 10,
    StartGame  = 11,    // a: id, b/c: профіль (AccountUid); відповідь > 0 — створено; далі як ResumeGame: подія 1013, закриття, старт
    ResumeGame = 12,    // ядро накриває екран і відповідає подією 1013 — тоді інтерфейс закривається, і ядро повертає екран грі
    CloseGame  = 13,
    Sleep      = 15,    // a: 1 — гра призупинена за меню: інтерфейс закривається, ядро повертає гру на екран і присипляє консоль звідти
    OpenAlbum  = 16,    // після цього інтерфейс закривається; система відкриває Альбом, потім знову інтерфейс
    OpenNetwork = 18,   // системний вибір мережі після закриття інтерфейсу
    Leaving    = 17,    // інтерфейс закривається сам (наприклад, щоб onyxloader запустив hbmenu)
    Power      = 19,    // a: 0 перезавантажити, 1 вимкнути — системною послідовністю, як стандартне меню; відповідь 1 — почалась
};
enum : u64 { FlagBoot = 1, FlagAfterAlbum = 2, FlagAfterNetwork = 4, FlagNetworkError = 8,
              FlagFromGame = 16,      // HOME у грі: гра призупинена, виділити її
              FlagLock = 32,          // після сну з гри: екран блокування, за ним — назад у гру
              FlagGameFailed = 64, FlagStartFailed = 128,
              FlagOpenSettings = 256, FlagOpenPads = 512,
              FlagUnderLock = 1024 }; // меню стартує під екраном блокування onyxoverlay: без звуку   // з панелі onyxoverlay поверх гри
struct Msg { u32 magic = MAGIC; u32 kind = 0; u64 a = 0, b = 0, c = 0; };
constexpr const char* UI_NRO = "sdmc:/config/onyxshell/onyxshell.nro";
}
