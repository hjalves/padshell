// One IRC connection's socket, on a worker thread: TCP, usually with TLS
// (mbedtls 2.28), carrying lines. The app sends lines and reads the ones
// that came in; the protocol itself is irc::Client's (client.h).
//
// Server certificates are trusted on first use, as in the Gemini browser
// and the console: the SHA-256 of the server's public key is remembered
// in irc_known_hosts ("host:port sha256") the first time, and the app is
// asked (NewCert) before connecting; a different key later is ChangedCert.
// Pinning the key rather than the certificate lets a certificate be
// renewed with the same key (as `tailscale cert` and certbot do) without
// a warning.
#pragma once
#include <pthread.h>

#include <memory>
#include <string>
#include <vector>

namespace irc {

enum class ConnState {
    Idle,
    Connecting,
    NewCert,      // first visit: trust this key? (trust)
    ChangedCert,  // the key differs from the one remembered: trust the new one?
    Open,
    Closed,       // ended; `error` says why when it failed
};

struct ConnStatus {
    ConnState state = ConnState::Idle;
    std::string error;
    std::string fingerprint;  // the server key's SHA-256, hex in groups
};

struct Endpoint {
    std::string host;
    int port = 6697;
    bool tls = true;
};

class Conn {
public:
    Conn();
    ~Conn();  // closes the connection and joins the thread
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    // Starts a connection, replacing any current one.
    void connect(const Endpoint& ep, const std::string& knownHosts);
    void close();  // stops the thread and waits for it
    // Asks the thread to stop (after sending what's queued) without waiting;
    // finished() says when it has, and then the destructor returns at once.
    void stop();
    bool finished() const;
    void trust(bool yes);  // the answer to NewCert / ChangedCert

    void send(const std::string& line);  // without CR LF
    std::vector<std::string> read();     // complete lines received since the last call

    ConnStatus status() const;
    bool active() const { return started_; }

    struct Shared;

private:
    std::shared_ptr<Shared> s_;
    pthread_t thread_{};
    bool started_ = false;
};

}  // namespace irc
