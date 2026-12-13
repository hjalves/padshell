#include "message.h"

#include <cctype>
#include <cstdio>
#include <ctime>

namespace irc {

const std::string& Message::param(size_t i) const {
    static const std::string empty;
    return i < params.size() ? params[i] : empty;
}

std::string Message::tag(const std::string& key) const {
    auto it = tags.find(key);
    return it == tags.end() ? std::string() : it->second;
}

std::string Message::nick() const { return nickOf(source); }

std::string nickOf(const std::string& source) {
    const size_t bang = source.find('!');
    if (bang != std::string::npos) return source.substr(0, bang);
    const size_t at = source.find('@');
    return at != std::string::npos ? source.substr(0, at) : source;
}

std::string escapeTag(const std::string& v) {
    std::string out;
    for (char c : v) {
        switch (c) {
            case ';': out += "\\:"; break;
            case ' ': out += "\\s"; break;
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            default: out += c;
        }
    }
    return out;
}

std::string unescapeTag(const std::string& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\') {
            out += v[i];
            continue;
        }
        if (++i >= v.size()) break;  // a lone trailing backslash is dropped
        switch (v[i]) {
            case ':': out += ';'; break;
            case 's': out += ' '; break;
            case 'r': out += '\r'; break;
            case 'n': out += '\n'; break;
            default: out += v[i];  // "\\" and unknown escapes: the character itself
        }
    }
    return out;
}

bool parse(const std::string& lineIn, Message& m) {
    m = Message();
    std::string s = lineIn;
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
    size_t i = 0;
    auto skipSpaces = [&] {
        while (i < s.size() && s[i] == ' ') ++i;
    };
    auto word = [&] {
        const size_t end = s.find(' ', i);
        std::string w = s.substr(i, end == std::string::npos ? std::string::npos : end - i);
        i = end == std::string::npos ? s.size() : end;
        return w;
    };
    if (i < s.size() && s[i] == '@') {
        ++i;
        const std::string tags = word();
        size_t a = 0;
        while (a <= tags.size()) {
            size_t b = tags.find(';', a);
            if (b == std::string::npos) b = tags.size();
            const std::string kv = tags.substr(a, b - a);
            if (!kv.empty()) {
                const size_t eq = kv.find('=');
                if (eq == std::string::npos) m.tags[kv] = "";
                else m.tags[kv.substr(0, eq)] = unescapeTag(kv.substr(eq + 1));
            }
            a = b + 1;
        }
        skipSpaces();
    }
    if (i < s.size() && s[i] == ':') {
        ++i;
        m.source = word();
        skipSpaces();
    }
    m.command = word();
    for (char& c : m.command) c = (char)std::toupper((unsigned char)c);
    if (m.command.empty()) return false;
    while (true) {
        skipSpaces();
        if (i >= s.size()) break;
        if (s[i] == ':') {
            m.params.push_back(s.substr(i + 1));
            break;
        }
        m.params.push_back(word());
    }
    return true;
}

std::string format(const Message& m) {
    std::string out;
    if (!m.tags.empty()) {
        out += '@';
        bool first = true;
        for (const auto& [k, v] : m.tags) {
            if (!first) out += ';';
            first = false;
            out += k;
            if (!v.empty()) out += "=" + escapeTag(v);
        }
        out += ' ';
    }
    if (!m.source.empty()) out += ":" + m.source + " ";
    out += m.command;
    for (size_t i = 0; i < m.params.size(); ++i) {
        const std::string& p = m.params[i];
        const bool last = i + 1 == m.params.size();
        out += ' ';
        if (last && (p.empty() || p[0] == ':' || p.find(' ') != std::string::npos)) out += ':';
        out += p;
    }
    return out;
}

std::string line(const std::vector<std::string>& parts) {
    Message m;
    if (parts.empty()) return {};
    m.command = parts[0];
    m.params.assign(parts.begin() + 1, parts.end());
    return format(m);
}

std::string fold(const std::string& s, const std::string& casemapping) {
    const bool rfc = casemapping != "ascii";
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        else if (rfc && c == '[') c = '{';
        else if (rfc && c == ']') c = '}';
        else if (rfc && c == '\\') c = '|';
        else if (rfc && c == '~') c = '^';
    }
    return out;
}

bool isChannel(const std::string& target, const std::string& chantypes) {
    return !target.empty() && chantypes.find(target[0]) != std::string::npos;
}

std::string stripFormatting(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        switch (c) {
            case 0x02: case 0x1D: case 0x1F: case 0x16: case 0x1E: case 0x11: case 0x0F: break;
            case 0x03:  // colour: up to two digits, optionally ",bg" of up to two digits
                for (int n = 0; n < 2 && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]); ++n) ++i;
                if (i + 2 < s.size() && s[i + 1] == ',' && std::isdigit((unsigned char)s[i + 2])) {
                    ++i;
                    for (int n = 0; n < 2 && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]); ++n) ++i;
                }
                break;
            case 0x04:  // hex colour: 6 hex digits, optionally ",RRGGBB"
                for (int n = 0; n < 6 && i + 1 < s.size() && std::isxdigit((unsigned char)s[i + 1]); ++n) ++i;
                if (i + 2 < s.size() && s[i + 1] == ',' && std::isxdigit((unsigned char)s[i + 2])) {
                    ++i;
                    for (int n = 0; n < 6 && i + 1 < s.size() && std::isxdigit((unsigned char)s[i + 1]); ++n) ++i;
                }
                break;
            default: out += c;
        }
    }
    return out;
}

bool ctcp(const std::string& text, std::string& command, std::string& rest) {
    if (text.size() < 2 || text[0] != '\x01') return false;
    std::string body = text.substr(1);
    if (!body.empty() && body.back() == '\x01') body.pop_back();
    const size_t sp = body.find(' ');
    command = body.substr(0, sp);
    rest = sp == std::string::npos ? "" : body.substr(sp + 1);
    for (char& c : command) c = (char)std::toupper((unsigned char)c);
    return !command.empty();
}

namespace {
// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm), so
// no timegm() is needed.
long long daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
}  // namespace

long long parseTime(const std::string& iso) {
    int y, mo, d, h, mi, s, n = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d%n", &y, &mo, &d, &h, &mi, &s, &n) != 6) return -1;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return -1;
    long long ms = 0;
    if (iso[n] == '.') {  // fractions: the first three digits are the milliseconds
        int scale = 100;
        for (size_t i = n + 1; i < iso.size() && std::isdigit((unsigned char)iso[i]); ++i, scale /= 10)
            if (scale > 0) ms += (iso[i] - '0') * scale;
    }
    return (daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + s) * 1000 + ms;
}

std::string formatTime(long long ms) {
    const time_t tt = (time_t)(ms / 1000);
    const int millis = (int)(ms % 1000);
    std::tm tm{};
    gmtime_r(&tt, &tm);
    char buf[80];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec, millis);
    return buf;
}

std::string base64(const std::string& data) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < data.size(); i += 3) {
        const unsigned v = (unsigned char)data[i] << 16 | (unsigned char)data[i + 1] << 8 | (unsigned char)data[i + 2];
        out += t[v >> 18 & 63], out += t[v >> 12 & 63], out += t[v >> 6 & 63], out += t[v & 63];
    }
    if (i + 1 == data.size()) {
        const unsigned v = (unsigned char)data[i] << 16;
        out += t[v >> 18 & 63], out += t[v >> 12 & 63], out += "==";
    } else if (i + 2 == data.size()) {
        const unsigned v = (unsigned char)data[i] << 16 | (unsigned char)data[i + 1] << 8;
        out += t[v >> 18 & 63], out += t[v >> 12 & 63], out += t[v >> 6 & 63], out += '=';
    }
    return out;
}

std::vector<std::string> saslPlain(const std::string& user, const std::string& password) {
    const std::string b = base64(user + '\0' + user + '\0' + password);
    std::vector<std::string> out;
    for (size_t i = 0; i < b.size(); i += 400) out.push_back(b.substr(i, 400));
    if (b.empty() || b.size() % 400 == 0) out.push_back("+");
    return out;
}

}  // namespace irc
