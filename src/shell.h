// Owns the apps and the app launcher (press Minus). Its settings come in two
// pages: appearance (theme, font, background, margins) and input (button
// layout, letter layout, commit delay). Clicking the left stick toggles focus mode, which hides the
// top bar and, in notes and on browser pages, the button hints. All drawing
// is done by the skin.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app.h"

class Shell {
public:
    void add(std::unique_ptr<App> app);
    void update(const Gamepad& pad);
    void render(Gfx& g);
    void quit();

    bool running() const { return running_; }
    // Short message shown by the skin for a few seconds.
    void toast(std::string msg);

private:
    std::vector<std::string> launcherItems() const;
    void switchTo(int index);

    std::vector<std::unique_ptr<App>> apps_;
    int current_ = 0;
    bool launcher_ = false;
    // Which launcher page is open: the apps, the settings, or one of the
    // settings' two pages.
    enum class Page { Apps, Settings, Appearance, Input };
    Page page_ = Page::Apps;
    int sel_ = 0;
    bool running_ = true;
    bool focus_ = false;  // focus mode, toggled with the left stick click
    Gamepad pad_;  // last input, for controller diagrams
    std::string toast_;
    uint32_t toastUntil_ = 0;
};
