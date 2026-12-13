// The Gemini page view every skin shares: laying the page out into rows
// (wrapped at spaces, links marked, preformatted lines clipped), ANSI
// colours, smooth scrolling, the QR code for web links and image pages.
// Skins dress it through a PageLook. Also the status-line hints list.
#include <algorithm>
#include <map>
#include <tuple>

#include "../image.h"
#include "../qr.h"
#include "../term.h"
#include "common.h"

namespace fam {
namespace {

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
std::vector<std::pair<size_t, size_t>> wrapRanges(const std::string& s, int cols) {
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

std::string clipCells(const std::string& s, int cols) {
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

bool external(const std::string& url) {
    size_t colon = url.find(':');
    if (colon == std::string::npos || url.find('/') < colon) return false;  // relative
    std::string scheme = url.substr(0, colon);
    return scheme != "gemini" && scheme != "about";
}

// Draws a row of a line with ANSI colours: segments between span starts in
// their colours, backgrounds filling their cells. `def` is the line's usual
// colour, used where no colour is set.
void styledRow(Gfx& g, Font& f, Font& fb, int x, int y, int ty, int lh, const PageRow& row,
               const std::vector<gem::AnsiSpan>& spans, Color def, const Palette& P, const PageLook& look) {
    // Text colours are darkened on light themes (as elsewhere); backgrounds are not.
    // The theme's colours (kLook), picked to tell highlighted parts apart:
    // the page's where they differ enough, the editor's character colours
    // where they don't.
    const term::Colors tuned = P.light ? term::Colors::TunedLight : term::Colors::TunedDark;
    auto colour = [&](uint32_t c, bool bold, bool text) {
        using A = gem::AnsiStyle;
        if ((c & A::kLook) && !(c & A::kRgb)) {
            switch (c & ~A::kLook) {
                case A::H1: return look.h1;
                case A::H2: return ink(P.chr[0], P);
                case A::H3: return ink(P.chr[1], P);
                case A::Link: return look.link;
                case A::Pre: return ink(P.chr[3], P);
                case A::Quote: return look.quote;
                case A::Bullet: return look.bullet;
                case A::Emphasis: return ink(P.chr[5], P);
                // Green, red and yellow that read on every theme: the terminal's.
                case A::Added: return term::ansiColor(tuned, 2);
                case A::Removed: return term::ansiColor(tuned, 1);
                case A::Warning: return term::ansiColor(tuned, 3);
                default: return P.muted;
            }
        }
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

// A QR code at the right of the page area, as big as fits (up to 12 px a
// module), with the light quiet zone of four modules that scanners need.
// Dark modules on light whatever the theme, since many phones don't read
// inverted codes. Returns the width taken, gap included; 0 if it would be
// too small to scan.
int qrView(Gfx& g, Rect r, const qr::Code& code, const Palette& P) {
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

// An image page: the picture fitted to the page area and centred, enlarged
// at most twice (small images stay crisp enough).
void imageView(Gfx& g, Rect r, const Image& im, BrowserLayout* layout, const Palette& P) {
    if (layout) *layout = BrowserLayout{};  // nothing to scroll or select
    const SDL_Surface* s = im.surface;
    const double k = std::min({(double)r.w / s->w, (double)r.h / s->h, 2.0 * im.srcW / s->w});
    const int w = std::max(1, (int)(s->w * k)), h = std::max(1, (int)(s->h * k));
    const Rect dst{r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
    g.fill({dst.x - 2, dst.y - 2, w + 4, h + 4}, P.surface);  // edge for images matching the background
    g.image(dst, im.surface, im.id);
}

}  // namespace

std::vector<std::string> wrapCells(const std::string& s, int cols) {
    std::vector<std::string> out;
    for (auto [o, n] : wrapRanges(s, cols)) out.push_back(s.substr(o, n));
    return out;
}

bool isWeb(const std::string& url) { return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0; }

std::string shortUrl(const std::string& url, int cols) {
    const int len = (int)utf8::length(url);
    if (len <= cols) return url;
    const int head = (cols - 1) * 2 / 5, tail = cols - 1 - head;
    return url.substr(0, utf8::offset(url, head)) + "\xE2\x80\xA6" + url.substr(utf8::offset(url, len - tail));
}

EditorView maskedField(const BrowserView& v, std::vector<std::string>& storage) {
    EditorView field = v.field;
    if (v.sensitive) {
        storage.clear();
        for (const auto& l : *field.lines) {
            std::string m;
            for (size_t n = utf8::length(l); n > 0; --n) m += "\xE2\x80\xA2";
            storage.push_back(m);
        }
        field.lines = &storage;
    }
    return field;
}

void pageView(Gfx& g, Rect r, const BrowserView& v, const Palette& P, const PageLook& look) {
    if (v.image) {
        imageView(g, r, *v.image, v.layout, P);
        return;
    }
    if (v.qr) r.w -= qrView(g, r, *v.qr, P);
    Font& f = g.font(P.mono, look.fontPx);
    Font& fb = g.font(P.bold, look.fontPx);
    const int lh = f.lineH() + look.rowGap;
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
    // The selected link's highlight, behind all its rows.
    int selFirst = -1, selLast = -1;
    for (int k = top; k < (int)rows.size() && k <= top + visible; ++k)
        if (rows[k].link >= 0 && rows[k].link == v.selected) {
            if (selFirst < 0) selFirst = k;
            selLast = k;
        }
    if (selFirst >= 0 && look.selection)
        look.selection(g, {r.x - 12, r.y + (selFirst - top) * lh - offset, r.w + 12, (selLast - selFirst + 1) * lh});
    for (int k = top; k < (int)rows.size() && k <= top + visible; ++k) {
        const PageRow& row = rows[k];
        const int y = r.y + (k - top) * lh - offset;
        const int ty = y + (lh - f.lineH()) / 2;
        const int x = r.x;
        using K = gem::Line::Kind;
        const bool sel = row.link >= 0 && row.link == v.selected;
        // ANSI colours in text, list items, quotes and preformatted lines.
        const auto& spans = (*v.lines)[row.line].spans;
        auto body = [&](int bx, Color def) {
            if (spans.empty()) g.printWide(f, bx, ty, row.text, def);
            else styledRow(g, f, fb, bx, y, ty, lh, row, spans, def, P, look);
        };
        switch (row.kind) {
            case K::H1: g.printWide(fb, x, ty, row.text, look.h1); break;
            case K::H2: g.printWide(fb, x, ty, row.text, look.h2); break;
            case K::H3: g.printWide(fb, x, ty, row.text, look.h3); break;
            case K::Pre: body(x, look.pre); break;
            case K::Quote:
                g.fill({x + f.cellW() / 2 - 1, y, 3, lh}, look.quoteBar);
                body(x + 2 * f.cellW(), look.quote);
                break;
            case K::Item:
                if (row.first) g.printWide(f, x, ty, look.bulletGlyph, look.bullet);
                body(x + 2 * f.cellW(), look.text);
                break;
            case K::Link:
                if (row.first) g.printWide(f, x, ty, look.linkGlyph, sel ? look.markerSel : look.marker);
                g.printWide(sel && look.boldSelected ? fb : f, x + 2 * f.cellW(), ty, row.text, sel ? look.linkSel : look.link);
                break;
            default: body(x, look.text); break;
        }
    }
    SDL_RenderSetClipRect(g.sdl(), nullptr);

    // Scrollbar.
    if ((int)rows.size() > visible && look.scrollbar) {
        const int h = r.h;
        const int thumbH = std::max(24, h * visible / (int)rows.size());
        const int thumbY = r.y + (int)((h - thumbH) * (v.scroll / std::max(1, (int)rows.size() - visible)));
        look.scrollbar(g, {r.x + r.w + 8, r.y, 3, h}, {r.x + r.w + 8, thumbY, 3, thumbH});
    }
    if (v.loading && (!v.lines || v.lines->empty())) g.draw(f, r.x, r.y, "loading\xE2\x80\xA6", P.muted);
}

// --- status-line hints ----------------------------------------------------------

std::vector<Hint> hints(const EditorView& v, const Palette& p) {
    std::vector<Hint> out;
    const bool commands = v.mode() == MultiTap::Mode::Commands;
    if (commands && v.commands) {
        for (const auto& [b, label] : *v.commands) out.push_back({b, label, buttonColor(b, p), (v.held & b) != 0});
        return out;
    }
    for (int i = 0; i < 8; ++i) {
        const Btn b = specOrder()[i];
        std::string label;
        if (commands) {
            if (const auto* c = commandFor(b)) label = c->label;
            else continue;
        } else {
            label = groupText(*v.tap, groupFor(v.mode(), b)->chars);
        }
        out.push_back({b, label, buttonColor(b, p), (v.held & b) != 0});
    }
    if (v.mode() == MultiTap::Mode::Letters) out.push_back({R, "space", p.muted, (v.held & R) != 0});
    if (commands)
        for (Btn b : {DLeft, DUp, DDown, DRight})
            out.push_back({b, b == DRight ? "move cursor" : "", buttonColor(b, p), (v.held & b) != 0});
    return out;
}

// --- tutor -----------------------------------------------------------------------

std::vector<std::pair<size_t, size_t>> tutorRows(const std::string& t, int cols) {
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
    return rows;
}

int tutorRow(const std::vector<std::pair<size_t, size_t>>& rows, size_t pos) {
    int cur = 0;
    while (cur + 1 < (int)rows.size() && pos >= rows[cur].second) ++cur;
    return cur;
}

int pressesFor(Btn b, char c) {
    if (const auto* gr = groupFor(MultiTap::Mode::Letters, b))
        for (int i = 0; gr->chars[i]; ++i)
            if (gr->chars[i] == c) return i + 1;
    return 0;
}

// --- Battery and radio ----------------------------------------------------------

// Both search for the cut with a few measurements (widths only grow with
// length), not one per character: a radio title can be hundreds of
// characters, and they run every frame.
namespace {
// Remembered results: measuring is slow on the Switch (a few long strings
// can take a frame's time), and the same text is fitted every frame.
struct FitKey {
    const Font* f;
    int w, lines;
    std::string s;
    bool operator<(const FitKey& o) const { return std::tie(f, w, lines, s) < std::tie(o.f, o.w, o.lines, o.s); }
};
std::map<FitKey, std::vector<std::string>> g_fits;
std::vector<std::string>* cachedFit(const FitKey& k) {
    auto it = g_fits.find(k);
    return it == g_fits.end() ? nullptr : &it->second;
}
void rememberFit(FitKey k, std::vector<std::string> v) {
    if (g_fits.size() >= 256) g_fits.clear();
    g_fits.emplace(std::move(k), std::move(v));
}
}  // namespace

static std::string fitWidthUncached(Font& f, const std::string& s, int w);

std::string fitWidth(Font& f, const std::string& s, int w) {
    const FitKey key{&f, w, 0, s};
    if (auto* hit = cachedFit(key)) return hit->front();
    std::string out = fitWidthUncached(f, s, w);
    rememberFit(key, {out});
    return out;
}

static std::string fitWidthUncached(Font& f, const std::string& s, int w) {
    if (Gfx::measure(f, s) <= w) return s;
    // Where each codepoint starts; keep the longest prefix that fits with "…".
    std::vector<size_t> starts;
    for (size_t i = 0; i < s.size(); ++i)
        if (((unsigned char)s[i] & 0xC0) != 0x80) starts.push_back(i);
    size_t lo = 0, hi = starts.size();  // prefix of starts[k] bytes; 0 always "fits"
    while (lo + 1 < hi) {
        const size_t mid = (lo + hi) / 2;
        if (Gfx::measure(f, s.substr(0, starts[mid]) + "\xE2\x80\xA6") <= w) lo = mid;
        else hi = mid;
    }
    return s.substr(0, lo < starts.size() ? starts[lo] : s.size()) + "\xE2\x80\xA6";
}

std::vector<std::string> fitLines(Font& f, const std::string& s, int w, int maxLines) {
    const FitKey key{&f, w, maxLines, s};
    if (auto* hit = cachedFit(key)) return *hit;
    std::vector<std::string> out;
    std::string rest = s;
    while (!rest.empty() && (int)out.size() < maxLines) {
        std::string line = rest;
        if ((int)out.size() + 1 < maxLines && Gfx::measure(f, rest) > w) {
            // The longest prefix that fits, ending before a space.
            std::vector<size_t> spaces;
            for (size_t i = 1; i < rest.size(); ++i)
                if (rest[i] == ' ') spaces.push_back(i);
            size_t lo = 0, hi = spaces.size() + 1;  // lo: count of spaces known to fit (0: none)
            while (lo + 1 < hi) {
                const size_t mid = (lo + hi) / 2;
                if (Gfx::measure(f, rest.substr(0, spaces[mid - 1])) <= w) lo = mid;
                else hi = mid;
            }
            if (lo > 0) line = rest.substr(0, spaces[lo - 1]);
        }
        rest = line.size() < rest.size() ? rest.substr(line.size() + 1) : "";
        out.push_back(fitWidth(f, line, w));
    }
    rememberFit(key, out);
    return out;
}

ListWindow listWindow(int n, int sel, int fits) {
    ListWindow w;
    w.count = std::max(0, std::min(n, std::max(1, fits)));
    w.first = std::clamp(sel - (w.count - 1) / 2, 0, std::max(0, n - w.count));
    return w;
}

void listArrows(Gfx& g, int x, int top, int bottom, bool above, bool below, Color c) {
    if (above) g.arrow((float)x, top - 10.0f, 9, Dir::Up, c);
    if (below) g.arrow((float)x, bottom + 10.0f, 9, Dir::Down, c);
}

void batteryIcon(Gfx& g, Rect b, int pct, Color outline, Color fill, int t) {
    g.fill({b.x, b.y, b.w, t}, outline);
    g.fill({b.x, b.y + b.h - t, b.w, t}, outline);
    g.fill({b.x, b.y, t, b.h}, outline);
    g.fill({b.x + b.w - t, b.y, t, b.h}, outline);
    g.fill({b.x + b.w, b.y + b.h / 4, std::max(2, t * 2), b.h - b.h / 2}, outline);
    const int in = 2 * t;
    g.fill({b.x + in, b.y + in, std::max(1, (b.w - 2 * in) * std::clamp(pct, 0, 100) / 100), b.h - 2 * in}, fill);
}

}  // namespace fam
