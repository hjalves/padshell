#include "bookmarks.h"

#include <algorithm>

#include "gemtext.h"

namespace gem {

Bookmarks Bookmarks::parse(std::string_view text) {
    Bookmarks b;
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.remove_prefix(3);
    bool pre = false;
    while (!text.empty()) {
        const size_t nl = text.find('\n');
        std::string_view raw = text.substr(0, nl);
        text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        Line line;
        line.raw = std::string(raw);
        if (raw.rfind("```", 0) == 0) {
            pre = !pre;
        } else if (!pre && !raw.empty()) {
            const gem::Line l = parseGemtext(raw).front();
            if (l.kind == gem::Line::Link) line.kind = Line::Link, line.text = l.text, line.url = l.url;
            else if ((l.kind == gem::Line::H2 || l.kind == gem::Line::H3) && !l.text.empty())
                line.kind = Line::Group, line.text = l.text;
        }
        b.lines_.push_back(std::move(line));
    }
    // A block left open would swallow whatever is added after it.
    if (pre) b.lines_.push_back({Line::Other, "```", "", ""});
    return b;
}

std::string Bookmarks::str() const {
    std::string s;
    for (const Line& l : lines_) s += l.raw + "\n";
    return s;
}

Bookmarks::Line Bookmarks::link(const std::string& url, const std::string& name) {
    const std::string& text = name.empty() ? url : name;
    return {Line::Link, "=> " + url + " " + text, text, url};
}

Bookmarks::Line Bookmarks::heading(const std::string& name) { return {Line::Group, "## " + name, name, ""}; }

int Bookmarks::count() const {
    return (int)std::count_if(lines_.begin(), lines_.end(), [](const Line& l) { return l.kind == Line::Link; });
}

int Bookmarks::lineOf(int n) const {
    for (int i = 0; i < (int)lines_.size(); ++i)
        if (lines_[i].kind == Line::Link && n-- == 0) return i;
    return -1;
}

int Bookmarks::numberAt(int line) const {
    return (int)std::count_if(lines_.begin(), lines_.begin() + line, [](const Line& l) { return l.kind == Line::Link; });
}

int Bookmarks::groupLine(int n) const {
    int i = lineOf(n);
    while (i >= 0 && lines_[i].kind != Line::Group) --i;
    return i;
}

int Bookmarks::find(const std::string& url) const {
    int n = 0;
    for (const Line& l : lines_)
        if (l.kind == Line::Link) {
            if (l.url == url) return n;
            ++n;
        }
    return -1;
}

int Bookmarks::add(const std::string& url, const std::string& name) {
    // After the last bookmark before the first group, or else after whatever
    // the file starts with.
    int at = 0;
    bool afterLink = false;
    for (int i = 0; i < (int)lines_.size() && lines_[i].kind != Line::Group; ++i) {
        const bool isLink = lines_[i].kind == Line::Link;
        if (isLink || (!afterLink && !lines_[i].raw.empty())) at = i + 1;
        afterLink |= isLink;
    }
    lines_.insert(lines_.begin() + at, link(url, name));
    return numberAt(at);
}

void Bookmarks::remove(int n) { lines_.erase(lines_.begin() + lineOf(n)); }

void Bookmarks::rename(int n, const std::string& name) {
    Line& l = lines_[lineOf(n)];
    l = link(l.url, name);
}

int Bookmarks::move(int n, int dir) {
    const int from = lineOf(n), size = (int)lines_.size();
    int to = from + dir;
    while (to >= 0 && to < size && lines_[to].kind == Line::Other) to += dir;
    if (to < 0 || to >= size) return n;
    // Up past a heading: to the end of the group above, before the blank
    // lines that separate the two.
    if (dir < 0 && lines_[to].kind == Line::Group)
        while (to > 0 && lines_[to - 1].raw.empty()) --to;
    const Line l = lines_[from];
    lines_.erase(lines_.begin() + from);
    lines_.insert(lines_.begin() + to, l);  // down: after what was at `to`
    return numberAt(to);
}

std::string Bookmarks::group(int n) const {
    const int g = groupLine(n);
    return g < 0 ? "" : lines_[g].text;
}

int Bookmarks::moveToGroup(int n, const std::string& group) {
    const int from = lineOf(n);
    const Line l = lines_[from];
    lines_.erase(lines_.begin() + from);
    int at = 0;
    while (at < (int)lines_.size() && !(lines_[at].kind == Line::Group && lines_[at].text == group)) ++at;
    if (at == (int)lines_.size()) {
        if (!lines_.empty() && !lines_.back().raw.empty()) lines_.push_back({});
        lines_.push_back(heading(group));
        at = (int)lines_.size();
    } else {  // after the group's last bookmark
        int last = at;
        for (int i = at + 1; i < (int)lines_.size() && lines_[i].kind != Line::Group; ++i)
            if (lines_[i].kind == Line::Link) last = i;
        at = last + 1;
    }
    lines_.insert(lines_.begin() + at, l);
    return numberAt(at);
}

void Bookmarks::renameGroup(int n, const std::string& name) {
    if (const int g = groupLine(n); g >= 0) lines_[g] = heading(name);
}

void Bookmarks::removeGroup(int n) {
    if (const int g = groupLine(n); g >= 0) lines_.erase(lines_.begin() + g);
}

std::string Bookmarks::page() const {
    std::string s;
    for (const Line& l : lines_) {
        if (l.kind == Line::Link) s += "=> " + l.url + " " + l.text + "\n";
        else if (l.kind == Line::Group) s += "\n### " + l.text + "\n";
    }
    return s;
}

}  // namespace gem
