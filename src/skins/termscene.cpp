// The SSH terminal, drawn the same in every skin (in its palette).
#include <algorithm>
#include <string>

#include "../term.h"
#include "common.h"

namespace fam {

void termScene(Gfx& g, Rect r, const TermView& v, const Palette& P, int fontPx) {
    // Where, and the connection's state.
    Font& head = g.font(P.bold, 20), &small = g.font(P.mono, 18);
    int hx = r.x;
    if (!v.where.empty()) hx += g.draw(head, hx, r.y, v.where, ink(P.letters, P)) + 16;
    g.draw(small, hx, r.y + (head.lineH() - small.lineH()) / 2, v.status, P.muted);
    if (v.ctrl) {
        const std::string t = "CTRL";
        const int w = Gfx::measure(small, t) + 16;
        g.fill({r.x + r.w - w, r.y, w, head.lineH()}, P.commands);
        g.draw(small, r.x + r.w - w + 8, r.y + (head.lineH() - small.lineH()) / 2, t, P.dark);
    }
    const int top = r.y + head.lineH() + 12;

    // The grid that fits, for the app to resize the terminal to.
    Font& f = g.font(P.mono, fontPx);
    Font& fb = g.font(P.bold, fontPx);
    const int cw = std::max(1, f.cellW()), lh = std::max(1, f.lineH());
    if (v.layout) {
        v.layout->cols = std::max(20, r.w / cw);
        v.layout->rows = std::max(5, (r.y + r.h - top) / lh);
    }
    if (!v.term) return;
    const term::Terminal& t = *v.term;
    const int rows = std::min(t.rows(), (r.y + r.h - top) / lh), cols = std::min(t.cols(), r.w / cw);

    auto colours = [&](const term::Cell& c, Color& fg, Color& bg, bool& hasBg) {
        fg = c.defaultFg ? P.text : c.fg;
        bg = c.defaultBg ? P.bg : c.bg;
        hasBg = !c.defaultBg;
        if (c.reverse) {
            std::swap(fg, bg);
            hasBg = true;
        }
    };

    for (int row = 0; row < rows; ++row) {
        const int y = top + row * lh;
        // Backgrounds first, in runs of one colour.
        for (int col = 0; col < cols;) {
            Color fg, bg;
            bool hasBg;
            colours(t.cell(row, col), fg, bg, hasBg);
            int end = col + 1;
            while (end < cols) {
                Color f2, b2;
                bool h2;
                colours(t.cell(row, end), f2, b2, h2);
                if (h2 != hasBg || b2.r != bg.r || b2.g != bg.g || b2.b != bg.b) break;
                ++end;
            }
            if (hasBg) g.fill({r.x + col * cw, y, (end - col) * cw, lh}, bg);
            col = end;
        }
        // Then the text, in runs of one colour and weight.
        for (int col = 0; col < cols;) {
            const term::Cell c = t.cell(row, col);
            Color fg, bg;
            bool hasBg;
            colours(c, fg, bg, hasBg);
            std::string run;
            int end = col;
            while (end < cols) {
                const term::Cell d = t.cell(row, end);
                Color f2, b2;
                bool h2;
                colours(d, f2, b2, h2);
                if (d.bold != c.bold || f2.r != fg.r || f2.g != fg.g || f2.b != fg.b) break;
                if (d.width > 0) run += utf8::encode(d.ch ? d.ch : ' ');
                if (d.underline) g.fill({r.x + end * cw, y + lh - 3, cw * std::max(1, d.width), 2}, f2);
                ++end;
            }
            g.printWide(c.bold ? fb : f, r.x + col * cw, y, run, fg);
            col = end;
        }
    }

    // The cursor: a block in the accent, the character under it in the dark.
    if (t.cursorVisible() && t.cursorRow() < rows && t.cursorCol() < cols) {
        const int x = r.x + t.cursorCol() * cw, y = top + t.cursorRow() * lh;
        g.fill({x, y, cw, lh}, P.letters);
        const term::Cell c = t.cell(t.cursorRow(), t.cursorCol());
        if (c.ch > ' ') g.printWide(c.bold ? fb : f, x, y, utf8::encode(c.ch), P.dark);
    }
}

}  // namespace fam
