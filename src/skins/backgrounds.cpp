// The moving backgrounds, shared by every skin: stateless functions of the
// clock and hashed constants, except the ripples, which follow button
// presses. All are drawn in the theme's colours and stay dim behind the text.
#include <algorithm>
#include <cmath>
#include <vector>

#include "common.h"
#include "settings.h"

namespace fam {
namespace {

class Backdrop {
public:
    void draw(Gfx& g, const Palette& p, const Gamepad* pad) {
        switch (background()) {
            case Background::None: break;
            case Background::Starfield: starfield(g, p.light); break;
            case Background::Constellations: constellations(g, p); break;
            case Background::Fireflies: fireflies(g, p); break;
            case Background::Meteors: meteors(g, p); break;
            case Background::Snow: snow(g, p); break;
            case Background::Tunnel: tunnel(g, p); break;
            case Background::Aurora: aurora(g, p); break;
            case Background::Orbits: orbits(g, p); break;
            case Background::Ripples: ripples(g, p, pad); break;
            case Background::Grid: grid(g, p); break;
        }
    }

private:
    // Still stars twinkling slowly above `bottom`, dimmer towards the top
    // when `fadeUp` (a sky meeting a glow at the horizon).
    static void stars(Gfx& g, const Palette& p, float bottom, bool fadeUp) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        for (int i = 0; i < 90; ++i) {
            const float sx = hash01(i, 1) * Gfx::W, sy = hash01(i, 2) * bottom;
            const float tw = 0.5f + 0.5f * std::sin(t * (0.6f + hash01(i, 3)) + 6.3f * hash01(i, 4));
            const Color c = p.light ? Color{60, 64, 80, 255} : Color{235, 230, 255, 255};
            const int size = hash01(i, 5) > 0.85f ? 2 : 1;
            const float a = (30 + 90 * tw * (fadeUp ? sy / bottom : 1.0f)) * k;
            g.fill({(int)sx, (int)sy, size, size}, withAlpha(c, (uint8_t)std::clamp(a, 0.0f, 255.0f)));
        }
    }

    // Northern lights: three bands of curtains across the upper half,
    // rippling sideways, with vertical rays sliding along them and colours
    // drifting between the theme's symbol, accent, blue and violet; stars
    // behind. Each band is a strip of quads bright at the curtain's lower
    // edge, fading upwards, with a short soft fade below.
    static void aurora(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.55f : 1.0f;
        stars(g, p, Gfx::H * 0.75f, false);
        const Color from[3] = {p.symbols, p.btn[2], p.letters}, to[3] = {p.letters, p.symbols, p.btn[5]};
        std::vector<SDL_Vertex> v;
        std::vector<int> idx;
        for (int b = 0; b < 3; ++b) {
            v.clear();
            idx.clear();
            const float base = 170 + b * 75;
            constexpr float kStep = 8;
            for (float x = -kStep; x <= Gfx::W + kStep; x += kStep) {
                const float yb = base + 55 * std::sin(x * 0.0035f + t * 0.22f + b * 2.1f) +
                                 22 * std::sin(x * 0.009f - t * 0.35f + b);
                const float h = 120 + 70 * std::sin(x * 0.006f + t * 0.17f + b * 3.0f);
                const float s1 = std::sin(x * 0.045f + t * 0.9f + b * 5.0f), s2 = std::sin(x * 0.013f - t * 0.4f + b);
                const float ray = 0.35f + 0.65f * std::max(0.0f, s1 * s2 + 0.3f);
                const float edge = std::clamp(std::min(x, Gfx::W - x) / 200.0f, 0.0f, 1.0f);  // fade at the sides
                const float wave = 0.6f + 0.4f * std::sin(x * 0.002f - t * 0.12f + b * 1.3f);  // brighter patches
                const Color c = mix(from[b], to[b], 0.5f + 0.5f * std::sin(x * 0.002f + t * 0.07f + b));
                const uint8_t a = (uint8_t)std::clamp(115 * ray * edge * wave * k, 0.0f, 255.0f);
                const SDL_Color lit{c.r, c.g, c.b, a}, clear{c.r, c.g, c.b, 0};
                const int n = (int)v.size();
                v.push_back({{x, yb - h}, clear, {0, 0}});  // top of the curtain
                v.push_back({{x, yb}, lit, {0, 0}});        // its bright lower edge
                v.push_back({{x, yb + 14}, clear, {0, 0}});  // soft fade below
                if (n >= 3)
                    for (int q : {-3, -2, 1, -3, 1, 0, -2, -1, 2, -2, 2, 1}) idx.push_back(n + q);
            }
            g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
        }
    }

    // Lines as thin quads collected into one geometry call.

    // Stars drifting slowly around their places, joined by faint lines while
    // they are close, so constellations form, stretch and break apart.
    static void constellations(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        stars(g, p, Gfx::H, false);
        constexpr int kN = 64;
        constexpr float kReach = 175;  // px: lines between stars closer than this
        SDL_FPoint pt[kN];
        for (int i = 0; i < kN; ++i) {
            const float sp = 0.03f + 0.05f * hash01(i, 21);
            pt[i] = {hash01(i, 22) * (Gfx::W + 100) - 50 + 70 * std::sin(t * sp + 6.3f * hash01(i, 23)),
                     hash01(i, 24) * (Gfx::H + 100) - 50 + 50 * std::cos(t * sp * 1.3f + 6.3f * hash01(i, 25))};
        }
        const Color lc = mix(p.text, p.btn[2], 0.5f), sc = p.light ? p.muted : p.text;
        Mesh m;
        for (int i = 0; i < kN; ++i)
            for (int j = i + 1; j < kN; ++j) {
                const float dx = pt[i].x - pt[j].x, dy = pt[i].y - pt[j].y, d = std::sqrt(dx * dx + dy * dy);
                if (d >= kReach) continue;
                const float near = 1 - d / kReach;
                m.line(pt[i].x, pt[i].y, pt[j].x, pt[j].y, 1.2f, sdl(lc, 105 * near * near * k), sdl(lc, 105 * near * near * k));
            }
        for (int i = 0; i < kN; ++i) {
            const float tw = 0.6f + 0.4f * std::sin(t * (0.7f + hash01(i, 26)) + 6.3f * hash01(i, 27));
            const float s = hash01(i, 28) > 0.7f ? 3 : 2;
            m.quad({pt[i].x - s / 2, pt[i].y - s / 2}, {pt[i].x + s / 2, pt[i].y - s / 2}, {pt[i].x + s / 2, pt[i].y + s / 2},
                   {pt[i].x - s / 2, pt[i].y + s / 2}, sdl(sc, 170 * tw * k), sdl(sc, 170 * tw * k));
        }
        m.draw(g);
    }

    // Fireflies: warm glowing dots wandering on slow, looping paths, each
    // blinking on its own rhythm, in the theme's caps colour shading to its
    // green (bottom button) colour.
    static void fireflies(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.7f : 1.0f;
        for (int i = 0; i < 42; ++i) {
            const float a = 0.05f + 0.08f * hash01(i, 31), b = 0.04f + 0.07f * hash01(i, 32);
            const float x = hash01(i, 33) * Gfx::W + 120 * std::sin(t * a + 6.3f * hash01(i, 34)) +
                            40 * std::sin(t * a * 3.1f + 6.3f * hash01(i, 35));
            const float y = hash01(i, 36) * Gfx::H + 80 * std::sin(t * b + 6.3f * hash01(i, 37)) +
                            30 * std::cos(t * b * 2.7f + 6.3f * hash01(i, 38));
            // Blink: mostly dim, flaring for a moment now and then.
            const float s = std::sin(t * (0.5f + 0.6f * hash01(i, 39)) + 6.3f * hash01(i, 40));
            const float glow = 0.15f + 0.85f * std::pow(std::max(0.0f, s), 3.0f);
            const Color c = mix(p.caps, p.btn[0], hash01(i, 41) * 0.6f);
            g.radial(x, y, 10 + 16 * glow, withAlpha(c, (uint8_t)(70 * glow * k)), withAlpha(c, 0));
            g.fill({(int)x - 1, (int)y - 1, 3, 3}, withAlpha(p.light ? mix(c, p.text, 0.4f) : mix(c, p.text, 0.5f),
                                                             (uint8_t)((60 + 180 * glow) * k)));
        }
    }

    // Orbits: a small planetary system seen at a slant, off to the right,
    // over twinkling stars: faint tilted orbit rings around a glowing star,
    // and a planet on each, the outer ones slower. Planets on the far side of
    // their ring are dimmer and smaller, so the system reads as 3D.
    static void orbits(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float cx = Gfx::W * 0.68f, cy = Gfx::H * 0.56f;
        constexpr float kTilt = -0.22f, kFlat = 0.38f;  // ring rotation (rad) and height/width
        const float ct = std::cos(kTilt), st = std::sin(kTilt);
        auto at = [&](float a, float r) -> SDL_FPoint {  // angle a on a ring of radius r
            const float x = std::cos(a) * r * 1.3f, y = std::sin(a) * r * kFlat;
            return {cx + x * ct - y * st, cy + x * st + y * ct};
        };
        stars(g, p, Gfx::H, false);

        const Color sun = mix(p.caps, p.text, 0.3f);
        g.radial(cx, cy, 90, withAlpha(sun, (uint8_t)(50 * k)), withAlpha(sun, 0));
        g.fillCircle(cx, cy, 9, withAlpha(sun, (uint8_t)(190 * k)));

        constexpr int kRings = 7, kSeg = 120;
        const Color ring = mix(p.muted, p.btn[2], 0.4f);
        Mesh m;
        for (int i = 0; i < kRings; ++i) {
            const float r = 70 + i * 62 + 14 * hash01(i, 81);
            for (int s = 0; s < kSeg; ++s) {
                const float a0 = s * 6.2832f / kSeg, a1 = (s + 1) * 6.2832f / kSeg;
                // Brighter on the near (lower) half of the ring.
                const float near0 = 0.5f + 0.5f * std::sin(a0), near1 = 0.5f + 0.5f * std::sin(a1);
                const SDL_FPoint p0 = at(a0, r), p1 = at(a1, r);
                m.line(p0.x, p0.y, p1.x, p1.y, 1.0f, sdl(ring, (18 + 30 * near0) * k), sdl(ring, (18 + 30 * near1) * k));
            }
        }
        m.draw(g);

        for (int i = 0; i < kRings; ++i) {
            const float r = 70 + i * 62 + 14 * hash01(i, 81);
            const float speed = 0.9f * std::pow(70 / r, 1.5f);  // rad/s, Kepler-ish
            const float a = 6.2832f * hash01(i, 82) + t * speed;
            const float near = 0.5f + 0.5f * std::sin(a);
            const SDL_FPoint q = at(a, r);
            const float size = (2.5f + 4.5f * hash01(i, 83)) * (0.75f + 0.35f * near);
            const Color c = p.btn[(i * 3 + 1) % 8];
            g.radial(q.x, q.y, size * 3.5f, withAlpha(c, (uint8_t)((25 + 35 * near) * k)), withAlpha(c, 0));
            g.fillCircle(q.x, q.y, size, withAlpha(c, (uint8_t)((110 + 110 * near) * k)));
            if (hash01(i, 84) > 0.55f) {  // a moon
                const float ma = a * 4 + t * 1.3f;
                g.fillCircle(q.x + std::cos(ma) * (size + 9), q.y + std::sin(ma) * (size + 9) * 0.6f, 1.6f,
                             withAlpha(p.light ? p.muted : p.text, (uint8_t)((80 + 90 * near) * k)));
            }
        }
    }

    // Snow: flakes in three depths falling and swaying, the near ones bigger,
    // faster and brighter; each wraps from the bottom back to the top.
    static void snow(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        const Color c = p.light ? p.muted : mix(p.text, p.btn[2], 0.15f);
        Mesh m;
        for (int i = 0; i < 160; ++i) {
            const float d = (float)(i % 3) / 2 + 0.25f * hash01(i, 51);  // 0 far .. ~1.25 near
            const float speed = 14 + 40 * d, s = 1.5f + 2.2f * d;
            const float y = std::fmod(hash01(i, 52) * (H + 40) + t * speed, H + 40) - 20;
            const float x = std::fmod(hash01(i, 53) * W + t * 6 * d + 20 * std::sin(t * (0.4f + 0.5f * hash01(i, 54)) +
                                                                                       6.3f * hash01(i, 55)) + W, W);
            const SDL_Color sc = sdl(c, (40 + 100 * std::min(d, 1.0f)) * k);
            // A small diamond reads as a soft round flake at this size.
            m.quad({x, y - s}, {x + s, y}, {x, y + s}, {x - s, y}, sc, sc);
        }
        m.draw(g);
    }

    // Meteors: still twinkling stars and, every few seconds, a shooting star
    // streaking down across the sky, its tail fading behind it.
    static void meteors(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        stars(g, p, H, false);
        Mesh m;
        for (int i = 0; i < 4; ++i) {
            const float period = 5 + 6 * hash01(i, 61), life = 0.9f + 0.6f * hash01(i, 62);
            const float tt = t + period * hash01(i, 63);
            const int n = (int)(tt / period);
            const float age = tt - n * period;
            if (age >= life) continue;
            const float u = age / life;
            const int seed = i * 977 + n;
            const float x0 = (0.15f + 0.95f * hash01(seed, 64)) * W, y0 = (-0.05f + 0.45f * hash01(seed, 65)) * H;
            const float ang = 2.2f + 0.5f * hash01(seed, 66);  // down and to the left
            const float dist = 380 + 320 * hash01(seed, 67), tail = 140 + 120 * hash01(seed, 68);
            const float hx = x0 + std::cos(ang) * dist * u, hy = y0 + std::sin(ang) * dist * u;
            const float tl = tail * std::min(1.0f, u * 3);  // tail grows in at the start
            const float tx = hx - std::cos(ang) * tl, ty = hy - std::sin(ang) * tl;
            const float fade = std::sin(u * 3.1416f) * k;    // in and out
            const Color c = mix(p.text, i % 2 ? p.btn[2] : p.caps, 0.35f);
            m.line(tx, ty, hx, hy, 2.0f, sdl(c, 0), sdl(c, 230 * fade));
            g.radial(hx, hy, 14, withAlpha(c, (uint8_t)(110 * fade)), withAlpha(c, 0));
        }
        m.draw(g);
    }

    // Tunnel: wireframe rings flying towards you down a tunnel that bends
    // slowly, joined by lines along its length; far rings fade into the dark
    // and the colour shifts from the theme's blue to its symbol colour.
    static void tunnel(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        constexpr int kRings = 18, kSides = 24;
        constexpr float kGap = 1.0f, kNear = 0.6f, kSpeed = 1.4f;  // depth units
        const float shift = std::fmod(t * kSpeed, kGap);
        const float spin = t * 0.08f;
        // The tunnel's centre line at depth z: bends that travel towards you.
        auto centre = [&](float z) -> SDL_FPoint {
            const float w = z + t * kSpeed;
            return {W / 2 + 160 * std::sin(w * 0.18f + t * 0.1f) * (z / 18), H / 2 + 90 * std::cos(w * 0.13f) * (z / 18)};
        };
        SDL_FPoint pt[kRings][kSides];
        float alpha[kRings];
        for (int r = 0; r < kRings; ++r) {
            const float z = kNear + r * kGap - shift + kGap;  // far rings have big r
            const SDL_FPoint c = centre(z);
            const float rad = 520 / z;
            for (int s = 0; s < kSides; ++s) {
                const float a = spin + s * 6.2832f / kSides;
                pt[r][s] = {c.x + rad * std::cos(a) * 1.25f, c.y + rad * std::sin(a)};
            }
            const float d = 1 - (z - kNear) / (kRings * kGap);  // 1 near .. 0 far
            const float in = std::min(1.0f, (z - kNear) / kGap);  // fade the nearest ring out as it passes
            alpha[r] = (10 + 120 * d * d) * in * k;
        }
        Mesh m;
        for (int r = kRings - 1; r >= 0; --r) {
            const float d = alpha[r] / (130 * k);
            const Color c = mix(p.btn[2], p.symbols, std::clamp(d, 0.0f, 1.0f));
            const SDL_Color lc = sdl(c, alpha[r]);
            for (int s = 0; s < kSides; ++s) {
                const SDL_FPoint a = pt[r][s], b = pt[r][(s + 1) % kSides];
                m.line(a.x, a.y, b.x, b.y, 1.0f + d, lc, lc);
                if (r + 1 < kRings && s % 2 == 0)
                    m.line(pt[r + 1][s].x, pt[r + 1][s].y, a.x, a.y, 1.0f, sdl(c, alpha[r + 1] * 0.7f), sdl(c, alpha[r] * 0.7f));
            }
        }
        m.draw(g);
    }

    // Rings spreading from each button press, in that button's colour, from
    // where the button sits on a controller laid over the screen (D-pad on
    // the left, face buttons on the right, shoulders at the top). Faint
    // ambient ripples now and then keep it alive when idle. The only
    // background with state: the ripples in flight.
    void ripples(Gfx& g, const Palette& p, const Gamepad* pad) {
        const uint32_t now = SDL_GetTicks();
        const float W = Gfx::W, H = Gfx::H;
        if (pad && pad->ms != lastPadMs_) {
            lastPadMs_ = pad->ms;
            struct Spot { Btn b; float x, y; };
            const float lx = W * 0.24f, rx = W * 0.76f, cy = H * 0.52f, d = 110;
            const Spot spots[] = {
                {DUp, lx, cy - d}, {DDown, lx, cy + d}, {DLeft, lx - d, cy}, {DRight, lx + d, cy},
                {North, rx, cy - d}, {South, rx, cy + d}, {West, rx - d, cy}, {East, rx + d, cy},
                {L, lx, H * 0.16f}, {R, rx, H * 0.16f},
            };
            for (const Spot& s : spots) {
                if (!(pad->pressed & s.b)) continue;
                const float jx = (hash01((int)pad->ms, s.b) - 0.5f) * 60, jy = (hash01(s.b, (int)pad->ms) - 0.5f) * 60;
                const Color c = (s.b == L || s.b == R) ? p.letters : buttonColor(s.b, p);
                ripples_.push_back({s.x + jx, s.y + jy, now, c, 300, 1.0f});
            }
        }
        if (now >= nextAmbient_) {
            const int seed = (int)(now / 7);
            ripples_.push_back({hash01(seed, 1) * W, hash01(seed, 2) * H, now, p.muted, 220, 0.45f});
            nextAmbient_ = now + 1800 + (uint32_t)(hash01(seed, 3) * 2400);
        }
        if (ripples_.size() > 48) ripples_.erase(ripples_.begin(), ripples_.end() - 48);

        constexpr float kLife = 2600;  // ms
        const float k = p.light ? 0.6f : 1.0f;
        std::erase_if(ripples_, [&](const Ripple& r) { return now - r.start >= kLife; });
        for (const Ripple& r : ripples_) {
            const float prog = (now - r.start) / kLife;            // 0 .. 1
            const float radius = 12 + r.size * std::sqrt(prog);    // fast, then slowing
            const float fade = (1 - prog) * (1 - prog);
            const uint8_t a = (uint8_t)(120 * fade * r.strength * k);
            g.ring(r.x, r.y, radius, 1.5f + 3.0f * (1 - prog), withAlpha(r.c, a));
            if (radius > 50) g.ring(r.x, r.y, radius * 0.62f, 1.5f, withAlpha(r.c, (uint8_t)(a * 0.5f)));
        }
    }

    struct Ripple { float x, y; uint32_t start; Color c; float size, strength; };
    std::vector<Ripple> ripples_;
    uint32_t lastPadMs_ = 0, nextAmbient_ = 0;

    // A retro wireframe landscape: a valley of random wireframe mountains
    // around a flat grid road, scrolling towards the viewer, with stars and
    // a glow in the sky. The terrain is filled with the background and drawn
    // back to front, so near peaks hide what is behind them. Wires in the theme's blue (the left
    // button colour), sky in its accent colour. Stateless like the
    // starfield: the heights hash from world coordinates and everything else
    // comes from the clock. Kept dim so the text stays the brightest thing.
    static void grid(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f;
        const float W = Gfx::W, H = Gfx::H, cx = W / 2, hy = std::round(H * 0.56f);  // horizon
        const float k = p.light ? 0.6f : 1.0f;  // gentler on pale themes
        auto alpha = [k](float a) { return (uint8_t)std::clamp(a * k, 0.0f, 255.0f); };
        const Color sky = p.letters, wire = p.btn[2];

        stars(g, p, hy - 40, true);
        // Sky glow down to the horizon.
        g.gradient({0, (int)hy - 220, (int)W, 220}, withAlpha(sky, 0), withAlpha(sky, 0), withAlpha(sky, alpha(46)),
                   withAlpha(sky, alpha(46)));

        g.fill({0, (int)hy, (int)W, 2}, withAlpha(sky, alpha(110)));

        // Terrain: a grid of columns (x) by rows (z) in world units, the
        // camera 1 unit above the road. Depth z projects to
        // (cx + x * FX / z, hy + (1 - height) * D / z): the road at z = 1 is
        // the bottom edge, and FX > D widens the view so the far mountains
        // reach the screen edges.
        constexpr int kCols = 30, kRows = 30;  // columns each side, rows deep
        constexpr float kColW = 0.6f, kRowD = 0.5f, kSpeed = 1.2f;  // world units, units/s
        const float D = H - hy, FX = 1.6f * D, zFar = kRows * kRowD;
        const float cam = t * kSpeed;            // camera's distance travelled
        const int row0 = (int)std::floor(cam / kRowD);
        auto height = [](int col, int row) {
            const float ax = std::abs(col) * kColW;
            // Flat road in the middle, mountains rising to the sides.
            const float valley = std::clamp((ax - 1.1f) / 2.6f, 0.0f, 1.0f);
            if (valley <= 0) return 0.0f;
            // Big shapes from smooth value noise, plus jagged per-vertex detail.
            const float c = valueNoise(col / 3.0f, row / 3.0f);
            return valley * valley * (0.2f + 3.4f * c * c + 0.6f * hash01(col, row)) * (0.7f + 0.3f * std::min(ax / 8, 1.0f));
        };
        struct P2 { float x, y; };
        std::vector<P2> rowA(2 * kCols + 1), rowB(2 * kCols + 1);  // far, near
        auto project = [&](int i, std::vector<P2>& out) {  // row i (0 nearest) into out
            const int row = row0 + i;
            const float z = row * kRowD - cam + 0.55f;
            // Mountains rise out of the horizon over the last few rows instead
            // of popping up as each new row arrives.
            const float rise = std::clamp((zFar - z) / 4.0f, 0.0f, 1.0f);
            for (int c = -kCols; c <= kCols; ++c)
                out[c + kCols] = {cx + c * kColW * FX / z, hy + (1.0f - rise * height(c, row)) * D / z};
            return z;
        };
        std::vector<SDL_Vertex> v;
        std::vector<int> idx;
        const SDL_Color fill{p.bg.r, p.bg.g, p.bg.b, 255};
        auto quad = [&](P2 a, P2 b, P2 c, P2 d, SDL_Color ca, SDL_Color cb) {  // a,b far; c,d near
            const int n = (int)v.size();
            v.push_back({{a.x, a.y}, ca, {0, 0}});
            v.push_back({{b.x, b.y}, ca, {0, 0}});
            v.push_back({{c.x, c.y}, cb, {0, 0}});
            v.push_back({{d.x, d.y}, cb, {0, 0}});
            for (int q : {0, 1, 2, 0, 2, 3}) idx.push_back(n + q);
        };
        auto line = [&](P2 a, P2 b, float w, SDL_Color ca, SDL_Color cb) {
            const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
            if (len < 0.5f) return;
            const float nx = -dy / len * w / 2, ny = dx / len * w / 2;
            quad({a.x + nx, a.y + ny}, {a.x - nx, a.y - ny}, {b.x - nx, b.y - ny}, {b.x + nx, b.y + ny}, ca, cb);
        };
        auto wireAt = [&](float z) {  // fades into the distance
            const float near = std::clamp(1.0f - z / zFar, 0.0f, 1.0f);
            return SDL_Color{wire.r, wire.g, wire.b, alpha(150 * near * std::sqrt(near))};
        };
        // Strips from far to near: fill, then the far row and the lines
        // towards the near row, so nearer terrain covers what it hides.
        float zFarRow = project(kRows, rowA);
        for (int i = kRows - 1; i >= 0; --i) {
            const float zNear = project(i, rowB);
            if (zNear < 0.2f) break;
            v.clear();
            idx.clear();
            for (int c = 0; c < 2 * kCols; ++c) quad(rowA[c], rowA[c + 1], rowB[c + 1], rowB[c], fill, fill);
            const SDL_Color cf = wireAt(zFarRow), cn = wireAt(zNear);
            for (int c = 0; c < 2 * kCols; ++c) line(rowA[c], rowA[c + 1], 1.4f, cf, cf);
            for (int c = 0; c <= 2 * kCols; ++c) line(rowA[c], rowB[c], 1.4f, cf, cn);
            g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
            std::swap(rowA, rowB);
            zFarRow = zNear;
        }
        // The nearest row's own line.
        v.clear();
        idx.clear();
        const SDL_Color cn = wireAt(zFarRow);
        for (int c = 0; c < 2 * kCols; ++c) line(rowA[c], rowA[c + 1], 1.6f, cn, cn);
        g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
    }

    // Smooth value noise in [0, 1): hashed lattice values, smoothstep-blended.
    static float valueNoise(float x, float y) {
        const int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
        float fx = x - x0, fy = y - y0;
        fx = fx * fx * (3 - 2 * fx);
        fy = fy * fy * (3 - 2 * fy);
        const float a = hash01(x0, y0), b = hash01(x0 + 1, y0), c = hash01(x0, y0 + 1), d = hash01(x0 + 1, y0 + 1);
        return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
    }

    // Stars flying slowly towards the viewer from the centre of the screen.
    // Stateless: each star's depth is a function of the clock, wrapping back
    // to the far plane, so it needs no per-frame state. Kept small and dim so
    // the text stays the brightest thing on screen.
    static void starfield(Gfx& g, bool light) {
        constexpr int kStars = 260;
        constexpr float kCycle = 20.0f;  // seconds for a star to travel from far to near
        const float t = SDL_GetTicks() / 1000.0f;
        const float cx = Gfx::W / 2.0f, cy = Gfx::H / 2.0f;
        uint32_t seed = 0x9E3779B9u;
        auto rnd = [&seed] {  // deterministic xorshift, same sky every frame
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return (seed & 0xFFFFFF) / float(0x1000000);
        };
        auto project = [&](float x, float y, float z, float& sx, float& sy) {
            sx = cx + x / z * cx * 0.5f;
            sy = cy + y / z * cy * 0.5f;
        };
        for (int i = 0; i < kStars; ++i) {
            const float x = rnd() * 2 - 1, y = rnd() * 2 - 1, phase = rnd(), tint = rnd();
            const float z = 0.05f + 0.95f * (1.0f - std::fmod(phase + t / kCycle, 1.0f));  // 1 far .. 0.05 near
            float sx, sy;
            project(x, y, z, sx, sy);
            if (sx < 0 || sy < 0 || sx >= Gfx::W || sy >= Gfx::H) continue;
            const float nearness = (1.0f - z) / 0.95f;  // 0 far .. 1 near
            const int size = nearness > 0.6f ? 3 : nearness > 0.3f ? 2 : 1;
            const uint8_t a = (uint8_t)(90 + 140 * nearness);
            Color c = tint < 0.7f ? Color{225, 232, 255, a} : tint < 0.85f ? Color{170, 215, 255, a}
                                                                           : Color{255, 230, 200, a};
            if (light) c = {60, 64, 80, (uint8_t)(a * 0.7f)};  // dark specks on pale themes
            // Near stars leave a short fading trail back towards the centre.
            if (nearness > 0.45f) {
                for (int k = 1; k <= 3; ++k) {
                    float tx, ty;
                    project(x, y, z + 0.012f * k, tx, ty);
                    g.fill({(int)tx, (int)ty, size - 1 > 0 ? size - 1 : 1, size - 1 > 0 ? size - 1 : 1},
                           withAlpha(c, (uint8_t)(a / (k + 1))));
                }
            }
            g.fill({(int)sx, (int)sy, size, size}, c);
        }
    }

};

}  // namespace

void background(Gfx& g, const Palette& p, const Gamepad* pad) {
    static Backdrop b;
    b.draw(g, p, pad);
}

}  // namespace fam
