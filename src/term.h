// A terminal screen for the SSH app: libvterm parses what the remote side
// sends (VT100/xterm escape codes, UTF-8, colours, the alternate screen
// that vim and htop use) into a grid of cells, and turns keys into the
// bytes a terminal would send. No drawing here: the skins draw the cells.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

#include "gfx.h"

struct VTerm;
struct VTermScreen;

namespace term {

struct Cell {
    uint32_t ch = 0;  // first codepoint; 0 for an empty cell
    int width = 1;    // 2 for the left half of a wide character, 0 for its right half
    Color fg{}, bg{};
    bool defaultFg = true, defaultBg = true;
    bool bold = false, underline = false, reverse = false;
};

// The 16 ANSI colours (0-7, then their bright versions 8-15) programs pick
// by number: what "blue" looks like is up to the terminal.
enum class Colors {
    Standard,    // libvterm's own: pure colours, e.g. blue (0, 0, 224)
    TunedDark,   // readable on a near-black background; bold is bright
    TunedLight,  // readable on a near-white background; bold is bright
};

// One of the 16 colours of a set, e.g. ansiColor(Colors::TunedDark, 4): blue.
Color ansiColor(Colors c, int index);

// Keys besides text; modifiers go in `ctrl`.
enum class Key { Enter, Tab, Backspace, Escape, Up, Down, Left, Right, Home, End, PageUp, PageDown, Delete };

class Terminal {
public:
    Terminal(int rows = 24, int cols = 80);
    ~Terminal();
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    void resize(int rows, int cols);
    // Sets the ANSI colours; the screen's cells take them at once.
    void setColors(Colors c);
    Colors colors() const { return colors_; }
    int rows() const { return rows_; }
    int cols() const { return cols_; }

    // Bytes from the remote side (or local text to show, e.g. a prompt).
    void feed(std::string_view bytes);
    // Clears the screen and homes the cursor.
    void reset();

    // Keys typed: the bytes to send are queued, taken with takeOutput().
    void text(uint32_t codepoint, bool ctrl = false);
    void key(Key k, bool ctrl = false);
    std::string takeOutput();

    Cell cell(int row, int col) const;
    int cursorRow() const { return curRow_; }
    int cursorCol() const { return curCol_; }
    bool cursorVisible() const { return curVisible_; }
    const std::string& title() const { return title_; }

private:
    friend struct Callbacks;  // libvterm's callbacks, in term.cpp

    VTerm* vt_ = nullptr;
    VTermScreen* screen_ = nullptr;
    int rows_, cols_;
    int curRow_ = 0, curCol_ = 0;
    bool curVisible_ = true;
    Colors colors_ = Colors::Standard;
    std::string title_, titleBuild_, out_;
};

}  // namespace term
