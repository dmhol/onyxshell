#pragma once
#include "gfx.hpp"
#include <switch.h>
#include <string>
#include <vector>

// Фони: кольори, вбудовані анімації і свої файли з SD (картинки й анімовані WebP).
namespace bg {

enum Kind { Solid, Waves, Contours, Stars, Fog, Topo, Cover, Image, Video };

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
// Фон «Обкладинка гри»: картинку дає інтерфейс (App::pumpCovers), тут — плавна зміна однієї на іншу
bool coverWanted();                  // вибрано саме цей фон, і попередня зміна вже завершилась
bool coverReset();                   // фон щойно ввімкнули: потрібна картинка, навіть якщо гра та сама
void setCover(const gfx::Image& img);
bool active();                       // чи є під інтерфейсом щось, крім кольору (тоді малюємо затемнення)
bool dimmable();                     // чи накладати затемнення фону з налаштувань
void shutdown();

// вибір фону
std::string albumFileName(const CapsAlbumFileDateTime& d);   // ім'я файлу для знімка з Альбому
std::string displayName(const std::string& file);
gfx::Image builtinThumb(const Option& o, int w, int h, Color accent, Color ink);   // лише перед кадром (своя текстура)
// Пікселі свого файлу, зменшені так, щоб покривати tw×th. Можна з іншого потоку.
bool filePixels(const Option& o, int tw, int th, int& w, int& h, std::vector<uint8_t>& px);
}
