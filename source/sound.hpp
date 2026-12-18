#pragma once

// Системні звуки HOME-меню: беруться під час роботи з архіву qlaunch.bfsar на самій консолі
// (нічого не копіюється і не поширюється). Якщо архів недоступний — тиша, своїх звуків немає.
namespace snd {

enum Id {
    Move,        // SeGameIconFocus — рух між іграми
    Launch,      // SeGameIconDecide — запуск гри
    Limit,       // SeGameIconLimit — край ряду
    Focus,       // SeBtnFocus — рух по кнопках і пунктах
    Decide,      // SeBtnDecide — натискання кнопки
    Back,        // SeFooterDecideBack — назад
    ToggleOn,    // SeToggleBtnOn
    ToggleOff,   // SeToggleBtnOff
    SliderTick,  // SeSliderTickOver
    DialogOpen,  // SeDialogOpen
    Error,       // SeKeyError
    Touch,       // SeTouch
    Scroll,      // SeGameIconScroll — плитка проїжджає при свайпі / інерції
    AlbumFocus,  // SeAlbumBtnFocus — фокус на значку Альбому
    AppletFocus, // SeAppletBtnFocus — фокус на інших значках меню
    StartAlbum,  // StartupAlbum — відкриття Альбому
    StartCtrl,   // StartupController — відкриття контролерів
    StartSet,    // StartupSet — відкриття налаштувань
    StartSleep,  // StartupSleep — живлення / сон
    MenuFromGame,// StartupMenu_Game — HOME у грі: меню з'являється поверх гри
    MenuFromLock,// StartupMenu_Ent — меню після екрана блокування
    MenuFromApplet, // StartupMenu_Applet — меню після системного вікна
    Resume,      // SeGameIconDecideSupend — продовжити призупинену гру
    EntAlbum,    // EntAlbum — повернення з Альбому
    EntCtrl,     // EntController — повернення з вікна контролерів
    StartLib,    // StartupFlc — відкрити бібліотеку («усе ПЗ»)
    EntLib,      // EntFlc — повернутись з бібліотеки
    LibDecide,   // SeFlcIconDecide — запуск з бібліотеки
    NtfIn,       // SeNtfInImage — з'явилось сповіщення
    AccFocus,    // SeAccountFocus — фокус на профілі
    AccDecide,   // SeAccountDecide — вибір профілю
    NaviFocus,   // SeNaviFocus — рух по розділах налаштувань
    LockIn,      // Se_EntLockInMain — з'явився екран блокування
    UnlockL, UnlockR, UnlockZL, UnlockZR, UnlockStickL, UnlockStickR,
    UnlockPlus, UnlockMinus, UnlockHome, UnlockTouch,   // SeUnlock… — натискання на екрані блокування
    UnlockReset, // SeUnlockReset — натиснуто іншу кнопку, відлік заново
    Unlock,      // SeUnlock — розблоковано
    StartShop,   // StartupShop — кнопка eShop; у нас — Kefir Hub / hbmenu у доці
    Count
};

bool init();          // false — звуків немає (програма працює тихо)
void play(Id id);
void setEnabled(bool on);
void fadeForPower();
void suspend();       // закрити аудіопристрій (перед Альбомом)
void expect();                            // зараз буде start() в іншому потоці: звуки до його кінця — запам'ятати
bool start();                              // init() + зіграти те, що просили тим часом
void fadeForClose();                      // інтерфейс закривається: звук затухає паралельно
void resume();
void shutdown();
}
