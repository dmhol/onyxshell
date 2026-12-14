// Налаштування: розділи, пункти, зміни, малювання.
#include "app.hpp"

namespace ui {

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
    std::string sub = toOriginal ? T("Повернути onyxshell можна з hbmenu.") : "";
    if (sys::game::active()) sub += std::string(sub.empty() ? "" : " ") + T("Запущену гру буде закрито.");
    if (payload) sub += std::string(sub.empty() ? "" : " ") + T("У Hekate знову вибери Atmosphère.");
    Modal m{ toOriginal ? T("Перезавантажити в оригінальне меню?") : T("Повернути onyxshell?"), sub, {} };
    m.badge = MISwap; m.pair = true;
    m.opts = {
        { T("Ні"), "", false, [this] { closeModal(); } },
        { T("Перезавантажити"), "", false, [this, toOriginal] {
            bool ok = toOriginal ? sys::useOriginalHome() : sys::useShellHome();
            if (!ok) { closeModal(); snd::play(snd::Error); notify(T("Не вдалося змінити HOME-меню: файл на SD-карті недоступний")); return; }
            cfg.save();
            powerScreen(false);
            sys::reboot();
        } } };
    openModal(std::move(m));
}

void App::buildSettings() {
    sets.clear();
    auto toggle = [](std::string label, bool on, std::function<void(int)> fn) { SetItem it{ SToggle, std::move(label), "" }; it.on = on; it.change = std::move(fn); return it; };
    auto choice = [](std::string label, std::string v, std::function<void(int)> fn) { SetItem it{ SChoice, std::move(label), std::move(v) }; it.change = std::move(fn); return it; };
    auto action = [](std::string label, std::string v, std::function<void(int)> fn, bool danger = false) { SetItem it{ SAction, std::move(label), std::move(v) }; it.danger = danger; it.change = std::move(fn); return it; };
    auto info = [](std::string label, std::string v) { return SetItem{ SInfo, std::move(label), std::move(v) }; };

    // Оболонка: вигляд і відгук onyxshell (фон видно позаду, поки цей розділ відкритий)
    {
        SetSection s{ T("Оболонка"), T("Свої фони — картинки (PNG, JPG) і анімовані WebP у sd:/config/onyxshell/backgrounds. Панель керування: кнопка −, утримання HOME або свайп від правого краю екрана."), {} };
        s.items.push_back(choice(T("Мова оболонки"), i18n::name(cfg.lang), [this](int d) {
            cfg.lang = (cfg.lang + d + i18n::Count) % i18n::Count; i18n::set(cfg.lang); markDirty(); }));
        s.items.push_back(choice(T("Колір акценту"), T(ACCENT_NAMES[std::clamp(cfg.accent, 0, ACCENT_N - 1)]), [this](int d) {
            int pos = 0;
            for (int k = 0; k < ACCENT_N; k++) if (ACCENT_ORDER[k] == cfg.accent) pos = k;
            cfg.accent = ACCENT_ORDER[(pos + d + ACCENT_N) % ACCENT_N]; markDirty(); }));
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
        std::string net = sys::ssid();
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
                Modal m{ users[i].name, "", {
                    { T("Змінити ім'я"), "", false, [this, uid] { closeModal(); sys::editUserName(uid); reloadUsers(); buildSettings(); }, MIPen },
                    { T("Змінити аватар"), "", false, [this, uid] { closeModal(); sys::editUserIcon(uid); reloadUsers(); buildSettings(); }, MIFace } } };
                if (i < int(avatars.size()) && avatars[i]) m.avatar = avatars[i]; else m.letter = firstLetter(users[i].name);
                openModal(std::move(m));
            }));
        s.items.push_back(action(T("Додати профіль"), "", [this](int) { sys::createUser(); reloadUsers(); buildSettings(); }));
        {   // як у стоковому меню: діє, лише коли на консолі один профіль
            const bool skip = sys::skipUserSelect();
            s.items.push_back(toggle(T("Пропускати вибір користувача"), skip, [skip, this](int) { sys::setSkipUserSelect(!skip); buildSettings(); }));
        }
        sets.push_back(std::move(s));
    }
    // Контролери
    {
        SetSection s{ T("Контролери"), "", {} };
        s.items.push_back(action(T("Під'єднати або змінити порядок"), "", [](int) { sys::showControllers(); }));
        s.items.push_back(action(T("Оновити контролери"), "", [](int) { sys::updateControllers(); }));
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

// Екран налаштувань: чорне тло (OLED), розділи ліворуч, пункти праворуч; сірих заливок під текстом немає.
void App::drawSettings(float dt) {
    setA = approach(setA, zone == ZSet || (zone == ZModal && beforeModal == ZSet) ? 1.f : 0.f, dt, 18);
    if (setA < .01f || sets.empty()) return;
    nvgGlobalAlpha(vg, setA);
    const float slide = (1 - setA) * 16;
    fillRect(0, 0, 1280, 720, rgb(0x000000, si == 0 ? 200 : 255));
    hits.push_back({ { 0, 0, 1280, 720 }, HBlock, 0, 0 });
    text(T("Налаштування"), 24, Semi, EDGE, 34 + slide, INK);

    // розділи
    const float LX = EDGE, LW = 300, TOP = 104;
    for (int i = 0; i < int(sets.size()); i++) {
        float y = TOP + i * 52 + slide;
        bool sel = i == si;
        if (sel && !setInItems) strokeRound(LX - 14, y, LW, 46, R_S, FOCUS_W, accent());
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
    setScroll = approach(setScroll, target, dt, 11);
    scissor(RX - 16, TOP - 4, RW + 32, viewH + 8);
    if (setKnob.size() != sec.items.size()) setKnob.assign(sec.items.size(), 0.f);
    float y = TOP - setScroll + slide;
    for (int i = 0; i < int(sec.items.size()); i++, y += ROW) {
        const SetItem& it = sec.items[i];
        bool f = setInItems && i == sj;
        float ps = f ? pressScale("set" + std::to_string(i)) : 1.f;
        float dw = RW * (1 - ps) / 2, dh = 50 * (1 - ps) / 2;
        if (f) strokeRound(RX - 14 + dw, y + dh, RW + 28 - 2 * dw, 50 - 2 * dh, R_S, FOCUS_W, accent());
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

} // namespace ui
