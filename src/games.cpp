#include "games.h"

#include <algorithm>
#include <cstring>

namespace games {

Btn buttonOf(const MultiTap::Groups& groups, char c) {
    for (const auto& g : groups)
        if (c && std::strchr(g.chars, c)) return g.button;
    return (Btn)0;
}

int pressesOf(const MultiTap::Groups& groups, char c) {
    for (const auto& g : groups)
        if (const char* p = c ? std::strchr(g.chars, c) : nullptr) return (int)(p - g.chars) + 1;
    return 0;
}

std::string lettersOn(const MultiTap::Groups& groups, uint32_t buttons, int reach) {
    std::string s;
    for (const auto& g : groups) {
        if (!(buttons & g.button)) continue;
        for (int i = 0; g.chars[i] && (reach <= 0 || i < reach); ++i) s += g.chars[i];
    }
    std::sort(s.begin(), s.end());
    return s;
}

bool onlyFrom(const std::string& w, const std::string& letters) {
    if (w.empty()) return false;
    for (char c : w)
        if (letters.find(c) == std::string::npos) return false;
    return true;
}

std::string feedback(const std::string& secret, const std::string& guess) {
    std::string out(guess.size(), '.');
    int left[26] = {};
    for (size_t i = 0; i < secret.size(); ++i) {
        if (i < guess.size() && guess[i] == secret[i]) out[i] = 'g';
        else if (secret[i] >= 'a' && secret[i] <= 'z') ++left[secret[i] - 'a'];
    }
    for (size_t i = 0; i < guess.size(); ++i) {
        const char c = guess[i];
        if (out[i] == 'g' || c < 'a' || c > 'z' || left[c - 'a'] == 0) continue;
        out[i] = 'y';
        --left[c - 'a'];
    }
    return out;
}

std::vector<Btn> notesFor(const MultiTap::Groups& groups, const std::string& w) {
    std::vector<Btn> out;
    for (char c : w) {
        const Btn b = buttonOf(groups, c);
        for (int i = 0, n = pressesOf(groups, c); i < n; ++i) out.push_back(b);
    }
    return out;
}

Btn spellRune(const MultiTap::Groups& groups, const std::string& w) {
    return w.empty() ? (Btn)0 : buttonOf(groups, w[0]);
}

int spellPower(const MultiTap::Groups& groups, const std::string& w) {
    int p = 0;
    for (char c : w) p += pressesOf(groups, c);
    return p + std::max(0, (int)w.size() - 3);
}

int spellDamage(int power, int mult, int echoes) {
    if (mult <= 0 || power <= 0) return 0;
    const int d = (power * mult) >> std::min(echoes, 30);
    return std::max(1, d);
}

}  // namespace games
