// The launcher's horizontal layouts: tiles (a row of app tiles with a
// quieter row under it), carousel (one large tile, its neighbours at the
// sides) and dock (a strip along the bottom, the app still showing above
// it). The skins dress them (LauncherLook) and put them in their own box.
#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <string>

#include "common.h"

namespace {
using namespace fam;

// A tile's colour: the button colours, in an order that keeps neighbours apart.
Color tileColor(const Palette& P, int i) {
    static const int order[] = {2, 0, 5, 1, 3, 6, 4, 7};
    return P.btn[order[i % 8]];
}

// The info's lines (it may hold line breaks), fitted to `w`, at most `max`.
std::vector<std::string> infoLines(Font& f, const std::string& info, int w, int max) {
    std::vector<std::string> out;
    std::istringstream in(info);
    std::string part;
    while (std::getline(in, part) && (int)out.size() < max)
        for (const std::string& l : fitLines(f, part, w, max - (int)out.size())) out.push_back(l);
    return out;
}

std::string caps(const LauncherLook& look, std::string s) {
    if (look.upper)
        for (char& ch : s) ch = (char)std::toupper((unsigned char)ch);
    return s;
}

// A count in a small box.
int badge(Gfx& g, Font& f, int x, int y, int n, Color fill, Color fg) {
    const std::string s = n > 99 ? "99+" : std::to_string(n);
    const int w = Gfx::measure(f, s) + 14, h = f.lineH() + 4;
    g.fill({x, y, w, h}, fill);
    g.draw(f, x + 7, y + 2, s, fg);
    return w;
}

// B closes the launcher on its first page, goes back to it from the games.
const char* backLabel(const LauncherView& v) { return v.sub ? "back" : "close"; }

struct Tile {
    Rect r;
    std::string name;
    Glance glance;
    Color color;
    bool selected = false, current = false;
    int namePx = 26, infoPx = 18, infoLines = 3;
    // The width the info is wrapped at (0: the tile's). Kept fixed while a
    // tile's size animates, so the text is laid out (and rendered) once.
    int infoW = 0;
};

void drawTile(Gfx& g, const Palette& P, const LauncherLook& look, const Tile& t) {
    look.tile(g, t.r, t.color, t.selected);
    const Color fg = look.tileInk(t.color, t.selected);
    const Color soft = t.selected ? fg : P.muted;
    Font& nf = g.font(P.bold, t.namePx), &inf = g.font(P.mono, t.infoPx), &bf = g.font(P.bold, 16);
    const int pad = std::max(14, t.namePx / 2);
    const int nameY = t.r.y + t.r.h - pad - nf.lineH();
    g.draw(nf, t.r.x + pad, nameY, fitWidth(nf, caps(look, t.name), t.r.w - 2 * pad - 14), fg);
    // The icon over the name; the info above it gets what room is left.
    int infoBottom = nameY;
    const int ic = std::clamp(std::min(t.r.w, t.r.h) * 9 / 25, 24, 120);
    const int iy = nameY - ic * 3 / 10 - ic;
    if (iy > t.r.y + pad && appIcon(g, {t.r.x + pad, iy, ic, ic}, t.name, t.selected ? fg : ink(t.color, P),
                                    t.selected ? mix(fg, t.color, 0.35f) : P.text, P))
        infoBottom = iy - 6;
    int y = t.r.y + pad;
    int right = t.r.x + t.r.w - pad;
    if (t.glance.badge > 0) {
        const std::string s = t.glance.badge > 99 ? "99+" : std::to_string(t.glance.badge);
        right -= Gfx::measure(bf, s) + 14;
        badge(g, bf, right, y, t.glance.badge, t.glance.alert ? P.commands : fg, t.glance.alert ? P.dark : (t.selected ? t.color : P.bg));
        right -= 8;
    }
    if (t.glance.active)
        g.fill({t.r.x + t.r.w - pad - 10, t.r.y + t.r.h - pad - nf.lineH() / 2 - 5, 10, 10}, t.selected ? fg : P.symbols);
    const int infoW = (t.infoW > 0 ? t.infoW : t.r.w) - (t.r.x + t.r.w - right) - pad;
    const int fits = std::max(0, (infoBottom - y + 2) / (inf.lineH() + 2));
    for (const std::string& l : infoLines(inf, t.glance.info, std::max(10, infoW), std::min(t.infoLines, fits))) {
        g.draw(inf, t.r.x + pad, y, l, soft);
        y += inf.lineH() + 2;
    }
    if (t.current) g.fill({t.r.x, t.r.y + t.r.h + 10, t.r.w, 4}, P.letters);
}

// --- tiles ---------------------------------------------------------------------------

KeyHints tiles(Gfx& g, Rect in, const Palette& P, const LauncherLook& look, const LauncherView& v) {
    Font& f = g.font(P.mono, 28), &fb = g.font(P.bold, 28), &sf = g.font(P.mono, 20);
    const int n = (int)v.apps.size(), gap = 18;
    const int below = 56 + fb.lineH() + 26 + sf.lineH();  // the row under the tiles
    const int w = std::min(220, (in.w - gap * (n - 1)) / std::max(1, n));
    const int h = std::max(90, std::min(w + 40, in.h - below - 20));
    const int y = in.y + std::max(10, (in.h - h - below) / 3);
    int x = in.x;
    for (int i = 0; i < n; ++i, x += w + gap) {
        Tile t;
        t.r = {x, y, w, h};
        t.name = v.apps[i].name;
        t.glance = v.apps[i].glance;
        t.color = tileColor(P, i);
        t.selected = !v.inMore && v.sel == i;
        t.current = v.apps[i].current;
        drawTile(g, P, look, t);
    }
    // The quieter row: games, settings, quit.
    x = in.x;
    const int my = y + h + 56;
    for (int i = 0; i < (int)v.more.size(); ++i) {
        const bool sel = v.inMore && v.sel == i;
        const int is = fb.lineH() - 4;
        if (appIcon(g, {x, my + 2, is, is}, v.more[i].name, sel ? P.text : P.muted, sel ? ink(P.letters, P) : P.muted, P))
            x += is + 12;
        const int tw = g.draw(sel ? fb : f, x, my, caps(look, v.more[i].name), sel ? P.text : P.muted);
        if (sel) g.fill({x - is - 12, my + fb.lineH() + 6, tw + is + 12, 4}, P.letters);
        x += tw + 64;
    }
    if (v.inMore && v.sel < (int)v.more.size() && !v.more[v.sel].glance.info.empty())
        g.draw(sf, in.x, my + fb.lineH() + 26, fitWidth(sf, v.more[v.sel].glance.info, in.w), P.muted);
    if (v.more.empty()) return {{{DLeft, DRight}, "choose"}, {{confirmBtn()}, "open"}, {{backBtn()}, backLabel(v)}};
    return {{{DLeft, DRight}, "choose"}, {{v.inMore ? DUp : DDown}, v.inMore ? "apps" : "more"},
            {{confirmBtn()}, "open"}, {{backBtn()}, backLabel(v)}};
}

// --- carousel --------------------------------------------------------------------------

KeyHints carousel(Gfx& g, Rect in, const Palette& P, const LauncherLook& look, const LauncherView& v) {
    std::vector<const LauncherView::Item*> items;
    for (const auto& a : v.apps) items.push_back(&a);
    for (const auto& m : v.more) items.push_back(&m);
    const int n = (int)items.size(), A = (int)v.apps.size();
    const int target = v.inMore ? A + v.sel : v.sel;
    // Slides towards the selection; a new page (apps or games) starts in place.
    static float pos = -1;
    static std::string page;
    if (page != v.title) page = v.title, pos = -1;
    if (pos < 0 || std::fabs(pos - target) > n / 2.0f) pos = (float)target;
    pos += (target - pos) * 0.25f;
    if (std::fabs(pos - target) < 0.01f) pos = (float)target;

    // The centre tile as large as fits, with room for the dots under it.
    const int H = std::min(300, in.h - 90), W = H * 460 / 300;
    const int cx = in.x + in.w / 2, cy = in.y + (in.h - 50) / 2;
    const SDL_Rect clip{in.x - 8, in.y - 8, in.w + 16, in.h + 16};
    SDL_RenderSetClipRect(g.sdl(), &clip);
    std::vector<int> order(n);
    for (int i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return std::fabs(a - pos) > std::fabs(b - pos); });
    for (int i : order) {
        const float d = i - pos, ad = std::fabs(d);
        if (ad > 3.2f) continue;
        const float k = 1.0f - std::min(ad, 1.6f) * 0.33f;
        const int w = (int)(W * k), h = (int)(H * k);
        // Neighbours out past the centre's edge, the next ones closer together.
        const float near = W * 0.87f, far = W * 0.57f;
        const float off = ad <= 1 ? ad * near : near + (ad - 1) * far;
        const int x = cx + (int)(d < 0 ? -off : off) - w / 2;
        Tile t;
        t.r = {x, cy - h / 2, w, h};
        t.name = items[i]->name;
        t.glance = items[i]->glance;
        t.color = i < A ? tileColor(P, i) : P.raised;
        t.selected = i == target && ad < 0.5f;
        t.current = items[i]->current;
        t.namePx = ad < 0.5f ? 44 : 26;
        t.infoPx = ad < 0.5f ? 22 : 16;
        // The details only once it has (nearly) stopped, wrapped as at full size.
        t.infoLines = ad < 0.05f ? std::max(1, (H - 2 * 22 - 60) / 26) : 0;
        t.infoW = (int)(W * 0.98f);
        if (i >= A && t.selected) t.color = P.letters;
        drawTile(g, P, look, t);
    }
    SDL_RenderSetClipRect(g.sdl(), nullptr);
    // Where you are in the strip.
    const int dot = 12, dgap = 14, dw = n * dot + (n - 1) * dgap;
    for (int i = 0; i < n; ++i) {
        const Rect r{cx - dw / 2 + i * (dot + dgap), cy + H / 2 + 36, dot, dot};
        if (i == target) fillPoly(g, rounded(r, 6), P.letters);
        else fillPoly(g, rounded(r, 6), i < A ? P.raised : mix(P.raised, P.bg, 0.4f));
    }
    return {{{DLeft, DRight}, "choose"}, {{confirmBtn()}, "open"}, {{backBtn()}, backLabel(v)}};
}

// --- dock ----------------------------------------------------------------------------

KeyHints dock(Gfx& g, Rect in, const Palette& P, const LauncherLook& look, const LauncherView& v) {
    g.fill({0, 0, Gfx::W, Gfx::H}, withAlpha(P.bg, 170));
    const int h = 142, x0 = in.w > 0 ? in.x : mx(), w = in.w > 0 ? in.w : Gfx::W - 2 * mx();
    const int y0 = statusY() - 26 - h;
    g.fill({0, y0 + h, Gfx::W, Gfx::H - y0 - h}, P.bg);  // nothing of the app under the dock
    look.dock(g, {x0, y0, w, h});

    Font& bf = g.font(P.bold, 16);
    Font& sf = g.font(P.mono, 22), &sfb = g.font(P.bold, 22);
    // The apps: as large as fits, smaller when they don't (the games, with
    // their longer names), and if they still don't, scrolled to keep the
    // selected one in view.
    const int avail = w - 48;
    auto itemW = [&](Font& font, bool icons, const LauncherView::Item& a) {
        int iw = Gfx::measure(font, caps(look, a.name)) + 28 + (icons ? font.lineH() - 2 + 10 : 0);
        const std::string bs = a.glance.badge > 99 ? "99+" : std::to_string(a.glance.badge);
        if (a.glance.badge > 0) iw += Gfx::measure(bf, bs) + 22;
        return iw;
    };
    auto rowW = [&](Font& font, bool icons) {
        int t = 0;
        for (const auto& a : v.apps) t += itemW(font, icons, a) + 12;
        return t - 12;
    };
    int px = 28;
    for (int cand : {28, 24, 22})
        if ((px = cand), rowW(g.font(P.bold, cand), true) <= avail) break;
    Font& f = g.font(P.mono, px), &fb = g.font(P.bold, px);
    const int total = rowW(fb, true);
    int x = x0 + 24;
    if (total > avail) {
        // Scrolled: the selected one (or the last, when the row's below)
        // in the middle as far as the ends allow.
        int sx = 0, sw = 0;
        const int target = v.inMore ? (int)v.apps.size() - 1 : v.sel;
        for (int i = 0; i <= target && i < (int)v.apps.size(); ++i) {
            sw = itemW(fb, true, v.apps[i]);
            if (i < target) sx += sw + 12;
        }
        x -= std::clamp(sx + sw / 2 - avail / 2, 0, total - avail);
    }
    const SDL_Rect clip{x0 + 8, y0, w - 16, h};
    SDL_RenderSetClipRect(g.sdl(), &clip);
    const int ay = y0 + 26;
    for (int i = 0; i < (int)v.apps.size(); ++i) {
        const auto& a = v.apps[i];
        const bool sel = !v.inMore && v.sel == i;
        const std::string name = caps(look, a.name);
        const int is = f.lineH() - 2;
        const int iw = itemW(sel ? fb : f, true, a);
        const Color c = tileColor(P, i);
        if (sel) look.tile(g, {x, ay - 8, iw, f.lineH() + 16}, c, true);
        int tx = x + 14;
        const Color nc = sel ? look.tileInk(c, true) : a.current ? ink(P.letters, P) : mix(P.text, P.muted, 0.4f);
        appIcon(g, {tx, ay + 1, is, is}, a.name, sel ? nc : ink(c, P), sel ? mix(nc, c, 0.35f) : nc, P);
        tx += is + 10;
        tx += g.draw(sel ? fb : f, tx, ay, name, nc);
        if (a.glance.badge > 0)
            badge(g, bf, tx + 8, ay + (f.lineH() - bf.lineH() - 4) / 2, a.glance.badge, a.glance.alert ? P.commands : P.text,
                  P.dark);
        if (a.glance.active) g.fill({x + 14, ay + f.lineH() + 12, 8, 4}, P.symbols);
        x += iw + 12;
    }
    SDL_RenderSetClipRect(g.sdl(), nullptr);
    // The rest, at the right of the lower line.
    int rx = x0 + w - 24;
    const int my = y0 + h - 22 - sf.lineH();
    for (int i = (int)v.more.size() - 1; i >= 0; --i) {
        const bool sel = v.inMore && v.sel == i;
        const std::string name = caps(look, v.more[i].name);
        const int tw = Gfx::measure(sel ? sfb : sf, name);
        rx -= tw;
        g.draw(sel ? sfb : sf, rx, my, name, sel ? P.text : P.muted);
        if (sel) g.fill({rx, my + sf.lineH() + 4, tw, 3}, P.letters);
        rx -= 36;
    }
    // What the selected one is doing, at the left of the lower line.
    const LauncherView::Item* cur = v.inMore ? (v.sel < (int)v.more.size() ? &v.more[v.sel] : nullptr)
                                             : (v.sel < (int)v.apps.size() ? &v.apps[v.sel] : nullptr);
    if (cur && !cur->glance.info.empty()) {
        std::string info = cur->glance.info;
        for (size_t p; (p = info.find('\n')) != std::string::npos;) info.replace(p, 1, " \xC2\xB7 ");
        g.draw(sf, x0 + 38, my, fitWidth(sf, info, rx - x0 - 60), P.muted);
    }
    if (v.more.empty()) return {{{DLeft, DRight}, "choose"}, {{confirmBtn()}, "open"}, {{backBtn()}, backLabel(v)}};
    return {{{DLeft, DRight}, "choose"}, {{v.inMore ? DUp : DDown}, v.inMore ? "apps" : "more"},
            {{confirmBtn()}, "open"}, {{backBtn()}, backLabel(v)}};
}

// The hints along the status row: keys in small boxes, then what they do.
void hintRow(Gfx& g, const Palette& P, const KeyHints& hs) {
    Font& f = g.font(P.mono, 20), &kf = g.font(P.bold, 18);
    int x = mx();
    const int y = statusY(), s = 30;
    g.fill({0, y - 12, Gfx::W, Gfx::H - y + 12}, P.bg);  // over the app's own hints
    for (const auto& [btns, label] : hs) {
        for (Btn b : btns) {
            g.fill({x, y, s, s}, P.raised);
            g.fill({x, y + s - 3, s, 3}, buttonColor(b, P));
            skins::buttonLabel(g, kf, x + (s - kf.cellW()) / 2, y + (s - kf.lineH()) / 2 - 1, b, ink(buttonColor(b, P), P));
            x += s + 4;
        }
        x += 6;
        x += g.draw(f, x, y + (s - f.lineH()) / 2, label, P.text) + 26;
    }
}

}  // namespace

namespace fam {

LauncherLook launcherLook(const Palette& p) {
    LauncherLook look;
    const Palette P = p;
    look.tile = [P](Gfx& g, Rect r, Color c, bool on) {
        if (on) {
            g.fill({r.x - 4, r.y - 4, r.w + 8, r.h + 8}, P.text);
            g.fill(r, c);
        } else {
            g.fill(r, mix(c, P.surface, P.light ? 0.75f : 0.8f));
            g.fill({r.x, r.y, 4, r.h}, c);
        }
    };
    look.tileInk = [P](Color, bool on) { return on ? P.dark : P.text; };
    look.dock = [P](Gfx& g, Rect r) {
        g.fill(r, P.surface);
        g.fill({r.x, r.y, r.w, 3}, P.letters);
    };
    return look;
}

KeyHints launcherScene(Gfx& g, Rect in, const LauncherView& v, const Palette& p, const LauncherLook& look) {
    if (v.style == "carousel") return carousel(g, in, p, look, v);
    if (v.style == "dock") return dock(g, in, p, look, v);
    return tiles(g, in, p, look, v);
}

}  // namespace fam

// Skins that don't dress the launcher: on the theme's background, under a
// heading, with plain keys.
void Skin::launcher(Gfx& g, Rect area, const LauncherView& v) {
    const Palette& P = fam::palette();
    if (v.style != "dock") g.draw(g.font(P.bold, 30), area.x, area.y + 10, v.title, P.text);
    hintRow(g, P, launcherScene(g, {area.x, area.y + 70, area.w, statusY() - 30 - area.y - 70}, v, P, launcherLook(P)));
}
