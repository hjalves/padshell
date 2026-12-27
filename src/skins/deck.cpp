// Deck: a hi-fi rack. The chrome is a faceplate with the app's name and the
// clock in lit displays and the battery as a row of LEDs; apps are the
// screen of a unit under it, screwed into the rack, with its labels printed
// on the bezel beside small lamps. The buttons are lit from behind, and bars
// are LED meters.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

constexpr int kBezel = 14, kBezelTop = 32;

class Deck : public BoxBase {
public:
    const char* name() const override { return "deck"; }

protected:
    static Color lift(Color c, float t) { return mix(c, Color{255, 255, 255, c.a}, t); }
    static Color sink(Color c, float t) { return mix(c, Color{0, 0, 0, c.a}, t); }
    // The screens' glass: the background with a little of the accent in it.
    Color panel() const override { return mix(P.bg, P.letters, P.light ? 0.04f : 0.05f); }

    static void vgrad(Gfx& g, Rect r, Color top, Color bottom) { g.gradient(r, top, top, bottom, bottom); }

    // A metal plate, lit from above.
    void plate(Gfx& g, Rect r) {
        vgrad(g, r, mix(P.raised, P.surface, 0.2f), mix(P.surface, P.raised, 0.15f));
        g.fill({r.x, r.y, r.w, 1}, mix(P.raised, P.muted, 0.6f));
        g.fill({r.x, r.y + r.h - 2, r.w, 2}, sink(P.surface, 0.45f));
    }
    void screw(Gfx& g, int cx, int cy, float a) {
        softRect(g, {cx - 6, cy - 6, 12, 12}, 6, sink(P.raised, 0.4f));
        softRect(g, {cx - 5, cy - 5, 10, 10}, 5, mix(P.raised, P.muted, 0.6f));
        Mesh m;
        const SDL_Color c = sdl(sink(P.raised, 0.6f), 255);
        m.line(cx - 4 * std::cos(a), cy - 4 * std::sin(a), cx + 4 * std::cos(a), cy + 4 * std::sin(a), 2, c, c);
        m.draw(g);
    }
    // A sunken display.
    void glass(Gfx& g, Rect r) {
        g.fill({r.x - 2, r.y - 2, r.w + 4, r.h + 4}, sink(P.surface, P.light ? 0.3f : 0.6f));
        g.fill({r.x - 2, r.y + r.h + 1, r.w + 4, 1}, mix(P.raised, P.muted, 0.6f));
        g.fill(r, panel());
    }
    void lamp(Gfx& g, int cx, int cy, Color c, bool on) {
        if (on && !P.light) g.radial(cx, cy, 14, withAlpha(c, 110), withAlpha(c, 0));
        softRect(g, {cx - 4, cy - 4, 8, 8}, 4, on ? c : sink(P.raised, 0.3f));
    }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 20), &df = g.font(P.bold, 22);
        const Rect r{mx(), topY() - 14, Gfx::W - 2 * mx(), 52};
        plate(g, r);
        screw(g, r.x + 16, r.y + r.h / 2, 0.6f);
        screw(g, r.x + r.w - 16, r.y + r.h / 2, 2.1f);
        const int cy = r.y + r.h / 2, dh = 32, dy = cy - dh / 2, ty = cy - df.lineH() / 2;
        int x = r.x + 40;
        x += g.draw(bf, x, cy - bf.lineH() / 2, "padshell", P.text) + 24;

        int right = r.x + r.w - 40;
        const int cw = Gfx::measure(df, v.clock) + 24;
        glass(g, {right - cw, dy, cw, dh});
        g.draw(df, right - cw + 12, ty, v.clock, ink(P.letters, P));
        right -= cw + 22;
        if (v.battery >= 0) {
            // Ten LEDs: red, yellow, then green.
            const int on = std::clamp((v.battery + 9) / 10, 0, 10);
            right -= 10 * 9;
            for (int i = 0; i < 10; ++i) {
                const Color c = i < 2 ? P.commands : i < 4 ? P.caps : P.symbols;
                const bool lit = i < on || (v.charging && i == on && blinkOn());
                g.fill({right + i * 9, cy - 8, 6, 16}, lit ? c : mix(c, P.surface, 0.82f));
            }
            right -= 22;
        }
        // The main display: the app, or a message running in its place.
        const bool toast = !v.toast.empty();
        const std::string text = toast ? v.toast : v.heading.empty() ? "ready" : v.heading;
        const Rect d{x, dy, right - x, dh};
        glass(g, d);
        Font& tf = toast ? g.font(P.bold, 18) : df;
        g.draw(tf, d.x + 14, cy - tf.lineH() / 2, fitWidth(tf, text, d.w - 28), ink(toast ? P.caps : P.letters, P));
    }

    int boxTop() const override { return topY() + 48; }
    Rect inner(Rect b) const override {
        if (focus_) return BoxBase::inner(b);
        return {b.x + kBezel + 18, b.y + kBezelTop + 14, b.w - 2 * kBezel - 36, b.h - kBezelTop - kBezel - 22};
    }

    void mainBox(Gfx& g, Rect b) override {
        if (focus_) {
            g.fill(b, panel());
            g.outline(b, P.raised, 2);
            return;
        }
        unit(g, b);
        screw(g, b.x + 16, b.y + kBezelTop / 2, 0.3f);
        screw(g, b.x + b.w - 16, b.y + kBezelTop / 2, 1.2f);
    }
    void unit(Gfx& g, Rect b) {
        plate(g, b);
        glass(g, {b.x + kBezel, b.y + kBezelTop, b.w - 2 * kBezel, b.h - kBezelTop - kBezel});
    }

    // Printed on the bezel, a lamp by the unit's own and by the coloured ones.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 16), &f = g.font(P.mono, 16);
        const int cy = focus_ ? b.y : b.y + kBezelTop / 2, y = cy - bf.lineH() / 2;
        int x = b.x + 44;
        for (const Label& l : left) {
            if (l.accent) lamp(g, x, cy, P.letters, true), x += 14;
            x += g.draw(l.accent ? bf : f, x, y, l.text, l.accent ? P.text : P.muted) + 24;
        }
        int r = b.x + b.w - 40;
        for (const Label& l : right) {
            Font& lf = l.fill.a ? bf : f;
            r -= Gfx::measure(lf, l.text);
            g.draw(lf, r, y, l.text, l.fill.a ? P.text : P.muted);
            if (l.fill.a) r -= 14, lamp(g, r, cy, l.fill, true);
            r -= 24;
        }
    }

    // Lit from behind: brighter at the top, a dark rim around it.
    void lit(Gfx& g, Rect r, Color c, int rim) {
        g.fill(r, sink(P.surface, P.light ? 0.5f : 0.7f));
        const Rect in{r.x + rim, r.y + rim, r.w - 2 * rim, r.h - 2 * rim};
        vgrad(g, in, lift(c, 0.25f), sink(c, 0.18f));
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        if (same(fill, P.surface)) {
            g.fill(r, sink(P.surface, P.light ? 0.2f : 0.7f));
            vgrad(g, {r.x + 2, r.y + 2, r.w - 4, r.h - 4}, P.raised, P.surface);
        } else {
            lit(g, r, fill, 2);
        }
        return 0;
    }

    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        if (held) g.radial(x + s / 2.f, y + s / 2.f, s, withAlpha(fill, 150), withAlpha(fill, 0));
        lit(g, {x, y, s, s}, held ? lift(fill, 0.5f) : fill, 2);
        keyLabel(g, x, held ? y + 1 : y, s, b, P.dark);
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (r.h > 80) {
            const float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f;
            if (!P.light) g.radial(cx, cy, std::max(r.w, r.h) * 0.85f, withAlpha(c, 130), withAlpha(c, 0));
            lit(g, {r.x - 3, r.y - 3, r.w + 6, r.h + 6}, c, 3);
        } else if (strong) {
            lit(g, r, c, 1);
        } else {
            g.fill(r, mix(c, P.bg, 0.85f));
        }
    }

    void row(Gfx& g, Rect r, bool) override { lit(g, r, P.letters, 0); }

    // A button that isn't lit, its lamp in its colour.
    void card(Gfx& g, Rect r, Color accent) override {
        g.fill(r, sink(P.surface, P.light ? 0.3f : 0.7f));
        const Rect in{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        vgrad(g, in, P.raised, mix(P.surface, P.raised, 0.2f));
        g.fill({in.x, in.y, in.w, 1}, mix(P.raised, P.muted, 0.6f));
        if (!same(accent, P.letters)) g.fill({r.x + 14, r.y + r.h - 9, r.w - 28, 3}, accent);
    }

    void field(Gfx& g, Rect r) override {
        glass(g, r);
        g.outline(r, P.letters, 1);
    }

    // LEDs, the unlit ones still showing.
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        constexpr int kLed = 12;
        const int n = std::max(1, r.w / kLed), on = (int)std::ceil(n * std::clamp(frac, 0.0f, 1.0f));
        const Color off = mix(c, P.bg, 0.82f);
        Mesh m;
        for (int i = 0; i < n; ++i) {
            const float x = r.x + i * kLed, y = r.y, w = kLed - 3, h = r.h;
            const SDL_Color s = sdl(i < on ? c : off, 255);
            m.quad({x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}, s, s);
        }
        m.draw(g);
    }

    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        g.fill({b.x + 8, b.y + 8, b.w, b.h + 6}, withAlpha({0, 0, 0, 255}, P.light ? 40 : 150));
        unit(g, {b.x, b.y, b.w, b.h + 6});
        labels(g, {b.x - 14, b.y, b.w, b.h}, {{title, true}}, {});
    }
    int menuTop() const override { return kBezelTop + 14; }

    void selection(Gfx& g, Rect r) override { lit(g, {r.x - 6, r.y, r.w + 10, r.h}, P.letters, 0); }
    // A fader.
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        g.fill({track.x + 2, track.y, 3, track.h}, sink(P.surface, P.light ? 0.3f : 0.6f));
        const Rect k{thumb.x - 3, thumb.y, 13, thumb.h};
        vgrad(g, k, mix(P.raised, P.muted, 0.5f), P.raised);
        g.fill({k.x, k.y + k.h / 2 - 1, k.w, 2}, P.letters);
    }
};

}  // namespace

Skin* makeDeck() { return new Deck; }
