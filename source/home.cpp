// Малювання головного екрана: верхній рядок, ряд ігор, меню-значки, підказки, бібліотека, блокування.
#include "app.hpp"
#include "icons.hpp"
#include "covers.hpp"
#include "lock_card.hpp"
#include "lock_bg.hpp"
#include "ports.hpp"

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
    const float acx = EDGE + AV / 2, acy = TOP_Y;
    const std::string uname = curUser >= 0 ? users[curUser].name : T("Гравець");
    const float ps = pressScale("top"), ar = AV / 2 * ps;
    fillCircle(acx, acy, ar + RING, rgb(0x000000, 110));                    // обводка — той самий прозорий чорний, що й капсула доку
    if (curUser >= 0 && avatars[curUser]) image(avatars[curUser], acx - ar, acy - ar, 2 * ar, 2 * ar, ar);
    else { fillCircle(acx, acy, ar, rgb(C_ROW_HI)); textCentered(firstLetter(uname), 17, Semi, acx, acy, INK); }
    if (zone == ZTop && !(topPill && sys::game::active())) {
        const float fr = ar + RING + 4 + FOCUS_W;
        shimmerStroke(1.f, acx - fr, acy - fr, 2 * fr, 2 * fr, [&] { nvgCircle(vg, acx, acy, fr - FOCUS_W / 2); });
    }
    hits.push_back({ { acx - AV / 2 - 8, acy - AV / 2 - 8, AV + 16, AV + 16 }, HAvatar, 0, 0 });
    drawPlaying(acx + AV / 2 + RING + 12, acy);

    // праворуч: годинник, Wi-Fi, відсоток, батарея (індикатор контролерів винесено вниз вліво, як на Switch 2)
    drawStatus(1280 - EDGE, TOP_Y, true, true);
}

void App::drawRow(float dt) {
    const int n = rowN;                                      // форвардер Kefir — у доці, не в ряду
    // над рядом: завантаження чи пошук, інакше — назва гри у фокусі (як на Switch 2; на самій плитці назви немає)
    std::string shelf = loading ? T("Завантаження ігор…") : !query.empty() ? i18n::fmt("Результати для «%s» · B, щоб скинути", query.c_str()) : std::string();
    const float rb = rowBottom();                            // нижній край ряду (док угорі — ряд нижче)
    if (!shelf.empty() || n == 0) text(shelf, 14, Medium, EDGE, rb - BIGS - 34, INK2);
    if (n == 0) {                                            // нічого на головній — ні тексту, ні рамок: лише фон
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
    rowFoc.resize(n);
    float x = EDGE - vs;
    for (int i = 0; i < n; i++) {
        Tile& t = tiles[view[i]];
        t.sp.step(i == gi && zone == ZRow ? 1.f : 0.f, dt, 4.2f, .74f);   // збільшена лише, поки фокус у ряду ігор
        rowFoc[i] = std::clamp(t.sp.x, -.1f, 1.15f);
        float w = SMALL + (BIGS - SMALL) * rowFoc[i];
        tileRects[i] = { x, rb - w, w, w };
        x += w + GAP;
    }
    ringA = approach(ringA, zone == ZRow ? 1.f : 0.f, dt, 20);

    auto drawTile = [&](int i) {
        Tile& t = tiles[view[i]];
        Rect r = tileRects[i];
        if (r.x > 1280 + 40 || r.x + r.w < -40) return;
        const float ps = pressScale("tile", i), k = std::clamp(rowFoc[i], 0.f, 1.f);
        float w = r.w * ps, h = r.h * ps, tx = r.x + (r.w - w) / 2, ty = r.y + (r.h - h);
        const float rad = R_S;
        wantCover(t);
        if (k > .01f) {                                       // плитка «піднімається»: м'яка тінь під нею
            NVGpaint sh = nvgBoxGradient(vg, tx, ty + 14 * k, w, h, rad, 30, nvgRGBA(0, 0, 0, Uint8(170 * k)), nvgRGBA(0, 0, 0, 0));
            nvgBeginPath(vg); nvgRect(vg, tx - 40, ty - 20, w + 80, h + 80); nvgFillPaint(vg, sh); nvgFill(vg);
        }
        if (t.icon) image(t.icon, tx, ty, w, h, rad);
        else {
            fillRound(tx, ty, w, h, rad, t.tint);
            textCentered(firstLetter(t.g.name), int(56 * w / SMALL), Semi, tx + w / 2, ty + h / 2, withA(INK, .9f));
        }
        if (t.g.onCard) {
            fillRound(tx+6, ty+6, 26, 26, 7, rgb(0x121212, 210));
            icon(icons::Card, tx+19, ty+19, 19, INK);
        }
        hits.push_back({ { tx, ty, w, h }, HTile, i, 0 });
    };
    for (int i = 0; i < n; i++) if (i != gi) drawTile(i);
    drawTile(gi);                                             // вибрана — поверх сусідів
    for (int i = 0; i < n; i++) {                              // сусіди за краєм екрана — наперед, щоб при гортанні вже були
        const Rect& r = tileRects[i];
        if ((r.x > 1280 && r.x < 1280 + 5 * STEP) || (r.x + r.w < 0 && r.x + r.w > -3 * STEP)) wantCover(tiles[view[i]]);
    }

    // рамка фокуса — як в оригінальному меню (див. gameRing)
    {
        Rect r = tileRects[gi];
        const float ps = pressScale("tile", gi);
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
        text(name, 22, Medium, cx - tw / 2, rb - BIGS - 42 + (1 - nameA) * 4, withA(INK, nameA), Left, int(maxW));
    }
}

void App::drawDock(float dt) {
    // Док-капсула під картками по центру (як на Switch 2), збільшена для зручного натискання пальцем.
    // Згори (налаштування «Положення панелі») — менша, по центру верхнього рядка.
    const DockGeom& G = dockG();
    const bool inDock = zone == ZDock;
    const int dn = dockN();
    auto cxOf = [dn, &G](int i) { return 640 + (i - (dn - 1) / 2.f) * G.step; };
    // Як у стоковому HOME: рамка не їде між значками, а «вистрибує» на новому — з'являється більшою
    // й пружинисто сідає з перельотом, потім рівно дихає. Значок у фокусі ледь росте, натискання — стискає з відскоком.
    dockRingA = approach(dockRingA, inDock ? 1.f : 0.f, dt, 18);
    if (inDock && di != dockLastDi) { dockPop = { 1.28f, 0.f }; dockLastDi = di; dockIconT[di] = 0; }
    for (int i = 0; i < 8; i++) dockIconT[i] += dt;
    if (!inDock) dockLastDi = -1;
    dockPop.step(1.f, dt, 6.f, .42f);
    const float pad = G.pad, x0 = cxOf(0) - G.r - pad, x1 = cxOf(dn - 1) + G.r + pad, h = 2 * (G.r + pad);
    fillRound(x0, G.y - h / 2, x1 - x0, h, h / 2, rgb(0x000000, 110));   // напівпрозора темна капсула без канта
    for (int i = 0; i < dn; i++) {
        const float cx = cxOf(i), cy = G.y;
        const bool f = inDock && di == i;
        dockSp[i].step(f ? 1.06f : 1.f, dt, 6.5f, .4f);
        const float r = G.r * dockSp[i].x * pressScale("dock", i);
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
            icon(item == 4 && kefir ? icons::Kefir : DOCK[item].icon, cx, cy, G.icon * r / G.r, mix(withA(INK, .86f), INK, dockFoc[i]));
            nvgRestore(vg);
        }
        hits.push_back({ { cx - G.step / 2, cy - h / 2, G.step, h }, HDock, i, 0 });
    }
    if (dockRingA > .01f) {
        const float r = (G.r * dockSp[di].x * pressScale("dock", di) + G.pad * .6f) * dockPop.x;
        const float ccx = cxOf(di);
        shimmerStroke(dockRingA, ccx - r, G.y - r, 2 * r, 2 * r, [&] { nvgCircle(vg, ccx, G.y, r - FOCUS_W / 2); });   // перелив, як у рамки плиток
    }
    dockLabelA = approach(dockLabelA, inDock ? 1.f : 0.f, dt, 14);
    if (dockLabelA > .01f)
        textMid(dockAt(di) == 4 && kefir ? std::string("Kefir Hub") : T(DOCK[dockAt(di)].name), 15, Medium, cxOf(di), G.y + G.r + 25 + (1 - dockLabelA) * 6, withA(INK, dockLabelA), Center);
}

void App::drawHints() {
    struct Hint { const char* k; const char* l; };
    Hint h[6]; int hn = 0;
    auto add = [&](const char* k, const char* l) { if (hn < 6) h[hn++] = { k, l }; };
    switch (zone) {
    case ZRow:
        if (!query.empty()) add("B", T("Скинути пошук"));
        add("R", T("Бібліотека"));
        if (gi < rowN && !tiles[view[gi]].g.onCard && tiles[view[gi]].nro.empty() && !isKefirForwarder(tiles[view[gi]].g) && tiles[view[gi]].g.id != sys::kAppSlotId) add("+", T("Видалити"));
        if (sys::game::active() && isActive(gi)) add("X", tiles[view[gi]].nro.empty() ? T("Закрити гру") : T("Закрити"));
        add("A", isActive(gi) ? T("Продовжити") : T("Запустити"));
        break;
    case ZDock:
        add("B", T("Назад"));
        if (dockAt(di) == 4 && kefirRunning()) { add("X", T("Закрити")); add("A", T("Продовжити")); }
        else add("A", T("Відкрити"));
        break;
    case ZTop:
        add("B", T("Назад"));
        if (topPill && sys::game::active()) { add("X", T("Закрити")); add("A", T("Продовжити")); }
        else add("A", T("Змінити профіль"));
        break;
    case ZModal: add("B", T("Назад")); add("A", "OK"); break;
    case ZSet:
        if (!setInItems) { add("B", T("Назад")); add("A", T("Вибрати")); }
        else {
            SetKind kd = sets[si].items[sj].kind;
            add("B", T("Назад"));
            if (kd == SChoice) add("← →", T("Змінити"));
            else if (kd != SInfo && kd != SVersion) add("A", kd == SToggle ? T("Змінити") : "OK");
        }
        break;
    case ZLib:
        add("−",T("Колекції"));
        if (libraryCount()) {
            if (libTab != 1) add("Y", T("Сортування"));
            const bool active = libraryActive();
            add("+", T("Опції"));
            if (active) add("X",T("Закрити"));
            add("A", active ? T("Продовжити") : homebrewSelected() ? T("Відкрити") : T("Запустити"));
        } else if (libTab >= 2) add("A",T("Змінити склад"));
        break;
    case ZLock: break;
    case ZBg:
        add("B", T("Назад"));
        if (bgAlbum) { if (!albumShots.empty()) add("A", T("Зробити фоном")); }
        else {
            if (bgSel > 0 && bgSel - 1 < int(bgs.size()) && !bgs[bgSel - 1].path.empty()) add("X", T("Видалити"));
            add("A", bgSel == 0 ? T("Відкрити") : T("Вибрати"));
        }
        break;
    }
    const float cy = 720 - 32, gy = cy - 13;

    // Зліва внизу (як на Switch 2): індикатор активних контролерів (портатив, пара Joy-Con, геймпад або 1 Joy-Con)
    if (zone != ZLock && zone != ZSet && !bgOpen && setA < .5f) {
        const NVGcolor inkC = nvgRGBA(INK.r, INK.g, INK.b, INK.a);
        const NVGcolor okC = nvgRGBA(0x5c, 0xcf, 0x5a, 255), lowC = nvgRGBA(0xe5, 0x53, 0x4b, 255);
        const NVGcolor dimC = nvgRGBA(INK3.r, INK3.g, INK3.b, Uint8(INK3.a * .42f));
        auto bars = [&](int bat, auto rectFn) {                   // згруповані виклики: щонайбільше 2 nvgFill замість 4
            bat = std::clamp(bat, 0, 4);
            if (bat > 0) {
                nvgBeginPath(vg);
                for (int i = 0; i < bat; i++) rectFn(i);
                nvgFillColor(vg, bat <= 1 ? lowC : okC); nvgFill(vg);
            }
            if (bat < 4) {
                nvgBeginPath(vg);
                for (int i = bat; i < 4; i++) rectFn(i);
                nvgFillColor(vg, dimC); nvgFill(vg);
            }
        };
        auto hBars = [&](float x0, float y0, int bat, float bw = 5.8f, float gap = 2.4f) {
            bars(bat, [&](int i) { nvgRoundedRect(vg, x0 + i * (bw + gap), y0, bw, 3.6f, 1.2f); });
        };
        auto vBars = [&](float x0, float yBot, int bat) {
            bars(bat, [&](int i) { nvgRoundedRect(vg, x0, yBot - (i + 1) * 5.8f + 1.4f, 4.2f, 4.0f, 1.2f); });
        };
        if (pads.pro) {                                           // геймпад / Pro Controller з ручками + 4 поділки зверху
            const float gx = EDGE + 2, gy0 = cy - 7;
            hBars(gx + 3, gy0 - 10, pads.proBat, 6.f, 2.5f);
            nvgBeginPath(vg);
            nvgMoveTo(vg, gx + 9, gy0);
            nvgLineTo(vg, gx + 27, gy0);
            nvgQuadTo(vg, gx + 33, gy0, gx + 34.5f, gy0 + 6);
            nvgLineTo(vg, gx + 36, gy0 + 15);
            nvgQuadTo(vg, gx + 36.5f, gy0 + 20, gx + 32, gy0 + 20);
            nvgQuadTo(vg, gx + 29, gy0 + 20, gx + 26.5f, gy0 + 14.5f);
            nvgLineTo(vg, gx + 24, gy0 + 13.5f);
            nvgLineTo(vg, gx + 12, gy0 + 13.5f);
            nvgLineTo(vg, gx + 9.5f, gy0 + 14.5f);
            nvgQuadTo(vg, gx + 7, gy0 + 20, gx + 4, gy0 + 20);
            nvgQuadTo(vg, gx - 0.5f, gy0 + 20, gx, gy0 + 15);
            nvgLineTo(vg, gx + 1.5f, gy0 + 6);
            nvgQuadTo(vg, gx + 3, gy0, gx + 9, gy0);
            nvgClosePath(vg);
            nvgCircle(vg, gx + 11, gy0 + 6.5f, 2.2f); nvgPathWinding(vg, NVG_HOLE);
            nvgCircle(vg, gx + 25, gy0 + 7.5f, 2.0f); nvgPathWinding(vg, NVG_HOLE);
            nvgFillColor(vg, inkC); nvgFill(vg);
            hits.push_back({ { EDGE - 8, cy - 24, 56, 48 }, HTopIcon, 3, 0 });
        } else if (pads.left && pads.right) {                     // пара знятих Joy-Con L + R — обидві половинки за один nvgFill
            const float topY = cy - 12, H0 = 24, W0 = 11.5f, t = 2.2f, R = 5.8f, lx = EDGE + 8, rx = lx + W0 + 4.5f;
            vBars(EDGE, topY + H0, pads.leftBat);
            nvgBeginPath(vg);
            nvgRoundedRectVarying(vg, lx, topY, W0, H0, R, 1.2f, 1.2f, R);
            nvgRoundedRectVarying(vg, lx + t, topY + t, W0 - 2 * t, H0 - 2 * t, R - t, 0, 0, R - t); nvgPathWinding(vg, NVG_HOLE);
            nvgCircle(vg, lx + W0 * .5f, topY + 7.6f, 2.0f); nvgPathWinding(vg, NVG_SOLID);
            nvgRoundedRectVarying(vg, rx, topY, W0, H0, 1.2f, R, R, 1.2f);
            nvgCircle(vg, rx + W0 * .5f, topY + 15.2f, 2.15f); nvgPathWinding(vg, NVG_HOLE);
            nvgFillColor(vg, inkC); nvgFill(vg);
            vBars(rx + W0 + 3.8f, topY + H0, pads.rightBat);
            hits.push_back({ { EDGE - 8, cy - 24, 62, 48 }, HTopIcon, 3, 0 });
        } else if (pads.left || pads.right) {                     // один горизонтальний Joy-Con — весь силует за один nvgFill
            const float sx = EDGE + 2, sy = cy - 5, W0 = 32, H0 = 15, t = 2.2f;
            hBars(sx + 1, sy - 10, pads.left ? pads.leftBat : pads.rightBat, 5.8f, 2.4f);
            nvgBeginPath(vg);
            nvgRoundedRectVarying(vg, sx, sy, W0, H0, 1.5f, 1.5f, 7.5f, 7.5f);
            nvgRoundedRectVarying(vg, sx + t, sy + t, W0 - 2 * t, H0 - 2 * t, 0, 0, 5.3f, 5.3f); nvgPathWinding(vg, NVG_HOLE);
            nvgCircle(vg, sx + 9.5f, sy + 7.5f, 2.1f); nvgPathWinding(vg, NVG_SOLID);
            nvgCircle(vg, sx + 22.5f, sy + 7.5f, 1.6f); nvgPathWinding(vg, NVG_SOLID);
            nvgFillColor(vg, inkC); nvgFill(vg);
            hits.push_back({ { EDGE - 8, cy - 24, 52, 48 }, HTopIcon, 3, 0 });
        } else {                                                  // портатив: увесь корпус Switch зі стіками й екраном за один nvgFill
            const float hx = EDGE, topY = cy - 12, H0 = 24, W0 = 52, jw = 11.5f, t = 2.2f, R = 6.2f;
            nvgBeginPath(vg);
            nvgRoundedRect(vg, hx, topY, W0, H0, R);
            nvgRoundedRectVarying(vg, hx + t, topY + t, jw - 1.5f * t, H0 - 2 * t, R - t, 0, 0, R - t); nvgPathWinding(vg, NVG_HOLE);
            nvgCircle(vg, hx + jw * .5f + .3f, topY + 7.6f, 2.0f); nvgPathWinding(vg, NVG_SOLID);
            nvgRoundedRect(vg, hx + jw + .5f * t, topY + t, W0 - 2 * jw - .5f * t, H0 - 2 * t, 1.f); nvgPathWinding(vg, NVG_HOLE);
            nvgCircle(vg, hx + W0 - jw * .5f, topY + 15.2f, 2.15f); nvgPathWinding(vg, NVG_HOLE);
            nvgFillColor(vg, inkC); nvgFill(vg);
            hits.push_back({ { EDGE - 8, cy - 24, 68, 48 }, HTopIcon, 3, 0 });
        }
    }
    float x = 1280 - EDGE;
    hintHits.clear();
    for (int i = hn - 1; i >= 0; i--) {
        int lw = textWidth(h[i].l, 15, Medium);
        std::string ks(h[i].k);
        float kw; float dummy = 0; keyGlyph(ks, dummy, 0, true, kw);
        float right = x;
        x -= lw;
        textMid(h[i].l, 15, Medium, x, cy, INK);
        x -= 10 + kw;
        float kx = x; keyGlyph(ks, kx, gy, false, kw);
        // підказка — це й кнопка: торкання спрацьовує як натискання показаної клавіші
        u64 btn = ks == "A" ? HidNpadButton_A : ks == "B" ? HidNpadButton_B : ks == "X" ? HidNpadButton_X : ks == "Y" ? HidNpadButton_Y
                : ks == "+" ? HidNpadButton_Plus : ks == "−" ? HidNpadButton_Minus : ks == "L R" ? HidNpadButton_R : ks == "R" ? HidNpadButton_R : ks == "L" ? HidNpadButton_L
                : ks == "← →" ? HidNpadButton_Right : 0;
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

    {
        constexpr float height = 46, gap = 5;
        constexpr float lx = 140, rx = 956, bw = 36, bh = 25, pad = 16;
        constexpr float strip = rx - lx - bw - 2*pad;
        const float y = TOP_Y - height/2;
        std::vector<float> pos, widths;
        float total = 0;
        for (int t=0; t<tabCount(); ++t) {
            pos.push_back(total);
            widths.push_back(std::min(248.f,44.f+textWidth(tabName(t),18,Semi)));
            total += widths.back()+gap;
        }
        total -= gap;
        const float width = std::min(strip,total), left = lx+bw+pad+(strip-width)/2;
        const float target = std::clamp(pos[libTab]+widths[libTab]/2-width/2,0.f,total-width);
        tabOffset = std::clamp(approach(tabOffset,target,dt,12),0.f,total-width);
        libTabSp.step(float(libTab),dt,5.f,.85f);
        const float f = std::clamp(libTabSp.x,0.f,float(tabCount()-1));
        const int i = int(f), j = std::min(i+1,tabCount()-1);
        const float x = left-tabOffset;
        scissor(left,y-6,width,height+12);
        fillRound(x+pos[i]+(pos[j]-pos[i])*(f-i),y,widths[i]+(widths[j]-widths[i])*(f-i),
                  height,height/2,rgb(0x000000,Uint8(110*libA)));
        for (int t=0; t<tabCount(); ++t) {
            const float l = std::max(left,x+pos[t]), r = std::min(left+width,x+pos[t]+widths[t]);
            if (l>=r) continue;
            const float on = 1-std::min(1.f,std::fabs(f-t));
            textMid(tabName(t),18,Semi,x+pos[t]+widths[t]/2,TOP_Y,withA(mix(INK3,INK,on),libA),Center,int(widths[t]-32));
            hits.push_back({{l,y-6,r-l,height+12},HLibTab,t,0});
        }
        resetScissor();
        auto bumper = [&](float bx, const char* label, int dest) {
            const bool enabled = dest < tabCount(); // L from All games returns home
            nvgSave(vg);
            nvgGlobalAlpha(vg,libA * (enabled ? 1.f : .28f));
            nvgBeginPath(vg);
            nvgRoundedRectVarying(vg,bx,TOP_Y-bh/2,bw,bh,6,6,10,10);
            nvgFillColor(vg,nvgRGBA(255,255,255,222));
            nvgFill(vg);
            textCentered(label,16,Semi,bx+bw/2,TOP_Y,rgb(0x161b21));
            nvgRestore(vg);
            if (enabled) hits.push_back({{bx-6,y,bw+12,height},HLibTab,dest,0});
        };
        bumper(lx,"L",libTab-1);
        bumper(rx,"R",libTab+1);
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
    constexpr int C = LibraryScroll::columns;
    constexpr float S = 168, G = 24, Y0 = LibraryScroll::first, ROWH = LibraryScroll::row, CAP = ROWH - S;
    const float X0 = (1280 - (C * S + (C - 1) * G)) / 2 + dx;
    constexpr float viewTop = LibraryScroll::top, viewBot = LibraryScroll::bottom;
    const float a0 = libA * alpha;
    if (a0 < .01f) return;
    const int n = countFor(tab);
    int& cur = cursorFor(tab);
    float& scroll = live ? libScroll : libScrollTab[tab];
    if (n == 0) {
        if (tab >= 2) {
            textCentered(T("Додати ігри та Homebrew"),18,Medium,640+dx,360,withA(INK2,a0));
            if (live) hits.push_back({{480,325,320,70},HLib,-1,0});
        } else if (tab == 1 && nrosLoaded) textCentered(T("Немає .nro"), 18, Medium, 640 + dx, 360, withA(INK3, a0));
        return;
    }
    cur = std::clamp(cur, 0, n - 1);
    const int fr = cur / C;
    const LibraryScroll bar(n);
    if (live && !draggingLibrary()) {                            // кнопками — тримати фокус у видимій зоні
        float top = Y0 + fr * ROWH - scroll, want = scroll;
        if (top - 12 < viewTop) want = fr == 0 ? 0.f : want - (viewTop - (top - 12));
        if (top + ROWH + 10 > viewBot)
            want = fr == (n - 1) / C ? bar.limit : want + top + ROWH + 10 - viewBot;
        want = std::clamp(want, 0.f, bar.limit);
        if (std::fabs(want - scroll) > 1.f) libBarTime = 1.15f;
        scroll = approach(scroll, want, dt, 10);
    }
    scroll = std::clamp(scroll, 0.f, bar.limit);
    const int focusKey = tab * 100000 + cur;
    if (live && focusKey != libGrowFor) { libGrowFor = focusKey; libMarq = 0; }   // біжучий рядок назви — з початку
    if (live) libMarq += dt;
    scissor(0, viewTop - 14, 1280, viewBot - viewTop + 14);
    for (int pos = 0; pos < n; pos++) {
        const float x = X0 + (pos % C) * (S + G), y = Y0 + (pos / C) * ROWH - scroll;
        if (y + S + CAP < viewTop - 20 || y > viewBot) continue;
        const auto [hb,i] = cardAt(tab,pos);
        const bool games = !hb;
        Image* im; Color tint; std::string letter; const std::string* name; LibName* ln;
        if (games) {
            Tile& t = tiles[view[lv(i)]];
            wantCover(t);
            im = &t.icon; tint = t.tint; letter = firstLetter(t.g.name); name = &t.g.name; ln = &t.ln;
        } else {
            wantNroCover(i);
            im = &nroIcon[i]; tint = rgb(PLACEHOLDER[i % 6]); letter = firstLetter(nros[i].name); name = &nros[i].name; ln = &nroName[i];
        }
        const std::string key = (games ? "lib" : "hb") + std::to_string(i);
        const bool focused = live && pos == cur;
        const float sc = pressScale(key), w = S * sc, tx = x + (S - w) / 2, ty = y + (S - w) / 2;
        // краї зони прозоро гасять плитки, що виходять за неї (зверху під вкладки, знизу під підказки)
        const float vb = std::clamp((viewBot - ty) / (S + CAP), 0.f, 1.f), vt = std::clamp((ty + S + CAP - viewTop) / (S + CAP), 0.f, 1.f);
        const float a = a0 * vb * vb * vt * vt;
        if (a < .01f) continue;
        if (*im) image(*im, tx, ty, w, w, R_S, a);
        else { fillRound(tx, ty, w, w, R_S, withA(tint, a)); textCentered(letter, 52, Semi, tx + w / 2, ty + w / 2, withA(INK, a)); }
        if (!games && activeNro(nros[i].path)) {
            fillCircle(tx+w-17, ty+17, 9, withA(rgb(0x101010),a*.9f));
            fillCircle(tx+w-17, ty+17, 5, withA(rgb(0x65e49b),a));
        }
        if (games && tiles[view[lv(i)]].g.onCard) {
            fillRound(tx+6, ty+6, 26, 26, 7, withA(rgb(0x121212), a*.82f));
            icon(icons::Card, tx+19, ty+19, 19, withA(INK,a));
        }
        if (focused && zone == ZLib) gameRing(tx, ty, w, w, R_S, a, focusKey, dt);
        drawLibName(*name, *ln, x, y + S + 24, S + 16, focused, a);
        if (live) hits.push_back({ { tx, ty, w, w }, HLib, pos, games ? 0 : 1 });
    }
    resetScissor();
    if (!live) return;
    libBarTime = std::max(0.f, libBarTime - dt);
    const bool held = drag == DLibBar;
    const bool show = bar.limit > 0 && zone == ZLib && (held || libBarTime > 0);
    libBarAlpha = approach(libBarAlpha, show ? 1.f : 0.f, dt, show ? 24.f : 6.f);
    if (bar.limit > 0 && libBarAlpha > .01f) {
        const float opacity = libBarAlpha * a0, w = held ? 9.f : 5.f;
        fillRound(bar.x - 2, viewTop, 4, bar.track, 2, withA(INK, opacity * .13f));
        fillRound(bar.x - w / 2, bar.thumbY(scroll), w, bar.thumb, w / 2,
                  withA(INK, opacity * (held ? .95f : .65f)));
    }
    const int row0 = int(std::max(0.f, scroll - (Y0 - viewTop)) / ROWH);
    auto ahead = [&](int row) {                               // рядки поруч із видимими — наперед
        for (int pos = std::max(0, row * C); pos < std::min(n, (row + 1) * C); pos++) {
            const auto [hb,i] = cardAt(tab,pos);
            if (hb) wantNroCover(i); else wantCover(tiles[view[lv(i)]]);
        }
    };
    for (int r : { row0 + 3, row0 - 1, row0 + 4, row0 - 2 }) ahead(r);
}

void App::wantCover(Tile& t) {
    t.seen = frameNo;
    if (!t.icon && !t.tried && !t.g.iconJpg.empty()) t.tried = covers::request(t.g.id, t.g.iconJpg);
}

void App::wantNroCover(int i) {
    nroSeen[i] = frameNo;
    if (!nroIcon[i] && !nroTried[i] && !nros[i].iconJpg.empty()) nroTried[i] = covers::request(nroKey(nros[i].path), nros[i].iconJpg);
}

// Перед запуском гри чи поверненням у неї: заслінка переходу й екран блокування мають бути в нинішньому фоні.
// Лише коли він інший, ніж у файлі. Кадр малюється, але не показується.
void App::writeLockBg() {
    if (bgs.empty()) return;
    const Color ac = accent();
    const bool tinted = bgs[bgIndex].kind == bg::Waves || bgs[bgIndex].kind == bg::Fog;   // решта фонів від акценту не залежить
    // kBgLook — версія того, як малюються фони: змінилась (як з переходом на deko3d) — збережений кадр перемальовується
    constexpr int kBgLook = 2;
    char sig[96];
    snprintf(sig, sizeof sig, "%d|%zx|%d|%02x%02x%02x|%016llX", kBgLook, std::hash<std::string>{}(bgs[bgIndex].id), cfg.dim, tinted ? ac.r : 0, tinted ? ac.g : 0, tinted ? ac.b : 0,
             (unsigned long long)(bgs[bgIndex].kind == bg::Cover ? bgCoverFor : 0));
    if (lockbg::isFor(sig)) return;
    std::vector<uint8_t> px;
    hideUnderlay(false);
    beginHidden();
    bg::draw(time, ground(), ac, INK, false);
    if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f));
    endHidden(px);
    lockbg::write(sig, px.data());
    ports::knock(ports::MENU_BG);
}

void App::resumeGame() {
    if (resuming) return;
    writeLockBg();
    resuming = sys::game::resume();
}

void App::writeLockCard() {
    const u64 id = sys::game::id();
    if (!id) return;
    const std::string* name = nullptr; const std::vector<u8>* jpg = nullptr;
    const bool hb = id == sys::kAppSlotId && !runningNro.empty();
    if (hb) { for (auto& n : nros) if (n.path == runningNro) { name = &n.name; jpg = &n.iconJpg; } }
    else for (auto& t : tiles) if (t.g.id == id && t.nro.empty()) { name = &t.g.name; jpg = &t.g.iconJpg; }
    const u64 key = hb ? nroKey(runningNro) : 0;
    if (!name || jpg->empty() || lockcard::isFor(id, key)) return;   // список ще не завантажився або картка вже на місці
    int w = 0, h = 0; uint32_t tone = 0; std::vector<uint8_t> px;
    if (decodeCover(jpg->data(), jpg->size(), w, h, px, tone)) lockcard::write(id, key, *name, px.data(), w, h);
}

void App::pumpCovers() {
    frameNo++;
    if (gi >= 0 && gi < rowN) wantCover(tiles[view[gi]]);      // колір акценту береться з обкладинки вибраної гри — її не звільняємо
    covers::Done d;
    for (int k = 0; k < 2 && covers::pop(d); k++) {            // дві текстури за кадр: саме завантаження у відеопам'ять
        if (d.blur) {
            bgCoverAsked = false; bgCoverFor = d.key;
            if (!d.px.empty() && bg::coverWanted()) bg::setCover(imageRGBA(d.w, d.h, d.px.data(), false));
            continue;
        }
        if (d.px.empty()) continue;                           // зіпсована — лишається літера
        Image* im = nullptr;
        for (auto& t : tiles) if (t.g.id == d.key && t.tried) im = &t.icon;
        for (size_t i = 0; !im && i < nros.size(); i++) if (nroTried[i] && nroKey(nros[i].path) == d.key) im = &nroIcon[i];
        if (!im) continue;                                    // гри вже немає в списку
        freeImage(*im);
        *im = imageRGBA(d.w, d.h, d.px.data(), false);
        im->tone = d.tone;
    }
    // Фон «Обкладинка гри»: міняється, коли вибір на мить зупинився, — під час гортання нічого зайвого не розпаковуємо
    if (bg::coverReset()) bgCoverFor = 0;
    if (bg::coverWanted() && gi >= 0 && gi < rowN) {
        const Tile& t = tiles[view[gi]];
        if (t.g.id != bgCoverGame) { bgCoverGame = t.g.id; bgCoverAt = time; }
        if (t.g.id != bgCoverFor && !bgCoverAsked && time - bgCoverAt > .15f && !t.g.iconJpg.empty())
            bgCoverAsked = covers::request(t.g.id, t.g.iconJpg, true);
    }
    // Пам'ять: текстура обкладинки — 256 КБ, а ігор можуть бути сотні. Тримаємо до 96, зайві звільняємо, починаючи з давно не видимих.
    constexpr int kKeep = 96, kIdle = 120;
    if (frameNo % 30 || zone == ZModal || modalA > .01f) return;   // відкрите вікно показує ті самі текстури
    struct Old { u32 idle; Image* im; bool hb; int i; };
    std::vector<Old> old;
    int loaded = 0;
    for (int i = 0; i < int(tiles.size()); i++) if (tiles[i].icon) { loaded++; if (frameNo - tiles[i].seen > kIdle) old.push_back({ frameNo - tiles[i].seen, &tiles[i].icon, false, i }); }
    for (int i = 0; i < int(nros.size()); i++) if (nroIcon[i]) { loaded++; if (frameNo - nroSeen[i] > kIdle) old.push_back({ frameNo - nroSeen[i], &nroIcon[i], true, i }); }
    if (loaded <= kKeep) return;
    std::sort(old.begin(), old.end(), [](const Old& a, const Old& b) { return a.idle > b.idle; });
    for (auto& o : old) {
        if (loaded <= kKeep) break;
        freeImage(*o.im);
        if (o.hb) nroTried[o.i] = 0; else tiles[o.i].tried = false;
        loaded--;
    }
}

// Плавність: раз на 5 с — рядок у журнал, якщо були помітні затримки. Зі скарги «гальмує» видно, де саме й наскільки.
// ms — від кадру до кадру; p — з чого він складався. Велике wait — не встигає відеокарта (попередні кадри ще малюються),
// велике draw чи logic — процесор, велике present — вивід кадру.
void App::countFrame(float ms, FrameParts p) {
    const char* step; float stepMs;
    sys::slowestStage(step, stepMs);                          // де саме пішов час цього кадру
    if (!framesOn) return;                                    // до першого кадру — окремі заміри (startupMark); далі рахуємо все, і одразу після розблокування
    allFrames++;
    sumParts.logic += p.logic; sumParts.wait += p.wait; sumParts.draw += p.draw; sumParts.present += p.present;
    if (ms > 25) { slowFrames++; if (ms > worstFrame) { worstFrame = ms; worstParts = p; worstStep = step; worstStepMs = stepMs; } }
    // Перші 3 с після появи меню (там і розблокування) — звіт щосекунди й про кожен повільний кадр, далі — раз на 5 с
    const bool early = time - shownAt < 3;
    if (time - framesAt >= (early ? 1.f : 5.f)) reportFrames(early ? 1 : 3);
}

void App::reportFrames(int minSlow) {
    const float n = float(std::max(1, allFrames));
    if (slowFrames >= minSlow)
        sys::log("frames at %.1f s: %d slow of %d, worst %.0f ms (slowest step \"%s\" %.0f ms; logic %.1f wait %.1f draw %.1f present %.1f), avg logic %.1f wait %.1f draw %.1f present %.1f (bg %s, zone %d, games %d, homebrew %d, docked %d)",
                 time - shownAt, slowFrames, allFrames, worstFrame, worstStep, worstStepMs, worstParts.logic, worstParts.wait, worstParts.draw, worstParts.present,
                 sumParts.logic / n, sumParts.wait / n, sumParts.draw / n, sumParts.present / n,
                 bgs[bgIndex].id.c_str(), int(zone), int(tiles.size()), int(nros.size()), int(pw.docked));
    framesAt = time; slowFrames = allFrames = 0; worstFrame = 0; sumParts = worstParts = {};
}

void App::draw(float dt) {
    hits.clear();
    updateAccent(dt);
    if (drawBgScreen(dt)) return;                             // вибір фону (bg_picker.cpp)
    if (setA > .99f && (zone == ZSet || zone == ZModal)) {   // налаштування закривають усе — ні ряду, ні фону не малюємо
        // (живий фон тут малювався під непрозорим сірим фоном налаштувань — шейдер на весь екран без жодного видимого пікселя)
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
    bool paused = (pw.percent <= 15 && !pw.charger);
    bg::draw(time, ground(), accent(), INK, paused);
    if (zone == ZLock) { if (bg::dimmable()) fillRect(0, 0, 1280, 720, withA(ground(), cfg.dim / 100.f)); drawLock(dt); return; }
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
    if (libA < .99f) {                                    // док під картками від'їжджає вліво синхронно з рядом при переході в бібліотеку
        const size_t h0 = hits.size();
        nvgSave(vg); nvgTranslate(vg, -libSp.x * 220, 0); nvgGlobalAlpha(vg, 1 - libA);
        drawDock(dt);
        nvgRestore(vg);
        if (libA > .5f) hits.resize(h0);
    }
    drawHints();

    modalA = approach(modalA, zone == ZModal ? 1.f : 0.f, dt, 20);
    drawSettings(dt);
    drawModal();

    // вібрація на кожен рух вибору
    char sig[64]; snprintf(sig, sizeof sig, "%d:%d:%d:%d:%d:%d", int(zone), gi, di, mi, zone == ZLib ? cursorFor(libTab) : -1, zone == ZLib ? libTab : -1);
    if (lastFocusSig != sig) {
        if (!lastFocusSig.empty()) {
            if (cfg.haptics) sys::vibrateTick();
            if (zone == lastZone) snd::play(zone == ZRow || zone == ZLib ? snd::Move : zone == ZDock ? (di == DOCK_ALBUM ? snd::AlbumFocus : snd::AppletFocus) : snd::Focus);
        }
        lastFocusSig = sig; lastZone = zone;
    }
}

// Запущена гра — пігулка біля аватара: кругла обкладинка й «Грає»; та сама прозора чорна підкладка, що в обводки аватара.
void App::drawPlaying(float x, float cy) {
    if (!sys::game::active()) return;
    const Image* cover = nullptr; Color tint = rgb(C_ROW_HI); std::string letter;
    for (auto& t : tiles)
        if (t.nro.empty() ? t.g.id == sys::game::id() && sys::game::id() != sys::kAppSlotId : activeNro(t.nro)) {
            wantCover(t); cover = &t.icon; tint = t.tint; letter = firstLetter(t.g.name); break;
        }
    if (!cover) for (size_t i = 0; i < nros.size(); i++)
        if (activeNro(nros[i].path)) { cover = i < nroIcon.size() ? &nroIcon[i] : nullptr; letter = firstLetter(nros[i].name); break; }
    constexpr float H = 44, C = 34, PADR = 16;
    const std::string label = T("Грає");
    const float w = (H - C) / 2 + C + 10 + textWidth(label, 16, Medium) + PADR;
    const float ps = pressScale("playing"), sh = H * ps, sw = w * ps, sx = x + (w - sw) / 2;
    fillRound(sx, cy - sh / 2, sw, sh, sh / 2, rgb(0x000000, 110));
    const float ccx = x + H / 2, cr = C / 2 * ps;
    if (cover && *cover) image(*cover, ccx - cr, cy - cr, 2 * cr, 2 * cr, cr);
    else { fillCircle(ccx, cy, cr, tint); if (!letter.empty()) textCentered(letter, 15, Semi, ccx, cy, INK); }
    textMid(label, 16, Medium, x + H / 2 + C / 2 + 10, cy, INK);
    if (zone == ZTop && topPill) {                         // фокус — та сама переливна рамка, що в аватара, по формі пігулки
        const float g = 4 + FOCUS_W, fx = sx - g, fy = cy - sh / 2 - g, fw = sw + 2 * g, fh = sh + 2 * g;
        shimmerStroke(1.f, fx, fy, fw, fh, [&] { nvgRoundedRect(vg, fx + FOCUS_W / 2, fy + FOCUS_W / 2, fw - FOCUS_W, fh - FOCUS_W, fh / 2 - FOCUS_W / 2); });
    }
    hits.push_back({ { x, cy - H / 2, w, H }, HPlaying, 0, 0 });
}

void App::lockPress(u64 key) {
    if (key == lockKey) lockN++;
    else { if (lockN > 0) snd::play(snd::UnlockReset); lockKey = key; lockN = 1; }
    sys::log("lock: press %d (key %llx)", lockN, (unsigned long long)key);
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
        if (resumeAfterUnlock && sys::game::active()) resumeGame();
        resumeAfterUnlock = false;
    }
}

void App::drawLock(float dt) {
    text(clockStr, 164, Semi, 60, 128, INK);
    textMid(dateStr, 28, Medium, 66, 344, INK2);
    drawStatus(1280 - EDGE, TOP_Y, false, false);            // той самий рядок статусу, що й на головному екрані (без годинника)

    if (sys::game::active()) {
        for (auto& t : tiles) if (t.g.id == sys::game::id() || activeNro(t.nro)) {
            constexpr float S = 116, Y = 540, R = R_M;
            wantCover(t);
            NVGpaint sh = nvgBoxGradient(vg, EDGE, Y + 10, S, S, R, 28, nvgRGBA(0, 0, 0, 150), nvgRGBA(0, 0, 0, 0));
            nvgBeginPath(vg); nvgRect(vg, EDGE - 36, Y - 20, S + 72, S + 72); nvgFillPaint(vg, sh); nvgFill(vg);
            if (t.icon) image(t.icon, EDGE, Y, S, S, R);
            else {
                fillRound(EDGE, Y, S, S, R, t.tint);
                textCentered(firstLetter(t.g.name), 44, Semi, EDGE + S / 2, Y + S / 2, withA(INK, .9f));
            }
            textMid(t.g.name, 24, Medium, EDGE + S + 22, Y + S / 2, INK, Left, 640);
            break;
        }
    }

    const float rx = 1280 - EDGE;
    textMid(T("Натисни тричі"), 26, Medium, rx, 588, INK, Right);

    constexpr float segW = 60, segH = 12, segGap = 14, totW = 3 * segW + 2 * segGap, segY = 628;
    const float sx0 = rx - totW;
    nvgBeginPath(vg);
    for (int i = 0; i < 3; i++) nvgRoundedRect(vg, sx0 + i * (segW + segGap), segY, segW, segH, segH / 2);
    nvgFillColor(vg, nvgRGBA(INK.r, INK.g, INK.b, 61));
    nvgFill(vg);

    nvgBeginPath(vg);
    bool anyLit = false;
    for (int i = 0; i < 3; i++) {
        lockSp[i].step(i < lockN ? 1.f : 0.f, dt, 6.2f, .5f);
        const float k = std::clamp(lockSp[i].x, 0.f, 1.f);
        if (k > .02f) {
            nvgRoundedRect(vg, sx0 + i * (segW + segGap), segY, segW * k, segH, segH / 2);
            anyLit = true;
        }
    }
    if (anyLit) {
        nvgFillColor(vg, nvgRGBA(INK.r, INK.g, INK.b, INK.a));
        nvgFill(vg);
    }
}

} // namespace ui
