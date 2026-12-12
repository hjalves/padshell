// Receives builds sent with nxlink while padshell runs, so a new .nro can be
// pushed to the Switch without going back to hbmenu's netloader (Y). Speaks
// the same protocol as hbmenu: a UDP "nxboot" ping answered with "bootnx"
// (for nxlink without -a), then over TCP the file name and size, the
// zlib-compressed file in chunks, and the command line.
//
// The listener runs on its own thread. Its sockets are opened again after
// any error and every 30 s while idle: on a Switch, sleep can take them
// away without a word. The file is written next to its
// destination as <path>.part and renamed into place only once complete, so
// an interrupted transfer leaves nothing behind. Deciding where the file goes
// and launching it is the caller's job (see platform::netloadPath and
// platform::launchNext).
#pragma once
#include <pthread.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace netload {

constexpr int kPort = 28280;  // NXLINK_SERVER_PORT

// What happened to one transfer.
struct Event {
    bool ok = false;
    std::string name;               // file name as sent, e.g. "padshell.nro"
    std::string path;               // where it was saved (when ok)
    std::vector<std::string> args;  // command line sent by nxlink (when ok)
    uint32_t host = 0;              // sender's IPv4 address, network byte order
    std::string error;              // why it failed (when !ok)
};

// A transfer in progress.
struct Progress {
    bool active = false;
    std::string name;
    size_t done = 0, total = 0;  // uncompressed bytes
};

class Listener {
public:
    // `target` maps the sent file name (already reduced to a plain file
    // name) to the path to save it at; an empty string refuses the file.
    // Port 0 picks a free port (tests); the UDP ping is then not answered.
    explicit Listener(std::function<std::string(const std::string& name)> target, int port = kPort);
    // Stops and joins the thread: on the Switch a thread must not outlive
    // the app (hbloader reuses the process for the next .nro).
    ~Listener();
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    bool ok() const { return started_; }
    const std::string& error() const { return error_; }  // why !ok()
    int port() const { return port_; }

    Progress progress() const;
    void breakForTest();  // tests: the TCP socket fails, as a dead network makes it
    std::optional<Event> poll();  // each finished transfer, once

    struct Shared;

private:
    std::shared_ptr<Shared> s_;
    pthread_t thread_{};
    bool started_ = false;
    int port_ = 0;
    std::string error_;
};

}  // namespace netload
