#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "world.h"

#include "addresses.h"
#include "mem.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <cctype>
#include <cmath>
#include <mutex>
#include <unordered_map>

// The layouts here follow Kliffhanger (game_actors.cpp and ai_hold.cpp, by TAS-69).
namespace faps {
namespace {
using mem::pointer;
using mem::read;

struct ActorList {
    std::uintptr_t entries = 0;
    std::uint32_t size = 0, capacity = 0;
};
constexpr std::size_t maxActors = 8192;

std::uintptr_t controlOf(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto components = a ? pointer(actor + 0x68) : 0;
    const auto control = components ? pointer(components + 0x40) : 0;
    return control && pointer(control) == a->base + a->control && pointer(control + 8) == actor ? control : 0;
}

// The loaded actors, copied while the list stays put.
std::size_t copyActors(std::vector<std::uintptr_t>& out) {
    out.clear();
    const auto* a = addresses();
    if (!a) return 0;
    const auto manager = pointer(a->base + a->managerGlobal);
    if (!manager || pointer(manager) != a->base + a->manager) return 0;
    const auto container = pointer(manager + 8);
    if (!container || pointer(container) != a->base + a->container) return 0;
    ActorList first, last;
    if (!read(container + 0x58, first) || !first.entries || !first.size || first.size > first.capacity || first.size > maxActors) return 0;
    out.resize(first.size);
    if (!mem::copy(out.data(), first.entries, first.size * sizeof(std::uintptr_t)) || !read(container + 0x58, last) ||
        last.entries != first.entries || last.size != first.size || last.capacity != first.capacity || pointer(manager + 8) != container) {
        out.clear();
        return 0;
    }
    return out.size();
}

// The character's record: its key and the game's name for it.
bool readIdentity(std::uintptr_t actor, std::uint32_t& key, std::string& name) {
    const auto* a = addresses();
    const auto components = pointer(actor + 0x68);
    const auto character = components ? pointer(components + 0x20) : 0;
    std::uint16_t index = 0xffff;
    if (!a || !character || !read(character + 0x30, index) || index == 0xffff) return false;
    const auto table = pointer(a->base + a->characterTable);
    std::uint32_t count = 0, rowKey = 0, recordIndex = 0, length = 0;
    if (!table || !read(table + 0x20, count) || index >= count) return false;
    const auto rows = pointer(table + 0x18);
    const auto row = rows ? rows + std::uintptr_t(index) * 0x30 : 0;
    const auto record = row ? pointer(row + 0x20) : 0;
    if (!record || !read(record, key) || !key || !read(row, rowKey) || rowKey != key || !read(record + 4, recordIndex) || recordIndex != index)
        return false;
    const auto label = pointer(row + 8);
    const auto chars = label ? pointer(label) : 0;
    if (chars && read(label + 8, length) && length && length < 120) {
        std::string text(length, '\0');
        if (mem::copy(text.data(), chars, length) && std::all_of(text.begin(), text.end(), [](char c) { return c > 0x20 && c < 0x7f; })) name = std::move(text);
    }
    return true;
}

// "NHW_Unique_Modesty_Witch_Store" -> "Modesty Witch Store".
std::string readable(const std::string& id) {
    std::string out;
    std::size_t at = 0;
    bool leading = true;
    while (at <= id.size()) {
        const auto end = (std::min)(id.find('_', at), id.size());
        const auto word = id.substr(at, end - at);
        const bool code = leading && (word.size() <= 4 || word == "Unique" || word == "Common" || word == "Normal" || word == "Quest" || word == "Npc") &&
            std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isalnum(c); });
        if (!word.empty() && !code) {
            leading = false;
            out += (out.empty() ? "" : " ") + word;
        }
        at = end + 1;
    }
    return out.empty() ? (id.empty() ? "Character" : id) : out;
}

bool human(const std::string& id) {
    for (const auto* other : {"Animal_", "Monster_", "Vehicle_", "Horse", "Gimmick"}) if (id.rfind(other, 0) == 0) return false;
    return true;
}

// ---- Holds -----------------------------------------------------------------------------

struct Hold { bool wanted = false, sent = false; };
std::mutex holdLock;
std::unordered_map<std::uintptr_t, Hold> holds;
bool holdReported = false;

using BuildEvent = void* (*)(void*, const void*);
using SendEvent = void* (*)(void*, void*, void*, void*);

bool sendEvent(std::uintptr_t actor, std::uintptr_t player, std::uintptr_t record, const Addresses& a) noexcept {
    __try {
        const auto first = *reinterpret_cast<const std::uint32_t*>(a.base + record + 4);
        const auto second = *reinterpret_cast<const std::uint32_t*>(a.base + record + 8);
        if (!first && !second) return false;
        const auto component = *reinterpret_cast<const std::uintptr_t*>(*reinterpret_cast<const std::uintptr_t*>(actor + 0x68) + 0x58);
        if (!component) return false;
        alignas(16) std::uint32_t params[4]{0xffff, first, second, 0};
        alignas(16) unsigned char event[0x100]{};
        reinterpret_cast<BuildEvent>(a.base + a.buildAiEvent)(event, params);
        const auto sender = *reinterpret_cast<const std::uint32_t*>(player + 0x60);
        std::memcpy(event + 0x18, &sender, 4);
        std::memcpy(event + 0x1c, &sender, 4);
        alignas(16) std::uint32_t result[8]{};
        const auto vtable = *reinterpret_cast<const std::uintptr_t*>(component);
        reinterpret_cast<SendEvent>(*reinterpret_cast<const std::uintptr_t*>(vtable + 0x190))(reinterpret_cast<void*>(component), result, event, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- Parts -----------------------------------------------------------------------------

using SetPart = void (*)(void*, const std::uint32_t*, float, std::uint32_t, std::uint8_t);
using GetPart = bool (*)(void*, const std::uint32_t*);
using Intern = void* (*)(std::uint32_t*, const char*, std::uint32_t, std::uint32_t);

bool internName(const Addresses& a, const char* name, std::uint32_t* key) noexcept {
    __try {
        *key = 0;
        reinterpret_cast<Intern>(a.base + a.intern)(key, name, 1, 0x2ffff);
        return *key != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool changePart(const Addresses& a, std::uintptr_t renderer, std::uint32_t key, bool visible, bool* was) noexcept {
    __try {
        const bool before = reinterpret_cast<GetPart>(a.base + a.partGet)(reinterpret_cast<void*>(renderer), &key);
        if (was) *was = before;
        if (before != visible) reinterpret_cast<SetPart>(a.base + a.partSet)(reinterpret_cast<void*>(renderer), &key, visible ? 1.f : 0.f, 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}

std::uint32_t characterKey(std::uintptr_t actor) {
    std::uint32_t key = 0;
    std::string name;
    return actorAlive(actor) && readIdentity(actor, key, name) ? key : 0;
}

const char* playableName(std::uint32_t key) {
    return key == 1 ? "Kliff" : key == 4 ? "Damiane" : key == 6 ? "Oongka" : nullptr;
}

namespace {
// The playable characters by their keys: Kliff, Damiane and Oongka.
bool playable(std::uint32_t key) { return playableName(key) != nullptr; }

// How plainly the player controls this character. The game marks the played character's control with two fields that
// are set on it alone: with Kliff and Damiane played in turn and 52 NPCs around, the one not being played and every NPC
// had zero in both. Two marks, one, or none.
int playedMarks(std::uintptr_t actor) {
    const auto control = controlOf(actor);
    std::uint32_t steered = 0, flags = 0;
    if (!control || !read(control + 0x1f8, steered) || !read(control + 0x238, flags)) return 0;
    return int(steered == 1) + int((flags & 0xff00) == 0x100);
}

// Whom the player was found to control when last looked: looked at again twice a second at most.
std::atomic<std::uintptr_t> listedFor{0}, playedBy{0};
std::atomic<std::uint64_t> lookedAt{0};
std::mutex playedLock;
std::atomic<std::uintptr_t> lastLogged{0};

// Says in the log whom the player turned out to control, when that changes after the first look.
void notePlayer(std::uintptr_t played, std::uint32_t key, bool marked) {
    std::lock_guard guard(playedLock);
    const auto before = lastLogged.exchange(played);
    if (before == played || !before) return;
    const auto* who = playableName(key);
    if (marked)
        LOG("The player is %s, whose control is marked as the player's.", who ? who : "a playable character");
    else
        LOG("The player is %s, by where they stand: no playable character's control is marked as the player's.", who ? who : "Kliff");
}
}

// The character the player controls. The game's actor manager names its player, but that stays Kliff after a switch to
// Damiane or Oongka, and whoever is not being played can still stand in the world as an NPC - Kliff included. So the
// playable character whose control carries the marks of being played is the player. Only when nobody carries them does
// it fall back on where they stand: the listed player if he stands somewhere, else a playable character who does.
std::uintptr_t playerActor() {
    const auto* a = addresses();
    const auto manager = a ? pointer(a->base + a->managerGlobal) : 0;
    if (!manager || pointer(manager) != a->base + a->manager) return 0;
    const auto listed = pointer(manager + 0x50);
    if (!listed || pointer(listed) != a->base + a->player || !controlOf(listed)) return 0;
    if (playedMarks(listed) == 2) {
        if (lastLogged.load() != listed) notePlayer(listed, 1, true);
        return listed;
    }
    const auto now = GetTickCount64();
    if (listedFor.load() == listed && now - lookedAt.load() < 500) {
        const auto played = playedBy.load();
        return played && actorAlive(played) ? played : listed;
    }
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    if (std::find(actors.begin(), actors.end(), listed) == actors.end()) actors.push_back(listed);
    std::uintptr_t marked = 0, placed = 0;
    std::uint32_t markedKey = 0, placedKey = 0;
    int most = 0;
    for (const auto actor : actors) {
        std::uint32_t key = 0;
        std::string name;
        if (pointer(actor) != a->base + a->player || !controlOf(actor) || !readIdentity(actor, key, name) || !playable(key)) continue;
        const int marks = playedMarks(actor);
        if (marks > most || (marks && marks == most && actor == listed)) {
            marked = actor;
            markedKey = key;
            most = marks;
        }
        Placement place;
        if (!placed && actor != listed && readPlacement(actor, place)) {
            placed = actor;
            placedKey = key;
        }
    }
    Placement place;
    const bool listedStands = readPlacement(listed, place);
    const auto played = marked ? marked : listedStands || !placed ? listed : placed;
    listedFor.store(listed);
    playedBy.store(played);
    lookedAt.store(now);
    notePlayer(played, marked ? markedKey : played == placed ? placedKey : 1, marked != 0);
    return played;
}

bool actorAlive(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto type = a && actor ? pointer(actor) : 0;
    return type && (type == a->base + a->player || type == a->base + a->actor) && controlOf(actor);
}

bool readPlacement(std::uintptr_t actor, Placement& placement) {
    const auto control = controlOf(actor);
    const auto scene = control ? pointer(control + 0x140) : 0;
    struct { float scale[3], rotation[4], position[3]; std::int16_t tile[2]; } transform{};
    float kept[3]{};
    if (!scene || !read(scene + 0x9c, transform) || !read(control + 0x168, kept)) return false;
    const float world[3]{transform.position[0] + transform.tile[0] * 1000.f, transform.position[1], transform.position[2] + transform.tile[1] * 1000.f};
    float norm = 0.f;
    for (const float q : transform.rotation) norm += q * q;
    if (!std::isfinite(norm) || std::abs(norm - 1.f) > .05f) return false;
    for (int i = 0; i < 3; ++i) {
        // The scene node and the control must agree; during streaming one of them can read as nowhere.
        if (!std::isfinite(world[i]) || std::abs(world[i] - kept[i]) > 1.f || !(transform.scale[i] > .01f && transform.scale[i] < 20.f)) return false;
        placement.position[i] = world[i];
        placement.scale[i] = transform.scale[i];
    }
    for (int i = 0; i < 4; ++i) placement.rotation[i] = transform.rotation[i];
    return true;
}

float facingOf(const Quat& q) {
    // Characters face -Z.
    const float x = -2.f * (q[0] * q[2] + q[3] * q[1]), z = -(1.f - 2.f * (q[0] * q[0] + q[1] * q[1]));
    return std::atan2(-x, -z);
}

namespace {
// An NPC leads with its transform sync and its physics body follows; both must agree on where they are first.
struct Body { std::uintptr_t position[2], columns, rotation; float tile[2]; };

bool locateBody(std::uintptr_t actor, Body& body) {
    const auto control = controlOf(actor), components = pointer(actor + 0x68);
    const auto scene = control ? pointer(control + 0x140) : 0;
    std::int16_t tile[2]{};
    float world[3]{};
    if (!scene || !read(scene + 0x9c + 40, tile) || !read(control + 0x168, world)) return false;
    const auto physics = pointer(scene + 0x2d0), sync = pointer(components + 0x1a0);
    if (!physics || !sync || pointer(sync + 8) != actor) return false;
    body = {{sync + 0x98 + 28, physics + 0x90}, physics + 0x60, sync + 0x98 + 12, {tile[0] * 1000.f, tile[1] * 1000.f}};
    for (const auto at : body.position) {
        float local[3]{};
        if (!read(at, local) || !(std::abs(local[0] + body.tile[0] - world[0]) < 1.f) || !(std::abs(local[1] - world[1]) < 1.f) ||
            !(std::abs(local[2] + body.tile[1] - world[2]) < 1.f)) return false;
    }
    return true;
}
}

bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw) {
    const auto* a = addresses();
    Body body{};
    if (!a || actor == playerActor() || !actorAlive(actor) || !locateBody(actor, body) || !std::isfinite(yaw)) return false;
    const float local[3]{position[0] - body.tile[0], position[1], position[2] - body.tile[1]};
    for (const float v : local) if (!std::isfinite(v) || std::abs(v) > 4000.f) return false;
    const float c = std::cos(yaw), s = std::sin(yaw);
    const float half[4]{0.f, std::sin(yaw / 2), 0.f, std::cos(yaw / 2)};
    const float first[3]{c, 0.f, -s}, third[4]{s, s, 0.f, c};
    return mem::write(body.position[0], local, sizeof local) && mem::write(body.position[1], local, sizeof local) &&
           mem::write(body.columns, first, sizeof first) && mem::write(body.columns + 28, third, sizeof third) &&
           mem::write(body.rotation, half, sizeof half);
}

std::vector<Character> nearbyCharacters(float metres) {
    std::vector<Character> found;
    const auto player = playerActor();
    Placement self;
    if (!player || !readPlacement(player, self)) return found;
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    if (std::find(actors.begin(), actors.end(), player) == actors.end()) return found;
    Character me;
    me.actor = player;
    me.player = true;
    me.name = "Player";
    readIdentity(player, me.key, me.id);
    found.push_back(std::move(me));
    for (const auto actor : actors) {
        if (actor == player || !actorAlive(actor)) continue;
        Placement place;
        if (!readPlacement(actor, place)) continue;
        float squared = 0.f;
        for (int i = 0; i < 3; ++i) squared += (place.position[i] - self.position[i]) * (place.position[i] - self.position[i]);
        if (!(squared <= metres * metres)) continue;
        Character other;
        other.actor = actor;
        other.distance = std::sqrt(squared);
        if (!readIdentity(actor, other.key, other.id) || !human(other.id)) continue;
        const auto* named = playableName(other.key);
        other.name = named ? named : readable(other.id);
        found.push_back(std::move(other));
    }
    std::sort(found.begin() + 1, found.end(), [](const Character& a, const Character& b) { return a.distance < b.distance; });
    return found;
}

std::uintptr_t drawnAs(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto manager = a ? pointer(a->base + a->managerGlobal) : 0;
    if (!actor || !manager || pointer(manager) != a->base + a->manager || pointer(manager + 0x50) != actor) return actor;
    // Standing somewhere, the listed player is in the world as himself (an NPC while another is played): his body is his.
    Placement place;
    if (readPlacement(actor, place)) return actor;
    const auto played = playerActor();
    if (!played || played == actor) return actor;
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) LOG("The played character's body is drawn as the game's listed player's: it is taken as theirs.");
    return played;
}

std::uintptr_t actorOfModel(std::uintptr_t model) {
    const auto* a = addresses();
    if (!a) return 0;
    const auto attachment = pointer(pointer(model + 0x18) + 8);
    if (!attachment || pointer(attachment + 0x1d8) != model) return 0;
    const auto scene = pointer(attachment + 0x40);
    const auto data = scene ? pointer(scene + 0x180) : 0;
    if (!data || pointer(data + 0x10) != scene) return 0;
    const auto owner = pointer(data + 0xb0);
    if (!owner || pointer(owner) != a->base + a->owner || pointer(owner + 0x10) != data) return 0;
    const auto actor = pointer(pointer(owner + 0x28) + 8);
    return actor && actorAlive(actor) ? actor : 0;
}

void holdCharacter(std::uintptr_t actor, bool held) {
    if (!actor) return;
    std::lock_guard lock(holdLock);
    const auto found = holds.find(actor);
    if (found == holds.end()) {
        if (held) holds[actor] = {true, false};
    } else found->second.wanted = held;
}

void releaseHolds() {
    std::lock_guard lock(holdLock);
    for (auto& [actor, hold] : holds) hold.wanted = false;
}

void tickHolds() {
    const auto* a = addresses();
    if (!a) return;
    std::vector<std::pair<std::uintptr_t, bool>> due;
    {
        std::lock_guard lock(holdLock);
        for (auto it = holds.begin(); it != holds.end();) {
            if (it->second.wanted != it->second.sent) due.emplace_back(it->first, it->second.wanted);
            it->second.sent = it->second.wanted;
            if (!it->second.wanted) it = holds.erase(it);
            else ++it;
        }
    }
    if (due.empty()) return;
    if (!a->buildAiEvent) {
        if (!holdReported) LOG("Characters cannot be held on this game build, so NPCs may wander while they play.");
        holdReported = true;
        return;
    }
    const auto player = playerActor();
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    for (const auto& [actor, held] : due) {
        if (!player || actor == player || std::find(actors.begin(), actors.end(), actor) == actors.end() || !actorAlive(actor)) continue;
        const bool ok = sendEvent(actor, player, held ? a->waitStart : a->waitEnd, *a);
        LOG("%s a character%s.", held ? "Held" : "Let go of", ok ? "" : ", but their AI did not take it");
    }
}

bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    const auto* a = addresses();
    if (!a || !a->partSet || part.empty() || part.size() > 60 || !actorAlive(actor)) return false;
    const auto control = controlOf(actor);
    const auto renderer = control ? pointer(control + 0x130) : 0;
    std::uint32_t key = 0;
    if (!renderer || !internName(*a, part.c_str(), &key)) return false;
    return changePart(*a, renderer, key, visible, was);
}

}
