// The layout block made, as a base for skins: chrome along the top (or
// wherever a skin puts it), every app in one main box, labels on that box
// (the app, the counts, the address), and a status line of keys under it;
// menus are a box of their own over a dimmed screen. What everything looks
// like is left to the skin through the hooks at the end of the class: the
// chrome, boxes, labels, keys, tags, cells, rows, cards, fields and bars.
// Every skin but flat, hud and block is built on it (block keeps its own
// copy of the layout).
#pragma once
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../utf8.h"
#include "common.h"

namespace fam {

class BoxBase : public Skin {
public:
    using Hints = std::vector<std::pair<std::vector<Btn>, std::string>>;

    // A label on the main box: its text, and whether it's the box's own
    // (the app, the file: in the accent) or a detail (counts, the address).
    struct Label {
        std::string text;
        bool accent = false;
        Color fill{0, 0, 0, 0};  // a colour of its own (alpha 0: none)
    };

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P);
        focus_ = v.focus;
        toast_ = v.toast;
        heading_ = v.heading;
        clock_ = v.clock;
        battery_ = v.battery;
        charging_ = v.charging;
        if (!focus_) chrome(g, v);
        const Rect b = boxRect();
        return {b.x, b.y, b.w, b.h};
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        const DocStyle doc = editorDoc(g, P);
        const int lh = doc.lineH;
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) {
            std::vector<Label> left, right;
            if (!v.name.empty()) left.push_back({v.name, true});
            right.push_back({"ln " + std::to_string(v.cursorLine + 1) + "  col " + std::to_string(v.cursorCol + 1) +
                             "  " + std::to_string(v.chars()) + " chars"});
            if (v.modified) right.insert(right.begin(), Label{"unsaved", false, P.caps});
            labels(g, b, left, right);
        }
        const Rect in = inner(b);
        const int rows = std::max(3, in.h / lh);
        document(g, {in.x, in.y, in.w, rows * lh}, v, P, doc, top_);
        if (!focus_ || (v.held & (ZL | ZR))) status(g, v);
        else timer(g, v);
    }

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_ || v.input) {
            Font& tf = g.font(P.bold, 15);
            const int cols = std::max(10, (b.w - 120 - Gfx::measure(tf, v.status)) / std::max(1, tf.cellW() + 1));
            labels(g, b, {{shortUrl(v.url, cols)}}, {{v.status, false, v.loading ? P.caps : Color{0, 0, 0, 0}}});
        }
        const Rect in = inner(b);
        if (v.input) {
            prompt(g, in, v);
            status(g, v.field);
            return;
        }
        const int kTarget = v.links ? 36 : 0;  // the link's row (a file's preview has none)
        pageView(g, {in.x, in.y, in.w - 8, in.h - kTarget}, v, P, pageLook());
        if (!v.linkUrl.empty() && !v.image) {
            Font& f = g.font(P.mono, 17);
            const int y = in.y + in.h - kTarget + 10;
            g.fill({in.x, y - 8, in.w, 1}, rule());
            const bool web = isWeb(v.linkUrl);
            const std::string note = web ? "  \xE2\x86\x97 QR code" : "";
            const int cw = std::max(1, f.cellW());
            g.printWide(f, in.x, y, "\xE2\x86\x92", ink(P.letters, P));
            const int cols = std::max(12, in.w / cw - 2 - (int)utf8::length(note));
            const std::string shown = shortUrl(v.linkUrl, cols);
            g.draw(f, in.x + 2 * cw, y, shown, P.text);
            if (web) g.draw(f, in.x + (2 + (int)utf8::length(shown)) * cw, y, note, ink(P.caps, P));
        }
        if (!focus_) pageStatus(g, v);
        else if (v.loading) loading(g);
    }

    void home(Gfx& g, Rect, const HomeView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        homeScene(g, b, v, P);
    }

    void fall(Gfx& g, Rect, const FallView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{"rain", true}}, {});
        fallScene(g, inner(b), v, P);
        if (!v.game->over()) status(g, v.input);
    }

    void game(Gfx& g, Rect, const GameView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{v.title, true}}, {});
        gameScene(g, inner(b), v, P);
        if (v.status && !v.over) status(g, v.input);
    }

    void files(Gfx& g, Rect, const FilesView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{"files", true}}, {});
        filesScene(g, inner(b), -1, v, P);
        if (!focus_) keyLine(g, v.hints, 0);  // in this skin's keys, not the scene's
    }

    void help(Gfx& g, Rect, const HelpView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{"help", true}}, {});
        helpScene(g, inner(b), -1, v, P);
        if (focus_) return;
        // Its hints in this skin's keys: scroll (when it doesn't all fit), close.
        Hints hs;
        if (v.layout && v.layout->height > v.layout->visible) hs.push_back({{DUp, DDown}, "scroll"});
        hs.push_back({{backBtn()}, "close"});
        keyLine(g, hs, 0);
        Font& hf = g.font(P.mono, 19);
        const std::string t = v.title + " help";
        g.draw(hf, Gfx::W - mx() - Gfx::measure(hf, t), statusY() - 2 + (30 - hf.lineH()) / 2, t, P.muted);
    }

    void terminal(Gfx& g, Rect, const TermView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{"console", true}}, {});
        termScene(g, inner(b), v, P);
        status(g, v.input);
    }

    void chat(Gfx& g, Rect, const ChatView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) labels(g, b, {{"chat", true}, {v.where}}, {});
        chatScene(g, inner(b), v, P);
        status(g, v.input);
    }

    // The content: inside the main box.
    Layout layout() const override {
        const Rect content = inner(boxRect());
        if (focus_) return {content, {}};
        return {content, {mx(), statusY(), Gfx::W - 2 * mx(), 30}};
    }

    // The main box with the app's label, and the hints in this skin's keys.
    Rect appPanel(Gfx& g, const std::string& title, const KeyHints& hints) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) {
            labels(g, b, {{title, true}}, {});
            keyLine(g, hints, 0);
        }
        return layout().content;
    }

    void weather(Gfx& g, Rect, const WeatherView& v) override {
        Rect r = appPanel(g, "weather", v.hints);
        r.y -= 6, r.h += 10;  // a tight fit: a little into the box's padding
        Palette p = P;
        p.bg = panel();
        weatherScene(g, r, v, p);
    }

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) {
            std::string fresh;
            for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
            if (!v.practice.empty())
                labels(g, b, {{"practice", true}, {v.layout + " letters"}, {v.practice}}, {});
            else
                labels(g, b,
                       {{"lesson " + std::to_string(v.lesson) + " / " + std::to_string(v.lessons), true},
                        {v.layout + " letters"}, {"new: " + fresh}},
                       {});
        }
        if (v.results) {
            results(g, b, v);
            return;
        }
        const Rect in = inner(b);
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), x0 = in.x + 4, cols = std::max(1, (in.w - 8) / cw), pitch = 100;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        const int maxRows = std::clamp((in.h - 120) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = in.y + 10;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = x0 + (int)(k - rows[r].first) * cw;
                const std::string c(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, c, P.muted);
                } else if (k == v.pos) {
                    const Color cc = flash ? P.commands : P.letters;
                    cell(g, {x - 5, y - 4, cw + 10, f.lineH() + 8}, cc, true);
                    const Color fg = cellInk(cc, true);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", fg);
                    else g.draw(fb, x, y, c, fg);
                    const int uy = y + f.lineH() + 16;
                    if (v.input.tap->hasPending()) {
                        const Color bc = buttonColor(pendingButton(v.input), P);
                        cell(g, {x - 5, uy, cw + 10, f.lineH()}, bc, true);
                        g.draw(fb, x, uy, v.input.tap->pendingText(), cellInk(bc, true));
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, c, P.text);
                }
            }
        }
        // Hint and progress along the bottom of the box.
        const int hy = in.y + in.h - 84, s = 34;
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.mono, 22), &hb = g.font(P.bold, 22);
            int x = x0 + g.draw(hb, x0, hy + (s - hb.lineH()) / 2, "next", P.text) + 16;
            const Color bc = v.hintBtn == R ? P.muted : buttonColor(v.hintBtn, P);
            x += key(g, x, hy, s, v.hintBtn, bc, false) + 16;
            if (v.hintBtn == R) {
                g.draw(hf, x, hy + (s - hf.lineH()) / 2, "space", P.text);
            } else if (const auto* gr = groupFor(MultiTap::Mode::Letters, v.hintBtn)) {
                for (int i = 0; gr->chars[i]; ++i) {
                    const bool tgt = gr->chars[i] == v.hintChar;
                    if (tgt) cell(g, {x, hy, s, s}, bc, true);
                    g.drawCentered(tgt ? hb : hf, x + s / 2, hy + (s - hf.lineH()) / 2, std::string(1, gr->chars[i]),
                                   tgt ? cellInk(bc, true) : ink(bc, P));
                    x += s + 4;
                }
                const int n = pressesFor(v.hintBtn, v.hintChar);
                g.draw(hf, x + 12, hy + (s - hf.lineH()) / 2, n == 1 ? "1 press" : std::to_string(n) + " presses", P.muted);
            }
        }
        bar(g, {x0, in.y + in.h - 26, in.w - 8, 12}, t.empty() ? 0 : (float)v.pos / t.size(), P.letters);
        status(g, v.input);
    }

    // The stations in the main box, the highlighted one on a row of its own
    // with its description under it; what's on in a card at the foot.
    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        const Rect b = boxRect();
        mainBox(g, b);
        if (!focus_) {
            std::vector<Label> right;
            if (v.playing >= 0)
                right.push_back({v.live ? "on air" : v.state.empty() ? "tuning" : v.state, false,
                                 v.live ? P.commands : P.caps});
            labels(g, b, {{"radio", true}, {v.source}}, right);
        }
        const Rect in = inner(b);
        const int npH = v.playing >= 0 ? 130 : 0;
        Font& f = g.font(P.mono, 30), &fb = g.font(P.bold, 30), &df = g.font(P.mono, 18);
        const int x0 = in.x, rw = in.w, h = 50;
        int y = in.y;
        const int first = firstStation(v.selected, (int)v.stations.size(), (in.h - npH) / (h + 8));
        for (int i = first; i < (int)v.stations.size() && y + h < in.y + in.h - npH; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            if (sel) row(g, {x0, y, rw, h}, true);
            const Color fg = sel ? rowInk() : on ? ink(P.letters, P) : P.text;
            const int tx = x0 + 20 + g.draw(sel ? fb : f, x0 + 20, y + (h - f.lineH()) / 2, v.stations[i].name, fg);
            if (on) {
                for (int k = 0; k < 4; ++k) {
                    const int bh = v.live ? 6 + (int)(20 * levelBar(k)) : 6;
                    g.fill({tx + 20 + k * 11, y + h / 2 + 13 - bh, 7, bh}, fg);
                }
            }
            y += h + 8;
            if (sel && !v.stations[i].description.empty()) {
                g.draw(df, x0 + 20, y, fitWidth(df, v.stations[i].description, rw - 40), P.muted);
                y += df.lineH() + 14;
            }
        }
        if (v.playing >= 0) {
            const Rect np{x0, in.y + in.h - npH + 12, rw, npH - 12};
            card(g, np, buttonColor(confirmBtn(), P));
            g.draw(g.font(P.bold, 15), np.x + 18, np.y + 12, v.live ? "now playing" : v.state.empty() ? "tuning" : v.state,
                   v.live ? P.muted : ink(P.caps, P));
            Font& nf = g.font(P.bold, 26);
            const auto lines = fitLines(nf, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, np.w - 36, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(nf, np.x + 18, np.y + 36 + (int)i * 32, lines[i], P.text);
        }
        if (focus_) return;
        Hints hs = {{{DUp, DDown}, "stations"}, {{confirmBtn()}, v.selected == v.playing ? "stop" : "play"}};
        if (v.playing >= 0 && v.selected != v.playing) hs.push_back({{backBtn()}, "stop"});
        keyLine(g, hs, 0);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        g.fill({0, 0, Gfx::W, Gfx::H}, withAlpha(P.bg, 200));
        const Rect area = boxRect();
        const int top = area.y, bottom = statusY() - 26;
        const int avail = bottom - top - menuTop() - 60;
        const ListWindow win = listWindow((int)items.size(), sel, avail / 50);
        const bool scrolls = win.count < (int)items.size();
        const int n = std::max(1, win.count);
        const int pitch = std::min(62, avail / n), h = pitch - 10;
        const int size = std::clamp(h * 3 / 4, 16, 32);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
        int w = 620;
        for (const auto& it : items) w = std::max(w, Gfx::measure(fb, it) + 110);
        w = std::min(w, area.w);
        const Rect b{area.x, top, w, 56 + n * pitch + (scrolls ? 24 : 0)};
        menuBox(g, b, title);
        int y = b.y + menuTop() + (scrolls ? 12 : 0);
        const int first = y;
        for (int i = win.first; i < win.first + win.count; ++i, y += pitch) {
            const bool on = i == sel;
            const Rect r{b.x + 22, y, b.w - 44, h};
            if (on) row(g, r, true);
            g.draw(on ? fb : f, r.x + 20, y + (h - f.lineH()) / 2, fitWidth(on ? fb : f, items[i], r.w - 40), on ? rowInk() : P.text);
        }
        listArrows(g, b.x + b.w - 40, first, y - 10, win.above(), win.below((int)items.size()), P.muted);
        g.fill({0, statusY() - 12, Gfx::W, Gfx::H - statusY() + 12}, P.bg);
        Hints hs = {{{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [bt, what] : extra) hs.push_back({{bt}, what});
        keyLine(g, hs, 0);
    }

    // The launcher in the main box: the selected tile as a cell in its
    // colour, the others as cards, all in the skin's shapes.
    void launcher(Gfx& g, Rect, const LauncherView& v) override {
        P = palette();
        LauncherLook look = launcherLook(P);
        look.tile = [this](Gfx& g, Rect r, Color c, bool on) {
            if (on) cell(g, r, c, true);
            else card(g, r, c);
        };
        look.tileInk = [this](Color c, bool on) { return on ? cellInk(c, true) : P.text; };
        look.dock = [this](Gfx& g, Rect r) { card(g, r, P.letters); };
        const Rect b = boxRect();
        Rect in{b.x, 0, b.w, 0};
        if (v.style != "dock") {
            mainBox(g, b);
            labels(g, b, {{v.title, true}}, {});
            const Rect i = inner(b);
            in = {i.x + 4, i.y + 8, i.w - 8, i.h - 8};
        }
        const Hints hs = launcherScene(g, in, v, P, look);
        g.fill({0, statusY() - 12, Gfx::W, Gfx::H - statusY() + 12}, P.bg);
        keyLine(g, hs, 0);
    }

    // In focus mode a toast floats at the top right, over the app's box.
    void finish(Gfx& g) override {
        if (focus_ && !toast_.empty()) tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), 10, toast_, P.caps, P.dark);
    }

protected:
    Palette P = themes::sunset;
    int top_ = 0, fieldTop_ = 0;
    bool focus_ = false;
    std::string toast_, heading_, clock_;
    int battery_ = -1;
    bool charging_ = false;

    // --- the hooks -------------------------------------------------------------

    // The shell's chrome: brand, app, clock, battery and a toast (not called
    // in focus mode).
    virtual void chrome(Gfx& g, const ShellView& v) = 0;
    // Where the main box starts (under the chrome), and the box itself: down
    // to above the status line (in focus mode from the top margin to above
    // the timer).
    virtual int boxTop() const { return topY() + 56; }
    virtual Rect boxRect() const {
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - 24 - focusTop()};
        return {mx(), boxTop(), Gfx::W - 2 * mx(), statusY() - 26 - boxTop()};
    }
    // The content area inside a box.
    virtual Rect inner(Rect b) const { return {b.x + 28, b.y + 26, b.w - 56, b.h - 40}; }
    // The colour inside the main box, for what has to match it.
    virtual Color panel() const { return P.bg; }
    // The main box.
    virtual void mainBox(Gfx& g, Rect b) = 0;
    // Labels on the main box: the box's own at the left, details at the right.
    virtual void labels(Gfx& g, Rect b, const std::vector<Label>& left, const std::vector<Label>& right) {
        Font& tf = g.font(P.bold, 15);
        int x = b.x + 24;
        for (const Label& l : left) x += tag(g, tf, x, b.y - 14, l.text, labelFill(l), labelInk(l)) + 10;
        int r = b.x + b.w - 24;
        for (const Label& l : right) r -= tagRight(g, tf, r, b.y - 14, l.text, labelFill(l), labelInk(l)) + 10;
    }
    Color labelFill(const Label& l) const { return l.fill.a ? l.fill : l.accent ? P.letters : P.bg; }
    Color labelInk(const Label& l) const { return l.fill.a || l.accent ? P.dark : P.text; }
    // A tag's shape behind its text, and its padding. Returns extra width it
    // takes beyond the rect (a shadow).
    virtual int tagShape(Gfx& g, Rect r, Color fill) {
        g.fill(r, fill);
        return 0;
    }
    // The colour of a tag's text on `fill` (given `fg`, the usual one).
    virtual Color tagInk(Color /*fill*/, Color fg) const { return fg; }
    // A button key of size `s` at (x, y); returns the width it takes.
    virtual int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) = 0;
    // A cell: the character to type, the pending one's cycle (`strong` for
    // the current one), the hint's letter.
    virtual void cell(Gfx& g, Rect r, Color c, bool strong) {
        if (strong) g.fill(r, c);
        else g.fill(r, P.surface);
    }
    // Text on a cell.
    virtual Color cellInk(Color c, bool strong) const { return strong ? P.dark : ink(c, P); }
    // A selected row of a list (a station, a menu item), and its text.
    virtual void row(Gfx& g, Rect r, bool /*on*/) { g.fill(r, P.letters); }
    virtual Color rowInk() const { return P.dark; }
    // A card with an accent: the radio's now playing, the results' cells.
    virtual void card(Gfx& g, Rect r, Color accent) {
        g.fill(r, P.bg);
        g.fill({r.x, r.y, 4, r.h}, accent);
    }
    // An input field's box.
    virtual void field(Gfx& g, Rect r) { g.fill(r, P.bg); }
    // A bar filled to `frac` (the commit timer, lesson progress).
    virtual void bar(Gfx& g, Rect r, float frac, Color c) {
        g.fill(r, P.surface);
        const int w = (int)(r.w * std::clamp(frac, 0.0f, 1.0f));
        if (w > 0) g.fill({r.x, r.y, w, r.h}, c);
    }
    // A thin rule (above the selected link's address).
    virtual Color rule() const { return P.raised; }
    // The menu's box with its title; and where its rows start inside it.
    virtual void menuBox(Gfx& g, Rect b, const std::string& title) {
        mainBox(g, b);
        labels(g, b, {{title, true}}, {});
    }
    virtual int menuTop() const { return 32; }
    // The page view's selected link and scrollbar.
    virtual void selection(Gfx& g, Rect r) { g.fill({r.x - 4, r.y, r.w + 8, r.h}, P.letters); }
    virtual Color linkSelInk() const { return P.dark; }
    virtual void scrollbar(Gfx& g, Rect track, Rect thumb) {
        g.fill({track.x + 2, track.y, 2, track.h}, P.raised);
        g.fill({thumb.x, thumb.y, 4, thumb.h}, P.letters);
    }
    // The bullet in pages.
    virtual const char* bulletGlyph() const { return "\xE2\x80\xA2"; }

    // --- built on the hooks ----------------------------------------------------

    static bool same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

    // A tag: text in its shape. Returns its width.
    int tag(Gfx& g, Font& f, int x, int y, const std::string& s, Color fill, Color fg) {
        const int pad = f.lineH() / 2 + 2, w = Gfx::measure(f, s) + 2 * pad, h = f.lineH() + 10;
        const int extra = tagShape(g, {x, y, w, h}, fill);
        g.draw(f, x + pad, y + 5, s, tagInk(fill, fg));
        return w + extra;
    }
    int tagRight(Gfx& g, Font& f, int right, int y, const std::string& s, Color fill, Color fg) {
        const int w = Gfx::measure(f, s) + 2 * (f.lineH() / 2 + 2);
        return tag(g, f, right - w - tagExtra(), y, s, fill, fg) + tagExtra();
    }
    virtual int tagExtra() const { return 0; }

    void timer(Gfx& g, const EditorView& v) {
        bar(g, {mx(), timerY() - 4, Gfx::W - 2 * mx(), 10}, timerLeft(v), buttonColor(pendingButton(v), P));
    }

    // A block sliding along the timer's track while the page loads.
    void loading(Gfx& g) {
        const Rect r{mx(), timerY() - 4, Gfx::W - 2 * mx(), 10};
        bar(g, r, 0, P.letters);
        const int w = r.w / 6, x = r.x + (int)((SDL_GetTicks() % 1400) / 1400.0f * (r.w - w));
        bar(g, {x, r.y, w, r.h}, 1, P.letters);
    }

    // The status line: the pending character's cycle, or the keys with their
    // groups; the case and mode tags at the right; the timer under them.
    // In focus mode only the commit timer, unless ZL or ZR is held.
    void status(Gfx& g, const EditorView& v) {
        if (focus_ && !(v.held & (ZL | ZR))) return timer(g, v);
        const int y = statusY() - 4, s = 34;
        Font& tf = g.font(P.bold, 17);
        int right = Gfx::W - mx();
        right -= tagRight(g, tf, right, y + 1, modeName(v.mode(), false), modeColor(v.mode(), P), P.dark) + 10;
        const bool caps = v.tap->uppercase();
        right -= tagRight(g, tf, right, y + 1, "ABC", caps ? P.caps : P.surface, caps ? P.dark : P.muted) + 18;
        if (v.tap->hasPending()) {
            const Btn b = pendingButton(v);
            const Color bc = buttonColor(b, P);
            int x = mx() + key(g, mx(), y - 2, s + 4, b, bc, false) + 14;
            const MultiTap& tap = *v.tap;
            Font& f = g.font(P.mono, 24), &fb = g.font(P.bold, 24);
            const char* grp = tap.pendingGroup();
            for (int i = 0; grp[i]; ++i, x += s + 10) {
                const bool cur = i == tap.pendingIndex();
                cell(g, {x, y, s + 2, s + 2}, bc, cur);
                g.drawCentered(cur ? fb : f, x + (s + 2) / 2, y + (s + 2 - f.lineH()) / 2, tap.display(grp[i]),
                               cellInk(bc, cur));
            }
        } else {
            const auto hs = hints(v, P);
            for (int size : {19, 17, 15}) {
                Font& f = g.font(P.mono, size);
                const int ks = size + 12, gap = size;
                int w = 0;
                for (const Hint& h : hs) w += ks + 6 + (h.label.empty() ? 2 : 8 + Gfx::measure(f, h.label) + gap);
                if (mx() + w > right && size > 15) continue;
                int x = mx();
                const int ky = y + (s - ks) / 2;
                for (const Hint& h : hs) {
                    x += key(g, x, ky, ks, h.b, h.c, h.held);
                    if (h.label.empty()) x += 2;
                    else x += 8 + g.draw(f, x + 8, ky + (ks - f.lineH()) / 2, h.label, h.b == R ? P.text : ink(h.c, P)) + gap;
                }
                break;
            }
        }
        timer(g, v);
    }

    // Keys with what they do, for pages, menus and results.
    void keyLine(Gfx& g, const Hints& hs, uint32_t held) {
        Font& f = g.font(P.mono, 19);
        const int y = statusY() - 2, ks = 30;
        int x = mx();
        for (const auto& [bs, what] : hs) {
            for (Btn b : bs) x += key(g, x, y, ks, b, b == Plus ? P.muted : buttonColor(b, P), held & b) + 4;
            x += 6 + g.draw(f, x + 6, y + (ks - f.lineH()) / 2, what, P.text) + 22;
        }
        if (x - 22 > Gfx::W - mx()) skins::layoutNote(std::string(name()) + ": the hints run off the screen");
    }

    void pageStatus(Gfx& g, const BrowserView& v) {
        auto hs = v.hints;
        hs.push_back({{Plus}, "menu"});
        keyLine(g, hs, v.held);
        if (v.loading) loading(g);
    }

    PageLook pageLook() {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) { selection(g, r); };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) { scrollbar(g, track, thumb); };
        l.h1 = ink(P.letters, P), l.h2 = P.text, l.h3 = P.chr[0], l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.3f), l.quote = P.muted, l.quoteBar = rule(), l.bullet = ink(P.letters, P);
        l.link = ink(buttonColor(West, P), P), l.linkSel = linkSelInk(), l.marker = P.muted, l.markerSel = linkSelInk();
        l.bulletGlyph = bulletGlyph();
        return l;
    }

    void prompt(Gfx& g, Rect r, const BrowserView& v) {
        Font& pf = g.font(P.bold, 24);
        int y = r.y;
        for (const std::string& line : wrapCells(v.prompt, std::max(10, r.w / pf.cellW()))) {
            g.printWide(pf, r.x, y, line, P.text);
            y += pf.lineH() + 4;
        }
        y += 22;
        Font& f = g.font(P.mono, 34);
        const int lh = f.lineH() + 10;
        const int rows = v.multiline ? std::clamp((r.y + r.h - 60 - y) / lh, 1, 6) : 1;
        field(g, {r.x, y - 10, r.w, rows * lh + 20});
        std::vector<std::string> masked;
        const EditorView fieldView = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x + 16, y, r.w - 32, rows * lh}, fieldView, P, {&f, lh, 6}, fieldTop_);
        y += rows * lh + 34;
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

    // Lesson results: a headline, then four cards, each with a button colour.
    void results(Gfx& g, Rect b, const TutorView& v) {
        const tutor::Result& r = v.result;
        const Rect in = inner(b);
        Font& big = g.font(P.bold, 42), &f = g.font(P.mono, 22);
        const int x0 = in.x;
        int y = in.y + 10;
        g.draw(big, x0, y, r.passed ? (v.practice.empty() ? "lesson passed" : "well done") : "not yet: aim for 95% accuracy",
               ink(r.passed ? P.letters : P.caps, P));
        y += 64;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            g.draw(f, x0, y, "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.text);
        } else if (r.passed && v.lastLesson && v.practice.empty()) {
            g.draw(f, x0, y, "every letter learned", P.text);
        }
        y += 62;
        char a[32], bb[32], c[32], d[32], e[48], fw[48];
        std::snprintf(a, sizeof a, "%.0f", r.wpm);
        std::snprintf(bb, sizeof bb, "%.0f%%", r.accuracy * 100);
        std::snprintf(c, sizeof c, "%.2f", r.presses);
        std::snprintf(d, sizeof d, "%d", r.hints);
        std::snprintf(e, sizeof e, "accuracy, %d wrong", r.errors);
        std::snprintf(fw, sizeof fw, "presses, fewest %.2f", r.minPresses);
        const struct { const char* value; const char* label; Btn b; } cells[] = {
            {a, "words a minute", South}, {bb, e, East}, {c, fw, West}, {d, "hints", North}};
        const int gap = 24, cw = (in.w - 3 * gap) / 4, ch = std::min(140, in.y + in.h - y);
        Font& vf = g.font(P.bold, 48), &lf = g.font(P.mono, 15);
        for (int i = 0; i < 4; ++i) {
            const Rect cr{x0 + i * (cw + gap), y, cw, ch};
            card(g, cr, buttonColor(cells[i].b, P));
            g.draw(vf, cr.x + 20, cr.y + 16, cells[i].value, P.text);
            g.draw(lf, cr.x + 20, cr.y + ch - 34, cells[i].label, P.muted);
        }
        const bool aNext = r.passed && !v.lastLesson;
        Hints hs = {{{confirmBtn()}, aNext ? "next lesson" : "try again"}};
        if (!v.lastLesson) hs.push_back({{backBtn()}, aNext ? "try again" : "next lesson"});
        hs.push_back({{Plus}, "menu"});
        keyLine(g, hs, 0);
    }

    // A key's label (or a D-pad arrow), centred in (x, y, s, s).
    void keyLabel(Gfx& g, float x, float y, int s, Btn b, Color c) {
        if (isDpad(b)) {
            g.arrow(x + s / 2.f, y + s / 2.f, s * 0.4f, dirOf(b), c);
        } else {
            Font& f = g.font(P.bold, std::max(10, s * 11 / 20));
            g.drawCentered(f, (int)(x + s / 2.f), (int)(y + (s - f.lineH()) / 2.f), btnLabel(b), c);
        }
    }
};

}  // namespace fam
