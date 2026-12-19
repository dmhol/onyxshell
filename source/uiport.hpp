#pragma once
// Ядро й меню — два потоки одного процесу. Для ядра меню — як вікно: «відкрити» = показатись, «закрилось» = завмерло.
#include "homeipc.hpp"
namespace uiport {
// ядро
bool open(const homeipc::Msg& init);          // перший раз — запускає потік меню, далі — показує його
void toUi(const homeipc::Msg& m);
bool fromUi(homeipc::Msg& m);
bool parked();                                // меню більше не малює — екран можна віддавати
bool dead();                                  // потік меню скінчився (не піднялась графіка)
// меню
void toCore(const homeipc::Msg& m);
bool fromCore(homeipc::Msg& m);
void park();                                  // сказати ядру, що завмерли
bool takeInit(homeipc::Msg& m, u64 ns);       // дочекатись, поки покажуть знову
bool onUiThread();
}
