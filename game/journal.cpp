#include <windows.h>

#include "journal.h"

#include "actions.h"
#include "config.h"
#include "pose.h"
#include "world.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

namespace faps::journal {
namespace {

std::mutex lock;
std::map<std::string, std::string> current;  // this session's changes in effect: token -> how to undo
std::vector<std::string> left;               // an earlier session's, still to put back
bool loaded = false;
ULONGLONG worldSince = 0, nextTry = 0;

std::filesystem::path file() { return config::folder() / L"FAPS" / L"Put back.txt"; }

// The lock is held.
void load() {
    if (loaded) return;
    loaded = true;
    std::ifstream in(file(), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] != '#') left.push_back(line);
    }
    if (!left.empty()) LOG("An earlier session ended mid-scene with %zu change(s) not put back; they are put back once the world is up.", left.size());
}

// The lock is held. Written beside and moved over, so a crash mid-write leaves the old file whole.
void save() {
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
        for (const auto& line : left) out << line << '\n';
        for (const auto& [token, undo] : current) out << undo << '\n';
        if (!out) return;
    }
    MoveFileExW(temp.c_str(), file().wstring().c_str(), MOVEFILE_REPLACE_EXISTING);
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

void keep(const std::string& token, const std::string& undo) {
    if (token.empty()) return;
    std::string line = undo;
    for (auto& c : line) if (c == '\n' || c == '\r') c = ' ';
    std::lock_guard guard(lock);
    load();
    current[token] = std::move(line);
    save();
}

void drop(const std::string& token) {
    if (token.empty()) return;
    std::lock_guard guard(lock);
    if (current.erase(token)) save();
}

void tick() {
    std::vector<std::string> due;
    {
        std::lock_guard guard(lock);
        load();
        if (left.empty()) return;
        const auto now = GetTickCount64();
        // A world that is up: the player in the game's list of actors and drawn, frame after frame, for a few seconds.
        // Characters being drawn alone was too weak a sign: a loading world uploads their models too, and a crashed
        // session's changes were put back in the loading tunnel, 30 s before the world showed.
        const auto player = playerActor();
        if (!player || !actorAlive(player) || now - lastPlayerDrawn() > 1500) {
            worldSince = 0;
            return;
        }
        // A few seconds in, so the characters round the player have come in too.
        if (!worldSince) {
            worldSince = now;
            nextTry = now + 8000;
        }
        if (now < nextTry) return;
        nextTry = now + 3000;
        due = left;
    }
    std::vector<std::string> done;
    for (const auto& line : due)
        if (actions::putBack(fields(line))) done.push_back(line);
    std::lock_guard guard(lock);
    for (const auto& line : done)
        if (const auto found = std::find(left.begin(), left.end(), line); found != left.end()) left.erase(found);
    if (!done.empty()) LOG("Put back %zu change(s) a scene left from an earlier session.", done.size());
    const bool late = GetTickCount64() - worldSince > 5 * 60 * 1000;
    if (late && !left.empty()) {
        LOG("%zu change(s) an earlier session's scene left were not put back: their characters never came into the world.", left.size());
        left.clear();
    }
    if (!done.empty() || late) save();
}

}
