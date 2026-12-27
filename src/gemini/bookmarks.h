// The browser's bookmarks: a gemtext file with a link per bookmark, in
// groups under its headings (## or ###). The file can also be written by
// hand: every other line (notes, a # title, blank lines) stays where it is
// when bookmarks change.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace gem {

class Bookmarks {
public:
    static Bookmarks parse(std::string_view text);
    std::string str() const;  // the file

    // Bookmarks are numbered from 0 in the file's order, over all groups.
    int count() const;
    const std::string& url(int n) const { return lines_[lineOf(n)].url; }
    const std::string& name(int n) const { return lines_[lineOf(n)].text; }
    int find(const std::string& url) const;  // the first with this URL, or -1

    // Adds a bookmark after the ones in no group, which come first.
    int add(const std::string& url, const std::string& name);
    void remove(int n);
    void rename(int n, const std::string& name);  // no name: its URL
    // One step up or down: past the next bookmark, or past a group's heading
    // and so into the group. Returns its number afterwards.
    int move(int n, int dir);

    bool grouped(int n) const { return groupLine(n) >= 0; }
    std::string group(int n) const;  // the name of its group, or ""
    // Puts a bookmark in the group with this name, made at the end if there
    // is none. Returns the bookmark's number afterwards.
    int moveToGroup(int n, const std::string& group);
    void renameGroup(int n, const std::string& name);  // the bookmark's group
    // Removes its group's heading: the group's bookmarks join the one above.
    void removeGroup(int n);

    // The list for the home page, as gemtext: links and ### headings.
    std::string page() const;

    bool operator==(const Bookmarks&) const = default;

private:
    struct Line {
        enum Kind { Other, Link, Group };
        Kind kind = Other;
        std::string raw;        // as in the file
        std::string text, url;  // a bookmark's name and URL, or a group's name
        bool operator==(const Line&) const = default;
    };
    static Line link(const std::string& url, const std::string& name);
    static Line heading(const std::string& name);
    int lineOf(int n) const;      // the line of bookmark n
    int numberAt(int line) const;  // the bookmark on that line
    int groupLine(int n) const;   // the heading over bookmark n, or -1

    std::vector<Line> lines_;
};

}  // namespace gem
