#pragma once
#include <switch.h>
#include <cstdint>
#include <vector>

// Обкладинки розпаковує окремий потік на іншому ядрі процесора: у головному одна JPEG-картинка коштує кілька мілісекунд,
// і під час гортання великої бібліотеки кадри губились. Головному потоку лишається тільки завантажити готові пікселі в текстуру.
namespace covers {
struct Done { u64 key = 0; int w = 0, h = 0; uint32_t tone = 0; std::vector<uint8_t> px; bool blur = false; };   // px порожній — картинка зіпсована
bool request(u64 key, const std::vector<u8>& jpg, bool blur = false);   // blur — розмитий фон (cover_blur.hpp) замість самої обкладинки; false — черга повна: спитати в наступному кадрі
bool pop(Done& d);
void stop();
}
