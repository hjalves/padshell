#include "netload.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace netload {

namespace {
constexpr int kClientPort = 28771;           // NXLINK_CLIENT_PORT: where "bootnx" goes
constexpr uint32_t kMaxChunk = 64 * 1024;    // nxlink sends 16 KiB chunks
constexpr uint32_t kMaxName = 255;
constexpr uint32_t kMaxArgs = 2048;
constexpr int kPollMs = 250;                 // how often a waiting thread checks for stop
constexpr int kIdleMs = 15000;               // a silent sender is given up on after this
constexpr int kRefreshMs = 30000;            // idle sockets are opened afresh this often
constexpr int kRetryMs = 1000;               // after a failed reopen, try again this soon
}  // namespace

struct Listener::Shared {
    std::function<std::string(const std::string&)> target;
    int tcp = -1, udp = -1;
    int port = 0;           // the TCP port, once bound (kept on reopening)
    bool ping = false;      // answer nxlink's UDP ping (on nxlink's own port)
    std::atomic<bool> stop{false};

    std::mutex m;
    Progress progress;
    std::vector<Event> events;
};

namespace {

void closeFd(int& fd) {
    if (fd >= 0) ::close(fd);
    fd = -1;
}

void closeSockets(Listener::Shared& s) {
    closeFd(s.tcp);
    closeFd(s.udp);
}

// Opens the TCP socket on s.port (0: any free port, then kept) and, if
// wanted, the UDP one for the ping. False with `err` when TCP can't listen.
bool openSockets(Listener::Shared& s, std::string& err) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)s.port);
    s.tcp = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    if (s.tcp >= 0) setsockopt(s.tcp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (s.tcp < 0 || ::bind(s.tcp, (sockaddr*)&addr, sizeof addr) != 0 || ::listen(s.tcp, 2) != 0) {
        err = std::string("can't listen on port ") + std::to_string(s.port) + ": " + std::strerror(errno);
        closeFd(s.tcp);
        return false;
    }
    socklen_t len = sizeof addr;
    getsockname(s.tcp, (sockaddr*)&addr, &len);
    s.port = ntohs(addr.sin_port);
    if (s.ping) {
        s.udp = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s.udp >= 0 && ::bind(s.udp, (sockaddr*)&addr, sizeof addr) != 0) closeFd(s.udp);
    }
    return true;
}

// Waits until `fd` is readable, checking for stop. False on stop or timeout.
bool waitReadable(int fd, Listener::Shared& s, std::string& err) {
    for (int idle = 0; !s.stop; idle += kPollMs) {
        if (idle >= kIdleMs) {
            err = "timed out";
            return false;
        }
        pollfd p{fd, POLLIN, 0};
        const int n = ::poll(&p, 1, kPollMs);
        if (n > 0) return true;
        if (n < 0 && errno != EINTR) {
            err = std::string("poll: ") + std::strerror(errno);
            return false;
        }
    }
    err = "stopped";
    return false;
}

bool recvAll(int fd, void* buf, size_t len, Listener::Shared& s, std::string& err) {
    auto* p = static_cast<unsigned char*>(buf);
    while (len) {
        if (!waitReadable(fd, s, err)) return false;
        const ssize_t n = ::recv(fd, p, len, 0);
        if (n == 0) {
            err = "connection closed";
            return false;
        }
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            err = std::string("recv: ") + std::strerror(errno);
            return false;
        }
        p += n;
        len -= (size_t)n;
    }
    return true;
}

bool recvU32(int fd, uint32_t& v, Listener::Shared& s, std::string& err) {
    unsigned char b[4];
    if (!recvAll(fd, b, 4, s, err)) return false;
    v = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;  // little-endian
    return true;
}

bool sendI32(int fd, int32_t v) {
    const uint32_t u = (uint32_t)v;
    const unsigned char b[4] = {(unsigned char)u, (unsigned char)(u >> 8), (unsigned char)(u >> 16),
                                (unsigned char)(u >> 24)};
    size_t off = 0;
    while (off < 4) {
        const ssize_t n = ::send(fd, b + off, 4 - off, MSG_NOSIGNAL);
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

// "dir/sub/name.nro" or "dir\name.nro" -> "name.nro"; "" when nothing usable.
std::string plainName(const std::string& sent) {
    const size_t slash = sent.find_last_of("/\\");
    std::string n = slash == std::string::npos ? sent : sent.substr(slash + 1);
    if (n == "." || n == "..") n.clear();
    for (char c : n)
        if ((unsigned char)c < 0x20 || c == ':') return "";
    return n;
}

// One nxlink connection, start to finish.
Event receive(int fd, Listener::Shared& s) {
    Event ev;
    std::string& err = ev.error;
    uint32_t nameLen = 0, fileLen = 0;
    if (!recvU32(fd, nameLen, s, err)) return ev;
    if (nameLen == 0 || nameLen > kMaxName) {
        err = "bad file name length";
        return ev;
    }
    std::string sent(nameLen, '\0');
    if (!recvAll(fd, sent.data(), nameLen, s, err) || !recvU32(fd, fileLen, s, err)) return ev;
    ev.name = plainName(sent);
    if (ev.name.empty()) ev.name = sent;

    const std::string path = plainName(sent).empty() ? "" : s.target(ev.name);
    if (path.empty()) {
        sendI32(fd, -3);  // hbmenu's "not recognised" answer
        err = "refused " + ev.name;
        return ev;
    }
    const std::string part = path + ".part";
    FILE* f = std::fopen(part.c_str(), "wb");
    if (!sendI32(fd, f ? 0 : -1) || !f) {
        if (f) std::fclose(f);
        std::remove(part.c_str());
        if (err.empty()) err = f ? "send failed" : "can't write " + part;
        return ev;
    }
    std::vector<char> fbuf(128 * 1024);  // SD card writes like big blocks
    std::setvbuf(f, fbuf.data(), _IOFBF, fbuf.size());
    {
        std::lock_guard<std::mutex> lock(s.m);
        s.progress = Progress{true, ev.name, 0, fileLen};
    }

    // The file: chunks of (u32 length, zlib data) until the stream ends.
    z_stream z{};
    bool ok = inflateInit(&z) == Z_OK;
    if (!ok) err = "zlib init failed";
    std::vector<unsigned char> in(kMaxChunk), out(64 * 1024);
    size_t total = 0;
    int zr = Z_OK;
    while (ok && zr != Z_STREAM_END) {
        uint32_t chunk = 0;
        if (!recvU32(fd, chunk, s, err)) { ok = false; break; }
        if (chunk == 0 || chunk > kMaxChunk) {
            err = "bad chunk size";
            ok = false;
            break;
        }
        if (!recvAll(fd, in.data(), chunk, s, err)) { ok = false; break; }
        z.next_in = in.data();
        z.avail_in = chunk;
        do {
            z.next_out = out.data();
            z.avail_out = (uInt)out.size();
            zr = inflate(&z, Z_NO_FLUSH);
            if (zr != Z_OK && zr != Z_STREAM_END && zr != Z_BUF_ERROR) {
                err = "corrupt data";
                ok = false;
                break;
            }
            const size_t have = out.size() - z.avail_out;
            if (total + have > fileLen) {
                err = "more data than announced";
                ok = false;
                break;
            }
            if (have && std::fwrite(out.data(), 1, have, f) != have) {
                err = "write failed (SD card full?)";
                ok = false;
                break;
            }
            total += have;
        } while (z.avail_out == 0 && zr != Z_STREAM_END);
        std::lock_guard<std::mutex> lock(s.m);
        s.progress.done = total;
    }
    inflateEnd(&z);
    if (ok && total != fileLen) {
        err = "file incomplete";
        ok = false;
    }
    if (std::fclose(f) != 0 && ok) {
        err = "write failed (SD card full?)";
        ok = false;
    }

    // The command line: u32 length, then NUL-separated arguments.
    uint32_t argLen = 0;
    if (ok && (!sendI32(fd, 0) || !recvU32(fd, argLen, s, err))) {
        if (err.empty()) err = "send failed";
        ok = false;
    }
    if (ok && argLen > 0) {
        if (argLen > kMaxArgs) {
            err = "command line too long";
            ok = false;
        } else {
            std::string a(argLen, '\0');
            ok = recvAll(fd, a.data(), argLen, s, err);
            for (size_t i = 0; ok && i < a.size();) {
                const size_t end = a.find('\0', i);
                ev.args.push_back(a.substr(i, end == std::string::npos ? std::string::npos : end - i));
                if (end == std::string::npos) break;
                i = end + 1;
            }
        }
    }

    if (ok) {
        std::remove(path.c_str());  // rename won't replace a file on the Switch
        if (std::rename(part.c_str(), path.c_str()) != 0) {
            err = "can't rename " + part;
            ok = false;
        }
    }
    if (!ok) std::remove(part.c_str());
    ev.ok = ok;
    if (ok) ev.path = path;
    return ev;
}

void answerPing(int udp) {
    char buf[64];
    sockaddr_in from{};
    socklen_t len = sizeof from;
    const ssize_t n = ::recvfrom(udp, buf, sizeof buf, 0, (sockaddr*)&from, &len);
    if (n >= 6 && std::memcmp(buf, "nxboot", 6) == 0) {
        from.sin_family = AF_INET;
        from.sin_port = htons(kClientPort);
        ::sendto(udp, "bootnx", 6, 0, (sockaddr*)&from, sizeof from);
    }
}

// The sockets can die under the listener: on a Switch, sleep takes the
// network away, and they may not even report it. So they're opened afresh
// on any error, and every kRefreshMs while idle as well.
void* worker(void* arg) {
    std::shared_ptr<Listener::Shared> s = std::move(*static_cast<std::shared_ptr<Listener::Shared>*>(arg));
    delete static_cast<std::shared_ptr<Listener::Shared>*>(arg);
    int idleMs = 0;
    std::string why;      // set: reopen now, for this reason
    std::string lastErr;  // why the last reopen failed, logged once
    while (!s->stop) {
        if (!why.empty() || s->tcp < 0 || idleMs >= kRefreshMs) {
            if (!why.empty()) std::printf("nxlink listener: %s, opening its sockets again\n", why.c_str());
            closeSockets(*s);
            std::string err;
            if (!openSockets(*s, err)) {
                if (err != lastErr) std::printf("nxlink listener: %s; trying again\n", err.c_str());
                lastErr = err;
                for (int t = 0; t < kRetryMs && !s->stop; t += 50) usleep(50 * 1000);  // a pause
                continue;
            }
            if (!lastErr.empty()) std::printf("nxlink listener: listening again\n");
            lastErr.clear();
            why.clear();
            idleMs = 0;
        }
        pollfd p[2] = {{s->tcp, POLLIN, 0}, {s->udp, POLLIN, 0}};
        const int n = ::poll(p, s->udp >= 0 ? 2 : 1, kPollMs);
        if (n == 0) {
            idleMs += kPollMs;
            continue;
        }
        if (n < 0) {
            if (errno != EINTR) why = std::string("poll: ") + std::strerror(errno);
            continue;
        }
        const short bad = POLLERR | POLLHUP | POLLNVAL;
        if (s->udp >= 0 && (p[1].revents & bad)) closeFd(s->udp);  // the ping is optional
        if (s->udp >= 0 && (p[1].revents & POLLIN)) answerPing(s->udp);
        if (p[0].revents & bad) {
            why = "socket error";
            continue;
        }
        if (!(p[0].revents & POLLIN)) continue;
        sockaddr_in from{};
        socklen_t len = sizeof from;
        int fd = ::accept(s->tcp, (sockaddr*)&from, &len);
        if (fd < 0) {
            if (errno != EINTR && errno != EAGAIN && errno != ECONNABORTED)
                why = std::string("accept: ") + std::strerror(errno);
            continue;
        }
        Event ev = receive(fd, *s);
        ev.host = from.sin_addr.s_addr;
        closeFd(fd);
        idleMs = 0;
        std::lock_guard<std::mutex> lock(s->m);
        s->progress = Progress{};
        if (!s->stop) s->events.push_back(std::move(ev));
    }
    return nullptr;
}

}  // namespace

Listener::Listener(std::function<std::string(const std::string&)> target, int port)
    : s_(std::make_shared<Shared>()) {
    s_->target = std::move(target);
    s_->port = port;
    s_->ping = port != 0;  // the ping only makes sense on nxlink's own port
    if (!openSockets(*s_, error_)) return;
    port_ = s_->port;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    auto* holder = new std::shared_ptr<Shared>(s_);
    if (pthread_create(&thread_, &attr, worker, holder) == 0) {
        started_ = true;
    } else {
        delete holder;
        error_ = "can't start the listener thread";
        closeSockets(*s_);
    }
    pthread_attr_destroy(&attr);
}

Listener::~Listener() {
    if (!s_) return;
    s_->stop = true;
    if (started_) pthread_join(thread_, nullptr);  // wakes within kPollMs (or kRetryMs)
    closeSockets(*s_);
}

// Shuts the listening socket down under the worker, as a dead network would
// (tests only: it races a reopen, which an idle test listener isn't doing).
void Listener::breakForTest() { ::shutdown(s_->tcp, SHUT_RDWR); }

Progress Listener::progress() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->progress;
}

std::optional<Event> Listener::poll() {
    std::lock_guard<std::mutex> lock(s_->m);
    if (s_->events.empty()) return std::nullopt;
    Event e = std::move(s_->events.front());
    s_->events.erase(s_->events.begin());
    return e;
}

}  // namespace netload
