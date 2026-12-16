// The launcher's icons: one for each app, game and the launcher's own
// entries (games, settings, quit), drawn from lines and a few filled shapes
// in one colour, with an accent for one detail. They're drawn on a unit
// square scaled to the size asked for, so the same icon serves a large
// carousel tile and a dock entry the height of a line of text.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "common.h"

namespace {
using namespace fam;

constexpr float kPi = 3.14159265f;

struct Pen {
    Gfx& g;
    float x0, y0, s, w;  // the square, and the line width
    float size;          // the icon's size on screen (s is 4x it, see appIcon)
    Color c, accent;
    Pt P(float x, float y) const { return {x0 + x * s, y0 + y * s}; }

    // A polyline (closed or not) in unit coordinates.
    void line(std::initializer_list<Pt> pts, bool closed = false, float width = 0, Color col = {0, 0, 0, 0}) const {
        std::vector<Pt> v;
        for (Pt p : pts) v.push_back(P(p.x, p.y));
        stroke(v, closed, width, col);
    }
    void stroke(const std::vector<Pt>& v, bool closed, float width = 0, Color col = {0, 0, 0, 0}) const {
        const float lw = width > 0 ? width : w;
        const Color cc = col.a ? col : c;
        // Each segment exactly as long as it is (strokePoly's square ends
        // stick out past a bend), with round joints and round ends.
        Mesh m;
        const SDL_Color sc = sdl(cc, cc.a);
        for (size_t i = 0; i + (closed ? 0 : 1) < v.size(); ++i) {
            const Pt a = v[i], b = v[(i + 1) % v.size()];
            m.line(a.x, a.y, b.x, b.y, lw, sc, sc);
        }
        m.draw(g);
        for (const Pt& q : v) g.fillCircle(q.x, q.y, lw / 2, cc);
    }
    void fill(std::initializer_list<Pt> pts, Color col = {0, 0, 0, 0}) const {
        std::vector<Pt> v;
        for (Pt p : pts) v.push_back(P(p.x, p.y));
        fillPoly(g, v, col.a ? col : c);
    }
    void dot(float x, float y, float r, Color col = {0, 0, 0, 0}) const {
        g.fillCircle(x0 + x * s, y0 + y * s, r * s, col.a ? col : c);
    }
    void ring(float x, float y, float r, float width = 0, Color col = {0, 0, 0, 0}) const {
        const float lw = width > 0 ? width : w;
        g.ring(x0 + x * s, y0 + y * s, r * s + lw / 2, lw, col.a ? col : c);
    }
    // An arc from a0 to a1 (radians, clockwise from 3 o'clock, y down).
    std::vector<Pt> arc(float x, float y, float r, float a0, float a1) const {
        std::vector<Pt> v;
        const int n = std::max(6, (int)(std::fabs(a1 - a0) * r * s / 3));
        for (int i = 0; i <= n; ++i) {
            const float a = a0 + (a1 - a0) * i / n;
            v.push_back(P(x + std::cos(a) * r, y + std::sin(a) * r));
        }
        return v;
    }
    // A rounded rectangle's outline in unit coordinates.
    std::vector<Pt> box(float x, float y, float bw, float bh, float r) const {
        std::vector<Pt> v;
        const float cx[4] = {x + bw - r, x + bw - r, x + r, x + r}, cy[4] = {y + r, y + bh - r, y + bh - r, y + r};
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i <= 6; ++i) {
                const float a = (k - 1 + i / 6.0f) * kPi / 2;
                v.push_back(P(cx[k] + std::cos(a) * r, cy[k] + std::sin(a) * r));
            }
        return v;
    }
};

void files(const Pen& p) {
    p.line({{0.10f, 0.22f}, {0.38f, 0.22f}, {0.47f, 0.32f}, {0.90f, 0.32f}, {0.90f, 0.80f}, {0.10f, 0.80f}}, true);
    p.line({{0.10f, 0.44f}, {0.90f, 0.44f}}, false, 0, p.accent);
}

void gemini(const Pen& p) {
    // The sign of the twins: two pillars under a bow and over a bow.
    p.stroke(p.arc(0.5f, -0.35f, 0.66f, kPi * 0.29f, kPi * 0.71f), false);
    p.stroke(p.arc(0.5f, 1.35f, 0.66f, -kPi * 0.29f, -kPi * 0.71f), false);
    p.line({{0.37f, 0.27f}, {0.37f, 0.73f}}, false, 0, p.accent);
    p.line({{0.63f, 0.27f}, {0.63f, 0.73f}}, false, 0, p.accent);
}

void console(const Pen& p) {
    p.stroke(p.box(0.07f, 0.16f, 0.86f, 0.68f, 0.09f), true);
    p.line({{0.22f, 0.36f}, {0.36f, 0.50f}, {0.22f, 0.64f}});
    p.line({{0.46f, 0.64f}, {0.68f, 0.64f}}, false, 0, p.accent);
}

void chat(const Pen& p) {
    p.stroke(p.box(0.08f, 0.14f, 0.84f, 0.56f, 0.14f), true);
    p.line({{0.28f, 0.70f}, {0.24f, 0.88f}, {0.46f, 0.70f}});
    for (float x : {0.32f, 0.50f, 0.68f}) p.dot(x, 0.42f, 0.055f, p.accent);
}

void radio(const Pen& p) {
    const float cx = 0.5f, cy = 0.36f;
    p.dot(cx, cy, 0.075f, p.accent);
    for (float r : {0.19f, 0.33f}) {
        p.stroke(p.arc(cx, cy, r, -kPi * 0.22f, kPi * 0.22f), false);
        p.stroke(p.arc(cx, cy, r, kPi * 0.78f, kPi * 1.22f), false);
    }
    p.line({{0.34f, 0.90f}, {cx, 0.46f}, {0.66f, 0.90f}});
    p.line({{0.41f, 0.72f}, {0.59f, 0.72f}});
}

void weather(const Pen& p) {
    const float cx = 0.38f, cy = 0.36f, r = 0.14f;
    for (int i = 0; i < 8; ++i) {
        const float a = i * kPi / 4;
        p.line({{cx + std::cos(a) * (r + 0.07f), cy + std::sin(a) * (r + 0.07f)},
                {cx + std::cos(a) * (r + 0.14f), cy + std::sin(a) * (r + 0.14f)}},
               false, 0, p.accent);
    }
    p.ring(cx, cy, r - p.w / p.s / 2, 0, p.accent);
    // The cloud in front, filled.
    p.dot(0.42f, 0.66f, 0.15f);
    p.dot(0.62f, 0.56f, 0.20f);
    p.dot(0.80f, 0.68f, 0.12f);
    fillPoly(p.g, p.box(0.27f, 0.62f, 0.65f, 0.19f, 0.09f), p.c);
}

void tutorIcon(const Pen& p) {
    // A mortarboard.
    p.fill({{0.50f, 0.20f}, {0.94f, 0.38f}, {0.50f, 0.56f}, {0.06f, 0.38f}});
    p.line({{0.25f, 0.50f}, {0.25f, 0.70f}, {0.50f, 0.80f}, {0.75f, 0.70f}, {0.75f, 0.50f}});
    p.line({{0.88f, 0.41f}, {0.88f, 0.66f}}, false, 0, p.accent);
    p.dot(0.88f, 0.70f, 0.06f, p.accent);
}

void fallingWords(const Pen& p, const Palette& pal) {
    // Letters falling, each trailing its speed lines, over the ground.
    struct L { float x, y; const char* ch; };
    const L ls[] = {{0.08f, 0.44f, "a"}, {0.38f, 0.12f, "b"}, {0.68f, 0.56f, "c"}};
    const float b = 0.26f;
    Font& f = p.g.font(pal.bold, std::max(8, (int)(p.s * 0.22f)));
    for (const L& l : ls) {
        if (p.size < 40) {  // too small for the letters: just the blocks
            fillPoly(p.g, p.box(l.x, l.y, b, b, 0.05f), p.c);
            continue;
        }
        p.stroke(p.box(l.x, l.y, b, b, 0.05f), true, p.w * 0.8f);
        p.g.drawCentered(f, (int)(p.x0 + (l.x + b / 2) * p.s), (int)(p.y0 + (l.y + b / 2) * p.s - f.lineH() / 2.0f), l.ch, p.c);
        if (l.y > 0.2f) p.line({{l.x + b / 2, l.y - 0.20f}, {l.x + b / 2, l.y - 0.08f}}, false, p.w * 0.6f, p.accent);
    }
    p.line({{0.04f, 0.93f}, {0.96f, 0.93f}}, false, 0, p.accent);
}

void countDown(const Pen& p) {
    p.line({{0.24f, 0.10f}, {0.76f, 0.10f}});
    p.line({{0.24f, 0.90f}, {0.76f, 0.90f}});
    p.line({{0.30f, 0.12f}, {0.30f, 0.24f}, {0.47f, 0.50f}, {0.30f, 0.76f}, {0.30f, 0.88f}});
    p.line({{0.70f, 0.12f}, {0.70f, 0.24f}, {0.53f, 0.50f}, {0.70f, 0.76f}, {0.70f, 0.88f}});
    // The sand: a little left above, a heap below.
    p.fill({{0.39f, 0.32f}, {0.61f, 0.32f}, {0.50f, 0.46f}}, p.accent);
    p.fill({{0.50f, 0.64f}, {0.63f, 0.82f}, {0.37f, 0.82f}}, p.accent);
}

void hiddenWord(const Pen& p, const Palette& pal) {
    // Letter squares, one of them under a magnifying glass.
    if (p.size >= 40)
        for (int i = 0; i < 3; ++i) p.stroke(p.box(0.06f + i * 0.2f, 0.06f, 0.15f, 0.15f, 0.03f), true, p.w * 0.6f, p.accent);
    p.ring(0.44f, 0.50f, 0.22f);
    p.line({{0.61f, 0.67f}, {0.86f, 0.92f}}, false, p.w * 1.5f);
    if (p.size < 40) return;
    Font& f = p.g.font(pal.bold, std::max(8, (int)(p.s * 0.28f)));
    p.g.drawCentered(f, (int)(p.x0 + 0.44f * p.s), (int)(p.y0 + 0.50f * p.s - f.lineH() / 2.0f), "?", p.c);
}

void lanes(const Pen& p) {
    // Notes coming down lanes to the line they're hit on.
    for (float x : {0.08f, 0.92f}) p.line({{x, 0.08f}, {x, 0.92f}});
    for (float x : {0.36f, 0.64f})
        for (float y = 0.08f; y < 0.9f; y += 0.16f) p.line({{x, y}, {x, std::min(0.92f, y + 0.07f)}}, false, p.w * 0.6f);
    fillPoly(p.g, p.box(0.13f, 0.22f, 0.18f, 0.10f, 0.03f), p.c);
    fillPoly(p.g, p.box(0.41f, 0.46f, 0.18f, 0.10f, 0.03f), p.c);
    fillPoly(p.g, p.box(0.69f, 0.10f, 0.18f, 0.10f, 0.03f), p.c);
    p.line({{0.04f, 0.76f}, {0.96f, 0.76f}}, false, 0, p.accent);
}

void spellbook(const Pen& p) {
    // An open book with a spark rising from it.
    p.line({{0.50f, 0.42f}, {0.08f, 0.34f}, {0.08f, 0.82f}, {0.50f, 0.90f}, {0.92f, 0.82f}, {0.92f, 0.34f}, {0.50f, 0.42f}});
    p.line({{0.50f, 0.42f}, {0.50f, 0.90f}});
    const float cx = 0.5f, cy = 0.17f, a = 0.13f, k = 0.035f;
    p.fill({{cx, cy - a}, {cx + k, cy - k}, {cx - k, cy - k}}, p.accent);
    p.fill({{cx + a, cy}, {cx + k, cy + k}, {cx + k, cy - k}}, p.accent);
    p.fill({{cx, cy + a}, {cx - k, cy + k}, {cx + k, cy + k}}, p.accent);
    p.fill({{cx - a, cy}, {cx - k, cy - k}, {cx - k, cy + k}}, p.accent);
    p.fill({{cx - k, cy - k}, {cx + k, cy - k}, {cx + k, cy + k}, {cx - k, cy + k}}, p.accent);
}

void games(const Pen& p) {
    p.stroke(p.box(0.05f, 0.28f, 0.90f, 0.46f, 0.20f), true);
    p.line({{0.20f, 0.51f}, {0.38f, 0.51f}});
    p.line({{0.29f, 0.42f}, {0.29f, 0.60f}});
    p.dot(0.66f, 0.47f, 0.055f, p.accent);
    p.dot(0.78f, 0.57f, 0.055f, p.accent);
}

void settings(const Pen& p) {
    const float cx = 0.5f, cy = 0.5f;
    for (int i = 0; i < 8; ++i) {
        const float a = i * kPi / 4 + kPi / 8;
        p.line({{cx + std::cos(a) * 0.30f, cy + std::sin(a) * 0.30f}, {cx + std::cos(a) * 0.40f, cy + std::sin(a) * 0.40f}},
               false, p.w * 1.6f);
    }
    p.ring(cx, cy, 0.24f);
    p.ring(cx, cy, 0.08f, 0, p.accent);
}

void quit(const Pen& p) {
    p.stroke(p.arc(0.5f, 0.54f, 0.32f, -kPi * 0.30f, kPi * 1.30f), false);
    p.line({{0.5f, 0.10f}, {0.5f, 0.48f}}, false, 0, p.accent);
}

}  // namespace

namespace fam {

bool appIcon(Gfx& g, Rect r, const std::string& name, Color c, Color accent, const Palette& pal) {
    static const char* const known[] = {"files", "gemini", "console", "chat", "radio", "weather", "tutor", "rain",
                                        "sprint", "guess", "lanes", "spells", "games", "settings", "quit"};
    if (std::find_if(std::begin(known), std::end(known), [&](const char* k) { return name == k; }) == std::end(known))
        return false;
    const float size = (float)std::min(r.w, r.h);
    char key[96];
    std::snprintf(key, sizeof key, "icon:%s:%02x%02x%02x%02x:%02x%02x%02x%02x:%d:%s", name.c_str(), c.r, c.g, c.b, c.a, accent.r,
                  accent.g, accent.b, accent.a, size < 40, pal.bold);
    g.smooth({r.x + (r.w - (int)size) / 2, r.y + (r.h - (int)size) / 2, (int)size, (int)size}, key, [&](Rect t) {
        const float s = (float)t.w;
        const Pen p{g, (float)t.x, (float)t.y, s, s * 0.085f, size, c, accent};
        if (name == "files") files(p);
        else if (name == "gemini") gemini(p);
        else if (name == "console") console(p);
        else if (name == "chat") chat(p);
        else if (name == "radio") radio(p);
        else if (name == "weather") weather(p);
        else if (name == "tutor") tutorIcon(p);
        else if (name == "rain") fallingWords(p, pal);
        else if (name == "sprint") countDown(p);
        else if (name == "guess") hiddenWord(p, pal);
        else if (name == "lanes") lanes(p);
        else if (name == "spells") spellbook(p);
        else if (name == "games") games(p);
        else if (name == "settings") settings(p);
        else if (name == "quit") quit(p);
    });
    return true;
}

}  // namespace fam
