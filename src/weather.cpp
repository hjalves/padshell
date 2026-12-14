#include "weather.h"

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#include "https.h"
#include "json.h"
#include "fsutil.h"

namespace weather {

namespace {

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

float num(const json::Value& v) { return v.isNumber() ? (float)v.number() : NAN; }

// "2026-12-13T19:00:00Z" as Unix time; 0 when it isn't one.
long long isoTime(const std::string& s) {
    int y, mo, d, h, mi, sec;
    if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6) return 0;
    return https::unixTime(y, mo, d, h, mi, sec);
}

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool writeFile(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!(out << data) || !out.flush()) return false;
    }
    if (replaceFile(tmp, path)) return true;
    std::remove(tmp.c_str());
    return false;
}

}  // namespace

// --- places --------------------------------------------------------------------------

std::vector<Place> loadPlaces(const std::string& path, std::string* current) {
    std::vector<Place> out;
    std::ifstream in(path);
    std::string line;
    bool hasLat = false, hasLon = false;
    auto finish = [&] {
        if (!out.empty() && !(hasLat && hasLon)) out.pop_back();
    };
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            finish();
            out.push_back({trim(line.substr(1, line.size() - 2)), 0, 0});
            hasLat = hasLon = false;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (out.empty()) {
            if (k == "current" && current) *current = v;
            continue;
        }
        char* end = nullptr;
        const double d = std::strtod(v.c_str(), &end);
        if (end == v.c_str()) continue;
        if (k == "lat" && d >= -90 && d <= 90) out.back().lat = d, hasLat = true;
        if (k == "lon" && d >= -180 && d <= 180) out.back().lon = d, hasLon = true;
    }
    finish();
    return out;
}

void savePlaces(const std::string& path, const std::vector<Place>& places, const std::string& current) {
    std::string s =
        "# padshell's weather places: a [name] per place, with its latitude and\n"
        "# longitude in decimal degrees (north and east are positive).\n"
        "current=" + current + "\n";
    char buf[96];
    for (const Place& p : places) {
        std::snprintf(buf, sizeof buf, "lat=%.4f\nlon=%.4f\n", p.lat, p.lon);
        s += "\n[" + p.name + "]\n" + buf;
    }
    writeFile(path, s);
}

bool parseCoords(const std::string& text, double& lat, double& lon) {
    std::string s = text;
    for (char& c : s)
        if (c == ';') c = ',';
    const char* p = s.c_str();
    char* end = nullptr;
    lat = std::strtod(p, &end);
    if (end == p) return false;
    p = end;
    while (*p == ' ' || *p == ',') ++p;
    const char* q = p;
    lon = std::strtod(q, &end);
    if (end == q) return false;
    while (*end == ' ') ++end;
    return *end == '\0' && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180;
}

// --- the forecast --------------------------------------------------------------------

bool parseForecast(const std::string& text, Forecast& out, std::string* error) {
    json::Value root;
    if (!json::parse(text, root, error)) return false;
    const json::Value& props = root["properties"];
    const json::Value& series = props["timeseries"];
    if (!series.isArray()) {
        if (error) *error = "no timeseries";
        return false;
    }
    out = Forecast();
    out.updated = isoTime(props["meta"]["updated_at"].string());
    for (const json::Value& t : series.items()) {
        Point p;
        p.time = isoTime(t["time"].string());
        if (!p.time) continue;
        const json::Value& data = t["data"];
        const json::Value& d = data["instant"]["details"];
        p.temp = num(d["air_temperature"]);
        p.wind = num(d["wind_speed"]);
        p.windFrom = num(d["wind_from_direction"]);
        p.humidity = num(d["relative_humidity"]);
        p.pressure = num(d["air_pressure_at_sea_level"]);
        p.cloud = num(d["cloud_area_fraction"]);
        p.symbol1 = data["next_1_hours"]["summary"]["symbol_code"].string();
        p.symbol6 = data["next_6_hours"]["summary"]["symbol_code"].string();
        p.symbol12 = data["next_12_hours"]["summary"]["symbol_code"].string();
        p.precip1 = num(data["next_1_hours"]["details"]["precipitation_amount"]);
        p.precip6 = num(data["next_6_hours"]["details"]["precipitation_amount"]);
        out.points.push_back(std::move(p));
    }
    if (out.points.empty()) {
        if (error) *error = "an empty forecast";
        return false;
    }
    return true;
}

std::vector<Day> days(const Forecast& f, long long now, long long utcOffset, int max) {
    std::vector<Day> out;
    auto dayOf = [&](long long t) {
        const long long local = t + utcOffset;
        return (local >= 0 ? local / 86400 : (local - 86399) / 86400);
    };
    const long long today = dayOf(now);
    // Precipitation is summed over whole steps, hourly where the forecast
    // is hourly and six-hourly after, never counting an hour twice.
    long long covered = 0;
    std::map<long long, long long> middayGap;  // how far each day's symbol is from 12:00
    for (const Point& p : f.points) {
        const long long d = dayOf(p.time);
        if (d < today) continue;
        if (out.empty() || dayOf(out.back().start) != d) {
            if ((int)out.size() == max) break;
            Day day;
            day.start = d * 86400 - utcOffset;
            out.push_back(day);
        }
        Day& day = out.back();
        if (!std::isnan(p.temp)) {
            day.min = std::isnan(day.min) ? p.temp : std::min(day.min, p.temp);
            day.max = std::isnan(day.max) ? p.temp : std::max(day.max, p.temp);
        }
        if (p.time >= covered) {
            if (!std::isnan(p.precip1)) day.precip += p.precip1, covered = p.time + 3600;
            else if (!std::isnan(p.precip6)) day.precip += p.precip6, covered = p.time + 6 * 3600;
        }
        // The day's weather: the six-hour symbol starting nearest midday.
        const std::string& sym = !p.symbol6.empty() ? p.symbol6 : p.symbol1;
        if (!sym.empty()) {
            const long long gap = std::llabs((p.time + utcOffset) % 86400 - 12 * 3600 + (p.symbol6.empty() ? 0 : 3 * 3600));
            auto it = middayGap.find(d);
            if (it == middayGap.end() || gap < it->second) {
                middayGap[d] = gap;
                day.symbol = sym;
            }
        }
    }
    return out;
}

std::vector<SunEvent> sunEvents(double lat, double lon, long long from, long long to) {
    // https://en.wikipedia.org/wiki/Sunrise_equation, for each day around
    // the range (n: days since 2000-01-01 12:00 UTC).
    const double rad = M_PI / 180;
    std::vector<SunEvent> out;
    const long long first = (long long)std::floor(from / 86400.0 + 2440587.5 - 2451545.0) - 1;
    const long long last = (long long)std::floor(to / 86400.0 + 2440587.5 - 2451545.0) + 1;
    for (long long n = first; n <= last; ++n) {
        const double j = n - lon / 360;  // mean solar noon
        const double m = std::fmod(357.5291 + 0.98560028 * j, 360);
        const double c = 1.9148 * std::sin(m * rad) + 0.02 * std::sin(2 * m * rad) + 0.0003 * std::sin(3 * m * rad);
        const double l = std::fmod(m + c + 180 + 102.9372, 360);
        const double transit = 2451545.0 + j + 0.0053 * std::sin(m * rad) - 0.0069 * std::sin(2 * l * rad);
        const double sinD = std::sin(l * rad) * std::sin(23.4397 * rad), cosD = std::sqrt(1 - sinD * sinD);
        const double cosW = (std::sin(-0.833 * rad) - std::sin(lat * rad) * sinD) / (std::cos(lat * rad) * cosD);
        if (cosW < -1 || cosW > 1) continue;  // up all day, or down
        const double w = std::acos(cosW) / rad;
        for (const auto& [jd, rise] : {std::pair{transit - w / 360, true}, std::pair{transit + w / 360, false}}) {
            const long long t = std::llround((jd - 2440587.5) * 86400);
            if (t >= from && t <= to) out.push_back({t, rise});
        }
    }
    std::sort(out.begin(), out.end(), [](const SunEvent& a, const SunEvent& b) { return a.time < b.time; });
    return out;
}

std::string describe(const std::string& symbol) {
    std::string base = symbol.substr(0, symbol.find('_'));
    // The codes are words run together ("lightssleetshowersandthunder").
    static const char* words[] = {"partly", "cloudy", "clear", "sky", "fair", "fog", "light", "heavy", "rain",
                                  "sleet", "snow", "showers", "and", "thunder"};
    std::string out;
    size_t i = 0;
    while (i < base.size()) {
        bool found = false;
        for (const char* w : words) {
            const size_t n = std::char_traits<char>::length(w);
            if (base.compare(i, n, w) == 0) {
                if (!out.empty()) out += ' ';
                out += w;
                i += n;
                found = true;
                break;
            }
        }
        // MET spells "lightssleet" and "heavysleet" with an extra s here and there.
        if (!found) {
            if (base[i] == 's' && !out.empty()) {
                ++i;
                continue;
            }
            return base;  // unknown: as it is
        }
    }
    return out;
}

std::string compass(float deg) {
    if (std::isnan(deg)) return "";
    static const char* names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const int i = (int)std::lround(std::fmod(std::fmod(deg, 360.0f) + 360.0f, 360.0f) / 45.0f) % 8;
    return names[i];
}

// --- the service ---------------------------------------------------------------------

Service::Service(std::string cacheDir, std::string caFile, std::string userAgent)
    : cacheDir_(std::move(cacheDir)), caFile_(std::move(caFile)), userAgent_(std::move(userAgent)) {
    mkdir(cacheDir_.c_str(), 0755);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);  // mbedtls's handshake wants room
    started_ = pthread_create(&thread_, &attr, worker, this) == 0;
    pthread_attr_destroy(&attr);
}

Service::~Service() {
    {
        std::lock_guard<std::mutex> lock(m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (started_) pthread_join(thread_, nullptr);
}

std::string Service::key(const Place& p) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4f,%.4f", p.lat, p.lon);
    return buf;
}

void Service::want(const Place& p, bool refresh) {
    const std::string k = key(p);
    const long long now = (long long)std::time(nullptr);
    {
        std::lock_guard<std::mutex> lock(m_);
        Entry& e = entries_[k];
        e.place = p;
        if (e.queued || e.loading) return;
        const bool expired = !e.cacheRead || now >= e.expires;
        // After a failure, try again a minute later, then every five.
        const bool backoff = !e.error.empty() && now - e.tried < (refresh ? 60 : 300);
        const bool again = refresh && now - e.tried >= 60;
        if (!(expired && !backoff) && !again) return;
        e.queued = true;
        e.force = refresh;
        queue_.push_back(k);
    }
    cv_.notify_one();
}

Service::State Service::state(const Place& p) const {
    std::lock_guard<std::mutex> lock(m_);
    auto it = entries_.find(key(p));
    if (it == entries_.end()) return {};
    return it->second;  // the State part
}

bool Service::changed() {
    std::lock_guard<std::mutex> lock(m_);
    const bool c = changed_;
    changed_ = false;
    return c;
}

void* Service::worker(void* self) {
    static_cast<Service*>(self)->run();
    return nullptr;
}

void Service::run() {
    while (true) {
        std::string k;
        {
            std::unique_lock<std::mutex> lock(m_);
            cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            k = queue_.front();
            queue_.pop_front();
        }
        fetch(k);
    }
}

void Service::fetch(const std::string& k) {
    std::string file;
    for (char c : k) file += c == ',' ? '_' : c;
    const std::string jsonPath = cacheDir_ + file + ".json", metaPath = cacheDir_ + file + ".meta";

    Place place;
    std::string lastModified;
    bool readCache;
    {
        std::lock_guard<std::mutex> lock(m_);
        Entry& e = entries_[k];
        place = e.place;
        readCache = !e.cacheRead;
        lastModified = e.lastModified;
    }
    // The forecast kept from last time, shown while a new one comes.
    if (readCache) {
        Forecast f;
        const bool ok = parseForecast(readFile(jsonPath), f);
        std::ifstream meta(metaPath);
        std::string lm, exp, fetched;
        std::getline(meta, lm);
        std::getline(meta, exp);
        std::getline(meta, fetched);
        std::lock_guard<std::mutex> lock(m_);
        Entry& e = entries_[k];
        e.cacheRead = true;
        if (ok) {
            e.forecast = std::move(f);
            e.has = true;
            e.lastModified = lastModified = lm;
            e.expires = std::atoll(exp.c_str());
            e.fetched = std::atoll(fetched.c_str());
            changed_ = true;
        }
        const long long now = (long long)std::time(nullptr);
        if (ok && now < e.expires && !e.force) {
            e.queued = false;
            return;
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_);
        Entry& e = entries_[k];
        e.loading = true;
        e.queued = false;
        changed_ = true;
    }
    char path[160];
    std::snprintf(path, sizeof path, "/weatherapi/locationforecast/2.0/compact?lat=%.4f&lon=%.4f", place.lat, place.lon);
    https::Headers headers = {{"User-Agent", userAgent_}, {"Accept", "application/json"}};
    if (!lastModified.empty()) headers.push_back({"If-Modified-Since", lastModified});
    const https::Response r = https::get("api.met.no", path, headers, caFile_, &stop_);
    if (stop_) return;

    const long long now = (long long)std::time(nullptr);
    long long expires = https::parseDate(r.header("expires"));
    if (expires <= now) expires = now + 30 * 60;
    Forecast f;
    std::string error, parseError;
    bool fresh = false;
    if (r.status == 200 || r.status == 203) {
        if (parseForecast(r.body, f, &parseError)) {
            fresh = true;
            writeFile(jsonPath, r.body);
            writeFile(metaPath, r.header("last-modified") + "\n" + std::to_string(expires) + "\n" + std::to_string(now) + "\n");
        } else {
            error = "MET sent a forecast padshell couldn't read (" + parseError + ").";
        }
    } else if (r.status == 304) {
        writeFile(metaPath, lastModified + "\n" + std::to_string(expires) + "\n" + std::to_string(now) + "\n");
    } else if (r.status == 0) {
        error = r.error;
    } else if (r.status == 429) {
        error = "MET asks to slow down (too many requests); trying again later.";
    } else if (r.status == 403) {
        error = "MET refused the request (403).";
    } else if (r.status == 400 || r.status == 422) {
        error = "MET has no forecast for this place (" + std::to_string(r.status) + ").";
    } else {
        error = "MET answered " + std::to_string(r.status) + ".";
    }

    std::lock_guard<std::mutex> lock(m_);
    Entry& e = entries_[k];
    e.loading = false;
    e.force = false;
    e.tried = now;
    e.error = error;
    if (error.empty()) {
        e.fetched = now;
        e.expires = expires;
        if (fresh) {
            e.forecast = std::move(f);
            e.has = true;
            e.lastModified = r.header("last-modified");
        }
    }
    changed_ = true;
}

}  // namespace weather
