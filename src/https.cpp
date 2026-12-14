#include "https.h"
#include "stats.h"

#include <fcntl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include <SDL.h>

namespace https {

namespace {

std::string mbedError(int ret) {
    char buf[160];
    mbedtls_strerror(ret, buf, sizeof buf);
    return buf;
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The socket as mbedtls sees it, non-blocking: WANT_READ/WANT_WRITE when
// it would block, so the loops below can watch the clock and `stop`.
int sendCb(void* ctx, const unsigned char* buf, size_t len) {
    const int fd = *static_cast<int*>(ctx);
#ifdef MSG_NOSIGNAL
    ssize_t n = ::send(fd, buf, len, MSG_NOSIGNAL);
#else
    ssize_t n = ::send(fd, buf, len, 0);
#endif
    if (n >= 0) return (int)n;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return MBEDTLS_ERR_NET_SEND_FAILED;
}

int recvCb(void* ctx, unsigned char* buf, size_t len) {
    const int fd = *static_cast<int*>(ctx);
    ssize_t n = ::recv(fd, buf, len, 0);
    stats::netIn(n);
    if (n >= 0) return (int)n;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return MBEDTLS_ERR_SSL_WANT_READ;
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

struct Tls {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_x509_crt ca;
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    Tls() {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        mbedtls_x509_crt_init(&ca);
        mbedtls_ssl_config_init(&conf);
        mbedtls_ssl_init(&ssl);
    }
    ~Tls() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        mbedtls_x509_crt_free(&ca);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
};

struct Fd {
    int fd = -1;
    ~Fd() {
        if (fd >= 0) ::close(fd);
    }
};

}  // namespace

std::string Response::header(const std::string& lowerName) const {
    for (const auto& [k, v] : headers)
        if (k == lowerName) return v;
    return {};
}

long long unixTime(int y, int mo, int d, int h, int mi, int s) {
    // Days from 1970-01-01 to y-mo-d (Howard Hinnant's days_from_civil).
    y -= mo <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;
    const long long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + doe - 719468;
    return days * 86400 + h * 3600 + mi * 60 + s;
}

long long parseDate(const std::string& s) {
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char mon[4] = {};
    int d, y, h, mi, sec;
    // "Sun, 13 Dec 2026 19:08:43 GMT"
    const size_t comma = s.find(',');
    if (comma == std::string::npos) return 0;
    if (std::sscanf(s.c_str() + comma + 1, " %d %3s %d %d:%d:%d", &d, mon, &y, &h, &mi, &sec) != 6) return 0;
    for (int m = 0; m < 12; ++m)
        if (std::strcmp(mon, months[m]) == 0) return unixTime(y, m + 1, d, h, mi, sec);
    return 0;
}

bool parseResponse(const std::string& raw, Response& r) {
    const size_t end = raw.find("\r\n\r\n");
    if (end == std::string::npos || raw.compare(0, 5, "HTTP/") != 0) return false;
    size_t lineEnd = raw.find("\r\n");
    const std::string status = raw.substr(0, lineEnd);
    const size_t sp = status.find(' ');
    if (sp == std::string::npos) return false;
    r.status = std::atoi(status.c_str() + sp + 1);
    if (r.status < 100) return false;
    r.headers.clear();
    for (size_t p = lineEnd + 2; p < end;) {
        size_t e = raw.find("\r\n", p);
        if (e == std::string::npos || e > end) e = end;
        const std::string line = raw.substr(p, e - p);
        const size_t colon = line.find(':');
        if (colon != std::string::npos) r.headers.emplace_back(lower(trim(line.substr(0, colon))), trim(line.substr(colon + 1)));
        p = e + 2;
    }
    r.body = raw.substr(end + 4);
    const std::string len = r.header("content-length");
    if (!len.empty()) {
        const size_t n = (size_t)std::strtoull(len.c_str(), nullptr, 10);
        if (r.body.size() > n) r.body.resize(n);
    }
    return true;
}

Response get(const std::string& host, const std::string& path, const Headers& headers, const std::string& caFile,
             const std::atomic<bool>* stop, int timeoutSec, size_t maxBody) {
    Response r;
    const uint32_t deadline = SDL_GetTicks() + (uint32_t)timeoutSec * 1000;
    auto stopped = [&] { return stop && stop->load(); };
    auto late = [&] { return (int32_t)(SDL_GetTicks() - deadline) >= 0; };

    // TCP, non-blocking from the start (a blocking connect can't be
    // interrupted on the Switch).
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), "443", &hints, &res) != 0 || !res) {
        r.error = "Could not find " + host + ". Is the console online?";
        return r;
    }
    Fd sock;
    for (addrinfo* a = res; a && !stopped() && !late(); a = a->ai_next) {
        int fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        bool ok = ::connect(fd, a->ai_addr, a->ai_addrlen) == 0;
        if (!ok && (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EINTR)) {
            while (!stopped() && !late()) {
                pollfd p{fd, POLLOUT, 0};
                const int n = ::poll(&p, 1, 100);
                if (n < 0 && errno != EINTR) break;
                if (n <= 0) continue;
                int err = 0;
                socklen_t len = sizeof err;
                ok = getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
                break;
            }
        }
        if (ok) {
            sock.fd = fd;
            break;
        }
        ::close(fd);
    }
    freeaddrinfo(res);
    if (stopped()) return r;
    if (sock.fd < 0) {
        r.error = late() ? host + " did not answer." : "Could not connect to " + host + ".";
        return r;
    }

    Tls tls;
    const char* pers = "padshell-https";
    int ret = mbedtls_ctr_drbg_seed(&tls.drbg, mbedtls_entropy_func, &tls.entropy, (const unsigned char*)pers,
                                    std::strlen(pers));
    // The bundle: a few certificates mbedtls 2.28 can't read are skipped.
    if (ret == 0 && (mbedtls_x509_crt_parse_file(&tls.ca, caFile.c_str()) < 0 || tls.ca.version == 0)) {
        r.error = "The certificate authorities could not be read (" + caFile + ").";
        return r;
    }
    if (ret == 0)
        ret = mbedtls_ssl_config_defaults(&tls.conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret == 0) {
        mbedtls_ssl_conf_authmode(&tls.conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&tls.conf, &tls.ca, nullptr);
        mbedtls_ssl_conf_rng(&tls.conf, mbedtls_ctr_drbg_random, &tls.drbg);
        mbedtls_ssl_conf_min_version(&tls.conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
        ret = mbedtls_ssl_setup(&tls.ssl, &tls.conf);
    }
    if (ret == 0) ret = mbedtls_ssl_set_hostname(&tls.ssl, host.c_str());
    if (ret != 0) {
        r.error = "TLS setup failed: " + mbedError(ret);
        return r;
    }
    mbedtls_ssl_set_bio(&tls.ssl, &sock.fd, sendCb, recvCb, nullptr);
    while ((ret = mbedtls_ssl_handshake(&tls.ssl)) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            const uint32_t flags = mbedtls_ssl_get_verify_result(&tls.ssl);
            if (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags) {
                char why[256];
                mbedtls_x509_crt_verify_info(why, sizeof why, "", flags);
                r.error = host + "'s certificate was not accepted: " + trim(why);
                while (!r.error.empty() && (r.error.back() == '\n' || r.error.back() == ' ')) r.error.pop_back();
            } else {
                r.error = "TLS handshake with " + host + " failed: " + mbedError(ret);
            }
            return r;
        }
        if (stopped()) return r;
        if (late()) {
            r.error = host + " did not answer in time.";
            return r;
        }
        pollfd p{sock.fd, (short)(ret == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT), 0};
        ::poll(&p, 1, 100);
    }

    std::string req = "GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\n";
    for (const auto& [k, v] : headers) req += k + ": " + v + "\r\n";
    req += "\r\n";
    for (size_t sent = 0; sent < req.size();) {
        ret = mbedtls_ssl_write(&tls.ssl, (const unsigned char*)req.data() + sent, req.size() - sent);
        if (ret > 0) {
            sent += (size_t)ret;
            continue;
        }
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            r.error = "Sending the request failed: " + mbedError(ret);
            return r;
        }
        if (stopped()) return r;
        if (late()) {
            r.error = host + " did not answer in time.";
            return r;
        }
        pollfd p{sock.fd, POLLOUT, 0};
        ::poll(&p, 1, 100);
    }

    std::string raw;
    unsigned char buf[16384];
    while (true) {
        ret = mbedtls_ssl_read(&tls.ssl, buf, sizeof buf);
        if (ret > 0) {
            raw.append((const char*)buf, (size_t)ret);
            if (raw.size() > maxBody + 65536) {
                r.error = "The answer was too large.";
                return r;
            }
            continue;
        }
        if (ret == 0 || ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == MBEDTLS_ERR_NET_CONN_RESET) break;
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            r.error = "Reading the answer failed: " + mbedError(ret);
            return r;
        }
        // Everything announced has come: no need to wait for the close.
        Response peek;
        if (parseResponse(raw, peek) && !peek.header("content-length").empty() &&
            raw.size() - raw.find("\r\n\r\n") - 4 >= (size_t)std::strtoull(peek.header("content-length").c_str(), nullptr, 10))
            break;
        if (stopped()) return r;
        if (late()) {
            r.error = host + " stopped answering.";
            return r;
        }
        pollfd p{sock.fd, POLLIN, 0};
        ::poll(&p, 1, 100);
    }
    mbedtls_ssl_close_notify(&tls.ssl);
    if (!parseResponse(raw, r)) {
        r = Response();
        r.error = host + " sent something that isn't HTTP.";
    }
    return r;
}

}  // namespace https
