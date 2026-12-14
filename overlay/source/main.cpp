// onyxoverlay — заміна системного оверлея (overlayDisp, 010000000000100C): працює як OverlayApplet.
// Система сама запускає його на старті й шле йому утримання HOME (21), утримання живлення (23/24), коротке HOME (20)
// і сповіщення ovln (гучність, заряд, знімки). Поруч з Ultrahand / Tesla, нічого в них не змінюючи.
// Відкат: python tools/home.py off або видалити теку atmosphere/contents/010000000000100C — повернеться системний оверлей.
// Відкрити: утримати HOME у грі (onyxshell як HOME-меню подає сигнал через службу «onyx:ov») або свайп униз від верхнього краю (як в Android).
// Сховати: B, свайп угору, HOME, кнопка живлення, торкання поза панеллю. Це єдина панель керування — і в меню, і в грі.
#include <switch.h>
#include <cmath>
#include <cstring>
#include <cstdio>
#include "../../source/style.hpp"
using namespace style;
#include <cstdlib>
#include <cstdarg>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>
#include "gfx.hpp"
#include "ovln.hpp"
#include "../../source/haptics.hpp"
#include "../../source/theme.hpp"
#include "osnd.hpp"
#include "splash.hpp"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION

using namespace gfx;

extern "C" {
u32 __nx_applet_type = AppletType_OverlayApplet;

// Пам'ять служби — з системного пулу, тож купа своя й невелика (кадри, шрифти, кеш літер).
void __libnx_initheap(void) {
    static char heap[0xE00000];   // 14 МБ (більше системний оверлей не отримує): два буфери шару 1280×768 RGBA8888 (7,9 МБ), смуга 520×720 (1,5 МБ), шрифти, латки GIF
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    fake_heap_start = heap;
    fake_heap_end = heap + sizeof heap;
}
u32 __nx_fs_num_sessions = 1;
u32 __nx_nv_transfermem_size = 0x40000;
ViLayerFlags __nx_vi_stray_layer_flags = (ViLayerFlags)0;

static bool okLbl, okAud, okNifm, okTs, okTime, okPminfo, okPsm;

void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    appletInitialize();                 // ми — системний оверлей: без цього система не шле повідомлень
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
    }
    fsInitialize();
    fsdevMountSdmc();
    hidInitialize();
    hidsysInitialize();
    pmdmntInitialize();
    okPminfo = R_SUCCEEDED(pminfoInitialize());
    okLbl = R_SUCCEEDED(lblInitialize());
    okAud = R_SUCCEEDED(audctlInitialize());
    okNifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_System));
    okTs = R_SUCCEEDED(tsInitialize());
    okTime = R_SUCCEEDED(timeInitialize());
    okPsm = R_SUCCEEDED(psmInitialize());
    // sm не закриваємо: своя служба «onyx:ov», шар зображення і назва гри — пізніше
}

void __appExit(void) {
    if (okPsm) psmExit();
    if (okTime) timeExit();
    if (okTs) tsExit();
    if (okNifm) nifmExit();
    if (okAud) audctlExit();
    if (okLbl) lblExit();
    if (okPminfo) pminfoExit();
    pmdmntExit();
    hidsysExit();
    hidExit();
    fsdevUnmountAll();
    fsExit();
    setsysExit();
    appletExit();
    smExit();
}
}

// журнал оверлея: що прийшло від системи (повідомлення, сповіщення ovln, фоновий потік заставки)
static Mutex g_logMtx;
void olog(const char* fmt, ...) {
    mutexLock(&g_logMtx);
    FILE* f = fopen("sdmc:/config/onyxshell/overlay.log", "a");
    if (f) {
        char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
        fprintf(f, "[%8lu] %s\n", (unsigned long)(armTicksToNs(armGetSystemTick()) / 1000000ULL), b);
        fclose(f);
    }
    mutexUnlock(&g_logMtx);
}

namespace {
// ---------- кольори (як в onyxshell) ----------
const Col INK = rgb(0xece8e1), INK2 = rgb(0xa8a39b), INK3 = rgb(0x77726b);
// Скло (без розмиття): панель — напівпрозорий темний шар, крізь нього видно гру чи меню; картки — світлі напівпрозорі шари.
// Так немає великих рівних темно-сірих площ, які на OLED «зернять».
const Col PANEL = rgb(0x000000, .96f),   /* крізь панель гру видно лише ледь-ледь */ CARD = rgb(0xffffff, .09f), CARD2 = rgb(0xffffff, .15f), LINE = rgb(0xffffff, .10f);
Col ACCENT = rgb(0x6b9bff);                                      // колір акценту оболонки (theme.ini), читається при кожному відкритті
const Col DARK = rgb(C_ON_INK), TRACK = rgb(0xffffff, .22f), ON = rgb(C_ON);

// ---------- пружина для анімацій ----------
struct Spring {
    float x = 0, v = 0;
    // Дрібні кроки по 4 мс: кадр програмного рендера буває ~50 мс, і один великий крок робив пружину нестійкою —
    // коливання росли замість затухати, панель «скакала» без кінця.
    void step(float target, float dt, float freq, float damping) {
        const float w = 2 * float(M_PI) * freq;
        const int n = std::max(1, int(std::ceil(dt / .004f)));
        const float h = dt / n;
        for (int i = 0; i < n; i++) { v += (-w * w * (x - target) - 2 * damping * w * v) * h; x += v * h; }
    }
    bool moving(float target) const { return std::fabs(x - target) > .002f || std::fabs(v) > .01f; }
};

// ---------- мова: та сама, що в onyxshell (config.ini, lang=0 — українська, 1 — English) ----------
int g_lang = 0;
void loadLang() {
    g_lang = 0;
    if (FILE* f = fopen("sdmc:/config/onyxshell/config.ini", "r")) {
        char line[128];
        while (fgets(line, sizeof line, f)) if (!strncmp(line, "lang=", 5)) g_lang = atoi(line + 5);
        fclose(f);
    }
}
const char* T(const char* uk) {
    static const char* const EN[][2] = {
    { " ГБ", " GB" },
    { "Автояскравість", "Auto-brightness" },
    { "Вимкнено", "Off" },
    { "Вільно на SD", "Free on SD" },
    { "Головна", "Home" },
    { "Гра працює", "Running" },
    { "За датчиком світла", "Uses the light sensor" },
    { "Звук і екран", "Sound & screen" },
    { "Літак", "Airplane" },
    { "Мережа", "Network" },
    { "Не підключено", "Not connected" },
    { "Продуктивність", "Performance" },
    { "Підключено", "Connected" },
    { "Режим польоту", "Airplane mode" },
    { "Сховати", "Hide" },
    { "Контролери", "Controllers" }, { "Сон", "Sleep" }, { "Закрити гру", "Close game" },
    { "Налаштування", "Settings" }, { "Живлення", "Power" }, { "Сповіщення", "Notifications" },
    { "Сповіщень немає", "No notifications" }, { "Перезавантажити", "Restart" }, { "Вимкнути", "Power off" }, { "Очистити всі", "Clear all" }, { "Змінити хват і порядок", "Change grip and order" },
    { "Закрити гру?", "Close the game?" }, { "Ні", "No" }, { "Так", "Yes" }, { "Очистити все", "Clear all" }, { "ГБ", "GB" },
    { "Режим сну", "Sleep mode" }, { "Заряджено", "Charged" }, { "Заряджається", "Charging" }, { "Низький заряд", "Battery low" },
    { "Знімок збережено", "Screenshot saved" }, { "Знімок не вдався", "Screenshot failed" }, { "Відео збережено", "Video saved" }, { "Відео не вдалося", "Video failed" },
    { "Температура", "Temperature" },
    };
    if (g_lang != 1) return uk;
    for (auto& e : EN) if (!strcmp(e[0], uk)) return e[1];
    return uk;
}

// ---------- система ----------
// Команди ядру onyxcore: підключення до його служби і є командою (закрити гру, сон, налаштування, живлення, контролери)
bool coreCommand(const char* name) {
    Service s;
    u8 has = 0;                                                 // Atmosphère sm 65100: без цього smGetService чекав би вічно, якщо служби немає
    const SmServiceName sn = smEncodeName(name);
    if (R_FAILED((hosversionAtLeast(12, 0, 0) ? tipcDispatchInOut(smGetServiceSessionTipc(), 65100, sn, has)   /* з fw 12 sm говорить TIPC */ : serviceDispatchInOut(smGetServiceSession(), 65100, sn, has))) || !has) return false;
    if (R_FAILED(smGetService(&s, name))) return false;
    serviceClose(&s);
    return true;
}

// Сповіщення пише onyxshell: sdmc:/config/onyxshell/notifs.txt, рядки «час<TAB>текст», найновіше першим
struct Notif { std::string time, msg; };
std::vector<Notif> loadNotifs() {
    std::vector<Notif> out;
    if (FILE* f = fopen("sdmc:/config/onyxshell/notifs.txt", "r")) {
        char line[512];
        while (fgets(line, sizeof line, f) && out.size() < 30) {
            std::string l(line);
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
            const size_t t = l.find('\t');
            if (t == std::string::npos) continue;
            out.push_back({ l.substr(0, t), l.substr(t + 1) });
        }
        fclose(f);
    }
    return out;
}

Result enableInput(bool enable, u64 aruid) {                   // hid:sys 503: кому з процесів іти кнопкам
    const struct { u8 permit; u64 aruid; } in = { enable, aruid };
    return serviceDispatchIn(hidsysGetServiceSession(), 503, in);
}

void takeInput(bool overlay) {                                   // поки панель відкрита — кнопки лише їй, а не грі
    u64 pid = 0;
    for (u64 id = 0x0100000000001000ULL; id < 0x0100000000001020ULL; id++) {
        if (id == 0x010000000000100CULL) continue;               // це ми самі
        pid = 0;
        if (R_SUCCEEDED(pmdmntGetProcessId(&pid, id)) && pid) enableInput(!overlay, pid);
    }
    pid = 0;
    if (R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid)) && pid) enableInput(!overlay, pid);
    enableInput(true, 0);
}

// Запобіжник: два старти поспіль без 15 с стабільної роботи — вимикаємо себе й перезавантажуємось у системний оверлей.
const char* kOvlGuard = "sdmc:/config/onyxshell/ovl_guard";
void bootGuard() {
    int n = 0;
    if (FILE* f = fopen(kOvlGuard, "r")) { if (fscanf(f, "%d", &n) != 1) n = 0; fclose(f); }
    if (n >= 2) {
        olog("boot guard: %d failed starts -> back to the system overlay", n);
        rename("sdmc:/atmosphere/contents/010000000000100C/exefs.nsp", "sdmc:/atmosphere/contents/010000000000100C/exefs.nsp.off");
        if (FILE* f = fopen(kOvlGuard, "w")) { fputs("0", f); fclose(f); }
        if (R_SUCCEEDED(bpcInitialize())) bpcRebootSystem();
        for (;;) svcSleepThread(1'000'000'000ULL);
    }
    if (FILE* f = fopen(kOvlGuard, "w")) { fprintf(f, "%d", n + 1); fclose(f); }
}
void bootOk() { if (FILE* f = fopen(kOvlGuard, "w")) { fputs("0", f); fclose(f); } }

float brightness() { float v = .5f; if (okLbl) lblGetCurrentBrightnessSetting(&v); return v; }
void setBrightness(float v) { if (okLbl) lblSetCurrentBrightnessSetting(std::clamp(v, 0.f, 1.f)); }
bool autoBrightness() { bool b = false; if (okLbl) lblIsAutoBrightnessControlEnabled(&b); return b; }
void setAutoBrightness(bool on) { if (okLbl) { if (on) lblEnableAutoBrightnessControl(); else lblDisableAutoBrightnessControl(); } }
float volume() { float v = .5f; if (okAud) audctlGetSystemOutputMasterVolume(&v); return v; }
void setVolume(float v) { if (okAud) audctlSetSystemOutputMasterVolume(std::clamp(v, 0.f, 1.f)); }
bool wifiOn() { bool e = true; if (okNifm) nifmIsWirelessCommunicationEnabled(&e); return e; }
void setWifi(bool on) { if (okNifm) nifmSetWirelessCommunicationEnabled(on); }
int wifiBars() {                                                 // 0..3 — як у верхній панелі оболонки
    NifmInternetConnectionType t; u32 s = 0; NifmInternetConnectionStatus st;
    if (!okNifm || R_FAILED(nifmGetInternetConnectionStatus(&t, &s, &st)) || st != NifmInternetConnectionStatus_Connected) return 0;
    return int(std::min<u32>(3, s));
}
u32 batteryPct() { u32 p = 100; if (okPsm) psmGetBatteryChargePercentage(&p); return p; }
bool charging() { PsmChargerType c = PsmChargerType_Unconnected; if (okPsm) psmGetChargerType(&c); return c != PsmChargerType_Unconnected; }
bool docked() { return appletGetOperationMode() == AppletOperationMode_Console; }
bool hapticsOn() {                                               // як в оболонці: config.ini haptics=
    bool on = true;
    if (FILE* f = fopen("sdmc:/config/onyxshell/config.ini", "r")) {
        char line[128];
        while (fgets(line, sizeof line, f)) if (!strncmp(line, "haptics=", 8)) on = atoi(line + 8) != 0;
        fclose(f);
    }
    return on;
}
bool soundsOn() {                                                // як в оболонці: config.ini sounds=
    bool on = true;
    if (FILE* f = fopen("sdmc:/config/onyxshell/config.ini", "r")) {
        char line[128];
        while (fgets(line, sizeof line, f)) if (!strncmp(line, "sounds=", 7)) on = atoi(line + 7) != 0;
        fclose(f);
    }
    return on;
}
// Системне сповіщення (знімок, заряд…) — і в список вкладки «Сповіщення», найновіше першим (той самий файл, що пише onyxshell)
void addNotif(const std::string& msg, const std::string& time) {
    std::vector<std::string> lines;
    if (FILE* f = fopen("sdmc:/config/onyxshell/notifs.txt", "r")) {
        char line[512];
        while (fgets(line, sizeof line, f) && lines.size() < 29) lines.push_back(line);
        fclose(f);
    }
    if (FILE* f = fopen("sdmc:/config/onyxshell/notifs.txt", "w")) {
        fprintf(f, "%s\t%s\n", time.c_str(), msg.c_str());
        for (auto& l : lines) fputs(l.c_str(), f);
        fclose(f);
    }
}
bool btOn() { bool e = true; setsysGetBluetoothEnableFlag(&e); return e; }
void setBt(bool on) { setsysSetBluetoothEnableFlag(on); }

float temperature() {
    if (!okTs) return 0;
    if (hosversionAtLeast(14, 0, 0)) {
        TsSession s; float t = 0;
        if (R_SUCCEEDED(tsOpenSession(&s, TsDeviceCode_LocationExternal))) { tsSessionGetTemperature(&s, &t); tsSessionClose(&s); }
        return t;
    }
    s32 t = 0; tsGetTemperature(TsLocation_External, &t); return float(t);
}

void sdSpace(s64& freeB, s64& totalB) {
    freeB = totalB = 0;
    FsFileSystem* fs = fsdevGetDeviceFileSystem("sdmc");
    if (fs) { fsFsGetFreeSpace(fs, "/", &freeB); fsFsGetTotalSpace(fs, "/", &totalB); }
}

std::string clockNow() {
    u64 t = 0;
    if (!okTime || R_FAILED(timeGetCurrentTime(TimeType_LocalSystemClock, &t))) return "";
    TimeCalendarTime c; TimeCalendarAdditionalInfo ai;
    if (R_FAILED(timeToCalendarTimeWithMyRule(t, &c, &ai))) return "";
    char b[8]; snprintf(b, sizeof b, "%02d:%02d", c.hour, c.minute);
    return b;
}

// Гра, що працює зараз: назва й обкладинка (JPEG із контрольних даних, у рідному розмірі).
struct GameInfo { std::string name; std::vector<u8> icon; int iw = 0, ih = 0; };
GameInfo gameInfo() {
    GameInfo gi;
    u64 pid = 0, tid = 0;
    if (R_FAILED(pmdmntGetApplicationProcessId(&pid)) || !okPminfo || R_FAILED(pminfoGetProgramId(&tid, pid))) return gi;
    if (R_SUCCEEDED(nsInitialize())) {
        auto* d = (NsApplicationControlData*)malloc(sizeof(NsApplicationControlData));
        u64 sz = 0;
        if (d && R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, tid, d, sizeof(*d), &sz))) {
            NacpLanguageEntry* e = nullptr;
            if (R_SUCCEEDED(nacpGetLanguageEntry(&d->nacp, &e)) && e) gi.name = e->name;
            const int jsz = int(sz) - int(sizeof(d->nacp));
            int w = 0, h = 0, n = 0;
            if (jsz > 0)
                if (u8* px = stbi_load_from_memory(d->icon, jsz, &w, &h, &n, 4)) {
                    // рідний розмір (256×256): картку лише зменшуємо — так вона чітка і в панелі, і на екрані запуску
                    gi.icon.assign(px, px + size_t(w) * h * 4); gi.iw = w; gi.ih = h;
                    stbi_image_free(px);
                }
        }
        free(d);
        nsExit();
    }
    return gi;
}

// ---------- стан панелі ----------
// Панель керування (як Quick Access у Steam Deck): справа на всю висоту, зліва смуга вкладок («Швидкі», «Сповіщення»),
// внизу смуги — Налаштування й Живлення. Одна й та сама панель і в меню, і в грі; лаунчер лише відкриває її.
enum Row { RGame, RTiles1, RTiles2, RVol, RBright, RClear };
enum Tile { TWifi, TBt, TPlane, TPads, TILES };
constexpr int TABS = 2;                                           // 0 — швидкі, 1 — сповіщення

// Розмітка шару 520×720 (у пікселях екрана 1280×720)
constexpr float LX = 1280 - gfx::W;                               // де стоїть панель на екрані
constexpr float RAIL = 84, MX0 = RAIL + 22, MX1 = gfx::W - 22, MW = MX1 - MX0;

struct Hit { float x, y, w, h; int kind, row, col; };          // kind: 0 пункт, 1 вкладка, 2 пункт живлення, 3 смуга (налаштування/живлення)
struct Ui {
    int tab = 0, row = 0, col = 0;
    bool rail = false; int railI = 0;                             // фокус на смузі: 0..1 вкладки, 2 налаштування, 3 живлення
    bool confirm = false;                                         // «Закрити гру?» на картці
    std::vector<int> rows;
    float bright = .5f, vol = .5f, temp = 0;
    bool wifi = true, bt = true, plane = false, autoB = false, charging = false, docked = false;
    int bars = 0; u32 pct = 100;
    s64 sdFree = 0, sdTotal = 0;
    GameInfo game; std::string clock;
    float tileFill[TILES] = {}, brightShown = .5f, volShown = .5f, autoFill = 0, knobB = 0, knobV = 0;
    Spring slide, tabSel, ring[5], pop[TILES], cardPop{ 1.f, 0.f }, confA;
    Spring press[16];                                             // «підстрибування» при натисканні: 0 картка, 1 ✕, 2–3 Ні/Так, 4–7 смуга, 8 очистити, 9–11 живлення
    std::vector<Notif> notifs;
    bool power = false; int prow = 0;
    bool ringInit = false;
    std::vector<Hit> hits;
    int dragRow = -1;
} ui;
float pressK(int k) { return 1.f + ui.press[k].x * .03f; }      // масштаб кнопки, що «підстрибує»
void pressFx(int k) { ui.press[k].v = -2.5f; }

void buildRows() {
    ui.rows.clear();
    if (ui.tab == 0) {
        if (!ui.game.name.empty()) ui.rows.push_back(RGame);
        ui.rows.push_back(RTiles1); ui.rows.push_back(RTiles2); ui.rows.push_back(RVol); ui.rows.push_back(RBright);
    } else if (!ui.notifs.empty()) ui.rows.push_back(RClear);
    if (ui.rows.empty()) ui.rail = true;                          // нема пунктів — фокус на смузі
    ui.row = std::clamp(ui.row, 0, std::max(0, int(ui.rows.size()) - 1));
}
int colsOf(int row) { return row == RClear || row == RVol ? 1 : 2; }

void refresh() {
    ui.bright = brightness(); ui.vol = volume(); ui.autoB = autoBrightness();
    ui.wifi = wifiOn(); ui.bt = btOn(); ui.plane = !ui.wifi && !ui.bt; ui.bars = wifiBars();
    ui.pct = batteryPct(); ui.charging = charging(); ui.docked = docked();
    sdSpace(ui.sdFree, ui.sdTotal);
    ui.clock = clockNow();
    ui.temp = temperature();
}

bool tileOn(int t) { return t == TWifi ? ui.wifi : t == TBt ? ui.bt : t == TPlane ? ui.plane : false; }
void toggleTile(int t) {
    if (t == TWifi) { ui.wifi = !ui.wifi; setWifi(ui.wifi); if (ui.wifi) ui.plane = false; }
    else if (t == TBt) { ui.bt = !ui.bt; setBt(ui.bt); if (ui.bt) ui.plane = false; }
    else if (t == TPlane) { ui.plane = !ui.plane; setWifi(!ui.plane); setBt(!ui.plane); ui.wifi = ui.bt = !ui.plane; }
    if (t >= 0 && t < TILES) ui.pop[t].v = -2.5f;                 // плитка «підстрибує», як у меню
}

// ---------- значки (k — масштаб: 1 ≈ 22 px) ----------
void iconWifi(float cx, float cy, Col c, float k = 1, int lit = 3, Col dim = Col{ 0, 0, 0, 0 }) {
    for (int i = 1; i <= 3; i++) arc(cx, cy + 7 * k, (4.5f * i + 1.5f) * k, -3 * float(M_PI) / 4, -float(M_PI) / 4, 2.4f * k, i <= lit ? c : dim);
}
void iconBt(float cx, float cy, Col c, float k = 1) {
    const float w = 2.f * k;
    line(cx - 5 * k, cy - 5 * k, cx + 5 * k, cy + 5 * k, w, c); line(cx + 5 * k, cy + 5 * k, cx, cy + 10 * k, w, c); line(cx, cy + 10 * k, cx, cy - 10 * k, w, c);
    line(cx, cy - 10 * k, cx + 5 * k, cy - 5 * k, w, c); line(cx + 5 * k, cy - 5 * k, cx - 5 * k, cy + 5 * k, w, c);
}
void iconPlane(float cx, float cy, Col c, float k = 1) {
    line(cx, cy - 10 * k, cx, cy + 7 * k, 3 * k, c);
    tri(cx - 11 * k, cy + 3 * k, cx, cy - 4 * k, cx, cy + 1.5f * k, c); tri(cx + 11 * k, cy + 3 * k, cx, cy - 4 * k, cx, cy + 1.5f * k, c);
    tri(cx - 5 * k, cy + 10 * k, cx, cy + 6 * k, cx, cy + 8.5f * k, c); tri(cx + 5 * k, cy + 10 * k, cx, cy + 6 * k, cx, cy + 8.5f * k, c);
}
void iconPad(float cx, float cy, Col c, float k = 1) {
    roundStroke(cx - 11 * k, cy - 7 * k, 22 * k, 14 * k, 7 * k, 2 * k, c);
    line(cx - 6 * k, cy - 3 * k, cx - 6 * k, cy + 3 * k, 2 * k, c); line(cx - 9 * k, cy, cx - 3 * k, cy, 2 * k, c);
    circle(cx + 5 * k, cy - 1 * k, 1.6f * k, c); circle(cx + 8 * k, cy + 2 * k, 1.6f * k, c);
}
void iconSpeaker(float cx, float cy, Col c, float k = 1) {
    rect(cx - 8 * k, cy - 4 * k, 5 * k, 8 * k, c);
    tri(cx - 4 * k, cy - 4 * k, cx + 3 * k, cy - 9 * k, cx + 3 * k, cy + 9 * k, c); tri(cx - 4 * k, cy - 4 * k, cx + 3 * k, cy + 9 * k, cx - 4 * k, cy + 4 * k, c);
    arc(cx + 4 * k, cy, 7 * k, -float(M_PI) / 4, float(M_PI) / 4, 1.9f * k, c);
}
void iconSun(float cx, float cy, Col c, float k = 1) {
    roundStroke(cx - 4.5f * k, cy - 4.5f * k, 9 * k, 9 * k, 4.5f * k, 1.9f * k, c);
    for (int i = 0; i < 8; i++) { const float a = i * float(M_PI) / 4; line(cx + std::cos(a) * 7.5f * k, cy + std::sin(a) * 7.5f * k, cx + std::cos(a) * 10 * k, cy + std::sin(a) * 10 * k, 1.9f * k, c); }
}
void iconGrid(float cx, float cy, Col c, float k = 1) {
    for (int i = 0; i < 4; i++) roundStroke(cx + ((i & 1) ? 1.5f : -8.5f) * k, cy + ((i & 2) ? 1.5f : -8.5f) * k, 7 * k, 7 * k, 2 * k, 1.9f * k, c);
}
void iconBell(float cx, float cy, Col c, float k = 1) {
    arc(cx, cy - 1 * k, 6 * k, float(M_PI), 2 * float(M_PI), 1.9f * k, c);
    line(cx - 6 * k, cy - 1 * k, cx - 6 * k, cy + 5 * k, 1.9f * k, c); line(cx + 6 * k, cy - 1 * k, cx + 6 * k, cy + 5 * k, 1.9f * k, c);
    line(cx - 8.5f * k, cy + 6 * k, cx + 8.5f * k, cy + 6 * k, 1.9f * k, c);
    arc(cx, cy + 8 * k, 2.2f * k, 0, float(M_PI), 1.9f * k, c);
}
void iconGear(float cx, float cy, Col c, float k = 1) {            // легка шестерня: кільце, вісім коротких зубців, порожнина й втулка
    for (int i = 0; i < 8; i++) {
        const float a = i * float(M_PI) / 4;
        line(cx + std::cos(a) * 7.6f * k, cy + std::sin(a) * 7.6f * k, cx + std::cos(a) * 9.6f * k, cy + std::sin(a) * 9.6f * k, 2.9f * k, c);
    }
    roundStroke(cx - 8 * k, cy - 8 * k, 16 * k, 16 * k, 8 * k, 2 * k, c);
    roundStroke(cx - 2.7f * k, cy - 2.7f * k, 5.4f * k, 5.4f * k, 2.7f * k, 1.8f * k, c);
}
void iconPower(float cx, float cy, Col c, float k = 1) {
    arc(cx, cy + 1 * k, 8.5f * k, -float(M_PI) / 2 + .75f, 3 * float(M_PI) / 2 - .75f, 2.1f * k, c);
    line(cx, cy - 10 * k, cx, cy - 1 * k, 2.1f * k, c);
}
void iconMoon(float cx, float cy, Col c, Col bg, float k = 1) {   // серп контуром (як інші лінійні значки): дві дуги
    (void)bg;
    const float R = 8.5f * k, ox = 4.5f * k, oy = -3.5f * k, r2 = 7.5f * k, w = 2.1f * k;
    const float d = std::sqrt(ox * ox + oy * oy), a0 = std::atan2(oy, ox);
    const float h = std::acos(std::clamp((R * R + d * d - r2 * r2) / (2 * R * d), -1.f, 1.f));
    const float h2 = std::acos(std::clamp((r2 * r2 + d * d - R * R) / (2 * r2 * d), -1.f, 1.f));
    arc(cx, cy, R, a0 + h, a0 + 2 * float(M_PI) - h, w, c);                           // зовнішній край
    arc(cx + ox, cy + oy, r2, a0 + float(M_PI) - h2, a0 + float(M_PI) + h2, w, c);    // внутрішній край
}
void iconRestart(float cx, float cy, Col c, float k = 1) {
    arc(cx, cy, 8 * k, -float(M_PI) * .35f, float(M_PI) * 1.45f, 2.1f * k, c);
    tri(cx + 4 * k, cy - 11 * k, cx + 10 * k, cy - 6 * k, cx + 3 * k, cy - 4 * k, c);
}
void iconCross(float cx, float cy, Col c, float k = 1) {
    line(cx - 5.5f * k, cy - 5.5f * k, cx + 5.5f * k, cy + 5.5f * k, 2.2f * k, c);
    line(cx + 5.5f * k, cy - 5.5f * k, cx - 5.5f * k, cy + 5.5f * k, 2.2f * k, c);
}
void iconBell(float cx, float cy, Col c, float k);
void iconOsd(int kind, float cx, float cy, Col c) {               // плашки сповіщень: 0 камера, 1 батарея, 2 заряджання, 3 відео, 4 дзвіночок
    if (kind == 4) { iconBell(cx, cy, c, 1.1f); return; }
    if (kind == 0 || kind == 3) {
        roundStroke(cx - 11, cy - 7, 22, 15, 4, 2, c);
        if (kind == 0) { roundStroke(cx - 4, cy - 3.5f, 8, 8, 4, 1.9f, c); round(cx - 5, cy - 10, 10, 4, 1.5f, c); }
        else tri(cx + 11, cy, cx + 15, cy - 4, cx + 15, cy + 4, c);
        return;
    }
    roundStroke(cx - 12, cy - 6, 22, 12, 3, 2, c);
    rect(cx + 10, cy - 2.5f, 2.5f, 5, c);
    if (kind == 2) { tri(cx + 1, cy - 5, cx - 4, cy + 1, cx, cy + 1, c); tri(cx - 1, cy + 5, cx + 4, cy - 1, cx, cy - 1, c); }
    else rect(cx - 9, cy - 3, 4, 6, c);
}
void glyphKey(const char* k, float cx, float cy) {                 // тиха позначка кнопки (L / R) на смузі
    const float w = std::max(34.f, textWidth(k, 13, Semi) + 16);
    round(cx - w / 2, cy - 13, w, 26, 13, CARD2);
    text(k, 13, Semi, cx, cy, INK2, Center);
}

// Перенос назви на два рядки, далі «…»
std::vector<std::string> wrap2(const std::string& s, int size, Font f, float maxw) {
    std::vector<std::string> out; std::string cur, word;
    auto push = [&](const std::string& w) {
        const std::string t = cur.empty() ? w : cur + " " + w;
        if (textWidth(t, size, f) <= maxw || cur.empty()) cur = t; else { out.push_back(cur); cur = w; }
    };
    for (char ch : s) { if (ch == ' ') { push(word); word.clear(); } else word += ch; }
    if (!word.empty()) push(word);
    if (!cur.empty()) out.push_back(cur);
    if (out.size() > 2) {
        std::string rest = out[1];
        for (size_t i = 2; i < out.size(); i++) rest += " " + out[i];
        out.resize(2); out[1] = rest;                              // другий рядок обріже text(..., maxw) трикрапкою
    }
    return out;
}

// Верх панелі: Wi-Fi, батарея, відсоток, годинник — ті самі розміри й кольори, що у верхній панелі оболонки.
void drawStatus(float right, float cy) {
    float x = right;
    const float cw = textWidth(ui.clock, 17, Medium);
    text(ui.clock, 17, Medium, x, cy, INK, Right);
    x -= cw + 24;
    char pct[8]; snprintf(pct, sizeof pct, "%u%%", ui.pct);
    const bool low = ui.pct <= 15 && !ui.charging;
    const Col DANGERC = rgb(0xe5534b);
    text(pct, 17, Medium, x, cy, low ? DANGERC : INK2, Right);
    x -= textWidth(pct, 17, Medium) + 8;
    const float bx = x - 30, by = cy - 7;
    roundStroke(bx, by, 30, 14, 4, 1.5f, low ? DANGERC : INK3);
    rect(bx + 30, by + 4, 2, 6, INK3);
    round(bx + 2.5f, by + 2.5f, std::max(2.f, 25.f * ui.pct / 100.f), 9, 1.5f, low ? DANGERC : INK);
    x = bx;
    if (ui.charging) { const float ox = bx - 14, oy = by - 1; tri(ox + 7, oy, ox + 1, oy + 9, ox + 5.5f, oy + 9, INK); tri(ox + 5.5f, oy + 6, ox + 11, oy + 6, ox + 4.5f, oy + 16, INK); x -= 16; }
    x -= 24;
    if (ui.docked) { const float tx = x - 24, ty = cy - 9; roundStroke(tx, ty, 24, 15, 3, 1.6f, INK2); line(tx + 7, ty + 19, tx + 17, ty + 19, 1.6f, INK2); x -= 42; }
    iconWifi(x - 11, cy + 1, INK, 1, ui.wifi ? ui.bars : 0, alpha(INK3, .5f));
}

void focusRing(float rt[5], bool has, float dt) {
    if (!has) return;
    if (!ui.ringInit) { for (int k = 0; k < 5; k++) ui.ring[k] = { rt[k], 0 }; ui.ringInit = true; }
    for (int k = 0; k < 5; k++) ui.ring[k].step(rt[k], dt, 5.5f, .62f);   // рамка їде на пружині, як у меню
    roundStroke(ui.ring[0].x, ui.ring[1].x, ui.ring[2].x, ui.ring[3].x, std::max(4.f, ui.ring[4].x), FOCUS_W, ACCENT);
}

// ---------- вікно живлення (утримання кнопки живлення або значок на смузі) ----------
void drawPower(float dt) {
    begin();
    ui.hits.clear();
    const float ox = (1 - ui.slide.x) * (gfx::W + 40);
    rect(ox, 0, gfx::W, gfx::H, PANEL);
    rect(ox, 0, 1, gfx::H, LINE);
    const char* names[3] = { "Режим сну", "Перезавантажити", "Вимкнути" };
    const float h = 76, gap = 12, x = ox + 22, w = gfx::W - 44;
    float y = (gfx::H - (3 * h + 2 * gap)) / 2, rt[5] = {};
    for (auto& sp : ui.press) sp.step(0, dt, 6.f, .45f);
    for (int i = 0; i < 3; i++) {
        const float pk = pressK(9 + i);
        round(x + w * (1 - pk) / 2, y + h * (1 - pk) / 2, w * pk, h * pk, R_S, CARD);
        const float ix = x + 36, iy = y + h / 2;
        if (i == 0) iconMoon(ix, iy, INK2, rgb(0x262626), 1.25f); else if (i == 1) iconRestart(ix, iy, INK2, 1.25f); else iconPower(ix, iy, INK2, 1.25f);
        text(T(names[i]), 20, Medium, x + 72, iy, INK);
        if (ui.prow == i) { rt[0] = x - 6; rt[1] = y - 6; rt[2] = w + 12; rt[3] = h + 12; rt[4] = R_S + 6; }
        ui.hits.push_back({ x, y, w, h, 2, i, 0 });
        y += h + gap;
    }
    focusRing(rt, true, dt);
    end();
}

// ---------- панель ----------
void draw(float dt) {
    begin();
    ui.hits.clear();
    buildRows();
    const float ox = (1 - ui.slide.x) * (gfx::W + 40);               // висувається справа
    auto focused = [&](int row) { return !ui.rail && ui.row < int(ui.rows.size()) && ui.rows[ui.row] == row; };
    float rt[5] = {}; bool hasRing = false;
    auto target = [&](float x, float y, float w, float h, float r) { rt[0] = x - 6; rt[1] = y - 6; rt[2] = w + 12; rt[3] = h + 12; rt[4] = r + 6; hasRing = true; };

    rect(ox, 0, gfx::W, gfx::H, PANEL);
    rect(ox, 0, 1, gfx::H, LINE);
    rect(ox, 0, RAIL, gfx::H, rgb(0x000000, .22f));                // смуга вкладок — трохи темніше скло
    rect(ox + RAIL, 0, 1, gfx::H, LINE);

    // смуга вкладок
    {
        const float cx = ox + RAIL / 2;
        glyphKey("L", cx, 30);
        ui.tabSel.step(float(ui.tab), dt, 6.f, .72f);
        for (auto& sp : ui.press) sp.step(0, dt, 6.f, .45f);
        const float ty0 = 54, th = 60, tg = 8;
        round(cx - 30, ty0 + ui.tabSel.x * (th + tg), 60, th, R_S, CARD2);   // підсвітка вибраної вкладки їде на пружині
        for (int t = 0; t < TABS; t++) {
            const float y = ty0 + t * (th + tg), cy = y + th / 2;
            const Col c = t == ui.tab ? INK : INK3;
            const float pk = pressK(4 + t);
            if (t == 0) iconGrid(cx, cy, c, 1.25f * pk);
            else { iconBell(cx, cy, c, 1.25f * pk); if (!ui.notifs.empty()) circle(cx + 12, cy - 12, 4, ACCENT); }
            if (ui.rail && ui.railI == t) target(cx - 30, y, 60, th, R_S);
            ui.hits.push_back({ cx - 30, y, 60, th, 1, t, 0 });
        }
        glyphKey("R", cx, ty0 + TABS * (th + tg) + 14);
        for (int b = 0; b < 2; b++) {                               // унизу смуги: налаштування, живлення
            const float y = gfx::H - 160 + b * 74, cy = y + 30;
            const float pk = pressK(6 + b);
            if (b == 0) iconGear(cx, cy, INK2, 1.2f * pk); else iconPower(cx, cy, INK2, 1.25f * pk);
            if (ui.rail && ui.railI == 2 + b) target(cx - 30, y, 60, 60, R_S);
            ui.hits.push_back({ cx - 30, y, 60, 60, 3, 2 + b, 0 });
        }
    }

    drawStatus(ox + MX1, 38);
    float y = 72;
    const float X = ox + MX0;

    if (ui.tab == 0) {
        // картка гри: обкладинка, назва, «Закрити»; торкання картки — повернутися в гру
        if (!ui.game.name.empty()) {
            const float h = 108, cs = 80;
            ui.cardPop.step(1.f, dt, 6.f, .45f);
            const float ps = ui.cardPop.x;
            round(X + MW * (1 - ps) / 2, y + h * (1 - ps) / 2, MW * ps, h * ps, R_S, CARD);
            ui.confA.step(ui.confirm ? 1.f : 0.f, dt, 6.f, .8f);
            const float ca = std::clamp(ui.confA.x, 0.f, 1.f), na = 1 - ca;   // плавний перехід картка ↔ «Закрити гру?»
            if (ca > .01f) {
                text(T("Закрити гру?"), 19, Semi, X + 20, y + h / 2, alpha(INK, ca));
                const char* lb[2] = { "Ні", "Так" };
                const float bh = 52, by = y + (h - bh) / 2;
                for (int c = 0; c < 2; c++) {
                    const float pk = pressK(2 + c), bw = 92 * pk, bhh = bh * pk;
                    const float bx0 = X + MW - 14 - (2 - c) * 92 - (1 - c) * 10, bx = bx0 + (92 - bw) / 2, byy = by + (bh - bhh) / 2;
                    round(bx, byy, bw, bhh, bhh / 2, alpha(c == 1 ? ON : CARD2, ca));
                    text(T(lb[c]), 17, Medium, bx0 + 46, by + bh / 2, alpha(c == 1 ? DARK : INK, ca), Center);
                    if (ui.confirm && focused(RGame) && ui.col == c) target(bx0, by, 92, bh, bh / 2);
                    if (ui.confirm) ui.hits.push_back({ bx0, by, 92, bh, 0, RGame, c });
                }
            }
            if (na > .01f) {
                if (!ui.game.icon.empty()) image(ui.game.icon.data(), ui.game.iw, ui.game.ih, X + 14, y + 14, cs, cs, R_S, na);
                else round(X + 14, y + 14, cs, cs, R_S, alpha(CARD2, na));
                const float closeD = 52, tx = X + 14 + cs + 16, tw = MW - (14 + cs + 16) - closeD - 28;
                const auto lines = wrap2(ui.game.name, 19, Semi, tw);
                const float lh = 24, ty = y + h / 2 - (lines.size() - 1) * lh / 2;
                for (size_t i = 0; i < lines.size(); i++) text(lines[i], 19, Semi, tx, ty + i * lh, alpha(INK, na), Left, tw);
                const float ccx = X + MW - 14 - closeD / 2, ccy = y + h / 2, pk = pressK(1);
                circle(ccx, ccy, closeD / 2 * pk, alpha(CARD2, na));
                iconCross(ccx, ccy, alpha(INK, na), 1.1f * pk);
                if (!ui.confirm && focused(RGame) && ui.col == 0) target(X, y, MW, h, R_S);
                if (!ui.confirm && focused(RGame) && ui.col == 1) target(ccx - closeD / 2, ccy - closeD / 2, closeD, closeD, closeD / 2);
                if (!ui.confirm) {
                    ui.hits.push_back({ X, y, MW - closeD - 20, h, 0, RGame, 0 });
                    ui.hits.push_back({ ccx - closeD / 2 - 8, y, closeD + 16, h, 0, RGame, 1 });
                }
            }
            y += h + 14;
        }
        // плитки 2×2
        {
            const float G = 10, tw = (MW - G) / 2, th = 96;
            const char* labels[TILES] = { "Wi-Fi", "Bluetooth", "Літак", "Контролери" };
            for (int i = 0; i < TILES; i++) {
                const int r = i / 2, c = i % 2, row = r == 0 ? RTiles1 : RTiles2;
                const bool on = tileOn(i);
                ui.tileFill[i] += ((on ? 1.f : 0.f) - ui.tileFill[i]) * std::min(1.f, dt * 14);
                ui.pop[i].step(0, dt, 6, .45f);
                const float s = 1 + ui.pop[i].x * .02f;
                const float x = X + c * (tw + G), yy = y + r * (th + G), cx = x + tw / 2, cy = yy + th / 2;
                round(cx - tw * s / 2, cy - th * s / 2, tw * s, th * s, R_S, mixc(CARD, ON, ui.tileFill[i]));
                const Col ic = mixc(INK2, DARK, ui.tileFill[i]);
                if (i == TWifi) iconWifi(cx, cy - 14, ic, 1.3f); else if (i == TBt) iconBt(cx, cy - 12, ic, 1.25f);
                else if (i == TPlane) iconPlane(cx, cy - 12, ic, 1.25f); else iconPad(cx, cy - 12, ic, 1.3f);
                text(T(labels[i]), 15, Medium, cx, cy + 24, mixc(INK2, DARK, ui.tileFill[i]), Center);
                if (focused(row) && ui.col == c) target(x, yy, tw, th, R_S);
                ui.hits.push_back({ x, yy, tw, th, 0, row, c });
            }
            y += 2 * th + G + 14;
        }
        // повзунки: гучність; яскравість з кнопкою «A» (автояскравість) у кінці, як в Android
        for (int r : { RVol, RBright }) {
            const float h = 64;
            round(X, y, MW, h, R_S, CARD);
            const float v = r == RBright ? ui.bright : ui.vol;
            float& shown = r == RBright ? ui.brightShown : ui.volShown;
            shown = ui.dragRow == r ? v : shown + (v - shown) * std::min(1.f, dt * 18);
            float& kn = r == RBright ? ui.knobB : ui.knobV;
            const bool fs = (focused(r) && ui.col == 0) || ui.dragRow == r;
            kn += ((fs ? 1.f : 0.f) - kn) * std::min(1.f, dt * 14);
            const float iy = y + h / 2;
            if (r == RBright) iconSun(X + 30, iy, INK2, 1.15f); else iconSpeaker(X + 30, iy, INK2, 1.15f);
            const float autoD = 40, tx = X + 62, tw = MW - 62 - 22 - (r == RBright ? autoD + 14 : 0);
            round(tx, iy - 5, tw, 10, 5, TRACK);
            round(tx, iy - 5, std::max(10.f, tw * shown), 10, 5, ON);
            circle(tx + tw * shown, iy, 13 + 2 * kn, ON);
            if (focused(r) && ui.col == 0) target(X, y, r == RBright ? MW - autoD - 22 : MW, h, R_S);
            ui.hits.push_back({ tx - 24, y - 6, tw + 48, h + 12, 0, r, 0 });
            if (r == RBright) {
                ui.autoFill += ((ui.autoB ? 1.f : 0.f) - ui.autoFill) * std::min(1.f, dt * 14);
                const float acx = X + MW - 16 - autoD / 2;
                circle(acx, iy, autoD / 2, mixc(CARD2, ON, ui.autoFill));
                text("A", 16, Semi, acx, iy, mixc(INK2, DARK, ui.autoFill), Center);
                if (focused(r) && ui.col == 1) target(acx - autoD / 2, iy - autoD / 2, autoD, autoD, autoD / 2);
                ui.hits.push_back({ acx - autoD / 2 - 6, y, autoD + 12, h, 0, r, 1 });
            }
            y += h + 12;
        }
        // рядок унизу: температура й місце на SD (без фокуса)
        char t[24]; snprintf(t, sizeof t, "%.0f °C", ui.temp);
        char g[24]; snprintf(g, sizeof g, "%.0f %s", ui.sdFree / 1e9, T("ГБ"));
        const float sy = y + 14;
        text(T("Температура"), 15, Medium, X + 6, sy, INK3);
        text(t, 15, Medium, X + 6 + textWidth(T("Температура"), 15, Medium) + 8, sy, INK2);
        text(g, 15, Medium, X + MW - 6, sy, INK2, Right);
        text(T("Вільно на SD"), 15, Medium, X + MW - 6 - textWidth(g, 15, Medium) - 8, sy, INK3, Right);
    } else {
        // сповіщення
        if (ui.notifs.empty()) text(T("Сповіщень немає"), 17, Medium, X + 6, y + 24, INK3);
        const float limit = gfx::H - 90;
        for (int i = 0; i < int(ui.notifs.size()) && y + 60 < limit; i++) {
            const Notif& n = ui.notifs[i];
            round(X, y, MW, 60, R_S, CARD);
            circle(X + 22, y + 30, 5, INK3);
            const float tw2 = textWidth(n.time, 14, Medium);
            text(n.msg, 17, Medium, X + 40, y + 30, INK, Left, MW - 40 - tw2 - 34);
            text(n.time, 14, Medium, X + MW - 16, y + 30, INK3, Right);
            y += 68;
        }
        if (!ui.notifs.empty()) {
            const char* cl = T("Очистити все");
            const float bw = textWidth(cl, 17, Medium) + 52, bh = 56, pk = pressK(8);
            round(X + bw * (1 - pk) / 2, y + 4 + bh * (1 - pk) / 2, bw * pk, bh * pk, bh * pk / 2, CARD2);
            text(cl, 17, Medium, X + bw / 2, y + 4 + bh / 2, INK, Center);
            if (focused(RClear)) target(X, y + 4, bw, bh, bh / 2);
            ui.hits.push_back({ X, y, bw, bh + 8, 0, RClear, 0 });
        }
    }
    focusRing(rt, hasRing, dt);
    end();
}

// ---------- індикатор гучності / яскравості й короткі сповіщення: зверху по центру ----------
// kind: 0 — гучність, 1 — сповіщення з текстом (icon: 0 камера, 1 батарея, 2 заряджання, 3 відео), 2 — яскравість
struct VolUi { bool on = false; int level = 0, max = 15; bool mute = false; float shown = 0, value = 0; Spring slide; u64 until = 0; int kind = 0, icon = 0; std::string text; } vui;

void drawOsd(float dt) {
    begin();
    const float slideY = (1 - vui.slide.x) * 110;
    if (vui.kind == 1) {                                          // плашка з текстом
        const float h = 64, tw = textWidth(vui.text, 18, Medium), w = std::min(float(gfx::W) - 20, tw + 26 + 26 + 46);
        const float x = (gfx::W - w) / 2, y = 18 - slideY;
        round(x, y, w, h, R_M, rgb(0x000000, .55f));             // та сама плашка, що в індикатора гучності
        iconOsd(vui.icon, x + 34, y + h / 2, INK2);
        text(vui.text, 18, Medium, x + 60, y + h / 2, INK, Left, w - 80);
        end();
        return;
    }
    // той самий повзунок, що й у панелі, на напівпрозорій темній плашці (гру видно крізь неї)
    const float w = 420, x = (gfx::W - w) / 2, y = 18 - slideY, h = 64;
    round(x, y, w, h, R_M, rgb(0x000000, .55f));                 // поверхня — радіус R_M (style.hpp), без обвідки (тонка лінія пікселить)
    const float cx = x, cw = w, iy = y + h / 2;
    const float v = vui.kind == 2 ? vui.value : (vui.mute ? 0.f : float(vui.level) / float(std::max(1, vui.max)));
    vui.shown += (v - vui.shown) * std::min(1.f, dt * 18);
    if (vui.kind == 2) iconSun(cx + 30, iy, INK2, 1.15f); else iconSpeaker(cx + 30, iy, INK2, 1.15f);
    if (vui.kind == 0 && (vui.mute || vui.level == 0)) { line(cx + 38, iy - 5, cx + 46, iy + 5, 2, INK2); line(cx + 46, iy - 5, cx + 38, iy + 5, 2, INK2); }
    const float tx = cx + 62, tw = cw - 62 - 22;
    round(tx, iy - 5, tw, 10, 5, TRACK);
    round(tx, iy - 5, std::max(10.f, tw * vui.shown), 10, 5, vui.mute ? INK3 : ON);
    circle(tx + tw * vui.shown, iy, 13, vui.mute ? INK3 : ON);
    end();
}

// ---------- екран запуску гри — як у стандартного системного оверлея (overlayDisp / SmaBase.bflyt) ----------
// Система (повідомлення 55) просить показати логотип гри. Як справжній оверлей, беремо з самої гри два файли її розділу логотипів
// (ns, IApplicationManagerInterface 40 GetApplicationLogoData): NintendoLogo.png — логотип видавця, StartupMovie.gif — стартова анімація.
// Отримання й розбір — у фоновому потоці (splash.cpp), кеш на SD. Чорне тло на весь екран, логотип і анімація — кожен у своєму шарі
// рівно свого розміру. 56 — гра дозволила ховати, 57 — сховати негайно.
//
// Вмикається по кроках (на консолі впала Зельда, коли анімація крутилась довше за мить; тоді GIF розбирався на ходу старим stb).
// Крок — число у sdmc:/config/onyxshell/splash.txt (читається на кожному запуску гри, без перезбирання):
//   0 — лише чорне тло (файли отримуються й розбираються, все — у журнал)
//   1 — + логотип видавця
//   2 — + перший кадр анімації (нерухомо)
//   3 — повна анімація
constexpr int kSplashStageDefault = 3;
const char* kSplashStageFile = "sdmc:/config/onyxshell/splash.txt";
// Розмітка зі стокового overlayDisp (lyt/StartupMovie.szs/blyt/SmaBase.bflyt, екран 1280×720):
// P_01 (NintendoLogo.png 160×40): top-left (44, 34); для LicensedBy (CorporateLogo.bflan) — "Licensed by" по центру (124, 24) + лого (44, 46)
// P_00 (StartupMovie.gif 256×80): origin right-bottom у (1238, 706) -> top-left (982, 626); P_TM ("TM" 14×8) — центр (1242, 690)
constexpr float SPLASH_LOGO_X = 44.f, SPLASH_LOGO_Y = 34.f;
inline float SPLASH_MOVIE_X(int w) { return 1238.f - float(w); }
inline float SPLASH_MOVIE_Y(int h) { return 706.f - float(h); }

int splashStage() {
    int s = kSplashStageDefault;
    if (FILE* f = fopen(kSplashStageFile, "r")) { if (fscanf(f, "%d", &s) != 1) s = kSplashStageDefault; fclose(f); }
    return std::clamp(s, 0, 3);
}

struct LaunchUi {
    bool on = false, ready = false, force = false; u64 t0 = 0; float readyAt = 0; Spring fade;
    u64 appId = 0;
    int stage = kSplashStageDefault;
    splash::Result* res = nullptr;                // готові логотип і латки анімації
    float resAt = 0;                              // коли результат прийшов (с від початку екрана)
    u8* logoBuf = nullptr; int lw = 0, lh = 0; float lx = SPLASH_LOGO_X, ly = SPLASH_LOGO_Y;
    u8* canvas = nullptr; int cw = 0, ch = 0;     // поточний кадр анімації (+ значок TM для стандартних 256×80)
    int frame = -1, pass = 0, framesShown = 0; float frameAt = 0; bool movieDone = false, movieDirty = false;
    float bgA = -1, logoA = -1, movieA = -1;      // останні показані прозорості — шар оновлюється лише на зміну
    bool logoUp = false, movieUp = false;
} lui;

void launchHide() {
    if (lui.res || lui.canvas) olog("splash: hide, %d movie frames shown", lui.framesShown);
    free(lui.logoBuf); lui.logoBuf = nullptr; lui.lw = lui.lh = 0;
    free(lui.canvas); lui.canvas = nullptr; lui.cw = lui.ch = 0;
    if (lui.res) { splash::release(lui.res); lui.res = nullptr; }
    splash::drop();
    lui.frame = -1; lui.pass = 0; lui.framesShown = 0; lui.movieDone = lui.movieDirty = false;
    lui.bgA = lui.logoA = lui.movieA = -1; lui.logoUp = lui.movieUp = false;
}

// Криві зі стокового overlayDisp (SmaBase_In.bflan: 6 кадрів 0.1 с ease-out; SmaBase_Out.bflan: 12 кадрів 0.2 с ease-in; Invisible: 1 кадр).
float splashAlpha(float t, float since) {
    const float uIn = std::clamp(t / .1f, 0.f, 1.f);
    const float inA = (-uIn * uIn + uIn + 1.f) * uIn;          // Hermite (0->1, s0=1, s1=0)
    float outA = 1.f;
    if (lui.ready) {
        if (lui.force) outA = 0.f;
        else {
            const float u = std::clamp(since / .2f, 0.f, 1.f);
            outA = std::clamp((2.f * u - 3.f) * u * u + 1.f - 0.6315f * (u - 1.f) * u * u, 0.f, 1.f);
        }
    }
    // Без межі часу: гра з NACP LogoHandling = Manual сама каже, коли ховати логотип (nn::oe::FinishStartupLogo → 56;
    // Зельда — на ~20-й секунді), закриття чи падіння гри — 57.
    return std::min(inA, outA);
}

inline float splashItemAlpha(float resAt, float dtRes) { return resAt <= .12f ? 1.f : std::clamp((dtRes + .016f) / .1f, 0.f, 1.f); }
inline bool splashMovieLoops(int loops, int pass) { return loops == 0 || (loops > 0 && pass <= loops); }

void buildLogoSprite() {
    const splash::Image& lg = lui.res->logo;
    if (!lg.px || lg.w <= 0 || lg.h <= 0) return;
    if (lui.res->logoType <= 1) {                                // LicensedByNintendo / DistributedByNintendo (CorporateLogo.bflan)
        const int w = std::max(160, lg.w), h = lg.h + 36, ox = (w - lg.w) / 2;
        lui.logoBuf = (u8*)calloc(size_t(w) * h, 4);
        if (lui.logoBuf) {
            gfx::textToRgba(lui.logoBuf, w, h, lui.res->logoType == 1 ? "Distributed by" : "Licensed by", 15, Medium, w * .5f, 14.f);
            for (int y = 0; y < lg.h; y++) memcpy(lui.logoBuf + (size_t(36 + y) * w + ox) * 4, lg.px + size_t(y) * lg.w * 4, size_t(lg.w) * 4);
            lui.lw = w; lui.lh = h; lui.lx = SPLASH_LOGO_X - float(ox); lui.ly = 10.f;   // лого на (44, 46), текст — центр (124, 24)
            return;
        }
    }
    lui.lw = lg.w; lui.lh = lg.h; lui.lx = SPLASH_LOGO_X; lui.ly = SPLASH_LOGO_Y;
}

void drawLaunch(float dt) {
    (void)dt;
    const float t = float(armTicksToNs(armGetSystemTick() - lui.t0)) / 1e9f;
    const float since = lui.ready ? t - lui.readyAt : -1.f;
    const float a = splashAlpha(t, since);
    lui.fade.x = a;

    // результат фонового потоку
    if (!lui.res && lui.appId) {
        if (splash::Result* r = splash::take()) {
            if (r->app != lui.appId) splash::release(r);
            else {
                lui.res = r; lui.resAt = t;
                buildLogoSprite();
                lui.bgA = -1;
                olog("splash: ready at %.2f s (stage %d, logoType %u)", t, lui.stage, unsigned(r->logoType));
            }
        }
    }

    const u8* lpx = nullptr; int lw = 0, lh = 0, lx = 0, ly = 0;
    const u8* mpx = nullptr; int mw = 0, mh = 0, mx = 0, my = 0;
    float itemA = 0.f;

    if (lui.res && lui.stage >= 1) {
        itemA = splashItemAlpha(lui.resAt, t - lui.resAt);
        lpx = lui.logoBuf ? lui.logoBuf : lui.res->logo.px;
        if (lpx && lui.lw > 0) {
            lw = lui.lw; lh = lui.lh; lx = int(std::lround(lui.lx)); ly = int(std::lround(lui.ly));
            if (!lui.logoUp) { lui.logoUp = true; olog("splash: draw logo %dx%d at %d,%d", lw, lh, lx, ly); }
        }
        const splash::Movie& mv = lui.res->movie;
        if (lui.stage >= 2 && mv.n > 0) {
            if (!lui.canvas) {
                const bool stdTm = mv.w == 256 && mv.h == 80;
                lui.cw = stdTm ? 270 : mv.w; lui.ch = mv.h;
                lui.canvas = (u8*)calloc(size_t(lui.cw) * lui.ch, 4);
                if (!lui.canvas) { olog("splash: no memory for movie canvas"); lui.stage = 1; }
                else {
                    if (stdTm) gfx::textToRgba(lui.canvas, lui.cw, lui.ch, "TM", 9, Semi, 260.f, 64.f);
                    mv.apply(0, lui.canvas, lui.cw); lui.frame = 0; lui.frameAt = t; lui.movieDirty = true; lui.framesShown = 1;
                }
            }
            if (lui.canvas && lui.stage >= 3 && !lui.movieDone) {
                for (int guard = 0; guard < mv.n + 1 && t - lui.frameAt >= mv.fr[lui.frame].delayMs / 1000.f; guard++) {
                    lui.frameAt += mv.fr[lui.frame].delayMs / 1000.f;
                    int next = lui.frame + 1;
                    if (next >= mv.n) {
                        lui.pass++;
                        olog("splash: movie pass %d done at %.2f s", lui.pass, t);
                        if (!splashMovieLoops(mv.loops, lui.pass)) { lui.movieDone = true; break; }
                        for (int y = 0; y < mv.h; y++) memset(lui.canvas + size_t(y) * lui.cw * 4, 0, size_t(mv.w) * 4);
                        next = 0;
                    }
                    mv.apply(next, lui.canvas, lui.cw);
                    lui.frame = next; lui.movieDirty = true; lui.framesShown++;
                    if (lui.framesShown <= 3 || lui.framesShown % 30 == 0) olog("splash: movie frame %d (#%d) at %.2f s", next, lui.framesShown, t);
                }
            }
            if (lui.canvas) {
                mpx = lui.canvas; mw = lui.cw; mh = lui.ch;
                mx = int(std::lround(SPLASH_MOVIE_X(mv.w))); my = int(std::lround(SPLASH_MOVIE_Y(mv.h)));
                if (!lui.movieUp) { lui.movieUp = true; olog("splash: draw movie %dx%d at %d,%d", mw, mh, mx, my); }
            }
        }
    }

    if (std::fabs(a - lui.bgA) > .002f || std::fabs(itemA - lui.logoA) > .002f || lui.movieDirty) {
        gfx::splashFrame(a, lpx, lw, lh, lx, ly, itemA, mpx, mw, mh, mx, my, itemA);
        lui.bgA = a; lui.logoA = itemA; lui.movieDirty = false;
    }
}

bool animating() {
    if (ui.slide.moving(1)) return true;
    for (auto& s : ui.ring) if (std::fabs(s.v) > .01f) return true;
    for (auto& p : ui.pop) if (p.moving(0)) return true;
    for (auto& sp : ui.press) if (sp.moving(0)) return true;
    if (ui.confA.moving(ui.confirm ? 1.f : 0.f)) return true;
    if (ui.cardPop.moving(1) || std::fabs(ui.tabSel.v) > .01f || std::fabs(ui.tabSel.x - ui.tab) > .002f) return true;
    for (int i = 0; i < TILES; i++) if (std::fabs(ui.tileFill[i] - (tileOn(i) ? 1.f : 0.f)) > .01f) return true;
    if (std::fabs(ui.autoFill - (ui.autoB ? 1.f : 0.f)) > .01f) return true;
    if (std::fabs(ui.brightShown - ui.bright) > .002f || std::fabs(ui.volShown - ui.vol) > .002f) return true;
    return (ui.knobB > .002f && ui.knobB < .998f) || (ui.knobV > .002f && ui.knobV < .998f);
}

enum Act { ActNone, ActHide };

Act railAction(int i) {
    pressFx(4 + i);
    osnd::play(i < TABS ? snd::NaviFocus : snd::Decide);
    if (i < TABS) { ui.tab = i; ui.row = 0; ui.col = 0; buildRows(); if (!ui.rows.empty()) ui.rail = false; return ActNone; }
    if (i == 2) { coreCommand("onyx:set"); return ActHide; }          // налаштування оболонки
    ui.power = true; ui.prow = 0; ui.ringInit = false; return ActNone; // вікно живлення — тут же
}

Act activate(int row, int col) {
    switch (row) {
    case RGame:
        if (ui.confirm) {
            pressFx(2 + col); osnd::play(col == 1 ? snd::Decide : snd::Back);
            ui.confirm = false; ui.col = 0;
            if (col == 1 && coreCommand("onyx:cls")) { ui.game = {}; return ActHide; }
            break;
        }
        if (col == 1) { pressFx(1); osnd::play(snd::DialogOpen); ui.confirm = true; ui.col = 1; break; }   // «Закрити гру?» на самій картці
        ui.cardPop.v = -2.f; osnd::play(snd::Decide);
        coreCommand("onyx:res"); return ActHide;                      // повернутися в гру
    case RTiles1: { const int t = col == 0 ? TWifi : TBt; toggleTile(t); osnd::play(tileOn(t) ? snd::ToggleOn : snd::ToggleOff); break; }
    case RTiles2:
        if (col == 0) { toggleTile(TPlane); osnd::play(ui.plane ? snd::ToggleOn : snd::ToggleOff); }
        else { ui.pop[TPads].v = -2.5f; osnd::play(snd::Decide); coreCommand("onyx:pad"); return ActHide; }
        break;
    case RBright: if (col == 1) { ui.autoB = !ui.autoB; setAutoBrightness(ui.autoB); osnd::play(ui.autoB ? snd::ToggleOn : snd::ToggleOff); } break;
    case RClear:
        pressFx(8); osnd::play(snd::Decide);
        ui.notifs.clear();
        if (FILE* f = fopen("sdmc:/config/onyxshell/notifs.txt", "w")) fclose(f);
        buildRows();
        break;
    }
    return ActNone;
}

void setTab(int t) {
    osnd::play(snd::NaviFocus);
    ui.tab = (t + TABS) % TABS; ui.row = 0; ui.col = 0; ui.confirm = false; ui.rail = false;
    buildRows();
    if (ui.rail) ui.railI = ui.tab;
}

Act powerAction(int i) {
    pressFx(9 + i); osnd::play(snd::Decide);
    coreCommand(i == 0 ? "onyx:slp" : i == 1 ? "onyx:rbt" : "onyx:off");
    return ActHide;
}

Act handleButtons(u64 down) {
    if (ui.power) {
        if (down & HidNpadButton_AnyUp) ui.prow = std::max(0, ui.prow - 1);
        if (down & HidNpadButton_AnyDown) ui.prow = std::min(2, ui.prow + 1);
        if (down & HidNpadButton_A) { haptics::press(); return powerAction(ui.prow); }
        if (down & HidNpadButton_B) { osnd::play(snd::Back); return ActHide; }
        return ActNone;
    }
    buildRows();
    if (down & (HidNpadButton_L | HidNpadButton_ZL)) { setTab(ui.tab - 1); return ActNone; }
    if (down & (HidNpadButton_R | HidNpadButton_ZR)) { setTab(ui.tab + 1); return ActNone; }
    if (down & HidNpadButton_B) { osnd::play(snd::Back); if (ui.confirm) { ui.confirm = false; ui.col = 0; return ActNone; } return ActHide; }
    if (ui.rail) {
        if (down & HidNpadButton_AnyUp) ui.railI = std::max(0, ui.railI - 1);
        if (down & HidNpadButton_AnyDown) ui.railI = std::min(3, ui.railI + 1);
        if ((down & HidNpadButton_AnyRight) && !ui.rows.empty()) ui.rail = false;
        if (down & HidNpadButton_A) { haptics::press(); return railAction(ui.railI); }
        return ActNone;
    }
    const int n = int(ui.rows.size());
    if (!ui.confirm) {
        if ((down & HidNpadButton_AnyUp) && ui.row == 0) osnd::play(snd::Limit);
        if ((down & HidNpadButton_AnyDown) && ui.row == n - 1) osnd::play(snd::Limit);
        if (down & HidNpadButton_AnyUp) ui.row = std::max(0, ui.row - 1);
        if (down & HidNpadButton_AnyDown) ui.row = std::min(n - 1, ui.row + 1);
    }
    const int row = ui.rows[ui.row], cols = colsOf(row);
    ui.col = std::min(ui.col, cols - 1);
    const int d = (down & HidNpadButton_AnyLeft) ? -1 : (down & HidNpadButton_AnyRight) ? 1 : 0;
    // повзунок у фокусі: ← → міняють значення; з краю ← іде на смугу, → на яскравості — до кнопки «A»
    if (d && (row == RVol || row == RBright) && ui.col == 0) {
        float& v = row == RBright ? ui.bright : ui.vol;
        const bool atEdge = (d < 0 && v <= 0.f) || (d > 0 && v >= 1.f);
        if (!atEdge) {
            v = std::clamp(v + .1f * d, 0.f, 1.f);
            if (row == RBright) setBrightness(v); else setVolume(v);
            osnd::play(snd::SliderTick);
            return ActNone;
        }
    }
    if (d < 0 && ui.col == 0 && !ui.confirm) { ui.rail = true; ui.railI = ui.tab; return ActNone; }   // ліворуч від першого — на смугу
    if (d) ui.col = std::clamp(ui.col + d, 0, cols - 1);
    if (down & HidNpadButton_A) { haptics::press(); return activate(row, ui.col); }
    return ActNone;
}
}  // namespace

int main(int argc, char** argv) {
    loadLang();
    bootGuard();
    olog("onyxoverlay start (system overlay)");
    { Result r = ovln::init(); olog("ovln:rcv 0x%X", r); }
    hidsysEnableAppletToGetInput(true);                           // кнопки й дотик — і нам, і грі (поки панель схована)
    { const bool ok = osnd::init(); osnd::g_enabled = soundsOn(); olog("sounds %s", ok ? "ok" : "off"); }
    const u64 started = armGetSystemTick(); bool guardReset = false;

    // Службові порти: «onyx:ov» — показати панель (лаунчер: «−», утримання HOME, свайп); «onyx:pw» — вікно живлення
    Handle port = INVALID_HANDLE, portPw = INVALID_HANDLE;
    const bool okPort = R_SUCCEEDED(smRegisterService(&port, smEncodeName("onyx:ov"), false, 4));
    const bool okPortPw = R_SUCCEEDED(smRegisterService(&portPw, smEncodeName("onyx:pw"), false, 4));
    // «onyx:nt» — onyxshell додав сповіщення: плашка
    Handle portNt = INVALID_HANDLE, portOn = INVALID_HANDLE;
    const bool okPortOn = R_SUCCEEDED(smRegisterService(&portOn, smEncodeName("onyx:on"), false, 4));   // панель на вкладці «Сповіщення»
    const bool okPortNt = R_SUCCEEDED(smRegisterService(&portNt, smEncodeName("onyx:nt"), false, 4));

    padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    PadState pad;
    padInitializeAny(&pad);
    hidInitializeTouchScreen();
    Event homeEv{}, powerEv{};
    const bool okHome = R_SUCCEEDED(hidsysAcquireHomeButtonEventHandle(&homeEv, false));
    const bool okPower = R_SUCCEEDED(hidsysAcquireSleepButtonEventHandle(&powerEv, false));

    bool visible = false, closing = false, gfxOk = false, touching = false, edgeSwipe = false, buzz = true;
    float lastBright = -1; u64 brightPoll = 0, brightOwnAt = 0;
    float t0x = 0, t0y = 0, tx = 0, ty = 0;
    u64 lastTick = armGetSystemTick(), refreshTick = 0, touchStart = 0, shownAt = 0;
    bool dirty = true;
    std::string lastSig;

    auto prepare = [&] {                                          // мова, колір і вібрація — як в оболонці зараз
        loadLang();
        ACCENT = rgb(theme::readAccent(0x6b9bff));
        buzz = hapticsOn();
        osnd::g_enabled = soundsOn();
        if (!osnd::g_ok) osnd::init();                            // файл звуків з'являється після першого старту onyxshell
    };
    auto show = [&](bool power) {
        if (visible) { if (ui.power != power) { ui.power = power; ui.prow = 0; ui.ringInit = false; dirty = true; } return; }
        if (!gfxOk) { gfxOk = gfx::init(); olog("gfx init: %s%s%s", gfxOk ? "ok" : "FAILED at ", gfx::g_why, gfx::g_fullLayer ? " (applet layer)" : ""); }   // шар — коли панель уперше потрібна
        if (!gfxOk) return;
        prepare();
        vui.on = false; closing = false;
        if (lui.on) { lui.on = false; launchHide(); }
        osnd::play(snd::DialogOpen);
        gfx::setLayerX(LX);
        visible = true; ui.slide = { 0, 0 }; ui.ringInit = false; ui.tab = 0; ui.row = 0; ui.col = 0; ui.rail = false; ui.confirm = false;
        ui.power = power; ui.prow = 0;
        ui.game = gameInfo(); ui.notifs = loadNotifs(); refresh();
        for (int i = 0; i < TILES; i++) ui.tileFill[i] = tileOn(i) ? 1.f : 0.f;
        ui.autoFill = ui.autoB ? 1.f : 0.f; ui.brightShown = ui.bright; ui.volShown = ui.vol;
        refreshTick = shownAt = armGetSystemTick(); lastSig.clear();
        if (R_FAILED(appletBeginToWatchShortHomeButtonMessage())) takeInput(true);   // кнопки — лише панелі, гра їх не бачить
        dirty = true;
    };
    auto hide = [&] {
        if (!visible) return;
        visible = false; closing = true;                          // панель плавно від'їжджає (малюється далі), кнопки — одразу грі
        appletEndToWatchShortHomeButtonMessage();                // кнопки — знову грі; ввід собі вмикаємо наново
        hidsysExit(); hidsysInitialize();
        hidsysEnableAppletToGetInput(true);
    };
    auto startLaunch = [&] {                                      // екран запуску гри: сигнал ядра або повідомлення 55 від системи
        if (!gfxOk) { gfxOk = gfx::init(); olog("gfx init: %s%s%s", gfxOk ? "ok" : "FAILED at ", gfx::g_why, gfx::g_fullLayer ? " (applet layer)" : ""); }
        if (!gfxOk) return;
        closing = false; vui.on = false;
        launchHide();
        gfx::clearShown();
        lui.on = true; lui.ready = lui.force = false; lui.t0 = armGetSystemTick(); lui.readyAt = 0; lui.fade = { 0.f, 0.f }; lui.appId = 0;
        lui.stage = splashStage(); lui.resAt = 0;
        gfx::setLayerFull(false); gfx::setLayerX((1280 - gfx::W) / 2.f);
        olog("launch screen: start (stage %d)", lui.stage);
    };
    auto osd = [&](int kind, int icon, const std::string& text) {   // індикатор / плашка, коли панель схована
        if (visible) { if (kind == 1) osnd::play(snd::NtfIn); return; }   // панель відкрита: лише звук, рядок з'явиться у вкладці
        if (!gfxOk) { gfxOk = gfx::init(); olog("gfx init: %s%s%s", gfxOk ? "ok" : "FAILED at ", gfx::g_why, gfx::g_fullLayer ? " (applet layer)" : ""); }
        if (!gfxOk) return;
        if (closing || lui.on) return;
        if (!vui.on) { prepare(); vui.on = true; vui.slide = { 0, 0 }; gfx::setLayerFull(false); gfx::setLayerX((1280 - gfx::W) / 2.f); }
        if (kind == 1) osnd::play(snd::NtfIn);
        vui.kind = kind; vui.icon = icon; vui.text = text;
        vui.until = armGetSystemTick() + armNsToTicks(kind == 1 ? 2'600'000'000ULL : 1'800'000'000ULL);
    };

    for (;;) {
        const u64 now = armGetSystemTick();
        if (!guardReset && armTicksToNs(now - started) > 15'000'000'000ULL) { guardReset = true; bootOk(); }
        haptics::update();
        // повідомлення системи для оверлея
        for (u32 msg; R_SUCCEEDED(appletGetMessage(&msg));) {
            olog("message %u", msg);
            if (msg == 21) show(false);                                   // утримання HOME
            else if (msg == 23 || msg == 24) show(true);                  // утримання живлення
            else if (msg == 20 && visible) hide();                        // коротке HOME
            // 55 / 56 / 57 — ShowApplicationLogo / HideApplicationLogo / ForceHideApplicationLogo (перелік uLaunch)
            else if (msg == 55) {
                // Як справжній оверлей (команди, які реалізує емулятор Lichii, бо їх кличе overlayDisp): гра може чекати на це,
                // перш ніж показати перший кадр. Кожен результат — у журнал.
                u64 logoId = 0;
                Result r2 = appletGetApplicationIdForLogo(&logoId);
                bool hw = false;
                Result r31 = appletIsHealthWarningRequired(&hw);
                Result r30 = hw ? appletSetHealthWarningShowingState(false) : 0;
                Result r70 = hosversionAtLeast(21, 0, 0) ? serviceDispatch(appletGetServiceSession_Functions(), 70) : 0;
                olog("logo: app %016lX (0x%X), health warning %d (0x%X / 0x%X), cmd70 0x%X", (unsigned long)logoId, r2, int(hw), r31, r30, r70);
                if (!lui.on && !visible) startLaunch();
                if (lui.on && logoId && logoId != lui.appId) { lui.appId = logoId; splash::start(logoId); }   // логотип і анімація самої гри у фоні
            }
            else if ((msg == 56 || msg == 57) && lui.on) {
                lui.ready = true; lui.readyAt = float(armTicksToNs(armGetSystemTick() - lui.t0)) / 1e9f; if (msg == 57) lui.force = true;
                olog("launch screen: %s at %.2f s", msg == 57 ? "force hide" : "hide", float(armTicksToNs(armGetSystemTick() - lui.t0)) / 1e9f);
            }
        }
        // сповіщення ovln: вичитуємо завжди
        if (ovln::pending())
            for (ovln::RawMessage m; ovln::next(m);) {
                u16 d0 = 0; memcpy(&d0, m.data, 2);
                switch (m.tag) {
                case 1000: case 1004: {                                   // кнопки гучності (на прошивці 23 — 1004, рівень у даних)
                    AudioTarget tg; s32 v = 0; bool mu = false;
                    if (okAud && R_SUCCEEDED(audctlGetActiveOutputTarget(&tg)) && R_SUCCEEDED(audctlGetTargetVolume(&v, tg))) {
                        audctlIsTargetMute(&mu, tg);
                        s32 mx = 15; if (R_SUCCEEDED(audctlGetTargetVolumeMax(&mx)) && mx > 0) vui.max = mx;
                        if (!vui.on || vui.kind != 0) vui.shown = float(v) / float(vui.max);
                        vui.level = v; vui.mute = mu;
                    } else vui.level = m.data[0];
                    if (visible) { ui.vol = volume(); dirty = true; } else osd(0, 0, "");
                    break;
                }
                case 3001: {
                    if (!charging()) break;
                    const u32 pct = batteryPct();
                    char b[64];
                    if (pct >= 100) snprintf(b, sizeof b, "%s", T("Заряджено"));
                    else snprintf(b, sizeof b, "%s · %u%%", T("Заряджається"), pct);
                    osd(1, 2, b); addNotif(b, clockNow());
                    break;
                }
                case 3002: osd(1, 1, T("Низький заряд")); addNotif(T("Низький заряд"), clockNow()); break;
                // знімок (прошивка 23, за журналом): 8004 — збережено, і одразу за ним 8001 — службове, не показуємо; 8003 — не вдався
                case 8004: osd(1, 0, T("Знімок збережено")); addNotif(T("Знімок збережено"), clockNow()); break;
                case 8003: osd(1, 0, T("Знімок не вдався")); addNotif(T("Знімок не вдався"), clockNow()); break;
                case 8100: osd(1, 3, T("Відео збережено")); addNotif(T("Відео збережено"), clockNow()); break;
                case 8102: osd(1, 3, T("Відео не вдалося")); addNotif(T("Відео не вдалося"), clockNow()); break;
                default: break;
                }
                olog("ovln tag %u size %u data %02X %02X %02X %02X", m.tag, m.size, m.data[0], m.data[1], m.data[2], m.data[3]);
                if (visible && m.tag != 1000 && m.tag != 1004) { ui.notifs = loadNotifs(); dirty = true; }   // панель відкрита: новий рядок — одразу у вкладці
            }
        if (okPort && R_SUCCEEDED(svcWaitSynchronizationSingle(port, 0))) {
            Handle sess; if (R_SUCCEEDED(svcAcceptSession(&sess, port))) svcCloseHandle(sess);
            show(false);
        }
        if (okPortPw && R_SUCCEEDED(svcWaitSynchronizationSingle(portPw, 0))) {
            Handle sess; if (R_SUCCEEDED(svcAcceptSession(&sess, portPw))) svcCloseHandle(sess);
            show(true);
        }
        if (okPortOn && R_SUCCEEDED(svcWaitSynchronizationSingle(portOn, 0))) {      // годинник у лаунчері: одразу сповіщення
            Handle sess; if (R_SUCCEEDED(svcAcceptSession(&sess, portOn))) svcCloseHandle(sess);
            show(false);
            if (visible) { ui.tab = 1; ui.row = 0; ui.col = 0; ui.tabSel = { 1.f, 0.f }; buildRows(); dirty = true; }
        }
        if (okPortNt && R_SUCCEEDED(svcWaitSynchronizationSingle(portNt, 0))) {      // нове сповіщення від onyxshell
            Handle sess; if (R_SUCCEEDED(svcAcceptSession(&sess, portNt))) svcCloseHandle(sess);
            loadLang();
            const auto ns = loadNotifs();
            if (!ns.empty()) { if (visible) { ui.notifs = ns; dirty = true; } else osd(1, 4, ns[0].msg); }
        }
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        const float dt = std::min(.05f, float(armTicksToNs(now - lastTick)) / 1e9f);
        lastTick = now;
        const bool homeHit = okHome && R_SUCCEEDED(eventWait(&homeEv, 0));
        const bool powerHit = okPower && R_SUCCEEDED(eventWait(&powerEv, 0));
        if (homeHit) eventClear(&homeEv);
        if (powerHit) eventClear(&powerEv);
        if ((homeHit || powerHit) && armTicksToNs(now - shownAt) > 1'500'000'000ULL) { hide(); continue; }   // не те натискання, що відкрило

        // дотик: свайп від правого краю відкриває, свайп управо по панелі — ховає, торкання поза панеллю — ховає
        HidTouchScreenState ts{};
        const bool touchNow = hidGetTouchScreenStates(&ts, 1) && ts.count > 0;
        if (touchNow) {
            tx = ts.touches[0].x; ty = ts.touches[0].y;
            if (!touching) {
                touching = true; t0x = tx; t0y = ty; touchStart = now; ui.dragRow = -1;
                edgeSwipe = !visible && t0x > 1280 - 24;
                if (visible && !ui.power)
                    for (auto& h : ui.hits)
                        if (h.kind == 0 && (h.row == RBright || h.row == RVol) && h.col == 0 && tx - LX >= h.x && tx - LX <= h.x + h.w && ty >= h.y && ty <= h.y + h.h) ui.dragRow = h.row;
            }
            if (edgeSwipe && t0x - tx > 70 && armTicksToNs(now - touchStart) < 800'000'000ULL) { edgeSwipe = false; show(false); continue; }
            if (visible && ui.dragRow < 0 && t0x > LX && tx - t0x > 90 && std::fabs(ty - t0y) < 120) { hide(); touching = false; continue; }
            if (visible && ui.dragRow >= 0) {
                for (auto& h : ui.hits)
                    if (h.kind == 0 && h.row == ui.dragRow && h.col == 0) {
                        const float v = std::clamp((tx - LX - h.x - 24) / std::max(1.f, h.w - 48), 0.f, 1.f);
                        if (ui.dragRow == RBright) { ui.bright = v; setBrightness(v); } else { ui.vol = v; setVolume(v); }
                    }
                dirty = true;
            }
        }

        if (!visible) {
            if (closing) {                                            // панель від'їжджає вправо
                ui.slide.step(0, dt, 4.2f, 1.f);
                if (ui.power) drawPower(dt); else draw(dt);
                if (ui.slide.x < .02f) {
                    closing = false; gfx::clearShown();
                }
                continue;
            }
            if (lui.on) {                                             // екран запуску гри
                drawLaunch(dt);
                if (lui.ready && lui.fade.x < .02f) { lui.on = false; gfx::clearShown(); launchHide(); }
                svcSleepThread(16'000'000);
                continue;
            }
            splash::update();
            // яскравість змінилась не з панелі (налаштування оболонки, система) і без автояскравості — той самий повзунок зверху
            if (okLbl && armTicksToNs(now - brightPoll) > 250'000'000ULL) {
                brightPoll = now;
                const float b = brightness();
                if (lastBright >= 0 && std::fabs(b - lastBright) > .005f && !autoBrightness() && armTicksToNs(now - brightOwnAt) > 1'000'000'000ULL) {
                    vui.value = b;
                    if (!vui.on || vui.kind != 2) vui.shown = lastBright;
                    osd(2, 0, "");
                }
                lastBright = b;
            }
            if (vui.on) {
                vui.slide.step(now < vui.until ? 1.f : 0.f, dt, 3.8f, .9f);
                drawOsd(dt);
                if (now >= vui.until && vui.slide.x < .02f) { vui.on = false; gfx::clearShown(); }
                svcSleepThread(16'000'000);
                continue;
            }
            if (!touchNow) touching = false;
            svcSleepThread(touching ? 10'000'000 : 30'000'000);       // у спокої — майже не будимось
            continue;
        }

        Act act = ActNone;
        if (down) { act = handleButtons(down); dirty = true; }
        if (!touchNow && touching) {
            touching = false;
            if (ui.dragRow < 0 && std::fabs(tx - t0x) < 14 && std::fabs(ty - t0y) < 14) {
                if (tx < LX) act = ActHide;                            // торкання поза панеллю
                else for (int i = int(ui.hits.size()) - 1; i >= 0; i--) {
                    const Hit& h = ui.hits[i];
                    const float lx = tx - LX;
                    if (lx < h.x || ty < h.y || lx > h.x + h.w || ty > h.y + h.h) continue;
                    haptics::press();
                    if (h.kind == 2) { ui.prow = h.row; act = powerAction(h.row); }
                    else if (h.kind == 1) setTab(h.row);
                    else if (h.kind == 3) { ui.rail = true; ui.railI = h.row; act = railAction(h.row); }
                    else {
                        buildRows();
                        for (int r = 0; r < int(ui.rows.size()); r++) if (ui.rows[r] == h.row) ui.row = r;
                        ui.rail = false; ui.col = h.col;
                        act = activate(h.row, h.col);
                    }
                    break;
                }
            }
            ui.dragRow = -1; dirty = true;
        }
        if (act == ActHide) { hide(); continue; }
        lastBright = ui.bright; brightOwnAt = now;

        // вібрація на кожен рух вибору — як у меню
        char sig[64]; snprintf(sig, sizeof sig, "%d:%d:%d:%d:%d:%d:%d:%d", int(ui.power), ui.prow, ui.tab, int(ui.rail), ui.railI, ui.row, ui.col, int(ui.confirm));
        if (lastSig != sig) {
            static int lastTab = -1, lastPow = -1;
            if (!lastSig.empty()) { if (buzz) haptics::tick(); if (ui.tab == lastTab && int(ui.power) == lastPow) osnd::play(snd::Focus); }   // вкладка — свій звук у setTab
            lastSig = sig; lastTab = ui.tab; lastPow = int(ui.power);
        }

        if (armTicksToNs(now - refreshTick) > 1'000'000'000ULL) { refreshTick = now; refresh(); dirty = true; }
        ui.slide.step(1, dt, 3.8f, .9f);
        if (dirty || animating()) { if (ui.power) drawPower(dt); else draw(dt); dirty = false; }
        else svcSleepThread(16'000'000);
    }
    return 0;
}
