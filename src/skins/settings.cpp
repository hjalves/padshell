// The settings every skin shares (skin, theme, font, background, margins,
// buttons, letters, commit delay, nxlink), their tables, and settings.ini.
#include "settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "common.h"

namespace {
using namespace fam;

// Margins, both settings. The top margin places the top bar's text row; the
// badges row sits as far up from the bottom, so the two move together.
constexpr int kSideMargins[] = {8, 16, 24, 32, 48, 64, 96, 128};  // wider and the status line runs out of room
constexpr int kTopMargins[] = {10, 18, 26, 42, 58, 74, 90};
int g_sideMargin = 64, g_topMargin = 42;  // defaults: just inside a TV's safe area


struct Theme { const char* name; const Palette& palette; };
const Theme kThemes[] = {
    {"sunset", themes::sunset}, {"dusk", themes::dusk},         {"lava", themes::lava},
    {"gold", themes::gold},     {"tropic", themes::tropic},     {"rose", themes::rose},
    {"ruby", themes::ruby},     {"emerald", themes::emerald},
    {"ember", themes::ember},   {"midnight", themes::midnight}, {"moon", themes::moon},     {"ocean", themes::ocean},
    {"carbon", themes::carbon}, {"neon", themes::neon},         {"cyber", themes::cyber},
    {"vapor", themes::vapor},   {"ice", themes::ice},           {"night", themes::night},
    {"space", themes::space},   {"day", themes::day},
};
struct FontPair { const char* id; const char* name; const char* regular; const char* bold; };
const FontPair kFonts[] = {
    {"space-mono", "Space Mono", "SpaceMono-Regular.ttf", "SpaceMono-Bold.ttf"},
    {"jetbrains-mono", "JetBrains Mono", "JetBrainsMono-Regular.ttf", "JetBrainsMono-Bold.ttf"},
    {"ibm-plex-mono", "IBM Plex Mono", "IBMPlexMono-Regular.ttf", "IBMPlexMono-Bold.ttf"},
    {"fira-mono", "Fira Mono", "FiraMono-Regular.ttf", "FiraMono-Bold.ttf"},
    {"dejavu-sans-mono", "DejaVu Sans Mono", "DejaVuSansMono.ttf", "DejaVuSansMono-Bold.ttf"},
    {"courier-prime", "Courier Prime", "CourierPrime-Regular.ttf", "CourierPrime-Bold.ttf"},
};
constexpr int kThemeCount = sizeof kThemes / sizeof *kThemes;
constexpr int kFontCount = sizeof kFonts / sizeof *kFonts;

// The skins, in the order the setting cycles through them.
struct SkinEntry { const char* id; Skin* (*make)(); };
const SkinEntry kSkins[] = {{"flat", makeFlat},     {"hud", makeHud},   {"block", makeBlock},
                           {"window", makeWindow}, {"rail", makeRail},
                           {"pebble", makePebble}, {"tui", makeTui},
                           {"pixel", makePixel},   {"paper", makePaper}, {"deck", makeDeck},
                           {"glow", makeGlow}};
constexpr int kSkinCount = sizeof kSkins / sizeof *kSkins;

// Current choices (defaults: flat, sunset, Space Mono) and where they are saved.
int g_skin = 0, g_theme = 0, g_font = 0;
constexpr const char* kBackgroundIds[] = {"none", "starfield", "constellations", "fireflies", "meteors", "snow",
                                          "tunnel", "aurora", "orbits", "grid"};
constexpr int kBackgroundCount = sizeof kBackgroundIds / sizeof *kBackgroundIds;
static_assert(kBackgroundCount == (int)Background::Grid + 1, "one id per Background");
Background g_background = Background::None;
std::string g_settingsPath;

int wrap(int i, int n) { return ((i % n) + n) % n; }

// Commit delays offered in the settings (any value in settings.ini is kept).
constexpr uint32_t kCommitChoices[] = {250, 300, 400, 500, 600, 800, 1000, 1200, 1500};
constexpr int kCommitChoiceCount = sizeof kCommitChoices / sizeof *kCommitChoices;

bool g_statsOverlay = false;  // the stats overlay (overlay.h)
bool g_nxlink = false;  // off by default: it accepts code from anyone on the LAN
// The text editor's size: small, medium (the original 38 px) or large.
struct EditorSize {
    const char* name;
    int px, lineH, cursorH;
};
constexpr EditorSize kEditorSizes[] = {{"small", 28, 40, 4}, {"medium", 38, 54, 6}, {"large", 48, 68, 8}};
int g_editorSize = 1;
int g_weatherHours = 1;  // the weather's hourly forecast: every hour, or every 3 hours
bool g_termTuned = true;  // the terminal's ANSI colours: tuned to the theme, or libvterm's
// The launcher's layout: the list, or one of the horizontal ones.
const char* const kLaunchers[] = {"tiles", "carousel", "dock", "list"};
int g_launcher = 0;

const char* choiceId(PadLayoutChoice c) {
    switch (c) {
        case PadLayoutChoice::Xbox: return "xbox";
        case PadLayoutChoice::Nintendo: return "nintendo";
        case PadLayoutChoice::Auto: break;
    }
    return "auto";
}

void save() {
    if (g_settingsPath.empty()) return;
    if (FILE* f = std::fopen(g_settingsPath.c_str(), "w")) {
        std::fprintf(f, "skin=%s\ntheme=%s\nfont=%s\nbackground=%s\nbuttons=%s\nletters=%s\ncommit=%u\nside_margin=%d\ntop_margin=%d\nnxlink=%s\nterm_colors=%s\neditor_size=%s\nlauncher=%s\nweather_hours=%d\nstats=%s\n",
                     kSkins[g_skin].id, kThemes[g_theme].name, kFonts[g_font].id, kBackgroundIds[(int)g_background],
                     choiceId(padLayoutChoice()), MultiTap::letterLayout() == MultiTap::LetterLayout::Nrst ? "nrst" : "abc",
                     (unsigned)MultiTap::commitMs(), g_sideMargin, g_topMargin, g_nxlink ? "on" : "off",
                     g_termTuned ? "tuned" : "standard", kEditorSizes[g_editorSize].name, kLaunchers[g_launcher], g_weatherHours,
                     g_statsOverlay ? "on" : "off");
        std::fclose(f);
    }
}

int findTheme(const char* name) {
    for (int i = 0; i < kThemeCount; ++i)
        if (std::strcmp(kThemes[i].name, name) == 0) return i;
    return -1;
}

int findFont(const char* id) {
    for (int i = 0; i < kFontCount; ++i)
        if (std::strcmp(kFonts[i].id, id) == 0) return i;
    return -1;
}
}  // namespace

namespace fam {
const Palette& palette() {
    static Palette p;
    p = kThemes[g_theme].palette;
    p.mono = kFonts[g_font].regular;
    p.bold = kFonts[g_font].bold;
    return p;
}
int mx() { return g_sideMargin; }
int topY() { return g_topMargin; }
int statusY() { return 640 - (g_topMargin - 42); }
int focusTop() { return g_topMargin - 2; }
int timerY() { return statusY() + 44; }
Background background() { return g_background; }
}  // namespace fam

namespace skins {
Skin& current() {
    static Skin* made[kSkinCount] = {};
    if (!made[g_skin]) made[g_skin] = kSkins[g_skin].make();
    return *made[g_skin];
}

std::string skinName() { return kSkins[g_skin].id; }
void cycleSkin(int step) {
    g_skin = wrap(g_skin + step, kSkinCount);
    save();
}

int themeCount() { return kThemeCount; }
int themeIndex() { return g_theme; }
std::string themeName(int i) { return kThemes[wrap(i, kThemeCount)].name; }
void selectTheme(int i) { g_theme = wrap(i, kThemeCount); save(); }
int fontCount() { return kFontCount; }
int fontIndex() { return g_font; }
std::string fontName(int i) { return kFonts[wrap(i, kFontCount)].name; }
void selectFont(int i) { g_font = wrap(i, kFontCount); save(); }
std::string backgroundName() { return kBackgroundIds[(int)g_background]; }
void cycleBackground(int step) {
    g_background = (Background)wrap((int)g_background + step, kBackgroundCount);
    save();
}

std::string buttonsName() {
    const PadLayoutChoice c = padLayoutChoice();
    if (c != PadLayoutChoice::Auto) return choiceId(c);
    return std::string("auto (") + (detectedPadLayout() == PadLayout::Nintendo ? "nintendo" : "xbox") + ")";
}

void cycleButtons(int step) {
    setPadLayoutChoice((PadLayoutChoice)wrap((int)padLayoutChoice() + step, 3));
    save();
}

std::string lettersName() { return MultiTap::letterLayout() == MultiTap::LetterLayout::Nrst ? "nrst" : "abc"; }

void cycleLetters(int step) {
    MultiTap::setLetterLayout((MultiTap::LetterLayout)wrap((int)MultiTap::letterLayout() + step, 2));
    save();
}

// Steps `value` to the next or previous of `choices`, wrapping.
template <size_t N>
int stepChoice(const int (&choices)[N], int value, int step) {
    int i = 0;
    while (i < (int)N && choices[i] != value) ++i;
    if (i == (int)N) i = 0;
    return choices[wrap(i + step, (int)N)];
}
template <size_t N>
bool isChoice(const int (&choices)[N], long value) {
    for (int c : choices)
        if (c == value) return true;
    return false;
}

std::string sideMarginName() { return std::to_string(g_sideMargin) + " px"; }
void cycleSideMargin(int step) {
    g_sideMargin = stepChoice(kSideMargins, g_sideMargin, step);
    save();
}
std::string topMarginName() { return std::to_string(g_topMargin) + " px"; }
void cycleTopMargin(int step) {
    g_topMargin = stepChoice(kTopMargins, g_topMargin, step);
    save();
}

bool termColorsTuned() { return g_termTuned; }
std::string termColorsName() { return g_termTuned ? "tuned" : "standard"; }
void cycleTermColors(int) {
    g_termTuned = !g_termTuned;
    save();
}
bool themeIsLight() { return palette().light; }

std::string editorSizeName() {
    return std::string(kEditorSizes[g_editorSize].name) + " (" + std::to_string(kEditorSizes[g_editorSize].px) + " px)";
}
void cycleEditorSize(int step) {
    const int n = (int)(sizeof kEditorSizes / sizeof kEditorSizes[0]);
    g_editorSize = ((g_editorSize + step) % n + n) % n;
    save();
}
std::string launcherName() { return kLaunchers[g_launcher]; }
void cycleLauncher(int step) {
    const int n = (int)(sizeof kLaunchers / sizeof kLaunchers[0]);
    g_launcher = ((g_launcher + step) % n + n) % n;
    save();
}
int weatherHours() { return g_weatherHours; }
std::string weatherHoursName() { return g_weatherHours == 1 ? "every hour" : "every 3 hours"; }
void cycleWeatherHours(int) {
    g_weatherHours = g_weatherHours == 1 ? 3 : 1;
    save();
}
int editorPx() { return kEditorSizes[g_editorSize].px; }
int editorLineH() { return kEditorSizes[g_editorSize].lineH; }
int editorCursorH() { return kEditorSizes[g_editorSize].cursorH; }

bool statsOverlay() { return g_statsOverlay; }
void setStatsOverlay(bool on) {
    g_statsOverlay = on;
    save();
}

bool nxlinkListen() { return g_nxlink; }
void setNxlinkListen(bool on) {
    g_nxlink = on;
    save();
}

std::string commitName() { return std::to_string(MultiTap::commitMs()) + " ms"; }

void cycleCommit(int step) {
    // Step to the next offered delay above or below the current one, wrapping.
    const uint32_t ms = MultiTap::commitMs();
    int i = step > 0 ? 0 : kCommitChoiceCount - 1;
    if (step > 0) {
        while (i < kCommitChoiceCount && kCommitChoices[i] <= ms) ++i;
        if (i == kCommitChoiceCount) i = 0;
    } else {
        while (i >= 0 && kCommitChoices[i] >= ms) --i;
        if (i < 0) i = kCommitChoiceCount - 1;
    }
    MultiTap::setCommitMs(kCommitChoices[i]);
    save();
}

void loadSettings(const std::string& path) {
    g_settingsPath = path;
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return;  // first run: defaults
    char line[128];
    while (std::fgets(line, sizeof line, f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        if (std::strncmp(line, "skin=", 5) == 0) {
            // "layout" is flat's old name. Skins that are gone (zen, calm,
            // rail, swiss) match nothing and leave the default, flat.
            const char* id = std::strcmp(line + 5, "layout") == 0 ? "flat" : line + 5;
            for (int i = 0; i < kSkinCount; ++i)
                if (std::strcmp(id, kSkins[i].id) == 0) g_skin = i;
        } else if (std::strncmp(line, "theme=", 6) == 0) {
            if (std::strcmp(line + 6, "starfield") == 0) {  // older: the starfield was a theme
                g_theme = findTheme("space");
                g_background = Background::Starfield;
            } else if (int i = findTheme(line + 6); i >= 0) {
                g_theme = i;
            }
        } else if (std::strncmp(line, "starfield=", 10) == 0) {  // older: on/off before the grid
            g_background = std::strcmp(line + 10, "on") == 0 ? Background::Starfield : Background::None;
        } else if (std::strncmp(line, "background=", 11) == 0) {
            for (int i = 0; i < kBackgroundCount; ++i)
                if (std::strcmp(line + 11, kBackgroundIds[i]) == 0) g_background = (Background)i;
        } else if (std::strncmp(line, "buttons=", 8) == 0) {
            for (PadLayoutChoice c : {PadLayoutChoice::Auto, PadLayoutChoice::Xbox, PadLayoutChoice::Nintendo})
                if (std::strcmp(line + 8, choiceId(c)) == 0) setPadLayoutChoice(c);
        } else if (std::strncmp(line, "letters=", 8) == 0) {
            // nrst was called fast before 0.0.6.
            const bool nrst = std::strcmp(line + 8, "nrst") == 0 || std::strcmp(line + 8, "fast") == 0;
            MultiTap::setLetterLayout(nrst ? MultiTap::LetterLayout::Nrst : MultiTap::LetterLayout::Abc);
        } else if (std::strncmp(line, "side_margin=", 12) == 0) {
            if (const long px = std::strtol(line + 12, nullptr, 10); isChoice(kSideMargins, px)) g_sideMargin = (int)px;
        } else if (std::strncmp(line, "top_margin=", 11) == 0) {
            if (const long px = std::strtol(line + 11, nullptr, 10); isChoice(kTopMargins, px)) g_topMargin = (int)px;
        } else if (std::strncmp(line, "commit=", 7) == 0) {
            const long ms = std::strtol(line + 7, nullptr, 10);
            if (ms >= 100 && ms <= 5000) MultiTap::setCommitMs((uint32_t)ms);
        } else if (std::strncmp(line, "editor_size=", 12) == 0) {
            for (int i = 0; i < (int)(sizeof kEditorSizes / sizeof kEditorSizes[0]); ++i)
                if (std::strcmp(line + 12, kEditorSizes[i].name) == 0) g_editorSize = i;
        } else if (std::strncmp(line, "launcher=", 9) == 0) {
            for (int i = 0; i < (int)(sizeof kLaunchers / sizeof kLaunchers[0]); ++i)
                if (std::strcmp(line + 9, kLaunchers[i]) == 0) g_launcher = i;
        } else if (std::strncmp(line, "weather_hours=", 14) == 0) {
            g_weatherHours = std::strtol(line + 14, nullptr, 10) == 3 ? 3 : 1;
        } else if (std::strncmp(line, "term_colors=", 12) == 0) {
            g_termTuned = std::strcmp(line + 12, "standard") != 0;
        } else if (std::strncmp(line, "stats=", 6) == 0) {
            g_statsOverlay = std::strcmp(line + 6, "on") == 0;
        } else if (std::strncmp(line, "nxlink=", 7) == 0) {
            g_nxlink = std::strcmp(line + 7, "on") == 0;
        } else if (std::strncmp(line, "font=", 5) == 0) {
            if (int i = findFont(line + 5); i >= 0) g_font = i;
        }
    }
    std::fclose(f);
}
}  // namespace skins

