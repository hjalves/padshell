// Weather forecasts from MET Norway's Locationforecast 2.0
// (https://api.met.no/weatherapi/locationforecast/2.0/documentation): the
// "compact" forecast for a place, hourly for the next two days or so and
// six-hourly after, up to nine days.
//
// MET's terms: every request names the app and how to reach its author
// (the User-Agent), coordinates have at most four decimals, and a forecast
// isn't asked for again before it expires (the Expires header), with
// If-Modified-Since. Forecasts are kept on the SD card, so a place shows
// its last forecast at once, also offline.
#pragma once
#include <pthread.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace weather {

struct Place {
    std::string name;
    double lat = 0, lon = 0;
};

// The places, in weather_places.ini: a [section] per place with lat= and
// lon=, after current= (the place last shown).
std::vector<Place> loadPlaces(const std::string& path, std::string* current = nullptr);
void savePlaces(const std::string& path, const std::vector<Place>& places, const std::string& current);
// "38.72, -9.14" (or with a space or semicolon between): true when both
// are numbers in range.
bool parseCoords(const std::string& s, double& lat, double& lon);

// One time step of the forecast. NAN where the forecast has no value.
struct Point {
    long long time = 0;  // Unix time (UTC)
    float temp = NAN, wind = NAN, windFrom = NAN, humidity = NAN, pressure = NAN, cloud = NAN;
    std::string symbol1, symbol6, symbol12;  // the weather in the next 1, 6 and 12 hours ("" when not given)
    float precip1 = NAN, precip6 = NAN;      // precipitation in the next 1 and 6 hours, mm
};

struct Forecast {
    long long updated = 0;  // when MET made it
    std::vector<Point> points;
};

bool parseForecast(const std::string& json, Forecast& out, std::string* error = nullptr);

// A day of the forecast, in local time.
struct Day {
    long long start = 0;  // Unix time of local midnight
    float min = NAN, max = NAN;
    float precip = 0;     // mm, summed over the day
    std::string symbol;   // the weather around midday (or the day's first)
};
// The days from today on, at most `max` of them; `utcOffset` is the local
// time's offset from UTC in seconds.
std::vector<Day> days(const Forecast& f, long long now, long long utcOffset, int max);

// Sunrises and sunsets at a place between two Unix times, in order, from
// the sunrise equation (within a minute or two of the almanac's). None on
// days the sun stays up or down (polar day and night).
struct SunEvent {
    long long time = 0;
    bool rise = false;
};
std::vector<SunEvent> sunEvents(double lat, double lon, long long from, long long to);

// A symbol code ("lightrainshowers_day") in words: "light rain showers".
std::string describe(const std::string& symbol);
// A wind direction (where it blows from, in degrees) as N, NE, E...
std::string compass(float degrees);

// The forecasts, fetched on a thread of their own.
class Service {
public:
    Service(std::string cacheDir, std::string caFile, std::string userAgent);
    ~Service();  // stops and joins the thread (within a fraction of a second)
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    // Asks for the place's forecast: read from the SD card the first time,
    // then fetched when it has expired, or when `refresh` (at most once a
    // minute). Cheap to call every frame.
    void want(const Place& p, bool refresh = false);

    struct State {
        bool has = false;  // a forecast (perhaps an old one)
        Forecast forecast;
        bool loading = false;
        std::string error;      // the last fetch's problem, if it failed
        long long fetched = 0;  // when it was last fetched or confirmed unchanged
        long long expires = 0;
    };
    State state(const Place& p) const;
    // Something new since the last call (to redraw, or rebuild what's shown).
    bool changed();

    static std::string key(const Place& p);  // "38.7223,-9.1393"

private:
    struct Entry : State {
        Place place;
        std::string lastModified;
        bool cacheRead = false, queued = false, force = false;
        long long tried = 0;  // when the last fetch was tried
    };
    static void* worker(void* self);
    void run();
    void fetch(const std::string& key);

    std::string cacheDir_, caFile_, userAgent_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::map<std::string, Entry> entries_;
    std::deque<std::string> queue_;
    std::atomic<bool> stop_{false};
    bool changed_ = false;
    pthread_t thread_{};
    bool started_ = false;
};

}  // namespace weather
