// IRC messages (RFC 1459/2812 with IRCv3 message tags): parsing a line from
// the server and writing one to send, and the small helpers around them.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace irc {

struct Message {
    std::map<std::string, std::string> tags;  // values unescaped
    std::string source;                       // "nick!user@host" or a server, without the ':'
    std::string command;                      // upper case, e.g. "PRIVMSG" or "001"
    std::vector<std::string> params;          // the last one may contain spaces

    const std::string& param(size_t i) const;  // empty when missing
    std::string tag(const std::string& key) const;
    bool hasTag(const std::string& key) const { return tags.count(key) > 0; }
    std::string nick() const;  // the source's nick (or the whole source for a server)
};

// Parses one line (without CR LF); false when it has no command.
bool parse(const std::string& line, Message& out);
// The line for a message (without CR LF): the last parameter gets a ':'
// when it needs one. Tags are escaped.
std::string format(const Message& m);
// A line from a command and its parameters, e.g. line({"PRIVMSG", "#a", "hi there"}).
std::string line(const std::vector<std::string>& parts);

std::string escapeTag(const std::string& v);
std::string unescapeTag(const std::string& v);

// "nick!user@host" -> "nick".
std::string nickOf(const std::string& source);
// Lower case for comparing names, by the server's CASEMAPPING ("ascii" or
// "rfc1459", which also folds []\~ into {}|^).
std::string fold(const std::string& s, const std::string& casemapping = "rfc1459");
// A channel name, by the server's CHANTYPES (usually "#&").
bool isChannel(const std::string& target, const std::string& chantypes = "#&");

// Text without mIRC formatting: bold, colours, italics, underline, reverse,
// strikethrough, monospace and reset codes.
std::string stripFormatting(const std::string& s);
// CTCP: "\x01ACTION waves\x01" -> command "ACTION", text "waves".
bool ctcp(const std::string& text, std::string& command, std::string& rest);

// The server-time tag ("2026-12-13T17:12:25.123Z") as milliseconds since
// 1970; -1 when it can't be read.
long long parseTime(const std::string& iso);
std::string formatTime(long long unixMillis);  // the same form

// SASL PLAIN: base64 of "user\0user\0password", split into the 400-byte
// AUTHENTICATE chunks (with a "+" after a chunk of exactly 400).
std::vector<std::string> saslPlain(const std::string& user, const std::string& password);
std::string base64(const std::string& data);

}  // namespace irc
