#include "words.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "../shell.h"
#include "../skin.h"
#include "game.h"
#include "speed.h"

namespace {
// Ignore input this long after the game ends, so a last press doesn't skip the card.
constexpr uint32_t kOverGuardMs = 800;
}  // namespace

WordsApp::WordsApp(std::string dataDir, const std::string& wordsPath)
    : dataDir_(std::move(dataDir)), path_(dataDir_ + "fall.ini") {
    std::ifstream in(wordsPath);
    for (std::string w; std::getline(in, w);) {
        while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
        if (!w.empty()) words_.push_back(w);
    }
    load();
    letterset::load(dataDir_);
}

std::string WordsApp::title() const { return "falling words"; }

void WordsApp::load() {
    // Before 0.0.6 the game was part of the tutor, and its best score in tutor.ini.
    for (const std::string& p : {path_, dataDir_ + "tutor.ini"}) {
        FILE* f = std::fopen(p.c_str(), "r");
        if (!f) continue;
        char line[64], key[16];
        int n = 0;
        while (std::fgets(line, sizeof line, f)) {
            // fall_best= is the normal speed's (as before speeds); fall_best_<speed>= the others'.
            if (std::sscanf(line, "fall_best=%d", &n) == 1 && n > bests_[1]) bests_[1] = n;
            if (std::sscanf(line, "fall_best_%15[a-z]=%d", key, &n) == 2)
                if (const int k = speeds::fromKey(key, -1); k >= 0) bests_[k] = n;
            if (p == path_ && std::sscanf(line, "speed=%15[a-z]", key) == 1)
                speed_ = speeds::fromKey(key);
        }
        std::fclose(f);
        if (p == path_) return;
        if (bests_[1] > 0) save();  // moved to fall.ini
    }
}

void WordsApp::save() const {
    if (FILE* f = std::fopen(path_.c_str(), "w")) {
        std::fprintf(f, "fall_best=%d\n", bests_[1]);
        for (int k = 0; k < kSpeeds; ++k)
            if (k != 1 && bests_[k] > 0) std::fprintf(f, "fall_best_%s=%d\n", speeds::key(k), bests_[k]);
        std::fprintf(f, "speed=%s\n", speeds::key(speed_));
        std::fclose(f);
    }
}

void WordsApp::start(uint32_t ms) {
    game_.start(words_, letterset::letters(), ms * 2654435761u + 7, ms, speeds::scale(speed_));
    bestBefore_ = bests_[speed_];
    tap_ = MultiTap{};
    started_ = true;
}

// A game starts on entering (the first time, or after one ended); one left
// half-way waits, since time away doesn't count (fall::Game::update).
void WordsApp::onEnter() {
    menu_ = false;
}

std::vector<std::string> WordsApp::menuItems() const {
    return {"new game", std::string("speed: ") + speeds::name(speed_), "letters: " + letterset::name(), "help"};
}

void WordsApp::update(const Gamepad& pad, Shell& shell) {
    now_ = pad.ms;
    held_ = pad.held;
    if (!started_) start(pad.ms);
    if (letterMenu_.active()) {
        if (letterMenu_.update(pad)) {  // changed: a new game with them
            menu_ = false;
            speedChanged_ = false;
            start(pad.ms);
        }
        return;
    }
    if (menu_) {
        const int n = (int)menuItems().size();
        if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
        if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
        if (pad.hit(Plus) || pad.hit(backBtn())) {
            menu_ = false;
            if (speedChanged_) start(pad.ms);  // a new game at the new speed
            speedChanged_ = false;
            return;
        }
        if (menuSel_ == 0 && pad.hit(confirmBtn())) {
            menu_ = false;
            speedChanged_ = false;
            start(pad.ms);
        } else if (menuSel_ == 1 && (pad.hit(confirmBtn()) || pad.hit(DRight) || pad.hit(DLeft))) {
            speed_ = (speed_ + (pad.hit(DLeft) ? kSpeeds - 1 : 1)) % kSpeeds;
            speedChanged_ = true;
            save();
        } else if (menuSel_ == 2 && pad.hit(confirmBtn())) {
            letterMenu_.open();
        } else if (menuSel_ == 3 && pad.hit(confirmBtn())) {
            menu_ = false;
            shell.showHelp();
        }
        return;
    }
    if (pad.hit(Plus)) {
        menu_ = true;
        menuSel_ = 0;
        tap_ = MultiTap{};
        return;
    }
    if (game_.over()) {
        if (pad.ms - game_.endedAt() < kOverGuardMs) return;
        if (pad.hit(confirmBtn())) start(pad.ms);
        else if (pad.hit(backBtn())) menu_ = true, menuSel_ = 0;
        return;
    }
    std::vector<TextEvent> ev;
    tap_.update(pad, ev);
    for (const TextEvent& e : ev)
        if (e.kind == TextEvent::Insert)
            for (char c : e.text) game_.type((char)std::tolower((unsigned char)c), pad.ms);
    game_.update(pad.ms);
    if (game_.over() && game_.score() > bests_[speed_]) {
        bests_[speed_] = game_.score();
        save();
    }
}

void WordsApp::render(Gfx& g, Rect area) {
    if (!started_) return;
    static const std::vector<std::string> kNoLines{""};
    FallView fv;
    fv.game = &game_;
    fv.now = now_;
    fv.best = bestBefore_;
    fv.letters = letterset::name();
    if (speed_ != 1) fv.letters = std::string(speeds::name(speed_)) + "  \xC2\xB7  " + fv.letters;
    fv.input.lines = &kNoLines;
    fv.input.tap = &tap_;
    fv.input.held = held_;
    Skin& skin = skins::current();
    skin.fall(g, area, fv);
    if (menu_ && letterMenu_.active()) skin.menu(g, letterMenu_.title(), letterMenu_.items(), letterMenu_.selected());
    else if (menu_) {
        const int best = bests_[speed_];
        skin.menu(g, best ? "falling words \xC2\xB7 best " + std::to_string(best) : "falling words", menuItems(), menuSel_);
    }
}

Help WordsApp::help() const {
    return {
        {"Falling words",
         {
             {{}, {}, "Type the words before they reach the bottom. Typing a word's first letter picks the lowest "
                      "word starting with it. A word that lands costs a life; after three the game is over. Every "
                      "eight words the level rises and words fall faster."},
             {{}, {}, "speed in the menu sets how fast words fall and how often they come: slow, normal, fast "
                      "or very fast. Each speed keeps its own best score."},
             {{}, {}, "It plays with the letters chosen in its menu (+, letters): which buttons, and how many "
                      "letters of each, from the first. The choice is shared by the games."},
             {{}, {confirmBtn()}, "when it's over: play again"},
             {{}, {backBtn()}, "when it's over: the menu"},
             {{}, {Plus}, "menu: new game, speed, letters, help"},
         }},
        help::typing(),
    };
}
