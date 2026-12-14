#include "weather.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "../https.h"
#include "../platform.h"
#include "../shell.h"
#include "version.h"

namespace {

const char* kPrompts[2] = {
    "Name of the place:",
    "Where it is: latitude and longitude in decimal degrees, north and east positive "
    "(for Lisbon: 38.72, -9.14). A map app shows them for any place.",
};

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string localTime(long long t, const char* fmt) {
    const std::time_t tt = (std::time_t)t;
    std::tm lt{};
    localtime_r(&tt, &lt);
    char buf[32];
    std::strftime(buf, sizeof buf, fmt, &lt);
    return buf;
}

// The local time's offset from UTC, in seconds.
long long utcOffset(long long now) {
    const std::time_t tt = (std::time_t)now;
    std::tm lt{};
    localtime_r(&tt, &lt);
    return https::unixTime(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec) - now;
}

std::string fmt(const char* f, double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

}  // namespace

WeatherApp::WeatherApp(const std::string& dataDir)
    : path_(dataDir + "weather_places.ini"), cacheDir_(dataDir + "weather_cache/") {
    std::string current;
    places_ = weather::loadPlaces(path_, &current);
    // The first time (no places file yet), one place to start with; once
    // the file exists, deleting every place leaves it empty.
    if (FILE* f = std::fopen(path_.c_str(), "r")) {
        std::fclose(f);
    } else {
        places_ = {{"Proen\xC3\xA7" "a-a-Nova", 39.73, -7.91}};
        save();
    }
    for (int i = 0; i < (int)places_.size(); ++i)
        if (places_[i].name == current) cur_ = i;
    view_.empty = "";
}

std::string WeatherApp::title() const {
    return place() ? "weather \xC2\xB7 " + place()->name : "weather";
}

void WeatherApp::onEnter() {
    if (!service_)
        service_ = std::make_unique<weather::Service>(
            cacheDir_, platform::assetPath("certs/cacert.pem"),
            "padshell/" PADSHELL_VERSION " github.com/hjalves/padshell");
    lastWant_ = 0;  // ask now
}

void WeatherApp::select(int i) {
    if (places_.empty()) return;
    cur_ = (i % (int)places_.size() + (int)places_.size()) % (int)places_.size();
    save();
    lastWant_ = 0;
    state_ = service_ ? service_->state(*place()) : weather::Service::State{};
    rebuild();
}

void WeatherApp::save() { weather::savePlaces(path_, places_, place() ? place()->name : ""); }

// Keeps the current place's forecast coming, also while another app is in
// front (for the launcher's tile).
void WeatherApp::tick(Shell&) {
    if (!service_ || !place()) return;
    const uint32_t now = SDL_GetTicks();
    if (!lastWant_ || now - lastWant_ > 5000) {
        service_->want(*place());
        lastWant_ = now ? now : 1;
    }
    if (service_->changed() || hourStep_ != skins::weatherHours()) {
        state_ = service_->state(*place());
        rebuild();
    }
}

void WeatherApp::rebuild() {
    WeatherView v;
    const long long now = (long long)std::time(nullptr);
    if (const weather::Place* p = place()) {
        v.place = p->name;
        if (places_.size() > 1) v.where = std::to_string(cur_ + 1) + " of " + std::to_string(places_.size());
    }
    // When the forecast was fetched: the time, with the date when it
    // wasn't today (an old forecast, kept from when the console was online).
    const bool fetchedToday = state_.fetched && localTime(state_.fetched, "%F") == localTime(now, "%F");
    const std::string fetched = !state_.fetched ? ""
                                : fetchedToday  ? localTime(state_.fetched, "%H:%M")
                                                : localTime(state_.fetched, "%d %b %H:%M");
    if (!place()) {
        // (no status: nothing is being fetched)
    } else if (state_.loading) {
        v.status = "updating\xE2\x80\xA6";
    } else if (!state_.error.empty()) {
        // (an old forecast on screen says how old, before what went wrong)
        v.status = (state_.has && !fetchedToday && !fetched.empty() ? "from " + fetched + " \xC2\xB7 " : "") + state_.error;
        v.problem = true;
    } else if (!fetched.empty()) {
        v.status = "MET Norway \xC2\xB7 " + fetched;
    }

    if (!place()) {
        v.empty = "No places yet. Press + and choose \"add a place\": give it a name, then its latitude and "
                  "longitude, which any map app shows.";
    } else if (!state_.has) {
        v.empty = state_.error.empty() ? "Getting the forecast\xE2\x80\xA6" : state_.error;
    } else if (now >= state_.forecast.points.back().time + 6 * 3600) {
        // Past its last step (six hours long at most): nothing in it is now.
        v.empty = "The last forecast" + (fetched.empty() ? std::string() : " (from " + fetched + ")") +
                  " has run out. A new one comes when the console is online.";
    } else {
        const weather::Forecast& f = state_.forecast;
        // Now: the step this hour is in.
        size_t i = 0;
        while (i + 1 < f.points.size() && f.points[i + 1].time <= now) ++i;
        const weather::Point& p = f.points[i];
        v.has = true;
        v.temp = p.temp;
        v.symbol = !p.symbol1.empty() ? p.symbol1 : p.symbol6;
        v.summary = weather::describe(v.symbol);
        if (!std::isnan(p.wind))
            v.details.push_back({"wind", fmt("%.0f m/s", p.wind) + (std::isnan(p.windFrom) ? "" : " " + weather::compass(p.windFrom))});
        if (!std::isnan(p.precip1)) v.details.push_back({"rain, 1 h", fmt("%.1f mm", p.precip1)});
        else if (!std::isnan(p.precip6)) v.details.push_back({"rain, 6 h", fmt("%.1f mm", p.precip6)});
        if (!std::isnan(p.humidity)) v.details.push_back({"humidity", fmt("%.0f%%", p.humidity)});
        if (!std::isnan(p.cloud)) v.details.push_back({"clouds", fmt("%.0f%%", p.cloud)});
        if (!std::isnan(p.pressure)) v.details.push_back({"pressure", fmt("%.0f hPa", p.pressure)});
        // The next hours, while the forecast is hourly: every hour, or every
        // 3 hours (on the local hours 0, 3, 6...) with the rain of the three.
        const int step = hourStep_ = skins::weatherHours();
        const long long offset = utcOffset(now);
        long long firstHour = 0, lastHour = 0;
        for (size_t k = i + 1; k < f.points.size() && v.hours.size() < 24; ++k) {
            const weather::Point& h = f.points[k];
            if (h.time - f.points[k - 1].time > 3600) break;
            if ((((h.time + offset) / 3600) % 24) % step) continue;
            float rain = h.precip1;
            for (int j = 1; j < step && k + j < f.points.size() && !std::isnan(rain); ++j) {
                const weather::Point& n = f.points[k + j];
                rain = n.time - h.time == j * 3600LL && !std::isnan(n.precip1) ? rain + n.precip1 : NAN;
            }
            v.hours.push_back({localTime(h.time, "%H"), !h.symbol1.empty() ? h.symbol1 : h.symbol6, h.temp, rain});
            if (v.hours.size() == 1) firstHour = h.time;
            lastHour = h.time;
        }
        if (!v.hours.empty())
            for (const weather::SunEvent& e : weather::sunEvents(place()->lat, place()->lon, firstHour, lastHour))
                v.sun.push_back({(float)(e.time - firstHour) / (step * 3600.0f), e.rise, localTime(e.time, "%H:%M")});
        for (const weather::Day& d : weather::days(f, now, utcOffset(now), 9))
            v.days.push_back({v.days.empty() ? "today" : localTime(d.start + 12 * 3600, "%a %d"), d.symbol, d.min, d.max, d.precip});
    }
    if (places_.size() > 1) v.hints.push_back({{L, R}, "place"});
    if (place()) v.hints.push_back({{confirmBtn()}, "update"});
    v.hints.push_back({{Plus}, "menu"});
    view_ = std::move(v);
}

void WeatherApp::openMenu(Menu m, int sel) {
    menu_ = m;
    sel_ = sel;
}

std::vector<std::string> WeatherApp::menuItems() const {
    switch (menu_) {
        case Menu::Main: {
            std::vector<std::string> items;
            if (places_.size() > 1) items.push_back("go to\xE2\x80\xA6");
            items.push_back("add a place");
            if (place()) items.push_back("delete " + place()->name);
            if (place()) items.push_back("update now");
            items.push_back("help");
            return items;
        }
        case Menu::Places: {
            std::vector<std::string> items;
            for (const weather::Place& p : places_) items.push_back(p.name);
            return items;
        }
        case Menu::Delete: return {"delete it", "keep it"};
        default: return {};
    }
}

void WeatherApp::updateMenu(const Gamepad& pad, Shell& shell) {
    const std::vector<std::string> items = menuItems();
    const int n = (int)items.size();
    if (pad.rep(DUp)) sel_ = (sel_ + n - 1) % n;
    if (pad.rep(DDown)) sel_ = (sel_ + 1) % n;
    if (pad.hit(backBtn()) || pad.hit(Plus)) return openMenu(menu_ == Menu::Main ? Menu::None : Menu::Main);
    if (!pad.hit(confirmBtn())) return;
    const std::string item = items[sel_];
    switch (menu_) {
        case Menu::Main:
            openMenu(Menu::None);
            if (item == "add a place") {
                field_ = 0;
                input_.set("");
            } else if (item == "update now") {
                if (service_ && place()) service_->want(*place(), true);
            } else if (item == "help") {
                shell.showHelp();
            } else if (item.rfind("go to", 0) == 0) {
                openMenu(Menu::Places, cur_);
            } else if (item.rfind("delete ", 0) == 0) {
                openMenu(Menu::Delete, 1);
            }
            break;
        case Menu::Places:
            openMenu(Menu::None);
            select(sel_);
            break;
        case Menu::Delete:
            openMenu(Menu::None);
            if (sel_ == 0 && place()) {
                shell.toast("deleted " + place()->name);
                places_.erase(places_.begin() + cur_);
                cur_ = std::min(cur_, std::max(0, (int)places_.size() - 1));
                save();
                select(cur_);
                rebuild();
            }
            break;
        default: break;
    }
}

// Typing a field: + or ZR + A keeps it, ZR + + (or ZR + B on an empty
// field) gives up on the place.
void WeatherApp::updateField(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    TextInput::Result r = !pad.hit(Plus) ? input_.update(pad)
                          : pad.down(ZR) ? TextInput::Result::Cancel
                                         : TextInput::Result::Submit;
    if (r == TextInput::Result::None) return;
    if (r == TextInput::Result::Cancel) {
        field_ = -1;
        return;
    }
    input_.flush();
    const std::string text = trim(input_.text());
    if (field_ == 0) {
        if (text.empty() || text.find_first_of("[]=\n") != std::string::npos) {
            shell.toast(text.empty() ? "the place needs a name" : "a name can't have [ ] or =");
            return;
        }
        for (const weather::Place& p : places_)
            if (p.name == text) {
                shell.toast("there's a place called that already");
                return;
            }
        draftName_ = text;
        field_ = 1;
        input_.set("");
        return;
    }
    double lat, lon;
    if (!weather::parseCoords(text, lat, lon)) {
        shell.toast("two numbers, like 38.72, -9.14");
        return;
    }
    field_ = -1;
    places_.push_back({draftName_, lat, lon});
    select((int)places_.size() - 1);
}

void WeatherApp::update(const Gamepad& pad, Shell& shell) {
    held_ = pad.held;
    if (field_ >= 0) return updateField(pad, shell);
    if (menu_ != Menu::None) return updateMenu(pad, shell);
    if (pad.hit(Plus)) return openMenu(Menu::Main);
    if (places_.size() > 1) {
        if (pad.hit(L) || pad.rep(DLeft)) select(cur_ - 1);
        if (pad.hit(R) || pad.rep(DRight)) select(cur_ + 1);
    }
    if (pad.hit(confirmBtn())) {
        if (!place()) {
            field_ = 0;
            input_.set("");
        } else if (service_) {
            service_->want(*place(), true);
        }
    }
}

void WeatherApp::render(Gfx& g, Rect area) {
    Skin& skin = skins::current();
    if (field_ >= 0) {  // the browser's prompt screen
        BrowserView b;
        b.url = "weather \xC2\xB7 new place" + (field_ == 1 ? " \xC2\xB7 " + draftName_ : std::string());
        b.status = field_ == 0 ? "name" : "latitude, longitude";
        b.held = held_;
        b.input = true;
        b.prompt = kPrompts[field_];
        b.field = input_.view();
        b.layout = &fieldLayout_;
        skin.browser(g, area, b);
        return;
    }
    if (view_.place.empty() && view_.empty.empty()) rebuild();
    skin.weather(g, area, view_);
    switch (menu_) {
        case Menu::Main: skin.menu(g, "weather", menuItems(), sel_); break;
        case Menu::Places: skin.menu(g, "places", menuItems(), sel_); break;
        case Menu::Delete: skin.menu(g, "delete " + (place() ? place()->name : "") + "?", menuItems(), sel_); break;
        default: break;
    }
}

Help WeatherApp::help() const {
    return {{"Weather",
             {
                 {{}, {}, "Forecasts from MET Norway (api.met.no) for the places you add: now, the next hours "
                          "and the next days. Data: MET Norway, CC BY 4.0."},
                 {{}, {L, R}, "the previous and next place (the D-pad's left and right too)"},
                 {{}, {confirmBtn()}, "update now (forecasts also update by themselves as they expire)"},
                 {{}, {Plus}, "the menu: go to a place, add a place, delete this one, update, help"},
                 {{}, {}, "A place is a name and its latitude and longitude in decimal degrees, north and east "
                          "positive (38.72, -9.14 for Lisbon); a map app shows them. The places are in "
                          "weather_places.ini, which you can also edit."},
             }},
            help::typing()};
}

Glance WeatherApp::glance() const {
    Glance g;
    if (!view_.has) return g;
    g.info = (std::isnan(view_.temp) ? std::string() : fmt("%.0f\xC2\xB0 ", view_.temp)) + view_.summary + "\n" + view_.place;
    return g;
}
