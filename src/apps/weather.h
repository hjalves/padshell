#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../app.h"
#include "../skin.h"
#include "../textinput.h"
#include "../weather.h"

// weather: forecasts from MET Norway (api.met.no) for the places in
// weather_places.ini, which the app's menu adds to and deletes from (a
// place is a name and its latitude and longitude). Now, the next hours and
// the next days; L/R or the D-pad move between places, A updates.
//
// Forecasts are fetched on a thread of their own (weather::Service), only
// once the app has been opened, and kept on the SD card in weather_cache/.
class WeatherApp : public App {
public:
    explicit WeatherApp(const std::string& dataDir);

    std::string title() const override;
    std::string heading() const override { return "weather"; }
    void onEnter() override;
    void onQuit() override { service_.reset(); }
    void tick(Shell& shell) override;
    void update(const Gamepad& pad, Shell& shell) override;
    void render(Gfx& g, Rect area) override;
    Help help() const override;
    Glance glance() const override;

private:
    enum class Menu { None, Main, Places, Delete };

    const weather::Place* place() const { return places_.empty() ? nullptr : &places_[cur_]; }
    void select(int i);
    void save();
    void rebuild();  // the view, from the current place's forecast

    void openMenu(Menu m, int sel = 0);
    std::vector<std::string> menuItems() const;
    void updateMenu(const Gamepad& pad, Shell& shell);
    void updateField(const Gamepad& pad, Shell& shell);

    std::string path_, cacheDir_;
    std::vector<weather::Place> places_;
    int cur_ = 0;
    std::unique_ptr<weather::Service> service_;  // started when the app is first opened
    weather::Service::State state_;              // the current place's
    uint32_t lastWant_ = 0;
    WeatherView view_;
    int hourStep_ = 1;  // the hours setting the view was built with

    Menu menu_ = Menu::None;
    int sel_ = 0;

    // Adding a place: its name (field 0), then where it is (field 1).
    int field_ = -1;
    TextInput input_;
    std::string draftName_;
    BrowserLayout fieldLayout_;
    uint32_t held_ = 0;
};
