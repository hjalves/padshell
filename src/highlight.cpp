#include "highlight.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

namespace hl {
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

std::vector<gem::Line> markdown(const std::vector<std::string_view>& lines) {
    std::vector<gem::Line> out;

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

// Gemtext: # headings (no space needed), => links (the address as a link,
// the label as text), * items, > quotes and ``` preformatted blocks.
std::vector<gem::Line> gemtext(const std::vector<std::string_view>& lines) {
    std::vector<gem::Line> out;
    bool pre = false;
    for (std::string_view s : lines) {
        gem::Line line;
        line.text = std::string(s);
        Painter p(s.size());
        auto starts = [&](std::string_view m) { return s.substr(0, m.size()) == m; };
        if (starts("```")) {
            pre = !pre;
            p.paint(0, s.size(), look(AnsiStyle::Pre));
        } else if (pre) {
            p.paint(0, s.size(), look(AnsiStyle::Pre));
        } else if (starts("###")) {
            p.paint(0, s.size(), look(AnsiStyle::H3, true));
        } else if (starts("##")) {
            p.paint(0, s.size(), look(AnsiStyle::H2, true));
        } else if (starts("#")) {
            p.paint(0, s.size(), look(AnsiStyle::H1, true));
        } else if (starts("=>")) {
            p.paint(0, 2, look(AnsiStyle::Bullet, true));
            size_t u = 2;
            while (u < s.size() && (s[u] == ' ' || s[u] == '\t')) ++u;
            size_t e = u;
            while (e < s.size() && s[e] != ' ' && s[e] != '\t') ++e;
            p.paint(u, e, look(AnsiStyle::Link));
        } else if (starts("* ")) {
            p.paint(0, 1, look(AnsiStyle::Bullet, true));
        } else if (starts(">")) {
            p.paint(0, 1, look(AnsiStyle::Bullet));
            p.paint(1, s.size(), look(AnsiStyle::Quote));
        }
        line.spans = p.spans();
        out.push_back(std::move(line));
    }
    return out;
}

bool isNumber(std::string_view v) {
    if (v.empty()) return false;
    size_t i = (v[0] == '-' || v[0] == '+') ? 1 : 0;
    if (i + 1 < v.size() && v[i] == '0' && (v[i + 1] == 'x' || v[i + 1] == 'X')) {
        if (i + 2 == v.size()) return false;
        for (size_t k = i + 2; k < v.size(); ++k)
            if (!std::isxdigit((unsigned char)v[k]) && v[k] != '_') return false;
        return true;
    }
    bool digit = false;
    for (; i < v.size(); ++i) {
        if (std::isdigit((unsigned char)v[i])) digit = true;
        else if (v[i] != '.' && v[i] != '_') return false;
    }
    return digit;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}

// INI-style configuration (also .conf, .cfg, .toml, .properties, .env):
// [sections], key names, =/: separators, quoted strings, numbers and
// booleans as values, and # or ; comment lines.
std::vector<gem::Line> config(const std::vector<std::string_view>& lines) {
    std::vector<gem::Line> out;
    for (std::string_view s : lines) {
        gem::Line line;
        line.text = std::string(s);
        Painter p(s.size());
        const size_t i = indentOf(s);
        const std::string_view t = s.substr(i);
        if (t.empty()) {
        } else if (t[0] == '#' || t[0] == ';') {
            p.paint(i, s.size(), look(AnsiStyle::Muted));
        } else if (t[0] == '[') {
            const size_t close = s.rfind(']');
            p.paint(i, close == std::string_view::npos ? s.size() : close + 1, look(AnsiStyle::H1, true));
        } else {
            size_t sep = s.find_first_of("=:", i);
            // "key value" (no separator) as in many .conf files: the first word is the key.
            const size_t space = s.find_first_of(" \t", i);
            bool spaced = false;
            if (sep == std::string_view::npos || (space != std::string_view::npos && space < sep &&
                                                  s.find_first_not_of(" \t", space) < sep)) {
                sep = space;
                spaced = true;
            }
            if (sep == std::string_view::npos) {
                p.paint(i, s.size(), look(AnsiStyle::H2));
            } else {
                size_t keyEnd = sep;
                while (keyEnd > i && (s[keyEnd - 1] == ' ' || s[keyEnd - 1] == '\t')) --keyEnd;
                p.paint(i, keyEnd, look(AnsiStyle::H2));
                if (!spaced) p.paint(sep, sep + 1, look(AnsiStyle::Muted));
                size_t v = sep + 1;
                while (v < s.size() && (s[v] == ' ' || s[v] == '\t')) ++v;
                size_t vEnd = s.size();
                while (vEnd > v && (s[vEnd - 1] == ' ' || s[vEnd - 1] == '\t')) --vEnd;
                // Atmosphère's typed values (u8!0x1, str!payload): the type muted.
                const size_t bang = s.find('!', v);
                if (bang != std::string_view::npos && bang < vEnd && bang - v <= 4 && bang > v) {
                    bool word = true;
                    for (size_t k = v; k < bang; ++k) word = word && std::isalnum((unsigned char)s[k]);
                    if (word) {
                        p.paint(v, bang + 1, look(AnsiStyle::Muted));
                        v = bang + 1;
                    }
                }
                const std::string_view val = s.substr(v, vEnd - v);
                const std::string lv = lower(val);
                if (val.size() >= 2 && (val[0] == '"' || val[0] == '\'') && val.back() == val[0])
                    p.paint(v, vEnd, look(AnsiStyle::Pre));
                else if (isNumber(val))
                    p.paint(v, vEnd, look(AnsiStyle::H3));
                else if (lv == "true" || lv == "false" || lv == "yes" || lv == "no" || lv == "on" || lv == "off")
                    p.paint(v, vEnd, look(AnsiStyle::Emphasis));
            }
        }
        line.spans = p.spans();
        out.push_back(std::move(line));
    }
    return out;
}

// Logs: timestamps muted, severity words coloured (errors red, warnings
// yellow, info blue, debug muted), hex numbers in the digits' colour.
std::vector<gem::Line> log(const std::vector<std::string_view>& lines) {
    std::vector<gem::Line> out;
    for (std::string_view s : lines) {
        gem::Line line;
        line.text = std::string(s);
        Painter p(s.size());
        // Words: letters, digits and _ (so "ERROR:" and "[warn]" match).
        for (size_t i = 0; i < s.size();) {
            if (!std::isalnum((unsigned char)s[i]) && s[i] != '_') {
                ++i;
                continue;
            }
            size_t e = i;
            while (e < s.size() && (std::isalnum((unsigned char)s[e]) || s[e] == '_')) ++e;
            const std::string w = lower(s.substr(i, e - i));
            static const char* bad[] = {"error", "errors", "err", "fatal", "critical", "crit", "panic", "failed",
                                        "fail", "failure", "exception", "abort", "aborted", "emerg", "alert"};
            static const char* warn[] = {"warn", "warning", "warnings"};
            static const char* info[] = {"info", "notice"};
            static const char* quiet[] = {"debug", "trace", "verbose"};
            auto in = [&](const auto& list) {
                for (const char* x : list)
                    if (w == x) return true;
                return false;
            };
            if (in(bad)) p.paint(i, e, look(AnsiStyle::Removed, true));
            else if (in(warn)) p.paint(i, e, look(AnsiStyle::Warning, true));
            else if (in(info)) p.paint(i, e, look(AnsiStyle::Link));
            else if (in(quiet)) p.paint(i, e, look(AnsiStyle::Muted));
            else if (w.size() > 2 && w[0] == '0' && w[1] == 'x' && isNumber(w)) p.paint(i, e, look(AnsiStyle::H3));
            i = e;
        }
        // Timestamps: runs of digits with - : . / T, holding a date (2026-12-12)
        // or a time (17:00:01), and dmesg's [  12.345678].
        for (size_t i = 0; i < s.size();) {
            if (!std::isdigit((unsigned char)s[i]) || (i > 0 && std::isalnum((unsigned char)s[i - 1]))) {
                ++i;
                continue;
            }
            size_t e = i;
            while (e < s.size() && (std::isdigit((unsigned char)s[e]) || std::strchr("-:./T,+Z", s[e]))) ++e;
            while (e > i && !std::isdigit((unsigned char)s[e - 1]) && s[e - 1] != 'Z') --e;
            const std::string_view tok = s.substr(i, e - i);
            const bool date = tok.size() >= 8 && (tok[4] == '-' || tok[4] == '/') && std::isdigit((unsigned char)tok[0]);
            const bool time = tok.find(':') != std::string_view::npos && tok.size() >= 5 &&
                              std::count(tok.begin(), tok.end(), ':') >= 1 && tok.find(':') <= 2;
            if (date || time) p.paint(i, e, look(AnsiStyle::Muted));
            i = std::max(e, i + 1);
        }
        if (s.size() > 2 && s[0] == '[') {  // dmesg
            const size_t close = s.find(']');
            if (close != std::string_view::npos && s.find_first_not_of(" 0123456789.", 1) == close)
                p.paint(0, close + 1, look(AnsiStyle::Muted));
        }
        line.spans = p.spans();
        out.push_back(std::move(line));
    }
    return out;
}

// Diffs and patches: added lines green, removed red, hunk headers as links
// (their function context muted), file headers bold.
std::vector<gem::Line> diff(const std::vector<std::string_view>& lines) {
    std::vector<gem::Line> out;
    bool hunk = false;  // inside a hunk, "--- x" is a removed line, not a file header
    for (std::string_view s : lines) {
        gem::Line line;
        line.text = std::string(s);
        Painter p(s.size());
        auto starts = [&](std::string_view m) { return s.substr(0, m.size()) == m; };
        if (starts("diff ") || starts("Index: ")) {
            hunk = false;
            p.paint(0, s.size(), look(AnsiStyle::H1, true));
        } else if (!hunk && (starts("--- ") || starts("+++ "))) {
            p.paint(0, s.size(), AnsiStyle{AnsiStyle::kDefault, AnsiStyle::kDefault, true, false});
        } else if (starts("@@")) {
            hunk = true;
            const size_t close = s.find("@@", 2);
            const size_t end = close == std::string_view::npos ? s.size() : close + 2;
            p.paint(0, end, look(AnsiStyle::Link));
            p.paint(end, s.size(), look(AnsiStyle::Muted));
        } else if (hunk && starts("+")) {
            p.paint(0, s.size(), look(AnsiStyle::Added));
        } else if (hunk && starts("-")) {
            p.paint(0, s.size(), look(AnsiStyle::Removed));
        } else if (starts("\\")) {
            p.paint(0, s.size(), look(AnsiStyle::Muted));
        } else if (hunk && !starts(" ") && !s.empty()) {
            hunk = false;  // a patch's mail headers or notes after the hunks
        }
        if (!hunk && (starts("index ") || starts("new file") || starts("deleted file") || starts("similarity") ||
                      starts("rename ") || starts("old mode") || starts("new mode")))
            p.paint(0, s.size(), look(AnsiStyle::Muted));
        if (!hunk && starts("commit ")) p.paint(0, s.size(), look(AnsiStyle::Warning));  // git log / git show
        if (!hunk && (starts("From: ") || starts("Subject: ") || starts("Date: ") || starts("Author: ")))
            p.paint(0, s.find(':') + 1, AnsiStyle{AnsiStyle::kDefault, AnsiStyle::kDefault, true, false});
        line.spans = p.spans();
        out.push_back(std::move(line));
    }
    return out;
}

std::vector<std::string_view> splitLines(std::string_view text) {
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
    return lines;
}

}  // namespace

Lang langFor(std::string_view path) {
    const size_t slash = path.find_last_of('/');
    const std::string name = lower(slash == std::string_view::npos ? path : path.substr(slash + 1));
    const size_t dot = name.rfind('.');
    const std::string ext = dot == std::string::npos || dot == 0 ? "" : name.substr(dot + 1);
    if (ext == "md" || ext == "markdown") return Lang::Markdown;
    if (ext == "gmi" || ext == "gemini") return Lang::Gemtext;
    if (ext == "ini" || ext == "conf" || ext == "cfg" || ext == "toml" || ext == "properties" || ext == "env" ||
        name == ".env" || name == ".gitconfig" || name == ".editorconfig")
        return Lang::Config;
    if (ext == "log") return Lang::Log;
    if (ext == "diff" || ext == "patch") return Lang::Diff;
    return Lang::None;
}

std::vector<gem::Line> highlight(Lang lang, std::string_view text) {
    const std::vector<std::string_view> lines = splitLines(text);
    switch (lang) {
        case Lang::Markdown: return markdown(lines);
        case Lang::Gemtext: return gemtext(lines);
        case Lang::Config: return config(lines);
        case Lang::Log: return log(lines);
        case Lang::Diff: return diff(lines);
        case Lang::None: break;
    }
    return gem::parsePlain(text);
}

}  // namespace hl
