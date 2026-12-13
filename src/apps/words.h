#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../fall.h"
#include "../multitap.h"
#include "letterset.h"

// Falling words, a game (launcher → games): words drift down the screen and
// are typed before they land (see fall.h), made of the letters chosen in
// the menu (letterset.h, shared with the other games). fall.ini keeps the
// best score for each speed (a menu setting: how fast words fall) and the speed.
class WordsApp : public App {
public:
    WordsApp(std::string dataDir, const std::string& wordsPath);

    std::string title() const override;
    std::string heading() const override { return "falling words"; }
    bool game() const override { return true; }
    void onEnter() override;
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    void start(uint32_t ms);
    std::vector<std::string> menuItems() const;
    void load();
    void save() const;

    std::string dataDir_, path_;
    std::vector<std::string> words_;
    fall::Game game_;
    bool started_ = false;
    // Speeds: slow, normal, fast, very fast.
    static constexpr int kSpeeds = 4;  // speeds::kCount
    int speed_ = 1;
    bool speedChanged_ = false;  // in the menu: a new game when it closes
    int bests_[kSpeeds] = {};
    int bestBefore_ = 0;
    MultiTap tap_;
    uint32_t held_ = 0, now_ = 0;
    bool menu_ = false;
    LetterMenu letterMenu_;
    int menuSel_ = 0;
};
