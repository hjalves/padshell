// Multi-tap text entry (phone-keypad style) for a gamepad. See README for the
// full behaviour; in short:
//
//   * Each face button / D-pad direction holds a group of characters. Press it
//     to preview the first one, press again before the commit delay to cycle.
//   * The pending character is committed after the commit delay (1 s by
//     default, a setting) without input, or when a character from another
//     group is selected.
//   * Letters come in two layouts (a setting): abc, phone-keypad order, or
//     nrst, grouped and ordered by how often letters are used (named after
//     its D-pad's one-press letters; it was called "fast" before 0.0.6).
//   * Hold ZL (left trigger) for numbers and symbols; hold ZR (right trigger)
//     for newline (confirm button), backspace (back button), undo (left)
//     and redo (top) on the face buttons, and cursor movement on the D-pad.
//     Backspace, undo, redo and the cursor auto-repeat. ZR wins over ZL.
//   * L (left shoulder) toggles uppercase for the next committed character.
//     Holding a letter's button for kHoldMs types the pending letter in
//     uppercase at once; while held, it doesn't commit by the timer.
//   * R (right shoulder) types a space, committing the pending character.
//
// The logic is pure (time comes from Gamepad::ms) so it can be unit tested.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "pad.h"

struct TextEvent {
    enum Kind { Insert, Newline, Backspace, Undo, Redo, Left, Right, Up, Down };
    Kind kind;
    std::string text;  // for Insert
};

class MultiTap {
public:
    enum class Mode { Letters, Symbols, Commands };
    enum class LetterLayout { Abc, Nrst };
    struct Group { Btn button; const char* chars; };
    using Groups = std::array<Group, 8>;
    struct Command { Btn button; TextEvent::Kind kind; const char* text; const char* label; };
    static constexpr uint32_t kHoldMs = 400;  // hold a letter this long for uppercase
    using Commands = std::array<Command, 4>;

    // Settings shared by every MultiTap: the letter layout, and how long a
    // pending character waits before it is committed.
    static LetterLayout letterLayout();
    static void setLetterLayout(LetterLayout l);
    static uint32_t commitMs();
    static void setCommitMs(uint32_t ms);

    static const Groups& letters();  // in the current letter layout
    static const Groups& letters(LetterLayout layout);
    static const Groups& symbols();
    static const Commands& commands();

    void update(const Gamepad& pad, std::vector<TextEvent>& out);
    // Commits the pending character right away (e.g. before saving).
    void flush(std::vector<TextEvent>& out) { commit(out, false); }

    Mode mode() const { return mode_; }
    bool uppercase() const { return upper_; }
    // When the pending character's commit timer last restarted.
    uint32_t lastInput() const { return lastInput_; }
    bool hasPending() const { return pending_ != 0; }
    // The pending character as it would be committed (case applied).
    std::string pendingText() const;
    // Group the pending character is cycling through, and its position in it.
    const char* pendingGroup() const { return group_; }
    int pendingIndex() const;
    std::string display(char c) const;  // c with the current case applied

private:
    void press(const Group& g, std::vector<TextEvent>& out, bool shoulderHeld);
    void commit(std::vector<TextEvent>& out, bool shoulderHeld, bool forceUpper = false);

    Mode mode_ = Mode::Letters;
    char pending_ = 0;            // base (lowercase) character, 0 = none
    const char* group_ = nullptr;
    uint32_t lastInput_ = 0;
    bool upper_ = false;
    Btn holdBtn_ = (Btn)0;   // button of the last character press, for hold-for-uppercase
};
