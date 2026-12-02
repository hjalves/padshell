// The layout: a slim top bar (brand, counts, clock), a large document with
// characters coloured by kind, and a status line of flat button badges with
// their groups, the pending character's cycle, mode tags and a commit timer;
// plus the Gemini page view.
//
// It is the only layout. The colour theme, the font and the background are
// chosen independently (app menu > settings, saved in settings.ini); the
// tables and the settings live at the bottom of this file.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../image.h"
#include "../qr.h"
#include "../utf8.h"
#include "family.h"

namespace {
using namespace fam;

// Margins, both settings. The top margin places the top bar's text row; the
// badges row sits as far up from the bottom, so the two move together.
constexpr int kSideMargins[] = {8, 16, 24, 32, 48, 64, 96, 128};  // wider and the status line runs out of room
constexpr int kTopMargins[] = {10, 18, 26, 42, 58, 74, 90};
int g_sideMargin = 64, g_topMargin = 42;  // defaults: just inside a TV's safe area

int mx() { return g_sideMargin; }                        // side margin
int topY() { return g_topMargin; }                       // top bar text row
int statusY() { return 640 - (g_topMargin - 42); }       // badges row; timer below it
int focusTop() { return g_topMargin - 2; }               // where content starts in focus mode, with no top bar
int timerY() { return statusY() + 44; }                  // commit timer and loading bar, the bottom of the content

struct Theme { const char* name; const Palette& palette; };
const Theme kThemes[] = {
    {"sunset", themes::sunset}, {"dusk", themes::dusk},         {"lava", themes::lava},
    {"gold", themes::gold},     {"tropic", themes::tropic},     {"rose", themes::rose},
    {"ruby", themes::ruby},     {"emerald", themes::emerald},
    {"ember", themes::ember},   {"midnight", themes::midnight}, {"moon", themes::moon},     {"ocean", themes::ocean},
    {"carbon", themes::carbon}, {"neon", themes::neon},         {"cyber", themes::cyber},
    {"vapor", themes::vapor},   {"ice", themes::ice},           {"night", themes::night},
    {"space", themes::space},   {"day", themes::day},
};
struct FontPair { const char* id; const char* name; const char* regular; const char* bold; };
const FontPair kFonts[] = {
    {"space-mono", "Space Mono", "SpaceMono-Regular.ttf", "SpaceMono-Bold.ttf"},
    {"jetbrains-mono", "JetBrains Mono", "JetBrainsMono-Regular.ttf", "JetBrainsMono-Bold.ttf"},
    {"ibm-plex-mono", "IBM Plex Mono", "IBMPlexMono-Regular.ttf", "IBMPlexMono-Bold.ttf"},
    {"fira-mono", "Fira Mono", "FiraMono-Regular.ttf", "FiraMono-Bold.ttf"},
    {"dejavu-sans-mono", "DejaVu Sans Mono", "DejaVuSansMono.ttf", "DejaVuSansMono-Bold.ttf"},
    {"courier-prime", "Courier Prime", "CourierPrime-Regular.ttf", "CourierPrime-Bold.ttf"},
};
constexpr int kThemeCount = sizeof kThemes / sizeof *kThemes;
constexpr int kFontCount = sizeof kFonts / sizeof *kFonts;

// Current choices (defaults: sunset, Space Mono) and where they are saved.
int g_theme = 0, g_font = 0;
// Moving background behind any theme.
enum class Background { None, Starfield, Nebula, Constellations, Fireflies, Meteors, Snow, Tunnel, Aurora, Orbits, Ripples, Grid };
constexpr const char* kBackgroundIds[] = {"none",  "starfield", "nebula", "constellations", "fireflies", "meteors",
                                          "snow",  "tunnel",    "aurora", "orbits",         "ripples",   "grid"};
constexpr int kBackgroundCount = 12;
Background g_background = Background::None;
std::string g_settingsPath;

class Layout : public Skin {
public:
    const char* name() const override { return "layout"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        sync();
        g.clear(P.bg);
        switch (g_background) {
            case Background::None: break;
            case Background::Starfield: starfield(g, P.light); break;
            case Background::Nebula: nebula(g, P); break;
            case Background::Constellations: constellations(g, P); break;
            case Background::Fireflies: fireflies(g, P); break;
            case Background::Meteors: meteors(g, P); break;
            case Background::Snow: snow(g, P); break;
            case Background::Tunnel: tunnel(g, P); break;
            case Background::Aurora: aurora(g, P); break;
            case Background::Orbits: orbits(g, P); break;
            case Background::Ripples: ripples(g, P, v.pad); break;
            case Background::Grid: grid(g, P); break;
        }
        focus_ = v.focus;
        toast_ = !v.toast.empty();
        if (focus_) {
            // No top bar; a toast floats at the top right over the content.
            if (toast_) {
                Font& t = g.font(P.mono, 17);
                const int w = Gfx::measure(t, v.toast);
                g.fill({Gfx::W - mx() - w - 16, 8, w + 32, t.lineH() + 12}, P.surface);
                g.draw(t, Gfx::W - mx() - w, 14, v.toast, ink(P.caps, P));
            }
            return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};
        }
        Font& brand = g.font(P.bold, 30);
        int x = mx() + g.draw(brand, mx(), topY(), "padshell", ink(P.letters, P));
        g.draw(g.font(P.mono, 30), x + 16, topY(), v.heading, P.muted);
        Font& clock = g.font(P.mono, 30);
        const int clockX = Gfx::W - mx() - Gfx::measure(clock, v.clock);
        g.draw(clock, clockX, topY(), v.clock, P.text);
        if (v.battery >= 0) battery(g, clockX - 28, topY() + clock.lineH() / 2, v.battery, v.charging);
        if (toast_) {
            Font& t = g.font(P.mono, 15);
            g.draw(t, Gfx::W - mx() - Gfx::measure(t, v.toast), topY() + 44, v.toast, ink(P.caps, P));
        }
        return {mx(), topY() + 44, Gfx::W - 2 * mx(), Gfx::H - (topY() + 44)};
    }

    void editor(Gfx& g, Rect a, const EditorView& v) override {
        sync();
        Font& f = g.font(P.mono, 38);
        if (focus_) {
            // Focus mode: three more lines of text and only the commit timer
            // below; the hints come back while ZL or ZR is held.
            const int rows = std::max(3, (timerY() - 40 - focusTop()) / 54);
            document(g, {mx(), focusTop(), a.w, rows * 54}, v, P, {&f, 54, 6}, top_);
            if (v.held & (ZL | ZR)) status(g, v);
            else timerBar(g, v);
            return;
        }
        Font& meta = g.font(P.mono, 17);
        g.draw(meta, mx(), topY() + 44,
               "ln " + std::to_string(v.cursorLine + 1) + ", col " + std::to_string(v.cursorCol + 1) +
                   " \xC2\xB7 " + std::to_string(v.lineCount()) + (v.lineCount() == 1 ? " line" : " lines") +
                   " \xC2\xB7 " + std::to_string(v.chars()) + " chars" + (v.modified ? " \xC2\xB7 unsaved" : ""),
               P.muted);

        const int rows = std::max(3, (statusY() - 30 - (topY() + 97)) / 54);  // 8 at the default margins
        document(g, {mx(), topY() + 97, a.w, rows * 54}, v, P, {&f, 54, 6}, top_);

        status(g, v);
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect a, const TutorView& v) override {
        sync();
        std::string fresh;
        for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
        if (!focus_)
            g.draw(g.font(P.mono, 17), mx(), topY() + 44,
               "lesson " + std::to_string(v.lesson) + " of " + std::to_string(v.lessons) + " \xC2\xB7 " + v.layout +
                   " letters \xC2\xB7 new: " + fresh,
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
        const int maxRows = std::clamp((statusY() - 72 - (topY() + 110)) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = topY() + 110;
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

    void tutorResults(Gfx& g, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 44), &f = g.font(P.mono, 30), &fb = g.font(P.bold, 30);
        int y = topY() + 120;
        g.draw(big, mx(), y, r.passed ? "lesson passed" : "not yet: aim for 95% accuracy",
               ink(r.passed ? P.letters : P.caps, P));
        y += 70;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            g.draw(f, mx(), y, "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.text);
            y += 50;
        } else if (r.passed && v.lastLesson) {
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
        hint(Plus, "lessons");
    }

    // The battery left of the clock, right-aligned at `right` and centred on
    // `cy`: the charge in percent and a small battery, filled in green while
    // charging and in red when low.
    void battery(Gfx& g, int right, int cy, int pct, bool charging) {
        const int bw = 34, bh = 16, x = right - bw - 4;  // body, then the nub
        const int y = cy - bh / 2;
        const Color c = charging ? P.symbols : pct <= 15 ? P.commands : P.text;
        g.fill({x, y, bw, 2}, P.muted);
        g.fill({x, y + bh - 2, bw, 2}, P.muted);
        g.fill({x, y, 2, bh}, P.muted);
        g.fill({x + bw - 2, y, 2, bh}, P.muted);
        g.fill({x + bw, y + 4, 4, bh - 8}, P.muted);
        g.fill({x + 4, y + 4, std::max(1, (bw - 8) * std::clamp(pct, 0, 100) / 100), bh - 8}, c);
        Font& f = g.font(P.mono, 20);
        const std::string label = std::to_string(pct) + "%";
        g.draw(f, x - 8 - Gfx::measure(f, label), cy - f.lineH() / 2, label, charging || pct <= 15 ? ink(c, P) : P.muted);
    }

    // --- Radio ---------------------------------------------------------------

    // Cuts `s` to fit `w` pixels, ending in an ellipsis.
    static std::string fitWidth(Font& f, const std::string& s, int w) {
        if (Gfx::measure(f, s) <= w) return s;
        std::string t = s;
        while (!t.empty() && Gfx::measure(f, t + "\xE2\x80\xA6") > w) {
            t.pop_back();
            while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80) t.pop_back();  // whole codepoints
        }
        return t + "\xE2\x80\xA6";
    }

    void radio(Gfx& g, Rect a, const RadioView& v) override {
        sync();
        const int w = Gfx::W - 2 * mx();
        Font& small = g.font(P.mono, 18);
        int y = a.y + 6;
        g.draw(small, mx(), y, v.source, P.muted);
        y += 44;

        // Stations: the name, and under the highlighted one its description.
        Font& name = g.font(P.bold, 32), &desc = g.font(P.mono, 20);
        const uint32_t t = SDL_GetTicks();
        for (int i = 0; i < (int)v.stations.size(); ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const int rowH = sel ? 92 : 54;
            if (sel) g.fill({mx() - 12, y - 8, w + 24, rowH - 8}, P.surface);
            if (on) g.fill({mx() - 12, y - 8, 6, rowH - 8}, P.letters);
            int x = mx() + 8;
            x += g.draw(name, x, y, v.stations[i].name, on ? ink(P.letters, P) : P.text);
            if (on && v.live) {  // a small level meter, just for life
                for (int b = 0; b < 4; ++b) {
                    const float ph = (float)t / (170.f + 37.f * b) + b * 1.7f;
                    const int h = 6 + (int)(16 * (0.5f + 0.5f * std::sin(ph)));
                    g.fill({x + 16 + b * 9, y + 30 - h, 6, h}, P.letters);
                }
            }
            if (sel) g.draw(desc, mx() + 8, y + 44, fitWidth(desc, v.stations[i].description, w - 16), P.muted);
            y += rowH;
        }

        // What's on.
        if (v.playing >= 0) {
            y = std::max(y + 8, statusY() - 140);
            g.draw(small, mx(), y, v.state.empty() ? "now playing" : v.state, v.live ? P.muted : P.caps);
            // The title on up to two lines, broken at spaces.
            Font& np = g.font(P.bold, 28);
            std::string rest = v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying;
            for (int line = 0; line < 2 && !rest.empty(); ++line) {
                std::string out = rest;
                if (line == 0 && Gfx::measure(np, rest) > w) {
                    size_t cut = rest.size();
                    while ((cut = rest.rfind(' ', cut - 1)) != std::string::npos && cut > 0)
                        if (Gfx::measure(np, rest.substr(0, cut)) <= w) break;
                    if (cut != std::string::npos && cut > 0) out = rest.substr(0, cut);
                }
                rest = out.size() < rest.size() ? rest.substr(out.size() + 1) : "";
                g.draw(np, mx(), y + 30 + line * 38, fitWidth(np, out, w), P.text);
            }
        }

        // Hints.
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
        g.fill({0, topY() + 80, Gfx::W, statusY() - 16 - (topY() + 80)}, P.bg);
        g.draw(g.font(P.mono, 21), mx(), topY() + 107, title, P.muted);
        int y = topY() + 160;
        // 72 px per item, tighter when that would run into the status line,
        // with the text shrinking to fit (38 px at most).
        const int n = std::max(1, (int)items.size());
        const int pitch = std::min(72, (statusY() - 16 - y) / n), h = pitch - 8;
        const int size = std::clamp(h * 3 / 4, 18, 38);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
        int barW = 600;  // the highlight, wide enough for the longest item
        for (const auto& it : items) barW = std::max(barW, Gfx::measure(fb, it) + 42);
        for (int i = 0; i < (int)items.size(); ++i) {
            bool on = i == sel;
            if (on) g.fill({mx(), y, barW, h}, P.letters);
            g.draw(on ? fb : f, mx() + 21, y + (h - f.lineH()) / 2, items[i], on ? P.dark : mix(P.text, P.muted, 0.3f));
            y += pitch;
        }
        // Status line becomes the menu's hints.
        g.fill({0, statusY() - 16, Gfx::W, Gfx::H - statusY() + 16}, P.bg);
        Font& sf = g.font(P.mono, 20);
        int x = mx(), y0 = statusY(), s = 30;
        auto hint = [&](std::initializer_list<Btn> bs, const std::string& what) {
            for (Btn b : bs) {
                badge(g, x, y0, s, b, buttonColor(b, P), P.dark, P.bold);
                x += s + 4;
            }
            x += 4 + g.draw(sf, x + 4, y0 + (s - sf.lineH()) / 2, what, P.text) + 24;
        };
        hint({DUp, DDown}, "navigate");
        hint({confirmBtn()}, "select");
        hint({backBtn()}, "cancel");
        for (const auto& [b, what] : extra) hint({b}, what);
        tag(g, sf, Gfx::W - mx() - 70, y0, s, "menu", P.text, P.bg);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect a, const BrowserView& v) override {
        sync();
        // Focus mode on a page: no address, status or hints, just the page
        // (and the selected link's address under it). Prompts keep them all.
        if (focus_ && !v.input) {
            Rect page{mx(), focusTop(), a.w, timerY() - 20 - focusTop() - kLinkRowH};  // the link row clear of the bar
            pageView(g, page, v);
            if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
            loadingBar(g, v);
            return;
        }
        // URL and response status under the top bar.
        Font& meta = g.font(P.mono, 17);
        const int metaY = topY() + 44;
        int sw = Gfx::measure(meta, v.status);
        if (!toast_)  // a toast from the shell takes this spot while it shows
            g.draw(meta, Gfx::W - mx() - sw, metaY, v.status, v.loading ? ink(P.caps, P) : P.muted);
        std::string url = v.url;
        const int maxUrl = std::max(10, (a.w - sw - 40) / std::max(1, meta.cellW()));
        if ((int)utf8::length(url) > maxUrl) url = "\xE2\x80\xA6" + url.substr(utf8::offset(url, utf8::length(url) - maxUrl + 1));
        g.draw(meta, mx(), metaY, url, P.muted);

        Rect page{mx(), topY() + 80, a.w, statusY() - 24 - (topY() + 80)};
        if (v.input) {
            prompt(g, page, v);
            inputStatus(g, v);
        } else {
            // The selected link's address on a row of its own above the
            // hints, as a desktop browser shows it on hover. The row is kept
            // even with no link selected so the page doesn't jump.
            page.h -= kLinkRowH;
            pageView(g, page, v);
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
        const bool web = url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0;
        const std::string note = web ? "  \xE2\x86\x97 QR code" : "";
        g.printWide(f, r.x, r.y, "\xE2\x86\x92", P.letters);
        const int x = r.x + 2 * cw;
        const int cols = std::max(12, (r.w - 2 * cw) / cw - (int)utf8::length(note));
        std::string shown = url;
        const int len = (int)utf8::length(url);
        if (len > cols) {
            const int head = (cols - 1) * 2 / 5, tail = cols - 1 - head;
            shown = url.substr(0, utf8::offset(url, head)) + "\xE2\x80\xA6" + url.substr(utf8::offset(url, len - tail));
        }
        g.draw(f, x, r.y, shown, P.muted);
        if (web) g.draw(f, x + (int)utf8::length(shown) * cw, r.y, note, ink(P.caps, P));
    }

    // A QR code at the right of the page area, as big as fits (up to 12 px a
    // module), with the light quiet zone of four modules that scanners need.
    // Dark modules on light whatever the theme, since many phones don't read
    // inverted codes. Returns the width taken, gap included; 0 if it would
    // be too small to scan.
    int qrView(Gfx& g, Rect r, const qr::Code& code) {
        const int span = code.size + 8;
        const int px = std::min(12, std::min(r.h, r.w / 2) / span);
        if (px < 2) return 0;
        const int side = span * px, x0 = r.x + r.w - side, y0 = r.y;
        const Color light = P.light ? P.bg : P.text, dark = P.light ? P.text : P.bg;
        g.fill({x0, y0, side, side}, light);
        for (int y = 0; y < code.size; ++y)
            for (int x = 0; x < code.size;) {
                if (!code.dark(x, y)) {
                    ++x;
                    continue;
                }
                int run = x;
                while (run < code.size && code.dark(run, y)) ++run;  // one rect per run of dark modules
                g.fill({x0 + (4 + x) * px, y0 + (4 + y) * px, (run - x) * px, px}, dark);
                x = run;
            }
        return side + 32;
    }

    // An image page: the picture fitted to the page area and centred,
    // enlarged at most twice (small images stay crisp enough).
    void imageView(Gfx& g, Rect r, const Image& im, BrowserLayout* layout) {
        if (layout) *layout = BrowserLayout{};  // nothing to scroll or select
        const SDL_Surface* s = im.surface;
        const double k = std::min({(double)r.w / s->w, (double)r.h / s->h, 2.0 * im.srcW / s->w});
        const int w = std::max(1, (int)(s->w * k)), h = std::max(1, (int)(s->h * k));
        const Rect dst{r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
        g.fill({dst.x - 2, dst.y - 2, w + 4, h + 4}, P.surface);  // edge for images matching the background
        g.image(dst, im.surface, im.id);
    }

    struct PageRow {
        int line;
        int link;  // link index or -1
        gem::Line::Kind kind;
        bool first;
        std::string text;
        size_t offset = 0;  // where `text` starts in the line's text (for ANSI spans)
    };

    // Splits text into rows of at most `cols` cells, breaking at spaces when
    // possible. Emoji count as two cells. Returns each row's (offset, length).
    static std::vector<std::pair<size_t, size_t>> wrapRanges(const std::string& s, int cols) {
        std::vector<std::pair<size_t, size_t>> out;
        if (s.empty()) return {{0, 0}};
        size_t start = 0;
        while (start < s.size()) {
            int cells = 0;
            size_t i = start, lastSpace = std::string::npos;
            while (i < s.size()) {
                int w = utf8::width(utf8::decode(s, i));
                if (cells + w > cols) break;
                if (s[i] == ' ') lastSpace = i;
                cells += w;
                i = utf8::next(s, i);
            }
            if (i >= s.size()) {
                out.push_back({start, s.size() - start});
                break;
            }
            size_t cut = (lastSpace != std::string::npos && lastSpace > start) ? lastSpace : i;
            if (cut == start) cut = utf8::next(s, start);  // a character wider than the row
            out.push_back({start, cut - start});
            start = cut;
            while (start < s.size() && s[start] == ' ') ++start;
        }
        return out;
    }

    static std::vector<std::string> wrapCells(const std::string& s, int cols) {
        std::vector<std::string> out;
        for (auto [o, n] : wrapRanges(s, cols)) out.push_back(s.substr(o, n));
        return out;
    }

    // Draws a row of a line with ANSI colours: segments between span starts
    // in their colours, backgrounds filling their cells. `def` is the line's
    // usual colour, used where no colour is set.
    void styledRow(Gfx& g, Font& f, Font& fb, int x, int y, int ty, int lh, const PageRow& row,
                   const std::vector<gem::AnsiSpan>& spans, Color def) {
        // Text colours are darkened on light themes (as elsewhere); backgrounds are not.
        auto colour = [&](uint32_t c, bool bold, bool text) {
            if (bold && c < 8) c += 8;  // bold brightens the basic colours, as terminals do
            const uint32_t rgb = gem::ansiRgb(c);
            const Color col{(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb};
            return text ? ink(col, P) : col;
        };
        const std::string& t = row.text;
        int cells = 0;
        for (size_t pos = 0; pos < t.size();) {
            const size_t at = row.offset + pos;
            gem::AnsiStyle st;
            size_t end = t.size();
            for (const gem::AnsiSpan& s : spans) {
                if (s.start <= at) st = s.style;
                else {
                    end = std::min(end, s.start - row.offset);
                    break;
                }
            }
            const std::string_view seg = std::string_view(t).substr(pos, end - pos);
            int segCells = 0;
            for (size_t k = 0; k < seg.size(); k = utf8::next(seg, k)) segCells += utf8::width(utf8::decode(seg, k));
            const bool hasFg = st.fg != gem::AnsiStyle::kDefault, hasBg = st.bg != gem::AnsiStyle::kDefault;
            Color fg = hasFg ? colour(st.fg, st.bold, !st.reverse) : def;
            Color bg = hasBg ? colour(st.bg, false, st.reverse) : P.bg;
            if (st.reverse) std::swap(fg, bg);
            if (hasBg || st.reverse) g.fill({x + cells * f.cellW(), y, segCells * f.cellW(), lh}, bg);
            g.printWide(st.bold ? fb : f, x + cells * f.cellW(), ty, seg, fg);
            cells += segCells;
            pos = end;
        }
    }

    static std::string clipCells(const std::string& s, int cols) {
        int cells = 0;
        size_t i = 0;
        while (i < s.size()) {
            int w = utf8::width(utf8::decode(s, i));
            if (cells + w > cols) break;
            cells += w;
            i = utf8::next(s, i);
        }
        return s.substr(0, i);
    }

    static bool external(const std::string& url) {
        size_t colon = url.find(':');
        if (colon == std::string::npos || url.find('/') < colon) return false;  // relative
        std::string scheme = url.substr(0, colon);
        return scheme != "gemini" && scheme != "about";
    }

    void pageView(Gfx& g, Rect r, const BrowserView& v) {
        if (v.image) {
            imageView(g, r, *v.image, v.layout);
            return;
        }
        if (v.qr) r.w -= qrView(g, r, *v.qr);
        Font& f = g.font(P.mono, 24);
        Font& fb = g.font(P.bold, 24);
        const int lh = f.lineH() + 6;
        const int cols = std::max(10, (r.w - 16) / f.cellW());
        const int visible = std::max(1, r.h / lh);

        // Lay out the page into rows.
        std::vector<PageRow> rows;
        int link = 0;
        for (int i = 0; v.lines && i < (int)v.lines->size(); ++i) {
            const gem::Line& l = (*v.lines)[i];
            using K = gem::Line::Kind;
            if (l.kind == K::Pre) {
                rows.push_back({i, -1, l.kind, true, clipCells(l.text, cols)});
                continue;
            }
            const int indent = (l.kind == K::Link || l.kind == K::Item || l.kind == K::Quote) ? 2 : 0;
            std::string text = l.text;
            if (l.kind == K::Link && external(l.url)) text += "  \xE2\x86\x97 " + l.url.substr(0, l.url.find(':'));
            const auto parts = wrapRanges(text, cols - indent);
            for (size_t k = 0; k < parts.size(); ++k)
                rows.push_back({i, l.kind == K::Link ? link : -1, l.kind, k == 0,
                                text.substr(parts[k].first, parts[k].second), parts[k].first});
            if (l.kind == K::Link) ++link;
        }
        if (v.layout) {
            v.layout->rows = (int)rows.size();
            v.layout->visible = visible;
            v.layout->links.assign(link, {-1, -1});
            for (int k = 0; k < (int)rows.size(); ++k)
                if (rows[k].link >= 0) {
                    auto& lr = v.layout->links[rows[k].link];
                    if (lr.first < 0) lr.first = k;
                    lr.second = k;
                }
        }

        // Draw the visible rows, with a sub-row offset for smooth scrolling.
        const int top = (int)v.scroll;
        const int offset = (int)((v.scroll - top) * lh);
        SDL_Rect clip{r.x - 16, r.y, r.w + 32, r.h};
        SDL_RenderSetClipRect(g.sdl(), &clip);
        const Color linkColour = ink(buttonColor(West, P), P);
        for (int k = top; k < (int)rows.size() && k <= top + visible; ++k) {
            const PageRow& row = rows[k];
            const int y = r.y + (k - top) * lh - offset;
            const int ty = y + (lh - f.lineH()) / 2;
            int x = r.x;
            using K = gem::Line::Kind;
            const bool sel = row.link >= 0 && row.link == v.selected;
            if (sel) {
                g.fill({r.x - 12, y, r.w + 12, lh}, P.surface);
                g.fill({r.x - 12, y, 4, lh}, P.letters);
            }
            // ANSI colours in text, list items, quotes and preformatted lines.
            const auto& spans = (*v.lines)[row.line].spans;
            auto body = [&](int bx, Color def) {
                if (spans.empty()) g.printWide(f, bx, ty, row.text, def);
                else styledRow(g, f, fb, bx, y, ty, lh, row, spans, def);
            };
            switch (row.kind) {
                case K::H1: g.printWide(fb, x, ty, row.text, ink(P.letters, P)); break;
                case K::H2: g.printWide(fb, x, ty, row.text, P.text); break;
                case K::H3: g.printWide(fb, x, ty, row.text, P.chr[0]); break;
                case K::Pre: body(x, mix(P.text, P.muted, 0.35f)); break;
                case K::Quote:
                    g.fill({x + f.cellW() / 2 - 1, y, 3, lh}, P.raised);
                    body(x + 2 * f.cellW(), P.muted);
                    break;
                case K::Item:
                    if (row.first) g.printWide(f, x, ty, "\xE2\x80\xA2", ink(P.letters, P));
                    body(x + 2 * f.cellW(), P.text);
                    break;
                case K::Link:
                    if (row.first) g.printWide(f, x, ty, "\xE2\x86\x92", sel ? P.letters : P.muted);
                    g.printWide(sel ? fb : f, x + 2 * f.cellW(), ty, row.text, sel ? P.text : linkColour);
                    break;
                default: body(x, P.text); break;
            }
        }
        SDL_RenderSetClipRect(g.sdl(), nullptr);

        // Scrollbar.
        if ((int)rows.size() > visible) {
            const int trackX = r.x + r.w + 8, h = r.h;
            g.fill({trackX, r.y, 3, h}, P.surface);
            int thumbH = std::max(24, h * visible / (int)rows.size());
            int thumbY = r.y + (int)((h - thumbH) * (v.scroll / std::max(1, (int)rows.size() - visible)));
            g.fill({trackX, thumbY, 3, thumbH}, P.muted);
        }
        if (v.loading && (!v.lines || v.lines->empty()))
            g.draw(g.font(P.mono, 24), r.x, r.y, "loading\xE2\x80\xA6", P.muted);
    }

    void pageStatus(Gfx& g, const BrowserView& v) {
        const int y = statusY(), s = 30;
        Font& f = g.font(P.mono, 20);
        int x = mx();
        auto hint = [&](std::initializer_list<Btn> bs, const char* what) {
            for (Btn b : bs) {
                const bool held = v.held & b;
                badge(g, x, y, s, b, held ? P.text : buttonColor(b, P), held ? P.bg : P.dark, P.bold);
                x += s + 4;
            }
            x += 6 + g.draw(f, x + 6, y + (s - f.lineH()) / 2, what, P.text) + 22;
        };
        hint({DUp, DDown}, "links");
        hint({confirmBtn()}, "open");
        hint({backBtn()}, v.loading ? "stop" : "back");
        hint({West}, "address");
        hint({North}, "home");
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
        EditorView field = v.field;
        std::vector<std::string> masked;
        if (v.sensitive) {
            for (const auto& l : *field.lines) {
                std::string m;
                for (size_t n = utf8::length(l); n > 0; --n) m += "\xE2\x80\xA2";
                masked.push_back(m);
            }
            field.lines = &masked;
        }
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

    void status(Gfx& g, const EditorView& v) {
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

    // The starfield in front of big soft clouds of the theme's colours that
    // drift, breathe and slowly shift hue. Each cloud is a few overlapping
    // radial blobs, so its edge isn't a circle.
    static void nebula(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f, k = p.light ? 0.5f : 1.0f;
        const Color cols[4] = {p.letters, p.symbols, p.btn[2], p.btn[5]};
        for (int i = 0; i < 7; ++i) {
            const float sp = 0.03f + 0.04f * hash01(i, 13);
            const float x = hash01(i, 11) * Gfx::W + 160 * std::sin(t * sp + 6.3f * hash01(i, 14));
            const float y = hash01(i, 12) * Gfx::H + 100 * std::cos(t * sp * 0.8f + 6.3f * hash01(i, 15));
            const float r = 230 + 210 * hash01(i, 16);
            const Color c = mix(cols[i % 4], cols[(i + 1) % 4], 0.5f + 0.5f * std::sin(t * 0.05f + i));
            const float breathe = 0.7f + 0.3f * std::sin(t * 0.15f + i * 1.7f);
            for (int j = 0; j < 3; ++j) {
                const float ox = (hash01(i * 3 + j, 17) - 0.5f) * r * 0.9f, oy = (hash01(i * 3 + j, 18) - 0.5f) * r * 0.5f;
                g.radial(x + ox, y + oy, r * (0.45f + 0.4f * hash01(i * 3 + j, 19)),
                         withAlpha(c, (uint8_t)(40 * breathe * k)), withAlpha(c, 0));
            }
        }
        starfield(g, p.light);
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
    struct Mesh {
        std::vector<SDL_Vertex> v;
        std::vector<int> idx;
        void clear() { v.clear(); idx.clear(); }
        void quad(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d, SDL_Color ca, SDL_Color cb) {
            const int n = (int)v.size();
            v.push_back({a, ca, {0, 0}});
            v.push_back({b, ca, {0, 0}});
            v.push_back({c, cb, {0, 0}});
            v.push_back({d, cb, {0, 0}});
            for (int q : {0, 1, 2, 0, 2, 3}) idx.push_back(n + q);
        }
        void line(float x0, float y0, float x1, float y1, float w, SDL_Color c0, SDL_Color c1) {
            const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
            if (len < 0.5f) return;
            const float nx = -dy / len * w / 2, ny = dx / len * w / 2;
            quad({x0 + nx, y0 + ny}, {x0 - nx, y0 - ny}, {x1 - nx, y1 - ny}, {x1 + nx, y1 + ny}, c0, c1);
        }
        void draw(Gfx& g) const { g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size()); }
    };
    static SDL_Color sdl(Color c, float a) { return {c.r, c.g, c.b, (uint8_t)std::clamp(a, 0.0f, 255.0f)}; }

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

    // Deterministic hash of two integers to [0, 1).
    static float hash01(int x, int y) {
        uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (h & 0xFFFFFF) / float(0x1000000);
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

    // The current theme's colours with the current font filled in.
    void sync() {
        P = kThemes[g_theme].palette;
        P.mono = kFonts[g_font].regular;
        P.bold = kFonts[g_font].bold;
    }

    Palette P = themes::sunset;
    int top_ = 0;         // first visible document row
    int fieldTop_ = 0;    // first visible row of a multi-line input field
    bool toast_ = false;  // a shell toast is showing in the top-right corner
    bool focus_ = false;  // focus mode, from the shell view of this frame
};

int wrap(int i, int n) { return ((i % n) + n) % n; }

// Commit delays offered in the settings (any value in settings.ini is kept).
constexpr uint32_t kCommitChoices[] = {250, 300, 400, 500, 600, 800, 1000, 1200, 1500};
constexpr int kCommitChoiceCount = sizeof kCommitChoices / sizeof *kCommitChoices;

bool g_nxlink = false;  // off by default: it accepts code from anyone on the LAN

const char* choiceId(PadLayoutChoice c) {
    switch (c) {
        case PadLayoutChoice::Xbox: return "xbox";
        case PadLayoutChoice::Nintendo: return "nintendo";
        case PadLayoutChoice::Auto: break;
    }
    return "auto";
}

void save() {
    if (g_settingsPath.empty()) return;
    if (FILE* f = std::fopen(g_settingsPath.c_str(), "w")) {
        std::fprintf(f, "theme=%s\nfont=%s\nbackground=%s\nbuttons=%s\nletters=%s\ncommit=%u\nside_margin=%d\ntop_margin=%d\nnxlink=%s\n",
                     kThemes[g_theme].name, kFonts[g_font].id, kBackgroundIds[(int)g_background],
                     choiceId(padLayoutChoice()), MultiTap::letterLayout() == MultiTap::LetterLayout::Fast ? "fast" : "abc",
                     (unsigned)MultiTap::commitMs(), g_sideMargin, g_topMargin, g_nxlink ? "on" : "off");
        std::fclose(f);
    }
}

int findTheme(const char* name) {
    for (int i = 0; i < kThemeCount; ++i)
        if (std::strcmp(kThemes[i].name, name) == 0) return i;
    return -1;
}

int findFont(const char* id) {
    for (int i = 0; i < kFontCount; ++i)
        if (std::strcmp(kFonts[i].id, id) == 0) return i;
    return -1;
}
}  // namespace

namespace skins {
Skin& current() {
    static Layout s;
    return s;
}

int themeCount() { return kThemeCount; }
int themeIndex() { return g_theme; }
std::string themeName(int i) { return kThemes[wrap(i, kThemeCount)].name; }
void selectTheme(int i) { g_theme = wrap(i, kThemeCount); save(); }
int fontCount() { return kFontCount; }
int fontIndex() { return g_font; }
std::string fontName(int i) { return kFonts[wrap(i, kFontCount)].name; }
void selectFont(int i) { g_font = wrap(i, kFontCount); save(); }
std::string backgroundName() { return kBackgroundIds[(int)g_background]; }
void cycleBackground(int step) {
    g_background = (Background)wrap((int)g_background + step, kBackgroundCount);
    save();
}

std::string buttonsName() {
    const PadLayoutChoice c = padLayoutChoice();
    if (c != PadLayoutChoice::Auto) return choiceId(c);
    return std::string("auto (") + (detectedPadLayout() == PadLayout::Nintendo ? "nintendo" : "xbox") + ")";
}

void cycleButtons(int step) {
    setPadLayoutChoice((PadLayoutChoice)wrap((int)padLayoutChoice() + step, 3));
    save();
}

std::string lettersName() { return MultiTap::letterLayout() == MultiTap::LetterLayout::Fast ? "fast" : "abc"; }

void cycleLetters(int step) {
    MultiTap::setLetterLayout((MultiTap::LetterLayout)wrap((int)MultiTap::letterLayout() + step, 2));
    save();
}

// Steps `value` to the next or previous of `choices`, wrapping.
template <size_t N>
int stepChoice(const int (&choices)[N], int value, int step) {
    int i = 0;
    while (i < (int)N && choices[i] != value) ++i;
    if (i == (int)N) i = 0;
    return choices[wrap(i + step, (int)N)];
}
template <size_t N>
bool isChoice(const int (&choices)[N], long value) {
    for (int c : choices)
        if (c == value) return true;
    return false;
}

std::string sideMarginName() { return std::to_string(g_sideMargin) + " px"; }
void cycleSideMargin(int step) {
    g_sideMargin = stepChoice(kSideMargins, g_sideMargin, step);
    save();
}
std::string topMarginName() { return std::to_string(g_topMargin) + " px"; }
void cycleTopMargin(int step) {
    g_topMargin = stepChoice(kTopMargins, g_topMargin, step);
    save();
}

bool nxlinkListen() { return g_nxlink; }
void setNxlinkListen(bool on) {
    g_nxlink = on;
    save();
}

std::string commitName() { return std::to_string(MultiTap::commitMs()) + " ms"; }

void cycleCommit(int step) {
    // Step to the next offered delay above or below the current one, wrapping.
    const uint32_t ms = MultiTap::commitMs();
    int i = step > 0 ? 0 : kCommitChoiceCount - 1;
    if (step > 0) {
        while (i < kCommitChoiceCount && kCommitChoices[i] <= ms) ++i;
        if (i == kCommitChoiceCount) i = 0;
    } else {
        while (i >= 0 && kCommitChoices[i] >= ms) --i;
        if (i < 0) i = kCommitChoiceCount - 1;
    }
    MultiTap::setCommitMs(kCommitChoices[i]);
    save();
}

void loadSettings(const std::string& path) {
    g_settingsPath = path;
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return;  // first run: defaults
    char line[128];
    while (std::fgets(line, sizeof line, f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        if (std::strncmp(line, "theme=", 6) == 0) {
            if (std::strcmp(line + 6, "starfield") == 0) {  // older: the starfield was a theme
                g_theme = findTheme("space");
                g_background = Background::Starfield;
            } else if (int i = findTheme(line + 6); i >= 0) {
                g_theme = i;
            }
        } else if (std::strncmp(line, "starfield=", 10) == 0) {  // older: on/off before the grid
            g_background = std::strcmp(line + 10, "on") == 0 ? Background::Starfield : Background::None;
        } else if (std::strncmp(line, "background=", 11) == 0) {
            for (int i = 0; i < kBackgroundCount; ++i)
                if (std::strcmp(line + 11, kBackgroundIds[i]) == 0) g_background = (Background)i;
        } else if (std::strncmp(line, "buttons=", 8) == 0) {
            for (PadLayoutChoice c : {PadLayoutChoice::Auto, PadLayoutChoice::Xbox, PadLayoutChoice::Nintendo})
                if (std::strcmp(line + 8, choiceId(c)) == 0) setPadLayoutChoice(c);
        } else if (std::strncmp(line, "letters=", 8) == 0) {
            MultiTap::setLetterLayout(std::strcmp(line + 8, "fast") == 0 ? MultiTap::LetterLayout::Fast
                                                                          : MultiTap::LetterLayout::Abc);
        } else if (std::strncmp(line, "side_margin=", 12) == 0) {
            if (const long px = std::strtol(line + 12, nullptr, 10); isChoice(kSideMargins, px)) g_sideMargin = (int)px;
        } else if (std::strncmp(line, "top_margin=", 11) == 0) {
            if (const long px = std::strtol(line + 11, nullptr, 10); isChoice(kTopMargins, px)) g_topMargin = (int)px;
        } else if (std::strncmp(line, "commit=", 7) == 0) {
            const long ms = std::strtol(line + 7, nullptr, 10);
            if (ms >= 100 && ms <= 5000) MultiTap::setCommitMs((uint32_t)ms);
        } else if (std::strncmp(line, "nxlink=", 7) == 0) {
            g_nxlink = std::strcmp(line + 7, "on") == 0;
        } else if (std::strncmp(line, "font=", 5) == 0) {
            if (int i = findFont(line + 5); i >= 0) g_font = i;
        }
    }
    std::fclose(f);
}
}  // namespace skins
