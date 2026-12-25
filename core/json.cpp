#include "json.h"
#include "lang.h"

#include <cstdio>
#include <cstdlib>

namespace faps::json {
namespace {

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    bool document(Value& out, std::string& error) {
        skip();
        if (!value(out, 0)) {
            error = message_;
            return false;
        }
        skip();
        if (at_ != text_.size()) {
            fail(TR_MARK("unexpected text after the document"));
            error = message_;
            return false;
        }
        return true;
    }

private:
    bool fail(const char* what) {
        // Translators: what is wrong with a JSON file, and where in it: {n} is how many bytes into the file.
        if (message_.empty()) message_ = TR_SAY("{what} at byte {n}", lang::inner("what", what), {"n", at_});
        return false;
    }

    void skip() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\n' || text_[at_] == '\r'))
            ++at_;
    }

    bool literal(std::string_view word) {
        // Translators: a word in a JSON file that is not true, false or null.
        if (text_.substr(at_, word.size()) != word) return fail(TR_MARK("unknown literal"));
        at_ += word.size();
        return true;
    }

    bool value(Value& out, int depth) {
        // Translators: lists inside lists inside lists, too many deep.
        if (depth > 128) return fail(TR_MARK("nesting too deep"));
        if (at_ >= text_.size()) return fail(TR_MARK("unexpected end of text"));
        switch (text_[at_]) {
        case '{': return object(out, depth);
        case '[': return array(out, depth);
        case '"': out.type = Value::Type::string; return string(out.string);
        case 't': out.type = Value::Type::boolean; out.boolean = true; return literal("true");
        case 'f': out.type = Value::Type::boolean; out.boolean = false; return literal("false");
        case 'n': out.type = Value::Type::null; return literal("null");
        default: return number(out);
        }
    }

    bool object(Value& out, int depth) {
        out.type = Value::Type::object;
        ++at_;
        skip();
        if (at_ < text_.size() && text_[at_] == '}') {
            ++at_;
            return true;
        }
        for (;;) {
            skip();
            std::string key;
            if (at_ >= text_.size() || text_[at_] != '"') return fail(TR_MARK("expected a quoted key"));
            if (!string(key)) return false;
            skip();
            if (at_ >= text_.size() || text_[at_] != ':') return fail(TR_MARK("expected ':'"));
            ++at_;
            skip();
            Value item;
            if (!value(item, depth + 1)) return false;
            out.object.emplace_back(std::move(key), std::move(item));
            skip();
            if (at_ < text_.size() && text_[at_] == ',') {
                ++at_;
                continue;
            }
            if (at_ < text_.size() && text_[at_] == '}') {
                ++at_;
                return true;
            }
            return fail(TR_MARK("expected ',' or '}'"));
        }
    }

    bool array(Value& out, int depth) {
        out.type = Value::Type::array;
        ++at_;
        skip();
        if (at_ < text_.size() && text_[at_] == ']') {
            ++at_;
            return true;
        }
        for (;;) {
            skip();
            Value item;
            if (!value(item, depth + 1)) return false;
            out.array.push_back(std::move(item));
            skip();
            if (at_ < text_.size() && text_[at_] == ',') {
                ++at_;
                continue;
            }
            if (at_ < text_.size() && text_[at_] == ']') {
                ++at_;
                return true;
            }
            return fail(TR_MARK("expected ',' or ']'"));
        }
    }

    bool hex4(std::uint32_t& code) {
        if (at_ + 4 > text_.size()) return fail(TR_MARK("short \\u escape"));
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            code <<= 4;
            if (c >= '0' && c <= '9') code |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') code |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') code |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return fail(TR_MARK("bad \\u escape"));
        }
        return true;
    }

    static void append(std::string& out, std::uint32_t code) {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xc0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xe0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else {
            out += static_cast<char>(0xf0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        }
    }

    bool string(std::string& out) {
        ++at_;
        for (;;) {
            if (at_ >= text_.size()) return fail(TR_MARK("unterminated string"));
            const char c = text_[at_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail(TR_MARK("control character in string"));
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size()) return fail(TR_MARK("unterminated escape"));
            switch (text_[at_++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                std::uint32_t code = 0;
                if (!hex4(code)) return false;
                if (code >= 0xd800 && code < 0xdc00) {
                    std::uint32_t low = 0;
                    if (text_.substr(at_, 2) != "\\u") return fail(TR_MARK("lone surrogate"));
                    at_ += 2;
                    if (!hex4(low) || low < 0xdc00 || low >= 0xe000) return fail(TR_MARK("bad surrogate pair"));
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                } else if (code >= 0xdc00 && code < 0xe000) {
                    return fail(TR_MARK("lone surrogate"));
                }
                append(out, code);
                break;
            }
            default: return fail(TR_MARK("unknown escape"));
            }
        }
    }

    bool number(Value& out) {
        const auto start = at_;
        if (at_ < text_.size() && text_[at_] == '-') ++at_;
        const auto digits = [&] {
            const auto first = at_;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') ++at_;
            return at_ > first;
        };
        if (!digits()) return fail(TR_MARK("expected a value"));
        if (at_ < text_.size() && text_[at_] == '.') {
            ++at_;
            if (!digits()) return fail(TR_MARK("bad number"));
        }
        if (at_ < text_.size() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            ++at_;
            if (at_ < text_.size() && (text_[at_] == '+' || text_[at_] == '-')) ++at_;
            if (!digits()) return fail(TR_MARK("bad number"));
        }
        const std::string copy(text_.substr(start, at_ - start));
        out.type = Value::Type::number;
        out.number = std::strtod(copy.c_str(), nullptr);
        return true;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::string message_;
};

void quote(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char escape[8]{};
                std::snprintf(escape, sizeof(escape), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                out += escape;
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

}  // namespace

const Value* Value::find(std::string_view key) const {
    if (type != Type::object) return nullptr;
    for (const auto& [name, item] : object)
        if (name == key) return &item;
    return nullptr;
}

bool parse(std::string_view text, Value& out, std::string& error) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xef && static_cast<unsigned char>(text[1]) == 0xbb &&
        static_cast<unsigned char>(text[2]) == 0xbf)
        text.remove_prefix(3);
    out = Value{};
    return Reader(text).document(out, error);
}

void Writer::separate() {
    if (afterKey_) {
        afterKey_ = false;
        return;
    }
    if (first_.empty()) return;
    if (!first_.back()) text_ += ',';
    first_.back() = false;
    text_ += '\n';
    text_.append(first_.size() * 2, ' ');
}

void Writer::beginObject() {
    separate();
    text_ += '{';
    first_.push_back(true);
}

void Writer::endObject() {
    const bool empty = first_.back();
    first_.pop_back();
    if (!empty) {
        text_ += '\n';
        text_.append(first_.size() * 2, ' ');
    }
    text_ += '}';
}

void Writer::beginArray() {
    separate();
    text_ += '[';
    first_.push_back(true);
}

void Writer::endArray() {
    const bool empty = first_.back();
    first_.pop_back();
    if (!empty) {
        text_ += '\n';
        text_.append(first_.size() * 2, ' ');
    }
    text_ += ']';
}

void Writer::key(std::string_view name) {
    separate();
    quote(text_, name);
    text_ += ": ";
    afterKey_ = true;
}

void Writer::value(std::string_view text) {
    separate();
    quote(text_, text);
}

void Writer::value(bool flag) {
    separate();
    text_ += flag ? "true" : "false";
}

void Writer::value(std::int64_t number) {
    separate();
    text_ += std::to_string(number);
}

}  // namespace faps::json
