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
    const Color dim = rgb(C_ICON_DIM), soft = withA(INK, .55f);
    // батарея 34×20: обвідка, «носик», заливка за рівнем; зарядка — зелена заливка й блискавка
    float x = right - 34;
    const float by = cy - 10;
    strokeRound(x + 1, by + 3, 28, 14, 4, 1.6f, low ? rgb(C_BAT_LOW) : soft);
    fillRound(x + 30.2f, by + 7.5f, 2.2f, 5, 1, soft);
    const Color fill = pw.charger ? rgb(C_BAT_CHARGE) : low ? rgb(C_BAT_LOW) : INK;
    fillRound(x + 3.5f, by + 5.5f, std::max(2.f, 23.f * pw.percent / 100.f), 9, 2, fill);
    if (pw.charger) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + 17.5f, by + 2.2f); nvgLineTo(vg, x + 10.5f, by + 10.6f); nvgLineTo(vg, x + 15.2f, by + 10.6f);
        nvgLineTo(vg, x + 13.2f, by + 17.8f); nvgLineTo(vg, x + 20.6f, by + 8.9f); nvgLineTo(vg, x + 15.8f, by + 8.9f); nvgClosePath(vg);
        nvgFillColor(vg, nvgRGBA(INK.r, INK.g, INK.b, 255)); nvgFill(vg);
        nvgStrokeColor(vg, nvgRGBA(0, 0, 0, 255)); nvgStrokeWidth(vg, 1.2f); nvgLineJoin(vg, NVG_ROUND); nvgStroke(vg);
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
        const float fx = wx + 12, fy = cy - 10 + 17;
        nvgLineCap(vg, NVG_ROUND);
        for (int k = 1; k <= 3; k++) {
            const Color c = conn && nt.bars >= k ? INK : dim;
            nvgBeginPath(vg);
            nvgArc(vg, fx, fy, 4.6f * k + 1.4f, -3 * NVG_PI / 4, -NVG_PI / 4, NVG_CW);
            nvgStrokeWidth(vg, 2.6f); nvgStrokeColor(vg, nvgRGBA(c.r, c.g, c.b, c.a)); nvgStroke(vg);
        }
        nvgLineCap(vg, NVG_BUTT);
        fillCircle(fx, fy, 1.9f, conn ? INK : dim);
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
    else { fillCircle(acx, acy, ar, RAISE2); textCentered(firstLetter(uname), 17, Semi, acx, acy, INK); }
    if (zone == ZTop) {
        const float fr = ar + RING + 4 + FOCUS_W;
        shimmerStroke(1.f, acx - fr, acy - fr, 2 * fr, 2 * fr, [&] { nvgCircle(vg, acx, acy, fr - FOCUS_W / 2); });
    }
    hits.push_back({ { acx - AV / 2 - 8, acy - AV / 2 - 8, AV + 16, AV + 16 }, HAvatar, 0, 0 });



    // праворуч: годинник, Wi-Fi, відсоток, батарея (drawStatus — той самий рядок і на екрані блокування); далі док і контролери
    float x = drawStatus(1280 - EDGE, DOCK_Y, true, true);
    const float cy = DOCK_Y;
    if (pw.docked) {                                                               // режим дока: значок телевізора
        x -= 22;
        float tx = x - 24, ty = cy - 9;
        strokeRound(tx, ty, 24, 15, 3, 1.6f, INK2);
        line(tx + 7, ty + 19, tx + 17, ty + 19, 1.6f, INK2);
        x -= 24;
    }
    x -= 20;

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
    // над рядом: завантаження чи пошук, інакше — назва гри у фокусі (як на Switch 2; на самій плитці назви немає)
    std::string shelf = loading ? T("Завантаження ігор…") : !query.empty() ? i18n::fmt("Результати для «%s» · B, щоб скинути", query.c_str()) : std::string();
    if (!shelf.empty() || n == 0) text(shelf, 14, Medium, EDGE, BOTTOM - BIGS - 34, INK2);
    if (n == 0) {
        if (!loading) {
            strokeRound(EDGE, BOTTOM - SMALL, 520, SMALL, R_S, 1, LINE2);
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
        t.sp.step(i == gi ? 1.f : 0.f, dt, 4.2f, .74f);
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
        nameA = approach(nameA, 1.f, dt, 12);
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
            icon(item == 4 && kefir ? icons::Kefir : DOCK_ICON[item], cx, cy, 24 * r / DOCK_R, mix(withA(INK, .85f), INK, dockFoc[i]));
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
    case ZLib: h = { { "L", T("Головна") }, { "A", isActive(lv(li)) ? T("Продовжити") : T("Запустити") } }; break;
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

// ---------- панель керування (згори, як на телефоні) ----------
// Панель керування одна — onyxoverlay (і в меню, і в грі).
void App::openQS() { sys::showOverlay(); }

// Бібліотека (як у SteamOS): сітка всіх ігор по 6 у ряд, одна рамка фокуса їде на пружині, сітка прокручується.
void App::drawLibrary(float dt) {
    if (libA < .01f) return;
    const int n = int(view.size());
    constexpr int C = 6;
    const float S = 168, G = 24, X0 = (1280 - (C * S + (C - 1) * G)) / 2, Y0 = 120, ROWH = S + G;
    fillRect(0, 0, 1280, 720, rgb(0x0b0e12, Uint8(238 * libA)));
    hits.push_back({ { 0, 96, 1280, 600 }, HBlock, 0, 0 });
    if (n == 0) return;
    li = std::clamp(li, 0, n - 1);
    const int rows = (n + C - 1) / C, fr = li / C;
    const float viewTop = Y0, viewBot = 720 - 96;
    const float maxScroll = std::max(0.f, Y0 + rows * ROWH - G - viewBot);
    if (drag != DLib) {                                           // кнопками — тримати фокус у видимій зоні
        float top = Y0 + fr * ROWH - libScroll, want = libScroll;
        if (top < viewTop) want -= viewTop - top;
        if (top + S > viewBot) want += top + S - viewBot;
        libScroll = approach(libScroll, std::clamp(want, 0.f, maxScroll), dt, 10);
    }
    libScroll = std::clamp(libScroll, 0.f, maxScroll);
    const float off = 0;                                          // вертикального зсуву немає: виїжджає збоку
    nvgSave(vg); nvgTranslate(vg, (1 - libSp.x) * 220, 0);        // як вкладка: виїжджає справа
    scissor(0, 96, 1280, 720 - 96 - 70);
    int budget = 4;
    for (int i = 0; i < n; i++) {
        float x = X0 + (i % C) * (S + G), y = Y0 + (i / C) * ROWH - libScroll + off;
        if (y + S < 80 || y > 720) continue;
        Tile& t = tiles[view[lv(i)]];
        if (!t.icon && !t.tried && budget > 0 && !t.g.iconJpg.empty()) { t.icon = imageFromMemory(t.g.iconJpg.data(), t.g.iconJpg.size()); t.tried = true; budget--; }
        const float ps = pressScale("lib" + std::to_string(i)), w = S * ps, tx = x + (S - w) / 2, ty = y + (S - w) / 2;
        if (t.icon) image(t.icon, tx, ty, w, w, R_S, libA);
        else { fillRound(tx, ty, w, w, 10, withA(t.tint, libA)); textCentered(firstLetter(t.g.name), 52, Semi, tx + w / 2, ty + w / 2, withA(INK, libA)); }
        hits.push_back({ { tx, ty, w, w }, HLib, i, 0 });
    }
    {   // рамка фокуса кольору акценту
        const float x = X0 + (li % C) * (S + G), y = Y0 + fr * ROWH - libScroll + off;
        const float rt[4] = { x - 6, y - 6, S + 12, S + 12 };
        if (!libRingInit) { for (int q = 0; q < 4; q++) libRing[q] = { rt[q], 0 }; libRingInit = true; }
        for (int q = 0; q < 4; q++) libRing[q].step(rt[q], dt, 4.5f, .78f);
        if (zone == ZLib) gameRing(rt[0] + 6, rt[1] + 6, rt[2] - 12, rt[3] - 12, R_S, libA, 100000 + li, dt);
    }
    resetScissor();
    // назва й час гри у фокусі — унизу ліворуч, над підказками
    const auto& g = tiles[view[lv(li)]].g;
    textMid(g.name, 20, Medium, EDGE, 720 - 62, withA(INK, libA), Left, 560);
    if (g.playMinutes) textMid(i18n::fmt("Награно %s", fmtPlay(g.playMinutes).c_str()), 14, Regular, EDGE, 720 - 36, withA(INK2, libA), Left, 560);
    nvgRestore(vg);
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
    nvgSave(vg);
    nvgTranslate(vg, -libSp.x * 220, 0);
    nvgGlobalAlpha(vg, 1.f - .8f * libA);
    drawRow(dt);
    nvgRestore(vg);
    drawLibrary(dt);
    drawTop();
    drawDock(dt);
    drawHints();

    modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
    drawSettings(dt);
    drawModal();

    // вібрація на кожен рух вибору
    char sig[64]; snprintf(sig, sizeof sig, "%d:%d:%d:%d:%d", int(zone), gi, di, mi, zone == ZLib ? li : -1);   // li — бібліотека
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
