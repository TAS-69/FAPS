#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A small strict JSON reader and writer for compiled packs and Kliffhanger's
// own state files. Objects keep their key order.
namespace faps::json {

struct Value {
    enum class Type { null, boolean, number, string, array, object };

    Type type = Type::null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    bool isNull() const { return type == Type::null; }
    bool isBool() const { return type == Type::boolean; }
    bool isNumber() const { return type == Type::number; }
    bool isString() const { return type == Type::string; }
    bool isArray() const { return type == Type::array; }
    bool isObject() const { return type == Type::object; }
    const Value* find(std::string_view key) const;
};

// Parses a whole document. On failure returns false and describes the first
// problem with its byte offset.
bool parse(std::string_view text, Value& out, std::string& error);

// Builds documents for writing.
class Writer {
public:
    void beginObject();
    void endObject();
    void beginArray();
    void endArray();
    void key(std::string_view name);
    void value(std::string_view text);
    void value(const char* text) { value(std::string_view(text)); }
    void value(bool flag);
    void value(std::int64_t number);
    const std::string& text() const { return text_; }

private:
    void separate();
    std::string text_;
    std::vector<bool> first_;
    bool afterKey_ = false;
};

}  // namespace faps::json
