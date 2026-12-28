// Opening a TCP connection that can be given up on. A blocking connect() to
// an address that doesn't answer can't be interrupted on the Switch, and
// stopping waits for the thread that called it.
#pragma once
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>

// Connects to one address within timeoutSec, checking stopped() every 100 ms.
// Returns a blocking socket whose sends and receives time out after
// timeoutSec too, or -1.
template <class Stopped>
int connectSocket(const addrinfo& a, int timeoutSec, Stopped stopped) {
    const int fd = ::socket(a.ai_family, a.ai_socktype, a.ai_protocol);
    if (fd < 0) return -1;
    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    bool ok = ::connect(fd, a.ai_addr, a.ai_addrlen) == 0;
    if (!ok && (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EINTR)) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);
        while (!stopped() && std::chrono::steady_clock::now() < until) {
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
    if (!ok || stopped()) {
        ::close(fd);
        return -1;
    }
    fcntl(fd, F_SETFL, flags);
    timeval tv{timeoutSec, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    return fd;
}
