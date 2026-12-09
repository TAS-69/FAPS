#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "pack.h"
#include "spots.h"
#include "json.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <DirectXMath.h>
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

// Where a name inside a pack may land: pack.json, motions/<file>, sounds/<file> or cameras/<file>.
bool packPath(const std::string& name) {
    if (name == "pack.json") return true;
    for (const std::string prefix : {"motions/", "sounds/", "cameras/"})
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
    for (const auto* allowed : {".motion", ".wav", ".mp3", ".m4a", ".aac", ".wma", ".flac", ".ogg", ".vmd"})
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

const std::vector<std::string>& faceParts() {
    static const std::vector<std::string> parts{"", "brows", "eyes", "mouth"};
    return parts;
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

std::array<float, 3> yawPitchRoll(const std::array<float, 4>& turn) {
    using namespace DirectX;
    XMFLOAT4X4 m;
    XMStoreFloat4x4(&m, XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(turn[0], turn[1], turn[2], turn[3]))));
    // XMQuaternionRotationRollPitchYaw's matrix is roll (z), then pitch (x), then yaw (y): its third row is
    // (cos pitch sin yaw, -sin pitch, cos pitch cos yaw) and its second column holds the roll.
    const float pitch = std::asin(std::clamp(-m._32, -1.f, 1.f));
    float yaw = 0.f, roll = 0.f;
    if (std::abs(m._32) < .99999f) {
        yaw = std::atan2(m._31, m._33);
        roll = std::atan2(m._12, m._22);
    } else {
        yaw = std::atan2(-m._13, m._11);  // straight up or down: yaw and roll turn about one line, so it is all yaw
    }
    return {XMConvertToDegrees(yaw), XMConvertToDegrees(pitch), XMConvertToDegrees(roll)};
}

std::array<float, 4> turnTowards(const std::array<float, 3>& from, const std::array<float, 3>& to, float degrees) {
    using namespace DirectX;
    const auto axis = XMVector3Cross(XMVectorSet(from[0], from[1], from[2], 0), XMVectorSet(to[0], to[1], to[2], 0));
    if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-12f) return {0, 0, 0, 1};
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationNormal(XMVector3Normalize(axis), XMConvertToRadians(degrees)));
    return {q.x, q.y, q.z, q.w};
}

void nudgeAttachment(Attachment& a, const std::array<float, 4>& partTurn, const std::array<float, 3>& move,
                     const std::array<float, 4>& turn) {
    using namespace DirectX;
    const auto part = XMQuaternionNormalize(XMVectorSet(partTurn[0], partTurn[1], partTurn[2], partTurn[3]));
    if (XMVector4IsNaN(part)) return;
    // The move, in the part's own axes.
    XMFLOAT3 m;
    XMStoreFloat3(&m, XMVector3InverseRotate(XMVectorSet(move[0], move[1], move[2], 0), part));
    if (std::isfinite(m.x) && std::isfinite(m.y) && std::isfinite(m.z)) {
        a.x = std::clamp(a.x + m.x, -5.f, 5.f);
        a.y = std::clamp(a.y + m.y, -5.f, 5.f);
        a.z = std::clamp(a.z + m.z, -5.f, 5.f);
    }
    // Its turn in the world, turned on, and back into the part's axes.
    const auto by = XMQuaternionNormalize(XMVectorSet(turn[0], turn[1], turn[2], turn[3]));
    if (XMVector4IsNaN(by)) return;
    const auto own = XMQuaternionRotationRollPitchYaw(XMConvertToRadians(a.pitch), XMConvertToRadians(a.yaw), XMConvertToRadians(a.roll));
    const auto world = XMQuaternionMultiply(XMQuaternionMultiply(own, part), by);
    XMFLOAT4 local;
    XMStoreFloat4(&local, XMQuaternionNormalize(XMQuaternionMultiply(world, XMQuaternionInverse(part))));
    const auto angles = yawPitchRoll({local.x, local.y, local.z, local.w});
    if (!std::isfinite(angles[0]) || !std::isfinite(angles[1]) || !std::isfinite(angles[2])) return;
    a.yaw = angles[0];
    a.pitch = angles[1];
    a.roll = angles[2];
}

namespace {
const EffectInfo effectTable[] = {
    {"fade", "Fade to a colour", "How far", 0.f, 1.f, 1.f, "%.2f", true},
    {"saturation", "Colour strength", "Times", 0.f, 3.f, 1.6f, "%.2fx", false},
    {"hue", "Hue shift", "Turn", -180.f, 180.f, 60.f, "%.0f deg", false},
    {"tint", "Tint", "How far", 0.f, 1.f, .5f, "%.2f", true},
    {"exposure", "Brightness", "Stops", -5.f, 5.f, 1.f, "%.1f stops", false},
    {"contrast", "Contrast", "Times", .2f, 3.f, 1.4f, "%.2fx", false},
    {"warmth", "Warmth", "Warm or cool", -1.f, 1.f, .5f, "%.2f", false},
    {"blur", "Blur", "Spread", 0.f, 5.f, 1.f, "%.1f%%", false},
    {"focus", "Focus on a part", "Blur around it", 0.f, 5.f, 1.5f, "%.1f%%", false},
    {"aberration", "Chromatic aberration", "Strength", 0.f, 1.f, .5f, "%.2f", false},
    {"vignette", "Vignette", "Strength", 0.f, 1.f, .6f, "%.2f", false},
    {"bars", "Film bars", "Each covers", 0.f, .3f, .12f, "%.2f", false},
};

float linearOf(float c) {
    c = std::clamp(c, 0.f, 1.f);
    return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
}
}  // namespace

int effectCount() { return static_cast<int>(std::size(effectTable)); }
const EffectInfo& effectInfo(int index) { return effectTable[std::clamp(index, 0, effectCount() - 1)]; }
int effectIndex(const std::string& id) {
    for (int i = 0; i < effectCount(); ++i)
        if (id == effectTable[i].id) return i;
    return -1;
}

std::string effectName(const Effect& e) {
    const int kind = effectIndex(e.kind);
    if (kind < 0) return "Effect";
    if (e.kind == "fade") {
        const float lightest = (std::max)({e.colour[0], e.colour[1], e.colour[2]}), darkest = (std::min)({e.colour[0], e.colour[1], e.colour[2]});
        const std::string to = lightest < .05f ? "black" : darkest > .95f ? "white" : "a colour";
        return (e.length <= .8f ? "Flash " : "Fade to ") + to;
    }
    if (e.kind == "saturation") return e.amount < .05f ? "Black and white" : e.amount < 1.f ? "Less colour" : "More colour";
    if (e.kind == "exposure") return e.amount < 0.f ? "Darker" : "Brighter";
    if (e.kind == "warmth") return e.amount < 0.f ? "Cooler" : "Warmer";
    return effectTable[kind].label;
}

const std::vector<EffectPreset>& effectPresets() {
    static const std::vector<EffectPreset> presets = [] {
        const auto made = [](const char* kind, float amount, float length, float in, float out, std::array<float, 3> colour = {0, 0, 0}) {
            Effect e;
            e.kind = kind;
            e.amount = amount;
            e.length = length;
            e.fadeIn = in;
            e.fadeOut = out;
            e.colour = colour;
            return e;
        };
        return std::vector<EffectPreset>{
            {"Fade to black and back", made("fade", 1.f, 3.f, 1.f, 1.f)},
            {"Fade to white and back", made("fade", 1.f, 3.f, 1.f, 1.f, {1, 1, 1})},
            {"Flash white", made("fade", 1.f, .4f, .05f, .35f, {1, 1, 1})},
            {"Flash black", made("fade", 1.f, .4f, .05f, .35f)},
            {"More colour", made("saturation", 1.6f, 4.f, .5f, .5f)},
            {"Less colour", made("saturation", .4f, 4.f, .5f, .5f)},
            {"Black and white", made("saturation", 0.f, 4.f, .5f, .5f)},
            {"Hue shift", made("hue", 60.f, 4.f, .5f, .5f)},
            {"Tint: sepia", made("tint", .6f, 4.f, .5f, .5f, {.94f, .75f, .5f})},
            {"Tint: cold blue", made("tint", .4f, 4.f, .5f, .5f, {.55f, .7f, 1.f})},
            {"Brighter", made("exposure", 1.f, 4.f, .5f, .5f)},
            {"Darker", made("exposure", -1.f, 4.f, .5f, .5f)},
            {"More contrast", made("contrast", 1.4f, 4.f, .5f, .5f)},
            {"Warmer", made("warmth", .5f, 4.f, .5f, .5f)},
            {"Cooler", made("warmth", -.5f, 4.f, .5f, .5f)},
            {"Blur", made("blur", 1.f, 3.f, .5f, .5f)},
            {"Focus on someone", made("focus", 1.5f, 4.f, .5f, .5f)},
            {"Chromatic aberration", made("aberration", .5f, 3.f, .3f, .3f)},
            {"Vignette", made("vignette", .6f, 4.f, .5f, .5f)},
            {"Film bars", made("bars", .12f, 6.f, .8f, .8f)},
        };
    }();
    return presets;
}

float Effect::weightAt(float time) const {
    if (!(time >= start) || time > start + length) return 0.f;
    const auto smooth = [](float t) {
        t = std::clamp(t, 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    };
    float w = 1.f;
    if (fadeIn > 1e-3f) w = (std::min)(w, smooth((time - start) / fadeIn));
    if (fadeOut > 1e-3f) w = (std::min)(w, smooth((start + length - time) / fadeOut));
    return w;
}

bool ScreenLook::any() const {
    const auto off = [](float v, float base) { return std::abs(v - base) > 1e-4f; };
    return fade > 1e-4f || tint > 1e-4f || off(saturation, 1.f) || off(hue, 0.f) || off(exposure, 0.f) || off(contrast, 1.f) ||
           off(warmth, 0.f) || blur > 1e-5f || focusBlur > 1e-5f || aberration > 1e-4f || vignette > 1e-4f || bars > 1e-4f;
}

void addEffect(ScreenLook& look, const Effect& e, float weight) {
    if (!(weight > 0.f) || effectIndex(e.kind) < 0 || !std::isfinite(e.amount)) return;
    const float w = (std::min)(weight, 1.f), a = e.amount;
    // A colour laid over what is there: the earlier ones show through what this one leaves.
    const auto over = [&](std::array<float, 3>& colour, float& amount) {
        const float add = std::clamp(a, 0.f, 1.f) * w;
        if (add <= 0.f) return;
        const float total = 1.f - (1.f - amount) * (1.f - add);
        for (std::size_t i = 0; i < 3; ++i) colour[i] = (colour[i] * amount * (1.f - add) + linearOf(e.colour[i]) * add) / total;
        amount = total;
    };
    if (e.kind == "fade") over(look.fadeColour, look.fade);
    else if (e.kind == "tint") {
        if (look.tint <= 0.f) look.tintColour = {0, 0, 0};
        over(look.tintColour, look.tint);
    } else if (e.kind == "saturation") look.saturation *= 1.f + (a - 1.f) * w;
    else if (e.kind == "hue") look.hue += a * w;
    else if (e.kind == "exposure") look.exposure += a * w;
    else if (e.kind == "contrast") look.contrast *= 1.f + (a - 1.f) * w;
    else if (e.kind == "warmth") look.warmth += a * w;
    else if (e.kind == "blur") look.blur += a / 100.f * w;
    else if (e.kind == "focus") {
        // The strongest focus holds it.
        if (a / 100.f * w > look.focusBlur) {
            look.focusBlur = a / 100.f * w;
            look.focusRole = e.role;
            look.focusSpot = e.spot;
            look.focusRadius = e.radius;
        }
    } else if (e.kind == "aberration") look.aberration += a * w;
    else if (e.kind == "vignette") look.vignette += a * w;
    else if (e.kind == "bars") look.bars = (std::max)(look.bars, a * w);
}

float Attachment::weightAt(float time) const {
    if (!(time >= start) || time > start + length) return 0.f;
    const auto smooth = [](float t) {
        t = std::clamp(t, 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    };
    float w = 1.f;
    if (blendIn > 1e-3f) w = (std::min)(w, smooth((time - start) / blendIn));
    if (blendOut > 1e-3f) w = (std::min)(w, smooth((start + length - time) / blendOut));
    return w;
}

float Pack::duration() const {
    float end = 0.f;
    for (const auto& clip : clips) end = (std::max)(end, clip.start + clip.length);
    for (const auto& sound : sounds) if (!sound.loop) end = (std::max)(end, sound.start + sound.length);
    for (const auto& event : events) if (event.section < 0) end = (std::max)(end, event.time);
    for (const auto& section : sections) end = (std::max)(end, section.end);
    for (const auto& expression : expressions) end = (std::max)(end, expression.start + expression.length);
    for (const auto& camera : cameras) end = (std::max)(end, camera.start + camera.length);
    for (const auto& shot : shots) if (!shot.cue) end = (std::max)(end, shot.start + shot.length);
    for (const auto& effect : effects) end = (std::max)(end, effect.start + effect.length);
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
    cameras.erase(std::remove_if(cameras.begin(), cameras.end(), [](const Camera& c) { return !safeFile(c.file); }), cameras.end());
    if (cameras.size() > 64) cameras.resize(64);
    for (auto& camera : cameras) {
        camera.role = std::clamp(camera.role, 0, lastRole);
        keep(camera.start, 0.f, 7200.f);
        keep(camera.length, .05f, 7200.f);
        keep(camera.in, 0.f, 7200.f);
        keep(camera.distance, .25f, 4.f);
    }
    if (shots.size() > 256) shots.resize(256);
    for (auto& shot : shots) {
        if (shot.name.empty()) shot.name = "Shot";
        keep(shot.start, 0.f, 7200.f);
        keep(shot.length, .05f, 7200.f);
        keep(shot.glide, 0.f, 30.f);
        keep(shot.lag, 0.f, 5.f);
        for (auto* point : {&shot.eye, &shot.target}) {
            point->role = std::clamp(point->role, -1, lastRole);
            if (point->spot != "feet" && spotIndex(point->spot) < 0) point->spot = "head";
            keep(point->x, -200.f, 200.f);
            keep(point->y, -200.f, 200.f);
            keep(point->z, -200.f, 200.f);
        }
    }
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
        const auto& parts = faceParts();
        if (e.face == "mouth open" || std::find(parts.begin(), parts.end(), e.part) == parts.end()) e.part.clear();
        keep(e.start, 0.f, 7200.f);
        keep(e.length, .05f, 7200.f);
        keep(e.strength, 0.f, 1.f);
        keep(e.fadeIn, 0.f, 30.f);
        keep(e.fadeOut, 0.f, 30.f);
        if (static_cast<int>(e.easeIn) < 0 || static_cast<int>(e.easeIn) > 4) e.easeIn = Expression::Ease::smooth;
        if (static_cast<int>(e.easeOut) < 0 || static_cast<int>(e.easeOut) > 4) e.easeOut = Expression::Ease::smooth;
    }
    if (expressions.size() > 2048) expressions.resize(2048);
    if (attachments.size() > 512) attachments.resize(512);
    for (auto& a : attachments) {
        a.role = std::clamp(a.role, 0, lastRole);
        a.other = std::clamp(a.other, 0, lastRole);
        if (carryIndex(a.object) < 0) a.object = "hip_l";
        if (carryIndex(a.to) < 0 && spotIndex(a.to) < 0) a.to = "r_grip";
        keep(a.start, 0.f, 7200.f);
        keep(a.length, .05f, 7200.f);
        keep(a.blendIn, 0.f, 10.f);
        keep(a.blendOut, 0.f, 10.f);
        keep(a.x, -5.f, 5.f);
        keep(a.y, -5.f, 5.f);
        keep(a.z, -5.f, 5.f);
        keep(a.yaw, -360.f, 360.f);
        keep(a.pitch, -360.f, 360.f);
        keep(a.roll, -360.f, 360.f);
        a.size = std::isfinite(a.size) ? std::clamp(a.size, .1f, 5.f) : 1.f;
    }
    if (effects.size() > 512) effects.resize(512);
    for (auto& e : effects) {
        if (effectIndex(e.kind) < 0) e.kind = "fade";
        const auto& info = effectInfo(effectIndex(e.kind));
        e.amount = std::isfinite(e.amount) ? std::clamp(e.amount, info.low, info.high) : info.fallback;
        keep(e.start, 0.f, 7200.f);
        keep(e.length, .05f, 7200.f);
        keep(e.fadeIn, 0.f, 60.f);
        keep(e.fadeOut, 0.f, 60.f);
        for (auto& c : e.colour) c = std::isfinite(c) ? std::clamp(c, 0.f, 1.f) : 0.f;
        e.role = std::clamp(e.role, 0, lastRole);
        if (spotIndex(e.spot) < 0) e.spot = "head";
        e.radius = std::isfinite(e.radius) ? std::clamp(e.radius, .02f, 5.f) : .3f;
    }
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
    std::vector<std::string> roles, clips, sounds, cameras, shots, events, sections, locks, expressions, attachments, effects;
    static const char* const eases[]{"linear", "smooth", "easeIn", "easeOut", "sharp"};
    for (const auto& e : pack.expressions) {
        Row row;
        row.put("role", e.role).put("face", e.face);
        // Only when it keeps to a part, so whole faces are written as before.
        if (!e.part.empty()) row.put("part", e.part);
        expressions.push_back(row.put("start", e.start).put("length", e.length)
            .put("strength", e.strength).put("fadeIn", e.fadeIn).put("fadeOut", e.fadeOut)
            .put("easeIn", std::string(eases[static_cast<int>(e.easeIn)])).put("easeOut", std::string(eases[static_cast<int>(e.easeOut)]))
            .put("play", e.play).put("label", e.label).text());
    }
    for (const auto& r : pack.roles) {
        Row row;
        row.put("name", r.name).put("x", r.x).put("z", r.z).put("yaw", r.yaw);
        if (!r.sex.empty()) row.put("sex", r.sex);
        roles.push_back(row.text());
    }
    for (const auto& c : pack.clips)
        clips.push_back(Row().put("role", c.role).put("motion", c.motion).put("name", c.name).put("start", c.start).put("length", c.length)
            .put("in", c.in).put("speed", c.speed).put("blendIn", c.blendIn).put("blendOut", c.blendOut).put("loop", c.loop)
            .put("inPlace", c.inPlace).put("shared", c.shared).put("x", c.x).put("z", c.z).put("yaw", c.yaw).put("lift", c.lift)
            .put("floor", c.floor).put("contacts", c.contacts).put("clearance", c.clearance).text());
    for (const auto& s : pack.sounds)
        sounds.push_back(Row().put("file", s.file).put("name", s.name).put("start", s.start).put("length", s.length).put("in", s.in)
            .put("volume", s.volume).put("loop", s.loop).put("through", s.through).put("clock", s.clock).text());
    for (const auto& c : pack.cameras)
        cameras.push_back(Row().put("file", c.file).put("name", c.name).put("role", c.role).put("start", c.start)
            .put("length", c.length).put("in", c.in).put("distance", c.distance).text());
    const auto point = [](const Shot::Point& p) {
        return Row().put("role", p.role).put("spot", p.spot).put("x", p.x).put("y", p.y).put("z", p.z).text();
    };
    for (const auto& s : pack.shots)
        shots.push_back(Row().put("name", s.name).put("start", s.start).put("length", s.length).put("cue", s.cue)
            .put("glide", s.glide).put("lag", s.lag).raw("eye", point(s.eye)).raw("target", point(s.target)).text());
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
    for (const auto& a : pack.attachments)
        attachments.push_back(Row().put("role", a.role).put("object", a.object).put("other", a.other).put("to", a.to)
            .put("start", a.start).put("length", a.length).put("blendIn", a.blendIn).put("blendOut", a.blendOut)
            .put("x", a.x).put("y", a.y).put("z", a.z).put("yaw", a.yaw).put("pitch", a.pitch).put("roll", a.roll)
            .put("size", a.size).put("physics", a.physics).put("label", a.label).text());
    for (const auto& e : pack.effects)
        effects.push_back(Row().put("kind", e.kind).put("start", e.start).put("length", e.length).put("fadeIn", e.fadeIn)
            .put("fadeOut", e.fadeOut).put("amount", e.amount).put("red", e.colour[0]).put("green", e.colour[1])
            .put("blue", e.colour[2]).put("role", e.role).put("spot", e.spot).put("radius", e.radius).put("label", e.label).text());
    std::string out = "{\n  \"format\": 1,\n";
    const auto field = [&](const char* key, const std::string& value) { out += "  " + quoted(key) + ": " + value + ",\n"; };
    field("id", quoted(pack.id));
    field("name", quoted(pack.name));
    field("author", quoted(pack.author));
    field("about", quoted(pack.about));
    if (!pack.source.empty()) field("source", quoted(pack.source));
    field("version", quoted(pack.version));
    field("repeat", pack.repeat ? "true" : "false");
    field("ending", quoted(pack.ending == Pack::Ending::stay ? "stay" : pack.ending == Pack::Ending::loop ? "loop" : "start"));
    field("button", quoted(pack.button));
    field("roles", list(roles));
    field("clips", list(clips));
    field("sounds", list(sounds));
    field("cameras", list(cameras));
    field("shots", list(shots));
    field("events", list(events));
    field("sections", list(sections));
    field("locks", list(locks));
    field("attachments", list(attachments));
    field("effects", list(effects));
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
    made.source = getText(root, "source");
    made.version = getText(root, "version", "1.0");
    made.repeat = getBool(root, "repeat", false);
    const auto ending = getText(root, "ending", made.repeat ? "loop" : "start");
    made.ending = ending == "stay" ? Pack::Ending::stay : ending == "loop" ? Pack::Ending::loop : Pack::Ending::start;
    made.button = getText(root, "button", "Next stage");
    each(root, "roles", 8, [&](const Value& v) {
        Role role{getText(v, "name", "Character"), get(v, "x", 0), get(v, "z", 0), get(v, "yaw", 0)};
        const auto sex = getText(v, "sex");
        if (sex == "male" || sex == "female") role.sex = sex;
        made.roles.push_back(std::move(role));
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
    each(root, "cameras", 64, [&](const Value& v) {
        made.cameras.push_back({getText(v, "file"), getText(v, "name"), getInt(v, "role", 0), get(v, "start", 0),
            get(v, "length", 1), get(v, "in", 0), get(v, "distance", 1)});
    });
    each(root, "shots", 256, [&](const Value& v) {
        Shot s;
        s.name = getText(v, "name", "Shot");
        s.start = get(v, "start", 0);
        s.length = get(v, "length", 4);
        s.cue = getBool(v, "cue", false);
        s.glide = get(v, "glide", 0);
        s.lag = get(v, "lag", .15f);
        const auto point = [&](const char* key, Shot::Point& p) {
            const auto* found = v.find(key);
            if (!found || !found->isObject()) return;
            p.role = getInt(*found, "role", p.role);
            p.spot = getText(*found, "spot", p.spot);
            p.x = get(*found, "x", p.x);
            p.y = get(*found, "y", p.y);
            p.z = get(*found, "z", p.z);
        };
        point("eye", s.eye);
        point("target", s.target);
        made.shots.push_back(std::move(s));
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
    each(root, "attachments", 512, [&](const Value& v) {
        Attachment a;
        a.role = getInt(v, "role", 0);
        a.object = getText(v, "object", "hip_l");
        a.other = getInt(v, "other", 0);
        a.to = getText(v, "to", "r_grip");
        a.start = get(v, "start", 0);
        a.length = get(v, "length", 2);
        a.blendIn = get(v, "blendIn", .3f);
        a.blendOut = get(v, "blendOut", .3f);
        a.x = get(v, "x", 0);
        a.y = get(v, "y", 0);
        a.z = get(v, "z", 0);
        a.yaw = get(v, "yaw", 0);
        a.pitch = get(v, "pitch", 0);
        a.roll = get(v, "roll", 0);
        a.size = get(v, "size", 1);
        a.physics = getBool(v, "physics", true);
        a.label = getText(v, "label");
        made.attachments.push_back(std::move(a));
    });
    each(root, "effects", 512, [&](const Value& v) {
        Effect e;
        e.kind = getText(v, "kind", "fade");
        e.start = get(v, "start", 0);
        e.length = get(v, "length", 2);
        e.fadeIn = get(v, "fadeIn", .5f);
        e.fadeOut = get(v, "fadeOut", .5f);
        e.amount = get(v, "amount", 1);
        e.colour = {get(v, "red", 0), get(v, "green", 0), get(v, "blue", 0)};
        e.role = getInt(v, "role", 0);
        e.spot = getText(v, "spot", "head");
        e.radius = get(v, "radius", .3f);
        e.label = getText(v, "label");
        made.effects.push_back(std::move(e));
    });
    each(root, "expressions", 2048, [&](const Value& v) {
        Expression e;
        e.role = getInt(v, "role", 0);
        e.face = getText(v, "face", "happy");
        e.part = getText(v, "part");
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

namespace {
std::atomic<FileObserver> fileObserver{nullptr};
void told(const std::filesystem::path& file, bool wrote) {
    if (const auto observer = fileObserver.load(std::memory_order_acquire)) observer(file, wrote);
}
}
void observeFiles(FileObserver observer) { fileObserver.store(observer, std::memory_order_release); }

bool savePack(const std::filesystem::path& folder, const Pack& pack, std::string& error) {
    std::error_code failed;
    std::filesystem::create_directories(folder / L"motions", failed);
    std::filesystem::create_directories(folder / L"sounds", failed);
    if (!pack.cameras.empty()) std::filesystem::create_directories(folder / L"cameras", failed);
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
    else told(target, true);
    return !failed;
}

bool loadPack(const std::filesystem::path& folder, Pack& pack, std::string& error) {
    std::vector<char> bytes;
    if (!readAll(folder / L"pack.json", bytes, 16 * 1024 * 1024)) { error = "pack.json could not be read."; return false; }
    told(folder / L"pack.json", false);
    return readPackText(std::string(bytes.begin(), bytes.end()), pack, error);
}

bool exportPack(const std::filesystem::path& folder, const Pack& pack, const std::filesystem::path& file, std::string& error) {
    std::set<std::string> motions, sounds, cameras;
    for (const auto& clip : pack.clips) if (safeFile(clip.motion)) motions.insert(clip.motion);
    for (const auto& sound : pack.sounds) if (safeFile(sound.file)) sounds.insert(sound.file);
    for (const auto& camera : pack.cameras) if (safeFile(camera.file)) cameras.insert(camera.file);
    std::vector<std::pair<std::string, std::filesystem::path>> inputs;
    for (const auto& name : motions) inputs.emplace_back("motions/" + name, folder / L"motions" / std::filesystem::u8path(name));
    for (const auto& name : sounds) inputs.emplace_back("sounds/" + name, folder / L"sounds" / std::filesystem::u8path(name));
    for (const auto& name : cameras) inputs.emplace_back("cameras/" + name, folder / L"cameras" / std::filesystem::u8path(name));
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
    std::filesystem::path folder, free;
    std::error_code failed;
    // The same pack again replaces itself, wherever it is in the library: the Studio of F.A.P.S 1.0.3 and before put
    // every pack it made in a folder named "Pack", "Pack 2"... whatever its name, and its export installed beside it was
    // a second copy of it, with the same id. Another pack of the same name gets a folder of its own.
    const auto samePack = [&](const std::filesystem::path& where) {
        Pack there;
        std::string ignored;
        return !pack.id.empty() && loadPack(where, there, ignored) && there.id == pack.id;
    };
    for (int n = 1; n < 1000; ++n) {
        const auto named = library / std::filesystem::u8path(n == 1 ? base : base + " " + std::to_string(n));
        if (!std::filesystem::exists(named, failed)) {
            free = named;
            break;
        }
        if (samePack(named)) {
            folder = named;
            break;
        }
    }
    if (folder.empty() && !pack.id.empty())
        for (std::filesystem::directory_iterator it(library, failed), last; !failed && it != last; it.increment(failed)) {
            std::error_code ignored;
            if (it->is_directory(ignored) && samePack(it->path())) {
                folder = it->path();
                break;
            }
        }
    if (folder.empty()) folder = free;
    if (folder.empty()) { error = "The library has no room for another pack of that name."; return {}; }
    std::filesystem::create_directories(folder / L"motions", failed);
    std::filesystem::create_directories(folder / L"sounds", failed);
    if (std::any_of(items.begin(), items.end(), [](const Item& item) { return item.name.rfind("cameras/", 0) == 0; }))
        std::filesystem::create_directories(folder / L"cameras", failed);
    for (const auto& item : items) {
        const std::vector<char> data(bytes.begin() + static_cast<std::ptrdiff_t>(item.offset), bytes.begin() + static_cast<std::ptrdiff_t>(item.offset + item.size));
        if (crc32(data) != item.crc) { error = "The pack file is damaged."; return {}; }
        {
            std::ofstream out(folder / std::filesystem::u8path(item.name), std::ios::binary | std::ios::trunc);
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            if (!out) { error = "The pack could not be unpacked."; return {}; }
        }
        told(folder / std::filesystem::u8path(item.name), true);
    }
    return folder;
}


std::string sexInName(const std::string& text) {
    static const char* const men[]{"male", "man", "men", "him", "boy", "guy", "husband"};
    static const char* const women[]{"female", "woman", "women", "her", "girl", "lady", "wife"};
    bool male = false, female = false;
    std::string word;
    const auto take = [&] {
        for (const auto* w : men) male = male || word == w;
        for (const auto* w : women) female = female || word == w;
        word.clear();
    };
    for (const char c : text) {
        if (std::isalpha(static_cast<unsigned char>(c))) word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else take();
    }
    take();
    return male == female ? std::string() : male ? "male" : "female";
}

std::string roleSex(const Pack& pack, std::size_t role) {
    if (role >= pack.roles.size()) return {};
    if (!pack.roles[role].sex.empty()) return pack.roles[role].sex;
    if (auto named = sexInName(pack.roles[role].name); !named.empty()) return named;
    // Its clips: those that say whose they are agree, and they are at least half of them.
    int male = 0, female = 0, clips = 0;
    for (const auto& c : pack.clips) {
        if (c.role != static_cast<int>(role)) continue;
        ++clips;
        auto sex = sexInName(c.name);
        if (sex.empty()) sex = sexInName(c.motion);
        male += sex == "male";
        female += sex == "female";
    }
    if (male && !female && male * 2 >= clips) return "male";
    if (female && !male && female * 2 >= clips) return "female";
    return {};
}

void fillParts(const Pack& pack, const std::vector<Candidate>& people, std::vector<int>& cast, const std::vector<bool>& fixed) {
    const auto parts = cast.size();
    std::vector<std::string> wanted(parts);
    for (std::size_t r = 0; r < parts; ++r) wanted[r] = roleSex(pack, r);
    const auto suits = [&](std::size_t part, int person) {
        if (person < 0 || static_cast<std::size_t>(person) >= people.size()) return 1;
        const auto& sex = people[static_cast<std::size_t>(person)].sex;
        return sex.empty() || wanted[part].empty() ? 1 : sex == wanted[part] ? 2 : 0;
    };
    const auto held = [&](std::size_t r) { return r < fixed.size() && fixed[r]; };
    const auto castAlready = [&](std::size_t person) { return std::find(cast.begin(), cast.end(), static_cast<int>(person)) != cast.end(); };
    // The open part that suits someone best, and how well; `parts` when none is open.
    const auto bestFor = [&](std::size_t person, int& score) {
        std::size_t best = parts;
        score = -1;
        for (std::size_t r = 0; r < parts; ++r)
            if (cast[r] < 0 && !held(r) && suits(r, static_cast<int>(person)) > score) {
                score = suits(r, static_cast<int>(person));
                best = r;
            }
        return best;
    };
    // Whether someone after `person`, close by and not cast yet, suits an open part.
    const auto suitedLater = [&](std::size_t person) {
        for (std::size_t q = person + 1; q < people.size(); ++q) {
            if (!people[q].offered || castAlready(q)) continue;
            for (std::size_t r = 0; r < parts; ++r)
                if (cast[r] < 0 && !held(r) && suits(r, static_cast<int>(q)) > 0) return true;
        }
        return false;
    };
    // Someone who suits no open part steps aside for a later person close by who does (a woman a step farther off than
    // a man, for the woman's part). The player, first, never does. Whoever stepped aside fills what is still open.
    std::vector<std::size_t> stepped;
    for (std::size_t person = 0; person < people.size(); ++person) {
        if (!people[person].offered || castAlready(person)) continue;
        int score = -1;
        const auto best = bestFor(person, score);
        if (best == parts) break;
        if (score == 0 && person > 0 && suitedLater(person)) {
            stepped.push_back(person);
            continue;
        }
        cast[best] = static_cast<int>(person);
    }
    for (const auto person : stepped) {
        int score = -1;
        const auto best = bestFor(person, score);
        if (best == parts) break;
        cast[best] = static_cast<int>(person);
    }
    for (bool swapped = true; swapped;) {
        swapped = false;
        for (std::size_t i = 0; i < parts; ++i)
            for (std::size_t j = i + 1; j < parts; ++j) {
                if (held(i) || held(j) || cast[i] < 0 || cast[j] < 0) continue;
                if (suits(i, cast[j]) + suits(j, cast[i]) > suits(i, cast[i]) + suits(j, cast[j])) {
                    std::swap(cast[i], cast[j]);
                    swapped = true;
                }
            }
    }
}

}
