#include "client.h"

#include <algorithm>
#include <sstream>

#include "../utf8.h"

namespace irc {

namespace {

// The capabilities asked for, when the server offers them.
const char* const kWanted[] = {
    "sasl", "server-time", "message-tags", "batch", "echo-message", "multi-prefix",
    "draft/chathistory", "draft/read-marker", "soju.im/read",
    "soju.im/bouncer-networks", "soju.im/bouncer-networks-notify",
};

bool isMessage(Line::Kind k) { return k == Line::Message || k == Line::Action || k == Line::Notice; }

// A line meant for this user: one mentioning them, or anything said to them
// in a private conversation.
bool forMe(const Buffer& b, const Line& l) {
    return l.highlight || (b.kind == Buffer::Query && l.kind != Line::Notice && isMessage(l.kind) && !l.self);
}

// The rest of the parameters from `from`, joined by spaces (numerics' text).
std::string joinParams(const Message& m, size_t from) {
    std::string s;
    for (size_t i = from; i < m.params.size(); ++i) s += (s.empty() ? "" : " ") + m.params[i];
    return s;
}

// Splits text into pieces of at most `max` bytes, at a space when there is
// one in the second half, never inside a UTF-8 character.
std::vector<std::string> chunks(const std::string& text, size_t max) {
    std::vector<std::string> out;
    size_t i = 0;
    while (text.size() - i > max) {
        size_t end = i + max;
        while (end > i && (text[end] & 0xC0) == 0x80) --end;  // not inside a character
        const size_t sp = text.rfind(' ', end);
        if (sp != std::string::npos && sp > i + max / 2) end = sp + 1;
        out.push_back(text.substr(i, end - i));
        i = end;
    }
    out.push_back(text.substr(i));
    return out;
}

}  // namespace

Client::Client(Config c) : cfg_(std::move(c)) {
    nick_ = cfg_.nick;
    Buffer server;
    server.kind = Buffer::Server;
    server.name = cfg_.serverName;
    buffers_.push_back(server);
}

void Client::start() {
    send("CAP LS 302");
    send({"NICK", nick_});
    send({"USER", cfg_.user.empty() ? nick_ : cfg_.user, "0", "*", cfg_.realname.empty() ? nick_ : cfg_.realname});
}

std::vector<std::string> Client::takeOut() {
    std::vector<std::string> out;
    out.swap(out_);
    return out;
}

long long Client::timeOf(const Message& m) const {
    const long long t = m.hasTag("time") ? parseTime(m.tag("time")) : -1;
    return t >= 0 ? t : now_;
}

// --- registration -----------------------------------------------------------------

void Client::capLs(const Message& m) {
    // "CAP * LS * :a b" continues on the next line; "CAP * LS :c d" ends.
    const bool more = m.params.size() >= 4 && m.param(2) == "*";
    capLs_ += (capLs_.empty() ? "" : " ") + m.params.back();
    if (more) return;
    std::istringstream in(capLs_);
    capLs_.clear();
    std::string tok;
    while (in >> tok) available_.insert(tok.substr(0, tok.find('=')));
    std::string req;
    for (const char* w : kWanted) {
        if (!available_.count(w)) continue;
        if (std::string(w) == "sasl" && cfg_.password.empty()) continue;
        req += (req.empty() ? "" : " ") + std::string(w);
    }
    if (req.empty()) return capEnd();
    send({"CAP", "REQ", req});
}

void Client::capEnd() {
    if (capEnded_) return;
    capEnded_ = true;
    if (!saslDone_ && !cfg_.password.empty() && !caps_.count("sasl")) send({"PASS", cfg_.password});
    if (!cfg_.bind.empty() && caps_.count("soju.im/bouncer-networks")) send({"BOUNCER", "BIND", cfg_.bind});
    send("CAP END");
}

void Client::isupport(const Message& m) {
    for (size_t i = 1; i + 1 < m.params.size(); ++i) {
        const std::string& t = m.params[i];
        const size_t eq = t.find('=');
        const std::string key = t.substr(0, eq), value = eq == std::string::npos ? "" : t.substr(eq + 1);
        if (key == "CASEMAPPING") casemapping_ = value;
        else if (key == "CHANTYPES") chantypes_ = value;
        else if (key == "NETWORK" && !value.empty() && cfg_.bind.empty()) buffers_[0].name = value;  // a bound one keeps the bouncer's name
        else if (key == "PREFIX" && value.size() > 2 && value[0] == '(') {
            const size_t close = value.find(')');
            if (close != std::string::npos) {
                prefixModes_ = value.substr(1, close - 1);
                prefixChars_ = value.substr(close + 1);
            }
        } else if (key == "CHANMODES") {
            std::istringstream in(value);
            std::string part;
            for (int k = 0; k < 4 && std::getline(in, part, ','); ++k) chanmodes_[k] = part;
        }
    }
}

// --- incoming ----------------------------------------------------------------------

void Client::handle(const std::string& raw) {
    Message m;
    if (!parse(raw, m)) return;

    if (m.command == "BATCH") {
        const std::string& ref = m.param(0);
        if (ref.size() < 2) return;
        if (ref[0] == '+') {
            Batch b;
            b.type = m.param(1);
            b.target = m.param(2);
            b.parent = m.tag("batch");
            batches_[ref.substr(1)] = b;
        } else if (ref[0] == '-') {
            auto it = batches_.find(ref.substr(1));
            if (it == batches_.end()) return;
            Batch b = std::move(it->second);
            batches_.erase(it);
            if (b.type == "chathistory" && !b.target.empty()) {
                // The history goes in among the lines already there, in time order.
                const int idx = isChannel(b.target) ? channelBuffer(b.target, true) : openQuery(b.target);
                Buffer& buf = buffers_[idx];
                std::set<std::string> ids;
                for (const Line& l : buf.lines)
                    if (!l.id.empty()) ids.insert(l.id);
                for (Line& l : b.lines)
                    if (l.id.empty() || !ids.count(l.id)) buf.lines.push_back(std::move(l));
                std::stable_sort(buf.lines.begin(), buf.lines.end(),
                                 [](const Line& a, const Line& c) { return a.time < c.time; });
                while (buf.lines.size() > kMaxLines) buf.lines.pop_front();
                if (buf.readTime > 0) countUnread(buf);
            }
        }
        return;
    }

    // Inside a chathistory batch (perhaps nested), lines are history.
    std::string ref = m.tag("batch");
    Batch* history = nullptr;
    for (int depth = 0; !ref.empty() && depth < 8; ++depth) {
        auto it = batches_.find(ref);
        if (it == batches_.end()) break;
        if (it->second.type == "chathistory") {
            history = &it->second;
            break;
        }
        ref = it->second.parent;
    }
    dispatch(m, history != nullptr, history ? &history->lines : nullptr, history ? history->target : "");
}

int Client::find(const std::string& name) const {
    const std::string f = fold(name);
    for (int i = 1; i < (int)buffers_.size(); ++i)
        if (fold(buffers_[i].name) == f) return i;
    return -1;
}

int Client::channelBuffer(const std::string& name, bool create) {
    int i = find(name);
    if (i >= 0 || !create) return i;
    Buffer b;
    b.kind = Buffer::Channel;
    b.name = name;
    // Channels after the other channels, before the conversations.
    auto pos = std::find_if(buffers_.begin() + 1, buffers_.end(), [](const Buffer& x) { return x.kind == Buffer::Query; });
    i = (int)(pos - buffers_.begin());
    buffers_.insert(pos, std::move(b));
    return i;
}

int Client::openQuery(const std::string& nick) {
    int i = find(nick);
    if (i >= 0) return i;
    Buffer b;
    b.kind = Buffer::Query;
    b.name = nick;
    buffers_.push_back(std::move(b));
    i = (int)buffers_.size() - 1;
    if (registered_) {
        askHistory(i);
        if (hasCap("draft/read-marker")) send({"MARKREAD", nick});
    }
    return i;
}

void Client::askHistory(int idx) {
    Buffer& b = buffers_[idx];
    if (b.historyAsked || !hasCap("draft/chathistory") || (bouncer() && cfg_.bind.empty())) return;
    b.historyAsked = true;
    send({"CHATHISTORY", "LATEST", b.name, "*", std::to_string(kHistory)});
}

bool Client::mentions(const std::string& text) const {
    if (nick_.empty()) return false;
    const std::string t = fold(text), n = fold(nick_);
    auto word = [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '[' || c == ']' ||
                                    c == '{' || c == '}' || c == '\\' || c == '|' || c == '^' || c == '`'; };
    for (size_t p = t.find(n); p != std::string::npos; p = t.find(n, p + 1)) {
        const bool before = p == 0 || !word(t[p - 1]);
        const bool after = p + n.size() >= t.size() || !word(t[p + n.size()]);
        if (before && after) return true;
    }
    return false;
}

void Client::countUnread(Buffer& b) {
    b.unread = 0;
    b.highlight = false;
    for (const Line& l : b.lines)
        if (isMessage(l.kind) && !l.self && l.time > b.readTime) {
            ++b.unread;
            b.highlight = b.highlight || forMe(b, l);
        }
}

void Client::add(int idx, Line l) {
    if (idx < 0 || idx >= (int)buffers_.size()) return;
    Buffer& b = buffers_[idx];
    if (!l.id.empty()) {  // the same message again (say, live and in the history)
        int n = 0;
        for (auto it = b.lines.rbegin(); it != b.lines.rend() && n < 200; ++it, ++n)
            if (it->id == l.id) return;
    }
    if (isMessage(l.kind) && !l.self && l.time > b.readTime) {
        ++b.unread;
        b.highlight = b.highlight || forMe(b, l);
    }
    if (forMe(b, l)) mentions_.push_back({b.name, l});
    b.lines.push_back(std::move(l));
    while (b.lines.size() > kMaxLines) b.lines.pop_front();
}

void Client::note(int idx, const std::string& text, Line::Kind kind) {
    Line l;
    l.kind = kind;
    l.time = now_;
    l.text = text;
    add(idx, std::move(l));
}

void Client::setMarker(int idx, long long t) {
    if (idx < 0) return;
    Buffer& b = buffers_[idx];
    b.readTime = t;
    countUnread(b);
}

std::string Client::splitPrefix(const std::string& nick, std::string& prefix) const {
    size_t i = 0;
    while (i < nick.size() && prefixChars_.find(nick[i]) != std::string::npos) ++i;
    prefix = nick.substr(0, i);
    return nick.substr(i);
}

void Client::addNumericInfo(const Message& m, bool error) {
    // The text: the parameters after our nick. Some name a channel first,
    // and go to its buffer when it's open.
    int idx = 0;
    size_t from = 1;
    if (m.params.size() > 2) {
        const int b = find(m.param(1));
        if (b >= 0) idx = b, from = 2;
    }
    Line l;
    l.kind = error ? Line::Error : Line::Info;
    l.time = timeOf(m);
    l.text = stripFormatting(joinParams(m, from));
    if (!l.text.empty()) add(idx, std::move(l));
}

void Client::message(const Message& m, bool history, std::vector<Line>* batchOut) {
    if (m.command == "TAGMSG") return;
    std::string target = m.param(0);
    const std::string from = m.nick();
    const bool self = !from.empty() && fold(from) == fold(nick_);
    std::string text = m.param(1);
    Line l;
    l.kind = m.command == "NOTICE" ? Line::Notice : Line::Message;
    std::string cmd, rest;
    if (ctcp(text, cmd, rest)) {
        if (cmd != "ACTION") {
            // Answer the usual queries (not from the history, not to ourselves).
            if (!history && !self && m.command == "PRIVMSG") {
                if (cmd == "VERSION") send({"NOTICE", from, "\x01VERSION padshell\x01"});
                else if (cmd == "PING") send({"NOTICE", from, "\x01PING " + rest + "\x01"});
            }
            return;
        }
        l.kind = Line::Action;
        text = rest;
    }
    l.time = timeOf(m);
    l.nick = from;
    l.text = stripFormatting(text);
    l.self = self;
    l.id = m.tag("msgid");
    // "@#channel" (to its operators) goes to #channel.
    while (target.size() > 1 && prefixChars_.find(target[0]) != std::string::npos && isChannel(target.substr(1)))
        target.erase(0, 1);
    const bool channel = isChannel(target);
    l.highlight = !self && mentions(l.text);
    if (history) {
        batchOut->push_back(std::move(l));
        return;
    }
    int idx;
    if (channel) idx = channelBuffer(target, true);
    else if (self) idx = openQuery(target);
    else if (from.empty() || m.source.find('!') == std::string::npos || !registered_) idx = 0;  // the server's
    else if (l.kind == Line::Notice) idx = std::max(0, find(from));  // notices don't open conversations
    else idx = openQuery(from);
    add(idx, std::move(l));
}

void Client::dispatch(const Message& m, bool history, std::vector<Line>* batchOut, const std::string& batchTarget) {
    const std::string& c = m.command;
    const std::string who = m.nick();
    const bool self = !who.empty() && fold(who) == fold(nick_);
    auto event = [&](Line::Kind kind, const std::string& text, const std::string& nick = {}) {
        Line l;
        l.kind = kind;
        l.time = timeOf(m);
        l.nick = nick.empty() ? who : nick;
        l.text = text;
        l.self = self;
        l.id = m.tag("msgid");
        return l;
    };

    if (c == "PRIVMSG" || c == "NOTICE" || c == "TAGMSG") return message(m, history, batchOut);
    if (history) {
        // Other events in the history (with event-playback): kept as they are.
        if (c == "CHATHISTORY" && m.param(0) == "TARGETS") return;  // not a chathistory batch
        (void)batchTarget;
        return;
    }

    if (c == "PING") return send({"PONG", m.param(0)});
    if (c == "CAP") {
        const std::string& sub = m.param(1);
        if (sub == "LS") return capLs(m);
        if (sub == "ACK") {
            std::istringstream in(m.params.back());
            std::string cap;
            while (in >> cap) {
                if (cap[0] == '-') caps_.erase(cap.substr(1));
                else caps_.insert(cap);
            }
            if (capEnded_) return;
            if (caps_.count("sasl") && !saslDone_) return send("AUTHENTICATE PLAIN");
            return capEnd();
        }
        if (sub == "NAK") return capEnd();
        if (sub == "NEW") {
            std::istringstream in(m.params.back());
            std::string cap;
            std::string req;
            while (in >> cap) {
                cap = cap.substr(0, cap.find('='));
                available_.insert(cap);
                for (const char* w : kWanted)
                    if (cap == w && cap != "sasl" && !caps_.count(cap)) req += (req.empty() ? "" : " ") + cap;
            }
            if (!req.empty()) send({"CAP", "REQ", req});
            return;
        }
        if (sub == "DEL") {
            std::istringstream in(m.params.back());
            std::string cap;
            while (in >> cap) caps_.erase(cap), available_.erase(cap);
        }
        return;
    }
    if (c == "AUTHENTICATE") {
        if (m.param(0) == "+")
            for (const std::string& chunk : saslPlain(cfg_.user.empty() ? nick_ : cfg_.user, cfg_.password))
                send({"AUTHENTICATE", chunk});
        return;
    }
    if (c == "903") {  // logged in
        saslDone_ = true;
        return capEnd();
    }
    if (c == "902" || c == "904" || c == "905" || c == "906" || c == "908") {
        if (c == "904" || c == "902") error_ = "The login was refused: check the user and the password.";
        addNumericInfo(m, true);
        if (c != "908") capEnd();
        return;
    }
    if (c == "001") {
        registered_ = true;
        nick_ = m.param(0);
        addNumericInfo(m, false);
        // Conversations with recent messages come back (a bound or plain connection).
        if (hasCap("draft/chathistory") && !(bouncer() && cfg_.bind.empty()))
            send({"CHATHISTORY", "TARGETS", "timestamp=" + formatTime(now_ + 60000),
                  "timestamp=" + formatTime(now_ - 7LL * 24 * 3600 * 1000), "50"});
        return;
    }
    if (c == "005") return isupport(m);
    if (c == "433" && !registered_) {  // nick taken: try another
        nick_ = (++nickTries_ < 4 ? nick_ + "_" : cfg_.nick + std::to_string(nickTries_));
        return send({"NICK", nick_});
    }
    if (c == "ERROR") {
        if (!registered_ && error_.empty()) error_ = m.param(0);
        return add(0, event(Line::Error, m.param(0), "*"));
    }
    if (c == "BOUNCER") {
        if (m.param(0) != "NETWORK") return;
        const std::string& id = m.param(1);
        auto it = std::find_if(networks_.begin(), networks_.end(), [&](const Network& n) { return n.id == id; });
        if (m.param(2) == "*") {  // deleted
            if (it != networks_.end()) networks_.erase(it);
            networksChanged_ = true;
            return;
        }
        if (it == networks_.end()) {
            networks_.push_back({id, "", "", ""});
            it = networks_.end() - 1;
        }
        // Attributes as tags: "name=libera;state=connected"; empty values remove.
        std::istringstream in(m.param(2));
        std::string kv;
        while (std::getline(in, kv, ';')) {
            const size_t eq = kv.find('=');
            const std::string k = kv.substr(0, eq), v = eq == std::string::npos ? "" : unescapeTag(kv.substr(eq + 1));
            if (k == "name") it->name = v;
            else if (k == "state") it->state = v;
            else if (k == "error") it->error = v;
        }
        networksChanged_ = true;
        return;
    }
    if (c == "CHATHISTORY" && m.param(0) == "TARGETS") {
        const std::string& target = m.param(1);
        if (!isChannel(target)) openQuery(target);
        return;
    }
    if (c == "MARKREAD" || c == "READ") {
        const int idx = find(m.param(0));
        const std::string ts = m.param(1);
        if (idx >= 0 && ts.rfind("timestamp=", 0) == 0) {
            const long long t = parseTime(ts.substr(10));
            if (t >= 0) setMarker(idx, t);
        }
        return;
    }
    if (c == "JOIN") {
        const std::string& chan = m.param(0);
        const int idx = channelBuffer(chan, self);
        if (idx < 0) return;
        Buffer& b = buffers_[idx];
        if (self) {
            b.joined = true;
            b.members.clear();
            add(idx, event(Line::Join, "joined " + chan));
            askHistory(idx);
        } else {
            b.members[fold(who)] = {who, ""};
            add(idx, event(Line::Join, "joined"));
        }
        return;
    }
    if (c == "PART" || c == "KICK") {
        const std::string& chan = m.param(0);
        const int idx = find(chan);
        if (idx < 0) return;
        Buffer& b = buffers_[idx];
        const std::string gone = c == "KICK" ? m.param(1) : who;
        const std::string reason = c == "KICK" ? m.param(2) : m.param(1);
        std::string text = c == "KICK" ? "was kicked by " + who : "left";
        if (!reason.empty()) text += " (" + stripFormatting(reason) + ")";
        add(idx, event(Line::Part, text, gone));
        if (fold(gone) == fold(nick_)) {
            b.joined = false;
            b.members.clear();
        } else {
            b.members.erase(fold(gone));
        }
        return;
    }
    if (c == "QUIT") {
        const std::string text = "quit" + (m.param(0).empty() ? "" : " (" + stripFormatting(m.param(0)) + ")");
        for (int i = 1; i < (int)buffers_.size(); ++i)
            if (buffers_[i].members.erase(fold(who)) || (buffers_[i].kind == Buffer::Query && fold(buffers_[i].name) == fold(who)))
                add(i, event(Line::Quit, text));
        return;
    }
    if (c == "NICK") {
        const std::string& to = m.param(0);
        if (self) nick_ = to;
        for (int i = 1; i < (int)buffers_.size(); ++i) {
            Buffer& b = buffers_[i];
            auto it = b.members.find(fold(who));
            const bool query = b.kind == Buffer::Query && fold(b.name) == fold(who);
            if (it == b.members.end() && !query && !(self && b.kind == Buffer::Channel && b.joined)) continue;
            if (it != b.members.end()) {
                Member mem = it->second;
                b.members.erase(it);
                mem.nick = to;
                b.members[fold(to)] = mem;
            }
            if (query) b.name = to;
            add(i, event(Line::Nick, "is now known as " + to));
        }
        if (self) add(0, event(Line::Nick, "is now known as " + to));
        return;
    }
    if (c == "TOPIC") {
        const int idx = find(m.param(0));
        if (idx < 0) return;
        buffers_[idx].topic = stripFormatting(m.param(1));
        add(idx, event(Line::Topic, "set the topic: " + buffers_[idx].topic));
        return;
    }
    if (c == "332") {
        const int idx = find(m.param(1));
        if (idx >= 0) buffers_[idx].topic = stripFormatting(m.param(2));
        return;
    }
    if (c == "331") {
        const int idx = find(m.param(1));
        if (idx >= 0) buffers_[idx].topic.clear();
        return;
    }
    if (c == "353") {  // names: "= #chan :@op +voice nick"
        std::vector<Member>& list = names_[fold(m.param(2))];
        std::istringstream in(m.param(3));
        std::string n;
        while (in >> n) {
            Member mem;
            mem.nick = nickOf(splitPrefix(n, mem.prefix));
            list.push_back(mem);
        }
        return;
    }
    if (c == "366") {
        const std::string key = fold(m.param(1));
        const int idx = find(m.param(1));
        if (idx >= 0) {
            Buffer& b = buffers_[idx];
            b.members.clear();
            for (const Member& mem : names_[key]) b.members[fold(mem.nick)] = mem;
        }
        names_.erase(key);
        return;
    }
    if (c == "MODE") {
        const std::string& target = m.param(0);
        if (!isChannel(target)) return;
        const int idx = find(target);
        if (idx < 0) return;
        Buffer& b = buffers_[idx];
        // Follow the members' prefixes: +o nick, -v nick...
        const std::string& modes = m.param(1);
        size_t arg = 2;
        bool plus = true;
        for (char ch : modes) {
            if (ch == '+' || ch == '-') {
                plus = ch == '+';
                continue;
            }
            const size_t pm = prefixModes_.find(ch);
            if (pm != std::string::npos) {
                auto it = b.members.find(fold(m.param(arg++)));
                if (it == b.members.end() || pm >= prefixChars_.size()) continue;
                std::string& p = it->second.prefix;
                const char sym = prefixChars_[pm];
                if (plus && p.find(sym) == std::string::npos) {
                    p += sym;
                    std::sort(p.begin(), p.end(), [&](char a, char z) { return prefixChars_.find(a) < prefixChars_.find(z); });
                } else if (!plus) {
                    p.erase(std::remove(p.begin(), p.end(), sym), p.end());
                }
            } else if (chanmodes_[0].find(ch) != std::string::npos || chanmodes_[1].find(ch) != std::string::npos ||
                       (plus && chanmodes_[2].find(ch) != std::string::npos)) {
                ++arg;
            }
        }
        add(idx, event(Line::Mode, "sets mode " + joinParams(m, 1)));
        return;
    }
    if (c == "INVITE") return add(0, event(Line::Info, "invites you to " + m.param(1)));
    if (c.size() == 3 && std::isdigit((unsigned char)c[0])) {
        // The rest of the numerics: errors and information, in words.
        static const std::set<std::string> quiet = {"002", "003", "004", "005", "250", "251", "252", "253", "254",
                                                    "255", "265", "266", "221", "329", "333", "366", "375", "376",
                                                    "396", "422", "900", "901"};
        if (quiet.count(c)) return;
        return addNumericInfo(m, c[0] == '4' || c[0] == '5');
    }
}

// --- outgoing ----------------------------------------------------------------------

void Client::sendText(int idx, const std::string& text, bool action) {
    if (idx <= 0 || idx >= (int)buffers_.size()) return;
    const std::string target = buffers_[idx].name;
    std::istringstream in(text);
    std::string para;
    while (std::getline(in, para)) {
        if (para.empty()) continue;
        for (const std::string& piece : chunks(para, 400)) {
            send({"PRIVMSG", target, action ? "\x01" "ACTION " + piece + "\x01" : piece});
            if (hasCap("echo-message")) continue;  // it comes back from the server
            Line l;
            l.kind = action ? Line::Action : Line::Message;
            l.time = now_;
            l.nick = nick_;
            l.text = piece;
            l.self = true;
            add(idx, std::move(l));
        }
    }
}

void Client::say(int idx, const std::string& text) { sendText(idx, text, false); }
void Client::action(int idx, const std::string& text) { sendText(idx, text, true); }

void Client::join(const std::string& channel, const std::string& key) {
    if (key.empty()) send({"JOIN", channel});
    else send({"JOIN", channel, key});
}

void Client::part(const std::string& channel, const std::string& reason) {
    if (reason.empty()) send({"PART", channel});
    else send({"PART", channel, reason});
}

void Client::changeNick(const std::string& nick) { send({"NICK", nick}); }

void Client::topic(const std::string& channel, const std::string& text) { send({"TOPIC", channel, text}); }

void Client::quit(const std::string& reason) { send({"QUIT", reason}); }

void Client::close(int idx) {
    if (idx <= 0 || idx >= (int)buffers_.size()) return;
    const Buffer& b = buffers_[idx];
    if (b.kind == Buffer::Channel && b.joined) part(b.name);
    buffers_.erase(buffers_.begin() + idx);
}

void Client::markRead(int idx) {
    if (idx < 0 || idx >= (int)buffers_.size()) return;
    Buffer& b = buffers_[idx];
    const long long last = b.lines.empty() ? 0 : b.lines.back().time;
    if (last > b.readTime) {
        b.readTime = last;
        if (idx > 0 && registered_) {
            const std::string cmd = hasCap("draft/read-marker") ? "MARKREAD" : hasCap("soju.im/read") ? "READ" : "";
            if (!cmd.empty()) send({cmd, b.name, "timestamp=" + formatTime(last)});
        }
    }
    b.unread = 0;
    b.highlight = false;
}

std::vector<std::string> Client::complete(int idx, const std::string& prefix) const {
    std::vector<std::string> out;
    if (idx < 0 || idx >= (int)buffers_.size()) return out;
    const Buffer& b = buffers_[idx];
    const std::string p = fold(prefix);
    auto matches = [&](const std::string& n) { return fold(n).rfind(p, 0) == 0 && fold(n) != fold(nick_); };
    std::set<std::string> seen;
    for (auto it = b.lines.rbegin(); it != b.lines.rend(); ++it) {  // recent speakers first
        if (it->nick.empty() || !matches(it->nick) || seen.count(fold(it->nick))) continue;
        if (b.kind == Buffer::Channel && !b.members.count(fold(it->nick))) continue;
        seen.insert(fold(it->nick));
        out.push_back(it->nick);
    }
    for (const auto& [k, mem] : b.members)
        if (matches(mem.nick) && !seen.count(k)) out.push_back(mem.nick);
    if (b.kind == Buffer::Query && matches(b.name) && !seen.count(fold(b.name))) out.push_back(b.name);
    return out;
}

}  // namespace irc
