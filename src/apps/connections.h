// The saved SSH connections and their menus, shared by terminal and files: the
// list (A connects, Y edits, X deletes, on a Switch controller), a new one,
// disconnect and help; the form (name, host, port, user, password) with
// each field typed on the prompt screen; and the delete question. The app
// opens it, feeds it input while it's active, draws it, and acts on what
// update() returns. The list lives in ssh_connections.ini, most recently
// used first (see ssh/connections.h).
#pragma once
#include <string>
#include <vector>

#include "../help.h"
#include "../skin.h"
#include "../ssh/connections.h"
#include "../textinput.h"

class Shell;

// What differs between the apps' connections: the usual port, what each
// field's prompt says, and the help's note.
struct ConnectionKind {
    int defaultPort = 22;
    const char* prompts[5] = {
        "Name for this connection (left empty: user@host):",
        "Host name or address:",
        "Port (22 unless the server says otherwise):",
        "User name:",
        "Password (left empty: asked for each time; saved in plain text on the SD card):",
    };
    const char* noPassword = "(ask when connecting)";
    const char* note = "console and files share the connections. A saved password is kept in plain text on the SD "
                       "card; leave it empty to be asked each time. The first time, you're shown the server's "
                       "key to trust; if it ever changes, you're warned.";
};

class ConnectionManager {
public:
    ConnectionManager(std::string path, std::string appName, ConnectionKind kind = {});

    enum class Action { None, Connect, Local, Disconnect, Help };

    // An entry first in the list for this device's own files (files has
    // it, terminal doesn't): picking it returns Local.
    void setLocal(std::string label) { local_ = std::move(label); }

    // Opens the list, read afresh (the other app may have changed it);
    // `connected` adds "disconnect".
    void open(bool connected);
    bool active() const { return menu_ != Menu::None || field_ >= 0; }
    // A field is being typed: render() then draws the whole screen, in
    // place of the app (otherwise its menus go over the app).
    bool fullScreen() const { return field_ >= 0; }

    Action update(const Gamepad& pad, Shell& shell);
    void render(Gfx& g, Rect area);

    const ssh::Connection& chosen() const { return chosen_; }  // after Connect
    void used(const std::string& name);  // moves it to the top of the list

    // Help sections for the list and the form.
    std::vector<HelpSection> help() const;

private:
    enum class Menu { None, List, Edit, Delete };
    enum Field { FName, FHost, FPort, FUser, FPassword, FCount };

    void load();
    void save();
    void openMenu(Menu m, int sel = 0);
    std::vector<std::string> items() const;
    void edit(int index);  // -1 for a new one
    void editField(Field f);
    void updateField(const Gamepad& pad, Shell& shell);
    bool saveDraft(Shell& shell);  // false (with a toast) when it isn't valid
    int first() const { return local_.empty() ? 0 : 1; }  // the list row of conns_[0]
    bool onConn() const { return menu_ == Menu::List && sel_ >= first() && sel_ - first() < (int)conns_.size(); }

    std::string path_, app_, local_;
    ConnectionKind kind_;
    std::vector<ssh::Connection> conns_;
    ssh::Connection chosen_, draft_;
    bool connected_ = false;
    Menu menu_ = Menu::None;
    int sel_ = 0;
    int editIndex_ = -1;  // the connection being edited or deleted; -1: a new one
    int field_ = -1;      // the field being typed, or -1
    TextInput input_;
    BrowserLayout fieldLayout_;
    uint32_t held_ = 0;
};
