// Pebble: everything rounded, like the menus of a handheld console. The
// chrome is a row of pills floating over the app (the brand and the app at
// the left, the battery and clock at the right), apps sit on one large
// soft-cornered panel without lines, and the buttons are drawn as they feel
// on the controller: round face buttons, a square-ish D-pad, wide shoulders.
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

constexpr int kHeadH = 32;  // the labels' row inside the panel

// A rounded rectangle with a one-pixel soft edge (plain geometry isn't
// anti-aliased, which shows on curves).
void soft(Gfx& g, Rect r, float rad, Color c) {
    if (r.w <= 0 || r.h <= 0) return;
    const std::vector<Pt> pts = rounded(r, rad);
    const int n = (int)pts.size();
    const float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f;
    const float ix = (r.w - 1.f) / r.w, iy = (r.h - 1.f) / r.h, ox = (r.w + 1.f) / r.w, oy = (r.h + 1.f) / r.h;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.reserve(2 * n);
    idx.reserve(9 * n);
    for (const Pt& p : pts) {
        v.push_back({{cx + (p.x - cx) * ix, cy + (p.y - cy) * iy}, sdl(c, c.a), {0, 0}});
        v.push_back({{cx + (p.x - cx) * ox, cy + (p.y - cy) * oy}, sdl(c, 0), {0, 0}});
    }
    for (int i = 1; i + 1 < n; ++i) idx.insert(idx.end(), {0, 2 * i, 2 * (i + 1)});
    for (int i = 0; i < n; ++i) {
        const int a = 2 * i, b = 2 * ((i + 1) % n);
        idx.insert(idx.end(), {a, a + 1, b, b, a + 1, b + 1});
    }
    g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
}

class Pebble : public BoxBase {
public:
    const char* name() const override { return "pebble"; }

    // The forecast is drawn on the panel, not on the background.
    void weather(Gfx& g, Rect, const WeatherView& v) override {
        Rect r = appPanel(g, "weather", v.hints);
        r.y -= 4, r.h += 14;  // a tight fit: into the panel's own padding
        Palette p = P;
        p.bg = panel();
        weatherScene(g, r, v, p);
    }

protected:
    Color panel() const override { return mix(P.bg, P.surface, 0.5f); }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 20), &f = g.font(P.mono, 20);
        const int h = 38, y = topY() - 4, ty = y + (h - bf.lineH()) / 2;
        // The brand, with the app's name in the same pill's lighter half.
        const int bw = 40 + Gfx::measure(bf, "padshell") + 18;
        const int aw = v.heading.empty() ? 0 : Gfx::measure(bf, v.heading) + 36;
        const int x = mx();
        if (aw) soft(g, {x, y, bw + aw, h}, h / 2.f, P.raised);
        soft(g, {x, y, bw, h}, h / 2.f, P.letters);
        soft(g, {x + 13, y + h / 2 - 8, 16, 16}, 8, P.dark);
        g.draw(bf, x + 40, ty, "padshell", P.dark);
        if (aw) g.draw(bf, x + bw + 16, ty, v.heading, P.text);

        // The clock and battery.
        int w = Gfx::measure(bf, v.clock) + 36;
        const std::string pct = std::to_string(v.battery) + "%";
        if (v.battery >= 0) w += 30 + 10 + Gfx::measure(f, pct) + 18;
        const int right = Gfx::W - mx();
        soft(g, {right - w, y, w, h}, h / 2.f, P.surface);
        int cx = right - w + 18;
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            const Rect b{cx, y + h / 2 - 7, 26, 14};
            soft(g, b, 5, P.raised);
            soft(g, {b.x, b.y, std::max(6, b.w * v.battery / 100), b.h}, 5, ink(c, P));
            cx += 36;
            cx += g.draw(f, cx, ty, pct, P.muted) + 18;
        }
        g.draw(bf, cx, ty, v.clock, P.text);

        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 18);
            const int r = right - w - 12, room = r - (x + bw + aw + 12);
            const std::string s = fitWidth(t, v.toast, room - 36);
            const int tw = Gfx::measure(t, s) + 36;
            soft(g, {r - tw, y, tw, h}, h / 2.f, P.caps);
            g.draw(t, r - tw + 18, y + (h - t.lineH()) / 2, s, P.dark);
        }
    }

    int boxTop() const override { return topY() + 48; }
    Rect inner(Rect b) const override {
        if (focus_) return BoxBase::inner(b);
        return {b.x + 28, b.y + kHeadH + 18, b.w - 56, b.h - kHeadH - 30};
    }

    void mainBox(Gfx& g, Rect b) override { soft(g, b, 30, panel()); }

    // Along the top of the panel: its own as a pill, the details as text.
    // (In focus mode there's no row for them: they sit on the edge.)
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 17), &f = g.font(P.mono, 17);
        const int h = bf.lineH() + 4, y = focus_ ? b.y - h / 2 : b.y + 14;
        int x = b.x + 24;
        for (const Label& l : left) {
            if (l.accent) x += pill(g, bf, x, y, h, l.text, P.raised, ink(P.letters, P)) + 14;
            else x += g.draw(f, x + 4, y + 2, l.text, P.muted) + 22;
        }
        int r = b.x + b.w - 24;
        for (const Label& l : right) {
            if (l.text.empty()) continue;
            if (l.fill.a) {
                const int w = Gfx::measure(bf, l.text) + h;
                r -= pill(g, bf, r - w, y, h, l.text, l.fill, P.dark) + 14;
            } else {
                const int w = Gfx::measure(f, l.text);
                g.draw(f, r - w - 4, y + 2, l.text, P.muted);
                r -= w + 22;
            }
        }
    }

    int pill(Gfx& g, Font& f, int x, int y, int h, const std::string& s, Color fill, Color fg) {
        const int w = Gfx::measure(f, s) + h;
        soft(g, {x, y, w, h}, h / 2.f, fill);
        g.draw(f, x + h / 2, y + (h - f.lineH()) / 2, s, fg);
        return w;
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        soft(g, r, r.h / 2.f, fill);
        return 0;
    }

    // Keys shaped like the buttons they are; held ones shrink into a ring.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const bool shoulder = b == L || b == R || b == ZL || b == ZR;
        const Rect r = shoulder ? Rect{x, y + s / 10, s, s - s / 5} : Rect{x, y, s, s};
        const float rad = isDpad(b) ? s * 0.28f : shoulder ? s * 0.3f : s / 2.f;
        if (held) {
            soft(g, r, rad, fill);
            soft(g, {r.x + 3, r.y + 3, r.w - 6, r.h - 6}, rad - 3, P.bg);
        } else {
            soft(g, r, rad, fill);
        }
        keyLabel(g, x, y, s, b, held ? ink(fill, P) : P.dark);
        return s;
    }

    // Small ones for characters; large ones are the launcher's selected
    // tile, with a ring around it.
    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        if (r.h > 80) {
            soft(g, {r.x - 7, r.y - 7, r.w + 14, r.h + 14}, 31, P.text);
            soft(g, {r.x - 4, r.y - 4, r.w + 8, r.h + 8}, 28, panel());
            soft(g, r, 24, c);
        } else {
            soft(g, r, std::min(r.w, r.h) * 0.32f, strong ? c : mix(c, P.surface, 0.8f));
        }
    }

    void row(Gfx& g, Rect r, bool) override { soft(g, r, std::min(18.f, r.h / 2.f), P.letters); }

    // Tinted with its colour; plain in the theme's own (the dock).
    void card(Gfx& g, Rect r, Color accent) override {
        soft(g, r, 24, same(accent, P.letters) ? P.surface : mix(accent, P.surface, P.light ? 0.72f : 0.8f));
    }

    void field(Gfx& g, Rect r) override {
        soft(g, r, 20, P.letters);
        soft(g, {r.x + 3, r.y + 3, r.w - 6, r.h - 6}, 17, P.bg);
    }

    void bar(Gfx& g, Rect r, float frac, Color c) override {
        soft(g, r, r.h / 2.f, P.raised);
        const int w = (int)(r.w * std::clamp(frac, 0.0f, 1.0f));
        if (w > 0) soft(g, {r.x, r.y, std::max(w, r.h), r.h}, r.h / 2.f, c);
    }

    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        soft(g, {b.x, b.y, b.w, b.h + 14}, 30, P.surface);
        Font& tf = g.font(P.bold, 20);
        g.draw(tf, b.x + 42, b.y + 18, title, ink(P.letters, P));
    }
    int menuTop() const override { return 60; }

    void selection(Gfx& g, Rect r) override { soft(g, {r.x - 12, r.y, r.w + 18, r.h}, 14, P.letters); }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        soft(g, {track.x, track.y, 6, track.h}, 3, P.raised);
        soft(g, {thumb.x, thumb.y, 6, thumb.h}, 3, P.letters);
    }
};

}  // namespace

Skin* makePebble() { return new Pebble; }
