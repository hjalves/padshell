// Typing tutor logic: lesson plans, lesson text and a typing session with its
// results. Pure (time comes in as milliseconds) so it can be unit tested; the
// app is src/apps/tutor.*.
//
// Lessons follow the current letter layout (abc or fast). The first two
// bring in every one-press letter: the four face buttons' first, then the
// D-pad's. Two more finish the face buttons (their second presses, then the
// rest of their letters), and every later lesson adds three letters,
// ordered by presses needed and then by how common they are in English,
// until all 26 are in.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "multitap.h"

namespace tutor {

struct Lesson {
    std::string letters;  // every letter practised, in the order introduced
    std::string fresh;    // the letters this lesson adds
};

// Lesson plans, as saved in tutor.ini so progress can be moved over when
// the plan changes:
//   1: every one-press letter, then three letters at a time
//   2: the face buttons' three lessons first, then the D-pad's one-press
//      letters, then three at a time
//   3: (current) the face buttons' one-press letters, the D-pad's, then the
//      face buttons' second and later presses, then three at a time
constexpr int kPlan = 3;
std::vector<Lesson> lessons(const MultiTap::Groups& groups, int plan = kPlan);

// Index into `now` of the first lesson covering every letter of `before`'s
// lesson `index`: where progress saved against an older lesson plan goes.
int sameProgress(const std::vector<Lesson>& before, int index, const std::vector<Lesson>& now);

// Button and number of presses for a character in letters mode: R and 1 for
// a space, (Btn)0 and 0 for a character the groups don't have.
Btn buttonFor(const MultiTap::Groups& groups, char c);
int pressesFor(const MultiTap::Groups& groups, char c);

// About `chars` characters of space-separated words made only of the lesson's
// letters, at least half of them (when there are any) using its new letters.
// When too few words fit, short letter drills fill in. Deterministic for a
// given seed on every platform.
std::string makeText(const Lesson& lesson, const std::vector<std::string>& words, uint32_t seed,
                     size_t chars = 110);

struct Result {
    double wpm = 0;           // (characters / 5) per minute, first press to last character
    double accuracy = 1;      // correct characters / all characters committed
    double presses = 0;       // presses per character (character buttons, R and ZR)
    double minPresses = 0;    // the fewest possible for this text
    int errors = 0;           // wrong characters committed
    int hints = 0;            // characters for which the hint was shown
    bool passed = false;      // accuracy >= kPassAccuracy
};

class Session {
public:
    static constexpr double kPassAccuracy = 0.95;
    static constexpr uint32_t kHintAfterMs = 1500;  // idle time before the hint shows

    void start(std::string text, const MultiTap::Groups& groups, uint32_t ms);
    // A typing button went down: counts a press and resets the idle time.
    void press(uint32_t ms);
    // A character was committed. Returns whether it was the expected one; a
    // wrong one is counted and the position stays put.
    bool type(const std::string& s, uint32_t ms);
    // The hint for the next character is due (idle for kHintAfterMs). Pass
    // `shown` when it is being displayed, so it counts once per character.
    bool hintDue(uint32_t ms) const;
    void hintShown();

    const std::string& text() const { return text_; }
    size_t pos() const { return pos_; }
    bool done() const { return pos_ >= text_.size(); }
    char next() const { return done() ? 0 : text_[pos_]; }
    uint32_t lastErrorMs() const { return lastError_; }
    const std::string& lastWrong() const { return wrong_; }
    Result result() const;

private:
    std::string text_;
    size_t pos_ = 0;
    int minPresses_ = 0, presses_ = 0, errors_ = 0, hints_ = 0;
    bool hinted_ = false;  // hint already counted for the current position
    bool started_ = false;
    uint32_t first_ = 0, last_ = 0, idleFrom_ = 0, lastError_ = 0;
    std::string wrong_;
};

}  // namespace tutor
