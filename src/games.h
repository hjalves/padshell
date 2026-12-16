// Pure helpers for the letter-layout games (src/apps/games.*): what they
// score and check, kept apart so they can be unit tested.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "multitap.h"

namespace games {

// The button whose group holds `c` (lowercase), or 0.
Btn buttonOf(const MultiTap::Groups& groups, char c);
// Presses of that button to reach `c` (1-based), or 0.
int pressesOf(const MultiTap::Groups& groups, char c);
// The letters on `buttons` (a mask of letter buttons), the first `reach` of
// each group (all of them for 0), sorted.
std::string lettersOn(const MultiTap::Groups& groups, uint32_t buttons, int reach);
// Whether every character of `w` is in `letters`.
bool onlyFrom(const std::string& w, const std::string& letters);

// Hidden word: for each letter of `guess`, 'g' if it is in the right place,
// 'y' if it's in the word elsewhere (counted no more often than it occurs
// there, places first) and '.' if not. Both are lowercase, the same length.
std::string feedback(const std::string& secret, const std::string& guess);

// Lanes: the notes that type `w`, each a button pressed once, in order: a
// letter on its button as many times as it takes.
std::vector<Btn> notesFor(const MultiTap::Groups& groups, const std::string& w);

// Spellbook: a word's rune is the button of its first letter (0 for none);
// its power is the presses its letters take, plus one for each letter past
// the third. Its damage is the power times `mult` (0 warded, 1, 2 weak),
// halved for each earlier cast of the same word, at least 1 unless warded.
Btn spellRune(const MultiTap::Groups& groups, const std::string& w);
int spellPower(const MultiTap::Groups& groups, const std::string& w);
int spellDamage(int power, int mult, int echoes);

// A small deterministic generator (xorshift32), seeded with anything but 0.
struct Rng {
    uint32_t s = 2463534242u;
    explicit Rng(uint32_t seed = 2463534242u) : s(seed ? seed : 2463534242u) {}
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int below(int n) { return n <= 0 ? 0 : (int)(next() % (uint32_t)n); }
};

}  // namespace games
