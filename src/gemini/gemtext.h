// Gemtext (text/gemini) parsing: one entry per source line.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gem {

// Text style from ANSI SGR escape codes ("\x1b[1;31m"). A colour is
// kDefault, an xterm palette index (0-255) or kRgb | 0xRRGGBB.
struct AnsiStyle {
    static constexpr uint32_t kDefault = 0xFFFFFFFF, kRgb = 0x1000000;
    // kLook | Role: one of the page's own colours (from the skin and theme),
    // for highlighting that follows the theme (e.g. Markdown in files).
    static constexpr uint32_t kLook = 0x2000000;
    enum Role : uint32_t { H1, H2, H3, Link, Pre, Quote, Bullet, Muted, Emphasis, Added, Removed, Warning };
    uint32_t fg = kDefault, bg = kDefault;
    bool bold = false, reverse = false;
    bool plain() const { return fg == kDefault && bg == kDefault && !bold && !reverse; }
    bool operator==(const AnsiStyle&) const = default;
};
// The style from byte `start` of a line's text up to the next span.
struct AnsiSpan {
    uint32_t start;
    AnsiStyle style;
};

// Removes escape sequences from `text` (colours, cursor moves, titles...),
// applying SGR codes to `state`, which carries over to the next line.
// Returns the styled spans, or none if the whole line is plain.
std::vector<AnsiSpan> stripAnsi(std::string& text, AnsiStyle& state);
// 0xRRGGBB for a colour (palette index or RGB); not for kDefault or kLook.
uint32_t ansiRgb(uint32_t colour);

struct Line {
    enum Kind { Text, Link, H1, H2, H3, Item, Quote, Pre };
    Kind kind = Text;
    std::string text;  // display text (link: label, or the URL if none)
    std::string url;   // links only, as written (resolve against the page URL)
    std::vector<AnsiSpan> spans;  // ANSI colours in `text`, if any
};

std::vector<Line> parseGemtext(std::string_view body);
// Plain text: every line as Text, no markup.
std::vector<Line> parsePlain(std::string_view body);

}  // namespace gem
