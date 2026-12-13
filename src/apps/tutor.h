#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../multitap.h"
#include "../tutor.h"
#include "letterset.h"

// Typing tutor: lessons that introduce the letters of the current layout (abc or
// nrst, a setting) a few at a time, typed with the real multi-tap input. The
// next character's button lights up after a pause, unless hints are off; a
// lesson passes at 95% accuracy. Every lesson is open; tutor.ini remembers
// the lesson in use for each layout and the hints setting. Plus opens the
// tutor menu: the lessons (a submenu), practice (text of the letters chosen
// in the letters menu the games share, letterset.h) and the hints setting.
// It's under games in the launcher.
class TutorApp : public App {
public:
    TutorApp(std::string dataDir, const std::string& wordsPath);

    std::string title() const override;
    std::string heading() const override { return "tutor"; }
    bool game() const override { return true; }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;

private:
    enum class Screen { Typing, Results, Menu };

    void syncLayout(uint32_t ms);  // follow a change of the letters setting
    void startLesson(int index, uint32_t ms);
    void startPractice(uint32_t ms);  // text of the letters chosen
    void restart(uint32_t ms);        // the lesson in use, or practice
    void updateTyping(const Gamepad& pad);
    void updateResults(const Gamepad& pad);
    void updateMenu(const Gamepad& pad, Shell& shell);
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
    LetterMenu letterMenu_;     // the practice letters
    bool practice_ = false;     // practising the letters chosen, not a lesson (tutor.ini practice=)
    tutor::Session session_;
    tutor::Result result_;
    uint32_t resultsAt_ = 0;
    MultiTap tap_;
    uint32_t held_ = 0, now_ = 0;
    bool hint_ = false;
    bool hints_ = true;  // the setting: show hints after a pause (tutor.ini hints=)
};
