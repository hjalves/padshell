// Count down: a letter shows with a clock running down; type it before the
// clock runs out. Letters further along their button are worth more and
// come more often. A wrong letter or a run-out costs a life, and then its
// button's letters show, with the right one picked out. The clock gets
// shorter as you go.
#include <algorithm>

#include "../game.h"

namespace {

constexpr int kLives = 3;

class Countdown : public GameApp {
public:
    explicit Countdown(const std::string& dataDir) : GameApp(dataDir, "countdown", "count down") {}

protected:
    bool usesLetters() const override { return true; }
    bool hasSpeed() const override { return true; }
    bool typing() const override { return true; }

    void begin() override {
        letters_ = letters();
        score_ = done_ = 0;
        lives_ = kLives;
        missAt_ = goodAt_ = 0;
        target_ = 0;
        next();
    }

    // Letters weighted by their presses: the far ones need the practice.
    void next() {
        const auto& g = MultiTap::letters();
        int total = 0;
        for (char c : letters_) total += games::pressesOf(g, c) * games::pressesOf(g, c);
        char c = target_;
        for (int tries = 0; tries < 8 && (c == target_ || !c); ++tries) {
            int r = rng_.below(total);
            for (char k : letters_) {
                r -= games::pressesOf(g, k) * games::pressesOf(g, k);
                if (r < 0) {
                    c = k;
                    break;
                }
            }
        }
        target_ = c;
        shownAt_ = clock();
        // The clock, shorter as you go; the speed setting scales it.
        limit_ = (uint32_t)((std::max<uint32_t>(1400, 3600 - 60 * done_) + 350 * games::pressesOf(g, c)) / speed());
        tap_ = MultiTap{};
    }

    void miss(char got) {
        missAt_ = clock();
        missed_ = target_;
        got_ = got;
        if (--lives_ <= 0) {
            end(score_, {std::to_string(done_) + " letters"});
            return;
        }
        next();
    }

    void play(const Gamepad& pad) override {
        if (clock() - shownAt_ >= limit_) return miss(0);
        for (const TextEvent& e : typed(pad)) {
            if (e.kind != TextEvent::Insert || e.text == " ") continue;
            const char c = (char)std::tolower((unsigned char)e.text[0]);
            if (c != target_) return miss(c);
            const float left = 1.0f - (clock() - shownAt_) / (float)limit_;
            last_ = 10 * games::pressesOf(MultiTap::letters(), c) + (int)(10 * left);
            score_ += last_;
            ++done_;
            goodAt_ = clock();
            next();
            return;
        }
    }

    void draw(GameView& v) const override {
        using I = GameView::Item;
        v.score = scoreText(score_);
        v.info = std::to_string(done_) + " letters";
        if (speedIndex() != speeds::kNormal) v.info = std::string(speeds::name(speedIndex())) + "  \xC2\xB7  " + v.info;
        v.lives = lives_;
        v.maxLives = kLives;
        const float left = 1.0f - std::min(1.0f, (clock() - shownAt_) / (float)limit_);
        v.items.push_back(GameView::text(0.5f, 0.28f, std::string(1, target_), 140, I::Normal, true));
        // The clock: a bar that runs down under the letter.
        v.items.push_back(GameView::box(0.3f, 0.55f, 0.4f, 0.03f, I::Raised));
        v.items.push_back(GameView::box(0.3f, 0.55f, 0.4f * left, 0.03f, left < 0.3f ? I::Bad : I::Accent));
        if (goodAt_ && clock() - goodAt_ < 600) {
            GameView::Item t = GameView::text(0.62f, 0.2f, "+" + std::to_string(last_), 30, I::Good, true, -1);
            t.alpha = 1 - (clock() - goodAt_) / 600.0f;
            v.items.push_back(t);
        }
        // After a miss: the missed letter's button and its letters, the right one marked.
        if (missAt_ && clock() - missAt_ < 1800) {
            const Btn b = games::buttonOf(MultiTap::letters(), missed_);
            const MultiTap::Group* grp = nullptr;
            for (const auto& g : MultiTap::letters())
                if (g.button == b) grp = &g;
            std::string row, marks;
            for (const char* p = grp ? grp->chars : ""; *p; ++p) {
                row += std::string(row.empty() ? "" : " ") + *p;
                marks += std::string(marks.empty() ? "" : " ") + (*p == missed_ ? '^' : ' ');
            }
            const std::string why = got_ ? std::string("typed ") + got_ + ", not " + missed_ : std::string("too slow for ") + missed_;
            v.items.push_back(GameView::text(0.5f, 0.64f, why, 24, I::Bad));
            v.items.push_back(GameView::button(0.5f - row.size() * 0.0095f - 0.045f, 0.77f, b, 40));
            v.items.push_back(GameView::text(0.5f, 0.77f, row, 36, I::Btn_, true));
            v.items.back().btn = b;
            v.items.push_back(GameView::text(0.5f, 0.88f, marks, 36, I::Normal, true));
        }
    }

    std::string rules() const override {
        return "A letter shows with a clock running down: type it before the clock runs out. Letters further "
               "along their button take more presses, are worth more and come more often. R commits the "
               "letter at once (it types no space here). A wrong letter or a run-out costs a life, and shows "
               "where the letter was. The clock gets shorter as you go.";
    }

private:
    std::string letters_;
    char target_ = 0, missed_ = 0, got_ = 0;
    int score_ = 0, done_ = 0, lives_ = kLives, last_ = 0;
    uint32_t shownAt_ = 0, limit_ = 3000, missAt_ = 0, goodAt_ = 0;
};

}  // namespace

std::unique_ptr<App> makeCountdown(const std::string& dataDir) { return std::make_unique<Countdown>(dataDir); }
