#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../multitap.h"
#include "../skin.h"
#include "connections.h"
#include "../ssh/session.h"
#include "../term.h"

// terminal, the SSH client: a shell on another machine, in a terminal. +
// opens the connection manager: the saved connections (A connects, Y
// edits, X deletes, on a Switch controller), a new one, disconnect. A
// connection has a name, host, port, user and an optional password
// (without one it's asked for at a prompt in the terminal); they're kept
// in ssh_connections.ini in padshell's data folder, the password in plain text.
// Host keys are trusted on first use and remembered in ssh_known_hosts.
//
// In the shell, typing is multi-tap, as in the text editor; with ZR held the face
// buttons give Enter, Backspace, Tab and Ctrl-C and the D-pad the arrow
// keys, ZR + L arms Ctrl for the next letter and ZR + R sends Escape.
class SshApp : public App {
public:
    explicit SshApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "terminal"; }
    void onEnter() override;
    void onQuit() override { session_.close(); }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    enum class Mode { Idle, AskPassword, Waiting, Shell };

    void connect(const ssh::Connection& c);
    void disconnect();
    void pollSession(Shell& shell);
    void typePassword(const std::vector<TextEvent>& ev);
    void typeRemote(const std::vector<TextEvent>& ev);
    void say(const std::string& text);  // local text into the terminal

    std::string knownHosts_;
    ConnectionManager conns_;
    term::Terminal term_;
    TermLayout layout_;
    ssh::Session session_;
    ssh::Connection current_;        // the connection being made or open
    ssh::State lastState_ = ssh::State::Idle;
    int lastAttempts_ = -1;
    bool savedPasswordSent_ = false;

    Mode mode_ = Mode::Idle;
    MultiTap tap_;
    uint32_t held_ = 0;
    bool ctrl_ = false;
    std::string line_;               // the password being typed at the prompt
    bool hostKeyMenu_ = false;       // trust this host key?
    int hostKeySel_ = 0;
    std::string hostKey_;            // "type SHA256:...", for that menu
    std::vector<std::pair<Btn, std::string>> chords_;  // the ZR hints, rebuilt each frame
};
