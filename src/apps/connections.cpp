#include "connections.h"

#include <algorithm>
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

ConnectionManager::ConnectionManager(std::string path, std::string appName)
    : path_(std::move(path)), app_(std::move(appName)) {
    load();
}

void ConnectionManager::load() {
    std::ifstream in(path_);
    std::stringstream ss;
    ss << in.rdbuf();
    conns_ = ssh::parseConnections(ss.str());
}

void ConnectionManager::save() {
    std::ofstream out(path_, std::ios::trunc);
    out << ssh::formatConnections(conns_);
}

void ConnectionManager::open(bool connected) {
    load();
    connected_ = connected;
    openMenu(Menu::List);
}

void ConnectionManager::used(const std::string& name) {
    load();
    auto it = std::find_if(conns_.begin(), conns_.end(), [&](const ssh::Connection& c) { return c.name == name; });
    if (it == conns_.end() || it == conns_.begin()) return;
    std::rotate(conns_.begin(), it, it + 1);
    save();
}

void ConnectionManager::openMenu(Menu m, int sel) {
    menu_ = m;
    sel_ = sel;
}

// --- the form ------------------------------------------------------------------------

void ConnectionManager::edit(int index) {
    editIndex_ = index;
    draft_ = index >= 0 ? conns_[index] : ssh::Connection();
    openMenu(Menu::Edit, index >= 0 ? 0 : (int)FHost);
}

void ConnectionManager::editField(Field f) {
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
void ConnectionManager::updateField(const Gamepad& pad, Shell& shell) {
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

bool ConnectionManager::saveDraft(Shell& shell) {
    ssh::Connection c = draft_;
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
    save();
    shell.toast("saved");
    return true;
}

// --- menus -----------------------------------------------------------------------

std::vector<std::string> ConnectionManager::items() const {
    switch (menu_) {
        case Menu::Delete: return {"delete", "cancel"};
        case Menu::Edit: {
            const ssh::Connection& d = draft_;
            return {
                std::string("name: ") + (d.name.empty() ? "(user@host)" : d.name),
                std::string("host: ") + d.host,
                "port: " + std::to_string(d.port),
                std::string("user: ") + d.user,
                std::string("password: ") + (d.password.empty() ? "(ask when connecting)" : stars(d.password)),
                "save",
                "save and connect",
            };
        }
        default: break;
    }
    std::vector<std::string> items;
    if (!local_.empty()) items.push_back(local_);
    for (const ssh::Connection& c : conns_) {
        const std::string where = c.where();
        items.push_back(c.name == where ? c.name : c.name + "  \xC2\xB7  " + where);
    }
    items.push_back("new connection");
    if (connected_) items.push_back("disconnect");
    items.push_back("help");
    return items;
}

ConnectionManager::Action ConnectionManager::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    if (field_ >= 0) {
        updateField(pad, shell);
        return Action::None;
    }
    const auto its = items();
    const int n = (int)its.size();
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
    const bool onConn = this->onConn();
    const int conn = sel_ - first();  // the connection selected, when onConn
    const bool back = pad.hit(backBtn()) || (pad.hit(Plus) && menu_ == Menu::List);

    switch (menu_) {
        case Menu::List:
            if (back) {
                openMenu(Menu::None);
                return Action::None;
            }
            if (onConn && pad.hit(West)) {
                edit(conn);
                return Action::None;
            }
            if (onConn && pad.hit(North)) {
                editIndex_ = conn;
                openMenu(Menu::Delete, 1);
                return Action::None;
            }
            if (!pad.hit(confirmBtn())) return Action::None;
            if (onConn) {
                chosen_ = conns_[conn];
                openMenu(Menu::None);
                return Action::Connect;
            }
            if (!local_.empty() && sel_ == 0) {
                openMenu(Menu::None);
                return Action::Local;
            }
            if (its[sel_] == "new connection") {
                edit(-1);
                return Action::None;
            }
            openMenu(Menu::None);
            return its[sel_] == "help" ? Action::Help : Action::Disconnect;

        case Menu::Delete:
            if (back || (pad.hit(confirmBtn()) && sel_ == 1)) {
                openMenu(Menu::List, editIndex_ + first());
            } else if (pad.hit(confirmBtn())) {
                shell.toast("deleted " + conns_[editIndex_].name);
                conns_.erase(conns_.begin() + editIndex_);
                save();
                openMenu(Menu::List, std::min(editIndex_, (int)conns_.size()) + first());
            }
            return Action::None;

        case Menu::Edit:
            if (back) {  // leave without saving
                openMenu(Menu::List, (editIndex_ >= 0 ? editIndex_ : (int)conns_.size()) + first());
                return Action::None;
            }
            if (!pad.hit(confirmBtn())) return Action::None;
            if (sel_ < FCount) {
                menu_ = Menu::None;
                editField((Field)sel_);
            } else if (saveDraft(shell)) {
                if (sel_ == FCount) {
                    openMenu(Menu::List, editIndex_ + first());
                } else {  // save and connect
                    chosen_ = draft_;
                    openMenu(Menu::None);
                    return Action::Connect;
                }
            }
            return Action::None;

        default: return Action::None;
    }
}

void ConnectionManager::render(Gfx& g, Rect area) {
    Skin& skin = skins::current();
    if (field_ >= 0) {  // the browser's prompt screen
        BrowserView b;
        b.url = app_ + " \xC2\xB7 " + (editIndex_ >= 0 ? "editing " + conns_[editIndex_].name : "new connection");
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
    switch (menu_) {
        case Menu::List: {
            Skin::MenuHints extra;
            if (onConn()) extra = {{West, "edit"}, {North, "delete"}};
            skin.menu(g, "connections", items(), sel_, extra);
            break;
        }
        case Menu::Edit:
            skin.menu(g, editIndex_ >= 0 ? "edit " + conns_[editIndex_].name : "new connection", items(), sel_);
            break;
        case Menu::Delete: skin.menu(g, "delete " + conns_[editIndex_].name + "?", items(), sel_); break;
        default: break;
    }
}

std::vector<HelpSection> ConnectionManager::help() {
    return {
        {"Connections",
         {
             {{}, {Plus}, "the connections: the saved ones, new connection, disconnect, help"},
             {{}, {confirmBtn()}, "on a connection: connect"},
             {{}, {West}, "on a connection: edit"},
             {{}, {North}, "on a connection: delete"},
             {{}, {}, "terminal and files share the connections. A saved password is kept in plain text on the SD "
                      "card; leave it empty to be asked each time. The first time, you're shown the server's "
                      "key to trust; if it ever changes, you're warned."},
         }},
        {"Editing a connection",
         {
             {{}, {Plus}, "in a field: keep it"},
             {{ZR}, {Plus}, "in a field: leave it as it was"},
             {{}, {backBtn()}, "on the form: leave without saving"},
         }},
    };
}
