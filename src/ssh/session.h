// An SSH connection to a shell, or SFTP, on a worker thread (libssh2). The app asks
// for a connection, answers the questions the session raises (trust this
// host key? the password?) and then exchanges bytes: what the shell prints
// goes to a terminal, what the user types comes back. libssh2 calls all
// happen on the worker; the app only touches the shared state.
#pragma once
#include <pthread.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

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

// SFTP: a file or folder in a listing.
struct Entry {
    std::string name;
    bool dir = false;      // a folder (or a link to one)
    bool link = false;     // a symbolic link
    uint64_t size = 0;
    int64_t mtime = 0;     // seconds since 1970
    unsigned perms = 0;    // the mode bits
};

// SFTP requests, answered in order with a Reply of the same id.
enum class FileOp { Home, List, Read, Write, Mkdir, Rename, Remove, Rmdir };
struct FileRequest {
    FileOp op = FileOp::List;
    std::string path, to;  // `to`: Rename's new path
    std::string data;      // Write's contents
    int id = 0;
};
struct FileReply {
    FileOp op = FileOp::List;
    int id = 0;
    bool ok = false;
    std::string error;        // a sentence, when !ok
    std::string path;         // the request's path (Home: the folder)
    std::string to;           // Rename: the new path
    std::vector<Entry> entries;  // List
    std::string data;         // Read
    bool lost = false;        // failed as the connection was lost (a new one may do it)
};
constexpr uint64_t kMaxReadBytes = 8u << 20;  // files larger than this aren't opened

class Session {
public:
    Session();
    ~Session();  // closes the connection and joins the thread
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Starts a connection, replacing any current one. `knownHosts` is the
    // file of remembered host keys ("host:port type SHA256:...").
    void connect(const Target& target, const std::string& knownHosts, int cols, int rows);
    // The same login, then SFTP instead of a shell: once Open, file
    // requests run in order on the worker and their replies come back.
    void connectSftp(const Target& target, const std::string& knownHosts);
    int request(FileRequest r);         // returns the request's id
    std::vector<FileReply> replies();   // answered since the last call
    bool busy() const;                  // requests not yet answered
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
    void connect(const Target& target, const std::string& knownHosts, int cols, int rows, bool sftp);

    std::shared_ptr<Shared> s_;
    pthread_t thread_{};
    bool started_ = false;
};

}  // namespace ssh
