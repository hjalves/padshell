// Tui: a text-mode program. The chrome is one inverse line that reads as a
// shell prompt (padshell:~/files), apps are panels in double-line frames
// with their labels set into the frame, menus are dialogs on a dithered
// shadow, the buttons are [A] in brackets, and bars fill cell by cell over a
// row of dots. The lines are drawn, not typed, so every font gets them whole.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

class Tui : public BoxBase {
public:
    const char* name() const override { return "tui"; }

    // The forecast is drawn on the panel, not on the background.
    void weather(Gfx& g, Rect, const WeatherView& v) override {
        const Rect r = appPanel(g, "weather", v.hints);
        Palette p = P;
        p.bg = panel();
        weatherScene(g, r, v, p);
    }

protected:
    Color panel() const { return mix(P.bg, P.surface, 0.5f); }
    Color lineC() const { return mix(P.raised, P.muted, 0.6f); }

    // The half-tone of ░: a 2 px dot every 4, each other row shifted.
    void dither(Gfx& g, Rect r, Color c) {
        Mesh m;
        const SDL_Color sc = sdl(c, c.a);
        for (int y = 0, k = 0; y + 2 <= r.h; y += 4, ++k)
            for (int x = k % 2 * 2; x + 2 <= r.w; x += 4) {
                const float a = r.x + x, b = r.y + y;
                m.quad({a, b}, {a + 2, b}, {a + 2, b + 2}, {a, b + 2}, sc, sc);
            }
        m.draw(g);
    }

    // ╔═╗: two lines.
    void doubleFrame(Gfx& g, Rect b, Color c) {
        g.outline(b, c, 2);
        g.outline({b.x + 6, b.y + 6, b.w - 12, b.h - 12}, c, 2);
    }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 22);
        const Rect r{mx(), topY() - 4, Gfx::W - 2 * mx(), bf.lineH() + 4};
        g.fill(r, P.letters);
        const int ty = r.y + 2, cw = bf.cellW();
        int x = r.x + cw;
        x += g.draw(bf, x, ty, "padshell:~" + (v.heading.empty() ? "" : "/" + v.heading), P.dark);
        if (blinkOn()) g.fill({x + 4, ty + 4, cw, bf.lineH() - 8}, P.dark);
        x += 3 * cw;
        int right = r.x + r.w - cw;
        right -= Gfx::measure(bf, v.clock);
        g.draw(bf, right, ty, v.clock, P.dark);
        if (v.battery >= 0) {
            // 82%, with a + while charging.
            const std::string pct = std::to_string(v.battery) + (v.charging ? "%+" : "%");
            right -= Gfx::measure(bf, pct) + 2 * cw;
            // Low: its own block, in the warning colour.
            if (v.battery <= 15 && !v.charging) {
                g.fill({right - 8, r.y, Gfx::measure(bf, pct) + 16, r.h}, P.dark);
                g.draw(bf, right, ty, pct, P.commands);
            } else {
                g.draw(bf, right, ty, pct, P.dark);
            }
        }
        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 18);
            const std::string s = fitWidth(t, v.toast, right - 2 * cw - x - 24);
            const int w = Gfx::measure(t, s) + 24;
            right -= w + 2 * cw;
            g.fill({right, r.y, w, r.h}, P.dark);
            g.draw(t, right + 12, r.y + (r.h - t.lineH()) / 2, s, P.light ? P.bg : P.caps);
        }
    }

    int boxTop() const override { return topY() + 50; }
    Rect inner(Rect b) const override { return {b.x + 28, b.y + 26, b.w - 56, b.h - 44}; }

    void mainBox(Gfx& g, Rect b) override {
        g.fill(b, panel());
        doubleFrame(g, b, lineC());
    }

    // Set into the frame's top line, which stops either side of them.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 18), &f = g.font(P.mono, 18);
        const int y = b.y + 4 - bf.lineH() / 2;
        auto put = [&](int x, const Label& l) {
            Font& lf = l.accent || l.fill.a ? bf : f;
            const int w = Gfx::measure(lf, l.text) + 20;
            g.fill({x, b.y - 1, w, 10}, panel());
            g.fill({x, b.y - 12, w, 12}, P.bg);
            g.fill({x - 2, b.y, 2, 8}, lineC());
            g.fill({x + w, b.y, 2, 8}, lineC());
            g.draw(lf, x + 10, y, l.text, l.fill.a ? ink(l.fill, P) : l.accent ? ink(P.letters, P) : P.text);
            return w;
        };
        int x = b.x + 28;
        for (const Label& l : left)
            if (!l.text.empty()) x += put(x, l) + 16;
        int r = b.x + b.w - 28;
        for (const Label& l : right) {
            if (l.text.empty()) continue;
            const int w = Gfx::measure(l.accent || l.fill.a ? bf : f, l.text) + 20;
            put(r - w, l);
            r -= w + 16;
        }
    }

    // [A]: brackets in the button's colour; inverse while held.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const Color c = ink(fill, P);
        if (held) {
            g.fill({x, y, s, s}, fill);
            keyLabel(g, x, y, s, b, P.dark);
            return s;
        }
        const int t = 2, arm = std::max(5, s / 5), top = y + 2, h = s - 4;
        for (int side : {0, 1}) {
            g.fill({side ? x + s - t : x, top, t, h}, c);
            const int ax = side ? x + s - arm : x;
            g.fill({ax, top, arm, t}, c);
            g.fill({ax, top + h - t, arm, t}, c);
        }
        keyLabel(g, x, y, s, b, c);
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (strong) g.fill(r, c);
    }

    // Inverse, with a pointer in front.
    void row(Gfx& g, Rect r, bool) override {
        g.fill(r, P.letters);
        g.arrow(r.x + 10, r.y + r.h / 2.f, 10, Dir::Right, P.dark);
    }

    // ┌─┐ in the accent.
    void card(Gfx& g, Rect r, Color accent) override {
        g.fill(r, panel());
        g.outline(r, accent, 2);
    }

    void field(Gfx& g, Rect r) override {
        g.fill(r, P.surface);
        g.outline(r, P.letters, 2);
    }

    // ████····
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        constexpr int kCell = 12;
        const int n = std::max(1, r.w / kCell), on = (int)std::ceil(n * std::clamp(frac, 0.0f, 1.0f));
        if (on > 0) g.fill({r.x, r.y, on * kCell, r.h}, c);
        Mesh m;
        const SDL_Color sc = sdl(P.muted, 150);
        for (int i = on; i < n; ++i) {
            const float x = r.x + i * kCell + kCell / 2 - 1, y = r.y + r.h / 2 - 1;
            m.quad({x, y}, {x + 2, y}, {x + 2, y + 2}, {x, y + 2}, sc, sc);
        }
        if (on < n) m.draw(g);
    }

    Color rule() const override { return lineC(); }

    // A dialog on a dithered shadow.
    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        g.fill({b.x + 14, b.y + 14, b.w, b.h}, P.bg);
        dither(g, {b.x + 14, b.y + b.h, b.w, 14}, P.muted);
        dither(g, {b.x + b.w, b.y + 14, 14, b.h - 14}, P.muted);
        g.fill(b, panel());
        doubleFrame(g, b, P.letters);
        labels(g, b, {{title, true}}, {});
    }

    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        dither(g, {track.x - 2, track.y, 10, track.h}, lineC());
        g.fill({thumb.x - 2, thumb.y, 10, thumb.h}, P.letters);
    }
    const char* bulletGlyph() const override { return "*"; }
};

}  // namespace

Skin* makeTui() { return new Tui; }
