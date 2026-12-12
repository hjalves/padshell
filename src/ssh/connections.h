// Saved SSH connections, kept in ssh_connections.ini: a [name] section per
// connection with host, port, user and an optional password (in plain
// text), most recently used first.
#pragma once
#include <string>
#include <vector>

#include "session.h"

namespace ssh {

struct Connection {
    std::string name, host, user, password;
    int port = 22;
    Target target() const { return {user, host, port}; }
    std::string where() const;  // "user@host", or "user@host:port"
};

std::vector<Connection> parseConnections(const std::string& text);  // skips ones without a host
std::string formatConnections(const std::vector<Connection>& conns);

}  // namespace ssh
