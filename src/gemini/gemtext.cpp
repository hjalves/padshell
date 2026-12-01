#include "gemtext.h"

#include <algorithm>

namespace gem {
namespace {
std::string_view trimLeft(std::string_view s) {
    while (!s.empty() && (s[0] == ' ' || s[0] == '\t')) s.remove_prefix(1);
    return s;
}
std::string_view trimRight(std::string_view s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

template <class F>
void forEachLine(std::string_view body, F f) {
    size_t start = 0;
    while (start <= body.size()) {
        size_t nl = body.find('\n', start);
        std::string_view line = body.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (nl == std::string_view::npos && line.empty() && start == body.size() && start != 0) break;
        f(line);
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
}
}  // namespace

std::vector<AnsiSpan> stripAnsi(std::string& text, AnsiStyle& st) {
    std::vector<AnsiSpan> spans;
    if (text.find('\x1b') == std::string::npos) {
        if (!st.plain() && !text.empty()) spans.push_back({0, st});
        return spans;
    }
    // Records the current style from byte `at` of the output.
    auto mark = [&](uint32_t at) {
        if (!spans.empty() && spans.back().start == at) spans.back().style = st;
        else if (spans.empty() || !(spans.back().style == st)) spans.push_back({at, st});
    };
    mark(0);
    std::string out;
    out.reserve(text.size());
    const size_t n = text.size();
    for (size_t i = 0; i < n;) {
        const char c = text[i];
        if (c != '\x1b') {
            out += c;
            ++i;
            continue;
        }
        if (i + 1 >= n) break;  // lone ESC at the end
        const char kind = text[i + 1];
        if (kind == '[') {  // CSI: parameters, then a final byte 0x40-0x7E
            size_t j = i + 2;
            while (j < n && !((unsigned char)text[j] >= 0x40 && (unsigned char)text[j] <= 0x7E)) ++j;
            if (j < n && text[j] == 'm') {  // SGR
                std::vector<int> p;
                int v = -1;
                for (size_t k = i + 2; k < j; ++k) {
                    if (text[k] >= '0' && text[k] <= '9') v = (v < 0 ? 0 : v) * 10 + (text[k] - '0');
                    else if (text[k] == ';' || text[k] == ':') p.push_back(std::max(v, 0)), v = -1;
                    else v = -1;  // private markers etc.
                    if (v > 100000) v = 100000;
                }
                p.push_back(std::max(v, 0));  // "\x1b[m" = reset
                for (size_t k = 0; k < p.size(); ++k) {
                    const int a = p[k];
                    if (a == 0) st = AnsiStyle{};
                    else if (a == 1) st.bold = true;
                    else if (a == 22) st.bold = false;
                    else if (a == 7) st.reverse = true;
                    else if (a == 27) st.reverse = false;
                    else if (a >= 30 && a <= 37) st.fg = a - 30;
                    else if (a >= 90 && a <= 97) st.fg = a - 90 + 8;
                    else if (a == 39) st.fg = AnsiStyle::kDefault;
                    else if (a >= 40 && a <= 47) st.bg = a - 40;
                    else if (a >= 100 && a <= 107) st.bg = a - 100 + 8;
                    else if (a == 49) st.bg = AnsiStyle::kDefault;
                    else if (a == 38 || a == 48) {  // 256 colours (;5;n) or RGB (;2;r;g;b)
                        uint32_t col = AnsiStyle::kDefault;
                        if (k + 2 < p.size() && p[k + 1] == 5) {
                            col = (uint32_t)std::min(p[k + 2], 255);
                            k += 2;
                        } else if (k + 4 < p.size() && p[k + 1] == 2) {
                            auto c8 = [](int x) { return (uint32_t)std::clamp(x, 0, 255); };
                            col = AnsiStyle::kRgb | c8(p[k + 2]) << 16 | c8(p[k + 3]) << 8 | c8(p[k + 4]);
                            k += 4;
                        } else {
                            k = p.size();  // malformed: ignore the rest
                        }
                        (a == 38 ? st.fg : st.bg) = col;
                    }
                }
                mark((uint32_t)out.size());
            }
            i = j + 1;
        } else if (kind == ']' || kind == 'P' || kind == '_' || kind == '^') {  // OSC, DCS...: up to BEL or the ST sequence (ESC backslash)
            size_t j = i + 2;
            while (j < n && text[j] != '\x07' && !(text[j] == '\x1b' && j + 1 < n && text[j + 1] == '\\')) ++j;
            i = j < n && text[j] == '\x07' ? j + 1 : j + 2;
        } else {  // other escapes: intermediate bytes (0x20-0x2F), then a final byte
            size_t j = i + 1;
            while (j < n && (unsigned char)text[j] >= 0x20 && (unsigned char)text[j] <= 0x2F) ++j;
            i = j + 1;
        }
    }
    text = std::move(out);
    // Drop spans with nothing after them, and all spans if the line is plain.
    while (!spans.empty() && spans.back().start >= text.size()) spans.pop_back();
    bool any = false;
    for (const AnsiSpan& s : spans) any |= !s.style.plain();
    if (!any) spans.clear();
    return spans;
}

uint32_t ansiRgb(uint32_t c) {
    if (c & AnsiStyle::kRgb) return c & 0xFFFFFF;
    // The 16 basic colours, saturated to hold up on TVs.
    static const uint32_t basic[16] = {0x000000, 0xE0302F, 0x3AC43A, 0xD7B000, 0x3B78FF, 0xC83AD6, 0x18B8C8, 0xC8C8C8,
                                       0x767676, 0xFF5C57, 0x5AF78E, 0xF3F99D, 0x6AB0FF, 0xFF6AC1, 0x9AEDFE, 0xFFFFFF};
    if (c < 16) return basic[c];
    if (c < 232) {  // 6x6x6 cube
        static const uint32_t lv[6] = {0, 95, 135, 175, 215, 255};
        c -= 16;
        return lv[c / 36] << 16 | lv[c / 6 % 6] << 8 | lv[c % 6];
    }
    const uint32_t g = 8 + 10 * (std::min<uint32_t>(c, 255) - 232);  // greys
    return g << 16 | g << 8 | g;
}

std::vector<Line> parseGemtext(std::string_view body) {
    std::vector<Line> out;
    bool pre = false;
    AnsiStyle preStyle;  // carried across the lines of a preformatted block
    forEachLine(body, [&](std::string_view l) {
        if (l.rfind("```", 0) == 0) {
            pre = !pre;  // the toggle line itself (and its alt text) is not shown
            preStyle = AnsiStyle{};
            return;
        }
        Line line;
        if (pre) {
            line.kind = Line::Pre;
            line.text = std::string(l);
        } else if (l.rfind("=>", 0) == 0) {
            std::string_view rest = trimLeft(l.substr(2));
            size_t sp = rest.find_first_of(" \t");
            line.kind = Line::Link;
            line.url = std::string(rest.substr(0, sp));
            std::string_view label = sp == std::string_view::npos ? std::string_view() : trimRight(trimLeft(rest.substr(sp)));
            line.text = label.empty() ? line.url : std::string(label);
            if (line.url.empty()) line.kind = Line::Text;  // "=>" with nothing after it
        } else if (l.rfind("###", 0) == 0) {
            line.kind = Line::H3;
            line.text = std::string(trimRight(trimLeft(l.substr(3))));
        } else if (l.rfind("##", 0) == 0) {
            line.kind = Line::H2;
            line.text = std::string(trimRight(trimLeft(l.substr(2))));
        } else if (l.rfind("#", 0) == 0) {
            line.kind = Line::H1;
            line.text = std::string(trimRight(trimLeft(l.substr(1))));
        } else if (l.rfind("* ", 0) == 0) {
            line.kind = Line::Item;
            line.text = std::string(trimRight(l.substr(2)));
        } else if (l.rfind(">", 0) == 0) {
            line.kind = Line::Quote;
            line.text = std::string(trimRight(trimLeft(l.substr(1))));
        } else {
            line.text = std::string(trimRight(l));
        }
        AnsiStyle fresh;
        line.spans = stripAnsi(line.text, line.kind == Line::Pre ? preStyle : fresh);
        if (line.kind == Line::Link && line.text.empty()) line.text = line.url;
        out.push_back(std::move(line));
    });
    return out;
}

std::vector<Line> parsePlain(std::string_view body) {
    std::vector<Line> out;
    AnsiStyle st;  // like a terminal: colours carry from line to line
    forEachLine(body, [&](std::string_view l) {
        Line line{Line::Text, std::string(trimRight(l)), {}, {}};
        line.spans = stripAnsi(line.text, st);
        out.push_back(std::move(line));
    });
    return out;
}

}  // namespace gem
