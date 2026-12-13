#pragma once
#include <string>
#include <vector>

#include "../pad.h"

// The letters the games play with: which letter buttons are in, and how
// many letters of each (from the first, the ones fewest presses away; 0 for
// all). Chosen in the games' menus, shared by them and kept in games.ini
// (keys=, a mask of the buttons; reach=).
namespace letterset {
void load(const std::string& dataDir);  // once is enough; later calls do nothing
void save();
bool on(Btn b);
void toggle(Btn b);  // never turns the last button off
int reach();
void cycleReach(int step);  // all, 1, 2, 3
void reset();               // every letter
std::string letters();      // in play, in the current layout
std::string name();         // "all letters", or the letters, e.g. "a e n o t"
}  // namespace letterset

// The letters submenu: a line per button (on or off, with its letters), the
// letters per button, and "all letters". A toggles, left and right change
// the letters per button, B or + closes it.
class LetterMenu {
public:
    void open();
    bool active() const { return active_; }
    // Returns true on the frame it closes having changed the letters.
    bool update(const Gamepad& pad);
    std::string title() const;
    std::vector<std::string> items() const;
    int selected() const { return sel_; }

private:
    bool active_ = false, changed_ = false;
    int sel_ = 0;
};
