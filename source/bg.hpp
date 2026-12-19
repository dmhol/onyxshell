#pragma once
#include "gfx.hpp"
#include "bg_probe.hpp"
#include <switch.h>
#include <functional>
#include <string>
#include <vector>

// Фони: кольори, вбудовані анімації і свої файли з SD (картинки й анімовані WebP).
namespace bg {

enum Kind { Solid, Waves, Contours, Topo, Cover, Image, Video };

struct Option {
    std::string id;      // що зберігаємо в налаштуваннях
    std::string name;    // що показуємо
    Kind kind;
    uint32_t ground;     // базовий колір екрана
    std::string path;    // для своїх файлів
    uint32_t capsule = 0;    // колір капсул (док, вкладки, аватар); 0 — напівпрозорі чорні
    bgprobe::Info info{};    // розміри й формат свого файла
    bool blocked = false;    // файл не читається або не влазить у пам'ять меню: у списку є, поставити не можна
    bool isFile() const { return !path.empty(); }
};

constexpr const char* kDir = "sdmc:/config/onyxshell/backgrounds";

std::vector<Option> scan();          // вбудовані + файли з kDir
void apply(const Option& o);         // завантажує картинку / запускає відео
// Зміна фону без зупинки меню: файл читається в окремому потоці, а доти лишається попередній фон
bool prepare(const Option& o);       // false — потік ще зайнятий попереднім, спитати наступного кадру
bool prepared();
void applyPrepared();
void cancelPrepared();               // передумали: лишається той, що на екрані
void dropCache();                    // список файлів перечитано: їх могли замінити чи видалити
void graphicsReset();                // відеокарту відпустили й підняли: усі текстури фону вже не існують — забути їх
// Нинішній фон одним кадром (лише до кадру): з нього плавно проявляється новий. over — затемнення й решта поверх
gfx::Image snapshot(int w, int h, Color ground, Color accent, Color ink, const std::function<void()>& over);
void draw(float t, Color ground, Color accent, Color ink, bool paused);
// Фон «Обкладинка гри»: картинку дає інтерфейс (App::pumpCovers), тут — плавна зміна однієї на іншу
void pause();                        // меню завмерло: анімований WebP не розпаковувати (далі вирішує draw)
bool coverWanted();                  // вибрано саме цей фон, і попередня зміна вже завершилась
bool coverReset();                   // фон щойно ввімкнули: потрібна картинка, навіть якщо гра та сама
void setCover(const gfx::Image& img);
bool active();                       // чи є під інтерфейсом щось, крім кольору (тоді малюємо затемнення)
bool dimmable();                     // чи накладати затемнення фону з налаштувань

// вибір фону
std::string albumFileName(const CapsAlbumFileDateTime& d);   // ім'я файлу для знімка з Альбому
std::string displayName(const std::string& file);
gfx::Image builtinThumb(const Option& o, int w, int h, Color accent, Color ink);   // лише перед кадром (своя текстура)
// Пікселі свого файлу, зменшені так, щоб покривати tw×th. Можна з іншого потоку.
bool filePixels(const Option& o, int tw, int th, int& w, int& h, std::vector<uint8_t>& px);
}
