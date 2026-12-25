#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "world.h"

#include "addresses.h"
#include "config.h"
#include "mem.h"
#include "../core/children.h"
#include "../core/lang.h"
#include "../core/whereabouts.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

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

// The classes the game's objects are checked against. A build with their RTTI names gives them up front (addresses.cpp).
// Game build 6b196c20 dropped RTTI from exactly these, so there each one is learned from the live game the first time its
// place in the structures shows it, with every back-pointer on the way checked, and is logged once.
struct Types {
    std::atomic<std::uintptr_t> manager{0}, container{0}, player{0}, actor{0}, control{0}, owner{0}, tableGlobal{0};
    std::atomic<ULONGLONG> actorTried{0};
    std::atomic<bool> tableSearching{false};
};
Types types;

// A vtable of the game's own: an address inside its image.
bool inImage(const Addresses* a, std::uintptr_t type) { return a->size && type >= a->base + 0x1000 && type < a->base + a->size; }

std::uintptr_t known(const Addresses* a, std::uintptr_t rva, const std::atomic<std::uintptr_t>& learned) {
    return rva ? a->base + rva : learned.load(std::memory_order_acquire);
}

void learn(const Addresses* a, std::atomic<std::uintptr_t>& slot, std::uintptr_t type, const char* what) {
    std::uintptr_t none = 0;
    if (slot.compare_exchange_strong(none, type))
        LOG("Learned the %s's class from the live game: game+%llx.", what, static_cast<unsigned long long>(type - a->base));
}

// The actor manager and its container, from the manager's global: two different classes of the game's own, and the
// container's actor list whole.
void learnManager(const Addresses* a) {
    if ((a->manager || types.manager.load()) && (a->container || types.container.load())) return;
    const auto manager = pointer(a->base + a->managerGlobal);
    const auto container = manager ? pointer(manager + 8) : 0;
    const auto managerType = manager ? pointer(manager) : 0, containerType = container ? pointer(container) : 0;
    ActorList list;
    if (!inImage(a, managerType) || !inImage(a, containerType) || managerType == containerType || !read(container + 0x58, list) ||
        !list.entries || list.size > list.capacity || list.capacity > maxActors * 4)
        return;
    if (!a->manager) learn(a, types.manager, managerType, "actor manager");
    if (!a->container) learn(a, types.container, containerType, "actor container");
}

// The player's class and the character control's: the manager's listed player, and the control its components hold,
// which points back at it.
void learnPlayer(const Addresses* a) {
    if ((a->player || types.player.load()) && (a->control || types.control.load())) return;
    learnManager(a);
    const auto managerType = known(a, a->manager, types.manager);
    const auto manager = pointer(a->base + a->managerGlobal);
    if (!managerType || !manager || pointer(manager) != managerType) return;
    const auto listed = pointer(manager + 0x50);
    const auto components = listed ? pointer(listed + 0x68) : 0;
    const auto control = components ? pointer(components + 0x40) : 0;
    const auto playerType = listed ? pointer(listed) : 0, controlType = control ? pointer(control) : 0;
    if (!inImage(a, playerType) || !inImage(a, controlType) || playerType == controlType || pointer(control + 8) != listed) return;
    if (!a->player) learn(a, types.player, playerType, "player");
    if (!a->control) learn(a, types.control, controlType, "character control");
}

std::size_t copyActors(std::vector<std::uintptr_t>& out);

// Everyone else's class: among the listed actors whose character control points back at them, the most common class
// that is not the player's, once eight agree. Looked at no more than once a second until then.
void learnActor(const Addresses* a) {
    if (a->actor || types.actor.load()) return;
    const auto now = GetTickCount64();
    if (now - types.actorTried.load() < 1000) return;
    types.actorTried.store(now);
    learnPlayer(a);
    const auto playerType = known(a, a->player, types.player), controlType = known(a, a->control, types.control);
    std::vector<std::uintptr_t> actors;
    if (!playerType || !controlType || !copyActors(actors)) return;
    std::unordered_map<std::uintptr_t, int> counts;
    for (const auto actor : actors) {
        const auto type = pointer(actor);
        const auto components = pointer(actor + 0x68);
        const auto control = components ? pointer(components + 0x40) : 0;
        if (type != playerType && inImage(a, type) && control && pointer(control) == controlType && pointer(control + 8) == actor) ++counts[type];
    }
    const auto most = std::max_element(counts.begin(), counts.end(), [](const auto& x, const auto& y) { return x.second < y.second; });
    if (most != counts.end() && most->second >= 8) learn(a, types.actor, most->first, "character");
}

// The character table's global, found in the game's own data by the table it points at: rows of 0x30 bytes at +0x18
// and their count at +0x20, the first row Kliff's, its record holding its key and index 0.
std::uintptr_t findTableGlobal(const Addresses* a) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(a->base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(a->base + dos->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++section) {
        const auto flags = section->Characteristics;
        if (!(flags & IMAGE_SCN_MEM_WRITE) || (flags & IMAGE_SCN_MEM_EXECUTE)) continue;
        const auto start = a->base + section->VirtualAddress;
        for (std::uintptr_t at = start; at + 8 <= start + section->Misc.VirtualSize; at += 8) {
            const auto table = pointer(at);
            if (table < 0x10000 || table >= 0x800000000000ull || (table & 7) || (table >= a->base && table < a->base + a->size)) continue;
            std::uint32_t count = 0, length = 0, key = 0, recordKey = 0, recordIndex = 1;
            if (!read(table + 0x20, count) || count < 500 || count > 200000) continue;
            const auto rows = pointer(table + 0x18);
            const auto label = rows ? pointer(rows + 8) : 0;
            const auto chars = label ? pointer(label) : 0;
            char name[6]{};
            if (!chars || !read(label + 8, length) || length != 5 || !mem::copy(name, chars, 5) || std::strcmp(name, "Kliff") != 0) continue;
            const auto record = pointer(rows + 0x20);
            if (record && read(rows, key) && read(record, recordKey) && read(record + 4, recordIndex) && key && recordKey == key && recordIndex == 0)
                return at;
        }
    }
    return 0;
}

// The character table: through the global the build's code reads it from, or, where that code is not found, the global
// found by findTableGlobal on a thread of its own, every two seconds until the game has loaded its tables (ten minutes
// at most). 0 until then, so a name is unknown for those seconds rather than wrong.
std::uintptr_t characterTable(const Addresses* a) {
    if (a->characterTable) return pointer(a->base + a->characterTable);
    if (const auto global = types.tableGlobal.load(std::memory_order_acquire)) return pointer(global);
    bool idle = false;
    if (a->size && types.tableSearching.compare_exchange_strong(idle, true))
        std::thread([a] {
            for (int tries = 0; tries < 300; ++tries) {
                if (const auto global = findTableGlobal(a)) {
                    types.tableGlobal.store(global, std::memory_order_release);
                    LOG("Found the character table in the game's data: game+%llx.", static_cast<unsigned long long>(global - a->base));
                    return;
                }
                Sleep(2000);
            }
            LOG_ERR("The character table was not found in the game's data: characters' names stay unknown.");
        }).detach();
    return 0;
}

std::uintptr_t controlOf(std::uintptr_t actor) {
    const auto* a = addresses();
    if (!a) return 0;
    if (!a->control && !types.control.load()) learnPlayer(a);
    const auto type = known(a, a->control, types.control);
    const auto components = type ? pointer(actor + 0x68) : 0;
    const auto control = components ? pointer(components + 0x40) : 0;
    return control && pointer(control) == type && pointer(control + 8) == actor ? control : 0;
}

// The loaded actors, copied while the list stays put.
std::size_t copyActors(std::vector<std::uintptr_t>& out) {
    out.clear();
    const auto* a = addresses();
    if (!a) return 0;
    learnManager(a);
    const auto manager = pointer(a->base + a->managerGlobal);
    const auto managerType = known(a, a->manager, types.manager), containerType = known(a, a->container, types.container);
    if (!manager || !managerType || pointer(manager) != managerType) return 0;
    const auto container = pointer(manager + 8);
    if (!container || !containerType || pointer(container) != containerType) return 0;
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
    const auto table = characterTable(a);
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
        const bool copied = mem::copy(text.data(), chars, length);
        while (!text.empty() && !text.back()) text.pop_back();  // (a mod's table has the end of a string counted in)
        if (copied && !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c > 0x20 && c < 0x7f; })) name = std::move(text);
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

bool human(const std::string& id) { return !notPersonsId(id); }

// Children are never offered for a scene.
bool child(const std::string& id) { return childsId(id); }

// ---- Holds -----------------------------------------------------------------------------

// `who`: the game's key for the character held. Their address can be another's by the time they are let go of.
struct Hold { bool wanted = false, sent = false; unsigned long long sentAt = 0; std::uint32_t who = 0; };
std::mutex holdLock;
std::unordered_map<std::uintptr_t, Hold> holds;
bool holdReported = false;

using BuildEvent = void* (*)(void*, const void*);
using SendEvent = void* (*)(void*, void*, void*, void*);

bool classTable(std::uintptr_t object);

// What the game wrote back for an AI event, for the log while the crash that follows holds is looked into: the result
// is given far more room than the game's own callers seem to need, marked so what it wrote shows.
struct EventTrace {
    std::uintptr_t handler = 0, resultAt = 0;
    unsigned char result[0x200];
};

// A fault inside one of the game's own functions stops it partway, and the game's state with it: a list half linked, an
// object freed and still pointed at. Caught, it does not crash the game there and then, but it can later and somewhere
// else. So it is caught only to say so: the fault goes in the log, and F.A.P.S stops calling that function for the rest
// of the session. A fault in F.A.P.S's own reads before the call (a character already gone) only refuses the call.
struct Fault {
    unsigned code = 0;
    std::uintptr_t at = 0;
    bool inGame = false;
};
int caught(const EXCEPTION_POINTERS* e, Fault* fault, int inside) noexcept {
    fault->code = e->ExceptionRecord->ExceptionCode;
    fault->at = reinterpret_cast<std::uintptr_t>(e->ExceptionRecord->ExceptionAddress);
    fault->inGame = inside != 0;
    return EXCEPTION_EXECUTE_HANDLER;
}
enum Route { holdRoute, partRoute, nameRoute, routeCount };
std::atomic<bool> routeBroken[routeCount]{};
void reportFault(Route route, const Fault& fault) {
    if (!fault.inGame || routeBroken[route].exchange(true)) return;
    std::string where = "an unknown place";
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH]{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(fault.at), &module) &&
        GetModuleFileNameW(module, path, MAX_PATH)) {
        const wchar_t* name = std::wcsrchr(path, L'\\');
        char text[300];
        std::snprintf(text, sizeof text, "%ls+0x%llx", name ? name + 1 : path,
                      static_cast<unsigned long long>(fault.at - reinterpret_cast<std::uintptr_t>(module)));
        where = text;
    }
    static const char* const what[]{"AI event (the hold that keeps a character in place)", "part switch (showing and hiding outfit parts)",
                                    "part name lookup"};
    static const char* const after[]{"Characters are not held again this session, so NPCs may wander while they play",
                                     "Outfit parts are not shown or hidden again this session", "Outfit parts are not shown or hidden again this session"};
    LOG_ERR("The game faulted inside its own %s (exception %08x at %s). %s. Restart the game before playing on: the fault may have left it "
            "in a bad state.", what[route], fault.code, where.c_str(), after[route]);
}

bool sendEvent(std::uintptr_t actor, std::uintptr_t player, std::uintptr_t record, const Addresses& a, EventTrace* trace, Fault& fault,
               bool idsAtZero = false) noexcept {
    if (routeBroken[holdRoute].load()) return false;
    volatile int inside = 0;
    __try {
        // Most event records keep their ids at +4 and +8; the sequencer's own at +0 and +8 (Kliffhanger's research).
        const auto first = *reinterpret_cast<const std::uint32_t*>(a.base + record + (idsAtZero ? 0 : 4));
        const auto second = *reinterpret_cast<const std::uint32_t*>(a.base + record + 8);
        if (!first && !second) return false;
        const auto component = *reinterpret_cast<const std::uintptr_t*>(*reinterpret_cast<const std::uintptr_t*>(actor + 0x68) + 0x58);
        if (!component || !classTable(component)) return false;
        alignas(16) std::uint32_t params[4]{0xffff, first, second, 0};
        alignas(16) unsigned char event[0x100]{};
        inside = 1;
        reinterpret_cast<BuildEvent>(a.base + a.buildAiEvent)(event, params);
        inside = 0;
        const auto sender = *reinterpret_cast<const std::uint32_t*>(player + 0x60);
        std::memcpy(event + 0x18, &sender, 4);
        std::memcpy(event + 0x1c, &sender, 4);
        alignas(16) unsigned char result[0x200];
        std::memset(result, 0xcd, sizeof result);
        const auto vtable = *reinterpret_cast<const std::uintptr_t*>(component);
        const auto handler = *reinterpret_cast<const std::uintptr_t*>(vtable + 0x190);
        inside = 1;
        reinterpret_cast<SendEvent>(handler)(reinterpret_cast<void*>(component), result, event, nullptr);
        inside = 0;
        if (trace) {
            trace->handler = handler - a.base;
            trace->resultAt = reinterpret_cast<std::uintptr_t>(result);
            std::memcpy(trace->result, result, sizeof result);
        }
        return true;
    } __except (caught(GetExceptionInformation(), &fault, inside)) {
        return false;
    }
}

// ---- Parts -----------------------------------------------------------------------------

using SetPart = void (*)(void*, const std::uint32_t*, float, std::uint32_t, std::uint8_t);
using GetPart = bool (*)(void*, const std::uint32_t*);
using Intern = void* (*)(std::uint32_t*, const char*, std::uint32_t, std::uint32_t);

bool internName(const Addresses& a, const char* name, std::uint32_t* key, Fault& fault) noexcept {
    *key = 0;
    if (routeBroken[nameRoute].load()) return false;
    __try {
        reinterpret_cast<Intern>(a.base + a.intern)(key, name, 1, 0x2ffff);
        return *key != 0;
    } __except (caught(GetExceptionInformation(), &fault, 1)) {
        return false;
    }
}

// The name lookup, with a fault in it reported.
bool lookUpName(const Addresses& a, const char* name, std::uint32_t* key) {
    Fault fault;
    const bool known = internName(a, name, key, fault);
    reportFault(nameRoute, fault);
    return known;
}

thread_local bool switching = false;

bool changePart(const Addresses& a, std::uintptr_t renderer, std::uint32_t key, bool visible, bool* was, Fault& fault) noexcept {
    if (routeBroken[partRoute].load()) return false;
    // Only the switch itself changes anything: a fault reading what is shown (a character already gone) only refuses.
    volatile int inside = 0;
    __try {
        const bool before = reinterpret_cast<GetPart>(a.base + a.partGet)(reinterpret_cast<void*>(renderer), &key);
        if (was) *was = before;
        if (before != visible) {
            switching = true;
            inside = 1;
            reinterpret_cast<SetPart>(a.base + a.partSet)(reinterpret_cast<void*>(renderer), &key, visible ? 1.f : 0.f, 0, 0);
            inside = 0;
            switching = false;
        }
        return true;
    } __except (caught(GetExceptionInformation(), &fault, inside)) {
        switching = false;
        return false;
    }
}

// The part switch, with a fault in it reported.
bool switchPart(const Addresses& a, std::uintptr_t renderer, std::uint32_t key, bool visible, bool* was) {
    Fault fault;
    const bool done = changePart(a, renderer, key, visible, was, fault);
    reportFault(partRoute, fault);
    return done;
}

}

std::uint32_t characterKey(std::uintptr_t actor) {
    std::uint32_t key = 0;
    std::string name;
    return actorAlive(actor) && readIdentity(actor, key, name) ? key : 0;
}

std::uintptr_t actorWithKey(std::uint32_t key) {
    if (!key) return 0;
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    for (const auto actor : actors)
        if (characterKey(actor) == key) return actor;
    return 0;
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
void notePlayer(std::uintptr_t played, std::uint32_t key, bool marked, const std::string& name = {}) {
    std::lock_guard guard(playedLock);
    const auto before = lastLogged.exchange(played);
    if (before == played || !before) return;
    const auto* who = playableName(key);
    if (marked)
        LOG("The player is %s, whose control is marked as the player's.", who ? who : name.empty() ? "a playable character" : name.c_str());
    else
        LOG("The player is %s, by where they stand: no playable character's control is marked as the player's.", who ? who : "Kliff");
}
}

// Both of the game's records put them there: they have moved since they were loaded, as whoever is played has.
static bool readMovedPlacement(std::uintptr_t actor, Placement& placement);

// The character the player controls. The game's actor manager names its player, but that stays Kliff after a switch to
// Damiane or Oongka, and whoever is not being played can still stand in the world as an NPC - Kliff included. So the
// playable character whose control carries the marks of being played is the player, or anyone else who carries both: a later
// update's playable character is none of the three known here. Only when nobody carries them does
// it fall back on where they stand: the listed player if he stands somewhere, else a playable character who does.
std::uintptr_t playerActor() {
    const auto* a = addresses();
    if (!a) return 0;
    learnPlayer(a);
    const auto manager = pointer(a->base + a->managerGlobal);
    const auto managerType = known(a, a->manager, types.manager), playerType = known(a, a->player, types.player);
    if (!manager || !managerType || pointer(manager) != managerType) return 0;
    const auto listed = pointer(manager + 0x50);
    if (!listed || !playerType || pointer(listed) != playerType || !controlOf(listed)) return 0;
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
    std::string markedName;
    int most = 0;
    for (const auto actor : actors) {
        std::uint32_t key = 0;
        std::string name;
        if (pointer(actor) != playerType || !controlOf(actor) || !readIdentity(actor, key, name)) continue;
        const int marks = playedMarks(actor);
        if (!playable(key) && marks < 2) continue;
        if (marks > most || (marks && marks == most && actor == listed)) {
            marked = actor;
            markedKey = key;
            markedName = name;
            most = marks;
        }
        Placement place;
        if (!placed && actor != listed && playable(key) && readMovedPlacement(actor, place)) {
            placed = actor;
            placedKey = key;
        }
    }
    Placement place;
    const bool listedStands = readMovedPlacement(listed, place);
    const auto played = marked ? marked : listedStands || !placed ? listed : placed;
    listedFor.store(listed);
    playedBy.store(played);
    lookedAt.store(now);
    notePlayer(played, marked ? markedKey : played == placed ? placedKey : 1, marked != 0, markedName);
    return played;
}

bool actorAlive(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto type = a && actor ? pointer(actor) : 0;
    if (!type) return false;
    learnActor(a);
    const auto playerType = known(a, a->player, types.player), actorType = known(a, a->actor, types.actor);
    return ((playerType && type == playerType) || (actorType && type == actorType)) && controlOf(actor);
}

namespace {
// The player the actor manager lists. While another character is played he may be nowhere in the world, with records left
// over from where he last stood, so what is said of somebody who has not moved yet (core/whereabouts.h) is not said of him.
bool listedPlayer(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto manager = a ? pointer(a->base + a->managerGlobal) : 0;
    return manager && pointer(manager + 0x50) == actor;
}

// Where an actor's body stands, in the world's metres: its transform sync and its physics body, which count from the scene
// node's tile and have to agree. (Those of somebody the game has put out of the world, but still lists, do not.)
bool readBodyPlace(std::uintptr_t actor, std::uintptr_t scene, const std::int16_t (&tile)[2], float (&place)[3]) {
    const auto components = actor ? pointer(actor + 0x68) : 0;
    const auto sync = components ? pointer(components + 0x1a0) : 0, physics = pointer(scene + 0x2d0);
    float solid[3]{};
    if (!sync || pointer(sync + 8) != actor || !read(sync + 0x98 + 28, place) || !physics || !read(physics + 0x90, solid) ||
        !whereabouts::agree(place, solid, 1.f)) return false;
    place[0] += tile[0] * 1000.f;
    place[2] += tile[1] * 1000.f;
    return true;
}

// `within`: how far apart, on each axis, the game's two records of their place may be (m). `unmoved`: somebody who has not
// moved since the game loaded them, whose second record is still empty, is taken at their body's word.
bool readPlacementWithin(std::uintptr_t actor, Placement& placement, float within, bool unmoved = true) {
    const auto control = controlOf(actor);
    const auto scene = control ? pointer(control + 0x140) : 0;
    struct { float scale[3], rotation[4], position[3]; std::int16_t tile[2]; } transform{};
    float kept[3]{};
    if (!scene || !read(scene + 0x9c, transform) || !read(control + 0x168, kept)) return false;
    const float world[3]{transform.position[0] + transform.tile[0] * 1000.f, transform.position[1], transform.position[2] + transform.tile[1] * 1000.f};
    float norm = 0.f;
    for (const float q : transform.rotation) norm += q * q;
    if (!std::isfinite(norm) || std::abs(norm - 1.f) > .05f) return false;
    // The scene node and the control must agree; during streaming one of them can read as nowhere.
    float body[3]{};
    const bool bodyRead = unmoved && whereabouts::empty(kept) && !listedPlayer(actor) && readBodyPlace(actor, scene, transform.tile, body);
    if (!whereabouts::borneOut(world, kept, bodyRead ? body : nullptr, within)) return false;
    for (int i = 0; i < 3; ++i) {
        if (!(transform.scale[i] > .01f && transform.scale[i] < 200.f)) return false;
        placement.position[i] = world[i];
        placement.scale[i] = transform.scale[i];
    }
    for (int i = 0; i < 4; ++i) placement.rotation[i] = transform.rotation[i];
    return true;
}

// For who is near, and how far: somebody on the move, or out of the camera's view, where the game brings their node after
// them only now and then, has the two metres apart for a moment. By the metre a scene asks for, they dropped out of the
// lists and came back every few seconds, and a part cast with them waited for them. Nowhere is kilometres off.
constexpr float recordsApart = 15.f;
bool readWhereabouts(std::uintptr_t actor, Placement& placement) { return readPlacementWithin(actor, placement, recordsApart); }
}

bool readPlacement(std::uintptr_t actor, Placement& placement) { return readPlacementWithin(actor, placement, 1.f); }
static bool readMovedPlacement(std::uintptr_t actor, Placement& placement) { return readPlacementWithin(actor, placement, 1.f, false); }

bool readDrawnPlacement(std::uintptr_t actor, Placement& placement) {
    const auto control = controlOf(actor);
    const auto scene = control ? pointer(control + 0x140) : 0;
    struct { float scale[3], rotation[4], position[3]; std::int16_t tile[2]; } transform{};
    if (!scene || !read(scene + 0x9c, transform)) return false;
    const float world[3]{transform.position[0] + transform.tile[0] * 1000.f, transform.position[1], transform.position[2] + transform.tile[1] * 1000.f};
    float norm = 0.f;
    for (const float q : transform.rotation) norm += q * q;
    if (!std::isfinite(norm) || std::abs(norm - 1.f) > .05f) return false;
    // Streaming can leave it reading as nowhere: at the world's origin, or with no size.
    if (std::abs(transform.position[0]) + std::abs(transform.position[2]) < 1e-3f && !transform.tile[0] && !transform.tile[1]) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(world[i]) || !(transform.scale[i] > .01f && transform.scale[i] < 200.f)) return false;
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
// Where an NPC's place is kept: the transform sync and the physics body (moved together), the turn's columns and
// quaternion, and - for a short move - the scene node the game draws from and the control's own record.
struct Body {
    std::uintptr_t position[2], columns, rotation;
    float tile[2];
    std::uintptr_t drawn, drawnTurn, kept;
    // The scene node reads as this character's: a whole transform (a turn, a sane size) standing where the control
    // says they stand. Only then are its records written by a short move.
    bool sceneAgrees = false;
};

// Whether an object still looks like one of the game's: its first 8 bytes, its class's table, lie in the game's image.
// The allocator takes those bytes over as soon as an object is freed, though the rest of it reads as before - so a
// position check alone would let a write into a freed body through.
bool classTable(std::uintptr_t object) {
    static const std::uintptr_t size = [] {
        const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        return static_cast<std::uintptr_t>(nt->OptionalHeader.SizeOfImage);
    }();
    const auto* a = addresses();
    const auto table = object ? pointer(object) : 0;
    return a && table >= a->base && table < a->base + size;
}

// Which of a body's objects have a class table, learnt from the first body found whole: -1 not known yet.
std::atomic<int> tabled[3]{-1, -1, -1};

bool locateBody(std::uintptr_t actor, Body& body, const char*& why) {
    const auto control = controlOf(actor), components = pointer(actor + 0x68);
    const auto scene = control ? pointer(control + 0x140) : 0;
    std::int16_t tile[2]{};
    float world[3]{};
    why = !control ? "no control" : !scene ? "no scene node" : "no tile or world place";
    if (!scene || !read(scene + 0x9c + 40, tile) || !read(control + 0x168, world)) return false;
    const auto physics = pointer(scene + 0x2d0), sync = pointer(components + 0x1a0);
    why = !physics ? "no physics body" : !sync ? "no transform sync" : "the transform sync is someone else's";
    if (!physics || !sync || pointer(sync + 8) != actor) return false;
    // Not moved since the game loaded them: the control has no place for them yet, and the others have to agree without it.
    const bool unmoved = whereabouts::empty(world);
    why = "their place is not written yet";
    if (unmoved && (listedPlayer(actor) || !readBodyPlace(actor, scene, tile, world))) return false;
    why = "an object is no longer the game's";
    const std::uintptr_t objects[3]{scene, physics, sync};
    for (int i = 0; i < 3; ++i)
        if (tabled[i].load() == 1 && !classTable(objects[i])) {
            static std::atomic<int> told{0};
            if (told.fetch_add(1) < 5) LOG("A character's body was not moved: its %s is no longer the game's (freed or replaced).",
                                           i == 0 ? "scene node" : i == 1 ? "physics body" : "transform sync");
            return false;
        }
    body = {{sync + 0x98 + 28, physics + 0x90}, physics + 0x60, sync + 0x98 + 12, {tile[0] * 1000.f, tile[1] * 1000.f}, scene + 0x9c + 28, scene + 0x9c + 12,
            control + 0x168};
    for (const auto at : body.position) {
        float local[3]{};
        why = at == body.position[0] ? "the transform sync is elsewhere" : "the physics body is elsewhere";
        if (!read(at, local) || !(std::abs(local[0] + body.tile[0] - world[0]) < 1.f) || !(std::abs(local[1] - world[1]) < 1.f) ||
            !(std::abs(local[2] + body.tile[1] - world[2]) < 1.f)) return false;
    }
    {
        struct { float scale[3], rotation[4], position[3]; std::int16_t tile[2]; } node{};
        body.sceneAgrees = read(scene + 0x9c, node);
        float norm = 0.f;
        for (const float q : node.rotation) norm += q * q;
        body.sceneAgrees = body.sceneAgrees && std::isfinite(norm) && std::abs(norm - 1.f) < .05f;
        const float at[3]{node.position[0] + node.tile[0] * 1000.f, node.position[1], node.position[2] + node.tile[1] * 1000.f};
        for (int i = 0; i < 3 && body.sceneAgrees; ++i)
            body.sceneAgrees = node.scale[i] > .01f && node.scale[i] < 20.f && std::isfinite(at[i]) && std::abs(at[i] - world[i]) < 1.f;
    }
    why = "their scene node is elsewhere, and they have not moved yet";
    if (unmoved && !body.sceneAgrees) return false;
    why = nullptr;
    if (tabled[0].load() < 0) {
        for (int i = 0; i < 3; ++i) tabled[i].store(classTable(objects[i]) ? 1 : 0);
        LOG("A character's body: scene node %s, physics body %s, transform sync %s a class table, and each is checked for one before it is moved.",
            tabled[0].load() ? "has" : "has no", tabled[1].load() ? "has" : "has no", tabled[2].load() ? "has" : "has no");
    }
    return true;
}
}

bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw, bool firm) {
#ifndef FAPS_RELEASE
    // Dev builds: [Debug] MoveNpcs=0 moves nobody (Advanced, Developer: AI hold), for bisecting the allocator crash.
    {
        static unsigned long long readAt = 0;
        static bool allowed = true;
        const auto now = GetTickCount64();
        if (!readAt || now - readAt > 1000) {
            readAt = now;
            allowed = config::number(L"Debug", L"MoveNpcs", 1) != 0;
        }
        if (!allowed) {
            static std::atomic<int> told{0};
            if (told.fetch_add(1) < 5) DEV_LOG("[move] actor %llx not moved: NPC moves are off ([Debug] MoveNpcs=0).", static_cast<unsigned long long>(actor));
            return false;
        }
    }
#endif
    const auto* a = addresses();
    Body body{};
    const char* why = "not a character here";
    if (!a || actor == playerActor() || !actorAlive(actor) || !locateBody(actor, body, why) || !std::isfinite(yaw)) {
        static std::atomic<int> told{0};
        if (told.fetch_add(1) < 40) DEV_LOG("[move] actor %llx not moved: %s.", static_cast<unsigned long long>(actor), why ? why : "bad turn");
        return false;
    }
    const float local[3]{position[0] - body.tile[0], position[1], position[2] - body.tile[1]};
    for (const float v : local) if (!std::isfinite(v) || std::abs(v) > 4000.f) return false;
    // Never far: a body written hundreds of metres off, outside what the game has loaded, is left there apart from the
    // rest of the character (scenes never move anyone more than 80 m; this is the last check).
    {
        Placement here;
        if (readPlacement(actor, here)) {
            const float dx = position[0] - here.position[0], dz = position[2] - here.position[2];
            if (!(dx * dx + dz * dz <= 100.f * 100.f)) {
                static std::atomic<int> told{0};
                if (told.fetch_add(1) < 10) LOG("A character was not moved %.0f m: too far.", std::sqrt(dx * dx + dz * dz));
                return false;
            }
        }
    }
    const float c = std::cos(yaw), s = std::sin(yaw);
    const float half[4]{0.f, std::sin(yaw / 2), 0.f, std::cos(yaw / 2)};
    const float first[3]{c, 0.f, -s}, third[4]{s, s, 0.f, c};
    bool moved = mem::write(body.position[0], local, sizeof local) && mem::write(body.position[1], local, sizeof local) &&
                 mem::write(body.columns, first, sizeof first) && mem::write(body.columns + 28, third, sizeof third) &&
                 mem::write(body.rotation, half, sizeof half);
    // A long move is taken as a teleport, and the game brings the rest of the character along in its own time. A short
    // one is not: the game puts the body back where its control and scene node still have them. So for a short move
    // those two are moved as well, and every record of where they stand agrees.
    // The scene node is written only when it reads as theirs: standing where the control says, a whole transform. Taken
    // on trust, a node that was not (another kind of node there, or one the game was rebuilding) had a turn and a place
    // written over whatever it kept there.
    bool firmWrites = firm;
#ifndef FAPS_RELEASE
    // Dev builds: [Debug] FirmMoves=0 writes no short move into the scene node and control (Advanced, Developer), for
    // telling whether those writes bear on the crashes.
    {
        static unsigned long long readAt = 0;
        static bool allowed = true;
        const auto now = GetTickCount64();
        if (!readAt || now - readAt > 1000) {
            readAt = now;
            allowed = config::number(L"Debug", L"FirmMoves", 1) != 0;
        }
        firmWrites = firmWrites && allowed;
    }
#endif
    if (firmWrites && !body.sceneAgrees) {
        firmWrites = false;
        static std::atomic<int> told{0};
        if (told.fetch_add(1) < 10)
            LOG("A character's scene node does not read as theirs; a short move wrote only their body (not the scene node and control).");
    }
    if (moved && firmWrites) {
        const float world[3]{position[0], position[1], position[2]};
        moved = mem::write(body.kept, world, sizeof world) && mem::write(body.drawn, local, sizeof local) && mem::write(body.drawnTurn, half, sizeof half);
    }
    static std::atomic<int> told{0};
    if (told.fetch_add(1) < 60) DEV_LOG("[move] actor %llx moved to %.2f, %.2f, %.2f%s%s.", static_cast<unsigned long long>(actor), position[0], position[1], position[2],
                                    firmWrites ? " (a short move: control and scene node too)" : firm ? " (a short move, body only)" : "", moved ? "" : " - a write failed");
    return moved;
}

bool stepBody(std::uintptr_t actor, float x, float z, float yaw) {
#ifndef FAPS_RELEASE
    if (config::number(L"Debug", L"MoveNpcs", 1) == 0) return false;
#endif
    static std::atomic<int> told{0};
    const auto* a = addresses();
    Body body{};
    const char* why = "not a character here";
    if (!a || actor == playerActor() || !actorAlive(actor) || !locateBody(actor, body, why) || !std::isfinite(yaw) || !std::isfinite(x) ||
        !std::isfinite(z)) {
        if (told.fetch_add(1) < 40) DEV_LOG("[move] actor %llx not stepped: %s.", static_cast<unsigned long long>(actor), why ? why : "bad turn");
        return false;
    }
    const float across[2]{x - body.tile[0], z - body.tile[1]};
    for (const float v : across) if (!std::isfinite(v) || std::abs(v) > 4000.f) return false;
    const float c = std::cos(yaw), s = std::sin(yaw);
    const float half[4]{0.f, std::sin(yaw / 2), 0.f, std::cos(yaw / 2)};
    const float first[3]{c, 0.f, -s}, third[4]{s, s, 0.f, c};
    // Across only: x at +0, z at +8; the height at +4 stays the game's.
    bool moved = true;
    for (const auto at : body.position) moved = moved && mem::write(at, &across[0], sizeof(float)) && mem::write(at + 8, &across[1], sizeof(float));
    moved = moved && mem::write(body.columns, first, sizeof first) && mem::write(body.columns + 28, third, sizeof third) &&
            mem::write(body.rotation, half, sizeof half);
    if (told.fetch_add(1) < 40) {
        float height = 0.f;
        read(body.position[0] + 4, height);
        DEV_LOG("[move] actor %llx stepped to %.2f, %.2f; its height the game's (%.2f)%s.", static_cast<unsigned long long>(actor), x, z, height,
                moved ? "" : " - a write failed");
    }
    return moved;
}

std::vector<Character> nearbyCharacters(float metres) {
    std::vector<Character> found;
    const auto player = playerActor();
    Placement self;
    if (!player || !readWhereabouts(player, self)) return found;
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    if (std::find(actors.begin(), actors.end(), player) == actors.end()) return found;
    Character me;
    me.actor = player;
    me.player = true;
    // Translators: the character the player plays, in the lists of who is near and who has which role.
    me.name = TR_MARK("Player");
    readIdentity(player, me.key, me.id);
    found.push_back(std::move(me));
    for (const auto actor : actors) {
        if (actor == player || !actorAlive(actor)) continue;
        Placement place;
        if (!readWhereabouts(actor, place)) continue;
        float squared = 0.f;
        for (int i = 0; i < 3; ++i) squared += (place.position[i] - self.position[i]) * (place.position[i] - self.position[i]);
        if (!(squared <= metres * metres)) continue;
        Character other;
        other.actor = actor;
        other.distance = std::sqrt(squared);
        if (!readIdentity(actor, other.key, other.id) || !human(other.id) || child(other.id)) continue;
        const auto* named = playableName(other.key);
        other.name = named ? named : readable(other.id);
        found.push_back(std::move(other));
    }
    std::sort(found.begin() + 1, found.end(), [](const Character& a, const Character& b) { return a.distance < b.distance; });
    return found;
}

std::vector<Character> childrenNear(float metres) {
    const auto player = playerActor();
    Placement self, place;
    std::vector<Character> found;
    if (!player || !readWhereabouts(player, self)) return found;
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    for (const auto actor : actors) {
        if (actor == player || !actorAlive(actor) || !readWhereabouts(actor, place)) continue;
        float squared = 0.f;
        for (int i = 0; i < 3; ++i) squared += (place.position[i] - self.position[i]) * (place.position[i] - self.position[i]);
        Character one;
        one.actor = actor;
        one.distance = std::sqrt(squared);
        if (one.distance <= metres && readIdentity(actor, one.key, one.id) && human(one.id) && child(one.id)) found.push_back(std::move(one));
    }
    std::sort(found.begin(), found.end(), [](const Character& a, const Character& b) { return a.distance < b.distance; });
    return found;
}

std::string whyNotNearby(std::uintptr_t actor, float metres) {
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    if (std::find(actors.begin(), actors.end(), actor) == actors.end()) return "not in the game's list of actors";
    if (!actorAlive(actor)) return "no longer alive to the game";
    Placement place, self;
    if (!readWhereabouts(actor, place)) return "their place cannot be read";
    const auto player = playerActor();
    if (player && readWhereabouts(player, self)) {
        float squared = 0.f;
        for (int i = 0; i < 3; ++i) squared += (place.position[i] - self.position[i]) * (place.position[i] - self.position[i]);
        if (!(squared <= metres * metres)) return "farther than " + std::to_string(static_cast<int>(metres)) + " m";
    }
    std::uint32_t key = 0;
    std::string id;
    if (!readIdentity(actor, key, id)) return "who they are cannot be read";
    if (!human(id)) return "not a person";
    if (child(id)) return "a child";
    return {};
}

bool characterId(std::uintptr_t actor, std::string& id) {
    std::uint32_t key = 0;
    id.clear();
    return actor && readIdentity(actor, key, id) && !id.empty();
}
bool humanId(const std::string& id) { return human(id); }
bool childId(const std::string& id) { return child(id); }

std::uintptr_t drawnAs(std::uintptr_t actor) {
    const auto* a = addresses();
    const auto manager = a ? pointer(a->base + a->managerGlobal) : 0;
    const auto managerType = a ? known(a, a->manager, types.manager) : 0;
    if (!actor || !manager || !managerType || pointer(manager) != managerType || pointer(manager + 0x50) != actor) return actor;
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
    if (!owner || pointer(owner + 0x10) != data) return 0;
    // Without RTTI for the scene owner its class is learned here: the first one whose actor is alive, after every
    // back-pointer from the model on held.
    const auto ownerType = known(a, a->owner, types.owner);
    if (ownerType ? pointer(owner) != ownerType : !inImage(a, pointer(owner))) return 0;
    const auto actor = pointer(pointer(owner + 0x28) + 8);
    if (!actor || !actorAlive(actor)) return 0;
    if (!ownerType) learn(a, types.owner, pointer(owner), "scene owner");
    return actor;
}

std::uintptr_t transformSyncOf(std::uintptr_t actor) {
    const auto components = actor ? pointer(actor + 0x68) : 0;
    const auto sync = components ? pointer(components + 0x1a0) : 0;
    // The component knows its actor.
    return sync && pointer(sync + 8) == actor ? sync : 0;
}

std::uintptr_t gimmickOf(std::uintptr_t actor) {
    const auto components = actor ? pointer(actor + 0x68) : 0;
    return components ? pointer(components + 0x30) : 0;
}

std::vector<std::uintptr_t> itemsOf(std::uintptr_t owner) {
    std::vector<std::uintptr_t> found;
    Placement self;
    if (!owner || !readPlacement(owner, self)) return found;
    std::vector<std::uintptr_t> actors;
    copyActors(actors);
    for (const auto actor : actors) {
        std::uint32_t key = 0;
        std::string id;
        if (actor == owner || !readIdentity(actor, key, id) || id.rfind("Object_Gimmick", 0) != 0) continue;
        const auto gimmick = gimmickOf(actor), sync = transformSyncOf(actor);
        struct { float scale[3], turn[4], place[3]; } world{};
        float local[3]{};
        if (!gimmick || !sync || !read(gimmick + 0x94, world) || !read(sync + 0xb4, local)) continue;
        // Carried: its own place is a small offset (against its carrier), not a place in the world. Its gimmick's world
        // place is where it was made - where the world was loaded - so near is all that can be asked of it.
        const bool attached = std::abs(local[0]) < 3.f && std::abs(local[2]) < 3.f && local[1] > -1.f && local[1] < 3.f &&
                              std::abs(local[0]) + std::abs(local[1]) + std::abs(local[2]) > .01f;
        float squared = 0.f;
        for (int i = 0; i < 3; ++i) squared += (world.place[i] - self.position[i]) * (world.place[i] - self.position[i]);
        if (attached && squared < 15.f * 15.f) found.push_back(actor);
    }
    return found;
}

void holdCharacter(std::uintptr_t actor, bool held) {
    if (!actor) return;
    const auto who = held ? characterKey(actor) : 0;
    std::lock_guard lock(holdLock);
    const auto found = holds.find(actor);
    if (held && (found == holds.end() || (who && found->second.who != who))) holds[actor] = {true, false, 0, who};
    else if (found != holds.end()) found->second.wanted = held;
}

void holdAgain(std::uintptr_t actor) {
    std::lock_guard lock(holdLock);
    const auto found = holds.find(actor);
    if (found != holds.end() && found->second.wanted) found->second.sent = false;
}

void releaseHolds() {
    std::lock_guard lock(holdLock);
    for (auto& [actor, hold] : holds) hold.wanted = false;
}

// Dev builds: which AI events hold an NPC, beside the wait the Interact menu sends ([Debug] HoldWith in Settings.ini:
// wait, focus, dialog, attract, sequencer, navpause, talktree or all), and whether the hold is sent again now and then
// ([Debug] HoldRenewMs, 0 for never). For finding what keeps a camp NPC's job from moving them under a pose.
struct HoldEvent { std::size_t start, end; bool idsAtZero; };
// The two settings, read again at most once a second (they change from the Advanced panel while a scene plays).
std::wstring holdWith = L"wait";
int holdRenewMs = 0;
// [Debug] HoldNpcs=0: no AI hold is sent (NPCs' own AI runs under the pose), for telling whether the hold event bears
// on a crash. A let-go is sent only for a hold that was.
bool holdNpcs = true;
std::set<std::uintptr_t> holdsNotSent;
void readHoldSettings() {
    static unsigned long long readAt = 0;
    const auto now = GetTickCount64();
    if (readAt && now - readAt < 1000) return;
    readAt = now;
    holdWith = config::text(L"Debug", L"HoldWith", L"wait");
    holdRenewMs = config::number(L"Debug", L"HoldRenewMs", 0);
    holdNpcs = config::number(L"Debug", L"HoldNpcs", 1) != 0;
}
std::vector<HoldEvent> extraHoldEvents() {
    const auto& with = holdWith;
    std::vector<HoldEvent> extra;
    const auto use = [&](const wchar_t* name, std::size_t start, std::size_t end, bool atZero) {
        if (with == name || with == L"all") extra.push_back({start, end, atZero});
    };
    use(L"focus", 0, 1, false);
    use(L"dialog", 2, 3, false);
    use(L"attract", 4, 5, false);
    use(L"sequencer", 6, 7, true);
    use(L"navpause", 8, 9, false);
    use(L"talktree", 10, 11, false);
    return extra;
}

void tickHolds() {
    const auto* a = addresses();
    if (!a) return;
    static bool listed = false;
    if (!listed && a->buildAiEvent) {
        listed = true;
        std::string found;
        for (std::size_t k = 0; k < Addresses::aiEventCount; ++k) {
            char item[160];
            if (!a->aiEvents[k]) std::snprintf(item, sizeof item, " %s (not found);", Addresses::aiEventNames[k]);
            else {
                const auto* w = reinterpret_cast<const std::uint32_t*>(a->base + a->aiEvents[k]);
                std::snprintf(item, sizeof item, " %s %08x %08x %08x;", Addresses::aiEventNames[k], w[0], w[1], w[2]);
            }
            found += item;
        }
        DEV_LOG("[hold] AI events:%s", found.c_str());
    }
    const auto now = GetTickCount64();
    readHoldSettings();
    const int renew = holdRenewMs;
    struct Change { std::uintptr_t actor; bool held; std::uint32_t who; };
    std::vector<Change> due;
    {
        std::lock_guard lock(holdLock);
        for (auto it = holds.begin(); it != holds.end();) {
            const bool again = it->second.wanted && it->second.sent && renew > 0 && now - it->second.sentAt >= static_cast<unsigned long long>(renew);
            if (it->second.wanted != it->second.sent || again) {
                due.push_back({it->first, it->second.wanted, it->second.who});
                it->second.sentAt = now;
            }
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
    for (const auto& [actor, held, who] : due) {
        if (!player || actor == player || std::find(actors.begin(), actors.end(), actor) == actors.end() || !actorAlive(actor)) continue;
        if (who && characterKey(actor) != who) continue;  // another character there now, who was never held
        if (held && !holdNpcs) {
            if (holdsNotSent.size() < 4096) holdsNotSent.insert(actor);
            static std::atomic<int> told{0};
            if (told.fetch_add(1) < 5) DEV_LOG("[hold] actor %llx not held: holds are off ([Debug] HoldNpcs=0).", static_cast<unsigned long long>(actor));
            continue;
        }
        if (!held && holdsNotSent.erase(actor)) continue;
        static EventTrace trace;
        trace.handler = 0;
        Fault fault;
        bool ok = sendEvent(actor, player, held ? a->waitStart : a->waitEnd, *a, &trace, fault);
        reportFault(holdRoute, fault);
        const auto extra = extraHoldEvents();
        std::string also;
        for (const auto& e : extra) {
            const auto record = a->aiEvents[held ? e.start : e.end];
            Fault extraFault;
            const bool sent = record && sendEvent(actor, player, record, *a, nullptr, extraFault, e.idsAtZero);
            reportFault(holdRoute, extraFault);
            also += std::string(" ") + Addresses::aiEventNames[held ? e.start : e.end] + (sent ? "" : " (not sent)");
        }
        static std::unordered_map<std::uintptr_t, int> told;
        if (told[actor]++ < 3)
            LOG("%s a character%s%s%s.", held ? "Held" : "Let go of", ok ? "" : ", but their AI did not take it", also.empty() ? "" : ", also", also.c_str());
        static int traced = 0;
        if (ok && trace.handler && traced < 6) {
            ++traced;
            // How far the game wrote, and what each 8 bytes of that is: a pointer back into the result or onto this
            // thread's stack would mean the game keeps hold of it.
            std::size_t extent = 0;
            for (std::size_t i = 0; i < sizeof trace.result; ++i) if (trace.result[i] != 0xcd) extent = i + 1;
            const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
            const auto low = reinterpret_cast<std::uintptr_t>(tib->StackLimit), high = reinterpret_cast<std::uintptr_t>(tib->StackBase);
            std::string words;
            for (std::size_t at = 0; at < extent && at < 0x80; at += 8) {
                std::uint64_t v = 0;
                std::memcpy(&v, trace.result + at, 8);
                const char* kind = v == 0xcdcdcdcdcdcdcdcdull ? "untouched" : !v ? "zero"
                    : v >= trace.resultAt && v < trace.resultAt + sizeof trace.result ? "INTO THE RESULT"
                    : v >= low && v < high ? "ONTO THIS STACK" : v >= a->base && v < a->base + 0x10000000 ? "game image" : "other";
                char item[96];
                std::snprintf(item, sizeof item, " +%02zx=%016llx(%s)", at, static_cast<unsigned long long>(v), kind);
                words += item;
            }
            DEV_LOG("[aievent] %s: handler game+%llx wrote %zu bytes of the result:%s", held ? "hold" : "let go",
                static_cast<unsigned long long>(trace.handler), extent, words.c_str());
        }
    }
}

bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    const auto* a = addresses();
    if (!a || !a->partSet || part.empty() || part.size() > 60 || !actorAlive(actor)) return false;
    const auto control = controlOf(actor);
    const auto renderer = control ? pointer(control + 0x130) : 0;
    std::uint32_t key = 0;
    if (!renderer || !lookUpName(*a, part.c_str(), &key)) return false;
    return switchPart(*a, renderer, key, visible, was);
}

std::uint32_t partKey(const std::string& part) {
    const auto* a = addresses();
    std::uint32_t key = 0;
    if (!a || !a->intern || part.empty() || part.size() > 60 || !lookUpName(*a, part.c_str(), &key)) return 0;
    return key;
}

bool ownPartChange() { return switching; }

std::string partTrouble(std::uintptr_t actor, const std::string& part, bool visible) {
    const auto* a = addresses();
    if (!a || !a->partSet) return "the game's part switch was not found";
    if (routeBroken[partRoute].load() || routeBroken[nameRoute].load()) return "the game faulted in its part switch earlier this session (see FAPS.log)";
    if (part.empty() || part.size() > 60) return "no part name";
    if (!actorAlive(actor)) return actor == playerActor() ? "the player is not a character here" : "the character is gone";
    const auto control = controlOf(actor);
    const auto renderer = control ? pointer(control + 0x130) : 0;
    if (!renderer) return "the character has no look to change";
    std::uint32_t key = 0;
    if (!lookUpName(*a, part.c_str(), &key)) return "the game does not know that part's name";
    bool before = false;
    if (!switchPart(*a, renderer, key, visible, &before)) return actor == playerActor() ? "the game refused the change on the player" : "the game refused the change";
    return "it went through when tried again";
}

}
