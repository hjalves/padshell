// An SSH connection to a shell, on a worker thread (libssh2). The app asks
// for a connection, answers the questions the session raises (trust this
// host key? the password?) and then exchanges bytes: what the shell prints
// goes to a terminal, what the user types comes back. libssh2 calls all
// happen on the worker; the app only touches the shared state.
#pragma once
#include <pthread.h>

#include <memory>
#include <string>

namespace ssh {

enum class State {
    Idle,
    Connecting,
    NewHostKey,      // first visit: trust this key? (trustHostKey)
    ChangedHostKey,  // the key differs from the one remembered: trust the new one?
    NeedPassword,    // (password)
    Open,
    Closed,          // ended; `error` says why when it failed
};

struct Status {
    State state = State::Idle;
    std::string error;
    std::string fingerprint;  // the host key, "SHA256:..." as ssh prints it
    std::string keyType;      // e.g. "ssh-ed25519"
    int attempts = 0;         // passwords tried so far
};

struct Target {
    std::string user, host;
    int port = 22;
    // "user@host:port", "user@host", "host"; false when there's no host.
    static bool parse(const std::string& s, Target& out);
    std::string str() const;  // "user@host" or "user@host:port"
};

class Session {
public:
    Session();
    ~Session();  // closes the connection and joins the thread
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Starts a connection, replacing any current one. `knownHosts` is the
    // file of remembered host keys ("host:port type SHA256:...").
    void connect(const Target& target, const std::string& knownHosts, int cols, int rows);
    void close();

    // Answers to NewHostKey / ChangedHostKey and to NeedPassword.
    void trustHostKey(bool trust);
    void password(const std::string& pw);

    void write(const std::string& bytes);  // to the shell
    std::string read();                    // from the shell, since the last read
    void resize(int cols, int rows);

    Status status() const;
    bool active() const { return started_; }

    struct Shared;

private:
    std::shared_ptr<Shared> s_;
    pthread_t thread_{};
    bool started_ = false;
};

}  // namespace ssh
