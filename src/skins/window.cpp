// Window: a desktop. A menu bar runs across the top of the screen (padshell
// and the app at the left, the battery and clock at the right), every app
// is a window with a title bar (three lights, its labels as the title) and
// a drop shadow, menus are dialog windows, and the buttons are bevelled
// keycaps that press in while held. Fields and tracks are sunken, the
// progress bars fill in chunks.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

constexpr int kTitleH = 36;

class Window : public BoxBase {
public:
    const char* name() const override { return "window"; }

protected:
    Color light(Color c) const { return mix(c, Color{255, 255, 255, c.a}, 0.45f); }
    Color dark(Color c) const { return mix(c, Color{0, 0, 0, c.a}, 0.5f); }
    Color frameC() const { return mix(P.raised, P.muted, 0.35f); }

    // A bevel: light along the top and left, dark along the bottom and right
    // (the other way round when sunken).
    void bevel(Gfx& g, Rect r, Color face, bool sunken, int t = 2) {
        g.fill(r, face);
        const Color hi = sunken ? dark(face) : light(face), lo = sunken ? light(face) : dark(face);
        g.fill({r.x, r.y, r.w, t}, hi);
        g.fill({r.x, r.y, t, r.h}, hi);
        g.fill({r.x, r.y + r.h - t, r.w, t}, lo);
        g.fill({r.x + r.w - t, r.y, t, r.h}, lo);
    }

    void chrome(Gfx& g, const ShellView& v) override {
        const int h = topY() + 22;
        g.fill({0, 0, Gfx::W, h}, P.surface);
        g.fill({0, h, Gfx::W, 1}, frameC());
        Font& bf = g.font(P.bold, 22), &f = g.font(P.mono, 22);
        const int ty = h - 12 - bf.lineH();
        int x = mx();
        // A small logo square, then the menus' names.
        g.fill({x, ty + 6, 18, 18}, P.letters);
        x += 30;
        x += g.draw(bf, x, ty, "padshell", P.text) + 26;
        if (!v.heading.empty()) x += g.draw(f, x, ty, v.heading, P.muted) + 26;
        int right = Gfx::W - mx();
        right -= g.draw(f, right - Gfx::measure(f, v.clock), ty, v.clock, P.text) + 22;
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            const std::string pct = std::to_string(v.battery) + "%";
            right -= g.draw(f, right - Gfx::measure(f, pct), ty, pct, P.muted) + 10;
            batteryIcon(g, {right - 30, ty + bf.lineH() / 2 - 7, 26, 14}, v.battery, P.muted, c);
            right -= 52;
        }
        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 18);
            const int w = Gfx::measure(t, v.toast) + 24;
            bevel(g, {right - w, ty, w, bf.lineH() + 4}, P.caps, false);
            g.draw(t, right - w + 12, ty + 2 + (bf.lineH() - t.lineH()) / 2, v.toast, P.dark);
        }
        (void)x;
    }

    int boxTop() const override { return topY() + 50; }
    Rect boxRect() const override {
        Rect b = BoxBase::boxRect();
        b.w -= 8;  // room for the shadow
        return b;
    }
    Rect inner(Rect b) const override {
        if (focus_) return BoxBase::inner(b);
        return {b.x + 24, b.y + kTitleH + 18, b.w - 48, b.h - kTitleH - 30};
    }

    void mainBox(Gfx& g, Rect b) override { win(g, b, !focus_); }
    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        win(g, b, true);
        labels(g, b, {{title, true}}, {});
    }

    // A window: a frame on a drop shadow, with a title bar unless in focus mode.
    void win(Gfx& g, Rect b, bool titleBar) {
        g.fill({b.x + 8, b.y + 8, b.w, b.h}, Color{0, 0, 0, (uint8_t)(P.light ? 40 : 130)});
        g.fill(b, frameC());
        g.fill({b.x + 2, b.y + 2, b.w - 4, b.h - 4}, P.bg);
        if (!titleBar) return;
        // The title bar, with its three lights.
        g.fill({b.x + 2, b.y + 2, b.w - 4, kTitleH}, P.surface);
        g.fill({b.x + 2, b.y + 2 + kTitleH, b.w - 4, 2}, frameC());
        const Color lights[3] = {P.commands, P.caps, P.symbols};
        for (int i = 0; i < 3; ++i)
            fillPoly(g, rounded({b.x + 18 + i * 24, b.y + 2 + kTitleH / 2 - 7, 14, 14}, 7), lights[i]);
    }

    // Labels as the window's title: its own in bold, then details with
    // dashes; the rest at the right of the bar.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 18), &f = g.font(P.mono, 18);
        const int y = b.y + 2 + (kTitleH - bf.lineH()) / 2;
        int x = b.x + 100;
        bool first = true;
        for (const Label& l : left) {
            if (!first) x += g.draw(f, x, y, " \xE2\x80\x94 ", P.muted);
            x += g.draw(l.accent ? bf : f, x, y, l.text, l.fill.a ? ink(l.fill, P) : l.accent ? P.text : P.muted);
            first = false;
        }
        int r = b.x + b.w - 20;
        for (const Label& l : right) {
            const int w = Gfx::measure(f, l.text);
            g.draw(f, r - w, y, l.text, l.fill.a ? ink(l.fill, P) : P.muted);
            r -= w + 24;
        }
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        bevel(g, r, fill, false);
        return 0;
    }

    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const int o = held ? 1 : 0;
        bevel(g, {x + o, y + o, s, s}, held ? dark(fill) : fill, held, 3);
        keyLabel(g, x + o, y + o, s, b, held ? P.text : P.dark);
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (strong) bevel(g, r, c, false);
        else bevel(g, r, P.surface, true);
    }

    void row(Gfx& g, Rect r, bool) override {
        g.fill(r, P.letters);
        g.fill({r.x, r.y + r.h - 2, r.w, 2}, dark(P.letters));
    }

    // A group box: a frame with an accent square at its corner.
    void card(Gfx& g, Rect r, Color accent) override {
        g.fill(r, frameC());
        g.fill({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, P.bg);
        g.fill({r.x + r.w - 20, r.y + 10, 10, 10}, accent);
    }

    void field(Gfx& g, Rect r) override { bevel(g, r, mix(P.bg, P.surface, 0.5f), true, 3); }

    // A sunken track that fills in chunks.
    void bar(Gfx& g, Rect r, float frac, Color c) override {
        bevel(g, r, P.bg, true, 2);
        const int w = (int)((r.w - 6) * std::clamp(frac, 0.0f, 1.0f));
        for (int x = 0; x < w; x += 12) g.fill({r.x + 3 + x, r.y + 3, std::min(9, w - x), r.h - 6}, c);
    }

    Color rule() const override { return frameC(); }
    int menuTop() const override { return kTitleH + 22; }

    void selection(Gfx& g, Rect r) override { g.fill({r.x - 4, r.y, r.w + 8, r.h}, P.letters); }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        bevel(g, {track.x - 2, track.y, 10, track.h}, P.surface, true, 1);
        bevel(g, {thumb.x - 2, thumb.y, 10, thumb.h}, P.raised, false, 2);
    }
};

}  // namespace

Skin* makeWindow() { return new Window; }
