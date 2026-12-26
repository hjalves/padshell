#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "../gemini/gempub.h"
#include "../highlight.h"
#include "../shell.h"
#include "../utf8.h"

namespace {
constexpr size_t kMaxTextBytes = 1u << 20;  // larger text files aren't edited
}  // namespace

const std::vector<gem::Line> FilesApp::kNoLines;

// --- connection ----------------------------------------------------------------------

FilesApp::FilesApp(const std::string& dataDir)
    : knownHosts_(dataDir + "ssh_known_hosts"), conns_(dataDir + "ssh_connections.ini", "files") {
#ifdef __SWITCH__
    localName_ = "this Switch";
#else
    localName_ = "this computer";
#endif
    conns_.setLocal(localName_);
    // The local files start in padshell's own folder (where notes.txt is);
    // "sdmc:/x" is plain "/x" on a Switch.
    localHome_ = dataDir;
    if (localHome_.compare(0, 5, "sdmc:") == 0) localHome_.erase(0, 5);
    while (localHome_.size() > 1 && localHome_.back() == '/') localHome_.pop_back();
}

// (localName_ is "this Switch" on a Switch, "this computer" on desktop.)
std::string FilesApp::title() const {
    if (view_ == View::List || filePath_.empty()) return connected() ? "files - " + current_.name : "files";
    return "files - " + files::baseName(filePath_) + (buf_.modified() && view_ == View::Text ? " *" : "");
}

void FilesApp::onEnter() {
    if (!connected() && !conns_.active()) conns_.open(false);
}

// A local file being edited is saved on leaving the app; a remote one
// waits for + save.
void FilesApp::onLeave() {
    if (!local_ || view_ != View::Text || !buf_.modified()) return;
    if (files::local({ssh::FileOp::Write, filePath_, "", textToSave(), 0}, localHome_).ok) {
        buf_.markSaved();
        savedText_ = buf_.text();
    }
}

void FilesApp::onQuit() {
    onLeave();
    session_.close();
}

bool FilesApp::connected() const { return local_ || !current_.host.empty(); }

void FilesApp::forget() {
    path_.clear();
    entries_.clear();
    shown_.clear();
    rows_.clear();
    sel_ = first_ = 0;
    error_.clear();
}

void FilesApp::openLocal() {
    session_.close();
    forget();
    local_ = true;
    current_ = {};
    current_.name = localName_;
    pending_.clear();
    listId_ = openId_ = writeId_ = 0;
    listSelect_ = "notes.txt";
    send({ssh::FileOp::Home, "", "", "", 0});
}

void FilesApp::disconnect() {
    session_.close();
    local_ = false;
    current_ = {};
    forget();
}

// Starts the connection; the first listing is the home folder, or (after a
// lost connection) the folder that was shown.
void FilesApp::connect(const ssh::Connection& c, bool keepPath, bool listAgain) {
    if (!keepPath || c.name != current_.name || local_) forget();
    local_ = false;
    current_ = c;
    error_.clear();
    session_.connectSftp(c.target(), knownHosts_);
    lastState_ = ssh::State::Connecting;
    lastAttempts_ = -1;
    savedPasswordSent_ = false;
    listId_ = openId_ = writeId_ = 0;
    pending_.clear();
    if (path_.empty()) {
        listSelect_.clear();
        session_.request({ssh::FileOp::Home, "", "", "", 0});
    } else if (listAgain) {
        list(path_, selected() ? selected()->name : "");
    }
}

void FilesApp::send(ssh::FileRequest r, int* id, bool retried) {
    if (local_) {
        r.id = ++localId_;
        if (id) *id = r.id;
        localReplies_.push_back(files::local(r, localHome_));
        return;
    }
    const ssh::State st = session_.status().state;
    if (connected() && (st == ssh::State::Closed || st == ssh::State::Idle)) connect(current_, true, r.op != ssh::FileOp::List);
    ssh::FileRequest copy = r;
    const int got = session_.request(std::move(r));
    pending_[got] = {std::move(copy), retried};
    if (id) *id = got;
}

// Follows the session: its questions become prompts and menus, its replies
// update the folder or open a file.
void FilesApp::pollSession(Shell& shell) {
    std::vector<ssh::FileReply> local;
    local.swap(localReplies_);
    for (const ssh::FileReply& r : local) onReply(r, shell);
    if (local_ || !session_.active()) return;
    for (const ssh::FileReply& r : session_.replies()) onReply(r, shell);
    const ssh::Status st = session_.status();
    if (st.state == lastState_ && (st.state != ssh::State::NeedPassword || st.attempts == lastAttempts_)) return;
    lastState_ = st.state;
    lastAttempts_ = st.attempts;
    switch (st.state) {
        case ssh::State::NewHostKey:
        case ssh::State::ChangedHostKey:
            hostKey_ = st.keyType + " " + st.fingerprint;
            openMenu(Menu::HostKey);
            break;
        case ssh::State::NeedPassword:
            if (!savedPasswordSent_ && !current_.password.empty()) {  // the saved one first, once
                savedPasswordSent_ = true;
                session_.password(current_.password);
                break;
            }
            if (!st.error.empty()) shell.toast(st.error);
            startPrompt(Prompt::Password);
            break;
        case ssh::State::Open: conns_.used(current_.name); break;
        case ssh::State::Closed:
            if (prompt_ == Prompt::Password) prompt_ = Prompt::None;
            if (menu_ == Menu::HostKey) menu_ = Menu::None;
            if (!st.error.empty()) {
                shell.toast(st.error);
                if (path_.empty()) error_ = st.error;
            }
            break;
        default: break;
    }
}

void FilesApp::onReply(const ssh::FileReply& r, Shell& shell) {
    using ssh::FileOp;
    Pending sent;
    bool known = false;
    if (auto it = pending_.find(r.id); it != pending_.end()) {
        sent = std::move(it->second);
        pending_.erase(it);
        known = true;
    }
    if (r.lost && known && !sent.retried && connected()) {  // once more, on a new connection
        connect(current_, true, false);
        int* id = r.op == FileOp::List ? &listId_ : r.op == FileOp::Read ? &openId_ : r.op == FileOp::Write ? &writeId_ : nullptr;
        send(std::move(sent.req), id, true);
        return;
    }
    switch (r.op) {
        case FileOp::Home:
            if (r.ok) list(r.path, listSelect_);
            else error_ = r.error;
            return;
        case FileOp::List:
            if (r.id != listId_) return;  // an older listing
            if (r.ok) {
                setEntries(r.path, r.entries, listSelect_);
            } else {
                shell.toast(r.error);
                if (path_.empty()) error_ = r.error;
            }
            return;
        case FileOp::Read:
            if (r.id != openId_) return;
            if (r.ok && openContents(r.path, r.data, shell)) {
                stepDir_ = 0;
            } else if (stepDir_) {
                step(stepDir_, shell);  // that one can't be shown: the next one
            } else if (!r.ok) {
                shell.toast(r.error);
            }
            return;
        case FileOp::Write:
            if (r.id != writeId_) return;
            if (!r.ok) {
                closeAfterSave_ = false;
                shell.toast("not saved: " + r.error);
                return;
            }
            if (view_ == View::Text && r.path == filePath_) {
                shell.toast("saved");
                savedText_ = savingText_;
                if (buf_.text() == savedText_) buf_.markSaved();
                if (closeAfterSave_) closeEditor();
            } else {  // a new file: open it to write in
                refresh(files::baseName(r.path));
                openContents(r.path, "", shell, true);
            }
            closeAfterSave_ = false;
            return;
        case FileOp::Mkdir:
        case FileOp::Rename:
            if (!r.ok) return shell.toast(r.error);
            shell.toast(r.op == FileOp::Mkdir ? "folder made" : "renamed");
            refresh(files::baseName(r.op == FileOp::Rename ? r.to : r.path));
            return;
        case FileOp::Remove:
        case FileOp::Rmdir:
            if (!r.ok) return shell.toast(r.error);
            shell.toast("deleted " + files::baseName(r.path));
            refresh("");
            return;
    }
}

// --- the folder ----------------------------------------------------------------------

void FilesApp::list(const std::string& path, const std::string& select) {
    listSelect_ = select;
    send({ssh::FileOp::List, path, "", "", 0}, &listId_);
}

void FilesApp::refresh(const std::string& select) {
    if (path_.empty()) return;
    list(path_, select.empty() && selected() ? selected()->name : select);
}

void FilesApp::setEntries(const std::string& path, std::vector<ssh::Entry> entries, const std::string& select) {
    const bool samePath = path == path_;
    const int oldSel = sel_;
    path_ = path;
    error_.clear();
    entries_ = std::move(entries);
    files::sortEntries(entries_);
    rebuildRows(select);
    if (select.empty() && samePath) sel_ = std::clamp(oldSel, 0, std::max(0, (int)rows_.size() - 1));
    moveSelection(0);
}

void FilesApp::rebuildRows(const std::string& select) {
    shown_.clear();
    rows_.clear();
    for (const ssh::Entry& e : entries_) {
        if (!showHidden_ && !e.name.empty() && e.name[0] == '.') continue;
        shown_.push_back(e);
        FilesView::Row row;
        row.name = e.name;
        row.dir = e.dir;
        row.link = e.link;
        if (!e.dir) row.size = files::formatSize(e.size);
        if (e.mtime > 0) {
            const std::time_t t = (std::time_t)e.mtime;
            char buf[32];
            std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", std::localtime(&t));
            row.date = buf;
        }
        rows_.push_back(row);
    }
    sel_ = 0;
    for (int i = 0; i < (int)shown_.size(); ++i)
        if (shown_[i].name == select) sel_ = i;
    first_ = 0;
}

const ssh::Entry* FilesApp::selected() const {
    return sel_ >= 0 && sel_ < (int)shown_.size() ? &shown_[sel_] : nullptr;
}

void FilesApp::moveSelection(int delta) {
    const int n = (int)rows_.size();
    if (n == 0) {
        sel_ = first_ = 0;
        return;
    }
    sel_ = std::clamp(sel_ + delta, 0, n - 1);
    const int vis = std::max(1, layout_.visible);
    if (sel_ < first_) first_ = sel_;
    if (sel_ >= first_ + vis) first_ = sel_ - vis + 1;
    first_ = std::clamp(first_, 0, std::max(0, n - vis));
    scroll_ = (float)first_;
}

void FilesApp::scrollBy(float rows) {
    const int n = (int)rows_.size(), vis = std::max(1, layout_.visible);
    scroll_ = std::clamp(scroll_ + rows, 0.0f, (float)std::max(0, n - vis));
    first_ = (int)(scroll_ + 0.5f);
    if (n) sel_ = std::clamp(sel_, first_, std::min(n, first_ + vis) - 1);
}

// A folder is listed; a file is read, then shown if it's text or an image.
void FilesApp::open() {
    const ssh::Entry* e = selected();
    if (!e) return;
    const std::string path = files::join(path_, e->name);
    if (e->dir) return list(path, "");
    send({ssh::FileOp::Read, path, "", "", 0}, &openId_);
}

void FilesApp::updateList(const Gamepad& pad, Shell& shell) {
    if (pad.hit(Plus)) {
        if (!connected()) return conns_.open(false);
        return openMenu(Menu::Actions);
    }
    if (!connected()) {
        if (pad.hit(confirmBtn())) conns_.open(false);
        return;
    }
    const int page = std::max(1, layout_.visible - 1);
    if (pad.down(ZR)) {  // to the top or bottom
        if (pad.hit(DUp)) moveSelection(-(int)rows_.size());
        if (pad.hit(DDown)) moveSelection((int)rows_.size());
        return;
    }
    // Analog scrolling, as in gemini: faster the further a stick is pushed.
    const float dt = lastMs_ ? std::min(0.1f, (pad.ms - lastMs_) / 1000.0f) : 0.0f;
    const float stick = std::fabs(pad.ly) > std::fabs(pad.ry) ? pad.ly : pad.ry;
    const float dead = 0.2f;
    if (std::fabs(stick) > dead) {
        const float k = (std::fabs(stick) - dead) / (1 - dead);
        scrollBy((stick > 0 ? 1 : -1) * k * k * 25.0f * dt);
    }
    if (pad.rep(DUp)) moveSelection(-1);
    if (pad.rep(DDown)) moveSelection(1);
    if (pad.rep(DLeft)) moveSelection(-page);
    if (pad.rep(DRight)) moveSelection(page);
    if (pad.hit(confirmBtn())) open();
    if (pad.hit(West)) startPrompt(Prompt::NewFile);
    if (pad.hit(North)) startPrompt(Prompt::NewFolder);
    if (pad.hit(backBtn()) && !path_.empty() && path_ != "/") list(files::parent(path_), files::baseName(path_));
    (void)shell;
}

// --- a file --------------------------------------------------------------------------

bool FilesApp::openContents(const std::string& path, std::string data, Shell& shell, bool edit) {
    const std::string name = files::baseName(path);
    auto fail = [&](const std::string& why) {
        if (!stepDir_) shell.toast(why);
        return false;
    };
    if (gem::Gempub::isBookName(name)) {  // a book is read in gemini
        if (stepDir_) return false;
        std::string error;
        return shell.openFile(name, data, error) || fail(error);
    }
    if (files::isImageName(name)) {
        std::string error;
        auto image = img::decode(data, Gfx::W, Gfx::H, error);
        if (!image) return fail(error);
        image_ = std::move(image);
        filePath_ = path;
        imageInfo_ = std::to_string(image_->srcW) + "\xC3\x97" + std::to_string(image_->srcH) + "  " +
                     files::formatSize(data.size());
        previewLines_.clear();
        view_ = View::Image;
        return true;
    }
    if (!files::isText(data)) return fail("can't open " + name + ": only text files and images open here");
    if (data.size() > kMaxTextBytes) return fail(name + " is too large to edit here (over 1 MB)");
    image_.reset();
    crlf_ = data.find("\r\n") != std::string::npos;
    buf_.setText(data);
    savedText_ = buf_.text();
    tap_ = MultiTap();
    filePath_ = path;
    if (edit) {
        view_ = View::Text;
        return true;
    }
    previewScroll_ = 0;
    showPreview();
    return true;
}

void FilesApp::step(int dir, Shell& shell) {
    for (int i = sel_ + dir; i >= 0 && i < (int)shown_.size(); i += dir) {
        const ssh::Entry& e = shown_[i];
        // Folders, books, and files too big to be text that aren't images, are passed over unread.
        if (e.dir || gem::Gempub::isBookName(e.name) || (!files::isImageName(e.name) && e.size > kMaxTextBytes)) continue;
        sel_ = i;
        stepDir_ = dir;
        send({ssh::FileOp::Read, files::join(path_, e.name), "", "", 0}, &openId_);
        return;
    }
    // None left that way: stay on the file shown.
    stepDir_ = 0;
    for (int i = 0; i < (int)shown_.size(); ++i)
        if (shown_[i].name == files::baseName(filePath_)) sel_ = i;
    shell.toast(dir < 0 ? "the first file" : "the last file");
}

void FilesApp::showPreview() {
    previewLines_ = hl::highlight(hl::langFor(filePath_), savedText_);
    view_ = View::Preview;
}

void FilesApp::edit() {
    previewLines_.clear();
    tap_ = MultiTap();
    view_ = View::Text;
}

void FilesApp::scrollPreview(float rows) {
    const float maxScroll = std::max(0, previewLayout_.rows - previewLayout_.visible);
    previewScroll_ = std::clamp(previewScroll_ + rows, 0.0f, maxScroll);
}

// The preview: up/down and the sticks scroll, L/R a page, left/right the
// previous or next file, A edits, B goes back.
void FilesApp::updatePreview(const Gamepad& pad, Shell& shell) {
    if (pad.hit(Plus)) return openMenu(Menu::PreviewActions);
    if (pad.hit(confirmBtn())) return edit();
    if (pad.hit(backBtn())) return closeText();
    const int page = std::max(1, previewLayout_.visible - 1);
    if (pad.down(ZR)) {
        if (pad.hit(DUp)) previewScroll_ = 0;
        if (pad.hit(DDown)) scrollPreview(1e9f);
    } else {
        if (pad.rep(DUp)) scrollPreview(-1);
        if (pad.rep(DDown)) scrollPreview(1);
        if (pad.rep(L)) scrollPreview((float)-page);
        if (pad.rep(R)) scrollPreview((float)page);
        if (pad.hit(DLeft)) step(-1, shell);
        if (pad.hit(DRight)) step(1, shell);
    }
    const float dt = lastMs_ ? std::min(0.1f, (pad.ms - lastMs_) / 1000.0f) : 0;
    const float stick = std::fabs(pad.ly) > std::fabs(pad.ry) ? pad.ly : pad.ry;
    const float dead = 0.2f;
    if (std::fabs(stick) > dead) {
        const float k = (std::fabs(stick) - dead) / (1 - dead);
        scrollPreview((stick > 0 ? 1 : -1) * k * k * 40.0f * dt);
    }
}

void FilesApp::updateText(const Gamepad& pad) {
    if (pad.hit(Plus)) {
        std::vector<TextEvent> ev;
        tap_.flush(ev);
        for (const TextEvent& e : ev)
            if (e.kind == TextEvent::Insert) buf_.insert(e.text);
        return openMenu(Menu::TextActions);
    }
    std::vector<TextEvent> ev;
    tap_.update(pad, ev);
    for (const TextEvent& e : ev) {
        switch (e.kind) {
            case TextEvent::Insert: buf_.insert(e.text); break;
            case TextEvent::Newline: buf_.newline(); break;
            case TextEvent::Backspace: buf_.backspace(); break;
            case TextEvent::Undo: buf_.undo(); break;
            case TextEvent::Redo: buf_.redo(); break;
            case TextEvent::Left: buf_.left(); break;
            case TextEvent::Right: buf_.right(); break;
            case TextEvent::Up: buf_.up(); break;
            case TextEvent::Down: buf_.down(); break;
        }
    }
}

std::string FilesApp::textToSave() const {
    std::string data = buf_.text();
    if (!crlf_) return data;
    std::string out;
    out.reserve(data.size() + data.size() / 32);
    for (char c : data) {
        if (c == '\n') out += '\r';
        out += c;
    }
    return out;
}

void FilesApp::saveText(bool thenClose) {
    closeAfterSave_ = thenClose;
    savingText_ = buf_.text();
    send({ssh::FileOp::Write, filePath_, "", textToSave(), 0}, &writeId_);
}

void FilesApp::closeEditor() {
    if (buf_.modified()) buf_.setText(savedText_);  // the changes are dropped
    showPreview();
}

void FilesApp::closeText() {
    view_ = View::List;
    buf_.setText("");
    savedText_.clear();
    previewLines_.clear();
    image_.reset();
    refresh(files::baseName(filePath_));
    filePath_.clear();
}

// --- menus and prompts ---------------------------------------------------------------

void FilesApp::openMenu(Menu m, int sel) {
    menu_ = m;
    menuSel_ = sel;
}

std::vector<std::string> FilesApp::menuItems() const {
    switch (menu_) {
        case Menu::HostKey: return {"trust this key and connect", "cancel"};
        case Menu::Delete: return {"delete", "cancel"};
        case Menu::PreviewActions: return {"edit", "close", "help"};
        case Menu::TextActions: return {"save", "close", "help"};
        case Menu::ImageActions: return {"close", "help"};
        case Menu::Unsaved: return {"save and close", "close without saving", "cancel"};
        case Menu::Actions: {
            std::vector<std::string> items;
            if (const ssh::Entry* e = selected()) {
                items.push_back("rename " + e->name);
                items.push_back("delete " + e->name);
            }
            items.push_back("refresh");
            items.push_back(showHidden_ ? "hidden files: shown" : "hidden files: not shown");
            items.push_back("connections");
            items.push_back("help");
            return items;
        }
        default: return {};
    }
}

void FilesApp::updateMenu(const Gamepad& pad, Shell& shell) {
    const auto items = menuItems();
    const int n = (int)items.size();
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
    const bool back = pad.hit(backBtn()) || (pad.hit(Plus) && menu_ != Menu::HostKey);
    const bool pick = pad.hit(confirmBtn());
    const std::string choice = pick ? items[menuSel_] : "";
    const Menu m = menu_;
    if (back || pick) menu_ = Menu::None;

    switch (m) {
        case Menu::HostKey:
            if (back || pick) session_.trustHostKey(pick && menuSel_ == 0);
            return;
        case Menu::Delete:
            if (pick && menuSel_ == 0)
                if (const ssh::Entry* e = selected())
                    send({e->dir && !e->link ? ssh::FileOp::Rmdir : ssh::FileOp::Remove, files::join(path_, e->name), "", "", 0});
            return;
        case Menu::PreviewActions:
            if (choice == "edit") edit();
            else if (choice == "close") closeText();
            else if (choice == "help") shell.showHelp();
            return;
        case Menu::TextActions:
            if (choice == "save") {
                saveText(false);
            } else if (choice == "close") {
                if (buf_.modified()) openMenu(Menu::Unsaved, 2);
                else closeEditor();
            } else if (choice == "help") {
                shell.showHelp();
            }
            return;
        case Menu::ImageActions:
            if (choice == "close") closeText();
            else if (choice == "help") shell.showHelp();
            return;
        case Menu::Unsaved:
            if (choice == "save and close") saveText(true);
            else if (choice == "close without saving") closeEditor();
            return;
        case Menu::Actions:
            if (!pick) return;
            if (choice.rfind("rename ", 0) == 0) {
                startPrompt(Prompt::Rename, selected()->name);
            } else if (choice.rfind("delete ", 0) == 0) {
                openMenu(Menu::Delete, 1);
            } else if (choice == "refresh") {
                refresh("");
            } else if (choice.rfind("hidden files", 0) == 0) {
                showHidden_ = !showHidden_;
                const std::string keep = selected() ? selected()->name : "";
                rebuildRows(keep);
                moveSelection(0);
                openMenu(Menu::Actions, menuSel_);  // stays open to see the change
            } else if (choice == "connections") {
                conns_.open(true);
            } else if (choice == "help") {
                shell.showHelp();
            }
            return;
        default: return;
    }
}

void FilesApp::startPrompt(Prompt p, const std::string& text) {
    prompt_ = p;
    input_.set(text);
}

// + (or ZR + A) sends, ZR + + cancels.
void FilesApp::updatePrompt(const Gamepad& pad, Shell& shell) {
    TextInput::Result r = !pad.hit(Plus) ? input_.update(pad)
                          : pad.down(ZR) ? TextInput::Result::Cancel
                                         : TextInput::Result::Submit;
    if (r == TextInput::Result::None) return;
    const Prompt p = prompt_;
    if (r == TextInput::Result::Cancel) {
        prompt_ = Prompt::None;
        if (p == Prompt::Password) disconnect();
        return;
    }
    input_.flush();
    const std::string text = input_.text();
    if (p == Prompt::Password) {
        prompt_ = Prompt::None;
        session_.password(text);
        return;
    }
    if (!files::validName(text)) return shell.toast("a name can't be empty or have a /");  // stay in the prompt
    prompt_ = Prompt::None;
    const std::string path = files::join(path_, text);
    switch (p) {
        case Prompt::NewFolder: send({ssh::FileOp::Mkdir, path, "", "", 0}); break;
        case Prompt::NewFile:
            if (std::any_of(entries_.begin(), entries_.end(), [&](const ssh::Entry& e) { return e.name == text; })) {
                prompt_ = p;
                return shell.toast("that name is already taken");
            }
            send({ssh::FileOp::Write, path, "", "", 0}, &writeId_);
            break;
        case Prompt::Rename:
            if (const ssh::Entry* e = selected(); e && e->name != text)
                send({ssh::FileOp::Rename, files::join(path_, e->name), path, "", 0});
            break;
        default: break;
    }
}

// --- frame ---------------------------------------------------------------------------

void FilesApp::update(const Gamepad& pad, Shell& shell) {
    struct Stamp {  // the frame's time, for the next frame's stick speed
        uint32_t& last;
        uint32_t now;
        ~Stamp() { last = now; }
    } stamp{lastMs_, pad.ms};
    held_ = pad.held;
    pollSession(shell);

    if (conns_.active()) {
        const ConnectionManager::Action a = conns_.update(pad, shell);
        if (a == ConnectionManager::Action::Help) {
            shell.showHelp();
            return;
        }
        if (a == ConnectionManager::Action::None) return;
        if (view_ != View::List) {  // leaving a file: a local one is saved, as on leaving the app
            onLeave();
            view_ = View::List;
            buf_.setText("");
            savedText_.clear();
            previewLines_.clear();
            image_.reset();
            filePath_.clear();
        }
        localReplies_.clear();
        switch (a) {
            case ConnectionManager::Action::Connect: connect(conns_.chosen(), false); break;
            case ConnectionManager::Action::Local: openLocal(); break;
            case ConnectionManager::Action::Disconnect: disconnect(); break;
            case ConnectionManager::Action::Help: shell.showHelp(); break;
            default: break;
        }
        return;
    }
    if (prompt_ != Prompt::None) return updatePrompt(pad, shell);
    if (menu_ != Menu::None) return updateMenu(pad, shell);
    switch (view_) {
        case View::Preview: return updatePreview(pad, shell);
        case View::Text: return updateText(pad);
        case View::Image:
            if (pad.hit(Plus)) return openMenu(Menu::ImageActions);
            if (pad.hit(backBtn())) return closeText();
            if (pad.hit(DLeft)) step(-1, shell);
            if (pad.hit(DRight)) step(1, shell);
            return;
        case View::List: return updateList(pad, shell);
    }
}

void FilesApp::render(Gfx& g, Rect area) {
    Skin& skin = skins::current();
    if (conns_.fullScreen()) return conns_.render(g, area);
    if (prompt_ != Prompt::None) {
        BrowserView b;
        b.url = "files \xC2\xB7 " + (path_.empty() ? current_.name : path_);
        b.held = held_;
        b.input = true;
        b.field = input_.view();
        b.layout = &promptLayout_;
        switch (prompt_) {
            case Prompt::Password:
                b.prompt = current_.user + "@" + current_.host + "'s password:";
                b.status = "password";
                b.sensitive = true;
                break;
            case Prompt::NewFolder: b.prompt = "Name of the new folder:"; b.status = "new folder"; break;
            case Prompt::NewFile: b.prompt = "Name of the new text file:"; b.status = "new file"; break;
            case Prompt::Rename:
                b.prompt = "New name for " + (selected() ? selected()->name : std::string()) + ":";
                b.status = "rename";
                break;
            default: break;
        }
        skin.browser(g, area, b);
        return;
    }

    if (view_ == View::Text) {
        EditorView v;
        v.lines = &buf_.lines();
        v.modified = buf_.modified();
        v.tap = &tap_;
        v.held = held_;
        v.cursorLine = buf_.line();
        v.cursorCol = (int)buf_.column();
        v.name = files::baseName(filePath_);
        skin.editor(g, area, v);
    } else if (view_ == View::Preview) {
        BrowserView b;
        b.url = filePath_;
        b.status = std::to_string(previewLines_.size()) + (previewLines_.size() == 1 ? " line" : " lines");
        b.lines = &previewLines_;
        b.scroll = previewScroll_;
        b.held = held_;
        b.hints = {{{DUp, DDown}, "scroll"}, {{DLeft, DRight}, "files"}, {{confirmBtn()}, "edit"}, {{backBtn()}, "back"}};
        b.layout = &previewLayout_;
        b.links = false;
        skin.browser(g, area, b);
    } else if (view_ == View::Image) {
        BrowserView b;
        b.url = filePath_;
        b.status = imageInfo_;
        b.lines = &kNoLines;
        b.image = image_.get();
        b.held = held_;
        b.hints = {{{DLeft, DRight}, "files"}, {{backBtn()}, "back"}};
        b.layout = &imageLayout_;
        b.links = false;
        skin.browser(g, area, b);
    } else {
        FilesView v;
        v.where = current_.name;
        v.path = path_;
        v.rows = &rows_;
        v.selected = sel_;
        v.first = first_;
        v.layout = &layout_;
        const ssh::State st = local_ ? ssh::State::Open : session_.status().state;
        const bool waiting = !local_ && connected() && (st == ssh::State::Connecting || session_.busy());
        v.busy = waiting;
        if (!connected()) {
            v.status = "not connected";
            v.empty = "Not connected. + for the connections.";
            v.hints = {{{Plus}, "connections"}};
        } else {
            if (waiting) v.status = st == ssh::State::Open ? "working\xE2\x80\xA6" : "connecting\xE2\x80\xA6";
            else if (st == ssh::State::Closed) v.status = "disconnected";
            else v.status = std::to_string(rows_.size()) + (rows_.size() == 1 ? " item" : " items");
            const size_t hidden = entries_.size() - shown_.size();
            if (!error_.empty()) v.empty = error_;
            else if (path_.empty()) v.empty = "Connecting\xE2\x80\xA6";
            else if (hidden) v.empty = "Only hidden files here (+ to show them).";
            else v.empty = "This folder is empty.";
            v.hints = {{{DUp, DDown}, "select"}, {{confirmBtn()}, "open"}};
            if (!path_.empty() && path_ != "/") v.hints.push_back({{backBtn()}, "up"});
            v.hints.push_back({{West}, "new file"});
            v.hints.push_back({{North}, "new folder"});
            v.hints.push_back({{Plus}, "menu"});
        }
        skin.files(g, area, v);
    }

    switch (menu_) {
        case Menu::HostKey:
            skin.menu(g, (lastState_ == ssh::State::ChangedHostKey ? "host key CHANGED: " : "new host key: ") + hostKey_,
                      menuItems(), menuSel_);
            break;
        case Menu::Delete: {
            const ssh::Entry* e = selected();
            const bool folder = e && e->dir && !e->link;
            const std::string what = e ? (folder ? "the folder " + e->name + " and everything in it" : e->name) : "";
            skin.menu(g, "delete " + what + "? It can't be undone.", menuItems(), menuSel_);
            break;
        }
        case Menu::Actions: skin.menu(g, "files", menuItems(), menuSel_); break;
        case Menu::PreviewActions:
        case Menu::TextActions:
        case Menu::ImageActions: skin.menu(g, files::baseName(filePath_), menuItems(), menuSel_); break;
        case Menu::Unsaved:
            skin.menu(g, files::baseName(filePath_) + " has unsaved changes", menuItems(), menuSel_);
            break;
        default: break;
    }
    conns_.render(g, area);
}

Help FilesApp::help() const {
    Help h = {
        {"Files",
         {
             {{}, {}, "The files of this Switch (its SD card) or of another computer over SFTP, managed where "
                      "they are. + lists " + localName_ + " first, then the saved connections (the same ones as "
                      "console). " + localName_ + " opens in padshell's folder, where notes.txt is."},
             {{}, {DUp, DDown}, "select"},
             {{}, {DLeft, DRight}, "a page up or down"},
             {{}, {}, "Either stick scrolls, faster the further it's pushed."},
             {{ZR}, {DUp, DDown}, "the first or last"},
             {{}, {confirmBtn()}, "open: a folder, a text file, an image or a Gempub book (.gpub, read in gemini)"},
             {{}, {backBtn()}, "up a folder"},
             {{}, {West}, "new text file"},
             {{}, {North}, "new folder"},
             {{}, {Plus}, "menu: rename, delete, refresh, hidden files, connections, help"},
             {{}, {}, "Deleting a folder deletes everything in it. If the connection is lost (after sleep, say), the "
                      "next action makes it again."},
         }},
        {"A text file",
         {
             {{}, {}, "A text file opens to be read first, without changes. Markdown, Gemtext, config files, logs and diffs are highlighted."},
             {{}, {DUp, DDown}, "scroll; either stick too"},
             {{}, {L, R}, "a page up or down"},
             {{ZR}, {DUp, DDown}, "the top or the bottom"},
             {{}, {DLeft, DRight}, "the previous or next file in the folder"},
             {{}, {confirmBtn()}, "edit it"},
             {{}, {backBtn()}, "back to the folder"},
             {{}, {Plus}, "menu: edit, close, help"},
         }},
        {"An image",
         {
             {{}, {}, "PNG, JPEG, GIF, WebP and BMP images are shown fitted to the screen."},
             {{}, {DLeft, DRight}, "the previous or next file in the folder"},
             {{}, {backBtn()}, "back to the folder"},
             {{}, {Plus}, "menu: close, help"},
         }},
        {"Editing a text file",
         {
             {{}, {}, "Text files up to 1 MB can be edited. New files open in the editor. On " + localName_ + ", a changed file is "
                      "also saved when you switch apps; on another computer, nothing is sent until you save."},
             {{}, {Plus}, "menu: save, close (back to the preview; asks about unsaved changes), help"},
         }},
    };
    for (HelpSection& s : conns_.help()) h.push_back(std::move(s));
    h.push_back(help::typing());
    h.push_back({"Editing (hold " + std::string(btnLabel(ZR)) + ")",
                 {
                     {{ZR}, {confirmBtn()}, "new line"},
                     {{ZR}, {backBtn()}, "backspace"},
                     {{ZR}, {West, North}, "undo, redo"},
                     {{ZR}, {DLeft, DUp, DDown, DRight}, "move the cursor"},
                 }});
    return h;
}
