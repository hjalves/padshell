#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../app.h"
#include "../games.h"
#include "../multitap.h"
#include "../skin.h"
#include "letterset.h"
#include "speed.h"

// What the letter-layout games share (launcher → games): the + menu (new
// game, the letters for the games that use them, help), the best score of
// each in games.ini, the game-over card (A plays again, B the menu) and a
// clock that stops while the menu is open or the app is left.
class GameApp : public App {
public:
    GameApp(std::string dataDir, std::string id, std::string heading);
    // The word list, read once (romfs tutor/words.txt).
    static void loadWords(const std::string& path);

    std::string title() const override { return heading_; }
    std::string heading() const override { return heading_; }
    bool game() const override { return true; }
    void onEnter() override { menu_ = false; }
    void update(const Gamepad& pad, Shell& shell) final;
    void render(Gfx& g, Rect area) final;
    Help help() const override;

protected:
    // A new game; clock() starts again at 0.
    virtual void begin() = 0;
    // A frame of play (not called while the menu is open or the game is over).
    virtual void play(const Gamepad& pad) = 0;
    // The game as it's drawn: header, items, and the status line if it types.
    virtual void draw(GameView& v) const = 0;
    // The help: how it's played, then its own controls.
    virtual std::string rules() const = 0;
    virtual std::vector<HelpRow> controls() const { return {}; }
    // Whether it plays with the letters chosen in the menu (letterset.h).
    virtual bool usesLetters() const { return false; }
    // Whether it has the speed setting (speed.h): a menu item, kept per
    // game in games.ini (<game>_speed=), with a best score for each speed.
    virtual bool hasSpeed() const { return false; }
    float speed() const { return speeds::scale(speed_); }  // 1 for normal
    int speedIndex() const { return speed_; }
    // Whether it types with multi-tap (the status line and the typing help).
    virtual bool typing() const { return false; }
    // For the games scored in strokes or moves.
    virtual bool lowerIsBetter() const { return false; }
    virtual std::string scoreLabel() const { return "score"; }
    virtual std::string scoreValue(int score) const { return std::to_string(score); }
    std::string scoreText(int score) const { return scoreLabel() + " " + scoreValue(score); }

    // The game ended: `score` is kept if it's the best, `lines` go under it.
    void end(int score, std::vector<std::string> lines = {});
    bool over() const { return over_; }
    uint32_t clock() const { return clock_; }  // ms of play since begin()
    static const std::vector<std::string>& words();
    // The letters in play: those chosen, for the games that use them, else all.
    std::string letters() const;
    // Multi-tap's events this frame.
    std::vector<TextEvent> typed(const Gamepad& pad);

    std::string dataDir_;
    games::Rng rng_;
    MultiTap tap_;
    uint32_t held_ = 0;

private:
    void start(uint32_t ms);
    std::vector<std::string> menuItems() const;
    void loadBest();
    void saveSettings() const;

    std::string id_, heading_;
    bool started_ = false, over_ = false, menu_ = false, newBest_ = false;
    int menuSel_ = 0;
    LetterMenu letterMenu_;
    uint32_t clock_ = 0, lastMs_ = 0, now_ = 0, overAt_ = 0;
    int speed_ = speeds::kNormal;
    bool speedChanged_ = false;  // in the menu: a new game when it closes
    int best_[speeds::kCount] = {};
    bool hasBest_[speeds::kCount] = {};
    std::vector<std::string> overLines_;
};

// --- the games, one file each in src/apps/games/ -------------------------------

std::unique_ptr<App> makeCountdown(const std::string& dataDir);  // count down
std::unique_ptr<App> makeHidden(const std::string& dataDir);     // hidden word
std::unique_ptr<App> makeLanes(const std::string& dataDir);      // lanes
std::unique_ptr<App> makeSpellbook(const std::string& dataDir);  // spellbook
