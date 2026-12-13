#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../app.h"
#include "../irc/client.h"
#include "../irc/conn.h"
#include "../multitap.h"
#include "../skin.h"
#include "../textbuffer.h"
#include "connections.h"

// chat, an IRC client for IRC servers, and for the soju bouncer in
// particular: connected to soju, it lists the bouncer's networks and opens
// each of them, with their channels' recent history and the read markers
// shared with the user's other clients (see irc/client.h).
//
// The saved connections (host, port, user, password) are in
// irc_connections.ini, managed as the console's are (+ → connections);
// port 6667 is plain text, any other uses TLS, its key trusted on first
// use (irc_known_hosts). The nick is the user name.
//
// Every buffer (a network's messages, a channel, a conversation) is a tab;
// ZR + L and ZR + R move between them. Typing is multi-tap; ZR + A sends,
// ZR + Y completes a nick, ZR + X clears the message, ZR + up/down scroll (the left stick smoothly).
// Messages starting with / are commands (/join, /me, /msg, /query...);
// unknown ones go to the server as they are (/whois nick).
class IrcApp : public App {
public:
    explicit IrcApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "chat"; }
    void onEnter() override;
    void onQuit() override;
    void update(const Gamepad& pad, Shell& shell) override;
    void tick(Shell& shell) override;  // reads the connections, in the background too
    void render(Gfx& g, Rect area) override;
    Help help() const override;
    Glance glance() const override;

private:
    // A connection: the bouncer itself (or a plain server), or one of the
    // bouncer's networks bound with BOUNCER BIND.
    struct Net {
        std::unique_ptr<irc::Conn> conn;
        std::unique_ptr<irc::Client> client;
        std::string bind;  // the network id; empty for the first connection
        std::string name;  // the network's name, before the server says it
        irc::ConnState last = irc::ConnState::Idle;
        bool started = false;    // registration sent
        uint32_t retryAt = 0;    // when to reconnect (SDL ticks), 0: not planned
        int retries = 0;
        std::string reported;    // the last error shown
    };
    struct Ref {
        int net = -1, buf = -1;
        bool ok() const { return net >= 0 && buf >= 0; }
    };
    enum class Menu { None, Main, Buffers, Members, Cert };

    void connect(const ssh::Connection& c);
    void disconnect();
    void openNet(Net& n);
    void restartNet(Net& n);
    irc::Client* makeClient(const Net& n) const;
    void pollNets(Shell& shell);
    void syncNetworks();

    std::vector<Ref> refs() const;  // the tabs, in order
    Ref cur() const;                // the current tab (resolved by name)
    irc::Client* client(Ref r) const { return r.ok() ? nets_[r.net].client.get() : nullptr; }
    void select(Ref r);
    void step(int d);

    void typeMessage(const std::vector<TextEvent>& ev, Shell& shell);
    void send(Shell& shell);
    void command(const std::string& text, Shell& shell);
    void completeNick();

    void openMenu(Menu m, int sel = 0);
    std::vector<std::string> menuItems() const;
    void updateMenu(const Gamepad& pad, Shell& shell);

    std::string knownHosts_;
    ConnectionManager conns_;
    ssh::Connection current_;
    std::vector<Net> nets_;
    // Connections being closed: their threads end by themselves and are
    // joined once they have, so the screen never waits for them.
    std::vector<std::unique_ptr<irc::Conn>> retired_;
    void retire(std::unique_ptr<irc::Conn> c);

    // The current tab: its network (by bind id) and buffer (by name; empty
    // for the network's own), so it stays put as buffers come and go.
    std::string curBind_, curName_;
    long long enteredRead_ = 0;  // its read marker when it was opened: the "new" rule
    int scroll_ = 0;
    float frac_ = 0;  // part of a row more, scrolled with the stick
    ChatLayout layout_;

    MultiTap tap_;
    TextBuffer input_;
    uint32_t held_ = 0;
    // Nick completion, cycling through the matches on repeated presses.
    std::vector<std::string> compList_;
    int compIdx_ = -1;
    std::string compBefore_;  // the input before the word being completed

    Menu menu_ = Menu::None;
    int sel_ = 0;
    std::vector<std::string> members_;  // the Members menu's nicks
    int certNet_ = -1;                  // the connection whose key is asked about

    std::vector<ChatView::Line> lines_;  // the current buffer's, for the skin
    std::vector<std::pair<Btn, std::string>> chords_;
};
