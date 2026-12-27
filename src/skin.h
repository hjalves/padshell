// Skins: interchangeable visual designs. The shell and the editor keep all
// state and behaviour; each frame they hand a read-only "view" of it to the
// current skin, which draws everything. One file per skin in src/skins/.
#pragma once
#include <cmath>
#include <string>
#include <vector>

#include "gemini/gemtext.h"
#include "app.h"
#include "gfx.h"
#include "help.h"
#include "multitap.h"
#include "pad.h"
#include "fall.h"
#include "tutor.h"

// Key hints for a hint line: the buttons, and what they do.
using KeyHints = std::vector<std::pair<std::vector<Btn>, std::string>>;

struct ShellView {
    std::string heading;  // short lowercase app name, e.g. "files"
    std::string title;    // longer app title, e.g. "files - notes.txt *"
    std::string clock;    // "HH:MM"
    std::string toast;    // transient message, empty if none
    const Gamepad* pad = nullptr;  // last input, for controller diagrams
    bool focus = false;   // focus mode: no top bar, and pages without their hints
    int battery = -1;     // charge in percent, -1 without a battery
    bool charging = false;
};

struct WrapRow { int line; size_t from, to; bool first; };

struct EditorView {
    const std::vector<std::string>* lines = nullptr;
    bool modified = false;
    const MultiTap* tap = nullptr;
    uint32_t held = 0;                  // buttons currently down
    int cursorLine = 0, cursorCol = 0;  // cursor position (codepoint column)
    std::string name;                   // the file being edited
    // An app's own ZR chords for the hints, in order (D-pad arrows before
    // the last one's label get an empty label); null for the editor's.
    const std::vector<std::pair<Btn, std::string>>* commands = nullptr;

    MultiTap::Mode mode() const { return tap->mode(); }
    bool empty() const { return lines->size() == 1 && (*lines)[0].empty(); }
    int lineCount() const { return (int)lines->size(); }
    size_t chars() const;

    // The document as displayed: the pending character (if any) inserted at
    // the cursor, wrapped into rows of at most `cols` codepoints, and where
    // the cursor cell lands. The cursor's line always has room for its cell.
    struct Layout {
        std::vector<std::string> lines;
        std::vector<WrapRow> rows;
        int cursorRow = 0, cursorX = 0;
        std::string_view rowText(const WrapRow& r) const {
            return std::string_view(lines[r.line]).substr(r.from, r.to - r.from);
        }
    };
    Layout layout(int cols) const;
};

// Written by the skin while drawing a page, read back by the browser on the
// next frame to scroll and move between links.
struct BrowserLayout {
    int rows = 0;     // visual rows in the page
    int visible = 1;  // rows that fit on screen
    std::vector<std::pair<int, int>> links;  // first and last row of each link
};

struct Image;
namespace qr { struct Code; }

struct BrowserView {
    std::string url;
    std::string status;  // e.g. "20 text/gemini", "loading..."
    bool loading = false;
    // The key hints under the page, e.g. {{West}, "address"}; they change
    // while ZR is held to show its chords.
    std::vector<std::pair<std::vector<Btn>, std::string>> hints;
    const std::vector<gem::Line>* lines = nullptr;
    const Image* image = nullptr;  // an image page (lines are then empty)
    bool links = true;  // a page that can have links: room for the selected one's address
    const qr::Code* qr = nullptr;  // drawn to the right of the lines
    int selected = -1;   // link index
    std::string linkUrl;  // the selected link's address, resolved against the page
    float scroll = 0;    // first visible row (fractional for smooth scrolling)
    uint32_t held = 0;
    // Address bar or a Gemini input prompt (status 10/11).
    bool input = false;
    std::string prompt;
    bool sensitive = false;
    bool multiline = false;     // line breaks allowed (Gemini status 10)
    int requestBytes = -1;      // size of the URL the input would send, or -1
    int maxRequestBytes = 0;
    EditorView field;
    BrowserLayout* layout = nullptr;  // filled in by the skin
};

// The typing tutor: a lesson's text with the position, the hint for the next
// character after a pause, or the lesson's results.
struct TutorView {
    std::string layout;           // letter layout, "abc" or "nrst"
    int lesson = 1, lessons = 1;  // 1-based lesson number, and how many
    std::string fresh;            // letters new in this lesson
    std::string practice;         // practising chosen letters, not a lesson: their name (letterset::name)
    const std::string* text = nullptr;
    size_t pos = 0;               // next character to type
    uint32_t errorAge = UINT32_MAX;  // ms since a wrong character was committed
    std::string wrong;            // that character
    // Hint for the next character: its button and its place in the group.
    bool hint = false;
    Btn hintBtn = (Btn)0;
    char hintChar = 0;
    // Results screen.
    bool results = false;
    tutor::Result result;
    std::string nextFresh;  // letters the next lesson adds, empty for the last one
    bool lastLesson = false;
    EditorView input;      // multi-tap state and held buttons, for the status line
};

// The home screen, shown at launch before any app is open.
struct HomeView {
    std::string version;  // e.g. "0.0.4"
};

// Falling words: the game itself, and its best score.
struct FallView {
    const fall::Game* game = nullptr;
    uint32_t now = 0;      // ms, for flashes and the "+points" pops
    int best = 0;          // best score before this game
    std::string letters;   // the letters in play, e.g. "all letters"
    std::string back = "menu";  // what B does on the game-over card
    EditorView input;      // multi-tap state and held buttons, for the status line
};

// The letter-layout games (src/apps/games.*): a header (score, info, lives,
// a time bar), a list of things to draw in the play area, the game-over card
// and, for the games that type, the status line. Positions are fractions of
// the play area, so every skin can give it a different size.
struct GameView {
    struct Item {
        enum Kind { Text, Box, Button } kind = Text;
        // Colours from the theme; Btn is `btn`'s own colour.
        enum Role { Normal, Muted, Accent, Good, Bad, Warn, Dark, Surface, Raised, Bg, Btn_ } role = Normal;
        float x = 0, y = 0;  // Text: anchor (by `align`, centred vertically); Box: top left; Button: centre
        float w = 0, h = 0;  // Box: size
        std::string text;
        int px = 32;         // Text: font size; Button: badge size
        bool bold = false;
        int align = 0;       // -1 left, 0 centre, 1 right
        // Text being typed: the first `done` characters in the good colour,
        // the next underlined (in the item's colour), the rest as normal.
        int done = -1;
        Btn btn = (Btn)0;
        float alpha = 1;
    };
    static Item text(float x, float y, std::string s, int px, Item::Role r = Item::Normal, bool bold = false,
                     int align = 0) {
        Item i;
        i.x = x, i.y = y, i.text = std::move(s), i.px = px, i.role = r, i.bold = bold, i.align = align;
        return i;
    }
    static Item box(float x, float y, float w, float h, Item::Role r, float alpha = 1, Btn b = (Btn)0) {
        Item i;
        i.kind = Item::Box, i.x = x, i.y = y, i.w = w, i.h = h, i.role = r, i.alpha = alpha, i.btn = b;
        return i;
    }
    static Item button(float x, float y, Btn b, int px, Item::Role r = Item::Btn_) {
        Item i;
        i.kind = Item::Button, i.x = x, i.y = y, i.btn = b, i.px = px, i.role = r;
        return i;
    }

    std::string title;               // the game's name, for the skins that show one
    std::string score, info;         // top left, and the middle (muted)
    int lives = -1, maxLives = 3;    // squares at the top right (none for -1)
    float timeLeft = -1;             // 0..1, a bar under the header (none for < 0)
    std::vector<Item> items;
    // The game-over card, its hints once `hints` (after a guard).
    bool over = false, hints = false, newBest = false;
    std::string overTitle = "game over";
    std::vector<std::string> overLines;  // the first one is the score line
    std::string again = "play again", back = "menu";
    bool status = false;  // the multi-tap status line under the play area
    EditorView input;
};

// The SSH app: the terminal's cells, written by the remote shell (or by
// local prompts), and the multi-tap state for the status line. The skin
// writes the grid size that fits back into `layout`; the app resizes the
// terminal (and the remote pseudo-terminal) to it.
namespace term { class Terminal; }
struct TermLayout {
    int cols = 0, rows = 0;
};
struct TermView {
    const term::Terminal* term = nullptr;
    std::string where;    // e.g. "dk@rpi.local", shown above the terminal
    std::string status;   // e.g. "connected", "connecting..."
    bool ctrl = false;    // Ctrl is armed for the next letter
    EditorView input;     // multi-tap state and held buttons
    TermLayout* layout = nullptr;
};

// The launcher's first page in one of the horizontal layouts ("tiles",
// "carousel" or "dock"; "list" uses the menu): the apps, with what each is
// doing, and the rest (games, settings, quit). The games page is drawn the
// same way: the games as its apps, nothing in `more`.
struct LauncherView {
    struct Item {
        std::string name;
        Glance glance;
        bool current = false;  // the app in front
    };
    std::string style;
    std::string title = "apps";  // the page's heading: "apps" or "games"
    bool sub = false;            // a page under the first: B goes back to it
    std::vector<Item> apps, more;
    bool inMore = false;  // the selection is in `more`
    int sel = 0;          // within its row
};

// IRC: a buffer (a channel, a conversation or the server's messages) with
// the buffers as tabs along the top and the message being typed under it.
// The skin says how far up the lines can scroll.
struct ChatLayout {
    int maxScroll = 0;  // rows the lines can scroll up (from the bottom)
    int page = 1;       // rows that show
    int inputTop = 0;   // the input's first row shown, kept between frames
};
struct ChatView {
    struct Line {
        enum Kind { Message, Action, Notice, Event, Error, Info };
        Kind kind = Message;
        std::string time;  // "17:12"
        std::string nick;  // empty for lines without one
        std::string text;
        bool self = false, highlight = false;
        bool unreadMark = false;  // the first unread line: a rule above it
    };
    struct Tab {
        std::string name;
        int unread = 0;
        bool highlight = false;  // one of the unread mentions this user
        bool current = false;
        bool server = false;     // a network's own buffer
        bool off = false;        // a channel left, or a network not connected
    };
    std::string where;   // the network, e.g. "libera"
    std::string target;  // the buffer, e.g. "#padshell"
    std::string topic;
    std::string status;  // e.g. "12 people", "connecting…"
    std::vector<Tab> tabs;
    const std::vector<Line>* lines = nullptr;
    int scroll = 0;      // rows scrolled up from the newest
    float scrollFrac = 0;  // and part of the next row (the stick scrolls smoothly)
    EditorView input;    // the message being typed
    std::string placeholder;  // shown in the empty input, e.g. "message #padshell"
    ChatLayout* layout = nullptr;
};

// weather: a place's forecast, from now through the next hours and days.
// Temperatures in °C, NAN when unknown; symbols are MET's codes
// ("partlycloudy_day"), drawn by the skin.
struct WeatherView {
    struct Hour {
        std::string time;    // "19"
        std::string symbol;
        float temp = NAN;
        float precip = NAN;  // mm in that hour
    };
    struct Day {
        std::string name;    // "today", "Mon 14"
        std::string symbol;
        float min = NAN, max = NAN;
        float precip = 0;    // mm
    };
    std::string place;       // "Lisbon"
    std::string where;       // e.g. "2 of 3"
    std::string status;      // "updated 18:38", "updating…", or what went wrong
    bool problem = false;    // status is an error
    bool has = false;        // there's a forecast to show
    std::string empty;       // shown instead when there isn't
    std::string symbol, summary;  // now
    float temp = NAN;
    std::vector<std::pair<std::string, std::string>> details;  // ("wind", "5 m/s NW")
    std::vector<Hour> hours;
    // Sunrises and sunsets during the hours: where, in columns from the
    // first hour's (1.5 = halfway between the second and third), and when.
    struct Sun {
        float at = 0;
        bool rise = false;
        std::string time;  // "07:48"
    };
    std::vector<Sun> sun;
    std::vector<Day> days;
    KeyHints hints;
};

// An app's help, scrolled by the shell: the skin says how tall it is and
// how much of it shows.
struct HelpLayout {
    int height = 0, visible = 0;
};
struct HelpView {
    std::string title;  // e.g. "files"
    const Help* help = nullptr;
    int scroll = 0;     // pixels from the top
    HelpLayout* layout = nullptr;
};

// files: a remote folder's contents over SFTP.
struct FilesLayout {
    int visible = 1;  // rows that fit
};
struct FilesView {
    struct Row {
        std::string name, size, date;  // size empty for folders
        bool dir = false, link = false;
    };
    std::string where;   // the connection's name
    std::string path;    // the folder
    std::string status;  // e.g. "12 items", "loading..."
    bool busy = false;   // waiting for the server
    const std::vector<Row>* rows = nullptr;
    std::string empty;   // shown when there are no rows
    int selected = -1, first = 0;  // selected row, first row shown
    std::vector<std::pair<std::vector<Btn>, std::string>> hints;
    FilesLayout* layout = nullptr;
};

// The radio: the station list, which one plays, and what's on.
struct RadioView {
    struct Station { std::string name, description; };
    std::vector<Station> stations;
    int selected = 0;
    int playing = -1;        // index of the station playing, -1 when stopped
    std::string source;      // who runs the highlighted station
    std::string state;       // "connecting", "playing", "reconnecting: ..."
    std::string nowPlaying;  // the stream's title, usually "Artist - Title"
    bool live = false;       // audio is coming out
};

// Where things go on screen, worked out once by each skin (from its
// margins, and for focus mode) so that everything drawn agrees with it:
// an app's scene goes in `content`, inside the skin's box or panel; its key
// hints on `hints`; and a menu covers (or dims) all of `content`, its own
// box opaque. Skins and scenes take their places from here rather than
// from offsets of their own.
struct Layout {
    Rect content;
    Rect hints;  // empty in focus mode, which has no hint line
};

class Skin {
public:
    virtual ~Skin() = default;
    virtual const char* name() const = 0;
    // Background and shell chrome. Returns the area the app may draw in.
    virtual Rect frame(Gfx& g, const ShellView& v) = 0;
    // This frame's layout (valid once frame() has run: it follows focus mode).
    virtual Layout layout() const = 0;
    // The frame around an app's scene: the skin's box or panel, titled,
    // and `hints` on the hint line (not in focus mode). Returns
    // layout().content, where the scene goes. A view that's a scene and its
    // hints needs no code in the skins: see weather().
    virtual Rect appPanel(Gfx& g, const std::string& title, const KeyHints& hints) = 0;
    virtual void editor(Gfx& g, Rect area, const EditorView& v) = 0;
    virtual void browser(Gfx&, Rect, const BrowserView&) {}
    virtual void tutor(Gfx&, Rect, const TutorView&) {}
    virtual void fall(Gfx&, Rect, const FallView&) {}
    virtual void game(Gfx&, Rect, const GameView&) {}
    virtual void home(Gfx&, Rect, const HomeView&) {}
    virtual void radio(Gfx&, Rect, const RadioView&) {}
    virtual void terminal(Gfx&, Rect, const TermView&) {}
    virtual void help(Gfx&, Rect, const HelpView&) {}
    virtual void files(Gfx&, Rect, const FilesView&) {}
    virtual void chat(Gfx&, Rect, const ChatView&) {}
    virtual void weather(Gfx& g, Rect area, const WeatherView& v);  // appPanel() and the scene
    // The horizontal launchers, in `area` (the app's, which the shell
    // leaves empty for tiles and carousel; the dock goes over the app).
    virtual void launcher(Gfx& g, Rect area, const LauncherView& v);
    // A modal list (app launcher, editor menu), drawn over everything.
    // Extra button hints for a menu's status line, after select and cancel.
    using MenuHints = std::vector<std::pair<Btn, std::string>>;
    virtual void menu(Gfx& g, const std::string& title, const std::vector<std::string>& items, int sel,
                      const MenuHints& extra = {}) = 0;
    // Called last each frame (post-processing, upscaling...).
    virtual void finish(Gfx&) {}
};

namespace skins {
Skin& current();

// The skin (the whole visual design: flat, hud, block...: see kSkins in skins/settings.cpp), saved in settings.ini like the rest. Cycling wraps around and saves.
std::string skinName();
void cycleSkin(int step);
// The colour theme and the font are chosen independently of the skin in the app menu and
// saved in settings.ini. Selecting wraps around and saves.
int themeCount();
int themeIndex();
std::string themeName(int i);
void selectTheme(int i);
int fontCount();
int fontIndex();
std::string fontName(int i);
void selectFont(int i);
// The launcher's layout: "tiles", "carousel", "dock" or "list".
std::string launcherName();
void cycleLauncher(int step);
// Moving background behind any theme: "none", "starfield", "warp",
// "asteroids", "galaxy", "planet", "constellations", "fireflies", "meteors",
// "snow", "grid", "city", "ridges", "waves" or "circuit".
std::string backgroundName();
void cycleBackground(int step);
// Button layout (see PadLayoutChoice in pad.h): auto, xbox or nintendo.
std::string buttonsName();  // e.g. "auto (nintendo)"
void cycleButtons(int step);
// Letter layout (abc or nrst) and commit delay, see MultiTap.
std::string lettersName();
void cycleLetters(int step);
std::string commitName();  // e.g. "1000 ms"
void cycleCommit(int step);
// Margins: the side margin, and the top one (the bottom follows it).
std::string sideMarginName();  // e.g. "64 px"
void cycleSideMargin(int step);
std::string topMarginName();
void cycleTopMargin(int step);
// The terminal's 16 ANSI colours: tuned to the theme (dark or light) for
// contrast, or libvterm's standard ones (see term::Colors).
bool termColorsTuned();
std::string termColorsName();
void cycleTermColors(int step);
bool themeIsLight();
// The text editor's size (files): "small (28 px)", "medium (38 px)" (the
// default) or "large (48 px)"; its font size, line pitch and cursor height.
std::string editorSizeName();
void cycleEditorSize(int step);
int editorPx();
int editorLineH();
int editorCursorH();
// The weather app's hourly forecast: a step of 1 (every hour) or 3 hours.
int weatherHours();
std::string weatherHoursName();  // "every hour", "every 3 hours"
void cycleWeatherHours(int step);
// The stats overlay over everything: frame times, memory, caches (overlay.h).
bool statsOverlay();
void setStatsOverlay(bool on);
// Listen for builds sent with nxlink while padshell runs (see netload.h).
bool nxlinkListen();
void setNxlinkListen(bool on);
void loadSettings(const std::string& path);

// Layout notes: a skin or scene that had to drop or squeeze something says
// so ("weather: 3 of 5 details fit"), so it shows in the log (with
// PADSHELL_LAYOUT=1, each note once) and on the contact sheet
// (tools/contact-sheet.sh), not only on screen when someone happens to look.
void layoutNote(const std::string& note);
// The notes since the last call, each once (for the contact sheet).
std::vector<std::string> takeLayoutNotes();

// --- helpers shared by skins ---
// Characters of a group with the current case applied, joined by `sep`.
std::string groupText(const MultiTap& tap, const char* chars, const char* sep = "");
// The groups for the current mode (nullptr in command mode).
const MultiTap::Groups* groupsFor(MultiTap::Mode m);
const MultiTap::Group* groupFor(MultiTap::Mode m, Btn b);
const MultiTap::Command* commandFor(Btn b);
bool isDpad(Btn b);
Dir dirOf(Btn b);
// Button label: text for face/shoulder buttons, a drawn arrow for the D-pad.
// Returns the width used.
int buttonLabel(Gfx& g, Font& f, int x, int y, Btn b, Color c);
// Spec cursor colours: pink (letters), green (ZL symbols), red (ZR commands).
Color modeColor(MultiTap::Mode m);
const char* modeName(MultiTap::Mode m, bool upper);
}  // namespace skins
