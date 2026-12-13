#include "game.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

#include "../shell.h"

namespace {
// Ignore input this long after a game ends, so a last press doesn't skip the card.
constexpr uint32_t kOverGuardMs = 800;

std::vector<std::string>& wordList() {
    static std::vector<std::string> w;
    return w;
}

// games.ini: "<game>_best=N" for each game.
std::map<std::string, std::string> readIni(const std::string& path) {
    std::map<std::string, std::string> m;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const size_t eq = line.find('=');
        if (eq != std::string::npos) m[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return m;
}

void writeIni(const std::string& path, const std::map<std::string, std::string>& m) {
    if (FILE* f = std::fopen(path.c_str(), "w")) {
        for (const auto& [k, v] : m) std::fprintf(f, "%s=%s\n", k.c_str(), v.c_str());
        std::fclose(f);
    }
}
}  // namespace

GameApp::GameApp(std::string dataDir, std::string id, std::string heading)
    : dataDir_(std::move(dataDir)), id_(std::move(id)), heading_(std::move(heading)) {
    loadBest();
    letterset::load(dataDir_);
}

void GameApp::loadWords(const std::string& path) {
    std::ifstream in(path);
    for (std::string w; std::getline(in, w);) {
        while (!w.empty() && (w.back() == '\r' || w.back() == ' ')) w.pop_back();
        if (!w.empty()) wordList().push_back(w);
    }
}

const std::vector<std::string>& GameApp::words() { return wordList(); }

// A best score's key: "<game>_best" at normal speed (and for the games
// without speeds), "<game>_best_<speed>" at the others.
static std::string bestKey(const std::string& id, int speed) {
    return speed == speeds::kNormal ? id + "_best" : id + "_best_" + speeds::key(speed);
}

void GameApp::loadBest() {
    const auto m = readIni(dataDir_ + "games.ini");
    for (int k = 0; k < speeds::kCount; ++k)
        if (auto it = m.find(bestKey(id_, k)); it != m.end()) {
            best_[k] = std::atoi(it->second.c_str());
            hasBest_[k] = true;
        }
    if (auto it = m.find(id_ + "_speed"); it != m.end()) speed_ = speeds::fromKey(it->second.c_str());
}

void GameApp::saveSettings() const {
    auto m = readIni(dataDir_ + "games.ini");
    for (int k = 0; k < speeds::kCount; ++k)
        if (hasBest_[k]) m[bestKey(id_, k)] = std::to_string(best_[k]);
    if (hasSpeed()) m[id_ + "_speed"] = speeds::key(speed_);
    writeIni(dataDir_ + "games.ini", m);
}

std::string GameApp::letters() const {
    if (usesLetters()) return letterset::letters();
    std::string all;
    for (const auto& g : MultiTap::letters()) all += g.chars;
    std::sort(all.begin(), all.end());
    return all;
}

std::vector<TextEvent> GameApp::typed(const Gamepad& pad) {
    std::vector<TextEvent> ev;
    tap_.update(pad, ev);
    return ev;
}

void GameApp::start(uint32_t ms) {
    rng_ = games::Rng(ms * 2654435761u + 7);
    clock_ = 0;
    lastMs_ = ms;
    over_ = false;
    newBest_ = false;
    tap_ = MultiTap{};
    started_ = true;
    begin();
}

void GameApp::end(int score, std::vector<std::string> lines) {
    over_ = true;
    overAt_ = now_;
    int& best = best_[speed_];
    bool& has = hasBest_[speed_];
    const bool better = !has || (lowerIsBetter() ? score < best : score > best);
    std::string first = scoreText(score);
    if (better && (lowerIsBetter() || score > 0)) {
        if (has) first += "  \xC2\xB7  new best!";
        newBest_ = has;
        best = score;
        has = true;
        saveSettings();
    } else if (has) {
        first += "  \xC2\xB7  best " + scoreValue(best);
    }
    lines.insert(lines.begin(), first);
    overLines_ = std::move(lines);
}

std::vector<std::string> GameApp::menuItems() const {
    std::vector<std::string> items{"new game"};
    if (hasSpeed()) items.push_back(std::string("speed: ") + speeds::name(speed_));
    if (usesLetters()) items.push_back("letters: " + letterset::name());
    items.push_back("help");
    return items;
}

void GameApp::update(const Gamepad& pad, Shell& shell) {
    now_ = pad.ms;
    held_ = pad.held;
    if (!started_) start(pad.ms);
    if (letterMenu_.active()) {
        lastMs_ = pad.ms;
        if (letterMenu_.update(pad)) {  // changed: a new game with them
            menu_ = false;
            speedChanged_ = false;
            start(pad.ms);
        }
        return;
    }
    if (menu_) {
        lastMs_ = pad.ms;
        const auto items = menuItems();
        const int n = (int)items.size();
        if (pad.rep(DUp)) menuSel_ = (menuSel_ + n - 1) % n;
        if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % n;
        if (pad.hit(Plus) || pad.hit(backBtn())) {
            menu_ = false;
            if (speedChanged_) start(pad.ms);  // a new game at the new speed
            speedChanged_ = false;
            return;
        }
        const std::string& item = items[menuSel_];
        if (item == "new game" && pad.hit(confirmBtn())) {
            menu_ = false;
            speedChanged_ = false;
            start(pad.ms);
        } else if (item.rfind("speed", 0) == 0 && (pad.hit(confirmBtn()) || pad.hit(DRight) || pad.hit(DLeft))) {
            speed_ = (speed_ + (pad.hit(DLeft) ? speeds::kCount - 1 : 1)) % speeds::kCount;
            speedChanged_ = true;
            saveSettings();
        } else if (item.rfind("letters", 0) == 0 && pad.hit(confirmBtn())) {
            letterMenu_.open();
        } else if (item == "help" && pad.hit(confirmBtn())) {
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
    if (over_) {
        lastMs_ = pad.ms;
        if (pad.ms - overAt_ < kOverGuardMs) return;
        if (pad.hit(confirmBtn())) start(pad.ms);
        else if (pad.hit(backBtn())) menu_ = true, menuSel_ = 0;
        return;
    }
    // Time away (in the menu, another app) doesn't count.
    clock_ += std::min<uint32_t>(pad.ms - lastMs_, 100);
    lastMs_ = pad.ms;
    play(pad);
}

void GameApp::render(Gfx& g, Rect area) {
    if (!started_) return;
    static const std::vector<std::string> kNoLines{""};
    GameView v;
    v.title = heading_;
    v.input.lines = &kNoLines;
    v.input.tap = &tap_;
    v.input.held = held_;
    v.status = typing();
    draw(v);
    v.over = over_;
    v.hints = over_ && now_ - overAt_ >= kOverGuardMs;
    v.newBest = newBest_;
    v.overLines = overLines_;
    Skin& skin = skins::current();
    skin.game(g, area, v);
    if (menu_) {
        std::string t = heading_;
        if (hasBest_[speed_]) t += " \xC2\xB7 best " + scoreValue(best_[speed_]);
        if (letterMenu_.active()) skin.menu(g, letterMenu_.title(), letterMenu_.items(), letterMenu_.selected());
        else skin.menu(g, t, menuItems(), menuSel_);
    }
}

Help GameApp::help() const {
    std::string title = heading_;
    if (!title.empty()) title[0] = (char)std::toupper((unsigned char)title[0]);
    HelpSection s{title, {{{}, {}, rules()}}};
    if (hasSpeed())
        s.rows.push_back({{}, {}, "speed in the menu sets how fast it goes: slow, normal, fast or very fast. "
                                  "Each speed keeps its own best score."});
    if (usesLetters())
        s.rows.push_back({{}, {}, "It plays with the letters chosen in its menu (+, letters): which buttons, and "
                                  "how many letters of each, from the first. The choice is shared by the games."});
    for (HelpRow& r : controls()) s.rows.push_back(std::move(r));
    s.rows.push_back({{}, {confirmBtn()}, "when it's over: play again"});
    s.rows.push_back({{}, {backBtn()}, "when it's over: the menu"});
    s.rows.push_back({{}, {Plus}, std::string("menu: new game") + (hasSpeed() ? ", speed" : "") + (usesLetters() ? ", letters" : "") + ", help"});
    Help h{s};
    if (typing()) h.push_back(help::typing());
    return h;
}
