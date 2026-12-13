// Falling words: words drift down the screen and are typed before they
// land, using only the letters given. Typing a word's
// first letter locks onto the lowest word starting with it; its other
// letters must follow. A word that lands costs a life; three, and the game
// is over. Every eight words the level rises: words fall faster and come
// more often. Pure (time comes in as milliseconds) so it can be unit tested;
// the falling words app runs it and the skins draw it.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fall {

struct Word {
    std::string text;
    float x = 0;          // left edge, 0 to 1 of the room the word has
    float y = 0;          // 0 at the top, 1 on the ground
    size_t typed = 0;     // letters typed so far (only the target has any)
};

// A word just cleared, for a little "+30" that rises and fades.
struct Pop {
    float x, y;
    int points;
    uint32_t at;
};

class Game {
public:
    static constexpr int kLives = 3;
    static constexpr int kWordsPerLevel = 8;

    // `words` are the words that may fall (only the lesson's letters);
    // `letters` fill in short drills when there are too few of them.
    // `speed` scales how fast words fall and how often they come (1 is normal).
    void start(const std::vector<std::string>& words, const std::string& letters, uint32_t seed, uint32_t ms,
               float speed = 1.0f);
    // Moves the words, lands them, and sends new ones. Time spent away
    // (in a menu) doesn't count: each step is at most a tenth of a second.
    void update(uint32_t ms);
    // A typed letter. Returns whether it hit (the target's next letter, or
    // the first letter of a falling word).
    bool type(char c, uint32_t ms);

    const std::vector<Word>& words() const { return words_; }
    const std::vector<Pop>& pops() const { return pops_; }
    int target() const { return target_; }  // index into words(), or -1
    int score() const { return score_; }
    int lives() const { return lives_; }
    int level() const { return level_; }
    int cleared() const { return cleared_; }
    bool over() const { return lives_ <= 0; }
    uint32_t lastMiss() const { return lastMiss_; }  // ms of the last wrong letter (0: none)
    uint32_t lastLand() const { return lastLand_; }  // ms of the last word to land (0: none)
    uint32_t endedAt() const { return ended_; }

    // Seconds a word takes to fall at `level`, and between new words.
    static float fallSeconds(int level);
    static float spawnSeconds(int level);

private:
    void spawn();
    uint32_t rand();

    std::vector<std::string> pool_;
    std::vector<Word> words_;
    std::vector<Pop> pops_;
    int target_ = -1;
    int score_ = 0, lives_ = kLives, level_ = 1, cleared_ = 0;
    uint32_t last_ = 0, lastMiss_ = 0, lastLand_ = 0, ended_ = 0, now_ = 0;
    float untilSpawn_ = 0;
    float speed_ = 1.0f;
    uint32_t rng_ = 1;
};

}  // namespace fall
