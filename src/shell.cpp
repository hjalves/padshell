#include "shell.h"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "platform.h"
#include "skin.h"
#include "version.h"

// No app is open at launch (the home screen); the first is entered when
// picked from the launcher.
void Shell::add(std::unique_ptr<App> app) { apps_.push_back(std::move(app)); }

void Shell::toast(std::string msg) {
    toast_ = std::move(msg);
    toastUntil_ = SDL_GetTicks() + 2500;
}

void Shell::quit() {
    if (current_ >= 0) apps_[current_]->onLeave();
    for (auto& a : apps_) a->onQuit();  // before SDL_Quit: e.g. the radio's audio
    listener_.reset();  // joins its thread: none may outlive the app
    running_ = false;
}

void Shell::syncListener() {
    const bool want = skins::nxlinkListen();
    if (want == (listener_ != nullptr)) return;
    if (!want) {
        listener_.reset();
        return;
    }
    auto l = std::make_unique<netload::Listener>(platform::netloadPath);
    if (!l->ok()) {
        toast("nxlink: " + l->error());
        return;
    }
    listener_ = std::move(l);
    address_ = platform::localAddress();
}

void Shell::pollListener() {
    if (!listener_) return;
    const netload::Progress p = listener_->progress();
    if (p.active) {
        const int pct = p.total ? (int)(p.done * 100 / p.total) : 0;
        toast("receiving " + p.name + " \xC2\xB7 " + std::to_string(pct) + "%");
    }
    while (std::optional<netload::Event> ev = listener_->poll()) {
        if (!ev->ok) {
            toast("nxlink: " + ev->error);
        } else if (platform::launchNext(ev->path, ev->args, ev->host)) {
            quit();  // hbloader starts the new build once we exit
            return;
        } else {
            toast("received " + ev->path);
        }
    }
}

void Shell::switchTo(int index) {
    if (index == current_) return;
    if (current_ >= 0) apps_[current_]->onLeave();
    current_ = index;
    apps_[current_]->onEnter();
}

std::vector<std::string> Shell::launcherItems() const {
    switch (page_) {
        // The pages for padshell as a whole, then one per app with settings.
        case Page::Settings: return {"appearance", "input", "system", "files", "terminal"};
        case Page::Appearance:
            return {"skin: " + skins::skinName(), "theme: " + skins::themeName(skins::themeIndex()),
                    "font: " + skins::fontName(skins::fontIndex()),
                    "background: " + skins::backgroundName(), "side margins: " + skins::sideMarginName(),
                    "top & bottom margins: " + skins::topMarginName()};
        case Page::Input:
            return {"buttons: " + skins::buttonsName(), "letters: " + skins::lettersName(),
                    "commit delay: " + skins::commitName()};
        case Page::System: {
            std::string state = "off";
            if (listener_) state = address_.empty() ? "on" : "on \xC2\xB7 " + address_;
            else if (skins::nxlinkListen()) state = "on \xC2\xB7 not listening";
            std::string res = std::to_string(outW_) + " \xC3\x97 " + std::to_string(outH_);
            return {"nxlink listener: " + state, "resolution: " + res, "version: " PADSHELL_VERSION};
        }
        case Page::Files: return {"editor text size: " + skins::editorSizeName()};
        case Page::Terminal: return {"colours: " + skins::termColorsName()};
        case Page::Apps: break;
    }
    std::vector<std::string> items;
    for (const auto& a : apps_) items.push_back(a->heading());
    items.push_back("settings");
    items.push_back("quit");
    return items;
}

void Shell::showHelp() {
    if (current_ < 0) return;
    helpContent_ = apps_[current_]->help();
    helpContent_.push_back(help::everywhere());
    helpScroll_ = 0;
    help_ = true;
}

// The help: the D-pad (or a stick) scrolls, B or + closes it.
void Shell::updateHelp(const Gamepad& pad) {
    if (pad.hit(backBtn()) || pad.hit(Plus) || pad.hit(confirmBtn())) {
        help_ = false;
        return;
    }
    const float page = std::max(60, helpLayout_.visible - 60);
    if (pad.rep(DDown)) helpScroll_ += 80;
    if (pad.rep(DUp)) helpScroll_ -= 80;
    if (pad.rep(DRight)) helpScroll_ += page;
    if (pad.rep(DLeft)) helpScroll_ -= page;
    const float stick = std::fabs(pad.ly) > std::fabs(pad.ry) ? pad.ly : pad.ry;
    if (std::fabs(stick) > 0.2f) helpScroll_ += stick * 18;
    helpScroll_ = std::clamp(helpScroll_, 0.0f, (float)std::max(0, helpLayout_.height - helpLayout_.visible));
}

void Shell::update(const Gamepad& pad) {
    pad_ = pad;
    if (!listenerSynced_) {
        listenerSynced_ = true;
        syncListener();
    }
    pollListener();
    if (!running_) return;
    if (pad.hit(Minus)) {
        help_ = false;
        launcher_ = !launcher_;
        page_ = Page::Apps;
        sel_ = std::max(current_, 0);
        return;
    }
    if (pad.hit(LStick) && !launcher_) {
        focus_ = !focus_;
        toast(focus_ ? "focus mode \xC2\xB7 click the left stick to leave" : "focus mode off");
        return;
    }
    if (!launcher_ && help_) return updateHelp(pad);
    if (!launcher_) {
        if (current_ >= 0) apps_[current_]->update(pad, *this);
        else if (pad.hit(confirmBtn())) launcher_ = true;  // home: A opens the launcher too
        return;
    }
    const int n = (int)launcherItems().size();
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;

    if (page_ == Page::System) {
        if (pad.hit(backBtn())) {
            sel_ = 2;
            page_ = Page::Settings;
            return;
        }
        if (sel_ == 0 && (pad.hit(confirmBtn()) || pad.hit(DLeft) || pad.hit(DRight))) {
            skins::setNxlinkListen(!skins::nxlinkListen());
            syncListener();
        }
        return;
    }
    if (page_ == Page::Appearance || page_ == Page::Input || page_ == Page::Files || page_ == Page::Terminal) {
        // Each line cycles in place (A or left/right) so the change previews
        // behind the menu; B goes back to the settings, on this page's line.
        if (pad.hit(backBtn())) {
            sel_ = page_ == Page::Appearance ? 0 : page_ == Page::Input ? 1 : page_ == Page::Files ? 3 : 4;
            page_ = Page::Settings;
            return;
        }
        const int step = (pad.hit(confirmBtn()) || pad.rep(DRight)) ? 1 : pad.rep(DLeft) ? -1 : 0;
        if (!step) return;
        if (page_ == Page::Appearance) {
            if (sel_ == 0) skins::cycleSkin(step);
            if (sel_ == 1) skins::selectTheme(skins::themeIndex() + step);
            if (sel_ == 2) skins::selectFont(skins::fontIndex() + step);
            if (sel_ == 3) skins::cycleBackground(step);
            if (sel_ == 4) skins::cycleSideMargin(step);
            if (sel_ == 5) skins::cycleTopMargin(step);
        } else if (page_ == Page::Files) {
            if (sel_ == 0) skins::cycleEditorSize(step);
        } else if (page_ == Page::Terminal) {
            if (sel_ == 0) skins::cycleTermColors(step);
        } else {
            if (sel_ == 0) skins::cycleButtons(step);
            if (sel_ == 1) skins::cycleLetters(step);
            if (sel_ == 2) skins::cycleCommit(step);
        }
        return;
    }
    if (page_ == Page::Settings) {
        // The settings pages; B goes back to the launcher, on "settings".
        if (pad.hit(backBtn())) {
            page_ = Page::Apps;
            sel_ = (int)apps_.size();
            return;
        }
        if (pad.hit(confirmBtn()) || pad.hit(DRight)) {
            static const Page pages[] = {Page::Appearance, Page::Input, Page::System, Page::Files, Page::Terminal};
            page_ = pages[sel_];
            sel_ = 0;
        }
        return;
    }
    // Launcher: apps, then "settings" and "quit".
    const int settingsItem = n - 2, quitItem = n - 1;
    if (pad.hit(backBtn())) launcher_ = false;
    if (!pad.hit(confirmBtn())) return;
    if (sel_ == settingsItem) {
        page_ = Page::Settings;
        sel_ = 0;
        return;
    }
    launcher_ = false;
    if (sel_ == quitItem) quit();
    else switchTo(sel_);
}

void Shell::render(Gfx& g) {
    SDL_GetRendererOutputSize(g.sdl(), &outW_, &outH_);  // for settings · system
    Skin& skin = skins::current();
    ShellView v;
    if (current_ >= 0) {
        v.heading = apps_[current_]->heading();
        v.title = apps_[current_]->title();
    }
    char clock[16];
    std::time_t now = std::time(nullptr);
    std::strftime(clock, sizeof clock, "%H:%M", std::localtime(&now));
    v.clock = clock;
    if (SDL_GetTicks() < toastUntil_) v.toast = toast_;
    v.pad = &pad_;
    v.focus = focus_ && !launcher_;  // the launcher shows the full frame
    if (!platform::battery(v.battery, v.charging)) v.battery = -1;

    Rect area = skin.frame(g, v);
    if (current_ >= 0 && help_) {
        HelpView hv;
        hv.title = apps_[current_]->heading();
        hv.help = &helpContent_;
        hv.scroll = (int)helpScroll_;
        hv.layout = &helpLayout_;
        skin.help(g, area, hv);
    } else if (current_ >= 0) {
        apps_[current_]->render(g, area);
    } else {
        HomeView home;
        home.version = PADSHELL_VERSION;
        skin.home(g, area, home);
    }
    if (launcher_) {
        const char* title = page_ == Page::Settings     ? "settings"
                            : page_ == Page::Appearance ? "settings \xC2\xB7 appearance"
                            : page_ == Page::Input      ? "settings \xC2\xB7 input"
                            : page_ == Page::System     ? "settings \xC2\xB7 system"
                            : page_ == Page::Files      ? "settings \xC2\xB7 files"
                            : page_ == Page::Terminal   ? "settings \xC2\xB7 terminal"
                                                        : "apps";
        skin.menu(g, title, launcherItems(), sel_);
    }
    skin.finish(g);
}
