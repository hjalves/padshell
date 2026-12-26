// Rail: the chrome in a column down the left instead of along the top:
// padshell, the app's name in large letters, messages, and a big clock and
// the battery at its foot, with an accent edge. Apps sit on a quiet panel
// beside it with an accent stripe, their labels as small text over it; the
// buttons are keys marked by a bar in their colour; the status line runs
// the full width under the rail. Focus mode hides the rail.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

constexpr int kRailW = 250;

class Rail : public BoxBase {
public:
    const char* name() const override { return "rail"; }

protected:
    void chrome(Gfx& g, const ShellView& v) override {
        const int bottom = statusY() - 28, x = 30, w = kRailW - 2 * x;
        g.fill({0, 0, kRailW, bottom}, P.surface);
        g.fill({kRailW, 0, 4, bottom}, P.letters);
        int y = topY();
        g.draw(g.font(P.bold, 24), x, y, "padshell", ink(P.letters, P));
        y += 46;
        Font& big = g.font(P.bold, 40);
        for (const std::string& l : fitLines(big, v.heading, w, 2)) {
            g.draw(big, x, y, l, P.text);
            y += big.lineH();
        }
        y += 20;
        if (!v.toast.empty()) {
            g.fill({x, y, 4, 4}, P.caps);
            Font& t = g.font(P.mono, 18);
            for (const std::string& l : fitLines(t, v.toast, w - 14, 5)) {
                g.draw(t, x + 14, y - 8, l, ink(P.caps, P));
                y += t.lineH() + 2;
            }
        }
        Font& clock = g.font(P.bold, 50);
        const int cy = bottom - 28 - clock.lineH();
        g.draw(clock, x, cy, v.clock, P.text);
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            batteryIcon(g, {x, cy - 24, 32, 16}, v.battery, P.muted, c);
            g.draw(g.font(P.mono, 18), x + 44, cy - 28, std::to_string(v.battery) + "%",
                   v.charging || v.battery <= 15 ? ink(c, P) : P.muted);
        }
    }

    Rect boxRect() const override {
        if (focus_) return BoxBase::boxRect();
        const int x = kRailW + 40, top = topY() + 34;
        return {x, top, Gfx::W - mx() - x, statusY() - 28 - top};
    }
    Rect inner(Rect b) const override { return {b.x + 26, b.y + 22, b.w - 46, b.h - 34}; }

    Color panel() const override { return mix(P.bg, P.surface, 0.55f); }
    void mainBox(Gfx& g, Rect b) override {
        g.fill(b, panel());
        g.fill({b.x, b.y, 4, b.h}, P.letters);
    }

    // Small text over the panel: its own in the accent, details after dots.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 18), &f = g.font(P.mono, 18);
        const int y = b.y - 30;
        int x = b.x;
        bool first = true;
        for (const Label& l : left) {
            if (!first) x += g.draw(f, x, y, "  \xC2\xB7  ", P.muted);
            x += g.draw(l.accent ? bf : f, x, y, l.text, l.fill.a ? ink(l.fill, P) : l.accent ? ink(P.letters, P) : P.muted);
            first = false;
        }
        int r = b.x + b.w;
        for (const Label& l : right) {
            const int w = Gfx::measure(f, l.text);
            g.draw(f, r - w, y, l.text, l.fill.a ? ink(l.fill, P) : P.muted);
            r -= w + 30;
        }
    }

    // Tags: a raised plate with a bar in their colour.
    int tagShape(Gfx& g, Rect r, Color fill) override {
        g.fill(r, P.raised);
        g.fill({r.x, r.y, 5, r.h}, fill);
        return 0;
    }
    Color tagInk(Color, Color) const override { return P.text; }

    // Keys: a plate with the label, a bar in the button's colour under it;
    // all in the colour while held.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        if (held) {
            g.fill({x, y, s, s}, fill);
            keyLabel(g, x, y - 1, s, b, P.dark);
        } else {
            g.fill({x, y, s, s}, P.raised);
            g.fill({x, y + s - 5, s, 5}, fill);
            keyLabel(g, x, y - 2, s, b, ink(fill, P));
        }
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (strong) g.fill(r, c);
        else g.fill({r.x + 4, r.y + r.h - 4, r.w - 8, 4}, withAlpha(c, 110));
    }

    void row(Gfx& g, Rect r, bool) override {
        g.fill(r, P.raised);
        g.fill({r.x, r.y, 6, r.h}, P.letters);
    }
    Color rowInk() const override { return P.text; }

    void card(Gfx& g, Rect r, Color accent) override {
        g.fill(r, P.raised);
        g.fill({r.x, r.y, r.w, 4}, accent);
    }

    void field(Gfx& g, Rect r) override {
        g.fill(r, P.bg);
        g.fill({r.x, r.y + r.h - 3, r.w, 3}, P.letters);
    }

    // A thin line through the middle of the row.
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        const Rect l{r.x, r.y + r.h / 2 - 2, r.w, 4};
        g.fill(l, P.raised);
        const int w = (int)(l.w * std::clamp(frac, 0.0f, 1.0f));
        if (w > 0) g.fill({l.x, l.y, w, l.h}, c);
    }

    Color rule() const override { return P.raised; }

    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        g.fill(b, P.surface);
        g.fill({b.x, b.y, 4, b.h}, P.letters);
        // Its label goes where the app's is: the strip over the box is the
        // menu's while it's open (opaque, so the app's label doesn't show).
        const Rect box = boxRect();
        g.fill({box.x, box.y - 34, box.w, 30}, P.bg);
        labels(g, b, {{title, true}}, {});
    }

    void selection(Gfx& g, Rect r) override {
        g.fill({r.x - 8, r.y, r.w + 12, r.h}, P.raised);
        g.fill({r.x - 8, r.y, 4, r.h}, P.letters);
    }
    Color linkSelInk() const override { return P.text; }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        g.fill({track.x + 2, track.y, 2, track.h}, P.raised);
        g.fill({thumb.x, thumb.y, 6, thumb.h}, P.muted);
    }
};

}  // namespace

Skin* makeRail() { return new Rail; }
