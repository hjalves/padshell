// Lanes: notes fall down eight lanes, one per letter button, and are hit
// with that button as they cross the line. They spell words: each letter is
// its button pressed as many times as it takes, so the rhythm is the
// multi-tap's. A missed letter costs a life; the song speeds up a little.
#include <algorithm>
#include <deque>

#include "../game.h"

namespace {

constexpr int kLives = 5;
constexpr float kTravelMs = 2600;  // from the top to the line, at normal speed
constexpr int kWindow = 260;          // ms either side that still hits
constexpr float kLine = 0.86f;        // the line, as a fraction of the field

// Lanes as on the controller: the D-pad's left to right, then the face buttons'.
const Btn kLanes[8] = {DLeft, DUp, DDown, DRight, West, North, South, East};
int laneOf(Btn b) {
    for (int i = 0; i < 8; ++i)
        if (kLanes[i] == b) return i;
    return 0;
}
float laneX(int i) { return (i < 4 ? 0.14f : 0.56f) + (i % 4) * 0.08f; }
constexpr float kLaneW = 0.07f;

class Lanes : public GameApp {
    struct Note {
        uint32_t at;
        Btn btn;
        int word, letter;
        bool last;  // the letter's last press
        char c;     // the letter, shown on its first press's note
        bool first;
        int state = 0;  // 0 waiting, 1 hit, 2 missed
    };
    struct Spelled {
        std::string text;
        int no;
        int done;
    };
public:
    explicit Lanes(const std::string& dataDir) : GameApp(dataDir, "lanes", "lanes") {}

protected:
    bool usesLetters() const override { return true; }
    bool hasSpeed() const override { return true; }
    // The speed setting scales the notes' fall and the gaps between them.
    float travelMs() const { return kTravelMs / speed(); }

    void begin() override {
        const std::string ls = letters();
        pool_.clear();
        for (const auto& w : words())
            if (w.size() >= 2 && w.size() <= 6 && games::onlyFrom(w, ls)) pool_.push_back(w);
        if (pool_.empty())
            for (char c : letters()) pool_.push_back(std::string(1, c));
        notes_.clear();
        spelled_.clear();
        nextAt_ = (uint32_t)travelMs() + 800;  // the first note starts at the top
        lostWord_ = lostLetter_ = -1;
        score_ = combo_ = bestCombo_ = hits_ = 0;
        lives_ = kLives;
        judgeAt_ = 0;
        wordNo_ = 0;
        fill();
    }

    // Notes for the next words, up to a few seconds ahead. The gaps shrink
    // as the song goes on.
    void fill() {
        while (nextAt_ < clock() + travelMs() + 2000) {
            const std::string w = pool_[rng_.below((int)pool_.size())];
            // Gaps shrink a little with each word, down to 70%.
            const float speed = std::max(0.7f, 1.0f - wordNo_ * 0.01f) / this->speed();
            const uint32_t tap = (uint32_t)(320 * speed), gap = (uint32_t)(800 * speed);
            for (size_t i = 0; i < w.size(); ++i) {
                const auto ns = games::notesFor(MultiTap::letters(), std::string(1, w[i]));
                for (size_t k = 0; k < ns.size(); ++k) {
                    notes_.push_back({nextAt_, ns[k], wordNo_, (int)i, k + 1 == ns.size(), w[i], k == 0});
                    nextAt_ += k + 1 < ns.size() ? tap : gap;
                }
            }
            spelled_.push_back({w, wordNo_, 0});
            ++wordNo_;
            nextAt_ += (uint32_t)(1200 * speed);
        }
    }

    void judge(Note& n, int dt) {
        n.state = 1;
        const int a = std::abs(dt);
        const int pts = a < 90 ? 10 : a < 170 ? 6 : 3;
        judgment_ = a < 90 ? "perfect" : a < 170 ? "good" : dt < 0 ? "early" : "late";
        judgeGood_ = true;
        judgeAt_ = clock();
        bestCombo_ = std::max(bestCombo_, ++combo_);
        ++hits_;
        score_ += pts + std::min(combo_ / 10, 5);
        if (n.last)
            for (auto& s : spelled_)
                if (s.no == n.word) s.done = std::max(s.done, n.letter + 1);
    }

    void play(const Gamepad& pad) override {
        fill();
        const int now = (int)clock();
        // Presses: the nearest waiting note in the lane, if close enough.
        if (!(pad.held & (ZL | ZR)))
            for (Btn b : kLanes) {
                if (!pad.hit(b)) continue;
                Note* best = nullptr;
                for (Note& n : notes_)
                    if (n.state == 0 && n.btn == b && std::abs((int)n.at - now) <= kWindow &&
                        (!best || std::abs((int)n.at - now) < std::abs((int)best->at - now)))
                        best = &n;
                if (best) judge(*best, now - (int)best->at);
                else combo_ = 0;
            }
        // Notes gone past.
        for (Note& n : notes_) {
            if (n.state != 0 || now - (int)n.at <= kWindow) continue;
            n.state = 2;
            combo_ = 0;
            judgment_ = "miss";
            judgeGood_ = false;
            judgeAt_ = clock();
            // A life per letter missed, however many presses it takes.
            if (n.word == lostWord_ && n.letter == lostLetter_) continue;
            lostWord_ = n.word, lostLetter_ = n.letter;
            if (--lives_ <= 0) {
                end(score_, {std::to_string(hits_) + " notes  \xC2\xB7  best combo " + std::to_string(bestCombo_),
                             std::to_string(wordsDone()) + " words"});
                return;
            }
        }
        while (!notes_.empty() && (int)notes_.front().at < now - 600) notes_.pop_front();
        // The word shown is the one the next waiting note belongs to.
        int current = wordNo_;
        for (const Note& n : notes_)
            if (n.state == 0) {
                current = n.word;
                break;
            }
        while (spelled_.size() > 1 && spelled_.front().no < current) spelled_.pop_front(), ++wordsDone_;
    }

    int wordsDone() const { return wordsDone_; }

    void draw(GameView& v) const override {
        using I = GameView::Item;
        v.score = scoreText(score_);
        v.info = "combo " + std::to_string(combo_);
        if (speedIndex() != speeds::kNormal) v.info = std::string(speeds::name(speedIndex())) + "  \xC2\xB7  " + v.info;
        v.lives = lives_;
        v.maxLives = kLives;
        const int now = (int)clock();
        for (int i = 0; i < 8; ++i) {
            const Btn b = kLanes[i];
            const bool held = held_ & b;
            v.items.push_back(GameView::box(laneX(i), 0.1f, kLaneW, kLine - 0.1f, held ? I::Raised : I::Surface,
                                            held ? 1.0f : 0.6f));
            v.items.push_back(GameView::button(laneX(i) + kLaneW / 2, kLine + 0.07f, b, 36,
                                               held ? I::Normal : I::Btn_));
            v.items.back().btn = b;
        }
        v.items.push_back(GameView::box(0.12f, kLine - 0.005f, 0.76f, 0.01f, I::Muted));
        for (const Note& n : notes_) {
            if (n.state == 1) continue;
            const float y = kLine - (n.at - now) / travelMs() * (kLine - 0.1f);
            if (y < 0.1f || y > 1.0f) continue;
            const int lane = laneOf(n.btn);
            v.items.push_back(GameView::box(laneX(lane), y - 0.045f, kLaneW, 0.045f, n.state == 2 ? I::Muted : I::Btn_, 1, n.btn));
            if (n.first) v.items.push_back(GameView::text(laneX(lane) + kLaneW / 2, y - 0.0225f, std::string(1, n.c), 22, I::Dark, true));
        }
        // The word being spelled, its letters lit as they're played.
        if (!spelled_.empty()) {
            const Spelled& s = spelled_.front();
            GameView::Item t = GameView::text(0.5f, 0.03f, s.text, 36, I::Normal, true);
            t.done = s.done;
            v.items.push_back(t);
            if (spelled_.size() > 1) v.items.push_back(GameView::text(0.9f, 0.03f, spelled_[1].text, 24, I::Muted, false, 1));
        }
        if (judgeAt_ && clock() - judgeAt_ < 500) {
            GameView::Item t = GameView::text(0.5f, 0.5f, judgment_, 34, judgeGood_ ? I::Good : I::Bad, true);
            t.alpha = 1 - (clock() - judgeAt_) / 500.0f;
            v.items.push_back(t);
        }
    }

    std::string rules() const override {
        return "Notes fall down eight lanes, one per letter button, laid out as on the controller. Press the "
               "lane's button as a note crosses the line. The notes spell words: each letter is its button "
               "pressed as many times as it takes to type it, so the rhythm is the multi-tap's; a letter's first "
               "note shows it. A missed letter costs a life; the song speeds up a little as it goes.";
    }

private:
    std::vector<std::string> pool_;
    std::deque<Note> notes_;
    std::deque<Spelled> spelled_;
    uint32_t nextAt_ = 0, judgeAt_ = 0;
    int lostWord_ = -1, lostLetter_ = -1;  // the last letter that cost a life
    int score_ = 0, combo_ = 0, bestCombo_ = 0, hits_ = 0, lives_ = kLives, wordNo_ = 0, wordsDone_ = 0;
    std::string judgment_;
    bool judgeGood_ = false;
};

}  // namespace

std::unique_ptr<App> makeLanes(const std::string& dataDir) { return std::make_unique<Lanes>(dataDir); }
