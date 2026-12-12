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
