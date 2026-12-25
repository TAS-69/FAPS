#include <windows.h>

#include "journal.h"

#include "actions.h"
#include "config.h"
#include "pose.h"
#include "world.h"
#include "../core/replace.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

namespace faps::journal {
namespace {

std::mutex lock;
// This session's changes in effect, in the order they were made: token, and how to undo it.
std::vector<std::pair<std::string, std::string>> current;
// An earlier session's, still to put back.
struct Owed {
    std::string line;
    ULONGLONG since = 0;  // when it came to be owed, for one of this session's that was refused; 0 from the start
};
std::vector<Owed> left;
constexpr ULONGLONG patience = 5 * 60 * 1000;
bool loaded = false;
int together = 0;       // Together, below: how many are open
bool unsaved = false;   // changed while one is
ULONGLONG worldSince = 0, nextTry = 0, nextAsk = 0;

auto of(const std::string& token) {
    return std::find_if(current.begin(), current.end(), [&](const auto& one) { return one.first == token; });
}
auto owed(const std::string& line) {
    return std::find_if(left.begin(), left.end(), [&](const Owed& one) { return one.line == line; });
}
bool byHexAppeal(const std::string& line) { return line.rfind("hex", 0) == 0; }

std::filesystem::path file() { return config::folder() / L"FAPS" / L"Put back.txt"; }

// The lock is held.
void load() {
    if (loaded) return;
    loaded = true;
    std::ifstream in(file(), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // One thing of Hex Appeal's twice over, as versions before 1.0.6 could write it: the first is how it was. Mostly:
        // they numbered them and wrote them in the order of the text, 10 before 9. So of two about her clothes, the one
        // that has them on is taken.
        const auto what = line.substr(0, line.rfind('\t') + 1);
        const auto same = byHexAppeal(line) ? std::find_if(left.begin(), left.end(), [&](const Owed& one) { return one.line.rfind(what, 0) == 0; }) : left.end();
        if (same != left.end()) {
            if (line.rfind("hexhidden\t", 0) == 0 && line == what + "0") same->line = line;
            continue;
        }
        left.push_back({line});
    }
    if (!left.empty()) LOG("An earlier session ended mid-scene with %zu change(s) not put back; they are put back once the world is up.", left.size());
}

// The lock is held. Written beside and moved over, so a crash mid-write leaves the old file whole.
void save() {
    if (together) {
        unsaved = true;
        return;
    }
    unsaved = false;
    std::error_code ignored;
    if (current.empty() && left.empty()) {
        std::filesystem::remove(file(), ignored);
        return;
    }
    std::filesystem::create_directories(file().parent_path(), ignored);
    const auto temp = file().wstring() + L".new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << "# F.A.P.S: what a scene changed and has not put back yet. It is put back by itself when the game starts.\n";
        for (const auto& one : left) out << one.line << '\n';
        for (const auto& [token, undo] : current) out << undo << '\n';
        if (!out) return;
    }
    putInPlace(temp, file(), ignored, std::chrono::milliseconds(30));
}

std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> result;
    for (std::size_t at = 0;;) {
        const auto tab = line.find('\t', at);
        result.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
        if (tab == std::string::npos) break;
        at = tab + 1;
    }
    return result;
}

}  // namespace

Together::Together() {
    std::lock_guard guard(lock);
    ++together;
}
Together::~Together() {
    std::lock_guard guard(lock);
    if (--together == 0 && unsaved) save();
}

void keep(const std::string& token, const std::string& undo) {
    if (token.empty()) return;
    std::string line = undo;
    for (auto& c : line) if (c == '\n' || c == '\r') c = ' ';
    std::lock_guard guard(lock);
    load();
    if (const auto found = of(token); found != current.end()) found->second = std::move(line);
    else current.emplace_back(token, std::move(line));
    save();
}

void drop(const std::string& token) {
    if (token.empty()) return;
    std::lock_guard guard(lock);
    const auto found = of(token);
    if (found == current.end()) return;
    current.erase(found);
    save();
}

bool owes(const std::string& line) {
    std::lock_guard guard(lock);
    return owed(line) != left.end();
}

bool holds(const std::string& start) {
    std::lock_guard guard(lock);
    return std::any_of(current.begin(), current.end(), [&](const auto& one) { return one.second.rfind(start, 0) == 0; });
}

void settled(const std::string& line) {
    std::lock_guard guard(lock);
    const auto found = owed(line);
    if (found == left.end()) return;
    left.erase(found);
    save();
}

void again(const std::string& token) {
    std::lock_guard guard(lock);
    const auto found = of(token);
    if (found == current.end()) return;
    left.push_back({std::move(found->second), GetTickCount64()});
    current.erase(found);
    save();
}

std::string takeOver(const std::string& start) {
    std::lock_guard guard(lock);
    load();
    const auto found = std::find_if(left.begin(), left.end(), [&](const Owed& one) { return one.line.rfind(start, 0) == 0; });
    if (found == left.end()) return {};
    auto line = std::move(found->line);
    left.erase(found);
    save();
    return line;
}

void tick() {
    struct Due {
        std::string line;
        bool late;  // tried for long enough
    };
    std::vector<Due> due;
    bool characters = false;
    {
        std::lock_guard guard(lock);
        load();
        if (left.empty()) {
            worldSince = 0;
            return;
        }
        const auto now = GetTickCount64();
        // A world that is up: the player in the game's list of actors and drawn, frame after frame, for a few seconds.
        // Characters being drawn alone was too weak a sign: a loading world uploads their models too, and a crashed
        // session's changes were put back in the loading tunnel, 30 s before the world showed.
        const auto player = playerActor();
        if (!player || !actorAlive(player) || now - lastPlayerDrawn() > 1500) worldSince = 0;
        // A few seconds in, so the characters round the player have come in too.
        else if (!worldSince) {
            worldSince = now;
            nextTry = now + 8000;
        }
        characters = worldSince && now >= nextTry;
        if (characters) nextTry = now + 3000;
        const bool ask = now >= nextAsk;
        if (ask) nextAsk = now + 250;
        for (const auto& one : left)
            if (byHexAppeal(one.line) ? ask : characters) due.push_back({one.line, worldSince && now - (std::max)(worldSince, one.since) > patience});
    }
    if (due.empty()) return;
    std::vector<std::string> done, given;  // given up on
    for (const auto& one : due) {
        if (actions::putBack(fields(one.line), one.late)) done.push_back(one.line);
        else if (one.late && !byHexAppeal(one.line)) given.push_back(one.line);
    }
    std::lock_guard guard(lock);
    for (const auto* lines : {&done, &given})
        for (const auto& line : *lines)
            if (const auto found = owed(line); found != left.end()) left.erase(found);
    if (!done.empty()) LOG("Put back %zu change(s) a scene left from an earlier session.", done.size());
    if (!given.empty()) LOG("%zu change(s) an earlier session's scene left were not put back: their characters never came into the world.", given.size());
    if (!done.empty() || !given.empty()) save();
}

}
