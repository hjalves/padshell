#include "radio.h"

#include <fstream>
#include <sstream>

#include "../pad.h"
#include "../platform.h"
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
const char* kRtp = "RTP \xC2\xB7 Portugal's public radio \xC2\xB7 rtp.pt";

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

// The list stations.ini starts with.
std::vector<radio::Station> builtIn() {
    return {
        {"Groove Salad", "A nicely chilled plate of ambient/downtempo beats and grooves.", kSoma, soma("groovesalad")},
        {"Drone Zone", "Served best chilled, safe with most medications. Atmospheric textures with minimal beats.",
         kSoma, soma("dronezone")},
        {"Christmas Lounge", "Chilled holiday grooves and classic winter lounge tracks. (Kid and Parent safe!)", kSoma,
         soma("christmas")},
        // Its two channels, Classica+ and Auditorium, at 128 kbps MP3 from three servers each.
        {"Venice Classic Radio", "Classical music, broadcast from Venice: the Classica+ channel.",
         "Venice Classic Radio Italia \xC2\xB7 veniceclassicradio.eu",
         {"http://vcr2gra.ondastreaming.eu/stream1", "http://5.196.98.235/stream1",
          "http://116.202.241.212:8020/stream"}},
        {"Venice Classic Radio Auditorium", "Classical music, broadcast from Venice: the Auditorium channel.",
         "Venice Classic Radio Italia \xC2\xB7 veniceclassicradio.eu",
         {"http://vcr1gra.ondastreaming.eu/stream1", "http://5.135.173.165/stream1",
          "http://116.202.241.212:8010/stream"}},
        {"Lofi 24/7", "Lo-fi hip-hop beats to relax and study to, around the clock.", "Lofi 24/7 \xC2\xB7 lofi247.com",
         {"http://usa9.fastcast4u.com/proxy/jamz?mp=/1"}},
        {"Rainwave Game", "Original video game music, straight from the games. A broad selection of classic and modern game soundtracks.",
         "Rainwave \xC2\xB7 rainwave.cc",
         {"http://gamestream.rainwave.cc:8000/game.mp3", "http://allrelays.rainwave.cc/game.mp3"}},
        {"Rainwave OC ReMix", "Video game music remixes from OverClocked ReMix.", "Rainwave \xC2\xB7 rainwave.cc",
         {"http://ocrstream.rainwave.cc:8000/ocremix.mp3", "http://allrelays.rainwave.cc/ocremix.mp3"}},
        {"Rainwave Covers", "Video game music covers, arrangements and cover bands.", "Rainwave \xC2\xB7 rainwave.cc",
         {"http://coverstream.rainwave.cc:8000/covers.mp3", "http://allrelays.rainwave.cc/covers.mp3"}},
        {"Rainwave Chiptunes", "Chiptune music from video games and retro consoles.", "Rainwave \xC2\xB7 rainwave.cc",
         {"http://chipstream.rainwave.cc:8000/chiptune.mp3", "http://allrelays.rainwave.cc/chiptune.mp3"}},
        {"Rainwave All", "Everything from Rainwave: original game music, remixes and covers.", "Rainwave \xC2\xB7 rainwave.cc",
         {"http://allstream.rainwave.cc:8000/all.mp3", "http://allrelays.rainwave.cc/all.mp3"}},
        {"Rainwave Chill", "Chillout and ambient music from video game soundtracks.", "Rainwave \xC2\xB7 rainwave.cc",
         {"http://allrelays.rainwave.cc/chill.mp3"}},
        {"NoLife Radio", "Video game music from classic and modern games.", "NoLife Radio \xC2\xB7 nolife-radio.com",
         {"http://listen.nolife-radio.com/stream"}},
        // RTP, Portugal's public broadcaster, at 128 kbps MP3.
        {"Antena 1", "Portuguese music, news and sport, from RTP.", kRtp, {"http://radiocast.rtp.pt/antena180a.mp3"}},
        {"Antena 3", "Pop, rock and new Portuguese music, from RTP.", kRtp, {"http://radiocast.rtp.pt/antena380a.mp3"}},
    };
}
}  // namespace

RadioApp::RadioApp(const std::string& dataDir) : path_(dataDir + "stations.ini") { load(); }

void RadioApp::load() {
    std::ifstream in(path_, std::ios::binary);
    if (in) {
        std::stringstream ss;
        ss << in.rdbuf();
        stations_ = radio::parseStations(ss.str());
    } else {
        stations_.clear();
        if (std::ofstream out(path_, std::ios::binary); out) out << radio::formatStations(builtIn());
    }
    if (stations_.empty()) stations_ = builtIn();
    if (sel_ >= (int)stations_.size()) sel_ = 0;
}

void RadioApp::stop() {
    player_.stop();
    playing_ = -1;
    lastTitle_.clear();
}

std::string RadioApp::title() const {
    return playing_ >= 0 ? "radio \xC2\xB7 " + stations_[playing_].name : "radio";
}

void RadioApp::play(int index) {
    player_.play(stations_[index].urls, platform::assetPath("certs/cacert.pem"));
    playing_ = index;
}

std::vector<std::string> RadioApp::menuItems() const {
    if (playing_ >= 0) return {"stop", "reload stations", "help"};
    return {"reload stations", "help"};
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
        } else if (items[menuSel_] == "reload stations") {
            stop();
            load();
        } else {
            stop();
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
            stop();
        } else {
            play(sel_);
        }
    }
    if (pad.hit(backBtn()) && playing_ >= 0) stop();
}

void RadioApp::render(Gfx& g, Rect area) {
    RadioView v;
    for (const radio::Station& s : stations_) v.stations.push_back({s.name, s.description});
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

// Every new song gets a toast, wherever you are, cut short so it fits beside
// the top bar's tags.
void RadioApp::tick(Shell& shell) {
    if (playing_ < 0) return;
    const std::string now = cleanTitle(player_.status().title);
    if (now.empty() || now == lastTitle_) return;
    lastTitle_ = now;
    std::string text = "now playing \xC2\xB7 " + now;
    constexpr size_t kMaxChars = 48;
    size_t chars = 0, cut = 0;  // in characters, not UTF-8 bytes
    for (size_t i = 0; i < text.size(); ++i)
        if (((unsigned char)text[i] & 0xC0) != 0x80 && ++chars == kMaxChars) cut = i;
    if (chars > kMaxChars) text = text.substr(0, cut) + "\xE2\x80\xA6";
    shell.toast(text, 6000);
}

Help RadioApp::help() const {
    return {{"Radio",
             {
                 {{}, {}, "Internet radio stations, streamed while you use the other apps."},
                 {{}, {DUp, DDown}, "choose a station"},
                 {{}, {confirmBtn()}, "play it (again: stop)"},
                 {{}, {backBtn()}, "stop"},
                 {{}, {Plus}, "menu: stop, reload stations, help"},
             }}};
}

Glance RadioApp::glance() const {
    Glance g;
    if (playing_ < 0) return g;
    g.active = true;
    const std::string now = cleanTitle(player_.status().title);
    g.info = now.empty() ? stations_[playing_].name : now + "\n" + stations_[playing_].name;
    return g;
}
