// Малювання головного екрана: верхній рядок, ряд ігор, меню-значки, підказки, бібліотека, блокування.
#include "app.hpp"
#include "icons.hpp"

namespace ui {

// Векторні значки (source/icons.hpp — ті самі, що в onyxoverlay) через nanovg.
struct NvgPen : icons::Pen {
    NVGcolor c;
    explicit NvgPen(Color col) : c(nvgRGBA(col.r, col.g, col.b, col.a)) {}
    void stroke(float w, int cap) { nvgStrokeWidth(vg, w); nvgStrokeColor(vg, c); nvgLineCap(vg, cap); nvgLineJoin(vg, NVG_ROUND); nvgStroke(vg); nvgLineCap(vg, NVG_BUTT); nvgLineJoin(vg, NVG_MITER); }
    void poly(const float* xy, int n, float w, bool closed) override {
        nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
        for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
        if (closed) nvgClosePath(vg);
        stroke(w, NVG_ROUND);
    }
    void arc(float cx, float cy, float r, float a0, float a1, float w) override {
        nvgBeginPath(vg);
        if (a1 - a0 >= 2 * NVG_PI - 1e-3f) nvgCircle(vg, cx, cy, r); else nvgArc(vg, cx, cy, r, a0, a1, NVG_CW);
        stroke(w, NVG_ROUND);
    }
    void dot(float cx, float cy, float r) override { nvgBeginPath(vg); nvgCircle(vg, cx, cy, r); nvgFillColor(vg, c); nvgFill(vg); }
    void bar(float x0, float y0, float x1, float y1, float w) override { nvgBeginPath(vg); nvgMoveTo(vg, x0, y0); nvgLineTo(vg, x1, y1); stroke(w, NVG_BUTT); }
    void fill(const float* xy, int n) override {
        nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
        for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
        nvgClosePath(vg); nvgFillColor(vg, c); nvgFill(vg);
    }
    void fillPaths(const float* xy, const int* counts, const bool* hole, int nc) override {
        nvgBeginPath(vg);
        for (int k = 0, o = 0; k < nc; o += counts[k], k++) {
            nvgMoveTo(vg, xy[2 * o], xy[2 * o + 1]);
            for (int i = 1; i < counts[k]; i++) nvgLineTo(vg, xy[2 * (o + i)], xy[2 * (o + i) + 1]);
            nvgClosePath(vg); nvgPathWinding(vg, hole[k] ? NVG_HOLE : NVG_SOLID);
        }
        nvgFillColor(vg, c); nvgFill(vg);
    }
};

void App::icon(int i, float cx, float cy, float size, Color c) { NvgPen p(c); icons::draw(p, icons::Id(i), cx, cy, size); }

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

// Рядок статусу: годинник, Wi-Fi (або літак), відсоток, батарея — праворуч від right. Повертає лівий край.
// Ті самі розміри й кольори, що в оверлеї (overlay/source/main.cpp, drawStatus).
float App::drawStatus(float right, float cy, bool interactive, bool withClock) {
    using namespace style;
    const bool low = pw.percent <= 15 && !pw.charger;
    const Color dim = rgb(C_ICON_DIM);
    // батарея — за стоковим значком (icons::battery): біла; мало заряду — червона; зарядка — зелена з блискавкою
    const float bh = 18, bw = bh * 54 / 32;
    float x = right - bw;
    {
        NvgPen frame(low ? rgb(C_BAT_LOW) : INK), level(pw.charger ? rgb(C_BAT_CHARGE) : low ? rgb(C_BAT_LOW) : INK), bolt(INK), edge(rgb(0x000000));
        icons::battery(frame, level, pw.charger ? &bolt : nullptr, &edge, x, cy - bh / 2, bh, pw.percent / 100.f);
    }
    const float batX = x;
    // відсоток: число й дрібніший «%»
    const Color pc = low ? rgb(C_BAT_LOW) : INK;
    x -= 10;
    textMid("%", 12, Medium, x, cy + 2, pc, Right);
    x -= textWidth("%", 12, Medium) + 1;
    const std::string num = std::to_string(pw.percent);
    textMid(num, 18, Medium, x, cy, pc, Right);
    x -= textWidth(num, 18, Medium);
    if (interactive) hits.push_back({ { x - 6, 24, right - x + 6, 56 }, HTopIcon, 1, 0 });   // батарея -> швидкі налаштування
    (void)batX;
    // Wi-Fi 24×20: три дуги й крапка; світиться стільки дуг, скільки рівнів сигналу; без мережі — усе тьмяне
    x -= 14 + 24;
    const float wx = x;
    if (nt.airplane) {
        const float cx = wx + 12, cyy = cy;
        line(cx, cyy - 9.5f, cx, cyy + 6.5f, 2.4f, INK);
        line(cx - 10, cyy + 2.5f, cx, cyy - 3.5f, 2.4f, INK); line(cx, cyy - 3.5f, cx + 10, cyy + 2.5f, 2.4f, INK);
        line(cx - 4.5f, cyy + 9.5f, cx, cyy + 6, 2.4f, INK); line(cx, cyy + 6, cx + 4.5f, cyy + 9.5f, 2.4f, INK);
    } else {
        const bool conn = nt.wifiEnabled && nt.connected;
        for (int p = 0; p < 3; p++) {                             // сектор — є з'єднання; середня — 2 рівні; зовнішня — 3 (той самий значок, що в оверлеї)
            NvgPen pen(conn && (p == 0 || nt.bars >= p + 1) ? INK : dim);
            icons::wifiPart(pen, p, wx + 12, cy, 26);
        }
    }
    if (interactive) hits.push_back({ { wx - 6, 24, 36, 56 }, HTopIcon, 2, 0 });              // Wi-Fi -> Налаштування → Інтернет
    if (!withClock) return x;                                 // екран блокування: там свій великий годинник
    // годинник
    x -= 14;
    const int cw = textWidth(clockStr, 20, Semi);
    textMid(clockStr, 20, Semi, x, cy, INK, Right);
    return x - cw;
}

void App::drawTop() {
    // профіль: лише аватар в обводці кольору підкладки (як капсула доку), без імені — як на Switch 2; фокус — переливна рамка
    const float AV = 44, RING = 5;
    const float acx = EDGE + AV / 2, acy = DOCK_Y;
    const std::string uname = curUser >= 0 ? users[curUser].name : T("Гравець");
    const float ps = pressScale("top"), ar = AV / 2 * ps;
    fillCircle(acx, acy, ar + RING, rgb(0x000000, 110));                    // обводка — той самий прозорий чорний, що й капсула доку
    if (curUser >= 0 && avatars[curUser]) image(avatars[curUser], acx - ar, acy - ar, 2 * ar, 2 * ar, ar);
    else { fillCircle(acx, acy, ar, rgb(C_ROW_HI)); textCentered(firstLetter(uname), 17, Semi, acx, acy, INK); }
    if (zone == ZTop) {
        const float fr = ar + RING + 4 + FOCUS_W;
        shimmerStroke(1.f, acx - fr, acy - fr, 2 * fr, 2 * fr, [&] { nvgCircle(vg, acx, acy, fr - FOCUS_W / 2); });
    }
    hits.push_back({ { acx - AV / 2 - 8, acy - AV / 2 - 8, AV + 16, AV + 16 }, HAvatar, 0, 0 });



    // праворуч: годинник, Wi-Fi, відсоток, батарея (drawStatus — той самий рядок і на екрані блокування); далі контролери
    float x = drawStatus(1280 - EDGE, DOCK_Y, true, true);
    const float cy = DOCK_Y;
    x -= 20;

    auto joy = [&](bool left, int bat) {                     // контролер: значок як у стоковому меню (той самий, що в доці) і заряд
        (void)left;
        const float jx = x - 48;
        icon(icons::Controller, jx + 12, cy, 24, INK2);
        for (int i = 0; i < 4; i++) fillRound(jx + 28 + i * 5, cy - 4, 3, 9, 1, i < bat ? INK : withA(INK3, .45f));
        x -= 58;
    };
    float padRight = x;
    if (pads.pro) joy(true, pads.proBat);
    if (pads.right) joy(false, pads.rightBat);
    if (pads.left) joy(true, pads.leftBat);
    if (x < padRight) hits.push_back({ { x + 6, 24, padRight - x, 56 }, HTopIcon, 3, 0 });   // Joy-Con -> вікно контролерів
}

void App::drawRow(float dt) {
    const int n = int(view.size());
    // над рядом: завантаження чи пошук, інакше — назва гри у фокусі (як на Switch 2; на самій плитці назви немає)
    std::string shelf = loading ? T("Завантаження ігор…") : !query.empty() ? i18n::fmt("Результати для «%s» · B, щоб скинути", query.c_str()) : std::string();
    if (!shelf.empty() || n == 0) text(shelf, 14, Medium, EDGE, BOTTOM - BIGS - 34, INK2);
    if (n == 0) {
        if (!loading) {
            strokeRound(EDGE, BOTTOM - SMALL, 520, SMALL, R_S, 1, rgb(C_SEP_DIALOG));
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
    scroll = approach(scroll, target, dt, flingT > 0 ? 5.f : 9.f);
    const float vs = scroll - dragOff;
    {
        const int tileNow = int(std::floor((vs + STEP * .5f) / STEP));
        if (tileNow != lastScrollTile) {
            if (lastScrollTile != -100000 && ((drag == DRow && dragMoved) || flingT > 0 || freeRow)) snd::play(snd::Scroll);
            lastScrollTile = tileNow;
        }
    }

    // реальні (анімовані) розміри: вибрана плавно росте, сусіди розсуваються
    tileRects.assign(n, Rect{});
    std::vector<float> foc(n);
    float x = EDGE - vs;
    for (int i = 0; i < n; i++) {
        Tile& t = tiles[view[i]];
        t.sp.step(i == gi && zone == ZRow ? 1.f : 0.f, dt, 4.2f, .74f);   // збільшена лише, поки фокус у ряду ігор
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
        const float rad = R_S;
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
        hits.push_back({ { tx, ty, w, h }, HTile, i, 0 });
    };
    for (int i = 0; i < n; i++) if (i != gi) drawTile(i);
    drawTile(gi);                                             // вибрана — поверх сусідів

    // рамка фокуса — як в оригінальному меню (див. gameRing)
    {
        Rect r = tileRects[gi];
        const float ps = pressScale("tile" + std::to_string(gi));
        float w = r.w * ps, tx = r.x + (r.w - w) / 2, ty = r.y + (r.h - r.h * ps);
        if (ringA > .01f) gameRing(tx, ty, w, r.h * ps, R_S, ringA, gi, dt);
    }
    if (shelf.empty()) {                                      // назва над вибраною плиткою, по її центру (як на Switch 2); їде разом з рядом
        const Rect r = tileRects[gi];
        const std::string& name = tiles[view[gi]].g.name;
        if (gi != nameGi) { nameGi = gi; nameA = 0; }
        nameA = approach(nameA, zone == ZRow ? 1.f : 0.f, dt, 12);   // назва — лише, поки фокус у ряду ігор
        const float maxW = 1280 - 2 * EDGE, tw = std::min(maxW, float(textWidth(name, 22, Medium)));
        const float cx = std::clamp(r.x + r.w / 2, EDGE + tw / 2, 1280 - EDGE - tw / 2);   // довга назва не виходить за краї
        text(name, 22, Medium, cx - tw / 2, BOTTOM - BIGS - 42 + (1 - nameA) * 4, withA(INK, nameA), Left, int(maxW));
    }
    capA = 1;
}

void App::drawDock(float dt) {
    // Меню — значками вгорі по центру, між профілем і годинником (як на Xbox). Фокус: значок пружинисто росте,
    // кругла рамка кольору акценту їде між значками, під значком з'являється підпис. Звуки — системні.
    const bool inDock = zone == ZDock;
    const int dn = dockN();
    auto cxOf = [dn](int i) { return 640 + (i - (dn - 1) / 2.f) * 66; };
    // Як у стоковому HOME: рамка не їде між значками, а «вистрибує» на новому — з'являється більшою
    // й пружинисто сідає з перельотом, потім рівно дихає. Значок у фокусі ледь росте, натискання — стискає з відскоком.
    dockRingA = approach(dockRingA, inDock ? 1.f : 0.f, dt, 18);
    if (inDock && di != dockLastDi) { dockPop = { 1.28f, 0.f }; dockLastDi = di; dockIconT[di] = 0; }
    for (int i = 0; i < 8; i++) dockIconT[i] += dt;
    if (!inDock) dockLastDi = -1;
    dockPop.step(1.f, dt, 6.f, .42f);
    {   // підкладка-капсула під усіма значками: прозорий чорний (як док Switch 2, але без кольору — на OLED сірий «зернить»)
        const float pad = 8, x0 = cxOf(0) - DOCK_R - pad, x1 = cxOf(dn - 1) + DOCK_R + pad, h = 2 * (DOCK_R + pad);
        fillRound(x0, DOCK_Y - h / 2, x1 - x0, h, h / 2, rgb(0x000000, 110));
    }
    for (int i = 0; i < dn; i++) {
        const float cx = cxOf(i), cy = DOCK_Y;
        const bool f = inDock && di == i;
        dockSp[i].step(f ? 1.06f : 1.f, dt, 6.5f, .4f);
        const float r = DOCK_R * dockSp[i].x * pressScale("dock" + std::to_string(i));
        dockFoc[i] = approach(dockFoc[i], f ? 1.f : 0.f, dt, 16);
        {   // кожен значок має свою коротку анімацію, коли на нього приходить фокус (як у стоковому HOME)
            const int item = dockAt(i);
            const float t = f ? dockIconT[i] : 10.f;
            float rot = 0, dy = 0, sc = 1;
            auto ease = [](float x) { x = std::clamp(x, 0.f, 1.f); const float c = 1.70158f; return 1 + (c + 1) * std::pow(x - 1, 3.f) + c * std::pow(x - 1, 2.f); };   // з перельотом
            switch (item) {
            case 0: rot = -.22f * std::exp(-7 * t) * std::cos(14 * t); sc = 1 + .08f * std::exp(-6 * t); break;      // Альбом: нахил і вирівнювання
            case 1: rot = .35f * std::exp(-5 * t) * std::sin(18 * t); break;                                         // Пошук: лупа погойдується
            case 2: rot = .22f * std::exp(-7 * t) * std::sin(30 * t); dy = -2 * std::exp(-8 * t); break;              // Контролери: «трусить»
            case 3: rot = float(M_PI) / 3 * ease(t / .55f); break;                                                    // Налаштування: шестірня провертається на 60°
            case 4: dy = -6 * std::max(0.f, std::sin(std::min(t / .32f, 1.f) * float(M_PI))); sc = 1 + .06f * std::exp(-6 * t); break;   // Kefir: підстрибує
            case 5: dy = 4 * std::max(0.f, std::sin(std::min(t / .3f, 1.f) * float(M_PI))); break;                   // Живлення: «кивок» униз
            }
            nvgSave(vg);
            nvgTranslate(vg, cx, cy + dy); nvgRotate(vg, rot); nvgScale(vg, sc, sc); nvgTranslate(vg, -cx, -cy);
            icon(item == 4 && kefir ? icons::Kefir : DOCK[item].icon, cx, cy, 24 * r / DOCK_R, mix(withA(INK, .85f), INK, dockFoc[i]));
            nvgRestore(vg);
        }
        hits.push_back({ { cx - 32, cy - 32, 64, 64 }, HDock, i, 0 });
    }
    if (dockRingA > .01f) {
        const float r = (DOCK_R * dockSp[di].x * pressScale("dock" + std::to_string(di)) + 5) * dockPop.x;
        const float ccx = cxOf(di);
        shimmerStroke(dockRingA, ccx - r, DOCK_Y - r, 2 * r, 2 * r, [&] { nvgCircle(vg, ccx, DOCK_Y, r - FOCUS_W / 2); });   // перелив, як у рамки плиток
    }
    dockLabelA = approach(dockLabelA, inDock ? 1.f : 0.f, dt, 14);
    if (dockLabelA > .01f)
        textMid(dockAt(di) == 4 && kefir ? std::string("Kefir Hub") : T(DOCK[dockAt(di)].name), 14, Medium, cxOf(di), DOCK_Y + DOCK_R + 22 + (1 - dockLabelA) * 6, withA(INK, dockLabelA), Center);
}

void App::drawHints() {
    std::vector<std::pair<std::string, std::string>> h;
    switch (zone) {
    case ZRow:
        if (!query.empty()) h.push_back({ "B", T("Скинути пошук") });
        h.push_back({ "R", T("Бібліотека") });
        h.push_back({ "−", T("Панель керування") });
        h.push_back({ "+", T("Опції") });
        if (sys::game::active() && isActive(gi)) h.push_back({ "X", T("Закрити гру") });
        h.push_back({ "A", isActive(gi) ? T("Продовжити") : T("Запустити") });
        break;
    case ZDock: h = { { "B", T("Назад") }, { "A", T("Відкрити") } }; break;
    case ZTop:  h = { { "B", T("Назад") }, { "A", T("Змінити профіль") } }; break;
    case ZModal: h = { { "B", T("Назад") }, { "A", "OK" } }; break;
    case ZSet:
        if (!setInItems) h = { { "B", T("Назад") }, { "A", T("Вибрати") } };
        else {
            SetKind kd = sets[si].items[sj].kind;
            h.push_back({ "B", T("Назад") });
            if (kd == SChoice) h.push_back({ "← →", T("Змінити") });
            else if (kd != SInfo) h.push_back({ "A", kd == SToggle ? T("Змінити") : "OK" });
        }
        break;
    case ZLib:
        if (libTab == 0) {
            static const char* SORTS[3] = { "за назвою", "остання гра", "час у грі" };   // L / R — позначками біля вкладок
            h = { { "Y", i18n::fmt(T("Сортування: %s"), T(SORTS[std::clamp(cfg.sort, 0, 2)])) } };
            if (!view.empty()) h.push_back({ "A", isActive(lv(li)) ? T("Продовжити") : T("Запустити") });
        } else {
            if (!nros.empty()) h.push_back({ "A", T("Відкрити") });
        }
        break;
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
        u64 btn = k == "A" ? HidNpadButton_A : k == "B" ? HidNpadButton_B : k == "X" ? HidNpadButton_X : k == "Y" ? HidNpadButton_Y
                : k == "+" ? HidNpadButton_Plus : k == "−" ? HidNpadButton_Minus : k == "L R" ? HidNpadButton_R : k == "R" ? HidNpadButton_R : k == "L" ? HidNpadButton_L
                : k == "← →" ? HidNpadButton_Right : 0;
        if (btn) hintHits.push_back({ { x - 10, gy - 12, right - x + 20, 26 + 24 }, btn });
        x -= 32;
    }
}

// ---------- панель керування (згори, як на телефоні) ----------
// Панель керування одна — onyxoverlay (і в меню, і в грі).
void App::openQS() { sys::showOverlay(); }

// Бібліотека (як у SteamOS): сітка всіх ігор по 6 у ряд, одна рамка фокуса їде на пружині, сітка прокручується.
void App::drawLibrary(float dt) {
    if (libA < .01f) return;
    // Без власної шторки: бібліотека лежить на тому самому живому фоні, що й головний екран.
    hits.push_back({ { 0, 96, 1280, 600 }, HBlock, 0, 0 });
    nvgSave(vg); nvgTranslate(vg, (1 - libSp.x) * 220, 0);        // як вкладка: виїжджає справа

    {   // вкладки — у верхній панелі на місці меню: значок і назва; підкладка (прозорий чорний, як капсула доку) їде між ними
        const char* names[2] = { T("Ігри"), T("Homebrew") };
        const int ics[2] = { icons::LibGames, icons::LibHomebrew };
        constexpr float IC = 26, GAP_I = 10, PL = 18, PR = 22, TH = 46, GAP = 8;
        float w[2], tot = 0;
        for (int t = 0; t < 2; t++) { w[t] = PL + IC + GAP_I + float(textWidth(names[t], 17, Semi)) + PR; tot += w[t]; }
        const float cy = DOCK_Y, ty = cy - TH / 2;
        float x = 640 - (tot + GAP) / 2, xs[2];
        for (int t = 0; t < 2; t++) { xs[t] = x; x += w[t] + GAP; }
        libTabSp.step(float(libTab), dt, 5.f, .72f);
        const float f = libTabSp.x;                                   // з легким перельотом
        fillRound(xs[0] + (xs[1] - xs[0]) * f, ty, w[0] + (w[1] - w[0]) * std::clamp(f, 0.f, 1.f), TH, TH / 2, rgb(0x000000, Uint8(110 * libA)));
        for (int t = 0; t < 2; t++) {
            const float on = 1 - std::min(1.f, std::fabs(f - t));     // значок і текст світлішають разом з підкладкою
            const Color c = withA(mix(INK3, INK, on), libA);
            icon(ics[t], xs[t] + PL + IC / 2, cy, IC, c);
            textMid(names[t], 17, Semi, xs[t] + PL + IC + GAP_I, cy, c);
            hits.push_back({ { xs[t], ty - 6, w[t], TH + 12 }, HLibTab, t, 0 });
        }
        // L / R — маленькі приглушені позначки по боках вкладок
        nvgSave(vg); nvgGlobalAlpha(vg, .55f * libA);
        float kw, dummy = 0; keyGlyph("L", dummy, 0, true, kw);
        float kx = xs[0] - 12 - kw; keyGlyph("L", kx, cy - 13, false, kw);
        kx = xs[1] + w[1] + 12; keyGlyph("R", kx, cy - 13, false, kw);
        nvgRestore(vg);
    }

    // перемикання вкладок: стара сітка їде вбік і гасне, нова заїжджає з протилежного боку
    libSwitch = approach(libSwitch, 1.f, dt, 7);
    const float e = 1 - (1 - libSwitch) * (1 - libSwitch) * (1 - libSwitch);   // ease-out
    if (libSwitch < .999f && libPrevTab != libTab) {
        const float outE = std::min(1.f, libSwitch * 1.6f);
        drawLibGrid(libPrevTab, -libSwitchDir * 140 * outE, 1 - outE, false, dt);
    }
    drawLibGrid(libTab, libSwitchDir * 140 * (1 - e), e, true, dt);
    nvgRestore(vg);
}

// Назва під плиткою бібліотеки: невибрані — приглушені, з трикрапкою; вибрана — біла і, якщо не вміщається,
// повністю біжучим рядком: пауза, плавно до кінця, пауза, на початок.
void App::drawLibName(const std::string& name, LibName& ln, float x, float cy, float w, bool focused, float a) {
    constexpr int SZ = 16;
    const float left = x + 84 - w / 2;                                // 84 — половина плитки
    if (ln.width < 0) {                                               // міряємо один раз
        ln.width = textWidth(name, SZ, Semi);
        ln.shortName = ln.width <= int(w) ? name : ellipsize(name, SZ, Semi, int(w));
    }
    const int tw = ln.width;
    if (!focused || tw <= int(w)) {
        textMid(ln.shortName, SZ, Semi, x + 84, cy, withA(focused ? INK : INK2, a), Center);
        return;
    }
    const float over = float(tw) - w + 12, run = 1.f + over / 40, cycle = 1.f + run + 1.f + .4f;
    const float t = std::fmod(libMarq, cycle);
    float off = 0;
    if (t > 1.f && t <= 1.f + run) { const float k = (t - 1.f) / run; off = over * (k * k * (3 - 2 * k)); }
    else if (t > 1.f + run && t <= 2.f + run) off = over;
    else if (t > 2.f + run) off = over * (1 - (t - 2.f - run) / .4f);
    scissor(left, cy - 14, w, 28);
    textMid(name, SZ, Semi, left + 6 - off, cy, withA(INK, a));
    resetScissor();
}

void App::drawLibGrid(int tab, float dx, float alpha, bool live, float dt) {
    constexpr int C = 6;
    constexpr float CAP = 48;                                        // місце під назву під плиткою
    const float S = 168, G = 24, X0 = (1280 - (C * S + (C - 1) * G)) / 2 + dx, Y0 = 112, ROWH = S + CAP;
    const float viewTop = 96, viewBot = 720 - 70;                    // від верхньої панелі (там вкладки) до підказок
    const float a0 = libA * alpha;
    if (a0 < .01f) return;
    const bool games = tab == 0;
    const int n = games ? int(view.size()) : int(nros.size());
    int& cur = games ? li : hi;
    float& scroll = live ? libScroll : libScrollTab[tab];
    if (n == 0) {
        if (!games && nrosLoaded) textCentered(T("Немає .nro"), 18, Medium, 640 + dx, 360, withA(INK3, a0));
        return;
    }
    cur = std::clamp(cur, 0, n - 1);
    const int rows = (n + C - 1) / C, fr = cur / C;
    const float maxScroll = std::max(0.f, Y0 + rows * ROWH - viewBot + 20);
    if (live && drag != DLib) {                                   // кнопками — тримати фокус у видимій зоні
        float top = Y0 + fr * ROWH - scroll, want = scroll;
        if (top - 12 < viewTop) want -= viewTop - (top - 12);
        if (top + S + CAP + 10 > viewBot) want += top + S + CAP + 10 - viewBot;
        scroll = approach(scroll, std::clamp(want, 0.f, maxScroll), dt, 10);
    }
    scroll = std::clamp(scroll, 0.f, maxScroll);
    const int focusKey = (games ? 0 : 100000) + cur;
    if (live && focusKey != libGrowFor) { libGrowFor = focusKey; libMarq = 0; }   // біжучий рядок назви — з початку
    if (live) libMarq += dt;
    scissor(0, viewTop - 14, 1280, viewBot - viewTop + 14);
    int budget = live ? 4 : 0;
    for (int i = 0; i < n; i++) {
        const float x = X0 + (i % C) * (S + G), y = Y0 + (i / C) * ROWH - scroll;
        if (y + S + CAP < viewTop - 20 || y > viewBot) continue;
        Image* im; Color tint; std::string letter; const std::string* name; LibName* ln;
        if (games) {
            Tile& t = tiles[view[lv(i)]];
            if (!t.icon && !t.tried && budget > 0 && !t.g.iconJpg.empty()) { t.icon = imageFromMemory(t.g.iconJpg.data(), t.g.iconJpg.size()); t.tried = true; budget--; }
            im = &t.icon; tint = t.tint; letter = firstLetter(t.g.name); name = &t.g.name; ln = &t.ln;
        } else {
            if (!nroIcon[i] && !nroTried[i] && budget > 0 && !nros[i].iconJpg.empty()) { nroIcon[i] = imageFromMemory(nros[i].iconJpg.data(), nros[i].iconJpg.size()); nroTried[i] = 1; budget--; }
            im = &nroIcon[i]; tint = rgb(PLACEHOLDER[i % 6]); letter = firstLetter(nros[i].name); name = &nros[i].name; ln = &nroName[i];
        }
        const std::string key = (games ? "lib" : "hb") + std::to_string(i);
        const bool focused = live && i == cur;
        const float sc = pressScale(key), w = S * sc, tx = x + (S - w) / 2, ty = y + (S - w) / 2;
        // краї зони прозоро гасять плитки, що виходять за неї (зверху під вкладки, знизу під підказки)
        const float vb = std::clamp((viewBot - ty) / (S + CAP), 0.f, 1.f), vt = std::clamp((ty + S + CAP - viewTop) / (S + CAP), 0.f, 1.f);
        const float a = a0 * vb * vb * vt * vt;
        if (a < .01f) continue;
        if (*im) image(*im, tx, ty, w, w, R_S, a);
        else { fillRound(tx, ty, w, w, R_S, withA(tint, a)); textCentered(letter, 52, Semi, tx + w / 2, ty + w / 2, withA(INK, a)); }
        if (focused && zone == ZLib) gameRing(tx, ty, w, w, R_S, a, focusKey, dt);
        drawLibName(*name, *ln, x, y + S + 24, S + 16, focused, a);
        if (live) hits.push_back({ { tx, ty, w, w }, HLib, i, games ? 0 : 1 });
    }
    resetScissor();
    if (!live) return;
    const int topRow = int(std::max(0.f, scroll - (Y0 - viewTop)) / ROWH);
    if (topRow != libFreeRow[tab]) {   // пам'ять: значки далеко від видимої частини звільняємо — лише коли сітка зрушила на інший ряд
        libFreeRow[tab] = topRow;
        const int keepFrom = (topRow - 4) * C, keepTo = (topRow + 3 + 4) * C;
        for (int i = 0; i < n; i++) {
            if (i >= keepFrom && i < keepTo) continue;
            if (games) {
                Tile& t = tiles[view[lv(i)]];
                if (t.icon && std::abs(lv(i) - gi) > 8) { freeImage(t.icon); t.icon = {}; t.tried = false; }   // і не біля фокуса головного ряду
            } else if (nroIcon[i]) { freeImage(nroIcon[i]); nroIcon[i] = {}; nroTried[i] = 0; }
        }
    }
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
        modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
        drawModal();
        char sig[64]; snprintf(sig, sizeof sig, "s%d:%d:%d:%d:%d", int(zone), si, sj, int(setInItems), mi);
        if (lastFocusSig != sig) {
            if (!lastFocusSig.empty()) { if (cfg.haptics) sys::vibrateTick(); if (zone == lastZone) snd::play(setInItems ? snd::Focus : snd::NaviFocus); }
            lastFocusSig = sig; lastZone = zone;
        }
        return;
    }
    bool paused = !onScreen() || (pw.percent <= 15 && !pw.charger);
    bg::draw(time, ground(), accent(), INK, paused);
    if (zone == ZLock) { if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f)); drawLock(); return; }
    if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f));

    // перехід між вкладками (R / L): ряд з'їжджає вліво, бібліотека виїжджає справа
    libSp.step(zone == ZLib || (zone == ZModal && beforeModal == ZLib) ? 1.f : 0.f, dt, 3.6f, .72f);
    libA = std::clamp(libSp.x, 0.f, 1.f);
    if (libA < .99f) {                                    // бібліотека відкрита повністю — ряд під шторкою не видно, не малюємо
        nvgSave(vg);
        nvgTranslate(vg, -libSp.x * 220, 0);
        nvgGlobalAlpha(vg, 1.f - libA);                   // шторки нема — ряд гасне повністю
        drawRow(dt);
        nvgRestore(vg);
    }
    drawLibrary(dt);
    drawTop();
    if (libA < .99f) {                                    // меню у верхній панелі поступається вкладкам бібліотеки
        const size_t h0 = hits.size();
        nvgSave(vg); nvgTranslate(vg, -120 * libA, 0); nvgGlobalAlpha(vg, 1 - libA);
        drawDock(dt);
        nvgRestore(vg);
        if (libA > .5f) hits.resize(h0);
    }
    drawHints();

    modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
    drawSettings(dt);
    drawModal();

    // вібрація на кожен рух вибору
    char sig[64]; snprintf(sig, sizeof sig, "%d:%d:%d:%d:%d:%d", int(zone), gi, di, mi, zone == ZLib ? (libTab == 0 ? li : 100000 + hi) : -1, zone == ZLib ? libTab : -1);
    if (lastFocusSig != sig) {
        if (!lastFocusSig.empty()) {
            if (cfg.haptics) sys::vibrateTick();
            if (zone == lastZone) snd::play(zone == ZRow || zone == ZLib ? snd::Move : zone == ZDock ? (di == DOCK_ALBUM ? snd::AlbumFocus : snd::AppletFocus) : snd::Focus);
        }
        lastFocusSig = sig; lastZone = zone;
    }
}

void App::lockPress(u64 key) {
    if (key == lockKey) lockN++;
    else { if (lockN > 0) snd::play(snd::UnlockReset); lockKey = key; lockN = 1; }
    if (cfg.haptics) sys::vibrateTick();
    // звук — як в оригіналі: свій для кожної кнопки
    snd::Id s = (key & HidNpadButton_L) ? snd::UnlockL : (key & HidNpadButton_R) ? snd::UnlockR
              : (key & HidNpadButton_ZL) ? snd::UnlockZL : (key & HidNpadButton_ZR) ? snd::UnlockZR
              : (key & HidNpadButton_StickL) ? snd::UnlockStickL : (key & HidNpadButton_StickR) ? snd::UnlockStickR
              : (key & HidNpadButton_Plus) ? snd::UnlockPlus : (key & HidNpadButton_Minus) ? snd::UnlockMinus
              : (key == (1ULL << 62)) ? snd::UnlockHome : (key == (1ULL << 63)) ? snd::UnlockTouch
              : (key & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y)) ? snd::UnlockR : snd::UnlockL;
    snd::play(s);
    if (lockN >= 3) {
        snd::play(snd::Unlock);
        snd::play(snd::MenuFromLock);
        zone = ZRow; lockN = 0; lockKey = 0;
        if (resumeAfterUnlock && sys::game::active()) giveScreenToGame();
        resumeAfterUnlock = false;
    }
}

void App::drawLock() {
    text(clockStr, 156, Semi, 60, 150, INK);
    textMid(dateStr, 24, Medium, 66, 372, INK2);
    drawStatus(1280 - EDGE, DOCK_Y, false, false);            // той самий рядок статусу, що й на головному екрані (без годинника)
    if (sys::game::active())
        for (auto& t : tiles) if (t.g.id == sys::game::id()) {
            if (t.icon) image(t.icon, 64, 600, 56, 56, 12); else fillRound(64, 600, 56, 56, 12, t.tint);
            textMid(t.g.name, 16, Medium, 136, 616, INK, Left, 420);
            textMid(T("Призупинено"), 13, Regular, 136, 640, INK2);
        }
    const std::string hint = T("Натисни будь-яку кнопку тричі");
    int hw = textWidth(hint, 16, Regular);
    float hx = 1280 - EDGE - hw;
    textMid(hint, 16, Regular, hx, 628, INK2);
    for (int i = 0; i < 3; i++) {
        float cx = hx - 16 - (2 - i) * 18;
        if (i < lockN) fillCircle(cx, 628, 5, INK); else strokeCircle(cx, 628, 5, 1.5f, INK3);
    }
}

} // namespace ui
