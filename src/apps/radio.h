#pragma once
#include <string>
#include <vector>

#include "../app.h"
#include "../radio.h"

// Internet radio: MP3 stations over plain HTTP, listed in stations.ini in
// the data folder (written with the built-in list when it's missing).
// D-pad picks a station, A plays it (or stops it), B stops. Playback keeps
// going in the other apps until stopped or padshell quits.
class RadioApp : public App {
public:
    explicit RadioApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "radio"; }
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;
    Glance glance() const override;
    void tick(Shell& shell) override;  // a toast when the song changes
    void onQuit() override { player_.stop(); }

private:
    void play(int index);
    void load();  // stations.ini, or the built-in list
    void stop();

    std::string path_;
    std::vector<radio::Station> stations_;
    int sel_ = 0;
    int playing_ = -1;
    bool menu_ = false;  // + : stop, reload stations, help
    int menuSel_ = 0;
    std::vector<std::string> menuItems() const;
    radio::Player player_;
    std::string lastTitle_;  // the song last announced
};
