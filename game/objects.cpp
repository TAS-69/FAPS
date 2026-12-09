#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>

#include "objects.h"

#include "addresses.h"
#include "outsiders.h"
#include "config.h"
#include "mem.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace faps::objects {
namespace {

static_assert(sizeof(World) == 44, "the game's transform record");

// The game's work (addresses.h): an item's transform sync updated from the scene node it hangs from (given that node's
// world transform), a scene node's world transform worked out, and that transform handed to the node's cached copy.
using Update = void* (*)(std::uintptr_t, std::uintptr_t, void*, void*);
using NodeWorld = void* (*)(std::uintptr_t, World*);
using NodeCache = void (*)(std::uintptr_t, World*, unsigned char);
Update originalUpdate = nullptr;
NodeWorld originalWorld = nullptr;
NodeCache cache = nullptr;
std::atomic<bool> routed{false};
bool tried = false;
std::string failure;

// Pinned items: read on the game's threads without a lock, each transform behind a version count (odd while written).
// An item is known by its transform sync; the node it hangs from is learnt from the game's own update of it.
constexpr int maxPins = 32;
struct Pin {
    std::atomic<std::uintptr_t> sync{0}, node{0}, visual{0};  // the node it hangs from, and that node's parent: what is drawn
    std::atomic<unsigned> version{0};
    World world;
    double place[3]{};  // pinAt: where, in world metres
    bool absolute = false;
    float lift = 0.f;  // a developer check: where the game puts it, this much higher
    bool lifted = false;
    World seen;        // the game's own, before the pin: written once, by the first thread to see it
    std::atomic<bool> seeing{false}, haveSeen{false};
};
Pin pins[maxPins];
std::atomic<int> pinned{0};
std::mutex writers;

// Every item the game updates: its node and visual node, and the game's own world transform for it this frame.
constexpr int maxItems = 1024;
struct Item {
    std::atomic<std::uintptr_t> sync{0}, node{0}, visual{0};
    std::atomic<unsigned> version{0};
    World world;
    std::atomic<ULONGLONG> seen{0};
};
Item items[maxItems];

template<class T, class F> bool readPin(T& p, F&& read) {
    for (int tries = 0; tries < 16; ++tries) {
        const unsigned before = p.version.load(std::memory_order_acquire);
        if (before & 1u) continue;
        read(p);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (p.version.load(std::memory_order_relaxed) == before) return true;
    }
    return false;
}

template<class T, class F> void writePin(T& p, F&& write) {
    p.version.fetch_add(1, std::memory_order_acq_rel);
    write(p);
    p.version.fetch_add(1, std::memory_order_release);
}

// Developer checks.
std::atomic<std::uintptr_t> logSync{0};
std::atomic<int> logLeft{0};
std::atomic<std::uintptr_t> nodeWanted{0}, nodeFound{0};  // nodeOf: the item asked about, and the node seen with it

void describe(char* out, std::size_t size, const World& t) {
    std::snprintf(out, size, "scale (%.3f %.3f %.3f) turn (%.4f %.4f %.4f %.4f) place (%.3f %.3f %.3f) tile (%d %d)", t.scale[0], t.scale[1],
                  t.scale[2], t.turn[0], t.turn[1], t.turn[2], t.turn[3], t.place[0], t.place[1], t.place[2], t.tile[0], t.tile[1]);
}

// A scene node's parent, as the game finds it when caching a node's world transform (game+2a8bc20): the record at
// + 0x80 leads to the parent's base + 0x28, unless that is detached (+ 0x15 there). Zero when there is none.
std::uintptr_t parentOf(std::uintptr_t node) {
    const auto link = node ? mem::pointer(node + 0x80) : 0;
    const auto inner = link ? mem::pointer(link + 8) : 0;
    std::uint8_t detached = 1;
    if (!inner || !mem::read(inner + 0x15, detached) || detached) return 0;
    return inner - 0x28;
}

// The registry's entry for an item, made if need be (an entry not updated for 10 s is taken over). Null when full.
Item* enter(std::uintptr_t sync) {
    const auto now = GetTickCount64();
    const std::size_t start = (sync >> 4) % maxItems;
    Item* stale = nullptr;
    for (std::size_t k = 0; k < 32; ++k) {
        Item& i = items[(start + k) % maxItems];
        const auto at = i.sync.load(std::memory_order_acquire);
        if (at == sync) return &i;
        if (!at) {
            std::uintptr_t none = 0;
            if (i.sync.compare_exchange_strong(none, sync)) {
                i.node.store(0);
                i.visual.store(0);
                return &i;
            }
            if (none == sync) return &i;
            continue;
        }
        if (!stale && now - i.seen.load(std::memory_order_relaxed) > 10000) stale = &i;
    }
    if (stale) {
        stale->sync.store(sync, std::memory_order_release);
        stale->node.store(0);
        stale->visual.store(0);
    }
    return stale;
}

// The node an item is drawn with: the parent of the node it hangs from, when that parent is where the item is (its world
// as the game last kept it, node + 0x100 -> + 0x5c: within 10 cm). Otherwise none - a character's own root, say.
std::uintptr_t visualOf(std::uintptr_t node, const World& item) {
    const auto parent = parentOf(node);
    const auto kept = parent ? mem::pointer(parent + 0x100) : 0;
    World w{};
    if (!kept || !mem::copy(&w, kept + 0x5c, sizeof w) || w.tile[0] != item.tile[0] || w.tile[1] != item.tile[1]) return 0;
    float apart = 0.f;
    for (int i = 0; i < 3; ++i) apart = (std::max)(apart, std::abs(w.place[i] - item.place[i]));
    return apart < .1f ? parent : 0;
}

// The game updates an item from the node it hangs from: the node is noted for a pinned item.
void* update(std::uintptr_t sync, std::uintptr_t node, void* transform, void* extra) {
    const bool logging = logLeft.load(std::memory_order_relaxed) > 0 && logSync.load(std::memory_order_relaxed) == sync;
    World given{};
    if (logging) mem::copy(&given, reinterpret_cast<std::uintptr_t>(transform), sizeof given);
    if (nodeWanted.load(std::memory_order_relaxed) == sync) nodeFound.store(node);
    if (Item* item = enter(sync)) {
        World at{};
        if (mem::copy(&at, reinterpret_cast<std::uintptr_t>(transform), sizeof at)) writePin(*item, [&](Item& i) { i.world = at; });
        if (item->node.load(std::memory_order_relaxed) != node) {
            item->visual.store(visualOf(node, at), std::memory_order_release);
            item->node.store(node, std::memory_order_release);
        }
        item->seen.store(GetTickCount64(), std::memory_order_relaxed);
        if (pinned.load(std::memory_order_relaxed))
            for (auto& p : pins)
                if (p.sync.load(std::memory_order_acquire) == sync) {
                    if (p.node.load(std::memory_order_relaxed) != node) {
                        p.visual.store(item->visual.load(std::memory_order_relaxed), std::memory_order_release);
                        p.node.store(node, std::memory_order_release);
                    }
                    break;
                }
    }
    auto* result = originalUpdate(sync, node, transform, extra);
    if (logging && logLeft.fetch_sub(1) > 0) {
        World kept{};
        mem::copy(&kept, sync + 0x98, sizeof kept);
        char a[200], b[200];
        describe(a, sizeof a, given);
        describe(b, sizeof b, kept);
        DEV_LOG("[objects] update of %llx from node %llx on thread %lu: given %s; kept %s", static_cast<unsigned long long>(sync),
            static_cast<unsigned long long>(node), GetCurrentThreadId(), a, b);
    }
    return result;
}

// The game works out a node's world transform: a pinned item's node gets F.A.P.S's instead, and its cached copy with it.
thread_local bool placing = false;  // handing a pinned transform on: the game asking again on this thread gets its own

void* world(std::uintptr_t node, World* out) {
    auto* result = originalWorld(node, out);
    if (!pinned.load(std::memory_order_relaxed) || !out || placing) return result;
    for (auto& p : pins) {
        if ((p.node.load(std::memory_order_acquire) != node && p.visual.load(std::memory_order_acquire) != node) || !p.sync.load(std::memory_order_relaxed)) continue;
        World want{};
        bool lifted = false, absolute = false;
        float lift = 0.f;
        double place[3]{};
        if (!readPin(p, [&](Pin& q) {
                want = q.world;
                lifted = q.lifted;
                lift = q.lift;
                absolute = q.absolute;
                for (int i = 0; i < 3; ++i) place[i] = q.place[i];
            }))
            break;
        if (absolute) {
            // Where F.A.P.S says, within the node's own tile, at the node's own scale.
            for (int i = 0; i < 3; ++i) want.scale[i] = out->scale[i];
            want.tile[0] = out->tile[0];
            want.tile[1] = out->tile[1];
            want.place[0] = static_cast<float>(place[0] - out->tile[0] * 1000.0);
            want.place[1] = static_cast<float>(place[1]);
            want.place[2] = static_cast<float>(place[2] - out->tile[1] * 1000.0);
        }
        const bool first = !p.haveSeen.load(std::memory_order_acquire) && !p.seeing.exchange(true);
        if (first) {
            p.seen = *out;
            p.haveSeen.store(true, std::memory_order_release);
        }
        if (lifted) {
            want = *out;
            want.place[1] += lift;
        }
        if (first) {
            char a[200], b[200];
            describe(a, sizeof a, *out);
            describe(b, sizeof b, want);
            DEV_LOG("[objects] pin in use at node %llx on thread %lu: the game had %s; now %s", static_cast<unsigned long long>(node), GetCurrentThreadId(), a, b);
        }
        *out = want;
        placing = true;
        cache(node, out, 1);
        placing = false;
        break;
    }
    return result;
}

bool hook(std::uintptr_t rva, void* detour, void** original, const char* what) {
    const auto* a = addresses();
    auto* target = reinterpret_cast<void*>(a->base + rva);
    const auto made = MH_CreateHook(target, detour, original);
    const auto on = made == MH_OK ? MH_EnableHook(target) : MH_UNKNOWN;
    if (made == MH_OK && on == MH_OK) {
        outsiders::watchHook(what, target, detour);
        return true;
    }
    if (made == MH_OK) MH_RemoveHook(target);
    char text[120];
    std::snprintf(text, sizeof text, "%s could not be routed (%d, %d)", what, int(made), int(on));
    failure = text;
    LOG_ERR("Carried items: %s.", failure.c_str());
    return false;
}

Pin* find(std::uintptr_t sync) {
    for (auto& p : pins)
        if (p.sync.load() == sync) return &p;
    return nullptr;
}

bool place(std::uintptr_t sync, const World* world, float lift, const double* absolute = nullptr, const float* turn = nullptr) {
    if (!sync || !routed.load()) return false;
    std::lock_guard guard(writers);
    Pin* p = find(sync);
    const bool fresh = !p;
    if (fresh)
        for (auto& q : pins)
            if (!q.sync.load()) {
                p = &q;
                break;
            }
    if (!p) return false;
    writePin(*p, [&](Pin& q) {
        if (world) q.world = *world;
        q.lifted = !world && !absolute;
        q.lift = lift;
        q.absolute = absolute;
        if (absolute) {
            for (int i = 0; i < 3; ++i) q.place[i] = absolute[i];
            for (int i = 0; i < 4; ++i) q.world.turn[i] = turn[i];
        }
    });
    if (fresh) {
        const Item* known = nullptr;
        for (const auto& i : items)
            if (i.sync.load(std::memory_order_acquire) == sync) known = &i;
        p->node.store(known ? known->node.load() : 0);
        p->visual.store(known ? known->visual.load() : 0);
        p->haveSeen.store(false);
        p->seeing.store(false);
        p->sync.store(sync, std::memory_order_release);
        pinned.fetch_add(1);
    }
    return true;
}

}

void prepare() {
    if (tried) return;
#ifdef FAPS_RELEASE
    tried = true;
    return;
#else
    const auto* a = addresses();
    if (!a || !a->ready) return;
    tried = true;
    // [Debug] ObjectRoutes=0 (read at start): the item and scene node updates are left unrouted, for telling whether
    // the routes bear on a crash. Carried objects then keep the game's own physics.
    if (config::number(L"Debug", L"ObjectRoutes", 1) == 0) {
        failure = "the item and scene node routes are off ([Debug] ObjectRoutes=0)";
        LOG("Carried items: %s.", failure.c_str());
        return;
    }
    if (!a->itemTransform || !a->nodeWorld || !a->nodeWorldCache) {
        failure = "this game version's item and scene node updates were not found";
        LOG("Carried items: %s.", failure.c_str());
        return;
    }
    cache = reinterpret_cast<NodeCache>(a->base + a->nodeWorldCache);
    if (!hook(a->itemTransform, reinterpret_cast<void*>(&update), reinterpret_cast<void**>(&originalUpdate), "the item update")) return;
    if (!hook(a->nodeWorld, reinterpret_cast<void*>(&world), reinterpret_cast<void**>(&originalWorld), "the scene node update")) return;
    routed.store(true);
    LOG("Carried items: the game's item and scene node updates are routed (game+%llx, game+%llx).", static_cast<unsigned long long>(a->itemTransform),
        static_cast<unsigned long long>(a->nodeWorld));
#endif
}

bool ready() { return routed.load(); }

bool pin(std::uintptr_t sync, const World& world) { return place(sync, &world, 0.f); }
bool lift(std::uintptr_t sync, float metres) { return place(sync, nullptr, metres); }

bool pinAt(std::uintptr_t sync, const double place[3], const float turn[4]) {
    return objects::place(sync, nullptr, 0.f, place, turn);
}

std::vector<Seen> itemsNear(const double place[3], float metres) {
    std::vector<std::pair<double, Seen>> found;
    const auto now = GetTickCount64();
    for (auto& i : items) {
        const auto sync = i.sync.load(std::memory_order_acquire);
        if (!sync || now - i.seen.load(std::memory_order_relaxed) > 1000) continue;
        World w{};
        if (!readPin(i, [&](Item& q) { w = q.world; })) continue;
        Seen s;
        s.sync = sync;
        s.place[0] = w.place[0] + w.tile[0] * 1000.0;
        s.place[1] = w.place[1];
        s.place[2] = w.place[2] + w.tile[1] * 1000.0;
        for (int k = 0; k < 4; ++k) s.turn[k] = w.turn[k];
        double d = 0.0;
        for (int k = 0; k < 3; ++k) d += (s.place[k] - place[k]) * (s.place[k] - place[k]);
        if (d <= double(metres) * metres) found.push_back({d, s});
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Seen> out;
    for (const auto& [d, s] : found) out.push_back(s);
    return out;
}

void unpin(std::uintptr_t sync) {
    std::lock_guard guard(writers);
    if (Pin* p = sync ? find(sync) : nullptr) {
        p->sync.store(0, std::memory_order_release);
        p->node.store(0);
        p->visual.store(0);
        pinned.fetch_sub(1);
    }
}

void unpinAll() {
    std::lock_guard guard(writers);
    for (auto& p : pins)
        if (p.sync.exchange(0)) {
            p.node.store(0);
            p.visual.store(0);
            pinned.fetch_sub(1);
        }
}

bool lastWorld(std::uintptr_t sync, World& world) {
    Pin* p = find(sync);
    if (!p || !p->haveSeen.load(std::memory_order_acquire)) return false;
    world = p->seen;
    return true;
}

std::uintptr_t nodeOf(std::uintptr_t sync) {
    if (!sync || !routed.load()) return 0;
    nodeFound.store(0);
    nodeWanted.store(sync);
    for (int i = 0; i < 50 && !nodeFound.load(); ++i) Sleep(10);
    nodeWanted.store(0);
    return nodeFound.load();
}

void logUpdates(std::uintptr_t sync, int count) {
    logSync.store(sync);
    logLeft.store(count);
}

void liftForAWhile(const std::vector<std::uintptr_t>& syncs, float metres) {
    std::vector<std::uintptr_t> lifted;
    for (const auto sync : syncs)
        if (lift(sync, metres)) lifted.push_back(sync);
    DEV_LOG("[objects] %zu item(s) pinned %.2f m above where the game puts them, for 10 s.", lifted.size(), metres);
    if (lifted.empty()) return;
    try {
        std::thread([lifted] {
            Sleep(10000);
            for (const auto sync : lifted) unpin(sync);
            DEV_LOG("[objects] %zu item(s) let go.", lifted.size());
        }).detach();
    } catch (...) {
        for (const auto sync : lifted) unpin(sync);
    }
}

std::string status() {
    if (routed.load()) {
        char text[120];
        std::snprintf(text, sizeof text, "Item and scene node updates routed; %d item(s) pinned.", pinned.load());
        return text;
    }
    return failure.empty() ? "Item updates not routed yet." : "Item updates not routed: " + failure + ".";
}

}
