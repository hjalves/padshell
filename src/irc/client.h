// The IRC protocol for one connection, without the socket: lines from the
// server go in (handle), lines to send come out (takeOut), and in between
// it keeps what an app shows: the buffers (the server's, channels, private
// conversations) with their lines, topics, members and unread counts.
// Everything runs on the app's thread, so it can be tested with lines alone.
//
// It speaks to any IRC server, and to the soju bouncer in particular, with
// the IRCv3 extensions soju offers:
// - sasl (PLAIN, with the connection's password) to log in;
// - soju.im/bouncer-networks: a connection without a network lists the
//   bouncer's networks (networks()); the app then opens one connection per
//   network, each bound to it with BOUNCER BIND (Config::bind);
// - draft/chathistory: a channel's or conversation's latest lines are
//   fetched when it opens, so the history is there after reconnecting;
// - draft/read-marker (or soju.im/read): what has been read is shared with
//   the user's other clients, and unread counts follow it;
// - server-time, message-tags, batch, echo-message, multi-prefix.
#pragma once
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "message.h"

namespace irc {

struct Line {
    enum Kind { Message, Action, Notice, Join, Part, Quit, Nick, Topic, Mode, Info, Error };
    Kind kind = Info;
    long long time = 0;  // milliseconds since 1970
    std::string nick;    // who said or did it
    std::string text;    // formatting stripped
    bool self = false;   // sent by this user
    bool highlight = false;  // mentions this user's nick
    std::string id;      // msgid tag, to drop the same line arriving twice
};

struct Member {
    std::string nick;
    std::string prefix;  // "@", "+", "@+"... with multi-prefix
};

struct Buffer {
    enum Kind { Server, Channel, Query };
    Kind kind = Server;
    std::string name;  // channel or nick; the server buffer's is the network's name
    std::string topic;
    bool joined = false;  // a channel this user is in
    std::map<std::string, Member> members;  // by folded nick
    std::deque<Line> lines;
    long long readTime = 0;  // the read marker (ms): lines at or before it are read
    int unread = 0;          // messages after the read marker
    bool highlight = false;  // one of them mentions this user, or is said to them privately
    bool historyAsked = false;
};

struct Network {
    std::string id;  // the bouncer's network id
    std::string name, state, error;  // state: connected, connecting, disconnected
};

struct Config {
    std::string nick, user, realname;
    std::string password;  // SASL PLAIN (or PASS when the server has no SASL); empty: none
    std::string bind;      // a bouncer network id to bind to (BOUNCER BIND); empty: none
    std::string serverName;  // the server buffer's name until the network says its own
};

class Client {
public:
    explicit Client(Config c);

    void start();                       // queues the registration (CAP LS, NICK, USER)
    void handle(const std::string& line);
    std::vector<std::string> takeOut();  // lines to send, without CR LF
    void setNow(long long ms) { now_ = ms; }  // the time for lines without a server-time tag

    bool registered() const { return registered_; }
    const std::string& nick() const { return nick_; }
    const std::string& networkName() const { return buffers_[0].name; }
    const std::string& error() const { return error_; }  // a login failure, say
    bool hasCap(const std::string& cap) const { return caps_.count(cap) > 0; }
    bool bouncer() const { return hasCap("soju.im/bouncer-networks"); }

    // The bouncer's networks (a connection without bind); `changed` once
    // after the list changes, for the app to open or close connections.
    const std::vector<Network>& networks() const { return networks_; }
    bool networksChanged() {
        const bool c = networksChanged_;
        networksChanged_ = false;
        return c;
    }

    // Live lines that mention this user or are said to them privately (not
    // the history), for notifications.
    struct Mention {
        std::string buffer;
        Line line;
    };
    std::vector<Mention> takeMentions() {
        std::vector<Mention> m;
        m.swap(mentions_);
        return m;
    }

    std::vector<Buffer>& buffers() { return buffers_; }
    const std::vector<Buffer>& buffers() const { return buffers_; }
    int find(const std::string& name) const;  // buffer index, -1 if none
    int openQuery(const std::string& nick);    // finds or makes it
    void close(int index);  // parts a channel; drops the buffer (not the server's)
    bool isChannel(const std::string& name) const { return irc::isChannel(name, chantypes_); }
    std::string fold(const std::string& s) const { return irc::fold(s, casemapping_); }

    // Sending. Text longer than fits in a line is split.
    void say(int buffer, const std::string& text);
    void action(int buffer, const std::string& text);
    void join(const std::string& channel, const std::string& key = {});
    void part(const std::string& channel, const std::string& reason = {});
    void changeNick(const std::string& nick);
    void topic(const std::string& channel, const std::string& text);
    void raw(const std::string& line) { send(line); }
    void quit(const std::string& reason);
    // Marks a buffer read up to its last line (and tells the bouncer).
    void markRead(int buffer);
    // Lines of local information in a buffer (command errors, help...).
    void note(int buffer, const std::string& text, Line::Kind kind = Line::Info);

    // Nicks in a buffer starting with `prefix` (folded), most recent speakers first.
    std::vector<std::string> complete(int buffer, const std::string& prefix) const;

    static constexpr size_t kMaxLines = 1000;  // per buffer
    static constexpr int kHistory = 100;       // lines fetched when a buffer opens

private:
    void send(const std::string& l) { out_.push_back(l); }
    void send(const std::vector<std::string>& parts) { out_.push_back(line(parts)); }
    void capLs(const Message& m);
    void capEnd();
    void isupport(const Message& m);
    void dispatch(const Message& m, bool history, std::vector<Line>* batchOut, const std::string& batchTarget);
    void message(const Message& m, bool history, std::vector<Line>* batchOut);
    int channelBuffer(const std::string& name, bool create);
    void add(int buffer, Line l);
    void addNumericInfo(const Message& m, bool error);
    void askHistory(int buffer);
    void setMarker(int buffer, long long t);
    void countUnread(Buffer& b);
    bool mentions(const std::string& text) const;
    long long timeOf(const Message& m) const;
    std::string splitPrefix(const std::string& nick, std::string& prefix) const;
    void sendText(int buffer, const std::string& text, bool action);

    Config cfg_;
    std::vector<std::string> out_;
    std::string nick_, error_;
    bool registered_ = false, capEnded_ = false, saslDone_ = false;
    std::set<std::string> available_, caps_;
    std::string casemapping_ = "rfc1459", chantypes_ = "#&", prefixModes_ = "ov", prefixChars_ = "@+";
    std::string chanmodes_[4] = {"beI", "k", "l", "imnpst"};  // CHANMODES: list, always, when set, never take a parameter
    std::string capLs_;  // a multi-line CAP LS being gathered
    std::vector<Buffer> buffers_;
    std::vector<Network> networks_;
    std::vector<Mention> mentions_;
    bool networksChanged_ = false;
    long long now_ = 0;
    int nickTries_ = 0;

    struct Batch {
        std::string type, target, parent;
        std::vector<Line> lines;
    };
    std::map<std::string, Batch> batches_;
    std::map<std::string, std::vector<Member>> names_;  // NAMES replies being gathered, by folded channel
};

}  // namespace irc
