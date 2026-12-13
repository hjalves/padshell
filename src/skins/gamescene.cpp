// The letter-layout games, drawn the same in every skin (in its palette).
#include <algorithm>
#include <string>

#include "common.h"

namespace fam {

namespace {

using Item = GameView::Item;

Color roleColor(const Item& it, const Palette& P, bool asText) {
    Color c;
    switch (it.role) {
        case Item::Normal: c = P.text; break;
        case Item::Muted: c = P.muted; break;
        case Item::Accent: c = P.letters; break;
        case Item::Good: c = P.symbols; break;
        case Item::Bad: c = P.commands; break;
        case Item::Warn: c = P.caps; break;
        case Item::Dark: c = P.dark; break;
        case Item::Surface: c = P.surface; break;
        case Item::Raised: c = P.raised; break;
        case Item::Bg: c = P.bg; break;
        case Item::Btn_: c = buttonColor(it.btn, P); break;
    }
    const bool vivid = it.role == Item::Accent || it.role == Item::Good || it.role == Item::Bad ||
                       it.role == Item::Warn || it.role == Item::Btn_;
    if (asText && vivid) c = ink(c, P);
    if (it.alpha < 1) c = withAlpha(c, (uint8_t)(255 * std::clamp(it.alpha, 0.0f, 1.0f)));
    return c;
}

}  // namespace

void gameScene(Gfx& g, Rect a, const GameView& v, const Palette& P) {
    // Header: the score, the info in the middle, lives at the right.
    Font& info = g.font(P.bold, 24), &small = g.font(P.mono, 18);
    g.draw(info, a.x, a.y, v.score, P.text);
    g.drawCentered(small, a.x + a.w / 2, a.y + (info.lineH() - small.lineH()) / 2, v.info, P.muted);
    if (v.lives >= 0) {
        const int s = 18;
        for (int i = 0; i < v.maxLives; ++i) {
            const int x = a.x + a.w - (v.maxLives - i) * (s + 8);
            const int y = a.y + (info.lineH() - s) / 2;
            if (i < v.lives) {
                g.fill({x, y, s, s}, ink(P.commands, P));
            } else {
                g.outline({x, y, s, s}, P.muted, 2);
            }
        }
    }
    int top = a.y + info.lineH() + 10;
    if (v.timeLeft >= 0) {
        const float t = std::clamp(v.timeLeft, 0.0f, 1.0f);
        g.fill({a.x, top, a.w, 4}, P.raised);
        g.fill({a.x, top, (int)(a.w * t), 4}, t < 0.2f ? ink(P.commands, P) : ink(P.letters, P));
    }
    top += 14;
    const Rect field{a.x, top, a.w, a.y + a.h - top};
    auto px = [&](float fx) { return field.x + (int)(fx * field.w); };
    auto py = [&](float fy) { return field.y + (int)(fy * field.h); };

    for (const Item& it : v.items) {
        switch (it.kind) {
            case Item::Text: {
                if (it.text.empty()) break;
                Font& f = g.font(it.bold ? P.bold : P.mono, it.px);
                const int w = Gfx::measure(f, it.text);
                const int x = it.align < 0 ? px(it.x) : it.align > 0 ? px(it.x) - w : px(it.x) - w / 2;
                const int y = py(it.y) - f.lineH() / 2;
                if (it.done < 0) {
                    g.draw(f, x, y, it.text, roleColor(it, P, true));
                    break;
                }
                const size_t d = std::min((size_t)it.done, it.text.size());
                int cx = x + g.draw(f, x, y, it.text.substr(0, d), ink(P.symbols, P));
                if (d < it.text.size()) {
                    const std::string next = it.text.substr(d, 1);
                    const int nw = Gfx::measure(f, next);
                    const Color c = it.role == Item::Normal ? ink(P.letters, P) : roleColor(it, P, true);
                    g.fill({cx, y + f.lineH() + 2, nw, std::max(3, it.px / 12)}, c);
                    cx += g.draw(f, cx, y, next, c);
                    g.draw(f, cx, y, it.text.substr(d + 1), P.text);
                }
                break;
            }
            case Item::Box:
                g.fill({px(it.x), py(it.y), (int)(it.w * field.w), (int)(it.h * field.h)}, roleColor(it, P, false));
                break;
            case Item::Button: {
                const Color c = roleColor(it, P, false);
                const bool darkFg = it.role != Item::Raised && it.role != Item::Surface && it.role != Item::Bg;
                badge(g, px(it.x) - it.px / 2, py(it.y) - it.px / 2, it.px, it.btn, c, darkFg ? P.dark : P.muted,
                      P.bold);
                break;
            }
        }
    }

    if (!v.over) return;
    // Game over: a card with the lines, and what A and B do.
    const int lines = (int)v.overLines.size();
    const int cw = std::min(a.w, 660), ch = 170 + 36 * std::max(1, lines), cx = a.x + (a.w - cw) / 2,
              cy = a.y + (a.h - ch) / 2;
    g.fill({cx, cy, cw, ch}, P.bg);
    g.fill({cx, cy, cw, 4}, ink(P.letters, P));
    Font& big = g.font(P.bold, 44), &mf = g.font(P.mono, 24);
    g.drawCentered(big, cx + cw / 2, cy + 26, v.overTitle, P.text);
    for (int i = 0; i < lines; ++i)
        g.drawCentered(mf, cx + cw / 2, cy + 96 + 36 * i, v.overLines[i],
                       i == 0 ? (v.newBest ? ink(P.symbols, P) : P.text) : P.muted);
    if (!v.hints) return;
    const int bs = 30;
    Font& hf = g.font(P.mono, 20);
    const int w1 = bs + 8 + Gfx::measure(hf, v.again), w2 = bs + 8 + Gfx::measure(hf, v.back);
    int x = cx + (cw - (w1 + 28 + w2)) / 2;
    const int y = cy + ch - 56;
    badge(g, x, y, bs, confirmBtn(), buttonColor(confirmBtn(), P), P.dark, P.bold);
    g.draw(hf, x + bs + 8, y + (bs - hf.lineH()) / 2, v.again, P.text);
    x += w1 + 28;
    badge(g, x, y, bs, backBtn(), buttonColor(backBtn(), P), P.dark, P.bold);
    g.draw(hf, x + bs + 8, y + (bs - hf.lineH()) / 2, v.back, P.text);
}

}  // namespace fam
