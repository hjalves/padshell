#include "session.h"

#include <libssh2.h>
#include <libssh2_sftp.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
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
    // SFTP instead of a shell: requests waiting, replies not yet taken.
    bool sftp = false;
    std::deque<FileRequest> requests;
    std::vector<FileReply> replies;
    int nextId = 1, unanswered = 0;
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
    LIBSSH2_SFTP* sftp = nullptr;
    ~Conn() {
        if (sftp) libssh2_sftp_shutdown(sftp);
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

// Connects and logs in: the TCP connection, the handshake, the host key
// (asking the app when it's new or changed) and the password. False when it
// failed (the state says why) or the app gave up.
bool login(Session::Shared& s, Conn& c) {
    std::string error;
    c.fd = connectTcp(s.target, error);
    if (c.fd < 0) return s.set(State::Closed, error), false;

    c.session = libssh2_session_init_ex(nullptr, nullptr, nullptr, &s);
    if (!c.session) return s.set(State::Closed, "Could not start an SSH session."), false;
    libssh2_session_set_timeout(c.session, kTimeoutSec * 1000);
    if (libssh2_session_handshake(c.session, c.fd) != 0)
        return s.set(State::Closed, "SSH handshake failed: " + lastError(c.session)), false;

    // The host key, checked against the one remembered (trust on first use).
    size_t keyLen = 0;
    int keyType = 0;
    libssh2_session_hostkey(c.session, &keyLen, &keyType);
    const char* hash = libssh2_hostkey_hash(c.session, LIBSSH2_HOSTKEY_HASH_SHA256);
    if (!hash) return s.set(State::Closed, "The server sent no host key."), false;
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
        if (!waitFor(s, s.trust, trust)) return false;
        if (!trust) return s.set(State::Closed, "Host key not trusted."), false;
        rememberKey(s.knownHosts, hp, keyTypeName(keyType), fp);
    }

    // Log in: no password needed, or up to three passwords.
    const std::string& user = s.target.user;
    const char* methods = libssh2_userauth_list(c.session, user.c_str(), (unsigned)user.size());
    if (!methods && !libssh2_userauth_authenticated(c.session))
        return s.set(State::Closed, "Login failed: " + lastError(c.session)), false;
    if (methods) {
        const bool password = std::strstr(methods, "password"), kbd = std::strstr(methods, "keyboard-interactive");
        if (!password && !kbd)
            return s.set(State::Closed, std::string("The server doesn't accept passwords (it takes: ") + methods + ")."),
                   false;
        for (int attempt = 1;; ++attempt) {
            {
                std::lock_guard<std::mutex> lock(s.m);
                s.status.state = State::NeedPassword;
                s.status.attempts = attempt - 1;
            }
            std::string pw;
            if (!waitFor(s, s.password, pw)) return false;
            s.set(State::Connecting);
            s.pw = pw;
            int rc = password ? libssh2_userauth_password(c.session, user.c_str(), pw.c_str())
                              : libssh2_userauth_keyboard_interactive(c.session, user.c_str(), kbdint);
            s.pw.clear();
            if (rc == 0) break;
            if (attempt >= kMaxPasswords) return s.set(State::Closed, "Permission denied."), false;
            std::lock_guard<std::mutex> lock(s.m);
            s.status.error = "Permission denied, please try again.";
        }
    }
    return true;
}

// A shell on a pseudo-terminal, its bytes pumped both ways.
void runShell(Session::Shared& s, Conn& c) {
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

// --- SFTP ------------------------------------------------------------------------------

// Whether the last error lost the connection (rather than refused one request).
bool connectionLost(LIBSSH2_SESSION* session) {
    switch (libssh2_session_last_errno(session)) {
        case LIBSSH2_ERROR_SOCKET_SEND:
        case LIBSSH2_ERROR_SOCKET_RECV:
        case LIBSSH2_ERROR_SOCKET_DISCONNECT:
        case LIBSSH2_ERROR_SOCKET_TIMEOUT:
        case LIBSSH2_ERROR_TIMEOUT: return true;
        default: return false;
    }
}

// The reason an SFTP call failed, as a sentence.
std::string sftpError(Conn& c, FileOp op) {
    if (libssh2_session_last_errno(c.session) != LIBSSH2_ERROR_SFTP_PROTOCOL) {
        if (connectionLost(c.session)) return "Connection lost: " + lastError(c.session);
        return lastError(c.session);
    }
    switch (libssh2_sftp_last_error(c.sftp)) {
        case LIBSSH2_FX_NO_SUCH_FILE:
        case LIBSSH2_FX_NO_SUCH_PATH: return "There's no such file or folder.";
        case LIBSSH2_FX_PERMISSION_DENIED:
        case LIBSSH2_FX_WRITE_PROTECT: return "Permission denied.";
        case LIBSSH2_FX_FILE_ALREADY_EXISTS: return "That name is already taken.";
        case LIBSSH2_FX_DIR_NOT_EMPTY: return "The folder isn't empty.";
        case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM:
        case LIBSSH2_FX_QUOTA_EXCEEDED: return "The server is out of space.";
        case LIBSSH2_FX_FAILURE:
            if (op == FileOp::Rmdir) return "Could not delete everything in the folder.";
            if (op == FileOp::Mkdir) return "Could not make the folder: the name may be taken.";
            return "The server refused.";
        default: return "The server refused (SFTP error " + std::to_string(libssh2_sftp_last_error(c.sftp)) + ").";
    }
}

std::string joinPath(const std::string& dir, const std::string& name) {
    return dir.empty() || dir.back() == '/' ? dir + name : dir + "/" + name;
}

// Deletes a folder and everything in it, never following links (a link is
// deleted, not what it points to). False on the first failure, with the
// SFTP error left for sftpError().
bool removeTree(LIBSSH2_SFTP* sftp, const std::string& path, int depth = 0) {
    if (depth > 64) return false;
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_opendir(sftp, path.c_str());
    if (!h) return false;
    std::vector<std::string> names;
    char name[512];
    LIBSSH2_SFTP_ATTRIBUTES a{};
    for (;;) {
        const int n = libssh2_sftp_readdir(h, name, sizeof name, &a);
        if (n <= 0) break;
        const std::string nm(name, (size_t)n);
        if (nm != "." && nm != "..") names.push_back(nm);
    }
    libssh2_sftp_closedir(h);
    for (const std::string& nm : names) {
        const std::string p = joinPath(path, nm);
        LIBSSH2_SFTP_ATTRIBUTES st{};
        if (libssh2_sftp_lstat(sftp, p.c_str(), &st) != 0) return false;
        const bool dir = (st.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(st.permissions);
        if (dir ? !removeTree(sftp, p, depth + 1) : libssh2_sftp_unlink(sftp, p.c_str()) != 0) return false;
    }
    return libssh2_sftp_rmdir(sftp, path.c_str()) == 0;
}

// Carries out one request (blocking, each step within the session timeout).
FileReply doFile(Conn& c, const FileRequest& r) {
    FileReply rep;
    rep.op = r.op;
    rep.id = r.id;
    rep.path = r.path;
    rep.to = r.to;
    auto fail = [&] {
        rep.ok = false;
        rep.error = sftpError(c, r.op);
        return rep;
    };
    LIBSSH2_SFTP* sftp = c.sftp;
    switch (r.op) {
        case FileOp::Home: {
            char buf[1024];
            const int n = libssh2_sftp_realpath(sftp, ".", buf, sizeof buf);
            if (n <= 0) return fail();
            rep.path.assign(buf, (size_t)n);
            break;
        }
        case FileOp::List: {
            LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_opendir(sftp, r.path.c_str());
            if (!h) return fail();
            char name[1024], longentry[1024];
            for (;;) {
                LIBSSH2_SFTP_ATTRIBUTES a{};
                const int n = libssh2_sftp_readdir_ex(h, name, sizeof name, longentry, sizeof longentry, &a);
                if (n == 0) break;
                if (n < 0) {
                    libssh2_sftp_closedir(h);
                    return fail();
                }
                Entry e;
                e.name.assign(name, (size_t)n);
                if (e.name == "." || e.name == "..") continue;
                if (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) {
                    e.perms = (unsigned)a.permissions;
                    e.dir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
                    e.link = LIBSSH2_SFTP_S_ISLNK(a.permissions);
                }
                if (a.flags & LIBSSH2_SFTP_ATTR_SIZE) e.size = a.filesize;
                if (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) e.mtime = (int64_t)a.mtime;
                rep.entries.push_back(e);
            }
            libssh2_sftp_closedir(h);
            // Links: a folder if what they point to is one.
            for (Entry& e : rep.entries) {
                if (!e.link) continue;
                LIBSSH2_SFTP_ATTRIBUTES a{};
                if (libssh2_sftp_stat(sftp, joinPath(r.path, e.name).c_str(), &a) == 0 &&
                    (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)) {
                    e.dir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
                    if (a.flags & LIBSSH2_SFTP_ATTR_SIZE) e.size = a.filesize;
                }
            }
            break;
        }
        case FileOp::Read: {
            LIBSSH2_SFTP_ATTRIBUTES a{};
            if (libssh2_sftp_stat(sftp, r.path.c_str(), &a) != 0) return fail();
            if ((a.flags & LIBSSH2_SFTP_ATTR_SIZE) && a.filesize > kMaxReadBytes) {
                rep.error = "It's too large to open here (" + std::to_string(a.filesize >> 20) + " MB; up to " +
                            std::to_string(kMaxReadBytes >> 20) + " MB).";
                return rep;
            }
            LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_open(sftp, r.path.c_str(), LIBSSH2_FXF_READ, 0);
            if (!h) return fail();
            char buf[32768];
            for (;;) {
                const ssize_t n = libssh2_sftp_read(h, buf, sizeof buf);
                if (n == 0) break;
                if (n < 0) {
                    libssh2_sftp_close(h);
                    return fail();
                }
                rep.data.append(buf, (size_t)n);
                if (rep.data.size() > kMaxReadBytes) {
                    libssh2_sftp_close(h);
                    rep.data.clear();
                    rep.error = "It's too large to open here.";
                    return rep;
                }
            }
            libssh2_sftp_close(h);
            break;
        }
        case FileOp::Write: {
            // Mode 0644 applies only to a new file; an existing one keeps its own.
            LIBSSH2_SFTP_HANDLE* h =
                libssh2_sftp_open(sftp, r.path.c_str(), LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                                  LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR | LIBSSH2_SFTP_S_IRGRP | LIBSSH2_SFTP_S_IROTH);
            if (!h) return fail();
            size_t done = 0;
            while (done < r.data.size()) {
                const ssize_t n = libssh2_sftp_write(h, r.data.data() + done, r.data.size() - done);
                if (n < 0) {
                    libssh2_sftp_close(h);
                    return fail();
                }
                done += (size_t)n;
            }
            if (libssh2_sftp_close(h) != 0) return fail();
            break;
        }
        case FileOp::Mkdir:
            if (libssh2_sftp_mkdir(sftp, r.path.c_str(), 0755) != 0) return fail();
            break;
        case FileOp::Rename: {
            // Never over something: check the new name is free first.
            LIBSSH2_SFTP_ATTRIBUTES a{};
            if (libssh2_sftp_lstat(sftp, r.to.c_str(), &a) == 0) {
                rep.error = "That name is already taken.";
                return rep;
            }
            if (libssh2_sftp_rename_ex(sftp, r.path.c_str(), (unsigned)r.path.size(), r.to.c_str(), (unsigned)r.to.size(),
                                       LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE) != 0)
                return fail();
            break;
        }
        case FileOp::Remove:
            if (libssh2_sftp_unlink(sftp, r.path.c_str()) != 0) return fail();
            break;
        case FileOp::Rmdir:
            if (!removeTree(sftp, r.path)) return fail();
            break;
    }
    rep.ok = true;
    return rep;
}

// SFTP: answers the app's requests in order until it closes us; idle, it
// keeps the connection alive.
void runSftp(Session::Shared& s, Conn& c) {
    c.sftp = libssh2_sftp_init(c.session);
    if (!c.sftp) return s.set(State::Closed, "The server doesn't offer SFTP: " + lastError(c.session));
    libssh2_keepalive_config(c.session, 1, 30);
    s.set(State::Open);
    for (;;) {
        FileRequest r;
        {
            std::unique_lock<std::mutex> lock(s.m);
            s.cv.wait_for(lock, std::chrono::seconds(10), [&] { return s.stop || !s.requests.empty(); });
            if (s.stop) return;
            if (s.requests.empty()) {
                lock.unlock();
                int next = 0;
                if (libssh2_keepalive_send(c.session, &next) != 0)
                    return s.set(State::Closed, "Connection lost: " + lastError(c.session));
                continue;
            }
            r = std::move(s.requests.front());
            s.requests.pop_front();
        }
        FileReply rep = doFile(c, r);
        const bool lost = !rep.ok && connectionLost(c.session);
        rep.lost = lost;
        {
            std::lock_guard<std::mutex> lock(s.m);
            s.replies.push_back(std::move(rep));
            --s.unanswered;
        }
        if (lost) return s.set(State::Closed, "Connection lost: " + lastError(c.session));
    }
}

void* worker(void* arg) {
    auto* holder = static_cast<std::shared_ptr<Session::Shared>*>(arg);
    std::shared_ptr<Session::Shared> s = *holder;
    delete holder;
    pthread_once(&initOnce, [] { libssh2_init(0); });
    {
        Conn c;
        if (login(*s, c)) s->sftp ? runSftp(*s, c) : runShell(*s, c);
    }
    std::lock_guard<std::mutex> lock(s->m);
    if (s->status.state != State::Closed) s->status.state = State::Closed;
    return nullptr;
}

}  // namespace

// --- the app's side ----------------------------------------------------------------

Session::Session() : s_(std::make_shared<Shared>()) {}

Session::~Session() { close(); }

void Session::connectSftp(const Target& target, const std::string& knownHosts) {
    connect(target, knownHosts, 80, 24, true);
}

void Session::connect(const Target& target, const std::string& knownHosts, int cols, int rows) {
    connect(target, knownHosts, cols, rows, false);
}

void Session::connect(const Target& target, const std::string& knownHosts, int cols, int rows, bool sftp) {
    close();
    s_ = std::make_shared<Shared>();
    s_->sftp = sftp;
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

int Session::request(FileRequest r) {
    int id;
    {
        std::lock_guard<std::mutex> lock(s_->m);
        id = r.id = s_->nextId++;
        s_->requests.push_back(std::move(r));
        ++s_->unanswered;
    }
    s_->cv.notify_all();
    return id;
}

std::vector<FileReply> Session::replies() {
    std::lock_guard<std::mutex> lock(s_->m);
    std::vector<FileReply> out;
    out.swap(s_->replies);
    return out;
}

bool Session::busy() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->unanswered > 0 && s_->status.state == State::Open;
}

Status Session::status() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->status;
}

}  // namespace ssh
