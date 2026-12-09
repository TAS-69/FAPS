#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "wardrobe.h"

#include "addresses.h"
#include "mem.h"
#include "routes.h"
#include "world.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

// The renderer's parts were read from the game's own part lookup (the call partGet makes): a list sorted by name key,
// each with its visibility layers. Names come back from the game's table of interned names, indexed by key.
namespace faps::wardrobe {
namespace {
using mem::pointer;
using mem::read;

bool startsWith(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }
bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

std::uintptr_t rendererOf(std::uintptr_t actor) {
    if (!actorAlive(actor)) return 0;
    const auto components = pointer(actor + 0x68);
    const auto control = components ? pointer(components + 0x40) : 0;
    return control ? pointer(control + 0x130) : 0;
}

std::string nameOf(std::uint32_t key) {
    const auto* a = addresses();
    if (!a || !a->internTable || !key || key >= 0x2ffff) return {};
    const auto table = pointer(a->base + a->internTable);
    const auto names = table ? pointer(table + 0x58) : 0;
    std::uint64_t capacity = 0;
    if (!names || !read(names - 8, capacity) || capacity != 0x2ffff) return {};
    const auto text = pointer(names + std::uintptr_t(key) * 16);
    char buffer[96]{};
    if (!text || !mem::copy(buffer, text, sizeof buffer - 1)) return {};
    std::string name(buffer, strnlen(buffer, sizeof buffer - 1));
    for (const char c : name) if (c <= 0x20 || c >= 0x7f) return {};
    return name;
}

// What the game's own visibility check makes of a part's layers: the highest layer decides.
bool shown(std::uint32_t layers, std::uint8_t off) {
    if (off) return false;
    unsigned long top = 0;
    if (!_BitScanReverse(&top, layers) || top < 16) return false;
    return (layers & (1u << (top - 16))) != 0;
}

std::uintptr_t holderOf(std::uintptr_t actor) {
    const auto renderer = rendererOf(actor);
    const auto inner = renderer ? pointer(pointer(renderer) + 8) : 0;
    return inner ? pointer(inner + 0xb0) : 0;
}

struct Held {
    bool wanted = false, was = false;
    // The game showed or hid it again by itself (a weapon it puts back on the back): from then on it is checked every
    // frame, not every quarter second, so it never shows for long enough to be seen.
    bool contested = false;
    // Where the game keeps it (the character's part holder and the part's key), for the guard below.
    std::uintptr_t holder = 0;
    std::uint32_t key = 0;
    bool turnedBack = false;  // the guard has held back one of the game's own changes to it
};
std::mutex lock;
std::map<std::pair<std::uintptr_t, std::string>, Held> holds;
ULONGLONG nextCheck = 0;

// The guard. The game shows and hides a character's parts through one switch, given the part holder and a list of
// part keys; it shows a holstered shield or bow again by itself now and then. While a scene holds parts, every direct
// call to that switch comes through here first, and a change that goes against a held part is left out (the rest of
// the list goes through), so a hidden bow is never drawn for even a frame. F.A.P.S's own switching passes untouched.
// Without the switch's calls (another game version) the quarter-second and per-frame checks in tick() still put
// things back.
struct KeyList {
    const std::uint32_t* keys;
    std::uint32_t count, rest;
};
using Switch = void (*)(void* holder, const KeyList* keys, std::uint8_t visible, std::uint8_t how, std::uint64_t, std::uint64_t, std::uint8_t);

struct Pin {
    std::uintptr_t holder;
    std::uint32_t key;
    bool wanted;
};
std::shared_mutex pinLock;
std::vector<Pin> pins;  // pinLock
std::atomic<bool> anyPins{false};
std::array<void*, Addresses::maxSwitchSites> nextSwitch{};
enum class Guard { untried, on, off };
std::atomic<Guard> guarding{Guard::untried};

// Changes the guard held back, for tick() to name in the log once per part.
std::mutex turnedLock;
std::vector<std::pair<std::uintptr_t, std::uint32_t>> turned;  // turnedLock

void noteTurned(std::uintptr_t holder, std::uint32_t key) {
    std::lock_guard noting(turnedLock);
    if (turned.size() < 64 && std::find(turned.begin(), turned.end(), std::make_pair(holder, key)) == turned.end()) turned.emplace_back(holder, key);
}

// How many of the list's keys are left once those that go against a held part are taken out, in `kept`; -1 when none
// were.
int leaveOut(std::uintptr_t holder, const KeyList& list, bool visible, std::uint32_t* kept, std::uint32_t room) {
    if (!list.keys || !list.count || list.count > room) return -1;
    std::shared_lock reading(pinLock);
    int left = 0;
    bool against = false;
    for (std::uint32_t i = 0; i < list.count; ++i) {
        const auto key = list.keys[i];
        const auto pin = std::find_if(pins.begin(), pins.end(), [&](const Pin& p) { return p.holder == holder && p.key == key; });
        if (pin != pins.end() && pin->wanted != visible) {
            against = true;
            noteTurned(holder, key);
        } else {
            kept[left++] = key;
        }
    }
    return against ? left : -1;
}

void switchParts(std::size_t site, void* holder, const KeyList* list, std::uint8_t visible, std::uint8_t how, std::uint64_t fifth, std::uint64_t sixth,
                 std::uint8_t seventh) {
    const auto next = reinterpret_cast<Switch>(nextSwitch[site]);
    if (holder && list && anyPins.load(std::memory_order_acquire) && !ownPartChange()) {
        std::uint32_t kept[64];
        const KeyList asked = *list;
        const int left = leaveOut(reinterpret_cast<std::uintptr_t>(holder), asked, visible != 0, kept, 64);
        if (left == 0) return;
        if (left > 0) {
            KeyList fewer = asked;
            fewer.keys = kept;
            fewer.count = static_cast<std::uint32_t>(left);
            next(holder, &fewer, visible, how, fifth, sixth, seventh);
            return;
        }
    }
    next(holder, list, visible, how, fifth, sixth, seventh);
}

// One entry per call site: each has its own next step (another mod may route some of them before this one).
template <std::size_t Site>
void switchAt(void* holder, const KeyList* list, std::uint8_t visible, std::uint8_t how, std::uint64_t fifth, std::uint64_t sixth, std::uint8_t seventh) {
    switchParts(Site, holder, list, visible, how, fifth, sixth, seventh);
}
template <std::size_t... Site>
std::array<void*, sizeof...(Site)> entries(std::index_sequence<Site...>) {
    return {reinterpret_cast<void*>(&switchAt<Site>)...};
}
const std::array<void*, Addresses::maxSwitchSites> switchEntries = entries(std::make_index_sequence<Addresses::maxSwitchSites>{});

// Game thread, at the first hold. Routes every call to the switch, or says why not and leaves it to tick().
void startGuard() {
    if (guarding.load() != Guard::untried) return;
    static ULONGLONG next = 0;
    const auto now = GetTickCount64();
    if (now < next) return;
    next = now + 2000;
    const auto* a = addresses();
    if (!a) return;
    if (!a->partSwitch || !a->partSwitchSiteCount || a->partSwitchSiteCount > Addresses::maxSwitchSites) {
        guarding.store(Guard::off);
        LOG("Held parts: this game version's part switch was not found, so a part the game shows again is put back within a frame "
            "instead of being held back.");
        return;
    }
    Route routes[Addresses::maxSwitchSites];
    for (std::uint32_t i = 0; i < a->partSwitchSiteCount; ++i)
        routes[i] = {a->base + a->partSwitchSites[i], switchEntries[i], &nextSwitch[i]};
    std::string detail;
    bool again = false;
    if (installRoutes(routes, a->partSwitchSiteCount, detail, again)) {
        unsigned chained = 0;
        for (std::uint32_t i = 0; i < a->partSwitchSiteCount; ++i)
            if (reinterpret_cast<std::uintptr_t>(nextSwitch[i]) != a->base + a->partSwitch) ++chained;
        guarding.store(Guard::on);
        LOG("Held parts: the game's %u calls to its part switch are routed%s; it cannot show or hide a held part again by itself.",
            a->partSwitchSiteCount, chained ? " (some after another mod's)" : "");
        return;
    }
    if (!again) guarding.store(Guard::off);
    LOG_ERR("Held parts: the game's part switch could not be routed (%s); held parts are put back within a frame instead.", detail.c_str());
}

// With `lock` held: the pins the guard checks, from the holds.
void publishPins() {
    std::vector<Pin> fresh;
    for (const auto& [where, held] : holds)
        if (held.holder && held.key) fresh.push_back({held.holder, held.key, held.wanted});
    std::unique_lock write(pinLock);
    pins.swap(fresh);
    anyPins.store(!pins.empty(), std::memory_order_release);
}
}

const char* groupName(Group group) {
    switch (group) {
    case Group::body: return "Body";
    case Group::outfit: return "Outfit";
    case Group::underwear: return "Underwear";
    case Group::gear: return "Weapons and gear";
    default: return "Other";
    }
}

Group groupOf(const std::string& raw) {
    std::string name = raw;
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const auto* body : {"head", "nude", "hair", "beard", "tooth", "teeth", "tongue", "eye", "brow", "lash", "face", "body", "skin", "mouth"})
        if (startsWith(name, body) && !startsWith(name, "headwear")) return Group::body;
    if (startsWith(name, "underwear") || startsWith(name, "bra") || startsWith(name, "panties")) return Group::underwear;
    for (const auto* gear : {"weapon", "shield", "bow", "quiver", "arw", "arrow", "lantern", "abyss", "sword", "dagger", "spear", "axe", "fan",
                             "gun", "staff", "hyperspace", "wagon", "torch", "tool", "pickaxe", "rod"})
        if (has(name, gear)) return Group::gear;
    for (const auto* outfit : {"cloak", "helm", "necklace", "shoulder", "hand", "glove", "upperbody", "lowerbody", "foot", "boot", "shoe", "ring",
                               "bag", "belt", "earring", "glass", "mask", "cape", "hood", "armor", "armour", "coat", "skirt", "pants", "acc"})
        if (has(name, outfit)) return Group::outfit;
    return Group::other;
}

std::vector<Part> parts(std::uintptr_t actor) {
    std::vector<Part> result;
    const auto renderer = rendererOf(actor);
    const auto inner = renderer ? pointer(pointer(renderer) + 8) : 0;
    const auto holder = inner ? pointer(inner + 0xb0) : 0;
    std::uint32_t count = 0;
    const auto entries = holder ? pointer(holder + 0x58) : 0;
    if (!entries || !read(holder + 0x60, count) || !count || count > 512) return result;
    struct Row { std::uint32_t key, pad; std::uintptr_t entry; };
    std::vector<Row> rows(count);
    if (!mem::copy(rows.data(), entries, rows.size() * sizeof(Row))) return result;
    for (const auto& row : rows) {
        std::uint32_t layers = 0;
        std::uint8_t off = 0;
        if (!row.entry || !read(row.entry + 0x70, layers) || !read(row.entry + 0x92, off)) continue;
        Part part;
        part.key = row.key;
        part.name = nameOf(row.key);
        if (part.name.empty()) continue;
        part.visible = shown(layers, off);
        part.group = groupOf(part.name);
        result.push_back(std::move(part));
    }
    return result;
}

bool hold(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    bool before = false;
    if (!showPart(actor, part, visible, &before)) return false;
    startGuard();
    const auto holder = holderOf(actor);
    const auto key = partKey(part);
    std::lock_guard guard(lock);
    auto [it, fresh] = holds.try_emplace({actor, part});
    if (fresh) it->second.was = before;
    it->second.wanted = visible;
    it->second.holder = holder;
    it->second.key = key;
    if (was) *was = it->second.was;
    publishPins();
    return true;
}

void release(std::uintptr_t actor, const std::string& part) {
    Held held;
    {
        std::lock_guard guard(lock);
        const auto found = holds.find({actor, part});
        if (found == holds.end()) return;
        held = found->second;
        holds.erase(found);
        publishPins();
    }
    if (actorAlive(actor)) showPart(actor, part, held.was);
}

void forget(std::uintptr_t actor, const std::string& part) {
    std::lock_guard guard(lock);
    if (holds.erase({actor, part})) publishPins();
}

void releaseAll() {
    std::map<std::pair<std::uintptr_t, std::string>, Held> all;
    {
        std::lock_guard guard(lock);
        all.swap(holds);
        publishPins();
    }
    for (const auto& [where, held] : all)
        if (actorAlive(where.first)) showPart(where.first, where.second, held.was);
}

void tick() {
    const auto now = GetTickCount64();
    const bool everything = now >= nextCheck;
    if (everything) nextCheck = now + 250;
    std::vector<std::pair<std::pair<std::uintptr_t, std::string>, bool>> wanted;
    std::vector<std::pair<std::uintptr_t, std::uint32_t>> turnedBack;
    if (anyPins.load()) startGuard();
    {
        std::lock_guard taking(turnedLock);
        turnedBack.swap(turned);
    }
    {
        std::lock_guard guard(lock);
        bool moved = false;
        for (auto it = holds.begin(); it != holds.end();) {
            if (!actorAlive(it->first.first)) {
                it = holds.erase(it);
                moved = true;
                continue;
            }
            auto& held = it->second;
            // A character can be given a new look (and part holder) while held.
            if (everything) {
                const auto holder = holderOf(it->first.first);
                if (holder != held.holder) {
                    held.holder = holder;
                    moved = true;
                }
            }
            for (const auto& [holder, key] : turnedBack)
                if (holder == held.holder && key == held.key && !held.turnedBack) {
                    held.turnedBack = true;
                    LOG("The game went to %s %s by itself; it stays as the scene wants it.", held.wanted ? "hide" : "show", it->first.second.c_str());
                }
            if (everything || held.contested) wanted.emplace_back(it->first, held.wanted);
            ++it;
        }
        if (moved) publishPins();
    }
    for (const auto& [where, visible] : wanted) {
        bool current = visible;
        // Only when the game changed it: setting a part rebuilds the character's look.
        if (showPart(where.first, where.second, visible, &current) && current != visible) {
            bool first = false;
            {
                std::lock_guard guard(lock);
                if (const auto found = holds.find(where); found != holds.end()) {
                    first = !found->second.contested;
                    found->second.contested = true;
                }
            }
            if (first) LOG("The game showed or hid %s again; it is kept as the scene wants it, checked every frame from now on.", where.second.c_str());
        }
    }
}

}
