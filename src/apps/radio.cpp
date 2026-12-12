#include "radio.h"

#include "../pad.h"
#include "../shell.h"
#include "../skin.h"

namespace {
// SomaFM's 256 kbps MP3 streams, plain HTTP, from its four mirrors.
std::vector<std::string> soma(const std::string& id) {
    std::vector<std::string> urls;
    for (const char* host : {"ice2", "ice4", "ice5", "ice6"})
        urls.push_back(std::string("http://") + host + ".somafm.com/" + id + "-256-mp3");
    return urls;
}
const char* kSoma = "SomaFM \xC2\xB7 listener-supported, commercial-free radio \xC2\xB7 somafm.com";

// Some stations append a note or a code to every title, e.g.
// "{ info: example.com}" or "[2mlT]".
std::string cleanTitle(std::string t) {
    const size_t brace = t.rfind(" {");
    if (brace != std::string::npos && !t.empty() && t.back() == '}') t.erase(brace);
    const size_t bracket = t.rfind(" [");
    if (bracket != std::string::npos && t.size() - bracket <= 8 && t.back() == ']' &&
        t.find(' ', bracket + 1) == std::string::npos)
        t.erase(bracket);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}
}  // namespace

RadioApp::RadioApp()
    : stations_{
          {"Groove Salad", "A nicely chilled plate of ambient/downtempo beats and grooves.", kSoma, soma("groovesalad")},
          {"Drone Zone", "Served best chilled, safe with most medications. Atmospheric textures with minimal beats.",
           kSoma, soma("dronezone")},
          {"Christmas Lounge", "Chilled holiday grooves and classic winter lounge tracks. (Kid and Parent safe!)", kSoma,
           soma("christmas")},
          // Its main channel, Classica+, at 128 kbps MP3 from three servers.
          {"Venice Classic Radio", "Classical music, broadcast from Venice: the Classica+ channel.",
           "Venice Classic Radio Italia \xC2\xB7 veniceclassicradio.eu",
           {"http://vcr2gra.ondastreaming.eu/stream1", "http://5.196.98.235/stream1",
            "http://116.202.241.212:8020/stream"}},
          {"Lofi 24/7", "Lo-fi hip-hop beats to relax and study to, around the clock.", "Lofi 24/7 \xC2\xB7 lofi247.com",
           {"http://usa9.fastcast4u.com/proxy/jamz?mp=/1"}},
      } {}

std::string RadioApp::title() const {
    return playing_ >= 0 ? "radio \xC2\xB7 " + stations_[playing_].name : "radio";
}

void RadioApp::play(int index) {
    player_.play(stations_[index].urls);
    playing_ = index;
}

std::vector<std::string> RadioApp::menuItems() const {
    if (playing_ >= 0) return {"stop", "help"};
    return {"help"};
}

void RadioApp::update(const Gamepad& pad, Shell& shell) {
    if (menu_) {
        const auto items = menuItems();
        const int m = (int)items.size();
        if (pad.hit(Plus) || pad.hit(backBtn())) menu_ = false;
        if (pad.rep(DUp)) menuSel_ = (menuSel_ + m - 1) % m;
        if (pad.rep(DDown)) menuSel_ = (menuSel_ + 1) % m;
        if (!pad.hit(confirmBtn())) return;
        menu_ = false;
        if (items[menuSel_] == "help") {
            shell.showHelp();
        } else {
            player_.stop();
            playing_ = -1;
        }
        return;
    }
    if (pad.hit(Plus)) {
        menu_ = true;
        menuSel_ = 0;
        return;
    }
    const int n = (int)stations_.size();
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
    if (pad.hit(confirmBtn())) {
        if (sel_ == playing_) {
            player_.stop();
            playing_ = -1;
        } else {
            play(sel_);
        }
    }
    if (pad.hit(backBtn()) && playing_ >= 0) {
        player_.stop();
        playing_ = -1;
    }
}

void RadioApp::render(Gfx& g, Rect area) {
    RadioView v;
    for (const Station& s : stations_) v.stations.push_back({s.name, s.description});
    v.source = stations_[sel_].source;
    v.selected = sel_;
    v.playing = playing_;
    const radio::Status st = player_.status();
    switch (st.state) {
        case radio::State::Stopped: v.state = ""; break;
        case radio::State::Connecting: v.state = "connecting"; break;
        case radio::State::Buffering: v.state = "buffering"; break;
        case radio::State::Playing: v.state = "playing"; break;
        case radio::State::Retrying: v.state = "reconnecting: " + st.error; break;
    }
    v.nowPlaying = cleanTitle(st.title);
    v.live = st.state == radio::State::Playing;
    skins::current().radio(g, area, v);
    if (menu_) skins::current().menu(g, "radio", menuItems(), menuSel_);
}

Help RadioApp::help() const {
    return {{"Radio",
             {
                 {{}, {}, "Internet radio stations, streamed while you use the other apps."},
                 {{}, {DUp, DDown}, "choose a station"},
                 {{}, {confirmBtn()}, "play it (again: stop)"},
                 {{}, {backBtn()}, "stop"},
                 {{}, {Plus}, "menu: stop, help"},
             }}};
}
