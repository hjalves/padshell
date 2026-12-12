#include "connections.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace ssh {

namespace {
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace

std::string Connection::where() const { return target().str(); }

std::vector<Connection> parseConnections(const std::string& text) {
    std::vector<Connection> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        if (t.front() == '[' && t.back() == ']') {
            out.emplace_back();
            out.back().name = t.substr(1, t.size() - 2);
            continue;
        }
        const size_t eq = line.find('=');
        if (out.empty() || eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string value = line.substr(eq + 1);  // as is: a password may start or end with spaces
        Connection& c = out.back();
        if (key == "host") c.host = trim(value);
        else if (key == "user") c.user = trim(value);
        else if (key == "password") c.password = value;
        else if (key == "port") {
            const int p = std::atoi(value.c_str());
            if (p > 0 && p < 65536) c.port = p;
        }
    }
    out.erase(std::remove_if(out.begin(), out.end(), [](const Connection& c) { return c.host.empty(); }), out.end());
    return out;
}

std::string formatConnections(const std::vector<Connection>& conns) {
    std::string s;
    for (const Connection& c : conns) {
        if (!s.empty()) s += '\n';
        s += "[" + c.name + "]\nhost=" + c.host + "\nport=" + std::to_string(c.port) + "\nuser=" + c.user + "\n";
        if (!c.password.empty()) s += "password=" + c.password + "\n";
    }
    return s;
}

}  // namespace ssh
