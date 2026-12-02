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
#include "../utf8.h"
#include "family.h"

namespace {
using namespace fam;

constexpr int kM = 64;         // side margin
constexpr int kTopY = 42;      // top bar text row; mirrors the badges row's distance from the bottom
constexpr int kStatusY = 640;  // badges row; timer below it, just inside the TV-safe bottom margin

struct Theme { const char* name; const Palette& palette; };
const Theme kThemes[] = {
    {"sunset", themes::sunset}, {"dusk", themes::dusk},         {"lava", themes::lava},
    {"gold", themes::gold},     {"tropic", themes::tropic},     {"rose", themes::rose},
    {"ruby", themes::ruby},     {"emerald", themes::emerald},
    {"ember", themes::ember},   {"midnight", themes::midnight}, {"moon", themes::moon},     {"ocean", themes::ocean},
    {"carbon", themes::carbon}, {"neon", themes::neon},         {"cyber", themes::cyber},
    {"vapor", themes::vapor},   {"ice", themes::ice},           {"night", themes::night},
    {"space", themes::space},   {"retrowave", themes::retrowave}, {"day", themes::day},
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
// Moving background behind any theme: none, the starfield or the retro grid.
enum class Background { None, Starfield, Grid };
constexpr const char* kBackgroundIds[] = {"none", "starfield", "grid"};
constexpr int kBackgroundCount = 3;
Background g_background = Background::None;
std::string g_settingsPath;

class Layout : public Skin {
public:
    const char* name() const override { return "layout"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        sync();
        g.clear(P.bg);
        if (g_background == Background::Starfield) starfield(g, P.light);
        if (g_background == Background::Grid) grid(g, P);
        Font& brand = g.font(P.bold, 30);
        int x = kM + g.draw(brand, kM, kTopY, "padshell", ink(P.letters, P));
        g.draw(g.font(P.mono, 30), x + 16, kTopY, v.heading, P.muted);
        Font& clock = g.font(P.mono, 30);
        g.draw(clock, Gfx::W - kM - Gfx::measure(clock, v.clock), kTopY, v.clock, P.text);
        toast_ = !v.toast.empty();
        if (toast_) {
            Font& t = g.font(P.mono, 15);
            g.draw(t, Gfx::W - kM - Gfx::measure(t, v.toast), kTopY + 44, v.toast, ink(P.caps, P));
        }
        return {kM, kTopY + 44, Gfx::W - 2 * kM, Gfx::H - (kTopY + 44)};
    }

    void editor(Gfx& g, Rect a, const EditorView& v) override {
        sync();
        Font& meta = g.font(P.mono, 17);
        g.draw(meta, kM, kTopY + 44,
               "ln " + std::to_string(v.cursorLine + 1) + ", col " + std::to_string(v.cursorCol + 1) +
                   " \xC2\xB7 " + std::to_string(v.lineCount()) + (v.lineCount() == 1 ? " line" : " lines") +
                   " \xC2\xB7 " + std::to_string(v.chars()) + " chars" + (v.modified ? " \xC2\xB7 unsaved" : ""),
               P.muted);

        Font& f = g.font(P.mono, 38);
        document(g, {kM, kTopY + 97, a.w, 8 * 54}, v, P, {&f, 54, 6}, top_);

        status(g, v);
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect a, const TutorView& v) override {
        sync();
        std::string fresh;
        for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
        g.draw(g.font(P.mono, 17), kM, kTopY + 44,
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
        const int maxRows = 4, first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = kTopY + 110;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = kM + (int)(k - rows[r].first) * cw;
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
        const int hy = kStatusY - 72, s = 34;
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.mono, 24), &hb = g.font(P.bold, 24);
            int x = kM + g.draw(hf, kM, hy + (s - hf.lineH()) / 2, "next", P.muted) + 16;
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
        const int w = Gfx::W - 2 * kM;
        g.fill({kM, kStatusY - 24, w, 4}, P.surface);
        if (!t.empty()) g.fill({kM, kStatusY - 24, (int)(w * (double)v.pos / t.size()), 4}, P.letters);

        status(g, v.input);
    }

    void tutorResults(Gfx& g, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 44), &f = g.font(P.mono, 30), &fb = g.font(P.bold, 30);
        int y = kTopY + 120;
        g.draw(big, kM, y, r.passed ? "lesson passed" : "not yet: aim for 95% accuracy",
               ink(r.passed ? P.letters : P.caps, P));
        y += 70;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            g.draw(f, kM, y, "next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.text);
            y += 50;
        } else if (r.passed && v.lastLesson) {
            g.draw(f, kM, y, "every letter learned", P.text);
            y += 50;
        }
        y += 20;
        char buf[96];
        auto row = [&](const char* label, const std::string& value) {
            g.draw(f, kM, y, label, P.muted);
            g.draw(fb, kM + 260, y, value, P.text);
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
        int x = kM;
        const int y0 = kStatusY, s = 30;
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

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        sync();
        g.fill({0, kTopY + 80, Gfx::W, kStatusY - 16 - (kTopY + 80)}, P.bg);
        g.draw(g.font(P.mono, 21), kM, kTopY + 107, title, P.muted);
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        int y = kTopY + 160;
        // 72 px per item, tighter when that would run into the status line.
        const int n = std::max(1, (int)items.size());
        const int pitch = std::min(72, (kStatusY - 16 - y) / n), h = pitch - 8;
        for (int i = 0; i < (int)items.size(); ++i) {
            bool on = i == sel;
            if (on) g.fill({kM, y, 600, h}, P.letters);
            g.draw(on ? fb : f, kM + 21, y + (h - f.lineH()) / 2, items[i], on ? P.dark : mix(P.text, P.muted, 0.3f));
            y += pitch;
        }
        // Status line becomes the menu's hints.
        g.fill({0, kStatusY - 16, Gfx::W, Gfx::H - kStatusY + 16}, P.bg);
        Font& sf = g.font(P.mono, 20);
        int x = kM, y0 = kStatusY, s = 30;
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
        tag(g, sf, Gfx::W - kM - 70, y0, s, "menu", P.text, P.bg);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect a, const BrowserView& v) override {
        sync();
        // URL and response status under the top bar.
        Font& meta = g.font(P.mono, 17);
        const int metaY = kTopY + 44;
        int sw = Gfx::measure(meta, v.status);
        if (!toast_)  // a toast from the shell takes this spot while it shows
            g.draw(meta, Gfx::W - kM - sw, metaY, v.status, v.loading ? ink(P.caps, P) : P.muted);
        std::string url = v.url;
        const int maxUrl = std::max(10, (a.w - sw - 40) / std::max(1, meta.cellW()));
        if ((int)utf8::length(url) > maxUrl) url = "\xE2\x80\xA6" + url.substr(utf8::offset(url, utf8::length(url) - maxUrl + 1));
        g.draw(meta, kM, metaY, url, P.muted);

        Rect page{kM, kTopY + 80, a.w, kStatusY - 24 - (kTopY + 80)};
        if (v.input) {
            prompt(g, page, v);
            inputStatus(g, v);
        } else {
            pageView(g, page, v);
            pageStatus(g, v);
        }
    }

private:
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
        const int y = kStatusY, s = 30;
        Font& f = g.font(P.mono, 20);
        int x = kM;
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
        tag(g, tf, Gfx::W - kM - Gfx::measure(tf, "+ menu") - 21, y, s, "+ menu", P.surface, P.muted);
        g.fill({kM, kStatusY + 44, Gfx::W - 2 * kM, 4}, P.surface);
        if (v.loading) {  // a sweeping bar while waiting for the server
            const int w = (Gfx::W - 2 * kM) / 4;
            const int x0 = kM + (int)((SDL_GetTicks() % 1400) / 1400.0f * (Gfx::W - 2 * kM - w));
            g.fill({x0, kStatusY + 44, w, 4}, P.letters);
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
        const int rows = v.multiline ? std::clamp((kStatusY - 60 - y) / lh, 1, 6) : 1;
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
        const int y = kStatusY, s = 30;
        Font& f = g.font(P.mono, 20);
        const EditorView& e = v.field;
        if (e.tap->hasPending()) {
            Btn b = pendingButton(e);
            badge(g, kM, y - 4, 38, b, buttonColor(b, P), P.dark, P.bold);
            cycle(g, kM + 38 + 12, y - 4, 38, e, P);
        } else {
            groupsLine(g, kM, y, s, f, e, P);
        }
        modeTags(g, Gfx::W - kM, y, s, g.font(P.bold, 18), e, P);
        g.fill({kM, kStatusY + 44, Gfx::W - 2 * kM, 4}, P.surface);
        if (float t = timerLeft(e); t > 0)
            g.fill({kM, kStatusY + 44, (int)((Gfx::W - 2 * kM) * t), 4}, buttonColor(pendingButton(e), P));
    }

    void status(Gfx& g, const EditorView& v) {
        const int y = kStatusY, s = 30;
        Font& f = g.font(P.mono, 20);
        if (v.tap->hasPending()) {
            Btn b = pendingButton(v);
            badge(g, kM, y - 4, 38, b, buttonColor(b, P), P.dark, P.bold);
            cycle(g, kM + 38 + 12, y - 4, 38, v, P);
        } else {
            groupsLine(g, kM, y, s, f, v, P);
        }
        modeTags(g, Gfx::W - kM, y, s, g.font(P.bold, 18), v, P);

        // Commit timer.
        g.fill({kM, kStatusY + 44, Gfx::W - 2 * kM, 4}, P.surface);
        if (float t = timerLeft(v); t > 0)
            g.fill({kM, kStatusY + 44, (int)((Gfx::W - 2 * kM) * t), 4}, buttonColor(pendingButton(v), P));
    }

    // A retro wireframe landscape: a valley of random wireframe mountains
    // around a flat grid road, scrolling towards the viewer under a striped
    // "sliced" sun, with stars and a glow in the sky. The terrain is filled
    // with the background and drawn back to front, so near peaks hide what is
    // behind them (the sun included). Wires in the theme's blue (the left
    // button colour), sky in its accent and caps colours. Stateless like the
    // starfield: the heights hash from world coordinates and everything else
    // comes from the clock. Kept dim so the text stays the brightest thing.
    static void grid(Gfx& g, const Palette& p) {
        const float t = SDL_GetTicks() / 1000.0f;
        const float W = Gfx::W, H = Gfx::H, cx = W / 2, hy = std::round(H * 0.56f);  // horizon
        const float k = p.light ? 0.6f : 1.0f;  // gentler on pale themes
        auto alpha = [k](float a) { return (uint8_t)std::clamp(a * k, 0.0f, 255.0f); };
        const Color sky = p.letters, wire = p.btn[2];

        // Stars, twinkling slowly.
        for (int i = 0; i < 90; ++i) {
            const float sx = hash01(i, 1) * W, sy = hash01(i, 2) * (hy - 40);
            const float tw = 0.5f + 0.5f * std::sin(t * (0.6f + hash01(i, 3)) + 6.3f * hash01(i, 4));
            const Color c = p.light ? Color{60, 64, 80, 255} : Color{235, 230, 255, 255};
            const int size = hash01(i, 5) > 0.85f ? 2 : 1;
            g.fill({(int)sx, (int)sy, size, size}, withAlpha(c, alpha(30 + 90 * tw * (sy / hy))));
        }
        // Sky glow down to the horizon.
        g.gradient({0, (int)hy - 220, (int)W, 220}, withAlpha(sky, 0), withAlpha(sky, 0), withAlpha(sky, alpha(46)),
                   withAlpha(sky, alpha(46)));

        // Sun: rows of a disc on the horizon, from the caps colour (warmed
        // with the accent, so it doesn't turn brown when dimmed) at the top to
        // the accent at the bottom; its lower part is cut into slices whose
        // gaps widen downwards and drift slowly down.
        const float r = 150, sunCy = hy - 40, top = sunCy - r;
        for (int y = (int)top; y < (int)hy; y += 2) {
            const float rel = (y - top) / (hy - top);  // 0 top .. 1 horizon
            if (rel > 0.45f) {
                const float gap = (rel - 0.45f) / 0.55f * 10.0f, period = 15.0f;
                if (std::fmod(hy - y + t * 6.0f, period) < gap) continue;
            }
            const float dy = sunCy - y, half = std::sqrt(std::max(0.0f, r * r - dy * dy));
            const Color c = mix(mix(p.caps, sky, 0.35f), sky, rel);
            g.fill({(int)(cx - half), y, (int)(2 * half), 2}, withAlpha(c, alpha(120 - 30 * rel)));
        }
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
};

int wrap(int i, int n) { return ((i % n) + n) % n; }

// Commit delays offered in the settings (any value in settings.ini is kept).
constexpr uint32_t kCommitChoices[] = {500, 600, 800, 1000, 1200, 1500};
constexpr int kCommitChoiceCount = sizeof kCommitChoices / sizeof *kCommitChoices;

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
        std::fprintf(f, "theme=%s\nfont=%s\nbackground=%s\nbuttons=%s\nletters=%s\ncommit=%u\n", kThemes[g_theme].name,
                     kFonts[g_font].id, kBackgroundIds[(int)g_background], choiceId(padLayoutChoice()),
                     MultiTap::letterLayout() == MultiTap::LetterLayout::Fast ? "fast" : "abc",
                     (unsigned)MultiTap::commitMs());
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
        } else if (std::strncmp(line, "commit=", 7) == 0) {
            const long ms = std::strtol(line + 7, nullptr, 10);
            if (ms >= 100 && ms <= 5000) MultiTap::setCommitMs((uint32_t)ms);
        } else if (std::strncmp(line, "font=", 5) == 0) {
            if (int i = findFont(line + 5); i >= 0) g_font = i;
        }
    }
    std::fclose(f);
}
}  // namespace skins
