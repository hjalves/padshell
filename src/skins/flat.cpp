// Flat: a slim top bar (brand, counts, clock), a large document with
// characters coloured by kind, and a status line of flat button badges with
// their groups, the pending character's cycle, mode tags and a commit timer;
// plus the Gemini page view.
//
// The default skin (called "layout" before there were others). The colour theme, the font and the background are chosen
// independently of it (app menu > settings > appearance); see settings.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../utf8.h"
#include "common.h"
#include "settings.h"

namespace {
using namespace fam;


class Flat : public Skin {
public:
    const char* name() const override { return "flat"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        sync();
        g.clear(P.bg);
        background(g, P);
        focus_ = v.focus;
        toast_ = !v.toast.empty();
        toastText_ = v.toast;  // drawn in finish(), over the app and any menu
        if (focus_) return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};
        Font& brand = g.font(P.bold, 30);
        int x = mx() + g.draw(brand, mx(), topY(), "padshell", ink(P.letters, P));
        g.draw(g.font(P.mono, 30), x + 16, topY(), v.heading, P.muted);
        Font& clock = g.font(P.mono, 30);
        const int clockX = Gfx::W - mx() - Gfx::measure(clock, v.clock);
        g.draw(clock, clockX, topY(), v.clock, P.text);
        if (v.battery >= 0) battery(g, clockX - 28, topY() + clock.lineH() / 2, v.battery, v.charging);
        return {mx(), topY() + 44, Gfx::W - 2 * mx(), Gfx::H - (topY() + 44)};
    }

    // The content: under the top bar down to above the hint line (in focus
    // mode from the top margin to above the timer).
    Layout layout() const override {
        if (focus_) return {{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - 10 - focusTop()}, {}};
        const int top = topY() + 44;
        return {{mx(), top, Gfx::W - 2 * mx(), statusY() - 24 - top}, {mx(), statusY(), Gfx::W - 2 * mx(), 30}};
    }

    // Where the content starts; what flat draws in it is placed from here.
    int contentTop() const { return layout().content.y; }

    Rect appPanel(Gfx& g, const std::string& title, const KeyHints& hints) override {
        sync();
        if (!focus_) keyHints(g, hints, title);
        return layout().content;
    }

    // The toast, last: at the top right under the clock (floating at the
    // top in focus mode), over whatever the app or a menu drew there.
    void finish(Gfx& g) override {
        if (!toast_) return;
        Font& t = g.font(P.mono, focus_ ? 17 : 15);
        const int w = Gfx::measure(t, toastText_), x = Gfx::W - mx() - w;
        if (focus_) {
            g.fill({x - 16, 8, w + 32, t.lineH() + 12}, P.surface);
            g.draw(t, x, 14, toastText_, ink(P.caps, P));
        } else {
            g.fill({x - 10, topY() + 42, w + 10, t.lineH() + 4}, P.bg);
            g.draw(t, x, topY() + 44, toastText_, ink(P.caps, P));
        }
    }

    void editor(Gfx& g, Rect a, const EditorView& v) override {
        sync();
        const DocStyle doc = editorDoc(g, P);
        const int lh = doc.lineH;
        if (focus_) {
            // Focus mode: three more lines of text and only the commit timer
            // below; the hints come back while ZL or ZR is held.
            const int rows = std::max(3, (timerY() - 40 - focusTop()) / lh);
            document(g, {mx(), focusTop(), a.w, rows * lh}, v, P, doc, top_);
            if (v.held & (ZL | ZR)) status(g, v);
            else timerBar(g, v);
            return;
        }
        Font& meta = g.font(P.mono, 17);
        g.draw(meta, mx(), contentTop(),
               (v.name.empty() ? "" : v.name + " \xC2\xB7 ") + "ln " + std::to_string(v.cursorLine + 1) + ", col " + std::to_string(v.cursorCol + 1) +
                   " \xC2\xB7 " + std::to_string(v.lineCount()) + (v.lineCount() == 1 ? " line" : " lines") +
                   " \xC2\xB7 " + std::to_string(v.chars()) + " chars" + (v.modified ? " \xC2\xB7 unsaved" : ""),
               P.muted);

        const int rows = std::max(3, (statusY() - 30 - (contentTop() + 53)) / lh);  // 8 at the default margins and size
        document(g, {mx(), contentTop() + 53, a.w, rows * lh}, v, P, doc, top_);

        status(g, v);
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect a, const TutorView& v) override {
        sync();
        std::string fresh;
        for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
        if (!focus_)
            g.draw(g.font(P.mono, 17), mx(), contentTop(),
                   !v.practice.empty() ? "practice \xC2\xB7 " + v.layout + " \xC2\xB7 " + v.practice
                                       : "lesson " + std::to_string(v.lesson) + " of " + std::to_string(v.lessons) +
                                             " \xC2\xB7 " + v.layout + " letters \xC2\xB7 new: " + fresh,
                   P.muted);
        if (v.results) {
            tutorResults(g, v);
            return;
        }

        // The text, word-wrapped; each row leaves room under it for the
        // character being typed.
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), cols = std::max(1, a.w / cw), pitch = 104;
        std::vector<std::pair<size_t, size_t>> rows;
        for (size_t i = 0; i < t.size();) {
            size_t end = std::min(t.size(), i + cols);
            if (end < t.size()) {
                size_t sp = t.rfind(' ', end - 1);
                if (sp != std::string::npos && sp >= i) end = sp + 1;
            }
            rows.push_back({i, end});
            i = end;
        }
        int cur = 0;
        while (cur + 1 < (int)rows.size() && v.pos >= rows[cur].second) ++cur;
        // Up to four rows, fewer when the margins leave less room above the hint.
        const int maxRows = std::clamp((statusY() - 72 - (contentTop() + 66)) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = contentTop() + 66;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = mx() + (int)(k - rows[r].first) * cw;
                const std::string c(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, c, P.muted);
                } else if (k == v.pos) {
                    g.fill({x - 2, y - 4, cw + 4, f.lineH() + 8}, flash ? P.commands : P.surface);
                    g.fill({x - 2, y + f.lineH() + 4, cw + 4, 5}, flash ? P.commands : P.letters);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", flash ? P.dark : P.muted);
                    else g.draw(fb, x, y, c, flash ? P.dark : P.text);
                    // Under it: the character being cycled, or the wrong one.
                    const int uy = y + f.lineH() + 14;
                    if (v.input.tap->hasPending()) {
                        const Btn b = pendingButton(v.input);
                        g.fill({x - 2, uy, cw + 4, f.lineH()}, buttonColor(b, P));
                        g.draw(fb, x, uy, v.input.tap->pendingText(), P.dark);
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, c, P.text);
                }
            }
        }

        // Hint after a pause: the button, and the group with the character
        // to reach marked, so the number of presses shows.
        const int hy = statusY() - 72, s = 34;
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.mono, 24), &hb = g.font(P.bold, 24);
            int x = mx() + g.draw(hf, mx(), hy + (s - hf.lineH()) / 2, "next", P.muted) + 16;
            const Color bc = buttonColor(v.hintBtn, P);
            badge(g, x, hy, s, v.hintBtn, v.hintBtn == R ? P.muted : bc, P.dark, P.bold);
            x += s + 12;
            if (v.hintBtn == R) {
                g.draw(hf, x, hy + (s - hf.lineH()) / 2, "space", P.text);
            } else if (const auto* gr = groupFor(MultiTap::Mode::Letters, v.hintBtn)) {
                int presses = 0;
                for (int i = 0; gr->chars[i]; ++i) {
                    const bool target = gr->chars[i] == v.hintChar;
                    if (target) presses = i + 1;
                    const std::string c(1, gr->chars[i]);
                    if (target) g.fill({x, hy, s, s}, bc);
                    g.drawCentered(target ? hb : hf, x + s / 2, hy + (s - hf.lineH()) / 2, c,
                                   target ? P.dark : ink(bc, P));
                    x += s;
                }
                g.draw(hf, x + 12, hy + (s - hf.lineH()) / 2,
                       presses == 1 ? "1 press" : std::to_string(presses) + " presses", P.muted);
            }
        }
        // Lesson progress.
        const int w = Gfx::W - 2 * mx();
        g.fill({mx(), statusY() - 24, w, 4}, P.surface);
        if (!t.empty()) g.fill({mx(), statusY() - 24, (int)(w * (double)v.pos / t.size()), 4}, P.letters);

        status(g, v.input);
    }

    void home(Gfx& g, Rect a, const HomeView& v) override {
        sync();
        homeScene(g, {mx(), a.y, Gfx::W - 2 * mx(), statusY() - a.y}, v, P);
    }

    void fall(Gfx& g, Rect, const FallView& v) override {
        sync();
        Rect c = layout().content;
        if (!focus_) {  // a subtitle over the game
            g.draw(g.font(P.mono, 17), c.x, c.y, "type them before they land", P.muted);
            c.y += 46, c.h -= 46;
        }
        if (focus_) c.h = statusY() - 24 - c.y;  // over the (absent) hint line, as it always was
        fallScene(g, c, v, P);
        if (!v.game->over()) status(g, v.input);
    }

    void game(Gfx& g, Rect, const GameView& v) override {
        sync();
        Rect c = layout().content;
        if (!focus_) c.y += 16, c.h -= 16;
        else c.h = statusY() - 24 - c.y;
        gameScene(g, c, v, P);
        if (v.status && !v.over) status(g, v.input);
    }

    void files(Gfx& g, Rect, const FilesView& v) override {
        sync();
        FilesView w = v;
        if (toast_) w.status.clear();  // a toast from the shell takes this spot while it shows
        filesScene(g, layout().content, focus_ ? -1 : statusY(), w, P);
    }

    void help(Gfx& g, Rect, const HelpView& v) override {
        sync();
        helpScene(g, layout().content, focus_ ? -1 : statusY(), v, P);
    }

    void terminal(Gfx& g, Rect, const TermView& v) override {
        sync();
        termScene(g, typingArea(), v, P);
        status(g, v.input);
    }

    void chat(Gfx& g, Rect, const ChatView& v) override {
        sync();
        chatScene(g, typingArea(), v, P);
        status(g, v.input);
    }

    // The content of views typed into: in focus mode a little higher off
    // the timer, which shows the multi-tap commit under it.
    Rect typingArea() const {
        Rect c = layout().content;
        if (focus_) c.h -= 4;
        return c;
    }

    void tutorResults(Gfx& g, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 44), &f = g.font(P.mono, 30), &fb = g.font(P.bold, 30);
        int y = contentTop() + 76;
        g.draw(big, mx(), y, r.passed ? (v.practice.empty() ? "lesson passed" : "well done") : "not yet: aim for 95% accuracy",
               ink(r.passed ? P.letters : P.caps, P));
        y += 70;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            g.draw(f, mx(), y, "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.text);
            y += 50;
        } else if (r.passed && v.lastLesson && v.practice.empty()) {
            g.draw(f, mx(), y, "every letter learned", P.text);
            y += 50;
        }
        y += 20;
        char buf[96];
        auto row = [&](const char* label, const std::string& value) {
            g.draw(f, mx(), y, label, P.muted);
            g.draw(fb, mx() + 260, y, value, P.text);
            y += 52;
        };
        std::snprintf(buf, sizeof buf, "%.0f wpm", r.wpm);
        row("speed", buf);
        std::snprintf(buf, sizeof buf, "%.0f%%  (%d wrong)", r.accuracy * 100, r.errors);
        row("accuracy", buf);
        std::snprintf(buf, sizeof buf, "%.2f per letter  (fewest %.2f)", r.presses, r.minPresses);
        row("presses", buf);
        row("hints", std::to_string(r.hints));

        // Status line: what the buttons do here.
        Font& sf = g.font(P.mono, 20);
        int x = mx();
        const int y0 = statusY(), s = 30;
        auto hint = [&](Btn b, const std::string& what) {
            badge(g, x, y0, s, b, buttonColor(b, P), P.dark, P.bold);
            x += s + 8 + g.draw(sf, x + s + 8, y0 + (s - sf.lineH()) / 2, what, P.text) + 24;
        };
        // A suggests the next lesson after a pass, another try otherwise; B is
        // the other choice (only another try after the last lesson).
        const bool aNext = r.passed && !v.lastLesson;
        hint(confirmBtn(), aNext ? "next lesson" : "try again");
        if (!v.lastLesson) hint(backBtn(), aNext ? "try again" : "next lesson");
        hint(Plus, "menu");
    }

    // --- Radio ---------------------------------------------------------------

    void radio(Gfx& g, Rect a, const RadioView& v) override {
        sync();
        const int w = Gfx::W - 2 * mx();
        Font& small = g.font(P.mono, 18);
        int y = a.y + 6;
        g.draw(small, mx(), y, v.source, P.muted);
        y += 44;

        // Stations: the name, and under the highlighted one its description.
        // As many as fit above what's on (or the hints), scrolled to keep the
        // highlighted one in view.
        Font& name = g.font(P.bold, 32), &desc = g.font(P.mono, 20);
        const int bottom = v.playing >= 0 ? statusY() - 160 : statusY() - 16;
        const int first = firstStation(v.selected, (int)v.stations.size(), (bottom - y - 38) / 54);
        for (int i = first; i < (int)v.stations.size(); ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const int rowH = sel ? 92 : 54;
            if (y + rowH - 8 > bottom) break;
            if (sel) g.fill({mx() - 12, y - 8, w + 24, rowH - 8}, P.surface);
            if (on) g.fill({mx() - 12, y - 8, 6, rowH - 8}, P.letters);
            int x = mx() + 8;
            x += g.draw(name, x, y, v.stations[i].name, on ? ink(P.letters, P) : P.text);
            if (on && v.live) {
                for (int b = 0; b < 4; ++b) {
                    const int h = 6 + (int)(16 * levelBar(b));
                    g.fill({x + 16 + b * 9, y + 30 - h, 6, h}, P.letters);
                }
            }
            if (sel) g.draw(desc, mx() + 8, y + 44, fitWidth(desc, v.stations[i].description, w - 16), P.muted);
            y += rowH;
        }

        // What's on: the title on up to two lines.
        if (v.playing >= 0) {
            y = std::max(y + 8, statusY() - 140);
            g.draw(small, mx(), y, v.state.empty() ? "now playing" : v.state, v.live ? P.muted : P.caps);
            Font& np = g.font(P.bold, 28);
            const auto lines = fitLines(np, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, w, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(np, mx(), y + 30 + (int)i * 38, lines[i], P.text);
        }

        // Hints (none in focus mode).
        if (focus_) return;
        Font& sf = g.font(P.mono, 20);
        int x = mx();
        const int y0 = statusY(), s = 30;
        auto hint = [&](std::initializer_list<Btn> bs, const std::string& what) {
            for (Btn b : bs) {
                badge(g, x, y0, s, b, buttonColor(b, P), P.dark, P.bold);
                x += s + 4;
            }
            x += 4 + g.draw(sf, x + 4, y0 + (s - sf.lineH()) / 2, what, P.text) + 24;
        };
        hint({DUp, DDown}, "stations");
        hint({confirmBtn()}, v.selected == v.playing ? "stop" : "play");
        if (v.playing >= 0 && v.selected != v.playing) hint({backBtn()}, "stop");
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        sync();
        const Rect c = layout().content;  // all of it, so nothing the app drew shows
        g.fill({0, c.y, Gfx::W, statusY() - 16 - c.y}, P.bg);
        g.draw(g.font(P.mono, 21), mx(), contentTop() + 63, title, P.muted);
        int y = contentTop() + 116;
        // 72 px per item, tighter when that would run into the status line,
        // with the text shrinking to fit (38 px at most); 52 px at least,
        // the rest scrolling.
        const int avail = statusY() - 40 - y;
        const ListWindow win = listWindow((int)items.size(), sel, avail / 52);
        const int pitch = std::min(72, avail / std::max(1, win.count)), h = pitch - 8;
        const int size = std::clamp(h * 3 / 4, 18, 38);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
        int barW = 600;  // the highlight, wide enough for the longest item
        for (const auto& it : items) barW = std::max(barW, Gfx::measure(fb, it) + 42);
        barW = std::min(barW, Gfx::W - 2 * mx());
        const int top = y;
        for (int i = win.first; i < win.first + win.count; ++i) {
            bool on = i == sel;
            if (on) g.fill({mx(), y, barW, h}, P.letters);
            g.draw(on ? fb : f, mx() + 21, y + (h - f.lineH()) / 2, fitWidth(on ? fb : f, items[i], barW - 42), on ? P.dark : mix(P.text, P.muted, 0.3f));
            y += pitch;
        }
        listArrows(g, mx() + barW - 20, top, y - 8, win.above(), win.below((int)items.size()), P.muted);
        // Status line becomes the menu's hints.
        KeyHints hs = {{{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [b, what] : extra) hs.push_back({{b}, what});
        keyHints(g, hs, "menu");
    }

    // The launcher: under a heading as the menu's, its tiles as flat blocks.
    void launcher(Gfx& g, Rect, const LauncherView& v) override {
        sync();
        Rect in{};
        if (v.style != "dock") {
            g.draw(g.font(P.mono, 21), mx(), contentTop() + 63, v.title, P.muted);
            in = {mx(), contentTop() + 116, Gfx::W - 2 * mx(), statusY() - 40 - (contentTop() + 116)};
        }
        keyHints(g, launcherScene(g, in, v, P, launcherLook(P)), v.title);
    }

    // The status line as keys and what they do, with a tag at the right.
    void keyHints(Gfx& g, const KeyHints& hs, const std::string& what) {
        g.fill({0, statusY() - 16, Gfx::W, Gfx::H - statusY() + 16}, P.bg);
        Font& sf = g.font(P.mono, 20);
        int x = mx();
        const int y0 = statusY(), s = 30;
        for (const auto& [bs, label] : hs) {
            for (Btn b : bs) {
                badge(g, x, y0, s, b, buttonColor(b, P), P.dark, P.bold);
                x += s + 4;
            }
            x += 4 + g.draw(sf, x + 4, y0 + (s - sf.lineH()) / 2, label, P.text) + 24;
        }
        if (x - 24 > Gfx::W - mx() - 80) skins::layoutNote("flat: " + what + "'s hints run into its tag");
        tag(g, sf, Gfx::W - mx() - 70, y0, s, what, P.text, P.bg);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect a, const BrowserView& v) override {
        sync();
        // Focus mode on a page: no address, status or hints, just the page
        // (and the selected link's address under it). Prompts keep them all.
        if (focus_ && !v.input) {
            const int linkRow = v.links ? kLinkRowH : 0;  // the link row clear of the bar
            Rect page{mx(), focusTop(), a.w, timerY() - 20 - focusTop() - linkRow};
            pageView(g, page, v, P, pageLook());
            if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
            loadingBar(g, v);
            return;
        }
        // URL and response status under the top bar.
        Font& meta = g.font(P.mono, 17);
        const int metaY = contentTop();
        int sw = Gfx::measure(meta, v.status);
        if (!toast_)  // a toast from the shell takes this spot while it shows
            g.draw(meta, Gfx::W - mx() - sw, metaY, v.status, v.loading ? ink(P.caps, P) : P.muted);
        std::string url = v.url;
        const int maxUrl = std::max(10, (a.w - sw - 40) / std::max(1, meta.cellW()));
        if ((int)utf8::length(url) > maxUrl) url = "\xE2\x80\xA6" + url.substr(utf8::offset(url, utf8::length(url) - maxUrl + 1));
        g.draw(meta, mx(), metaY, url, P.muted);

        Rect page{mx(), contentTop() + 36, a.w, statusY() - 24 - (contentTop() + 36)};
        if (v.input) {
            prompt(g, page, v);
            inputStatus(g, v);
        } else {
            // The selected link's address on a row of its own above the
            // hints, as a desktop browser shows it on hover. The row is kept
            // even with no link selected so the page doesn't jump (not for a
            // file's preview, which has no links).
            if (v.links) page.h -= kLinkRowH;
            pageView(g, page, v, P, pageLook());
            if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
            pageStatus(g, v);
        }
    }

private:
    static constexpr int kLinkRowH = 30;

    // "→ address": too long an address loses its middle to "…", keeping the
    // host and the end of the path. Web links say they open as a QR code.
    void linkLine(Gfx& g, Rect r, const std::string& url) {
        Font& f = g.font(P.mono, 17);
        const int cw = std::max(1, f.cellW());
        const bool web = isWeb(url);
        const std::string note = web ? "  \xE2\x86\x97 QR code" : "";
        g.printWide(f, r.x, r.y, "\xE2\x86\x92", P.letters);
        const int x = r.x + 2 * cw;
        const int cols = std::max(12, (r.w - 2 * cw) / cw - (int)utf8::length(note));
        const std::string shown = shortUrl(url, cols);
        g.draw(f, x, r.y, shown, P.muted);
        if (web) g.draw(f, x + (int)utf8::length(shown) * cw, r.y, note, ink(P.caps, P));
    }

    // The shared page view dressed in this skin's style: the selected link on
    // the surface with an accent bar at its left, a thin scrollbar.
    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) {
            g.fill(r, P.surface);
            g.fill({r.x, r.y, 4, r.h}, P.letters);
        };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            g.fill(track, P.surface);
            g.fill(thumb, P.muted);
        };
        l.h1 = ink(P.letters, P), l.h2 = P.text, l.h3 = P.chr[0], l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.35f), l.quote = P.muted, l.quoteBar = P.raised, l.bullet = ink(P.letters, P);
        l.link = ink(buttonColor(West, P), P), l.linkSel = P.text, l.marker = P.muted, l.markerSel = P.letters;
        return l;
    }

    void pageStatus(Gfx& g, const BrowserView& v) {
        const int y = statusY(), s = 30;
        Font& f = g.font(P.mono, 20);
        int x = mx();
        for (const auto& [bs, what] : v.hints) {
            for (Btn b : bs) {
                const bool held = v.held & b;
                badge(g, x, y, s, b, held ? P.text : buttonColor(b, P), held ? P.bg : P.dark, P.bold);
                x += s + 4;
            }
            x += 6 + g.draw(f, x + 6, y + (s - f.lineH()) / 2, what, P.text) + 22;
        }
        Font& tf = g.font(P.bold, 18);
        tag(g, tf, Gfx::W - mx() - Gfx::measure(tf, "+ menu") - 21, y, s, "+ menu", P.surface, P.muted);
        loadingBar(g, v);
    }

    // A sweeping bar while waiting for the server.
    void loadingBar(Gfx& g, const BrowserView& v) {
        g.fill({mx(), timerY(), Gfx::W - 2 * mx(), 4}, P.surface);
        if (v.loading) {
            const int w = (Gfx::W - 2 * mx()) / 4;
            const int x0 = mx() + (int)((SDL_GetTicks() % 1400) / 1400.0f * (Gfx::W - 2 * mx() - w));
            g.fill({x0, timerY(), w, 4}, P.letters);
        }
    }

    void prompt(Gfx& g, Rect r, const BrowserView& v) {
        Font& pf = g.font(P.mono, 24);
        int y = r.y;
        for (const std::string& line : wrapCells(v.prompt, std::max(10, r.w / pf.cellW()))) {
            g.printWide(pf, r.x, y, line, P.text);
            y += pf.lineH() + 4;
        }
        y += 16;
        // The field, drawn like the editor's document (masked if sensitive).
        Font& f = g.font(P.mono, 34);
        const int lh = f.lineH() + 10;
        // A multi-line field takes up to six rows, leaving room for the hint.
        const int rows = v.multiline ? std::clamp((statusY() - 60 - y) / lh, 1, 6) : 1;
        g.fill({r.x - 12, y - 6, r.w + 24, rows * lh + 12}, P.surface);
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        fam::document(g, {r.x, y, r.w, rows * lh}, field, P, {&f, lh, 6}, fieldTop_);
        y += rows * lh + 28;
        Font& hf = g.font(P.mono, 18);
        const std::string zr = std::string(btnLabel(ZR)) + " + ";
        std::string hint = "+  send      " + zr + "+  cancel";
        if (v.multiline) hint += std::string("      ") + zr + btnLabel(confirmBtn()) + "  new line";
        g.draw(hf, r.x, y, hint, P.muted);
        if (v.requestBytes >= 0) {  // the request's size against the protocol limit
            const std::string n = std::to_string(v.requestBytes) + " / " + std::to_string(v.maxRequestBytes) + " bytes";
            g.draw(hf, r.x + r.w - Gfx::measure(hf, n), y, n,
                   v.requestBytes > v.maxRequestBytes ? P.commands : P.muted);
        }
    }

    void inputStatus(Gfx& g, const BrowserView& v) {
        const int y = statusY(), s = 30;
        Font& f = g.font(P.mono, 20);
        const EditorView& e = v.field;
        if (focus_ && !(e.held & (ZL | ZR))) return timerBar(g, e);
        if (e.tap->hasPending()) {
            Btn b = pendingButton(e);
            badge(g, mx(), y - 4, 38, b, buttonColor(b, P), P.dark, P.bold);
            cycle(g, mx() + 38 + 12, y - 4, 38, e, P);
        } else {
            groupsLine(g, mx(), y, s, f, e, P);
        }
        modeTags(g, Gfx::W - mx(), y, s, g.font(P.bold, 18), e, P);
        g.fill({mx(), statusY() + 44, Gfx::W - 2 * mx(), 4}, P.surface);
        if (float t = timerLeft(e); t > 0)
            g.fill({mx(), statusY() + 44, (int)((Gfx::W - 2 * mx()) * t), 4}, buttonColor(pendingButton(e), P));
    }

    // In focus mode only the commit timer, unless ZL or ZR is held (their
    // commands and symbols are worth a look).
    void status(Gfx& g, const EditorView& v) {
        if (focus_ && !(v.held & (ZL | ZR))) return timerBar(g, v);
        const int y = statusY(), s = 30;
        Font& f = g.font(P.mono, 20);
        if (v.tap->hasPending()) {
            Btn b = pendingButton(v);
            badge(g, mx(), y - 4, 38, b, buttonColor(b, P), P.dark, P.bold);
            cycle(g, mx() + 38 + 12, y - 4, 38, v, P);
        } else {
            groupsLine(g, mx(), y, s, f, v, P);
        }
        modeTags(g, Gfx::W - mx(), y, s, g.font(P.bold, 18), v, P);

        timerBar(g, v);
    }

    // The commit timer: how long the previewed character waits.
    void timerBar(Gfx& g, const EditorView& v) {
        g.fill({mx(), timerY(), Gfx::W - 2 * mx(), 4}, P.surface);
        if (float t = timerLeft(v); t > 0)
            g.fill({mx(), timerY(), (int)((Gfx::W - 2 * mx()) * t), 4}, buttonColor(pendingButton(v), P));
    }

    // The current theme's colours with the current font filled in.
    void sync() { P = palette(); }

    // The battery left of the clock, right-aligned at `right` and centred on
    // `cy`: the charge in percent and a small battery.
    void battery(Gfx& g, int right, int cy, int pct, bool charging) {
        const int bw = 34, bh = 16, x = right - bw - 4;  // body, then the nub
        const Color c = batteryColor(P, pct, charging, P.text);
        batteryIcon(g, {x, cy - bh / 2, bw, bh}, pct, P.muted, c);
        Font& f = g.font(P.mono, 20);
        const std::string label = std::to_string(pct) + "%";
        g.draw(f, x - 8 - Gfx::measure(f, label), cy - f.lineH() / 2, label, charging || pct <= 15 ? ink(c, P) : P.muted);
    }

    Palette P = themes::sunset;
    int top_ = 0;         // first visible document row
    int fieldTop_ = 0;    // first visible row of a multi-line input field
    bool toast_ = false;  // a shell toast is showing in the top-right corner
    std::string toastText_;
    bool focus_ = false;  // focus mode, from the shell view of this frame
};

}  // namespace

Skin* makeFlat() { return new Flat; }
