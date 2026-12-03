// Rail: a sidebar layout. A full-height rail at the left holds the brand,
// a big clock, the battery, the counts, the mode and a legend of the keys,
// one per row; the document gets the rest of the screen, top to bottom.
// The commit timer drains down the rail's right edge. In focus mode the
// rail goes and the content takes the whole width. Same button colours and
// characters by kind as every skin.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../utf8.h"
#include "common.h"
#include "settings.h"

namespace {
using namespace fam;

class Rail : public Skin {
public:
    const char* name() const override { return "rail"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P, v.pad);
        focus_ = v.focus;
        if (focus_) {
            if (!v.toast.empty()) {
                Font& t = g.font(P.mono, 17);
                const int w = Gfx::measure(t, v.toast);
                g.fill({Gfx::W - mx() - w - 16, 8, w + 32, t.lineH() + 12}, P.surface);
                g.draw(t, Gfx::W - mx() - w, 14, v.toast, ink(P.caps, P));
            }
            return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};
        }
        const Rect r = rail();
        g.fill(r, P.surface);
        g.fill({r.x, r.y, r.w, 4}, P.letters);
        const int x = r.x + kPad, w = r.w - 2 * kPad;
        int y = r.y + 20;
        Font& brand = g.font(P.bold, 22), &app = g.font(P.mono, 22);
        headX_ = x + g.draw(brand, x, y, "padshell", ink(P.letters, P)) + 10;
        headX_ += g.draw(app, headX_, y, v.heading, P.muted);
        headY_ = y + brand.lineH() / 2;
        y += brand.lineH() + 14;
        Font& clock = g.font(P.bold, 52);
        g.draw(clock, x - 2, y, v.clock, P.text);
        y += clock.lineH() + 4;
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            batteryIcon(g, {x, y + 4, 30, 14}, v.battery, P.muted, c);
            Font& f = g.font(P.mono, 18);
            std::string s = std::to_string(v.battery) + "%";
            if (v.charging) s += " charging";
            g.draw(f, x + 44, y + 11 - f.lineH() / 2, s, v.charging || v.battery <= 15 ? ink(c, P) : P.muted);
            y += 30;
        }
        if (!v.toast.empty()) {
            Font& f = g.font(P.mono, 16);
            for (const std::string& line : fitLines(f, v.toast, w, 2)) {
                g.draw(f, x, y + 4, line, ink(P.caps, P));
                y += f.lineH() + 2;
            }
            y += 6;
        }
        y += 10;
        g.fill({x, y, w, 2}, P.raised);
        railY_ = y + 16;
        return content();
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        if (focus_) {
            Font& f = g.font(P.mono, 38);
            const int rows = std::max(3, (timerY() - 40 - focusTop()) / 54);
            document(g, {mx(), focusTop(), Gfx::W - 2 * mx(), rows * 54}, v, P, {&f, 54, 6}, top_);
            if (v.held & (ZL | ZR)) strip(g, v);
            else timerBar(g, v);
            return;
        }
        // A smaller face than the other skins, as the rail takes a fifth of
        // the width; smaller again with wide margins, keeping 40 columns.
        const Rect c = content();
        int size = 34;
        while (size > 24 && c.w / std::max(1, g.font(P.mono, size).cellW()) < 40) size -= 2;
        Font& f = g.font(P.mono, size);
        const int lh = f.lineH() + 12, rows = std::max(3, (c.h - 8) / lh);
        document(g, {c.x, c.y + 4, c.w, rows * lh}, v, P, {&f, lh, 6}, top_);
        if (v.modified) g.fillCircle(headX_ + 10, headY_, 5, ink(P.caps, P));  // unsaved
        info(g, {{"line", std::to_string(v.cursorLine + 1) + " of " + std::to_string(v.lineCount())},
                 {"column", std::to_string(v.cursorCol + 1)},
                 {"chars", std::to_string(v.chars())}});
        keys(g, v);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        if (focus_ && !v.input) {
            const Rect page{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - 20 - focusTop() - kLinkRowH};
            pageView(g, page, v, P, pageLook());
            if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
            loadingBar(g, v.loading);
            return;
        }
        const Rect c = content();
        Font& meta = g.font(P.mono, 17);
        if (!focus_) g.draw(meta, c.x, c.y, shortUrl(v.url, std::max(10, c.w / std::max(1, meta.cellW()))), P.muted);
        const Rect page{c.x, c.y + 40, c.w - 14, c.h - 40 - (v.input ? 0 : kLinkRowH + 8)};
        if (v.input) {
            prompt(g, page, v);
            if (focus_) {
                strip(g, v.field);
                return;
            }
            info(g, {{"status", v.status}});
            keys(g, v.field);
            return;
        }
        pageView(g, page, v, P, pageLook());
        if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 8, page.w, kLinkRowH}, v.linkUrl);
        std::vector<std::pair<const char*, std::string>> rows = {{"status", v.status}};
        if (v.layout) rows.push_back({"links", std::to_string(v.layout->links.size())});
        info(g, rows);
        if (v.loading) flag(g, "loading", P.caps);
        legend(g,
               {{{DUp, DDown}, "links"},
                {{confirmBtn()}, "open"},
                {{backBtn()}, v.loading ? "stop" : "back"},
                {{West}, "address"},
                {{North}, "home"},
                {{Plus}, "menu"}},
               v.held);
        edgeLoading(g, v.loading);
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        std::string fresh;
        for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
        const Rect c = focus_ ? Rect{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - focusTop()} : content();
        if (!focus_) info(g, {{"lesson", std::to_string(v.lesson) + " / " + std::to_string(v.lessons)},
                              {"letters", v.layout},
                              {"new", fresh}});
        if (v.results) {
            results(g, c, v);
            return;
        }
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), cols = std::max(1, c.w / cw), pitch = 104;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        const int top = c.y + 30, hy = c.y + c.h - 110;
        const int maxRows = std::clamp((hy - 20 - top) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = top;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = c.x + (int)(k - rows[r].first) * cw;
                const std::string ch(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, ch, P.muted);
                } else if (k == v.pos) {
                    g.fill({x - 2, y - 4, cw + 4, f.lineH() + 8}, flash ? P.commands : P.surface);
                    g.fill({x - 2, y + f.lineH() + 4, cw + 4, 5}, flash ? P.commands : P.letters);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", flash ? P.dark : P.muted);
                    else g.draw(fb, x, y, ch, flash ? P.dark : P.text);
                    const int uy = y + f.lineH() + 14;
                    if (v.input.tap->hasPending()) {
                        g.fill({x - 2, uy, cw + 4, f.lineH()}, buttonColor(pendingButton(v.input), P));
                        g.draw(fb, x, uy, v.input.tap->pendingText(), P.dark);
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, ch, P.text);
                }
            }
        }
        // The hint, then the lesson's progress.
        const int s = 34;
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.mono, 24), &hb = g.font(P.bold, 24);
            int x = c.x + g.draw(hf, c.x, hy + (s - hf.lineH()) / 2, "next", P.muted) + 16;
            const Color bc = buttonColor(v.hintBtn, P);
            badge(g, x, hy, s, v.hintBtn, v.hintBtn == R ? P.muted : bc, P.dark, P.bold);
            x += s + 12;
            if (v.hintBtn == R) {
                g.draw(hf, x, hy + (s - hf.lineH()) / 2, "space", P.text);
            } else if (const auto* gr = groupFor(MultiTap::Mode::Letters, v.hintBtn)) {
                for (int i = 0; gr->chars[i]; ++i, x += s) {
                    const bool tgt = gr->chars[i] == v.hintChar;
                    if (tgt) g.fill({x, hy, s, s}, bc);
                    g.drawCentered(tgt ? hb : hf, x + s / 2, hy + (s - hf.lineH()) / 2, std::string(1, gr->chars[i]),
                                   tgt ? P.dark : ink(bc, P));
                }
                const int n = pressesFor(v.hintBtn, v.hintChar);
                g.draw(hf, x + 12, hy + (s - hf.lineH()) / 2, n == 1 ? "1 press" : std::to_string(n) + " presses", P.muted);
            }
        }
        const int py = c.y + c.h - 44;
        g.fill({c.x, py, c.w, 6}, P.surface);
        if (!t.empty()) g.fill({c.x, py, (int)(c.w * (double)v.pos / t.size()), 6}, P.letters);
        if (focus_) {
            if (v.input.held & (ZL | ZR)) strip(g, v.input);
            else timerBar(g, v.input);
            return;
        }
        keys(g, v.input);
    }

    // --- Radio ---------------------------------------------------------------

    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        const Rect c = focus_ ? Rect{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - focusTop()} : content();
        Font& name = g.font(P.bold, 34), &desc = g.font(P.mono, 20);
        const int npH = v.playing >= 0 ? 130 : 0;
        int y = c.y + 8;
        const int first = firstStation(v.selected, (int)v.stations.size(), (c.h - npH - 58) / 60);
        for (int i = first; i < (int)v.stations.size() && y < c.y + c.h - npH - 50; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const int rowH = sel ? 100 : 60;
            if (sel) g.fill({c.x - 14, y - 10, c.w + 14, rowH - 10}, P.surface);
            if (sel) g.fill({c.x - 14, y - 10, 5, rowH - 10}, P.letters);
            const int x = c.x + 6 + g.draw(name, c.x + 6, y, v.stations[i].name, on ? ink(P.letters, P) : P.text);
            if (on && v.live)
                for (int b = 0; b < 4; ++b) {
                    const int h = 6 + (int)(18 * levelBar(b));
                    g.fill({x + 18 + b * 9, y + 32 - h, 6, h}, P.letters);
                }
            if (sel) g.draw(desc, c.x + 6, y + 46, fitWidth(desc, v.stations[i].description, c.w - 20), P.muted);
            y += rowH;
        }
        if (v.playing >= 0) {
            const int ny = c.y + c.h - npH;
            Font& sf = g.font(P.mono, 18), &np = g.font(P.bold, 30);
            g.draw(sf, c.x, ny, v.live ? "now playing" : v.state.empty() ? "tuning" : v.state, v.live ? P.muted : ink(P.caps, P));
            const auto lines = fitLines(np, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, c.w, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(np, c.x, ny + 30 + (int)i * 40, lines[i], P.text);
        }
        if (focus_) return;
        info(g, {{"source", v.source}, {"stations", std::to_string(v.stations.size())}});
        if (v.playing >= 0) flag(g, v.live ? "on air" : "tuning", v.live ? P.commands : P.caps);
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "stations"}, {{confirmBtn()}, v.selected == v.playing ? "stop" : "play"}};
        if (v.playing >= 0 && v.selected != v.playing) hs.push_back({{backBtn()}, "stop"});
        legend(g, hs, 0);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        const Rect c = focus_ ? Rect{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - focusTop()} : content();
        g.fill({c.x - 16, 0, Gfx::W - c.x + 16, Gfx::H}, P.bg);
        Font& tf = g.font(P.mono, 21);
        g.draw(tf, c.x, c.y, title, P.muted);
        int y = c.y + 52;
        const int n = std::max(1, (int)items.size());
        const int pitch = std::min(68, (c.y + c.h - 20 - y) / n), h = pitch - 8;
        const int size = std::clamp(h * 3 / 4, 18, 36);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
        for (int i = 0; i < (int)items.size(); ++i, y += pitch) {
            const bool on = i == sel;
            if (on) {
                g.fill({c.x - 14, y, c.w + 14, h}, P.letters);
            }
            g.draw(on ? fb : f, c.x + 8, y + (h - f.lineH()) / 2, items[i], on ? P.dark : mix(P.text, P.muted, 0.3f));
        }
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [b, what] : extra) hs.push_back({{b}, what});
        if (focus_) {
            // No rail: the keys along the foot.
            g.fill({0, statusY() - 16, Gfx::W, Gfx::H - statusY() + 16}, P.bg);
            Font& sf = g.font(P.mono, 20);
            int x = mx();
            const int y0 = statusY(), s = 30;
            for (const auto& [bs, what] : hs) {
                for (Btn b : bs) {
                    badge(g, x, y0, s, b, buttonColor(b, P), P.dark, P.bold);
                    x += s + 4;
                }
                x += 4 + g.draw(sf, x + 4, y0 + (s - sf.lineH()) / 2, what, P.text) + 24;
            }
            return;
        }
        // The rail's lower part becomes the menu's.
        const Rect r = rail();
        g.fill({r.x, railY_ - 8, r.w, r.y + r.h - railY_ + 8}, P.surface);
        infoY_ = railY_;
        flag(g, "menu", P.letters);
        legend(g, hs, 0);
    }

private:
    static constexpr int kPad = 20, kRailW = 250, kLinkRowH = 26;
    Palette P = themes::sunset;
    int top_ = 0, fieldTop_ = 0;
    int railY_ = 0;  // where the rail's own rows start, under the clock
    int headX_ = 0, headY_ = 0;  // after the app's name, for the unsaved dot
    int infoY_ = 0;  // where the next row of the rail goes
    bool focus_ = false;

    Rect rail() const {
        const int y = std::max(4, topY() - 12), b = std::min(Gfx::H - 4, timerY() + 12);
        return {mx(), y, kRailW, b - y};
    }
    Rect content() const {
        const int x = mx() + kRailW + 34;
        return {x, topY(), Gfx::W - mx() - x, timerY() - topY()};
    }

    // Labelled values down the rail, label at the left, value at the right.
    void info(Gfx& g, const std::vector<std::pair<const char*, std::string>>& rows) {
        const Rect r = rail();
        Font& lf = g.font(P.mono, 17), &vf = g.font(P.bold, 17);
        int y = railY_;
        for (const auto& [label, value] : rows) {
            const int lw = g.draw(lf, r.x + kPad, y, label, P.muted);
            const std::string shown = fitWidth(vf, value, r.w - 2 * kPad - lw - 12);
            g.draw(vf, r.x + r.w - kPad - Gfx::measure(vf, shown), y, shown, P.text);
            y += lf.lineH() + 5;
        }
        infoY_ = y + 8;
    }

    // A tag on a row of its own in the rail.
    void flag(Gfx& g, const std::string& s, Color c) {
        Font& f = g.font(P.bold, 16);
        const int w = Gfx::measure(f, s) + 20, h = f.lineH() + 8;
        g.fill({rail().x + kPad, infoY_, w, h}, c);
        g.draw(f, rail().x + kPad + 10, infoY_ + 4, s, P.dark);
        infoY_ += h + 10;
    }

    // The mode and caps, the pending character's cycle or the legend, and
    // the timer down the rail's edge.
    void keys(Gfx& g, const EditorView& v) {
        const Rect r = rail();
        const int x = r.x + kPad, w = r.w - 2 * kPad;
        int y = infoY_ + 4;
        Font& tf = g.font(P.bold, 17);
        const int th = tf.lineH() + 10;
        const char* mode = v.mode() == MultiTap::Mode::Symbols ? "symbols" : v.mode() == MultiTap::Mode::Commands ? "edit" : "letters";
        const int mw = Gfx::measure(tf, mode) + 22;
        g.fill({x, y, mw, th}, modeColor(v.mode(), P));
        g.draw(tf, x + 11, y + 5, mode, P.dark);
        const bool caps = v.tap->uppercase();
        const int cw = Gfx::measure(tf, "ABC") + 22;
        g.fill({x + mw + 8, y, cw, th}, caps ? P.caps : P.raised);
        g.draw(tf, x + mw + 19, y + 5, "ABC", caps ? P.dark : P.muted);
        y += th + 18;
        if (v.tap->hasPending()) {
            const Btn b = pendingButton(v);
            const Color bc = buttonColor(b, P);
            badge(g, x, y, 40, b, bc, P.dark, P.bold);
            Font& lf = g.font(P.mono, 17);
            g.draw(lf, x + 52, y + (40 - lf.lineH()) / 2, "choosing", P.muted);
            y += 54;
            const MultiTap& tap = *v.tap;
            const char* grp = tap.pendingGroup();
            const int n = (int)std::strlen(grp), cell = std::clamp(w / std::max(1, std::min(n, 6)) - 4, 26, 38);
            Font& f = g.font(P.mono, cell * 5 / 7), &fb = g.font(P.bold, cell * 5 / 7);
            const int perRow = std::max(1, (w + 4) / (cell + 4));
            for (int i = 0; i < n; ++i) {
                const int cx = x + (i % perRow) * (cell + 4), cy = y + (i / perRow) * (cell + 4);
                const bool cur = i == tap.pendingIndex();
                g.fill({cx, cy, cell, cell}, cur ? bc : P.raised);
                g.drawCentered(cur ? fb : f, cx + cell / 2, cy + (cell - f.lineH()) / 2, tap.display(grp[i]), cur ? P.dark : ink(bc, P));
            }
        } else {
            infoY_ = y;
            std::vector<std::pair<std::vector<Btn>, std::string>> hs;
            uint32_t held = 0;
            std::vector<Btn> pend;
            for (const Hint& h : hints(v, P)) {
                pend.push_back(h.b);
                if (h.held) held |= h.b;
                if (h.label.empty()) continue;
                hs.push_back({pend, h.label});
                pend.clear();
            }
            legend(g, hs, held);
        }
        edgeTimer(g, timerLeft(v), buttonColor(pendingButton(v), P));
    }

    // Keys and what they do, one row each, spaced to fit what's left of the rail.
    void legend(Gfx& g, const std::vector<std::pair<std::vector<Btn>, std::string>>& hs, uint32_t held) {
        const Rect r = rail();
        const int x = r.x + kPad, bottom = r.y + r.h - 16;
        const int n = std::max(1, (int)hs.size());
        const int pitch = std::clamp((bottom - infoY_) / n, 18, 38), s = std::min(28, pitch - 3);
        Font& f = g.font(P.mono, std::clamp(s * 2 / 3 + 1, 13, 19));
        int y = infoY_;
        SDL_Rect clip{r.x, r.y, r.w, r.h};  // never past the rail
        SDL_RenderSetClipRect(g.sdl(), &clip);
        for (const auto& [bs, what] : hs) {
            int kx = x;
            bool on = false;
            const bool quad = bs.size() > 2;  // four arrows: a 2x2 block the size of one key
            const int ks = quad ? (s - 2) / 2 : s;
            for (size_t i = 0; i < bs.size(); ++i) {
                const Btn b = bs[i];
                const bool h = held & b;
                on = on || h;
                const Color bc = b == R || b == Plus ? P.muted : buttonColor(b, P);
                if (quad) {
                    badge(g, x + (int)(i % 2) * (ks + 2), y + (int)(i / 2 % 2) * (ks + 2), ks, b, h ? P.text : bc,
                          h ? P.bg : P.dark, P.bold);
                    kx = x + s + 3;
                } else {
                    badge(g, kx, y, s, b, h ? P.text : bc, h ? P.bg : P.dark, P.bold);
                    kx += s + 3;
                }
            }
            const Color lc = bs.size() == 1 && bs[0] != R && bs[0] != Plus ? ink(buttonColor(bs[0], P), P) : P.text;
            g.draw(f, std::max(kx + 8, x + 2 * (s + 3) + 8), y + (s - f.lineH()) / 2, what, on ? P.text : lc);
            y += pitch;
        }
        SDL_RenderSetClipRect(g.sdl(), nullptr);
    }

    // The commit timer draining down the rail's right edge.
    void edgeTimer(Gfx& g, float t, Color c) {
        const Rect r = rail();
        const Rect track{r.x + r.w - 5, r.y + 4, 5, r.h - 4};
        g.fill(track, P.raised);
        const int h = (int)(track.h * std::clamp(t, 0.0f, 1.0f));
        if (h > 0) g.fill({track.x, track.y + track.h - h, track.w, h}, c);
    }

    // A block sliding down the edge while a page loads.
    void edgeLoading(Gfx& g, bool loading) {
        const Rect r = rail();
        const Rect track{r.x + r.w - 5, r.y + 4, 5, r.h - 4};
        g.fill(track, P.raised);
        if (!loading) return;
        const int h = track.h / 5, y = track.y + (int)((SDL_GetTicks() % 1400) / 1400.0f * (track.h - h));
        g.fill({track.x, y, track.w, h}, P.letters);
    }

    // Focus mode: the commit timer, and while ZL or ZR is held the groups
    // along the foot.
    void timerBar(Gfx& g, const EditorView& v) {
        g.fill({mx(), timerY(), Gfx::W - 2 * mx(), 4}, P.surface);
        if (float t = timerLeft(v); t > 0)
            g.fill({mx(), timerY(), (int)((Gfx::W - 2 * mx()) * t), 4}, buttonColor(pendingButton(v), P));
    }
    void loadingBar(Gfx& g, bool loading) {
        g.fill({mx(), timerY(), Gfx::W - 2 * mx(), 4}, P.surface);
        if (!loading) return;
        const int w = (Gfx::W - 2 * mx()) / 4;
        g.fill({mx() + (int)((SDL_GetTicks() % 1400) / 1400.0f * (Gfx::W - 2 * mx() - w)), timerY(), w, 4}, P.letters);
    }
    void strip(Gfx& g, const EditorView& v) {
        const int y = statusY(), s = 30;
        g.fill({0, y - 10, Gfx::W, Gfx::H - y + 10}, P.bg);
        if (v.tap->hasPending()) {
            const Btn b = pendingButton(v);
            badge(g, mx(), y - 4, 38, b, buttonColor(b, P), P.dark, P.bold);
            cycle(g, mx() + 50, y - 4, 38, v, P);
        } else {
            groupsLine(g, mx(), y, s, g.font(P.mono, 20), v, P);
        }
        modeTags(g, Gfx::W - mx(), y, s, g.font(P.bold, 18), v, P);
        timerBar(g, v);
    }

    void linkLine(Gfx& g, Rect r, const std::string& url) {
        Font& f = g.font(P.mono, 17);
        const int cw = std::max(1, f.cellW());
        const bool web = isWeb(url);
        const std::string note = web ? "  \xE2\x86\x97 QR code" : "";
        g.printWide(f, r.x, r.y, "\xE2\x86\x92", ink(P.letters, P));
        const int cols = std::max(12, r.w / cw - 2 - (int)utf8::length(note));
        const std::string shown = shortUrl(url, cols);
        g.draw(f, r.x + 2 * cw, r.y, shown, P.muted);
        if (web) g.draw(f, r.x + (2 + (int)utf8::length(shown)) * cw, r.y, note, ink(P.caps, P));
    }

    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) {
            g.fill(r, P.surface);
            g.fill({r.x, r.y, 4, r.h}, P.letters);
        };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            g.fill(track, P.surface);
            g.fill(thumb, P.letters);
        };
        l.h1 = ink(P.letters, P), l.h2 = P.text, l.h3 = P.chr[0], l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.35f), l.quote = P.muted, l.quoteBar = P.raised, l.bullet = ink(P.letters, P);
        l.link = ink(buttonColor(West, P), P), l.linkSel = P.text, l.marker = P.muted, l.markerSel = P.letters;
        return l;
    }

    void prompt(Gfx& g, Rect r, const BrowserView& v) {
        Font& pf = g.font(P.mono, 24);
        int y = r.y;
        for (const std::string& line : wrapCells(v.prompt, std::max(10, r.w / pf.cellW()))) {
            g.printWide(pf, r.x, y, line, P.text);
            y += pf.lineH() + 4;
        }
        y += 18;
        Font& f = g.font(P.mono, 34);
        const int lh = f.lineH() + 10;
        const int rows = v.multiline ? std::clamp((r.y + r.h - 60 - y) / lh, 1, 6) : 1;
        g.fill({r.x - 12, y - 6, r.w + 24, rows * lh + 12}, P.surface);
        g.fill({r.x - 12, y - 6, 4, rows * lh + 12}, P.letters);
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x, y, r.w, rows * lh}, field, P, {&f, lh, 6}, fieldTop_);
        y += rows * lh + 28;
        Font& hf = g.font(P.mono, 18);
        const std::string zr = std::string(btnLabel(ZR)) + " + ";
        std::string hint = "+  send      " + zr + "+  cancel";
        if (v.multiline) hint += std::string("      ") + zr + btnLabel(confirmBtn()) + "  new line";
        g.draw(hf, r.x, y, hint, P.muted);
        if (v.requestBytes >= 0) {
            const std::string n = std::to_string(v.requestBytes) + " / " + std::to_string(v.maxRequestBytes) + " bytes";
            g.draw(hf, r.x + r.w - Gfx::measure(hf, n), y, n, v.requestBytes > v.maxRequestBytes ? P.commands : P.muted);
        }
    }

    // Lesson results: a headline, then the numbers as big figures in a row,
    // each over a line in its button's colour.
    void results(Gfx& g, Rect c, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 44), &f = g.font(P.mono, 26);
        int y = c.y + 30;
        g.draw(big, c.x, y, r.passed ? "lesson passed" : "not yet: aim for 95%", ink(r.passed ? P.letters : P.caps, P));
        y += 66;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char ch : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + ch;
            g.draw(f, c.x, y, "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.text);
        } else if (r.passed && v.lastLesson) {
            g.draw(f, c.x, y, "every letter learned", P.text);
        }
        y += 80;
        char a[32], b[32], d[32], e[32], h[32], k[48];
        std::snprintf(a, sizeof a, "%.0f", r.wpm);
        std::snprintf(b, sizeof b, "%.0f%%", r.accuracy * 100);
        std::snprintf(d, sizeof d, "%.2f", r.presses);
        std::snprintf(h, sizeof h, "%d", r.hints);
        std::snprintf(e, sizeof e, "accuracy, %d wrong", r.errors);
        std::snprintf(k, sizeof k, "presses, fewest %.2f", r.minPresses);
        const struct { const char* value; const char* label; Btn b; } cells[] = {
            {a, "words a minute", South}, {b, e, East}, {d, k, West}, {h, "hints", North}};
        const int cw = c.w / 4;
        Font& vf = g.font(P.bold, 54), &lf = g.font(P.mono, 16);
        for (int i = 0; i < 4; ++i) {
            const int x = c.x + i * cw;
            g.fill({x, y, cw - 24, 5}, buttonColor(cells[i].b, P));
            g.draw(vf, x, y + 18, cells[i].value, P.text);
            g.draw(lf, x, y + 18 + vf.lineH() + 4, fitWidth(lf, cells[i].label, cw - 24), P.muted);
        }
        if (focus_) return;
        const bool aNext = r.passed && !v.lastLesson;
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {{{confirmBtn()}, aNext ? "next lesson" : "try again"}};
        if (!v.lastLesson) hs.push_back({{backBtn()}, aNext ? "try again" : "next lesson"});
        hs.push_back({{Plus}, "lessons"});
        flag(g, r.passed ? "passed" : "try again", r.passed ? P.letters : P.caps);
        legend(g, hs, 0);
    }
};

}  // namespace

Skin* makeRail() { return new Rail; }
