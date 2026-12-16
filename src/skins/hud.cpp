// HUD: a sci-fi cockpit display. Thin line frames with cut corners and
// accent corner brackets, small uppercase telemetry labels (LN, COL,
// STATUS...), slanted button chips, bracketed mode tags and segmented gauges
// for the commit timer, loading and lesson progress. A faint scan line
// sweeps down the screen. Same button colours and characters by kind as
// every skin; the theme, font and background are chosen apart from it.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../utf8.h"
#include "common.h"
#include "settings.h"

namespace {
using namespace fam;

// A rectangle with its top-left and bottom-right corners cut by `c`.
std::vector<Pt> chamfer(Rect r, float c) {
    const float x = r.x, y = r.y, w = r.w, h = r.h;
    return {{x + c, y}, {x + w, y}, {x + w, y + h - c}, {x + w - c, y + h}, {x, y + h}, {x, y + c}};
}

// Uppercase, for labels.
std::string upper(std::string s) {
    for (char& ch : s) ch = (char)std::toupper((unsigned char)ch);
    return s;
}

class Hud : public Skin {
public:
    const char* name() const override { return "hud"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P);
        scanLine(g);
        focus_ = v.focus;
        toast_ = v.toast;
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};  // toast in finish()
        // Brand: a chevron, PADSHELL // APP.
        const int y = topY();
        Font& brand = g.font(P.bold, 24);
        const float cy = y + brand.lineH() / 2.0f;
        fillPoly(g, {{(float)mx(), cy - 9}, {mx() + 11.0f, cy}, {(float)mx(), cy + 9}}, ink(P.letters, P));
        int x = mx() + 22;
        x += g.draw(brand, x, y, "PADSHELL", ink(P.letters, P));
        if (!v.heading.empty()) {  // no app on the home screen
            x += g.draw(brand, x + 10, y, "//", P.raised) + 20;
            g.draw(brand, x, y, upper(v.heading), P.text);
        }
        // Clock, with a pulsing dot before it.
        Font& clock = g.font(P.bold, 26);
        const int cw = Gfx::measure(clock, v.clock);
        g.draw(clock, Gfx::W - mx() - cw, y - 1, v.clock, P.text);
        const float pulse = 0.5f + 0.5f * std::sin(SDL_GetTicks() / 300.0f);
        g.fillCircle(Gfx::W - mx() - cw - 16, cy, 4, withAlpha(ink(P.symbols, P), (uint8_t)(90 + 165 * pulse)));
        // Power: a segmented cell and the charge, before the clock.
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            const int bw = 30, bh = 14, bx = Gfx::W - mx() - cw - 36 - bw - 4, by = (int)cy - bh / 2;
            strokePoly(g, chamfer({bx, by, bw, bh}, 3), 1.5f, P.muted);
            g.fill({bx + bw + 1, by + 4, 3, bh - 8}, P.muted);
            const int lit = (std::clamp(v.battery, 0, 100) + 19) / 20;  // five segments
            for (int i = 0; i < 5; ++i) g.fill({bx + 4 + i * 5, by + 4, 3, bh - 8}, i < lit ? c : P.raised);
            Font& pf = g.font(P.bold, 15);
            const std::string pct = std::to_string(v.battery) + "%";
            const int px = bx - 8 - Gfx::measure(pf, pct);
            g.draw(pf, px, (int)cy - pf.lineH() / 2, pct, v.charging || v.battery <= 15 ? ink(c, P) : P.text);
            g.draw(pf, px - 8 - Gfx::measure(pf, "PWR"), (int)cy - pf.lineH() / 2, "PWR", P.muted);
        }
        // Rule under the bar: an accent lead, a hairline and tick marks.
        const int ry = y + 38, w = Gfx::W - 2 * mx();
        g.fill({mx(), ry, w, 1}, P.raised);
        g.fill({mx(), ry - 1, 72, 3}, ink(P.letters, P));
        for (int tx = mx() + 120; tx < mx() + w - 8; tx += 96) g.fill({tx, ry - 4, 1, 4}, P.raised);
        g.fill({mx() + w - 24, ry - 1, 24, 3}, P.muted);
        if (!toast_.empty()) alert(g, Gfx::W - mx(), ry + 10, toast_);
        return {mx(), ry + 10, w, Gfx::H - (ry + 10)};
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        const DocStyle doc = editorDoc(g, P);
        const int lh = doc.lineH;
        if (focus_) {
            const Rect pr = panelRect();
            panel(g, pr, "");
            const int rows = std::max(3, (pr.h - 36) / lh);
            document(g, {pr.x + 24, pr.y + 18, pr.w - 48, rows * lh}, v, P, doc, top_);
            if (v.held & (ZL | ZR)) status(g, v);
            else gauge(g, timerY(), timerLeft(v), buttonColor(pendingButton(v), P));
            return;
        }
        if (toast_.empty()) {
            char ln[16], col[16], n[16], ch[16];
            std::snprintf(ln, sizeof ln, "%03d", v.cursorLine + 1);
            std::snprintf(col, sizeof col, "%03d", v.cursorCol + 1);
            std::snprintf(n, sizeof n, "%02d", v.lineCount());
            std::snprintf(ch, sizeof ch, "%04zu", v.chars());
            telemetry(g, {{"LN", ln}, {"COL", col}, {"LINES", n}, {"CHARS", ch}},
                      v.modified ? "UNSAVED" : "", P.caps);
        }
        const Rect pr = panelRect();
        panel(g, pr, v.name.empty() ? "BUFFER" : upper(v.name));
        const int rows = std::max(3, (pr.h - 36) / lh);
        document(g, {pr.x + 24, pr.y + 18, pr.w - 48, rows * lh}, v, P, doc, top_);
        status(g, v);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        if (focus_ && !v.input) {
            const Rect pr = panelRect();
            panel(g, pr, "");
            pageAndTarget(g, pr, v);
            loadingGauge(g, v);
            return;
        }
        if (toast_.empty()) {
            Font& f = g.font(P.mono, 15), &fb = g.font(P.bold, 15);
            const int y = telemetryY();
            const std::string st = upper(v.status);
            const int sw = Gfx::measure(f, st);
            const bool on = !v.loading || (SDL_GetTicks() / 400) % 2;
            g.draw(f, Gfx::W - mx() - sw, y, st, v.loading ? (on ? ink(P.caps, P) : P.muted) : P.text);
            const int lw = Gfx::measure(fb, "STATUS");
            g.draw(fb, Gfx::W - mx() - sw - lw - 10, y, "STATUS", P.muted);
            const int x = mx() + g.draw(fb, mx(), y, "URL", P.muted) + 10;
            const int cols = std::max(10, (Gfx::W - mx() - sw - lw - 40 - x) / std::max(1, f.cellW()));
            g.draw(f, x, y, shortUrl(v.url, cols), P.text);
        }
        const Rect pr = panelRect();
        if (v.input) {
            panel(g, pr, "INPUT");
            prompt(g, {pr.x + 24, pr.y + 18, pr.w - 48, pr.h - 36}, v);
            status(g, v.field);
        } else {
            panel(g, pr, v.image ? "IMAGE" : "PAGE");
            pageAndTarget(g, pr, v);
            pageStatus(g, v);
        }
    }

    // --- Typing tutor ----------------------------------------------------------

    void home(Gfx& g, Rect, const HomeView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "STANDBY");
        homeScene(g, pr, v, P);
    }

    void fall(Gfx& g, Rect, const FallView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "INTERCEPT");
        fallScene(g, layout().content, v, P);
        if (!v.game->over()) status(g, v.input);
    }

    void game(Gfx& g, Rect, const GameView& v) override {
        P = palette();
        const Rect pr = panelRect();
        std::string t = v.title;
        for (char& c : t) c = (char)std::toupper((unsigned char)c);
        panel(g, pr, t.c_str());
        gameScene(g, layout().content, v, P);
        if (v.status && !v.over) status(g, v.input);
    }

    void files(Gfx& g, Rect, const FilesView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "REMOTE");
        filesScene(g, layout().content, focus_ ? -1 : statusY(), v, P);
    }

    void help(Gfx& g, Rect, const HelpView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "MANUAL");
        helpScene(g, layout().content, focus_ ? -1 : statusY(), v, P);
    }

    void terminal(Gfx& g, Rect, const TermView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "UPLINK");
        termScene(g, layout().content, v, P);
        status(g, v.input);
    }

    void chat(Gfx& g, Rect, const ChatView& v) override {
        P = palette();
        const Rect pr = panelRect();
        panel(g, pr, "RELAY");
        chatScene(g, layout().content, v, P);
        status(g, v.input);
    }

    // The content: inside the panel, clear of its outline and label tab.
    Layout layout() const override {
        const Rect pr = panelRect();
        const Rect content{pr.x + 28, pr.y + 22, pr.w - 56, pr.h - 34};
        if (focus_) return {content, {}};
        return {content, {mx(), statusY(), Gfx::W - 2 * mx(), 30}};
    }

    // The panel, labelled in this skin's words for the app, and the hints.
    Rect appPanel(Gfx& g, const std::string& title, const KeyHints& hints) override {
        P = palette();
        static const std::pair<const char*, const char*> names[] = {{"weather", "FORECAST"}};
        std::string label = upper(title);
        for (const auto& [app, name] : names)
            if (title == app) label = name;
        panel(g, panelRect(), label);
        if (!focus_) keyHints(g, hints, upper(title));
        return layout().content;
    }

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        if (!focus_ && toast_.empty()) {
            char lesson[24];
            std::snprintf(lesson, sizeof lesson, "%02d/%02d", v.lesson, v.lessons);
            std::string fresh;
            for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + (char)std::toupper((unsigned char)c);
            if (!v.practice.empty())
                telemetry(g, {{"DRILL", "PRACTICE"}, {"LETTERS", upper(v.layout)}, {"SET", upper(v.practice)}}, "", P.caps);
            else
                telemetry(g, {{"DRILL", lesson}, {"LETTERS", upper(v.layout)}, {"NEW", fresh}}, "", P.caps);
        }
        const Rect pr = panelRect();
        panel(g, pr, v.results ? "REPORT" : "DRILL");
        if (v.results) {
            results(g, pr, v);
            return;
        }
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), x0 = pr.x + 28, cols = std::max(1, (pr.w - 56) / cw), pitch = 100;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        const int maxRows = std::clamp((pr.h - 130) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = pr.y + 26;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = x0 + (int)(k - rows[r].first) * cw;
                const std::string c(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, c, P.muted);
                } else if (k == v.pos) {
                    const Color ac = flash ? P.commands : ink(P.letters, P);
                    const Rect box{x - 5, y - 5, cw + 10, f.lineH() + 10};
                    g.fill(box, flash ? withAlpha(P.commands, 70) : P.surface);
                    brackets(g, box, 8, 2, ac);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", P.muted);
                    else g.draw(fb, x, y, c, P.text);
                    const int uy = y + f.lineH() + 12;
                    if (v.input.tap->hasPending()) {
                        const Btn b = pendingButton(v.input);
                        fillPoly(g, chamfer({x - 3, uy, cw + 6, f.lineH()}, 6), buttonColor(b, P));
                        g.draw(fb, x, uy, v.input.tap->pendingText(), P.dark);
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, c, P.text);
                }
            }
        }
        // Hint row and progress gauge along the bottom of the panel.
        const int hy = pr.y + pr.h - 92, s = 32;
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.bold, 18), &cf = g.font(P.mono, 24), &cb = g.font(P.bold, 24);
            int x = x0 + g.draw(hf, x0, hy + (s - hf.lineH()) / 2, "NEXT", P.muted) + 14;
            const Color bc = v.hintBtn == R ? P.muted : buttonColor(v.hintBtn, P);
            x += chip(g, x, hy, s, v.hintBtn, bc, P.dark) + 14;
            if (v.hintBtn == R) {
                g.draw(cf, x, hy + (s - cf.lineH()) / 2, "space", P.text);
            } else if (const auto* gr = groupFor(MultiTap::Mode::Letters, v.hintBtn)) {
                for (int i = 0; gr->chars[i]; ++i) {
                    const bool target = gr->chars[i] == v.hintChar;
                    if (target) brackets(g, {x, hy, s, s}, 7, 2, ink(bc, P));
                    g.drawCentered(target ? cb : cf, x + s / 2, hy + (s - cf.lineH()) / 2, std::string(1, gr->chars[i]),
                                   target ? P.text : ink(bc, P));
                    x += s;
                }
                const int n = pressesFor(v.hintBtn, v.hintChar);
                g.draw(hf, x + 14, hy + (s - hf.lineH()) / 2, n == 1 ? "1 PRESS" : std::to_string(n) + " PRESSES", P.muted);
            }
        }
        const int gy = pr.y + pr.h - 40;
        Font& lf = g.font(P.bold, 15);
        const int lw = g.draw(lf, x0, gy - 5, "PROGRESS", P.muted) + 14;
        char pct[16];
        std::snprintf(pct, sizeof pct, "%3d%%", t.empty() ? 0 : (int)(100 * v.pos / t.size()));
        const int pw = Gfx::measure(lf, pct);
        g.draw(lf, pr.x + pr.w - 28 - pw, gy - 5, pct, P.text);
        segments(g, {x0 + lw, gy, pr.w - 56 - lw - pw - 14, 8}, t.empty() ? 0 : (float)v.pos / t.size(),
                 ink(P.letters, P), 8);
        status(g, v.input);
    }

    // --- Radio ---------------------------------------------------------------

    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        if (!focus_) {
            const std::string flag = v.playing < 0 ? "" : v.live ? "ON AIR" : upper(v.state.empty() ? "tuning" : v.state);
            telemetry(g, {{"SRC", upper(v.source)}, {"CH", std::to_string(v.stations.size())}}, flag,
                      v.live ? P.commands : P.caps);
        }
        const Rect pr = panelRect();
        panel(g, pr, "STATIONS");
        // The now-playing readout takes the foot of the panel.
        const int npH = v.playing >= 0 ? 120 : 0;
        Font& f = g.font(P.mono, 28), &fb = g.font(P.bold, 28), &nf = g.font(P.bold, 15), &df = g.font(P.mono, 18);
        const int x = pr.x + 24, barW = pr.w - 48;
        int y = pr.y + 28;
        const int first = firstStation(v.selected, (int)v.stations.size(), (pr.h - npH - 68) / 52);
        for (int i = first; i < (int)v.stations.size() && y < pr.y + pr.h - npH - 40; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const int h = 46;
            char num[12];  // fits any int, as gcc checks
            std::snprintf(num, sizeof num, "%02d", i + 1);
            if (sel) fillPoly(g, chamfer({x, y, barW, h}, 10), P.letters);
            g.draw(nf, x + 16, y + (h - nf.lineH()) / 2, num, sel ? P.dark : P.muted);
            const int tx = x + 60 + g.draw(sel ? fb : f, x + 60, y + (h - f.lineH()) / 2, v.stations[i].name,
                                           sel ? P.dark : on ? ink(P.letters, P) : P.text);
            if (on) {
                // A play mark, and a segmented meter while sound comes out.
                const Color c = sel ? P.dark : ink(P.letters, P);
                const float my = y + h / 2.0f;
                fillPoly(g, {{tx + 18.0f, my - 8}, {tx + 30.0f, my}, {tx + 18.0f, my + 8}}, c);
                if (v.live)
                    for (int b = 0; b < 5; ++b) {
                        const int lit = 1 + (int)(4 * levelBar(b));
                        for (int k = 0; k < lit; ++k) g.fill({tx + 42 + b * 8, (int)my + 9 - k * 5, 6, 3}, c);
                    }
            }
            y += h + 6;
            if (sel && !v.stations[i].description.empty()) {
                g.draw(df, x + 60, y + 2, fitWidth(df, v.stations[i].description, barW - 76), P.muted);
                y += 34;
            }
        }
        if (v.playing >= 0) {
            const int ny = pr.y + pr.h - npH;
            g.fill({pr.x + 24, ny, pr.w - 48, 1}, P.raised);
            g.fill({pr.x + 24, ny - 1, 48, 3}, ink(P.letters, P));
            g.draw(nf, pr.x + 24, ny + 14, v.live ? "NOW PLAYING" : upper(v.state.empty() ? "tuning" : v.state),
                   v.live ? P.muted : ink(P.caps, P));
            Font& np = g.font(P.bold, 26);
            const auto lines = fitLines(np, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, pr.w - 48, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(np, pr.x + 24, ny + 38 + (int)i * 34, lines[i], P.text);
        }
        if (focus_) return;
        // Status row: the radio's buttons.
        Font& sf = g.font(P.bold, 17);
        int hx = mx();
        const int y0 = statusY(), s = 30;
        auto hint = [&](std::initializer_list<Btn> bs, const std::string& what) {
            for (Btn b : bs) hx += chip(g, hx, y0, s, b, buttonColor(b, P), P.dark) + 4;
            hx += 6 + g.draw(sf, hx + 6, y0 + (s - sf.lineH()) / 2, upper(what), P.text) + 26;
        };
        hint({DUp, DDown}, "stations");
        hint({confirmBtn()}, v.selected == v.playing ? "stop" : "play");
        if (v.playing >= 0 && v.selected != v.playing) hint({backBtn()}, "stop");
        tagBox(g, Gfx::W - mx(), y0, s, "RADIO", P.letters, v.live);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        // Dim everything, then a panel over the content area.
        g.fill({0, 0, Gfx::W, Gfx::H}, withAlpha(P.bg, 170));
        const Rect pr = panelRect();
        g.fill({pr.x, pr.y, pr.w, pr.h}, P.bg);
        panel(g, pr, upper(title));
        int y = pr.y + 30;
        const int avail = pr.h - 70;
        const ListWindow win = listWindow((int)items.size(), sel, avail / 50);
        const int pitch = std::min(66, avail / std::max(1, win.count)), h = pitch - 10;
        const int size = std::clamp(h * 3 / 4, 18, 34);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size), &nf = g.font(P.bold, 15);
        int barW = 560;
        for (const auto& it : items) barW = std::max(barW, Gfx::measure(fb, it) + 130);
        barW = std::min(barW, pr.w - 48);
        const int top = y;
        for (int i = win.first; i < win.first + win.count; ++i, y += pitch) {
            const bool on = i == sel;
            const int x = pr.x + 24;
            char num[12];  // fits any int, as gcc checks
            std::snprintf(num, sizeof num, "%02d", i + 1);
            if (on) {
                fillPoly(g, chamfer({x, y, barW, h}, 10), P.letters);
                fillPoly(g, {{x + barW + 10.0f, (float)y}, {x + barW + 18.0f, (float)y}, {x + barW + 8.0f, (float)y + h},
                             {x + barW + 0.0f, (float)y + h}},
                         P.letters);
            }
            g.draw(nf, x + 16, y + (h - nf.lineH()) / 2, num, on ? P.dark : P.muted);
            g.draw(on ? fb : f, x + 60, y + (h - f.lineH()) / 2, fitWidth(on ? fb : f, items[i], barW - 80), on ? P.dark : P.text);
        }
        listArrows(g, pr.x + 24 + barW - 20, top, y - 10, win.above(), win.below((int)items.size()), ink(P.letters, P));
        // Status row: the menu's buttons.
        KeyHints hs = {{{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [b, what] : extra) hs.push_back({{b}, what});
        keyHints(g, hs, "MENU");
    }

    // The launcher in the main panel: cut-corner tiles, outlined in their
    // colour, the selected one filled and bracketed.
    void launcher(Gfx& g, Rect, const LauncherView& v) override {
        P = palette();
        LauncherLook look = launcherLook(P);
        const Palette Q = P;
        look.upper = true;
        look.tile = [Q](Gfx& g, Rect r, Color c, bool on) {
            const float cut = std::min(18, r.h / 4);
            if (on) {
                fillPoly(g, chamfer(r, cut), c);
                brackets(g, {r.x - 8, r.y - 8, r.w + 16, r.h + 16}, 18, 3, Q.text);
            } else {
                fillPoly(g, chamfer(r, cut), withAlpha(mix(c, Q.surface, 0.8f), Q.light ? 200 : 170));
                strokePoly(g, chamfer(r, cut), 2, c);
            }
        };
        look.dock = [this](Gfx& g, Rect r) {
            fillPoly(g, chamfer(r, 18), P.bg);  // nothing of the app through the panel
            panel(g, r, "");
        };
        Rect in{};
        if (v.style != "dock") {
            const Rect pr = panelRect();
            panel(g, pr, upper(v.title));
            in = {pr.x + 34, pr.y + 34, pr.w - 68, pr.h - 50};
        }
        keyHints(g, launcherScene(g, in, v, P, look), upper(v.title));
    }

    // The status row as chips and what they do, with a tag at the right.
    void keyHints(Gfx& g, const KeyHints& hs, const std::string& what) {
        g.fill({0, statusY() - 12, Gfx::W, Gfx::H - statusY() + 12}, P.bg);
        Font& sf = g.font(P.bold, 17);
        int x = mx();
        const int y0 = statusY(), s = 30;
        for (const auto& [bs, label] : hs) {
            for (Btn b : bs) x += chip(g, x, y0, s, b, buttonColor(b, P), P.dark) + 4;
            x += 6 + g.draw(sf, x + 6, y0 + (s - sf.lineH()) / 2, upper(label), P.text) + 26;
        }
        if (x - 26 > Gfx::W - mx() - Gfx::measure(sf, what) - 40) skins::layoutNote("hud: " + what + "'s hints run into its tag");
        tagBox(g, Gfx::W - mx(), y0, s, what, P.letters, true);
    }

private:
    Palette P = themes::sunset;
    int top_ = 0, fieldTop_ = 0;
    bool focus_ = false;
    std::string toast_;

    // In focus mode the toast floats over the app's panel, so it's drawn last.
    void finish(Gfx& g) override {
        if (focus_ && !toast_.empty()) alert(g, Gfx::W - mx(), 12, toast_);
    }

    int telemetryY() const { return topY() + 48; }

    // The main panel: under the telemetry row down to above the status row
    // (in focus mode from the top margin to above the gauge).
    Rect panelRect() const {
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - 18 - focusTop()};
        const int y = topY() + 80;
        return {mx(), y, Gfx::W - 2 * mx(), statusY() - 16 - y};
    }

    // A translucent panel with a cut-corner outline, accent cuts, brackets
    // on the square corners and a label tab in the top edge.
    void panel(Gfx& g, Rect r, const std::string& label) {
        constexpr float c = 18;
        fillPoly(g, chamfer(r, c), withAlpha(P.surface, P.light ? 150 : 130));
        strokePoly(g, chamfer(r, c), 1.5f, P.raised);
        const Color ac = ink(P.letters, P);
        strokePoly(g, {{(float)r.x, r.y + c + 14}, {(float)r.x, r.y + c}, {r.x + c, (float)r.y}, {r.x + c + 14, (float)r.y}}, 3,
                   ac, false);
        const float R = r.x + r.w, B = r.y + r.h;
        strokePoly(g, {{R, B - c - 14}, {R, B - c}, {R - c, B}, {R - c - 14, B}}, 3, ac, false);
        // Square corners: short brackets just outside.
        g.fill({r.x + r.w - 26, r.y - 4, 30, 2}, P.muted);
        g.fill({r.x + r.w + 2, r.y - 4, 2, 30}, P.muted);
        g.fill({r.x - 4, r.y + r.h + 2, 30, 2}, P.muted);
        g.fill({r.x - 4, r.y + r.h - 26, 2, 30}, P.muted);
        if (!label.empty()) {
            Font& f = g.font(P.bold, 14);
            const int w = Gfx::measure(f, label) + 20, x = r.x + 56;
            g.fill({x, r.y - f.lineH() / 2, w, f.lineH()}, P.bg);
            g.draw(f, x + 10, r.y - f.lineH() / 2, label, ac);
        }
    }

    // Brackets on the four corners of `r`, `len` long and `t` thick.
    static void brackets(Gfx& g, Rect r, int len, int t, Color c) {
        const int R = r.x + r.w, B = r.y + r.h;
        g.fill({r.x, r.y, len, t}, c), g.fill({r.x, r.y, t, len}, c);
        g.fill({R - len, r.y, len, t}, c), g.fill({R - t, r.y, t, len}, c);
        g.fill({r.x, B - t, len, t}, c), g.fill({r.x, B - len, t, len}, c);
        g.fill({R - len, B - t, len, t}, c), g.fill({R - t, B - len, t, len}, c);
    }

    // Labelled values in small capitals, then a flag on the right.
    void telemetry(Gfx& g, std::initializer_list<std::pair<const char*, std::string>> fields, const std::string& flag,
                   Color flagColor) {
        Font& lf = g.font(P.bold, 15), &vf = g.font(P.mono, 15);
        const int y = telemetryY();
        int x = mx();
        for (const auto& [label, value] : fields) {
            x += g.draw(lf, x, y, label, P.muted) + 8;
            x += g.draw(vf, x, y, value, P.text) + 28;
        }
        if (!flag.empty() && (SDL_GetTicks() / 500) % 2) {
            const int w = Gfx::measure(lf, flag);
            g.fillCircle(Gfx::W - mx() - w - 12, y + lf.lineH() / 2.0f, 4, ink(flagColor, P));
            g.draw(lf, Gfx::W - mx() - w, y, flag, ink(flagColor, P));
        }
    }

    // A shell toast: a warning triangle and the message, right-aligned.
    void alert(Gfx& g, int right, int y, const std::string& msg) {
        Font& f = g.font(P.bold, 15);
        const std::string s = upper(msg);
        const int w = Gfx::measure(f, s);
        const Color c = ink(P.caps, P);
        g.fill({right - w - 40, y - 4, w + 40, f.lineH() + 8}, P.bg);
        const float tx = right - w - 26.0f, ty = (float)y;
        fillPoly(g, {{tx, ty + f.lineH() - 2}, {tx + 14, ty + f.lineH() - 2}, {tx + 7, ty + 2}}, c);
        g.draw(f, right - w, y, s, c);
    }

    // A slanted chip in `fill` with the button's label. Returns its width.
    int chip(Gfx& g, int x, int y, int h, Btn b, Color fill, Color fg) {
        const int w = h * 5 / 4;
        const float s = h * 0.28f;
        fillPoly(g, {{x + s, (float)y}, {(float)x + w, (float)y}, {x + w - s, (float)y + h}, {(float)x, (float)y + h}}, fill);
        if (isDpad(b)) {
            g.arrow(x + w / 2.f, y + h / 2.f, h * 0.4f, dirOf(b), fg);
        } else {
            Font& f = g.font(P.bold, std::max(10, h * 3 / 5));
            g.drawCentered(f, x + w / 2, y + (h - f.lineH()) / 2, btnLabel(b), fg);
        }
        return w;
    }

    // "[ABC]": a bracketed tag ending at `right`, filled when on. Returns its width.
    int tagBox(Gfx& g, int right, int y, int h, const std::string& s, Color c, bool on) {
        Font& f = g.font(P.bold, 16);
        const int w = Gfx::measure(f, s) + 22, x = right - w;
        if (on) g.fill({x, y, w, h}, c);
        brackets(g, {x, y, w, h}, 6, 2, on ? c : P.muted);
        g.drawCentered(f, x + w / 2, y + (h - f.lineH()) / 2, s, on ? P.dark : P.muted);
        return w;
    }

    // A row of segments, the first `frac` of them lit.
    void segments(Gfx& g, Rect r, float frac, Color on, int seg) {
        const int gap = 3, n = std::max(1, (r.w + gap) / (seg + gap));
        const float step = (r.w + gap) / (float)n;  // segments stretched to fill the width exactly
        const int lit = (int)std::ceil(frac * n - 0.001f);
        for (int i = 0; i < n; ++i) {
            const int x = r.x + (int)(i * step), x1 = r.x + (int)((i + 1) * step) - gap;
            g.fill({x, r.y, x1 - x, r.h}, i < lit ? on : P.surface);
        }
    }

    // The commit timer as a segmented gauge along the bottom.
    void gauge(Gfx& g, int y, float frac, Color c) { segments(g, {mx(), y, Gfx::W - 2 * mx(), 5}, frac, c, 14); }

    // A faint band of light sweeping down the screen every eight seconds.
    void scanLine(Gfx& g) {
        const float t = (SDL_GetTicks() % 8000) / 8000.0f;
        const int y = (int)(t * (Gfx::H + 120)) - 60;
        const Color c = P.light ? P.muted : P.letters;
        for (int i = 0; i < 6; ++i) g.fill({0, y + i * 8, Gfx::W, 8}, withAlpha(c, (uint8_t)(i * 2 + 2)));
        g.fill({0, y + 48, Gfx::W, 1}, withAlpha(c, P.light ? 30 : 40));
    }

    // The status row: the pending character's cycle, or the hints; the mode
    // tags on the right; the commit gauge under it.
    // In focus mode only the commit timer, unless ZL or ZR is held.
    void status(Gfx& g, const EditorView& v) {
        if (focus_ && !(v.held & (ZL | ZR))) return gauge(g, timerY(), timerLeft(v), buttonColor(pendingButton(v), P));
        const int y = statusY(), s = 30;
        int right = Gfx::W - mx();
        const char* mode = modeName(v.mode(), false);
        right -= tagBox(g, right, y, s, mode, modeColor(v.mode(), P), true) + 10;
        right -= tagBox(g, right, y, s, "ABC", P.caps, v.tap->uppercase()) + 20;
        if (v.tap->hasPending()) {
            const Btn b = pendingButton(v);
            const Color bc = buttonColor(b, P);
            int x = mx() + chip(g, mx(), y - 4, 38, b, bc, P.dark) + 16;
            const MultiTap& tap = *v.tap;
            Font& f = g.font(P.mono, 26), &fb = g.font(P.bold, 26);
            const char* grp = tap.pendingGroup();
            for (int i = 0; grp[i]; ++i, x += 42) {
                const bool cur = i == tap.pendingIndex();
                const Rect cell{x, y - 4, 38, 38};
                if (cur) fillPoly(g, chamfer(cell, 8), bc);
                else strokePoly(g, chamfer(cell, 8), 1.5f, withAlpha(bc, 120));
                g.drawCentered(cur ? fb : f, x + 19, y - 4 + (38 - f.lineH()) / 2, tap.display(grp[i]), cur ? P.dark : ink(bc, P));
            }
        } else {
            // Shrink the labels if the line would run into the tags.
            const auto hs = hints(v, P);
            for (int size : {18, 16, 14}) {
                Font& f = g.font(P.mono, size);
                const int gap = size + 6;
                int w = 0;
                for (const Hint& h : hs) w += s * 5 / 4 + (h.label.empty() ? 4 : 8 + Gfx::measure(f, h.label) + gap);
                if (mx() + w > right && size > 14) continue;
                int x = mx();
                for (const Hint& h : hs) {
                    x += chip(g, x, y, s, h.b, h.held ? P.text : h.c, h.held ? P.bg : P.dark);
                    if (h.label.empty()) x += 4;
                    else x += 8 + g.draw(f, x + 8, y + (s - f.lineH()) / 2, h.label, ink(h.c, P)) + gap;
                }
                break;
            }
        }
        gauge(g, timerY(), timerLeft(v), buttonColor(pendingButton(v), P));
    }

    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) {
            g.fill(r, withAlpha(P.letters, P.light ? 40 : 34));
            brackets(g, r, 10, 2, ink(P.letters, P));
        };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            for (int y = track.y; y < track.y + track.h; y += 8) g.fill({track.x, y, 3, 4}, P.raised);
            g.fill({thumb.x - 1, thumb.y, 5, thumb.h}, ink(P.letters, P));
        };
        l.h1 = ink(P.letters, P), l.h2 = P.text, l.h3 = ink(P.symbols, P), l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.35f), l.quote = P.muted, l.quoteBar = ink(P.letters, P),
        l.bullet = ink(P.letters, P);
        l.link = ink(buttonColor(West, P), P), l.linkSel = P.text, l.marker = P.muted, l.markerSel = ink(P.letters, P);
        l.bulletGlyph = "\xE2\x96\xB8";  // ▸
        l.linkGlyph = "\xC2\xBB";        // »
        return l;
    }

    // The page inside the panel, and the selected link's address on the
    // panel's last row.
    void pageAndTarget(Gfx& g, Rect pr, const BrowserView& v) {
        const int kTarget = v.links ? 34 : 0;  // the link's row (a file's preview has none)
        const Rect page{pr.x + 24, pr.y + 16, pr.w - 60, pr.h - 28 - kTarget};
        pageView(g, page, v, P, pageLook());
        if (v.linkUrl.empty() || v.image) return;
        Font& lf = g.font(P.bold, 15), &f = g.font(P.mono, 17);
        const int y = pr.y + pr.h - kTarget - 2;
        g.fill({pr.x + 24, y - 6, pr.w - 48, 1}, P.raised);
        int x = pr.x + 24 + g.draw(lf, pr.x + 24, y + 2, "TARGET", P.muted) + 12;
        const bool web = isWeb(v.linkUrl);
        const std::string note = web ? "  \xE2\x86\x97 QR CODE" : "";
        const int cols = std::max(12, (pr.x + pr.w - 24 - x) / std::max(1, f.cellW()) - (int)utf8::length(note));
        const std::string shown = shortUrl(v.linkUrl, cols);
        x += g.draw(f, x, y, shown, P.text);
        if (web) g.draw(f, x, y, note, ink(P.caps, P));
    }

    void pageStatus(Gfx& g, const BrowserView& v) {
        const int y = statusY(), s = 30;
        Font& f = g.font(P.bold, 17);
        int x = mx();
        for (const auto& [bs, what] : v.hints) {
            for (Btn b : bs) {
                const bool held = v.held & b;
                x += chip(g, x, y, s, b, held ? P.text : buttonColor(b, P), held ? P.bg : P.dark) + 4;
            }
            std::string up = what;
            for (char& c : up) c = (char)std::toupper((unsigned char)c);
            x += 6 + g.draw(f, x + 6, y + (s - f.lineH()) / 2, up, P.text) + 24;
        }
        tagBox(g, Gfx::W - mx(), y, s, "+ MENU", P.text, false);
        loadingGauge(g, v);
    }

    // Segments chasing along the gauge while waiting for the server.
    void loadingGauge(Gfx& g, const BrowserView& v) {
        const int w = Gfx::W - 2 * mx(), gap = 3, n = (w + gap) / (14 + gap);
        const float step = (w + gap) / (float)n;
        const int head = (int)(SDL_GetTicks() / 40) % (n + 12);
        for (int i = 0; i < n; ++i) {
            const int d = head - i;
            const bool lit = v.loading && d >= 0 && d < 12;
            const int x = mx() + (int)(i * step), x1 = mx() + (int)((i + 1) * step) - gap;
            g.fill({x, timerY(), x1 - x, 5},
                   lit ? withAlpha(ink(P.letters, P), (uint8_t)(255 - d * 18)) : P.surface);
        }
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
        const int rows = v.multiline ? std::clamp((r.y + r.h - 50 - y) / lh, 1, 6) : 1;
        const Rect box{r.x - 8, y - 8, r.w + 16, rows * lh + 16};
        g.fill(box, withAlpha(P.bg, 160));
        brackets(g, box, 14, 2, ink(P.letters, P));
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x + 4, y, r.w - 8, rows * lh}, field, P, {&f, lh, 6}, fieldTop_);
        y += rows * lh + 26;
        Font& hf = g.font(P.bold, 15);
        const std::string zr = std::string(btnLabel(ZR)) + " + ";
        std::string hint = "+  SEND      " + zr + "+  CANCEL";
        if (v.multiline) hint += std::string("      ") + zr + btnLabel(confirmBtn()) + "  NEW LINE";
        g.draw(hf, r.x, y, hint, P.muted);
        if (v.requestBytes >= 0) {
            const std::string n = std::to_string(v.requestBytes) + " / " + std::to_string(v.maxRequestBytes) + " BYTES";
            g.draw(hf, r.x + r.w - Gfx::measure(hf, n), y, n, v.requestBytes > v.maxRequestBytes ? P.commands : P.muted);
        }
    }

    // Lesson results: a headline and four readouts.
    void results(Gfx& g, Rect pr, const TutorView& v) {
        const tutor::Result& r = v.result;
        const int x0 = pr.x + 28, w = pr.w - 56;
        Font& big = g.font(P.bold, 40), &f = g.font(P.mono, 22);
        int y = pr.y + 28;
        const Color hc = ink(r.passed ? P.letters : P.caps, P);
        fillPoly(g, {{x0 + 0.0f, y + 12.0f}, {x0 + 12.0f, y + 24.0f}, {x0 + 0.0f, y + 36.0f}}, hc);
        g.draw(big, x0 + 26, y, r.passed ? (v.practice.empty() ? "LESSON PASSED" : "WELL DONE") : "NOT YET: AIM FOR 95% ACCURACY", hc);
        y += 62;
        std::string next;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            next = "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters;
        } else if (r.passed && v.lastLesson && v.practice.empty()) {
            next = "every letter learned";
        }
        if (!next.empty()) g.draw(f, x0 + 26, y, next, P.text);
        y += 60;
        char a[32], b[32], c[32], d[32];
        std::snprintf(a, sizeof a, "%.0f", r.wpm);
        std::snprintf(b, sizeof b, "%.0f%%", r.accuracy * 100);
        std::snprintf(c, sizeof c, "%.2f", r.presses);
        std::snprintf(d, sizeof d, "%d", r.hints);
        char e[48], fewest[48];
        std::snprintf(e, sizeof e, "%d WRONG", r.errors);
        std::snprintf(fewest, sizeof fewest, "FEWEST %.2f", r.minPresses);
        const struct { const char* label; const char* value; const char* unit; } cells[] = {
            {"SPEED", a, "WPM"}, {"ACCURACY", b, e}, {"PRESSES", c, fewest}, {"HINTS", d, "SHOWN"}};
        const int gap = 18, cw = (w - 3 * gap) / 4, ch = std::min(150, pr.y + pr.h - 28 - y);
        Font& lf = g.font(P.bold, 15), &vf = g.font(P.bold, 46);
        for (int i = 0; i < 4; ++i) {
            const Rect cell{x0 + i * (cw + gap), y, cw, ch};
            fillPoly(g, chamfer(cell, 12), withAlpha(P.bg, 150));
            strokePoly(g, chamfer(cell, 12), 1.5f, P.raised);
            g.fill({cell.x + 16, cell.y + 16, 22, 3}, ink(P.letters, P));
            g.draw(lf, cell.x + 16, cell.y + 26, cells[i].label, P.muted);
            g.draw(vf, cell.x + 16, cell.y + 50, cells[i].value, P.text);
            g.draw(lf, cell.x + 16, cell.y + ch - 32, cells[i].unit, P.muted);
        }
        // Status row: what the buttons do here.
        Font& sf = g.font(P.bold, 17);
        int x = mx();
        const int y0 = statusY(), s = 30;
        auto hint = [&](Btn btn, const std::string& what) {
            x += chip(g, x, y0, s, btn, buttonColor(btn, P), P.dark);
            x += 8 + g.draw(sf, x + 8, y0 + (s - sf.lineH()) / 2, upper(what), P.text) + 26;
        };
        const bool aNext = r.passed && !v.lastLesson;
        hint(confirmBtn(), aNext ? "next lesson" : "try again");
        if (!v.lastLesson) hint(backBtn(), aNext ? "try again" : "next lesson");
        hint(Plus, "menu");
    }
};

}  // namespace

Skin* makeHud() { return new Hud; }
