// Spellbook: a battle where the spells are words (docs/spellbook.md). Type
// a word and send it: if it's in the word list it is cast. The button of its
// first letter is its rune, the presses its letters take its power. The foe
// is weak to one rune and wards off another, found out by casting in them,
// and strikes every few seconds with a rune shown ahead: a spell in that
// rune counters the strike. Casting a word again in the same battle does
// half the damage each time. A run is six battles, the first four each
// bringing in a rule, with an upgrade to pick after each win. The spells are
// its own word list (romfs/spellbook/words.txt, from SCOWL), much bigger
// than the tutor's.
#include <algorithm>
#include <fstream>
#include <map>
#include <unordered_set>

#include "../../platform.h"
#include "../game.h"

namespace {

constexpr int kHp = 40, kMinLen = 3, kMaxLen = 12, kHealAfterWin = 10;
constexpr uint32_t kLogMs = 2400, kGuardMs = 700;

// The runes in the order they're drawn: as on the controller, the D-pad's
// left to right, then the face buttons'.
const Btn kRunes[8] = {DLeft, DUp, DDown, DRight, West, North, South, East};
int runeIndex(Btn b) {
    for (int i = 0; i < 8; ++i)
        if (kRunes[i] == b) return i;
    return 0;
}

// The foes of a run, in order. Each of the first four brings in one rule,
// explained on its intro card; the last two use them all, faster.
struct Foe {
    const char* name;
    int hp;
    uint32_t strikeMs;  // between strikes, at normal speed
    int damage;
    bool weak, ward, counter;  // the rules it plays with
    const char* intro[3];      // its card's lines: the rule it brings
    const char* sprite[8];     // '#' filled, '+' the accent, '.' empty
};

const Foe kFoes[] = {
    {"mossling", 18, 12000, 3, false, false, false,
     {"Type any English word and press R to cast it.",
      "Words that take more presses hit harder.",
      "Beat it before its bar fills too many times."},
     {"........", "..####..", ".#+##+#.", "########", "########", ".######.", "..#..#..", "........"}},
    {"ember newt", 26, 11000, 3, true, false, false,
     {"New: a weak spot. Words that start on one",
      "button do double damage. The row of buttons",
      "under its name shows what you've found."},
     {"........", "......##", ".....#+#", "#.#####.", ".######.", "..#..#..", ".#....#.", "........"}},
    {"gloom moth", 32, 10500, 4, true, true, false,
     {"New: a ward. Words that start on one button",
      "do nothing at all. Find the weak spot, and",
      "steer clear of the ward."},
     {"#......#", "##.##.##", "#+####+#", ".######.", "..####..", ".##..##.", "#......#", "........"}},
    {"mire lantern", 38, 10000, 4, true, true, true,
     {"New: blocking. It shows the button of its",
      "next strike. Cast a word that starts on that",
      "button to block the strike."},
     {"...##...", "..#++#..", ".#+##+#.", ".#####..", "#.#..#.#", ".######.", "..#..#..", ".#....#."}},
    {"thorn knight", 48, 9000, 5, true, true, true,
     {"Every rule at once, and it hits harder.",
      "Long words are strong, but short ones",
      "block in time."},
     {"..###...", ".#+#+#..", ".#####.#", "..###.##", ".#####.#", "#.###..#", "..#.#...", ".##.##.."}},
    {"hollow king", 60, 8000, 6, true, true, true,
     {"The last foe. It strikes fastest of all.",
      "Echoes are weaker: vary your words.",
      "Good luck."},
     {"#.#.#.#.", "#######.", ".#+#+#..", ".#####..", "..#.#...", ".#####..", "#.###.#.", ".#...#.."}},
};
constexpr int kFoeCount = (int)(sizeof kFoes / sizeof kFoes[0]);

// The upgrades offered after a win, three at a time.
enum Boon { MaxHp, HealFull, RunePower, BlockHeals, LongWords, SlowStrikes, kBoonCount };
struct Offer {
    Boon boon;
    Btn rune;  // for RunePower
};

class Spellbook : public GameApp {
    enum Phase { Intro, Fight, Pick };

public:
    explicit Spellbook(const std::string& dataDir) : GameApp(dataDir, "spellbook", "spellbook") {}

protected:
    bool hasSpeed() const override { return true; }
    bool typing() const override { return phase_ == Fight; }
    std::string scoreLabel() const override { return "score"; }

    void begin() override {
        if (book_.empty()) {
            std::ifstream in(platform::assetPath("spellbook/words.txt"));
            for (std::string w; std::getline(in, w);) {
                while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
                if (!w.empty()) book_.insert(w);
            }
            for (const auto& w : words()) book_.insert(w);  // and the tutor's, in case
        }
        maxHp_ = hp_ = kHp;
        std::fill(std::begin(runeBonus_), std::end(runeBonus_), 0);
        blockHeal_ = longBonus_ = 0;
        slow_ = 1;
        foe_ = 0;
        casts_ = 0;
        startIntro();
    }

    const Foe& foe() const { return kFoes[foe_]; }

    void startIntro() {
        phase_ = Intro;
        phaseAt_ = clock();
        echoes_.clear();
        weak_ = kRunes[rng_.below(8)];
        do ward_ = kRunes[rng_.below(8)];
        while (ward_ == weak_);
        tried_ = 0;
        foeHp_ = foe().hp;
        entry_.clear();
        log_.clear();
        logAt_ = hitAt_ = hurtAt_ = 0;
    }

    void startFight() {
        phase_ = Fight;
        tap_ = MultiTap{};
        nextStrike();
    }

    uint32_t interval() const { return (uint32_t)(foe().strikeMs * slow_ / speed()); }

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
        const bool ready = clock() - phaseAt_ >= kGuardMs;
        if (phase_ == Intro) {
            if (ready && pad.hit(confirmBtn())) startFight();
            return;
        }
        if (phase_ == Pick) {
            if (pad.rep(DUp)) pickSel_ = (pickSel_ + 2) % 3;
            if (pad.rep(DDown)) pickSel_ = (pickSel_ + 1) % 3;
            if (ready && pad.hit(confirmBtn())) {
                take(offers_[pickSel_]);
                ++foe_;
                startIntro();
            }
            return;
        }
        if (clock() - strikeFrom_ >= interval()) {
            hp_ = std::max(0, hp_ - foe().damage);
            hurtAt_ = clock() + 1;
            say(std::string(foe().name) + " strikes: " + std::to_string(foe().damage) + " damage",
                GameView::Item::Bad);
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
            if (over() || phase_ != Fight) return;
        }
    }

    int power(const std::string& w) const {
        const Btn rune = games::spellRune(MultiTap::letters(), w);
        return games::spellPower(MultiTap::letters(), w) + runeBonus_[runeIndex(rune)] +
               longBonus_ * std::max(0, (int)w.size() - 3);
    }

    void cast() {
        using I = GameView::Item;
        if (entry_.empty()) return;
        const std::string w = entry_;
        entry_.clear();
        if (w.size() < (size_t)kMinLen || !book_.count(w)) {
            say(w + " fizzles: " + (w.size() < (size_t)kMinLen ? "too short" : "not a word"), I::Muted);
            return;
        }
        const Btn rune = games::spellRune(MultiTap::letters(), w);
        const int mult = foe().ward && rune == ward_ ? 0 : foe().weak && rune == weak_ ? 2 : 1;
        // The last foe's echoes fade twice as fast.
        const int echo = echoes_[w]++ * (foe_ == kFoeCount - 1 ? 2 : 1);
        const int dmg = games::spellDamage(power(w), mult, echo);
        tried_ |= rune;
        ++casts_;
        foeHp_ = std::max(0, foeHp_ - dmg);
        if (dmg) hitAt_ = clock() + 1;
        std::string s = w + ": " + std::to_string(dmg) + " damage";
        if (mult == 2) s += ", weak spot!";
        if (mult == 0) s = w + ": warded off";
        if (echoes_[w] > 1) s += " (echo)";
        const bool block = foe().counter && rune == strikeRune_;
        if (block) {
            s += ", blocked";
            if (blockHeal_) hp_ = std::min(maxHp_, hp_ + blockHeal_);
            nextStrike();
        }
        say(s, mult == 0 ? I::Bad : mult == 2 || block ? I::Good : I::Normal);
        if (foeHp_ <= 0) win();
    }

    void win() {
        if (foe_ + 1 >= kFoeCount) {
            overTitle_ = "the run is won";
            end(score(foe_ + 1), {std::to_string(casts_) + " spells cast",
                                  std::to_string(hp_) + " of " + std::to_string(maxHp_) + " HP left"});
            return;
        }
        hp_ = std::min(maxHp_, hp_ + kHealAfterWin);
        phase_ = Pick;
        phaseAt_ = clock();
        pickSel_ = 0;
        // Three different upgrades.
        int kinds[kBoonCount];
        for (int i = 0; i < kBoonCount; ++i) kinds[i] = i;
        for (int i = kBoonCount - 1; i > 0; --i) std::swap(kinds[i], kinds[rng_.below(i + 1)]);
        for (int i = 0; i < 3; ++i) offers_[i] = {(Boon)kinds[i], kRunes[rng_.below(8)]};
    }

    // 100 for each foe beaten, and the HP left after the last.
    int score(int beaten) const { return beaten * 100 + (beaten == kFoeCount ? hp_ * 5 : 0); }

    void lose() {
        overTitle_ = "defeated";
        end(score(foe_), {"by the " + std::string(foe().name) + ", battle " + std::to_string(foe_ + 1) + " of " +
                              std::to_string(kFoeCount),
                          std::to_string(casts_) + " spells cast"});
    }

    std::string describe(const Offer& o) const {
        switch (o.boon) {
            case MaxHp: return "+10 max HP";
            case HealFull: return "heal to full HP";
            case RunePower: return std::string("+3 power on ") + btnLabel(o.rune) + " words";
            case BlockHeals: return "blocking heals 3 HP";
            case LongWords: return "+1 power per letter past 3";
            case SlowStrikes: return "foes strike 20% slower";
            case kBoonCount: break;
        }
        return "";
    }

    void take(const Offer& o) {
        switch (o.boon) {
            case MaxHp: maxHp_ += 10, hp_ += 10; break;
            case HealFull: hp_ = maxHp_; break;
            case RunePower: runeBonus_[runeIndex(o.rune)] += 3; break;
            case BlockHeals: blockHeal_ += 3; break;
            case LongWords: longBonus_ += 1; break;
            case SlowStrikes: slow_ *= 1.2f; break;
            case kBoonCount: break;
        }
    }

    static void bar(GameView& v, float x, float y, float w, float h, float f, GameView::Item::Role r) {
        v.items.push_back(GameView::box(x, y, w, h, GameView::Item::Raised));
        v.items.push_back(GameView::box(x, y, w * std::clamp(f, 0.0f, 1.0f), h, r));
    }

    void drawSprite(GameView& v, float sx, float sy, bool hit) const {
        using I = GameView::Item;
        const float px = 0.016f, py = 0.028f;
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c) {
                const char k = foe().sprite[r][c];
                if (k == '.') continue;
                I::Role role = k == '+' ? I::Warn : foeHp_ > 0 ? I::Accent : I::Muted;
                if (hit) role = I::Bad;
                v.items.push_back(GameView::box(sx + c * px, sy + r * py, px * 0.9f, py * 0.9f, role));
            }
    }

    void drawYou(GameView& v) const {
        using I = GameView::Item;
        const bool hurt = hurtAt_ && clock() + 1 - hurtAt_ < 400;
        v.items.push_back(GameView::text(0.29f, 0.92f, "you", 20, hurt ? I::Bad : I::Muted, true, 1));
        bar(v, 0.31f, 0.905f, 0.38f, 0.03f, hp_ / (float)maxHp_, hurt || hp_ <= foe().damage ? I::Bad : I::Good);
        v.items.push_back(GameView::text(0.71f, 0.92f, std::to_string(hp_) + " / " + std::to_string(maxHp_), 20,
                                         I::Muted, false, -1));
    }

    void draw(GameView& v) const override {
        using I = GameView::Item;
        v.score = "battle " + std::to_string(foe_ + 1) + " of " + std::to_string(kFoeCount);
        v.info = std::to_string(casts_) + (casts_ == 1 ? " spell" : " spells");
        if (speedIndex() != speeds::kNormal) v.info = std::string(speeds::name(speedIndex())) + "  \xC2\xB7  " + v.info;
        if (over()) v.overTitle = overTitle_;
        const bool ready = clock() - phaseAt_ >= kGuardMs;

        if (phase_ == Intro) {
            drawSprite(v, 0.5f - 0.064f, 0.04f, false);
            v.items.push_back(GameView::text(0.5f, 0.33f, foe().name, 40, I::Normal, true));
            v.items.push_back(GameView::text(0.5f, 0.41f,
                                             std::to_string(foe().hp) + " HP  \xC2\xB7  strikes for " +
                                                 std::to_string(foe().damage),
                                             20, I::Muted));
            for (int i = 0; i < 3; ++i)
                v.items.push_back(GameView::text(0.5f, 0.53f + i * 0.075f, foe().intro[i], 24, I::Normal));
            if (ready) {
                v.items.push_back(GameView::button(0.44f, 0.8f, confirmBtn(), 30));
                v.items.push_back(GameView::text(0.47f, 0.8f, "fight", 24, I::Accent, true, -1));
            }
            drawYou(v);
            return;
        }
        if (phase_ == Pick) {
            v.items.push_back(GameView::text(0.5f, 0.06f, std::string(foe().name) + " is beaten", 36, I::Good, true));
            v.items.push_back(GameView::text(0.5f, 0.15f,
                                             "+" + std::to_string(kHealAfterWin) + " HP. Pick an upgrade:", 22,
                                             I::Muted));
            for (int i = 0; i < 3; ++i) {
                const float y = 0.25f + i * 0.17f;
                const bool sel = i == pickSel_;
                v.items.push_back(GameView::box(0.22f, y, 0.56f, 0.13f, sel ? I::Raised : I::Surface));
                if (sel) v.items.push_back(GameView::box(0.22f, y, 0.008f, 0.13f, I::Accent));
                if (offers_[i].boon == RunePower)
                    v.items.push_back(GameView::button(0.71f, y + 0.065f, offers_[i].rune, 30));
                v.items.push_back(
                    GameView::text(0.26f, y + 0.065f, describe(offers_[i]), 26, sel ? I::Normal : I::Muted, sel, -1));
            }
            if (ready) {
                v.items.push_back(GameView::button(0.36f, 0.8f, DUp, 26));
                v.items.push_back(GameView::button(0.39f, 0.8f, DDown, 26));
                v.items.push_back(GameView::text(0.415f, 0.8f, "choose", 20, I::Muted, false, -1));
                v.items.push_back(GameView::button(0.53f, 0.8f, confirmBtn(), 26));
                v.items.push_back(GameView::text(0.555f, 0.8f, "take it", 20, I::Muted, false, -1));
            }
            drawYou(v);
            return;
        }

        // The foe: a sprite of boxes that shakes when hit, its name and HP.
        const uint32_t since = hitAt_ ? clock() + 1 - hitAt_ : 9999;
        const float shake = since < 300 ? ((since / 40) % 2 ? 0.008f : -0.008f) : 0;
        drawSprite(v, 0.08f + shake, 0.03f, since < 150);
        const float nx = 0.28f;
        v.items.push_back(GameView::text(nx, 0.05f, foe().name, 32, I::Normal, true, -1));
        bar(v, nx, 0.11f, 0.42f, 0.03f, foeHp_ / (float)foe().hp, I::Bad);
        v.items.push_back(GameView::text(nx + 0.44f, 0.125f,
                                         std::to_string(foeHp_) + " / " + std::to_string(foe().hp), 20, I::Muted,
                                         false, -1));

        // The rune chart, for the foes with a weak spot: each button with
        // what's known of it, and the upgrades' extra power.
        if (foe().weak) {
            for (int i = 0; i < 8; ++i) {
                const float x = nx + 0.02f + i * 0.058f;
                const Btn b = kRunes[i];
                v.items.push_back(GameView::button(x, 0.22f, b, 34));
                std::string mark = "?";
                I::Role role = I::Muted;
                if (tried_ & b) {
                    const bool ward = foe().ward && b == ward_;
                    mark = b == weak_ ? "x2" : ward ? "ward" : "-";
                    role = b == weak_ ? I::Good : ward ? I::Bad : I::Muted;
                }
                v.items.push_back(GameView::text(x, 0.29f, mark, 18, role, true));
            }
        }

        // The coming strike: its bar, and for the foes that can be blocked its rune.
        const float f = (clock() - strikeFrom_) / (float)interval();
        if (foe().counter) {
            v.items.push_back(GameView::text(0.5f, 0.4f, "next strike", 20, I::Muted, false, 1));
            v.items.push_back(GameView::button(0.54f, 0.4f, strikeRune_, 30));
            v.items.push_back(GameView::text(0.58f, 0.4f, std::to_string(foe().damage) + " damage", 20, I::Muted,
                                             false, -1));
        } else {
            v.items.push_back(GameView::text(0.5f, 0.4f, "strikes for " + std::to_string(foe().damage) + " when this fills",
                                             20, I::Muted));
        }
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
            v.items.push_back(GameView::text(0.5f, 0.69f, std::string("type a word, ") + btnLabel(R) + " casts it",
                                             30, I::Muted));
        } else {
            std::string shown = entry_ + (tap_.hasPending() ? tap_.pendingText() : "");
            v.items.push_back(GameView::text(0.5f, 0.69f, shown, 56, I::Normal, true));
        }
        if (!entry_.empty()) {
            const Btn rune = games::spellRune(MultiTap::letters(), entry_);
            const bool known = book_.count(entry_) && entry_.size() >= (size_t)kMinLen;
            v.items.push_back(GameView::button(0.42f, 0.8f, rune, 28));
            std::string s = "power " + std::to_string(power(entry_));
            if (!known) s += "  \xC2\xB7  not a word yet";
            v.items.push_back(GameView::text(0.45f, 0.8f, s, 20, known ? I::Muted : I::Warn, false, -1));
        }
        drawYou(v);
    }

    std::string rules() const override {
        return std::string("A run of six battles where the spells are words. Type a word and cast it with R (or ") +
               btnLabel(ZR) + " + " + btnLabel(confirmBtn()) +
               "): any English word of three letters or more. The presses its letters take, plus its length "
               "past three, are its power. Each foe strikes when its bar fills. The first four foes each bring "
               "a new rule, explained before the fight: a weak spot (words starting on one button do double "
               "damage), a ward (words starting on another do nothing), and blocking (a word starting on the "
               "button of the coming strike blocks it). The same word cast again does half the damage. After "
               "each win you heal 10 HP and pick an upgrade. 100 points for each foe beaten.";
    }

private:
    std::unordered_set<std::string> book_;  // the spells
    std::map<std::string, int> echoes_;     // how often each was cast this battle
    std::string entry_, log_, overTitle_;
    GameView::Item::Role logRole_ = GameView::Item::Normal;
    Phase phase_ = Intro;
    int foe_ = 0, pickSel_ = 0;
    Offer offers_[3] = {};
    Btn weak_ = South, ward_ = North, strikeRune_ = South;
    uint32_t tried_ = 0;
    int hp_ = kHp, maxHp_ = kHp, foeHp_ = 0, casts_ = 0;
    int runeBonus_[8] = {}, blockHeal_ = 0, longBonus_ = 0;
    float slow_ = 1;
    uint32_t phaseAt_ = 0, strikeFrom_ = 0, logAt_ = 0, hitAt_ = 0, hurtAt_ = 0;
};

}  // namespace

std::unique_ptr<App> makeSpellbook(const std::string& dataDir) { return std::make_unique<Spellbook>(dataDir); }
