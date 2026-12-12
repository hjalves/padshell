#include "session.h"

#include <libssh2.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <vector>

namespace ssh {

namespace {
constexpr int kTimeoutSec = 15;   // connecting and each blocking step
constexpr int kPollMs = 20;       // the open session's loop
constexpr int kMaxPasswords = 3;  // as OpenSSH's NumberOfPasswordPrompts
pthread_once_t initOnce = PTHREAD_ONCE_INIT;
}  // namespace

// --- target ------------------------------------------------------------------------

bool Target::parse(const std::string& s, Target& out) {
    Target t;
    std::string rest = s;
    while (!rest.empty() && rest.back() == ' ') rest.pop_back();
    while (!rest.empty() && rest.front() == ' ') rest.erase(0, 1);
    if (size_t at = rest.rfind('@'); at != std::string::npos) {
        t.user = rest.substr(0, at);
        rest = rest.substr(at + 1);
    }
    if (size_t colon = rest.rfind(':'); colon != std::string::npos && rest.find(':') == colon) {
        int port = std::atoi(rest.c_str() + colon + 1);
        if (port <= 0 || port > 65535) return false;
        t.port = port;
        rest = rest.substr(0, colon);
    }
    t.host = rest;
    if (t.host.empty() || t.host.find(' ') != std::string::npos) return false;
    out = t;
    return true;
}

std::string Target::str() const {
    std::string s = user.empty() ? host : user + "@" + host;
    if (port != 22) s += ":" + std::to_string(port);
    return s;
}

// --- shared state ------------------------------------------------------------------

struct Session::Shared {
    std::mutex m;
    std::condition_variable cv;
    Status status;
    bool stop = false;
    // Answers from the app.
    std::optional<bool> trust;
    std::optional<std::string> password;
    // Bytes each way, and the terminal size.
    std::string fromShell, toShell;
    int cols = 80, rows = 24;
    bool resized = false;
    // Set at connect.
    Target target;
    std::string knownHosts;
    std::string pw;  // the password being tried (for keyboard-interactive)

    void set(State st, const std::string& error = "") {
        std::lock_guard<std::mutex> lock(m);
        status.state = st;
        if (!error.empty() || st == State::Open) status.error = error;
    }
};

namespace {

std::string base64(const unsigned char* p, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        s += t[v >> 18 & 63];
        s += t[v >> 12 & 63];
        if (i + 1 < n) s += t[v >> 6 & 63];
        if (i + 2 < n) s += t[v & 63];
    }
    return s;  // unpadded, as OpenSSH shows fingerprints
}

const char* keyTypeName(int type) {
    switch (type) {
        case LIBSSH2_HOSTKEY_TYPE_RSA: return "ssh-rsa";
        case LIBSSH2_HOSTKEY_TYPE_DSS: return "ssh-dss";
#ifdef LIBSSH2_HOSTKEY_TYPE_ECDSA_256
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: return "ecdsa-sha2-nistp256";
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: return "ecdsa-sha2-nistp384";
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: return "ecdsa-sha2-nistp521";
#endif
#ifdef LIBSSH2_HOSTKEY_TYPE_ED25519
        case LIBSSH2_HOSTKEY_TYPE_ED25519: return "ssh-ed25519";
#endif
        default: return "unknown";
    }
}

std::string hostPort(const Target& t) { return t.host + ":" + std::to_string(t.port); }

// The remembered key of host:port, or "" ("host:port type SHA256:..." lines).
std::string knownKey(const std::string& file, const std::string& hp) {
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string h, type, fp;
        if (ls >> h >> type >> fp && h == hp) return fp;
    }
    return "";
}

void rememberKey(const std::string& file, const std::string& hp, const std::string& type, const std::string& fp) {
    std::vector<std::string> keep;
    {
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind(hp + " ", 0) != 0 && !line.empty()) keep.push_back(line);
    }
    std::ofstream out(file, std::ios::trunc);
    for (const auto& l : keep) out << l << '\n';
    out << hp << ' ' << type << ' ' << fp << '\n';
}

int connectTcp(const Target& t, std::string& error) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    std::string host = t.host;
    if (host.size() > 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    if (getaddrinfo(host.c_str(), std::to_string(t.port).c_str(), &hints, &res) != 0 || !res) {
        error = "Could not find the host " + t.host + ".";
        return -1;
    }
    int fd = -1;
    for (addrinfo* a = res; a && fd < 0; a = a->ai_next) {
        fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        timeval tv{kTimeoutSec, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (::connect(fd, a->ai_addr, a->ai_addrlen) != 0) {
            ::close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(res);
    if (fd < 0) error = "Could not connect to " + hostPort(t) + ".";
    return fd;
}

// Keyboard-interactive login: every prompt gets the password (what servers
// that disable plain "password" logins ask for).
LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(kbdint) {
    (void)name, (void)name_len, (void)instruction, (void)instruction_len, (void)prompts;
    auto* s = static_cast<Session::Shared*>(*abstract);
    for (int i = 0; i < num_prompts; ++i) {
        responses[i].text = strdup(s->pw.c_str());
        responses[i].length = (unsigned)s->pw.size();
    }
}

std::string lastError(LIBSSH2_SESSION* session) {
    char* msg = nullptr;
    libssh2_session_last_error(session, &msg, nullptr, 0);
    return msg ? msg : "unknown error";
}

// Everything of one connection that needs closing, closed in order.
struct Conn {
    int fd = -1;
    LIBSSH2_SESSION* session = nullptr;
    LIBSSH2_CHANNEL* channel = nullptr;
    ~Conn() {
        if (channel) {
            libssh2_session_set_blocking(session, 1);
            libssh2_channel_close(channel);
            libssh2_channel_free(channel);
        }
        if (session) {
            libssh2_session_disconnect(session, "bye");
            libssh2_session_free(session);
        }
        if (fd >= 0) ::close(fd);
    }
};

// Waits for the app's answer (or for stop). Returns false on stop.
template <class T>
bool waitFor(Session::Shared& s, std::optional<T>& slot, T& out) {
    std::unique_lock<std::mutex> lock(s.m);
    s.cv.wait(lock, [&] { return s.stop || slot.has_value(); });
    if (s.stop) return false;
    out = *slot;
    slot.reset();
    return true;
}

void run(Session::Shared& s) {
    Conn c;
    std::string error;
    c.fd = connectTcp(s.target, error);
    if (c.fd < 0) return s.set(State::Closed, error);

    c.session = libssh2_session_init_ex(nullptr, nullptr, nullptr, &s);
    if (!c.session) return s.set(State::Closed, "Could not start an SSH session.");
    libssh2_session_set_timeout(c.session, kTimeoutSec * 1000);
    if (libssh2_session_handshake(c.session, c.fd) != 0)
        return s.set(State::Closed, "SSH handshake failed: " + lastError(c.session));

    // The host key, checked against the one remembered (trust on first use).
    size_t keyLen = 0;
    int keyType = 0;
    libssh2_session_hostkey(c.session, &keyLen, &keyType);
    const char* hash = libssh2_hostkey_hash(c.session, LIBSSH2_HOSTKEY_HASH_SHA256);
    if (!hash) return s.set(State::Closed, "The server sent no host key.");
    const std::string fp = "SHA256:" + base64((const unsigned char*)hash, 32);
    const std::string hp = hostPort(s.target), known = knownKey(s.knownHosts, hp);
    if (known != fp) {
        {
            std::lock_guard<std::mutex> lock(s.m);
            s.status.fingerprint = fp;
            s.status.keyType = keyTypeName(keyType);
            s.status.state = known.empty() ? State::NewHostKey : State::ChangedHostKey;
        }
        bool trust = false;
        if (!waitFor(s, s.trust, trust)) return;
        if (!trust) return s.set(State::Closed, "Host key not trusted.");
        rememberKey(s.knownHosts, hp, keyTypeName(keyType), fp);
    }

    // Log in: no password needed, or up to three passwords.
    const std::string& user = s.target.user;
    const char* methods = libssh2_userauth_list(c.session, user.c_str(), (unsigned)user.size());
    if (!methods && !libssh2_userauth_authenticated(c.session))
        return s.set(State::Closed, "Login failed: " + lastError(c.session));
    if (methods) {
        const bool password = std::strstr(methods, "password"), kbd = std::strstr(methods, "keyboard-interactive");
        if (!password && !kbd)
            return s.set(State::Closed, std::string("The server doesn't accept passwords (it takes: ") + methods + ").");
        for (int attempt = 1;; ++attempt) {
            {
                std::lock_guard<std::mutex> lock(s.m);
                s.status.state = State::NeedPassword;
                s.status.attempts = attempt - 1;
            }
            std::string pw;
            if (!waitFor(s, s.password, pw)) return;
            s.set(State::Connecting);
            s.pw = pw;
            int rc = password ? libssh2_userauth_password(c.session, user.c_str(), pw.c_str())
                              : libssh2_userauth_keyboard_interactive(c.session, user.c_str(), kbdint);
            s.pw.clear();
            if (rc == 0) break;
            if (attempt >= kMaxPasswords) return s.set(State::Closed, "Permission denied.");
            std::lock_guard<std::mutex> lock(s.m);
            s.status.error = "Permission denied, please try again.";
        }
    }

    // A shell on a pseudo-terminal of the screen's size.
    int cols, rows;
    {
        std::lock_guard<std::mutex> lock(s.m);
        cols = s.cols, rows = s.rows;
        s.resized = false;
    }
    c.channel = libssh2_channel_open_session(c.session);
    if (!c.channel) return s.set(State::Closed, "Could not open a channel: " + lastError(c.session));
    if (libssh2_channel_request_pty_ex(c.channel, "xterm-256color", 14, nullptr, 0, cols, rows, 0, 0) != 0)
        return s.set(State::Closed, "The server refused a terminal: " + lastError(c.session));
    if (libssh2_channel_shell(c.channel) != 0) return s.set(State::Closed, "The server refused a shell: " + lastError(c.session));
    s.set(State::Open);

    // Pump bytes both ways until the shell ends or the app closes us.
    libssh2_session_set_blocking(c.session, 0);
    std::string pending;  // typed bytes not yet accepted by libssh2
    char buf[16384];
    for (;;) {
        bool resize = false;
        {
            std::lock_guard<std::mutex> lock(s.m);
            if (s.stop) return;
            pending += s.toShell;
            s.toShell.clear();
            if (s.resized) {
                resize = true;
                s.resized = false;
                cols = s.cols, rows = s.rows;
            }
        }
        if (resize) libssh2_channel_request_pty_size(c.channel, cols, rows);  // EAGAIN: lost, the next resize fixes it
        while (!pending.empty()) {
            ssize_t n = libssh2_channel_write(c.channel, pending.data(), pending.size());
            if (n == LIBSSH2_ERROR_EAGAIN) break;
            if (n < 0) return s.set(State::Closed, "Connection lost: " + lastError(c.session));
            pending.erase(0, (size_t)n);
        }
        std::string got;
        for (int stream = 0; stream < 2; ++stream) {
            for (;;) {
                ssize_t n = libssh2_channel_read_ex(c.channel, stream, buf, sizeof buf);
                if (n > 0) {
                    got.append(buf, (size_t)n);
                    continue;
                }
                if (n == 0 || n == LIBSSH2_ERROR_EAGAIN) break;
                return s.set(State::Closed, "Connection lost: " + lastError(c.session));
            }
        }
        if (!got.empty()) {
            std::lock_guard<std::mutex> lock(s.m);
            s.fromShell += got;
        }
        if (libssh2_channel_eof(c.channel)) return s.set(State::Closed, "");
        if (got.empty()) {  // nothing came: wait for the socket a little
            fd_set rd;
            FD_ZERO(&rd);
            FD_SET(c.fd, &rd);
            timeval tv{0, kPollMs * 1000};
            select(c.fd + 1, &rd, nullptr, nullptr, &tv);
        }
    }
}

void* worker(void* arg) {
    auto* holder = static_cast<std::shared_ptr<Session::Shared>*>(arg);
    std::shared_ptr<Session::Shared> s = *holder;
    delete holder;
    pthread_once(&initOnce, [] { libssh2_init(0); });
    run(*s);
    std::lock_guard<std::mutex> lock(s->m);
    if (s->status.state != State::Closed) s->status.state = State::Closed;
    return nullptr;
}

}  // namespace

// --- the app's side ----------------------------------------------------------------

Session::Session() : s_(std::make_shared<Shared>()) {}

Session::~Session() { close(); }

void Session::connect(const Target& target, const std::string& knownHosts, int cols, int rows) {
    close();
    s_ = std::make_shared<Shared>();
    s_->target = target;
    s_->knownHosts = knownHosts;
    s_->cols = cols;
    s_->rows = rows;
    s_->status.state = State::Connecting;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    auto* holder = new std::shared_ptr<Shared>(s_);
    if (pthread_create(&thread_, &attr, worker, holder) == 0) {
        started_ = true;
    } else {
        delete holder;
        s_->status.state = State::Closed;
        s_->status.error = "Could not start the connection thread.";
    }
    pthread_attr_destroy(&attr);
}

// The thread must be gone before padshell exits (hbloader reuses the process).
void Session::close() {
    if (!started_) return;
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->stop = true;
    }
    s_->cv.notify_all();
    pthread_join(thread_, nullptr);  // a blocking step ends within kTimeoutSec
    started_ = false;
}

void Session::trustHostKey(bool trust) {
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->trust = trust;
        s_->status.state = State::Connecting;
    }
    s_->cv.notify_all();
}

void Session::password(const std::string& pw) {
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->password = pw;
        s_->status.state = State::Connecting;
    }
    s_->cv.notify_all();
}

void Session::write(const std::string& bytes) {
    std::lock_guard<std::mutex> lock(s_->m);
    s_->toShell += bytes;
}

std::string Session::read() {
    std::lock_guard<std::mutex> lock(s_->m);
    std::string out;
    out.swap(s_->fromShell);
    return out;
}

void Session::resize(int cols, int rows) {
    std::lock_guard<std::mutex> lock(s_->m);
    if (s_->cols == cols && s_->rows == rows) return;
    s_->cols = cols;
    s_->rows = rows;
    s_->resized = true;
}

Status Session::status() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->status;
}

}  // namespace ssh
