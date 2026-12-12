#include "markdown.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace md {
namespace {

using gem::AnsiSpan;
using gem::AnsiStyle;
using Role = AnsiStyle::Role;

AnsiStyle look(Role r, bool bold = false) {
    AnsiStyle s;
    s.fg = AnsiStyle::kLook | r;
    s.bold = bold;
    return s;
}

// A style per byte, turned into spans at the end.
struct Painter {
    std::vector<AnsiStyle> styles;
    explicit Painter(size_t n) : styles(n) {}
    void paint(size_t from, size_t to, const AnsiStyle& s) {
        for (size_t i = from; i < std::min(to, styles.size()); ++i) styles[i] = s;
    }
    void bold(size_t from, size_t to) {
        for (size_t i = from; i < std::min(to, styles.size()); ++i) styles[i].bold = true;
    }
    std::vector<AnsiSpan> spans() const {
        std::vector<AnsiSpan> out;
        for (size_t i = 0; i < styles.size(); ++i)
            if (i == 0 ? !styles[0].plain() : !(styles[i] == styles[i - 1])) out.push_back({(uint32_t)i, styles[i]});
        return out;
    }
};

size_t indentOf(std::string_view s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return i;
}

// "---", "***", "___" (three or more, spaces allowed), alone on the line.
bool isRule(std::string_view s) {
    char c = 0;
    int n = 0;
    for (char ch : s) {
        if (ch == ' ' || ch == '\t') continue;
        if (ch != '-' && ch != '*' && ch != '_') return false;
        if (c && ch != c) return false;
        c = ch;
        ++n;
    }
    return n >= 3;
}

// The fence (``` or ~~~, three or more) a line opens or closes, or "".
std::string_view fenceOf(std::string_view s) {
    const size_t i = indentOf(s);
    if (i > 3 || i + 3 > s.size() || (s[i] != '`' && s[i] != '~')) return {};
    size_t j = i;
    while (j < s.size() && s[j] == s[i]) ++j;
    return j - i >= 3 ? s.substr(i, j - i) : std::string_view{};
}

// Inline markup from `from` on: code spans, links and images, autolinks,
// bold and emphasis. Doesn't recolour what code spans have taken.
void inlines(std::string_view s, size_t from, Painter& p) {
    std::vector<bool> code(s.size(), false);
    for (size_t i = from; i < s.size();) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            i += 2;
            continue;
        }
        if (s[i] == '`') {
            size_t n = 0;
            while (i + n < s.size() && s[i + n] == '`') ++n;
            const size_t close = s.find(std::string(n, '`'), i + n);
            if (close == std::string_view::npos) {
                i += n;
                continue;
            }
            p.paint(i, close + n, look(AnsiStyle::Pre));
            std::fill(code.begin() + i, code.begin() + close + n, true);
            i = close + n;
            continue;
        }
        ++i;
    }
    for (size_t i = from; i < s.size(); ++i) {
        if (code[i]) continue;
        // [text](url) and ![alt](url): the text as a link, the address muted.
        if (s[i] == '[' || (s[i] == '!' && i + 1 < s.size() && s[i + 1] == '[')) {
            const size_t open = s[i] == '!' ? i + 1 : i;
            const size_t close = s.find(']', open + 1);
            if (close != std::string_view::npos && close + 1 < s.size() && s[close + 1] == '(') {
                const size_t end = s.find(')', close + 2);
                if (end != std::string_view::npos) {
                    p.paint(i, close + 1, look(AnsiStyle::Link));
                    p.paint(close + 1, end + 1, look(AnsiStyle::Muted));
                    i = end;
                    continue;
                }
            }
        }
        // <https://...>
        if (s[i] == '<') {
            const size_t end = s.find('>', i);
            const std::string_view in = s.substr(i + 1, end == std::string_view::npos ? 0 : end - i - 1);
            if (end != std::string_view::npos && in.find("://") != std::string_view::npos &&
                in.find(' ') == std::string_view::npos) {
                p.paint(i, end + 1, look(AnsiStyle::Link));
                i = end;
                continue;
            }
        }
    }
    // **bold** / __bold__, then *emphasis* / _emphasis_ (not inside words for _).
    auto pairs = [&](std::string_view mark, bool strong) {
        for (size_t i = from; i + mark.size() < s.size();) {
            if (code[i] || s.compare(i, mark.size(), mark) != 0) {
                ++i;
                continue;
            }
            const bool under = mark[0] == '_';
            // A single * or _ for emphasis, not one of a ** or __.
            const bool run = (i > 0 && s[i - 1] == mark[0]) || s[i + mark.size()] == mark[0];
            const bool opens = !std::isspace((unsigned char)s[i + mark.size()]) &&
                               !(under && i > 0 && std::isalnum((unsigned char)s[i - 1])) && (strong || !run);
            if (!opens) {
                i += mark.size();
                continue;
            }
            size_t j = i + mark.size();
            size_t close = std::string_view::npos;
            while ((j = s.find(mark, j)) != std::string_view::npos) {
                const bool after = j + mark.size() < s.size() && s[j + mark.size()] == mark[0];
                const bool before = s[j - 1] == mark[0];
                if (!code[j] && !std::isspace((unsigned char)s[j - 1]) && (strong || (!after && !before)) &&
                    !(under && j + mark.size() < s.size() && std::isalnum((unsigned char)s[j + mark.size()]))) {
                    close = j;
                    break;
                }
                j += after ? 2 : 1;
            }
            if (close == std::string_view::npos) {
                i += mark.size();
                continue;
            }
            if (strong) {
                p.bold(i, close + mark.size());
            } else {
                for (size_t k = i; k < close + mark.size(); ++k)
                    if (!code[k] && p.styles[k].fg == AnsiStyle::kDefault) p.styles[k] = look(AnsiStyle::Emphasis, p.styles[k].bold);
            }
            i = close + mark.size();
        }
    };
    pairs("**", true);
    pairs("__", true);
    pairs("*", false);
    pairs("_", false);
}

}  // namespace

bool isMarkdownName(std::string_view name) {
    auto ends = [&](std::string_view ext) {
        if (name.size() <= ext.size()) return false;
        for (size_t i = 0; i < ext.size(); ++i)
            if (std::tolower((unsigned char)name[name.size() - ext.size() + i]) != ext[i]) return false;
        return true;
    };
    return ends(".md") || ends(".markdown");
}

std::vector<gem::Line> highlight(std::string_view text) {
    std::vector<gem::Line> out;
    std::vector<std::string_view> lines;
    for (size_t start = 0; start <= text.size();) {
        size_t nl = text.find('\n', start);
        if (nl == std::string_view::npos) {
            if (start < text.size()) lines.push_back(text.substr(start));
            break;
        }
        std::string_view l = text.substr(start, nl - start);
        if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
        lines.push_back(l);
        start = nl + 1;
    }

    std::string_view fence;      // the open code fence, if any
    bool frontMatter = !lines.empty() && lines[0] == "---";
    for (size_t n = 0; n < lines.size(); ++n) {
        const std::string_view s = lines[n];
        gem::Line line;
        line.text = std::string(s);
        Painter p(s.size());
        if (frontMatter) {  // --- at the top, up to the next ---: metadata
            p.paint(0, s.size(), look(AnsiStyle::Muted));
            if (n > 0 && (s == "---" || s == "...")) frontMatter = false;
        } else if (!fence.empty()) {
            p.paint(0, s.size(), look(AnsiStyle::Pre));
            const std::string_view f = fenceOf(s);
            if (!f.empty() && f[0] == fence[0] && f.size() >= fence.size() &&
                s.find_first_not_of(" \t", indentOf(s) + f.size()) == std::string_view::npos)
                fence = {};
        } else if (const std::string_view f = fenceOf(s); !f.empty()) {
            fence = f;
            p.paint(0, s.size(), look(AnsiStyle::Pre));
        } else if (isRule(s)) {
            p.paint(0, s.size(), look(AnsiStyle::Muted));
        } else {
            size_t i = indentOf(s);
            // # Headings (### and deeper share the third colour).
            size_t hashes = 0;
            while (i + hashes < s.size() && s[i + hashes] == '#') ++hashes;
            if (i <= 3 && hashes >= 1 && hashes <= 6 && (i + hashes == s.size() || s[i + hashes] == ' ')) {
                const Role r = hashes == 1 ? AnsiStyle::H1 : hashes == 2 ? AnsiStyle::H2 : AnsiStyle::H3;
                p.paint(0, s.size(), look(r, true));
                inlines(s, i + hashes, p);
                for (size_t k = 0; k < s.size(); ++k) p.styles[k].bold = true;
            } else {
                // > quotes, possibly nested, before list markers.
                size_t body = i;
                bool quote = false;
                while (body < s.size() && s[body] == '>') {
                    quote = true;
                    p.paint(body, body + 1, look(AnsiStyle::Bullet));
                    ++body;
                    while (body < s.size() && s[body] == ' ') ++body;
                }
                // - * + and 1. 1) list markers, and [ ] / [x] tasks.
                size_t m = body;
                if (m + 1 < s.size() && (s[m] == '-' || s[m] == '*' || s[m] == '+') && s[m + 1] == ' ') {
                    p.paint(m, m + 1, look(AnsiStyle::Bullet, true));
                    body = m + 2;
                } else {
                    while (m < s.size() && std::isdigit((unsigned char)s[m])) ++m;
                    if (m > body && m - body <= 9 && m + 1 < s.size() && (s[m] == '.' || s[m] == ')') && s[m + 1] == ' ') {
                        p.paint(body, m + 1, look(AnsiStyle::Bullet, true));
                        body = m + 2;
                    }
                }
                if (body + 3 <= s.size() && s[body] == '[' && s[body + 2] == ']' &&
                    (s[body + 1] == ' ' || s[body + 1] == 'x' || s[body + 1] == 'X'))
                    p.paint(body, body + 3, look(AnsiStyle::Bullet, true));
                if (quote) p.paint(body, s.size(), look(AnsiStyle::Quote));
                inlines(s, body, p);
            }
        }
        line.spans = p.spans();
        out.push_back(std::move(line));
    }
    return out;
}

}  // namespace md
