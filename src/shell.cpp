#include "shell.h"

#include <ctime>

#include "skin.h"

void Shell::add(std::unique_ptr<App> app) {
    apps_.push_back(std::move(app));
    if (apps_.size() == 1) apps_[0]->onEnter();
}

void Shell::toast(std::string msg) {
    toast_ = std::move(msg);
    toastUntil_ = SDL_GetTicks() + 2500;
}

void Shell::quit() {
    if (!apps_.empty()) apps_[current_]->onLeave();
    running_ = false;
}

void Shell::switchTo(int index) {
    if (index == current_) return;
    apps_[current_]->onLeave();
    current_ = index;
    apps_[current_]->onEnter();
}

std::vector<std::string> Shell::launcherItems() const {
    if (settings_)
        return {"theme: " + skins::themeName(skins::themeIndex()), "font: " + skins::fontName(skins::fontIndex()),
                "background: " + skins::backgroundName(), "buttons: " + skins::buttonsName(),
                "letters: " + skins::lettersName(), "commit delay: " + skins::commitName()};
    std::vector<std::string> items;
    for (const auto& a : apps_) items.push_back(a->heading());
    items.push_back("settings");
    items.push_back("quit");
    return items;
}

void Shell::update(const Gamepad& pad) {
    pad_ = pad;
    if (pad.hit(Minus)) {
        launcher_ = !launcher_;
        settings_ = false;
        sel_ = current_;
        return;
    }
    if (pad.hit(LStick) && !launcher_) {
        focus_ = !focus_;
        toast(focus_ ? "focus mode \xC2\xB7 click the left stick to leave" : "focus mode off");
        return;
    }
    if (!launcher_) {
        apps_[current_]->update(pad, *this);
        return;
    }
    if (settings_) {
        // Settings: each line cycles in place (A or left/right) so the change
        // previews behind the menu; B returns to the launcher.
        const int n = 6;
        if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
        if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
        if (pad.hit(backBtn())) {
            settings_ = false;
            sel_ = (int)apps_.size();  // back on "settings"
            return;
        }
        int step = (pad.hit(confirmBtn()) || pad.rep(DRight)) ? 1 : pad.rep(DLeft) ? -1 : 0;
        if (!step) return;
        if (sel_ == 0) skins::selectTheme(skins::themeIndex() + step);
        if (sel_ == 1) skins::selectFont(skins::fontIndex() + step);
        if (sel_ == 2) skins::cycleBackground(step);
        if (sel_ == 3) skins::cycleButtons(step);
        if (sel_ == 4) skins::cycleLetters(step);
        if (sel_ == 5) skins::cycleCommit(step);
        return;
    }
    // Launcher: apps, then "settings" and "quit".
    const int n = (int)apps_.size() + 2, settingsItem = n - 2, quitItem = n - 1;
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
    if (pad.hit(backBtn())) launcher_ = false;
    if (!pad.hit(confirmBtn())) return;
    if (sel_ == settingsItem) {
        settings_ = true;
        sel_ = 0;
        return;
    }
    launcher_ = false;
    if (sel_ == quitItem) quit();
    else switchTo(sel_);
}

void Shell::render(Gfx& g) {
    Skin& skin = skins::current();
    ShellView v;
    if (!apps_.empty()) {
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

    Rect area = skin.frame(g, v);
    if (!apps_.empty()) apps_[current_]->render(g, area);
    if (launcher_) skin.menu(g, settings_ ? "settings" : "apps", launcherItems(), sel_);
    skin.finish(g);
}
