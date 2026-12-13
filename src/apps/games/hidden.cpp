// Hidden word: guess a five-letter word in six tries. After each guess its
// letters are marked: in the right place, in the word elsewhere, or not in
// it. At the side, every button's letters are coloured by what's known.
// Scored by the guesses left over.
#include <algorithm>

#include "../game.h"

namespace {

constexpr int kTries = 6, kLen = 5;

class Hidden : public GameApp {
public:
    explicit Hidden(const std::string& dataDir) : GameApp(dataDir, "hidden", "hidden word") {}

protected:
    bool typing() const override { return true; }
    std::string scoreLabel() const override { return "score"; }

    void begin() override {
        std::vector<std::string> pool;
        for (const auto& w : words())
            if (w.size() == kLen) pool.push_back(w);
        secret_ = pool.empty() ? "words" : pool[rng_.below((int)pool.size())];
        guesses_.clear();
        marks_.clear();
        entry_.clear();
        msgAt_ = 0;
    }

    void play(const Gamepad& pad) override {
        for (const TextEvent& e : typed(pad)) {
            if (e.kind == TextEvent::Backspace && !entry_.empty()) entry_.pop_back();
            else if (e.kind == TextEvent::Newline || (e.kind == TextEvent::Insert && e.text == " ")) guess();
            else if (e.kind == TextEvent::Insert && entry_.size() < kLen) {
                const char c = (char)std::tolower((unsigned char)e.text[0]);
                if (c >= 'a' && c <= 'z') entry_ += c;
            }
            if (over()) return;
        }
    }

    void guess() {
        if (entry_.size() < kLen) {
            msg_ = "five letters";
            msgAt_ = clock() + 1;
            return;
        }
        guesses_.push_back(entry_);
        marks_.push_back(games::feedback(secret_, entry_));
        entry_.clear();
        const int n = (int)guesses_.size();
        if (guesses_.back() == secret_) {
            overTitle_ = "solved!";
            end(kTries + 1 - n, {"in " + std::to_string(n) + (n == 1 ? " guess" : " guesses")});
        } else if (n >= kTries) {
            overTitle_ = "out of guesses";
            end(0, {"the word was " + secret_});
        }
    }

    // What's known of a letter: 3 right place, 2 elsewhere, 1 not in it, 0 nothing.
    int known(char c) const {
        int k = 0;
        for (size_t g = 0; g < guesses_.size(); ++g)
            for (int i = 0; i < kLen; ++i)
                if (guesses_[g][i] == c)
                    k = std::max(k, marks_[g][i] == 'g' ? 3 : marks_[g][i] == 'y' ? 2 : 1);
        return k;
    }

    void draw(GameView& v) const override {
        using I = GameView::Item;
        v.score = "guess " + std::to_string(std::min<int>(kTries, (int)guesses_.size() + 1)) + " of " + std::to_string(kTries);
        v.info = std::string("five letters  \xC2\xB7  ") + btnLabel(R) + " sends";
        if (over()) v.overTitle = overTitle_;
        // The grid, at the left.
        const float cw = 0.055f, ch = 0.135f, gx = 0.062f, gy = 0.158f, x0 = 0.12f, y0 = 0.02f;
        for (int r = 0; r < kTries; ++r)
            for (int i = 0; i < kLen; ++i) {
                const float x = x0 + i * gx, y = y0 + r * gy;
                std::string t;
                I::Role fill = I::Surface, ink = I::Normal;
                if (r < (int)guesses_.size()) {
                    t = guesses_[r].substr(i, 1);
                    const char m = marks_[r][i];
                    fill = m == 'g' ? I::Good : m == 'y' ? I::Warn : I::Surface;
                    ink = m == '.' ? I::Muted : I::Dark;
                } else if (r == (int)guesses_.size()) {
                    fill = I::Raised;  // the row being typed
                    if (i < (int)entry_.size()) t = entry_.substr(i, 1);
                }
                GameView::Item b = GameView::box(x, y, cw, ch, fill);
                v.items.push_back(b);
                if (!t.empty()) {
                    GameView::Item ti = GameView::text(x + cw / 2, y + ch / 2, t, 40, ink, true);
                    v.items.push_back(ti);
                }
            }
        if (msgAt_ && clock() + 1 - msgAt_ < 1200)
            v.items.push_back(GameView::text(x0 + (gx * (kLen - 1) + cw) / 2, 0.98f, msg_, 22, I::Bad));
        // Each button's letters, coloured by what's known.
        const float kx = 0.58f;
        int row = 0;
        for (const auto& g : MultiTap::letters()) {
            const float y = 0.06f + row++ * 0.118f;
            v.items.push_back(GameView::button(kx, y, g.button, 34));
            int col = 0;
            for (const char* p = g.chars; *p; ++p, ++col) {
                const int k = known(*p);
                const float x = kx + 0.04f + col * 0.04f;
                if (k >= 2) v.items.push_back(GameView::box(x, y - 0.05f, 0.032f, 0.1f, k == 3 ? I::Good : I::Warn));
                GameView::Item t = GameView::text(x + 0.016f, y, std::string(1, *p), 30,
                                                  k >= 2 ? I::Dark : k == 1 ? I::Muted : I::Normal, true);
                if (k == 1) t.alpha = 0.35f;
                v.items.push_back(t);
            }
        }
    }

    std::string rules() const override {
        return std::string("Guess the hidden five-letter word in six tries. Type a guess and send it with R (or ") +
               btnLabel(ZR) + " + " + btnLabel(confirmBtn()) +
               "). Its letters are then marked: green in the right place, yellow in the word but elsewhere, "
               "grey not in it. At the side, each button's letters are coloured by what you know. Fewer "
               "guesses score more.";
    }

private:
    std::string secret_, entry_, msg_, overTitle_;
    std::vector<std::string> guesses_, marks_;
    uint32_t msgAt_ = 0;
};

}  // namespace

std::unique_ptr<App> makeHidden(const std::string& dataDir) { return std::make_unique<Hidden>(dataDir); }
