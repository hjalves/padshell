#pragma once
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../app.h"
#include "../image.h"
#include "../multitap.h"
#include "../skin.h"
#include "../ssh/session.h"
#include "../textbuffer.h"
#include "../textinput.h"
#include "connections.h"
#include "fileutil.h"

// files: the files of this device (the SD card, on a Switch) or of another
// computer over SFTP, managed where they are (nothing is copied between
// them). + lists "this Switch" and terminal's saved connections. The list shows
// a folder (folders first; either stick scrolls it); A opens a folder, a text file (in a preview;
// A there edits it, saved back with + save) or an image; B goes up a folder; Y makes
// a new text file and X a new folder (Switch labels). + is the menu:
// rename, delete, refresh, hidden files, connections, help. A lost connection (e.g. after sleep) is made again by
// the next action.
class FilesApp : public App {
public:
    explicit FilesApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "files"; }
    void onEnter() override;
    void onLeave() override;
    void onQuit() override;
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    enum class View { List, Preview, Text, Image };
    enum class Menu { None, Actions, PreviewActions, TextActions, ImageActions, HostKey, Delete, Unsaved };
    enum class Prompt { None, Password, NewFolder, NewFile, Rename };

    // Connection.
    void connect(const ssh::Connection& c, bool keepPath, bool listAgain = true);
    void openLocal();           // this device's own files
    void disconnect();
    void forget();              // the folder shown
    bool connected() const;     // a connection was chosen (open or being made)
    // Sends a request, connecting again first if the connection was lost.
    // A request that fails as the connection is lost is sent once more on a
    // new one (e.g. the first after the Switch slept).
    void send(ssh::FileRequest r, int* id = nullptr, bool retried = false);
    void pollSession(Shell& shell);
    void onReply(const ssh::FileReply& r, Shell& shell);

    // The folder.
    void list(const std::string& path, const std::string& select);
    void refresh(const std::string& select);
    void setEntries(const std::string& path, std::vector<ssh::Entry> entries, const std::string& select);
    void rebuildRows(const std::string& select);
    const ssh::Entry* selected() const;
    void moveSelection(int delta);
    void scrollBy(float rows);  // the sticks: the view moves, the selection stays in it
    void open();
    void updateList(const Gamepad& pad, Shell& shell);

    // A file.
    // A text file opens in the preview, or straight in the editor (a new file).
    // False when it can't be shown (said in a toast, unless stepping).
    bool openContents(const std::string& path, std::string data, Shell& shell, bool edit = false);
    // Left/right in the preview or an image: the previous or next file in the
    // folder as listed, skipping folders and files that can't be shown.
    void step(int dir, Shell& shell);
    void showPreview();  // the preview of the text as last saved
    void edit();
    void updatePreview(const Gamepad& pad, Shell& shell);
    void scrollPreview(float rows);
    void updateText(const Gamepad& pad);
    void saveText(bool thenClose);
    std::string textToSave() const;  // with the file's own line ends
    void closeText();    // back to the folder
    void closeEditor();  // back to the preview

    // Menus and prompts.
    void openMenu(Menu m, int sel = 0);
    std::vector<std::string> menuItems() const;
    void updateMenu(const Gamepad& pad, Shell& shell);
    void startPrompt(Prompt p, const std::string& text = "");
    void updatePrompt(const Gamepad& pad, Shell& shell);

    std::string knownHosts_;
    ConnectionManager conns_;
    ssh::Session session_;
    ssh::Connection current_;  // the connection (empty host: none chosen)
    ssh::State lastState_ = ssh::State::Idle;
    int lastAttempts_ = -1;
    bool savedPasswordSent_ = false;
    std::string hostKey_;
    struct Pending {
        ssh::FileRequest req;
        bool retried = false;
    };
    std::map<int, Pending> pending_;  // the requests sent and not answered, by id

    // This device's own files: requests are done at once, replies queued.
    bool local_ = false;
    std::string localName_, localHome_;
    std::vector<ssh::FileReply> localReplies_;
    int localId_ = 0;

    // The folder shown, and what's on the way.
    std::string path_;
    std::vector<ssh::Entry> entries_;  // all of them, sorted
    std::vector<ssh::Entry> shown_;    // without the hidden ones, unless shown
    std::vector<FilesView::Row> rows_;
    bool showHidden_ = false;
    int sel_ = 0, first_ = 0;
    float scroll_ = 0;          // the first row shown, as the sticks move it
    uint32_t lastMs_ = 0;       // the last frame's time, for the stick's speed
    FilesLayout layout_;
    int listId_ = 0, openId_ = 0, writeId_ = 0;
    std::string listSelect_;   // the name to select when the list comes
    std::string error_;        // why the folder couldn't be shown

    // An open file.
    View view_ = View::List;
    std::string filePath_;
    TextBuffer buf_;
    std::string savedText_, savingText_;  // the file's text as saved, and as being saved
    std::vector<gem::Line> previewLines_;
    float previewScroll_ = 0;
    BrowserLayout previewLayout_;
    MultiTap tap_;
    bool crlf_ = false;        // the file had Windows line ends: saved with them again
    bool closeAfterSave_ = false;
    std::shared_ptr<Image> image_;
    std::string imageInfo_;
    int stepDir_ = 0;  // stepping to the previous (-1) or next (1) file
    static const std::vector<gem::Line> kNoLines;

    Menu menu_ = Menu::None;
    int menuSel_ = 0;
    Prompt prompt_ = Prompt::None;
    TextInput input_;
    BrowserLayout promptLayout_, imageLayout_;
    uint32_t held_ = 0;
};
