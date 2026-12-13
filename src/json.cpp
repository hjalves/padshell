#include "json.h"
#include <cstdint>

#include <cstdlib>

namespace json {

namespace {
const Value kNull;

void appendUtf8(std::string& s, uint32_t c) {
    if (c < 0x80) {
        s += (char)c;
    } else if (c < 0x800) {
        s += (char)(0xC0 | c >> 6);
        s += (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        s += (char)(0xE0 | c >> 12);
        s += (char)(0x80 | (c >> 6 & 0x3F));
        s += (char)(0x80 | (c & 0x3F));
    } else {
        s += (char)(0xF0 | c >> 18);
        s += (char)(0x80 | (c >> 12 & 0x3F));
        s += (char)(0x80 | (c >> 6 & 0x3F));
        s += (char)(0x80 | (c & 0x3F));
    }
}
}  // namespace

const Value& Value::operator[](std::string_view key) const {
    if (type_ == Type::Object)
        for (const auto& [k, v] : members_)
            if (k == key) return v;
    return kNull;
}

const Value& Value::operator[](size_t i) const {
    return type_ == Type::Array && i < items_.size() ? items_[i] : kNull;
}

class Parser {
public:
    explicit Parser(std::string_view t) : t_(t) {}

    bool document(Value& out) {
        if (!value(out, 0)) return false;
        space();
        if (p_ != t_.size()) return fail("text after the value");
        return true;
    }
    std::string error;

private:
    std::string_view t_;
    size_t p_ = 0;

    bool fail(const char* what) {
        error = std::string(what) + " at byte " + std::to_string(p_);
        return false;
    }
    void space() {
        while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\n' || t_[p_] == '\r')) ++p_;
    }
    bool literal(std::string_view word) {
        if (t_.substr(p_, word.size()) != word) return false;
        p_ += word.size();
        return true;
    }

    bool value(Value& v, int depth) {
        if (depth > 64) return fail("nested too deeply");
        space();
        if (p_ >= t_.size()) return fail("unexpected end");
        const char c = t_[p_];
        if (c == '{') return object(v, depth);
        if (c == '[') return array(v, depth);
        if (c == '"') {
            v.type_ = Value::Type::String;
            return string(v.str_);
        }
        if (literal("true")) {
            v.type_ = Value::Type::Bool;
            v.num_ = 1;
            return true;
        }
        if (literal("false")) {
            v.type_ = Value::Type::Bool;
            v.num_ = 0;
            return true;
        }
        if (literal("null")) {
            v.type_ = Value::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return number(v);
        return fail("unexpected character");
    }

    bool number(Value& v) {
        const size_t start = p_;
        if (t_[p_] == '-') ++p_;
        auto digits = [&] {
            const size_t s = p_;
            while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
            return p_ > s;
        };
        if (!digits()) return fail("bad number");
        if (p_ < t_.size() && t_[p_] == '.') {
            ++p_;
            if (!digits()) return fail("bad number");
        }
        if (p_ < t_.size() && (t_[p_] == 'e' || t_[p_] == 'E')) {
            ++p_;
            if (p_ < t_.size() && (t_[p_] == '+' || t_[p_] == '-')) ++p_;
            if (!digits()) return fail("bad number");
        }
        v.type_ = Value::Type::Number;
        v.num_ = std::strtod(std::string(t_.substr(start, p_ - start)).c_str(), nullptr);
        return true;
    }

    bool hex4(uint32_t& out) {
        if (p_ + 4 > t_.size()) return fail("bad escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = t_[p_++];
            out <<= 4;
            if (h >= '0' && h <= '9') out |= h - '0';
            else if (h >= 'a' && h <= 'f') out |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') out |= h - 'A' + 10;
            else return fail("bad escape");
        }
        return true;
    }

    bool string(std::string& s) {
        ++p_;  // the opening quote
        while (true) {
            if (p_ >= t_.size()) return fail("unterminated string");
            const char c = t_[p_++];
            if (c == '"') return true;
            if ((unsigned char)c < 0x20) return fail("control character in a string");
            if (c != '\\') {
                s += c;
                continue;
            }
            if (p_ >= t_.size()) return fail("unterminated string");
            switch (const char e = t_[p_++]) {
                case '"': s += '"'; break;
                case '\\': s += '\\'; break;
                case '/': s += '/'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'n': s += '\n'; break;
                case 'r': s += '\r'; break;
                case 't': s += '\t'; break;
                case 'u': {
                    uint32_t c1;
                    if (!hex4(c1)) return false;
                    if (c1 >= 0xD800 && c1 <= 0xDBFF && t_.substr(p_, 2) == "\\u") {
                        p_ += 2;
                        uint32_t c2;
                        if (!hex4(c2)) return false;
                        if (c2 >= 0xDC00 && c2 <= 0xDFFF) c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                        else appendUtf8(s, 0xFFFD), c1 = c2;
                    }
                    if (c1 >= 0xD800 && c1 <= 0xDFFF) c1 = 0xFFFD;  // a lone surrogate
                    appendUtf8(s, c1);
                    break;
                }
                default: (void)e; return fail("bad escape");
            }
        }
    }

    bool array(Value& v, int depth) {
        ++p_;
        v.type_ = Value::Type::Array;
        space();
        if (p_ < t_.size() && t_[p_] == ']') {
            ++p_;
            return true;
        }
        while (true) {
            v.items_.emplace_back();
            if (!value(v.items_.back(), depth + 1)) return false;
            space();
            if (p_ >= t_.size()) return fail("unterminated array");
            const char c = t_[p_++];
            if (c == ']') return true;
            if (c != ',') return fail("expected , or ]");
        }
    }

    bool object(Value& v, int depth) {
        ++p_;
        v.type_ = Value::Type::Object;
        space();
        if (p_ < t_.size() && t_[p_] == '}') {
            ++p_;
            return true;
        }
        while (true) {
            space();
            if (p_ >= t_.size() || t_[p_] != '"') return fail("expected a key");
            std::string key;
            if (!string(key)) return false;
            space();
            if (p_ >= t_.size() || t_[p_++] != ':') return fail("expected :");
            v.members_.emplace_back(std::move(key), Value());
            if (!value(v.members_.back().second, depth + 1)) return false;
            space();
            if (p_ >= t_.size()) return fail("unterminated object");
            const char c = t_[p_++];
            if (c == '}') return true;
            if (c != ',') return fail("expected , or }");
        }
    }
};

bool parse(std::string_view text, Value& out, std::string* error) {
    Parser p(text);
    out = Value();
    if (p.document(out)) return true;
    if (error) *error = p.error;
    out = Value();
    return false;
}

}  // namespace json
