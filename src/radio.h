// Internet radio: plays an Icecast/SHOUTcast MP3 stream over plain HTTP.
// A worker thread connects, strips the ICY metadata (the "now playing"
// title) out of the stream, decodes the MP3 with libmpg123 and queues the
// audio on an SDL audio device, reconnecting (to the next mirror) when the
// stream drops. Playback goes on while other apps are in front.
#pragma once
#include <SDL.h>
#include <pthread.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace radio {

// --- stream parsing, separate so it can be tested ---

// An HTTP response head ("HTTP/1.0 200 OK\r\n...\r\n\r\n").
struct Head {
    int status = 0;
    std::string location;     // for redirects
    std::string contentType;
    int metaint = 0;          // icy-metaint: audio bytes between metadata blocks
    std::string name;         // icy-name
};
Head parseHead(const std::string& head);

// "StreamTitle='Artist - Title';StreamUrl='';" -> "Artist - Title".
std::string streamTitle(const std::string& meta);
// Text from a stream made UTF-8: Windows-1252 converted, and UTF-8 that
// was encoded twice ("Ã¡" for "á") undone.
std::string fixEncoding(const std::string& s);

// Splits a stream with ICY metadata into audio and metadata. Feed it the
// bytes as they arrive; audio goes to `audio`, and each complete metadata
// block's title (when not empty) is returned by `title()` once.
class IcyDemux {
public:
    explicit IcyDemux(int metaint) : metaint_(metaint), left_(metaint) {}
    void feed(const unsigned char* p, size_t n, std::vector<unsigned char>& audio);
    bool hasTitle() const { return hasTitle_; }
    std::string takeTitle() {
        hasTitle_ = false;
        return title_;
    }

private:
    int metaint_;       // 0: no metadata in this stream
    size_t left_;       // audio bytes before the next metadata length byte
    size_t metaLeft_ = 0;
    bool inMeta_ = false;
    std::string meta_, title_;
    bool hasTitle_ = false;
};

// --- Rainwave ---
// Rainwave's streams carry no titles (an empty StreamTitle), so for them the
// player asks Rainwave's API instead (https://rainwave.cc/api4/info?sid=N).

// The Rainwave channel (sid) a stream URL plays, or 0 when it isn't Rainwave's:
// ".../game.mp3" 1, ocremix 2, covers 3, chiptune 4, all 5, chill 6.
int rainwaveSid(const std::string& url);

// From an /api4/info answer: the current song as "Album - Title" and the
// seconds until it ends (by the server's clock). False when it has none.
bool rainwaveNowPlaying(const std::string& json, std::string& title, long long& secondsLeft);

// --- stations ---

struct Station {
    std::string name, description;
    std::string source;             // who runs it, shown above the list
    std::vector<std::string> urls;  // mirrors, tried in turn
};

// The station list's file (stations.ini): a [section] per station, named
// after it, in the order shown, with description=, source= and one url= per
// mirror. Blank lines and lines starting with # or ; are skipped, and so is
// a station with no url.
std::vector<Station> parseStations(const std::string& text);
std::string formatStations(const std::vector<Station>& stations);

// --- the player ---

enum class State { Stopped, Connecting, Buffering, Playing, Retrying };

struct Status {
    State state = State::Stopped;
    std::string title;  // now playing, from the stream
    std::string error;  // last problem, shown while retrying
};

class Player {
public:
    Player();
    ~Player();  // stops: joins the thread and closes the audio device
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Plays the first URL that works, moving to the next one when a stream
    // fails. Replaces whatever is playing.
    // `caFile` checks HTTPS answers (titles from an API, for Rainwave).
    void play(std::vector<std::string> urls, const std::string& caFile = "");
    void stop();
    bool playing() const { return started_; }
    Status status() const;

    struct Shared;

private:
    std::shared_ptr<Shared> s_;
    pthread_t thread_{}, titles_{};
    bool started_ = false, titlesStarted_ = false;
};

}  // namespace radio
