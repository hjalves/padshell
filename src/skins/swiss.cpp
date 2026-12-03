// Swiss: a typographic poster in the International Style. Everything sits
// flush left on a grid: small uppercase labels over large values, a heavy
// rule under the header and a thin one over the footer, where the hints
// stand in equal columns, the button's name small in its colour over what
// it does, large. The mode is a solid block at the end of the footer; the
// commit timer is a thick rule that shortens. Menus and the radio number
// their rows and fill the chosen one with colour. Same button colours and
// characters by kind as every skin.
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

// One footer column: a button, what it does, and whether it's lit.
struct Col {
    Btn b;
    std::string what;
    bool lit = false;
    std::string key = {};  // the name over it, if not the button's
};
// The block at the end of the footer: a big word over a small one.
struct Block {
    std::string big, small;
    Color c;
};

std::string upper(std::string s) {
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

class Swiss : public Skin {
public:
    const char* name() const override { return "swiss"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P, v.pad);
        focus_ = v.focus;
        toast_ = v.toast;
        if (focus_) {
            if (!v.toast.empty()) {
                Font& t = g.font(P.bold, 18);
                const int w = Gfx::measure(t, upper(v.toast));
                g.fill({Gfx::W - mx() - w - 24, 0, w + 24, t.lineH() + 16}, P.caps);
                g.draw(t, Gfx::W - mx() - w - 12, 8, upper(v.toast), P.dark);
            }
            return {mx(), focusTop(), Gfx::W - 2 * mx(), Gfx::H - focusTop()};
        }
        const int y = topY() - 6;
        Font& big = g.font(P.bold, 40);
        label(g, mx(), y, "padshell", P.muted);
        g.draw(big, mx(), y + 18, v.heading, P.text);
        // Right: the time, and the power before it, each over its label.
        const int tw = Gfx::measure(big, v.clock), tx = Gfx::W - mx() - tw;
        label(g, tx, y, "time", P.muted);
        g.draw(big, tx, y + 18, v.clock, P.text);
        if (v.battery >= 0) {
            const Color c = batteryColor(P, v.battery, v.charging, P.text);
            const std::string pct = std::to_string(v.battery) + "%";
            const int px = tx - 56 - Gfx::measure(big, pct);
            label(g, px, y, v.charging ? "charging" : "power", v.charging || v.battery <= 15 ? ink(c, P) : P.muted);
            g.draw(big, px, y + 18, pct, v.charging || v.battery <= 15 ? ink(c, P) : P.text);
        }
        if (!v.toast.empty()) {
            Font& t = g.font(P.bold, 16);
            const std::string s = upper(v.toast);
            const int w = Gfx::measure(t, s), x = Gfx::W / 2;
            g.fill({x - 12, y + 26, w + 24, t.lineH() + 12}, P.caps);
            g.draw(t, x, y + 32, s, P.dark);
        }
        g.fill({mx(), headRule(), Gfx::W - 2 * mx(), 5}, P.text);
        return {mx(), headRule() + 20, Gfx::W - 2 * mx(), footTop() - 20 - (headRule() + 20)};
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        Font& f = g.font(P.mono, 38);
        if (focus_) {
            const bool foot = v.held & (ZL | ZR);
            const int bottom = foot ? footTop() - 20 : timerY() - 24;
            const int rows = std::max(3, (bottom - focusTop()) / 54);
            document(g, {mx(), focusTop(), Gfx::W - 2 * mx(), rows * 54}, v, P, {&f, 54, 6}, top_);
            if (foot) editorFoot(g, v);
            else timer(g, v);
            return;
        }
        // The left columns: where the cursor is, and how long the text.
        const int top = headRule() + 22, x = docX();
        int y = top;
        auto meta = [&](const char* name, const std::string& value, Color c) {
            label(g, mx(), y, name, P.muted);
            g.draw(g.font(P.bold, 28), mx(), y + 16, value, c);
            y += 66;
        };
        meta("line", std::to_string(v.cursorLine + 1), P.text);
        meta("column", std::to_string(v.cursorCol + 1), P.text);
        meta("chars", std::to_string(v.chars()), P.text);
        if (v.modified) {
            g.fill({mx(), y + 4, 12, 12}, P.caps);
            label(g, mx() + 20, y + 2, "unsaved", ink(P.caps, P));
        }
        // Beside the metadata the column narrows: the type shrinks to keep 40 columns.
        int size = 38;
        while (size > 26 && g.font(P.mono, size).cellW() * 40 > Gfx::W - mx() - x) size -= 2;
        Font& df = g.font(P.mono, size);
        const int lh = size * 54 / 38, rows = std::max(3, (footTop() - 20 - top) / lh);
        document(g, {x, top - 4, Gfx::W - mx() - x, rows * lh}, v, P, {&df, lh, 6}, top_);
        editorFoot(g, v);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        if (focus_ && !v.input) {
            const Rect page{mx(), focusTop(), Gfx::W - 2 * mx(), timerY() - 24 - focusTop() - kLinkRowH};
            pageView(g, page, v, P, pageLook());
            if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
            if (v.loading) sweep(g);
            return;
        }
        const int top = focus_ ? focusTop() : headRule() + 18;
        Font& sf = g.font(P.mono, 17);
        const int sw = std::max(Gfx::measure(sf, v.status), 80);
        label(g, mx(), top, "address", P.muted);
        g.draw(sf, mx(), top + 16, shortUrl(v.url, std::max(10, (Gfx::W - 2 * mx() - sw - 40) / std::max(1, sf.cellW()))), P.text);
        label(g, Gfx::W - mx() - sw, top, "status", P.muted);
        g.draw(sf, Gfx::W - mx() - sw, top + 16, v.status, v.loading ? ink(P.caps, P) : P.text);
        g.fill({mx(), top + 46, Gfx::W - 2 * mx(), 1}, P.raised);
        Rect page{mx(), top + 60, Gfx::W - 2 * mx(), footTop() - 20 - (top + 60)};
        if (v.input) {
            prompt(g, page, v);
            editorFoot(g, v.field);
            return;
        }
        page.h -= kLinkRowH;
        pageView(g, page, v, P, pageLook());
        if (!v.linkUrl.empty() && !v.image) linkLine(g, {page.x, page.y + page.h + 6, page.w, kLinkRowH}, v.linkUrl);
        std::vector<Col> cols = {{DUp, "previous"}, {DDown, "next link"}, {confirmBtn(), "open"},
                                 {backBtn(), v.loading ? "stop" : "back"}, {West, "address"}, {North, "home"}, {Plus, "menu"}};
        for (Col& c : cols) c.lit = v.held & c.b;
        foot(g, cols, {v.loading ? "\xE2\x80\xA6" : "page", v.loading ? "loading" : "gemini", v.loading ? P.caps : P.letters});
        if (v.loading) sweep(g);
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        const int top = focus_ ? focusTop() : headRule() + 18;
        if (!focus_) {
            std::string fresh;
            for (char c : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + c;
            const int cw = (Gfx::W - 2 * mx()) / 4;
            fact(g, mx(), top, "lesson", std::to_string(v.lesson) + " / " + std::to_string(v.lessons));
            fact(g, mx() + cw, top, "letters", v.layout);
            fact(g, mx() + 2 * cw, top, "new", fresh);
            g.fill({mx(), top + 56, Gfx::W - 2 * mx(), 1}, P.raised);
        }
        if (v.results) {
            results(g, top + (focus_ ? 0 : 76), v);
            return;
        }
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), cols = std::max(1, (Gfx::W - 2 * mx()) / cw), pitch = 100;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        const int y0 = top + (focus_ ? 10 : 84), bottom = footTop() - 40;
        const int maxRows = std::clamp((bottom - y0) / pitch, 1, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        int y = y0;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r, y += pitch) {
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = mx() + (int)(k - rows[r].first) * cw;
                const std::string c(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, c, P.muted);
                } else if (k == v.pos) {
                    g.fill({x - 2, y - 4, cw + 4, f.lineH() + 8}, flash ? P.commands : P.text);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", P.bg);
                    else g.draw(fb, x, y, c, flash ? P.dark : P.bg);
                    const int uy = y + f.lineH() + 14;
                    if (v.input.tap->hasPending()) {
                        g.fill({x - 2, uy, cw + 4, f.lineH()}, buttonColor(pendingButton(v.input), P));
                        g.draw(fb, x, uy, v.input.tap->pendingText(), P.dark);
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, c, P.text);
                }
            }
        }
        const int py = footTop() - 26, w = Gfx::W - 2 * mx();
        g.fill({mx(), py, w, 2}, P.raised);
        if (!t.empty()) g.fill({mx(), py - 2, (int)(w * (double)v.pos / t.size()), 6}, P.text);
        if (focus_ && !(v.input.held & (ZL | ZR)) && !v.hint) {
            timer(g, v.input);
            return;
        }
        // The hint: its button's column lit, and the block names the letter.
        if (v.hint && v.hintBtn && !v.input.tap->hasPending()) {
            std::vector<Col> cols = editorCols(v.input);
            for (Col& c : cols) c.lit = c.b == v.hintBtn;
            const int n = v.hintBtn == R ? 1 : pressesFor(v.hintBtn, v.hintChar);
            foot(g, cols,
                 {v.hintBtn == R ? "\xE2\x90\xA3" : std::string(1, v.hintChar),
                  std::string(btnLabel(v.hintBtn)) + (n == 1 ? " once" : " \xC3\x97 " + std::to_string(n)), buttonColor(v.hintBtn, P)});
            return;
        }
        editorFoot(g, v.input);
    }

    // --- Radio ---------------------------------------------------------------

    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        const int top = focus_ ? focusTop() : headRule() + 18, w = Gfx::W - 2 * mx();
        const int npH = v.playing >= 0 ? 110 : 0, bottom = footTop() - 20 - npH;
        if (!focus_) label(g, mx(), top, "source  " + v.source, P.muted);
        Font& name = g.font(P.bold, 30), &num = g.font(P.mono, 20), &desc = g.font(P.mono, 19);
        int y = top + 30;
        const int first = firstStation(v.selected, (int)v.stations.size(), (bottom - y) / 52);
        for (int i = first; i < (int)v.stations.size() && y + 44 < bottom; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const int rowH = sel ? 84 : 52;
            if (sel) g.fill({mx(), y, w, rowH - 4}, P.letters);
            else g.fill({mx(), y + rowH - 3, w, 1}, P.raised);
            char n[12];
            std::snprintf(n, sizeof n, "%02d", i + 1);
            const Color fg = sel ? P.dark : P.text;
            g.draw(num, mx() + 12, y + 12, n, sel ? P.dark : P.muted);
            g.draw(name, mx() + 70, y + 6, v.stations[i].name, fg);
            if (on) {
                Font& t = g.font(P.bold, 15);
                const std::string s = v.live ? "ON AIR" : "TUNING";
                const int sw = Gfx::measure(t, s);
                g.fill({mx() + w - sw - 28, y + 12, sw + 16, 24}, sel ? P.dark : P.letters);
                g.draw(t, mx() + w - sw - 20, y + 15, s, sel ? P.letters : P.dark);
            }
            if (sel) g.draw(desc, mx() + 70, y + 46, fitWidth(desc, v.stations[i].description, w - 90), P.dark);
            y += rowH;
        }
        if (v.playing >= 0) {
            const int ny = footTop() - 16 - npH;
            label(g, mx(), ny, v.live ? "now playing" : v.state.empty() ? "tuning" : v.state, v.live ? P.muted : ink(P.caps, P));
            Font& np = g.font(P.bold, 36);
            const auto lines = fitLines(np, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, w, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(np, mx(), ny + 18 + (int)i * 42, lines[i], P.text);
        }
        if (focus_) return;
        std::vector<Col> cols = {{DUp, "previous"}, {DDown, "next"}, {confirmBtn(), v.selected == v.playing ? "stop" : "play"}};
        if (v.playing >= 0 && v.selected != v.playing) cols.push_back({backBtn(), "stop"});
        cols.push_back({Plus, "menu"});
        Block b{"radio", std::to_string(v.stations.size()) + " stations", P.letters};
        if (v.playing >= 0) b = {v.live ? "live" : "\xE2\x80\xA6", v.live ? "on air" : "tuning", v.live ? P.commands : P.caps};
        foot(g, cols, b);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        const int top = headRule() + 5;
        g.fill({0, top, Gfx::W, Gfx::H - top}, P.bg);
        Font& tf = g.font(P.bold, 44);
        g.draw(tf, mx(), top + 16, title, P.text);
        int y = top + 82;
        const int n = std::max(1, (int)items.size());
        const int pitch = std::min(62, (footTop() - 20 - y) / n), h = pitch - 4;
        const int size = std::clamp(h * 3 / 5, 16, 30);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size), &nf = g.font(P.mono, std::max(14, size - 8));
        const int w = Gfx::W - 2 * mx();
        g.fill({mx(), y - 1, w, 2}, P.text);
        for (int i = 0; i < (int)items.size(); ++i, y += pitch) {
            const bool on = i == sel;
            if (on) g.fill({mx(), y + 1, w, h}, P.letters);
            else g.fill({mx(), y + pitch - 1, w, 1}, P.raised);
            char num[12];
            std::snprintf(num, sizeof num, "%02d", i + 1);
            g.draw(nf, mx() + 12, y + (h - nf.lineH()) / 2 + 1, num, on ? P.dark : P.muted);
            g.draw(on ? fb : f, mx() + 70, y + (h - f.lineH()) / 2 + 1, items[i], on ? P.dark : P.text);
        }
        std::vector<Col> cols = {{DUp, "up"}, {DDown, "down"}, {confirmBtn(), "select"}, {backBtn(), "cancel"}};
        for (const auto& [b, what] : extra) cols.push_back({b, what});
        char pos[32];
        std::snprintf(pos, sizeof pos, "%d / %d", sel + 1, (int)items.size());
        foot(g, cols, {"menu", pos, P.letters});
    }

private:
    static constexpr int kLinkRowH = 28, kFootH = 64, kBlockW = 150;
    Palette P = themes::sunset;
    int top_ = 0, fieldTop_ = 0;
    std::string toast_;
    bool focus_ = false;

    int headRule() const { return topY() + 72; }
    int footTop() const { return timerY() - kFootH - 10; }
    int docX() const { return mx() + 170; }

    // A small uppercase label, letter-spaced.
    int label(Gfx& g, int x, int y, const std::string& s, Color c) {
        Font& f = g.font(P.bold, 13);
        for (const char ch : upper(s)) x += g.draw(f, x, y, std::string(1, ch), c) + 2;
        return x;
    }
    // A label over a value, for the tutor's header facts.
    void fact(Gfx& g, int x, int y, const std::string& name, const std::string& value) {
        label(g, x, y, name, P.muted);
        g.draw(g.font(P.bold, 24), x, y + 18, value, P.text);
    }

    static std::string keyName(Btn b) {
        switch (b) {
            case DUp: return "UP";
            case DDown: return "DOWN";
            case DLeft: return "LEFT";
            case DRight: return "RIGHT";
            default: return btnLabel(b);
        }
    }

    std::vector<Col> editorCols(const EditorView& v) const {
        std::vector<Col> cols;
        for (const Hint& h : hints(v, P)) {
            if (h.label.empty()) continue;  // the D-pad's other arrows, in commands mode
            Col c{h.b, h.label, h.held};
            if (h.b == DRight && v.mode() == MultiTap::Mode::Commands) c = {h.b, "cursor", h.held, "d-pad"};
            cols.push_back(c);
        }
        if (const Btn p = pendingButton(v); p)
            for (Col& c : cols) c.lit = c.lit || c.b == p;
        return cols;
    }

    void editorFoot(Gfx& g, const EditorView& v) {
        Block b;
        if (v.tap->hasPending()) {
            const Btn p = pendingButton(v);
            b = {v.tap->pendingText(), v.tap->pendingGroup(), buttonColor(p, P)};
        } else {
            b.big = upper(modeName(v.mode(), v.tap->uppercase()));
            b.small = v.tap->uppercase() ? "caps" : v.mode() == MultiTap::Mode::Letters ? "letters"
                                                   : v.mode() == MultiTap::Mode::Symbols ? "symbols" : "commands";
            b.c = v.tap->uppercase() ? P.caps : modeColor(v.mode(), P);
        }
        std::vector<Col> cols = editorCols(v);
        cols.push_back({ZL, v.mode() == MultiTap::Mode::Symbols ? "abc" : "123", (v.held & ZL) != 0});
        cols.push_back({ZR, "edit", (v.held & ZR) != 0});
        foot(g, cols, b);
        timer(g, v);
    }

    // The footer: a thin rule, then the columns, then the block at the end.
    void foot(Gfx& g, const std::vector<Col>& cols, const Block& b) {
        const int y = footTop(), w = Gfx::W - 2 * mx(), area = w - kBlockW - 16;
        g.fill({0, y - 6, Gfx::W, Gfx::H - y + 6}, P.bg);
        g.fill({mx(), y, w, 1}, P.text);
        const int n = std::max(1, (int)cols.size()), cw = area / n;
        Font& f = g.font(P.mono, cw >= 110 ? 21 : 18);
        for (int i = 0; i < (int)cols.size(); ++i) {
            const Col& c = cols[i];
            const int x = mx() + i * cw;
            const Color bc = buttonColor(c.b, P);
            if (c.lit) g.fill({x, y + 1, cw - 6, kFootH - 1}, bc);
            label(g, x + 8, y + 10, c.key.empty() ? keyName(c.b) : c.key, c.lit ? P.dark : ink(bc, P));
            g.draw(f, x + 8, y + 30, fitWidth(f, c.what, cw - 20), c.lit ? P.dark : P.text);
        }
        // The block.
        const Rect r{Gfx::W - mx() - kBlockW, y + 1, kBlockW, kFootH - 1};
        g.fill(r, b.c);
        Font& bf = g.font(P.bold, utf8::length(b.big) <= 3 ? 30 : 22), &sf = g.font(P.bold, 12);
        g.draw(bf, r.x + 12, r.y + 4, b.big, P.dark);
        std::string small = upper(b.small);
        g.draw(sf, r.x + 12, r.y + r.h - sf.lineH() - 6, fitWidth(sf, small, kBlockW - 24), P.dark);
    }

    // The commit timer: a thick rule under the footer that shortens.
    void timer(Gfx& g, const EditorView& v) {
        const float t = timerLeft(v);
        if (t > 0) g.fill({mx(), timerY() - 2, (int)((Gfx::W - 2 * mx()) * t), 8}, buttonColor(pendingButton(v), P));
    }
    void sweep(Gfx& g) {
        const int w = (Gfx::W - 2 * mx()) / 5;
        g.fill({mx() + (int)((SDL_GetTicks() % 1400) / 1400.0f * (Gfx::W - 2 * mx() - w)), timerY() - 2, w, 8}, P.caps);
    }

    void linkLine(Gfx& g, Rect r, const std::string& url) {
        Font& f = g.font(P.mono, 17);
        const int cw = std::max(1, f.cellW());
        const bool web = isWeb(url);
        label(g, r.x, r.y + 3, "link", P.muted);
        const int x0 = r.x + 64;
        const std::string note = web ? "  QR CODE" : "";
        const int cols = std::max(12, (r.w - 64) / cw - (int)utf8::length(note));
        const std::string shown = shortUrl(url, cols);
        g.draw(f, x0, r.y, shown, P.text);
        if (web) label(g, x0 + ((int)utf8::length(shown) + 2) * cw, r.y + 3, "qr code", ink(P.caps, P));
    }

    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) { g.fill({r.x, r.y, 6, r.h}, P.letters); };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            g.fill({track.x + track.w / 2, track.y, 1, track.h}, P.raised);
            g.fill(thumb, P.text);
        };
        l.h1 = P.text, l.h2 = P.text, l.h3 = ink(P.letters, P), l.text = P.text;
        l.pre = mix(P.text, P.muted, 0.35f), l.quote = P.muted, l.quoteBar = P.text, l.bullet = P.text;
        l.link = ink(buttonColor(West, P), P), l.linkSel = P.text, l.marker = P.muted, l.markerSel = P.letters;
        return l;
    }

    void prompt(Gfx& g, Rect r, const BrowserView& v) {
        Font& pf = g.font(P.bold, 28);
        int y = r.y;
        for (const std::string& line : wrapCells(v.prompt, std::max(10, r.w / std::max(1, pf.cellW())))) {
            g.printWide(pf, r.x, y, line, P.text);
            y += pf.lineH() + 4;
        }
        y += 20;
        Font& f = g.font(P.mono, 34);
        const int lh = f.lineH() + 10;
        const int rows = v.multiline ? std::clamp((r.y + r.h - 50 - y) / lh, 1, 6) : 1;
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x, y, r.w, rows * lh}, field, P, {&f, lh, 6}, fieldTop_);
        g.fill({r.x, y + rows * lh + 6, r.w, 5}, P.text);
        y += rows * lh + 26;
        const std::string zr = btnLabel(ZR);
        int x = r.x;
        auto hint = [&](const std::string& keys, const std::string& what) {
            x = label(g, x, y, keys, P.muted) + 8;
            x += g.draw(g.font(P.mono, 18), x, y - 3, what, P.text) + 36;
        };
        hint("+", "send");
        hint(zr + " + +", "cancel");
        if (v.multiline) hint(zr + " + " + btnLabel(confirmBtn()), "new line");
        if (v.requestBytes >= 0) {
            Font& hf = g.font(P.mono, 18);
            const std::string n = std::to_string(v.requestBytes) + " / " + std::to_string(v.maxRequestBytes) + " bytes";
            g.draw(hf, r.x + r.w - Gfx::measure(hf, n), y - 3, n, v.requestBytes > v.maxRequestBytes ? ink(P.commands, P) : P.muted);
        }
    }

    // The results: a verdict in large type, then four giant figures.
    void results(Gfx& g, int top, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.bold, 44), &f = g.font(P.mono, 24);
        int y = top + 4;
        g.draw(big, mx(), y, r.passed ? "Lesson passed." : "Not yet. Aim for 95%.", r.passed ? P.text : ink(P.caps, P));
        y += 60;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char c : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + c;
            g.draw(f, mx(), y, "Next: lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.muted);
        } else if (r.passed && v.lastLesson) {
            g.draw(f, mx(), y, "Every letter learned.", P.muted);
        }
        y += 60;
        g.fill({mx(), y, Gfx::W - 2 * mx(), 5}, P.text);
        y += 18;
        const int cw = (Gfx::W - 2 * mx()) / 4;
        Font& fig = g.font(P.bold, std::clamp((footTop() - 30 - y) * 2 / 3, 36, 72));
        char buf[32];
        auto figure = [&](int i, const char* name, const std::string& value, const std::string& note, Color c) {
            const int x = mx() + i * cw;
            if (i > 0) g.fill({x - 12, y, 1, footTop() - 30 - y}, P.raised);
            label(g, x, y, name, ink(c, P));
            g.draw(fig, x, y + 20, value, P.text);
            g.draw(g.font(P.mono, 17), x, y + 26 + fig.lineH(), note, P.muted);
        };
        std::snprintf(buf, sizeof buf, "%.0f", r.wpm);
        figure(0, "speed", buf, "words a minute", buttonColor(South, P));
        std::snprintf(buf, sizeof buf, "%.0f%%", r.accuracy * 100);
        figure(1, "accuracy", buf, std::to_string(r.errors) + " wrong", buttonColor(East, P));
        std::snprintf(buf, sizeof buf, "%.2f", r.presses);
        char few[32];
        std::snprintf(few, sizeof few, "fewest %.2f", r.minPresses);
        figure(2, "presses", buf, few, buttonColor(West, P));
        figure(3, "hints", std::to_string(r.hints), "asked for", buttonColor(North, P));
        const bool aNext = r.passed && !v.lastLesson;
        std::vector<Col> cols = {{confirmBtn(), aNext ? "next lesson" : "try again"}};
        if (!v.lastLesson) cols.push_back({backBtn(), aNext ? "try again" : "next lesson"});
        cols.push_back({Plus, "lessons"});
        foot(g, cols, {r.passed ? "PASS" : "AGAIN", "lesson " + std::to_string(v.lesson), r.passed ? P.letters : P.caps});
    }
};

}  // namespace

Skin* makeSwiss() { return new Swiss; }
