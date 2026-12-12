#include "ssh.h"

#include <algorithm>
#include <cctype>

#include "../shell.h"
#include "../utf8.h"

SshApp::SshApp(const std::string& dataDir)
    : knownHosts_(dataDir + "ssh_known_hosts"), conns_(dataDir + "ssh_connections.ini", "terminal") {}

std::string SshApp::title() const {
    return mode_ == Mode::Shell ? "terminal - " + current_.name : "terminal";
}

void SshApp::onEnter() {
    if (mode_ == Mode::Idle && !conns_.active() && !hostKeyMenu_) conns_.open(false);
}

// --- the terminal's local side -------------------------------------------------------

void SshApp::say(const std::string& text) { term_.feed(text); }

void SshApp::connect(const ssh::Connection& c) {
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
            hostKeyMenu_ = true;
            hostKeySel_ = 0;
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
            conns_.used(current_.name);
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

void SshApp::disconnect() {
    session_.close();
    say("\r\n\x1b[0mDisconnected.\r\n+ for the connections.\r\n");
    mode_ = Mode::Idle;
    lastState_ = ssh::State::Idle;
}

// --- frame ---------------------------------------------------------------------------

void SshApp::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    // The ANSI colours follow the setting and the theme.
    const term::Colors colors = !skins::termColorsTuned() ? term::Colors::Standard
                                : skins::themeIsLight()   ? term::Colors::TunedLight
                                                          : term::Colors::TunedDark;
    if (colors != term_.colors()) term_.setColors(colors);
    // Follow the size the skin found room for.
    if (layout_.cols > 0 && (layout_.cols != term_.cols() || layout_.rows != term_.rows())) {
        term_.resize(layout_.rows, layout_.cols);
        session_.resize(layout_.cols, layout_.rows);
    }
    pollSession(shell);

    if (conns_.active()) {
        switch (conns_.update(pad, shell)) {
            case ConnectionManager::Action::Connect: connect(conns_.chosen()); break;
            case ConnectionManager::Action::Disconnect: disconnect(); break;
            case ConnectionManager::Action::Help: shell.showHelp(); break;
            default: break;
        }
        return;
    }
    if (hostKeyMenu_) {
        if (pad.rep(DUp) || pad.rep(DDown)) hostKeySel_ ^= 1;
        const bool back = pad.hit(backBtn());
        if (!back && !pad.hit(confirmBtn())) return;
        const bool trust = !back && hostKeySel_ == 0;
        hostKeyMenu_ = false;
        session_.trustHostKey(trust);
        if (trust) say("Key remembered.\r\n");
        return;
    }
    if (pad.hit(Plus)) return conns_.open(mode_ != Mode::Idle);
    if (mode_ == Mode::Idle) {
        if (pad.hit(confirmBtn())) conns_.open(false);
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
    if (conns_.fullScreen()) return conns_.render(g, area);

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

    if (hostKeyMenu_)
        skin.menu(g, (lastState_ == ssh::State::ChangedHostKey ? "host key CHANGED: " : "new host key: ") + hostKey_,
                  {"trust this key and connect", "cancel"}, hostKeySel_);
    conns_.render(g, area);
}

Help SshApp::help() const {
    const std::string zr = btnLabel(ZR);
    Help h = {{"Terminal",
               {
                   {{}, {}, "A shell on another computer, over SSH. Pick a saved connection from the list (+), "
                            "or add one."},
               }}};
    for (HelpSection& s : ConnectionManager::help()) h.push_back(std::move(s));
    h.push_back(help::typing());
    h.push_back({"Terminal keys (hold " + zr + ")",
                 {
                     {{ZR}, {confirmBtn()}, "Enter"},
                     {{ZR}, {backBtn()}, "Backspace"},
                     {{ZR}, {West}, "Tab (completes names in the shell)"},
                     {{ZR}, {North}, "Ctrl-C (stops the running program)"},
                     {{ZR}, {L}, "Ctrl for the next letter, e.g. then d for Ctrl-D (log out)"},
                     {{ZR}, {R}, "Esc"},
                     {{ZR}, {DLeft, DUp, DDown, DRight}, "arrow keys (up: the previous command)"},
                 }});
    return h;
}
