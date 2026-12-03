// Editable text: a vector of UTF-8 lines plus a cursor, with undo and redo.
// Deliberately simple; swap for a gap buffer / piece table if files ever get
// large.
#pragma once
#include <string>
#include <string_view>
#include <vector>

class TextBuffer {
public:
    TextBuffer() : lines_{""} {}

    // Inserts text at the cursor; '\n' splits lines.
    void insert(std::string_view text);
    void newline();
    void backspace();
    void deleteForward();
    // Removes the last newline-separated segment: "a\nb" -> "a", "a\n" -> "a",
    // "a" -> "". Leaves the cursor at the end.
    void deleteLastLine();

    // Undo and redo, in steps: typing goes back a word at a time (a word
    // with the spaces after it), a run of deletions at once, and each
    // newline on its own. Moving the cursor ends a step. load() and
    // setText() start a fresh history. Each returns false when there is
    // nothing to undo or redo.
    bool undo();
    bool redo();

    void left();
    void right();
    void up();
    void down();
    void home();
    void end();
    void moveToEnd();  // end of the document
    void pageUp(int lines);
    void pageDown(int lines);

    bool load(const std::string& path);
    bool save(const std::string& path);
    void setText(std::string_view text);
    std::string text() const;

    const std::vector<std::string>& lines() const { return lines_; }
    int line() const { return line_; }
    size_t col() const { return col_; }              // byte offset in current line
    size_t column() const;                           // codepoint index in current line
    bool modified() const { return modified_; }
    void markSaved() { modified_ = false; }

private:
    void moveVertical(int delta);
    void breakNewline();  // newline() without recording an undo step

    // What the last edit was, to tell whether the next one continues its
    // undo step.
    enum class Edit { None, Typing, Space, Delete, Other };
    // Called before a change: saves the state to go back to, unless the
    // change continues the last step. Clears the redo history.
    void record(Edit kind);
    struct State {
        std::vector<std::string> lines;
        int line;
        size_t col;
    };
    State state() const { return {lines_, line_, col_}; }
    void restore(State s);
    std::vector<State> undo_, redo_;
    Edit last_ = Edit::None;

    std::vector<std::string> lines_;
    int line_ = 0;
    size_t col_ = 0;
    long goalColumn_ = -1;  // codepoint column remembered across up/down
    bool modified_ = false;
};
