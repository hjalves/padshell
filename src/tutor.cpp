#include "tutor.h"

#include <algorithm>
#include <cstring>

namespace tutor {
namespace {

// English letters, most common first: breaks ties between letters that take
// the same number of presses.
constexpr const char* kFrequency = "etaoinshrdlcumwfgypbvkjxqz";

int rank(char c) {
    const char* p = std::strchr(kFrequency, c);
    return p ? (int)(p - kFrequency) : 26;
}

// xorshift32: the same sequence everywhere (std:: distributions are not).
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9e3779b9u) {}
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    size_t below(size_t n) { return n ? next() % n : 0; }
};

bool onlyFrom(const std::string& w, const std::string& letters) {
    return !w.empty() && w.find_first_not_of(letters) == std::string::npos;
}

}  // namespace

std::vector<Lesson> lessons(const MultiTap::Groups& groups, int plan) {
    struct Entry { char c; int pos; bool face; };
    std::vector<Entry> all;
    for (const auto& g : groups) {
        const bool face = g.button == South || g.button == West || g.button == North || g.button == East;
        for (int i = 0; g.chars[i]; ++i)
            if (g.chars[i] >= 'a' && g.chars[i] <= 'z') all.push_back({g.chars[i], i, face});
    }
    std::stable_sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) {
        return a.pos != b.pos ? a.pos < b.pos : rank(a.c) < rank(b.c);
    });

    std::vector<Lesson> out;
    std::string letters;
    auto add = [&](std::string fresh) {
        if (fresh.empty()) return;
        letters += fresh;
        out.push_back({letters, std::move(fresh)});
    };
    // The face buttons' letters that take `pos` presses (pos 2: any later).
    auto face = [&](int pos) {
        std::string fresh;
        for (const Entry& e : all)
            if (e.face && (e.pos == pos || (pos == 2 && e.pos > 2))) fresh += e.c;
        return fresh;
    };
    // The other one-press letters (the D-pad's).
    auto otherOnePress = [&] {
        std::string fresh;
        for (const Entry& e : all)
            if (!e.face && e.pos == 0) fresh += e.c;
        return fresh;
    };
    if (plan >= 3) {
        add(face(0));
        add(otherOnePress());
        add(face(1));
        add(face(2));
    } else if (plan == 2) {
        for (int pos = 0; pos < 3; ++pos) add(face(pos));
    }
    std::vector<Entry> rest;
    for (const Entry& e : all)
        if (letters.find(e.c) == std::string::npos) rest.push_back(e);

    // Then every remaining one-press letter, and three at a time after that.
    size_t i = 0, n = 0;
    while (n < rest.size() && rest[n].pos == 0) ++n;
    if (n == 0) n = 3;
    while (i < rest.size()) {
        std::string fresh;
        for (size_t k = 0; k < n && i < rest.size(); ++k, ++i) fresh += rest[i].c;
        add(fresh);
        n = 3;
    }
    return out;
}

int sameProgress(const std::vector<Lesson>& before, int index, const std::vector<Lesson>& now) {
    if (before.empty() || now.empty()) return 0;
    const std::string& need = before[std::clamp(index, 0, (int)before.size() - 1)].letters;
    for (size_t j = 0; j < now.size(); ++j)
        if (std::all_of(need.begin(), need.end(), [&](char c) { return now[j].letters.find(c) != std::string::npos; }))
            return (int)j;
    return (int)now.size() - 1;
}

Btn buttonFor(const MultiTap::Groups& groups, char c) {
    if (c == ' ') return R;
    for (const auto& g : groups)
        if (c && std::strchr(g.chars, c)) return g.button;
    return (Btn)0;
}

int pressesFor(const MultiTap::Groups& groups, char c) {
    if (c == ' ') return 1;
    for (const auto& g : groups)
        if (const char* p = c ? std::strchr(g.chars, c) : nullptr) return (int)(p - g.chars) + 1;
    return 0;
}

std::string makeText(const Lesson& lesson, const std::vector<std::string>& words, uint32_t seed, size_t chars) {
    std::vector<const std::string*> fits, fresh;
    for (const auto& w : words) {
        if (!onlyFrom(w, lesson.letters)) continue;
        fits.push_back(&w);
        if (w.find_first_of(lesson.fresh) != std::string::npos) fresh.push_back(&w);
    }

    Rng rng(seed);
    // A short drill: 2-4 letters, half of them new ones when there are any.
    auto drill = [&] {
        std::string d;
        const size_t len = 2 + rng.below(3);
        for (size_t k = 0; k < len; ++k) {
            const std::string& from = (!lesson.fresh.empty() && rng.below(2)) ? lesson.fresh : lesson.letters;
            d += from[rng.below(from.size())];
        }
        return d;
    };

    std::string out, prev;
    const bool fewWords = fits.size() < 12;
    while (out.size() < chars) {
        std::string w;
        for (int tries = 0; tries < 4 && (w.empty() || w == prev); ++tries) {
            if (fits.empty() || (fewWords && rng.below(2))) w = drill();
            else if (!fresh.empty() && rng.below(2)) w = *fresh[rng.below(fresh.size())];
            else w = *fits[rng.below(fits.size())];
        }
        if (!out.empty()) out += ' ';
        out += w;
        prev = w;
    }
    return out;
}

void Session::start(std::string text, const MultiTap::Groups& groups, uint32_t ms) {
    *this = Session{};
    text_ = std::move(text);
    for (char c : text_) minPresses_ += pressesFor(groups, c);
    idleFrom_ = ms;
}

void Session::press(uint32_t ms) {
    if (done()) return;
    if (!started_) {
        started_ = true;
        first_ = ms;
    }
    ++presses_;
    idleFrom_ = ms;
}

bool Session::type(const std::string& s, uint32_t ms) {
    if (done()) return false;
    idleFrom_ = ms;
    if (s.size() == 1 && s[0] == text_[pos_]) {
        ++pos_;
        hinted_ = false;
        last_ = ms;
        return true;
    }
    ++errors_;
    lastError_ = ms ? ms : 1;
    wrong_ = s;
    return false;
}

bool Session::hintDue(uint32_t ms) const { return !done() && ms - idleFrom_ >= kHintAfterMs; }

void Session::hintShown() {
    if (hinted_ || done()) return;
    hinted_ = true;
    ++hints_;
}

Result Session::result() const {
    Result r;
    const double n = (double)text_.size();
    if (n == 0) return r;
    const double minutes = (last_ > first_ ? last_ - first_ : 1) / 60000.0;
    r.wpm = (n / 5.0) / minutes;
    r.errors = errors_;
    r.accuracy = n / (n + errors_);
    r.presses = presses_ / n;
    r.minPresses = minPresses_ / n;
    r.hints = hints_;
    r.passed = r.accuracy >= kPassAccuracy;
    return r;
}

}  // namespace tutor
