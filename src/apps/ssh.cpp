#include "ssh.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "../shell.h"
#include "../utf8.h"

namespace {

const char* const kFieldNames[] = {"name", "host", "port", "user", "password"};
const char* const kFieldPrompts[] = {
    "Name for this connection (left empty: user@host):",
    "Host name or address:",
    "Port (22 unless the server says otherwise):",
    "User name:",
    "Password (left empty: asked for each time; saved in plain text on the SD card):",
};

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string stars(const std::string& pw) {
    std::string s;
    for (size_t i = 0, n = std::min<size_t>(utf8::length(pw), 12); i < n; ++i) s += "\xE2\x80\xA2";
    return s;
}

}  // namespace

SshApp::SshApp(const std::string& dataDir)
    : connsPath_(dataDir + "ssh_connections.ini"), knownHosts_(dataDir + "ssh_known_hosts") {
    loadConnections();
}

std::string SshApp::title() const {
    return mode_ == Mode::Shell ? "SSH - " + current_.name : "SSH";
}

void SshApp::onEnter() {
    if (mode_ == Mode::Idle && menu_ == Menu::None && field_ < 0) openMenu(Menu::Main);
}

// --- saved connections -------------------------------------------------------------

void SshApp::loadConnections() {
    std::ifstream in(connsPath_);
    std::stringstream ss;
    ss << in.rdbuf();
    conns_ = ssh::parseConnections(ss.str());
}

void SshApp::saveConnections() {
    std::ofstream out(connsPath_, std::ios::trunc);
    out << ssh::formatConnections(conns_);
}

// --- the terminal's local side -------------------------------------------------------

void SshApp::say(const std::string& text) { term_.feed(text); }

void SshApp::connect(const Conn& c) {
    if (mode_ != Mode::Idle) session_.close();
    current_ = c;
    say("\r\n\x1b[0mconnecting to " + c.where() + "...\r\n");
    session_.connect(c.target(), knownHosts_, term_.cols(), term_.rows());
    lastState_ = ssh::State::Connecting;
    lastAttempts_ = -1;
    savedPasswordSent_ = false;
    mode_ = Mode::Waiting;
    ctrl_ = false;
}

// Follows the session: its output goes to the terminal, and its questions
// become prompts and menus.
void SshApp::pollSession(Shell& shell) {
    if (!session_.active()) return;
    const std::string out = session_.read();
    term_.feed(out);
    const std::string answer = term_.takeOutput();  // replies to the shell's queries
    const ssh::Status st = session_.status();
    if (st.state == ssh::State::Open) session_.write(answer);
    // Password attempts are told apart by their count: between two of them
    // the session may pass through Connecting quicker than a frame.
    if (st.state == lastState_ && (st.state != ssh::State::NeedPassword || st.attempts == lastAttempts_)) return;
    lastState_ = st.state;
    lastAttempts_ = st.attempts;
    switch (st.state) {
        case ssh::State::NewHostKey:
        case ssh::State::ChangedHostKey:
            if (st.state == ssh::State::ChangedHostKey)
                say("\x1b[1;31mWARNING: the host key of " + current_.host + " has CHANGED.\x1b[0m\r\n"
                    "Someone could be pretending to be it, or it was reinstalled.\r\n");
            else
                say("First connection to " + current_.host + ".\r\n");
            say(st.keyType + " key fingerprint is " + st.fingerprint + "\r\n");
            hostKey_ = st.keyType + " " + st.fingerprint;
            openMenu(Menu::HostKey);
            break;
        case ssh::State::NeedPassword:
            // The saved password first, once; then ask.
            if (!savedPasswordSent_ && !current_.password.empty()) {
                savedPasswordSent_ = true;
                session_.password(current_.password);
                break;
            }
            if (!st.error.empty()) say(st.error + "\r\n");
            say(current_.user + "@" + current_.host + "'s password: ");
            mode_ = Mode::AskPassword;
            line_.clear();
            tap_ = MultiTap();
            break;
        case ssh::State::Open: {
            mode_ = Mode::Shell;
            tap_ = MultiTap();
            // The most recently used first.
            auto it = std::find_if(conns_.begin(), conns_.end(), [&](const Conn& c) { return c.name == current_.name; });
            if (it != conns_.end() && it != conns_.begin()) {
                std::rotate(conns_.begin(), it, it + 1);
                saveConnections();
            }
            shell.toast("connected");
            break;
        }
        case ssh::State::Closed:
            say("\r\n\x1b[0m" + (st.error.empty() ? std::string("Connection closed.") : "\x1b[31m" + st.error + "\x1b[0m") +
                "\r\n+ for the connections.\r\n");
            mode_ = Mode::Idle;
            ctrl_ = false;
            break;
        default: break;
    }
}

// The password prompt: not echoed beyond a * per character.
void SshApp::typePassword(const std::vector<TextEvent>& ev) {
    for (const TextEvent& e : ev) {
        if (e.kind == TextEvent::Insert) {
            line_ += e.text;
            say(std::string(utf8::length(e.text), '*'));
        } else if (e.kind == TextEvent::Backspace && !line_.empty()) {
            line_.erase(utf8::offset(line_, utf8::length(line_) - 1));
            say("\b \b");
        } else if (e.kind == TextEvent::Newline) {
            say("\r\n");
            mode_ = Mode::Waiting;
            session_.password(line_);
            line_.clear();
            return;
        }
    }
}

// The shell: keys become the bytes a terminal sends.
void SshApp::typeRemote(const std::vector<TextEvent>& ev) {
    for (const TextEvent& e : ev) {
        switch (e.kind) {
            case TextEvent::Insert:
                for (size_t i = 0; i < e.text.size(); i = utf8::next(e.text, i)) {
                    uint32_t cp = utf8::decode(e.text, i);
                    if (ctrl_ && cp < 128) {
                        term_.text((uint32_t)std::tolower((int)cp), true);
                        ctrl_ = false;
                    } else {
                        term_.text(cp);
                    }
                }
                break;
            case TextEvent::Newline: term_.key(term::Key::Enter); break;
            case TextEvent::Backspace: term_.key(term::Key::Backspace); break;
            case TextEvent::Undo: term_.key(term::Key::Tab); break;     // ZR + Y: Tab
            case TextEvent::Redo: term_.text('c', true); break;         // ZR + X: Ctrl-C
            case TextEvent::Left: term_.key(term::Key::Left); break;
            case TextEvent::Right: term_.key(term::Key::Right); break;
            case TextEvent::Up: term_.key(term::Key::Up); break;
            case TextEvent::Down: term_.key(term::Key::Down); break;
        }
    }
    session_.write(term_.takeOutput());
}

// --- the connection editor -----------------------------------------------------------

void SshApp::editConnection(int index) {
    editIndex_ = index;
    draft_ = index >= 0 ? conns_[index] : Conn();
    openMenu(Menu::Edit, index >= 0 ? 0 : (int)FHost);
}

void SshApp::editField(Field f) {
    field_ = f;
    switch (f) {
        case FName: input_.set(draft_.name); break;
        case FHost: input_.set(draft_.host); break;
        case FPort: input_.set(std::to_string(draft_.port)); break;
        case FUser: input_.set(draft_.user); break;
        case FPassword: input_.set(draft_.password); break;
        default: break;
    }
}

// Typing a field: + or ZR + A keeps it, ZR + + (or ZR + B on an empty
// field) leaves it as it was. Either way back to the form.
void SshApp::updateField(const Gamepad& pad, Shell& shell) {
    TextInput::Result r = !pad.hit(Plus) ? input_.update(pad)
                          : pad.down(ZR) ? TextInput::Result::Cancel
                                         : TextInput::Result::Submit;
    if (r == TextInput::Result::None) return;
    if (r == TextInput::Result::Submit) {
        input_.flush();
        const std::string text = input_.text();
        switch (field_) {
            case FName: draft_.name = trim(text); break;
            case FHost: draft_.host = trim(text); break;
            case FUser: draft_.user = trim(text); break;
            case FPassword: draft_.password = text; break;
            case FPort: {
                const std::string t = trim(text);
                const int p = std::atoi(t.c_str());
                if (t.empty() || t.find_first_not_of("0123456789") != std::string::npos || p < 1 || p > 65535) {
                    shell.toast("a port is a number from 1 to 65535");
                    return;  // stay in the field
                }
                draft_.port = p;
                break;
            }
            default: break;
        }
    }
    openMenu(Menu::Edit, field_);
    field_ = -1;
}

bool SshApp::saveDraft(Shell& shell) {
    Conn c = draft_;
    if (c.host.empty()) {
        shell.toast("the host is missing");
        openMenu(Menu::Edit, FHost);
        return false;
    }
    if (c.user.empty()) {
        shell.toast("the user is missing");
        openMenu(Menu::Edit, FUser);
        return false;
    }
    if (c.name.empty()) c.name = c.where();
    for (int i = 0; i < (int)conns_.size(); ++i)
        if (i != editIndex_ && conns_[i].name == c.name) {
            shell.toast("there's already a connection called " + c.name);
            openMenu(Menu::Edit, FName);
            return false;
        }
    if (editIndex_ >= 0) conns_[editIndex_] = c;
    else conns_.insert(conns_.begin(), c), editIndex_ = 0;
    draft_ = c;
    saveConnections();
    shell.toast("saved");
    return true;
}

// --- menus -----------------------------------------------------------------------

void SshApp::openMenu(Menu m, int sel) {
    menu_ = m;
    menuSel_ = sel;
}

std::vector<std::string> SshApp::menuItems() const {
    switch (menu_) {
        case Menu::HostKey: return {"trust this key and connect", "cancel"};
        case Menu::Delete: return {"delete", "cancel"};
        case Menu::Edit: {
            const Conn& d = draft_;
            std::vector<std::string> items = {
                std::string("name: ") + (d.name.empty() ? "(user@host)" : d.name),
                std::string("host: ") + d.host,
                "port: " + std::to_string(d.port),
                std::string("user: ") + d.user,
                std::string("password: ") + (d.password.empty() ? "(ask when connecting)" : stars(d.password)),
                "save",
                "save and connect",
            };
            return items;
        }
        default: break;
    }
    std::vector<std::string> items;
    for (const Conn& c : conns_) {
        const std::string where = c.where();
        items.push_back(c.name == where ? c.name : c.name + "  \xC2\xB7  " + where);
    }
    items.push_back("new connection");
    if (mode_ != Mode::Idle) items.push_back("disconnect");
    items.push_back("help");
    return items;
}

void SshApp::updateMenu(const Gamepad& pad, Shell& shell) {
    const auto items = menuItems();
    const int n = (int)items.size();
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
    const bool onConn = menu_ == Menu::Main && menuSel_ < (int)conns_.size();
    const bool back = pad.hit(backBtn()) || (pad.hit(Plus) && menu_ == Menu::Main);

    switch (menu_) {
        case Menu::Main:
            if (back) return openMenu(Menu::None);
            if (onConn && pad.hit(West)) return editConnection(menuSel_);
            if (onConn && pad.hit(North)) {
                editIndex_ = menuSel_;
                return openMenu(Menu::Delete, 1);
            }
            if (!pad.hit(confirmBtn())) return;
            if (onConn) {
                openMenu(Menu::None);
                connect(conns_[menuSel_]);
            } else if (items[menuSel_] == "new connection") {
                editConnection(-1);
            } else if (items[menuSel_] == "help") {
                openMenu(Menu::None);
                shell.showHelp();
            } else {  // disconnect
                openMenu(Menu::None);
                session_.close();
                say("\r\n\x1b[0mDisconnected.\r\n+ for the connections.\r\n");
                mode_ = Mode::Idle;
                lastState_ = ssh::State::Idle;
            }
            return;

        case Menu::HostKey: {
            if (!back && !pad.hit(confirmBtn())) return;
            const bool trust = !back && menuSel_ == 0;
            openMenu(Menu::None);
            session_.trustHostKey(trust);
            if (trust) say("Key remembered.\r\n");
            return;
        }

        case Menu::Delete:
            if (back || (pad.hit(confirmBtn()) && menuSel_ == 1)) return openMenu(Menu::Main, editIndex_);
            if (pad.hit(confirmBtn())) {
                shell.toast("deleted " + conns_[editIndex_].name);
                conns_.erase(conns_.begin() + editIndex_);
                saveConnections();
                openMenu(Menu::Main, std::min(editIndex_, (int)conns_.size()));
            }
            return;

        case Menu::Edit:
            if (back) {  // leave without saving
                return openMenu(Menu::Main, editIndex_ >= 0 ? editIndex_ : (int)conns_.size());
            }
            if (!pad.hit(confirmBtn())) return;
            if (menuSel_ < FCount) {
                menu_ = Menu::None;
                editField((Field)menuSel_);
            } else if (saveDraft(shell)) {
                if (menuSel_ == FCount) {
                    openMenu(Menu::Main, editIndex_);
                } else {  // save and connect
                    openMenu(Menu::None);
                    connect(draft_);
                }
            }
            return;

        default: return;
    }
}

// --- frame ---------------------------------------------------------------------------

void SshApp::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    // Follow the size the skin found room for.
    if (layout_.cols > 0 && (layout_.cols != term_.cols() || layout_.rows != term_.rows())) {
        term_.resize(layout_.rows, layout_.cols);
        session_.resize(layout_.cols, layout_.rows);
    }
    pollSession(shell);

    if (field_ >= 0) return updateField(pad, shell);
    if (menu_ != Menu::None) return updateMenu(pad, shell);
    if (pad.hit(Plus)) return openMenu(Menu::Main);
    if (mode_ == Mode::Idle) {
        if (pad.hit(confirmBtn())) openMenu(Menu::Main);
        return;
    }
    if (mode_ == Mode::Waiting) return;

    // ZR + L arms Ctrl, ZR + R is Escape; the multi-tap doesn't see those.
    Gamepad p = pad;
    if (pad.down(ZR)) {
        if (pad.hit(L) && mode_ == Mode::Shell) ctrl_ = !ctrl_;
        if (pad.hit(R) && mode_ == Mode::Shell) {
            term_.key(term::Key::Escape);
            session_.write(term_.takeOutput());
        }
        const uint32_t mask = ~(uint32_t)(L | R);
        p.held &= mask, p.pressed &= mask, p.repeat &= mask, p.released &= mask;
    }
    std::vector<TextEvent> ev;
    tap_.update(p, ev);
    if (mode_ == Mode::Shell) typeRemote(ev);
    else typePassword(ev);
}

void SshApp::render(Gfx& g, Rect area) {
    Skin& skin = skins::current();
    // A field of the connection editor: the browser's prompt screen.
    if (field_ >= 0) {
        BrowserView b;
        b.url = editIndex_ >= 0 ? "ssh \xC2\xB7 editing " + conns_[editIndex_].name : "ssh \xC2\xB7 new connection";
        b.status = kFieldNames[field_];
        b.held = held_;
        b.input = true;
        b.prompt = kFieldPrompts[field_];
        b.sensitive = field_ == FPassword;
        b.field = input_.view();
        b.layout = &fieldLayout_;
        skin.browser(g, area, b);
        return;
    }

    static const std::vector<std::string> noLines{""};
    TermView v;
    v.term = &term_;
    v.layout = &layout_;
    v.ctrl = ctrl_;
    if (mode_ != Mode::Idle || !current_.host.empty()) v.where = current_.name;
    switch (mode_) {
        case Mode::Idle: v.status = "not connected \xC2\xB7 + connections"; break;
        case Mode::AskPassword: v.status = "password"; break;
        case Mode::Waiting: v.status = "connecting\xE2\x80\xA6"; break;
        case Mode::Shell: v.status = "connected"; break;
    }
    v.input.lines = &noLines;
    v.input.tap = &tap_;
    v.input.held = held_;
    // What ZR does here, for the hints: a terminal's keys, not the editor's.
    if (mode_ == Mode::Shell)
        chords_ = {{confirmBtn(), "enter"}, {backBtn(), "backspace"}, {West, "tab"}, {North, "ctrl-c"},
                   {L, ctrl_ ? "ctrl on" : "ctrl"}, {R, "esc"}, {DLeft, ""}, {DUp, ""}, {DDown, ""}, {DRight, "arrows"}};
    else
        chords_ = {{confirmBtn(), "enter"}, {backBtn(), "backspace"}};
    v.input.commands = &chords_;
    skin.terminal(g, area, v);

    switch (menu_) {
        case Menu::HostKey:
            skin.menu(g, (lastState_ == ssh::State::ChangedHostKey ? "host key CHANGED: " : "new host key: ") + hostKey_,
                      menuItems(), menuSel_);
            break;
        case Menu::Main: {
            Skin::MenuHints extra;
            if (menuSel_ < (int)conns_.size()) extra = {{West, "edit"}, {North, "delete"}};
            skin.menu(g, "connections", menuItems(), menuSel_, extra);
            break;
        }
        case Menu::Edit:
            skin.menu(g, editIndex_ >= 0 ? "edit " + conns_[editIndex_].name : "new connection", menuItems(), menuSel_);
            break;
        case Menu::Delete:
            skin.menu(g, "delete " + conns_[editIndex_].name + "?", menuItems(), menuSel_);
            break;
        default: break;
    }
}

Help SshApp::help() const {
    const std::string zr = btnLabel(ZR);
    return {
        {"Connections",
         {
             {{}, {}, "A shell on another computer. Save a connection once (host, port, user and, if you "
                      "like, the password), then pick it from the list."},
             {{}, {Plus}, "connections: the saved ones, new connection, disconnect, help"},
             {{}, {confirmBtn()}, "on a connection: connect"},
             {{}, {West}, "on a connection: edit"},
             {{}, {North}, "on a connection: delete"},
             {{}, {}, "A saved password is kept in plain text on the SD card; leave it empty to be asked each "
                      "time. The first time, you're shown the server's key to trust; if it ever changes, "
                      "you're warned."},
         }},
        {"Editing a field",
         {
             {{}, {Plus}, "keep it"},
             {{ZR}, {Plus}, "leave it as it was"},
             {{}, {backBtn()}, "on the form: leave without saving"},
         }},
        help::typing(),
        {"Terminal keys (hold " + zr + ")",
         {
             {{ZR}, {confirmBtn()}, "Enter"},
             {{ZR}, {backBtn()}, "Backspace"},
             {{ZR}, {West}, "Tab (completes names in the shell)"},
             {{ZR}, {North}, "Ctrl-C (stops the running program)"},
             {{ZR}, {L}, "Ctrl for the next letter, e.g. then d for Ctrl-D (log out)"},
             {{ZR}, {R}, "Esc"},
             {{ZR}, {DLeft, DUp, DDown, DRight}, "arrow keys (up: the previous command)"},
         }},
    };
}
