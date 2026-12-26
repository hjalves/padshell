#pragma once
#include <string>
#include <utility>
#include <vector>

#include "../app.h"
#include "../image.h"
#include "../qr.h"
#include "../gemini/client.h"
#include "../gemini/gempub.h"
#include "../gemini/gemtext.h"
#include "../gemini/url.h"
#include "../skin.h"
#include "../textinput.h"

// A Gemini browser. D-pad up/down moves between links, the sticks scroll,
// A opens, B goes back. Pages asking for input (status 10/11) and the
// address bar use the multi-tap text input. Bookmarks live in
// <dataDir>/bookmarks.gmi and are listed on the home page (about:home).
// Gempub books open here too, from files or a site: their pages are gpub:
// URLs, and D-pad left/right goes on to the previous or next one.
class BrowserApp : public App {
public:
    explicit BrowserApp(std::string dataDir);

    std::string title() const override { return "Gemini"; }
    std::string heading() const override { return "gemini"; }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    bool openFile(const std::string& name, const std::string& data, std::string& error) override;
    Help help() const override;

private:
    struct Page {
        std::string url;
        std::string status;  // shown under the top bar
        std::vector<gem::Line> lines;
        float scroll = 0;
        int selected = -1;
        bool isImage = false;
        std::shared_ptr<Image> image;  // dropped for older history entries
        qr::Code qr;                   // a web link's QR code, on its "can't open" page
        std::shared_ptr<const gem::Gempub> book;  // the book a gpub: page is from
        std::string bookFile;                     // that book's file name
        bool fromFiles = false;  // where a book opened by another app starts: B goes back there
    };
    enum class Mode { Page, Input, Address, Rename, NewIdentity, RenameIdentity };
    enum class Menu { None, Page, Identity, IdentityDelete };

    // Navigation.
    static void setImage(Page& p, const std::string& data);
    void navigate(const std::string& target, bool push = true);
    gem::Url resolve(const std::string& target) const;  // a link against the current page
    void startFetch(const gem::Url& url);
    void onResponse(gem::Response r);
    void show(Page p);
    void showError(const std::string& title, const std::string& detail, bool retry = true);
    void back();
    void forward();
    void trimImages();
    // Gempub books.
    static Page bookPage(std::shared_ptr<const gem::Gempub> book, const std::string& name, const gem::Url& url);
    bool showBook(const std::string& name, std::string data, bool fromFiles, std::string& error);
    void turnPage(int dir, Shell& shell);
    int bookPosition() const;  // the page's place in the reading order, or -1
    std::string pageLabel() const;  // the address shown for the page
    void reloadIfDropped();
    void openSelected();
    void updateButtons(const Gamepad& pad, Shell& shell);
    void updateChord(const Gamepad& pad, Shell& shell);
    void jumpTo(bool end);

    // Page interaction.
    void moveSelection(int dir);
    void scrollBy(float rows);
    void reveal();
    int linkCount() const;
    const gem::Line* selectedLink() const;

    // Bookmarks and the home page.
    void loadBookmarks();
    void saveBookmarks();
    bool bookmarked(const std::string& url) const;
    void toggleBookmark(Shell& shell);
    std::string bookmarkTarget() const;  // the bookmark the menu acts on, or ""
    void startRename();
    std::string homePage() const;
    void refreshHome();  // regenerate about:home if it is the current page

    void submitInput(Shell& shell);
    std::string inputRequest() const;  // the URL a Gemini input would request
    void openMenu(Menu m);
    // Client certificates: the menu to pick, create or drop the identity
    // for the current page, and the page reload that follows.
    void openIdentityMenu();
    void updateIdentityMenu(const Gamepad& pad, Shell& shell);
    std::vector<std::string> identityItems() const;
    std::string identityTitle() const;
    void reloadPage();
    void updateMenu(const Gamepad& pad, Shell& shell);
    std::vector<std::string> menuItems() const;

    std::string dataDir_, knownHosts_, bookmarksPath_;
    std::vector<std::pair<std::string, std::string>> bookmarks_;  // url, title
    gem::Identities ids_;
    std::string identityScope_;  // the scope the identity menu acts on
    std::string idTarget_;       // the identity being renamed or deleted

    gem::Fetcher fetcher_;
    std::string loadingUrl_;
    bool pushOnLoad_ = true;
    int redirects_ = 0;
    uint32_t loadStart_ = 0;

    Page page_;
    std::vector<Page> back_, forward_;
    BrowserLayout layout_;
    bool revealPending_ = false;
    bool endPending_ = false;  // go to the page's end once it's laid out

    Mode mode_ = Mode::Page;
    TextInput input_;
    std::string prompt_, inputUrl_, renameUrl_;
    bool sensitive_ = false;

    Menu menu_ = Menu::None;
    int menuSel_ = 0;

    // A refused certificate change, offered as "trust new certificate".
    std::string certHostPort_, certFingerprint_, certUrl_;

    uint32_t held_ = 0, lastMs_ = 0;
};
