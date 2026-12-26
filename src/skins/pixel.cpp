// Pixel: an 8-bit role-playing game. Everything is a dialogue box with
// stepped corners and a thick light border, the battery is a row of hearts,
// the chosen item has a bobbing pointer, the buttons are chunky blocks that
// press down, and bars are health bars.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

class Pixel : public BoxBase {
public:
    const char* name() const override { return "pixel"; }

protected:
    Color panel() const override { return mix(P.bg, P.surface, 0.5f); }
    static Color shade(Color c) { return mix(c, Color{0, 0, 0, c.a}, 0.4f); }

    // A box whose corners are cut in two steps of `u`.
    static void steps(Gfx& g, Rect r, int u, Color c) {
        g.fill({r.x + 2 * u, r.y, r.w - 4 * u, u}, c);
        g.fill({r.x + u, r.y + u, r.w - 2 * u, u}, c);
        g.fill({r.x, r.y + 2 * u, r.w, r.h - 4 * u}, c);
        g.fill({r.x + u, r.y + r.h - 2 * u, r.w - 2 * u, u}, c);
        g.fill({r.x + 2 * u, r.y + r.h - u, r.w - 4 * u, u}, c);
    }
    static void framed(Gfx& g, Rect r, int u, Color border, Color fill) {
        steps(g, r, u, border);
        steps(g, {r.x + u, r.y + u, r.w - 2 * u, r.h - 2 * u}, u, fill);
    }

    // A picture from rows of characters ('#' in c, 'o' in c2), `u` px each.
    static void sprite(Gfx& g, int x, int y, int u, std::initializer_list<const char*> rows, Color c, Color c2) {
        int ry = y;
        for (const char* row : rows) {
            for (int i = 0; row[i]; ++i)
                if (row[i] != '.') g.fill({x + i * u, ry, u, u}, row[i] == 'o' ? c2 : c);
            ry += u;
        }
    }

    // One of five hearts: full, half or empty.
    void heart(Gfx& g, int x, int y, int halves, Color c) {
        const Color off = P.raised;
        const Color l = halves >= 1 ? c : off, r = halves >= 2 ? c : off;
        sprite(g, x, y, 3, {".#...", "####.", "####.", ".###.", "..##.", "...#."}, l, l);
        sprite(g, x, y, 3, {"....oo.", "....ooo", "....ooo", "....oo.", "....o..", "......."}, l, r);
        if (halves >= 1) g.fill({x + 3, y + 3, 3, 3}, mix(c, Color{255, 255, 255, 255}, 0.7f));
    }

    // The pointer, bobbing one step.
    void pointer(Gfx& g, int x, int cy, Color c) {
        const int bob = SDL_GetTicks() % 700 < 350 ? 0 : 3;
        sprite(g, x + bob, cy - 10, 3, {"#...", "##..", "###.", "####", "###.", "##..", "#..."}, c, c);
    }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 24);
        const int y = topY() - 2, x0 = mx();
        int x = x0 + g.draw(bf, x0, y, "padshell", ink(P.letters, P)) + 22;
        if (!v.heading.empty()) {
            pointer(g, x, y + bf.lineH() / 2, P.muted);
            x += 26;
            x += g.draw(bf, x, y, v.heading, P.text);
        }
        int right = Gfx::W - mx();
        right -= Gfx::measure(bf, v.clock);
        g.draw(bf, right, y, v.clock, P.text);
        if (v.battery >= 0) {
            const Color c = v.charging ? P.symbols : P.commands;
            right -= 24 + 5 * 25;
            const int halves = std::max(v.battery > 0 ? 1 : 0, (v.battery + 5) / 10);
            for (int i = 0; i < 5; ++i)
                heart(g, right + i * 25, y + bf.lineH() / 2 - 9, std::clamp(halves - 2 * i, 0, 2), c);
        }
        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 18);
            const std::string s = fitWidth(t, v.toast, right - 24 - x - 24 - 32);
            const int w = Gfx::measure(t, s) + 32;
            framed(g, {right - 24 - w, y - 3, w, bf.lineH() + 6}, 3, P.caps, P.bg);
            g.draw(t, right - 24 - w + 16, y + (bf.lineH() - t.lineH()) / 2, s, ink(P.caps, P));
        }
    }

    int boxTop() const override { return topY() + 58; }

    void mainBox(Gfx& g, Rect b) override { framed(g, b, 4, P.text, panel()); }

    // Name plates over the box's border.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& f = g.font(P.bold, 16);
        const int h = f.lineH() + 6, y = b.y - h / 2 + 2;
        auto plate = [&](int x, const Label& l) {
            const int w = Gfx::measure(f, l.text) + 24;
            if (l.fill.a) steps(g, {x, y, w, h}, 2, l.fill);
            else if (l.accent) steps(g, {x, y, w, h}, 2, P.letters);
            else framed(g, {x, y, w, h}, 2, P.muted, P.bg);
            g.draw(f, x + 12, y + 3, l.text, l.fill.a || l.accent ? P.dark : P.text);
            return w;
        };
        int x = b.x + 24;
        for (const Label& l : left)
            if (!l.text.empty()) x += plate(x, l) + 10;
        int r = b.x + b.w - 24;
        for (const Label& l : right) {
            if (l.text.empty()) continue;
            r -= Gfx::measure(f, l.text) + 24;
            plate(r, l);
            r -= 10;
        }
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        steps(g, r, 3, fill);
        return 0;
    }

    // A block with its side showing under it, pressed flat while held.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const int d = 4;
        if (!held) steps(g, {x, y + d, s, s - d}, 3, shade(fill));
        const int top = held ? y + d : y;
        steps(g, {x, top, s, s - d}, 3, held ? P.text : fill);
        keyLabel(g, x, top - d / 2.f, s, b, held ? P.bg : P.dark);
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (r.h > 80) {
            steps(g, {r.x - 6, r.y - 6, r.w + 12, r.h + 12}, 4, P.text);
            steps(g, r, 4, c);
            g.fill({r.x + 8, r.y + 4, r.w - 16, 4}, mix(c, Color{255, 255, 255, 255}, 0.5f));
        } else {
            steps(g, r, 3, strong ? c : P.surface);
        }
    }

    void row(Gfx& g, Rect r, bool) override {
        steps(g, r, 4, P.raised);
        pointer(g, r.x + 3, r.y + r.h / 2, P.letters);
    }
    Color rowInk() const override { return P.text; }

    void card(Gfx& g, Rect r, Color accent) override {
        framed(g, r, 4, mix(accent, panel(), 0.25f), mix(accent, P.bg, P.light ? 0.85f : 0.88f));
    }

    void field(Gfx& g, Rect r) override { framed(g, r, 4, P.letters, P.bg); }

    // A health bar: a border, and a lighter line along the filling.
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        steps(g, r, 2, P.raised);
        const Rect in{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        g.fill(in, P.bg);
        const int w = (int)(in.w * std::clamp(frac, 0.0f, 1.0f)) / 4 * 4;
        if (w <= 0) return;
        g.fill({in.x, in.y, w, in.h}, c);
        g.fill({in.x, in.y, w, 2}, mix(c, Color{255, 255, 255, 255}, 0.55f));
    }

    void selection(Gfx& g, Rect r) override { steps(g, {r.x - 10, r.y, r.w + 14, r.h}, 4, P.raised); }
    Color linkSelInk() const override { return P.text; }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        g.fill({track.x, track.y, 8, track.h}, P.surface);
        steps(g, {thumb.x - 2, thumb.y, 12, thumb.h}, 2, P.letters);
    }
    const char* bulletGlyph() const override { return "\xE2\x96\xAA"; }  // ▪
};

}  // namespace

Skin* makePixel() { return new Pixel; }
