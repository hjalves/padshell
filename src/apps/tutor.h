#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../multitap.h"
#include "../fall.h"
#include "../tutor.h"

// Typing tutor: lessons that introduce the letters of the current layout (abc or
// nrst, a setting) a few at a time, typed with the real multi-tap input. The
// next character's button lights up after a pause, unless hints are off; a
// lesson passes at 95% accuracy. Every lesson is open; tutor.ini remembers
// the lesson in use for each layout and the hints setting. Plus opens the
// tutor menu: the lessons (a submenu), falling words (a game with the
// letters learned so far) and the hints setting.
class TutorApp : public App {
public:
    TutorApp(std::string dataDir, const std::string& wordsPath);

    std::string title() const override;
    std::string heading() const override { return "tutor"; }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    enum class Screen { Typing, Results, Menu, Fall };

    void syncLayout(uint32_t ms);  // follow a change of the letters setting
    void startLesson(int index, uint32_t ms);
    void updateTyping(const Gamepad& pad);
    void updateResults(const Gamepad& pad);
    void updateMenu(const Gamepad& pad, Shell& shell);
    void startFall(uint32_t ms);
    void updateFall(const Gamepad& pad);
    int& current();  // lesson in use in the current layout (0-based)
    void loadProgress();
    void saveProgress() const;

    std::string progressPath_;
    std::vector<std::string> words_;
    MultiTap::LetterLayout layout_ = MultiTap::LetterLayout::Abc;
    bool haveLayout_ = false;
    std::vector<tutor::Lesson> lessons_;
    int lesson_ = 0;
    int current_[2] = {0, 0};  // abc, nrst

    Screen screen_ = Screen::Typing, beforeMenu_ = Screen::Typing;
    int menuSel_ = 0;
    bool lessonsMenu_ = false;  // in the lessons submenu, not the tutor menu
    tutor::Session session_;
    tutor::Result result_;
    uint32_t resultsAt_ = 0;
    MultiTap tap_;
    uint32_t held_ = 0, now_ = 0;
    bool hint_ = false;
    bool hints_ = true;  // the setting: show hints after a pause (tutor.ini hints=)
    // Falling words: the game, the best score (tutor.ini fall_best=), and the
    // best before this game, for "new best!".
    fall::Game fall_;
    int fallBest_ = 0, fallBestBefore_ = 0;
    std::string fallLetters_;
};
