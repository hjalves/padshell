#include "conn.h"
#include "../stats.h"

#include "message.h"

#include <fcntl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <mutex>

namespace irc {

struct Conn::Shared {
    mutable std::mutex m;
    std::condition_variable cv;
    Endpoint ep;
    std::string knownHosts;
    ConnStatus status;
    bool stop = false;
    bool done = false;  // the thread has ended
    int trust = -1;  // the answer to a certificate question: -1 none yet, 0 no, 1 yes
    std::vector<std::string> in, out;
    std::atomic<int> fd{-1};  // for close() to shut a blocking call down

    void set(ConnState st, std::string error = {}) {
        std::lock_guard<std::mutex> lock(m);
        status.state = st;
        if (!error.empty()) status.error = std::move(error);
    }
    bool stopped() const {
        std::lock_guard<std::mutex> lock(m);
        return stop;
    }
};

namespace {

constexpr int kTimeoutSec = 15;
constexpr size_t kMaxLine = 16384;  // longer lines (tags included) are cut
std::mutex g_knownMutex;

std::string hexGroups(const unsigned char* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        if (i && i % 4 == 0) s += ':';
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

std::string mbedError(int ret) {
    char buf[160];
    mbedtls_strerror(ret, buf, sizeof buf);
    return buf;
}

std::string known(const std::string& path, const std::string& hostPort) {
    std::lock_guard<std::mutex> lock(g_knownMutex);
    std::ifstream in(path);
    std::string hp, fp;
    while (in >> hp >> fp)
        if (hp == hostPort) return fp;
    return {};
}

void remember(const std::string& path, const std::string& hostPort, const std::string& fingerprint) {
    std::lock_guard<std::mutex> lock(g_knownMutex);
    std::vector<std::pair<std::string, std::string>> entries;
    {
        std::ifstream in(path);
        std::string hp, fp;
        while (in >> hp >> fp)
            if (hp != hostPort) entries.emplace_back(hp, fp);
    }
    entries.emplace_back(hostPort, fingerprint);
    std::ofstream out(path, std::ios::trunc);
    for (auto& [hp, fp] : entries) out << hp << ' ' << fp << '\n';
}

// The socket as mbedtls sees it: non-blocking (WANT_READ/WANT_WRITE when
// it would block).
struct Bio {
    int fd = -1;
    bool nonblocking = false;
};

int sendCb(void* ctx, const unsigned char* buf, size_t len) {
    Bio& b = *static_cast<Bio*>(ctx);
#ifdef MSG_NOSIGNAL
    ssize_t n = ::send(b.fd, buf, len, MSG_NOSIGNAL);
#else
    ssize_t n = ::send(b.fd, buf, len, 0);
#endif
    if (n >= 0) return (int)n;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return b.nonblocking ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_TIMEOUT;
    if (errno == EINTR) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return MBEDTLS_ERR_NET_SEND_FAILED;
}

int recvCb(void* ctx, unsigned char* buf, size_t len) {
    Bio& b = *static_cast<Bio*>(ctx);
    ssize_t n = ::recv(b.fd, buf, len, 0);
    stats::netIn(n);
    if (n >= 0) return (int)n;  // 0 = peer closed
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return b.nonblocking ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_TIMEOUT;
    if (errno == EINTR) return MBEDTLS_ERR_SSL_WANT_READ;
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

struct Tls {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    Tls() {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        mbedtls_ssl_config_init(&conf);
        mbedtls_ssl_init(&ssl);
    }
    ~Tls() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
};

struct Socket {
    Bio bio;
    std::atomic<int>* published = nullptr;
    ~Socket() {
        if (published) published->store(-1);
        if (bio.fd >= 0) ::close(bio.fd);
    }
};

bool connectTcp(Conn::Shared& s, Socket& sock) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    const std::string port = std::to_string(s.ep.port);
    if (int e = getaddrinfo(s.ep.host.c_str(), port.c_str(), &hints, &res); e != 0 || !res) {
        s.set(ConnState::Closed, "Could not find the host " + s.ep.host + ".");
        return false;
    }
    // Non-blocking from the start: a blocking connect() to an address that
    // doesn't answer can't be interrupted on the Switch, and closing the
    // connection waits for this thread.
    sock.published = &s.fd;
    bool timedOut = false;
    for (addrinfo* a = res; a && !s.stopped(); a = a->ai_next) {
        int fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        s.fd.store(fd);
        bool ok = ::connect(fd, a->ai_addr, a->ai_addrlen) == 0;
        if (!ok && (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EINTR)) {
            for (int waited = 0; !s.stopped(); waited += 100) {
                if (waited >= kTimeoutSec * 1000) {
                    timedOut = true;
                    break;
                }
                pollfd p{fd, POLLOUT, 0};
                const int r = ::poll(&p, 1, 100);
                if (r < 0 && errno != EINTR) break;
                if (r <= 0) continue;
                int err = 0;
                socklen_t len = sizeof err;
                ok = getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
                break;
            }
        }
        if (ok) {
            sock.bio.fd = fd;
            break;
        }
        s.fd.store(-1);
        ::close(fd);
    }
    freeaddrinfo(res);
    if (sock.bio.fd < 0) {
        if (!s.stopped())
            s.set(ConnState::Closed, "Could not connect to " + s.ep.host + ":" + port +
                                         (timedOut ? ": no answer." : "."));
        return false;
    }
    sock.bio.nonblocking = true;
    int one = 1;
    setsockopt(sock.bio.fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    return true;
}

// The handshake and the key check: true when the connection may go on.
bool handshake(Conn::Shared& s, Socket& sock, Tls& tls) {
    const char* pers = "padshell-irc";
    int ret = mbedtls_ctr_drbg_seed(&tls.drbg, mbedtls_entropy_func, &tls.entropy, (const unsigned char*)pers,
                                    std::strlen(pers));
    if (ret == 0)
        ret = mbedtls_ssl_config_defaults(&tls.conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) {
        s.set(ConnState::Closed, "TLS setup failed: " + mbedError(ret));
        return false;
    }
    mbedtls_ssl_conf_authmode(&tls.conf, MBEDTLS_SSL_VERIFY_NONE);  // checked below, by its key
    mbedtls_ssl_conf_rng(&tls.conf, mbedtls_ctr_drbg_random, &tls.drbg);
    mbedtls_ssl_conf_min_version(&tls.conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
    if ((ret = mbedtls_ssl_setup(&tls.ssl, &tls.conf)) != 0 ||
        (ret = mbedtls_ssl_set_hostname(&tls.ssl, s.ep.host.c_str())) != 0) {
        s.set(ConnState::Closed, "TLS setup failed: " + mbedError(ret));
        return false;
    }
    mbedtls_ssl_set_bio(&tls.ssl, &sock.bio, sendCb, recvCb, nullptr);
    // The socket is non-blocking: wait for it in steps, to notice a close.
    int waited = 0;
    while ((ret = mbedtls_ssl_handshake(&tls.ssl)) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            s.set(ConnState::Closed, "TLS handshake failed: " + mbedError(ret));
            return false;
        }
        if (s.stopped()) return false;
        if (waited >= kTimeoutSec * 1000) {
            s.set(ConnState::Closed, "The server did not answer in time.");
            return false;
        }
        pollfd p{sock.bio.fd, (short)(ret == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT), 0};
        ::poll(&p, 1, 100);
        waited += 100;
    }

    // The server's public key, pinned on first use.
    const mbedtls_x509_crt* crt = mbedtls_ssl_get_peer_cert(&tls.ssl);
    if (!crt) {
        s.set(ConnState::Closed, "The server sent no certificate.");
        return false;
    }
    unsigned char der[2048];
    const int len = mbedtls_pk_write_pubkey_der(const_cast<mbedtls_pk_context*>(&crt->pk), der, sizeof der);
    if (len <= 0) {
        s.set(ConnState::Closed, "The server's key could not be read.");
        return false;
    }
    unsigned char sum[32];
    mbedtls_sha256_ret(der + sizeof der - len, (size_t)len, sum, 0);  // the DER is written at the end
    const std::string fp = hexGroups(sum, sizeof sum);
    const std::string hostPort = s.ep.host + ":" + std::to_string(s.ep.port);
    const std::string old = known(s.knownHosts, hostPort);
    if (old == fp) return true;
    {
        std::unique_lock<std::mutex> lock(s.m);
        s.status.fingerprint = fp;
        s.status.state = old.empty() ? ConnState::NewCert : ConnState::ChangedCert;
        s.trust = -1;
        s.cv.wait(lock, [&] { return s.stop || s.trust >= 0; });
        if (s.stop || s.trust == 0) {
            s.status.state = ConnState::Closed;
            s.status.error = s.stop ? "" : "The server's key was not trusted.";
            return false;
        }
        s.status.state = ConnState::Connecting;
    }
    remember(s.knownHosts, hostPort, fp);
    return true;
}

// Lines in, lines out, until stopped or the connection ends.
void run(Conn::Shared& s, Socket& sock, Tls* tls) {
    s.set(ConnState::Open);
    std::string inBuf, outBuf;
    char buf[8192];
    while (true) {
        bool stopping;
        {
            std::lock_guard<std::mutex> lock(s.m);
            stopping = s.stop;
            for (const std::string& l : s.out) outBuf += l + "\r\n";
            s.out.clear();
        }
        // Write what's queued, as far as the socket takes it.
        while (!outBuf.empty()) {
            int n = tls ? mbedtls_ssl_write(&tls->ssl, (const unsigned char*)outBuf.data(), outBuf.size())
                        : (int)::send(sock.bio.fd, outBuf.data(), outBuf.size(),
#ifdef MSG_NOSIGNAL
                                      MSG_NOSIGNAL
#else
                                      0
#endif
                                      );
            if (n > 0) {
                outBuf.erase(0, (size_t)n);
                continue;
            }
            const bool wouldBlock = tls ? (n == MBEDTLS_ERR_SSL_WANT_WRITE || n == MBEDTLS_ERR_SSL_WANT_READ)
                                        : (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
            if (wouldBlock) break;
            s.set(ConnState::Closed, "Connection lost while sending.");
            return;
        }
        if (stopping) break;  // what was queued (a QUIT, say) has gone out, as far as it could
        // Wait a little for data, unless TLS already holds some.
        if (!tls || mbedtls_ssl_get_bytes_avail(&tls->ssl) == 0) {
            pollfd p{sock.bio.fd, (short)(POLLIN | (outBuf.empty() ? 0 : POLLOUT)), 0};
            const int r = ::poll(&p, 1, 50);
            if (r < 0 && errno != EINTR) {
                s.set(ConnState::Closed, "Connection lost.");
                return;
            }
            if (r <= 0 || !(p.revents & (POLLIN | POLLHUP | POLLERR))) continue;
        }
        while (true) {
            int n = tls ? mbedtls_ssl_read(&tls->ssl, (unsigned char*)buf, sizeof buf)
                        : (int)::recv(sock.bio.fd, buf, sizeof buf, 0);
            if (!tls) stats::netIn(n);  // (TLS reads are counted in recvCb)
            if (n > 0) {
                inBuf.append(buf, (size_t)n);
                continue;
            }
            if (n == 0 || (tls && n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)) {
                s.set(ConnState::Closed, "The server closed the connection.");
                return;
            }
            const bool wouldBlock = tls ? (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE)
                                        : (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
            if (wouldBlock) break;
            s.set(ConnState::Closed, tls ? "Connection lost: " + mbedError(n) : "Connection lost.");
            return;
        }
        // Complete lines go to the app.
        std::vector<std::string> lines;
        size_t start = 0, nl;
        while ((nl = inBuf.find('\n', start)) != std::string::npos) {
            std::string l = inBuf.substr(start, nl - start);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (l.size() > kMaxLine) l.resize(kMaxLine);
            // PINGs are answered here, so the connection lives on while the
            // app is in the background and nobody reads its lines.
            Message m;
            if (l.find("PING") != std::string::npos && parse(l, m) && m.command == "PING") {
                outBuf += line({"PONG", m.param(0)}) + "\r\n";
            } else if (!l.empty()) {
                lines.push_back(std::move(l));
            }
            start = nl + 1;
        }
        inBuf.erase(0, start);
        if (inBuf.size() > kMaxLine) inBuf.clear();  // a runaway line without an end
        if (!lines.empty()) {
            std::lock_guard<std::mutex> lock(s.m);
            for (std::string& l : lines) s.in.push_back(std::move(l));
        }
    }
    if (tls) mbedtls_ssl_close_notify(&tls->ssl);
}

void* worker(void* arg) {
    auto* holder = static_cast<std::shared_ptr<Conn::Shared>*>(arg);
    std::shared_ptr<Conn::Shared> s = *holder;
    delete holder;
    {
        Socket sock;
        if (connectTcp(*s, sock)) {
            if (s->ep.tls) {
                Tls tls;
                if (handshake(*s, sock, tls)) run(*s, sock, &tls);
            } else {
                run(*s, sock, nullptr);
            }
        }
    }
    std::lock_guard<std::mutex> lock(s->m);
    s->done = true;
    if (s->status.state != ConnState::Closed) {
        s->status.state = ConnState::Closed;
        if (!s->stop && s->status.error.empty()) s->status.error = "Connection closed.";
    }
    return nullptr;
}

}  // namespace

Conn::Conn() : s_(std::make_shared<Shared>()) {}

Conn::~Conn() { close(); }

void Conn::connect(const Endpoint& ep, const std::string& knownHosts) {
    close();
    s_ = std::make_shared<Shared>();
    s_->ep = ep;
    s_->knownHosts = knownHosts;
    s_->status.state = ConnState::Connecting;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    auto* holder = new std::shared_ptr<Shared>(s_);
    if (pthread_create(&thread_, &attr, worker, holder) == 0) {
        started_ = true;
    } else {
        delete holder;
        s_->status.state = ConnState::Closed;
        s_->status.error = "Could not start the connection thread.";
    }
    pthread_attr_destroy(&attr);
}

// The thread must be gone before padshell exits (hbloader reuses the process).
void Conn::close() {
    if (!started_) return;
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->stop = true;
    }
    s_->cv.notify_all();
    // Nothing on the thread blocks for long (only a host name lookup), so
    // this returns within a moment.
    pthread_join(thread_, nullptr);
    started_ = false;
}

void Conn::stop() {
    if (!started_) return;
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->stop = true;
    }
    s_->cv.notify_all();
}

bool Conn::finished() const {
    if (!started_) return true;
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->done;
}

void Conn::trust(bool yes) {
    {
        std::lock_guard<std::mutex> lock(s_->m);
        s_->trust = yes ? 1 : 0;
    }
    s_->cv.notify_all();
}

void Conn::send(const std::string& line) {
    std::lock_guard<std::mutex> lock(s_->m);
    s_->out.push_back(line);
}

std::vector<std::string> Conn::read() {
    std::lock_guard<std::mutex> lock(s_->m);
    std::vector<std::string> out;
    out.swap(s_->in);
    return out;
}

ConnStatus Conn::status() const {
    std::lock_guard<std::mutex> lock(s_->m);
    return s_->status;
}

}  // namespace irc
