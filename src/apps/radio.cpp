#include "radio.h"

#include "../pad.h"
#include "../shell.h"
#include "../skin.h"

RadioApp::RadioApp()
    : stations_{
          {"groovesalad", "Groove Salad", "A nicely chilled plate of ambient/downtempo beats and grooves."},
          {"dronezone", "Drone Zone",
           "Served best chilled, safe with most medications. Atmospheric textures with minimal beats."},
          {"christmas", "Christmas Lounge",
           "Chilled holiday grooves and classic winter lounge tracks. (Kid and Parent safe!)"},
      } {}

std::string RadioApp::title() const {
    return playing_ >= 0 ? "radio \xC2\xB7 " + stations_[playing_].name : "radio";
}

// SomaFM's 256 kbps MP3 streams, plain HTTP, from its four mirrors.
void RadioApp::play(int index) {
    std::vector<std::string> urls;
    for (const char* host : {"ice2", "ice4", "ice5", "ice6"})
        urls.push_back(std::string("http://") + host + ".somafm.com/" + stations_[index].id + "-256-mp3");
    player_.play(std::move(urls));
    playing_ = index;
}

void RadioApp::update(const Gamepad& pad, Shell&) {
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
    v.nowPlaying = st.title;
    v.live = st.state == radio::State::Playing;
    skins::current().radio(g, area, v);
}
