// Glow: a sign shop at night. Everything is bent from glowing glass tubes:
// the box, the tiles, the rings around the buttons, the line under the
// chrome; the chosen item is lit up inside, and the brand's sign flickers
// now and then. (On a light theme the tubes keep their colour and the glow
// is a soft tint.)
#include "boxbase.h"
#include "settings.h"

namespace {
using namespace fam;

class Glow : public BoxBase {
public:
    const char* name() const override { return "glow"; }

protected:
    Color core(Color c) const { return P.light ? c : mix(c, Color{255, 255, 255, 255}, 0.55f); }

    // A closed tube around `r`: the light falls off over `spread` px on both
    // sides of a bright line `t` thick. One strip of triangles per band
    // between outlines grown and shrunk from r's, so nothing overlaps.
    void tube(Gfx& g, Rect r, float rad, Color c, float t = 3, float spread = 12, float power = 1) {
        const float a = (P.light ? 60 : 110) * power;
        const struct { float off; Color c; float a; } rings[] = {
            {-spread, c, 0},       {-t, c, a},         {-t / 2, c, 255 * power}, {-t / 4, core(c), 255 * power},
            {t / 4, core(c), 255 * power}, {t / 2, c, 255 * power}, {t, c, a},   {spread, c, 0}};
        std::vector<SDL_Vertex> v;
        std::vector<int> idx;
        int n = 0;
        constexpr int kSeg = 8;
        for (const auto& ring : rings) {
            const float x0 = r.x - ring.off, y0 = r.y - ring.off, x1 = r.x + r.w + ring.off, y1 = r.y + r.h + ring.off;
            const float q = std::clamp(rad + ring.off, 0.0f, std::max(0.0f, std::min(x1 - x0, y1 - y0) / 2));
            const float cx[4] = {x1 - q, x1 - q, x0 + q, x0 + q}, cy[4] = {y0 + q, y1 - q, y1 - q, y0 + q};
            for (int k = 0; k < 4; ++k)
                for (int i = 0; i <= kSeg; ++i) {
                    const float th = (k - 1 + i / (float)kSeg) * 1.5707963f;
                    v.push_back({{cx[k] + q * std::cos(th), cy[k] + q * std::sin(th)}, sdl(ring.c, ring.a), {0, 0}});
                }
            n = 4 * (kSeg + 1);
        }
        const int bands = (int)(sizeof rings / sizeof *rings) - 1;
        for (int b = 0; b < bands; ++b)
            for (int i = 0; i < n; ++i) {
                const int p = b * n + i, q = b * n + (i + 1) % n;
                idx.insert(idx.end(), {p, p + n, q, q, p + n, q + n});
            }
        g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
    }

    // A straight tube.
    void line(Gfx& g, int x, int y, int w, Color c, float power = 1) {
        const float a = (P.light ? 60 : 110) * power, x0 = x, x1 = x + w;
        Mesh m;
        const SDL_Color out = sdl(c, 0), in = sdl(c, a), full = sdl(c, 255 * power), mid = sdl(core(c), 255 * power);
        auto band = [&](float y0, float y1, SDL_Color c0, SDL_Color c1) {
            m.quad({x0, y + y0}, {x1, y + y0}, {x1, y + y1}, {x0, y + y1}, c0, c1);
        };
        band(-9, -1.5f, out, in);
        band(-1.5f, 0, full, mid);
        band(0, 1.5f, mid, full);
        band(1.5f, 9, in, out);
        m.draw(g);
    }

    // Lit text: its own light around it, then the text.
    int sign(Gfx& g, Font& f, int x, int y, const std::string& s, Color c, float power = 1) {
        if (P.light) return g.draw(f, x, y, s, ink(c, P));
        const Color halo = withAlpha(c, (uint8_t)(38 * power));
        for (auto [dx, dy] : {std::pair{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-3, -3}, {3, 3}, {-3, 3}, {3, -3}})
            g.draw(f, x + dx, y + dy, s, halo);
        return g.draw(f, x, y, s, power < 1 ? mix(P.raised, c, power) : mix(c, Color{255, 255, 255, 255}, 0.3f));
    }

    // Mostly 1; every ten seconds or so the sign stutters.
    static float flicker() {
        const uint32_t ms = SDL_GetTicks() % 11000;
        if (ms > 420) return 1;
        return hash01((int)(ms / 60), 5) < 0.5f ? 0.35f : 1.0f;
    }

    void chrome(Gfx& g, const ShellView& v) override {
        Font& bf = g.font(P.bold, 26), &f = g.font(P.mono, 20);
        const int y = topY() - 8, x0 = mx();
        int x = x0 + sign(g, bf, x0, y, "padshell", P.letters, flicker()) + 28;
        if (!v.heading.empty()) x += sign(g, bf, x, y, v.heading, P.btn[2]) + 28;
        int right = Gfx::W - mx();
        right -= Gfx::measure(bf, v.clock);
        sign(g, bf, right, y, v.clock, P.caps);
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.symbols);
            const int cy = y + bf.lineH() / 2, w = 44;
            right -= w + 28;
            tube(g, {right, cy - 8, w, 16}, 8, c, 2, 7);
            const int fw = std::max(6, (w - 10) * v.battery / 100);
            softRect(g, {right + 5, cy - 3, fw, 6}, 3, c);
        }
        if (!v.toast.empty()) {
            const std::string s = fitWidth(f, v.toast, right - 40 - x - 32);
            const int w = Gfx::measure(f, s) + 32;
            const Rect r{right - 28 - w, y, w, bf.lineH()};
            tube(g, r, 14, P.caps, 2, 8);
            g.draw(f, r.x + 16, y + (bf.lineH() - f.lineH()) / 2, s, P.text);
        }
    }

    int boxTop() const override { return topY() + 54; }

    void mainBox(Gfx& g, Rect b) override {
        softRect(g, b, 18, withAlpha(P.bg, 225));
        tube(g, b, 18, P.letters, 3, 16);
    }

    // Signs in the tube's gap.
    void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) override {
        Font& bf = g.font(P.bold, 17), &f = g.font(P.mono, 17);
        const int y = b.y - bf.lineH() / 2;
        auto put = [&](int x, const Label& l) {
            Font& lf = l.accent || l.fill.a ? bf : f;
            const int w = Gfx::measure(lf, l.text) + 24;
            // The light fades into the gap at both ends.
            const Color bg = P.bg, no = withAlpha(P.bg, 0);
            g.fill({x, b.y - 16, w, 32}, bg);
            g.gradient({x - 12, b.y - 16, 12, 32}, no, bg, no, bg);
            g.gradient({x + w, b.y - 16, 12, 32}, bg, no, bg, no);
            if (l.accent || l.fill.a) sign(g, lf, x + 12, y, l.text, l.fill.a ? l.fill : P.letters);
            else g.draw(lf, x + 12, y, l.text, P.text);
            return w;
        };
        int x = b.x + 34;
        for (const Label& l : left)
            if (!l.text.empty()) x += put(x, l);
        int r = b.x + b.w - 34;
        for (const Label& l : right) {
            if (l.text.empty()) continue;
            r -= Gfx::measure(l.accent || l.fill.a ? bf : f, l.text) + 24;
            put(r, l);
        }
    }

    int tagShape(Gfx& g, Rect r, Color fill) override {
        const bool off = same(fill, P.surface);
        const Rect in{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        softRect(g, in, in.h / 2.f, P.bg);
        tube(g, in, in.h / 2.f, off ? P.raised : fill, 2, off ? 3 : 8);
        return 0;
    }
    Color tagInk(Color fill, Color) const override { return same(fill, P.surface) ? P.muted : ink(fill, P); }

    // Rings; filled with light while held.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) override {
        const Rect r{x + 2, y + 2, s - 4, s - 4};
        const float rad = isDpad(b) ? r.w * 0.3f : r.w / 2.f;
        if (held) softRect(g, r, rad, fill);
        tube(g, r, rad, fill, 2, held ? 12 : 6);
        keyLabel(g, x, y, s, b, held ? P.dark : ink(fill, P));
        return s;
    }

    void cell(Gfx& g, Rect r, Color c, bool strong) override {
        const bool big = r.h > 80;
        const float rad = big ? 18 : 8;
        if (strong) {
            softRect(g, r, rad, c);
            tube(g, r, rad, c, big ? 4 : 2, big ? 22 : 8);
        }
    }

    void row(Gfx& g, Rect r, bool) override {
        softRect(g, r, 14, mix(P.bg, P.letters, 0.22f));
        tube(g, r, 14, P.letters, 2, 9);
    }
    Color rowInk() const override { return P.text; }

    void card(Gfx& g, Rect r, Color accent) override {
        softRect(g, r, 18, mix(P.bg, accent, 0.08f));
        tube(g, r, 18, accent, 2, 9, 0.8f);
    }

    void field(Gfx& g, Rect r) override {
        softRect(g, r, 12, P.bg);
        tube(g, r, 12, P.btn[2], 2, 10);
    }

    void bar(Gfx& g, Rect r, float frac, Color c) override {
        const int cy = r.y + r.h / 2;
        g.fill({r.x, cy - 1, r.w, 2}, P.raised);
        const int w = (int)(r.w * std::clamp(frac, 0.0f, 1.0f));
        if (w > 0) line(g, r.x, cy, w, c);
    }

    void menuBox(Gfx& g, Rect b, const std::string& title) override {
        softRect(g, b, 18, P.bg);
        tube(g, b, 18, P.btn[2], 3, 16);
        labels(g, b, {{title, false, P.btn[2]}}, {});
    }

    void selection(Gfx& g, Rect r) override {
        const Rect s{r.x - 6, r.y + 2, r.w + 8, r.h - 4};
        softRect(g, s, 8, mix(P.bg, P.letters, 0.22f));
        tube(g, s, 8, P.letters, 2, 6);
    }
    Color linkSelInk() const override { return P.text; }
    void scrollbar(Gfx& g, Rect track, Rect thumb) override {
        g.fill({track.x + 2, track.y, 2, track.h}, P.raised);
        tube(g, {thumb.x + 1, thumb.y + 2, 4, thumb.h - 4}, 2, P.letters, 2, 5);
    }
};

}  // namespace

Skin* makeGlow() { return new Glow; }
