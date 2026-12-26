// Paper: a notebook on a desk. Apps are a page of dotted paper with punched
// holes and a margin line, their labels are index tabs along its top edge,
// the chosen item is marked with a highlighter, the launcher's tiles are
// sticky notes (the selected one taped on), the buttons are stickers put on
// not quite straight, and bars are scribbled in.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

constexpr int kHolesW = 48;  // the punched strip down the page's left side

class Paper : public BoxBase {
public:
    const char* name() const override { return "paper"; }

protected:
    Color panel() const override { return mix(P.bg, P.surface, P.light ? 0.35f : 0.75f); }

    // A square turned by `deg` around its middle.
    static std::vector<Pt> turned(Rect r, float deg) {
        const float a = deg * 0.0174533f, c = std::cos(a), s = std::sin(a);
        const float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f, w = r.w / 2.f, h = r.h / 2.f;
        std::vector<Pt> out;
        for (auto [x, y] : {Pt{-w, -h}, Pt{w, -h}, Pt{w, h}, Pt{-w, h}})
            out.push_back({cx + x * c - y * s, cy + x * s + y * c});
        return out;
    }
    // A highlighter's stroke: leaning ends, not quite level.
    static void swash(Gfx& g, Rect r, Color c) {
        const float x = r.x, y = r.y, w = r.w, h = r.h;
        fillPoly(g, {{x + 7, y + 2}, {x + w * 0.6f, y}, {x + w, y + 1}, {x + w - 8, y + h - 1}, {x + w * 0.3f, y + h}, {x, y + h - 2}}, c);
    }
    static void tape(Gfx& g, int cx, int y, int w, Color c) { fillPoly(g, turned({cx - w / 2, y, w, 18}, -3), c); }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 24), &f = g.font(P.mono, 22);
        const int y = topY() - 10, x0 = mx();
        const int bw = Gfx::measure(bf, "padshell");
        swash(g, {x0, y + 2, bw + 28, bf.lineH() - 2}, P.letters);
        g.draw(bf, x0 + 14, y, "padshell", P.dark);
        int x = x0 + bw + 48;
        if (!v.heading.empty()) {
            const int w = g.draw(bf, x, y, v.heading, P.text);
            scribble(g, x - 2, y + bf.lineH() - 1, w + 4, 2, 9, 2, ink(P.letters, P));
            x += w + 24;
        }
        int right = Gfx::W - mx();
        right -= Gfx::measure(bf, v.clock);
        g.draw(bf, right, y, v.clock, P.text);
        if (v.battery >= 0) {
            const std::string pct = std::to_string(v.battery) + "%";
            right -= Gfx::measure(f, pct) + 24;
            g.draw(f, right, y + (bf.lineH() - f.lineH()) / 2, pct,
                   v.charging || v.battery <= 15 ? ink(batteryColor(P, v.battery, v.charging, P.muted), P) : P.muted);
        }
        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 18);
            const std::string s = fitWidth(t, v.toast, right - 24 - x - 32);
            const int w = Gfx::measure(t, s) + 32;
            fillPoly(g, turned({right - 24 - w, y, w, bf.lineH() + 2}, -0.5f), P.caps);
            g.draw(t, right - 24 - w + 16, y + 1 + (bf.lineH() - t.lineH()) / 2, s, P.dark);
        }
    }

    // A line drawn back and forth, `amp` high, a peak every `step`.
    static void scribble(Gfx& g, float x, float cy, float w, float amp, float step, float thick, Color c) {
        Mesh m;
        const SDL_Color sc = sdl(c, c.a);
        float px = x, py = cy;
        int k = 0;
        while (px < x + w) {
            const float nx = std::min(x + w, px + step), ny = cy + (k % 2 ? amp : -amp) * (0.7f + 0.3f * hash01(k, 7));
            m.line(px, py, nx, ny, thick, sc, sc);
            px = nx, py = ny, ++k;
        }
        m.draw(g);
    }

    int boxTop() const override { return topY() + 62; }
    Rect boxRect() const override {
        Rect b = BoxBase::boxRect();
        b.w -= 8;  // the pages under it
        b.h -= 4;
        return b;
    }
    Rect inner(Rect b) const override { return {b.x + kHolesW + 20, b.y + 20, b.w - kHolesW - 44, b.h - 30}; }

    void sheet(Gfx& g, Rect b, Color c) {
        g.fill({b.x + 8, b.y + 8, b.w, b.h}, mix(P.raised, P.bg, 0.45f));
        g.fill({b.x + 4, b.y + 4, b.w, b.h}, mix(P.raised, P.bg, 0.1f));
        g.fill(b, c);
    }

    void mainBox(Gfx& g, Rect b) override {
        sheet(g, b, panel());
        // The dots.
        Mesh m;
        const SDL_Color dot = sdl(P.muted, P.light ? 90 : 60);
        for (int y = b.y + 24; y < b.y + b.h - 8; y += 28)
            for (int x = b.x + kHolesW + 28; x < b.x + b.w - 8; x += 28) {
                const float a = x, c = y;
                m.quad({a, c}, {a + 2, c}, {a + 2, c + 2}, {a, c + 2}, dot, dot);
            }
        m.draw(g);
        // The holes and the margin.
        const int n = std::max(3, b.h / 84);
        for (int i = 0; i < n; ++i) {
            const int cy = b.y + b.h * (2 * i + 1) / (2 * n);
            softRect(g, {b.x + 14, cy - 10, 20, 20}, 10, P.raised);
            softRect(g, {b.x + 15, cy - 8, 18, 18}, 9, P.bg);
        }
        g.fill({b.x + kHolesW, b.y, 2, b.h}, withAlpha(P.letters, 150));
    }

    // Index tabs standing on the page's top edge.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 16);
        const int h = bf.lineH() + 2, y = b.y - h;
        auto tab = [&](int x, const Label& l) {
            const int w = Gfx::measure(bf, l.text) + 32;
            const Color c = l.fill.a ? l.fill : l.accent ? P.letters : P.raised;
            const float a = x, t = y, e = x + w, d = b.y;
            fillPoly(g, {{a + 8, t}, {e - 8, t}, {e, d}, {a, d}}, c);
            g.draw(bf, x + 16, y + 1, l.text, l.fill.a || l.accent ? P.dark : P.text);
            return w;
        };
        int x = b.x + kHolesW;
        for (const Label& l : left)
            if (!l.text.empty()) x += tab(x, l) + 4;
        int r = b.x + b.w - 16;
        for (const Label& l : right) {
            if (l.text.empty()) continue;
            r -= Gfx::measure(bf, l.text) + 32;
            tab(r, l);
            r -= 4;
        }
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        swash(g, r, fill);
        return 0;
    }

    // Stickers, each button's always at the same tilt.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const float deg = (hash01(buttonIndex(b) + 3, 11) - 0.5f) * 14;
        const Rect r{x + 1, y + 1, s - 2, s - 2};
        if (!held) {
            fillPoly(g, turned({r.x + 2, r.y + 2, r.w, r.h}, deg), withAlpha(P.dark, P.light ? 70 : 160));
            fillPoly(g, turned(r, deg), fill);
        } else {
            fillPoly(g, turned(r, 0), P.text);
        }
        keyLabel(g, x, y, s, b, held ? P.bg : P.dark);
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (r.h > 80) {
            note(g, {r.x - 3, r.y - 8, r.w + 6, r.h + 10}, c);
            tape(g, r.x + r.w / 2, r.y - 17, std::min(90, r.w / 2), mix(P.text, c, 0.25f));
        } else if (strong) {
            fillPoly(g, turned(r, -2), c);
        } else {
            g.fill({r.x + 4, r.y + r.h - 3, r.w - 8, 2}, withAlpha(c, 130));
        }
    }

    // A sticky note, its corner turned up.
    void note(Gfx& g, Rect r, Color c) {
        const float x = r.x, y = r.y, w = r.w, h = r.h, k = std::min(22, r.h / 5);
        fillPoly(g, {{x + 5, y + 5}, {x + w + 4, y + 5}, {x + w + 4, y + h - k + 4}, {x + w - k + 4, y + h + 4}, {x + 5, y + h + 4}},
                 withAlpha({0, 0, 0, 255}, P.light ? 35 : 120));
        fillPoly(g, {{x, y}, {x + w, y}, {x + w, y + h - k}, {x + w - k, y + h}, {x, y + h}}, c);
        g.triangle(x + w, y + h - k, x + w - k, y + h, x + w - k, y + h - k, mix(c, P.light ? P.text : P.dark, 0.35f));
    }
    void card(Gfx& g, Rect r, Color accent) override {
        note(g, r, same(accent, P.letters) ? P.surface : mix(accent, P.surface, P.light ? 0.6f : 0.72f));
    }

    void row(Gfx& g, Rect r, bool) override { swash(g, r, P.letters); }

    // A box drawn with a pen, the ends of the lines crossing.
    void field(Gfx& g, Rect r) override {
        g.fill(r, P.bg);
        const Color c = ink(P.letters, P);
        g.fill({r.x - 5, r.y, r.w + 9, 2}, c);
        g.fill({r.x - 3, r.y + r.h - 2, r.w + 8, 2}, c);
        g.fill({r.x, r.y - 4, 2, r.h + 9}, c);
        g.fill({r.x + r.w - 2, r.y - 5, 2, r.h + 8}, c);
    }

    // A pencil line, scribbled over as far as it's filled.
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        const float cy = r.y + r.h / 2.f;
        g.fill({r.x, (int)cy, r.w, 1}, P.muted);
        const float w = r.w * std::clamp(frac, 0.0f, 1.0f);
        if (w > 1) scribble(g, r.x, cy, w, r.h / 2.f - 1, 5, 2.5f, c);
    }

    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        sheet(g, b, P.surface);
        labels(g, {b.x - kHolesW + 20, b.y, b.w, b.h}, {{title, true}}, {});
        tape(g, b.x + b.w - 70, b.y - 9, 90, mix(P.muted, P.surface, 0.3f));
    }

    void selection(Gfx& g, Rect r) override { swash(g, {r.x - 10, r.y, r.w + 14, r.h}, P.letters); }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        g.fill({track.x + 3, track.y, 1, track.h}, P.muted);
        swash(g, {thumb.x - 1, thumb.y, 9, thumb.h}, P.letters);
    }
    const char* bulletGlyph() const override { return "-"; }
};

}  // namespace

Skin* makePaper() { return new Paper; }
