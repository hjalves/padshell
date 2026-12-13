// The unit of the "OS": every program in the shell (editor, Gemini browser,
// weather...) is an App living in the same process. Homebrew can't really run
// several .nro files at once, so multitasking happens here instead.
#pragma once
#include <string>
#include <vector>

#include "gfx.h"
#include "help.h"
#include "pad.h"

class Shell;

class App {
public:
    virtual ~App() = default;
    virtual std::string title() const = 0;    // e.g. "files - notes.txt *"
    virtual std::string heading() const = 0;  // short lowercase name, e.g. "files"
    virtual void onEnter() {}                 // became the foreground app
    virtual void onLeave() {}                 // backgrounded or shell quitting: save state here
    virtual void onQuit() {}                  // padshell is quitting: stop threads, close devices
    virtual void update(const Gamepad& pad, Shell& shell) = 0;
    // Draw into `area`, normally by handing a view of the app to the skin.
    virtual void render(Gfx& g, Rect area) = 0;
    // The app's controls, for the help screen its menu opens (Shell::showHelp).
    virtual Help help() const { return {}; }
    // Listed under "games" in the launcher, not with the apps.
    virtual bool game() const { return false; }
};
