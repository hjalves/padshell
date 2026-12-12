#include "help.h"

namespace help {

HelpSection typing() {
    return {"Typing",
            {
                {{}, {South, West, North, East, DDown, DLeft, DUp, DRight}, "letters, in groups of three or four"},
                {{}, {}, "Press a button again for the next letter of its group. The letter goes in after the "
                         "commit delay (in settings), or at once when you press another button."},
                {{ZL}, {}, "hold for digits and symbols on the same buttons"},
                {{}, {L}, "capital for the next letter (or hold a letter's button)"},
                {{}, {R}, "space"},
                {{}, {ZR}, "tap to put the letter in now, for two in a row from one group"},
            }};
}

HelpSection everywhere() {
    return {"Everywhere",
            {
                {{}, {Minus}, "apps and settings"},
                {{}, {Plus}, "the app's menu (this help is in it)"},
                {{}, {LStick}, "click: focus mode, more room for the app"},
                {{}, {DUp, DDown}, "in menus: move"},
                {{}, {confirmBtn()}, "in menus: choose"},
                {{}, {backBtn()}, "in menus: back, or close"},
            }};
}

}  // namespace help
