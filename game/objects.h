#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The game's objects a character carries - a sheathed sword, a quiver, a shield - are actors of their own ("gimmicks").
// Each hangs from a scene node, whose world transform the game works out every frame from the bone it hangs on - and
// swings - and draws the item with. Here that work is routed through F.A.P.S, so an item can be pinned: drawn exactly
// where F.A.P.S says, every frame. (docs/world-objects-research.md)
namespace faps::objects {

// A transform in the world, as the game keeps it: scale, turn (x y z w), place in metres within its 1 km tile, tile.
struct World {
    float scale[3]{1.f, 1.f, 1.f};
    float turn[4]{0.f, 0.f, 0.f, 1.f};
    float place[3]{};
    std::int16_t tile[2]{};
};

// As soon as the game's addresses are known (render thread): routes the game's work. Dev builds only for now.
void prepare();
bool ready();
// Pins an item by its transform sync component (world.h transformSyncOf): drawn with this world transform, whatever
// the game works out for it, from its next update on. Any thread.
bool pin(std::uintptr_t sync, const World& world);
// Pins an item where the game puts it, lifted by `metres` (a developer check).
bool lift(std::uintptr_t sync, float metres);
// Pins an item at a place in the world (metres, its tile folded in) turned so: drawn exactly there, each of its nodes
// keeping its own scale.
bool pinAt(std::uintptr_t sync, const double place[3], const float turn[4]);

// An item the game updates: its transform sync, and where the game itself draws it this frame (place in world metres,
// the tile folded in; turn x y z w).
struct Seen {
    std::uintptr_t sync = 0;
    double place[3]{};
    float turn[4]{0.f, 0.f, 0.f, 1.f};
};
// Items drawn within `metres` of a place in the world, nearest first. Any thread.
std::vector<Seen> itemsNear(const double place[3], float metres);
void unpin(std::uintptr_t sync);
void unpinAll();
// The scene node an item hangs from, as the game's next update of it says: zero after half a second without one.
std::uintptr_t nodeOf(std::uintptr_t sync);
// Where the game last put the item, before any pin: false until its node has been seen.
bool lastWorld(std::uintptr_t sync, World& world);

// Developer checks (dev builds): logs the next few updates of an item - what the game was given, what it kept - and
// lifts items off where they hang for 10 seconds.
void logUpdates(std::uintptr_t sync, int count);
void liftForAWhile(const std::vector<std::uintptr_t>& syncs, float metres);
std::string status();

}
