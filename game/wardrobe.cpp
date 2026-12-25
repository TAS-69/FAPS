#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "wardrobe.h"

#include "addresses.h"
#include "mem.h"
#include "routes.h"
#include "world.h"
#include "../overlay/core/log.h"
#include "../core/lang.h"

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
    // What the game last asked for this part itself: what it was before it was held, until the game goes to show or
    // hide it meanwhile, held back or not. Letting go goes back to this, not to what was before: a weapon sheathed or
    // a lantern put away while a scene had it hidden is not drawn again by the scene ending.
    bool asked = false;
    // The game showed or hid it again by itself (a weapon it puts back on the back): from then on it is checked every
    // frame, not every quarter second, so it never shows for long enough to be seen.
    bool contested = false;
    // Where the game keeps it (the character's part holder and the part's key), for the guard below.
    std::uintptr_t holder = 0;
    std::uint32_t key = 0;
    bool turnedBack = false;  // the guard has held back one of the game's own changes to it
    bool named = false;       // and tick() has said so in the log
    std::uint32_t who = 0;    // the game's key for the character, should another take their place in its memory
    bool owed = false;        // let go of while the game had lost them: put back once they are there again
};
std::mutex lock;
std::map<std::pair<std::uintptr_t, std::string>, Held> holds;
// Parts of one garment. The game shows and hides some parts along with another, in the same call: a coat's sleeves
// (Upperbody_Acc) and skirt (Lowerbody) with the coat (Upperbody). What such a part was before one held took it along is
// kept for as long as that one is held, so that the sleeves of a hidden coat are not taken for sleeves nobody wears: hidden
// after it, in the same frame, they were put back hidden, and the character had no arms.
struct Link {
    bool was = false, now = false;  // before, and as the held part left it
    std::string cause;              // the held part
};
std::map<std::pair<std::uintptr_t, std::string>, Link> links;  // lock
using Look = std::map<std::string, bool>;  // parts of one character, shown or hidden
// Who of them the game has lost, and since when. It can lose someone for a moment as it streams, and the scene lets them
// go only after three seconds (stage.cpp): their holds are kept a little longer than that, for the scene to let go of.
std::map<std::uintptr_t, ULONGLONG> lost;
constexpr ULONGLONG lostFor = 4000;
ULONGLONG nextCheck = 0;
unsigned long long (*testClock)() = nullptr;
ULONGLONG time() { return testClock ? testClock() : GetTickCount64(); }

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

// What the game asked for the held parts since this was last looked at (hear, below), the last ask of each: so that
// letting go goes back to it, and so that tick() names in the log, once per part, what the guard held back. Never more
// than there are held parts.
struct Ask {
    std::uintptr_t holder;
    std::uint32_t key;
    bool visible, heldBack;
};
std::mutex askLock;
std::vector<Ask> asks;  // askLock

void noteAsk(std::uintptr_t holder, std::uint32_t key, bool visible, bool heldBack) {
    std::lock_guard noting(askLock);
    const auto found = std::find_if(asks.begin(), asks.end(), [&](const Ask& a) { return a.holder == holder && a.key == key; });
    if (found == asks.end()) return asks.push_back({holder, key, visible, heldBack});
    found->visible = visible;
    found->heldBack = found->heldBack || heldBack;
}

// How many of the list's keys are left once those that go against a held part are taken out, in `kept`; -1 when none
// were.
int leaveOut(std::uintptr_t holder, const KeyList& list, bool visible, std::uint32_t* kept, std::uint32_t room) {
    if (!list.keys || !list.count) return -1;
    std::shared_lock reading(pinLock);
    if (list.count > room) {
        // Too long to thin out: it goes through whole, and tick() puts back what it changed. What it asks still counts.
        if (list.count <= 4096)
            for (const auto& pin : pins)
                if (pin.holder == holder && std::find(list.keys, list.keys + list.count, pin.key) != list.keys + list.count) noteAsk(holder, pin.key, visible, false);
        return -1;
    }
    int left = 0;
    bool against = false;
    for (std::uint32_t i = 0; i < list.count; ++i) {
        const auto key = list.keys[i];
        const auto pin = std::find_if(pins.begin(), pins.end(), [&](const Pin& p) { return p.holder == holder && p.key == key; });
        const bool goesAgainst = pin != pins.end() && pin->wanted != visible;
        if (pin != pins.end()) noteAsk(holder, key, visible, goesAgainst);
        if (goesAgainst) against = true;
        else kept[left++] = key;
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

// With `lock` held: what the game asked for the held parts since last time, kept with each. Heard before anything is let
// go of, so the ask of this very frame counts.
void hear() {
    std::vector<Ask> heard;
    {
        std::lock_guard taking(askLock);
        heard.swap(asks);
    }
    if (heard.empty()) return;
    for (auto& [where, held] : holds)
        for (const auto& ask : heard) {
            if (ask.holder != held.holder || ask.key != held.key) continue;
            held.asked = ask.visible;
            held.turnedBack = held.turnedBack || ask.heldBack;
        }
}

// With `lock` held: how a part, as it is `now`, came to be so because of another that is still held. Null when it did not,
// or has been changed since.
Link* linkOf(std::uintptr_t actor, const std::string& part, bool now) {
    const auto found = links.find({actor, part});
    return found != links.end() && found->second.now == now && holds.count({actor, found->second.cause}) ? &found->second : nullptr;
}
// With `lock` held: the character's held parts, as they are held.
void addHeld(std::uintptr_t actor, Look& look) {
    for (auto it = holds.lower_bound({actor, {}}); it != holds.end() && it->first.first == actor; ++it)
        if (!it->second.owed) look[it->first.second] = it->second.wanted;
}
// With `lock` held: what a part let go of had taken along goes back to what it was, unless it was changed since.
void takeBack(std::uintptr_t actor, const std::string& cause, Look& look) {
    for (auto it = links.lower_bound({actor, {}}); it != links.end() && it->first.first == actor;) {
        if (it->second.cause != cause) {
            ++it;
            continue;
        }
        if (const auto is = look.find(it->first.second); is == look.end() || is->second == it->second.now) look[it->first.second] = it->second.was;
        it = links.erase(it);
    }
}
// Game thread, without `lock`. Puts right what a switch of F.A.P.S's own took along. Setting one can take another along
// again, so it is looked at anew, a few times at most.
void settle(std::uintptr_t actor, const Look& wanted) {
    if (wanted.empty()) return;
    for (int pass = 0; pass < 3; ++pass) {
        bool changed = false;
        for (const auto& part : parts(actor)) {
            const auto found = wanted.find(part.name);
            if (found == wanted.end() || found->second == part.visible) continue;
            changed = showPart(actor, part.name, found->second) || changed;
        }
        if (!changed) return;
    }
}

// With `lock` held: the pins the guard checks, from the holds.
void publishPins() {
    std::vector<Pin> fresh;
    for (const auto& [where, held] : holds)
        if (held.holder && held.key && !held.owed && !lost.count(where.first)) fresh.push_back({held.holder, held.key, held.wanted});
    std::unique_lock write(pinLock);
    pins.swap(fresh);
    anyPins.store(!pins.empty(), std::memory_order_release);
}
}

const char* groupName(Group group) {
    switch (group) {
    // Translators: a heading over the parts a character is drawn with: head, hair, skin.
    case Group::body: return TR_MARK("Body");
    // Translators: a heading over the parts a character is drawn with: clothes and armour.
    case Group::outfit: return TR_MARK("Outfit");
    // Translators: a heading over the parts a character is drawn with.
    case Group::underwear: return TR_MARK("Underwear");
    // Translators: a heading over the parts a character is drawn with: swords, bags, lanterns.
    case Group::gear: return TR_MARK("Weapons and gear");
    // Translators: a heading over the parts a character is drawn with: those of no other heading.
    default: return TR_MARK("Other");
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
    const auto old = parts(actor);
    bool before = false;
    if (!showPart(actor, part, visible, &before)) return false;
    startGuard();
    const auto holder = holderOf(actor);
    const auto key = partKey(part);
    const auto now = before != visible ? parts(actor) : std::vector<Part>{};
    Look wanted;
    {
        std::lock_guard guard(lock);
        hear();
        // Taken along by another that is held, it was before what it was before that one.
        if (const auto* link = linkOf(actor, part, before)) before = link->was;
        auto [it, fresh] = holds.try_emplace({actor, part});
        if (fresh) it->second.was = it->second.asked = before;
        if (!it->second.who) it->second.who = characterKey(actor);
        it->second.owed = false;
        it->second.wanted = visible;
        it->second.holder = holder;
        it->second.key = key;
        if (was) *was = it->second.was;
        // What it took along. What is held itself stays as it is held.
        bool against = false;
        for (const auto& other : now) {
            if (other.name == part) continue;
            const auto same = std::find_if(old.begin(), old.end(), [&](const Part& p) { return p.key == other.key; });
            if (same == old.end() || same->visible == other.visible) continue;
            const std::pair<std::uintptr_t, std::string> who{actor, other.name};
            if (const auto held = holds.find(who); held != holds.end() && !held->second.owed) {
                against = against || held->second.wanted != other.visible;
                continue;
            }
            const auto* link = linkOf(actor, other.name, same->visible);
            const bool first = link ? link->was : same->visible;
            if (first == other.visible) links.erase(who);
            else links[who] = {first, other.visible, part};
        }
        publishPins();
        if (against) addHeld(actor, wanted);
    }
    settle(actor, wanted);
    return true;
}

// Game thread. Lets go of a part and sets it: to what the game last asked for it, or shown (`show`, the Outfit panel). What
// it took along goes back with it, and what is held besides, or was not taken along, stays as it is.
bool letGo(std::uintptr_t actor, const std::string& part, const bool* show, bool* was) {
    Look wanted;
    for (const auto& other : parts(actor)) wanted[other.name] = other.visible;
    bool visible = show && *show;
    {
        std::lock_guard guard(lock);
        hear();
        const auto found = holds.find({actor, part});
        if (found != holds.end()) {
            if (!show) visible = found->second.asked;
            holds.erase(found);
        }
        if (const auto link = links.find({actor, part}); link != links.end()) {
            // The part that took it along is held still: it goes with that one, and back with it.
            if (!show && holds.count({actor, link->second.cause})) {
                link->second.was = visible;
                visible = link->second.now;
            } else links.erase(link);
        }
        takeBack(actor, part, wanted);
        addHeld(actor, wanted);
        wanted[part] = visible;
        publishPins();
    }
    bool before = false;
    const bool done = showPart(actor, part, visible, &before);
    if (was) *was = before;
    settle(actor, wanted);
    return done;
}

void release(std::uintptr_t actor, const std::string& part) {
    {
        std::lock_guard guard(lock);
        hear();
        const auto found = holds.find({actor, part});
        if (found == holds.end()) return;
        if (!actorAlive(actor)) {
            // Lost for the moment, or for good: tick() finds out which.
            found->second.owed = true;
            publishPins();
            return;
        }
    }
    letGo(actor, part, nullptr, nullptr);
}

bool show(std::uintptr_t actor, const std::string& part, bool* was) {
    const bool shown = true;
    return letGo(actor, part, &shown, was);
}

bool goesBackTo(std::uintptr_t actor, const std::string& part, bool& visible) {
    std::lock_guard guard(lock);
    hear();
    const auto found = holds.find({actor, part});
    if (found == holds.end() || found->second.owed) return false;
    visible = found->second.asked;
    return true;
}

void givesBack(std::uintptr_t actor, const std::string& part, bool visible) {
    std::lock_guard guard(lock);
    hear();
    const auto found = holds.find({actor, part});
    if (found != holds.end()) found->second.asked = visible;
}

void releaseAll() {
    std::map<std::pair<std::uintptr_t, std::string>, Held> all;
    std::map<std::pair<std::uintptr_t, std::string>, Link> along;
    {
        std::lock_guard guard(lock);
        hear();
        all.swap(holds);
        along.swap(links);
        publishPins();
    }
    std::map<std::uintptr_t, Look> each;
    for (const auto& [where, held] : all) each[where.first];
    for (auto& [actor, wanted] : each) {
        if (!actorAlive(actor)) continue;
        for (const auto& part : parts(actor)) wanted[part.name] = part.visible;
        for (auto it = along.lower_bound({actor, {}}); it != along.end() && it->first.first == actor; ++it)
            if (const auto is = wanted.find(it->first.second); is == wanted.end() || is->second == it->second.now) wanted[it->first.second] = it->second.was;
        for (auto it = all.lower_bound({actor, {}}); it != all.end() && it->first.first == actor; ++it) wanted[it->first.second] = it->second.asked;
        for (auto it = all.lower_bound({actor, {}}); it != all.end() && it->first.first == actor; ++it) showPart(actor, it->first.second, it->second.asked);
        settle(actor, wanted);
    }
}

void setClockForTests(unsigned long long (*clock)()) { testClock = clock; }

void tick() {
    const auto now = time();
    const bool everything = now >= nextCheck;
    if (everything) nextCheck = now + 250;
    struct Wanted {
        std::pair<std::uintptr_t, std::string> where;
        bool visible;
        bool kept = false;  // not that the game changed it again: they are back from a moment away, or have it let go of
    };
    std::vector<Wanted> wanted;
    std::map<std::uintptr_t, Look> returned;
    if (anyPins.load()) startGuard();
    {
        std::lock_guard guard(lock);
        hear();
        bool moved = false, there = false, back = false;
        std::uintptr_t looked = 0;
        for (auto it = holds.begin(); it != holds.end();) {
            const auto actor = it->first.first;
            auto& held = it->second;
            // Each character once: whether they are there, and were not a moment ago.
            if (actor != looked) {
                looked = actor;
                there = actorAlive(actor);
                back = there && lost.erase(actor) != 0;
                if (back || (!there && lost.try_emplace(actor, now).second)) moved = true;
            }
            if (!there) {
                if (now - lost[actor] > lostFor) it = holds.erase(it);
                else ++it;
                continue;
            }
            if (back) {
                const auto who = characterKey(actor);
                // Somebody else, where they were.
                if (who && held.who && who != held.who) {
                    it = holds.erase(it);
                    continue;
                }
                held.holder = holderOf(actor);
                if (!held.owed) wanted.push_back({it->first, held.wanted, true});
            }
            if (held.owed) {
                wanted.push_back({it->first, held.asked, true});
                returned[actor][it->first.second] = held.asked;
                it = holds.erase(it);
                moved = true;
                continue;
            }
            if (held.turnedBack && !held.named) {
                held.named = true;
                LOG("The game went to %s %s by itself; it stays as the scene wants it.", held.wanted ? "hide" : "show", it->first.second.c_str());
            }
            // A character can be given a new look (and part holder) while held.
            if (everything) {
                const auto holder = holderOf(it->first.first);
                if (holder != held.holder) {
                    held.holder = holder;
                    moved = true;
                }
            }
            if (!back && (everything || held.contested)) wanted.push_back({it->first, held.wanted});
            ++it;
        }
        for (auto it = lost.begin(); it != lost.end();) {
            const auto held = holds.lower_bound({it->first, {}});
            it = held != holds.end() && held->first.first == it->first ? std::next(it) : lost.erase(it);
        }
        for (auto& [actor, look] : returned) {
            const auto own = look;
            for (const auto& [part, as] : own) takeBack(actor, part, look);
            for (const auto& [part, as] : own) look[part] = as;
            addHeld(actor, look);
        }
        if (everything)
            for (auto it = links.begin(); it != links.end();) it = holds.count({it->first.first, it->second.cause}) ? std::next(it) : links.erase(it);
        if (moved) publishPins();
    }
    for (const auto& [where, visible, kept] : wanted) {
        bool current = visible;
        // Only when the game changed it: setting a part rebuilds the character's look.
        if (showPart(where.first, where.second, visible, &current) && current != visible) {
            bool first = false;
            Look held;
            {
                std::lock_guard guard(lock);
                if (const auto found = holds.find(where); found != holds.end()) {
                    first = !kept && !found->second.contested;
                    found->second.contested = found->second.contested || !kept;
                    found->second.asked = current;
                }
                addHeld(where.first, held);
            }
            settle(where.first, held);  // what that took along, before it is taken for the game's doing
            if (first) LOG("The game showed or hid %s again; it is kept as the scene wants it, checked every frame from now on.", where.second.c_str());
        }
    }
    for (const auto& [actor, look] : returned) settle(actor, look);
}

}
