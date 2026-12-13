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
    letterset::load(dataDir);
    std::ifstream in(wordsPath);
    for (std::string w; std::getline(in, w);) {
        while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
        if (!w.empty()) words_.push_back(w);
    }
    if (words_.empty()) SDL_Log("tutor: no words in %s, using letter drills", wordsPath.c_str());
    loadProgress();
}

std::string TutorApp::title() const {
    if (practice_) return "Tutor - practice";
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
        if (std::strncmp(line, "practice=on", 11) == 0) practice_ = true;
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
        std::fprintf(f, "plan=%d\nabc=%d\nnrst=%d\nhints=%s\npractice=%s\n", tutor::kPlan, current_[0] + 1,
                     current_[1] + 1, hints_ ? "on" : "off", practice_ ? "on" : "off");
        std::fclose(f);
    }
}

void TutorApp::syncLayout(uint32_t ms) {
    if (haveLayout_ && layout_ == MultiTap::letterLayout()) return;
    haveLayout_ = true;
    layout_ = MultiTap::letterLayout();
    lessons_ = tutor::lessons(MultiTap::letters());
    lesson_ = std::clamp(current(), 0, (int)lessons_.size() - 1);
    restart(ms);
}

void TutorApp::restart(uint32_t ms) {
    if (practice_) startPractice(ms);
    else startLesson(lesson_, ms);
}

void TutorApp::startPractice(uint32_t ms) {
    if (!practice_) {
        practice_ = true;
        saveProgress();
    }
    tap_ = MultiTap{};
    const tutor::Lesson custom{letterset::letters(), ""};
    session_.start(tutor::makeText(custom, words_, ms * 2654435761u + 99), MultiTap::letters(), ms);
    screen_ = Screen::Typing;
    hint_ = false;
}

void TutorApp::startLesson(int index, uint32_t ms) {
    lesson_ = std::clamp(index, 0, (int)lessons_.size() - 1);
    if (current() != lesson_ || practice_) {
        current() = lesson_;
        practice_ = false;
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
    if (practice_) {  // A: more of it
        if (pad.hit(confirmBtn())) startPractice(pad.ms);
        return;
    }
    // A suggests the next lesson after a pass and another try otherwise; B
    // is the other choice. The last lesson can only be tried again.
    const bool hasNext = lesson_ + 1 < (int)lessons_.size();
    const bool aNext = result_.passed && hasNext;
    if (pad.hit(confirmBtn())) startLesson(aNext ? lesson_ + 1 : lesson_, pad.ms);
    else if (pad.hit(backBtn())) startLesson(!aNext && hasNext ? lesson_ + 1 : lesson_, pad.ms);
}

// The tutor menu: "lessons", which opens the list of lessons, and the
// hints setting, which A (or left/right) switches in place. B in the lessons goes back to the tutor menu; + closes either.
void TutorApp::updateMenu(const Gamepad& pad, Shell& shell) {
    if (letterMenu_.active()) {  // practice: when it closes, practise them
        letterMenu_.update(pad);
        if (!letterMenu_.active()) startPractice(pad.ms);
        return;
    }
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
    } else if (menuSel_ == 1 && (pad.hit(confirmBtn()) || pad.hit(DRight))) {
        letterMenu_.open();
    } else if (menuSel_ == 2 && (pad.hit(confirmBtn()) || pad.hit(DLeft) || pad.hit(DRight))) {
        hints_ = !hints_;
        hint_ = false;
        saveProgress();
    } else if (menuSel_ == 3 && pad.hit(confirmBtn())) {
        screen_ = beforeMenu_;
        shell.showHelp();
    }
}

void TutorApp::render(Gfx& g, Rect area) {
    if (lessons_.empty()) return;
    TutorView v;
    v.layout = layoutId(layout_);
    v.lesson = lesson_ + 1;
    v.lessons = (int)lessons_.size();
    v.fresh = lessons_[lesson_].fresh;
    if (practice_) v.practice = letterset::name();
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
    if (lesson_ + 1 < (int)lessons_.size() && !practice_) v.nextFresh = lessons_[lesson_ + 1].fresh;
    v.lastLesson = lesson_ + 1 == (int)lessons_.size() || practice_;
    static const std::vector<std::string> kNoLines{""};
    v.input.lines = &kNoLines;
    v.input.tap = &tap_;
    v.input.held = held_;

    Skin& skin = skins::current();
    skin.tutor(g, area, v);
    if (screen_ != Screen::Menu) return;
    if (letterMenu_.active()) {
        skin.menu(g, "practice " + letterMenu_.title(), letterMenu_.items(), letterMenu_.selected());
        return;
    }
    std::vector<std::string> items;
    if (lessonsMenu_) {
        for (int i = 0; i < (int)lessons_.size(); ++i)
            items.push_back("lesson " + std::to_string(i + 1) + "  +" + lessons_[i].fresh);
        skin.menu(g, std::string("tutor \xC2\xB7 lessons \xC2\xB7 ") + layoutId(layout_) + " letters", items, menuSel_);
        return;
    }
    items.push_back(practice_ ? "lessons" : "lessons: " + std::to_string(lesson_ + 1) + " of " + std::to_string(lessons_.size()));
    items.push_back(practice_ ? "practice: " + letterset::name() : std::string("practice: choose the letters"));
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
             {{}, {}, "practice in the menu types text of the letters you choose instead: each letter button "
                      "on or off, and how many letters of each, from the first (the same choice as the games')."},
             {{}, {confirmBtn()}, "on the results of practice: more of it"},
             {{}, {Plus}, "menu: lessons, practice, hints, help"},
         }},
        help::typing(),
    };
}
