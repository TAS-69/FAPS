#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "wardrobe.h"

#include "addresses.h"
#include "mem.h"
#include "world.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <mutex>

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

struct Held {
    bool wanted = false, was = false;
};
std::mutex lock;
std::map<std::pair<std::uintptr_t, std::string>, Held> holds;
ULONGLONG nextCheck = 0;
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
    std::lock_guard guard(lock);
    auto [it, fresh] = holds.try_emplace({actor, part});
    if (fresh) it->second.was = before;
    it->second.wanted = visible;
    if (was) *was = it->second.was;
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
    }
    if (actorAlive(actor)) showPart(actor, part, held.was);
}

void releaseAll() {
    std::map<std::pair<std::uintptr_t, std::string>, Held> all;
    {
        std::lock_guard guard(lock);
        all.swap(holds);
    }
    for (const auto& [where, held] : all)
        if (actorAlive(where.first)) showPart(where.first, where.second, held.was);
}

void tick() {
    const auto now = GetTickCount64();
    if (now < nextCheck) return;
    nextCheck = now + 250;
    std::vector<std::pair<std::pair<std::uintptr_t, std::string>, bool>> wanted;
    {
        std::lock_guard guard(lock);
        for (auto it = holds.begin(); it != holds.end();) {
            if (!actorAlive(it->first.first)) {
                it = holds.erase(it);
                continue;
            }
            wanted.emplace_back(it->first, it->second.wanted);
            ++it;
        }
    }
    for (const auto& [where, visible] : wanted) {
        bool current = visible;
        // Only when the game changed it: setting a part rebuilds the character's look.
        if (showPart(where.first, where.second, visible, &current) && current != visible)
            LOG("The game showed or hid %s again; it is kept as the scene wants it.", where.second.c_str());
    }
}

}
