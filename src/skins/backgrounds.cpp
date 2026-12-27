// The moving backgrounds, shared by every skin: stateless functions of the
// clock and hashed constants. All are drawn in the theme's colours and stay dim behind the text.
#include <algorithm>
#include <cmath>
#include <vector>

#include "common.h"
#include "settings.h"

namespace fam {
namespace {

class Backdrop {
public:
    void draw(Gfx& g, const Palette& p) {
        switch (background()) {
            case Background::None: break;
            case Background::Starfield: starfield(g, p.light); break;
            case Background::Warp: warp(g, p); break;
            case Background::Asteroids: asteroids(g, p); break;
            case Background::Galaxy: galaxy(g, p); break;
            case Background::Planet: planet(g, p); break;
            case Background::Constellations: constellations(g, p); break;
            case Background::Fireflies: fireflies(g, p); break;
            case Background::Meteors: meteors(g, p); break;
            case Background::Snow: snow(g, p); break;
            case Background::Grid: grid(g, p); break;
            case Background::City: city(g, p); break;
            case Background::Ridges: ridges(g, p); break;
            case Background::Waves: waves(g, p); break;
            case Background::Circuit: circuit(g, p); break;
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

    // The view of the landscapes (city, waves): the camera `camera`
    // above the ground, looking at a horizon `hy`; the ground at depth 1 is the bottom
    // edge of the screen.
    struct View {
        float hy, camera = 1;
        SDL_FPoint at(float x, float y, float z) const {
            const float d = (Gfx::H - hy) / z;
            return {Gfx::W / 2.0f + x * 1.6f * d, hy + (camera - y) / camera * d};
        }
    };

    // City: driving down an avenue through a wireframe city at night, towers
    // on both sides with some of their windows lit, tail lights ahead and
    // headlights coming the other way. Buildings are filled with the
    // background and drawn far to near and outside in, so near ones hide
    // what is behind them, all in one geometry call.
    static void city(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        const View view{std::round(H * 0.62f)};
        const float hy = view.hy;
        stars(g, p, hy - 40, true);
        const Color sky = p.letters, wire = p.btn[2], lamp = mix(p.caps, p.text, 0.25f);
        g.gradient({0, (int)hy - 240, (int)W, 240}, withAlpha(sky, 0), withAlpha(sky, 0), withAlpha(sky, (uint8_t)(50 * k)),
                   withAlpha(sky, (uint8_t)(50 * k)));

        constexpr int kRows = 16, kLots = 5;  // blocks deep, lots each side
        constexpr float kBlock = 1.7f, kDepth = 1.2f, kLot = 1.5f, kWidth = 1.15f, kStreet = 0.95f;
        constexpr float kSpeed = 0.9f, kNear = 0.25f, kFar = kRows * kBlock;
        const int row0 = (int)(t * kSpeed / kBlock);
        const float cam = t * kSpeed - row0 * kBlock;
        const SDL_Color fill = sdl(p.bg, 255);
        auto near = [&](float z) { return std::clamp(1 - z / kFar, 0.0f, 1.0f); };
        Mesh m;

        // The kerbs and the dashes down the middle of the avenue.
        auto along = [&](float x, float z0, float z1, float w, Color c, float a) {
            z0 = std::max(z0, kNear);
            if (z1 <= z0) return;
            const SDL_FPoint n = view.at(x, 0, z0), f = view.at(x, 0, z1);
            m.line(f.x, f.y, n.x, n.y, w, sdl(c, a * near(z1) * k), sdl(c, a * near(z0) * k));
        };
        for (float x : {-kStreet + 0.12f, kStreet - 0.12f}) along(x, kNear, kFar, 1.4f, wire, 130);
        for (int i = 0; i < kRows * 2; ++i) {
            const float z = i * kBlock / 2 - cam;
            along(0, z, z + 0.35f, 1.6f, p.muted, 130);
        }

        for (int i = kRows - 1; i >= 0; --i) {
            const float z0 = i * kBlock - cam, z1 = z0 + kDepth, zn = std::max(z0, kNear);
            if (z1 <= kNear) continue;
            const float fade = near(zn), a = 165 * fade * std::sqrt(fade) * k;
            const float rise = std::clamp((kFar - kBlock - z0) / 5, 0.0f, 1.0f);  // grow out of the horizon
            for (int lot = kLots - 1; lot >= 0; --lot)
                for (int side : {-1, 1}) {
                    const int seed = (row0 + i) * 16 + lot * 2 + (side > 0);
                    const float r = hash01(seed, 91), h = rise * (0.7f + 1.0f * r + 3.0f * r * r * r + 0.25f * lot);
                    const float in = side * (kStreet + lot * kLot), out = in + side * kWidth;
                    const SDL_Color edge = sdl(wire, a), dim = sdl(wire, a * 0.55f);
                    const float zs[2] = {zn, z1};
                    SDL_FPoint lo[2], hi[2];  // the wall along the avenue: near, far
                    for (int e = 0; e < 2; ++e) lo[e] = view.at(in, 0, zs[e]), hi[e] = view.at(in, h, zs[e]);
                    const SDL_FPoint lf = view.at(out, 0, zn), hf = view.at(out, h, zn), hb = view.at(out, h, z1);
                    const bool front = z0 > kNear;  // still ahead of the camera
                    if (h < view.camera) m.quad(hi[1], hb, hf, hi[0], fill, fill);  // its roof, seen from above
                    m.quad(lo[0], hi[0], hi[1], lo[1], fill, fill);
                    if (front) m.quad(lo[0], hi[0], hf, lf, fill, fill);

                    // Lit windows, on the walls near enough to make them out,
                    // dimmer again close by, where they are big.
                    const float wa = 105 * std::clamp((9 - zn) / 5, 0.0f, 1.0f) * std::clamp(zn / 3.5f, 0.25f, 1.0f) * k;
                    if (wa > 4 && lot < 3) {
                        constexpr float kFloor = 0.26f;
                        for (int f = 0; (f + 1) * kFloor < h - 0.05f; ++f) {
                            const float y0 = 0.1f + f * kFloor, y1 = y0 + 0.11f;
                            for (int c = 0; c < 4; ++c) {
                                const int wseed = seed * 64 + f * 8 + c;
                                const float zw0 = z0 + 0.12f + c * 0.26f, zw1 = zw0 + 0.14f;
                                if (hash01(wseed, 92) > 0.66f && zw0 > kNear) {
                                    const SDL_Color wc = sdl(lamp, wa * (0.35f + 0.65f * hash01(wseed, 93)));
                                    m.quad(view.at(in, y0, zw0), view.at(in, y1, zw0), view.at(in, y1, zw1),
                                           view.at(in, y0, zw1), wc, wc);
                                }
                                const float x0 = in + side * (0.12f + c * 0.26f), x1 = x0 + side * 0.14f;
                                if (front && hash01(wseed, 94) > 0.66f) {
                                    const SDL_Color wc = sdl(lamp, wa * (0.35f + 0.65f * hash01(wseed, 95)));
                                    m.quad(view.at(x0, y0, z0), view.at(x0, y1, z0), view.at(x1, y1, z0), view.at(x1, y0, z0),
                                           wc, wc);
                                }
                            }
                        }
                    }

                    auto line = [&](SDL_FPoint u, SDL_FPoint v, SDL_Color c) { m.line(u.x, u.y, v.x, v.y, 1.4f, c, c); };
                    line(hi[1], hi[0], edge);
                    line(lo[1], lo[0], dim);
                    line(lo[1], hi[1], dim);
                    if (h < view.camera) line(hi[1], hb, dim), line(hb, hf, dim);
                    if (front) {
                        line(lo[0], hi[0], edge);
                        line(hi[0], hf, edge);
                        line(lf, hf, dim);
                        line(lo[0], lf, dim);
                    }
                }
        }
        m.draw(g);

        // Traffic, on the right: ahead going our way a little faster or
        // slower (tail lights), on the left coming towards us (headlights).
        for (int i = 0; i < 10; ++i) {
            const bool ours = i % 2;
            const float v = ours ? 0.5f * (hash01(i, 96) - 0.5f) : -(1.8f + 0.8f * hash01(i, 96));
            float z = std::fmod(hash01(i, 97) * kFar + t * v, kFar);
            if (z < 0) z += kFar;
            if (z < 0.5f) continue;
            const float a = std::min(1.0f, (z - 0.5f) / 0.5f) * std::min(1.0f, (kFar - z) / 4) * k;
            const Color c = ours ? p.btn[1] : p.light ? p.muted : mix(lamp, p.text, 0.5f);
            for (float dx : {-0.09f, 0.09f}) {
                const SDL_FPoint q = view.at((ours ? 0.42f : -0.42f) + dx, 0.14f, z);
                const float r = std::max(1.2f, 7 / z);
                g.radial(q.x, q.y, r * 3, withAlpha(c, (uint8_t)(80 * a)), withAlpha(c, 0));
                g.radial(q.x, q.y, r, withAlpha(c, (uint8_t)(210 * a)), withAlpha(c, (uint8_t)(60 * a)));
            }
        }
    }

    // Waves: a sea of points of light rolling under the stars. Swells from
    // three directions lift the points; those on the crests are brighter and
    // shade from the theme's blue to its symbol colour.
    static void waves(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.75f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        const View view{std::round(H * 0.42f)};
        const float hy = view.hy;
        stars(g, p, hy - 20, true);
        const Color sky = p.letters, low = p.btn[2], high = mix(p.symbols, p.text, 0.25f);
        g.gradient({0, (int)hy - 160, (int)W, 160}, withAlpha(sky, 0), withAlpha(sky, 0), withAlpha(sky, (uint8_t)(36 * k)),
                   withAlpha(sky, (uint8_t)(36 * k)));

        // Rows are spaced evenly in 1/z^0.6, closing up towards the horizon
        // without merging; columns are even in the world.
        constexpr int kRows = 60;
        Mesh m;
        for (int i = 0; i < kRows; ++i) {
            const float u = (i + 0.5f) / kRows;  // 0 far .. 1 near
            const float z = std::pow(0.08f + 1.07f * u, -1 / 0.6f);
            const float gap = std::max(0.075f, 0.026f * z);  // no denser than the screen can show
            const float half = (W / 2 + 20) * z / (1.6f * (H - hy));
            const int n = (int)(half / gap);
            for (int c = -n; c <= n; ++c) {
                const float x = c * gap;
                const float y = 0.13f * std::sin(x * 1.1f + z * 1.7f + t * 0.8f) + 0.08f * std::sin(x * 2.3f - z * 1.2f + t * 1.1f) +
                                0.06f * std::sin(x * 0.6f + z * 3.4f + t * 1.5f);
                const SDL_FPoint q = view.at(x, y, z);
                // Far away the crests are closer than the points: even them out.
                const float crest = std::clamp(0.5f + y / 0.44f * std::min(1.0f, 7 / z), 0.0f, 1.0f);
                const float far = std::min(1.0f, 0.25f + u * 4);  // fade into the horizon
                const float s = (0.8f + 1.0f * u) * (0.8f + 0.5f * crest);
                const SDL_Color sc = sdl(mix(low, high, crest * crest), (28 + 170 * crest * crest) * far * k);
                m.quad({q.x - s, q.y - s}, {q.x + s, q.y - s}, {q.x + s, q.y + s}, {q.x - s, q.y + s}, sc, sc);
            }
        }
        m.draw(g);
    }

    // Asteroids: wireframe rocks tumbling slowly towards you through still
    // stars. Each is an icosahedron with its corners pushed in and out,
    // filled with the background so it hides what is behind it; it comes
    // back as a new rock, somewhere else, once it has passed.
    static void asteroids(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        stars(g, p, Gfx::H, false);
        constexpr float A = 0.5257f, B = 0.8507f;
        static constexpr float kCorner[12][3] = {{-A, B, 0}, {A, B, 0}, {-A, -B, 0}, {A, -B, 0}, {0, -A, B}, {0, A, B},
                                                 {0, -A, -B}, {0, A, -B}, {B, 0, -A}, {B, 0, A}, {-B, 0, -A}, {-B, 0, A}};
        static constexpr int kFace[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                                             {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                                             {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
        constexpr int kRocks = 22;
        constexpr float kCycle = 38, kFar = 12, kNear = 0.7f, kFocal = 620;  // seconds from far to near; depths; px
        struct Rock { float z; int seed; } rocks[kRocks];
        for (int i = 0; i < kRocks; ++i) {
            const float u = t / kCycle + (i + hash01(i, 101)) / kRocks;
            rocks[i] = {kFar - (kFar - kNear) * (u - std::floor(u)), i + kRocks * (int)std::floor(u)};
        }
        std::sort(rocks, rocks + kRocks, [](const Rock& a, const Rock& b) { return a.z > b.z; });
        Mesh m;
        for (const Rock& r : rocks) {
            // Somewhere around the line of sight, never on it: they pass by.
            const float dir = 6.2832f * hash01(r.seed, 102), off = 0.8f + 2.6f * hash01(r.seed, 103);
            const float x = std::cos(dir) * off * 1.5f, y = std::sin(dir) * off, size = 0.16f + 0.3f * hash01(r.seed, 104);
            const float a = t * (0.15f + 0.35f * hash01(r.seed, 105)) + dir, b = t * (0.1f + 0.3f * hash01(r.seed, 106));
            const float ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
            SDL_FPoint q[12];
            for (int c = 0; c < 12; ++c) {
                const float bump = size * (0.72f + 0.5f * hash01(r.seed * 12 + c, 107));
                const float px = kCorner[c][0] * bump, py = kCorner[c][1] * bump, pz = kCorner[c][2] * bump;
                const float x1 = px * ca + pz * sa, z1 = pz * ca - px * sa;
                const float y1 = py * cb - z1 * sb, z2 = z1 * cb + py * sb;
                const float d = kFocal / std::max(0.2f, r.z + z2);
                q[c] = {Gfx::W / 2.0f + (x + x1) * d, Gfx::H / 2.0f + (y + y1) * d};
            }
            const float near = 1 - r.z / kFar;
            const float fade = std::min(1.0f, (kFar - r.z) / 2) * std::min(1.0f, (r.z - kNear) / 0.6f) * k;
            const Color c = mix(p.btn[2], hash01(r.seed, 108) > 0.5f ? p.symbols : p.letters, 0.55f * hash01(r.seed, 109));
            for (int pass = 0; pass < 2; ++pass)  // the filling, then the wires
                for (const auto& f : kFace) {
                    const SDL_FPoint u = q[f[0]], v = q[f[1]], w = q[f[2]];
                    const float cross = (v.x - u.x) * (w.y - u.y) - (v.y - u.y) * (w.x - u.x);
                    if (cross >= 0) continue;  // facing away
                    if (pass == 0) {
                        const SDL_Color body = sdl(mix(p.bg, c, 0.07f), 255 * fade / k);
                        m.quad(u, v, w, w, body, body);
                        continue;
                    }
                    const SDL_Color wc = sdl(c, (45 + 95 * near) * fade);
                    for (int e = 0; e < 3; ++e) {
                        const SDL_FPoint s = q[f[e]], d = q[f[(e + 1) % 3]];
                        m.line(s.x, s.y, d.x, d.y, 1.0f + 0.6f * near, wc, wc);
                    }
                }
        }
        m.draw(g);
    }

    // Galaxy: a spiral galaxy seen at a slant, turning very slowly: a glowing
    // core and two arms of small stars, warm at the centre and shading to the
    // theme's blue and accent colours outwards.
    static void galaxy(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.7f : 1.0f;
        const float cx = Gfx::W * 0.56f, cy = Gfx::H * 0.5f, R = 620;
        constexpr float kTilt = -0.35f, kFlat = 0.42f;  // its angle on screen (rad) and height/width
        const float ct = std::cos(kTilt), st = std::sin(kTilt), turn = t * 0.035f;
        stars(g, p, Gfx::H, false);
        const Color core = mix(p.caps, p.text, 0.4f);
        g.radial(cx, cy, 210, withAlpha(core, (uint8_t)(34 * k)), withAlpha(core, 0));
        g.radial(cx, cy, 80, withAlpha(core, (uint8_t)(80 * k)), withAlpha(core, 0));
        // A normal-ish random number in -1..1, for scatter around the arms.
        auto scatter = [](int i, int c) { return (hash01(i, c) + hash01(i, c + 1) + hash01(i, c + 2)) / 1.5f - 1; };
        Mesh m;
        for (int i = 0; i < 2400; ++i) {
            const float u = hash01(i, 111), r = 0.03f + 0.97f * std::pow(u, 1.25f);  // 0 core .. 1 rim
            const bool loose = i % 5 == 0;  // a few between the arms
            float a = 2.7f * std::log(r) + (i % 2) * 3.1416f + scatter(i, 112) * (1.05f - 0.35f * r);
            if (loose) a = 6.2832f * hash01(i, 115);
            a -= turn;
            const float x = std::cos(a) * r * R, y = std::sin(a) * r * R * kFlat + scatter(i, 116) * 26 * (1 - r);
            const float sx = cx + x * ct - y * st, sy = cy + x * st + y * ct;
            const float tw = 0.75f + 0.25f * std::sin(t * (0.5f + hash01(i, 119)) + 6.3f * hash01(i, 120));
            const Color outer = hash01(i, 121) > 0.75f ? p.letters : p.btn[2];
            const Color c = mix(core, mix(outer, p.text, 0.25f), std::min(1.0f, r * 2.2f));
            const float big = hash01(i, 122), s = big > 0.95f ? 1.6f : big > 0.6f ? 1.15f : 0.9f;
            const SDL_Color sc = sdl(c, (loose ? 80 : 115 + 90 * big) * (1.1f - 0.5f * r) * tw * k);
            m.quad({sx - s, sy - s}, {sx + s, sy - s}, {sx + s, sy + s}, {sx - s, sy + s}, sc, sc);
        }
        m.draw(g);
    }

    // Warp: the starfield at speed. Stars stretched into streaks fly out from
    // the centre, in surges: the streaks lengthen as the ship speeds up and
    // shrink back as it slows.
    static void warp(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.7f : 1.0f;
        const float cx = Gfx::W / 2.0f, cy = Gfx::H / 2.0f;
        constexpr float kSpeed = 0.16f, kSurge = 0.35f;  // trips per second; rad/s
        // The distance flown is the integral of the speed, so nothing jumps.
        const float flown = kSpeed * (t - 0.75f / kSurge * std::cos(t * kSurge));
        const float speed = 1 + 0.75f * std::sin(t * kSurge);  // 0.25 .. 1.75
        Mesh m;
        for (int i = 0; i < 260; ++i) {
            const float u = flown + hash01(i, 131);
            const int seed = i + 260 * (int)std::floor(u);  // elsewhere on each trip
            const float z = 1.02f - (u - std::floor(u));     // 1 far .. 0 near
            const float dir = 6.2832f * hash01(seed, 132), off = 50 + 420 * hash01(seed, 133);
            const float r0 = off / (z + 0.02f + 0.085f * speed), r1 = off / z;  // tail, head
            if (r0 > 760) continue;
            const float near = 1 - z, dx = std::cos(dir), dy = std::sin(dir);
            const float a = std::min(1.0f, near * 5) * (35 + 130 * near) * k;
            const float tint = hash01(seed, 134);
            const Color c = mix(p.text, tint > 0.8f ? p.letters : tint > 0.35f ? p.btn[2] : p.symbols, 0.55f);
            m.line(cx + dx * r0, cy + dy * r0, cx + dx * r1, cy + dy * r1, 1.0f + 1.4f * near, sdl(c, 0), sdl(c, a));
        }
        m.draw(g);
    }

    // Planet: a huge globe turning slowly below, its top half filling the
    // bottom of the screen, drawn in points: land bright, sea faint. The sun
    // is off to the left; on the night side the land goes dark and its cities
    // light up. A thin glow of air follows the edge.
    static void planet(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.75f : 1.0f;
        constexpr float R = 820, kTilt = 0.35f;
        const float cx = Gfx::W * 0.54f, cy = Gfx::H * 0.46f + R;
        stars(g, p, Gfx::H, false);

        // The points, evenly spread over the sphere, worked out once.
        struct Dot { float x, y, z; bool land; float city; };
        static const std::vector<Dot> dots = [] {
            constexpr int kN = 22000;
            std::vector<Dot> d(kN);
            for (int i = 0; i < kN; ++i) {
                const float y = 1 - 2 * (i + 0.5f) / kN, r = std::sqrt(1 - y * y);
                const float a = std::fmod(i * 2.39996323, 6.283185307179586);
                const float x = std::cos(a) * r, z = std::sin(a) * r;
                // Continents: noise over three slices of the sphere.
                auto n = [&](float f, float o) {
                    return (valueNoise(x * f + o, y * f + o) + valueNoise(y * f + o * 2, z * f + o) +
                            valueNoise(z * f + o * 3, x * f + o)) / 3;
                };
                const float h = 0.7f * n(3.1f, 20) + 0.3f * n(8.3f, 50);
                d[i] = {x, y, z, h > 0.525f, hash01(i, 141)};
            }
            return d;
        }();

        // Air: a ring of light just outside the edge, over a dark globe.
        const Color air = p.btn[2], land = mix(p.symbols, p.btn[2], 0.25f), sea = p.btn[2], lamp = p.caps;
        const float lx = -0.98f, ly = -0.15f, lz = -0.05f;  // towards the sun (screen axes, z to the viewer)
        Mesh m;
        constexpr int kSeg = 96;
        const SDL_Color body = sdl(p.bg, 255);
        auto angle = [](int s) { return -1.5708f + (s / (float)kSeg - 0.5f) * 2.0f; };
        for (int s = 0; s < kSeg; ++s) {
            const float a = angle(s), b = angle(s + 1);
            const SDL_FPoint u{cx + std::cos(a) * R, cy + std::sin(a) * R}, v{cx + std::cos(b) * R, cy + std::sin(b) * R};
            m.quad(u, v, {v.x, Gfx::H + 40.0f}, {u.x, Gfx::H + 40.0f}, body, body);
        }
        SDL_FPoint q0{}, a0{}, b0{};
        float lit0 = 0;
        for (int s = 0; s <= kSeg; ++s) {
            const float a = angle(s), c = std::cos(a), sn = std::sin(a);
            const SDL_FPoint q{cx + c * R, cy + sn * R}, o{cx + c * (R + 26), cy + sn * (R + 26)}, in{cx + c * (R - 40), cy + sn * (R - 40)};
            const float lit = 0.15f + 0.85f * std::clamp(0.35f + c * lx + sn * ly, 0.0f, 1.0f);
            if (s) {
                const float glow = (lit + lit0) / 2 * k;
                m.quad(a0, o, q, q0, sdl(air, 0), sdl(air, 70 * glow));
                m.quad(b0, in, q, q0, sdl(air, 0), sdl(air, 55 * glow));
                m.line(q0.x, q0.y, q.x, q.y, 1.4f, sdl(air, 170 * lit0 * k), sdl(air, 170 * lit * k));
            }
            q0 = q, a0 = o, b0 = in, lit0 = lit;
        }

        const float turn = t * 0.022f, ct = std::cos(turn), st = std::sin(turn), ci = std::cos(kTilt), si = std::sin(kTilt);
        for (size_t i = 0; i < dots.size(); ++i) {
            const Dot& d = dots[i];
            // Turn about its axis, then lean the axis over sideways and
            // towards the viewer, which brings the middle latitudes into view.
            const float x1 = d.x * ct + d.z * st, z1 = d.z * ct - d.x * st;
            const float x2 = x1 * ci - d.y * si, y2 = d.y * ci + x1 * si;
            const float y = y2 * 0.6f - z1 * 0.8f, z = z1 * 0.6f + y2 * 0.8f;
            if (z < 0.02f) continue;
            const float sx = cx + x2 * R, sy = cy + y * R;
            if (sy > Gfx::H + 4 || sx < -4 || sx > Gfx::W + 4) continue;
            const float day = std::clamp((x2 * lx + y * ly + z * lz) * 2.2f + 0.1f, 0.0f, 1.0f);
            const float edge = std::min(1.0f, z * 4);
            float a, s = 0.9f;
            Color c;
            if (d.land) {
                c = land, a = 26 + 120 * day, s = 1.35f;
                if (day < 0.3f && d.city > 0.72f) {
                    const float on = 1 - day / 0.3f;
                    c = mix(land, lamp, on), a += 130 * on * (0.5f + 0.5f * hash01((int)i, 142));
                }
            } else {
                c = sea, a = 14 + 42 * day;
            }
            const SDL_Color sc = sdl(c, a * edge * k);
            m.quad({sx - s, sy - s}, {sx + s, sy - s}, {sx + s, sy + s}, {sx - s, sy + s}, sc, sc);
        }
        m.draw(g);
    }

    // Ridges: mountain ranges one behind the other, sliding past sideways,
    // the near ones faster, with a big striped sun setting behind them.
    // Drawn far to near, each filled so it hides what is behind it.
    static void ridges(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.6f : 1.0f;
        const float W = Gfx::W, H = Gfx::H;
        stars(g, p, H * 0.6f, false);
        const Color sun = p.letters, sunTop = p.caps, wire = p.btn[2];
        const float sx = W * 0.68f, sy = H * 0.47f, R = 150;
        g.radial(sx, sy, R * 2.3f, withAlpha(sun, (uint8_t)(38 * k)), withAlpha(sun, 0));
        Mesh m;
        // The sun, in bands that thin out and part towards the bottom.
        constexpr int kBands = 60;
        for (int b = 0; b < kBands; ++b) {
            const float v0 = b / (float)kBands, v1 = (b + 1) / (float)kBands;
            if (v0 > 0.45f && std::fmod((v0 - 0.45f) * 11, 1.0f) < 0.15f + 0.6f * (v0 - 0.45f)) continue;
            const float y0 = -R + 2 * R * v0, y1 = -R + 2 * R * v1;
            const float w0 = std::sqrt(std::max(0.0f, R * R - y0 * y0)), w1 = std::sqrt(std::max(0.0f, R * R - y1 * y1));
            m.quad({sx - w0, sy + y0}, {sx + w0, sy + y0}, {sx + w1, sy + y1}, {sx - w1, sy + y1},
                   sdl(mix(sunTop, sun, v0), 72 * k), sdl(mix(sunTop, sun, v1), 72 * k));
        }

        constexpr int kRanges = 6;
        constexpr float kStep = 8;
        for (int r = 0; r < kRanges; ++r) {
            const float d = r / (float)(kRanges - 1);  // 0 far .. 1 near
            const float base = H * (0.60f + 0.36f * d), tall = 130 + 60 * d, wide = 150 + 190 * d;
            const float scroll = t * (3 + 26 * d * d);
            auto crest = [&](float x) {
                const float u = x / wide, o = 40.0f * r;
                // Peaks with sharp tops: folded noise, with smaller ones on it.
                const float a = 1 - std::abs(2 * valueNoise(u, o) - 1), b = 1 - std::abs(2 * valueNoise(u * 2.7f, o + 9) - 1);
                return base - tall * (0.65f * a * a + 0.25f * b + 0.10f * valueNoise(u * 9, o + 17));
            };
            const SDL_Color top = sdl(mix(p.bg, wire, 0.10f + 0.05f * (1 - d)), 255), body = sdl(p.bg, 255);
            const SDL_Color line = sdl(mix(sun, wire, 0.35f + 0.65f * d), (60 + 95 * d) * k);
            // Sample at fixed places on the range, so its peaks don't
            // shimmer as it slides.
            // Filled down to where the next range is sure to cover.
            const float foot = r + 1 < kRanges ? base + H * 0.36f / (kRanges - 1) + 1 : H;
            const float first = std::floor(scroll / kStep) * kStep;
            float x0 = first - scroll, y0 = crest(first);
            for (int i = 1; x0 < W; ++i) {
                const float x1 = first + i * kStep - scroll, y1 = crest(first + i * kStep);
                m.quad({x0, y0}, {x1, y1}, {x1, y1 + 90}, {x0, y0 + 90}, top, body);
                if (std::min(y0, y1) + 90 < foot)
                    m.quad({x0, y0 + 90}, {x1, y1 + 90}, {x1, std::max(foot, y1 + 90)}, {x0, std::max(foot, y0 + 90)}, body, body);
                m.line(x0, y0, x1, y1, 1.6f, line, line);
                x0 = x1, y0 = y1;
            }
        }
        m.draw(g);
    }

    // Circuit: a circuit board's traces, running straight and turning at 45
    // degrees without ever crossing, with pulses of light travelling along
    // them from pad to pad; a pad lights up as a pulse reaches it.
    static void circuit(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.65f : 1.0f;
        constexpr int kCell = 32, kCols = Gfx::W / kCell + 2, kRows = Gfx::H / kCell + 2;
        using Trace = std::vector<SDL_FPoint>;
        // Routed once, on a lattice: each trace wanders from a free point,
        // mostly straight on, until it is long enough or boxed in.
        static const std::vector<Trace> traces = [] {
            static constexpr int kDir[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
            std::vector<char> used(kCols * kRows), diagonal(kCols * kRows);
            std::vector<Trace> out;
            int roll = 0;
            auto rnd = [&roll] { return hash01(++roll, 151); };
            for (int tries = 0; tries < 900; ++tries) {
                int x = (int)(rnd() * kCols), y = (int)(rnd() * kRows), dir = (int)(rnd() * 4) * 2;
                if (used[y * kCols + x]) continue;
                const int want = 6 + (int)(rnd() * 20);
                std::vector<int> path{y * kCols + x};
                used[path[0]] = 1;
                while ((int)path.size() < want) {
                    const int turn = rnd() < 0.5f ? 1 : 7, keep = rnd() < 0.8f;
                    bool moved = false;
                    for (int option : {keep ? 0 : turn, keep ? turn : 0, 8 - turn}) {
                        const int nd = (dir + option) % 8, nx = x + kDir[nd][0], ny = y + kDir[nd][1];
                        if (nx < 0 || ny < 0 || nx >= kCols || ny >= kRows || used[ny * kCols + nx]) continue;
                        // Two diagonals through the same cell would cross.
                        const int cell = std::min(y, ny) * kCols + std::min(x, nx);
                        if (nd % 2) {
                            if (diagonal[cell]) continue;
                            diagonal[cell] = 1;
                        }
                        x = nx, y = ny, dir = nd, moved = true;
                        used[y * kCols + x] = 1;
                        path.push_back(y * kCols + x);
                        break;
                    }
                    if (!moved) break;
                }
                if (path.size() < 4) continue;  // its points stay free of others: a gap
                Trace tr;
                for (int c : path) tr.push_back({(c % kCols) * (float)kCell - 8, (c / kCols) * (float)kCell - 8});
                out.push_back(std::move(tr));
            }
            return out;
        }();

        const Color wire = p.btn[2];
        const Color light[3] = {p.symbols, p.letters, p.caps};
        Mesh m;
        for (size_t i = 0; i < traces.size(); ++i) {
            const Trace& tr = traces[i];
            const int n = (int)tr.size() - 1;
            const SDL_Color wc = sdl(wire, 42 * k);
            for (int s = 0; s < n; ++s) m.line(tr[s].x, tr[s].y, tr[s + 1].x, tr[s + 1].y, 1.6f, wc, wc);

            // A pulse every few seconds: `head` is how far along it is, in
            // steps; its tail is still arriving for a while after it lands.
            constexpr float kPace = 7, kTail = 4.5f;  // steps/s, steps
            const float period = 5 + 7 * hash01((int)i, 152);
            const float tt = t + period * hash01((int)i, 153);
            const int trip = (int)(tt / period);
            const float head = (tt - trip * period) * kPace;
            const bool back = hash01((int)i * 31 + trip, 154) > 0.5f;
            const Color c = light[(int)(hash01((int)i, 155) * 3)];
            auto at = [&](float s) -> SDL_FPoint {
                s = std::clamp(back ? n - s : s, 0.0f, (float)n);
                const int e = std::min((int)s, n - 1);
                const float f = s - e;
                return {tr[e].x + (tr[e + 1].x - tr[e].x) * f, tr[e].y + (tr[e + 1].y - tr[e].y) * f};
            };
            auto glow = [&](float s) { return 200 * std::clamp(1 - (head - s) / kTail, 0.0f, 1.0f) * k; };
            // Split at the corners, so the tail follows the bends.
            for (float s = std::max(0.0f, head - kTail); s < std::min(head, (float)n);) {
                const float e = std::min({std::floor(s) + 1, head, (float)n});
                const SDL_FPoint a = at(s), b = at(e);
                m.line(a.x, a.y, b.x, b.y, 2.2f, sdl(c, glow(s)), sdl(c, glow(e)));
                s = e;
            }
            const SDL_FPoint h = at(head);
            if (head < n) g.radial(h.x, h.y, 12, withAlpha(c, (uint8_t)(90 * k)), withAlpha(c, 0));

            for (int e = 0; e < 2; ++e) {
                const SDL_FPoint q = e ? tr[n] : tr[0];
                const float since = head - ((e == 1) != back ? n : 0);  // steps since a pulse left or landed here
                const float on = since < 0 ? 0.0f : std::max(0.0f, 1 - since / 7);
                g.fillCircle(q.x, q.y, 4.5f, mix(p.bg, wire, 0.28f * k));
                if (on > 0) {
                    g.radial(q.x, q.y, 18, withAlpha(c, (uint8_t)(110 * on * k)), withAlpha(c, 0));
                    g.fillCircle(q.x, q.y, 4.5f, withAlpha(c, (uint8_t)(200 * on * k)));
                }
            }
        }
        m.draw(g);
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

void background(Gfx& g, const Palette& p) {
    static Backdrop b;
    b.draw(g, p);
}

}  // namespace fam
