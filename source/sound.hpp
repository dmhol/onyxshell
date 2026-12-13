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
    Count
};

bool init();          // false — звуків немає (програма працює тихо)
void play(Id id);
void setEnabled(bool on);
void shutdown();
}
