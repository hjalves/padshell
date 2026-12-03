// Calm: quiet type on the whole screen. No bars: the clock, app, counts
// and position are faint words in the corners. The text runs the full
// width between the margins, starts at the top and scrolls, eased, only as
// far as keeps the cursor in view; the characters keep their kind colours
// softened towards the text colour. The button hints sit dimly along the
// foot, brightening while a button is held or a character is pending, with
// the mode at the right and the commit timer as a hairline under them.
// Menus and lesson results are centred.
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

Color fade(Color c, float a) { return withAlpha(c, (uint8_t)std::clamp(a * c.a, 0.0f, 255.0f)); }

class Calm : public Skin {
public:
    const char* name() const override { return "calm"; }

    Rect frame(Gfx& g, const ShellView& v) override {
        P = palette();
        g.clear(P.bg);
        background(g, P, v.pad);
        focus_ = v.focus;
        heading_ = v.heading;
        if (!focus_) {
            Font& f = g.font(P.mono, 18);
            const int cx = mx() + g.draw(f, mx(), whisperTop(), v.clock, whisper());
            // The battery whispered after the clock; coloured only when charging or low.
            if (v.battery >= 0) {
                const bool note = v.charging || v.battery <= 15;
                const Color c = note ? fade(ink(batteryColor(P, v.battery, v.charging, P.muted), P), 0.8f) : whisper();
                const int by = whisperTop() + f.lineH() / 2 - 5;
                batteryIcon(g, {cx + 22, by, 20, 10}, v.battery, whisper(), c, 1);
                g.draw(f, cx + 52, whisperTop(), std::to_string(v.battery) + "%", c);
            }
            g.draw(f, Gfx::W - mx() - Gfx::measure(f, v.heading), whisperTop(), v.heading, whisper());
        }
        if (!v.toast.empty()) {
            Font& f = g.font(P.mono, 18);
            g.drawCentered(f, Gfx::W / 2, whisperTop(), v.toast, ink(P.caps, P));
        }
        return column();
    }

    void editor(Gfx& g, Rect, const EditorView& v) override {
        P = palette();
        const Rect c = column();
        body(g, {c.x, c.y, c.w, statusY() - 22 - c.y}, v);
        if (!focus_) {
            Font& f = g.font(P.mono, 18);
            const std::string counts = std::to_string(v.chars()) + " chars" + (v.modified ? "  \xC2\xB7  unsaved" : "");
            g.draw(f, mx(), whisperBottom(), counts, v.modified ? fade(ink(P.caps, P), 0.75f) : whisper());
            const std::string pos = std::to_string(v.cursorLine + 1) + " : " + std::to_string(v.cursorCol + 1);
            g.draw(f, Gfx::W - mx() - Gfx::measure(f, pos), whisperBottom(), pos, whisper());
        }
        if (!focus_ || (v.held & (ZL | ZR)) || v.tap->hasPending()) foot(g, v);
    }

    // --- Gemini browser ------------------------------------------------------

    void browser(Gfx& g, Rect, const BrowserView& v) override {
        P = palette();
        const Rect c = column();
        Font& wf = g.font(P.mono, 18);
        if (!focus_ || v.input) {
            // The address as a whisper over the column, the status beside the clock.
            const int cols = std::max(10, c.w / std::max(1, wf.cellW()));
            g.drawCentered(wf, Gfx::W / 2, c.y, shortUrl(v.url, cols), whisper());
        }
        const int top = c.y + 44, bottom = statusY() - 40;
        if (v.input) {
            prompt(g, {c.x, top, c.w, bottom - top}, v);
            foot(g, v.field);
            return;
        }
        constexpr int kTarget = 34;
        pageView(g, {c.x, top, c.w, bottom - top - kTarget}, v, P, pageLook());
        if (!v.linkUrl.empty() && !v.image) {
            const bool web = isWeb(v.linkUrl);
            const std::string note = web ? "   \xE2\x86\x97 QR code" : "";
            const int cols = std::max(12, c.w / std::max(1, wf.cellW()) - (int)utf8::length(note) - 4);
            const std::string s = "\xE2\x86\x92  " + shortUrl(v.linkUrl, cols) + note;
            g.drawCentered(wf, Gfx::W / 2, bottom - kTarget + 8, s, fade(P.muted, 0.85f));
        }
        if (v.loading) breath(g, timerY() + 2);
        if (!focus_) {
            const std::string st = v.status;
            g.draw(wf, mx(), whisperBottom(), st, v.loading ? ink(P.caps, P) : whisper());
            // Buttons as a quiet line at the foot.
            footLine(g, {{{DUp, DDown}, "links"},
                         {{confirmBtn()}, "open"},
                         {{backBtn()}, v.loading ? "stop" : "back"},
                         {{West}, "address"},
                         {{North}, "home"},
                         {{Plus}, "menu"}},
                     v.held != 0);
        }
    }

    // --- Typing tutor ----------------------------------------------------------

    void tutor(Gfx& g, Rect, const TutorView& v) override {
        P = palette();
        const Rect c = column();
        if (!focus_) {
            Font& f = g.font(P.mono, 18);
            std::string fresh;
            for (char ch : v.fresh) fresh += std::string(fresh.empty() ? "" : " ") + ch;
            g.draw(f, mx(), whisperBottom(), "lesson " + std::to_string(v.lesson) + " of " + std::to_string(v.lessons), whisper());
            const std::string nw = "new  " + fresh;
            g.draw(f, Gfx::W - mx() - Gfx::measure(f, nw), whisperBottom(), nw, whisper());
        }
        if (v.results) {
            results(g, c, v);
            return;
        }
        // The text in rows, the current row at the centre, others faded.
        Font& f = g.font(P.mono, 38), &fb = g.font(P.bold, 38);
        const std::string& t = *v.text;
        const int cw = f.cellW(), cols = std::max(1, c.w / cw), pitch = 104;
        const auto rows = tutorRows(t, cols);
        const int cur = tutorRow(rows, v.pos);
        // Rows from the top, as many as fit above the hint (up to four).
        const int maxRows = std::clamp((statusY() - 130 - c.y) / pitch, 2, 4);
        const int first = std::max(0, std::min(cur - 1, (int)rows.size() - maxRows));
        const bool flash = v.errorAge < 450;
        for (int r = first; r < (int)rows.size() && r < first + maxRows; ++r) {
            const int y = c.y + 20 + (r - first) * pitch;
            const float a = r == cur ? 1.0f : r < cur ? 0.45f : 0.7f;
            const int x0 = c.x;
            for (size_t k = rows[r].first; k < rows[r].second; ++k) {
                const int x = x0 + (int)(k - rows[r].first) * cw;
                const std::string ch(1, t[k]);
                if (k < v.pos) {
                    g.draw(f, x, y, ch, fade(P.muted, a * 0.8f));
                } else if (k == v.pos) {
                    const Color ac = flash ? P.commands : ink(P.letters, P);
                    if (t[k] == ' ') g.drawCentered(fb, x + cw / 2, y, "\xC2\xB7", fade(ac, 0.8f));
                    else g.draw(fb, x, y, ch, ac);
                    g.fill({x + 2, y + f.lineH() + 4, cw - 4, 3}, ac);
                    const int uy = y + f.lineH() + 16;
                    if (v.input.tap->hasPending()) {
                        g.draw(fb, x, uy, v.input.tap->pendingText(), ink(buttonColor(pendingButton(v.input), P), P));
                    } else if (flash) {
                        g.draw(fb, x, uy, v.wrong, ink(P.commands, P));
                    }
                } else {
                    g.draw(f, x, y, ch, fade(P.text, a));
                }
            }
        }
        // Hint: whispered under the text.
        if (v.hint && v.hintBtn) {
            Font& hf = g.font(P.mono, 22), &hb = g.font(P.bold, 22);
            const Color bc = v.hintBtn == R ? P.muted : buttonColor(v.hintBtn, P);
            std::string group;
            if (const auto* gr = groupFor(MultiTap::Mode::Letters, v.hintBtn)) group = gr->chars;
            const int n = pressesFor(v.hintBtn, v.hintChar);
            const std::string tail = v.hintBtn == R ? "  space" : "  " + std::to_string(n) + (n == 1 ? " press" : " presses");
            int x = c.x;
            const int y = statusY() - 112;
            x += g.draw(hb, x, y, btnLabel(v.hintBtn), ink(bc, P)) + 20;
            for (char ch : group) {
                const bool tgt = ch == v.hintChar;
                g.drawCentered(tgt ? hb : hf, x + 13, y, std::string(1, ch), tgt ? P.text : fade(ink(bc, P), 0.6f));
                if (tgt) g.fill({x + 5, y + hf.lineH() + 2, 16, 2}, ink(bc, P));
                x += 26;
            }
            g.draw(hf, x, y, tail, fade(P.muted, 0.8f));
        }
        // Progress: a hairline under it all.
        const int w = c.w, x = c.x, y = statusY() - 56;
        g.fill({x, y, w, 1}, fade(P.muted, 0.35f));
        if (!t.empty()) g.fill({x, y - 1, (int)(w * (double)v.pos / t.size()), 3}, fade(ink(P.letters, P), 0.85f));
        foot(g, v.input);
    }

    // --- Radio ---------------------------------------------------------------

    // The stations as quiet words down the column, the highlighted one bright
    // with its description under it; what's on near the foot.
    void radio(Gfx& g, Rect, const RadioView& v) override {
        P = palette();
        const Rect c = column();
        Font& f = g.font(P.mono, 34), &fb = g.font(P.bold, 34), &df = g.font(P.mono, 20);
        const int npH = v.playing >= 0 ? 120 : 0;
        int y = c.y + 16;
        const int first = firstStation(v.selected, (int)v.stations.size(), (statusY() - 56 - npH - c.y) / (f.lineH() + 14));
        for (int i = first; i < (int)v.stations.size() && y < statusY() - 40 - npH; ++i) {
            const bool sel = i == v.selected, on = i == v.playing;
            const Color col = on ? ink(P.letters, P) : sel ? P.text : fade(P.muted, 0.8f);
            const int x = c.x + g.draw(sel ? fb : f, c.x, y, v.stations[i].name, col);
            if (on && v.live)  // thin bars, just for life
                for (int b = 0; b < 4; ++b) {
                    const int h = 4 + (int)(18 * levelBar(b));
                    g.fill({x + 18 + b * 7, y + f.lineH() - 8 - h, 3, h}, fade(ink(P.letters, P), 0.8f));
                }
            y += f.lineH() + 14;
            if (sel && !v.stations[i].description.empty()) {
                g.draw(df, c.x, y - 6, fitWidth(df, v.stations[i].description, c.w), whisper());
                y += df.lineH() + 16;
            }
        }
        if (v.playing >= 0) {
            const int ny = statusY() - 22 - npH;
            Font& sf = g.font(P.mono, 18);
            g.draw(sf, c.x, ny, v.live ? "now playing" : v.state.empty() ? "tuning" : v.state,
                   v.live ? whisper() : ink(P.caps, P));
            Font& np = g.font(P.bold, 28);
            const auto lines = fitLines(np, v.nowPlaying.empty() ? v.stations[v.playing].name : v.nowPlaying, c.w, 2);
            for (size_t i = 0; i < lines.size(); ++i) g.draw(np, c.x, ny + 32 + (int)i * 38, lines[i], P.text);
        }
        if (focus_) return;
        Font& wf = g.font(P.mono, 18);
        g.draw(wf, mx(), whisperBottom(), v.source, whisper());
        const std::string n = std::to_string(v.stations.size()) + " stations";
        g.draw(wf, Gfx::W - mx() - Gfx::measure(wf, n), whisperBottom(), n, whisper());
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "stations"}, {{confirmBtn()}, v.selected == v.playing ? "stop" : "play"}};
        if (v.playing >= 0 && v.selected != v.playing) hs.push_back({{backBtn()}, "stop"});
        footLine(g, hs, true);
    }

    void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
              const MenuHints& extra = {}) override {
        P = palette();
        g.fill({0, 0, Gfx::W, Gfx::H}, withAlpha(P.bg, 235));
        const int n = std::max(1, (int)items.size());
        const int top = topY() + 40, bottom = statusY() - 40;
        const int pitch = std::min(64, (bottom - top - 70) / n);
        const int size = std::clamp(pitch * 1 / 2, 16, 32);
        Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size), &tf = g.font(P.mono, 18);
        const int total = 70 + n * pitch;
        int y = top + std::max(0, (bottom - top - total) / 2);
        // Title, letter-spaced.
        std::string spaced;
        for (size_t i = 0; i < title.size(); i = utf8::next(title, i)) {
            if (!spaced.empty()) spaced += ' ';
            spaced += title.substr(i, utf8::next(title, i) - i);
        }
        g.drawCentered(tf, Gfx::W / 2, y, spaced, P.muted);
        y += 70;
        for (int i = 0; i < (int)items.size(); ++i, y += pitch) {
            const bool on = i == sel;
            const int ty = y + (pitch - f.lineH()) / 2;
            g.drawCentered(on ? fb : f, Gfx::W / 2, ty, items[i], on ? P.text : fade(P.muted, 0.8f));
            if (on) {
                const int w = Gfx::measure(fb, items[i]);
                const Color ac = ink(P.letters, P);
                g.fillCircle(Gfx::W / 2 - w / 2 - 26, ty + f.lineH() / 2.0f, 4, ac);
                g.fillCircle(Gfx::W / 2 + w / 2 + 26, ty + f.lineH() / 2.0f, 4, ac);
            }
        }
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {
            {{DUp, DDown}, "navigate"}, {{confirmBtn()}, "select"}, {{backBtn()}, "cancel"}};
        for (const auto& [b, what] : extra) hs.push_back({{b}, what});
        footLine(g, hs, true);
    }

private:
    Palette P = themes::sunset;
    float scroll_ = 0;          // document offset in px, eased towards the top row
    uint32_t lastFrame_ = 0;
    int fieldTop_ = 0;
    bool focus_ = false;
    int topRow_ = 0;      // first visible document row
    std::string heading_;

    Color whisper() const { return fade(P.muted, 0.7f); }
    int whisperTop() const { return std::max(8, topY() - 6); }
    int whisperBottom() const { return timerY() - 6; }

    // The content area: the whole width between the margins.
    Rect column() const {
        const int w = Gfx::W - 2 * mx();
        const int y = focus_ ? focusTop() : topY() + 30;
        return {(Gfx::W - w) / 2, y, w, statusY() - y};
    }

    // The document, scrolled from the top only as far as keeps the cursor
    // in view, eased when it moves.
    void body(Gfx& g, Rect r, const EditorView& v) {
        Font& f = g.font(P.mono, 38);
        constexpr int lh = 56;
        const int cols = std::max(1, r.w / f.cellW());
        const EditorView::Layout L = v.layout(cols);
        {
            const int visible = std::max(1, r.h / lh);
            if (L.cursorRow < topRow_) topRow_ = L.cursorRow;
            if (L.cursorRow >= topRow_ + visible) topRow_ = L.cursorRow - visible + 1;
            topRow_ = std::clamp(topRow_, 0, std::max(0, (int)L.rows.size() - visible));
        }
        const float target = (float)topRow_ * lh;
        const uint32_t now = SDL_GetTicks();
        const float dt = lastFrame_ ? std::min(0.1f, (now - lastFrame_) / 1000.0f) : 1.0f;
        lastFrame_ = now;
        scroll_ += (target - scroll_) * std::min(1.0f, dt * 12);
        if (std::abs(target - scroll_) > lh * 6) scroll_ = target;  // a jump: don't sweep the whole way
        const int dy = (lh - f.lineH()) / 2;
        const bool pending = v.tap->hasPending();
        SDL_Rect clip{r.x - 4, r.y, r.w + 8, r.h};
        SDL_RenderSetClipRect(g.sdl(), &clip);
        for (int i = 0; i < (int)L.rows.size(); ++i) {
            const float y = r.y + i * lh - scroll_;
            if (y < r.y - lh || y > r.y + r.h) continue;
            std::string_view t = L.rowText(L.rows[i]);
            int x = r.x, col = 0;
            for (size_t k = 0; k < t.size(); k = utf8::next(t, k), ++col, x += f.cellW()) {
                const uint32_t cp = utf8::decode(t, k);
                std::string_view ch = t.substr(k, utf8::next(t, k) - k);
                if (pending && i == L.cursorRow && col == L.cursorX) {
                    g.print(f, x, (int)y + dy, ch, ink(buttonColor(pendingButton(v), P), P));
                } else {
                    g.print(f, x, (int)y + dy, ch, mix(charColor(cp, P), P.text, 0.45f));
                }
            }
        }
        // Cursor: a short bar under the cell, solid while something is pending.
        if (pending || v.mode() == MultiTap::Mode::Commands || blinkOn()) {
            const int cx = r.x + L.cursorX * f.cellW();
            const int cy = (int)(r.y + L.cursorRow * lh - scroll_) + lh - 8;
            g.fill({cx + 2, cy, f.cellW() - 4, 4}, modeColor(v.mode(), P));
        }
        SDL_RenderSetClipRect(g.sdl(), nullptr);
    }

    // How bright the hints are: full while active, dim otherwise.
    float footAlpha(const EditorView& v) const {
        if (v.tap->hasPending() || v.held) return 1.0f;
        const uint32_t idle = SDL_GetTicks() - v.tap->lastInput();
        return idle < 600 ? 1.0f : std::max(0.4f, 1.0f - (idle - 600) / 1500.0f);
    }

    // The foot: the pending character's cycle, or the groups; then the
    // commit timer as a line shrinking towards the centre.
    void foot(Gfx& g, const EditorView& v) {
        const int y = statusY() - 2;
        const float a = footAlpha(v);
        if (v.tap->hasPending()) {
            const MultiTap& tap = *v.tap;
            const Color bc = ink(buttonColor(pendingButton(v), P), P);
            Font& f = g.font(P.mono, 26), &fb = g.font(P.bold, 34);
            const char* grp = tap.pendingGroup();
            const int n = (int)std::strlen(grp), step = 46;
            int x = mx() - 12;
            for (int i = 0; i < n; ++i, x += step) {
                const bool cur = i == tap.pendingIndex();
                Font& ff = cur ? fb : f;
                g.drawCentered(ff, x + step / 2, y - 8 - ff.lineH() / 2, tap.display(grp[i]), cur ? bc : fade(bc, 0.45f));
                if (cur) g.fillCircle(x + step / 2, y + 22, 3, bc);
            }
        } else {
            const auto hs = hints(v, P);
            for (int size : {20, 18, 16}) {
                Font& f = g.font(P.mono, size), &fb = g.font(P.bold, size);
                const int gap = size * 3 / 2;
                int w = 0;
                for (const Hint& h : hs)
                    w += Gfx::measure(fb, btnLabel(h.b)) + (h.label.empty() ? 10 : 10 + Gfx::measure(f, h.label) + gap);
                const std::string mode = std::string(v.tap->uppercase() ? "ABC " : "") + modeName(v.mode(), false);
                w += Gfx::measure(fb, mode);
                if (w > Gfx::W - 2 * mx() && size > 16) continue;
                int x = mx();
                const int ty = y + 16 - f.lineH() / 2;
                for (const Hint& h : hs) {
                    const Color bc = ink(h.c, P);
                    if (isDpad(h.b)) {
                        g.arrow(x + fb.lineH() / 3.0f, ty + fb.lineH() / 2.0f, fb.lineH() * 0.45f, dirOf(h.b), fade(bc, h.held ? 1 : a));
                        x += fb.lineH() * 2 / 3;
                    } else {
                        x += g.draw(fb, x, ty, btnLabel(h.b), fade(h.held ? P.text : bc, h.held ? 1 : a));
                    }
                    if (h.label.empty()) x += 10;
                    else x += 10 + g.draw(f, x + 10, ty, h.label, fade(P.muted, a)) + gap;
                }
                x = Gfx::W - mx() - Gfx::measure(fb, mode);  // the mode at the right
                g.draw(fb, x, ty, mode, fade(ink(modeColor(v.mode(), P), P), std::max(a, 0.7f)));
                break;
            }
        }
        // Commit timer.
        if (const float t = timerLeft(v); t > 0) {
            const int w = (int)((Gfx::W - 2 * mx()) * t);
            g.fill({mx(), timerY() - 14, w, 2}, ink(buttonColor(pendingButton(v), P), P));
        }
    }

    // A quiet line of button labels and what they do along the foot.
    void footLine(Gfx& g, const std::vector<std::pair<std::vector<Btn>, std::string>>& hs, bool bright) {
        Font& f = g.font(P.mono, 18), &fb = g.font(P.bold, 18);
        const float a = bright ? 1.0f : 0.55f;
        const int gap = 30;
        int x = mx();
        const int ty = statusY() + 14 - f.lineH() / 2;
        for (const auto& [bs, what] : hs) {
            for (Btn b : bs) {
                const Color bc = ink(b == Plus ? P.muted : buttonColor(b, P), P);
                if (isDpad(b)) {
                    g.arrow(x + fb.lineH() / 3.0f, ty + fb.lineH() / 2.0f, fb.lineH() * 0.45f, dirOf(b), fade(bc, a));
                    x += fb.lineH() * 2 / 3 + 6;
                } else {
                    x += g.draw(fb, x, ty, btnLabel(b), fade(bc, a)) + 6;
                }
            }
            x += 4 + g.draw(f, x + 4, ty, what, fade(P.muted, a)) + gap;
        }
    }

    // A small dot breathing at the bottom centre while the page loads.
    void breath(Gfx& g, int y) {
        const float t = 0.5f - 0.5f * std::cos(SDL_GetTicks() / 1000.0f * 3.1416f);
        g.fillCircle(Gfx::W / 2, y, 3 + 3 * t, fade(ink(P.letters, P), 0.4f + 0.6f * t));
    }

    PageLook pageLook() const {
        PageLook l;
        l.selection = [this](Gfx& g, Rect r) {
            g.fill(r, withAlpha(P.letters, P.light ? 26 : 22));
            g.fillCircle(r.x - 6, r.y + r.h / 2.0f, 3, ink(P.letters, P));
        };
        l.scrollbar = [this](Gfx& g, Rect track, Rect thumb) {
            g.fill({track.x + 1, track.y, 1, track.h}, fade(P.muted, 0.25f));
            g.fill({thumb.x, thumb.y, 3, thumb.h}, fade(P.muted, 0.8f));
        };
        l.h1 = P.text, l.h2 = P.text, l.h3 = mix(P.text, P.muted, 0.4f), l.text = mix(P.text, P.muted, 0.15f);
        l.pre = P.muted, l.quote = P.muted, l.quoteBar = fade(P.muted, 0.4f), l.bullet = P.muted;
        l.link = mix(ink(buttonColor(West, P), P), P.text, 0.3f), l.linkSel = P.text, l.marker = fade(P.muted, 0.6f),
        l.markerSel = ink(P.letters, P);
        l.fontPx = 26;
        l.rowGap = 12;
        l.bulletGlyph = "\xC2\xB7";
        return l;
    }

    void prompt(Gfx& g, Rect r, const BrowserView& v) {
        Font& pf = g.font(P.mono, 24);
        int y = r.y + 20;
        for (const std::string& line : wrapCells(v.prompt, std::max(10, r.w / pf.cellW()))) {
            g.printWide(pf, r.x, y, line, P.text);
            y += pf.lineH() + 4;
        }
        y += 30;
        Font& f = g.font(P.mono, 34);
        const int lh = f.lineH() + 10;
        const int rows = v.multiline ? std::clamp((r.y + r.h - 60 - y) / lh, 1, 6) : 1;
        g.fill({r.x, y + rows * lh + 6, r.w, 1}, fade(P.muted, 0.5f));
        std::vector<std::string> masked;
        const EditorView field = maskedField(v, masked);
        if (!v.multiline) fieldTop_ = 0;
        document(g, {r.x, y, r.w, rows * lh}, field, P, {&f, lh, 4, false}, fieldTop_);
        y += rows * lh + 30;
        Font& hf = g.font(P.mono, 18);
        const std::string zr = std::string(btnLabel(ZR)) + " + ";
        std::string hint = "+  send     " + zr + "+  cancel";
        if (v.multiline) hint += std::string("     ") + zr + btnLabel(confirmBtn()) + "  new line";
        if (v.requestBytes >= 0) hint += "     " + std::to_string(v.requestBytes) + " / " + std::to_string(v.maxRequestBytes) + " bytes";
        const Color hc = v.requestBytes > v.maxRequestBytes ? P.commands : whisper();
        g.draw(hf, r.x, y, hint, hc);
    }

    // Lesson results: the headline, then the numbers as calm large type.
    void results(Gfx& g, Rect c, const TutorView& v) {
        const tutor::Result& r = v.result;
        Font& big = g.font(P.mono, 40), &num = g.font(P.bold, 56), &f = g.font(P.mono, 20);
        int y = c.y + 40;
        g.drawCentered(big, Gfx::W / 2, y, r.passed ? "lesson passed" : "not yet: aim for 95% accuracy",
                       ink(r.passed ? P.letters : P.caps, P));
        y += 64;
        if (r.passed && !v.nextFresh.empty()) {
            std::string letters;
            for (char ch : v.nextFresh) letters += std::string(letters.empty() ? "" : " ") + ch;
            g.drawCentered(f, Gfx::W / 2, y, "next, lesson " + std::to_string(v.lesson + 1) + " adds " + letters, P.muted);
        } else if (r.passed && v.lastLesson) {
            g.drawCentered(f, Gfx::W / 2, y, "every letter learned", P.muted);
        }
        y += 80;
        char a[32], b[32], d[32], e[32], u2[48], u3[48];
        std::snprintf(a, sizeof a, "%.0f", r.wpm);
        std::snprintf(b, sizeof b, "%.0f%%", r.accuracy * 100);
        std::snprintf(d, sizeof d, "%.2f", r.presses);
        std::snprintf(e, sizeof e, "%d", r.hints);
        std::snprintf(u2, sizeof u2, "%d wrong", r.errors);
        std::snprintf(u3, sizeof u3, "fewest %.2f", r.minPresses);
        const struct { const char* value; const char* label; const char* sub; } cols[] = {
            {a, "wpm", ""}, {b, "accuracy", u2}, {d, "presses", u3}, {e, "hints", ""}};
        const int w = std::min(c.w, 1000) / 4, x0 = Gfx::W / 2 - 2 * w;
        Font& sf = g.font(P.mono, 16);
        for (int i = 0; i < 4; ++i) {
            g.drawCentered(num, x0 + i * w + w / 2, y, cols[i].value, P.text);
            g.drawCentered(f, x0 + i * w + w / 2, y + 76, cols[i].label, P.muted);
            g.drawCentered(sf, x0 + i * w + w / 2, y + 106, cols[i].sub, whisper());
        }
        const bool aNext = r.passed && !v.lastLesson;
        std::vector<std::pair<std::vector<Btn>, std::string>> hs = {{{confirmBtn()}, aNext ? "next lesson" : "try again"}};
        if (!v.lastLesson) hs.push_back({{backBtn()}, aNext ? "try again" : "next lesson"});
        hs.push_back({{Plus}, "lessons"});
        footLine(g, hs, true);
    }
};

}  // namespace

Skin* makeCalm() { return new Calm; }
