#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../multitap.h"
#include "../skin.h"
#include "../ssh/connections.h"
#include "../ssh/session.h"
#include "../term.h"
#include "../textinput.h"

// SSH: a shell on another machine, in a terminal. + opens the connection
// manager: the saved connections (A connects, Y edits, X deletes, on a
// Switch controller), a new
// one, disconnect. A connection has a name, host, port, user and an
// optional password (without one it's asked for at a prompt in the
// terminal); they're kept in ssh_connections.ini next to the notes, the
// password in plain text. Host keys are trusted on first use and
// remembered in ssh_known_hosts.
//
// In the shell, typing is multi-tap, as in notes; with ZR held the face
// buttons give Enter, Backspace, Tab and Ctrl-C and the D-pad the arrow
// keys, ZR + L arms Ctrl for the next letter and ZR + R sends Escape.
class SshApp : public App {
public:
    explicit SshApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "ssh"; }
    void onEnter() override;
    void onQuit() override { session_.close(); }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    using Conn = ssh::Connection;
    enum class Mode { Idle, AskPassword, Waiting, Shell };
    enum class Menu { None, Main, HostKey, Edit, Delete };
    enum Field { FName, FHost, FPort, FUser, FPassword, FCount };

    void connect(const Conn& c);
    void pollSession(Shell& shell);
    void typePassword(const std::vector<TextEvent>& ev);
    void typeRemote(const std::vector<TextEvent>& ev);
    void openMenu(Menu m, int sel = 0);
    void updateMenu(const Gamepad& pad, Shell& shell);
    std::vector<std::string> menuItems() const;
    void editConnection(int index);  // -1 for a new one
    void editField(Field f);
    void updateField(const Gamepad& pad, Shell& shell);
    bool saveDraft(Shell& shell);     // false (with a toast) when it isn't valid
    void loadConnections();
    void saveConnections();
    void say(const std::string& text);  // local text into the terminal

    std::string connsPath_, knownHosts_;
    std::vector<Conn> conns_;
    term::Terminal term_;
    TermLayout layout_;
    ssh::Session session_;
    Conn current_;                   // the connection being made or open
    ssh::State lastState_ = ssh::State::Idle;
    int lastAttempts_ = -1;
    bool savedPasswordSent_ = false;

    Mode mode_ = Mode::Idle;
    MultiTap tap_;
    uint32_t held_ = 0;
    bool ctrl_ = false;
    std::string line_;               // the password being typed at the prompt
    std::string hostKey_;            // "type SHA256:...", for the host key menu
    Menu menu_ = Menu::None;
    int menuSel_ = 0;

    // The connection being edited: a copy, saved to conns_[editIndex_] (or
    // added, for -1) with "save".
    Conn draft_;
    int editIndex_ = -1;
    int field_ = -1;                 // the field being typed, or -1
    TextInput input_;
    BrowserLayout fieldLayout_;
    std::vector<std::pair<Btn, std::string>> chords_;  // the ZR hints, rebuilt each frame
};
