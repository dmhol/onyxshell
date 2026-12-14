// Спливні вікна (як у Xbox / SteamOS) і їхні значки.
#include "app.hpp"
#include "icons.hpp"

namespace ui {

void App::mIcon(int k, float cx, float cy, Color c) {
    const NVGcolor nc = nvgRGBA(c.r, c.g, c.b, c.a);
    auto stroke = [&](float w) { nvgStrokeWidth(vg, w); nvgLineCap(vg, NVG_ROUND); nvgLineJoin(vg, NVG_ROUND); nvgStrokeColor(vg, nc); nvgStroke(vg); };
    switch (k) {
    case MISleep: {   // серп місяця, обведений лінією як інші значки (без зірочки)
        const float mx = cx - 1.5f, my = cy + 1.5f, R = 9.5f, ox = 6.f, oy = -5.f, r2 = 8.f;
        const float d = std::sqrt(ox * ox + oy * oy), a0 = std::atan2(oy, ox);
        const float h = std::acos(std::clamp((R * R + d * d - r2 * r2) / (2 * R * d), -1.f, 1.f));
        const float h2 = std::acos(std::clamp((r2 * r2 + d * d - R * R) / (2 * r2 * d), -1.f, 1.f));
        nvgBeginPath(vg);
        nvgArc(vg, mx, my, R, a0 + h, a0 - h + 2 * NVG_PI, NVG_CW);
        nvgArc(vg, mx + ox, my + oy, r2, a0 + NVG_PI + h2, a0 + NVG_PI - h2, NVG_CCW);
        nvgClosePath(vg);
        stroke(2.2f);
        break;
    }
    case MIRestart: {
        const float r = 8.5f, a0 = -float(M_PI) / 2 + .5f, a1 = -float(M_PI) / 2 + 2 * float(M_PI) - .35f;
        nvgBeginPath(vg); nvgArc(vg, cx, cy, r, a0, a1, NVG_CW); stroke(2.f);
        const float ex = cx + std::cos(a1) * r, ey = cy + std::sin(a1) * r, tx = -std::sin(a1), ty = std::cos(a1);
        const float nx = std::cos(a1) * 4.5f, ny = std::sin(a1) * 4.5f;
        const float tri[] = { ex + tx * 5, ey + ty * 5, ex - tx * 1.5f + nx, ey - ty * 1.5f + ny, ex - tx * 1.5f - nx, ey - ty * 1.5f - ny };
        polygon(tri, 3, c);
        break;
    }
    case MIPower: icon(icons::Power, cx, cy, 22, c); break;
    case MIAlbum: icon(icons::Album, cx, cy, 22, c); break;
    case MIKefir: icon(kefir ? icons::Kefir : icons::Homebrew, cx, cy, 22, c); break;
    case MIPen:
        line(cx - 7, cy + 7, cx + 5, cy - 5, 2, c); line(cx + 3, cy - 7, cx + 7, cy - 3, 2, c);
        line(cx - 8, cy + 8, cx - 8, cy + 4, 2, c); line(cx - 8, cy + 8, cx - 4, cy + 8, 2, c);
        break;
    case MIFace:
        strokeCircle(cx, cy, 8.5f, 1.9f, c);
        nvgBeginPath(vg); nvgArc(vg, cx, cy + 1, 4.5f, .35f, float(M_PI) - .35f, NVG_CW); stroke(1.9f);
        fillCircle(cx - 3.2f, cy - 2.5f, 1.1f, c); fillCircle(cx + 3.2f, cy - 2.5f, 1.1f, c);
        break;
    case MIPlus: line(cx, cy - 7, cx, cy + 7, 2, c); line(cx - 7, cy, cx + 7, cy, 2, c); break;
    case MIPlay: { const float t[] = { cx - 5, cy - 7, cx + 7, cy, cx - 5, cy + 7 }; polygon(t, 3, c); break; }
    case MITrash:
        line(cx - 8, cy - 5, cx + 8, cy - 5, 2, c); line(cx - 3, cy - 5, cx - 3, cy - 8, 2, c); line(cx - 3, cy - 8, cx + 3, cy - 8, 2, c); line(cx + 3, cy - 8, cx + 3, cy - 5, 2, c);
        line(cx - 6, cy - 5, cx - 5, cy + 8, 2, c); line(cx - 5, cy + 8, cx + 5, cy + 8, 2, c); line(cx + 5, cy + 8, cx + 6, cy - 5, 2, c);
        break;
    case MIInfo: strokeCircle(cx, cy, 8.5f, 1.9f, c); line(cx, cy - 1, cx, cy + 4.5f, 2, c); fillCircle(cx, cy - 4.5f, 1.2f, c); break;
    case MISwap:
        line(cx - 8, cy - 4, cx + 7, cy - 4, 2, c); line(cx + 7, cy - 4, cx + 4, cy - 7, 2, c);
        line(cx + 8, cy + 4, cx - 7, cy + 4, 2, c); line(cx - 7, cy + 4, cx - 4, cy + 7, 2, c);
        break;
    case MIClose: line(cx - 6, cy - 6, cx + 6, cy + 6, 2.2f, c); line(cx + 6, cy - 6, cx - 6, cy + 6, 2.2f, c); break;
    }
}

// Вікно для гри: її картка вгорі й світіння її кольору позаду.
Modal App::gameModal(const Tile* t, const std::string& title) {
    Modal m{ title, "", {} };
    if (t) { m.icon = t->icon; m.glow = t->tint; m.hasGlow = true; }
    return m;
}

// «Хто грає?»: лише заголовок і аватари в ряд; рамка — як у верхньому меню (вистрибує на новому, рівно дихає).
void App::drawPeople(float a) {
    const int n = int(modal.opts.size());
    const float D = 96, SLOT = 124, PAD = 32;
    const float W = std::max(360.f, n * SLOT + 2 * PAD - 12), H = PAD + 34 + 30 + D + 16 + 22 + PAD;
    fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(190 * a)));
    hits.push_back({ { 0, 0, 1280, 720 }, HShade, 0, 0 });
    const float x = 640 - W / 2, y = 360 - H / 2 + (1 - a) * 12;
    const float sc = .965f + .035f * a;
    nvgSave(vg);
    nvgTranslate(vg, 640, 360); nvgScale(vg, sc, sc); nvgTranslate(vg, -640, -360);
    fillRound(x, y, W, H, R_L, withA(rgb(C_SURFACE), a));
    strokeRound(x, y, W, H, R_L, 1, withA(rgb(0xece8e1, 20), a));
    hits.push_back({ { x, y, W, H }, HBlock, 0, 0 });
    textCentered(modal.title, 26, Semi, 640, y + PAD + 17, withA(INK, a));
    if (mi != peopleLast) { peopleLast = mi; peopleAt = time; }
    const float t = time - peopleAt;
    const float pop = 1 + .28f * std::exp(-7 * t) * std::cos(11 * t);          // пружина без стану: вистрибує і сідає
    const float breathe = .5f + .5f * std::sin(time * 3.6f);
    const float x0 = 640 - (n * SLOT - 12) / 2 + (SLOT - 12) / 2, cy = y + PAD + 34 + 30 + D / 2;
    for (int i = 0; i < n; i++) {
        const Opt& o = modal.opts[i];
        const bool f = i == mi;
        const float cx = x0 + i * SLOT;
        const float ps = pressScale("opt" + std::to_string(i)), s = (f ? 1.06f : 1.f) * ps, r = D / 2 * s;
        if (o.icon == MIPlus) { fillCircle(cx, cy, r, withA(rgb(C_CARD), a)); line(cx - 12, cy, cx + 12, cy, 3, withA(INK2, a)); line(cx, cy - 12, cx, cy + 12, 3, withA(INK2, a)); }
        else if (o.img) image(o.img, cx - r, cy - r, 2 * r, 2 * r, r, a);
        else { fillCircle(cx, cy, r, withA(rgb(PLACEHOLDER[i % 6]), a)); textCentered(firstLetter(o.label), 36, Semi, cx, cy, withA(INK, a)); }
        if (f && zone == ZModal) strokeCircle(cx, cy, (D / 2 + 9) * pop, FOCUS_W, withA(accent(), a * (.75f + .25f * breathe)));
        textMid(o.label, 15, Medium, cx, cy + D / 2 + 26, withA(f ? INK : INK2, a), Center, int(SLOT - 8));
        hits.push_back({ { cx - SLOT / 2, cy - D / 2 - 10, SLOT, D + 50 }, HOpt, i, 0 });
    }
    nvgRestore(vg);
}

void App::drawModal() {
    if (modalA < .01f) return;
    const float a = modalA;
    if (modal.people) { drawPeople(a); return; }
    const Color SURF = rgb(C_SURFACE), SURF2 = rgb(C_CARD), DARKC = rgb(0x0c0c0c);   // палітра — style.hpp: темні, але не чорні, без переходів
    const float W = 400, PAD = 24, IW = W - 2 * PAD;
    fillRect(0, 0, 1280, 720, rgb(0x000000, Uint8(190 * a)));
    hits.push_back({ { 0, 0, 1280, 720 }, HShade, 0, 0 });

    // перенос по словах
    auto wrap = [&](const std::string& str, int size, Weight wt, float maxw) {
        std::vector<std::string> out; std::string cur, word;
        auto flush = [&] {
            std::string t = cur.empty() ? word : cur + " " + word;
            if (textWidth(t, size, wt) > int(maxw) && !cur.empty()) { out.push_back(cur); cur = word; } else cur = t;
            word.clear();
        };
        for (char c : str) { if (c == ' ') flush(); else word += c; }
        flush(); if (!cur.empty()) out.push_back(cur);
        return out;
    };
    const auto titleL = wrap(modal.title, 24, Semi, IW);
    const auto subL = modal.sub.empty() ? std::vector<std::string>{} : wrap(modal.sub, 15, Regular, IW - 20);
    const bool hasCover = bool(modal.icon) || modal.hasGlow, two = bool(modal.cover2);
    const bool hasAvatar = bool(modal.avatar) || !modal.letter.empty();
    const float topH = two ? 120 : hasCover ? (modal.pair ? 120 : 88) : hasAvatar ? 88 : modal.badge != MINone ? 72 : 0;
    const int n = int(modal.opts.size());
    const bool list = !modal.pair && n > 1;
    const float ROW = 58, RGAP = 8, BTN = 54;

    float H = PAD + topH + (topH > 0 ? 22 : 0) + titleL.size() * 30;
    if (!subL.empty()) H += 8 + subL.size() * 22;
    if (!modal.stats.empty()) H += 16 + 64;
    H += list ? 22 + n * (ROW + RGAP) - RGAP + 18 + 20 : 24 + BTN;
    H += PAD;

    const float x = 640 - W / 2, y = 360 - H / 2 + (1 - a) * 12;
    const float sc = .965f + .035f * a;                                       // поява: легке збільшення
    nvgSave(vg);
    nvgTranslate(vg, 640, 360); nvgScale(vg, sc, sc); nvgTranslate(vg, -640, -360);

    fillRound(x, y, W, H, R_L, withA(SURF, a));
    strokeRound(x, y, W, H, R_L, 1, withA(rgb(0xece8e1, 26), a));
    hits.push_back({ { x, y, W, H }, HBlock, 0, 0 });

    float cy = y + PAD;
    if (two) {                                                                // дві плитки поруч: та, що закриється (приглушена) → нова
        const float S = 120, GAP = 16, AW = 26, x0 = 640 - (2 * S + 2 * GAP + AW) / 2;
        auto tile = [&](const Image& im, float tx, float ta) {
            if (im) image(im, tx, cy, S, S, R_M, a * ta); else fillRound(tx, cy, S, S, R_M, withA(SURF2, a * ta));
        };
        tile(modal.icon, x0, .55f);
        tile(modal.cover2, x0 + S + 2 * GAP + AW, 1.f);
        const float ax = x0 + S + GAP, ay = cy + S / 2;
        line(ax + 2, ay, ax + AW - 2, ay, 2.6f, withA(INK, a));
        line(ax + AW - 9, ay - 7, ax + AW - 2, ay, 2.6f, withA(INK, a));
        line(ax + AW - 9, ay + 7, ax + AW - 2, ay, 2.6f, withA(INK, a));
    } else if (hasCover) {
        const float S = topH;
        if (modal.icon) image(modal.icon, 640 - S / 2, cy, S, S, R_M, a);
        else fillRound(640 - S / 2, cy, S, S, R_M, withA(modal.glow, a));
    } else if (hasAvatar) {
        if (modal.avatar) image(modal.avatar, 640 - 44, cy, 88, 88, 44, a);
        else { fillCircle(640, cy + 44, 44, withA(SURF2, a)); textCentered(modal.letter, 34, Semi, 640, cy + 44, withA(INK, a)); }
    } else if (modal.badge != MINone) {
        fillCircle(640, cy + 36, 36, withA(SURF2, a));
        nvgSave(vg); nvgTranslate(vg, 640, cy + 36); nvgScale(vg, 1.35f, 1.35f); nvgTranslate(vg, -640, -(cy + 36));
        mIcon(modal.badge, 640, cy + 36, withA(INK, a));
        nvgRestore(vg);
    }
    cy += topH + (topH > 0 ? 22 : 0);
    for (auto& l : titleL) { textMid(l, 24, Semi, 640, cy + 15, withA(INK, a), Center); cy += 30; }
    if (!subL.empty()) { cy += 8; for (auto& l : subL) { textMid(l, 15, Regular, 640, cy + 11, withA(rgb(0xb4afa7), a), Center); cy += 22; } }
    if (!modal.stats.empty()) {
        cy += 16;
        const int ns = int(modal.stats.size());
        const float sw = (IW - (ns - 1) * 10) / ns;
        for (int k = 0; k < ns; k++) {
            const float sx = x + PAD + k * (sw + 10);
            fillRound(sx, cy, sw, 64, R_S, withA(SURF2, a));
            textMid(modal.stats[k].first, 20, Semi, sx + 14, cy + 24, withA(INK, a));
            textMid(modal.stats[k].second, 12, Regular, sx + 14, cy + 47, withA(INK3, a));
        }
        cy += 64;
    }

    float rt[5] = {}; bool ring = false;
    if (list) {
        cy += 22;
        for (int i = 0; i < n; i++) {
            const Opt& o = modal.opts[i];
            const float ps = pressScale("opt" + std::to_string(i));
            const float ow = IW * ps, oh = ROW * ps, ox = x + PAD + (IW - ow) / 2, oy = cy + (ROW - oh) / 2;
            fillRound(ox, oy, ow, oh, R_S, withA(SURF2, a));
            float lx = ox + 18;
            if (o.img) { image(o.img, lx, oy + oh / 2 - 16, 32, 32, 16, a); lx += 44; }
            else if (o.icon != MINone) { mIcon(o.icon, lx + 11, oy + oh / 2, withA(rgb(0xb4afa7), a)); lx += 36; }
            textMid(o.label, 16, Medium, lx, oy + oh / 2, withA(INK, a), Left, int(ox + ow - lx - 100));
            if (!o.hint.empty()) textMid(o.hint, 13, Regular, ox + ow - 18, oy + oh / 2, withA(INK3, a), Right);
            if (i == mi && zone == ZModal) { rt[0] = ox - 6; rt[1] = oy - 6; rt[2] = ow + 12; rt[3] = oh + 12; rt[4] = R_S + 6; ring = true; }
            hits.push_back({ { ox, oy, ow, oh }, HOpt, i, 0 });
            cy += ROW + RGAP;
        }
        cy += 18 - RGAP;
        float gx = 0, gw = 0;
        keyGlyph("B", gx, 0, true, gw);
        const std::string back = T("Назад");
        const float tw = gw + 8 + textWidth(back, 13, Regular);
        gx = 640 - tw / 2;
        nvgGlobalAlpha(vg, a);
        keyGlyph("B", gx, cy - 3, false, gw);
        nvgGlobalAlpha(vg, 1);
        textMid(back, 13, Regular, gx + 8, cy + 10, withA(INK3, a));
    } else {
        cy += 24;
        const float bw = n == 2 ? (IW - 10) / 2 : IW;
        for (int i = 0; i < n; i++) {
            const Opt& o = modal.opts[i];
            const bool primary = n == 1 || i == 1;
            const float ps = pressScale("opt" + std::to_string(i));
            const float bx0 = x + PAD + i * (bw + 10);
            const float ow = bw * ps, oh = BTN * ps, ox = bx0 + (bw - ow) / 2, oy = cy + (BTN - oh) / 2 - (i == mi ? 1 : 0);
            fillRound(ox, oy, ow, oh, oh / 2, withA(primary ? INK : SURF2, a));
            const std::string g = !o.glyph.empty() ? o.glyph : primary ? "A" : "B";
            const float lw = textWidth(o.label, 16, Medium), cw = 24 + 10 + lw, sx = ox + ow / 2 - cw / 2;
            fillCircle(sx + 12, oy + oh / 2, 12, withA(primary ? DARKC : INK, a));
            textCentered(g, 12, Semi, sx + 12, oy + oh / 2, withA(primary ? INK : DARKC, a));
            textMid(o.label, 16, Medium, sx + 34, oy + oh / 2, withA(primary ? DARKC : INK, a));
            if (i == mi && zone == ZModal) { rt[0] = ox - 6; rt[1] = oy - 6; rt[2] = ow + 12; rt[3] = oh + 12; rt[4] = oh / 2 + 6; ring = true; }
            hits.push_back({ { bx0, cy, bw, BTN }, HOpt, i, 0 });
        }
    }
    if (ring) strokeRound(rt[0], rt[1], rt[2], rt[3], rt[4], FOCUS_W, withA(accent(), a));
    nvgRestore(vg);
}

} // namespace ui
