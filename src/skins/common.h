// What every skin shares: the current palette (theme with the chosen font),
// the margins, the moving background, and the Gemini page view, which each
// skin styles through a PageLook. Settings live in settings.cpp, the
// backgrounds in backgrounds.cpp and the page view in page.cpp.
#pragma once
#include <SDL.h>

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "family.h"

struct Image;
namespace qr { struct Code; }

namespace fam {

// The current theme's colours with the current font filled in.
const Palette& palette();

// Margins, both settings. The top margin places the top bar's text row; the
// status row sits as far up from the bottom, so the two move together.
int mx();         // side margin
int topY();       // top bar text row
int statusY();    // badges row; timer below it
int focusTop();   // where content starts in focus mode, with no top bar
int timerY();     // commit timer and loading bar, the bottom of the content

// The chosen moving background, in the palette's colours (nothing for "none").
void background(Gfx& g, const Palette& p);

// Deterministic hash of two integers to [0, 1).
inline float hash01(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xFFFFFF) / float(0x1000000);
}

// Coloured quads batched into one geometry call.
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
inline SDL_Color sdl(Color c, float a) { return {c.r, c.g, c.b, (uint8_t)std::clamp(a, 0.0f, 255.0f)}; }

// Convex polygons, filled and stroked (each edge stretched by half the
// width so the corners meet without notches).
struct Pt { float x, y; };
inline void fillPoly(Gfx& g, const std::vector<Pt>& pts, Color c) {
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    const SDL_Color sc{c.r, c.g, c.b, c.a};
    for (Pt p : pts) v.push_back({{p.x, p.y}, sc, {0, 0}});
    for (int i = 1; i + 1 < (int)v.size(); ++i) idx.insert(idx.end(), {0, i, i + 1});
    g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
}
inline void strokePoly(Gfx& g, const std::vector<Pt>& p, float w, Color c, bool closed = true) {
    Mesh m;
    const SDL_Color sc = sdl(c, c.a);
    for (size_t i = 0; i + (closed ? 0 : 1) < p.size(); ++i) {
        Pt a = p[i], b = p[(i + 1) % p.size()];
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.5f) continue;
        const float ex = dx / len * w / 2, ey = dy / len * w / 2;
        m.line(a.x - ex, a.y - ey, b.x + ex, b.y + ey, w, sc, sc);
    }
    m.draw(g);
}
// The outline of a rounded rectangle (radius clamped to half the shorter side).
inline std::vector<Pt> rounded(Rect r, float rad) {
    rad = std::min({rad, r.w / 2.0f, r.h / 2.0f});
    const float cx[4] = {r.x + r.w - rad, r.x + r.w - rad, r.x + rad, r.x + rad};
    const float cy[4] = {r.y + rad, r.y + r.h - rad, r.y + r.h - rad, r.y + rad};
    std::vector<Pt> pts;
    constexpr int kSeg = 8;
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i <= kSeg; ++i) {
            const float a = (c - 1 + i / (float)kSeg) * 1.5707963f;  // -90deg + c*90 .. +90
            pts.push_back({cx[c] + rad * std::cos(a), cy[c] + rad * std::sin(a)});
        }
    return pts;
}

// A rounded rectangle with a one-pixel soft edge (plain geometry isn't
// anti-aliased, which shows on curves).
inline void softRect(Gfx& g, Rect r, float rad, Color c) {
    if (r.w <= 0 || r.h <= 0) return;
    const std::vector<Pt> pts = rounded(r, rad);
    const int n = (int)pts.size();
    const float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f;
    const float ix = (r.w - 1.f) / r.w, iy = (r.h - 1.f) / r.h, ox = (r.w + 1.f) / r.w, oy = (r.h + 1.f) / r.h;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.reserve(2 * n);
    idx.reserve(9 * n);
    for (const Pt& p : pts) {
        v.push_back({{cx + (p.x - cx) * ix, cy + (p.y - cy) * iy}, sdl(c, c.a), {0, 0}});
        v.push_back({{cx + (p.x - cx) * ox, cy + (p.y - cy) * oy}, sdl(c, 0), {0, 0}});
    }
    for (int i = 1; i + 1 < n; ++i) idx.insert(idx.end(), {0, 2 * i, 2 * (i + 1)});
    for (int i = 0; i < n; ++i) {
        const int a = 2 * i, b = 2 * ((i + 1) % n);
        idx.insert(idx.end(), {a, a + 1, b, b, a + 1, b + 1});
    }
    g.geometry(v.data(), (int)v.size(), idx.data(), (int)idx.size());
}

// One hint of a status line: a button and what it types or does, in the
// order the layouts list them (groups in spec order, then space, or the
// commands then the D-pad in navigation mode).
struct Hint {
    Btn b;
    std::string label;  // empty for the first D-pad arrows after the commands
    Color c;            // the button's colour (muted for space)
    bool held;
};
std::vector<Hint> hints(const EditorView& v, const Palette& p);

// The tutor's text split into rows of at most `cols` characters at spaces,
// as (start, end) offsets; and which row holds `pos`.
std::vector<std::pair<size_t, size_t>> tutorRows(const std::string& t, int cols);
int tutorRow(const std::vector<std::pair<size_t, size_t>>& rows, size_t pos);
// Presses of `b` that reach `c` in the letters (1-based), or 0.
int pressesFor(Btn b, char c);

// The home screen in `r`: padshell, the version, and how to reach the apps.
void homeScene(Gfx& g, Rect r, const HomeView& v, const Palette& p);

// The falling words game in `field`: score, level and lives along the top,
// the words, the ground, and the game-over card. The skins draw their own
// frame around it and the status line under it.
void fallScene(Gfx& g, Rect field, const FallView& v, const Palette& p);

// One of the letter-layout games in `field`: its header, its items and the
// game-over card. The skins draw their own frame and the status line.
void gameScene(Gfx& g, Rect field, const GameView& v, const Palette& p);

// The SSH terminal in `r`: where it's connected and its status on a line
// at the top, the cells under it (the remote shell's colours, the theme's
// text and background where the shell uses the defaults), and the cursor.
// Writes the grid that fits into v.layout.
void termScene(Gfx& g, Rect r, const TermView& v, const Palette& p, int fontPx = 20);
// IRC in `r`: the buffers as tabs, the buffer's name and topic, its lines
// (time, nick in its own colour, wrapped text) scrolled by v.scroll, and the
// message being typed at the bottom. Writes v.layout.
void chatScene(Gfx& g, Rect r, const ChatView& v, const Palette& p);
// A nick's colour: one of the button colours, always the same for a nick.
Color nickColor(const std::string& nick, const Palette& p);
// A remote folder in `r`, its hints on the row at `hintsY` (none for -1).
void filesScene(Gfx& g, Rect r, int hintsY, const FilesView& v, const Palette& p);
// An app's help in `r`, its hints (scroll, close) on the row at `hintsY`
// (none for -1).
void helpScene(Gfx& g, Rect r, int hintsY, const HelpView& v, const Palette& p);

// weather: the forecast in `r` (the skin draws the box around it and the
// keys); and one of MET's symbols as an icon in `r`, on a background `bg`.
void weatherScene(Gfx& g, Rect r, const WeatherView& v, const Palette& p);
void weatherIcon(Gfx& g, Rect r, const std::string& symbol, const Palette& p, Color bg);

// --- long lists ---------------------------------------------------------------

// The rows of a list of `n` that show when `fits` do: from `first`, keeping
// `sel` in view (in the middle once the list scrolls).
struct ListWindow {
    int first = 0, count = 0;
    bool above() const { return first > 0; }
    bool below(int n) const { return first + count < n; }
};
ListWindow listWindow(int n, int sel, int fits);
// Arrows at `x` saying the list goes on above `top` and below `bottom`.
void listArrows(Gfx& g, int x, int top, int bottom, bool above, bool below, Color c);

// --- launcher -----------------------------------------------------------------

// How a skin dresses the horizontal launchers (tiles, carousel, dock); the
// skin draws the box around them and the keys under them.
struct LauncherLook {
    // A tile behind its text, in its colour `c`; `on` when selected (with
    // whatever marks the selection).
    std::function<void(Gfx&, Rect, Color c, bool on)> tile;
    // The text on a tile.
    std::function<Color(Color c, bool on)> tileInk;
    // The dock's strip along the bottom.
    std::function<void(Gfx&, Rect)> dock;
    bool upper = false;  // names in capitals
};
// The flat look, which skins start from.
LauncherLook launcherLook(const Palette& p);
// The icon of an app, a game or one of the launcher's own entries ("games",
// "settings", "quit"), by its heading, in the square centred in `r`: lines
// in `c` with one detail in `accent`. False (and nothing drawn) for a name
// without one.
bool appIcon(Gfx& g, Rect r, const std::string& name, Color c, Color accent, const Palette& p);
using ::KeyHints;  // (skin.h)
// Draws v's layout inside `in` (the dock only takes its width: it runs
// along the bottom, over the app; none for the screen's) and returns the
// keys for the status line.
KeyHints launcherScene(Gfx& g, Rect in, const LauncherView& v, const Palette& p, const LauncherLook& look);

// --- Gemini page view ---------------------------------------------------------

// How a skin dresses the shared page view.
struct PageLook {
    int fontPx = 24;
    int rowGap = 6;  // added to the font's line height
    // Draws behind the selected link, over all its visible rows.
    std::function<void(Gfx&, Rect)> selection;
    // The scrollbar: track rect, and the thumb within it.
    std::function<void(Gfx&, Rect track, Rect thumb)> scrollbar;
    Color h1, h2, h3, text, pre, quote, quoteBar, bullet, link, linkSel, marker, markerSel;
    const char* bulletGlyph = "\xE2\x80\xA2";  // •
    const char* linkGlyph = "\xE2\x86\x92";    // →
    bool boldSelected = true;
};

// Lays out and draws the page (text, image or text with a QR code at the
// right), filling v.layout for scrolling and link moves.
void pageView(Gfx& g, Rect r, const BrowserView& v, const Palette& p, const PageLook& look);
// The address of the selected link, shortened in the middle to `cols`
// characters (keeping the host and the end of the path).
std::string shortUrl(const std::string& url, int cols);
bool isWeb(const std::string& url);  // http or https: opens as a QR code
// Splits text into rows of at most `cols` cells (emoji count two).
std::vector<std::string> wrapCells(const std::string& s, int cols);
// The prompt's input field contents, masked with dots when sensitive.
EditorView maskedField(const BrowserView& v, std::vector<std::string>& storage);

// --- Battery and radio ----------------------------------------------------------

// `s` cut to fit `w` pixels, ending in an ellipsis.
std::string fitWidth(Font& f, const std::string& s, int w);
// `s` broken at spaces into at most `maxLines` lines of `w` pixels; the
// last is cut with an ellipsis if it still doesn't fit.
std::vector<std::string> fitLines(Font& f, const std::string& s, int w, int maxLines);
// A small battery: `body` outlined `t` px thick, a nub on its right, and
// filled to `pct` percent in `fill`.
void batteryIcon(Gfx& g, Rect body, int pct, Color outline, Color fill, int t = 2);
// The battery's colour: the symbols green while charging, the commands red
// at 15% or less, else `normal`.
inline Color batteryColor(const Palette& p, int pct, bool charging, Color normal) {
    return charging ? p.symbols : pct <= 15 ? p.commands : normal;
}
// The first station to list when `fit` rows fit, the highlighted one taking
// a second row for its description: keeps the highlighted one in view.
inline int firstStation(int selected, int count, int fit) {
    const int shown = std::max(1, fit - 1);
    if (count <= shown) return 0;
    return std::clamp(selected - (shown - 1), 0, count - shown);
}
// Height of bar `b` of the playing station's level meter, 0 to 1: just
// for life, out of step with each other.
inline float levelBar(int b) {
    const float ph = (float)SDL_GetTicks() / (170.f + 37.f * b) + b * 1.7f;
    return 0.5f + 0.5f * std::sin(ph);
}

}  // namespace fam
