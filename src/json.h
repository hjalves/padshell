// A small JSON reader: enough for API answers (the weather's forecast).
// Parses the whole text into a tree; numbers are doubles.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    double number(double fallback = 0) const { return type_ == Type::Number ? num_ : fallback; }
    bool boolean(bool fallback = false) const { return type_ == Type::Bool ? num_ != 0 : fallback; }
    const std::string& string() const { return str_; }  // empty unless a string
    const std::vector<Value>& items() const { return items_; }  // an array's
    const std::vector<std::pair<std::string, Value>>& members() const { return members_; }  // an object's

    // An object's member, or a null value when there's none (so lookups chain).
    const Value& operator[](std::string_view key) const;
    // An array's item, or a null value.
    const Value& operator[](size_t i) const;
    size_t size() const { return type_ == Type::Array ? items_.size() : members_.size(); }

private:
    friend class Parser;
    Type type_ = Type::Null;
    double num_ = 0;
    std::string str_;
    std::vector<Value> items_;
    std::vector<std::pair<std::string, Value>> members_;
};

// Parses `text`; false (with `error` saying where) when it isn't JSON.
bool parse(std::string_view text, Value& out, std::string* error = nullptr);

}  // namespace json
