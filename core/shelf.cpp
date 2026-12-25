#include "shelf.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <system_error>

namespace faps::shelf {
namespace {

using Values = std::vector<std::pair<std::string, json::Value>>;

const json::Value* find(const Shelf& shelf, const std::string& pack, const std::string& name) {
    const auto found = shelf.packs.find(pack);
    if (found == shelf.packs.end()) return nullptr;
    for (const auto& [key, value] : found->second)
        if (key == name) return &value;
    return nullptr;
}

bool set(Shelf& shelf, const std::string& pack, const std::string& name, json::Value value) {
    if (pack.empty() || name.empty()) return false;
    auto& values = shelf.packs[pack];
    for (auto& [key, kept] : values)
        if (key == name) {
            kept = std::move(value);
            return true;
        }
    values.emplace_back(name, std::move(value));
    return true;
}

// JSON as it is written: text with what must be escaped escaped, numbers so that they read back the same.
void put(std::string& out, const std::string& text) {
    out += '"';
    for (const char c : text) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (static_cast<unsigned char>(c) < 0x20) {
            char escape[8];
            std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
            out += escape;
        } else out += c;
    }
    out += '"';
}

void put(std::string& out, const json::Value& value) {
    switch (value.type) {
    case json::Value::Type::null: out += "null"; break;
    case json::Value::Type::boolean: out += value.boolean ? "true" : "false"; break;
    case json::Value::Type::number: {
        char text[40];
        // A whole number as one; anything else with every digit it takes to read back exactly. What is no number
        // (which no file gives, and no setter takes) is written as none.
        if (!std::isfinite(value.number)) std::snprintf(text, sizeof text, "null");
        else if (value.number == std::floor(value.number) && std::fabs(value.number) < 9007199254740992.) std::snprintf(text, sizeof text, "%.0f", value.number);
        else std::snprintf(text, sizeof text, "%.17g", value.number);
        out += text;
        break;
    }
    case json::Value::Type::string: put(out, value.string); break;
    case json::Value::Type::array:
        out += '[';
        for (std::size_t i = 0; i < value.array.size(); ++i) {
            if (i) out += ',';
            put(out, value.array[i]);
        }
        out += ']';
        break;
    case json::Value::Type::object:
        out += '{';
        for (std::size_t i = 0; i < value.object.size(); ++i) {
            if (i) out += ',';
            put(out, value.object[i].first);
            out += ':';
            put(out, value.object[i].second);
        }
        out += '}';
        break;
    }
}

}

bool has(const Shelf& shelf, const std::string& pack, const std::string& name) { return find(shelf, pack, name) != nullptr; }

bool flag(const Shelf& shelf, const std::string& pack, const std::string& name, bool& value) {
    const auto* kept = find(shelf, pack, name);
    if (!kept || !kept->isBool()) return false;
    value = kept->boolean;
    return true;
}

bool number(const Shelf& shelf, const std::string& pack, const std::string& name, double& value) {
    const auto* kept = find(shelf, pack, name);
    if (!kept || !kept->isNumber() || !std::isfinite(kept->number)) return false;
    value = kept->number;
    return true;
}

bool text(const Shelf& shelf, const std::string& pack, const std::string& name, std::string& value) {
    const auto* kept = find(shelf, pack, name);
    if (!kept || !kept->isString()) return false;
    value = kept->string;
    return true;
}

bool list(const Shelf& shelf, const std::string& pack, const std::string& name, std::vector<std::string>& value) {
    const auto* kept = find(shelf, pack, name);
    if (!kept || !kept->isArray()) return false;
    // A list of texts: one with anything else in it is not one.
    if (!std::all_of(kept->array.begin(), kept->array.end(), [](const json::Value& item) { return item.isString(); })) return false;
    value.clear();
    for (const auto& item : kept->array) value.push_back(item.string);
    return true;
}

bool setFlag(Shelf& shelf, const std::string& pack, const std::string& name, bool value) {
    json::Value made;
    made.type = json::Value::Type::boolean;
    made.boolean = value;
    return set(shelf, pack, name, std::move(made));
}

bool setNumber(Shelf& shelf, const std::string& pack, const std::string& name, double value) {
    if (!std::isfinite(value)) return false;
    json::Value made;
    made.type = json::Value::Type::number;
    made.number = value;
    return set(shelf, pack, name, std::move(made));
}

bool setText(Shelf& shelf, const std::string& pack, const std::string& name, const std::string& value) {
    json::Value made;
    made.type = json::Value::Type::string;
    made.string = value;
    return set(shelf, pack, name, std::move(made));
}

bool setList(Shelf& shelf, const std::string& pack, const std::string& name, const std::vector<std::string>& value) {
    json::Value made;
    made.type = json::Value::Type::array;
    for (const auto& item : value) {
        json::Value one;
        one.type = json::Value::Type::string;
        one.string = item;
        made.array.push_back(std::move(one));
    }
    return set(shelf, pack, name, std::move(made));
}

bool clear(Shelf& shelf, const std::string& pack, const std::string& name) {
    const auto found = shelf.packs.find(pack);
    if (found == shelf.packs.end()) return false;
    auto& values = found->second;
    const auto at = std::find_if(values.begin(), values.end(), [&](const auto& value) { return value.first == name; });
    if (at == values.end()) return false;
    values.erase(at);
    if (values.empty()) shelf.packs.erase(found);
    return true;
}

int clearAll(Shelf& shelf, const std::string& pack, const std::string& prefix) {
    const auto found = shelf.packs.find(pack);
    if (found == shelf.packs.end()) return 0;
    auto& values = found->second;
    const auto before = values.size();
    values.erase(std::remove_if(values.begin(), values.end(), [&](const auto& value) { return value.first.compare(0, prefix.size(), prefix) == 0; }),
                 values.end());
    const int gone = static_cast<int>(before - values.size());
    if (values.empty()) shelf.packs.erase(found);
    return gone;
}

std::string write(const Shelf& shelf) {
    std::string out = "{\"format\":" + std::to_string((std::max)(shelf.format, 1));
    for (const auto& [key, value] : shelf.rest) {
        out += ",\n";
        put(out, key);
        out += ':';
        put(out, value);
    }
    out += ",\n\"packs\":{";
    bool first = true;
    for (const auto& [pack, values] : shelf.packs) {
        if (pack.empty() || values.empty()) continue;
        out += first ? "\n" : ",\n";
        first = false;
        put(out, pack);
        out += ":{";
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) out += ',';
            put(out, values[i].first);
            out += ':';
            put(out, values[i].second);
        }
        out += '}';
    }
    out += first ? "}}\n" : "\n}}\n";
    return out;
}

bool read(const std::string& text, Shelf& shelf) {
    shelf = {};
    json::Value root;
    std::string error;
    if (!json::parse(text, root, error) || !root.isObject()) return false;
    for (auto& [key, value] : root.object) {
        if (key == "format") {
            if (value.isNumber() && value.number >= 1. && value.number < 1e6) shelf.format = static_cast<int>(value.number);
        } else if (key == "packs") {
            if (!value.isObject()) continue;
            for (auto& [pack, values] : value.object) {
                if (pack.empty() || !values.isObject()) continue;
                // A name twice in one pack: the later one stands, as it would have been set.
                for (auto& [name, kept] : values.object)
                    if (!name.empty()) set(shelf, pack, name, std::move(kept));
            }
        } else {
            shelf.rest.emplace_back(std::move(key), std::move(value));
        }
    }
    return true;
}

bool whole(const std::string& text) {
    json::Value root;
    std::string error;
    return json::parse(text, root, error) && root.isObject();
}

std::filesystem::path asideOf(const std::filesystem::path& file, int number) {
    auto aside = file;
    aside.replace_extension();
    aside += L".damaged";
    if (number > 1) aside += L"-" + std::to_wstring(number);
    aside += file.extension();
    return aside;
}

Loaded load(const std::filesystem::path& file, const Take& take, std::filesystem::path* aside, bool leave) {
    std::error_code error;
    const auto status = std::filesystem::status(file, error);
    // Not there (nor its folder) is the one case in which there is nothing to lose.
    if (status.type() == std::filesystem::file_type::not_found) {
        take({});
        return Loaded::read;
    }
    if (error || !std::filesystem::is_regular_file(status)) return Loaded::held;
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        if (!in) return Loaded::held;
        // All of it or none: a file cut short in the reading would look like a damaged one.
        in.seekg(0, std::ios::end);
        const auto size = static_cast<std::streamoff>(in.tellg());
        in.seekg(0, std::ios::beg);
        if (size < 0 || !in) return Loaded::held;
        text.resize(static_cast<std::size_t>(size));
        if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
        if (!in || static_cast<std::streamoff>(in.gcount()) != size) return Loaded::held;
    }
    if (text.empty()) {
        take({});
        return Loaded::empty;
    }
    if (whole(text)) {
        take(text);
        return Loaded::read;
    }
    if (leave) return Loaded::cut;
    // Under the first name that is free. (A folder that says of every name that it is taken is not asked for ever.)
    for (int number = 1; number < 1000; ++number) {
        const auto to = asideOf(file, number);
        if (std::filesystem::exists(to, error) || error) continue;
        std::filesystem::rename(file, to, error);
        if (error) return Loaded::held;
        take({});
        if (aside) *aside = to;
        return Loaded::damaged;
    }
    return Loaded::held;
}

bool save(const std::filesystem::path& file, const std::string& text) {
    std::error_code error;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), error);
    auto temporary = file;
    temporary += L".tmp";
    bool written = false;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        written = static_cast<bool>(out);
    }
    if (written) {
        std::filesystem::rename(temporary, file, error);
        if (!error) return true;
    }
    // Nothing is left beside the file for a write that did not take its place.
    std::filesystem::remove(temporary, error);
    return false;
}

Keeper::Keeper(std::filesystem::path file, Take take, std::function<std::string()> give, std::function<void(const std::string&)> tell)
    : file_(std::move(file)), take_(std::move(take)), give_(std::move(give)), tell_(std::move(tell)) {}

bool Keeper::ask() {
    if (!asked_) {
        asked_ = true;
        load();
    }
    return read_;
}

void Keeper::load() {
    const auto name = file_.filename().u8string();
    std::filesystem::path aside;
    ++tries_;
    // Empty or half written: another program may be at it. The last of its few tries takes it for what it is.
    const bool last = empties_ + 1 >= emptyTries;
    const auto loaded = shelf::load(file_, take_, &aside, !last);
    if (loaded == Loaded::empty || loaded == Loaded::cut) ++empties_;
    if (loaded == Loaded::held || loaded == Loaded::cut || (loaded == Loaded::empty && !last)) {
        if (!toldHeld_)
            tell_(name + (loaded == Loaded::empty ? " is empty just now: another program may be writing it."
                          : loaded == Loaded::cut ? " is not whole just now: another program may be writing it."
                                                  : " is there but cannot be read just now: another program may have it open, or it is blocked.") +
                  " Until it can be read, nothing new is kept in it and it is not written.");
        toldHeld_ = true;
        return;
    }
    if (loaded == Loaded::damaged) {
        tell_(name + " could not be read, so it starts afresh. The file as it was is kept beside it as " + aside.filename().u8string() + ".");
        setAside_ = aside;
    } else if (toldHeld_) tell_(name + " has been read now.");
    toldHeld_ = false;
    read_ = true;
}

void Keeper::save() {
    // Never before the file has been read: what is held then is not what the file holds.
    if (!ask()) return;
    ++tries_;
    if (shelf::save(file_, give_())) {
        if (toldUnsaved_) tell_(file_.filename().u8string() + " has been written now.");
        unsaved_ = toldUnsaved_ = false;
        waited_ = 0;
        wait_ = firstWait;
        return;
    }
    unsaved_ = true;
    if (!toldUnsaved_)
        tell_(file_.filename().u8string() + " could not be written just now: another program may have it open, or it is read-only. What was changed holds until the game closes, and writing it is tried again.");
    toldUnsaved_ = true;
}

void Keeper::frame() {
    if (!asked_ || (read_ && !unsaved_)) return;
    if (++waited_ < wait_) return;
    waited_ = 0;
    if (!read_) load();
    else save();
    wait_ = read_ && !unsaved_ ? firstWait : (std::min)(wait_ * 2, longestWait);
}

}
