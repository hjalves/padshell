// The falling words game, drawn the same in every skin (in its palette).
#include <algorithm>
#include <string>

#include "common.h"

namespace fam {

void fallScene(Gfx& g, Rect a, const FallView& v, const Palette& P) {
    const fall::Game& game = *v.game;
    const uint32_t now = v.now;

    // Score, the letters in play, and lives (squares, lost ones hollow).
    Font& info = g.font(P.bold, 24), &small = g.font(P.mono, 18);
    g.draw(info, a.x, a.y, "score " + std::to_string(game.score()), P.text);
    std::string letters;
    for (char c : v.letters) letters += std::string(letters.empty() ? "" : " ") + c;
    const std::string mid = "level " + std::to_string(game.level()) + "  \xC2\xB7  " + letters;
    g.drawCentered(small, a.x + a.w / 2, a.y + (info.lineH() - small.lineH()) / 2, mid, P.muted);
    const int s = 18;
    for (int i = 0; i < fall::Game::kLives; ++i) {
        const int x = a.x + a.w - (fall::Game::kLives - i) * (s + 8);
        const int y = a.y + (info.lineH() - s) / 2;
        if (i < game.lives()) {
            g.fill({x, y, s, s}, ink(P.commands, P));
        } else {
            g.fill({x, y, s, 2}, P.muted);
            g.fill({x, y + s - 2, s, 2}, P.muted);
            g.fill({x, y, 2, s}, P.muted);
            g.fill({x + s - 2, y, 2, s}, P.muted);
        }
    }

    // The play area and its ground, red for a moment when a word lands.
    Font& f = g.font(P.mono, 34), &fb = g.font(P.bold, 34);
    const int top = a.y + info.lineH() + 18, ground = a.y + a.h - 6;
    const bool landed = game.lastLand() && now - game.lastLand() < 600;
    g.fill({a.x, ground, a.w, landed ? 5 : 3}, landed ? P.commands : P.raised);

    const bool missed = game.lastMiss() && now - game.lastMiss() < 300;
    const auto& words = game.words();
    for (int i = 0; i < (int)words.size(); ++i) {
        const fall::Word& w = words[i];
        const int ww = Gfx::measure(f, w.text);
        const int x = a.x + (int)(w.x * std::max(0, a.w - ww));
        const int y = top + (int)(std::min(w.y, 1.0f) * (ground - 8 - f.lineH() - top));
        const bool target = i == game.target();
        // Nearly down: the untyped letters turn to the warning colour.
        const Color rest = w.y > 0.78f ? ink(P.caps, P) : P.text;
        if (target) {
            g.fill({x - 8, y - 4, ww + 16, f.lineH() + 8}, missed ? P.commands : P.surface);
            g.fill({x - 8, y + f.lineH() + 4, ww + 16, 4}, missed ? P.commands : ink(P.letters, P));
            const std::string done = w.text.substr(0, w.typed);
            const int dx = g.draw(fb, x, y, done, missed ? P.dark : ink(P.letters, P));
            g.draw(fb, x + dx, y, w.text.substr(w.typed), missed ? P.dark : rest);
        } else {
            g.draw(f, x, y, w.text, rest);
        }
    }
    // A wrong first letter (no word to lock onto) flashes the ground.
    if (missed && game.target() < 0) g.fill({a.x, ground - 1, a.w, 5}, P.commands);

    // "+points" where a word was cleared, rising and fading.
    Font& pf = g.font(P.bold, 26);
    for (const fall::Pop& p : game.pops()) {
        const float t = std::min(1.0f, (now - p.at) / 800.0f);
        const int x = a.x + (int)(p.x * std::max(0, a.w - 120));
        const int y = top + (int)(std::min(p.y, 1.0f) * (ground - 8 - f.lineH() - top)) - (int)(50 * t);
        g.draw(pf, x, y, "+" + std::to_string(p.points), withAlpha(ink(P.symbols, P), (uint8_t)(255 * (1 - t))));
    }

    if (!game.over()) return;
    // Game over: a card with the score, the best, and what A and B do.
    const int cw = std::min(a.w, 620), ch = 250, cx = a.x + (a.w - cw) / 2, cy = a.y + (a.h - ch) / 2;
    g.fill({cx, cy, cw, ch}, P.bg);
    g.fill({cx, cy, cw, 4}, ink(P.letters, P));
    Font& big = g.font(P.bold, 44), &mf = g.font(P.mono, 24);
    g.drawCentered(big, cx + cw / 2, cy + 26, "game over", P.text);
    const bool best = game.score() > v.best;
    std::string line = "score " + std::to_string(game.score());
    if (best && game.score() > 0) line += "  \xC2\xB7  new best!";
    else if (v.best > 0) line += "  \xC2\xB7  best " + std::to_string(v.best);
    g.drawCentered(mf, cx + cw / 2, cy + 96, line, best && game.score() > 0 ? ink(P.symbols, P) : P.text);
    g.drawCentered(mf, cx + cw / 2, cy + 132,
                   std::to_string(game.cleared()) + " words  \xC2\xB7  level " + std::to_string(game.level()), P.muted);
    // The hints, once the guard after the end has passed.
    if (now - game.endedAt() < 800) return;
    const int bs = 30;
    Font& hf = g.font(P.mono, 20);
    const int w1 = bs + 8 + Gfx::measure(hf, "play again"), w2 = bs + 8 + Gfx::measure(hf, "lessons");
    int x = cx + (cw - (w1 + 28 + w2)) / 2;
    const int y = cy + ch - 62;
    badge(g, x, y, bs, confirmBtn(), buttonColor(confirmBtn(), P), P.dark, P.bold);
    g.draw(hf, x + bs + 8, y + (bs - hf.lineH()) / 2, "play again", P.text);
    x += w1 + 28;
    badge(g, x, y, bs, backBtn(), buttonColor(backBtn(), P), P.dark, P.bold);
    g.draw(hf, x + bs + 8, y + (bs - hf.lineH()) / 2, "lessons", P.text);
}

}  // namespace fam
