// An app's help, drawn the same in every skin (in its palette): sections
// with a title, rows of button badges and what they do, a scrollbar when it
// doesn't fit, and the help's own hints on the status row.
#include <algorithm>
#include <string>

#include "common.h"

namespace fam {

namespace {
constexpr int kBadge = 30, kGap = 6;

// Face buttons and the D-pad in their colours; the others (shoulders, + and
// −, the stick) neutral.
void key(Gfx& g, int x, int y, Btn b, const Palette& P) {
    if (buttonIndex(b) >= 0) badge(g, x, y, kBadge, b, buttonColor(b, P), P.dark, P.bold);
    else badge(g, x, y, kBadge, b, P.text, P.bg, P.bold);
}

// The width of a row's buttons: held ones, "+", then the pressed ones (the
// D-pad's packed closer).
int keysWidth(Gfx& g, Font& f, const HelpRow& row) {
    int w = 0;
    for (size_t i = 0; i < row.hold.size(); ++i) w += kBadge + kGap;
    if (!row.hold.empty() && !row.keys.empty()) w += Gfx::measure(f, "+") + kGap;
    for (Btn b : row.keys) w += kBadge + (isDpad(b) ? 3 : kGap);
    (void)g;
    return w;
}

int drawKeys(Gfx& g, Font& f, int x, int y, const HelpRow& row, const Palette& P) {
    auto one = [&](Btn b) {
        key(g, x, y, b, P);
        x += kBadge + (isDpad(b) ? 3 : kGap);
    };
    for (Btn b : row.hold) one(b);
    if (!row.hold.empty() && !row.keys.empty()) x += g.draw(f, x, y + (kBadge - f.lineH()) / 2, "+", P.muted) + kGap;
    for (Btn b : row.keys) one(b);
    return x;
}
}  // namespace

void helpScene(Gfx& g, Rect r, int hintsY, const HelpView& v, const Palette& P) {
    Font& title = g.font(P.bold, 24), &f = g.font(P.mono, 20), &plus = g.font(P.bold, 20);
    const int cw = std::max(1, f.cellW()), lh = f.lineH() + 2;

    // The key column fits the rows' buttons, up to a chord with the D-pad; a
    // longer row (the eight letter buttons) starts its text after them.
    constexpr int kMaxKeyW = 260;
    int keyW = 0;
    if (v.help)
        for (const HelpSection& s : *v.help)
            for (const HelpRow& row : s.rows)
                if (int w = keysWidth(g, plus, row); w <= kMaxKeyW) keyW = std::max(keyW, w);
    keyW += 18;
    const int fullCols = std::max(16, (r.w - 16) / cw);

    // Lay out, then draw what's in view (whole rows only: nothing is clipped).
    int y = 0;
    auto place = [&](int h, auto draw) {
        const int top = r.y + y - v.scroll;
        if (top >= r.y && top + h <= r.y + r.h) draw(top);
        y += h;
    };
    if (v.help) {
        for (size_t si = 0; si < v.help->size(); ++si) {
            const HelpSection& s = (*v.help)[si];
            if (si) y += 18;
            place(title.lineH() + 10, [&](int top) { g.draw(title, r.x, top, s.title, ink(P.letters, P)); });
            for (const HelpRow& row : s.rows) {
                const bool keys = !row.hold.empty() || !row.keys.empty();
                const int kw = keys ? std::max(keyW, keysWidth(g, plus, row) + 18) : 0;
                const int textX = r.x + kw;
                const auto lines = wrapCells(row.text, keys ? std::max(16, (r.w - kw - 16) / cw) : fullCols);
                const int textH = (int)lines.size() * lh;
                const int h = std::max(keys ? kBadge : 0, textH) + 8;
                place(h, [&](int top) {
                    if (keys) drawKeys(g, plus, r.x, top, row, P);
                    int ty = top + (keys && (int)lines.size() == 1 ? (kBadge - f.lineH()) / 2 : 0);
                    for (const std::string& line : lines) {
                        g.printWide(f, textX, ty, line, keys ? P.text : P.muted);
                        ty += lh;
                    }
                });
            }
        }
    }
    if (v.layout) {
        v.layout->height = y;
        v.layout->visible = r.h;
    }

    // A thin scrollbar when it doesn't all fit.
    if (y > r.h) {
        const int track = r.h, thumb = std::max(30, track * r.h / y);
        const int ty = r.y + (track - thumb) * std::clamp(v.scroll, 0, y - r.h) / std::max(1, y - r.h);
        g.fill({r.x + r.w - 4, r.y, 4, track}, P.surface);
        g.fill({r.x + r.w - 4, ty, 4, thumb}, P.muted);
    }

    // The help's own hints (none in focus mode).
    if (hintsY < 0) return;
    Font& hf = g.font(P.mono, 20);
    int x = r.x;
    auto hint = [&](std::initializer_list<Btn> bs, const char* what) {
        for (Btn b : bs) {
            key(g, x, hintsY, b, P);
            x += kBadge + 4;
        }
        x += 6 + g.draw(hf, x + 6, hintsY + (kBadge - hf.lineH()) / 2, what, P.text) + 22;
    };
    if (y > r.h) hint({DUp, DDown}, "scroll");
    hint({backBtn()}, "close");
    const std::string t = v.title + " help";
    g.draw(hf, r.x + r.w - Gfx::measure(hf, t), hintsY + (kBadge - hf.lineH()) / 2, t, P.muted);
}

}  // namespace fam
