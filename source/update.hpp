#pragma once
#include <string>

namespace update {
void start();                // раз на добу перевірити останній реліз на GitHub (у фоні)
void stop();                 // перед виходом інтерфейсу: дочекатися фонової перевірки
std::string available();     // версія новіша за поточну або порожньо
}
