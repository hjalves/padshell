#include "tutor.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "../shell.h"
#include "../skin.h"

namespace {
// Buttons that type in letters mode: each press counts towards the presses
// per letter (ZR taps commit the pending character early).
constexpr uint32_t kTypingButtons = South | East | West | North | DDown | DLeft | DUp | DRight | R | ZR;
// Ignore input this long after the results appear, so a last press while
// typing doesn't skip them.
constexpr uint32_t kResultsGuardMs = 600;

const char* layoutId(MultiTap::LetterLayout l) { return l == MultiTap::LetterLayout::Nrst ? "nrst" : "abc"; }

}  // namespace

TutorApp::TutorApp(std::string dataDir, const std::string& wordsPath) : progressPath_(dataDir + "tutor.ini") {
    std::ifstream in(wordsPath);
    for (std::string w; std::getline(in, w);) {
        while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
        if (!w.empty()) words_.push_back(w);
    }
    if (words_.empty()) SDL_Log("tutor: no words in %s, using letter drills", wordsPath.c_str());
    loadProgress();
}

std::string TutorApp::title() const {
    return "Tutor - lesson " + std::to_string(lesson_ + 1) + " of " + std::to_string(lessons_.size()) + " (" +
           layoutId(layout_) + ")";
}

int& TutorApp::current() { return current_[layout_ == MultiTap::LetterLayout::Nrst ? 1 : 0]; }

void TutorApp::loadProgress() {
    FILE* f = std::fopen(progressPath_.c_str(), "r");
    if (!f) return;
    char line[64];
    int plan = 1;
    while (std::fgets(line, sizeof line, f)) {
        int n = 0;
        // 1-based lesson numbers in the file.
        if (std::sscanf(line, "abc=%d", &n) == 1 && n >= 1) current_[0] = n - 1;
        // nrst was called fast before 0.0.6.
        if ((std::sscanf(line, "nrst=%d", &n) == 1 || std::sscanf(line, "fast=%d", &n) == 1) && n >= 1)
            current_[1] = n - 1;
        if (std::sscanf(line, "plan=%d", &n) == 1) plan = n;
        if (std::strncmp(line, "hints=off", 9) == 0) hints_ = false;
        if (std::sscanf(line, "fall_best=%d", &n) == 1 && n > 0) fallBest_ = n;
    }
    std::fclose(f);
    if (plan < tutor::kPlan) {
        // Saved against an older lesson plan: move to the first lesson that
        // has the same letters. The first lesson stays the first (plan 1 had
        // no face-button start; it's where to begin either way).
        for (int i = 0; i < 2; ++i) {
            if (current_[i] == 0) continue;
            const auto& groups = MultiTap::letters(i ? MultiTap::LetterLayout::Nrst : MultiTap::LetterLayout::Abc);
            current_[i] = tutor::sameProgress(tutor::lessons(groups, plan), current_[i], tutor::lessons(groups));
        }
        saveProgress();
    }
}

void TutorApp::saveProgress() const {
    if (FILE* f = std::fopen(progressPath_.c_str(), "w")) {
        std::fprintf(f, "plan=%d\nabc=%d\nnrst=%d\nhints=%s\nfall_best=%d\n", tutor::kPlan, current_[0] + 1,
                     current_[1] + 1, hints_ ? "on" : "off", fallBest_);
        std::fclose(f);
    }
}

void TutorApp::syncLayout(uint32_t ms) {
    if (haveLayout_ && layout_ == MultiTap::letterLayout()) return;
    haveLayout_ = true;
    layout_ = MultiTap::letterLayout();
    lessons_ = tutor::lessons(MultiTap::letters());
    startLesson(current(), ms);
}

void TutorApp::startLesson(int index, uint32_t ms) {
    lesson_ = std::clamp(index, 0, (int)lessons_.size() - 1);
    if (current() != lesson_) {
        current() = lesson_;
        saveProgress();
    }
    tap_ = MultiTap{};
    session_.start(tutor::makeText(lessons_[lesson_], words_, ms * 2654435761u + lesson_), MultiTap::letters(), ms);
    screen_ = Screen::Typing;
    hint_ = false;
}

void TutorApp::update(const Gamepad& pad, Shell& shell) {
    now_ = pad.ms;
    held_ = pad.held;
    syncLayout(pad.ms);
    if (screen_ == Screen::Menu) {
        updateMenu(pad, shell);
        return;
    }
    if (pad.hit(Plus)) {
        beforeMenu_ = screen_;
        screen_ = Screen::Menu;
        lessonsMenu_ = false;
        menuSel_ = 0;
        tap_ = MultiTap{};
        return;
    }
    if (screen_ == Screen::Results) updateResults(pad);
    else if (screen_ == Screen::Fall) updateFall(pad);
    else updateTyping(pad);
}

void TutorApp::updateTyping(const Gamepad& pad) {
    for (uint32_t bit = 1; bit; bit <<= 1)
        if (pad.pressed & kTypingButtons & bit) session_.press(pad.ms);
    std::vector<TextEvent> ev;
    tap_.update(pad, ev);
    for (const TextEvent& e : ev)
        if (e.kind == TextEvent::Insert) session_.type(e.text, pad.ms);

    hint_ = hints_ && session_.hintDue(pad.ms);
    if (hint_) session_.hintShown();

    if (!session_.done()) return;
    result_ = session_.result();
    screen_ = Screen::Results;
    resultsAt_ = pad.ms;
}

void TutorApp::updateResults(const Gamepad& pad) {
    if (pad.ms - resultsAt_ < kResultsGuardMs) return;
    // A suggests the next lesson after a pass and another try otherwise; B
    // is the other choice. The last lesson can only be tried again.
    const bool hasNext = lesson_ + 1 < (int)lessons_.size();
    const bool aNext = result_.passed && hasNext;
    if (pad.hit(confirmBtn())) startLesson(aNext ? lesson_ + 1 : lesson_, pad.ms);
    else if (pad.hit(backBtn())) startLesson(!aNext && hasNext ? lesson_ + 1 : lesson_, pad.ms);
}

// The tutor menu: "lessons", which opens the list of lessons, "falling
// words", the game, and the hints setting, which A (or left/right) switches
// in place. B in the lessons goes back to the tutor menu; + closes either.
void TutorApp::updateMenu(const Gamepad& pad, Shell& shell) {
    if (pad.hit(Plus) || (pad.hit(backBtn()) && !lessonsMenu_)) {
        screen_ = beforeMenu_;
        return;
    }
    if (lessonsMenu_ && pad.hit(backBtn())) {
        lessonsMenu_ = false;
        menuSel_ = 0;
        return;
    }
    const int n = lessonsMenu_ ? (int)lessons_.size() : 4;
    if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
    if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
    if (lessonsMenu_) {
        if (pad.hit(confirmBtn())) startLesson(menuSel_, pad.ms);
        return;
    }
    if (menuSel_ == 0 && (pad.hit(confirmBtn()) || pad.hit(DRight))) {
        lessonsMenu_ = true;
        menuSel_ = lesson_;
    } else if (menuSel_ == 1 && pad.hit(confirmBtn())) {
        startFall(pad.ms);
    } else if (menuSel_ == 2 && (pad.hit(confirmBtn()) || pad.hit(DLeft) || pad.hit(DRight))) {
        hints_ = !hints_;
        hint_ = false;
        saveProgress();
    } else if (menuSel_ == 3 && pad.hit(confirmBtn())) {
        screen_ = beforeMenu_;
        shell.showHelp();
    }
}

// Falling words with the letters of the lesson in use: what's been learned.
void TutorApp::startFall(uint32_t ms) {
    fallLetters_ = lessons_[lesson_].letters;
    fall_.start(words_, fallLetters_, ms * 2654435761u + 7, ms);
    fallBestBefore_ = fallBest_;
    tap_ = MultiTap{};
    screen_ = Screen::Fall;
}

void TutorApp::updateFall(const Gamepad& pad) {
    if (fall_.over()) {
        // A guard after the end, so a last press doesn't skip the card.
        if (pad.ms - fall_.endedAt() < kResultsGuardMs + 200) return;
        if (pad.hit(confirmBtn())) startFall(pad.ms);
        else if (pad.hit(backBtn())) startLesson(lesson_, pad.ms);  // the lesson, afresh: its timing starts over
        return;
    }
    std::vector<TextEvent> ev;
    tap_.update(pad, ev);
    for (const TextEvent& e : ev)
        if (e.kind == TextEvent::Insert)
            for (char c : e.text) fall_.type((char)std::tolower((unsigned char)c), pad.ms);
    fall_.update(pad.ms);
    if (fall_.over() && fall_.score() > fallBest_) {
        fallBest_ = fall_.score();
        saveProgress();
    }
}

void TutorApp::render(Gfx& g, Rect area) {
    if (lessons_.empty()) return;
    TutorView v;
    v.layout = layoutId(layout_);
    v.lesson = lesson_ + 1;
    v.lessons = (int)lessons_.size();
    v.fresh = lessons_[lesson_].fresh;
    v.text = &session_.text();
    v.pos = session_.pos();
    if (session_.lastErrorMs()) {
        v.errorAge = now_ - session_.lastErrorMs();
        v.wrong = session_.lastWrong();
    }
    if (hint_ && screen_ == Screen::Typing) {
        v.hint = true;
        v.hintChar = session_.next();
        v.hintBtn = tutor::buttonFor(MultiTap::letters(), v.hintChar);
    }
    v.results = screen_ == Screen::Results || (screen_ == Screen::Menu && beforeMenu_ == Screen::Results);
    v.result = result_;
    if (lesson_ + 1 < (int)lessons_.size()) v.nextFresh = lessons_[lesson_ + 1].fresh;
    v.lastLesson = lesson_ + 1 == (int)lessons_.size();
    static const std::vector<std::string> kNoLines{""};
    v.input.lines = &kNoLines;
    v.input.tap = &tap_;
    v.input.held = held_;

    Skin& skin = skins::current();
    if (screen_ == Screen::Fall || (screen_ == Screen::Menu && beforeMenu_ == Screen::Fall)) {
        FallView fv;
        fv.game = &fall_;
        fv.now = now_;
        fv.best = fallBestBefore_;
        fv.letters = fallLetters_;
        fv.input = v.input;
        skin.fall(g, area, fv);
    } else {
        skin.tutor(g, area, v);
    }
    if (screen_ != Screen::Menu) return;
    std::vector<std::string> items;
    if (lessonsMenu_) {
        for (int i = 0; i < (int)lessons_.size(); ++i)
            items.push_back("lesson " + std::to_string(i + 1) + "  +" + lessons_[i].fresh);
        skin.menu(g, std::string("tutor \xC2\xB7 lessons \xC2\xB7 ") + layoutId(layout_) + " letters", items, menuSel_);
        return;
    }
    items.push_back("lessons: " + std::to_string(lesson_ + 1) + " of " + std::to_string(lessons_.size()));
    items.push_back(fallBest_ ? "falling words  (best " + std::to_string(fallBest_) + ")" : "falling words");
    items.push_back(std::string("hints: ") + (hints_ ? "on" : "off"));
    items.push_back("help");
    skin.menu(g, "tutor", items, menuSel_);
}

Help TutorApp::help() const {
    return {
        {"Lessons",
         {
             {{}, {}, "Type the text shown. Each lesson adds a few letters; pass it with 95% accuracy. After "
                      "a pause, a hint shows the button for the next letter (hints can be turned off in the menu)."},
             {{}, {confirmBtn()}, "on the results: the next lesson after a pass, or try again"},
             {{}, {backBtn()}, "on the results: the other choice"},
             {{}, {Plus}, "menu: lessons, falling words, hints, help"},
         }},
        {"Falling words",
         {
             {{}, {}, "Type the words before they reach the bottom, with the letters learned so far."},
             {{}, {confirmBtn()}, "when it's over: play again"},
             {{}, {backBtn()}, "when it's over: back to the lesson"},
         }},
        help::typing(),
    };
}
