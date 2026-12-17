#pragma once
#include <string>

namespace update {
enum State { Idle, Checking, Latest, Available, Failed };
void start();                // раз на добу перевірити останній реліз на GitHub (у фоні)
void checkNow();             // перевірити зараз (пункт у налаштуваннях)
State status();              // стан останньої перевірки за цей запуск
void stop();                 // перед виходом інтерфейсу: дочекатися фонової перевірки
std::string available();     // версія новіша за поточну або порожньо
}
