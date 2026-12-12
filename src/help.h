// Each app's help: its controls, in sections of rows. A row shows the
// buttons held (e.g. ZR), then the buttons pressed with them (several are
// alternatives or a group, e.g. the D-pad), then what they do. Buttons are
// drawn as badges, so the labels follow the controller. A row without
// buttons is a line of text. The shell shows it from an app's menu.
#pragma once
#include <string>
#include <vector>

#include "pad.h"

struct HelpRow {
    std::vector<Btn> hold, keys;
    std::string text;
};
struct HelpSection {
    std::string title;
    std::vector<HelpRow> rows;
};
using Help = std::vector<HelpSection>;

namespace help {
// Typing with multi-tap, shared by the apps that take text.
HelpSection typing();
// What works in every app (the launcher, focus mode, menus).
HelpSection everywhere();
}  // namespace help
