#include "browser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>

#include "../fsutil.h"
#include "../shell.h"
#include "fileutil.h"

namespace {
constexpr size_t kMaxHistory = 50;
// Decoded images (up to 3.7 MB each) are kept only for the nearest pages in
// each direction of the history; the others are fetched again when shown.
constexpr int kKeepImages = 3;

std::string lowerMime(const std::string& meta) {
    std::string m = meta.substr(0, meta.find(';'));
    while (!m.empty() && m.back() == ' ') m.pop_back();
    for (char& c : m) c = (char)std::tolower((unsigned char)c);
    return m;
}

std::string statusText(int status, const std::string& meta) {
    std::string s = std::to_string(status);
    if (!meta.empty()) s += " " + meta;
    return s.size() > 60 ? s.substr(0, 57) + "..." : s;
}
}  // namespace

BrowserApp::BrowserApp(std::string dataDir)
    : dataDir_(std::move(dataDir)),
      knownHosts_(dataDir_ + "known_hosts"),
      bookmarksPath_(dataDir_ + "bookmarks.gmi"),
      // First run: a few starting points.
      bookmarks_(gem::Bookmarks::parse("=> gemini://geminiprotocol.net/ Project Gemini\n"
                                       "=> gemini://kennedy.gemi.dev/ Kennedy (search engine)\n"
                                       "=> gemini://bbs.geminispace.org/ Gemini BBS\n")),
      ids_(dataDir_ + "identities/") {
    loadBookmarks();
    navigate("about:home", false);
}

// --- bookmarks ------------------------------------------------------------------

void BrowserApp::loadBookmarks() {
    std::ifstream in(bookmarksPath_, std::ios::binary);
    if (!in) return;
    gem::Bookmarks b = gem::Bookmarks::parse(std::string(std::istreambuf_iterator<char>(in), {}));
    if (in.bad() || b == bookmarks_) return;
    bookmarks_ = std::move(b);
    undo_.reset();
}

void BrowserApp::saveBookmarks(Shell& shell) {
    const std::string tmp = bookmarksPath_ + ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << bookmarks_.str();
    out.close();
    if (out && replaceFile(tmp, bookmarksPath_)) return;
    std::remove(tmp.c_str());
    shell.toast("couldn't save the bookmarks");
}

void BrowserApp::toggleBookmark(Shell& shell) {
    loadBookmarks();
    if (undo_ && !bookmarked(page_.url) && undo_->find(page_.url) >= 0) return undoRemove(shell);  // just removed
    if (bookmarked(page_.url)) {
        gem::Bookmarks b = bookmarks_;
        for (int n; (n = b.find(page_.url)) >= 0;) b.remove(n);  // in every group it's in
        removeWithUndo(shell, b, "bookmark");
        return;
    }
    std::string title;
    for (const gem::Line& l : page_.lines)  // the page's first heading makes a good title
        if (l.kind == gem::Line::H1 && !l.text.empty()) {
            title = l.text;
            break;
        }
    bookmarks_.add(page_.url, title);
    undo_.reset();
    shell.toast("bookmarked");
    saveBookmarks(shell);
}

void BrowserApp::removeWithUndo(Shell& shell, const gem::Bookmarks& changed, const std::string& what) {
    undo_ = bookmarks_;
    undoSel_ = page_.selected;
    bookmarks_ = changed;
    shell.toast(what + " removed: " + btnLabel(ZR) + " + " + btnLabel(North) + " to undo", 5000);
    saveBookmarks(shell);
    refreshHome();
}

void BrowserApp::undoRemove(Shell& shell) {
    bookmarks_ = std::move(*undo_);
    undo_.reset();
    shell.toast("put back");
    saveBookmarks(shell);
    if (!atHome()) return;
    page_.selected = undoSel_;
    refreshHome();
    revealPending_ = true;
}

void BrowserApp::refreshHome() {
    // The home page is generated from the bookmarks, so the copy kept in the
    // history can be out of date: rebuild it whenever it is shown again.
    if (!atHome()) return;
    page_.lines = gem::parseGemtext(homePage());
    int n = linkCount();
    page_.selected = n > 0 ? std::clamp(page_.selected, 0, n - 1) : -1;
}

std::string BrowserApp::homePage() const {
    std::string s = "# padshell gemini\n\n## Bookmarks\n";
    if (!bookmarks_.count())
        s += "No bookmarks yet. Press " + std::string(btnLabel(ZR)) + " + " + btnLabel(North) + " on a page to add one.\n";
    return s + bookmarks_.page();
}

// The selected bookmark's menu. (The home page's links are the bookmarks, in
// the same order.)
void BrowserApp::openBookmarkMenu() {
    fetcher_.cancel();  // a page arriving would take the list away
    loadBookmarks();
    refreshHome();
    if (page_.selected < 0) return;
    target_ = page_.selected;
    revealPending_ = true;
    openMenu(Menu::Bookmark);
}

std::vector<std::string> BrowserApp::bookmarkItems() const {
    std::vector<std::string> items = {"move", "rename", "remove", "put in a new group"};
    if (bookmarks_.grouped(target_)) {
        items.push_back("rename group " + bookmarks_.group(target_));
        items.push_back("ungroup " + bookmarks_.group(target_));
    }
    return items;
}

void BrowserApp::updateBookmarkMenu(const Gamepad& pad, Shell& shell) {
    const int n = (int)bookmarkItems().size();
    if (pad.hit(Plus) || pad.hit(North) || pad.hit(backBtn())) {
        menu_ = Menu::None;
        return;
    }
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
    if (!pad.hit(confirmBtn())) return;
    menu_ = Menu::None;
    auto ask = [&](Mode mode, const std::string& prompt, const std::string& text) {
        mode_ = mode;
        prompt_ = prompt;
        sensitive_ = false;
        input_.set(text);
    };
    gem::Bookmarks b = bookmarks_;
    switch (menuSel_) {
        case 0: startMove(); break;
        case 1: ask(Mode::Rename, "Bookmark name:", bookmarks_.name(target_)); break;
        case 2:
            b.remove(target_);
            removeWithUndo(shell, b, "bookmark");
            break;
        case 3: ask(Mode::NewGroup, "Name for the group:", ""); break;
        case 4: ask(Mode::RenameGroup, "Group name:", bookmarks_.group(target_)); break;
        case 5:
            b.removeGroup(target_);
            removeWithUndo(shell, b, "group title");
            break;
    }
}

// The name typed for a bookmark or a group.
void BrowserApp::submitBookmarkName(Shell& shell) {
    std::string name = input_.text();
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(0, 1);
    if (mode_ != Mode::Rename && name.empty()) {  // stay in the field
        shell.toast("a group needs a name");
        return;
    }
    undo_.reset();
    if (mode_ == Mode::Rename) {
        bookmarks_.rename(target_, name);
        shell.toast("bookmark renamed");
    } else if (mode_ == Mode::RenameGroup) {
        bookmarks_.renameGroup(target_, name);
        shell.toast("group renamed");
    } else {
        page_.selected = bookmarks_.moveToGroup(target_, name);
        shell.toast("moved to " + name);
    }
    mode_ = Mode::Page;
    saveBookmarks(shell);
    refreshHome();
    revealPending_ = true;
}

void BrowserApp::startMove() {
    moving_ = true;
    beforeMove_ = bookmarks_;
}

void BrowserApp::updateMove(const Gamepad& pad, Shell& shell) {
    if (pad.hit(backBtn())) {  // back where it was
        moving_ = false;
        bookmarks_ = beforeMove_;
        page_.selected = target_;
    } else if (pad.hit(confirmBtn())) {
        moving_ = false;
        if (bookmarks_ == beforeMove_) return;
        undo_.reset();
        const std::string group = bookmarks_.group(page_.selected);
        shell.toast(group == beforeMove_.group(target_) ? "moved" : group.empty() ? "moved out of the group" : "moved to " + group);
        saveBookmarks(shell);
        return;
    } else if (pad.rep(DUp) || pad.rep(DDown)) {
        page_.selected = bookmarks_.move(page_.selected, pad.rep(DDown) ? 1 : -1);
    } else {
        return;
    }
    refreshHome();
    revealPending_ = true;
}

// --- navigation -----------------------------------------------------------------

gem::Url BrowserApp::resolve(const std::string& target) const {
    gem::Url base = gem::Url::parse(page_.url.empty() ? "about:home" : page_.url);
    gem::Url url = page_.url.empty() ? gem::Url::parse(target) : base.resolve(target);
    if (!url.valid()) url = gem::Url::parse(target);
    return url;
}

void BrowserApp::navigate(const std::string& target, bool push) {
    gem::Url url = resolve(target);
    // The link on an "identity required" page opens the identity menu.
    if (url.scheme == "about" && url.path == "identity") {
        openIdentityMenu();
        return;
    }
    pushOnLoad_ = push;
    redirects_ = 0;
    certHostPort_.clear();
    if (url.scheme == "about") {
        fetcher_.cancel();
        loadBookmarks();
        Page p;
        p.url = "about:home";
        p.status = "home";
        p.lines = gem::parseGemtext(homePage());
        show(p);
        return;
    }
    if (url.scheme == "gpub" && page_.book) {
        fetcher_.cancel();
        show(bookPage(page_.book, page_.bookFile, url));
        return;
    }
    if (url.scheme != "gemini") {
        // Other schemes can't be opened here; say so on a page.
        Page p;
        p.url = url.str();
        p.status = "unsupported";
        if (url.scheme == "http" || url.scheme == "https") {
            // A web link: a QR code beside the text, to open it on a phone.
            p.qr = qr::encode(url.str());
            p.lines = gem::parseGemtext("# Can't open this link\n\npadshell only speaks Gemini. Scan the code to open this " +
                                        url.scheme + " link on your phone:\n\n" + url.str() + "\n");
        } else {
            p.lines = gem::parseGemtext("# Can't open this link\n\npadshell only speaks Gemini; this is a " + url.scheme +
                                        " link:\n\n```\n" + url.str() + "\n```\n");
        }
        show(p);
        return;
    }
    startFetch(url);
}

void BrowserApp::startFetch(const gem::Url& url) {
    loadingUrl_ = url.str();
    loadStart_ = SDL_GetTicks();
    std::optional<gem::ClientCert> cert;
    if (std::string id = ids_.forUrl(url); !id.empty()) {
        gem::ClientCert c;
        if (ids_.load(id, c)) cert = std::move(c);
        else SDL_Log("identity %s: files missing", id.c_str());
    }
    fetcher_.start(url, knownHosts_, std::move(cert));
}

void BrowserApp::onResponse(gem::Response r) {
    using E = gem::Response::Error;
    const gem::Url url = gem::Url::parse(loadingUrl_);
    // One line per response; visible with `nxlink -s` on the Switch.
    SDL_Log("gemini: %s -> %s (%u ms)", loadingUrl_.c_str(),
            r.error != E::None ? r.errorText.c_str() : statusText(r.status, r.meta).c_str(),
            (unsigned)(SDL_GetTicks() - loadStart_));
    if (r.error != E::None) {
        if (r.error == E::Cancelled) return;
        if (r.error == E::CertChanged) {
            certHostPort_ = url.hostPort();
            certFingerprint_ = r.fingerprint;
            certUrl_ = loadingUrl_;
            showError("Certificate changed",
                      r.errorText +
                          "\n\nThis can mean the site renewed its certificate, or that someone is intercepting the "
                          "connection. If you trust it, choose \"trust new certificate\" in the + menu.",
                      false);
            return;
        }
        showError("Could not load the page", r.errorText);
        return;
    }
    const int kind = r.status / 10;
    if (kind == 1) {  // input expected
        mode_ = Mode::Input;
        prompt_ = r.meta.empty() ? "Input:" : r.meta;
        sensitive_ = r.status == 11;
        inputUrl_ = loadingUrl_;
        input_.set("", !sensitive_);  // line breaks allowed, except in passwords
        return;
    }
    if (kind == 3) {  // redirect
        if (++redirects_ > 5) {
            showError("Too many redirects", "The server redirected more than five times.");
            return;
        }
        gem::Url next = url.resolve(r.meta);
        if (next.scheme != "gemini") {
            showError("Redirect to another protocol", "The server redirected to " + next.str() + ".", false);
            return;
        }
        startFetch(next);
        return;
    }
    if (kind == 2) {
        Page p;
        p.url = loadingUrl_;
        p.status = statusText(r.status, lowerMime(r.meta.empty() ? "text/gemini" : r.meta));
        std::string mime = lowerMime(r.meta.empty() ? "text/gemini" : r.meta);
        if (mime == "text/gemini") p.lines = gem::parseGemtext(r.body);
        else if (mime.rfind("text/", 0) == 0) p.lines = gem::parsePlain(r.body);
        else if (mime.rfind("image/", 0) == 0) {
            setImage(p, r.body);
        } else if (mime == gem::Gempub::kMime || gem::Gempub::isBookName(url.path)) {
            std::string error;
            if (!showBook(files::baseName(url.path), std::move(r.body), false, error)) showError("Can't open this book", error, false);
            return;
        } else
            p.lines = gem::parseGemtext("# Can't display this file\n\nIt is " + mime + " (" +
                                        std::to_string(r.body.size()) + " bytes); only text pages and images are shown.\n");
        show(p);
        return;
    }
    if (kind == 6) {  // 60 certificate required, 61 not authorised, 62 not valid
        const std::string id = ids_.forUrl(url);
        std::string title = "Identity required", why = "This page needs a client certificate (an identity).";
        if (r.status == 61) {
            title = "Identity not authorised";
            why = "The identity " + id + " isn't allowed to see this page.";
        } else if (r.status == 62) {
            title = "Identity not accepted";
            why = "The server didn't accept the certificate of the identity " + id + ".";
        }
        std::string detail = r.meta.empty() ? "" : "The server says: " + r.meta + "\n\n";
        detail += why + " Choose one, or make a new one, and the page loads again. The same menu is under + "
                        "\xE2\x86\x92 identity.\n\n=> about:identity Choose an identity\n";
        showError(title, detail, false);
        return;
    }
    // 4x temporary / 5x permanent failure.
    showError(kind == 4 ? "Temporary failure" : "Page not available", statusText(r.status, r.meta));
}

// Decodes an image page's image, or says on the page why it can't be shown.
void BrowserApp::setImage(Page& p, const std::string& data) {
    std::string error;
    const uint32_t t0 = SDL_GetTicks();
    p.image = img::decode(data, Gfx::W, Gfx::H, error);
    p.isImage = p.image != nullptr;
    if (p.image) {
        SDL_Log("image: %dx%d -> %dx%d (%u ms)", p.image->srcW, p.image->srcH, p.image->surface->w,
                p.image->surface->h, (unsigned)(SDL_GetTicks() - t0));
        p.status += "  " + std::to_string(p.image->srcW) + "\xC3\x97" + std::to_string(p.image->srcH);
    } else {
        p.lines = gem::parseGemtext("# Can't display this image\n\n" + error + "\n");
    }
}

// --- books --------------------------------------------------------------------------

bool BrowserApp::openFile(const std::string& name, const std::string& data, std::string& error) {
    if (!gem::Gempub::isBookName(name)) return false;
    const bool push = pushOnLoad_;
    pushOnLoad_ = true;
    if (showBook(name, data, true, error)) menu_ = Menu::None;
    else pushOnLoad_ = push;
    return true;
}

// Opens a book at its index page, the table of contents.
bool BrowserApp::showBook(const std::string& name, std::string data, bool fromFiles, std::string& error) {
    auto book = gem::Gempub::open(std::move(data), error);
    if (!book) return false;
    fetcher_.cancel();
    const gem::Url url = gem::Url::parse(book->indexUrl());
    Page index = bookPage(std::move(book), name, url);
    index.fromFiles = fromFiles;
    show(std::move(index));
    return true;
}

BrowserApp::Page BrowserApp::bookPage(std::shared_ptr<const gem::Gempub> book, const std::string& name, const gem::Url& url) {
    Page p;
    p.book = book;
    p.bookFile = name;
    const std::string file = book->fileFor(url);
    p.url = file.empty() ? url.str() : gem::Gempub::urlFor(file);
    const auto& order = book->order();
    if (const auto it = std::find(order.begin(), order.end(), p.url); it != order.end())
        p.status = std::to_string(it - order.begin() + 1) + " of " + std::to_string(order.size());
    else if (p.url == book->indexUrl())
        p.status = "contents";
    std::string data, error;
    if (file.empty()) {
        p.status = "not found";
        p.lines = gem::parseGemtext("# Page not found\n\nThe book links to this, but it isn't in it:\n\n```\n" + url.path + "\n```\n");
    } else if (!book->read(file, data, error)) {
        p.status = "error";
        p.lines = gem::parseGemtext("# Can't open this page\n\n" + error + "\n");
    } else if (files::isImageName(file)) {
        setImage(p, data);
    } else if (files::isText(data)) {
        if (data.rfind("\xEF\xBB\xBF", 0) == 0) data.erase(0, 3);
        const std::string ext = file.substr(std::min(file.size(), file.rfind('.')));
        p.lines = ext == ".gmi" || ext == ".gemini" ? gem::parseGemtext(data) : gem::parsePlain(data);
    } else {
        const std::string charset = book->meta("charset");
        p.lines = gem::parseGemtext("# Can't display this file\n\nUnrecognised file type: " + files::baseName(file) + " (" +
                                    files::formatSize(data.size()) + "). Only images and UTF-8 text are shown" +
                                    (charset.empty() ? "" : "; the book says its text is " + charset) + ".\n");
    }
    return p;
}

int BrowserApp::bookPosition() const {
    if (!page_.book) return -1;
    const auto& order = page_.book->order();
    const auto it = std::find(order.begin(), order.end(), page_.url);
    return it == order.end() ? -1 : (int)(it - order.begin());
}

// The previous or next page in the book's reading order, the contents coming
// before the first. Pages turned replace each other in the history, so B
// goes back to the contents (or wherever the reading started).
void BrowserApp::turnPage(int dir, Shell& shell) {
    const auto book = page_.book;
    const int at = bookPosition(), n = (int)book->order().size();
    const bool index = page_.url == book->indexUrl();
    if (at < 0 && !index) return;  // a page the contents don't list
    const int to = at + dir;
    if (to < -1) return;
    if (to >= n) {
        if (n) shell.toast("the end of the book");
        return;
    }
    if (to == -1 && !back_.empty() && back_.back().book == book && back_.back().url == book->indexUrl()) {
        back();
        return;
    }
    navigate(to < 0 ? book->indexUrl() : book->order()[to], index);
    endPending_ = dir < 0 && to >= 0 && !page_.isImage;
}

std::string BrowserApp::pageLabel() const {
    if (!page_.book) return page_.url;
    const std::string& title = page_.book->title();
    const std::string file = page_.book->fileFor(gem::Url::parse(page_.url));
    return (title.empty() ? page_.bookFile : title) + (page_.url == "gpub:///" || file.empty() ? "" : " \xC2\xB7 " + file);
}

void BrowserApp::showError(const std::string& title, const std::string& detail, bool retry) {
    Page p;
    p.url = loadingUrl_;
    p.status = "error";
    std::string gmi = "# " + title + "\n\n" + detail + "\n";
    if (retry) gmi += "\n=> " + loadingUrl_ + " Try again\n";
    p.lines = gem::parseGemtext(gmi);
    show(p);
}

void BrowserApp::show(Page p) {
    if (moving_) {  // a book opened from files, say: the bookmark goes back
        moving_ = false;
        bookmarks_ = beforeMove_;
    }
    if (pushOnLoad_ && !page_.url.empty()) {
        back_.push_back(std::move(page_));
        if (back_.size() > kMaxHistory) back_.erase(back_.begin());
        forward_.clear();
        trimImages();
    }
    pushOnLoad_ = true;
    page_ = std::move(p);
    page_.scroll = 0;
    page_.selected = linkCount() > 0 ? 0 : -1;
    layout_ = BrowserLayout{};
    endPending_ = false;
    mode_ = Mode::Page;
}

void BrowserApp::back() {
    if (back_.empty()) return;
    forward_.push_back(std::move(page_));
    page_ = std::move(back_.back());
    back_.pop_back();
    layout_ = BrowserLayout{};
    if (atHome()) loadBookmarks();
    refreshHome();
    trimImages();
    reloadIfDropped();
}

void BrowserApp::forward() {
    if (forward_.empty()) return;
    back_.push_back(std::move(page_));
    page_ = std::move(forward_.back());
    forward_.pop_back();
    layout_ = BrowserLayout{};
    if (atHome()) loadBookmarks();
    refreshHome();
    trimImages();
    reloadIfDropped();
}

void BrowserApp::trimImages() {
    for (auto* list : {&back_, &forward_}) {
        int kept = 0;
        for (auto it = list->rbegin(); it != list->rend(); ++it)  // nearest first
            if (it->image && ++kept > kKeepImages) it->image.reset();
    }
}

void BrowserApp::reloadIfDropped() {
    if (!page_.isImage || page_.image) return;
    if (page_.book) {
        const bool fromFiles = page_.fromFiles;
        page_ = bookPage(page_.book, page_.bookFile, gem::Url::parse(page_.url));
        page_.fromFiles = fromFiles;
        return;
    }
    pushOnLoad_ = false;  // replace this entry when it arrives
    redirects_ = 0;
    startFetch(gem::Url::parse(page_.url));
}

int BrowserApp::linkCount() const {
    return (int)std::count_if(page_.lines.begin(), page_.lines.end(), [](auto& l) { return l.kind == gem::Line::Link; });
}

const gem::Line* BrowserApp::selectedLink() const {
    int k = 0;
    for (const gem::Line& l : page_.lines)
        if (l.kind == gem::Line::Link && k++ == page_.selected) return &l;
    return nullptr;
}

void BrowserApp::openSelected() {
    if (const gem::Line* l = selectedLink()) navigate(l->url);
}

// --- scrolling and link selection --------------------------------------------------

void BrowserApp::scrollBy(float rows) {
    const float maxScroll = std::max(0, layout_.rows - layout_.visible);
    page_.scroll = std::clamp(page_.scroll + rows, 0.0f, maxScroll);
}

void BrowserApp::reveal() {
    if (page_.selected < 0 || page_.selected >= (int)layout_.links.size()) return;
    auto [first, last] = layout_.links[page_.selected];
    if (first < 0) return;
    if (moving_) first = std::max(0, first - 2);  // and the heading it may be under
    if (first < page_.scroll) page_.scroll = (float)first;
    else if (last >= page_.scroll + layout_.visible) page_.scroll = (float)std::min(first, last - layout_.visible + 1);
    scrollBy(0);
}

// Up/down: the next link if it is on screen or close below/above; otherwise
// scroll half a screen, so long text between links can still be read.
void BrowserApp::moveSelection(int dir) {
    const auto& links = layout_.links;
    const float top = page_.scroll, bottom = page_.scroll + layout_.visible;
    const float half = layout_.visible / 2.0f;
    if (links.empty()) {
        scrollBy(dir * half);
        return;
    }
    auto onScreen = [&](int i) { return links[i].second >= top && links[i].first < bottom; };
    int cur = page_.selected;
    if (cur < 0 || cur >= (int)links.size() || !onScreen(cur)) {
        // The selection scrolled away: pick the first (or last) link on screen.
        int pick = -1;
        for (int i = 0; i < (int)links.size(); ++i)
            if (onScreen(i) && (pick < 0 || dir < 0)) pick = i;
        if (pick >= 0) {
            page_.selected = pick;
            revealPending_ = true;
        } else {
            scrollBy(dir * half);
        }
        return;
    }
    int next = cur + dir;
    if (next < 0 || next >= (int)links.size()) {
        scrollBy(dir * half);
        return;
    }
    bool near = dir > 0 ? links[next].first < bottom + half : links[next].second >= top - half;
    if (near) {
        page_.selected = next;
        revealPending_ = true;
    } else {
        scrollBy(dir * half);
    }
}

// --- menus --------------------------------------------------------------------------

std::vector<std::string> BrowserApp::menuItems() const {
    std::vector<std::string> items;
    if (page_.url.rfind("gemini://", 0) == 0 && !bookmarked(page_.url)) {
        // The rest is in each bookmark's own menu, on the home page.
        items.push_back("bookmark this page");
    }
    if (page_.book) {
        if (page_.url != page_.book->indexUrl()) items.push_back("contents");
        if (page_.url != "gpub:///") items.push_back("about this book");
    }
    items.push_back("bookmarks");
    items.push_back("go to address");
    if (page_.url.rfind("gemini://", 0) == 0) items.push_back("reload");
    if (page_.url.rfind("gemini://", 0) == 0) items.push_back("identity");
    if (!certHostPort_.empty()) items.push_back("trust new certificate");
    items.push_back("help");
    return items;
}

// --- identities ---------------------------------------------------------------

void BrowserApp::openIdentityMenu() {
    const gem::Url url = gem::Url::parse(page_.url);
    if (url.scheme != "gemini") return;
    // Change the identity where one already applies; otherwise this page's directory.
    identityScope_ = ids_.matchingScope(url);
    if (identityScope_.empty()) identityScope_ = gem::Identities::scopeOf(url);
    openMenu(Menu::Identity);
}

// The identity menu: each identity (the one in use marked), "no identity"
// when one is in use, and "new identity". With an identity highlighted, Y
// renames it and X deletes it (after a confirmation). (Menu text has no
// symbol fallback font, hence "(in use)" rather than a tick.)
std::vector<std::string> BrowserApp::identityItems() const {
    if (menu_ == Menu::IdentityDelete) return {"delete " + idTarget_, "keep it"};
    const std::string current = ids_.forUrl(gem::Url::parse(page_.url));
    std::vector<std::string> items;
    for (const std::string& n : ids_.names()) items.push_back(n == current ? n + "  (in use)" : n);
    if (!current.empty()) items.push_back("no identity");
    items.push_back("new identity");
    return items;
}

std::string BrowserApp::identityTitle() const {
    if (menu_ == Menu::IdentityDelete) return "delete " + idTarget_ + "? sites that know it won't recognise you";
    std::string where = identityScope_.substr(identityScope_.find("://") + 3);  // host/dir/, default port hidden
    if (size_t p = where.find(":1965/"); p != std::string::npos) where.erase(p, 5);
    return "identity for " + where;
}

void BrowserApp::updateIdentityMenu(const Gamepad& pad, Shell& shell) {
    const auto items = identityItems();
    const auto names = ids_.names();
    const int n = (int)items.size();
    if (pad.hit(Plus) || pad.hit(backBtn())) {
        if (menu_ == Menu::IdentityDelete) {  // back to the identity menu, on the same identity
            openMenu(Menu::Identity);
            menuSel_ = (int)(std::find(names.begin(), names.end(), idTarget_) - names.begin());
        } else {
            menu_ = Menu::None;
        }
        return;
    }
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;

    // Y renames and X deletes the highlighted identity.
    const bool onIdentity = menu_ == Menu::Identity && menuSel_ < (int)names.size();
    if (onIdentity && pad.hit(West)) {
        menu_ = Menu::None;
        idTarget_ = names[menuSel_];
        mode_ = Mode::RenameIdentity;
        prompt_ = "New name for " + idTarget_ + " (only in padshell: the certificate keeps its name, so sites still "
                  "recognise it):";
        sensitive_ = false;
        input_.set(idTarget_);
        return;
    }
    if (onIdentity && pad.hit(North)) {
        idTarget_ = names[menuSel_];
        openMenu(Menu::IdentityDelete);
        menuSel_ = 1;  // "keep it" first, so a double press doesn't delete
        return;
    }

    if (!pad.hit(confirmBtn())) return;
    const Menu which = menu_;
    const std::string choice = items[menuSel_];
    menu_ = Menu::None;
    if (which == Menu::IdentityDelete) {
        if (menuSel_ != 0) return;  // keep it
        std::string error;
        if (ids_.remove(idTarget_, error)) shell.toast("identity " + idTarget_ + " deleted");
        else shell.toast(error);
        return;
    }
    if (menuSel_ < (int)names.size()) {
        ids_.use(identityScope_, names[menuSel_]);
        shell.toast("identity: " + names[menuSel_]);
        reloadPage();
    } else if (choice == "no identity") {
        ids_.use(identityScope_, "");
        shell.toast("no identity");
        reloadPage();
    } else if (choice == "new identity") {
        mode_ = Mode::NewIdentity;
        prompt_ = "Name for a new identity, used for " + identityScope_ + " and below:";
        sensitive_ = false;
        input_.set("");
    }
}

void BrowserApp::reloadPage() {
    if (page_.url.rfind("gemini://", 0) != 0) return;
    pushOnLoad_ = false;  // replaces the current page
    redirects_ = 0;
    startFetch(gem::Url::parse(page_.url));
}

// Sends the text field: the address, the Gemini input, or a name.
void BrowserApp::submitInput(Shell& shell) {
    input_.flush();
    if (mode_ == Mode::RenameIdentity) {
        std::string name = input_.text(), error;
        if (!ids_.rename(idTarget_, name, error)) {  // stay in the field to fix the name
            shell.toast(error);
            return;
        }
        mode_ = Mode::Page;
        shell.toast(name == idTarget_ ? "name unchanged" : "identity renamed to " + name);
        return;
    }
    if (mode_ == Mode::NewIdentity) {
        std::string name = input_.text(), error;
        const uint32_t t0 = SDL_GetTicks();
        if (!ids_.create(name, error)) {  // stay in the field to fix the name
            shell.toast(error);
            return;
        }
        SDL_Log("identity %s created (%u ms)", name.c_str(), (unsigned)(SDL_GetTicks() - t0));
        mode_ = Mode::Page;
        ids_.use(identityScope_, name);
        shell.toast("identity " + name + " created");
        reloadPage();
        return;
    }
    if (mode_ == Mode::Rename || mode_ == Mode::NewGroup || mode_ == Mode::RenameGroup) {
        submitBookmarkName(shell);
        return;
    }
    if (mode_ == Mode::Address) {
        std::string text = input_.text();
        if (text.find("://") == std::string::npos && text.rfind("about:", 0) != 0) text = "gemini://" + text;
        mode_ = Mode::Page;
        navigate(text);
    } else {
        const std::string url = inputRequest();
        if (url.size() > gem::kMaxRequestUrl) {  // stay in the field so nothing is lost
            shell.toast("too long: " + std::to_string(url.size()) + " of " + std::to_string(gem::kMaxRequestUrl) +
                        " bytes");
            return;
        }
        mode_ = Mode::Page;
        startFetch(gem::Url::parse(url));
    }
}

std::string BrowserApp::inputRequest() const {
    gem::Url u = gem::Url::parse(inputUrl_);
    u.hasQuery = true;
    u.query = gem::percentEncode(input_.text());  // line breaks become %0A
    return u.str();
}

void BrowserApp::openMenu(Menu m) {
    menu_ = m;
    menuSel_ = 0;
}

void BrowserApp::updateMenu(const Gamepad& pad, Shell& shell) {
    if (menu_ == Menu::Identity || menu_ == Menu::IdentityDelete) {
        updateIdentityMenu(pad, shell);
        return;
    }
    if (menu_ == Menu::Bookmark) {
        updateBookmarkMenu(pad, shell);
        return;
    }
    const auto items = menuItems();
    const int n = (int)items.size();
    if (pad.hit(Plus) || pad.hit(backBtn())) {
        menu_ = Menu::None;
        return;
    }
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
    if (!pad.hit(confirmBtn())) return;
    const std::string choice = items[menuSel_];
    menu_ = Menu::None;
    if (choice == "identity") openIdentityMenu();
    else if (choice == "bookmark this page") toggleBookmark(shell);
    else if (choice == "bookmarks") navigate("about:home");
    else if (choice == "contents") navigate(page_.book->indexUrl());
    else if (choice == "about this book") {
        fetcher_.cancel();
        Page p;
        p.url = "gpub:///";
        p.status = "about this book";
        p.book = page_.book;
        p.bookFile = page_.bookFile;
        p.lines = gem::parseGemtext(p.book->aboutPage());
        show(std::move(p));
    }
    else if (choice == "help") shell.showHelp();
    else if (choice == "go to address") {
        mode_ = Mode::Address;
        prompt_ = "Go to address:";
        sensitive_ = false;
        input_.set(page_.url.rfind("gemini://", 0) == 0 ? page_.url : "gemini://");
    } else if (choice == "reload") {
        reloadPage();
    } else if (choice == "trust new certificate") {
        gem::trustCertificate(knownHosts_, certHostPort_, certFingerprint_);
        shell.toast("certificate trusted");
        std::string url = certUrl_;
        certHostPort_.clear();
        pushOnLoad_ = false;
        startFetch(gem::Url::parse(url));
    }
}

// --- frame --------------------------------------------------------------------------

void BrowserApp::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    const float dt = lastMs_ ? std::min(0.1f, (pad.ms - lastMs_) / 1000.0f) : 0.0f;
    lastMs_ = pad.ms;

    if (auto r = fetcher_.poll()) onResponse(std::move(*r));
    if (revealPending_ && !layout_.links.empty()) {
        reveal();
        revealPending_ = false;
    }

    if (endPending_ && layout_.rows > 0) {
        jumpTo(true);
        endPending_ = false;
    }

    if (menu_ != Menu::None) {
        updateMenu(pad, shell);
        return;
    }

    if (mode_ != Mode::Page) {
        // + (or ZR + newline in a single-line field) sends; ZR + + cancels, as
        // does ZR + backspace on an empty field.
        TextInput::Result r = !pad.hit(Plus) ? input_.update(pad)
                              : pad.down(ZR) ? TextInput::Result::Cancel
                                             : TextInput::Result::Submit;
        if (r == TextInput::Result::Submit) submitInput(shell);
        else if (r == TextInput::Result::Cancel) mode_ = Mode::Page;
        return;
    }

    if (moving_) {
        updateMove(pad, shell);
        return;
    }

    if (pad.hit(Plus)) {
        openMenu(Menu::Page);
        return;
    }
    if (pad.down(ZR)) {
        updateChord(pad, shell);
    } else {
        updateButtons(pad, shell);
    }

    // Analog scrolling: speed grows with how far the stick is pushed.
    const float stick = std::fabs(pad.ly) > std::fabs(pad.ry) ? pad.ly : pad.ry;
    const float dead = 0.2f;
    if (std::fabs(stick) > dead) {
        const float k = (std::fabs(stick) - dead) / (1 - dead);
        scrollBy((stick > 0 ? 1 : -1) * k * k * 40.0f * dt);
    }
}

void BrowserApp::updateButtons(const Gamepad& pad, Shell& shell) {
    if (pad.hit(backBtn())) {
        if (fetcher_.busy()) fetcher_.cancel();
        else if (page_.fromFiles) shell.returnFromFile();
        else back();
    }
    if (pad.hit(L)) back();
    if (pad.hit(R)) forward();
    if (pad.hit(confirmBtn())) openSelected();
    if (pad.hit(West)) {
        mode_ = Mode::Address;
        prompt_ = "Go to address:";
        sensitive_ = false;
        input_.set(page_.url.rfind("gemini://", 0) == 0 ? page_.url : "gemini://");
    }
    if (pad.hit(North)) {
        if (atHome()) openBookmarkMenu();
        else reloadPage();
    }
    if (pad.rep(DDown)) moveSelection(1);
    if (pad.rep(DUp)) moveSelection(-1);
    // In a book, a press at the end or the top of a page turns it.
    if (page_.book && pad.hit(DRight) && page_.scroll >= layout_.rows - layout_.visible) return turnPage(1, shell);
    if (page_.book && pad.hit(DLeft) && page_.scroll <= 0) return turnPage(-1, shell);
    if (pad.rep(DRight)) scrollBy((float)std::max(1, layout_.visible - 1));
    if (pad.rep(DLeft)) scrollBy((float)-std::max(1, layout_.visible - 1));
}

// ZR chords on a page: D-pad up/down to the top or bottom, B home, Y up a
// level, X bookmark, or undo a removal (Nintendo labels).
void BrowserApp::updateChord(const Gamepad& pad, Shell& shell) {
    if (pad.hit(DUp)) jumpTo(false);
    if (pad.hit(DDown)) jumpTo(true);
    if (pad.hit(backBtn())) navigate("about:home");
    const bool gemini = page_.url.rfind("gemini://", 0) == 0;
    if (gemini && pad.hit(West)) navigate(gem::parentUrl(page_.url));
    if (gemini && pad.hit(North)) toggleBookmark(shell);
    if (atHome() && pad.hit(North)) {
        loadBookmarks();
        if (undo_) undoRemove(shell);
    }
}

// The top or bottom of the page, selecting the first or last link there.
void BrowserApp::jumpTo(bool end) {
    page_.scroll = end ? 1e9f : 0;
    scrollBy(0);
    const auto& links = layout_.links;
    const float top = page_.scroll, bottom = page_.scroll + layout_.visible;
    page_.selected = -1;
    for (int i = 0; i < (int)links.size(); ++i)
        if (links[i].second >= top && links[i].first < bottom && (page_.selected < 0 || end)) page_.selected = i;
    if (page_.selected < 0 && !links.empty()) page_.selected = end ? (int)links.size() - 1 : 0;
}


void BrowserApp::render(Gfx& g, Rect area) {
    BrowserView v;
    v.url = mode_ == Mode::Input ? inputUrl_ : (fetcher_.busy() ? loadingUrl_ : pageLabel());
    v.loading = fetcher_.busy();
    const bool gemini = page_.url.rfind("gemini://", 0) == 0;
    if (moving_) {
        v.hints = {{{DUp, DDown}, "move"}, {{confirmBtn()}, "drop"}, {{backBtn()}, "cancel"}};
    } else if (mode_ == Mode::Page && (held_ & ZR)) {
        v.hints = {{{ZR}, "+"}, {{DUp, DDown}, "top/bottom"}, {{backBtn()}, "home"}};
        if (gemini) {
            v.hints.push_back({{West}, "up a level"});
            v.hints.push_back({{North}, bookmarked(page_.url) ? "unbookmark" : "bookmark"});
        }
        if (atHome() && undo_) v.hints.push_back({{North}, "undo remove"});
    } else {
        v.hints = {{{DUp, DDown}, "links"}, {{confirmBtn()}, "open"}, {{backBtn()}, v.loading ? "stop" : "back"},
                   {{West}, "address"}};
        if (gemini) v.hints.push_back({{North}, "reload"});
        if (atHome() && page_.selected >= 0) v.hints.push_back({{North}, "edit"});
        if (page_.book) v.hints.insert(v.hints.begin() + 1, {{DLeft, DRight}, "pages"});
    }
    if (v.loading) {
        int secs = (int)((SDL_GetTicks() - loadStart_) / 1000);
        v.status = "loading" + std::string(secs > 0 ? " " + std::to_string(secs) + "s" : "") + "\xE2\x80\xA6";
    } else if (mode_ == Mode::Input) {
        v.status = sensitive_ ? "11 sensitive input" : "10 input";
    } else if (mode_ == Mode::Address) {
        v.status = "address";
    } else if (mode_ == Mode::Rename) {
        v.status = "rename bookmark";
    } else if (mode_ == Mode::NewGroup) {
        v.status = "new group";
    } else if (mode_ == Mode::RenameGroup) {
        v.status = "rename group";
    } else if (mode_ == Mode::NewIdentity) {
        v.status = "new identity";
    } else if (mode_ == Mode::RenameIdentity) {
        v.status = "rename identity";
    } else if (moving_) {
        v.status = "moving";
    } else {
        v.status = page_.status;
        // Which identity this page is shown to.
        if (std::string id = ids_.forUrl(gem::Url::parse(page_.url)); !id.empty()) v.status = "as " + id + "  " + v.status;
    }
    v.lines = &page_.lines;
    v.image = page_.image.get();
    v.qr = page_.qr.size ? &page_.qr : nullptr;
    v.selected = page_.selected;
    if (const gem::Line* l = selectedLink()) {
        const gem::Url url = resolve(l->url);
        v.linkUrl = url.scheme == "gpub" && page_.book ? page_.book->fileFor(url) : "";
        if (v.linkUrl.empty()) v.linkUrl = url.str();
    }
    v.scroll = page_.scroll;
    v.held = held_;
    v.input = mode_ != Mode::Page;
    v.prompt = prompt_;
    v.sensitive = sensitive_;
    v.multiline = input_.multiline();
    if (mode_ == Mode::Input) {
        v.requestBytes = (int)inputRequest().size();
        v.maxRequestBytes = (int)gem::kMaxRequestUrl;
    }
    if (v.input) v.field = input_.view();
    v.layout = &layout_;
    Skin& skin = skins::current();
    skin.browser(g, area, v);
    scrollBy(0);  // keep the scroll in range once the layout is known
    if (menu_ == Menu::Identity || menu_ == Menu::IdentityDelete) {
        Skin::MenuHints extra;
        if (menu_ == Menu::Identity && menuSel_ < (int)ids_.names().size())
            extra = {{West, "rename"}, {North, "delete"}};
        skin.menu(g, identityTitle(), identityItems(), menuSel_, extra);
    } else if (menu_ == Menu::Bookmark) {
        skin.menu(g, bookmarks_.name(target_), bookmarkItems(), menuSel_);
    } else if (menu_ != Menu::None) {
        skin.menu(g, "gemini", menuItems(), menuSel_);
    }
}

Help BrowserApp::help() const {
    const std::string zr = btnLabel(ZR);
    return {
        {"Pages",
         {
             {{}, {DUp, DDown}, "select the previous or next link"},
             {{}, {DLeft, DRight}, "a page up or down"},
             {{}, {}, "Either stick scrolls smoothly, faster the further it's pushed."},
             {{}, {confirmBtn()}, "open the selected link"},
             {{}, {backBtn()}, "back (or stop, while a page loads)"},
             {{}, {L, R}, "back, forward"},
             {{}, {West}, "type an address"},
             {{}, {North}, "reload"},
             {{}, {Plus}, "menu: bookmarks, bookmark this page, address, reload, identity, help"},
         }},
        {"With " + zr + " held",
         {
             {{ZR}, {DUp, DDown}, "top or bottom of the page"},
             {{ZR}, {backBtn()}, "home: your bookmarks"},
             {{ZR}, {West}, "up a level on the site"},
             {{ZR}, {North}, "bookmark this page, or remove the bookmark (again to undo)"},
         }},
        {"Bookmarks, on the home page",
         {
             {{}, {North}, "the selected bookmark: move, rename, remove, put in a new group"},
             {{}, {DUp, DDown}, "while moving: carry it, past a group's title to put it in that group"},
             {{}, {confirmBtn()}, "while moving: drop it"},
             {{ZR}, {North}, "undo the last removal"},
         }},
        {"Addresses, searches and other text",
         {
             {{}, {Plus}, "send"},
             {{ZR}, {Plus}, "cancel (as does " + zr + " + " + btnLabel(backBtn()) + " on an empty field)"},
             {{ZR}, {confirmBtn()}, "send, or a new line where the site takes several"},
             {{ZR}, {backBtn()}, "backspace"},
             {{ZR}, {West, North}, "undo, redo"},
         }},
        {"Books",
         {
             {{}, {}, "Gempub books (.gpub) open here, from files or from a site, at their contents."},
             {{}, {DLeft, DRight}, "a page up or down, then the previous or next page of the book"},
             {{}, {backBtn()}, "back to the contents, and from there to files"},
             {{}, {Plus}, "menu: contents, about this book"},
         }},
        help::typing(),
        {"Identities",
         {
             {{}, {}, "Some sites need you to log in with a certificate: identity in the menu makes one, used "
                      "for that part of the site."},
             {{}, {West}, "in the identities: rename"},
             {{}, {North}, "in the identities: delete"},
         }},
    };
}
