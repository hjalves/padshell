// Block: neo-brutalist. Everything is a box with a thick outline and a hard
// offset shadow: chunky tags for the brand, app and clock, the document in
// a big box with its counts on a tab across the top edge, and button keys
// that sink into their shadow while held. The commit timer and lesson
// progress are bars in outlined tracks. Full width, nothing rounded,
// nothing faded. Same button colours and characters by kind as every skin.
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

class Block : public Skin {
public:
    const char* name() const override { return "block"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P);
        focus_ = v.focus;
        toast_ = v.toast;
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};  // toast in finish()
        // Tags: brand, app; clock on the right, a toast before it.
        Font& f = g.font(P.bold, 20);
        const int y = tagY();
        int x = mx();
        x += tag(g, f, x, y, "PADSHELL", P.letters, P.dark) + 14;
        if (!v.heading.empty()) tag(g, f, x, y, v.heading, P.surface, P.text);  // no app on the home screen
        int right = Gfx::W - mx() - tagRight(g, f, Gfx::W - mx(), y, v.clock, P.surface, P.text) - 14;
        // The battery: a tag with a small cell, filled green while charging, red when low.
        if (v.battery >= 0) {
            const bool note = v.charging || v.battery <= 15;
            const Color fill = note ? batteryColor(P, v.battery, v.charging, P.surface) : P.surface, fg = note ? P.dark : P.text;
            const std::string pct = std::to_string(v.battery) + "%";
            const int pad = f.lineH() / 2 + 2, iw = 26, h = f.lineH() + 10, w = Gfx::measure(f, pct) + 2 * pad + iw + 8;
            const int bx = right - 4 - w;
            box(g, {bx, y, w, h}, fill, 4, shadowKey());
            batteryIcon(g, {bx + pad, y + h / 2 - 6, iw - 4, 12}, v.battery, fg, fg);
            g.draw(f, bx + pad + iw + 8, y + 5, pct, fg);
            right = bx - 14;
        }
        if (!v.toast.empty()) tagRight(g, g.font(P.bold, 17), right - 4, y + 2, v.toast, P.caps, P.dark);
        return {mx(), boxTop(), Gfx::W - 2 * mx(), Gfx::H - boxTop()};
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        const DocStyle doc = editorDoc(g, P);
        const int lh = doc.lineH;
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) {
            const std::string counts = "ln " + std::to_string(v.cursorLine + 1) + "  col " + std::to_string(v.cursorCol + 1) + "  " +
                                       std::to_string(v.chars()) + " chars";
            Font& tf = g.font(P.bold, 15);
            if (!v.name.empty()) tag(g, tf, b.x + 24, b.y - 14, v.name, P.letters, P.dark, 2, 3);
            int right = b.x + b.w - 24;
            right -= tagRight(g, tf, right, b.y - 14, counts, P.bg, P.text, 2, 3) + 10;
            if (v.modified) tagRight(g, tf, right, b.y - 14, "unsaved", P.caps, P.dark, 2, 3);
        }
        const int rows = std::max(3, (b.h - 40) / lh);
        document(g, {b.x + 26, b.y + 22, b.w - 52, rows * lh}, v, P, doc, top_);
        if (!focus_ || (v.held & (ZL | ZR))) status(g, v);
        else timer(g, v);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_ || v.input) {
            // Address and status on tabs across the top edge.
            Font& tf = g.font(P.bold, 15);
            const int sw = tagRight(g, tf, b.x + b.w - 24, b.y - 14, v.status, v.loading ? P.caps : P.bg,
                                    v.loading ? P.dark : P.text, 2, 3);
            const int cols = std::max(10, (b.w - 90 - sw) / std::max(1, tf.cellW() + 1));
            tag(g, tf, b.x + 24, b.y - 14, shortUrl(v.url, cols), P.bg, P.text, 2, 3);
        }
        const Rect in{b.x + 26, b.y + 26, b.w - 52, b.h - 44};
        if (v.input) {
            prompt(g, in, v);
            status(g, v.field);
            return;
        }
        const int kTarget = v.links ? 36 : 0;  // the link's row (a file's preview has none)
        pageView(g, {in.x, in.y, in.w - 18, in.h - kTarget}, v, P, pageLook());
        if (!v.linkUrl.empty() && !v.image) {
            Font& f = g.font(P.mono, 17);
            const int y = in.y + in.h - kTarget + 10;
            g.fill({in.x, y - 8, in.w, 2}, border());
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

    // --- Typing tutor ----------------------------------------------------------

    void home(Gfx& g, Rect, const HomeView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        homeScene(g, b, v, P);
    }

    void fall(Gfx& g, Rect, const FallView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, "falling words", P.letters, P.dark, 2, 3);
        fallScene(g, layout().content, v, P);
        if (!v.game->over()) status(g, v.input);
    }

    void game(Gfx& g, Rect, const GameView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, v.title, P.letters, P.dark, 2, 3);
        gameScene(g, layout().content, v, P);
        if (v.status && !v.over) status(g, v.input);
    }

    void files(Gfx& g, Rect, const FilesView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, "files", P.letters, P.dark, 2, 3);
        filesScene(g, layout().content, focus_ ? -1 : statusY(), v, P);
    }

    void help(Gfx& g, Rect, const HelpView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, "help", P.letters, P.dark, 2, 3);
        helpScene(g, layout().content, focus_ ? -1 : statusY(), v, P);
    }

    void terminal(Gfx& g, Rect, const TermView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, "console", P.letters, P.dark, 2, 3);
        termScene(g, layout().content, v, P);
        status(g, v.input);
    }

    void chat(Gfx& g, Rect, const ChatView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, "chat", P.letters, P.dark, 2, 3);
        chatScene(g, layout().content, v, P);
        status(g, v.input);
    }

    // The content: inside the box, under its tag.
    Layout layout() const override {
        const Rect b = boxRect();
        const Rect content{b.x + 28, b.y + 26, b.w - 56, b.h - 36};
        if (focus_) return {content, {}};
        return {content, {mx(), statusY(), Gfx::W - 2 * mx(), 30}};
    }

    // The box with the app's tag on its edge; the hints with its tag at the right.
    Rect appPanel(Gfx& g, const std::string& title, const KeyHints& hints) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) {
            tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, title, P.letters, P.dark, 2, 3);
            keyLine(g, hints, 0);
            tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), statusY() + 1, title, P.text, P.bg);
        }
        return layout().content;
    }

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        if (!focus_) {
            std::string fresh;
            for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
            Font& tf = g.font(P.bold, 15);
            int x = b.x + 24;
            if (!v.practice.empty()) {
                x += tag(g, tf, x, b.y - 14, "practice", P.letters, P.dark, 2, 3) + 10;
                x += tag(g, tf, x, b.y - 14, v.layout + " letters", P.bg, P.text, 2, 3) + 10;
                tag(g, tf, x, b.y - 14, v.practice, P.bg, P.text, 2, 3);
            } else {
                x += tag(g, tf, x, b.y - 14, "lesson " + std::to_string(v.lesson) + " / " + std::to_string(v.lessons),
                         P.letters, P.dark, 2, 3) + 10;
                x += tag(g, tf, x, b.y - 14, v.layout + " letters", P.bg, P.text, 2, 3) + 10;
                tag(g, tf, x, b.y - 14, "new: " + fresh, P.bg, P.text, 2, 3);
            }
        }
        if (v.results) {
            results(g, b, v);
            return;
        }
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), x0 = b.x + 30, cols = std::max(1, (b.w - 60) / cw), pitch = 100;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        const int maxRows = std::clamp((b.h - 150) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = b.y + 34;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = x0 + (int)(k - rows[r].first) * cw;
                const std::string c(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, c, P.muted);
                } else if (k == v.pos) {
                    box(g, {x - 5, y - 4, cw + 10, f.lineH() + 8}, flash ? P.commands : P.letters, 4, shadowKey(), 2);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", P.dark);
                    else g.draw(fb, x, y, c, P.dark);
                    const int uy = y + f.lineH() + 16;
                    if (v.input.tap->hasPending()) {
                        box(g, {x - 5, uy, cw + 10, f.lineH()}, buttonColor(pendingButton(v.input), P), 3, shadowKey(), 2);
                        g.draw(fb, x, uy, v.input.tap->pendingText(), P.dark);
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, c, P.text);
                }
            }
        }
        // Hint and progress along the bottom of the box.
        const int hy = b.y + b.h - 100, s = 34;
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
                    if (tgt) box(g, {x, hy, s, s}, bc, 3, shadowKey(), 2);
                    g.drawCentered(tgt ? hb : hf, x + s / 2, hy + (s - hf.lineH()) / 2, std::string(1, gr->chars[i]),
                                   tgt ? P.dark : ink(bc, P));
                    x += s + 4;
                }
                const int n = pressesFor(v.hintBtn, v.hintChar);
                g.draw(hf, x + 12, hy + (s - hf.lineH()) / 2, n == 1 ? "1 press" : std::to_string(n) + " presses", P.muted);
            }
        }
        bar(g, {x0, b.y + b.h - 42, b.w - 60, 14}, t.empty() ? 0 : (float)v.pos / t.size(), P.letters);
        status(g, v.input);
    }

    // --- Radio ---------------------------------------------------------------

    // The stations in the big box, the highlighted one a raised key with its
    // description under it; what's on in a box of its own at the foot.
    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        const Rect b = boxRect();
        box(g, b, P.surface, 7, shadowAccent());
        Font& tf = g.font(P.bold, 15);
        if (!focus_) {
            if (!v.source.empty()) tag(g, tf, b.x + 24, b.y - 14, v.source, P.bg, P.text, 2, 3);
            if (v.playing >= 0)
                tagRight(g, tf, b.x + b.w - 24, b.y - 14, v.live ? "on air" : v.state.empty() ? "tuning" : v.state,
                         v.live ? P.commands : P.caps, P.dark, 2, 3);
        }
        const int npH = v.playing >= 0 ? 142 : 0;
        Font& f = g.font(P.mono, 30), &fb = g.font(P.bold, 30), &df = g.font(P.mono, 18);
        const int x0 = b.x + 26, rw = b.w - 60, h = 50;
        int y = b.y + 28;
        const int first = firstStation(v.selected, (int)v.stations.size(), (b.h - npH - 48) / (h + 10));
        for (int i = first; i < (int)v.stations.size() && y + h < b.y + b.h - npH - 20; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            if (sel) box(g, {x0, y, rw, h}, P.letters, 5, shadowKey());
            const Color fg = sel ? P.dark : on ? ink(P.letters, P) : P.text;
            const int tx = x0 + 20 + g.draw(sel ? fb : f, x0 + 20, y + (h - f.lineH()) / 2, v.stations[i].name, fg);
            if (on) {
                // Chunky bars, still while the sound is not yet coming.
                for (int k = 0; k < 4; ++k) {
                    const int bh = v.live ? 6 + (int)(20 * levelBar(k)) : 6;
                    g.fill({tx + 20 + k * 11, y + h / 2 + 13 - bh, 8, bh}, fg);
                }
            }
            y += h + 10;
            if (sel && !v.stations[i].description.empty()) {
                g.draw(df, x0 + 20, y, fitWidth(df, v.stations[i].description, rw - 40), P.muted);
                y += df.lineH() + 16;
            }
        }
        if (v.playing >= 0) {
            const Rect np{x0, b.y + b.h - npH - 4, rw, npH - 22};
            box(g, np, P.bg, 6, buttonColor(confirmBtn(), P));
            g.draw(tf, np.x + 18, np.y + 12, v.live ? "now playing" : v.state.empty() ? "tuning" : v.state,
                   v.live ? P.muted : ink(P.caps, P));
            Font& nf = g.font(P.bold, 26);
            const auto lines = fitLines(nf, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, np.w - 36, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(nf, np.x + 18, np.y + 36 + (int)i * 32, lines[i], P.text);
        }
        if (focus_) return;
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "stations"}, {{confirmBtn()}, v.selected == v.playing ? "stop" : "play"}};
        if (v.playing >= 0 && v.selected != v.playing) hs.push_back({{backBtn()}, "stop"});
        keyLine(g, hs, 0);
        tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), statusY() + 1, "radio", v.live ? P.letters : P.surface,
                 v.live ? P.dark : P.text);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        g.fill({0, 0, Gfx::W, Gfx::H}, withAlpha(P.bg, 200));
        const int top = boxTop(), bottom = statusY() - 26;
        const ListWindow win = listWindow((int)items.size(), sel, (bottom - top - 80) / 52);
        const int n = std::max(1, win.count);
        const int pitch = std::min(64, (bottom - top - 80) / n), h = pitch - 12;
        const int size = std::clamp(h * 3 / 4, 16, 32);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
        int w = 620;
        for (const auto& it : items) w = std::max(w, Gfx::measure(fb, it) + 110);
        w = std::min(w, Gfx::W - 2 * mx() - 10);
        const Rect b{mx(), top, w, 48 + n * pitch + (win.count < (int)items.size() ? 20 : 0)};
        box(g, b, P.surface, 8, shadowAccent());
        tag(g, g.font(P.bold, 17), b.x + 24, b.y - 15, title, P.letters, P.dark, 2, 3);
        int y = b.y + 32 + (win.above() || win.below((int)items.size()) ? 10 : 0);
        const int first = y;
        for (int i = win.first; i < win.first + win.count; ++i, y += pitch) {
            const bool on = i == sel;
            const Rect row{b.x + 22, y, b.w - 50, h};
            if (on) box(g, row, P.letters, 5, shadowKey(), 3);
            g.draw(on ? fb : f, row.x + 20, y + (h - f.lineH()) / 2, fitWidth(on ? fb : f, items[i], row.w - 80), on ? P.dark : P.text);
            if (on) g.draw(fb, row.x + row.w - 40, y + (h - f.lineH()) / 2, "\xE2\x86\x92", P.dark);
        }
        listArrows(g, b.x + b.w - 50, first, y - 12, win.above(), win.below((int)items.size()), P.text);
        g.fill({0, statusY() - 12, Gfx::W, Gfx::H - statusY() + 12}, P.bg);
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [bt, what] : extra) hs.push_back({{bt}, what});
        keyLine(g, hs, 0);
        tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), statusY() + 1, "menu", P.text, P.bg);
    }

    // The launcher in the main box: tiles as boxes on hard shadows, the
    // selected one in its colour, lifted.
    void launcher(Gfx& g, Rect, const LauncherView& v) override {
        P = palette();
        LauncherLook look = launcherLook(P);
        look.tile = [this](Gfx& g, Rect r, Color c, bool on) {
            if (on) {
                box(g, {r.x - 3, r.y - 3, r.w, r.h}, c, 9, shadowAccent());
            } else {
                box(g, r, P.surface, 5, shadowKey());
                g.fill({r.x + 3, r.y + 3, r.w - 6, 10}, c);
            }
        };
        look.dock = [this](Gfx& g, Rect r) { box(g, r, P.surface, 7, shadowAccent()); };
        Rect in{};
        if (v.style != "dock") {
            const Rect b = boxRect();
            box(g, b, P.surface, 7, shadowAccent());
            tag(g, g.font(P.bold, 15), b.x + 24, b.y - 14, v.title, P.letters, P.dark, 2, 3);
            in = {b.x + 32, b.y + 36, b.w - 64, b.h - 50};
        }
        const KeyHints hs = launcherScene(g, in, v, P, look);
        g.fill({0, statusY() - 12, Gfx::W, Gfx::H - statusY() + 12}, P.bg);
        keyLine(g, hs, 0);
        tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), statusY() + 1, v.title, P.text, P.bg);
    }

private:
    Palette P = themes::sunset;
    int top_ = 0, fieldTop_ = 0;
    bool focus_ = false;
    std::string toast_;

    // In focus mode the toast floats over the app's box, so it's drawn last.
    void finish(Gfx& g) override {
        if (focus_ && !toast_.empty()) tagRight(g, g.font(P.bold, 17), Gfx::W - mx(), 10, toast_, P.caps, P.dark);
    }

    // Outlines: the text colour (a little softer on dark themes).
    Color border() const { return P.light ? P.text : mix(P.text, P.bg, 0.12f); }
    // Hard shadows: the accent under big boxes (ink on light themes), grey under keys.
    Color shadowAccent() const { return P.light ? P.text : P.letters; }
    Color shadowKey() const { return P.light ? P.text : mix(P.text, P.bg, 0.55f); }

    int tagY() const { return topY() - 4; }
    int boxTop() const { return topY() + 56; }

    // The main box: under the tags down to above the status line (in focus
    // mode from the top margin to above the timer).
    Rect boxRect() const {
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx() - 7, timerY() - 24 - focusTop()};
        return {mx(), boxTop(), Gfx::W - 2 * mx() - 7, statusY() - 26 - boxTop()};
    }

    // A box: hard shadow `sh` px down and right, a `bw` px outline, a fill.
    void box(Gfx& g, Rect r, Color fill, int sh, Color shadow, int bw = 3) {
        if (sh > 0) g.fill({r.x + sh, r.y + sh, r.w, r.h}, shadow);
        g.fill(r, border());
        g.fill({r.x + bw, r.y + bw, r.w - 2 * bw, r.h - 2 * bw}, fill);
    }

    // A tag: text in a box. Returns its width (shadow excluded).
    int tag(Gfx& g, Font& f, int x, int y, const std::string& s, Color fill, Color fg, int bw = 3, int sh = 4) {
        const int pad = f.lineH() / 2 + 2, w = Gfx::measure(f, s) + 2 * pad, h = f.lineH() + 10;
        box(g, {x, y, w, h}, fill, sh, shadowKey(), bw);
        g.draw(f, x + pad, y + 5, s, fg);
        return w;
    }
    int tagRight(Gfx& g, Font& f, int right, int y, const std::string& s, Color fill, Color fg, int bw = 3, int sh = 4) {
        const int w = Gfx::measure(f, s) + 2 * (f.lineH() / 2 + 2);
        tag(g, f, right - w - sh, y, s, fill, fg, bw, sh);
        return w + sh;
    }

    // A button key: raised on its shadow, or sunk into it while held.
    int key(Gfx& g, int x, int y, int s, Btn b, Color fill, bool held) {
        constexpr int sh = 4;
        const int o = held ? sh : 0;
        box(g, {x + o, y + o, s, s}, fill, sh - o, shadowKey(), 2);
        if (isDpad(b)) {
            g.arrow(x + o + s / 2.f, y + o + s / 2.f, s * 0.4f, dirOf(b), P.dark);
        } else {
            Font& f = g.font(P.bold, std::max(10, s * 11 / 20));
            g.drawCentered(f, x + o + s / 2, y + o + (s - f.lineH()) / 2, btnLabel(b), P.dark);
        }
        return s + sh;
    }

    // A bar in an outlined track.
    void bar(Gfx& g, Rect r, float frac, Color c) {
        box(g, r, P.bg, 0, P.bg, 2);
        const int w = (int)((r.w - 4) * std::clamp(frac, 0.0f, 1.0f));
        if (w > 0) g.fill({r.x + 2, r.y + 2, w, r.h - 4}, c);
    }

    void timer(Gfx& g, const EditorView& v) {
        bar(g, {mx(), timerY() - 4, Gfx::W - 2 * mx(), 12}, timerLeft(v), buttonColor(pendingButton(v), P));
    }

    // A block sliding along the timer track while the page loads.
    void loading(Gfx& g) {
        const Rect r{mx(), timerY() - 4, Gfx::W - 2 * mx(), 12};
        box(g, r, P.bg, 0, P.bg, 2);
        const int w = r.w / 6, x = r.x + 2 + (int)((SDL_GetTicks() % 1400) / 1400.0f * (r.w - 4 - w));
        g.fill({x, r.y + 2, w, r.h - 4}, P.letters);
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
                if (cur) box(g, {x, y, s + 2, s + 2}, bc, 4, shadowKey(), 2);
                else box(g, {x, y, s + 2, s + 2}, P.surface, 0, P.bg, 2);
                g.drawCentered(cur ? fb : f, x + (s + 2) / 2, y + (s + 2 - f.lineH()) / 2, tap.display(grp[i]),
                               cur ? P.dark : ink(bc, P));
            }
        } else {
            const auto hs = hints(v, P);
            for (int size : {19, 17, 15}) {
                Font& f = g.font(P.mono, size);
                const int ks = size + 12, gap = size;
                int w = 0;
                for (const Hint& h : hs) w += ks + 4 + (h.label.empty() ? 2 : 8 + Gfx::measure(f, h.label) + gap);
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
    void keyLine(Gfx& g, const std::vector<std::pair<std::vector<Btn>, std::string>>& hs, uint32_t held) {
        Font& f = g.font(P.mono, 19);
        const int y = statusY() - 2, ks = 30;
        int x = mx();
        for (const auto& [bs, what] : hs) {
            for (Btn b : bs) x += key(g, x, y, ks, b, b == Plus ? P.muted : buttonColor(b, P), held & b) + 2;
            x += 6 + g.draw(f, x + 6, y + (ks - f.lineH()) / 2, what, P.text) + 22;
        }
        if (x - 22 > Gfx::W - mx()) skins::layoutNote(std::string(name()) + ": the hints run off the screen");
    }

    void pageStatus(Gfx& g, const BrowserView& v) {
        auto hs = v.hints;
        hs.push_back({{Plus}, "menu"});
        keyLine(g, hs, v.held);
        if (v.loading) loading(g);
        else bar(g, {mx(), timerY() - 4, Gfx::W - 2 * mx(), 12}, 0, P.letters);
    }

    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) {
            const Rect s{r.x - 4, r.y, r.w + 8, r.h};
            g.fill({s.x + 4, s.y + 4, s.w, s.h}, shadowKey());
            g.fill(s, P.letters);
        };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            g.fill({track.x + 2, track.y, 2, track.h}, border());
            g.fill({thumb.x - 2, thumb.y, 8, thumb.h}, border());
            g.fill({thumb.x, thumb.y + 2, 4, thumb.h - 4}, P.letters);
        };
        l.h1 = ink(P.letters, P), l.h2 = P.text, l.h3 = P.chr[0], l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.3f), l.quote = P.muted, l.quoteBar = border(), l.bullet = ink(P.letters, P);
        l.link = ink(buttonColor(West, P), P), l.linkSel = P.dark, l.marker = P.muted, l.markerSel = P.dark;
        l.bulletGlyph = "\xE2\x96\xA0";  // ■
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
        box(g, {r.x, y - 10, r.w - 6, rows * lh + 20}, P.bg, 5, shadowKey());
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x + 16, y, r.w - 38, rows * lh}, field, P, {&f, lh, 6}, fieldTop_);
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

    // Lesson results: a headline, then four boxes, each with a shadow in a
    // button colour.
    void results(Gfx& g, Rect b, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 42), &f = g.font(P.mono, 22);
        const int x0 = b.x + 30;
        int y = b.y + 36;
        g.draw(big, x0, y, r.passed ? (v.practice.empty() ? "lesson passed" : "well done") : "not yet: aim for 95% accuracy", ink(r.passed ? P.letters : P.caps, P));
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
        const int gap = 26, cw = (b.w - 60 - 3 * gap - 8) / 4, ch = std::min(140, b.y + b.h - 30 - y);
        Font& vf = g.font(P.bold, 48), &lf = g.font(P.mono, 15);
        for (int i = 0; i < 4; ++i) {
            const Rect cell{x0 + i * (cw + gap), y, cw, ch};
            box(g, cell, P.bg, 8, buttonColor(cells[i].b, P));
            g.draw(vf, cell.x + 20, cell.y + 16, cells[i].value, P.text);
            g.draw(lf, cell.x + 20, cell.y + ch - 34, cells[i].label, P.muted);
        }
        const bool aNext = r.passed && !v.lastLesson;
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {{{confirmBtn()}, aNext ? "next lesson" : "try again"}};
        if (!v.lastLesson) hs.push_back({{backBtn()}, aNext ? "try again" : "next lesson"});
        hs.push_back({{Plus}, "menu"});
        keyLine(g, hs, 0);
    }
};

}  // namespace

Skin* makeBlock() { return new Block; }
