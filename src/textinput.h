// A text field typed with the multi-tap input method, for the browser's
// address bar, bookmark names and Gemini input prompts. Single-line fields
// submit on ZR + newline; multi-line ones (Gemini status 10) insert a line
// break instead and are sent by the app (with +). ZR + backspace on an empty
// field cancels. In a single-line field the D-pad (with ZR) up/down jump to
// the start/end and delete-line clears the field; in a multi-line one they
// move between lines and delete the current line, as in notes.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "multitap.h"
#include "skin.h"
#include "textbuffer.h"

class TextInput {
public:
    void set(std::string_view text, bool multiline = false) {
        multiline_ = multiline;
        buf_.setText(text);
        buf_.moveToEnd();
        tap_ = MultiTap();
    }
    std::string text() const { return buf_.text(); }
    bool multiline() const { return multiline_; }

    enum class Result { None, Submit, Cancel };

    // Feeds one frame of input.
    Result update(const Gamepad& pad) {
        held_ = pad.held;
        std::vector<TextEvent> ev;
        tap_.update(pad, ev);
        Result result = Result::None;
        for (const TextEvent& e : ev) {
            switch (e.kind) {
                case TextEvent::Insert: buf_.insert(e.text); break;
                case TextEvent::Newline:
                    if (multiline_) buf_.newline();
                    else result = Result::Submit;
                    break;
                case TextEvent::Backspace:
                    // Backspace on an empty field backs out of it, but only a
                    // fresh press: holding it to clear the field stops there.
                    if (buf_.lines().size() == 1 && buf_.lines()[0].empty()) {
                        if (pad.hit(backBtn())) result = Result::Cancel;
                    } else {
                        buf_.backspace();
                    }
                    break;
                case TextEvent::DeleteWord: buf_.deleteWord(); break;
                case TextEvent::DeleteLine:
                    if (multiline_) buf_.deleteCurrentLine();
                    else buf_.setText("");
                    break;
                case TextEvent::Left: buf_.left(); break;
                case TextEvent::Right: buf_.right(); break;
                case TextEvent::Up: multiline_ ? buf_.up() : buf_.home(); break;
                case TextEvent::Down: multiline_ ? buf_.down() : buf_.end(); break;
            }
        }
        return result;
    }

    // Commits a character still being picked (e.g. before sending).
    void flush() {
        std::vector<TextEvent> ev;
        tap_.flush(ev);
        for (const TextEvent& e : ev)
            if (e.kind == TextEvent::Insert) buf_.insert(e.text);
    }

    EditorView view() const {
        EditorView v;
        v.lines = &buf_.lines();
        v.tap = &tap_;
        v.held = held_;
        v.cursorLine = buf_.line();
        v.cursorCol = (int)buf_.column();
        return v;
    }

private:
    TextBuffer buf_;
    MultiTap tap_;
    uint32_t held_ = 0;
    bool multiline_ = false;
};
