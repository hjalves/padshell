#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../radio.h"

// Internet radio, a first version: a few MP3 stations over plain HTTP.
// D-pad picks a station, A plays it (or stops it), B stops. Playback keeps
// going in the other apps until stopped or padshell quits.
class RadioApp : public App {
public:
    RadioApp();

    std::string title() const override;
    std::string heading() const override { return "radio"; }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;
    void onQuit() override { player_.stop(); }

    struct Station {
        std::string name, description;
        std::string source;             // who runs it, shown above the list
        std::vector<std::string> urls;  // mirrors, tried in turn
    };

private:
    void play(int index);

    std::vector<Station> stations_;
    int sel_ = 0;
    int playing_ = -1;
    bool menu_ = false;  // + : stop, help
    int menuSel_ = 0;
    std::vector<std::string> menuItems() const;
    radio::Player player_;
};
