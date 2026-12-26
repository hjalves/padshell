#include "gempub.h"

#include <algorithm>
#include <cctype>

#include "gemtext.h"

namespace gem {
namespace {

std::string trim(std::string_view s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string_view::npos ? std::string() : std::string(s.substr(a, b - a + 1));
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)std::tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

std::string percentDecode(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const int hi = s[i] == '%' && i + 2 < s.size() ? hexDigit(s[i + 1]) : -1;
        const int lo = hi >= 0 ? hexDigit(s[i + 2]) : -1;
        if (lo >= 0) {
            out += (char)(hi << 4 | lo);
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// "./book/../index.gmi" -> "index.gmi"
std::string cleanPath(const std::string& path) {
    const std::string p = removeDotSegments("/" + path);
    return p.substr(std::min(p.size(), p.find_first_not_of('/')));
}

}  // namespace

bool Gempub::isBookName(std::string_view name) {
    constexpr std::string_view ext = ".gpub";
    return name.size() > ext.size() &&
           std::equal(ext.begin(), ext.end(), name.end() - ext.size(),
                      [](char a, char b) { return a == (char)std::tolower((unsigned char)b); });
}

std::shared_ptr<const Gempub> Gempub::open(std::string data, std::string& error) {
    auto book = std::make_shared<Gempub>();
    if (!book->zip_.open(std::move(data))) {
        error = "It isn't a Gempub book, or it's damaged (not a ZIP archive).";
        return nullptr;
    }
    std::string text;
    if (book->zip_.has("metadata.txt")) {
        if (!book->read("metadata.txt", text, error)) return nullptr;
        if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
        for (size_t at = 0; at < text.size();) {
            const size_t nl = std::min(text.find('\n', at), text.size());
            const std::string_view line = std::string_view(text).substr(at, nl - at);
            if (const size_t colon = line.find(':'); colon != std::string_view::npos)
                book->meta_.emplace_back(trim(line.substr(0, colon)), trim(line.substr(colon + 1)));
            at = nl + 1;
        }
    }
    book->title_ = book->meta("title");
    // The index named in the metadata, else the one at the root.
    std::string index = cleanPath(book->meta("index"));
    if (!book->zip_.has(index)) index = cleanPath(percentDecode(index));
    if (!book->zip_.has(index)) index = "index.gmi";
    if (!book->zip_.has(index)) {
        error = "It isn't a valid Gempub book: it has no index page.";
        return nullptr;
    }
    book->index_ = index;
    book->indexUrl_ = urlFor(index);
    if (!book->read(index, text, error)) return nullptr;
    const Url base = Url::parse(book->indexUrl_);
    for (const Line& l : parseGemtext(text)) {
        if (l.kind != Line::Link) continue;
        const std::string file = book->fileFor(base.resolve(l.url));
        if (file.empty() || file == index) continue;
        const std::string url = urlFor(file);
        if (std::find(book->order_.begin(), book->order_.end(), url) == book->order_.end()) book->order_.push_back(url);
    }
    return book;
}

std::string Gempub::meta(std::string_view key) const {
    for (const auto& [k, v] : meta_)
        if (k == key) return v;
    return "";
}

std::string Gempub::urlFor(const std::string& file) {
    std::string url = "gpub:///";
    for (size_t at = 0; at <= file.size();) {
        const size_t slash = std::min(file.find('/', at), file.size());
        url += percentEncode(std::string_view(file).substr(at, slash - at));
        if (slash < file.size()) url += '/';
        at = slash + 1;
    }
    return url;
}

std::string Gempub::fileFor(const Url& url) const {
    if (url.scheme != "gpub") return "";
    const std::string path = cleanPath(percentDecode(url.path));
    const std::string dir = index_.substr(0, index_.rfind('/') + 1);  // "" at the root
    for (const std::string& p : {path, dir + path}) {
        if (zip_.has(p)) return p;
        const std::string inside = (p.empty() || p.back() == '/' ? p : p + "/") + "index.gmi";
        if (zip_.has(inside)) return inside;
    }
    return "";
}

std::string Gempub::aboutPage() const {
    std::string s = "# " + (title_.empty() ? "Untitled book" : title_) + "\n\n";
    static const std::pair<const char*, const char*> fields[] = {
        {"author", "Author"},        {"published", "Published"}, {"publishDate", "Published"}, {"revisionDate", "Revised"},
        {"version", "Version"},      {"language", "Language"},   {"copyright", "Copyright"},   {"license", "Licence"}};
    for (const auto& [key, label] : fields)
        if (const std::string v = meta(key); !v.empty()) s += std::string("* ") + label + ": " + v + "\n";
    if (const std::string d = meta("description"); !d.empty()) s += "\n" + d + "\n";
    s += "\n";
    const std::string prefix = "gpub://";  // links as "/path", so they show as the book's own
    if (const std::string cover = fileFor(Url::parse("gpub:///").resolve(meta("cover"))); !meta("cover").empty() && !cover.empty())
        s += "=> " + urlFor(cover).substr(prefix.size()) + " Cover\n";
    s += "=> " + indexUrl_.substr(prefix.size()) + " Contents\n";
    return s;
}

}  // namespace gem
