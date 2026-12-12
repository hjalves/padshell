// files: a remote folder, drawn the same in every skin (in its palette): the
// connection and path, the rows (folders first, in the link colour, with a
// "/"), each with its size and date, the selected one on the surface with
// an accent bar, a scrollbar, and the hints on the status row.
#include <algorithm>
#include <string>

#include "common.h"

namespace fam {

void filesScene(Gfx& g, Rect r, int hintsY, const FilesView& v, const Palette& P) {
    // Where: the connection, then the path (losing its start if too long).
    Font& head = g.font(P.bold, 20), &small = g.font(P.mono, 18);
    int hx = r.x;
    if (!v.where.empty()) hx += g.draw(head, hx, r.y, v.where, ink(P.letters, P)) + 14;
    const int sw = Gfx::measure(small, v.status);
    g.draw(small, r.x + r.w - sw, r.y + (head.lineH() - small.lineH()) / 2, v.status, v.busy ? ink(P.caps, P) : P.muted);
    const int pathCols = std::max(8, (r.x + r.w - sw - 24 - hx) / std::max(1, small.cellW()));
    std::string path = v.path;
    if ((int)utf8::length(path) > pathCols) path = "\xE2\x80\xA6" + path.substr(utf8::offset(path, utf8::length(path) - pathCols + 1));
    g.draw(small, hx, r.y + (head.lineH() - small.lineH()) / 2, path, P.text);

    // The rows.
    const int top = r.y + head.lineH() + 16;
    Font& f = g.font(P.mono, 24), &meta = g.font(P.mono, 18);
    const int lh = f.lineH() + 14;
    const int visible = std::max(1, (r.y + r.h - top) / lh);
    if (v.layout) v.layout->visible = visible;
    const int n = v.rows ? (int)v.rows->size() : 0;
    if (n == 0) {
        g.draw(small, r.x, top + 6, v.empty, P.muted);
    } else {
        const int dateW = Gfx::measure(meta, "0000-00-00 00:00"), sizeW = Gfx::measure(meta, "000.0 MB");
        const int nameW = r.w - dateW - sizeW - 60;
        const Color dirC = ink(buttonColor(West, P), P);
        for (int i = v.first; i < n && i < v.first + visible; ++i) {
            const FilesView::Row& row = (*v.rows)[i];
            const int y = top + (i - v.first) * lh;
            const bool sel = i == v.selected;
            if (sel) {
                g.fill({r.x - 12, y, r.w + 12, lh - 4}, P.surface);
                g.fill({r.x - 12, y, 4, lh - 4}, P.letters);
            }
            const int ty = y + (lh - 4 - f.lineH()) / 2, my = y + (lh - 4 - meta.lineH()) / 2;
            std::string name = row.name + (row.dir ? "/" : "") + (row.link ? " \xE2\x86\x92" : "");
            name = fitWidth(f, name, nameW);
            g.printWide(f, r.x + 8, ty, name, row.dir ? dirC : sel ? P.text : mix(P.text, P.muted, 0.15f));
            if (!row.size.empty())
                g.draw(meta, r.x + r.w - dateW - 24 - Gfx::measure(meta, row.size), my, row.size, P.muted);
            g.draw(meta, r.x + r.w - dateW - 8, my, row.date, P.muted);
        }
        if (n > visible) {  // a thin scrollbar
            const int track = visible * lh, thumb = std::max(24, track * visible / n);
            const int ty = top + (track - thumb) * v.first / std::max(1, n - visible);
            g.fill({r.x + r.w + 4, top, 4, track}, P.surface);
            g.fill({r.x + r.w + 4, ty, 4, thumb}, P.muted);
        }
    }

    // The hints.
    if (hintsY < 0) return;
    Font& hf = g.font(P.mono, 20);
    constexpr int s = 30;
    int x = r.x;
    for (const auto& [bs, what] : v.hints) {
        for (Btn b : bs) {
            if (buttonIndex(b) >= 0) badge(g, x, hintsY, s, b, buttonColor(b, P), P.dark, P.bold);
            else badge(g, x, hintsY, s, b, P.text, P.bg, P.bold);
            x += s + 4;
        }
        x += 6 + g.draw(hf, x + 6, hintsY + (s - hf.lineH()) / 2, what, P.text) + 22;
    }
}

}  // namespace fam
