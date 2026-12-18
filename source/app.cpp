// Інтерфейс Onyx Shell: головний цикл, повідомлення ядра, кнопки й дотики, ігри та вікна-дії.
#include "app.hpp"
#include "bridge.hpp"
#include "update.hpp"
#include "bridge_saves.hpp"
#include "covers.hpp"
#include "dates.hpp"
#include <thread>

namespace ui {

// ======================================================================
void App::loadResources() {
    hasHb = access("sdmc:/hbmenu.nro", F_OK) == 0;
    kefir = hasHb && sys::nroTitle("sdmc:/hbmenu.nro").find("Kefir") != std::string::npos;
    loader = true;                                   // інтерфейс завжди працює всередині onyxloader (його запускає ядро)
}

void App::rebuildView(u64 keepId) {
    if (!keepId && gi < int(view.size())) keepId = tiles[view[gi]].g.id;
    view.clear();
    std::string q = lowerAscii(query);
    for (int i = 0; i < int(tiles.size()); i++)
        if (q.empty() || lowerAscii(tiles[i].g.name).find(q) != std::string::npos) view.push_back(i);
    std::stable_sort(view.begin(), view.end(), [&](int a, int b) {
        const auto& A = tiles[a].g; const auto& B = tiles[b].g;
        const auto active = [this](const Tile& t) {
            if (sys::game::id() == sys::kAppSlotId && !runningNro.empty()) return t.nro == runningNro;
            return sys::game::active() && t.g.id == sys::game::id();
        };
        if (active(tiles[a]) != active(tiles[b])) return active(tiles[a]);
        return A.recordTime > B.recordTime;
    });
    // спершу те, що на головній; приховане (і форвардер Kefir) — у кінець: його бачить лише бібліотека
    auto mid = std::stable_partition(view.begin(), view.end(), [&](int t) { return onHome(tiles[t]); });
    rowN = int(mid - view.begin());
    kefirIdx = -1;
    for (int i = 0; i < int(view.size()); i++) {
        const auto& g = tiles[view[i]].g;
        if (!tiles[view[i]].nro.empty() || !isKefirForwarder(g)) continue;
        if (kefirIdx < 0 || g.id == sys::kKefirId) kefirIdx = i;
    }
    gi = 0;
    for (int i = 0; i < rowN; i++) if (tiles[view[i]].g.id == keepId) gi = i;
    libOrd.clear();                                          // бібліотека «Ігри» — усі ігри (і приховані), без плиток .nro
    for (int i = 0; i < int(view.size()); i++) if (tiles[view[i]].nro.empty()) libOrd.push_back(i);
    std::stable_sort(libOrd.begin(), libOrd.end(), [&](int a, int b) {   // Y у бібліотеці: за назвою / остання гра / час у грі
        const auto& A = tiles[view[a]].g; const auto& B = tiles[view[b]].g;
        if (cfg.sort == 1 && A.lastPlayed != B.lastPlayed) return A.lastPlayed > B.lastPlayed;
        if (cfg.sort == 2 && A.playMinutes != B.playMinutes) return A.playMinutes > B.playMinutes;
        return strcasecmp(A.name.c_str(), B.name.c_str()) < 0;
    });
    refreshCollections();
}

void App::notify(const std::string& m, const Color* c) {
    (void)c;
    // Оверлей показує плашку та додає запис до історії.
    if (FILE* f = fopen("sdmc:/config/onyxshell/toast.txt", "w")) { fprintf(f, "%s\n", m.c_str()); fclose(f); }
    sys::showOverlayNotif();
}

void App::updateLibrary(float dt) {
    if (rescanIn >= 0) rescanIn = std::max(0.f, rescanIn - dt);
    if (!scanningGames && rescanIn == 0) {
        rescanIn = -1;
        scanningGames = true;
        reloadGames();
    }
    // Не міняємо індекси та текстури під відкритим діалогом або відкладеною дією.
    if (!scanningGames || !sys::gamesReady() || pending || zone == ZModal || modalA >= .01f || drag != DNone) return;
    bool valid = false;
    auto games = sys::takeGames(valid);
    scanningGames = false;
    if (rescanIn >= 0) return;
    if (!valid) { rescanIn = 5.f; return; }
    applyGames(std::move(games));
}

// Новий список ігор: незмінені (без назви — «запис не змінився») беруть із плиток дані й текстуру, решта — нові плитки
void App::applyGames(std::vector<sys::Game> games) {
    const u64 keep = gi < rowN ? tiles[view[gi]].g.id : 0;
    const u64 selected = li < int(libOrd.size()) ? tiles[view[lv(li)]].g.id : 0;
    std::vector<Tile> next;
    next.reserve(games.size()+cfg.pins.size());
    for (auto& g: games) {
        if (g.name.empty()) {
            // Запис NS не змінився. Лишаємо JPEG та вже створену текстуру.
            for (auto& t:tiles) if (t.g.id==g.id && t.nro.empty()) {
                t.g.onCard=g.onCard;
                t.g.lastPlayed=g.lastPlayed; t.g.playMinutes=g.playMinutes; t.g.launches=g.launches;
                next.push_back(std::move(t)); t.icon={};
                break;
            }
        } else {
            Tile t; t.tint=rgb(PLACEHOLDER[g.id % 6]); t.g=std::move(g);
            next.push_back(std::move(t));
        }
    }
    for (auto& t:tiles) {
        if (!t.nro.empty()) next.push_back(std::move(t));
        else freeImage(t.icon);
    }
    view.clear();
    tiles=std::move(next);
    loading = false;
    if (failedId) {
        notify(i18n::fmt("«%s» завершилась з помилкою", (failedGame.empty() ? nameOf(failedId) : failedGame).c_str()));
        failedId = 0;
    }
    invalidateSizes();
    rebuildView(keep);
    rebuildPinned();
    li = std::clamp(li, 0, std::max(0, int(libOrd.size()) - 1));
    for (int k = 0; k < int(libOrd.size()); ++k) if (tiles[view[lv(k)]].g.id == selected) li = k;
    for (int k = 0; k < rowN; ++k) if (tiles[view[k]].g.id == keep) gi = k;
    ringInit = libRingInit = false;
    syncSelection();
    hits.clear(); hintHits.clear();
    if (zone == ZSet) buildSettings();
}

void App::updateStatus() {
    sys::stage("status: settings");
    settingsTick();
    sys::stage("status: game card");
    sys::CardChange card;
    if (sys::pollLibrary(card)) rescanIn = .45f;
    if (card == sys::CardChange::Inserted) notify(T("Картридж вставлено"));
    if (card == sys::CardChange::Removed) notify(T("Картридж вийнято"));
    if (card == sys::CardChange::Error) notify(T("Не вдалося прочитати картридж"));
    sys::stage("status: clock");
    u64 ts = 0;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &ts))) {
        TimeCalendarTime cal; TimeCalendarAdditionalInfo info;
        if (R_SUCCEEDED(timeToCalendarTimeWithMyRule(ts, &cal, &info))) {
            dateStr = dates::line(i18n::get() == i18n::En, info.wday, cal.month, cal.day);
            char b[8]; snprintf(b, sizeof b, "%02d:%02d", cal.hour, cal.minute);
            clockStr = b; tzOffset = info.offset;
        }
        nowPosix = ts;
    }
    sys::stage("status: power");
    sys::Power p = sys::powerNow();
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
    gfx::setDocked(p.docked);
    pw = p;
    const auto previousNet = nt;
    sys::stage("status: network");
    nt = sys::netNow();
    if (zone == ZSet && si == 1 && (previousNet.connected != nt.connected || previousNet.wifiEnabled != nt.wifiEnabled))
        buildSettings();
    sys::stage("status: controllers");
    sys::Pads pd = sys::pads();
    if (statusInit && pd.any() != pads.any()) notify(pd.any() ? T("Контролер під'єднано") : T("Контролер від'єднано"));
    pads = pd;
    statusInit = true;                               // «Знімок збережено» показує onyxoverlay (сповіщення системи)
}

// ---------- дії ----------
// Слот спільний для всіх .nro. Після системного аплета інтерфейс стартує заново.
static constexpr auto RUNNING_NRO = "sdmc:/config/onyxshell/running_nro.txt";

void App::finishNro() {
    runningNro.clear();
    remove(RUNNING_NRO);
    sys::setAppRequest("");
    sys::restoreKefir();
    // The confirmation may still be fading out with the temporary tile's image.
    modalA = 0;
    modal.icon = {};
    modal.cover2 = {};
    rebuildPinned();
    hits.clear();
    hintHits.clear();
}

void App::askCloseGame() {
    Modal m = gameModal(tileOf(sys::game::id()), T("Закрити гру?"));
    if (zone == ZRow && isActive(gi) && !tiles[view[gi]].nro.empty()) {
        const auto& t = tiles[view[gi]];
        m = gameModal(&t, i18n::fmt("Закрити «%s»?", t.g.name.c_str()));
    } else if (zone == ZDock && kefirRunning()) {
        m = gameModal(tileOf(sys::game::id()), i18n::fmt("Закрити «%s»?", "Kefir Hub"));
    } else if (zone == ZLib && homebrewSelected() && libraryActive()) {
        m = Modal{ i18n::fmt("Закрити «%s»?", nros[hi].name.c_str()), "", {} };
        m.icon = nroIcon[hi];
    }
    m.pair = true;
    m.opts = { { T("Ні"), "", false, [this] { closeModal(); } },
               { T("Закрити"), "", false, [this] {
                   closeModal();
                   const u64 gid = sys::game::id();
                   const u64 keep = zone == ZRow && gi < rowN ? tiles[view[gi]].g.id : gid;
                   sys::game::close();
                   if (gid == sys::kAppSlotId) finishNro();
                   rebuildView(keep);
               } } };
    openModal(std::move(m));
}

void App::launch(int idx) {
    if (idx != Forward && (idx < 0 || idx >= int(view.size()))) return;
    auto& target = idx == Forward ? forwardTile : tiles[view[idx]];
    if (idx != Forward && target.g.id == sys::kAppSlotId) return;
    if (isActive(idx) && !target.nro.empty()) { resumeGame(); return; }
    if (!target.nro.empty()) {                      // .nro на головній: як гра; запуск піднімає її на перше місце
        Tile& t = tiles[view[idx]];
        const std::string path = t.nro;
        t.g.recordTime = nextOrder();
        for (auto& p : cfg.pins) if (p.second == path) p.first = t.g.recordTime;
        markDirty();
        rebuildView(t.g.id);
        openNro(path);
        return;
    }
    const auto& g = target.g;
    if (sys::game::active()) {
        if (sys::game::id() == g.id && (g.id != sys::kAppSlotId || runningNro == appNro)) { resumeGame(); return; }     // та сама гра — просто повертаємось
        Modal m = gameModal(tileOf(sys::game::id()), T("Закрити гру й запустити іншу?"));
        m.cover2 = target.icon; m.pair = true;
        if (sys::game::id() == sys::kAppSlotId && !runningNro.empty()) {
            m.icon = {};
            for (size_t i = 0; i < nros.size(); ++i)
                if (nros[i].path == runningNro) { m.icon = nroIcon[i]; break; }
        }
        if (g.id == sys::kAppSlotId && !appNro.empty()) {
            m.cover2 = {};
            for (size_t i = 0; i < nros.size(); ++i)
                if (nros[i].path == appNro) { m.cover2 = nroIcon[i]; break; }
        }
        m.opts = { { T("Ні"), "", false, [this] { closeModal(); } },
                   { T("Запустити"), "", false, [this, id = g.id] {
                       closeModal();
                       const bool wasNro = sys::game::id() == sys::kAppSlotId;
                       sys::game::close();
                       if (wasNro) finishNro();
                       if (id == sys::kAppSlotId) { launch(Forward); return; }
                       // Dropping the temporary tile can change every view index.
                       for (int i=0; i<int(view.size()); ++i)
                           if (tiles[view[i]].g.id == id) { launch(i); return; }
                   } } };
        openModal(std::move(m));
        return;
    }
    // гра просить профіль — спершу «Хто грає?» (своє вікно замість системного); з одним профілем — як вирішує системне налаштування
    if (g.startupUser && !users.empty() && launchUser < 0 && (users.size() > 1 || !sys::skipUserSelect())) {
        openPeople([this, idx](int u) { closeModal(); launchUser = u; launch(idx); }, true);
        return;
    }
    // екран запуску малює onyxoverlay (як системний оверлей — логотип гри): ядро подає йому сигнал, щойно гра стартує
    startGame(idx);
}

void App::startGame(int idx) {
    if (idx != Forward && (idx < 0 || idx >= int(view.size()))) return;
    const auto& g = idx == Forward ? forwardTile.g : tiles[view[idx]].g;
    const u64 gid = g.id;
    AccountUid uid{};
    if (g.startupUser) {
        if (launchUser >= 0 && launchUser < int(users.size())) uid = users[launchUser].uid;
        else if (users.size() == 1) uid = users[0].uid;     // один профіль і вибір пропускається
    }
    launchUser = -1;
    bool slotConflict=false;
    if (gid == sys::kAppSlotId && !sys::setAppRequest(appNro,&slotConflict)) {
        snd::play(snd::Error);
        notify(slotConflict ? T("Не вдалося підготувати завантажувач Onyx Box") :
                              T("Не вдалося записати запит на SD-карту"));
        return;
    }   // що відкриє onyxloader у слоті гри
    writeLockBg();
    int r = sys::game::start(gid, g.startupUser, uid);
    resuming = r > 0;
    if (r > 0) {                                          // гру створено: закриваємось, і ядро її стартує
        if (gid == sys::kAppSlotId) {
            runningNro = appNro;
            query.clear();
            rebuildPinned();
            if (runningNro.empty()) remove(RUNNING_NRO);
            else if (FILE* f = fopen(RUNNING_NRO, "wb")) {
                fwrite(runningNro.data(), 1, runningNro.size(), f);
                fclose(f);
            }
        }
    }
    // вибір гравця скасовано або помилка — екран запуску прибираємо
    if (gid == sys::kAppSlotId && r <= 0 && r!=-2) sys::setAppRequest("");
    if (r < 0) {
        snd::play(snd::Error);
        if (r==-2) notify(T("Немає відповіді від Onyx Core"));
        else if (r<=-0x1000000) notify(sys::operationError("Не вдалося створити процес гри",R_VALUE(-r)));
        else notify(i18n::fmt("Не вдалося запустити «%s»", g.name.c_str()));
    }
}

void App::confirmDelete(int idx) {
    if (idx < 0 || idx >= int(view.size())) return;
    confirmDeleteTile(tiles[view[idx]]);
}

void App::confirmDeleteTile(const Tile& tile) {
    if (!tile.nro.empty() || tile.g.onCard || tile.g.id == sys::kAppSlotId || isKefirForwarder(tile.g)) return;
    const sys::Game& g = tile.g;
    Modal m = gameModal(&tile, i18n::fmt("Видалити «%s»?", ellipsize(g.name,24,Semi,330).c_str()));
    m.sub = T("Щоб грати знову, її доведеться встановити заново.");
    m.pair = true;
    m.focus = 0;                                              // безпечна кнопка у фокусі
    m.opts = {
        { T("Скасувати"), "", false, [this] { closeModal(); } },
        { T("Видалити"), "", true, [this, g] {
            closeModal();
            if (sys::game::active() && sys::game::id() == g.id) sys::game::close();
            if (auto error=sys::deleteGame(g.id); !error.empty()) { rescanIn=.5f; snd::play(snd::Error); notify(error); return; }
            invalidateSizes();
            rescanIn = .5f;
            const u64 keep = gi < rowN ? tiles[view[gi]].g.id : 0;
            modalA = 0; modal.icon = {};
            view.clear();   // після erase старі індекси вже недійсні
            for (int i = 0; i < int(tiles.size()); i++)
                if (tiles[i].g.id == g.id) { freeImage(tiles[i].icon); tiles.erase(tiles.begin() + i); break; }
            rebuildView(keep);
            li = std::min(li, std::max(0, int(libOrd.size()) - 1));
            if (libOrd.empty()) { libScroll = 0; libRingInit = false; }
            if (zone == ZSet) buildSettings();
            notify(i18n::fmt("«%s» видалено", g.name.c_str()));
        } } };
    openModal(std::move(m));
}

// «Хто грає?» — профілі в ряд; те саме вікно і для запуску гри, і для зміни профілю на головному екрані.
void App::openPeople(std::function<void(int)> pick, bool withAdd) {
    Modal m{ T("Хто грає?"), "", {} };
    m.people = true;
    for (int i = 0; i < int(users.size()); i++)
        m.opts.push_back({ users[i].name, "", false, [pick, i] { pick(i); }, MIFace, i < int(avatars.size()) ? avatars[i] : Image{} });
    if (withAdd)
        m.opts.push_back({ T("Додати"), "", false, [this] { closeModal(); sys::createUser(); reloadUsers(); }, MIPlus });
    openModal(std::move(m));
    mi = std::clamp(curUser, 0, std::max(0, int(users.size()) - 1));
    peopleLast = -1;
}

void App::openProfiles() {
    openPeople([this](int i) {
        closeModal();
        if (i == curUser) return;
        curUser = i;
        cfg.user = userKey(users[i].uid); markDirty();
        if (scanningGames) rescanIn = .1f;
        for (auto& t : tiles) { std::vector<sys::Game> one{ t.g }; sys::refreshStats(one, users[i].uid); t.g = one[0]; }
        rebuildView();
        notify(i18n::fmt("Профіль: %s", users[i].name.c_str()));
    }, true);
}

void App::search() {
    std::string q = query;
    if (!sys::keyboard(q, T("Назва гри"))) return;
    query = q;
    rebuildView();
    if (!query.empty() && view.empty()) notify(i18n::fmt("Нічого не знайдено за «%s»", query.c_str()));
}

void App::pauseNet() {
    if (netPaused++ > 0) return;
    bridge::stop();
    update::pause();
    sys::log("network: closed");
}

void App::resumeNet() {
    if (netPaused == 0 || --netPaused > 0) return;
    startBridge();
    update::resume();
    sys::log("network: open");
}

void App::startBridge() {
    if (!wantBridge() || netPaused || bridge::active() || bridge::start()) return;
    cfg.bridgeEnabled = false;
    markDirty();
    notify(T("Не вдалося запустити Onyx Bridge"));
}

// Альбом і hbmenu відкриває ядро onyxcore, коли інтерфейс закрився (на екрані немає нічого нашого — як у uLaunch).
void App::closeFor(const std::function<void()>& f) {
    // f() просить ядро відкрити Альбом/hbmenu й закриває інтерфейс; спершу дати дограти звук відкриття
    svcSleepThread(350000000ULL);
    f();
}

// Перед перезавантаженням чи вимкненням екран плавно темніє, по центру — значок і підпис (як у стандартного меню).
void App::powerScreen(bool off) {
    soundsReady();
    if (!gfx::ready()) { snd::suspend(); return; }
    snd::fadeForPower();
    const u64 t0 = armGetSystemTick();
    for (;;) {
        const float t = float(armTicksToNs(armGetSystemTick() - t0)) / 1e9f;
        if (t > .2f) snd::suspend();
        if (t > 1.2f) break;
        const float a = std::clamp(t / .35f, 0.f, 1.f), ia = std::clamp((t - .2f) / .3f, 0.f, 1.f);
        beginFrame();
        draw(0.f);                                            // меню під затемненням
        fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(255 * a)));
        const float cx = 640, cy = 330, r = 30;
        const Color c = withA(INK, ia);
        if (off) {                                            // значок живлення
            nvgBeginPath(vg); nvgArc(vg, cx, cy, r, -float(M_PI) / 2 + .7f, -float(M_PI) / 2 - .7f + 2 * float(M_PI), NVG_CW);
            nvgStrokeWidth(vg, 4); nvgLineCap(vg, NVG_ROUND); nvgStrokeColor(vg, nvgRGBA(c.r, c.g, c.b, c.a)); nvgStroke(vg);
            line(cx, cy - r - 6, cx, cy - 4, 4, c);
        } else {                                              // кругова стрілка, що крутиться
            const float rot = t * 5.f, a0 = rot, a1 = rot + 1.6f * float(M_PI);
            nvgBeginPath(vg); nvgArc(vg, cx, cy, r, a0, a1, NVG_CW);
            nvgStrokeWidth(vg, 4); nvgLineCap(vg, NVG_ROUND); nvgStrokeColor(vg, nvgRGBA(c.r, c.g, c.b, c.a)); nvgStroke(vg);
            const float ex = cx + std::cos(a1) * r, ey = cy + std::sin(a1) * r, tx = -std::sin(a1), ty = std::cos(a1);   // дотична
            const float hx = ex + tx * 9, hy = ey + ty * 9, nx = std::cos(a1) * 7, ny = std::sin(a1) * 7;
            const float tri[] = { hx, hy, ex - tx * 3 + nx, ey - ty * 3 + ny, ex - tx * 3 - nx, ey - ty * 3 - ny };
            polygon(tri, 3, c);
        }
        textMid(off ? T("Вимкнення…") : T("Перезавантаження…"), 22, Medium, cx, cy + r + 46, withA(INK2, ia), Center);
        endFrame();
    }
}

// Система сама закриває програми, звук і живлення (як у стандартного меню). Поки вона це робить, тримаємо чорний кадр
// і відповідаємо на прохання закритися; якщо послідовність застрягла — пряме bpc.
void App::powerDown(bool off) {
    if (contentWorker.joinable()) { notify(T("Не вимикай консоль і не виймай SD-карту.")); return; }
    cfg.save();
    powerScreen(off);
    if (!sys::powerSequence(off)) return;
    const u64 t0 = armGetSystemTick();
    while (armTicksToNs(armGetSystemTick() - t0) < 15'000'000'000ULL) {
        u32 own;
        while (R_SUCCEEDED(appletGetMessage(&own)))
            if (own == AppletMessage_ExitRequest) { sys::log("power: exit request"); running = false; return; }
        if (gfx::ready()) { beginFrame(); fillRect(0, 0, 1280, 720, rgb(0x000000)); endFrame(); }
        svcSleepThread(50'000'000);
    }
    sys::log("power: sequence stalled, bpc");
    if (off) sys::shutdown(); else sys::reboot();
}

// Onyx Box запускає .nro як застосунок. Режим аплета працює окремо.
void App::openNro(const std::string& path, bool applet) {
    if (sys::arm32(path)) {
        if (applet || !sys::forwarderReady()) { notify(T("Для 32-бітних NRO потрібен Onyx Box")); return; }
        FILE* f=fopen("romfs:/onyx32.bin","rb");
        if (!f) { notify(T("У збірці немає hbl32")); return; }
        fclose(f);
    }
    if (!applet) {
        if (!sys::forwarderReady()) {
            notify(T("Onyx Box недоступний. Виберіть «Як аплет»."));
            return;
        }
        appNro = path;
        forwardTile.g.id = sys::kAppSlotId;
        forwardTile.g.name = path.substr(path.find_last_of('/') + 1);
        for (const auto& n : nros) if (path == n.path) { forwardTile.g.name = n.name; break; }
        launch(Forward);
        return;
    }
    if (!sys::launchNro(path.c_str())) { snd::play(snd::Error); return; }
    closeFor([] { sys::openLoader(); });
}

// The active path participates in the Home row only for the lifetime of its game.
void App::rebuildPinned() {
    const bool active = activeNro(runningNro);
    const u64 keep = gi < rowN ? tiles[view[gi]].g.id : 0;
    auto find = [&](const std::string& path) -> const sys::Nro* {
        for (const auto& n : nros) if (n.path == path) return &n;
        return nullptr;
    };
    auto pinned = [&](const std::string& path) {
        return std::any_of(cfg.pins.begin(), cfg.pins.end(), [&](const auto& p){ return p.second == path; });
    };
    bool changed = false;
    for (auto it=tiles.begin(); it!=tiles.end();) {
        if (it->nro.empty()) { ++it; continue; }
        const auto* n = find(it->nro);
        if ((n && pinned(it->nro)) || activeNro(it->nro)) {
            if (n && (it->nroSize != n->size || it->g.name != n->name)) {
                freeImage(it->icon); it->icon={}; it->tried=false; it->ln={};
                it->g.name=n->name; it->g.iconJpg=n->iconJpg; it->nroSize=n->size;
                changed=true;
            }
            ++it;
        } else {
            freeImage(it->icon);
            it=tiles.erase(it);
            changed=true;
        }
    }
    auto include = [&](const std::string& path, u64 order) {
        for (auto& t : tiles) if (t.nro == path) {
            if (t.g.recordTime != order) { t.g.recordTime=order; changed=true; }
            return;
        }
        const auto* n = find(path);
        if (!n && !activeNro(path)) return;
        Tile t;
        t.nro=path; t.g.recordTime=order;
        t.g.id=0xF000000000000000ULL | (std::hash<std::string>{}(path) & 0x0FFFFFFFFFFFFFFFULL);
        t.tint=rgb(PLACEHOLDER[t.g.id % 6]);
        if (n) { t.g.name=n->name; t.g.iconJpg=n->iconJpg; t.nroSize=n->size; }
        else t.g.name=path.substr(path.find_last_of('/')+1);
        tiles.push_back(std::move(t));
        changed=true;
    };
    for (const auto& p:cfg.pins) include(p.second,p.first);
    if (active && !pinned(runningNro)) include(runningNro,0);
    if (changed) { view.clear(); rebuildView(keep); }
}

void App::libraryOptions() {
    const bool hb = homebrewSelected();
    const Tile* t = hb ? nullptr : &tiles[view[lv(li)]];
    const std::string path = hb ? nros[hi].path : "";
    const u64 id = hb ? 0 : t->g.id;
    Modal m = hb ? gameModal(nullptr,nros[hi].name) : Modal{};
    if (hb) m.icon = nroIcon[hi];
    const bool pinned = hb ? std::any_of(cfg.pins.begin(), cfg.pins.end(),
        [&](const auto& p) { return p.second == path; }) : onHome(*t);
    // Після зміни сортування не застосовувати дію до сусідньої плитки.
    auto select = [this, hb, id, path] {
        closeModal();
        if (hb) {
            for (int k = 0; k < int(nros.size()); ++k)
                if (nros[k].path == path) { hi = k; return true; }
        } else {
            for (int k = 0; k < int(libOrd.size()); ++k)
                if (tiles[view[lv(k)]].g.id == id) { li = k; return true; }
        }
        return false;
    };
    const auto key = cardKey({hb, hb ? hi : li});
    m.opts.push_back({ T("Додати до колекції"), "", false, [this,key] { chooseCollection(key); } });
    if (libTab >= 2) m.opts.push_back({ T("Прибрати з колекції"), "", false, [this,key] {
        closeModal(); toggleMember(libTab-2,key);
    } });
    m.opts.push_back({ pinned ? T("Прибрати з головної") : T("На головну"), "", false,
        [this, select] { if (select()) toggleHome(); } });
    if (libraryActive()) m.opts.push_back({ T("Закрити"), "", false,
        [this, select] { if (select() && libraryActive()) askCloseGame(); } });
    if (hb && !libraryActive()) {
        if (!sys::arm32(path)) m.opts.push_back({ T("Як аплет"), "", false, [this, path, select] { if (select()) openNro(path, true); } });
        if (sys::canDeleteNro(nros[hi]))
            m.opts.push_back({ T("Видалити програму"), "", true, [this, select] { if (select()) confirmDeleteNro(); } });
    } else if (!hb && !t->g.onCard && !isKefirForwarder(t->g) && id != sys::kAppSlotId) {
        m.opts.push_back({ T("Видалити гру"), "", true, [this, select] { if (select()) confirmDelete(lv(li)); } });
    }
    if (hb) openModal(std::move(m));
    else showGamePanel(*t,std::move(m));
}

void Modal::addLines(const std::string& path) {
    std::string line;
    for (size_t i = 0; i < path.size();) {
        size_t end = i + 1;
        while (end < path.size() && (path[end] & 0xc0) == 0x80) ++end;
        const auto glyph = path.substr(i, end - i);
        if (textWidth(line + glyph, 16, Medium) > 570) { fileLines.push_back(line); line.clear(); }
        if (glyph=="\n") { fileLines.push_back(line); line.clear(); }
        else line += glyph;
        i = end;
    }
    fileLines.push_back(line);
}

void App::confirmDeleteNro() {
    if (!homebrewSelected() || hi < 0 || hi >= int(nros.size()) || libraryActive()) return;
    const auto& n = nros[hi];
    if (!sys::canDeleteNro(n)) return;
    Modal m{ i18n::fmt("Видалити «%s»?", ellipsize(n.name, 24, Semi, 370).c_str()),
             T("Інші файли залишаться на SD-карті."), {} };
    m.pair = true;
    m.focus = 0;
    // Повний шлях без скорочень. Переноси лише між символами UTF-8.
    m.addLines(n.path);
    m.opts = {
        { T("Скасувати"), "", false, [this] { closeModal(); } },
        { T("Видалити"), "", true, [this, path = n.path, name = n.name] {
            closeModal();
            if (!homebrewSelected() || hi < 0 || hi >= int(nros.size()) || nros[hi].path != path ||
                libraryActive() || !sys::deleteNro(nros[hi])) {
                snd::play(snd::Error);
                notify(i18n::fmt("Не вдалося видалити «%s»", name.c_str()));
                return;
            }
            freeImage(nroIcon[hi]);
            nros.erase(nros.begin() + hi);
            nroIcon.erase(nroIcon.begin() + hi);
            nroTried.erase(nroTried.begin() + hi);
            nroSeen.erase(nroSeen.begin() + hi);
            nroName.erase(nroName.begin() + hi);
            hi = std::min(hi, std::max(0, int(nros.size()) - 1));
            refreshCollections();
            if (nros.empty()) { libScroll = 0; libRingInit = false; }
            if (std::erase_if(cfg.pins, [&](const auto& p) { return p.second == path; })) {
                markDirty();
                rebuildPinned();
            }
            notify(i18n::fmt("«%s» видалено", name.c_str()));
        } }
    };
    openModal(std::move(m));
}

void App::toggleHome() {
    bool nowOn;
    if (!homebrewSelected()) {
        if (libOrd.empty()) return;
        const sys::Game& g = tiles[view[lv(li)]].g;
        const u64 id = g.id;
        nowOn = !onHome(tiles[view[lv(li)]]);
        if (nowOn) { Config::drop(cfg.hidden, id); if (isKefirForwarder(g) && !Config::has(cfg.shown, id)) cfg.shown.push_back(id); }
        else { Config::drop(cfg.shown, id); if (!isKefirForwarder(g) && !Config::has(cfg.hidden, id)) cfg.hidden.push_back(id); }
        markDirty();
        const u64 keepLib = id;
        rebuildView();
        for (int k = 0; k < int(libOrd.size()); k++) if (tiles[view[lv(k)]].g.id == keepLib) li = k;   // фокус бібліотеки — на тій самій грі
    } else {
        if (nros.empty()) return;
        const std::string path = nros[hi].path;
        auto it = std::find_if(cfg.pins.begin(), cfg.pins.end(), [&](auto& p) { return p.second == path; });
        nowOn = it == cfg.pins.end();
        if (nowOn) cfg.pins.push_back({ nextOrder(), path });   // щойно додана — перша на головній
        else cfg.pins.erase(it);
        markDirty();
        const u64 keepLib = li < int(libOrd.size()) ? tiles[view[lv(li)]].g.id : 0;
        rebuildPinned();
        for (int k = 0; k < int(libOrd.size()); k++) if (tiles[view[lv(k)]].g.id == keepLib) li = k;
    }
    syncSelection();
    snd::play(snd::Decide);
    notify(nowOn ? T("Додано на головну") : T("Прибрано з головної"));
}

void App::openKefir() {
    if (kefirIdx >= 0) {                                  // форвардер Kefir Hub встановлено — запускаємо як гру (повна пам'ять)
        appNro.clear(); launch(kefirIdx);
        return;
    }
    if (loader) {                                         // onyxloader запускає sdmc:/hbmenu.nro напряму, без R і форвардера
        if (!sys::launchNro("sdmc:/hbmenu.nro")) { snd::play(snd::Error); notify(T("Не вдалося записати запит на SD-карту")); return; }
        closeFor([] { sys::openLoader(); });
        return;
    }
    if (hbl.needHeld && hbl.key && !keyHeld(hbl.key)) {     // hbmenu відкривається лише з утриманою кнопкою
        Modal m{ i18n::fmt("Утримуй %s", sys::keyName(hbl.key).c_str()), T("і натисни значок ще раз, щоб відкрити hbmenu."), {
            { T("Зрозуміло"), "", false, [this] { closeModal(); } } } };
        m.badge = MIKefir;
        openModal(std::move(m));
        return;
    }
    closeFor([] { sys::showAlbum(); });
}

void App::dockAction(int i) {
    // Kefir Hub / hbmenu — на місці кнопки eShop у стоковому меню, з її звуками; уже запущений — звук продовження гри
    static const snd::Id open[DOCK_N] = { snd::StartAlbum, snd::Decide, snd::StartCtrl, snd::StartSet, snd::StartShop, snd::StartSleep };
    snd::play(i == 4 && kefirRunning() ? snd::Resume : open[i]);
    switch (i) {
    case 0:
        // з override_key «!R» Альбом без утриманої кнопки відкриває hbmenu, а не знімки
        if (!hbl.needHeld && hbl.key && !keyHeld(hbl.key)) {
            Modal m{ i18n::fmt("Утримуй %s", sys::keyName(hbl.key).c_str()), i18n::fmt("і відкрий Альбом ще раз: без %s він відкриває hbmenu.", sys::keyName(hbl.key).c_str()), {
                { "hbmenu", "", false, [this] { closeModal(); closeFor([] { sys::showAlbum(); }); }, MINone, Image{}, "X" },
                { T("Зрозуміло"), "", false, [this] { closeModal(); } } } };
            m.badge = MIAlbum; m.pair = true;
            openModal(std::move(m));
            break;
        }
        closeFor([] { sys::showAlbum(); }); break;   // звук повернення (EntAlbum) — коли меню стартує після Альбому
    case 1: search(); break;
    case 2: sys::showControllers(); snd::play(snd::EntCtrl); break;
    case 3: openSettings(); break;
    case 4: openKefir(); break;
    case 5: sys::showOverlayPower(); break;                // вікно живлення — в оверлеї
    }
}

// ---------- ввід ----------
void App::press(u64 k) {
    if (dragMoved && (drag == DSettings || drag == DSettingsList)) return;
    const int n = rowN;                                      // головний ряд — без форвардера Kefir
    if (k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)) freeRow = false;   // кнопки — ряд знову йде за вибором
    if (zone == ZModal) {
        if (modal.gamePanel) { gamePanelPress(k); return; }
        if (modal.partConfirm && (k & HidNpadButton_B)) { cancelPart(); return; }
        if (k & HidNpadButton_B) { snd::play(snd::Back); launchUser = -1; closeModal(); return; }
        const int n = int(modal.opts.size());
        const bool row = modal.pair || modal.people;
        const u64 prev = row ? HidNpadButton_AnyLeft : HidNpadButton_AnyUp, next = row ? HidNpadButton_AnyRight : HidNpadButton_AnyDown;
        if (k & prev) { if (mi == 0) snd::play(snd::Limit); mi = std::max(0, mi - 1); }
        if (k & next) { if (mi == n - 1) snd::play(snd::Limit); mi = std::min(n - 1, mi + 1); }
        for (int i = 0; i < n; i++)                          // кнопка з власною літерою (X — hbmenu у підказці Альбому)
            if (modal.opts[i].glyph == "X" && (k & HidNpadButton_X)) { mi = i; k |= HidNpadButton_A; }
        if ((k & HidNpadButton_A) && n) { auto fn = modal.opts[mi].fn; pressFx("opt" + std::to_string(mi)); if (fn) later(fn, .1f); }
        return;
    }
    if (zone == ZBg) { bgPickerPress(k); return; }
    if (zone == ZSet) {
        const int ns = int(sets.size()), ni = int(sets[si].items.size());
        navFollow = true;
        auto pickSection = [&](int n) { if (n == si) return; si = n; sj = 0; setScroll = 0; buildSettings(); };
        if (!setInItems) {
            if (k & HidNpadButton_AnyUp) { if (si == 0) snd::play(snd::Limit); pickSection(std::max(0, si - 1)); }
            if (k & HidNpadButton_AnyDown) { if (si == ns - 1) snd::play(snd::Limit); pickSection(std::min(ns - 1, si + 1)); }
            if ((k & (HidNpadButton_AnyRight | HidNpadButton_A)) && ni) { setInItems = true; sj = 0; }
            if (k & HidNpadButton_B) { snd::play(snd::Back); zone = ZDock; }
            return;
        }
        if (k & HidNpadButton_AnyUp) sj = std::max(0, sj - 1);
        if (k & HidNpadButton_AnyDown) sj = std::min(ni - 1, sj + 1);
        const auto it = sets[si].items[sj].kind;
        if (k & HidNpadButton_AnyLeft) { if (it == SChoice) { pressFx("set" + std::to_string(sj), false); settingsChange(-1); } else setInItems = false; }
        if ((k & HidNpadButton_AnyRight) && it == SChoice) { pressFx("set" + std::to_string(sj), false); settingsChange(1); }
        if ((k & HidNpadButton_A) && it != SInfo) {
            bool act = it == SAction;
            pressFx("set" + std::to_string(sj), act);
            if (act) later([this] { settingsChange(0); }); else settingsChange(0);
        }
        if (k & HidNpadButton_B) { snd::play(snd::Back); setInItems = false; }
        return;
    }
    if (k & HidNpadButton_Minus) {
        if (zone == ZLib) manageCollections();
        else openQS();
        return;
    }
    if (zone == ZLib) {
        if (draggingLibrary() && dragMoved) return;
        constexpr int C = LibraryScroll::columns;
        // ланцюжок бамперів: головна ⟵L ігри R⟶ homebrew
        if (k & HidNpadButton_R) { if (libTab+1 < tabCount()) setLibTab(libTab+1); else snd::play(snd::Limit); return; }
        if (k & HidNpadButton_L) { if (libTab > 0) setLibTab(libTab-1); else { snd::play(snd::Back); closeLibrary(); } return; }
        if (k & HidNpadButton_B) { snd::play(snd::Back); closeLibrary(); return; }
        if ((k & HidNpadButton_Y) && libTab != 1 && libraryCount()) {
            Modal m{T("Сортування"),"",{}};
            const char* labels[] = {T("За назвою"),T("Останній запуск"),T("Час у грі")};
            m.focus = std::clamp(cfg.sort,0,2);
            for (int i=0; i<3; ++i) m.opts.push_back({labels[i],i == cfg.sort ? T("Вибрано") : "",false,[this,i]{
                closeModal();
                if (cfg.sort == i) return;
                cfg.sort = i;
                markDirty();
                rebuildView();
                cursorFor(libTab) = 0;
                syncSelection();
                libScroll = 0;
                libRingInit = false;
            }});
            openModal(std::move(m));
            return;
        }
        int& cur = cursorFor(libTab);
        const int cnt = libraryCount();
        const int last = cnt - 1, prev = cur;
        if (cnt <= 0) { if (libTab >= 2 && (k & HidNpadButton_A)) editMembers(); return; }
        if (k & HidNpadButton_AnyLeft) cur = std::max(0, cur - 1);
        if (k & HidNpadButton_AnyRight) cur = std::min(last, cur + 1);
        if (k & HidNpadButton_AnyUp) cur = cur - C >= 0 ? cur - C : cur;
        if (k & HidNpadButton_AnyDown) cur = std::min(last, cur + C);
        syncSelection();
        if (cur != prev) libBarTime = 1.15f;
        if ((k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight | HidNpadButton_AnyUp | HidNpadButton_AnyDown)) && cur == prev) snd::play(snd::Limit);
        if (k & HidNpadButton_Plus) { libraryOptions(); return; }
        if (k & HidNpadButton_X) { if (libraryActive()) askCloseGame(); return; }
        if (k & HidNpadButton_A) {
            if (!homebrewSelected()) { pressFx("lib" + std::to_string(li)); int g = lv(li); later([this, g] { gi = g; appNro.clear(); launch(g); }, .16f); }
            else { pressFx("hb" + std::to_string(hi)); const std::string p = nros[hi].path; later([this, p] { openNro(p); }, .16f); }
        }
        return;
    }
    if ((k & HidNpadButton_R) && (zone == ZRow || zone == ZDock || zone == ZTop)) { openLibrary(); return; }   // R — бібліотека
    // Порядок зверху вниз: профіль, ряд, док — або профіль, док, ряд, коли док угорі (налаштування «Положення панелі»)
    const bool dockUp = cfg.dockTop;
    auto toDock = [&] { zone = ZDock; snd::play(di == DOCK_ALBUM ? snd::AlbumFocus : snd::AppletFocus); };
    auto toTop = [&](bool pill) { zone = ZTop; topPill = pill && sys::game::active(); snd::play(snd::AccFocus); };
    if (zone == ZTop) {
        if (!sys::game::active()) topPill = false;           // гру закрили — пігулки вже немає
        if ((k & HidNpadButton_AnyRight) && !topPill && sys::game::active()) { topPill = true; snd::play(snd::AccFocus); }   // профіль → пігулка «Грає»
        else if ((k & HidNpadButton_AnyLeft) && topPill) { topPill = false; snd::play(snd::AccFocus); }
        else if ((k & HidNpadButton_AnyDown) && dockUp) toDock();
        else if ((k & HidNpadButton_AnyRight) && dockUp) { di = 0; toDock(); }   // док угорі — у тому ж рядку, праворуч
        else if (k & (HidNpadButton_AnyDown | HidNpadButton_B)) zone = ZRow;
        else if (topPill && (k & HidNpadButton_X)) askCloseGame();
        else if (topPill && (k & HidNpadButton_A)) { pressFx("playing", false); snd::play(snd::Resume); later([this] { resumeGame(); }, .16f); }
        else if (k & HidNpadButton_A) { pressFx("top"); later([this] { openProfiles(); }); }
    } else if (zone == ZRow) {
        if (k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)) {
            if ((k & HidNpadButton_AnyLeft) && gi == 0) snd::play(snd::Limit);
            if ((k & HidNpadButton_AnyRight) && gi >= n - 1) snd::play(snd::Limit);
            if (k & HidNpadButton_AnyLeft) gi = std::max(0, gi - 1);
            if (k & HidNpadButton_AnyRight) gi = std::min(n - 1, gi + 1);
        } else if (k & HidNpadButton_AnyUp) {
            if (dockUp) toDock(); else toTop(false);
        } else if (k & HidNpadButton_AnyDown) {
            if (dockUp) snd::play(snd::Limit); else toDock();
        }
        if ((k & HidNpadButton_A) && n) { pressFx("tile" + std::to_string(gi)); int g = gi; later([this, g] { appNro.clear(); launch(g); }, .16f); }
        const bool nroTile = n && !tiles[view[gi]].nro.empty();          // .nro на головній: без видалення з головної
        if ((k & HidNpadButton_Plus) && n && !nroTile) confirmDelete(gi);
        if ((k & HidNpadButton_X) && n && isActive(gi)) askCloseGame();   // як у стоковому меню: X на запущеній грі — підтвердження

        if ((k & HidNpadButton_B) && !query.empty()) { snd::play(snd::Back); query.clear(); rebuildView(); }
    } else if (zone == ZDock) {
        if (k & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight)) {
            if ((k & HidNpadButton_AnyLeft) && di == 0) { if (dockUp) toTop(true); else snd::play(snd::Limit); }   // зліва від доку вгорі — пігулка «Грає» чи профіль
            else if (k & HidNpadButton_AnyLeft) di = di - 1;
            if ((k & HidNpadButton_AnyRight) && di >= dockN() - 1) snd::play(snd::Limit);
            else if (k & HidNpadButton_AnyRight) di = std::min(dockN() - 1, di + 1);
        } else if (k & HidNpadButton_AnyUp) {
            if (dockUp) toTop(false); else zone = ZRow;
        } else if ((k & HidNpadButton_AnyDown) && dockUp) {
            zone = ZRow;
        }
        if (k & HidNpadButton_B) zone = ZRow;
        if ((k & HidNpadButton_X) && dockAt(di) == 4 && kefirRunning()) askCloseGame();   // як X на запущеній грі
        if (k & HidNpadButton_A) { pressFx("dock" + std::to_string(di)); dockIconT[di] = 0; int d = dockAt(di); later([this, d] { dockAction(d); }, .22f); }
    }
    if (gi < 0) gi = 0;
}

void App::input(float dt) {
    padUpdate(&pad);
    u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad);

    // Як у стоковому qlaunch: замінюємо сирі діагональні псевдокнопки стіка з HOS на 4-позиційний фільтр
    // із вузьким вертикальним конусом і блокуванням осі під час гортання вліво/вправо, щоб не зривало в док чи профіль.
    constexpr u64 STICK_PSEUDO =
        HidNpadButton_StickLLeft | HidNpadButton_StickLRight | HidNpadButton_StickLUp | HidNpadButton_StickLDown |
        HidNpadButton_StickRLeft | HidNpadButton_StickRRight | HidNpadButton_StickRUp | HidNpadButton_StickRDown;
    u64 stickHeld = 0;
    for (int s = 0; s < 2; s++) {
        const HidAnalogStickState st = padGetStickPos(&pad, s);
        const float fx = st.x / float(JOYSTICK_MAX), fy = st.y / float(JOYSTICK_MAX);
        const float ax = std::fabs(fx), ay = std::fabs(fy);
        const u64 bL = s == 0 ? HidNpadButton_StickLLeft  : HidNpadButton_StickRLeft;
        const u64 bR = s == 0 ? HidNpadButton_StickLRight : HidNpadButton_StickRRight;
        const u64 bU = s == 0 ? HidNpadButton_StickLUp    : HidNpadButton_StickRUp;
        const u64 bD = s == 0 ? HidNpadButton_StickLDown  : HidNpadButton_StickRDown;
        u64 cur = stickLatch[s];
        if (cur == bL || cur == bR) {
            const bool keepX = (cur == bL ? fx <= -.36f : fx >= .36f);
            if (ay >= .72f && ay > ax * 2.2f) cur = fy > 0 ? bU : bD;     // явний перевід стіка строго по вертикалі
            else if (!keepX) cur = (fx <= -.56f && ax > ay * 1.45f) ? bL : (fx >= .56f && ax > ay * 1.45f) ? bR : 0;
        } else if (cur == bU || cur == bD) {
            const bool keepY = (cur == bU ? fy >= .38f : fy <= -.38f);
            if (ax >= .68f && ax > ay * 2.0f) cur = fx > 0 ? bR : bL;     // явний перевід стіка строго по горизонталі
            else if (!keepY) cur = (fy >= .60f && ay > ax * 1.75f) ? bU : (fy <= -.60f && ay > ax * 1.75f) ? bD : 0;
        } else if (fx * fx + fy * fy >= .58f * .58f) {
            if (ax >= .54f && ax > ay * 1.45f) cur = fx > 0 ? bR : bL;
            else if (ay >= .60f && ay > ax * 1.75f) cur = fy > 0 ? bU : bD;
        }
        stickLatch[s] = cur;
        stickHeld |= cur;
    }
    const u64 stickDown = stickHeld & ~stickPrev;
    stickPrev = stickHeld;
    held = (held & ~STICK_PSEUDO) | stickHeld;
    down = (down & ~STICK_PSEUDO) | stickDown;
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
    if (contentWorker.joinable()) return;
    if (down && !pending) press(down);


    // сенсорний екран
    HidTouchScreenState ts{};
    hidGetTouchScreenStates(&ts, 1);
    if (ts.count > 0) {
        tx = float(ts.touches[0].x); ty = float(ts.touches[0].y);
        if (!touching) {
            touching = true; tx0 = tx; ty0 = ty; dragMoved = false; velX = 0; lastTx = tx; flingT = 0;
            // ряд ігор і бібліотека тягнуться пальцем (свайп від правого краю ловить сам onyxoverlay)
            drag = DNone;
            if (const int sec = zone == ZSet && !pending ? sectionAt(tx, ty) : -1; sec >= 0) {
                drag = DSetNav;                               // торкання відкриває розділ, палець гортає список
                navSwipe.start = navScroll;
            } else if (bgSwipeStart(ty)) {
                drag = DBgStrip;
            } else if (zone == ZSet && settingsSwipe.contains(tx, ty)) {
                drag = DSettings;
                settingsSwipe.start = setScroll;
            } else if (zone == ZModal && choiceSwipe.contains(tx, ty)) {
                drag = DSettingsList;
                choiceSwipe.start = modalScroll;
            } else if (zone == ZLib && ty >= LibraryScroll::top && ty <= LibraryScroll::bottom) {
                const LibraryScroll bar(libraryCount());
                if (bar.hit(tx, ty)) {
                    drag = DLibBar;
                    dragMoved = true;  // торкання доріжки не повинне запускати картку
                    libDragStart = bar.grab(ty, libScroll);
                } else {
                    drag = DLib;
                    libDragStart = libScroll;
                }
            }
            else if (const float rb = rowBottom(); zone != ZModal && zone != ZSet && ty > rb - BIGS - 40 && ty < rb + 20 && rowN > 0) drag = DRow;
        }
        if (std::fabs(tx - tx0) > 12 || std::fabs(ty - ty0) > 12) dragMoved = true;
        if (drag == DRow && dragMoved) dragOff = tx - tx0;
        if (dragMoved && drag == DSetNav && zone == ZSet) navScroll = navSwipe.offset(ty - ty0);
        if (dragMoved && drag == DBgStrip && zone == ZBg) bgSwipeMove(tx - tx0);
        if (dragMoved && drag == DSettings && zone == ZSet) {
            versionTaps = 0;
            setScroll = settingsSwipe.offset(ty - ty0);
        }
        if (dragMoved && drag == DSettingsList && zone == ZModal)
            modalScroll = choiceSwipe.offset(ty - ty0);
        // згладжена швидкість пальця, пікселі за секунду
        if (dt > 0) velX = velX * .6f + ((tx - lastTx) / dt) * .4f;
        lastTx = tx;
        if (draggingLibrary() && dragMoved && zone == ZLib) {
            const LibraryScroll bar(libraryCount());
            libScroll = drag == DLibBar ? bar.fromTouch(ty, libDragStart)
                                        : std::clamp(libDragStart - (ty - ty0), 0.f, bar.limit);
            libBarTime = 1.15f;
        }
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
        } else if (draggingLibrary() && dragMoved && zone == ZLib) {
            const LibraryScroll bar(libraryCount());
            int& cur = cursorFor(libTab);
            cur = bar.visibleIndex(cur, std::clamp(libScroll, 0.f, bar.limit));
            syncSelection();
        } else if (drag == DBgStrip && dragMoved) {
            bgSwipeEnd(velX);
        } else if (drag == DSetNav) {
            if (const int sec = sectionAt(tx0, ty0); !dragMoved && zone == ZSet && sec >= 0) openSection(sec);
        } else if (!dragMoved) { snd::play(snd::Touch); handleTap(tx, ty); }
        drag = DNone;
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
            pressFx("tile" + std::to_string(gi)); int g = gi; later([this, g] { appNro.clear(); launch(g); }, .16f); return;
        }
        case HDock: {                                  // як у стоковому меню: перше торкання фокусує значок, друге — відкриває
            if (zone != ZDock || di != h.idx) {
                const bool fromOtherZone = zone != ZDock;
                zone = ZDock; di = h.idx;
                if (fromOtherZone) snd::play(di == DOCK_ALBUM ? snd::AlbumFocus : snd::AppletFocus);
                return;
            }
            pressFx("dock" + std::to_string(di)); dockIconT[di] = 0; int d = dockAt(di); later([this, d] { dockAction(d); }, .22f);
            return;
        }
        case HPlaying:                                 // пігулка «Грає»: як плитки — перше торкання вибирає, друге — назад у гру
            if (pending || !sys::game::active()) return;
            if (zone != ZTop || !topPill) { zone = ZTop; topPill = true; snd::play(snd::AccFocus); return; }
            pressFx("playing", false); snd::play(snd::Resume); later([this] { resumeGame(); }, .16f); return;
        case HAvatar:                                  // як плитки: перше торкання вибирає профіль, друге — відкриває вибір
            if (zone != ZTop || topPill) { zone = ZTop; topPill = false; snd::play(snd::AccFocus); return; }
            pressFx("top"); later([this] { openProfiles(); }); return;
        case HGameSection: if (!pending && modal.gamePanel && zone==ZModal) { panel.right=false; gameSection(h.idx); } return;
        case HGameCycle: if (!pending && modal.gamePanel && zone==ZModal) gamePanelPress(h.idx<0 ? HidNpadButton_L : HidNpadButton_R); return;
        case HOpt: if (zone != ZModal || pending || h.idx >= int(modal.opts.size())) return; if (modal.gamePanel) panel.right=true; mi = h.idx; pressFx("opt" + std::to_string(mi)); if (modal.opts[mi].fn) later(modal.opts[mi].fn, .1f); return;
        case HShade: if (!pending) { if (modal.partConfirm) cancelPart(); else closeModal(); } return;
        case HBlock: if (zone == ZBg) bgInfo = false; return;   // торкання поверхні (вікно, бібліотека) — нічого не робить
        case HBgCard:
            if (zone != ZBg || pending) return;
            if (h.idx != (bgAlbum ? albumSel : bgSel)) {          // перше торкання вибирає, друге — як A
                if (bgAlbum) { bgFree = false; albumSel = h.idx; albumFullAt = nowSec() + .2f; } else bgFocus(h.idx);
                return;
            }
            bgPickerPress(HidNpadButton_A);
            return;
        case HBgInfo: if (zone == ZBg && !pending) bgPickerPress(HidNpadButton_Y); return;
        case HTopIcon: {
            int k = h.idx;
            pressFx("topicon" + std::to_string(k));
            later([this, k] {
                if (k == 1) openQS();
                else if (k == 2) openSettingsAt(1);           // розділ «Інтернет»
                else sys::showControllers();
            });
            return;
        }
        case HLib: {
            if (zone != ZLib) return;
            if (h.idx < 0) { if (libTab >= 2 && !libraryCount()) editMembers(); return; }
            if (h.idx >= libraryCount()) return;
            int& cur = cursorFor(libTab);
            if (cur != h.idx) { cur = h.idx; syncSelection(); return; }
            press(HidNpadButton_A); return;
        }
        case HLibTab: if (h.idx < 0) closeLibrary(); else setLibTab(h.idx); return;
        case HSetSec:
            openSection(h.idx); return;
        case HSetItem: {
            setInItems = true; sj = h.idx;
            if (sj < 0 || sj >= int(sets[si].items.size())) { sj=0; return; }
            const SetItem& it = sets[si].items[sj];
            if (it.kind == SInfo) return;
            bool act = it.kind == SAction;
            pressFx("set" + std::to_string(sj), act);
            if (act) later([this] { settingsChange(0); }); else settingsChange(0);   // вибір: торкання відкриває список
            return;
        }
        }
    }
}

void App::onMessage(u32 msg) {
    switch (msg) {
    case 20:   // коротке натискання HOME
        if (asleep) {                                        // HOME будить консоль (як у стоковому меню): далі — як після «прокинулись»
            sys::log("HOME while asleep -> wake");
            homeAt = nowSec();
            onMessage(26);
            break;
        }
        if (contentWorker.joinable()) break;
        if (nowSec() - homeAt < .4f) break;                 // уже оброблено іншим каналом (реальний час: поки йде гра, time стоїть)
        homeAt = nowSec();
        if (zone == ZLock) { lockPress(1ULL << 62); break; }
        if (zone != ZRow) {                                  // налаштування, панель, вікно, док — HOME веде на головний екран
            snd::play(snd::Back);
            zone = ZRow; setInItems = false;
        } else if (sys::game::active()) resumeGame();   // на головному екрані — назад у призупинену гру
        break;
    case 21:   // утримання HOME — швидкі налаштування
        if (zone != ZLock && sys::showOverlay()) break;      // панель одна — onyxoverlay; без його служби — своя
        if (zone != ZLock && !contentWorker.joinable()) openQS();
        break;
    case 22: goSleep(); break;                               // коротке натискання живлення — сон
    case 23: case 24: break;                                 // утримання живлення — вікно живлення малює onyxoverlay сам
    case 26:   // прокинулись — екран блокування (вимкнено — лишається те, що було на екрані)
        wakeUp("system");
        if (cfg.lockScreen) showLock();
        break;
    case 33: notify(T("SD-карту вийнято")); break;
    default: break;
    }
}

void App::loadState() {
    cfg.load();
    sys::syncLockScreen(cfg.lockScreen);
    loadCollections();
    if (sys::game::id() == sys::kAppSlotId) {
        if (FILE* f = fopen(RUNNING_NRO, "rb")) {
            char path[FS_MAX_PATH];
            if (fgets(path, sizeof path, f)) runningNro = path;
            fclose(f);
        }
    }
    if (sys::homeFlags() & homeipc::FlagGameFailed) {
        failedId = sys::homeArg();
        if (failedId == sys::kAppSlotId)                  // homebrew: у списку ігор його немає — назва файла
            if (FILE* f = fopen(RUNNING_NRO, "rb")) {
                char path[FS_MAX_PATH];
                if (fgets(path, sizeof path, f)) { failedGame = path; failedGame.erase(0, failedGame.find_last_of('/') + 1); }
                fclose(f);
            }
    }
    // гра завершилась, поки інтерфейсу не було (або не запустилась): прибрати запит homebrew, як після звичайного закриття
    if (sys::game::id() != sys::kAppSlotId) { remove(RUNNING_NRO); sys::setAppRequest(""); }
    i18n::set(cfg.lang);
    users = sys::users();
    AccountUid last = sys::lastUser();
    for (int i = 0; i < int(users.size()); i++) if (accountUidIsValid(&last) && users[i].uid.uid[0] == last.uid[0] && users[i].uid.uid[1] == last.uid[1]) curUser = i;
    if (curUser < 0 && !users.empty()) curUser = 0;
    if (!(sys::homeFlags() & homeipc::FlagBoot)) {            // повернулись із гри чи Альбому: той самий профіль, без повтору сповіщення про заряд
        for (int i = 0; i < int(users.size()); i++) if (userKey(users[i].uid) == cfg.user) curUser = i;
        lowWarned = sys::powerNow().percent <= 15;
    } else if (!cfg.user.empty()) { cfg.user.clear(); markDirty(); }

    // Ігри з кешу картки — одразу, з першого кадру; ns лише звіряє у фоні й міняє те, що змінилось
    if (auto cached = sys::cachedGames(); !cached.empty()) applyGames(std::move(cached));
    reloadGames();
}

// Список ігор у фоні; ігри, що вже є на плитках з тим самим записом ns, повертаються без повільних даних (назва, обкладинка)
void App::reloadGames() {
    std::vector<sys::GameStamp> known;
    for (auto& t : tiles) if (t.nro.empty()) known.push_back({ t.g.id, t.g.recordTime });
    sys::startLoadingGames(curUser >= 0 ? users[curUser].uid : AccountUid{}, std::move(known));
}

void App::openStart(u64 flags) {
    if (cfg.lockScreen && (flags & (homeipc::FlagBoot | homeipc::FlagLock))) {   // екран блокування — після ввімкнення і після сну з гри
        showLock();
        resumeAfterUnlock = (flags & homeipc::FlagLock) && sys::game::active();   // розблокували — назад у гру, з якої засинали
    } else if (flags & homeipc::FlagFromGame) {
        if (!(flags & homeipc::FlagUnderLock)) snd::play(snd::MenuFromGame);
        lastFocusSig.clear();                                // фокус одразу на грі — без звуку руху поверх звуку HOME
    }
    if (flags & homeipc::FlagAfterAlbum) snd::play(snd::EntAlbum);   // повернулись з Альбому
    if (flags & homeipc::FlagStartFailed) { snd::play(snd::Error); notify(sys::operationError("Помилка запуску гри", Result(sys::homeArg()))); }
    if ((flags & homeipc::FlagOpenSettings) && zone != ZLock) openSettings();
    if (flags & homeipc::FlagAfterNetwork) {
        openSettingsAt(1);
        setInItems = true;
        sj = sys::wifiEnabled() ? 1 : 0;
        if (flags & homeipc::FlagNetworkError) notify(T("Не вдалося відкрити вікно підключення"));
    }
}

int App::run() {
    loadState();
    sys::startupMark("state");
    snd::setEnabled(cfg.sounds);
    snd::expect();
    soundThread = std::thread([this] { sys::onCore(1); soundsOk = snd::start(); sys::log("sounds: %s", soundsOk ? "ok" : "OFF"); });
    if (!gfx::init()) { soundsReady(); sys::cancelLoading(); return 1; }
    sys::startupMark("graphics");

    for (auto& d : dockSp) d = { 1.f, 0.f };
    ovlCombo = sys::overlayCombo();
    hbl = sys::hblKey();
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);   // як uMenu (uLaunch): усі гравці 1–8 і портативний режим, а не лише перший
    padInitializeAny(&pad);
    hidInitializeTouchScreen();
    loadResources();
    for (auto& u : users) avatars.push_back(u.avatarJpg.empty() ? Image{} : imageFromMemory(u.avatarJpg.data(), u.avatarJpg.size()));
    sys::startupMark("resources");
    bgs = bg::scan();
    for (int i = 0; i < int(bgs.size()); i++) if (bgs[i].id == cfg.background) bgIndex = i;
    bg::apply(bgs[bgIndex]);
    sys::startupMark("background");
    sys::startScanNros();                                 // homebrew для бібліотеки — у фоні
    updateStatus();
    update::start();

    const u64 flags = sys::homeFlags();
    openStart(flags);

    u64 prev = armGetSystemTick();
    bool firstFrame = true;
    sys::log("onyxshell " NXS_VERSION " started under onyxcore");
    startBridge();
    sys::setAppletHooks([this] { pauseNet(); }, [this] { resumeNet(); });
    // поки відкрите вікно інтерфейсу (клавіатура, вибір гравця…): HOME від ядра закриває його, сон і пробудження — як завжди,
    // решта повідомлень чекає, поки вікно закриється (раніше вони губились, і «прокинулись» серед них теж)
    sys::setAppletPump([this] {
        appletWasOpen = true;                             // кадр, що чекав на системне вікно, — не повільний кадр меню
        bool home = false;
        for (u32 ev; sys::popEvent(ev);) {
            sys::log("event %u (applet open)", ev);
            if (ev == 20 && !asleep) home = true;
            else if (ev == 20 || ev == 22 || ev == 26) { onMessage(ev); home |= !running; }   // закриваємось — системне вікно теж
            else deferredEvents.push_back(ev);
        }
        if (home) { zone = ZRow; setInItems = false; homeAt = nowSec(); sys::log("HOME -> close applet"); }
        return home;
    });
    {   // скільки пам'яті система дала процесу HOME-меню і скільки з неї взяла купа
        u64 total = 0, used = 0;
        svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        sys::log("memory: limit %lu MB, used %lu MB", (unsigned long)(total >> 20), (unsigned long)(used >> 20));
    }
    sys::startWatchdog();                                 // діагностика: де застряг головний цикл, якщо застряг
    for (;;) {
        if (sys::quitRequested()) running = false;                  // просили ядро про гру чи Альбом — далі нічого не обробляємо
        if (!running) { cfg.save(); dirty = false; sys::log("interface closing"); break; }
        sys::stage("events");
        const auto handle = [this](u32 ev) {
            if (ev == 1005) powerDown(true);
            else if (ev == 1006) powerDown(false);
            else if (ev == 1010 && !contentWorker.joinable()) { if (zone == ZModal) closeModal(); openSettings(); }   // з панелі керування
            else if (ev == 1013) running = false;                    // екран накрито — закриваємось, під заслінкою цього не видно
            else if (resuming) {}                                    // уже йдемо в гру: решта — не до нас
            else onMessage(ev);
        };
        for (const u32 ev : std::exchange(deferredEvents, {})) { sys::log("event %u (after applet)", ev); handle(ev); }
        for (u32 ev; sys::popEvent(ev);) { sys::log("event %u", ev); handle(ev); }
        sys::stage("own messages");
        {   // свої повідомлення вікна: лише прохання закритися
            u32 own;
            while (R_SUCCEEDED(appletGetMessage(&own))) {
                sys::log("own message %u", own);
                if (own == AppletMessage_ExitRequest) running = false;
            }
        }
        if (!running || sys::quitRequested()) continue;
        u64 gid = sys::game::id();
        sys::stage("game poll");
        int reason = sys::game::poll();
        if (reason >= 0) {
            const auto* ended = tileOf(gid);
            std::string name = ended ? ended->g.name : nameOf(gid);
            if (gid == sys::kAppSlotId) finishNro();
            if (reason != 0) notify(i18n::fmt("«%s» завершилась з помилкою", name.c_str()));   // звичайне закриття — без сповіщення
            for (auto& t : tiles) if (t.g.id == gid) { std::vector<sys::Game> one{ t.g }; sys::refreshStats(one, curUser >= 0 ? users[curUser].uid : AccountUid{}); t.g = one[0]; }
            rebuildView(gid);
        }
        sys::stage("audio scan");
        if (audioReady && (asleep || !((zone == ZSet || (zone == ZModal && beforeModal == ZSet)) && sets[si].icon == icons::Bluetooth))) stopAudioScan();
        sys::stage("bridge allow");
        if (bridge::active()) bridge::allow(zone != ZLock);         // на час сну Bridge і так зупинений (pauseNet)
        if (asleep) {                                                // сон: жодних кадрів, лише повідомлення системи
            // Будить лише ядро — «прокинулись» (26) чи HOME; ввід під час сну не опитуємо
            sys::stage("asleep");
            svcSleepThread(16000000ULL);
            prev = armGetSystemTick();
            continue;
        }
        u64 now = armGetSystemTick();
        const float frameMs = float(armTicksToNs(now - prev)) / 1e6f;
        const bool skipStats = appletWasOpen; appletWasOpen = false;   // цей кадр чекав на системне вікно
        float dt = std::min(0.1f, frameMs / 1000);
        // Екран міняє кадр рівно раз на 1/60 с, а виміряний час трохи «тремтить»: беремо ціле число кадрів — рух рівніший
        if (const float k = std::round(dt * 60); k >= 1 && k <= 3 && std::fabs(dt * 60 - k) < .25f) dt = k / 60;
        prev = now; time += dt;
        pressT += dt;
        pressSp.step(1.f, dt, 6.f, .42f);
        sys::stage("pending action");
        if (pending && (pendingT -= dt) <= 0) { auto f = std::move(pending); pending = nullptr; f(); }

        sys::stage("homebrew list");
        if (!pending && zone != ZModal && modalA < .01f && sys::nrosReady()) {                               // список .nro готовий
            auto fresh = sys::takeNros();
            const std::string focused = hi < int(nros.size()) ? nros[hi].path : "";
            std::vector<Image> icons(fresh.size()); std::vector<u8> tried(fresh.size(), 0); std::vector<LibName> names(fresh.size());
            for (size_t k = 0; k < fresh.size(); k++) {      // незмінені програми: дані значка, текстура й назва — зі старого списку
                if (!fresh[k].same) continue;
                for (size_t o = 0; o < nros.size(); o++)
                    if (nros[o].path == fresh[k].path) {
                        fresh[k].iconJpg = std::move(nros[o].iconJpg);
                        icons[k] = nroIcon[o]; tried[k] = nroTried[o]; names[k] = std::move(nroName[o]); nroIcon[o] = {};
                        break;
                    }
            }
            for (auto& im : nroIcon) freeImage(im);
            nros = std::move(fresh); nroIcon = std::move(icons); nroTried = std::move(tried); nroSeen.assign(nros.size(), frameNo); nroName = std::move(names);
            hi = 0;
            for (int k = 0; k < int(nros.size()); k++) if (nros[k].path == focused) hi = k;
            refreshCollections();
            nrosLoaded = true;
            hits.clear(); hintHits.clear();
            rebuildPinned();
        }
        sys::stage("content");
        if (contentReady) finishContent();
        sys::stage("library");
        if (!contentWorker.joinable()) updateLibrary(dt);
        statusTimer -= dt;
        sys::stage("status");
        if (statusTimer <= 0) { updateStatus(); statusTimer = 1.f; }
        sys::stage("config save");
        if (dirty && (dirtyTimer -= dt) <= 0) { cfg.save(); dirty = false; }

        sys::stage("bridge save");
        if (int rc = bridge::finishSave()) {
            bridgeResult = rc > 0 ? "ok" : "failed";
            notify(rc > 0 ? T("Збереження оброблено") : T("Помилка збереження"));
        }
        sys::stage("input");
        if (!bridge::saveBusy() && !resuming) input(dt);
        if (bridge::active() && running && !asleep && zone != ZLock && !contentWorker.joinable()) bridgeInput(dt);
        sys::vibrateUpdate();
        if (nowSec() >= updateCheckAt && zone != ZLock) {      // нова версія на GitHub — одне сповіщення на версію
            updateCheckAt = nowSec() + 5;
            const std::string v = update::readyVersion();      // сповіщаємо, коли вже завантажено: лишається натиснути «Встановити»
            if (!v.empty() && v != cfg.updateShown) {
                cfg.updateShown = v; markDirty();
                notify(i18n::fmt("Onyx Shell %s завантажено: Налаштування → Оболонка", v.c_str()));
            }
        }
        if (int us = update::status() * 1000 + update::progress(); us != updateState) { updateState = us; if (zone == ZSet) buildSettings(); }

        if (!running || sys::quitRequested()) continue;       // закриваємось (гра, Альбом, вимкнення) — без зайвого кадру
        sys::stage("prepare");
        pumpCovers();
        bgPrepare();                                          // мініатюри вбудованих фонів — у свої текстури, до кадру
        sys::stage("begin frame");
        hideUnderlay(setA > .99f && (zone == ZSet || zone == ZModal));   // та сама умова, що в draw(): налаштування закривають усе
        const auto msSince = [](u64 t) { return float(armTicksToNs(armGetSystemTick() - t)) / 1e6f; };
        const u64 tBegin = armGetSystemTick();
        if (firstFrame) sys::startupMark("first loop");       // перший прохід циклу: списки, стан, ввід
        beginFrame();
        if (firstFrame) sys::startupMark("frame begin");      // підготовка кадру: шар фону (його шейдер — уперше)
        const u64 tDraw = armGetSystemTick();
        sys::stage("draw");
        draw(dt);
        if (firstFrame) sys::startupMark("draw");
        const u64 tPresent = armGetSystemTick();
        if (!skipStats) countFrame(frameMs, { float(armTicksToNs(tBegin - now)) / 1e6f, float(armTicksToNs(tDraw - tBegin)) / 1e6f,
                              float(armTicksToNs(tPresent - tDraw)) / 1e6f, lastPresentMs });
        sys::stage("present frame");
        endFrame(captureFrame);
        lastPresentMs = msSince(tPresent);
        if (firstFrame) {
            sys::startupDone(); firstFrame = false; readyWait = framesOn = true; shownAt = time;
        } else if (readyWait && menuSettled(frameMs)) {
            readyWait = false;
            sys::homeReady();
            sys::log("ready: settled %d ms after the first frame", int((time - shownAt) * 1000));
        }
        captureFrame = false;
    }

    sys::stage("closing");
    if (framesOn) reportFrames(1);                       // що назбиралось до закриття — інакше коротка поява меню лишається без звіту
    covers::stop();
    sys::cancelLoading();                                 // списки ігор і homebrew більше не потрібні — не чекати їх до кінця
    writeLockCard();
    if (bgOpen) closeBgPicker(false);                     // зупинити потік мініатюр
    update::stop();
    bridge::finishSave(true);
    bridge::stop();
    stopAudioScan();
    stopSizes = true;
    if (contentWorker.joinable()) contentWorker.join();
    if (sizeThread.joinable()) sizeThread.join();
    if (dirty) cfg.save();
    for (auto& t : tiles) freeImage(t.icon);
    for (auto& a : avatars) freeImage(a);
    sys::log("exit: background");
    bg::shutdown();
    soundsReady();                                        // сам звук закриває main() — останнім, щоб дограв, поки закривається решта
    sys::log("exit: done");
    return 0;
}

} // namespace ui

int runApp() { ui::App app; return app.run(); }
