// Owns the apps and the app launcher (press Minus). Its settings come in three
// pages: appearance (theme, font, background, margins), input (button
// layout, letter layout, commit delay) and system (the nxlink listener, which
// receives a new build and restarts into it, the output resolution and the
// version). Clicking the left stick toggles focus mode, which hides the
// top bar and, in the text editor and on browser pages, the button hints. All drawing
// is done by the skin.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "netload.h"
#include "skin.h"

class Shell {
public:
    void add(std::unique_ptr<App> app);
    void update(const Gamepad& pad);
    void render(Gfx& g);
    void quit();

    bool running() const { return running_; }
    // Short message shown by the skin for a few seconds.
    void toast(std::string msg, uint32_t ms = 2500);
    // Opens a file in the app that takes its kind (App::openFile), which
    // comes to the front. False, with `error` set, if none could.
    bool openFile(const std::string& name, const std::string& data, std::string& error);
    // Goes back to the app a file was opened from, if there is one.
    void returnFromFile();
    // Shows the app in front's help (App::help) until B closes it.
    void showHelp();
    // For the contact sheet (sheet.h): the apps, and opening one directly
    // (-1: the home screen), with the launcher and help closed.
    int appCount() const { return (int)apps_.size(); }
    std::string appHeading(int i) const { return apps_[i]->heading(); }
    void openApp(int index);
    // And the launcher on its games page.
    void openGames();
    // Whether `app` is on screen: in front, with no launcher or help over it.
    bool showing(const App* app) const {
        return current_ >= 0 && apps_[current_].get() == app && !launcher_ && !help_;
    }

private:
    std::vector<std::string> launcherItems() const;
    void switchTo(int index);
    void syncListener();  // starts or stops the nxlink listener to match the setting
    void pollListener();
    void updateHelp(const Gamepad& pad);

    std::vector<std::unique_ptr<App>> apps_;
    int current_ = -1;  // the app in front; -1 for none (the home screen)
    int openedFrom_ = -1;  // the app that last opened a file in another
    bool launcher_ = true;  // padshell starts on the launcher; B closes it to the home screen
    // Which launcher page is open: the apps, the settings, or one of the
    // settings' pages.
    enum class Page { Apps, Games, Settings, Appearance, Input, System, Files, Terminal, Weather };
    Page page_ = Page::Apps;
    int sel_ = 0;
    // The apps (indexes into apps_) on the launcher's first page and on its
    // games page, in the order added.
    std::vector<int> launcherApps() const;
    std::vector<int> gameApps() const;
    bool running_ = true;
    bool focus_ = false;  // focus mode, toggled with the left stick click
    Gamepad pad_;  // last input, for controller diagrams
    std::unique_ptr<netload::Listener> listener_;
    bool listenerSynced_ = false;
    std::string address_;  // where nxlink can reach us, shown in the settings
    int outW_ = 0, outH_ = 0;  // real output size in pixels, shown in the settings
    bool help_ = false;
    Help helpContent_;
    float helpScroll_ = 0;
    HelpLayout helpLayout_;
    std::string toast_;
    uint32_t toastUntil_ = 0;
};
