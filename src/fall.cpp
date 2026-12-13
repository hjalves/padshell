#include "fall.h"

#include <algorithm>
#include <cmath>

namespace fall {

namespace {
constexpr size_t kMaxWordLen = 7;  // longer words don't fit the time
constexpr int kMinPool = 12;       // fewer words than this: add drills
constexpr uint32_t kPopMs = 800;
}  // namespace

float Game::fallSeconds(int level) { return std::max(6.0f, 16.0f - 1.2f * (level - 1)); }
float Game::spawnSeconds(int level) { return std::max(1.3f, 3.4f - 0.25f * (level - 1)); }

// xorshift32: the same sequence everywhere.
uint32_t Game::rand() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

void Game::start(const std::vector<std::string>& words, const std::string& letters, uint32_t seed, uint32_t ms,
                 float speed) {
    *this = Game{};
    speed_ = speed > 0 ? speed : 1.0f;
    rng_ = seed ? seed : 0x9e3779b9u;
    for (const auto& w : words)
        if (w.size() >= 2 && w.size() <= kMaxWordLen && w.find_first_not_of(letters) == std::string::npos)
            pool_.push_back(w);
    // Too few real words (the first lessons): drills of two or three letters.
    while ((int)pool_.size() < kMinPool && !letters.empty()) {
        std::string d;
        const size_t len = 2 + rand() % 2;
        for (size_t k = 0; k < len; ++k) d += letters[rand() % letters.size()];
        pool_.push_back(d);
    }
    last_ = now_ = ms;
    untilSpawn_ = 0.6f;  // the first word comes almost at once
}

void Game::spawn() {
    if (pool_.empty()) return;
    // Prefer a word whose first letter no falling word has, so the first
    // letter typed picks it out.
    std::string pick;
    for (int tries = 0; tries < 12; ++tries) {
        pick = pool_[rand() % pool_.size()];
        const bool clash = std::any_of(words_.begin(), words_.end(), [&](const Word& w) { return w.text[0] == pick[0]; });
        if (!clash) break;
    }
    Word w;
    w.text = pick;
    // Away from the last word's column, so they don't stack.
    float x = (rand() % 1000) / 1000.0f;
    if (!words_.empty() && std::abs(x - words_.back().x) < 0.25f) x = std::fmod(x + 0.5f, 1.0f);
    w.x = x;
    words_.push_back(std::move(w));
}

void Game::update(uint32_t ms) {
    const float dt = std::min(ms - last_, 100u) / 1000.0f;
    last_ = now_ = ms;
    std::erase_if(pops_, [&](const Pop& p) { return ms - p.at > kPopMs; });
    if (over()) return;

    const float speed = speed_ / fallSeconds(level_);
    for (Word& w : words_) w.y += speed * dt;
    // Landed words cost a life each.
    for (int i = (int)words_.size() - 1; i >= 0; --i) {
        if (words_[i].y < 1.0f) continue;
        words_.erase(words_.begin() + i);
        if (target_ == i) target_ = -1;
        else if (target_ > i) --target_;
        --lives_;
        lastLand_ = ms ? ms : 1;
    }
    if (over()) {
        ended_ = ms;
        words_.clear();
        target_ = -1;
        return;
    }
    untilSpawn_ -= dt;
    const int maxWords = std::min(7, 3 + level_ / 2);
    if (untilSpawn_ <= 0 && (int)words_.size() < maxWords) {
        spawn();
        untilSpawn_ = spawnSeconds(level_) / speed_;
    }
}

bool Game::type(char c, uint32_t ms) {
    if (over()) return false;
    if (target_ < 0) {
        // Lock onto the lowest word starting with this letter.
        int best = -1;
        for (int i = 0; i < (int)words_.size(); ++i)
            if (words_[i].text[0] == c && (best < 0 || words_[i].y > words_[best].y)) best = i;
        if (best < 0) {
            lastMiss_ = ms ? ms : 1;
            return false;
        }
        target_ = best;
    } else if (words_[target_].text[words_[target_].typed] != c) {
        lastMiss_ = ms ? ms : 1;
        return false;
    }
    Word& w = words_[target_];
    if (++w.typed < w.text.size()) return true;

    // Cleared: points for its length, times the level.
    const int points = (int)w.text.size() * 10 * level_;
    score_ += points;
    pops_.push_back({w.x, w.y, points, ms});
    words_.erase(words_.begin() + target_);
    target_ = -1;
    if (++cleared_ % kWordsPerLevel == 0) ++level_;
    return true;
}

}  // namespace fall
