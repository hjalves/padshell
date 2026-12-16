// Spellbook: a battle where the spells are words (docs/spellbook.md). Type
// a word and send it: if it's in the word list it is cast. The button of its
// first letter is its rune, the presses its letters take its power. The foe
// is weak to one rune and wards off another, found out by casting in them,
// and strikes every few seconds with a rune shown ahead: a spell in that
// rune counters the strike. Casting a word again in the same battle does
// half the damage each time. The prototype is one battle. The spells are
// its own word list (romfs/spellbook/words.txt, from SCOWL), much bigger
// than the tutor's.
#include <algorithm>
#include <fstream>
#include <map>
#include <unordered_set>

#include "../../platform.h"
#include "../game.h"

namespace {

constexpr int kHp = 40, kMinLen = 3, kMaxLen = 12;
constexpr uint32_t kLogMs = 2400;

// The runes in the order they're drawn: as on the controller, the D-pad's
// left to right, then the face buttons'.
const Btn kRunes[8] = {DLeft, DUp, DDown, DRight, West, North, South, East};

struct Foe {
    const char* name;
    int hp;
    uint32_t strikeMs;  // between strikes, at normal speed
    int damage;
    const char* sprite[8];  // '#' filled, '+' the accent, '.' empty
};

const Foe kFoe{"mire lantern", 40, 10000, 4,
               {"...##...",
                "..#++#..",
                ".#+##+#.",
                ".#####..",
                "#.#..#.#",
                ".######.",
                "..#..#..",
                ".#....#."}};

class Spellbook : public GameApp {
public:
    explicit Spellbook(const std::string& dataDir) : GameApp(dataDir, "spellbook", "spellbook") {}

protected:
    bool hasSpeed() const override { return true; }
    bool typing() const override { return true; }

    void begin() override {
        if (book_.empty()) {
            std::ifstream in(platform::assetPath("spellbook/words.txt"));
            for (std::string w; std::getline(in, w);) {
                while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
                if (!w.empty()) book_.insert(w);
            }
            for (const auto& w : words()) book_.insert(w);  // and the tutor's, in case
        }
        echoes_.clear();
        weak_ = kRunes[rng_.below(8)];
        do ward_ = kRunes[rng_.below(8)];
        while (ward_ == weak_);
        tried_ = 0;
        hp_ = kHp;
        foeHp_ = kFoe.hp;
        dealt_ = casts_ = 0;
        entry_.clear();
        log_.clear();
        logAt_ = hitAt_ = hurtAt_ = 0;
        nextStrike();
    }

    uint32_t interval() const { return (uint32_t)(kFoe.strikeMs / speed()); }

    void nextStrike() {
        strikeRune_ = kRunes[rng_.below(8)];
        strikeFrom_ = clock();
    }

    void say(std::string s, GameView::Item::Role r) {
        log_ = std::move(s);
        logRole_ = r;
        logAt_ = clock() + 1;
    }

    void play(const Gamepad& pad) override {
        if (clock() - strikeFrom_ >= interval()) {
            hp_ = std::max(0, hp_ - kFoe.damage);
            hurtAt_ = clock() + 1;
            say(std::string(kFoe.name) + " strikes: " + std::to_string(kFoe.damage) + " damage", GameView::Item::Bad);
            if (hp_ <= 0) return lose();
            nextStrike();
        }
        for (const TextEvent& e : typed(pad)) {
            if (e.kind == TextEvent::Backspace && !entry_.empty()) entry_.pop_back();
            else if (e.kind == TextEvent::Newline || (e.kind == TextEvent::Insert && e.text == " ")) cast();
            else if (e.kind == TextEvent::Insert && entry_.size() < (size_t)kMaxLen) {
                const char c = (char)std::tolower((unsigned char)e.text[0]);
                if (c >= 'a' && c <= 'z') entry_ += c;
            }
            if (over()) return;
        }
    }

    void cast() {
        using I = GameView::Item;
        if (entry_.empty()) return;
        const std::string w = entry_;
        entry_.clear();
        if (w.size() < (size_t)kMinLen || !book_.count(w)) {
            say(w + " fizzles: " + (w.size() < (size_t)kMinLen ? "too short" : "not a spell"), I::Muted);
            return;
        }
        const auto& g = MultiTap::letters();
        const Btn rune = games::spellRune(g, w);
        const int mult = rune == ward_ ? 0 : rune == weak_ ? 2 : 1;
        const int dmg = games::spellDamage(games::spellPower(g, w), mult, echoes_[w]++);
        tried_ |= rune;
        ++casts_;
        foeHp_ = std::max(0, foeHp_ - dmg);
        dealt_ += dmg;
        if (dmg) hitAt_ = clock() + 1;
        std::string s = w + ": " + std::to_string(dmg) + " damage";
        if (mult == 2) s += ", weak!";
        if (mult == 0) s = w + ": warded off";
        if (echoes_[w] > 1) s += " (echo)";
        const bool counter = rune == strikeRune_;
        if (counter) {
            s += ", strike countered";
            nextStrike();
        }
        say(s, mult == 0 ? I::Bad : mult == 2 || counter ? I::Good : I::Normal);
        if (foeHp_ <= 0) win();
    }

    void win() {
        const int secs = (int)(clock() / 1000);
        overTitle_ = "victory";
        end(hp_ * 10 + std::max(0, 120 - secs),
            {std::to_string(casts_) + " spells in " + std::to_string(secs) + " s",
             std::to_string(hp_) + " of " + std::to_string(kHp) + " HP left"});
    }

    void lose() {
        overTitle_ = "defeated";
        end(0, {"you dealt " + std::to_string(dealt_) + " of " + std::to_string(kFoe.hp)});
    }

    static void bar(GameView& v, float x, float y, float w, float h, float f, GameView::Item::Role r) {
        v.items.push_back(GameView::box(x, y, w, h, GameView::Item::Raised));
        v.items.push_back(GameView::box(x, y, w * std::clamp(f, 0.0f, 1.0f), h, r));
    }

    void draw(GameView& v) const override {
        using I = GameView::Item;
        const auto& g = MultiTap::letters();
        v.score = "battle 1";
        v.info = std::to_string(casts_) + (casts_ == 1 ? " spell" : " spells");
        if (speedIndex() != speeds::kNormal) v.info = std::string(speeds::name(speedIndex())) + "  \xC2\xB7  " + v.info;
        if (over()) v.overTitle = overTitle_;

        // The foe: a sprite of boxes that shakes when hit, its name and HP.
        const uint32_t since = hitAt_ ? clock() + 1 - hitAt_ : 9999;
        const float shake = since < 300 ? ((since / 40) % 2 ? 0.008f : -0.008f) : 0;
        const float px = 0.016f, py = 0.028f, sx = 0.08f + shake, sy = 0.03f;
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c) {
                const char k = kFoe.sprite[r][c];
                if (k == '.') continue;
                I::Role role = k == '+' ? I::Warn : foeHp_ > 0 ? I::Accent : I::Muted;
                if (since < 150) role = I::Bad;
                v.items.push_back(GameView::box(sx + c * px, sy + r * py, px * 0.9f, py * 0.9f, role));
            }
        const float nx = 0.28f;
        v.items.push_back(GameView::text(nx, 0.05f, kFoe.name, 32, I::Normal, true, -1));
        bar(v, nx, 0.11f, 0.42f, 0.03f, foeHp_ / (float)kFoe.hp, I::Bad);
        v.items.push_back(GameView::text(nx + 0.44f, 0.125f, std::to_string(foeHp_) + " / " + std::to_string(kFoe.hp),
                                         20, I::Muted, false, -1));

        // The rune chart: each button with what's known of it.
        for (int i = 0; i < 8; ++i) {
            const float x = nx + 0.02f + i * 0.058f;
            const Btn b = kRunes[i];
            v.items.push_back(GameView::button(x, 0.22f, b, 34));
            std::string mark = "?";
            I::Role role = I::Muted;
            if (tried_ & b) {
                mark = b == weak_ ? "x2" : b == ward_ ? "ward" : "-";
                role = b == weak_ ? I::Good : b == ward_ ? I::Bad : I::Muted;
            }
            v.items.push_back(GameView::text(x, 0.29f, mark, 18, role, true));
        }

        // The coming strike: its rune, its damage, and its bar.
        const float f = (clock() - strikeFrom_) / (float)interval();
        v.items.push_back(GameView::text(0.5f, 0.4f, "next strike", 20, I::Muted, false, 1));
        v.items.push_back(GameView::button(0.54f, 0.4f, strikeRune_, 30));
        v.items.push_back(GameView::text(0.58f, 0.4f, std::to_string(kFoe.damage) + " damage", 20, I::Muted, false, -1));
        bar(v, 0.3f, 0.45f, 0.4f, 0.025f, f, f > 0.75f ? I::Bad : I::Warn);

        // What just happened.
        if (logAt_ && clock() + 1 - logAt_ < kLogMs) {
            GameView::Item t = GameView::text(0.5f, 0.55f, log_, 24, logRole_);
            const float age = (clock() + 1 - logAt_) / (float)kLogMs;
            if (age > 0.7f) t.alpha = (1 - age) / 0.3f;
            v.items.push_back(t);
        }

        // The word being typed, with its rune and power.
        if (entry_.empty() && !tap_.hasPending()) {
            v.items.push_back(GameView::text(0.5f, 0.69f, "type a spell", 36, I::Muted));
        } else {
            std::string shown = entry_ + (tap_.hasPending() ? tap_.pendingText() : "");
            v.items.push_back(GameView::text(0.5f, 0.69f, shown, 56, I::Normal, true));
        }
        if (!entry_.empty()) {
            const Btn rune = games::spellRune(g, entry_);
            const bool known = book_.count(entry_) && entry_.size() >= (size_t)kMinLen;
            v.items.push_back(GameView::button(0.42f, 0.8f, rune, 28));
            std::string s = "power " + std::to_string(games::spellPower(g, entry_));
            if (!known) s += "  \xC2\xB7  not a spell";
            v.items.push_back(GameView::text(0.45f, 0.8f, s, 20, known ? I::Muted : I::Bad, false, -1));
        }

        // You.
        const bool hurt = hurtAt_ && clock() + 1 - hurtAt_ < 400;
        v.items.push_back(GameView::text(0.29f, 0.92f, "you", 20, hurt ? I::Bad : I::Muted, true, 1));
        bar(v, 0.31f, 0.905f, 0.38f, 0.03f, hp_ / (float)kHp, hurt || hp_ <= kFoe.damage ? I::Bad : I::Good);
        v.items.push_back(
            GameView::text(0.71f, 0.92f, std::to_string(hp_) + " / " + std::to_string(kHp), 20, I::Muted, false, -1));
    }

    std::string rules() const override {
        return std::string("A battle where the spells are words. Type a word and send it with R (or ") +
               btnLabel(ZR) + " + " + btnLabel(confirmBtn()) +
               "): if it's an English word, it's cast. The button of its first letter is its rune; the "
               "presses its letters take, plus its length past three, are its power. The foe is weak to "
               "one rune (double damage) and wards off another (none): the chart under its name fills in "
               "as you cast. It strikes every few seconds with the rune shown; a spell in that rune "
               "counters the strike. The same word cast again does half the damage. Win with HP to spare "
               "and quickly for a higher score.";
    }

private:
    std::unordered_set<std::string> book_;   // the spells
    std::map<std::string, int> echoes_;     // and how often each was cast this battle
    std::string entry_, log_, overTitle_;
    GameView::Item::Role logRole_ = GameView::Item::Normal;
    Btn weak_ = South, ward_ = North, strikeRune_ = South;
    uint32_t tried_ = 0;
    int hp_ = kHp, foeHp_ = kFoe.hp, dealt_ = 0, casts_ = 0;
    uint32_t strikeFrom_ = 0, logAt_ = 0, hitAt_ = 0, hurtAt_ = 0;
};

}  // namespace

std::unique_ptr<App> makeSpellbook(const std::string& dataDir) { return std::make_unique<Spellbook>(dataDir); }
