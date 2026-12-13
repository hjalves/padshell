#include "letterset.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

#include "../games.h"
#include "../multitap.h"

namespace letterset {
namespace {

constexpr uint32_t kAll = South | East | West | North | DDown | DLeft | DUp | DRight;
uint32_t g_buttons = kAll;
int g_reach = 0;
std::string g_path;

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

}  // namespace

void load(const std::string& dataDir) {
    if (!g_path.empty()) return;
    g_path = dataDir + "games.ini";
    const auto m = readIni(g_path);
    if (auto it = m.find("keys"); it != m.end()) {
        const uint32_t k = (uint32_t)std::strtoul(it->second.c_str(), nullptr, 10) & kAll;
        if (k) g_buttons = k;
    }
    if (auto it = m.find("reach"); it != m.end()) g_reach = std::atoi(it->second.c_str());
    if (g_reach < 0 || g_reach > 3) g_reach = 0;
}

void save() {
    if (g_path.empty()) return;
    auto m = readIni(g_path);
    m["keys"] = std::to_string(g_buttons);
    m["reach"] = std::to_string(g_reach);
    m.erase("letters");
    if (FILE* f = std::fopen(g_path.c_str(), "w")) {
        for (const auto& [k, v] : m) std::fprintf(f, "%s=%s\n", k.c_str(), v.c_str());
        std::fclose(f);
    }
}

bool on(Btn b) { return g_buttons & b; }
void toggle(Btn b) {
    if ((g_buttons & kAll) == (uint32_t)b) return;
    g_buttons ^= b;
}
int reach() { return g_reach; }
void cycleReach(int step) { g_reach = (g_reach + step + 4) % 4; }
void reset() {
    g_buttons = kAll;
    g_reach = 0;
}

std::string letters() { return games::lettersOn(MultiTap::letters(), g_buttons, g_reach); }

std::string name() {
    if (g_buttons == kAll && g_reach == 0) return "all letters";
    std::string s;
    for (char c : letters()) s += std::string(s.empty() ? "" : " ") + c;
    return s;
}

}  // namespace letterset

namespace {
// The buttons in the order the letter layouts list them.
const Btn kOrder[8] = {South, West, North, East, DDown, DLeft, DUp, DRight};
constexpr int kReachItem = 8, kAllItem = 9, kItems = 10;
}  // namespace

void LetterMenu::open() {
    active_ = true;
    changed_ = false;
    sel_ = 0;
}

std::string LetterMenu::title() const { return "letters \xC2\xB7 " + letterset::name(); }

std::vector<std::string> LetterMenu::items() const {
    std::vector<std::string> v;
    for (Btn b : kOrder) {
        std::string chars;
        for (const auto& g : MultiTap::letters())
            if (g.button == b) chars = g.chars;
        if (letterset::reach() > 0 && (int)chars.size() > letterset::reach()) chars.resize(letterset::reach());
        v.push_back(std::string(letterset::on(b) ? "[x]  " : "[ ]  ") + btnLabel(b) + "  " + chars);
    }
    const int r = letterset::reach();
    v.push_back("letters per button: " + (r == 0 ? std::string("all") : r == 1 ? "1 (one press)" : "up to " + std::to_string(r)));
    v.push_back("all letters");
    return v;
}

bool LetterMenu::update(const Gamepad& pad) {
    if (pad.rep(DUp)) sel_ = (sel_ + kItems - 1) % kItems;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % kItems;
    if (pad.hit(backBtn()) || pad.hit(Plus)) {
        active_ = false;
        if (changed_) letterset::save();
        return changed_;
    }
    const bool a = pad.hit(confirmBtn());
    if (sel_ < 8 && a) {
        letterset::toggle(kOrder[sel_]);
        changed_ = true;
    } else if (sel_ == kReachItem && (a || pad.hit(DRight) || pad.hit(DLeft))) {
        letterset::cycleReach(pad.hit(DLeft) ? -1 : 1);
        changed_ = true;
    } else if (sel_ == kAllItem && a) {
        letterset::reset();
        changed_ = true;
    }
    return false;
}
