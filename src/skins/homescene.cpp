// The home screen, shown at launch before any app is open: the same in
// every skin (in its palette), inside the skin's own frame.
#include <string>

#include "common.h"

namespace fam {

void homeScene(Gfx& g, Rect r, const HomeView& v, const Palette& P) {
    Font& big = g.font(P.bold, 72), &mf = g.font(P.mono, 26), &hf = g.font(P.mono, 22);
    const int total = big.lineH() + 16 + mf.lineH() + 56 + 34;
    int y = r.y + (r.h - total) / 2;
    const int cx = r.x + r.w / 2;
    g.drawCentered(big, cx, y, "padshell", ink(P.letters, P));
    y += big.lineH() + 16;
    g.drawCentered(mf, cx, y, "version " + v.version, P.muted);
    y += mf.lineH() + 56;

    // How to reach the apps: − (or A) opens the launcher.
    const int s = 34, gap = 10;
    const std::string what = "apps";
    const int w = s + gap + s + gap + Gfx::measure(hf, what);
    int x = cx - w / 2;
    badge(g, x, y, s, Minus, P.muted, P.dark, P.bold);
    x += s + gap;
    badge(g, x, y, s, confirmBtn(), buttonColor(confirmBtn(), P), P.dark, P.bold);
    x += s + gap;
    g.draw(hf, x, y + (s - hf.lineH()) / 2, what, P.text);
}

}  // namespace fam
