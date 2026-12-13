#pragma once
#include <switch.h>
#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <functional>

// Системний шар: усе, що звертається до сервісів консолі. UI про libnx нічого не знає.
namespace sys {

struct Game {
    u64 id = 0;
    std::string name, version;
    std::vector<u8> iconJpg;     // сира іконка з гри; текстуру робить UI на головному потоці
    u64 lastPlayed = 0;          // POSIX, 0 — не запускалась
    u64 playMinutes = 0;
    u32 launches = 0;
    u8 startupUser = 0;          // NACP StartupUserAccount: 0 — профіль не потрібен
};

// Список ігор вантажиться у фоновому потоці: ns + pdm.
void startLoadingGames(AccountUid user);
bool gamesReady();
std::vector<Game> takeGames();            // забирає готовий список (один раз після кожного завантаження)
void refreshStats(std::vector<Game>& games, AccountUid user);

struct Power { int percent = 0; bool charging = false; bool charger = false; bool docked = false; };
Power power();

struct Net { bool wifiEnabled = true; bool connected = false; int bars = 0; };
Net net();

struct Pads {
    bool handheld = true;                 // Joy-Con на консолі — нічого не показуємо
    bool left = false, right = false, pro = false;
    int leftBat = 0, rightBat = 0, proBat = 0;   // 0..4
    bool any() const { return left || right || pro; }
};
Pads pads();

bool  hasBrightness();  float brightness();  void setBrightness(float v);
bool  hasVolume();      float volume();      void setVolume(float v);
bool  wifiEnabled();    void  setWifi(bool on);
bool  bluetoothEnabled(); void setBluetooth(bool on);

float temperatureC();
void  storage(NcmStorageId id, s64& freeB, s64& totalB);
std::string firmware();
std::string atmosphere();
bool  rebootGoesToPayload();             // є atmosphere/reboot_payload.bin

struct User { AccountUid uid{}; std::string name; std::vector<u8> avatarJpg; };
std::vector<User> users();
AccountUid lastUser();

bool deleteGame(u64 id);                  // повністю прибрати гру з консолі (як «Видалити програму» в стандартному меню)
bool canLaunch();                         // лише в режимі програми (не аплета)
bool launch(u64 id);
void reboot();
void shutdown();

bool keyboard(std::string& inout, const char* guide);
void showControllers();
void showAlbum();
// Поки відкрите системне вікно (клавіатура, Альбом, контролери…), викликається цей «насос» повідомлень;
// якщо він повертає true (натиснуто HOME) — вікно просимо закритися, як у стандартному меню.
void setAppletPump(std::function<bool()> pump);

// ---- налаштування консолі (свої екрани) ----
std::string deviceName();               void setDeviceName(const std::string& n);
struct Sleep { int handheld = 2, console = 0; bool media = false, wakeOnPower = true; };   // плани — як SetSysHandheldSleepPlan / SetSysConsoleSleepPlan
Sleep sleepSettings();                  void setSleepSettings(const Sleep& s);
bool  albumOnSd();                      void setAlbumOnSd(bool sd);
bool  nfcEnabled();                     void setNfc(bool on);
bool  usb3Enabled();                    void setUsb3(bool on);
bool  autoUpdate();                     void setAutoUpdate(bool on);         // автооновлення ігор
bool  autoDownload();                   void setAutoDownload(bool on);       // автозавантаження куплених ігор
bool  infoUpload();                     void setInfoUpload(bool on);         // надсилати дані про консоль
std::vector<u64> languages();           u64 language();                      void setLanguage(u64 code);
std::string languageName(u64 code);
std::string region();
std::string serial();
std::string ssid();                     // "" — не підключено
std::string ipAddress();
std::string macAddress();

// ---- системні вікна, як є ----
int  connectNetwork();                  // 1 — вікно показано, 0 — уже підключено, -1 — помилка
bool createUser();
bool editUserName(AccountUid uid);
bool editUserIcon(AccountUid uid);
bool updateControllers();
enum Amiibo { AmiiboOwner, AmiiboErase, AmiiboRestore, AmiiboFormat };
bool showAmiibo(Amiibo what);

// ---- яке HOME-меню запускається ----
// onyxshell як HOME-меню — це atmosphere/contents/0100000000001000/exefs.nsp.
// Вимкнення перейменовує його в exefs.nsp.off: після перезавантаження стартує оригінальне меню.
enum class Home { Shell, Original, NotInstalled };
Home homeState();
bool useOriginalHome();                 // exefs.nsp -> exefs.nsp.off
bool useShellHome();                    // exefs.nsp.off -> exefs.nsp

// ---- сумісність з утилітами на SD ----
u64  overlayCombo();                    // комбінація Ultrahand/Tesla (config/ultrahand|tesla/config.ini), 0 — немає
struct HblKey { u64 key = 0; bool needHeld = false; };   // needHeld — hbmenu відкривається з Альбому лише з утриманою кнопкою
HblKey hblKey();                        // atmosphere/config/override_config.ini, [hbl_config] override_key
std::string keyName(u64 key);
u64  usedMemoryMB();                    // скільки з купи реально зайнято зараз (malloc)
u64  peakMemoryMB();                    // найбільше, скільки купа виростала (з цього рахуємо розмір для HOME-меню)
u64  reservedMemoryMB();                // скільки купи виділено процесу при старті

void vibrateTick();
void vibratePress();
void vibrateUpdate();                     // кожен кадр: гасить вібрацію після короткого імпульсу

void init();
void exit();

void log(const char* fmt, ...);           // sdmc:/config/onyxshell/shell.log
u64 albumCount();                         // скільки знімків/відео в Альбомі (SD + пам'ять) — для сповіщення «знімок збережено»

#ifdef NXS_QLAUNCH
// ---- режим заміни HOME-меню (системний аплет) ----
namespace game {
    int  start(u64 id, u8 startupUser);   // 1 — запущено, 0 — вибір гравця скасовано, -1 — помилка
    bool active();                        // гра запущена (на екрані чи призупинена)
    u64  id();
    void toForeground();                  // повернутися в гру
    void close();                         // закрити гру
    int  poll();                          // -1 — нічого; інакше гра завершилась (код причини)
}
void menuToForeground();
bool homeButtonInit();                    // подія кнопки HOME від hid:sys — приходить і тоді, коли на екрані гра
bool homeButtonPressed();                 // true один раз на кожне натискання
void sleepNow();
int  popGeneralChannel();                 // id повідомлення від системи (2 — HOME), -1 — нічого
#endif
}
