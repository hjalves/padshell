#include "irc.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <ctime>
#include <sstream>

#include "../shell.h"
#include "../utf8.h"

namespace {

const ConnectionKind kIrcKind = [] {
    ConnectionKind k;
    k.defaultPort = 6697;
    k.prompts[0] = "Name for this connection (left empty: user@host):";
    k.prompts[1] = "Server: host name or address (for soju, the bouncer's):";
    k.prompts[2] = "Port (6697 for TLS; 6667 is plain text, without encryption):";
    k.prompts[3] = "User name (your nick; for soju, its user name):";
    k.prompts[4] = "Password (left empty: none; saved in plain text on the SD card):";
    k.noPassword = "(none)";
    k.note = "A saved password is kept in plain text on the SD card. The first time, you're shown the "
             "server's key to trust; if it ever changes, you're warned.";
    return k;
}();

long long nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string clockOf(long long ms) {
    const time_t t = (time_t)(ms / 1000);
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M", std::localtime(&t));
    return buf;
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\n"), b = s.find_last_not_of(" \t\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The first word of `s` and the rest.
std::pair<std::string, std::string> split(const std::string& s) {
    const std::string t = trim(s);
    const size_t sp = t.find(' ');
    if (sp == std::string::npos) return {t, ""};
    return {t.substr(0, sp), trim(t.substr(sp + 1))};
}

ChatView::Line::Kind viewKind(irc::Line::Kind k) {
    switch (k) {
        case irc::Line::Message: return ChatView::Line::Message;
        case irc::Line::Action: return ChatView::Line::Action;
        case irc::Line::Notice: return ChatView::Line::Notice;
        case irc::Line::Error: return ChatView::Line::Error;
        case irc::Line::Info: return ChatView::Line::Info;
        default: return ChatView::Line::Event;
    }
}

constexpr uint32_t kRetryMs[] = {3000, 10000, 30000, 60000};

}  // namespace

IrcApp::IrcApp(const std::string& dataDir)
    : knownHosts_(dataDir + "irc_known_hosts"), conns_(dataDir + "irc_connections.ini", "chat", kIrcKind) {}

std::string IrcApp::title() const {
    const Ref r = cur();
    if (!r.ok()) return "chat";
    const irc::Client* c = client(r);
    return "chat - " + c->buffers()[r.buf].name;
}

void IrcApp::onEnter() {
    if (nets_.empty() && !conns_.active()) conns_.open(false);
}

// --- connections --------------------------------------------------------------------

irc::Client* IrcApp::makeClient(const Net& n) const {
    irc::Config cfg;
    cfg.nick = current_.user;
    cfg.user = current_.user;
    cfg.realname = current_.user;
    cfg.password = current_.password;
    cfg.bind = n.bind;
    cfg.serverName = n.name;
    auto* c = new irc::Client(cfg);
    c->setNow(nowMs());
    return c;
}

void IrcApp::openNet(Net& n) {
    n.client.reset(makeClient(n));
    retire(std::move(n.conn));
    n.conn = std::make_unique<irc::Conn>();
    n.conn->connect({current_.host, current_.port, current_.port != 6667}, knownHosts_);
    n.last = irc::ConnState::Connecting;
    n.started = false;
    n.retryAt = 0;
}

// Reconnecting: a new client, whose buffers come back from the bouncer's
// history; the network's own messages are carried over.
void IrcApp::restartNet(Net& n) {
    std::deque<irc::Line> serverLines = n.client->buffers()[0].lines;
    openNet(n);
    n.client->buffers()[0].lines = std::move(serverLines);
    n.client->note(0, "reconnecting\xE2\x80\xA6");
}

void IrcApp::connect(const ssh::Connection& c) {
    disconnect();
    current_ = c;
    Net n;
    n.name = c.name;
    nets_.push_back(std::move(n));
    openNet(nets_.back());
    curBind_.clear();
    curName_.clear();
    scroll_ = 0;
    frac_ = 0;
}

void IrcApp::retire(std::unique_ptr<irc::Conn> c) {
    if (!c) return;
    c->stop();
    retired_.push_back(std::move(c));
}

// Quitting padshell: the threads must be gone before it exits.
void IrcApp::onQuit() {
    disconnect();
    retired_.clear();  // joins them
}

void IrcApp::disconnect() {
    for (Net& n : nets_) {
        if (n.conn && n.conn->status().state == irc::ConnState::Open) n.conn->send("QUIT :padshell");
        retire(std::move(n.conn));
    }
    nets_.clear();
    menu_ = menu_ == Menu::Cert ? Menu::None : menu_;
    certNet_ = -1;
}

// The bouncer's networks, each on a connection of its own.
void IrcApp::syncNetworks() {
    const std::vector<irc::Network> list = nets_[0].client->networks();
    // Networks gone from the bouncer.
    for (size_t i = 1; i < nets_.size();) {
        const bool kept = std::any_of(list.begin(), list.end(), [&](const irc::Network& x) { return x.id == nets_[i].bind; });
        if (kept) {
            ++i;
            continue;
        }
        if (certNet_ == (int)i) certNet_ = -1, menu_ = Menu::None;
        retire(std::move(nets_[i].conn));
        nets_.erase(nets_.begin() + i);
    }
    for (const irc::Network& x : list) {
        auto it = std::find_if(nets_.begin() + 1, nets_.end(), [&](const Net& n) { return n.bind == x.id; });
        if (it != nets_.end()) {
            if (!x.name.empty()) it->name = x.name;
            continue;
        }
        Net n;
        n.bind = x.id;
        n.name = x.name.empty() ? "network " + x.id : x.name;
        nets_.push_back(std::move(n));
        openNet(nets_.back());
    }
}

// Each frame: lines in and out, and what the connections need answered.
void IrcApp::pollNets(Shell& shell) {
    const long long now = nowMs();
    const uint32_t ticks = SDL_GetTicks();
    const Ref here = cur();
    for (int i = 0; i < (int)nets_.size(); ++i) {
        Net& n = nets_[i];
        n.client->setNow(now);
        const irc::ConnStatus st = n.conn->status();
        if (st.state != n.last) {
            n.last = st.state;
            switch (st.state) {
                case irc::ConnState::NewCert:
                case irc::ConnState::ChangedCert:
                    if (st.state == irc::ConnState::ChangedCert)
                        n.client->note(0, "WARNING: the server's key has CHANGED. Someone could be pretending to be "
                                          "it, or it has a new key.", irc::Line::Error);
                    n.client->note(0, "The server's key: SHA-256 " + st.fingerprint);
                    if (menu_ == Menu::None || menu_ == Menu::Cert) {
                        certNet_ = i;
                        openMenu(Menu::Cert);
                    }
                    break;
                case irc::ConnState::Open:
                    if (!n.started) {
                        n.client->start();
                        n.started = true;
                    }
                    break;
                case irc::ConnState::Closed: {
                    const std::string why = st.error.empty() ? "disconnected" : st.error;
                    n.client->note(0, why, irc::Line::Error);
                    if (i == 0 && !n.client->registered() && !n.client->error().empty()) {
                        shell.toast(n.client->error());
                        break;  // a refused login: don't try again by ourselves
                    }
                    if (st.error.find("not trusted") != std::string::npos) break;
                    n.retryAt = ticks + kRetryMs[std::min(n.retries, 3)];
                    ++n.retries;
                    break;
                }
                default: break;
            }
        }
        if (st.state == irc::ConnState::Open) {
            for (const std::string& l : n.conn->read()) n.client->handle(l);
            if (n.client->registered()) n.retries = 0;
        }
        for (const std::string& l : n.client->takeOut()) n.conn->send(l);
        if (st.state == irc::ConnState::Closed && n.retryAt && (int32_t)(ticks - n.retryAt) >= 0) restartNet(n);

        // Mentions elsewhere than on screen: a toast.
        for (const irc::Client::Mention& m : n.client->takeMentions()) {
            const bool onScreen = shell.showing(this) && here.net == i && here.buf >= 0 &&
                                  n.client->fold(n.client->buffers()[here.buf].name) == n.client->fold(m.buffer);
            if (onScreen && scroll_ == 0) continue;
            shell.toast(m.buffer + " \xC2\xB7 " + m.line.nick + ": " + m.line.text);
        }
    }
    if (!nets_.empty() && nets_[0].client->bouncer() && nets_[0].client->networksChanged()) syncNetworks();
}

// --- tabs ---------------------------------------------------------------------------

std::vector<IrcApp::Ref> IrcApp::refs() const {
    std::vector<Ref> out;
    for (int i = 0; i < (int)nets_.size(); ++i)
        for (int b = 0; b < (int)nets_[i].client->buffers().size(); ++b) out.push_back({i, b});
    return out;
}

IrcApp::Ref IrcApp::cur() const {
    for (int i = 0; i < (int)nets_.size(); ++i) {
        if (nets_[i].bind != curBind_) continue;
        const irc::Client& c = *nets_[i].client;
        const int b = curName_.empty() ? 0 : c.find(curName_);
        return {i, b < 0 ? 0 : b};
    }
    return nets_.empty() ? Ref{} : Ref{0, 0};
}

void IrcApp::select(Ref r) {
    if (!r.ok()) return;
    const Net& n = nets_[r.net];
    curBind_ = n.bind;
    curName_ = r.buf == 0 ? "" : n.client->buffers()[r.buf].name;
    enteredRead_ = n.client->buffers()[r.buf].readTime;
    scroll_ = 0;
    frac_ = 0;
    layout_.inputTop = 0;
}

void IrcApp::step(int d) {
    const std::vector<Ref> all = refs();
    if (all.empty()) return;
    const Ref c = cur();
    int at = 0;
    for (int i = 0; i < (int)all.size(); ++i)
        if (all[i].net == c.net && all[i].buf == c.buf) at = i;
    select(all[(at + d + (int)all.size()) % (int)all.size()]);
}

// --- typing ---------------------------------------------------------------------------

void IrcApp::completeNick() {
    const Ref r = cur();
    irc::Client* c = client(r);
    if (!c) return;
    if (compIdx_ < 0) {
        // The word before the cursor (the input is one line).
        const std::string line = input_.lines()[input_.line()];
        const std::string before = line.substr(0, input_.col());
        const size_t sp = before.find_last_of(' ');
        const std::string word = sp == std::string::npos ? before : before.substr(sp + 1);
        compList_ = c->complete(r.buf, word);
        if (compList_.empty()) return;
        compBefore_ = sp == std::string::npos ? "" : before.substr(0, sp + 1);
        compIdx_ = 0;
    } else {
        compIdx_ = (compIdx_ + 1) % (int)compList_.size();
    }
    // At the start of the message a nick is addressed: "nick: ".
    const std::string nick = compList_[compIdx_] + (compBefore_.empty() ? ": " : " ");
    input_.setText(compBefore_ + nick);
    input_.moveToEnd();
}

void IrcApp::typeMessage(const std::vector<TextEvent>& ev, Shell& shell) {
    for (const TextEvent& e : ev) {
        if (e.kind != TextEvent::Undo) compIdx_ = -1;
        switch (e.kind) {
            case TextEvent::Insert: input_.insert(e.text); break;
            case TextEvent::Newline: send(shell); break;
            case TextEvent::Backspace: input_.backspace(); break;
            case TextEvent::Undo: completeNick(); break;          // ZR + Y
            case TextEvent::Redo: input_.setText(""); break;      // ZR + X
            case TextEvent::Left: input_.left(); break;
            case TextEvent::Right: input_.right(); break;
            case TextEvent::Up:
                scroll_ = std::min(scroll_ + std::max(1, layout_.page - 2), layout_.maxScroll), frac_ = 0;
                break;
            case TextEvent::Down: scroll_ = std::max(0, scroll_ - std::max(1, layout_.page - 2)), frac_ = 0; break;
        }
    }
}

void IrcApp::send(Shell& shell) {
    std::vector<TextEvent> ev;
    tap_.flush(ev);
    for (const TextEvent& e : ev)
        if (e.kind == TextEvent::Insert) input_.insert(e.text);
    const std::string text = input_.text();
    if (trim(text).empty()) return;
    input_.setText("");
    scroll_ = 0;
    frac_ = 0;
    if (text[0] == '/' && text.rfind("//", 0) != 0) return command(text.substr(1), shell);
    const Ref r = cur();
    irc::Client* c = client(r);
    if (!c) return;
    if (r.buf == 0) {
        c->note(0, "This is the network's own buffer: /join a channel, or /msg someone.", irc::Line::Error);
        return;
    }
    c->say(r.buf, text[0] == '/' ? text.substr(1) : text);
}

void IrcApp::command(const std::string& text, Shell& shell) {
    const Ref r = cur();
    irc::Client* c = client(r);
    if (!c) return;
    auto [cmd, args] = split(text);
    for (char& ch : cmd) ch = (char)std::tolower((unsigned char)ch);
    const irc::Buffer& b = c->buffers()[r.buf];
    auto note = [&](const std::string& s, irc::Line::Kind k = irc::Line::Info) { c->note(r.buf, s, k); };
    auto needArgs = [&](const char* usage) {
        if (!args.empty()) return true;
        note(std::string("usage: ") + usage, irc::Line::Error);
        return false;
    };

    if (cmd == "join" || cmd == "j") {
        if (!needArgs("/join #channel [key]")) return;
        auto [chan, key] = split(args);
        if (!c->isChannel(chan)) chan = "#" + chan;
        c->join(chan, key);
        curBind_ = nets_[r.net].bind;  // opens there once joined
        curName_ = chan;
        enteredRead_ = 0;
    } else if (cmd == "part" || cmd == "leave") {
        if (b.kind != irc::Buffer::Channel) return note("/part is for channels; /close closes this.", irc::Line::Error);
        c->part(b.name, args);
    } else if (cmd == "close") {
        if (r.buf == 0) return note("A network's own buffer stays.", irc::Line::Error);
        c->close(r.buf);
        curName_.clear();
    } else if (cmd == "me") {
        if (!needArgs("/me waves")) return;
        if (r.buf == 0) return note("/me is for channels and conversations.", irc::Line::Error);
        c->action(r.buf, args);
    } else if (cmd == "msg" || cmd == "query" || cmd == "q") {
        if (!needArgs(cmd == "msg" ? "/msg nick message" : "/query nick [message]")) return;
        auto [nick, msg] = split(args);
        const int q = c->openQuery(nick);
        if (!msg.empty()) c->say(q, msg);
        if (cmd != "msg") {
            curName_ = c->buffers()[q].name;
            enteredRead_ = c->buffers()[q].readTime;
        }
    } else if (cmd == "nick") {
        if (needArgs("/nick newnick")) c->changeNick(split(args).first);
    } else if (cmd == "topic") {
        if (b.kind != irc::Buffer::Channel) return note("/topic is for channels.", irc::Line::Error);
        if (args.empty()) note(b.topic.empty() ? "no topic" : "topic: " + b.topic);
        else c->topic(b.name, args);
    } else if (cmd == "names") {
        if (b.kind != irc::Buffer::Channel) return note("/names is for channels.", irc::Line::Error);
        std::string all;
        for (const auto& [k, m] : b.members) all += (all.empty() ? "" : " ") + m.prefix + m.nick;
        note(std::to_string(b.members.size()) + " people: " + all);
    } else if (cmd == "quote" || cmd == "raw") {
        if (needArgs("/quote COMMAND params")) c->raw(args);
    } else if (cmd == "quit" || cmd == "disconnect") {
        disconnect();
        shell.toast("disconnected");
    } else if (cmd == "help") {
        note("/join #channel, /part, /close, /me action, /msg nick text, /query nick, /nick name, /topic [text], "
             "/names, /quote raw line, /quit; anything else goes to the server (/whois nick). // sends a /.");
    } else {
        // The server's own commands: /whois nick, /away, /mode...
        std::string up = cmd;
        for (char& ch : up) ch = (char)std::toupper((unsigned char)ch);
        c->raw(args.empty() ? up : up + " " + args);
    }
}

// --- menus --------------------------------------------------------------------------

void IrcApp::openMenu(Menu m, int sel) {
    menu_ = m;
    sel_ = sel;
}

std::vector<std::string> IrcApp::menuItems() const {
    switch (menu_) {
        case Menu::Cert: return {"trust this key and connect", "cancel"};
        case Menu::Members: return members_.empty() ? std::vector<std::string>{"(nobody)"} : members_;
        case Menu::Buffers: {
            std::vector<std::string> items;
            for (const Ref& r : refs()) {
                const irc::Buffer& b = client(r)->buffers()[r.buf];
                std::string s = r.buf == 0 ? b.name + " (network)" : "   " + b.name;
                if (b.unread > 0) s += "  \xC2\xB7  " + std::to_string(b.unread) + (b.highlight ? " for you" : " new");
                items.push_back(s);
            }
            return items;
        }
        case Menu::Main: {
            std::vector<std::string> items;
            const Ref r = cur();
            if (r.ok()) {
                items.push_back("go to\xE2\x80\xA6");
                const irc::Buffer& b = client(r)->buffers()[r.buf];
                if (b.kind == irc::Buffer::Channel) items.push_back("people in " + b.name);
                if (r.buf > 0) items.push_back("close " + b.name);
            }
            items.push_back("connections");
            if (!nets_.empty()) items.push_back("disconnect");
            items.push_back("help");
            return items;
        }
        default: return {};
    }
}

void IrcApp::updateMenu(const Gamepad& pad, Shell& shell) {
    const std::vector<std::string> items = menuItems();
    const int n = (int)items.size();
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
    // Left and right page through long lists (the people in a channel).
    if (pad.rep(DLeft)) sel_ = std::max(0, sel_ - 8);
    if (pad.rep(DRight)) sel_ = std::min(n - 1, sel_ + 8);
    const bool back = pad.hit(backBtn()) || (pad.hit(Plus) && menu_ != Menu::Cert);
    const bool ok = pad.hit(confirmBtn());

    if (menu_ == Menu::Cert) {
        if (!back && !ok) return;
        const bool trust = ok && sel_ == 0;
        openMenu(Menu::None);
        if (certNet_ >= 0 && certNet_ < (int)nets_.size()) nets_[certNet_].conn->trust(trust);
        certNet_ = -1;
        return;
    }
    if (back) return openMenu(menu_ == Menu::Main ? Menu::None : Menu::Main);
    if (!ok) return;
    const std::string item = items[sel_];
    switch (menu_) {
        case Menu::Buffers: {
            const std::vector<Ref> all = refs();
            if (sel_ < (int)all.size()) select(all[sel_]);
            openMenu(Menu::None);
            break;
        }
        case Menu::Members: {
            openMenu(Menu::None);
            if (members_.empty()) break;
            const Ref r = cur();
            std::string nick = members_[sel_];
            const size_t sp = nick.find_last_of(' ');  // "@nick" or "nick"
            nick = nick.substr(sp == std::string::npos ? 0 : sp + 1);
            while (!nick.empty() && (nick[0] == '@' || nick[0] == '+' || nick[0] == '%' || nick[0] == '~' || nick[0] == '&'))
                nick.erase(0, 1);
            irc::Client* c = client(r);
            const int q = c->openQuery(nick);
            select({r.net, q});
            break;
        }
        case Menu::Main:
            if (item == "go to\xE2\x80\xA6") {
                const std::vector<Ref> all = refs();
                const Ref c = cur();
                int at = 0;
                for (int i = 0; i < (int)all.size(); ++i)
                    if (all[i].net == c.net && all[i].buf == c.buf) at = i;
                openMenu(Menu::Buffers, at);
            } else if (item.rfind("people in ", 0) == 0) {
                const Ref r = cur();
                const irc::Buffer& b = client(r)->buffers()[r.buf];
                members_.clear();
                for (const auto& [k, m] : b.members) members_.push_back(m.prefix + m.nick);
                // Operators first, then voiced, then the rest; by name within.
                std::stable_sort(members_.begin(), members_.end(), [](const std::string& a, const std::string& z) {
                    auto rank = [](const std::string& s) { return s[0] == '@' || s[0] == '~' || s[0] == '&' ? 0 : s[0] == '%' || s[0] == '+' ? 1 : 2; };
                    return rank(a) < rank(z);
                });
                openMenu(Menu::Members);
            } else if (item.rfind("close ", 0) == 0) {
                const Ref r = cur();
                client(r)->close(r.buf);
                curName_.clear();
                openMenu(Menu::None);
            } else if (item == "connections") {
                openMenu(Menu::None);
                conns_.open(!nets_.empty());
            } else if (item == "disconnect") {
                openMenu(Menu::None);
                disconnect();
                shell.toast("disconnected");
            } else if (item == "help") {
                openMenu(Menu::None);
                shell.showHelp();
            }
            break;
        default: break;
    }
}

// --- frame ---------------------------------------------------------------------------

// Messages, unread counts and mentions (with their toasts) keep coming in
// while another app is in front or the launcher is open.
void IrcApp::tick(Shell& shell) {
    retired_.erase(std::remove_if(retired_.begin(), retired_.end(),
                                  [](const std::unique_ptr<irc::Conn>& c) { return c->finished(); }),
                   retired_.end());
    pollNets(shell);
}

void IrcApp::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;

    if (conns_.active()) {
        switch (conns_.update(pad, shell)) {
            case ConnectionManager::Action::Connect: connect(conns_.chosen()); break;
            case ConnectionManager::Action::Disconnect:
                disconnect();
                shell.toast("disconnected");
                break;
            case ConnectionManager::Action::Help: shell.showHelp(); break;
            default: break;
        }
        return;
    }
    if (menu_ != Menu::None) return updateMenu(pad, shell);
    if (pad.hit(Plus)) return openMenu(Menu::Main);
    if (nets_.empty()) {
        if (pad.hit(confirmBtn())) conns_.open(false);
        return;
    }

    // Reading what's on screen marks it read (here and for the other clients).
    const Ref r = cur();
    if (r.ok() && scroll_ == 0) {
        irc::Client* c = client(r);
        if (c->buffers()[r.buf].unread > 0 || (!c->buffers()[r.buf].lines.empty() &&
                                                c->buffers()[r.buf].lines.back().time > c->buffers()[r.buf].readTime))
            c->markRead(r.buf);
    }

    // The left stick scrolls smoothly: faster the further it's pushed.
    if (std::fabs(pad.ly) > 0.2f) {
        const float t = (std::fabs(pad.ly) - 0.2f) / 0.8f;
        const float rows = (pad.ly < 0 ? 1 : -1) * (0.05f + 0.75f * t * t);  // per frame
        const float pos = std::clamp(scroll_ + frac_ + rows, 0.0f, (float)layout_.maxScroll);
        scroll_ = (int)pos;
        frac_ = scroll_ >= layout_.maxScroll ? 0 : pos - scroll_;
    }

    // ZR + L / R: the previous and next buffer; the multi-tap doesn't see those.
    Gamepad p = pad;
    if (pad.down(ZR)) {
        if (pad.hit(L)) step(-1);
        if (pad.hit(R)) step(1);
        const uint32_t mask = ~(uint32_t)(L | R);
        p.held &= mask, p.pressed &= mask, p.repeat &= mask, p.released &= mask;
    }
    std::vector<TextEvent> ev;
    tap_.update(p, ev);
    typeMessage(ev, shell);
}

void IrcApp::render(Gfx& g, Rect area) {
    Skin& skin = skins::current();
    if (conns_.fullScreen()) return conns_.render(g, area);

    ChatView v;
    const Ref r = cur();
    for (const Ref& x : refs()) {
        const irc::Client& c = *nets_[x.net].client;
        const irc::Buffer& b = c.buffers()[x.buf];
        ChatView::Tab t;
        t.name = b.name.empty() ? nets_[x.net].name : b.name;
        t.unread = b.unread;
        t.highlight = b.highlight;
        t.current = x.net == r.net && x.buf == r.buf;
        t.server = x.buf == 0;
        t.off = x.buf == 0 ? nets_[x.net].last != irc::ConnState::Open : (b.kind == irc::Buffer::Channel && !b.joined);
        v.tabs.push_back(t);
    }
    lines_.clear();
    if (r.ok()) {
        const Net& n = nets_[r.net];
        const irc::Client& c = *n.client;
        const irc::Buffer& b = c.buffers()[r.buf];
        v.where = c.networkName().empty() ? n.name : c.networkName();
        v.target = b.name.empty() ? n.name : b.name;
        v.topic = b.topic;
        switch (n.last) {
            case irc::ConnState::Open:
                if (!c.registered()) v.status = "logging in\xE2\x80\xA6";
                else if (b.kind == irc::Buffer::Channel) v.status = !b.joined ? "not in the channel"
                           : b.members.size() == 1 ? "1 person" : std::to_string(b.members.size()) + " people";
                else if (r.buf == 0) v.status = c.nick();
                break;
            case irc::ConnState::Closed: v.status = n.retryAt ? "reconnecting soon" : "disconnected"; break;
            default: v.status = "connecting\xE2\x80\xA6"; break;
        }
        // Only the lines that can show (and some for scrolling) are converted.
        const size_t from = b.lines.size() > (size_t)scroll_ + 80 ? b.lines.size() - scroll_ - 80 : 0;
        bool marked = false;
        for (size_t i = from; i < b.lines.size(); ++i) {
            const irc::Line& l = b.lines[i];
            ChatView::Line vl;
            vl.kind = viewKind(l.kind);
            vl.time = clockOf(l.time);
            vl.nick = l.nick;
            vl.text = l.text;
            vl.self = l.self;
            vl.highlight = l.highlight;
            if (!marked && enteredRead_ > 0 && l.time > enteredRead_ && !l.self && vl.kind != ChatView::Line::Event &&
                vl.kind != ChatView::Line::Info && i > 0) {
                vl.unreadMark = marked = true;
            }
            lines_.push_back(std::move(vl));
        }
        v.placeholder = r.buf == 0 ? "/join #channel, /msg nick, /help" : "message " + b.name;
    } else {
        v.target = "chat";
        v.status = "not connected \xC2\xB7 + connections";
    }
    v.lines = &lines_;
    v.scroll = scroll_;
    v.scrollFrac = frac_;
    v.layout = &layout_;
    v.input.lines = &input_.lines();
    v.input.tap = &tap_;
    v.input.held = held_;
    v.input.cursorLine = input_.line();
    v.input.cursorCol = (int)input_.column();
    chords_ = {{confirmBtn(), "send"}, {backBtn(), "backspace"}, {West, "nick"}, {North, "clear"},
               {L, "prev"}, {R, "next"}, {DLeft, ""}, {DRight, "cursor"}, {DUp, ""}, {DDown, "scroll"}};
    v.input.commands = &chords_;
    skin.chat(g, area, v);

    if (menu_ != Menu::None) {
        std::string title;
        switch (menu_) {
            case Menu::Cert:
                title = certNet_ >= 0 && certNet_ < (int)nets_.size() &&
                                nets_[certNet_].last == irc::ConnState::ChangedCert
                            ? "the server's key CHANGED: trust it?"
                            : "new server: trust its key?";
                break;
            case Menu::Members: title = "people (" + std::to_string(members_.size()) + ")"; break;
            case Menu::Buffers: title = "go to"; break;
            default: title = "chat"; break;
        }
        const std::vector<std::string> items = menuItems();
        Skin::MenuHints extra;
        if (items.size() > 8) extra.push_back({DRight, "page"});
        skin.menu(g, title, items, sel_, extra);
    }
    conns_.render(g, area);
}

Help IrcApp::help() const {
    const std::string zr = btnLabel(ZR);
    Help h = {{"Chat",
               {
                   {{}, {}, "Chat on IRC. Connected to the soju bouncer, every network it has opens, with the "
                            "recent history of each channel and conversation, and what you read is marked read "
                            "on your other clients too."},
                   {{}, {Plus}, "the menu: go to a buffer, the people in a channel, close, connections, help"},
                   {{}, {}, "Type a message and send it with " + zr + " + " + btnLabel(confirmBtn()) +
                                ". Commands start with /: /join #channel, /part, /close, /me waves, /msg nick text, "
                                "/query nick, /nick name, /topic, /names, /quote raw line, /quit. Others go to the "
                                "server as they are, such as /whois nick; /help lists them."},
                   {{}, {}, "The left stick scrolls the messages smoothly, faster the further you push it."},
               }}};
    for (HelpSection& s : conns_.help()) h.push_back(std::move(s));
    h.push_back(help::typing());
    h.push_back({"Chat keys (hold " + zr + ")",
                 {
                     {{ZR}, {confirmBtn()}, "send"},
                     {{ZR}, {backBtn()}, "backspace"},
                     {{ZR}, {West}, "complete a nick (again for the next one)"},
                     {{ZR}, {North}, "clear the message"},
                     {{ZR}, {L, R}, "the previous and next buffer"},
                     {{ZR}, {DUp, DDown}, "scroll the messages"},
                     {{ZR}, {DLeft, DRight}, "move in the message"},
                 }});
    return h;
}

Glance IrcApp::glance() const {
    Glance g;
    if (nets_.empty()) return g;
    g.active = true;
    std::string names;
    for (const Net& n : nets_) {
        const irc::Client& c = *n.client;
        for (const irc::Buffer& b : c.buffers()) {
            g.badge += b.unread;
            g.alert = g.alert || b.highlight;
        }
        if (n.bind.empty() && c.bouncer() && nets_.size() > 1) continue;  // the bouncer itself
        names += (names.empty() ? "" : " \xC2\xB7 ") + (c.networkName().empty() ? n.name : c.networkName());
    }
    g.info = names;  // the count is the badge
    return g;
}
