#include "changes.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace faps::changes {
namespace {

std::string number(float value) {
    char text[32];
    std::snprintf(text, sizeof text, "%g", std::round(static_cast<double>(value) * 100.) / 100.);
    return text;
}
std::string flag(bool on) { return on ? "1" : "0"; }
std::string get(const Digest& d, const std::string& key) {
    const auto it = d.find(key);
    return it == d.end() ? std::string() : it->second;
}
int count(const Digest& d, const char* key) { return std::atoi(get(d, key).c_str()); }
std::string clean(std::string text) {
    for (auto& c : text)
        if (c == '\t' || c == '\r' || c == '\n' || c == '\x1e' || c == '\x1f') c = ' ';
    return text;
}

// "1 sound's Loop turned on", "2 sounds' Loop turned off".
std::string many(int n, const char* one, const char* several) { return std::to_string(n) + " " + (n == 1 ? one : several); }

// A list told in words: "a, b and c", or the first few "and 4 more".
std::string listed(const std::vector<std::string>& items, std::size_t most = 3) {
    std::string text;
    const auto shown = (std::min)(items.size(), most);
    for (std::size_t i = 0; i < shown; ++i) text += (i == 0 ? "" : i + 1 == shown && items.size() <= most ? " and " : ", ") + items[i];
    if (items.size() > most) text += " and " + std::to_string(items.size() - most) + " more";
    return text;
}

}

Digest ofPack(const Pack& pack) {
    Digest d;
    d["ending"] = pack.ending == Pack::Ending::stay ? "stay" : pack.ending == Pack::Ending::loop ? "loop" : "start";
    d["clips"] = std::to_string(pack.clips.size());
    d["sounds"] = std::to_string(pack.sounds.size());
    d["sections"] = std::to_string(pack.sections.size());
    d["expressions"] = std::to_string(pack.expressions.size());
    d["holds"] = std::to_string(pack.locks.size());
    d["cameras"] = std::to_string(pack.cameras.size());
    for (std::size_t i = 0; i < pack.clips.size(); ++i) {
        const auto& c = pack.clips[i];
        const auto k = "clip." + std::to_string(i) + ".";
        d[k + "name"] = clean(c.name.empty() ? c.motion : c.name);
        d[k + "start"] = number(c.start);
        d[k + "length"] = number(c.length);
        d[k + "loop"] = flag(c.loop);
        d[k + "blendIn"] = number(c.blendIn);
        d[k + "blendOut"] = number(c.blendOut);
        d[k + "speed"] = number(c.speed);
    }
    for (std::size_t i = 0; i < pack.sounds.size(); ++i) {
        const auto& s = pack.sounds[i];
        const auto k = "sound." + std::to_string(i) + ".";
        d[k + "name"] = clean(s.name.empty() ? s.file : s.name);
        d[k + "loop"] = flag(s.loop);
        d[k + "through"] = flag(s.through);
        d[k + "clock"] = flag(s.clock);
        d[k + "length"] = number(s.length);
        d[k + "volume"] = number(s.volume);
    }
    return d;
}

Digest ofIni(const std::string& text) {
    Digest d;
    std::istringstream in(text);
    std::string line, section;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line[start] == ';' || line[start] == '#') continue;
        if (line[start] == '[') {
            const auto close = line.find(']', start);
            section = line.substr(start + 1, close == std::string::npos ? std::string::npos : close - start - 1);
            continue;
        }
        const auto equals = line.find('=', start);
        if (equals == std::string::npos) continue;
        auto key = line.substr(start, equals - start);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        auto value = line.substr(equals + 1);
        const auto first = value.find_first_not_of(" \t");
        value = first == std::string::npos ? std::string() : value.substr(first);
        d[clean(section + "." + key)] = clean(value);
    }
    return d;
}

std::string describePack(const Digest& before, const Digest& after) {
    std::vector<std::string> parts;
    // Sounds, by their switches and length, one by one as far as both have them.
    const int sounds = (std::min)(count(before, "sounds"), count(after, "sounds"));
    int loopOn = 0, loopOff = 0, throughOn = 0, throughOff = 0, clockOn = 0, clockOff = 0;
    std::vector<std::string> soundLengths;
    for (int i = 0; i < sounds; ++i) {
        const auto k = "sound." + std::to_string(i) + ".";
        const auto turned = [&](const char* field, int& on, int& off) {
            const auto a = get(before, k + field), b = get(after, k + field);
            if (a == "0" && b == "1") ++on;
            if (a == "1" && b == "0") ++off;
        };
        turned("loop", loopOn, loopOff);
        turned("through", throughOn, throughOff);
        turned("clock", clockOn, clockOff);
        if (get(before, k + "length") != get(after, k + "length"))
            soundLengths.push_back(get(before, k + "length") + " s -> " + get(after, k + "length") + " s (" + get(after, k + "name") + ")");
    }
    if (loopOn) parts.push_back(many(loopOn, "sound's Loop turned on", "sounds' Loop turned on"));
    if (loopOff) parts.push_back(many(loopOff, "sound's Loop turned off", "sounds' Loop turned off"));
    if (throughOn) parts.push_back(many(throughOn, "sound's Plays through loops turned on", "sounds' Plays through loops turned on"));
    if (throughOff) parts.push_back(many(throughOff, "sound's Plays through loops turned off", "sounds' Plays through loops turned off"));
    if (clockOn) parts.push_back(many(clockOn, "sound's Keeps the time turned on", "sounds' Keeps the time turned on"));
    if (clockOff) parts.push_back(many(clockOff, "sound's Keeps the time turned off", "sounds' Keeps the time turned off"));
    if (!soundLengths.empty()) parts.push_back(many(static_cast<int>(soundLengths.size()), "sound ", "sounds ") + listed(soundLengths));
    // Clips.
    const int clips = (std::min)(count(before, "clips"), count(after, "clips"));
    int clipLoopOn = 0, clipLoopOff = 0, blends = 0, speeds = 0, moved = 0;
    std::vector<std::string> lengths;
    std::string blendFrom, blendTo;
    bool blendSame = true;
    for (int i = 0; i < clips; ++i) {
        const auto k = "clip." + std::to_string(i) + ".";
        const auto a = get(before, k + "loop"), b = get(after, k + "loop");
        if (a == "0" && b == "1") ++clipLoopOn;
        if (a == "1" && b == "0") ++clipLoopOff;
        if (get(before, k + "length") != get(after, k + "length"))
            lengths.push_back(get(before, k + "length") + " s -> " + get(after, k + "length") + " s (" + get(after, k + "name") + ")");
        const auto inA = get(before, k + "blendIn"), inB = get(after, k + "blendIn"), outA = get(before, k + "blendOut"), outB = get(after, k + "blendOut");
        if (inA != inB || outA != outB) {
            const auto from = inA + "/" + outA + " s", to = inB + "/" + outB + " s";
            if (blends && (from != blendFrom || to != blendTo)) blendSame = false;
            blendFrom = from;
            blendTo = to;
            ++blends;
        }
        if (get(before, k + "speed") != get(after, k + "speed")) ++speeds;
        if (get(before, k + "start") != get(after, k + "start")) ++moved;
    }
    if (!lengths.empty()) parts.push_back(many(static_cast<int>(lengths.size()), "clip ", "clips ") + listed(lengths));
    if (clipLoopOn) parts.push_back(many(clipLoopOn, "clip's Loop turned on", "clips' Loop turned on"));
    if (clipLoopOff) parts.push_back(many(clipLoopOff, "clip's Loop turned off", "clips' Loop turned off"));
    if (blends) parts.push_back(many(blends, "clip's blend in/out", "clips' blends in/out") + (blendSame ? " " + blendFrom + " -> " + blendTo : " changed"));
    if (speeds) parts.push_back(many(speeds, "clip's speed changed", "clips' speeds changed"));
    if (moved) parts.push_back(many(moved, "clip moved on the timeline", "clips moved on the timeline"));
    // The pack as a whole.
    if (get(before, "ending") != get(after, "ending")) parts.push_back("ending " + get(before, "ending") + " -> " + get(after, "ending"));
    for (const char* part : {"clips", "sounds", "sections", "expressions", "holds", "cameras"})
        if (get(before, part) != get(after, part)) parts.push_back(std::string(part) + " " + get(before, part) + " -> " + get(after, part));
    return listed(parts, 8);
}

std::string describeIni(const Digest& before, const Digest& after) {
    std::vector<std::string> parts;
    for (const auto& [key, value] : after) {
        const auto was = before.find(key);
        if (was == before.end()) parts.push_back(key + "=" + value + " added");
        else if (was->second != value) parts.push_back(key + " " + was->second + " -> " + value);
    }
    for (const auto& [key, value] : before)
        if (!after.count(key)) parts.push_back(key + " removed");
    return listed(parts, 8);
}

std::string flatten(const Digest& digest) {
    std::string line;
    for (const auto& [key, value] : digest) {
        if (!line.empty()) line += '\x1f';
        line += clean(key) + '\x1e' + clean(value);
    }
    return line;
}

Digest unflatten(const std::string& line) {
    Digest d;
    std::size_t at = 0;
    while (at <= line.size() && !line.empty()) {
        const auto end = line.find('\x1f', at);
        const auto item = line.substr(at, end == std::string::npos ? std::string::npos : end - at);
        const auto split = item.find('\x1e');
        if (split != std::string::npos) d[item.substr(0, split)] = item.substr(split + 1);
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return d;
}

}
