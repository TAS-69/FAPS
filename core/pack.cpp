#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "pack.h"
#include "spots.h"
#include "json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>

namespace faps {
namespace {
using json::Value;

// ---- Text ------------------------------------------------------------------------------

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (static_cast<unsigned char>(c) < 0x20) {
            char escape[8];
            std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
            out += escape;
        } else out += c;
    }
    return out + '"';
}

std::string number(float value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4f", std::isfinite(value) ? value : 0.f);
    std::string out = text;
    while (out.find('.') != out.npos && (out.back() == '0' || out.back() == '.')) {
        const bool dot = out.back() == '.';
        out.pop_back();
        if (dot) break;
    }
    return out == "-0" ? "0" : out;
}

class Row {
public:
    Row& put(const char* key, const std::string& text) { return raw(key, quoted(text)); }
    Row& put(const char* key, float value) { return raw(key, number(value)); }
    Row& put(const char* key, int value) { return raw(key, std::to_string(value)); }
    Row& put(const char* key, bool value) { return raw(key, value ? "true" : "false"); }
    Row& raw(const char* key, const std::string& value) {
        text_ += (text_.empty() ? "" : ", ") + quoted(key) + ": " + value;
        return *this;
    }
    std::string text() const { return "{" + text_ + "}"; }
private:
    std::string text_;
};

std::string list(const std::vector<std::string>& rows) {
    if (rows.empty()) return "[]";
    std::string out = "[";
    for (std::size_t i = 0; i < rows.size(); ++i) out += (i ? ",\n    " : "\n    ") + rows[i];
    return out + "\n  ]";
}

float get(const Value& object, const char* key, float fallback) {
    const auto* value = object.find(key);
    return value && value->isNumber() && std::isfinite(value->number) ? static_cast<float>(value->number) : fallback;
}
int getInt(const Value& object, const char* key, int fallback) { return static_cast<int>(std::lround(std::clamp(get(object, key, float(fallback)), -1e6f, 1e6f))); }
bool getBool(const Value& object, const char* key, bool fallback) {
    const auto* value = object.find(key);
    return value && value->isBool() ? value->boolean : fallback;
}
std::string getText(const Value& object, const char* key, const std::string& fallback = {}) {
    const auto* value = object.find(key);
    return value && value->isString() ? value->string.substr(0, 4096) : fallback;
}
template<class Read> void each(const Value& root, const char* key, std::size_t limit, const Read& read) {
    const auto* rows = root.find(key);
    if (!rows || !rows->isArray()) return;
    for (std::size_t i = 0; i < rows->array.size() && i < limit; ++i)
        if (rows->array[i].isObject()) read(rows->array[i]);
}

// ---- Zip, stored only ------------------------------------------------------------------

std::uint32_t crc32(const std::vector<char>& bytes) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            auto c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xffffffffu;
    for (const char b : bytes) crc = table[(crc ^ static_cast<unsigned char>(b)) & 0xff] ^ (crc >> 8);
    return ~crc;
}

bool readAll(const std::filesystem::path& path, std::vector<char>& bytes, std::uintmax_t limit) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > limit) return false;
    std::ifstream in(path, std::ios::binary);
    bytes.resize(static_cast<std::size_t>(size));
    return in && (bytes.empty() || in.read(bytes.data(), static_cast<std::streamsize>(bytes.size())));
}

constexpr std::uintmax_t entryLimit = std::uintmax_t{512} * 1024 * 1024;
constexpr std::uintmax_t packLimit = std::uintmax_t{2000} * 1024 * 1024;  // Plain zip offsets.

struct Entry { std::string name; std::uint32_t crc, size, offset; };

template<class T> void push(std::string& out, T value) { out.append(reinterpret_cast<const char*>(&value), sizeof value); }

bool writeZip(const std::filesystem::path& file, const std::vector<std::pair<std::string, std::filesystem::path>>& inputs,
              const std::string& packJson, std::string& error) {
    const auto temporary = std::filesystem::path(file.wstring() + L".tmp");
    std::vector<Entry> entries;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) { error = "The pack file could not be created."; return false; }
        std::uintmax_t written = 0;
        const auto add = [&](const std::string& name, const std::vector<char>& bytes) {
            if (written + bytes.size() + 1024 > packLimit) return false;
            Entry entry{name, crc32(bytes), static_cast<std::uint32_t>(bytes.size()), static_cast<std::uint32_t>(written)};
            std::string head;
            push(head, std::uint32_t{0x04034b50});
            for (const auto v : {20, 0x0800, 0, 0, 0x21}) push(head, static_cast<std::uint16_t>(v));  // version, utf-8, stored, time, date
            push(head, entry.crc);
            push(head, entry.size);
            push(head, entry.size);
            push(head, static_cast<std::uint16_t>(name.size()));
            push(head, std::uint16_t{0});
            out.write((head + name).data(), static_cast<std::streamsize>(head.size() + name.size()));
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            written += head.size() + name.size() + bytes.size();
            entries.push_back(std::move(entry));
            return static_cast<bool>(out);
        };
        bool ok = add("pack.json", std::vector<char>(packJson.begin(), packJson.end()));
        std::vector<char> bytes;
        for (const auto& [name, path] : inputs) {
            if (!ok) break;
            if (!readAll(path, bytes, entryLimit)) {
                error = "A file the pack uses is missing: " + name;
                ok = false;
                break;
            }
            ok = add(name, bytes);
        }
        std::string directory;
        for (const auto& entry : entries) {
            push(directory, std::uint32_t{0x02014b50});
            for (const auto v : {20, 20, 0x0800, 0, 0, 0x21}) push(directory, static_cast<std::uint16_t>(v));
            push(directory, entry.crc);
            push(directory, entry.size);
            push(directory, entry.size);
            push(directory, static_cast<std::uint16_t>(entry.name.size()));
            for (int i = 0; i < 4; ++i) push(directory, std::uint16_t{0});
            push(directory, std::uint32_t{0});
            push(directory, entry.offset);
            directory += entry.name;
        }
        const auto at = static_cast<std::uint32_t>(written);
        const auto directorySize = static_cast<std::uint32_t>(directory.size());
        push(directory, std::uint32_t{0x06054b50});
        push(directory, std::uint16_t{0});
        push(directory, std::uint16_t{0});
        push(directory, static_cast<std::uint16_t>(entries.size()));
        push(directory, static_cast<std::uint16_t>(entries.size()));
        push(directory, directorySize);
        push(directory, at);
        push(directory, std::uint16_t{0});
        out.write(directory.data(), static_cast<std::streamsize>(directory.size()));
        ok = ok && out;
        out.close();
        if (!ok) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            if (error.empty()) error = "The pack could not be written. It may be larger than 2 GB or the disk may be full.";
            return false;
        }
    }
    std::error_code failed;
    std::filesystem::rename(temporary, file, failed);
    if (failed) {
        std::filesystem::remove(file, failed);
        std::filesystem::rename(temporary, file, failed);
    }
    if (failed) error = "The pack file could not be replaced.";
    return !failed;
}

// Where a name inside a pack may land: pack.json, motions/<file> or sounds/<file>.
bool packPath(const std::string& name) {
    if (name == "pack.json") return true;
    for (const std::string prefix : {"motions/", "sounds/"})
        if (name.compare(0, prefix.size(), prefix) == 0) return safeFile(name.substr(prefix.size()));
    return false;
}

}

std::string safeName(std::string text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || c == '-' || c == '_') out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 60) out.resize(60);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    static const std::set<std::string> reserved{"CON", "PRN", "AUX", "NUL"};
    auto upper = out;
    for (auto& c : upper) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    const bool port = upper.size() == 4 && (upper.compare(0, 3, "COM") == 0 || upper.compare(0, 3, "LPT") == 0);
    return out.empty() || reserved.count(upper) || port ? "Pack" + (out.empty() ? "" : " " + out) : out;
}

bool safeFile(const std::string& name) {
    if (name.empty() || name.size() > 160 || name.front() == '.' || name.back() == '.' || name.back() == ' ') return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 0x20 || std::strchr("/\\:*?\"<>|", c)) return false;
    const auto dot = name.find_last_of('.');
    if (dot == name.npos || dot == 0) return false;
    auto type = name.substr(dot);
    for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    for (const auto* allowed : {".motion", ".wav", ".mp3", ".m4a", ".aac", ".wma", ".flac", ".ogg"})
        if (type == allowed) {
            // Device names are reserved whatever follows the dot.
            auto stem = name.substr(0, name.find('.'));
            for (auto& c : stem) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
            const bool port = stem.size() == 4 && (stem.compare(0, 3, "COM") == 0 || stem.compare(0, 3, "LPT") == 0);
            return stem != "CON" && stem != "PRN" && stem != "AUX" && stem != "NUL" && !port;
        }
    return false;
}

float Section::speedAt(float along) const {
    float shape = 1.f;
    if (curve.size() == 1) shape = curve[0].speed;
    else if (curve.size() > 1) {
        // A smooth curve through the keys that never overshoots them (monotone cubic), level before the first and after
        // the last.
        along = std::isfinite(along) ? std::clamp(along, 0.f, 1.f) : 0.f;
        if (along <= curve.front().at) shape = curve.front().speed;
        else if (along >= curve.back().at) shape = curve.back().speed;
        else {
            const std::size_t n = curve.size();
            std::size_t i = 0;
            while (i + 2 < n && along > curve[i + 1].at) ++i;
            const auto slope = [&](std::size_t k) {
                const float w = curve[k + 1].at - curve[k].at;
                return w > 1e-5f ? (curve[k + 1].speed - curve[k].speed) / w : 0.f;
            };
            const auto tangent = [&](std::size_t k) {
                if (k == 0 || k + 1 >= n) return 0.f;
                const float a = slope(k - 1), b = slope(k);
                return a * b <= 0.f ? 0.f : 2.f / (1.f / a + 1.f / b);
            };
            const float w = (std::max)(1e-5f, curve[i + 1].at - curve[i].at), t = (along - curve[i].at) / w;
            const float t2 = t * t, t3 = t2 * t;
            shape = (2 * t3 - 3 * t2 + 1) * curve[i].speed + (t3 - 2 * t2 + t) * w * tangent(i) + (-2 * t3 + 3 * t2) * curve[i + 1].speed +
                    (t3 - t2) * w * tangent(i + 1);
        }
    }
    const float out = speed * shape;
    return std::isfinite(out) ? std::clamp(out, .1f, 4.f) : 1.f;
}

std::string Pack::buttonFor(std::size_t index) const {
    if (index >= sections.size()) return button;
    std::string text = buttonOf(sections[index]);
    const auto put = [&](const std::string& token, const std::string& value) {
        for (auto at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size())) text.replace(at, token.size(), value);
    };
    put("{this}", sections[index].name);
    put("{next}", index + 1 < sections.size() ? sections[index + 1].name : std::string("the end"));
    return text;
}

const std::vector<Section::Preset>& Section::presets() {
    static const std::vector<Preset> all{
        {"Even", {}},
        {"Build up", {{0.f, .7f}, {.6f, 1.f}, {1.f, 1.35f}}},
        {"Wind down", {{0.f, 1.3f}, {.4f, 1.f}, {1.f, .65f}}},
        {"Swell", {{0.f, .75f}, {.5f, 1.3f}, {1.f, .75f}}},
    };
    return all;
}

const std::vector<std::string>& faceNames() {
    static const std::vector<std::string> names{"mouth open", "happy", "smug", "calm", "normal", "embarrassed", "uneasy", "worry",
                                                "sadness", "fear", "anger", "rage", "arrogant", "boring", "injury", "get hit",
                                                "eyes closed", "blink"};
    return names;
}

const char* easeName(Expression::Ease how) {
    switch (how) {
    case Expression::Ease::linear: return "Even";
    case Expression::Ease::smooth: return "Smooth";
    case Expression::Ease::easeIn: return "Slow start";
    case Expression::Ease::easeOut: return "Slow end";
    case Expression::Ease::sharp: return "Snap";
    }
    return "Smooth";
}

float ease(Expression::Ease how, float t) {
    t = std::isfinite(t) ? std::clamp(t, 0.f, 1.f) : 0.f;
    switch (how) {
    case Expression::Ease::linear: return t;
    case Expression::Ease::smooth: return t * t * (3.f - 2.f * t);
    case Expression::Ease::easeIn: return t * t;
    case Expression::Ease::easeOut: return 1.f - (1.f - t) * (1.f - t);
    case Expression::Ease::sharp: {
        const float rest = 1.f - t;
        return 1.f - rest * rest * rest * rest;
    }
    }
    return t;
}

float Expression::weightAt(float time) const {
    const float into = time - start, left = start + length - time;
    if (into < 0.f || left < 0.f) return 0.f;
    float share = 1.f;
    if (fadeIn > 1e-3f && into < fadeIn) share = (std::min)(share, ease(easeIn, into / fadeIn));
    if (fadeOut > 1e-3f && left < fadeOut) share = (std::min)(share, ease(easeOut, left / fadeOut));
    return strength * share;
}

float Pack::duration() const {
    float end = 0.f;
    for (const auto& clip : clips) end = (std::max)(end, clip.start + clip.length);
    for (const auto& sound : sounds) if (!sound.loop) end = (std::max)(end, sound.start + sound.length);
    for (const auto& event : events) if (event.section < 0) end = (std::max)(end, event.time);
    for (const auto& section : sections) end = (std::max)(end, section.end);
    for (const auto& expression : expressions) end = (std::max)(end, expression.start + expression.length);
    return end;
}

void Pack::tidy() {
    const auto keep = [](float& value, float low, float high) { value = std::isfinite(value) ? std::clamp(value, low, high) : low; };
    if (roles.empty()) roles.push_back({"Character 1"});
    repeat = ending == Ending::loop;
    if (button.find_first_not_of(" \t") == std::string::npos) button = "Next stage";
    if (roles.size() > 8) roles.resize(8);
    const int lastRole = static_cast<int>(roles.size()) - 1;
    for (auto& role : roles) {
        keep(role.x, -50.f, 50.f);
        keep(role.z, -50.f, 50.f);
        keep(role.yaw, -360.f, 360.f);
    }
    clips.erase(std::remove_if(clips.begin(), clips.end(), [](const Clip& c) { return !safeFile(c.motion); }), clips.end());
    sounds.erase(std::remove_if(sounds.begin(), sounds.end(), [](const Sound& s) { return !safeFile(s.file); }), sounds.end());
    for (auto& clip : clips) {
        clip.role = std::clamp(clip.role, 0, lastRole);
        keep(clip.start, 0.f, 7200.f);
        keep(clip.length, .05f, 7200.f);
        keep(clip.in, 0.f, 7200.f);
        keep(clip.speed, .05f, 8.f);
        keep(clip.blendIn, 0.f, 10.f);
        keep(clip.blendOut, 0.f, 10.f);
        keep(clip.x, -50.f, 50.f);
        keep(clip.z, -50.f, 50.f);
        keep(clip.yaw, -360.f, 360.f);
        keep(clip.lift, -5.f, 5.f);
    }
    for (auto& sound : sounds) {
        keep(sound.start, 0.f, 7200.f);
        keep(sound.length, .02f, 7200.f);
        keep(sound.in, 0.f, 7200.f);
        keep(sound.volume, 0.f, 2.f);
    }
    for (auto& event : events) {
        event.role = std::clamp(event.role, 0, lastRole);
        keep(event.time, 0.f, 7200.f);
        if (event.section >= static_cast<int>(sections.size())) event.section = -1;
    }
    for (auto& lock : locks) {
        lock.role = std::clamp(lock.role, 0, lastRole);
        lock.other = std::clamp(lock.other, 0, lastRole);
        if (spotIndex(lock.part) < 0) lock.part = "r_hand";
        if (spotIndex(lock.otherPart) < 0) lock.otherPart = "l_hand";
        keep(lock.start, 0.f, 7200.f);
        keep(lock.length, .05f, 7200.f);
        keep(lock.blendIn, 0.f, 10.f);
        keep(lock.blendOut, 0.f, 10.f);
        keep(lock.gap, -.1f, .5f);
        keep(lock.spacing, 0.f, 3.f);
        keep(lock.strength, 0.f, 1.f);
        keep(lock.give, 0.f, 1.f);
        keep(lock.x, -1.f, 1.f);
        keep(lock.y, -1.f, 1.f);
        keep(lock.z, -1.f, 1.f);
    }
    for (auto& e : expressions) {
        e.role = std::clamp(e.role, 0, lastRole);
        const auto& names = faceNames();
        if (std::find(names.begin(), names.end(), e.face) == names.end()) e.face = names[1];
        keep(e.start, 0.f, 7200.f);
        keep(e.length, .05f, 7200.f);
        keep(e.strength, 0.f, 1.f);
        keep(e.fadeIn, 0.f, 30.f);
        keep(e.fadeOut, 0.f, 30.f);
        if (static_cast<int>(e.easeIn) < 0 || static_cast<int>(e.easeIn) > 4) e.easeIn = Expression::Ease::smooth;
        if (static_cast<int>(e.easeOut) < 0 || static_cast<int>(e.easeOut) > 4) e.easeOut = Expression::Ease::smooth;
    }
    if (expressions.size() > 2048) expressions.resize(2048);
    // Sections follow one another from the start; a gap belongs to the one before it.
    for (auto& section : sections) {
        keep(section.start, 0.f, 7200.f);
        keep(section.end, 0.f, 7200.f);
        keep(section.speed, .1f, 4.f);
        if (section.curve.size() > 32) section.curve.resize(32);
        for (auto& key : section.curve) {
            keep(key.at, 0.f, 1.f);
            keep(key.speed, .1f, 4.f);
        }
        std::stable_sort(section.curve.begin(), section.curve.end(), [](const Section::Key& a, const Section::Key& b) { return a.at < b.at; });
    }
    if (!sections.empty()) {
        sections.front().start = 0.f;
        for (std::size_t i = 0; i < sections.size(); ++i) {
            if (i) sections[i].start = sections[i - 1].end;
            sections[i].end = (std::max)(sections[i].end, sections[i].start + .1f);
        }
    }
}

std::string packText(const Pack& pack) {
    std::vector<std::string> roles, clips, sounds, events, sections, locks, expressions;
    static const char* const eases[]{"linear", "smooth", "easeIn", "easeOut", "sharp"};
    for (const auto& e : pack.expressions)
        expressions.push_back(Row().put("role", e.role).put("face", e.face).put("start", e.start).put("length", e.length)
            .put("strength", e.strength).put("fadeIn", e.fadeIn).put("fadeOut", e.fadeOut)
            .put("easeIn", std::string(eases[static_cast<int>(e.easeIn)])).put("easeOut", std::string(eases[static_cast<int>(e.easeOut)]))
            .put("play", e.play).put("label", e.label).text());
    for (const auto& r : pack.roles) roles.push_back(Row().put("name", r.name).put("x", r.x).put("z", r.z).put("yaw", r.yaw).text());
    for (const auto& c : pack.clips)
        clips.push_back(Row().put("role", c.role).put("motion", c.motion).put("name", c.name).put("start", c.start).put("length", c.length)
            .put("in", c.in).put("speed", c.speed).put("blendIn", c.blendIn).put("blendOut", c.blendOut).put("loop", c.loop)
            .put("inPlace", c.inPlace).put("shared", c.shared).put("x", c.x).put("z", c.z).put("yaw", c.yaw).put("lift", c.lift)
            .put("floor", c.floor).put("contacts", c.contacts).put("clearance", c.clearance).text());
    for (const auto& s : pack.sounds)
        sounds.push_back(Row().put("file", s.file).put("name", s.name).put("start", s.start).put("length", s.length).put("in", s.in)
            .put("volume", s.volume).put("loop", s.loop).put("through", s.through).put("clock", s.clock).text());
    for (const auto& e : pack.events)
        events.push_back(Row().put("role", e.role).put("time", e.time).put("section", e.section).put("action", e.action)
            .put("value", e.value).put("extra", e.extra).put("label", e.label).put("restore", e.restore).text());
    for (const auto& s : pack.sections)
        sections.push_back(Row().put("name", s.name).put("start", s.start).put("end", s.end)
            .put("mode", std::string(s.mode == Section::Mode::loop ? "loop" : s.mode == Section::Mode::hold ? "hold" : "once"))
            .put("speed", s.speed).raw("curve", [&] {
                std::string text = "[";
                for (std::size_t k = 0; k < s.curve.size(); ++k) text += (k ? ", [" : "[") + number(s.curve[k].at) + ", " + number(s.curve[k].speed) + "]";
                return text + "]";
            }())
            .put("button", s.button).put("finish", s.finish).text());
    static const char* const movers[]{"first", "second", "both", "neither"};
    for (const auto& l : pack.locks)
        locks.push_back(Row().put("role", l.role).put("part", l.part).put("other", l.other).put("otherPart", l.otherPart)
            .put("start", l.start).put("length", l.length).put("blendIn", l.blendIn).put("blendOut", l.blendOut)
            .put("mover", std::string(movers[static_cast<int>(l.mover)])).put("gap", l.gap).put("spacing", l.spacing)
            .put("strength", l.strength).put("give", l.give).put("x", l.x).put("y", l.y).put("z", l.z).put("label", l.label).text());
    std::string out = "{\n  \"format\": 1,\n";
    const auto field = [&](const char* key, const std::string& value) { out += "  " + quoted(key) + ": " + value + ",\n"; };
    field("id", quoted(pack.id));
    field("name", quoted(pack.name));
    field("author", quoted(pack.author));
    field("about", quoted(pack.about));
    field("version", quoted(pack.version));
    field("repeat", pack.repeat ? "true" : "false");
    field("ending", quoted(pack.ending == Pack::Ending::stay ? "stay" : pack.ending == Pack::Ending::loop ? "loop" : "start"));
    field("button", quoted(pack.button));
    field("roles", list(roles));
    field("clips", list(clips));
    field("sounds", list(sounds));
    field("events", list(events));
    field("sections", list(sections));
    field("locks", list(locks));
    out += "  \"expressions\": " + list(expressions) + "\n}\n";
    return out;
}

bool readPackText(const std::string& text, Pack& pack, std::string& error) {
    Value root;
    if (!json::parse(text, root, error)) return false;
    if (!root.isObject()) { error = "pack.json is not a pack."; return false; }
    if (getInt(root, "format", 0) != 1) { error = "This pack needs a newer FAPS."; return false; }
    Pack made;
    made.id = getText(root, "id");
    made.name = getText(root, "name", "Untitled");
    made.author = getText(root, "author");
    made.about = getText(root, "about");
    made.version = getText(root, "version", "1.0");
    made.repeat = getBool(root, "repeat", false);
    const auto ending = getText(root, "ending", made.repeat ? "loop" : "start");
    made.ending = ending == "stay" ? Pack::Ending::stay : ending == "loop" ? Pack::Ending::loop : Pack::Ending::start;
    made.button = getText(root, "button", "Next stage");
    each(root, "roles", 8, [&](const Value& v) {
        made.roles.push_back({getText(v, "name", "Character"), get(v, "x", 0), get(v, "z", 0), get(v, "yaw", 0)});
    });
    each(root, "clips", 4096, [&](const Value& v) {
        Clip c;
        c.role = getInt(v, "role", 0);
        c.motion = getText(v, "motion");
        c.name = getText(v, "name");
        c.start = get(v, "start", 0);
        c.length = get(v, "length", 1);
        c.in = get(v, "in", 0);
        c.speed = get(v, "speed", 1);
        c.blendIn = get(v, "blendIn", .25f);
        c.blendOut = get(v, "blendOut", .25f);
        c.loop = getBool(v, "loop", false);
        c.inPlace = getBool(v, "inPlace", false);
        c.shared = getBool(v, "shared", false);
        c.x = get(v, "x", 0);
        c.z = get(v, "z", 0);
        c.yaw = get(v, "yaw", 0);
        c.lift = get(v, "lift", 0);
        c.floor = getBool(v, "floor", true);
        c.contacts = getBool(v, "contacts", true);
        c.clearance = getBool(v, "clearance", true);
        made.clips.push_back(std::move(c));
    });
    each(root, "sounds", 4096, [&](const Value& v) {
        made.sounds.push_back({getText(v, "file"), getText(v, "name"), get(v, "start", 0), get(v, "length", 1), get(v, "in", 0),
            get(v, "volume", 1), getBool(v, "loop", false), getBool(v, "through", false), getBool(v, "clock", false)});
    });
    each(root, "events", 4096, [&](const Value& v) {
        made.events.push_back({getInt(v, "role", 0), get(v, "time", 0), getInt(v, "section", -1), getText(v, "action"),
            getText(v, "value"), getText(v, "extra"), getText(v, "label"), getBool(v, "restore", true)});
    });
    each(root, "sections", 512, [&](const Value& v) {
        const auto mode = getText(v, "mode", "once");
        Section section{getText(v, "name"), get(v, "start", 0), get(v, "end", 0),
            mode == "loop" ? Section::Mode::loop : mode == "hold" ? Section::Mode::hold : Section::Mode::once,
            getText(v, "button"), getBool(v, "finish", true)};
        section.speed = get(v, "speed", 1);
        if (const auto* curve = v.find("curve"); curve && curve->isArray())
            for (std::size_t k = 0; k < curve->array.size() && k < 32; ++k) {
                const auto& key = curve->array[k];
                if (key.isArray() && key.array.size() == 2 && key.array[0].isNumber() && key.array[1].isNumber())
                    section.curve.push_back({static_cast<float>(key.array[0].number), static_cast<float>(key.array[1].number)});
            }
        made.sections.push_back(std::move(section));
    });
    each(root, "locks", 1024, [&](const Value& v) {
        Lock l;
        l.role = getInt(v, "role", 0);
        l.part = getText(v, "part", "r_hand");
        l.other = getInt(v, "other", 1);
        l.otherPart = getText(v, "otherPart", "l_hand");
        l.start = get(v, "start", 0);
        l.length = get(v, "length", 2);
        l.blendIn = get(v, "blendIn", .3f);
        l.blendOut = get(v, "blendOut", .3f);
        const auto mover = getText(v, "mover", "second");
        l.mover = mover == "first" ? Lock::Mover::first : mover == "second" ? Lock::Mover::second : mover == "neither" ? Lock::Mover::neither : mover == "both" ? Lock::Mover::both : Lock::Mover::second;
        l.gap = get(v, "gap", 0);
        l.spacing = get(v, "spacing", .5f);
        l.strength = get(v, "strength", 1);
        l.give = get(v, "give", 1);
        l.x = get(v, "x", 0);
        l.y = get(v, "y", 0);
        l.z = get(v, "z", 0);
        l.label = getText(v, "label");
        made.locks.push_back(std::move(l));
    });
    each(root, "expressions", 2048, [&](const Value& v) {
        Expression e;
        e.role = getInt(v, "role", 0);
        e.face = getText(v, "face", "happy");
        e.start = get(v, "start", 0);
        e.length = get(v, "length", 2);
        e.strength = get(v, "strength", 1);
        e.fadeIn = get(v, "fadeIn", .4f);
        e.fadeOut = get(v, "fadeOut", .4f);
        const auto easeOf = [](const std::string& name) {
            return name == "linear" ? Expression::Ease::linear : name == "easeIn" ? Expression::Ease::easeIn
                 : name == "easeOut" ? Expression::Ease::easeOut : name == "sharp" ? Expression::Ease::sharp : Expression::Ease::smooth;
        };
        e.easeIn = easeOf(getText(v, "easeIn", "smooth"));
        e.easeOut = easeOf(getText(v, "easeOut", "smooth"));
        e.play = getBool(v, "play", false);
        e.label = getText(v, "label");
        made.expressions.push_back(std::move(e));
    });
    made.tidy();
    pack = std::move(made);
    return true;
}

bool savePack(const std::filesystem::path& folder, const Pack& pack, std::string& error) {
    std::error_code failed;
    std::filesystem::create_directories(folder / L"motions", failed);
    std::filesystem::create_directories(folder / L"sounds", failed);
    const auto target = folder / L"pack.json", temporary = folder / L"pack.json.tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        const auto text = packText(pack);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) { error = "The pack could not be saved."; return false; }
    }
    failed.clear();
    std::filesystem::rename(temporary, target, failed);
    if (failed) error = "The pack could not be saved.";
    return !failed;
}

bool loadPack(const std::filesystem::path& folder, Pack& pack, std::string& error) {
    std::vector<char> bytes;
    if (!readAll(folder / L"pack.json", bytes, 16 * 1024 * 1024)) { error = "pack.json could not be read."; return false; }
    return readPackText(std::string(bytes.begin(), bytes.end()), pack, error);
}

bool exportPack(const std::filesystem::path& folder, const Pack& pack, const std::filesystem::path& file, std::string& error) {
    std::set<std::string> motions, sounds;
    for (const auto& clip : pack.clips) if (safeFile(clip.motion)) motions.insert(clip.motion);
    for (const auto& sound : pack.sounds) if (safeFile(sound.file)) sounds.insert(sound.file);
    std::vector<std::pair<std::string, std::filesystem::path>> inputs;
    for (const auto& name : motions) inputs.emplace_back("motions/" + name, folder / L"motions" / std::filesystem::u8path(name));
    for (const auto& name : sounds) inputs.emplace_back("sounds/" + name, folder / L"sounds" / std::filesystem::u8path(name));
    return writeZip(file, inputs, packText(pack), error);
}

std::filesystem::path installPack(const std::filesystem::path& file, const std::filesystem::path& library, std::string& error) {
    std::vector<char> bytes;
    if (!readAll(file, bytes, packLimit) || bytes.size() < 22) { error = "The pack file could not be read."; return {}; }
    const auto u16 = [&](std::size_t at) { std::uint16_t v = 0; if (at + 2 <= bytes.size()) std::memcpy(&v, bytes.data() + at, 2); return v; };
    const auto u32 = [&](std::size_t at) { std::uint32_t v = 0; if (at + 4 <= bytes.size()) std::memcpy(&v, bytes.data() + at, 4); return v; };
    std::size_t end = bytes.size() - 22;
    while (end && u32(end) != 0x06054b50 && bytes.size() - end < 66000) --end;
    if (u32(end) != 0x06054b50) { error = "This is not a pack file."; return {}; }
    const auto count = u16(end + 10);
    std::size_t at = u32(end + 16);
    struct Item { std::string name; std::size_t offset, size; std::uint32_t crc; };
    std::vector<Item> items;
    std::uintmax_t total = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (at + 46 > bytes.size() || u32(at) != 0x02014b50) { error = "The pack file is damaged."; return {}; }
        const auto method = u16(at + 10);
        const std::size_t size = u32(at + 24), stored = u32(at + 20), name = u16(at + 28), extra = u16(at + 30), comment = u16(at + 32);
        const std::size_t local = u32(at + 42);
        if (at + 46 + name > bytes.size()) { error = "The pack file is damaged."; return {}; }
        const std::string text(bytes.data() + at + 46, name);
        const auto crc = u32(at + 16);
        at += 46 + name + extra + comment;
        if (!text.empty() && text.back() == '/') continue;
        if (!packPath(text)) { error = "The pack holds a file packs may not carry: " + text; return {}; }
        if (method != 0 || size != stored) { error = "The pack was recompressed. Share the file FAPS exported."; return {}; }
        if (local + 30 > bytes.size() || u32(local) != 0x04034b50) { error = "The pack file is damaged."; return {}; }
        const std::size_t data = local + 30 + u16(local + 26) + u16(local + 28);
        if (data > bytes.size() || size > bytes.size() - data || (total += size) > packLimit) { error = "The pack file is damaged."; return {}; }
        items.push_back({text, data, size, crc});
    }
    const auto manifest = std::find_if(items.begin(), items.end(), [](const Item& item) { return item.name == "pack.json"; });
    if (manifest == items.end()) { error = "The file holds no pack.json."; return {}; }
    Pack pack;
    if (!readPackText(std::string(bytes.data() + manifest->offset, manifest->size), pack, error)) return {};
    auto base = safeName(pack.name);
    std::filesystem::path folder;
    std::error_code failed;
    // The same pack again replaces itself; another pack of the same name gets its own folder.
    for (int n = 1; n < 1000; ++n) {
        folder = library / std::filesystem::u8path(n == 1 ? base : base + " " + std::to_string(n));
        if (!std::filesystem::exists(folder, failed)) break;
        Pack there;
        std::string ignored;
        if (!pack.id.empty() && loadPack(folder, there, ignored) && there.id == pack.id) break;
    }
    std::filesystem::create_directories(folder / L"motions", failed);
    std::filesystem::create_directories(folder / L"sounds", failed);
    for (const auto& item : items) {
        const std::vector<char> data(bytes.begin() + static_cast<std::ptrdiff_t>(item.offset), bytes.begin() + static_cast<std::ptrdiff_t>(item.offset + item.size));
        if (crc32(data) != item.crc) { error = "The pack file is damaged."; return {}; }
        std::ofstream out(folder / std::filesystem::u8path(item.name), std::ios::binary | std::ios::trunc);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out) { error = "The pack could not be unpacked."; return {}; }
    }
    return folder;
}

}
