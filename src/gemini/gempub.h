// Gempub books (.gpub): a ZIP archive of gemtext and images, with an index
// page that is the table of contents and an optional metadata.txt.
// https://codeberg.org/oppenlab/gempub
//
// Pages have URLs of the form gpub:///path/in/archive, percent-encoded, so
// relative links resolve as they do on a Gemini site.
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../zip.h"
#include "url.h"

namespace gem {

class Gempub {
public:
    static constexpr const char* kMime = "application/gpub+zip";
    static bool isBookName(std::string_view name);  // ends in .gpub

    // On failure returns nullptr and sets `error` to a sentence for the user.
    static std::shared_ptr<const Gempub> open(std::string data, std::string& error);

    // A value from metadata.txt ("author"), or "".
    std::string meta(std::string_view key) const;
    const std::string& title() const { return title_; }  // "" if the book gives none
    const std::string& indexUrl() const { return indexUrl_; }

    // The file a gpub: URL stands for, or "" if it isn't in the book. A
    // folder stands for the index.gmi in it, and an absolute path that isn't
    // in the archive is also tried from the index's folder (a zipped capsule).
    std::string fileFor(const Url& url) const;
    static std::string urlFor(const std::string& file);
    bool read(const std::string& file, std::string& out, std::string& error) const { return zip_.read(file, out, error); }

    // The reading order: the URLs of the book's own files that the index
    // links to, each once, the index itself left out.
    const std::vector<std::string>& order() const { return order_; }
    // A page about the book, from its metadata, in gemtext. Its links are
    // relative to gpub:///.
    std::string aboutPage() const;

private:
    ZipReader zip_;
    std::vector<std::pair<std::string, std::string>> meta_;
    std::string title_, index_, indexUrl_;
    std::vector<std::string> order_;
};

}  // namespace gem
