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

// What the launcher shows about an app on its tile: a line or two of what
// it's doing, an unread count, and whether it's busy in the background.
struct Glance {
    std::string info;    // e.g. "notes.txt", "Haydn: Cello concerto"
    int badge = 0;       // e.g. unread messages
    bool alert = false;  // the badge is for the user (a mention)
    bool active = false; // running in the background (playing, connected)
};

class App {
public:
    virtual ~App() = default;
    virtual std::string title() const = 0;    // e.g. "files - notes.txt *"
    virtual std::string heading() const = 0;  // short lowercase name, e.g. "files"
    virtual void onEnter() {}                 // became the foreground app
    virtual void onLeave() {}                 // backgrounded or shell quitting: save state here
    virtual void onQuit() {}                  // padshell is quitting: stop threads, close devices
    virtual void update(const Gamepad& pad, Shell& shell) = 0;
    // Every frame, in front or not (before update): work that mustn't wait
    // for the app to be opened, such as reading what a connection received.
    virtual void tick(Shell&) {}
    // Opens a file of another app's in this one (files hands a book to
    // gemini): see Shell::openFile. False if it isn't a kind this app opens.
    // One that is but can't be shown sets `error`, a sentence for the user.
    virtual bool openFile(const std::string& name, const std::string& data, std::string& error) {
        (void)name, (void)data, (void)error;
        return false;
    }
    // Draw into `area`, normally by handing a view of the app to the skin.
    virtual void render(Gfx& g, Rect area) = 0;
    // The app's controls, for the help screen its menu opens (Shell::showHelp).
    virtual Help help() const { return {}; }
    // Listed under "games" in the launcher, not with the apps.
    virtual bool game() const { return false; }
    // For the launcher's tiles. By default the part of the title after the
    // name ("files - notes.txt" gives "notes.txt").
    virtual Glance glance() const {
        Glance g;
        const std::string t = title(), h = heading();
        for (const char* sep : {" - ", " \xC2\xB7 "})
            if (t.rfind(h + sep, 0) == 0) g.info = t.substr(h.size() + std::string(sep).size());
        return g;
    }
};
