#include "term.h"

#include <vterm.h>

#include <algorithm>

namespace term {

struct Callbacks {
    static int moveCursor(VTermPos pos, VTermPos, int visible, void* user) {
        auto* t = static_cast<Terminal*>(user);
        t->curRow_ = pos.row;
        t->curCol_ = pos.col;
        t->curVisible_ = visible;
        return 1;
    }

    static int termProp(VTermProp prop, VTermValue* val, void* user) {
        auto* t = static_cast<Terminal*>(user);
        if (prop == VTERM_PROP_CURSORVISIBLE) {
            t->curVisible_ = val->boolean;
        } else if (prop == VTERM_PROP_TITLE) {
            // The title can come in fragments.
            if (val->string.initial) t->titleBuild_.clear();
            t->titleBuild_.append(val->string.str, val->string.len);
            if (val->string.final) t->title_ = t->titleBuild_;
        }
        return 1;
    }

    static void output(const char* s, size_t len, void* user) { static_cast<Terminal*>(user)->out_.append(s, len); }

    static const VTermScreenCallbacks* screen() {
        static VTermScreenCallbacks cb{};
        cb.movecursor = moveCursor;
        cb.settermprop = termProp;
        return &cb;
    }
};

Terminal::Terminal(int rows, int cols) : rows_(std::max(1, rows)), cols_(std::max(1, cols)) {
    vt_ = vterm_new(rows_, cols_);
    vterm_set_utf8(vt_, 1);
    vterm_output_set_callback(vt_, Callbacks::output, this);
    screen_ = vterm_obtain_screen(vt_);
    vterm_screen_set_callbacks(screen_, Callbacks::screen(), this);
    vterm_screen_enable_altscreen(screen_, 1);
    vterm_screen_reset(screen_, 1);
}

Terminal::~Terminal() { vterm_free(vt_); }

namespace {
struct Rgb {
    uint8_t r, g, b;
};
// libvterm's defaults (pen.c), to go back to.
const Rgb kStandard[16] = {
    {0, 0, 0},     {224, 0, 0},    {0, 224, 0},    {224, 224, 0},  {0, 0, 224},    {224, 0, 224},
    {0, 224, 224}, {224, 224, 224}, {128, 128, 128}, {255, 64, 64}, {64, 255, 64},  {255, 255, 64},
    {64, 64, 255}, {255, 64, 255},  {64, 255, 255}, {255, 255, 255},
};
// For the dark themes: every colour but black is at least 4.5:1 on all of
// their backgrounds (tests/tests.cpp checks it). Black stays dark, as it's
// mostly used behind text.
const Rgb kTunedDark[16] = {
    {40, 40, 48},    {255, 95, 95},   {80, 220, 100},  {240, 200, 60},  {110, 155, 255}, {225, 115, 245},
    {60, 210, 220},  {210, 210, 216}, {135, 135, 150}, {255, 135, 135}, {125, 245, 145}, {255, 230, 115},
    {150, 185, 255}, {240, 155, 255}, {115, 235, 245}, {255, 255, 255},
};
// For the light themes: every colour but white is at least 4.5:1 on their
// backgrounds; "white" text, which assumes a dark screen, becomes a dark
// grey so it still shows.
const Rgb kTunedLight[16] = {
    {0, 0, 0},       {185, 25, 25},   {20, 120, 40},   {135, 95, 0},    {30, 75, 200},  {145, 35, 155},
    {0, 110, 130},   {95, 95, 105},   {85, 85, 95},    {200, 40, 40},   {20, 122, 45},  {145, 105, 0},
    {45, 95, 220},   {160, 50, 175},  {0, 120, 140},   {45, 45, 55},
};

const Rgb* table(Colors c) {
    return c == Colors::TunedDark ? kTunedDark : c == Colors::TunedLight ? kTunedLight : kStandard;
}
}  // namespace

Color ansiColor(Colors c, int index) {
    const Rgb& v = table(c)[index & 15];
    return {v.r, v.g, v.b, 255};
}

void Terminal::setColors(Colors c) {
    colors_ = c;
    const Rgb* table = term::table(c);
    VTermState* st = vterm_obtain_state(vt_);
    for (int i = 0; i < 16; ++i) {
        VTermColor col;
        vterm_color_rgb(&col, table[i].r, table[i].g, table[i].b);
        vterm_state_set_palette_color(st, i, &col);
    }
    // Bold text in one of the first 8 colours shows in its bright version,
    // as in most terminals (ls's bold blue folders, say).
    vterm_state_set_bold_highbright(st, c != Colors::Standard);
}

void Terminal::resize(int rows, int cols) {
    rows = std::max(1, rows);
    cols = std::max(1, cols);
    if (rows == rows_ && cols == cols_) return;
    rows_ = rows;
    cols_ = cols;
    vterm_set_size(vt_, rows, cols);
}

void Terminal::feed(std::string_view bytes) {
    if (!bytes.empty()) vterm_input_write(vt_, bytes.data(), bytes.size());
}

void Terminal::reset() {
    vterm_screen_reset(screen_, 1);
    title_.clear();
}

void Terminal::text(uint32_t codepoint, bool ctrl) {
    vterm_keyboard_unichar(vt_, codepoint, ctrl ? VTERM_MOD_CTRL : VTERM_MOD_NONE);
}

void Terminal::key(Key k, bool ctrl) {
    static const VTermKey keys[] = {VTERM_KEY_ENTER, VTERM_KEY_TAB, VTERM_KEY_BACKSPACE, VTERM_KEY_ESCAPE,
                                    VTERM_KEY_UP, VTERM_KEY_DOWN, VTERM_KEY_LEFT, VTERM_KEY_RIGHT,
                                    VTERM_KEY_HOME, VTERM_KEY_END, VTERM_KEY_PAGEUP, VTERM_KEY_PAGEDOWN,
                                    VTERM_KEY_DEL};
    vterm_keyboard_key(vt_, keys[(int)k], ctrl ? VTERM_MOD_CTRL : VTERM_MOD_NONE);
}

std::string Terminal::takeOutput() {
    std::string s;
    s.swap(out_);
    return s;
}

Cell Terminal::cell(int row, int col) const {
    Cell c;
    VTermScreenCell vc;
    if (!vterm_screen_get_cell(screen_, VTermPos{row, col}, &vc)) return c;
    c.ch = vc.chars[0] == (uint32_t)-1 ? 0 : vc.chars[0];  // -1: right half of a wide character
    c.width = vc.chars[0] == (uint32_t)-1 ? 0 : vc.width;
    c.bold = vc.attrs.bold;
    c.underline = vc.attrs.underline;
    c.reverse = vc.attrs.reverse;
    c.defaultFg = VTERM_COLOR_IS_DEFAULT_FG(&vc.fg);
    c.defaultBg = VTERM_COLOR_IS_DEFAULT_BG(&vc.bg);
    vterm_screen_convert_color_to_rgb(screen_, &vc.fg);
    vterm_screen_convert_color_to_rgb(screen_, &vc.bg);
    c.fg = {vc.fg.rgb.red, vc.fg.rgb.green, vc.fg.rgb.blue, 255};
    c.bg = {vc.bg.rgb.red, vc.bg.rgb.green, vc.bg.rgb.blue, 255};
    return c;
}

}  // namespace term
