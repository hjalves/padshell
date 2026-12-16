#include "radio.h"
#include "stats.h"

#include <mpg123.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "https.h"
#include "json.h"
#include "version.h"

namespace radio {

// --- parsing -----------------------------------------------------------------

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
}  // namespace

Head parseHead(const std::string& head) {
    Head h;
    size_t pos = 0;
    bool first = true;
    while (pos < head.size()) {
        size_t end = head.find('\n', pos);
        if (end == std::string::npos) end = head.size();
        std::string line = head.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = end + 1;
        if (first) {
            // "HTTP/1.0 200 OK", or "ICY 200 OK" from old SHOUTcast servers.
            first = false;
            const size_t sp = line.find(' ');
            if (sp != std::string::npos) h.status = std::atoi(line.c_str() + sp + 1);
            continue;
        }
        const size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));
        if (key == "location") h.location = value;
        else if (key == "content-type") h.contentType = lower(value);
        else if (key == "icy-metaint") h.metaint = std::max(0, std::atoi(value.c_str()));
        else if (key == "icy-name") h.name = value;
    }
    return h;
}

namespace {

// Windows-1252's characters for 0x80-0x9F (0: undefined there), which
// stations sending "Latin-1" mostly mean.
const uint16_t kCp1252[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                              0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                              0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

// Strict UTF-8 into code points; false when `s` isn't UTF-8.
bool decodeUtf8(const std::string& s, std::vector<uint32_t>& out) {
    out.clear();
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        int n = 0;
        uint32_t cp = 0;
        if (c < 0x80) n = 0, cp = c;
        else if ((c & 0xE0) == 0xC0 && c >= 0xC2) n = 1, cp = c & 0x1F;
        else if ((c & 0xF0) == 0xE0) n = 2, cp = c & 0x0F;
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) n = 3, cp = c & 0x07;
        else return false;
        if (i + n >= s.size() + (n ? 0 : 1) && n) return false;
        for (int k = 1; k <= n; ++k) {
            const unsigned char d = s[i + k];
            if ((d & 0xC0) != 0x80) return false;
            cp = cp << 6 | (d & 0x3F);
        }
        if ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        out.push_back(cp);
        i += n + 1;
    }
    return true;
}

std::string encodeUtf8(uint32_t c) {
    std::string o;
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) o += (char)(0xC0 | c >> 6), o += (char)(0x80 | (c & 0x3F));
    else if (c < 0x10000)
        o += (char)(0xE0 | c >> 12), o += (char)(0x80 | (c >> 6 & 0x3F)), o += (char)(0x80 | (c & 0x3F));
    else
        o += (char)(0xF0 | c >> 18), o += (char)(0x80 | (c >> 12 & 0x3F)), o += (char)(0x80 | (c >> 6 & 0x3F)),
            o += (char)(0x80 | (c & 0x3F));
    return o;
}

// The byte a Windows-1252 (or Latin-1) character stands for; -1 for none.
int cp1252Byte(uint32_t c) {
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF)) return (int)c;
    if (c >= 0x80 && c <= 0x9F) return (int)c;  // Latin-1's control range, as is
    for (int i = 0; i < 32; ++i)
        if (kCp1252[i] == c) return 0x80 + i;
    return -1;
}

}  // namespace

std::string fixEncoding(const std::string& s) {
    std::vector<uint32_t> cps;
    if (!decodeUtf8(s, cps)) {
        // Not UTF-8: Windows-1252 (Latin-1 with curly quotes and dashes).
        std::string out;
        for (unsigned char c : s) {
            const uint32_t cp = c >= 0x80 && c <= 0x9F && kCp1252[c - 0x80] ? kCp1252[c - 0x80] : c;
            out += encodeUtf8(cp);
        }
        return out;
    }
    // UTF-8 encoded twice (its bytes read as Windows-1252 and encoded
    // again): "Ã¡" for "á". Undo it while the result is still UTF-8 with
    // fewer characters, so real text in those characters is left alone.
    std::string cur = s;
    for (int round = 0; round < 3; ++round) {
        std::string bytes;
        bool high = false, ok = true;
        for (uint32_t c : cps) {
            const int b = cp1252Byte(c);
            if (b < 0) {
                ok = false;
                break;
            }
            high |= b >= 0x80;
            bytes += (char)b;
        }
        std::vector<uint32_t> again;
        if (!ok || !high || !decodeUtf8(bytes, again) || again.size() == cps.size()) break;
        cur = std::move(bytes);
        cps = std::move(again);
    }
    return cur;
}

std::string streamTitle(const std::string& meta) {
    const std::string key = "StreamTitle='";
    const size_t a = meta.find(key);
    if (a == std::string::npos) return "";
    const size_t from = a + key.size();
    // The title can contain quotes; it ends at the "';" before the next field.
    size_t b = meta.find("';", from);
    if (b == std::string::npos) b = meta.rfind('\'');
    if (b == std::string::npos || b < from) return "";
    return fixEncoding(trim(meta.substr(from, b - from)));
}

void IcyDemux::feed(const unsigned char* p, size_t n, std::vector<unsigned char>& audio) {
    if (metaint_ <= 0) {
        audio.insert(audio.end(), p, p + n);
        return;
    }
    while (n) {
        if (inMeta_) {
            if (metaLeft_ == 0) {  // the length byte: blocks of 16 bytes
                metaLeft_ = (size_t)*p++ * 16;
                --n;
                meta_.clear();
                if (metaLeft_ == 0) {
                    inMeta_ = false;
                    left_ = (size_t)metaint_;
                }
                continue;
            }
            const size_t take = std::min(n, metaLeft_);
            meta_.append((const char*)p, take);
            p += take;
            n -= take;
            metaLeft_ -= take;
            if (metaLeft_ == 0) {
                inMeta_ = false;
                left_ = (size_t)metaint_;
                std::string t = streamTitle(std::string(meta_.c_str()));  // NUL-padded
                if (!t.empty()) {
                    title_ = std::move(t);
                    hasTitle_ = true;
                }
            }
            continue;
        }
        const size_t take = std::min(n, left_);
        audio.insert(audio.end(), p, p + take);
        p += take;
        n -= take;
        left_ -= take;
        if (left_ == 0) inMeta_ = true;
    }
}

// --- player ------------------------------------------------------------------

namespace {
constexpr int kRate = 44100, kChannels = 2;
constexpr uint32_t kBytesPerSec = kRate * kChannels * 2;
constexpr uint32_t kStartBuffer = kBytesPerSec;        // start playing after 1 s
constexpr uint32_t kMaxBuffer = kBytesPerSec * 4;      // stop reading at 4 s ahead
constexpr int kPollMs = 100;
constexpr int kIdleMs = 10000;                        // a silent stream is dropped
}  // namespace

int rainwaveSid(const std::string& url) {
    const size_t scheme = url.find("://");
    const size_t from = scheme == std::string::npos ? 0 : scheme + 3;
    const size_t slash = url.find('/', from);
    if (slash == std::string::npos) return 0;
    std::string host = lower(url.substr(from, slash - from));
    host = host.substr(0, host.find(':'));
    const std::string domain = "rainwave.cc";
    if (host != domain && (host.size() <= domain.size() ||
                           host.compare(host.size() - domain.size() - 1, std::string::npos, "." + domain) != 0))
        return 0;
    std::string mount = lower(url.substr(slash + 1));
    mount = mount.substr(0, mount.find('?'));
    static const char* const kMounts[] = {"game", "ocremix", "covers", "chiptune", "all", "chill"};
    for (int i = 0; i < 6; ++i)
        if (mount == std::string(kMounts[i]) + ".mp3" || mount == std::string(kMounts[i]) + ".ogg") return i + 1;
    return 0;
}

bool rainwaveNowPlaying(const std::string& text, std::string& title, long long& secondsLeft) {
    json::Value v;
    if (!json::parse(text, v)) return false;
    const json::Value& cur = v["sched_current"];
    const json::Value& song = cur["songs"][(size_t)0];
    const std::string name = trim(song["title"].string());
    if (name.empty()) return false;
    const std::string album = trim(song["albums"][(size_t)0]["name"].string());
    title = album.empty() ? name : album + " - " + name;
    const double end = cur["end"].number(), now = v["api_info"]["time"].number();
    secondsLeft = end > 0 && now > 0 ? (long long)(end - now) : 0;
    return true;
}

struct Player::Shared {
    std::vector<std::string> urls;
    std::string caFile;
    SDL_AudioDeviceID dev = 0;
    std::atomic<bool> stop{false};
    mutable std::mutex m;
    Status status;

    void set(State st, const std::string& err = "") {
        std::lock_guard<std::mutex> lock(m);
        status.state = st;
        if (!err.empty()) status.error = err;
        if (st == State::Playing) status.error.clear();
    }
    void setTitle(std::string t) {
        std::lock_guard<std::mutex> lock(m);
        status.title = std::move(t);
    }
    // Sleeps up to `ms`, waking early on stop. False when stopping.
    bool nap(int ms) {
        for (int t = 0; t < ms && !stop; t += 20) SDL_Delay(20);
        return !stop;
    }
};

namespace {

struct Url {
    std::string host, port = "80", path = "/";
};

bool parseUrl(const std::string& url, Url& u) {
    const std::string scheme = "http://";
    if (url.compare(0, scheme.size(), scheme) != 0) return false;  // plain HTTP only, for now
    std::string rest = url.substr(scheme.size());
    const size_t slash = rest.find('/');
    std::string hostport = rest.substr(0, slash);
    if (slash != std::string::npos) u.path = rest.substr(slash);
    const size_t colon = hostport.find(':');
    u.host = hostport.substr(0, colon);
    if (colon != std::string::npos) u.port = hostport.substr(colon + 1);
    return !u.host.empty();
}

int connectTo(const Url& u, std::string& err) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(u.host.c_str(), u.port.c_str(), &hints, &res) != 0 || !res) {
        err = "can't find " + u.host;
        return -1;
    }
    int fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd >= 0) {
        timeval tv{5, 0};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (::connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
            ::close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(res);
    if (fd < 0) err = "can't connect to " + u.host;
    return fd;
}

// Reads what is available, waiting at most kPollMs. 0 on timeout, -1 on
// error or end of stream.
ssize_t readSome(int fd, unsigned char* buf, size_t len) {
    pollfd p{fd, POLLIN, 0};
    const int n = ::poll(&p, 1, kPollMs);
    if (n == 0) return 0;
    if (n < 0) return errno == EINTR ? 0 : -1;
    const ssize_t r = ::recv(fd, buf, len, 0);
    stats::netIn(r);
    return r > 0 ? r : -1;
}

// One connection to one stream URL, until it fails or we're stopped.
// Returns an error message ("" when stopped).
std::string playOnce(Player::Shared& s, std::string url) {
    for (int redirects = 0;; ++redirects) {
        Url u;
        if (!parseUrl(url, u)) return "not an http:// address";
        s.set(State::Connecting);
        std::string err;
        int fd = connectTo(u, err);
        if (fd < 0) return err;
        const std::string req = "GET " + u.path + " HTTP/1.0\r\nHost: " + u.host +
                                "\r\nUser-Agent: padshell/" PADSHELL_VERSION "\r\nIcy-MetaData: 1\r\nAccept: */*\r\n\r\n";
        if (::send(fd, req.data(), req.size(), MSG_NOSIGNAL) != (ssize_t)req.size()) {
            ::close(fd);
            return "send failed";
        }

        // The response head, up to the blank line.
        std::string head;
        unsigned char buf[16384];
        std::vector<unsigned char> body;
        int idle = 0;
        while (!s.stop) {
            const ssize_t n = readSome(fd, buf, sizeof buf);
            if (n < 0) break;
            if (n == 0) {
                if ((idle += kPollMs) > kIdleMs) break;
                continue;
            }
            idle = 0;
            head.append((const char*)buf, (size_t)n);
            const size_t end = head.find("\r\n\r\n");
            if (end != std::string::npos) {
                body.assign(head.begin() + (long)end + 4, head.end());
                head.resize(end + 2);
                break;
            }
            if (head.size() > 16384) break;
        }
        if (s.stop) {
            ::close(fd);
            return "";
        }
        const Head h = parseHead(head);
        if ((h.status == 301 || h.status == 302 || h.status == 307) && !h.location.empty() && redirects < 3) {
            ::close(fd);
            url = h.location;
            continue;
        }
        if (h.status != 200) {
            ::close(fd);
            return h.status ? "server said " + std::to_string(h.status) : "no answer";
        }
        if (h.contentType.find("mpeg") == std::string::npos && h.contentType.find("mp3") == std::string::npos) {
            ::close(fd);
            return "not an MP3 stream (" + h.contentType + ")";
        }

        // Decode as it arrives.
        mpg123_handle* mh = mpg123_new(nullptr, nullptr);
        if (!mh) {
            ::close(fd);
            return "mpg123 failed";
        }
        mpg123_param(mh, MPG123_ADD_FLAGS, MPG123_QUIET, 0);
        mpg123_format_none(mh);
        mpg123_format(mh, kRate, MPG123_MONO | MPG123_STEREO, MPG123_ENC_SIGNED_16);
        mpg123_open_feed(mh);
        IcyDemux icy(h.metaint);
        std::vector<unsigned char> audio;
        std::vector<unsigned char> pcm(32768);
        bool started = false;
        std::string result = "stream ended";
        int channels = kChannels;
        std::vector<int16_t> stereo;

        auto consume = [&](const unsigned char* p, size_t n) -> bool {
            audio.clear();
            icy.feed(p, n, audio);
            if (icy.hasTitle()) s.setTitle(icy.takeTitle());
            if (audio.empty()) return true;
            mpg123_feed(mh, audio.data(), audio.size());
            for (;;) {
                size_t done = 0;
                const int r = mpg123_read(mh, pcm.data(), pcm.size(), &done);
                if (r == MPG123_NEW_FORMAT) {
                    long rate;
                    int enc;
                    mpg123_getformat(mh, &rate, &channels, &enc);
                    if (rate != kRate) {
                        result = "unsupported sample rate " + std::to_string(rate);
                        return false;
                    }
                    continue;
                }
                if (done) {
                    if (channels == 1) {  // duplicate to stereo
                        const int16_t* m = (const int16_t*)pcm.data();
                        stereo.resize(done);
                        for (size_t i = 0; i < done / 2; ++i) stereo[2 * i] = stereo[2 * i + 1] = m[i];
                        SDL_QueueAudio(s.dev, stereo.data(), (Uint32)(done * 2));
                    } else {
                        SDL_QueueAudio(s.dev, pcm.data(), (Uint32)done);
                    }
                }
                if (r == MPG123_NEED_MORE || r == MPG123_DONE) break;
                if (r != MPG123_OK) {
                    result = std::string("bad MP3 data: ") + mpg123_plain_strerror(r);
                    return false;
                }
            }
            return true;
        };

        bool ok = body.empty() || consume(body.data(), body.size());
        idle = 0;
        while (ok && !s.stop) {
            const uint32_t queued = SDL_GetQueuedAudioSize(s.dev);
            // Start (or resume after running dry) once a second is buffered.
            if (!started && queued >= kStartBuffer) {
                started = true;
                SDL_PauseAudioDevice(s.dev, 0);
                s.set(State::Playing);
            } else if (started && queued == 0) {
                started = false;
                SDL_PauseAudioDevice(s.dev, 1);
                s.set(State::Buffering);
            } else if (!started) {
                s.set(State::Buffering);
            }
            if (queued > kMaxBuffer) {  // far enough ahead: let it play
                s.nap(50);
                continue;
            }
            const ssize_t n = readSome(fd, buf, sizeof buf);
            if (n < 0) {
                result = "connection lost";
                break;
            }
            if (n == 0) {
                if ((idle += kPollMs) > kIdleMs) {
                    result = "stream went silent";
                    break;
                }
                continue;
            }
            idle = 0;
            ok = consume(buf, (size_t)n);
        }
        mpg123_delete(mh);
        ::close(fd);
        return s.stop ? "" : result;
    }
}

void* worker(void* arg) {
    std::shared_ptr<Player::Shared> s = std::move(*static_cast<std::shared_ptr<Player::Shared>*>(arg));
    delete static_cast<std::shared_ptr<Player::Shared>*>(arg);
    for (size_t i = 0; !s->stop; i = (i + 1) % s->urls.size()) {
        const std::string err = playOnce(*s, s->urls[i]);
        if (s->stop) break;
        // Let what's buffered play out, then try the next mirror.
        s->set(State::Retrying, err);
        if (!s->nap(2000)) break;
    }
    return nullptr;
}

// Keeps the title up to date from Rainwave's API: asks again soon after
// each song ends, and every half minute while the API doesn't answer.
void* rainwaveTitles(void* arg) {
    std::shared_ptr<Player::Shared> s = std::move(*static_cast<std::shared_ptr<Player::Shared>*>(arg));
    delete static_cast<std::shared_ptr<Player::Shared>*>(arg);
    int sid = 0;
    for (const std::string& u : s->urls)
        if ((sid = rainwaveSid(u))) break;
    const std::string path = "/api4/info?sid=" + std::to_string(sid);
    while (!s->stop) {
        const https::Response r =
            https::get("rainwave.cc", path, {{"Accept", "application/json"}}, s->caFile, &s->stop, 20);
        if (s->stop) break;
        std::string title;
        long long left = 0;
        int wait = 30;
        if (r.status == 200 && rainwaveNowPlaying(r.body, title, left)) {
            s->setTitle(title);
            // The stream runs a few seconds behind the schedule.
            wait = (int)std::clamp<long long>(left + 5, 5, 600);
        }
        if (!s->nap(wait * 1000)) break;
    }
    return nullptr;
}

}  // namespace

Player::Player() : s_(std::make_shared<Shared>()) {
    static bool inited = [] {
        mpg123_init();  // a no-op on new versions, required on old ones
        return true;
    }();
    (void)inited;
}

Player::~Player() { stop(); }

void Player::play(std::vector<std::string> urls, const std::string& caFile) {
    stop();
    if (urls.empty()) return;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        s_->set(State::Retrying, std::string("no audio: ") + SDL_GetError());
        return;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = kRate;
    want.format = AUDIO_S16SYS;
    want.channels = kChannels;
    want.samples = 2048;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);  // SDL converts if needed
    if (!dev) {
        s_->set(State::Retrying, std::string("no audio: ") + SDL_GetError());
        return;
    }
    s_ = std::make_shared<Shared>();
    s_->urls = std::move(urls);
    s_->dev = dev;
    s_->caFile = caFile;
    s_->set(State::Connecting);
    const bool rainwave = !caFile.empty() && std::any_of(s_->urls.begin(), s_->urls.end(),
                                                         [](const std::string& u) { return rainwaveSid(u) > 0; });

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    auto* holder = new std::shared_ptr<Shared>(s_);
    if (pthread_create(&thread_, &attr, worker, holder) == 0) {
        started_ = true;
    } else {
        delete holder;
        SDL_CloseAudioDevice(dev);
        s_->dev = 0;
        s_->set(State::Retrying, "can't start the player thread");
    }
    if (started_ && rainwave) {
        auto* h = new std::shared_ptr<Shared>(s_);
        if (pthread_create(&titles_, &attr, rainwaveTitles, h) == 0) titlesStarted_ = true;
        else delete h;
    }
    pthread_attr_destroy(&attr);
}

// The thread must be gone before the app exits (hbloader reuses the process).
void Player::stop() {
    if (started_) {
        s_->stop = true;
        pthread_join(thread_, nullptr);  // wakes within kPollMs
        started_ = false;
    }
    if (titlesStarted_) {
        pthread_join(titles_, nullptr);  // https::get gives up soon after stop
        titlesStarted_ = false;
    }
    if (s_->dev) {
        SDL_CloseAudioDevice(s_->dev);
        s_->dev = 0;
    }
    std::lock_guard<std::mutex> lock(s_->m);
    s_->status = Status{};
}

Status Player::status() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->status;
}

std::vector<Station> parseStations(const std::string& text) {
    std::vector<Station> out;
    bool in = false;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        const std::string line = trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') {
            const size_t close = line.rfind(']');
            const std::string name = trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1));
            in = !name.empty();
            if (in) out.push_back({name, "", "", {}});
            continue;
        }
        const size_t eq = line.find('=');
        if (!in || eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        Station& st = out.back();
        if (key == "description") st.description = value;
        else if (key == "source") st.source = value;
        else if (key == "url" && !value.empty()) st.urls.push_back(value);
    }
    std::vector<Station> kept;
    for (auto& st : out)
        if (!st.urls.empty()) kept.push_back(std::move(st));
    return kept;
}

std::string formatStations(const std::vector<Station>& stations) {
    std::string s =
        "# padshell's radio stations, in the order shown. Each [section] is a\n"
        "# station, named after it, with a description=, a source= (who runs it,\n"
        "# shown above the list) and a url= for each mirror, tried in turn.\n"
        "# Streams must be MP3 over plain http://. The radio's menu (+) has\n"
        "# \"reload stations\"; delete this file to get the built-in list back.\n";
    for (const Station& st : stations) {
        s += "\n[" + st.name + "]\n";
        if (!st.description.empty()) s += "description=" + st.description + "\n";
        if (!st.source.empty()) s += "source=" + st.source + "\n";
        for (const auto& u : st.urls) s += "url=" + u + "\n";
    }
    return s;
}

}  // namespace radio
