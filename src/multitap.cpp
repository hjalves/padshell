#include "multitap.h"

#include <cctype>
#include <cstring>
#include <utility>

// Buttons are named by position. In Xbox terms South = A, West = X, North = Y,
// East = B; on a Switch controller South = B, West = Y, North = X, East = A.
namespace {
MultiTap::LetterLayout g_letterLayout = MultiTap::LetterLayout::Abc;
uint32_t g_commitMs = 1000;
}  // namespace

MultiTap::LetterLayout MultiTap::letterLayout() { return g_letterLayout; }
void MultiTap::setLetterLayout(LetterLayout l) { g_letterLayout = l; }
uint32_t MultiTap::commitMs() { return g_commitMs; }
void MultiTap::setCommitMs(uint32_t ms) { g_commitMs = ms; }

const MultiTap::Groups& MultiTap::letters() { return letters(g_letterLayout); }

const MultiTap::Groups& MultiTap::letters(LetterLayout layout) {
    // abc: phone-keypad order, easy to learn.
    static const Groups abc{{
        {South, "abc"}, {West, "def"}, {North, "ghi"}, {East, "jkl"},
        {DDown, "mno"}, {DLeft, "pqrs"}, {DUp, "tuv"}, {DRight, "wxyz"},
    }};
    // fast: grouped by optimising on English prose (the README and devlog)
    // for the fewest presses per letter, plus a penalty for consecutive
    // letters of a word sharing a group (they need a wait or a ZR tap). Each
    // group is most used first. Against abc: 1.46 presses per letter instead
    // of 2.14, and a third as many same-group pairs (mostly doubled letters).
    // The vowels lead the face buttons and the consonants the D-pad, so most
    // words alternate thumbs.
    static const Groups fast{{
        {South, "euy"}, {West, "odz"}, {North, "ipk"}, {East, "awx"},
        {DDown, "tmg"}, {DLeft, "scfj"}, {DUp, "rlv"}, {DRight, "nhbq"},
    }};
    return layout == LetterLayout::Fast ? fast : abc;
}

// Every printable ASCII symbol, each in exactly one group, the most used first
// and at most seven presses away. Digits keep the phone-keypad order.
//   East   0 then markup and maths      D-down  sentence punctuation
//   D-left quotes, then openers         D-right closers, then the rarest
//   D-up   joiners for words, paths and addresses
const MultiTap::Groups& MultiTap::symbols() {
    static const Groups g{{
        {South, "123"}, {West, "456"}, {North, "789"}, {East, "0#*+=%$"},
        {DDown, ".,?!:;"}, {DLeft, "'\"([{<"}, {DUp, "-/_@&~\\"}, {DRight, ")]}>|^`"},
    }};
    return g;
}

const MultiTap::Commands& MultiTap::commands() {
    // Newline on the confirm button and backspace on the back button, so
    // they keep their usual meaning on each controller (Xbox A/B at the
    // bottom/right, Nintendo A/B at the right/bottom). Undo on the left
    // face button (Switch Y), redo on the top one (Switch X).
    // One table per layout, since the layout can change with the controller.
    auto make = [](Btn confirm, Btn back) {
        return Commands{{
            {confirm, TextEvent::Newline, "", "newline"},
            {back, TextEvent::Backspace, "", "backspace"},
            {West, TextEvent::Undo, "", "undo"},
            {North, TextEvent::Redo, "", "redo"},
        }};
    };
    static const Commands xbox = make(South, East);
    static const Commands nintendo = make(East, South);
    return padLayout() == PadLayout::Nintendo ? nintendo : xbox;
}

std::string MultiTap::display(char c) const {
    return std::string(1, upper_ ? (char)std::toupper((unsigned char)c) : c);
}

std::string MultiTap::pendingText() const { return pending_ ? display(pending_) : std::string(); }

int MultiTap::pendingIndex() const {
    if (!pending_ || !group_) return -1;
    return (int)(std::strchr(group_, pending_) - group_);
}

void MultiTap::commit(std::vector<TextEvent>& out, bool shoulderHeld, bool forceUpper) {
    if (!pending_) return;
    out.push_back({TextEvent::Insert, forceUpper ? std::string(1, (char)std::toupper((unsigned char)pending_))
                                                 : display(pending_)});
    pending_ = 0;
    group_ = nullptr;
    // Uppercase is one-shot, unless the shoulder is held through the commit.
    if (upper_ && !shoulderHeld) upper_ = false;
}

void MultiTap::press(const Group& g, std::vector<TextEvent>& out, bool shoulderHeld) {
    // Cycling depends on whether the pending character is in this group, not on
    // which button produced it, so groups that shared a character would
    // continue each other's cycle (the current groups share none).
    const char* at = pending_ ? std::strchr(g.chars, pending_) : nullptr;
    if (at) {
        size_t i = (size_t)(at - g.chars) + 1;
        pending_ = g.chars[i % std::strlen(g.chars)];
    } else {
        commit(out, shoulderHeld);
        pending_ = g.chars[0];
    }
    group_ = g.chars;
}

void MultiTap::update(const Gamepad& pad, std::vector<TextEvent>& out) {
    const bool shoulder = pad.down(L);

    // A letter's button held down: after kHoldMs the letter goes in as a
    // capital at once. Until then the timer doesn't commit it, so a short
    // commit delay can't type it in lowercase first.
    const bool holding = pending_ && holdBtn_ && pad.down(holdBtn_) && !(pad.pressed & holdBtn_);
    if (holding && pad.ms - lastInput_ >= kHoldMs && std::isalpha((unsigned char)pending_)) {
        commit(out, shoulder, true);
        holdBtn_ = (Btn)0;
    } else if (pending_ && !holding && pad.ms - lastInput_ >= commitMs()) {
        commit(out, shoulder);
    }

    if (pad.hit(L)) {
        upper_ = !upper_;
        lastInput_ = pad.ms;  // also restarts the pending character's timer
    }
    if (pad.released & ZL) commit(out, shoulder);
    if (pad.hit(ZR)) commit(out, shoulder);

    // R types a space in every mode (one press instead of ZR + West), and
    // auto-repeats while held. Like any command it commits the pending
    // character first.
    if (pad.rep(R)) {
        commit(out, shoulder);
        out.push_back({TextEvent::Insert, " "});
    }

    mode_ = pad.down(ZR) ? Mode::Commands : pad.down(ZL) ? Mode::Symbols : Mode::Letters;

    if (mode_ == Mode::Commands) {
        for (const Command& c : commands()) {
            // Backspace, undo and redo auto-repeat while held, like space on R.
            const bool repeats = c.kind != TextEvent::Newline;
            if (!(repeats ? pad.rep(c.button) : pad.hit(c.button))) continue;
            commit(out, shoulder);
            out.push_back({c.kind, c.text});
        }
        // Cursor movement on the D-pad, with key repeat while held.
        static const std::pair<Btn, TextEvent::Kind> moves[] = {
            {DLeft, TextEvent::Left}, {DRight, TextEvent::Right}, {DUp, TextEvent::Up}, {DDown, TextEvent::Down}};
        for (auto [b, kind] : moves) {
            if (!pad.rep(b)) continue;
            commit(out, shoulder);
            out.push_back({kind, {}});
        }
        return;
    }
    for (const Group& g : mode_ == Mode::Symbols ? symbols() : letters()) {
        if (!pad.hit(g.button)) continue;
        press(g, out, shoulder);
        lastInput_ = pad.ms;
        holdBtn_ = g.button;
    }
}
