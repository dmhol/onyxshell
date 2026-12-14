#pragma once
#include "gfx.hpp"
#include <string>
#include <vector>

// Фони: кольори, вбудовані анімації і свої файли з SD (картинки, GIF, відео).
namespace bg {

enum Kind { Solid, Waves, Contours, Stars, Fog, Topo, Image, Video };

struct Option {
    std::string id;      // що зберігаємо в налаштуваннях
    std::string name;    // що показуємо
    Kind kind;
    uint32_t ground;     // базовий колір екрана
    std::string path;    // для своїх файлів
};

constexpr const char* kDir = "sdmc:/config/onyxshell/backgrounds";

std::vector<Option> scan();          // вбудовані + файли з kDir
void apply(const Option& o);         // завантажує картинку / запускає відео
void draw(float t, Color ground, Color accent, Color ink, bool paused);
bool active();                       // чи є під інтерфейсом щось, крім кольору (тоді малюємо затемнення)
bool dimmable();                     // чи накладати затемнення фону з налаштувань
void dropGpu();
void shutdown();
}
