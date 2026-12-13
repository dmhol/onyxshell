// Інтерфейс оболонки: ряд ігор, нижні кнопки, швидкі налаштування, вікна, сповіщення.
#include "gfx.hpp"
#include "sys.hpp"
#include "bg.hpp"
#include "config.hpp"
#include "version.hpp"
#include "sound.hpp"
#include "i18n.hpp"
#include <switch.h>
#include <vector>
#include <string>
#include <functional>
#include <cmath>
#include <cstdio>

using namespace gfx;

namespace {

// ---------- палітра й розміри (як у макеті) ----------
const Color INK = rgb(0xece8e1), INK2 = rgb(0xa8a39b), INK3 = rgb(0x77726b);
const Color RAISE = rgb(0x000000), RAISE2 = rgb(0x46423e), DANGER = rgb(0xf09a8f);
const Color LINE = withA(INK, .12f), LINE2 = withA(INK, .2f);
const uint32_t ACCENTS[5] = { 0x6b9bff, 0x4fc7b0, 0xf0a95e, 0xf2827a, 0xece8e1 };
const char* ACCENT_NAMES[6] = { "Синій", "Бірюзовий", "Бурштин", "Корал", "Білий", "Від гри" };
constexpr int ACCENT_GAME = 5;   // колір береться з обкладинки вибраної гри (як на Xbox)
const uint32_t PLACEHOLDER[6] = { 0x7a3b34, 0x2f6f5b, 0xa55a36, 0x35658f, 0x8f6a2c, 0x94485a };

// Розкладка як на Xbox: ряд ігор унизу, вибрана плитка більша і стоїть першою зліва; меню — значками вгорі по центру
constexpr float SMALL = 168, BIGS = 232, GAP = 16, STEP = SMALL + GAP, EDGE = 64, BOTTOM = 640;
constexpr float DOCK_Y = 54, DOCK_R = 26;   // верхній рядок: усе вирівняно по цій лінії

// Пружина (як у системному меню): швидко доходить до цілі з легким перельотом і відскоком.
struct Spring {
    float x = 0, v = 0;
    void step(float target, float dt, float freq = 5.f, float damping = .7f) {
        const float w = 2 * float(M_PI) * freq;
        int n = std::max(1, int(std::ceil(dt / .004f)));       // дрібні кроки — стабільно на будь-якому dt
        float h = dt / n;
        for (int i = 0; i < n; i++) { v += (-w * w * (x - target) - 2 * damping * w * v) * h; x += v * h; }
    }
};

float nowSec() { return float(armTicksToNs(armGetSystemTick()) / 1000000ULL) / 1000.f; }   // реальний час, с

float approach(float cur, float target, float dt, float speed = 14.f) {
    return cur + (target - cur) * (1.f - std::exp(-dt * speed));
}

std::string fmtPlay(u64 m) {
    char b[48];
    if (m < 60) snprintf(b, sizeof b, T("%u хв"), unsigned(m));
    else if (m % 60) snprintf(b, sizeof b, T("%u год %u хв"), unsigned(m / 60), unsigned(m % 60));
    else snprintf(b, sizeof b, T("%u год"), unsigned(m / 60));
    return b;
}

std::string lowerAscii(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

std::string firstLetter(const std::string& s) {
    if (s.empty()) return "?";
    size_t n = 1;
    while (n < s.size() && (Uint8(s[n]) & 0xC0) == 0x80) n++;
    return s.substr(0, n);
}

struct Tile { sys::Game g; Image icon; bool tried = false; float scale = 1.f; Spring sp{ 1.f, 0.f }; Color tint{}; };
struct Opt { std::string label, hint; bool danger = false; std::function<void()> fn; };
struct Modal { std::string title, sub; std::vector<Opt> opts; Image icon{}; };   // icon — у меню гри
struct Notif { std::string msg; Color c; bool hasColor; std::string time; };
enum Zone { ZRow, ZDock, ZTop, ZModal, ZQS, ZLock, ZSet, ZLib };
enum HitKind { HTile, HDock, HAvatar, HOpt, HShade, HQsItem, HQsPanel, HCloseGame, HSetSec, HSetItem, HTopIcon, HLib };

// Налаштування: розділи ліворуч, пункти праворуч.
enum SetKind { SToggle, SChoice, SAction, SInfo };
struct SetItem {
    SetKind kind; std::string label, value;     // value — для вибору, дії й відомостей
    bool on = false, danger = false;
    std::function<void(int)> change;            // перемикач/дія: 0; вибір: -1 / +1
};
struct SetSection { std::string name, note; std::vector<SetItem> items; };
struct Rect { float x, y, w, h; };
struct Hit { Rect r; HitKind kind; int idx, sub; };

// Панель керування (згори): плитки-перемикачі й рядки фокусу
enum CcTileId { CWifi, CBt, CPlane, CPads, CSleep, CCloseGame };
enum CcRow { RHeader, RTiles, RBright, RVol, RClear, RGame };

struct DockItem { const char* name; const char* icon; };
// Швидкі налаштування в доку немає: вони відкриваються кнопкою −, утриманням HOME або свайпом від правого краю.
// Homebrew у доку немає: hbmenu відкривається, як і в стандартному меню, через Альбом з утриманою R
// Бібліотека — не в меню: між головним екраном і бібліотекою перемикають бампери L / R
constexpr int DOCK_N = 5;
const DockItem DOCK[DOCK_N] = {
    { "Альбом", "album" }, { "Пошук", "search" }, { "Контролери", "controller" },
    { "Налаштування", "settings" }, { "Живлення", "power" } };
// індекси іконок у icons[]: 0 альбом, 1 пошук, 2 контролер, 3 повзунки, 4 homebrew, 5 живлення, 6 дзвіночок, 7 шестірня
constexpr int ICON_BELL = 6, ICON_GEAR = 7, ICON_LIBRARY = 8, DOCK_ALBUM = 0;
const int DOCK_ICON[DOCK_N] = { 0, 1, 2, ICON_GEAR, 5 };

class App {
public:
    int run();

private:
    // стан
    Config cfg;
    bool running = true, dirty = false;
    float dirtyTimer = 0;
    std::vector<Tile> tiles;
    std::vector<int> view;
    bool loading = true;
    int gi = 0, di = 0, mi = 0;
    Zone zone = ZRow, beforeModal = ZRow;
    std::string query;
    Modal modal;
    std::vector<Notif> notifs;
    int unread = 0;
    std::vector<Hit> hits;
    std::vector<std::pair<Rect, u64>> hintHits;

    // анімації
    std::vector<Rect> tileRects; Spring rowRing[4];   // прямокутники плиток у ряду (для екрана запуску) і рамка фокуса
    float scroll = 0, ringX = 0, ringA = 0, capA = 0, qsA = 0, modalA = 0, toastA = 0;
    bool ringInit = false;
    Spring ringSp;
    std::string toastMsg; Color toastColor{}; bool toastHasColor = false; float toastLeft = 0;
    std::string lastFocusSig;
    float time = 0;

    // статус
    sys::Power pw; sys::Net nt; sys::Pads pads;
    bool statusInit = false, lowWarned = false;
    float statusTimer = 0;
    std::string clockStr = "--:--", dateStr;
    s32 tzOffset = 0;
    u64 nowPosix = 0;

    // профілі
    std::vector<sys::User> users;
    std::vector<Image> avatars;
    int curUser = -1;

    // швидкі налаштування
    std::vector<int> ccTiles, rows;
    int ccRow = 1, ccCol = 0, ccDragRow = -1;
    float ccFill[8] = {}, ccBrightShown = .5f, ccVolShown = .5f, ccSlideX = 0, ccSlideW = 1;
    float ccFoc[8] = {}, ccGearFoc = 0;
    Spring ccGrow[8], ccPop[8], ccKnobB, ccKnobV, ccRing[5]; bool ccRingInit = false;
    bool btOn = true, ccHasBright = false, ccHasVol = false;   // наявність яскравості й гучності — раз при відкритті, не щокадру
    float bright = .5f, vol = .5f;
    // натискання: елемент коротко «присідає», а дія виконується після цього (як у системному меню)
    std::string pressKey; float pressT = 1;
    std::function<void()> pending; float pendingT = 0;
    Spring pressSp{ 1.f, 0.f };
    void pressFx(const std::string& k, bool sound = true) {
        if (!sound) {} else if (k.rfind("tile", 0) == 0) snd::play(snd::Launch); else if (k.rfind("qs", 0) != 0) snd::play(snd::Decide);
        if (cfg.haptics) sys::vibratePress(); pressKey = k; pressT = 0; pressSp.x = 1.f; pressSp.v = -3.6f; }   // «удар» вниз, далі пружина повертає
    float pressScale(const std::string& k) const {
        if (k != pressKey || pressT > 1.2f) return 1.f;
        return pressSp.x;
    }
    void later(std::function<void()> f, float d = .13f) { pending = std::move(f); pendingT = d; }
    bool wifiOn = true, planeOn = false;
    std::vector<bg::Option> bgs;
    int bgIndex = 0;
    std::string infoFw, infoAms; float infoTemp = 0; s64 sdFree = 0, sdTotal = 0, nandFree = 0, nandTotal = 0;

    // ресурси
    Image icons[9];

    // ввід
    PadState pad;
    u64 heldDir = 0; float repeatT = 0;
    bool touching = false; float tx0 = 0, ty0 = 0, tx = 0, ty = 0;
    enum Drag { DNone, DRow, DCc, DTopEdge, DSlider, DLib } drag = DNone;
    float dragOff = 0; bool dragMoved = false;
    bool freeRow = false; float freeTarget = 0;   // ряд прокручено пальцем незалежно від вибору
    float velX = 0, lastTx = 0, flingT = 0;   // швидкість пальця для «вжуху» і час плавного гальмування

    Color accCur = rgb(0xece8e1);                     // поточний акцент (плавно перетікає до цільового)
    Color accent() const { return accCur; }
    void updateAccent(float dt) {
        Color tgt = rgb(ACCENTS[std::clamp(cfg.accent, 0, 4)]);
        if (cfg.accent == ACCENT_GAME) {
            tgt = rgb(0xece8e1);
            if (!view.empty() && gi >= 0 && gi < int(view.size())) { const Tile& t = tiles[view[gi]]; if (t.icon && t.icon.tone) tgt = rgb(t.icon.tone); }
        }
        accCur = mix(accCur, tgt, 1.f - std::exp(-dt * 7.f));
    }
    Color ground() const { return rgb(bgs.empty() ? 0x000000 : bgs[bgIndex].ground); }

    // --- логіка ---
    void loadResources();
    void rebuildView(u64 keepId = 0);
    void updateStatus();
    void notify(const std::string& m, const Color* c = nullptr);
    std::string fmtLast(u64 t) const;
    bool soundsOk = false;
    u64 lastAlbum = 0;
    // екран блокування (режим HOME-меню)
    u64 lockKey = 0; int lockN = 0; bool resumeAfterUnlock = false;
    std::string nameOf(u64 id) const { for (auto& t : tiles) if (t.g.id == id) return t.g.name; return T("гру"); }
    bool isActive(int idx) const {
#ifdef NXS_QLAUNCH
        return idx >= 0 && idx < int(view.size()) && sys::game::active() && tiles[view[idx]].g.id == sys::game::id();
#else
        (void)idx; return false;
#endif
    }
    void quickClose();
    void resumeGame();
    void onMessage(u32 msg);
    void lockPress(u64 key);
    void drawLock();
    Zone lastZone = ZRow;
    void openModal(Modal m) { if (zone != ZModal) { beforeModal = zone; snd::play(snd::DialogOpen); } modal = std::move(m); mi = 0; zone = ZModal; }
    void closeModal() { zone = beforeModal; }
    void openQS();
    void closeQS() { zone = ZRow; }
    void launch(int idx);
    void openOptions(int idx);
    void openInfo(int idx);
    void startGame(int idx);
    void drawSplash(float dt);
    bool splashOn = false; int splashTile = -1; float splashA = 0; Spring splashSp; Rect splashFrom{}; Image splashBlur{};
    void confirmDelete(int idx);
    void openPower();
    void openProfiles();
    void search();
    void dockAction(int i);
    bool ccOn(int t) const;
    void ccRows();
    void ccTile(int t);
    void ccSlide(int row, float v);
    void ccIcon(int t, float cx, float cy, Color c);
    const char* ccLabel(int t) const;
    void applyBg();
    void markDirty() { dirty = true; dirtyTimer = 1.f; }

    // --- налаштування ---
    std::vector<SetSection> sets;
    int si = 0, sj = 0; bool setInItems = false;
    float setA = 0, setScroll = 0, setRing = 0;
    std::vector<float> setKnob;
    // сумісність з утилітами на SD
    bool bootMarked = false; u64 bootTick = armGetSystemTick();
    bool gameShown = false;
    // Сон: перед ним малювання повністю зупиняється — інакше програма може застрягти на виводі кадру,
    // коли система вимикає екран, і консоль не прокинеться. Знову малюємо після «прокинулись» (26) або першого вводу.
    bool asleep = false;
    // Чи меню зараз на екрані. Системному меню am надсилає 1 («на передній план») і 2 («у фон»),
    // а стан фокусу libnx для нього не оновлюється — через це меню малювало у фоні і зависало на виводі кадру.
    bool inFront = true;
    bool onScreen() const {
#ifdef NXS_QLAUNCH
        return inFront || !sys::game::active();          // без гри на екрані може бути лише меню
#else
        return appletGetFocusState() == AppletFocusState_InFocus;
#endif
    }
    void goSleep() {
#ifdef NXS_QLAUNCH
        asleep = true; sys::log("sleep requested"); sys::sleepNow();
#endif
    }    // гра вже побувала на екрані: до того — «Запуск…», після — «Призупинено»
    float homeAt = -10, homeHidAt = -10;        // час останньої дії HOME: повідомлення системи й подія hid можуть прийти обидва   // HOME-меню: запобіжник від циклу падінь уже скинуто
    u64 ovlCombo = 0; sys::HblKey hbl; u64 memMB = 0, memPeakMB = 0, memResMB = 0;
    bool keyHeld(u64 k) { return k && (padGetButtons(&pad) & k); }
    void openSettings();
    // бібліотека: сітка всіх ігор, як у SteamOS
    int li = 0; float libA = 0, libScroll = 0, libDragStart = 0; Spring libRing[4]; bool libRingInit = false;
    void openLibrary() { if (view.empty()) return; li = std::clamp(gi, 0, int(view.size()) - 1); libRingInit = false; zone = ZLib; snd::play(snd::DialogOpen); }
    void closeLibrary() { gi = li; freeRow = false; zone = ZRow; }
    void drawLibrary(float dt);
    void openSettingsAt(int section) { openSettings(); si = section; sj = 0; buildSettings(); }
    void buildSettings();
    void settingsChange(int dir);
    void reloadUsers();
    void confirmHomeSwitch(bool toOriginal);
    void drawSettings(float dt);

    // --- ввід ---
    void input(float dt);
    void press(u64 k);
    void handleTap(float x, float y);

    // --- малювання ---
    void draw(float dt);
    void drawTop();
    void drawRow(float dt);
    void drawDock(float dt);
    Spring dockSp[8], dockRing; float dockFoc[8] = {}, dockRingA = 0, dockLabelA = 0; bool dockRingInit = false;
    void drawHints();
    void drawToast(float dt);
    void drawModal();
    void drawQS(float dt);
    void keyGlyph(const std::string& k, float& x, float y, bool measureOnly, float& width);
    void icon(int i, float cx, float cy, float size, Color c);
};

// ======================================================================
void App::loadResources() {
    const char* names[9] = { "album", "search", "controller", "sliders", "homebrew", "power", "bell", "settings", "library" };
    for (int i = 0; i < 9; i++) {
        std::string p = std::string(NXS_RES "icons/") + names[i] + ".png";
        icons[i] = imageFromFile(p.c_str());
    }
}

void App::icon(int i, float cx, float cy, float size, Color c) {
    if (i < 0 || i >= 9 || !icons[i]) return;
    imageTint(icons[i], cx - size / 2, cy - size / 2, size, size, c);
}

std::string App::fmtLast(u64 t) const {
    if (!t) return T("Ще не запускалась");
    long long d = ((long long)nowPosix + tzOffset) / 86400 - ((long long)t + tzOffset) / 86400;
    if (d <= 0) return T("Сьогодні");
    if (d == 1) return T("Вчора");
    char b[32]; snprintf(b, sizeof b, T("%lld дн. тому"), d); return b;
}

void App::rebuildView(u64 keepId) {
    if (!keepId && gi < int(view.size())) keepId = tiles[view[gi]].g.id;
    view.clear();
    std::string q = lowerAscii(query);
    for (int i = 0; i < int(tiles.size()); i++)
        if (q.empty() || lowerAscii(tiles[i].g.name).find(q) != std::string::npos) view.push_back(i);
    std::stable_sort(view.begin(), view.end(), [&](int a, int b) {
        const auto& A = tiles[a].g; const auto& B = tiles[b].g;
        return A.lastPlayed > B.lastPlayed;
    });
    gi = 0;
    for (int i = 0; i < int(view.size()); i++) if (tiles[view[i]].g.id == keepId) gi = i;
}

void App::notify(const std::string& m, const Color* c) {
    notifs.insert(notifs.begin(), { m, c ? *c : Color{}, c != nullptr, clockStr });
    if (notifs.size() > 30) notifs.pop_back();
    if (zone != ZQS) unread++;
    toastMsg = m; toastHasColor = c != nullptr; if (c) toastColor = *c; toastLeft = 2.6f;
}

void App::updateStatus() {
    u64 ts = 0;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_LocalSystemClock, &ts))) {
        TimeCalendarTime cal; TimeCalendarAdditionalInfo info;
        if (R_SUCCEEDED(timeToCalendarTimeWithMyRule(ts, &cal, &info))) {
            static const char* WD[7] = { "Неділя", "Понеділок", "Вівторок", "Середа", "Четвер", "П'ятниця", "Субота" };
            static const char* MO[12] = { "січня", "лютого", "березня", "квітня", "травня", "червня", "липня", "серпня", "вересня", "жовтня", "листопада", "грудня" };
            static const char* WD_EN[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
            static const char* MO_EN[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
            if (i18n::get() == i18n::En) dateStr = std::string(WD_EN[info.wday % 7]) + ", " + MO_EN[(cal.month + 11) % 12] + " " + std::to_string(cal.day);
            else dateStr = std::string(WD[info.wday % 7]) + ", " + std::to_string(cal.day) + " " + MO[(cal.month + 11) % 12];
            char b[8]; snprintf(b, sizeof b, "%02d:%02d", cal.hour, cal.minute);
            clockStr = b; tzOffset = info.offset;
        }
        nowPosix = ts;
    }
    sys::Power p = sys::power();
    if (statusInit && p.docked != pw.docked) notify(p.docked ? T("Консоль у доку") : T("Консоль знято з дока"));
    if (statusInit && p.charger != pw.charger) {
        char b[64];
        if (p.charger) snprintf(b, sizeof b, T("Зарядку під'єднано · %d%%"), p.percent); else snprintf(b, sizeof b, T("Зарядку від'єднано"));
        notify(b);
    }
    if (!p.charger && p.percent <= 15 && !lowWarned) {
        char b[128]; snprintf(b, sizeof b, T("Низький заряд: %d%%. Під'єднай зарядку"), p.percent);
        Color red = rgb(0xb8473f); notify(b, &red); lowWarned = true;
    }
    if (p.charger || p.percent > 20) lowWarned = false;
    pw = p;
    nt = sys::net();
    sys::Pads pd = sys::pads();
    if (statusInit && pd.any() != pads.any()) notify(pd.any() ? T("Контролер під'єднано") : T("Контролер від'єднано"));
    pads = pd;
    u64 ac = sys::albumCount();                      // кнопка знімка: нових файлів в Альбомі побільшало
    if (statusInit && ac > lastAlbum) notify(T("Знімок екрана збережено в Альбом"));
    lastAlbum = ac;
    statusInit = true;
}

// ---------- дії ----------
void App::launch(int idx) {
    if (idx < 0 || idx >= int(view.size())) return;
    const auto& g = tiles[view[idx]].g;
#ifdef NXS_QLAUNCH
    if (sys::game::active()) {
        if (sys::game::id() == g.id) { sys::game::toForeground(); return; }     // та сама гра — просто повертаємось
        std::string other = nameOf(sys::game::id());
        openModal({ i18n::fmt("Закрити «%s»?", other.c_str()), T("Щоб запустити іншу гру, цю треба закрити. Незбережений прогрес буде втрачено."), {
            { T("Скасувати"), "", false, [this] { closeModal(); } },
            { T("Закрити й запустити"), "", true, [this, idx] { closeModal(); sys::game::close(); launch(idx); } } } });
        return;
    }
    gameShown = false;
    // екран запуску (як в Android 17): іконка «виростає» з плитки в центр, далі стартує гра
    {
        splashFrom = idx < int(tileRects.size()) ? tileRects[idx] : Rect{ EDGE, BOTTOM - BIGS, BIGS, BIGS };
        splashTile = view[idx]; splashOn = true; splashSp = { 0.f, 0.f }; splashA = 0;
        freeImage(splashBlur);                                     // фон екрана запуску — розмита обкладинка гри
        const auto& jpg = tiles[view[idx]].g.iconJpg;
        if (!jpg.empty()) splashBlur = imageBlurredFromMemory(jpg.data(), jpg.size());
    }
    later([this, idx] { startGame(idx); }, .34f);
#else
    if (!sys::canLaunch()) {
        openModal({ T("Запуск ігор недоступний"),
                    T("Програму відкрито як аплет. Відкрий hbmenu через будь-яку гру з утриманням R — тоді ігри запускатимуться."),
                    { { T("Зрозуміло"), "", false, [this] { closeModal(); } } } });
        return;
    }
    if (sys::launch(g.id)) { toastMsg = i18n::fmt("Запуск: %s…", g.name.c_str()); toastHasColor = false; toastLeft = 5; running = false; }
    else { snd::play(snd::Error); notify(i18n::fmt("Не вдалося запустити «%s»", g.name.c_str())); }
#endif
}

void App::startGame(int idx) {
#ifdef NXS_QLAUNCH
    if (idx < 0 || idx >= int(view.size())) { splashOn = false; return; }
    const auto& g = tiles[view[idx]].g;
    int r = sys::game::start(g.id, g.startupUser);
    if (r <= 0) splashOn = false;                               // вибір гравця скасовано або помилка — екран запуску прибираємо
    if (r < 0) { snd::play(snd::Error); notify(i18n::fmt("Не вдалося запустити «%s»", g.name.c_str())); }
#else
    (void)idx;
#endif
}

void App::drawSplash(float dt) {
    splashA = approach(splashA, splashOn ? 1.f : 0.f, dt, 12);
    if (splashA < .01f || splashTile < 0 || splashTile >= int(tiles.size())) return;
    splashSp.step(splashOn ? 1.f : 0.f, dt, 3.2f, .72f);        // плавно, з ледь помітним перельотом
    const float k = splashSp.x;
    const Tile& t = tiles[splashTile];
    fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(255 * std::clamp(splashA, 0.f, 1.f))));
    if (splashBlur) {                                              // розмита обкладинка на весь екран, притемнена
        imageCover(splashBlur, splashA);
        fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(110 * std::clamp(splashA, 0.f, 1.f))));
    }
    const float S = 200, ex = 640 - S / 2, ey = 300 - S / 2;
    const float x = splashFrom.x + (ex - splashFrom.x) * k, y = splashFrom.y + (ey - splashFrom.y) * k;
    const float sz = splashFrom.w + (S - splashFrom.w) * k, rad = 16 + 30 * std::clamp(k, 0.f, 1.f);
    if (t.icon) image(t.icon, x, y, sz, sz, rad, splashA);
    else { fillRound(x, y, sz, sz, rad, withA(t.tint, splashA)); textCentered(firstLetter(t.g.name), int(64 * sz / SMALL), Semi, x + sz / 2, y + sz / 2, withA(INK, splashA)); }
    const float ta = std::clamp((k - .5f) * 2, 0.f, 1.f) * splashA;
    textMid(t.g.name, 24, Semi, 640, ey + S + 44, withA(INK, ta), Center, 900);
}

void App::resumeGame() {
#ifdef NXS_QLAUNCH
    if (sys::game::active()) sys::game::toForeground();
#endif
}

void App::quickClose() {
#ifdef NXS_QLAUNCH
    if (!sys::game::active()) return;
    std::string name = nameOf(sys::game::id());
    if (zone == ZQS) zone = ZRow;
    openModal({ i18n::fmt("Закрити «%s»?", name.c_str()), T("Незбережений прогрес буде втрачено."), {
        { T("Закрити"), "", true, [this] { closeModal(); sys::game::close(); } },   // без сповіщення «закрито»
        { T("Скасувати"), "", false, [this] { closeModal(); } } } });
#endif
}

void App::openOptions(int idx) {
    if (idx < 0 || idx >= int(view.size())) return;
    const auto& g = tiles[view[idx]].g;
    Modal m{ g.name, g.version.empty() ? std::string() : i18n::fmt("Версія %s", g.version.c_str()), {} };
    m.icon = tiles[view[idx]].icon;
    bool act = isActive(idx);
    m.opts.push_back({ act ? T("Продовжити") : T("Запустити"), "", false, [this, idx] { closeModal(); launch(idx); } });
    if (act) m.opts.push_back({ T("Закрити гру"), "", true, [this] { closeModal(); quickClose(); } });
    m.opts.push_back({ T("Інформація"), "", false, [this, idx] { openInfo(idx); } });
    m.opts.push_back({ T("Видалити"), "", true, [this, idx] { confirmDelete(idx); } });
    openModal(std::move(m));
}

void App::confirmDelete(int idx) {
    if (idx < 0 || idx >= int(view.size())) return;
    const sys::Game g = tiles[view[idx]].g;
    openModal({ i18n::fmt("Видалити «%s»?", g.name.c_str()), T("Гру буде видалено з консолі. Щоб грати знову, її доведеться встановити заново."), {
        { T("Скасувати"), "", false, [this] { closeModal(); } },
        { T("Видалити"), "", true, [this, g] {
            closeModal();
#ifdef NXS_QLAUNCH
            if (sys::game::active() && sys::game::id() == g.id) sys::game::close();
#endif
            if (!sys::deleteGame(g.id)) { snd::play(snd::Error); notify(i18n::fmt("Не вдалося видалити «%s»", g.name.c_str())); return; }
            for (int i = 0; i < int(tiles.size()); i++)
                if (tiles[i].g.id == g.id) { freeImage(tiles[i].icon); tiles.erase(tiles.begin() + i); break; }
            rebuildView();
            notify(i18n::fmt("«%s» видалено", g.name.c_str()));
        } } } });
}

void App::openInfo(int idx) {
    const auto& g = tiles[view[idx]].g;
    char id[40]; snprintf(id, sizeof id, "%016lX", g.id);
    char n[16]; snprintf(n, sizeof n, "%u", g.launches);
    std::string sub = (g.version.empty() ? std::string() : i18n::fmt("Версія %s", g.version.c_str()) + " · ") + "ID " + id;
    openModal({ g.name, sub, {
        { T("Награно"), g.playMinutes ? fmtPlay(g.playMinutes) : "—", false, [this] { closeModal(); } },
        { T("Запусків"), n, false, [this] { closeModal(); } },
        { T("Закрити"), "", false, [this] { closeModal(); } },
    } });
}

void App::openPower() {
    bool payload = sys::rebootGoesToPayload();
    openModal({ T("Живлення"), "", {
#ifdef NXS_QLAUNCH
        { T("Режим сну"), "", false, [this] { closeModal(); goSleep(); } },
#endif
        { T("Перезавантажити"), payload ? T("у Hekate") : "", false, [this] { cfg.save(); sys::reboot(); } },
        { T("Вимкнути"), "", true, [this] { cfg.save(); sys::shutdown(); } },
        { T("Скасувати"), "", false, [this] { closeModal(); } },
    } });
}

void App::openProfiles() {
    Modal m{ T("Хто грає?"), T("Час у грі показується для вибраного профілю"), {} };
    for (int i = 0; i < int(users.size()); i++)
        m.opts.push_back({ users[i].name, i == curUser ? T("поточний") : "", false, [this, i] {
            curUser = i;
            for (auto& t : tiles) { std::vector<sys::Game> one{ t.g }; sys::refreshStats(one, users[i].uid); t.g = one[0]; }
            rebuildView();
            closeModal();
            notify(i18n::fmt("Профіль: %s", users[i].name.c_str()));
        } });
    if (m.opts.empty()) m.opts.push_back({ T("Профілів не знайдено"), "", false, [this] { closeModal(); } });
    openModal(std::move(m));
}

void App::search() {
    std::string q = query;
    if (!sys::keyboard(q, T("Назва гри"))) return;
    query = q;
    rebuildView();
    if (!query.empty() && view.empty()) notify(i18n::fmt("Нічого не знайдено за «%s»", query.c_str()));
}

void App::dockAction(int i) {
    switch (i) {
    case 0:
        // з override_key «!R» Альбом без утриманої кнопки відкриває hbmenu, а не знімки
        if (!hbl.needHeld && hbl.key && !keyHeld(hbl.key)) {
            openModal({ T("Альбом"), i18n::fmt("Так налаштовано в Atmosphère: без утриманої %s Альбом відкриває hbmenu. Утримуй %s і відкрий Альбом ще раз.", sys::keyName(hbl.key).c_str(), sys::keyName(hbl.key).c_str()), {
                { T("Відкрити hbmenu"), "", false, [this] { closeModal(); sys::showAlbum(); } },
                { T("Зрозуміло"), "", false, [this] { closeModal(); } } } });
            break;
        }
        sys::showAlbum(); break;
    case 1: search(); break;
    case 2: sys::showControllers(); break;
    case 3: openSettings(); break;
    case 4: openPower(); break;
    }
}

void App::applyBg() {
    if (bgs.empty()) return;
    bg::apply(bgs[bgIndex]);
    cfg.background = bgs[bgIndex].id;
    markDirty();
}

// ---------- налаштування ----------
void App::reloadUsers() {
    AccountUid keep = curUser >= 0 ? users[curUser].uid : AccountUid{};
    for (auto& a : avatars) freeImage(a);
    avatars.clear();
    users = sys::users();
    for (auto& u : users) avatars.push_back(u.avatarJpg.empty() ? Image{} : imageFromMemory(u.avatarJpg.data(), u.avatarJpg.size()));
    curUser = users.empty() ? -1 : 0;
    for (int i = 0; i < int(users.size()); i++) if (users[i].uid.uid[0] == keep.uid[0] && users[i].uid.uid[1] == keep.uid[1]) curUser = i;
}

void App::confirmHomeSwitch(bool toOriginal) {
    bool payload = sys::rebootGoesToPayload();
    std::string sub = toOriginal
        ? T("Після перезавантаження запуститься стандартне HOME-меню з усіма системними налаштуваннями. Щоб повернути onyxshell, відкрий його з hbmenu (через Альбом) і вибери «Повернути onyxshell».")
        : T("Після перезавантаження замість стандартного HOME-меню знову запуститься onyxshell.");
#ifdef NXS_QLAUNCH
    if (sys::game::active()) sub += T(" Запущену гру буде закрито.");
#endif
    if (payload) sub += T(" Перезавантаження йде через Hekate: там знову вибери Atmosphère.");
    openModal({ toOriginal ? T("Перезавантажити в оригінальне меню?") : T("Повернути onyxshell?"), sub, {
        { T("Перезавантажити"), "", false, [this, toOriginal] {
            bool ok = toOriginal ? sys::useOriginalHome() : sys::useShellHome();
            if (!ok) { closeModal(); snd::play(snd::Error); notify(T("Не вдалося змінити HOME-меню: файл на SD-карті недоступний")); return; }
            cfg.save();
            sys::reboot();
        } },
        { T("Скасувати"), "", false, [this] { closeModal(); } } } });
}

void App::buildSettings() {
    sets.clear();
    auto toggle = [](std::string label, bool on, std::function<void(int)> fn) { SetItem it{ SToggle, std::move(label), "" }; it.on = on; it.change = std::move(fn); return it; };
    auto choice = [](std::string label, std::string v, std::function<void(int)> fn) { SetItem it{ SChoice, std::move(label), std::move(v) }; it.change = std::move(fn); return it; };
    auto action = [](std::string label, std::string v, std::function<void(int)> fn, bool danger = false) { SetItem it{ SAction, std::move(label), std::move(v) }; it.danger = danger; it.change = std::move(fn); return it; };
    auto info = [](std::string label, std::string v) { return SetItem{ SInfo, std::move(label), std::move(v) }; };

    // Оболонка: вигляд і відгук onyxshell (фон видно позаду, поки цей розділ відкритий)
    {
        SetSection s{ T("Оболонка"), T("Свої фони — картинки (PNG, JPG) і анімовані WebP у sd:/config/onyxshell/backgrounds. Панель керування: кнопка −, утримання HOME або свайп униз від верхнього краю екрана."), {} };
        s.items.push_back(choice(T("Мова оболонки"), i18n::name(cfg.lang), [this](int d) {
            cfg.lang = (cfg.lang + d + i18n::Count) % i18n::Count; i18n::set(cfg.lang); markDirty(); }));
        s.items.push_back(choice(T("Колір акценту"), T(ACCENT_NAMES[std::clamp(cfg.accent, 0, 5)]), [this](int d) { cfg.accent = (cfg.accent + d + 6) % 6; markDirty(); }));
        if (!bgs.empty())
            s.items.push_back(choice(T("Фон"), T(bgs[bgIndex].name.c_str()), [this](int d) { bgIndex = (bgIndex + d + int(bgs.size())) % int(bgs.size()); applyBg(); }));
        s.items.push_back(choice(T("Затемнення фону"), std::to_string(cfg.dim) + "%", [this](int d) { cfg.dim = std::clamp(cfg.dim + 10 * d, 0, 90); markDirty(); }));
        s.items.push_back(toggle(T("Вібрація при навігації"), cfg.haptics, [this](int) { cfg.haptics = !cfg.haptics; markDirty(); }));
        if (soundsOk) s.items.push_back(toggle(T("Звуки інтерфейсу"), cfg.sounds, [this](int) { cfg.sounds = !cfg.sounds; snd::setEnabled(cfg.sounds); markDirty(); }));
        sets.push_back(std::move(s));
    }
    // Інтернет
    {
        SetSection s{ T("Інтернет"), T("Пошук мереж і введення пароля — стандартне системне вікно. Воно відкривається, лише коли консоль не підключена."), {} };
        bool wifi = sys::wifiEnabled();
        std::string net = sys::ssid();
        s.items.push_back(toggle("Wi-Fi", wifi, [this, wifi](int) { sys::setWifi(!wifi); wifiOn = !wifi; }));
        s.items.push_back(action(T("Підключитися до мережі"), "", [this](int) {
            if (!sys::wifiEnabled()) { notify(T("Спершу ввімкни Wi-Fi")); return; }
            int r = sys::connectNetwork();
            if (r == 0) notify(i18n::fmt("Уже підключено: %s", sys::ssid().c_str()));
            else if (r < 0) { snd::play(snd::Error); notify(T("Не вдалося відкрити вікно підключення")); }
        }));
        s.items.push_back(info(T("Мережа"), net.empty() ? T("Не підключено") : net));
        s.items.push_back(info(T("IP-адреса"), net.empty() ? "—" : sys::ipAddress()));
        s.items.push_back(info(T("MAC-адреса"), sys::macAddress()));
        sets.push_back(std::move(s));
    }
    // Профілі
    {
        SetSection s{ T("Профілі"), T("Ім'я, аватар і новий профіль — стандартні системні вікна."), {} };
        for (int i = 0; i < int(users.size()); i++)
            s.items.push_back(action(users[i].name, T("Змінити"), [this, i](int) {
                AccountUid uid = users[i].uid;
                openModal({ users[i].name, "", {
                    { T("Змінити ім'я"), "", false, [this, uid] { closeModal(); sys::editUserName(uid); reloadUsers(); buildSettings(); } },
                    { T("Змінити аватар"), "", false, [this, uid] { closeModal(); sys::editUserIcon(uid); reloadUsers(); buildSettings(); } },
                    { T("Скасувати"), "", false, [this] { closeModal(); } } } });
            }));
        s.items.push_back(action(T("Додати профіль"), "", [this](int) { sys::createUser(); reloadUsers(); buildSettings(); }));
        sets.push_back(std::move(s));
    }
    // Контролери
    {
        SetSection s{ T("Контролери"), "", {} };
        bool bt = sys::bluetoothEnabled();
        s.items.push_back(action(T("Під'єднати або змінити порядок"), "", [](int) { sys::showControllers(); }));
        s.items.push_back(action(T("Оновити контролери"), "", [](int) { sys::updateControllers(); }));
        s.items.push_back(toggle("Bluetooth", bt, [this, bt](int) { sys::setBluetooth(!bt); if (!bt) planeOn = false; }));
        sets.push_back(std::move(s));
    }
    // amiibo
    {
        SetSection s{ "amiibo", T("Кожен пункт відкриває стандартне вікно: прикладіть amiibo до правого стіка."), {} };
        s.items.push_back(action(T("Власник і ім'я"), "", [](int) { sys::showAmiibo(sys::AmiiboOwner); }));
        s.items.push_back(action(T("Видалити дані гри"), "", [](int) { sys::showAmiibo(sys::AmiiboErase); }));
        s.items.push_back(action(T("Відновити дані"), "", [](int) { sys::showAmiibo(sys::AmiiboRestore); }));
        s.items.push_back(action(T("Скинути amiibo"), "", [](int) { sys::showAmiibo(sys::AmiiboFormat); }, true));
        sets.push_back(std::move(s));
    }
    // Сон
    {
        static const char* HAND[6] = { "1 хв", "3 хв", "5 хв", "10 хв", "30 хв", "Ніколи" };
        static const char* DOCKP[6] = { "1 год", "2 год", "3 год", "6 год", "12 год", "Ніколи" };
        SetSection s{ T("Сон"), "", {} };
        sys::Sleep sl = sys::sleepSettings();
        int h = std::clamp(sl.handheld, 0, 5), c = std::clamp(sl.console, 0, 5);
        s.items.push_back(choice(T("Автосон у руках"), T(HAND[h]), [sl](int d) { auto n = sl; n.handheld = (n.handheld + d + 6) % 6; sys::setSleepSettings(n); }));
        s.items.push_back(choice(T("Автосон на телевізорі"), T(DOCKP[c]), [sl](int d) { auto n = sl; n.console = (n.console + d + 6) % 6; sys::setSleepSettings(n); }));
        s.items.push_back(toggle(T("Засинати під час відео"), sl.media, [sl](int) { auto n = sl; n.media = !n.media; sys::setSleepSettings(n); }));
        s.items.push_back(toggle(T("Прокидатися, коли під'єднано живлення"), sl.wakeOnPower, [sl](int) { auto n = sl; n.wakeOnPower = !n.wakeOnPower; sys::setSleepSettings(n); }));
        sets.push_back(std::move(s));
    }
    // Система
    {
        SetSection s{ T("Система"), T("Мова — для ігор і системних вікон, діє після перезавантаження. Мова самої оболонки — у розділі «Оболонка»."), {} };
        std::string name = sys::deviceName();
        s.items.push_back(action(T("Ім'я консолі"), name, [this, name](int) {
            std::string n = name;
            if (sys::keyboard(n, T("Ім'я консолі")) && !n.empty() && n != name) { sys::setDeviceName(n); notify(i18n::fmt("Ім'я консолі: %s", n.c_str())); }
        }));
        auto langs = sys::languages();
        u64 cur = sys::language();
        int li = 0;
        for (int i = 0; i < int(langs.size()); i++) if (langs[i] == cur) li = i;
        if (!langs.empty())
            s.items.push_back(choice(T("Мова системи"), sys::languageName(cur), [langs, li](int d) { sys::setLanguage(langs[(li + d + int(langs.size())) % int(langs.size())]); }));
        bool sd = sys::albumOnSd();
        s.items.push_back(choice(T("Зберігати знімки"), sd ? T("SD-карта") : T("Пам'ять консолі"), [sd](int) { sys::setAlbumOnSd(!sd); }));
        bool nfc = sys::nfcEnabled(), usb = sys::usb3Enabled(), au = sys::autoUpdate(), ad = sys::autoDownload(), up = sys::infoUpload();
        s.items.push_back(toggle("NFC", nfc, [nfc](int) { sys::setNfc(!nfc); }));
        s.items.push_back(toggle(T("USB 3.0 у доку"), usb, [usb](int) { sys::setUsb3(!usb); }));
        s.items.push_back(toggle(T("Автооновлення ігор"), au, [au](int) { sys::setAutoUpdate(!au); }));
        s.items.push_back(toggle(T("Автозавантаження куплених ігор"), ad, [ad](int) { sys::setAutoDownload(!ad); }));
        s.items.push_back(toggle(T("Надсилати дані про консоль"), up, [up](int) { sys::setInfoUpload(!up); }));
        s.items.push_back(info(T("Прошивка"), sys::firmware()));
        s.items.push_back(info("Atmosphère", sys::atmosphere()));
        s.items.push_back(info(T("Регіон"), sys::region()));
        s.items.push_back(info(T("Серійний номер"), sys::serial()));
        s.items.push_back(info(T("Оболонка"), std::string("onyxshell ") + NXS_VERSION));
        sets.push_back(std::move(s));
    }
    // HOME-меню
    {
        SetSection s{ T("HOME-меню"), "", {} };
        auto st = sys::homeState();
        s.items.push_back(info(T("Після перезавантаження"), st == sys::Home::Shell ? "onyxshell" : T("оригінальне меню")));
        if (st == sys::Home::Shell) {
            s.items.push_back(action(T("Перезавантажити в оригінальне меню"), "", [this](int) { confirmHomeSwitch(true); }));
            s.note = T("У стандартному меню є всі системні налаштування, яких тут немає. Повернення — з hbmenu, теж із перезавантаженням.");
        } else if (st == sys::Home::Original) {
            s.items.push_back(action(T("Повернути onyxshell"), "", [this](int) { confirmHomeSwitch(false); }));
            s.note = T("Зараз вимкнено: після перезавантаження стартує стандартне меню.");
        } else {
            s.note = T("onyxshell ще не встановлено як HOME-меню (немає atmosphere/contents/0100000000001000/exefs.nsp).");
        }
        sets.push_back(std::move(s));
    }
    si = std::clamp(si, 0, int(sets.size()) - 1);
    sj = std::clamp(sj, 0, std::max(0, int(sets[si].items.size()) - 1));
    setKnob.resize(sets[si].items.size());
    for (int i = 0; i < int(setKnob.size()); i++) setKnob[i] = sets[si].items[i].on ? 1.f : 0.f;
}

void App::openSettings() {
    // нові файли в папці фонів підхоплюються при кожному відкритті
    std::string cur = bgs.empty() ? cfg.background : bgs[bgIndex].id;
    bgs = bg::scan();
    bgIndex = 0;
    for (int i = 0; i < int(bgs.size()); i++) if (bgs[i].id == cur) bgIndex = i;
    buildSettings();
    setInItems = false; sj = 0; setScroll = 0;
    zone = ZSet;
}

void App::settingsChange(int dir) {
    if (!setInItems || sj >= int(sets[si].items.size())) return;
    SetItem it = sets[si].items[sj];                 // копія: buildSettings перебудує список
    if (it.kind == SInfo || !it.change) return;
    if (it.kind == SChoice) { it.change(dir ? dir : 1); snd::play(snd::SliderTick); }
    else if (dir) return;                             // ←/→ змінюють лише вибір
    else if (it.kind == SToggle) { it.change(0); snd::play(it.on ? snd::ToggleOff : snd::ToggleOn); }
    else { it.change(0); }
    std::vector<float> keep = setKnob;
    if (zone == ZSet || (zone == ZModal && beforeModal == ZSet)) buildSettings();
    if (keep.size() == setKnob.size()) setKnob = keep;   // перемикач доїжджає анімацією
}

// ---------- ввід ----------
void App::press(u64 k) {
    const int n = int(view.size());
    if (k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)) freeRow = false;   // кнопки — ряд знову йде за вибором
    if (zone == ZModal) {
        if (k & HidNpadButton_AnyUp) mi = std::max(0, mi - 1);
        if (k & HidNpadButton_AnyDown) mi = std::min(int(modal.opts.size()) - 1, mi + 1);
        if (k & HidNpadButton_A) { auto fn = modal.opts[mi].fn; pressFx("opt" + std::to_string(mi)); if (fn) later(fn, .1f); }
        if (k & HidNpadButton_B) { snd::play(snd::Back); closeModal(); }
        return;
    }
    if (zone == ZSet) {
        const int ns = int(sets.size()), ni = int(sets[si].items.size());
        auto pickSection = [&](int n) { if (n == si) return; si = n; sj = 0; setScroll = 0; buildSettings(); };
        if (!setInItems) {
            if (k & HidNpadButton_AnyUp) { if (si == 0) snd::play(snd::Limit); pickSection(std::max(0, si - 1)); }
            if (k & HidNpadButton_AnyDown) { if (si == ns - 1) snd::play(snd::Limit); pickSection(std::min(ns - 1, si + 1)); }
            if ((k & (HidNpadButton_AnyRight | HidNpadButton_A)) && ni) { setInItems = true; sj = 0; }
            if (k & HidNpadButton_B) { snd::play(snd::Back); zone = ZDock; }
            return;
        }
        const SetItem& it = sets[si].items[sj];
        if (k & HidNpadButton_AnyUp) sj = std::max(0, sj - 1);
        if (k & HidNpadButton_AnyDown) sj = std::min(ni - 1, sj + 1);
        if (k & HidNpadButton_AnyLeft) { if (it.kind == SChoice) { pressFx("set" + std::to_string(sj), false); settingsChange(-1); } else setInItems = false; }
        if ((k & HidNpadButton_AnyRight) && it.kind == SChoice) { pressFx("set" + std::to_string(sj), false); settingsChange(1); }
        if ((k & HidNpadButton_A) && it.kind != SInfo) {
            bool act = it.kind == SAction;
            pressFx("set" + std::to_string(sj), act);
            if (act) later([this] { settingsChange(0); }); else settingsChange(0);
        }
        if (k & HidNpadButton_B) { snd::play(snd::Back); setInItems = false; }
        return;
    }
    if (zone == ZQS) {
        ccRows();
        if (rows[ccRow] == RTiles) {                  // сітка по 4: спершу рух усередині неї
            if ((k & HidNpadButton_AnyUp) && ccCol >= 4) { ccCol -= 4; return; }
            if ((k & HidNpadButton_AnyDown) && ccCol + 4 < int(ccTiles.size())) { ccCol += 4; return; }
        }
        if (k & HidNpadButton_AnyUp) { if (ccRow == 0) snd::play(snd::Limit); ccRow = std::max(0, ccRow - 1); }
        if (k & HidNpadButton_AnyDown) { if (ccRow == int(rows.size()) - 1) snd::play(snd::Limit); ccRow = std::min(int(rows.size()) - 1, ccRow + 1); }
        if (rows[ccRow] == RHeader || rows[ccRow] == RGame) ccCol = std::min(ccCol, 1);
        const int row = rows[ccRow], d = (k & HidNpadButton_AnyLeft) ? -1 : (k & HidNpadButton_AnyRight) ? 1 : 0;
        if (d && (row == RHeader || row == RGame)) ccCol = std::clamp(ccCol + d, 0, 1);
        if (d && row == RTiles) {
            int nc = std::clamp(ccCol + d, 0, int(ccTiles.size()) - 1);
            if (nc == ccCol) snd::play(snd::Limit);
            ccCol = nc;
        }
        if (d && (row == RBright || row == RVol)) { ccSlide(row, (row == RBright ? bright : vol) + .1f * d); snd::play(snd::SliderTick); }
        if (k & HidNpadButton_A) {
            if (row == RGame && ccCol == 0) { pressFx("qsgame0"); later([this] { closeQS(); resumeGame(); }); }
            else if (row == RGame) { pressFx("qsgame1"); later([this] { quickClose(); }); }
            else if (row == RHeader && ccCol == 0) { pressFx("qsgear"); later([this] { closeQS(); openSettings(); }); }
            else if (row == RHeader) { pressFx("qspower"); later([this] { closeQS(); openPower(); }); }
            else if (row == RTiles) { pressFx("qstile" + std::to_string(ccCol), false); int t = ccTiles[ccCol]; later([this, t] { ccTile(t); }, .08f); }
            else if (row == RClear) { pressFx("qsclear"); notifs.clear(); }
        }
        if (k & (HidNpadButton_B | HidNpadButton_Minus)) { snd::play(snd::Back); closeQS(); }
        return;
    }
    if (k & HidNpadButton_Minus) { openQS(); return; }
    if (zone == ZLib) {
        constexpr int C = 6;
        const int last = n - 1;
        int prev = li;
        if (k & HidNpadButton_AnyLeft) li = std::max(0, li - 1);
        if (k & HidNpadButton_AnyRight) li = std::min(last, li + 1);
        if (k & HidNpadButton_AnyUp) li = li - C >= 0 ? li - C : li;
        if (k & HidNpadButton_AnyDown) li = std::min(last, li + C);
        if ((k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight | HidNpadButton_AnyUp | HidNpadButton_AnyDown)) && li == prev) snd::play(snd::Limit);
        if ((k & HidNpadButton_A) && n) { pressFx("lib" + std::to_string(li)); int g = li; later([this, g] { gi = g; launch(g); }, .16f); }
        if ((k & HidNpadButton_Plus) && n) openOptions(li);
        if (k & (HidNpadButton_B | HidNpadButton_L)) { snd::play(snd::Back); closeLibrary(); }   // L — на головний екран
        return;
    }
    if ((k & HidNpadButton_R) && (zone == ZRow || zone == ZDock || zone == ZTop)) { openLibrary(); return; }   // R — бібліотека
    if (zone == ZTop) {
        if (k & (HidNpadButton_AnyDown | HidNpadButton_B)) zone = ZRow;
        if (k & HidNpadButton_AnyRight) { zone = ZDock; di = 0; }
        if (k & HidNpadButton_A) { pressFx("top"); later([this] { openProfiles(); }); }
    } else if (zone == ZRow) {
        if ((k & HidNpadButton_AnyLeft) && gi == 0) snd::play(snd::Limit);
        if ((k & HidNpadButton_AnyRight) && gi >= n - 1) snd::play(snd::Limit);
        if (k & HidNpadButton_AnyLeft) gi = std::max(0, gi - 1);
        if (k & HidNpadButton_AnyRight) gi = std::min(n - 1, gi + 1);
        if (k & HidNpadButton_AnyUp) zone = ZDock;
        if ((k & HidNpadButton_A) && n) { pressFx("tile" + std::to_string(gi)); int g = gi; later([this, g] { launch(g); }, .16f); }
        if ((k & HidNpadButton_Plus) && n) openOptions(gi);
        if (k & HidNpadButton_X) quickClose();

        if ((k & HidNpadButton_B) && !query.empty()) { snd::play(snd::Back); query.clear(); rebuildView(); }
    } else if (zone == ZDock) {
        if ((k & HidNpadButton_AnyLeft) && di == 0) zone = ZTop;   // ліворуч від меню — профіль
        else if (k & HidNpadButton_AnyLeft) di = di - 1;
        if (k & HidNpadButton_AnyRight) di = std::min(DOCK_N - 1, di + 1);
        if (k & (HidNpadButton_AnyDown | HidNpadButton_B)) zone = ZRow;
        if (k & HidNpadButton_A) { pressFx("dock" + std::to_string(di)); int d = di; later([this, d] { dockAction(d); }, .22f); }
    }
    if (gi < 0) gi = 0;
}

void App::input(float dt) {
    padUpdate(&pad);
    u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad);
    // повтор напрямків при утриманні
    const u64 dirs = HidNpadButton_AnyLeft | HidNpadButton_AnyRight | HidNpadButton_AnyUp | HidNpadButton_AnyDown;
    // хтось набирає комбінацію оверлею (Ultrahand/Tesla): кнопки комбінації меню не обробляє
    if (ovlCombo) {
        u64 mods = ovlCombo & ~dirs;
        if (mods && (held & mods) == mods) down &= ~ovlCombo;
    }
    u64 dirDown = down & dirs;
    if (dirDown) { heldDir = dirDown; repeatT = .38f; }
    else if (held & heldDir) { repeatT -= dt; if (repeatT <= 0) { down |= heldDir & held; repeatT = .09f; } }
    else heldDir = 0;
    if (zone == ZLock) {
        if (down) lockPress(down & ~dirs ? (down & ~dirs) : down);
        HidTouchScreenState lt{}; hidGetTouchScreenStates(&lt, 1);
        if (lt.count > 0 && !touching) { touching = true; lockPress(1ULL << 63); }
        else if (lt.count == 0) touching = false;
        return;
    }
    if (down && !pending) press(down);

    // сенсорний екран
    HidTouchScreenState ts{};
    hidGetTouchScreenStates(&ts, 1);
    if (ts.count > 0) {
        tx = float(ts.touches[0].x); ty = float(ts.touches[0].y);
        if (!touching) {
            touching = true; tx0 = tx; ty0 = ty; dragMoved = false; velX = 0; lastTx = tx; flingT = 0;
            // ряд ігор тягнеться пальцем; свайп униз від верхнього краю відкриває панель керування,
            // у панелі повзунки тягнуться пальцем, а свайп угору її закриває
            drag = DNone;
            if (zone == ZQS) {
                drag = DCc;
                for (auto& h : hits)
                    if (h.kind == HQsItem && (h.idx == RBright || h.idx == RVol) && tx >= h.r.x && tx <= h.r.x + h.r.w && ty >= h.r.y && ty <= h.r.y + h.r.h) {
                        drag = DSlider; ccDragRow = h.idx; ccSlideX = h.r.x; ccSlideW = h.r.w;
                    }
            } else if (zone == ZLib && ty > 96) { drag = DLib; libDragStart = libScroll; }
            else if ((zone == ZRow || zone == ZDock || zone == ZTop) && ty < 24) drag = DTopEdge;
            else if (zone != ZModal && zone != ZSet && ty > BOTTOM - BIGS - 40 && ty < BOTTOM + 20 && !view.empty()) drag = DRow;
        }
        if (std::fabs(tx - tx0) > 12 || std::fabs(ty - ty0) > 12) dragMoved = true;
        if (drag == DRow && dragMoved) dragOff = tx - tx0;
        // згладжена швидкість пальця, пікселі за секунду
        if (dt > 0) velX = velX * .6f + ((tx - lastTx) / dt) * .4f;
        lastTx = tx;
        if (drag == DLib && dragMoved) libScroll = std::max(0.f, libDragStart - (ty - ty0));
        if (drag == DTopEdge && ty - ty0 > 50) { drag = DNone; dragMoved = true; snd::play(snd::DialogOpen); openQS(); }
        if (drag == DCc && ty0 - ty > 60) { drag = DNone; dragMoved = true; snd::play(snd::Back); closeQS(); }
        if (drag == DSlider) { dragMoved = true; ccSlide(ccDragRow, (tx - ccSlideX - 24) / std::max(1.f, ccSlideW - 48)); }
    } else if (touching) {
        touching = false;
        float dx = tx - tx0;
        if (drag == DRow && dragMoved) {
            // «вжух»: ряд їде далі за інерцією — додаємо шлях, який пройшов би з такою швидкістю, гальмуючи
            // вибрана гра не змінюється: ряд лише прокручується вільно і доїжджає за інерцією
            (void)dx;
            float glide = std::fabs(velX) > 600 ? velX * .45f : 0;
            if (glide != 0) flingT = .9f;   // м'якше, довше гальмування після «вжуху»
            zone = ZRow;
            scroll -= dragOff;              // ряд їде далі з того місця, де його відпустили
            dragOff = 0;
            freeRow = true; freeTarget = scroll - glide;
        } else if (!dragMoved) { snd::play(snd::Touch); handleTap(tx, ty); }
        if (drag == DSlider) snd::play(snd::SliderTick);
        drag = DNone; ccDragRow = -1;
    }
}

void App::handleTap(float x, float y) {
    for (auto& [r, btn] : hintHits)                    // нижні підказки лежать поверх усього
        if (x >= r.x && y >= r.y && x <= r.x + r.w && y <= r.y + r.h) { if (!pending) press(btn); return; }
    for (int i = int(hits.size()) - 1; i >= 0; i--) {
        const Hit& h = hits[i];
        if (x < h.r.x || y < h.r.y || x > h.r.x + h.r.w || y > h.r.y + h.r.h) continue;
        switch (h.kind) {
        case HTile: {                                  // як в оригіналі: перше торкання вибирає, торкання вибраної — запускає
            if (zone != ZRow || gi != h.idx) { zone = ZRow; gi = h.idx; return; }
            pressFx("tile" + std::to_string(gi)); int g = gi; later([this, g] { launch(g); }, .16f); return;
        }
        case HDock: { zone = ZDock; di = h.idx; pressFx("dock" + std::to_string(di)); int d = di; later([this, d] { dockAction(d); }, .22f); return; }
        case HAvatar: zone = ZTop; pressFx("top"); later([this] { openProfiles(); }); return;
        case HOpt: mi = h.idx; pressFx("opt" + std::to_string(mi)); if (modal.opts[mi].fn) later(modal.opts[mi].fn, .1f); return;
        case HShade: if (h.idx == 1) closeQS(); else closeModal(); return;
        case HCloseGame: quickClose(); return;
        case HQsItem: {
            for (int r = 0; r < int(rows.size()); r++) if (rows[r] == h.idx) ccRow = r;
            if (h.idx == RGame) { ccCol = h.sub; if (h.sub == 0) { pressFx("qsgame0"); later([this] { closeQS(); resumeGame(); }); } else { pressFx("qsgame1"); later([this] { quickClose(); }); } return; }
            if (h.idx == RHeader && h.sub == 0) { pressFx("qsgear"); later([this] { closeQS(); openSettings(); }); }
            else if (h.idx == RHeader) { pressFx("qspower"); later([this] { closeQS(); openPower(); }); }
            else if (h.idx == RTiles) { ccCol = h.sub; pressFx("qstile" + std::to_string(h.sub), false); int t = ccTiles[h.sub]; later([this, t] { ccTile(t); }, .08f); }
            else if (h.idx == RClear) { pressFx("qsclear"); notifs.clear(); }
            else ccSlide(h.idx, (x - h.r.x - 24) / std::max(1.f, h.r.w - 48));
            return;
        }
        case HQsPanel: return;             // торкання панелі не закриває її
        case HTopIcon: {
            int k = h.idx;
            pressFx("topicon" + std::to_string(k));
            later([this, k] {
                if (k <= 1) openQS();
                else if (k == 2) openSettingsAt(1);           // розділ «Інтернет»
                else sys::showControllers();
            });
            return;
        }
        case HLib: {
            if (zone != ZLib) return;
            if (li != h.idx) { li = h.idx; return; }                  // перше торкання вибирає, друге — запускає
            pressFx("lib" + std::to_string(li)); int g = li; later([this, g] { gi = g; launch(g); }, .16f); return;
        }
        case HSetSec:
            if (h.idx != si) { si = h.idx; sj = 0; setScroll = 0; buildSettings(); }
            setInItems = false; return;
        case HSetItem: {
            setInItems = true; sj = h.idx;
            const SetItem& it = sets[si].items[sj];
            if (it.kind == SInfo) return;
            bool act = it.kind == SAction;
            pressFx("set" + std::to_string(sj), act);
            if (act) later([this] { settingsChange(0); }); else settingsChange(it.kind == SChoice ? 1 : 0);
            return;
        }
        }
    }
    if (zone == ZQS) closeQS();            // торкання поза панеллю закриває її
}

// ---------- малювання ----------
// Кнопка-підказка як на Switch: білий кружок із темною літерою; + і − намальовані лініями, рівно по центру.
void App::keyGlyph(const std::string& k, float& x, float y, bool measureOnly, float& width) {
    const float D = 26;
    bool wide = k.size() > 1 && k != "−";
    float w = wide ? std::max(D, textWidth(k, 12, Semi) + 16.f) : D;
    width = w;
    if (measureOnly) return;
    float cy = y + D / 2;
    fillRound(x, y, w, D, D / 2, INK);
    Color dark = rgb(0x000000);
    if (k == "+") { line(x + w / 2 - 5.5f, cy, x + w / 2 + 5.5f, cy, 2.2f, dark); line(x + w / 2, cy - 5.5f, x + w / 2, cy + 5.5f, 2.2f, dark); }
    else if (k == "−") line(x + w / 2 - 5.5f, cy, x + w / 2 + 5.5f, cy, 2.2f, dark);
    else textCentered(k, 13, Semi, x + w / 2, cy, dark);
    x += w;
}

void App::drawTop() {
    // профіль
    const float AV = 44;
    float ax = EDGE, ay = DOCK_Y - AV / 2;
    const std::string uname = curUser >= 0 ? users[curUser].name : T("Гравець");
    int nameW = textWidth(uname, 17, Medium);
    if (zone == ZTop) strokeRound(ax - 6, ay - 6, AV + 12 + nameW + 22, AV + 12, (AV + 12) / 2, 2.5f, accent());
    { float ps = pressScale("top"); if (ps < 1) { ax += AV / 2 * (1 - ps); ay += AV / 2 * (1 - ps); } }
    const float as = AV * pressScale("top");
    if (curUser >= 0 && avatars[curUser]) image(avatars[curUser], ax, ay, as, as, as / 2);
    else { fillCircle(ax + AV / 2, ay + AV / 2, AV / 2, RAISE2); strokeCircle(ax + AV / 2, ay + AV / 2, AV / 2, 1, LINE2); textCentered(firstLetter(uname), 17, Semi, ax + AV / 2, ay + AV / 2, INK); }
    textMid(uname, 17, Medium, EDGE + AV + 12, DOCK_Y, INK);
    hits.push_back({ { EDGE - 6, DOCK_Y - AV / 2 - 6, AV + 12 + nameW + 22, AV + 12 }, HAvatar, 0, 0 });

    // праворуч: годинник, батарея, Wi-Fi, контролери (лише коли від'єднані)
    float x = 1280 - EDGE, cy = DOCK_Y;
    int cw = textWidth(clockStr, 17, Medium);
    textMid(clockStr, 17, Medium, x, cy, INK, Right);
    if (unread) fillCircle(x - cw - 10, cy, 4, accent());                       // є непрочитані сповіщення
    hits.push_back({ { x - cw - 10, 24, cw + 20.f, 56 }, HTopIcon, 0, 0 });      // годинник -> сповіщення
    float batRight = x - cw - 12;
    x -= cw + 24;

    char pct[8]; snprintf(pct, sizeof pct, "%d%%", pw.percent);
    bool low = pw.percent <= 15 && !pw.charger;
    Color bc = low ? DANGER : INK2;
    int pw_ = textWidth(pct, 17, Regular);
    textMid(pct, 17, Regular, x, cy, bc, Right);
    x -= pw_ + 8;
    float bx = x - 30, by = cy - 7;
    strokeRound(bx, by, 30, 14, 4, 1.5f, low ? DANGER : INK3);
    fillRect(bx + 30, by + 4, 2, 6, INK3);
    fillRound(bx + 2.5f, by + 2.5f, std::max(2.f, 25.f * pw.percent / 100.f), 9, 1.5f, low ? DANGER : INK);
    if (pw.charger) {
        float ox = bx - 14, oy = by - 1;
        const float bolt[] = { ox + 7, oy, ox + 1, oy + 9, ox + 5.5f, oy + 9, ox + 4.5f, oy + 16, ox + 11, oy + 6, ox + 6.5f, oy + 6 };
        polygon(bolt, 6, INK);
        bx -= 16;
    }
    hits.push_back({ { bx - 6, 24, batRight - bx + 6, 56 }, HTopIcon, 1, 0 });    // батарея -> швидкі налаштування
    x = bx - 24;
    if (pw.docked) {                                                               // режим дока: значок телевізора
        float tx = x - 24, ty = cy - 9;
        strokeRound(tx, ty, 24, 15, 3, 1.6f, INK2);
        line(tx + 7, ty + 19, tx + 17, ty + 19, 1.6f, INK2);
        x -= 24 + 18;
    }
    hits.push_back({ { x - 30, 24, 36, 56 }, HTopIcon, 2, 0 });                   // Wi-Fi -> Налаштування → Інтернет

    {   // Wi-Fi: класичне «віяло» — крапка й три дуги; світиться стільки дуг, скільки рівнів сигналу
        const float fx = x - 11, fy = cy + 8;
        const bool conn = nt.wifiEnabled && nt.connected;
        auto col = [&](bool on) { Color c = on ? INK : withA(INK3, .5f); return nvgRGBA(c.r, c.g, c.b, c.a); };
        nvgLineCap(vg, NVG_ROUND);
        for (int k = 1; k <= 3; k++) {
            nvgBeginPath(vg);
            nvgArc(vg, fx, fy, 4.5f * k + 1.5f, -3 * NVG_PI / 4, -NVG_PI / 4, NVG_CW);
            nvgStrokeWidth(vg, 2.4f);
            nvgStrokeColor(vg, col(conn && nt.bars >= k));
            nvgStroke(vg);
        }
        nvgLineCap(vg, NVG_BUTT);
        fillCircle(fx, fy - .5f, 2.f, conn ? INK : withA(INK3, .5f));
    }
    x -= 22 + 20;

    auto joy = [&](bool left, int bat) {
        float jx = x - 30;
        fillRound(jx + (left ? 0 : 4), cy - 8, 8, 16, 4, INK2);
        for (int i = 0; i < 4; i++) fillRound(jx + 12 + i * 5, cy - 4, 3, 9, 1, i < bat ? INK : withA(INK3, .45f));
        x -= 42;
    };
    float padRight = x;
    if (pads.pro) joy(true, pads.proBat);
    if (pads.right) joy(false, pads.rightBat);
    if (pads.left) joy(true, pads.leftBat);
    if (x < padRight) hits.push_back({ { x + 6, 24, padRight - x, 56 }, HTopIcon, 3, 0 });   // Joy-Con -> вікно контролерів
}

void App::drawRow(float dt) {
    const int n = int(view.size());
    // підпис над рядом — лише для завантаження й пошуку
    std::string shelf = loading ? T("Завантаження ігор…") : !query.empty() ? i18n::fmt("Результати для «%s» · B, щоб скинути", query.c_str()) : std::string();
    text(shelf, 14, Medium, EDGE, BOTTOM - BIGS - 34, INK2);
    if (n == 0) {
        if (!loading) {
            strokeRound(EDGE, BOTTOM - SMALL, 520, SMALL, 14, 1, LINE2);
            text(query.empty() ? T("Ігор не знайдено") : T("Нічого не знайдено"), 16, Regular, EDGE + 260, BOTTOM - SMALL / 2, INK2, Center);
        }
        ringA = approach(ringA, 0, dt, 20);
        tileRects.clear();
        return;
    }
    gi = std::clamp(gi, 0, n - 1);
    // ряд «прилипає» лівим краєм: вибрана гра перша зліва, поки праворуч є що показати
    const float total = n * SMALL + (n - 1) * GAP + (BIGS - SMALL);
    const float maxScroll = std::max(0.f, total - (1280 - 2 * EDGE));
    flingT = std::max(0.f, flingT - dt);
    float target = freeRow ? std::clamp(freeTarget, 0.f, maxScroll) : std::min(gi * STEP, maxScroll);
    scroll = approach(scroll, target, dt, flingT > 0 ? 5.f : 12.f);
    const float vs = scroll - dragOff;

    // реальні (анімовані) розміри: вибрана плавно росте, сусіди розсуваються
    tileRects.assign(n, Rect{});
    std::vector<float> foc(n);
    float x = EDGE - vs;
    for (int i = 0; i < n; i++) {
        Tile& t = tiles[view[i]];
        t.sp.step(i == gi ? 1.f : 0.f, dt, 5.f, .6f);
        foc[i] = std::clamp(t.sp.x, -.1f, 1.15f);
        float w = SMALL + (BIGS - SMALL) * foc[i];
        tileRects[i] = { x, BOTTOM - w, w, w };
        x += w + GAP;
    }
    ringA = approach(ringA, zone == ZRow ? 1.f : 0.f, dt, 20);

    int decodeBudget = 3;
    auto drawTile = [&](int i) {
        Tile& t = tiles[view[i]];
        Rect r = tileRects[i];
        if (r.x > 1280 + 40 || r.x + r.w < -40) return;
        const float ps = pressScale("tile" + std::to_string(i)), k = std::clamp(foc[i], 0.f, 1.f);
        float w = r.w * ps, h = r.h * ps, tx = r.x + (r.w - w) / 2, ty = r.y + (r.h - h);
        const float rad = 10 + 4 * k;
        if (!t.icon && !t.tried && decodeBudget > 0 && !t.g.iconJpg.empty()) {
            t.icon = imageFromMemory(t.g.iconJpg.data(), t.g.iconJpg.size());
            t.tried = true; decodeBudget--;
        }
        if (k > .01f) {                                       // плитка «піднімається»: м'яка тінь під нею
            NVGpaint sh = nvgBoxGradient(vg, tx, ty + 14 * k, w, h, rad, 30, nvgRGBA(0, 0, 0, Uint8(170 * k)), nvgRGBA(0, 0, 0, 0));
            nvgBeginPath(vg); nvgRect(vg, tx - 40, ty - 20, w + 80, h + 80); nvgFillPaint(vg, sh); nvgFill(vg);
        }
        if (t.icon) image(t.icon, tx, ty, w, h, rad);
        else {
            fillRound(tx, ty, w, h, rad, t.tint);
            textCentered(firstLetter(t.g.name), int(56 * w / SMALL), Semi, tx + w / 2, ty + h / 2, withA(INK, .9f));
        }
        if (k > .01f) {                                       // назва всередині вибраної плитки, на затемненні знизу (як на Xbox)
            NVGpaint gr = nvgLinearGradient(vg, tx, ty + h * .5f, tx, ty + h, nvgRGBA(0, 0, 0, 0), nvgRGBA(0, 0, 0, Uint8(210 * k)));
            nvgBeginPath(vg); nvgRoundedRect(vg, tx, ty, w, h, rad); nvgFillPaint(vg, gr); nvgFill(vg);
            const auto& g = t.g;
            const bool sub = g.playMinutes > 0;
            text(g.name, 20, Regular, tx + 14, ty + h - (sub ? 52 : 36), withA(INK, k), Left, int(w - 28));
            if (sub) text(i18n::fmt("Награно %s", fmtPlay(g.playMinutes).c_str()), 13, Regular, tx + 14, ty + h - 26, withA(INK2, k), Left, int(w - 28));
        }
        hits.push_back({ { tx, ty, w, h }, HTile, i, 0 });
    };
    for (int i = 0; i < n; i++) if (i != gi) drawTile(i);
    drawTile(gi);                                             // вибрана — поверх сусідів

    // рамка фокуса кольору акценту (від гри), їде на пружині
    {
        Rect r = tileRects[gi];
        const float ps = pressScale("tile" + std::to_string(gi)), k = std::clamp(foc[gi], 0.f, 1.f);
        float w = r.w * ps, tx = r.x + (r.w - w) / 2, ty = r.y + (r.h - r.h * ps);
        const float rt[4] = { tx - 5, ty - 5, w + 10, r.h * ps + 10 };
        if (!ringInit) { for (int q = 0; q < 4; q++) rowRing[q] = { rt[q], 0 }; ringInit = true; }
        for (int q = 0; q < 4; q++) rowRing[q].step(rt[q], dt, 5.5f, .62f);
        if (ringA > .01f) strokeRound(rowRing[0].x, rowRing[1].x, rowRing[2].x, rowRing[3].x, 15 + 4 * k, 3, withA(accent(), ringA));
    }
    capA = 1;
}

void App::drawDock(float dt) {
    // Меню — значками вгорі по центру, між профілем і годинником (як на Xbox). Фокус: значок пружинисто росте,
    // кругла рамка кольору акценту їде між значками, під значком з'являється підпис. Звуки — системні.
    const bool inDock = zone == ZDock;
    auto cxOf = [](int i) { return 640 + (i - (DOCK_N - 1) / 2.f) * 66; };
    dockRingA = approach(dockRingA, inDock ? 1.f : 0.f, dt, 18);
    if (!dockRingInit) { dockRing = { cxOf(di), 0 }; dockRingInit = true; }
    dockRing.step(cxOf(di), dt, 5.5f, .6f);
    for (int i = 0; i < DOCK_N; i++) {
        const float cx = cxOf(i), cy = DOCK_Y;
        const bool f = inDock && di == i;
        dockSp[i].step(f ? 1.15f : 1.f, dt, 5.f, .45f);
        const float r = DOCK_R * dockSp[i].x * pressScale("dock" + std::to_string(i));
        dockFoc[i] = approach(dockFoc[i], f ? 1.f : 0.f, dt, 16);
        // темний напівпрозорий круг з контуром — значок не губиться на світлому фоні (як на Xbox)
        fillCircle(cx, cy, r, mix(rgb(0x000000, 120), rgb(0x3a3a3a, 200), dockFoc[i]));
        strokeCircle(cx, cy, r, 1, withA(INK, .18f + .1f * dockFoc[i]));
        icon(DOCK_ICON[i], cx, cy, 24 * r / DOCK_R, mix(withA(INK, .85f), INK, dockFoc[i]));
        hits.push_back({ { cx - 32, cy - 32, 64, 64 }, HDock, i, 0 });
    }
    if (dockRingA > .01f) {
        const float r = DOCK_R * dockSp[di].x * pressScale("dock" + std::to_string(di)) + 4;
        strokeCircle(dockRing.x, DOCK_Y, r, 2.5f, withA(accent(), dockRingA));
    }
    dockLabelA = approach(dockLabelA, inDock ? 1.f : 0.f, dt, 14);
    if (dockLabelA > .01f)
        textMid(T(DOCK[di].name), 14, Medium, cxOf(di), DOCK_Y + DOCK_R + 22 + (1 - dockLabelA) * 6, withA(INK, dockLabelA), Center);
}

void App::drawHints() {
    std::vector<std::pair<std::string, std::string>> h;
    switch (zone) {
    case ZRow:
        if (!query.empty()) h.push_back({ "B", T("Скинути пошук") });
        h.push_back({ "R", T("Бібліотека") });
        h.push_back({ "−", T("Панель керування") });
        h.push_back({ "+", T("Опції") });
#ifdef NXS_QLAUNCH
        if (sys::game::active()) h.push_back({ "X", T("Закрити гру") });
#endif
        h.push_back({ "A", isActive(gi) ? T("Продовжити") : T("Запустити") });
        break;
    case ZDock: h = { { "B", T("Назад") }, { "A", T("Відкрити") } }; break;
    case ZTop:  h = { { "B", T("Назад") }, { "A", T("Змінити профіль") } }; break;
    case ZModal: h = { { "B", T("Назад") }, { "A", "OK" } }; break;
    case ZQS: {
        int r = ccRow < int(rows.size()) ? rows[ccRow] : RTiles;
        h.push_back({ "B", T("Закрити") });
        if (r == RBright || r == RVol) h.push_back({ "← →", T("Змінити") });
        else h.push_back({ "A", r == RHeader ? (ccCol == 0 ? T("Налаштування") : T("Живлення")) : r == RGame ? (ccCol == 0 ? T("Продовжити") : T("Закрити")) : r == RClear ? T("Очистити все") : T("Змінити") });
        break;
    }
    case ZSet:
        if (!setInItems) h = { { "B", T("Назад") }, { "A", T("Вибрати") } };
        else {
            SetKind kd = sets[si].items[sj].kind;
            h.push_back({ "B", T("Назад") });
            if (kd == SChoice) h.push_back({ "← →", T("Змінити") });
            else if (kd != SInfo) h.push_back({ "A", kd == SToggle ? T("Змінити") : "OK" });
        }
        break;
    case ZLib: h = { { "L", T("Головна") }, { "+", T("Опції") }, { "A", isActive(li) ? T("Продовжити") : T("Запустити") } }; break;
    case ZLock: break;
    }
    const float cy = 720 - 30, gy = cy - 13;
    float x = 1280 - EDGE;
    hintHits.clear();
    for (int i = int(h.size()) - 1; i >= 0; i--) {
        int lw = textWidth(h[i].second, 15, Medium);
        float kw; float dummy = 0; keyGlyph(h[i].first, dummy, 0, true, kw);
        float right = x;
        x -= lw;
        textMid(h[i].second, 15, Medium, x, cy, INK);
        x -= 10 + kw;
        float kx = x; keyGlyph(h[i].first, kx, gy, false, kw);
        // підказка — це й кнопка: торкання спрацьовує як натискання показаної клавіші
        const std::string& k = h[i].first;
        u64 btn = k == "A" ? HidNpadButton_A : k == "B" ? HidNpadButton_B : k == "X" ? HidNpadButton_X
                : k == "+" ? HidNpadButton_Plus : k == "−" ? HidNpadButton_Minus : k == "L R" ? HidNpadButton_R : k == "R" ? HidNpadButton_R : k == "L" ? HidNpadButton_L
                : k == "← →" ? HidNpadButton_Right : 0;
        if (btn) hintHits.push_back({ { x - 10, gy - 12, right - x + 20, 26 + 24 }, btn });
        x -= 32;
    }
}

void App::drawToast(float dt) {
    toastLeft -= dt;
    toastA = approach(toastA, toastLeft > 0 ? 1.f : 0.f, dt, 14);
    if (toastA < .01f || toastMsg.empty()) return;
    // Як на Xbox: темно-сіра картка з тінню, кругла іконка кольору акценту ліворуч,
    // заголовок і текст двома рядками («Заголовок: текст»), виїжджає справа.
    std::string title = toastMsg, body;
    size_t sep = toastMsg.find(": ");
    if (sep != std::string::npos && sep > 0 && sep < 40) { title = toastMsg.substr(0, sep); body = toastMsg.substr(sep + 2); }
    const int maxw = 360;
    int tw = std::max(textWidth(title, 15, Semi), body.empty() ? 0 : textWidth(body, 14, Regular));
    tw = std::min(tw, maxw);
    const float h = body.empty() ? 60 : 72, w = 16 + 40 + 14 + tw + 22;
    const float x = 1280 - EDGE - w + (1 - toastA) * 40, y = DOCK_Y + DOCK_R + 16;
    NVGpaint sh = nvgBoxGradient(vg, x, y + 6, w, h, 10, 22, nvgRGBA(0, 0, 0, Uint8(150 * toastA)), nvgRGBA(0, 0, 0, 0));
    nvgBeginPath(vg); nvgRect(vg, x - 30, y - 20, w + 60, h + 60); nvgFillPaint(vg, sh); nvgFill(vg);
    fillRound(x, y, w, h, 10, withA(rgb(0x24262a), .96f * toastA));
    const Color ic = toastHasColor ? toastColor : accent();
    fillCircle(x + 16 + 20, y + h / 2, 20, withA(ic, toastA));
    icon(ICON_BELL, x + 36, y + h / 2, 20, withA(rgb(0x101214), toastA));
    const float tx = x + 16 + 40 + 14;
    if (body.empty()) textMid(title, 15, Semi, tx, y + h / 2, withA(INK, toastA), Left, maxw);
    else {
        textMid(title, 15, Semi, tx, y + h / 2 - 11, withA(INK, toastA), Left, maxw);
        textMid(body, 14, Regular, tx, y + h / 2 + 12, withA(INK2, toastA), Left, maxw);
    }
}

void App::drawModal() {
    if (modalA < .01f) return;
    // Вікно: великі шрифти, пункти — темні «пігулки», фокус — одна біла рамка (як на панелі керування)
    const Color SURF = rgb(0x1a1918);
    fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(190 * modalA)));
    hits.push_back({ { 0, 0, 1280, 720 }, HShade, 0, 0 });
    const float w = 600, pad = 32, ROW = 60, GAP = 10;
    const bool hasIcon = bool(modal.icon);
    const float tx = hasIcon ? pad + 72 + 20 : pad, tw = w - tx - pad;
    // підзаголовок переносимо по словах
    std::vector<std::string> lines;
    if (!modal.sub.empty()) {
        std::string cur, word;
        auto flush = [&] {
            std::string t = cur.empty() ? word : cur + " " + word;
            if (textWidth(t, 17, Regular) > int(tw) && !cur.empty()) { lines.push_back(cur); cur = word; }
            else cur = t;
            word.clear();
        };
        for (char c : modal.sub) { if (c == ' ') flush(); else word += c; }
        flush(); if (!cur.empty()) lines.push_back(cur);
    }
    float head = 34 + std::max(hasIcon ? 72.f : 0.f, 34.f + (lines.empty() ? 0 : lines.size() * 24 + 8));
    float h = head + 24 + modal.opts.size() * (ROW + GAP) - GAP + pad;
    float x = 640 - w / 2, y = 360 - h / 2 + (1 - modalA) * 14;
    fillRound(x, y, w, h, 28, withA(rgb(0x000000), modalA));
    strokeRound(x, y, w, h, 28, 1, withA(LINE2, modalA));
    hits.push_back({ { x, y, w, h }, HQsPanel, 0, 0 });
    if (hasIcon) image(modal.icon, x + pad, y + 34, 72, 72, 16, modalA);
    text(modal.title, 26, Semi, x + tx, y + 34, withA(INK, modalA), Left, int(tw));
    float cy = y + 34 + 38;
    for (auto& l : lines) { text(l, 17, Regular, x + tx, cy, withA(INK2, modalA)); cy += 24; }
    cy = y + head + 24;
    for (int i = 0; i < int(modal.opts.size()); i++) {
        const Opt& o = modal.opts[i];
        float ps = pressScale("opt" + std::to_string(i));
        float ow = (w - 2 * pad) * ps, oh = ROW * ps, ox = x + pad + (w - 2 * pad - ow) / 2, oy = cy + (ROW - oh) / 2;
        fillRound(ox, oy, ow, oh, oh / 2, withA(o.danger ? mix(SURF, DANGER, .14f) : SURF, modalA));
        if (i == mi && zone == ZModal) strokeRound(ox - 5, oy - 5, ow + 10, oh + 10, oh / 2 + 5, 2.5f, withA(INK, modalA));
        textMid(o.label, 19, Medium, ox + 26, oy + oh / 2, withA(o.danger ? DANGER : INK, modalA), Left, int(ow - 180));
        if (!o.hint.empty()) textMid(o.hint, 16, Regular, ox + ow - 26, oy + oh / 2, withA(INK2, modalA), Right);
        hits.push_back({ { ox, oy, ow, oh }, HOpt, i, 0 });
        cy += ROW + GAP;
    }
}

// ---------- панель керування (згори, як на телефоні) ----------
void App::openQS() {
    ccTiles.clear();
    ccTiles.push_back(CWifi); ccTiles.push_back(CBt); ccTiles.push_back(CPlane); ccTiles.push_back(CPads);
#ifdef NXS_QLAUNCH
    ccTiles.push_back(CSleep);
    // «Закрити гру» — на картці запущеної гри (як у Guide на Xbox), не плиткою
#endif
    ccHasBright = sys::hasBrightness(); ccHasVol = sys::hasVolume();
    bright = sys::brightness(); vol = sys::volume();
    wifiOn = sys::wifiEnabled(); btOn = sys::bluetoothEnabled(); planeOn = !wifiOn && !btOn;
    infoTemp = sys::temperatureC();
    sys::storage(NcmStorageId_SdCard, sdFree, sdTotal);
    memMB = sys::usedMemoryMB(); memPeakMB = sys::peakMemoryMB(); memResMB = sys::reservedMemoryMB();
    for (int i = 0; i < 8; i++) ccFill[i] = ccOn(i < int(ccTiles.size()) ? ccTiles[i] : -1) ? 1.f : 0.f;
    ccRows();
    ccRow = 0; for (int r = 0; r < int(rows.size()); r++) if (rows[r] == RTiles) ccRow = r;   // фокус — на плитках
    ccCol = 0; unread = 0; ccRingInit = false;
    for (int i = 0; i < 8; i++) { ccGrow[i] = { 1.f, 0.f }; ccPop[i] = { ccFill[i], 0.f }; }
    zone = ZQS;
}

bool App::ccOn(int t) const {
    return t == CWifi ? wifiOn : t == CBt ? btOn : t == CPlane ? planeOn : false;
}

// рядки фокусу: повзунки, плитки (сітка по 4), кнопки внизу, «Очистити все»
void App::ccRows() {
    rows.clear();
#ifdef NXS_QLAUNCH
    if (sys::game::active()) rows.push_back(RGame);  // картка запущеної гри — зверху, як у Guide на Xbox
#endif
    if (ccHasBright) rows.push_back(RBright);
    if (ccHasVol) rows.push_back(RVol);
    rows.push_back(RTiles);
    rows.push_back(RHeader);                          // «Налаштування» і «Живлення» унизу праворуч
    if (!notifs.empty()) rows.push_back(RClear);
    ccRow = std::clamp(ccRow, 0, int(rows.size()) - 1);
}

void App::ccTile(int t) {
    switch (t) {
    case CWifi:  wifiOn = !wifiOn; sys::setWifi(wifiOn); if (wifiOn) planeOn = false; break;
    case CBt:    btOn = !btOn; sys::setBluetooth(btOn); if (btOn) planeOn = false; break;
    case CPlane: planeOn = !planeOn; sys::setWifi(!planeOn); sys::setBluetooth(!planeOn); wifiOn = btOn = !planeOn; break;
    case CPads:  closeQS(); later([] { sys::showControllers(); }, .2f); return;
#ifdef NXS_QLAUNCH
    case CSleep: closeQS(); later([this] { goSleep(); }, .25f); return;
    case CCloseGame: quickClose(); return;
#endif
    default: return;
    }
    snd::play(ccOn(t) ? snd::ToggleOn : snd::ToggleOff);
    for (int i = 0; i < int(ccTiles.size()) && i < 8; i++) if (ccTiles[i] == t) ccPop[i].v = 7.f;   // значок «підстрибує»
}

void App::ccSlide(int row, float v) {
    v = std::clamp(v, 0.f, 1.f);
    if (row == RBright) { bright = v; sys::setBrightness(v); }
    else if (row == RVol) { vol = v; sys::setVolume(v); }
}

// значки плиток малюються вектором: на ввімкненій (залитій акцентом) — чорним, на вимкненій — світлим
void App::ccIcon(int t, float cx, float cy, Color c) {
    switch (t) {
    case CWifi: {
        nvgLineCap(vg, NVG_ROUND);
        for (int k = 1; k <= 3; k++) {
            nvgBeginPath(vg); nvgArc(vg, cx, cy + 8, 4.5f * k + 1.5f, -3 * NVG_PI / 4, -NVG_PI / 4, NVG_CW);
            nvgStrokeWidth(vg, 2.4f); nvgStrokeColor(vg, nvgRGBA(c.r, c.g, c.b, c.a)); nvgStroke(vg);
        }
        nvgLineCap(vg, NVG_BUTT);
        fillCircle(cx, cy + 7.5f, 2, c);
        break;
    }
    case CBt: {
        const float p[] = { cx - 6, cy - 5, cx + 6, cy + 5, cx, cy + 11, cx, cy - 11, cx + 6, cy - 5, cx - 6, cy + 5 };
        polyline(p, 6, 2.2f, c);
        break;
    }
    case CPlane: {
        const float body[] = { cx, cy - 12, cx + 2.2f, cy - 9, cx + 2.2f, cy - 3, cx + 11, cy + 2, cx + 11, cy + 4.5f, cx + 2.2f, cy + 1.5f,
                               cx + 2.2f, cy + 7, cx + 5, cy + 9.5f, cx + 5, cy + 11.5f, cx, cy + 10, cx - 5, cy + 11.5f, cx - 5, cy + 9.5f,
                               cx - 2.2f, cy + 7, cx - 2.2f, cy + 1.5f, cx - 11, cy + 4.5f, cx - 11, cy + 2, cx - 2.2f, cy - 3, cx - 2.2f, cy - 9 };
        polygon(body, 18, c);
        break;
    }
    case CPads: icon(2, cx, cy, 26, c); break;
    case CSleep: {
        nvgBeginPath(vg);
        nvgArc(vg, cx, cy, 10, NVG_PI * .35f, NVG_PI * 1.65f, NVG_CW);
        nvgArc(vg, cx + 5, cy - 3, 8.5f, NVG_PI * 1.45f, NVG_PI * .55f, NVG_CCW);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgRGBA(c.r, c.g, c.b, c.a)); nvgFill(vg);
        break;
    }
    case CCloseGame:
        line(cx - 7, cy - 7, cx + 7, cy + 7, 2.4f, c);
        line(cx + 7, cy - 7, cx - 7, cy + 7, 2.4f, c);
        break;
    }
}

const char* App::ccLabel(int t) const {
    switch (t) {
    case CWifi: return "Wi-Fi";
    case CBt: return "Bluetooth";
    case CPlane: return T("Режим польоту");
    case CPads: return T("Контролери");
    case CSleep: return T("Сон");
    default: return T("Закрити гру");
    }
}

void App::drawQS(float dt) {
    if (qsA < .01f) return;
    ccRows();
    // Подвійна шторка, як в Android 17: праворуч швидкі налаштування, ліворуч сповіщення.
    // Плитки — лише значки: увімкнена — світлий округлий квадрат, вимкнена — темне коло; форма перетікає.
    const Color SURF = rgb(0x1a1918), DARK = rgb(0x0e1214);
    const Color PASTEL = mix(mix(accent(), INK, .55f), rgb(0x9fb8c4), .25f);   // світлий приглушений відтінок акценту
    const float QL = 704, QR = 1280 - EDGE, QW = QR - QL;                       // стовпчик налаштувань
    const float NL = EDGE, NR = 640;                                            // стовпчик сповіщень
    const float SL = 56, TG = 16;
    const int n = int(ccTiles.size()), cols = 4, trows = (n + cols - 1) / cols;
    float H = 112;
    for (int r : rows) if (r == RBright || r == RVol) H += SL + 14;
    H += 10 + trows * ((QW - 3 * TG) / 4 + TG) + 40 + 56 + 26;
    H = std::min(H, 712.f);
    const float open = qsA, off = -H * (1 - open);
    auto stag = [&](int k) { return (1 - open) * (k * 16.f); };
    auto focused = [&](int row) { return zone == ZQS && ccRow < int(rows.size()) && rows[ccRow] == row; };
    float rt[5] = {}; bool hasRing = false;
    auto target = [&](float x, float y, float w, float h, float r) { rt[0] = x - 5; rt[1] = y - 5; rt[2] = w + 10; rt[3] = h + 10; rt[4] = r + 5; hasRing = true; };

    // напівпрозора «акрилова» шторка, як Guide на Xbox: крізь неї злегка видно фон і меню
    fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(120 * open)));
    hits.push_back({ { 0, 0, 1280, 720 }, HShade, 1, 0 });
    fillRound(0, -40 + off, 1280, H + 40, 28, rgb(0x0a0e12, 214));
    hits.push_back({ { 0, 0, 1280, H + off }, HQsPanel, 0, 0 });

    // ліворуч: великий годинник і дата, під ними сповіщення
    text(clockStr, 48, Semi, NL, off + 18, INK);
    text(dateStr, 16, Regular, NL + 2, off + 78, INK2);
    {
        float ny = off + 132 + stag(1);
#ifdef NXS_QLAUNCH
        if (sys::game::active()) {                            // картка запущеної гри, як у Guide на Xbox
            const float CH = 104, cxL = NL, cw = NR - NL;
            fillRound(cxL, ny - 8, cw, CH, 24, SURF);
            const Tile* tg = nullptr;
            for (auto& t : tiles) if (t.g.id == sys::game::id()) tg = &t;
            if (tg && tg->icon) image(tg->icon, cxL + 16, ny + 8, 72, 72, 14);
            else if (tg) { fillRound(cxL + 16, ny + 8, 72, 72, 14, tg->tint); textCentered(firstLetter(tg->g.name), 28, Semi, cxL + 52, ny + 44, INK); }
            const std::string name = tg ? tg->g.name : nameOf(sys::game::id());
            text(name, 18, Semi, cxL + 104, ny + 12, INK, Left, int(cw - 104 - 20));
            text(T("Призупинено"), 14, Regular, cxL + 104, ny + 38, INK2);
            const char* lb[2] = { T("Продовжити"), T("Закрити") };
            float bx = cxL + 104;
            for (int c = 0; c < 2; c++) {
                float bw = textWidth(lb[c], 15, Medium) + 36.f, ps = pressScale("qsgame" + std::to_string(c));
                float by = ny + 58;
                fillRound(bx + bw * (1 - ps) / 2, by, bw * ps, 34, 17, rgb(0x2e2c2a));   // нейтрально, як на Xbox: без акценту й червоного
                textMid(lb[c], 15, Medium, bx + bw / 2, by + 17, INK, Center);
                if (focused(RGame) && ccCol == c) target(bx, by, bw, 34, 17);
                hits.push_back({ { bx - 6, by - 8, bw + 12, 50 }, HQsItem, RGame, c });
                bx += bw + 12;
            }
            ny += CH + 18;
        }
#endif
        text(T("Сповіщення"), 14, Medium, NL + 4, ny, INK2);
        if (!notifs.empty()) {
            const char* cl = T("Очистити все");
            int cw = textWidth(cl, 13, Medium);
            float bw = cw + 28.f, bx = NR - bw, by = ny - 6, ps = pressScale("qsclear");
            fillRound(bx + bw * (1 - ps) / 2, by, bw * ps, 30, 15, SURF);
            textMid(cl, 13, Medium, bx + bw / 2, by + 15, INK, Center);
            if (focused(RClear)) target(bx, by, bw, 30, 15);
            hits.push_back({ { bx - 10, by - 8, bw + 20, 46 }, HQsItem, RClear, 0 });
        }
        ny += 34;
        if (notifs.empty()) textMid(T("Сповіщень немає"), 15, Regular, NL + 4, ny + 18, INK3);
        for (int i = 0; i < int(notifs.size()) && ny + 56 < H + off - 20; i++) {
            const Notif& nf = notifs[i];
            fillRound(NL, ny, NR - NL, 56, 20, SURF);
            fillCircle(NL + 26, ny + 28, 5, nf.hasColor ? nf.c : INK3);
            int tw2 = textWidth(nf.time, 13, Regular);
            textMid(nf.msg, 15, Regular, NL + 46, ny + 28, INK, Left, int(NR - NL - 46 - tw2 - 40));
            textMid(nf.time, 13, Regular, NR - 20, ny + 28, INK3, Right);
            ny += 64;
        }
    }

    // праворуч угорі: стан (Wi-Fi, заряд)
    {
        const float sy = off + 52;
        char pct[16]; snprintf(pct, sizeof pct, "%d%%", pw.percent);
        bool low = pw.percent <= 15 && !pw.charger;
        int pw_ = textWidth(pct, 16, Medium);
        textMid(pct, 16, Medium, QR, sy, low ? DANGER : INK2, Right);
        float bx = QR - pw_ - 8 - 30, by = sy - 7;
        strokeRound(bx, by, 30, 14, 4, 1.5f, low ? DANGER : INK3);
        fillRect(bx + 30, by + 4, 2, 6, INK3);
        fillRound(bx + 2.5f, by + 2.5f, std::max(2.f, 25.f * pw.percent / 100.f), 9, 1.5f, low ? DANGER : INK);
        ccIcon(CWifi, bx - 26, sy - 3, nt.wifiEnabled && nt.connected ? INK : withA(INK3, .5f));
    }

    // повзунки: світла заливка, вузька ручка з проміжками, темна доріжка зі значком справа
    float y = off + 112;
    for (int r : rows) {
        if (r != RBright && r != RVol) continue;
        const float sy = y + stag(1);
        float v = r == RBright ? bright : vol;
        float& shown = r == RBright ? ccBrightShown : ccVolShown;
        Spring& kn = r == RBright ? ccKnobB : ccKnobV;
        shown = ccDragRow == r ? v : approach(shown, v, dt, 18);
        kn.step(focused(r) || ccDragRow == r ? 1.f : 0.f, dt, 5.f, .6f);
        // одна «пігулка» без ручки й проміжків: темна доріжка, нейтральна заливка, значок ліворуч усередині
        const float fw = std::max(SL, QW * shown);
        fillRound(QL, sy, QW, SL, SL / 2, SURF);
        fillRound(QL, sy, fw, SL, SL / 2, mix(rgb(0x34312f), rgb(0x45413e), kn.x));
        const float ix = QL + 30, iy = sy + SL / 2;
        Color ic = INK;
        if (r == RBright) {
            fillCircle(ix, iy, 4.5f, ic);
            for (int k = 0; k < 8; k++) { float a = k * NVG_PI / 4; line(ix + std::cos(a) * 7.5f, iy + std::sin(a) * 7.5f, ix + std::cos(a) * 10.5f, iy + std::sin(a) * 10.5f, 1.8f, ic); }
        } else {
            const float sp[] = { ix - 8, iy - 4, ix - 3, iy - 4, ix + 3, iy - 9, ix + 3, iy + 9, ix - 3, iy + 4, ix - 8, iy + 4 };
            polygon(sp, 6, ic);
            nvgBeginPath(vg); nvgArc(vg, ix + 4, iy, 7, -NVG_PI / 4, NVG_PI / 4, NVG_CW);
            nvgStrokeWidth(vg, 1.8f); nvgStrokeColor(vg, nvgRGBA(ic.r, ic.g, ic.b, ic.a)); nvgStroke(vg);
        }
        char pv[8]; snprintf(pv, sizeof pv, "%d%%", int(std::round(v * 100)));
        textMid(pv, 15, Medium, QR - 22, iy, INK2, Right);
        if (focused(r)) target(QL, sy, QW, SL, SL / 2);
        hits.push_back({ { QL, sy - 6, QW, SL + 12 }, HQsItem, r, 0 });
        y += SL + 14;
    }
    y += 10;

    // плитки-значки: сітка по 4; увімкнена — світлий округлий квадрат, вимкнена — темне коло
    const float TSZ = (QW - (cols - 1) * TG) / cols;           // плитки тягнуться на всю ширину стовпчика
    const float gx0 = QL;
    for (int i = 0; i < n; i++) {
        const int t = ccTiles[i];
        const bool on = ccOn(t), f = focused(RTiles) && ccCol == i;
        ccFill[i] = approach(ccFill[i], on ? 1.f : 0.f, dt, 14);
        ccPop[i].step(on ? 1.f : 0.f, dt, 4.f, .5f);               // 0 — коло, 1 — округлий квадрат (з легким перельотом)
        const float ps = pressScale("qstile" + std::to_string(i));
        const float s = TSZ * ps, cx = gx0 + (i % cols) * (TSZ + TG) + TSZ / 2, cy = y + stag(2) + (i / cols) * (TSZ + TG) + TSZ / 2;
        const float rad = std::clamp(TSZ / 2 - 26 * ccPop[i].x, 16.f, TSZ / 2) * ps;
        Color bgc = t == CCloseGame ? mix(SURF, DANGER, .25f) : mix(SURF, PASTEL, ccFill[i]);
        fillRound(cx - s / 2, cy - s / 2, s, s, rad, bgc);
        ccIcon(t, cx, cy, t == CCloseGame ? DANGER : mix(INK, DARK, ccFill[i]));
        if (f) target(cx - s / 2, cy - s / 2, s, s, rad);
        hits.push_back({ { cx - s / 2, cy - s / 2, s, s }, HQsItem, RTiles, i });
    }
    y += trows * (TSZ + TG);
    // назва й стан плитки у фокусі (плитки без підписів)
    if (focused(RTiles) && ccCol < n) {
        int t = ccTiles[ccCol];
        bool tog = t == CWifi || t == CBt || t == CPlane;
        std::string lab = std::string(ccLabel(t)) + (tog ? std::string(" · ") + (ccOn(t) ? T("Увімкнено") : T("Вимкнено")) : std::string());
        textMid(lab, 15, Medium, gx0 + 4, y + 6, INK2);
    }
    y += 40;

    // унизу праворуч: «Налаштування» (темне коло) і «Живлення» (світле коло), як в Android
    {
        const float BR = 28, by = std::min(y + BR, H + off - BR - 26);
        for (int c = 0; c < 2; c++) {
            float bx = QR - BR - (1 - c) * (2 * BR + 14);
            std::string key = c == 0 ? "qsgear" : "qspower";
            float s = pressScale(key);
            fillCircle(bx, by, BR * s, c == 0 ? SURF : PASTEL);
            if (c == 0) icon(ICON_GEAR, bx, by, 24 * s, INK); else icon(5, bx, by, 24 * s, DARK);
            if (focused(RHeader) && ccCol == c) target(bx - BR, by - BR, 2 * BR, 2 * BR, BR);
            hits.push_back({ { bx - BR - 4, by - BR - 4, 2 * BR + 8, 2 * BR + 8 }, HQsItem, RHeader, c });
        }
    }
    fillRound(640 - 22, H + off - 14, 44, 4, 2, withA(INK3, .8f));   // ручка: свайп угору закриває
    fillRect(0, H + off, 1280, 1, LINE);

    if (hasRing) {
        if (!ccRingInit) { for (int k = 0; k < 5; k++) ccRing[k] = { rt[k], 0 }; ccRingInit = true; }
        for (int k = 0; k < 5; k++) ccRing[k].step(rt[k], dt, 5.5f, .62f);
        strokeRound(ccRing[0].x, ccRing[1].x, ccRing[2].x, ccRing[3].x, std::max(4.f, ccRing[4].x), 2.5f, withA(INK, open));
    }
}

// Бібліотека (як у SteamOS): сітка всіх ігор по 6 у ряд, одна рамка фокуса їде на пружині, сітка прокручується.
void App::drawLibrary(float dt) {
    libA = approach(libA, zone == ZLib || (zone == ZModal && beforeModal == ZLib) ? 1.f : 0.f, dt, 16);
    if (libA < .01f) return;
    const int n = int(view.size());
    constexpr int C = 6;
    const float S = 168, G = 24, X0 = (1280 - (C * S + (C - 1) * G)) / 2, Y0 = 120, ROWH = S + G;
    fillRect(0, 0, 1280, 720, rgb(0x0b0e12, Uint8(238 * libA)));
    hits.push_back({ { 0, 96, 1280, 600 }, HQsPanel, 0, 0 });
    if (n == 0) return;
    li = std::clamp(li, 0, n - 1);
    const int rows = (n + C - 1) / C, fr = li / C;
    const float viewTop = Y0, viewBot = 720 - 96;
    const float maxScroll = std::max(0.f, Y0 + rows * ROWH - G - viewBot);
    if (drag != DLib) {                                           // кнопками — тримати фокус у видимій зоні
        float top = Y0 + fr * ROWH - libScroll, want = libScroll;
        if (top < viewTop) want -= viewTop - top;
        if (top + S > viewBot) want += top + S - viewBot;
        libScroll = approach(libScroll, std::clamp(want, 0.f, maxScroll), dt, 14);
    }
    libScroll = std::clamp(libScroll, 0.f, maxScroll);
    const float off = 0;                                          // вертикального зсуву немає: виїжджає збоку
    nvgSave(vg); nvgTranslate(vg, (1 - libA) * 160, 0);           // як вкладка: справа наліво
    scissor(0, 96, 1280, 720 - 96 - 70);
    int budget = 4;
    for (int i = 0; i < n; i++) {
        float x = X0 + (i % C) * (S + G), y = Y0 + (i / C) * ROWH - libScroll + off;
        if (y + S < 80 || y > 720) continue;
        Tile& t = tiles[view[i]];
        if (!t.icon && !t.tried && budget > 0 && !t.g.iconJpg.empty()) { t.icon = imageFromMemory(t.g.iconJpg.data(), t.g.iconJpg.size()); t.tried = true; budget--; }
        const float ps = pressScale("lib" + std::to_string(i)), w = S * ps, tx = x + (S - w) / 2, ty = y + (S - w) / 2;
        if (t.icon) image(t.icon, tx, ty, w, w, 10, libA);
        else { fillRound(tx, ty, w, w, 10, withA(t.tint, libA)); textCentered(firstLetter(t.g.name), 52, Semi, tx + w / 2, ty + w / 2, withA(INK, libA)); }
        hits.push_back({ { tx, ty, w, w }, HLib, i, 0 });
    }
    {   // рамка фокуса кольору акценту
        const float x = X0 + (li % C) * (S + G), y = Y0 + fr * ROWH - libScroll + off;
        const float rt[4] = { x - 6, y - 6, S + 12, S + 12 };
        if (!libRingInit) { for (int q = 0; q < 4; q++) libRing[q] = { rt[q], 0 }; libRingInit = true; }
        for (int q = 0; q < 4; q++) libRing[q].step(rt[q], dt, 5.5f, .62f);
        if (zone == ZLib) strokeRound(libRing[0].x, libRing[1].x, libRing[2].x, libRing[3].x, 15, 3, withA(accent(), libA));
    }
    resetScissor();
    // назва й час гри у фокусі — унизу ліворуч, над підказками
    const auto& g = tiles[view[li]].g;
    textMid(g.name, 20, Medium, EDGE, 720 - 62, withA(INK, libA), Left, 560);
    if (g.playMinutes) textMid(i18n::fmt("Награно %s", fmtPlay(g.playMinutes).c_str()), 14, Regular, EDGE, 720 - 36, withA(INK2, libA), Left, 560);
    text(i18n::fmt("Бібліотека · %d", n), 15, Medium, X0, 100 + off - 6, withA(INK2, libA));
    nvgRestore(vg);
}

// Екран налаштувань: чорне тло (OLED), розділи ліворуч, пункти праворуч; сірих заливок під текстом немає.
void App::drawSettings(float dt) {
    setA = approach(setA, zone == ZSet || (zone == ZModal && beforeModal == ZSet) ? 1.f : 0.f, dt, 18);
    if (setA < .01f || sets.empty()) return;
    nvgGlobalAlpha(vg, setA);
    const float slide = (1 - setA) * 16;
    fillRect(0, 0, 1280, 720, rgb(0x000000, si == 0 ? 200 : 255));
    hits.push_back({ { 0, 0, 1280, 720 }, HQsPanel, 0, 0 });
    text(T("Налаштування"), 24, Semi, EDGE, 34 + slide, INK);

    // розділи
    const float LX = EDGE, LW = 300, TOP = 104;
    for (int i = 0; i < int(sets.size()); i++) {
        float y = TOP + i * 52 + slide;
        bool sel = i == si;
        if (sel && !setInItems) strokeRound(LX - 14, y, LW, 46, 12, 2, accent());
        if (sel && setInItems) fillRound(LX - 14, y + 13, 3, 20, 1.5f, accent());
        textMid(sets[i].name, 17, sel ? Medium : Regular, LX + 4, y + 23, sel ? INK : INK2);
        hits.push_back({ { LX - 14, y, LW, 46 }, HSetSec, i, 0 });
    }
    fillRect(LX + LW + 10, TOP, 1, 720 - TOP - 80, LINE);

    // пункти
    const SetSection& sec = sets[si];
    const float RX = LX + LW + 44, RW = 1280 - EDGE - RX, ROW = 58;
    float contentH = sec.items.size() * ROW + (sec.note.empty() ? 0 : 90);
    float viewH = 720 - TOP - 90;
    float target = 0;
    if (setInItems && !sec.items.empty()) {
        float top = sj * ROW, bot = top + ROW;
        target = std::clamp(setScroll, bot - viewH, top);
    }
    target = std::clamp(target, 0.f, std::max(0.f, contentH - viewH));
    setScroll = approach(setScroll, target, dt, 16);
    scissor(RX - 16, TOP - 4, RW + 32, viewH + 8);
    if (setKnob.size() != sec.items.size()) setKnob.assign(sec.items.size(), 0.f);
    float y = TOP - setScroll + slide;
    for (int i = 0; i < int(sec.items.size()); i++, y += ROW) {
        const SetItem& it = sec.items[i];
        bool f = setInItems && i == sj;
        float ps = f ? pressScale("set" + std::to_string(i)) : 1.f;
        float dw = RW * (1 - ps) / 2, dh = 50 * (1 - ps) / 2;
        if (f) strokeRound(RX - 14 + dw, y + dh, RW + 28 - 2 * dw, 50 - 2 * dh, 12, 2, accent());
        if (i) fillRect(RX, y - 4, RW, 1, LINE);
        const float cy = y + 25, rx = RX + RW;
        Color lc = it.danger ? DANGER : it.kind == SInfo ? INK2 : INK;
        int lw = textWidth(it.label, 17, Regular);
        textMid(it.label, 17, Regular, RX, cy, lc, Left, int(RW * .62f));
        int room = int(RW - std::min(float(lw), RW * .62f) - 40);
        switch (it.kind) {
        case SToggle: {
            setKnob[i] = approach(setKnob[i], it.on ? 1.f : 0.f, dt, 18);
            float kv = setKnob[i], sx = rx - 44, sy = cy - 13;
            fillRound(sx, sy, 44, 26, 13, mix(rgb(0x000000), INK, kv));
            strokeRound(sx, sy, 44, 26, 13, 1.5f, withA(LINE2, 1 - kv));
            fillCircle(sx + 13 + 18 * kv, sy + 13, 9, mix(INK3, rgb(0x000000), kv));
            break;
        }
        case SChoice: {
            int vw = std::min(textWidth(it.value, 17, Regular), room - 40);
            textMid(it.value, 17, Regular, rx - 22, cy, INK, Right, room - 40);
            Color ac = f ? INK : INK3;
            textMid("›", 20, Medium, rx, cy - 1, ac, Right);
            textMid("‹", 20, Medium, rx - 22 - vw - 12, cy - 1, ac, Right);
            break;
        }
        case SAction:
            if (!it.value.empty()) textMid(it.value, 16, Regular, rx - 22, cy, INK2, Right, room - 22);
            textMid("›", 20, Medium, rx, cy - 1, f ? INK : INK3, Right);
            break;
        case SInfo:
            textMid(it.value, 17, Medium, rx, cy, INK, Right, room);
            break;
        }
        hits.push_back({ { RX - 14, y, RW + 28, 50 }, HSetItem, i, 0 });
    }
    if (!sec.note.empty()) {
        // примітка під пунктами, з перенесенням по словах
        float ny = y + 14;
        std::string cur, word;
        auto flush = [&] {
            std::string t = cur.empty() ? word : cur + " " + word;
            if (textWidth(t, 14, Regular) > int(RW) && !cur.empty()) { text(cur, 14, Regular, RX, ny, INK3); ny += 21; cur = word; }
            else cur = t;
            word.clear();
        };
        for (char c : sec.note) { if (c == ' ') flush(); else word += c; }
        flush(); if (!cur.empty()) text(cur, 14, Regular, RX, ny, INK3);
    }
    resetScissor();
    nvgGlobalAlpha(vg, 1.f);
}

void App::draw(float dt) {
    hits.clear();
    updateAccent(dt);
    if (setA > .99f && (zone == ZSet || zone == ZModal)) {   // налаштування закривають усе — ряд не малюємо
        if (si == 0) {                                        // «Оболонка»: живий фон позаду, щоб бачити, що вибираєш
            bg::draw(time, ground(), accent(), INK, false);
            if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f));
        }
        drawSettings(dt);
        drawHints();
        drawToast(dt);
        modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
        drawModal();
        drawSplash(dt);
        char sig[64]; snprintf(sig, sizeof sig, "s%d:%d:%d:%d:%d", int(zone), si, sj, int(setInItems), mi);
        if (lastFocusSig != sig) {
            if (!lastFocusSig.empty()) { if (cfg.haptics) sys::vibrateTick(); if (zone == lastZone) snd::play(snd::Focus); }
            lastFocusSig = sig; lastZone = zone;
        }
        return;
    }
    bool paused = !onScreen() || (pw.percent <= 15 && !pw.charger);
    bg::draw(time, ground(), accent(), INK, paused);
    if (zone == ZLock) { if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f)); drawLock(); drawToast(dt); return; }
    if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f));

    drawRow(dt);
    drawLibrary(dt);
    drawTop();
    drawDock(dt);
    drawHints();
    if (qsA < .3f) drawToast(dt);                // під шторкою сповіщення не просвічує

    qsA = approach(qsA, zone == ZQS ? 1.f : 0.f, dt, 18);
    modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
    drawSettings(dt);
    drawQS(dt);
    drawModal();
    drawSplash(dt);

    // вібрація на кожен рух вибору
    char sig[64]; snprintf(sig, sizeof sig, "%d:%d:%d:%d:%d:%d", int(zone), gi, di, mi, ccRow, ccCol);
    if (lastFocusSig != sig) {
        if (!lastFocusSig.empty()) {
            if (cfg.haptics) sys::vibrateTick();
            if (zone == lastZone) snd::play(zone == ZRow ? snd::Move : snd::Focus);   // зміну екрана озвучують інші звуки
        }
        lastFocusSig = sig; lastZone = zone;
    }
}

void App::onMessage(u32 msg) {
#ifdef NXS_QLAUNCH
    switch (msg) {
    case 1: inFront = true; splashOn = false; splashA = 0; break;   // меню на передньому плані
    case 2: inFront = false; break;                          // меню у фоні (гра чи інше вікно)
    default: break;
    }
    bool front = onScreen();
    switch (msg) {
    case 20:   // коротке натискання HOME
        if (nowSec() - homeAt < .4f) break;                 // уже оброблено іншим каналом (реальний час: поки йде гра, time стоїть)
        homeAt = nowSec();
        if (zone == ZLock) { lockPress(1ULL << 62); break; }
        if (!front) {                                        // гра на екрані -> у меню, гра призупиняється
            sys::menuToForeground();
            zone = ZRow;
            for (int i = 0; i < int(view.size()); i++) if (isActive(i)) gi = i;
        } else if (zone != ZRow) {                           // налаштування, панель, вікно, док — HOME веде на головний екран
            snd::play(snd::Back);
            zone = ZRow; setInItems = false;
        } else if (sys::game::active()) sys::game::toForeground();   // на головному екрані — назад у призупинену гру
        break;
    case 21:   // утримання HOME — швидкі налаштування
        if (!front) sys::menuToForeground();
        if (zone != ZLock) openQS();
        break;
    case 22: goSleep(); break;                               // коротке натискання живлення — сон
    case 23: case 24:                                        // утримання живлення — меню живлення
        if (!front) sys::menuToForeground();
        if (zone != ZLock) openPower();
        break;
    case 26:   // прокинулись — екран блокування
        asleep = false;
        resumeAfterUnlock = !front && sys::game::active();
        if (!front) sys::menuToForeground();
        zone = ZLock; lockN = 0; lockKey = 0;
        break;
    case 33: notify(T("SD-карту вийнято")); break;
    default: break;
    }
#else
    (void)msg;
#endif
}

void App::lockPress(u64 key) {
    if (key == lockKey) lockN++; else { lockKey = key; lockN = 1; }
    if (cfg.haptics) sys::vibrateTick();
    snd::play(snd::Focus);
    if (lockN >= 3) {
        snd::play(snd::Decide);
        zone = ZRow; lockN = 0; lockKey = 0;
#ifdef NXS_QLAUNCH
        if (resumeAfterUnlock && sys::game::active()) sys::game::toForeground();
#endif
        resumeAfterUnlock = false;
    }
}

void App::drawLock() {
    text(clockStr, 156, Semi, 60, 150, INK);
    textMid(dateStr, 24, Medium, 66, 372, INK2);
    char pct[8]; snprintf(pct, sizeof pct, "%d%%", pw.percent);
    textMid(pct, 17, Regular, 1280 - EDGE, 52, INK2, Right);
#ifdef NXS_QLAUNCH
    if (sys::game::active())
        for (auto& t : tiles) if (t.g.id == sys::game::id()) {
            if (t.icon) image(t.icon, 64, 600, 56, 56, 12); else fillRound(64, 600, 56, 56, 12, t.tint);
            textMid(t.g.name, 16, Medium, 136, 616, INK, Left, 420);
            textMid(T("Призупинено"), 13, Regular, 136, 640, INK2);
        }
#endif
    const std::string hint = T("Натисни будь-яку кнопку тричі");
    int hw = textWidth(hint, 16, Regular);
    float hx = 1280 - EDGE - hw;
    textMid(hint, 16, Regular, hx, 628, INK2);
    for (int i = 0; i < 3; i++) {
        float cx = hx - 16 - (2 - i) * 18;
        if (i < lockN) fillCircle(cx, 628, 5, INK); else strokeCircle(cx, 628, 5, 1.5f, INK3);
    }
}

int App::run() {
    cfg.load();
    i18n::set(cfg.lang);
    for (auto& d : dockSp) d = { 1.f, 0.f };
    ovlCombo = sys::overlayCombo();
    hbl = sys::hblKey();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    loadResources();

    soundsOk = snd::init();
    snd::setEnabled(cfg.sounds);
    bgs = bg::scan();
    for (int i = 0; i < int(bgs.size()); i++) if (bgs[i].id == cfg.background) bgIndex = i;
    bg::apply(bgs[bgIndex]);

    users = sys::users();
    for (auto& u : users) avatars.push_back(u.avatarJpg.empty() ? Image{} : imageFromMemory(u.avatarJpg.data(), u.avatarJpg.size()));
    AccountUid last = sys::lastUser();
    for (int i = 0; i < int(users.size()); i++) if (accountUidIsValid(&last) && users[i].uid.uid[0] == last.uid[0] && users[i].uid.uid[1] == last.uid[1]) curUser = i;
    if (curUser < 0 && !users.empty()) curUser = 0;

    sys::startLoadingGames(curUser >= 0 ? users[curUser].uid : AccountUid{});
    updateStatus();
#ifndef NXS_QLAUNCH
    if (sys::homeState() == sys::Home::Original) notify(T("Зараз стоїть оригінальне HOME-меню. Повернути onyxshell: Налаштування → HOME-меню"));
#endif

    u64 prev = armGetSystemTick();
#ifdef NXS_QLAUNCH
    zone = ZLock;                         // як у стандартного меню: після ввімкнення — екран блокування
    sys::log("onyxshell " NXS_VERSION " started as HOME menu");
    // Як справжнє HOME-меню: першим ділом застосувати налаштування простою (автосон, затемнення).
    // Схоже, лише після цього am вважає системне меню готовим і надсилає йому натискання HOME/живлення.
    { Result rc = appletLoadAndApplyIdlePolicySettings(); sys::log("idle policy: 0x%X", rc); }
    sys::homeButtonInit();
    // HOME, поки відкрите системне вікно: закрити вікно й повернутися на головний екран
    sys::setAppletPump([this] {
        bool home = false; u32 m;
        while (R_SUCCEEDED(appletGetMessage(&m))) {
            sys::log("message %u (applet open)", m);
            if (m == 1) inFront = true; else if (m == 2) inFront = false; else if (m == 20) home = true;
            else if (m == 22) goSleep();                     // кнопка живлення, поки відкрите вікно, — сон
            appletProcessMessage(m);
        }
        for (int gm; (gm = sys::popGeneralChannel()) >= 0;) {
            if (gm == 2) home = true;
            else if (gm == 3) goSleep();
            else if (gm == 5) { cfg.save(); sys::shutdown(); }
            else if (gm == 6) { cfg.save(); sys::reboot(); }
        }
        if (sys::homeButtonPressed()) home = true;
        static u64 beat = 0;                                 // діагностика: вікно відкрите, меню слухає
        if (armTicksToNs(armGetSystemTick() - beat) > 3000000000ULL) { beat = armGetSystemTick(); sys::log("applet open, listening"); }
        if (home) { zone = ZRow; setInItems = false; homeAt = nowSec(); sys::log("HOME -> close applet"); }
        return home;
    });
    {   // скільки пам'яті система дала процесу HOME-меню і скільки з неї взяла купа
        u64 total = 0, used = 0;
        svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        sys::log("memory: limit %lu MB, used %lu MB", (unsigned long)(total >> 20), (unsigned long)(used >> 20));
    }
#endif
    for (;;) {
#ifdef NXS_QLAUNCH
        if (!bootMarked && armTicksToNs(armGetSystemTick() - bootTick) > 5000000000ULL) {   // 5 с реального часу — старт вдався
            if (FILE* f = fopen("sdmc:/config/onyxshell/boot_guard", "w")) { fputs("0", f); fclose(f); }
            bootMarked = true;
            sys::log("boot ok");
        }
        u32 msg;
        while (R_SUCCEEDED(appletGetMessage(&msg))) { sys::log("message %u", msg); onMessage(msg); appletProcessMessage(msg); }
        for (int gm; (gm = sys::popGeneralChannel()) >= 0;) {     // загальний канал: запити системи до HOME-меню
            if (gm == 2) onMessage(20);                              // HOME
            else if (gm == 3) goSleep();                             // сон (кнопка живлення, поки на екрані гра)
            else if (gm == 5) { cfg.save(); sys::log("general: shutdown"); sys::shutdown(); }   // системне меню живлення: вимкнути
            else if (gm == 6) { cfg.save(); sys::log("general: reboot"); sys::reboot(); }       // системне меню живлення: перезавантажити
        }
        if (sys::homeButtonPressed() && nowSec() - homeHidAt > .5f) { homeHidAt = nowSec(); sys::log("HOME (hid)"); onMessage(20); }
        if (sys::game::active() && !onScreen()) gameShown = true;
        u64 gid = sys::game::id();
        int reason = sys::game::poll();
        if (reason >= 0) {
            std::string name = nameOf(gid);
            if (reason != 0) notify(i18n::fmt("«%s» завершилась з помилкою", name.c_str()));   // звичайне закриття — без сповіщення
            for (auto& t : tiles) if (t.g.id == gid) { std::vector<sys::Game> one{ t.g }; sys::refreshStats(one, curUser >= 0 ? users[curUser].uid : AccountUid{}); t.g = one[0]; }
            rebuildView(gid);
            gameShown = false; splashOn = false; splashA = 0;
            sys::menuToForeground();                                  // гра закрилась — екран явно повертаємо меню
        }
        if (asleep) {                                                // сон: жодних кадрів, лише повідомлення системи
            padUpdate(&pad);
            HidTouchScreenState st{}; hidGetTouchScreenStates(&st, 1);
            if (padGetButtonsDown(&pad) || st.count) { asleep = false; sys::log("wake by input"); }
            svcSleepThread(16000000ULL);
            prev = armGetSystemTick();
            continue;
        }
        if (!onScreen()) {                                            // на екрані гра — не малюємо
            static u64 beat = 0;                                         // діагностика: цикл меню живий у фоні
            if (armTicksToNs(armGetSystemTick() - beat) > 10000000000ULL) { beat = armGetSystemTick(); sys::log("background alive, game %d", int(sys::game::active())); }
            svcSleepThread(16000000ULL);
            prev = armGetSystemTick();
            continue;
        }
#else
        if (!running || !appletMainLoop()) break;
#endif
        u64 now = armGetSystemTick();
        float dt = std::min(0.1f, float(armTicksToNs(now - prev)) / 1e9f);
        prev = now; time += dt;
        pressT += dt;
        pressSp.step(1.f, dt, 6.f, .42f);
        if (pending && (pendingT -= dt) <= 0) { auto f = std::move(pending); pending = nullptr; f(); }

        if (loading && sys::gamesReady()) {
            for (auto& g : sys::takeGames()) {
                Tile t; t.tint = rgb(PLACEHOLDER[g.id % 6]); t.g = std::move(g); tiles.push_back(std::move(t));
            }
            loading = false;
            rebuildView();
            sys::log("games loaded: %d, memory %lu MB, peak %lu MB, reserved %lu MB", int(tiles.size()), (unsigned long)sys::usedMemoryMB(), (unsigned long)sys::peakMemoryMB(), (unsigned long)sys::reservedMemoryMB());
            ringInit = false;
        }
        statusTimer -= dt;
        if (statusTimer <= 0) { updateStatus(); statusTimer = 1.f; }
        if (dirty && (dirtyTimer -= dt) <= 0) { cfg.save(); dirty = false; }

        input(dt);
        sys::vibrateUpdate();

        beginFrame();
        draw(dt);
        endFrame();
    }

    if (dirty) cfg.save();
    for (auto& t : tiles) freeImage(t.icon);
    for (auto& a : avatars) freeImage(a);
    for (auto& i : icons) freeImage(i);
    bg::shutdown();
    snd::shutdown();
    return 0;
}

} // namespace

int runApp() { App app; return app.run(); }
