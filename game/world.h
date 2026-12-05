#pragma once

#include "../core/rig.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The characters in the world: who is near, where they stand, and keeping them there.
namespace faps {

struct Character {
    std::uintptr_t actor = 0;
    std::uint32_t key = 0;
    std::string name;     // readable
    std::string id;       // the game's own name
    float distance = 0.f;
    bool player = false;
};

struct Placement {
    Vec3 position{};          // world metres, y up
    Vec3 scale{1, 1, 1};
    Quat rotation{0, 0, 0, 1};
};

// The game's key for the character an actor is, or zero.
std::uint32_t characterKey(std::uintptr_t actor);
// The player of a loaded world, or zero: the character the player controls, who need not be the one the game lists.
std::uintptr_t playerActor();
// "Kliff", "Damiane" or "Oongka" for the playable characters' keys, else null.
const char* playableName(std::uint32_t key);
// The player first, then characters within `metres`, nearest first. Walks the game's list; call it about once a second.
std::vector<Character> nearbyCharacters(float metres);
// True while the actor is loaded and still the character it was.
bool actorAlive(std::uintptr_t actor);
bool readPlacement(std::uintptr_t actor, Placement& placement);
// Game thread. Stands an NPC somewhere, facing `yaw` radians. Never the player. False when it cannot be done safely.
bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw);
// The turn about the vertical a rotation faces, radians.
float facingOf(const Quat& rotation);
// The character a drawn model belongs to, or zero.
std::uintptr_t actorOfModel(std::uintptr_t model);
// The character a body drawn as `actor` belongs to: after a switch to Damiane or Oongka, while the game's listed player
// (Kliff) stands nowhere, the played character's body can be drawn as his, and is theirs.
std::uintptr_t drawnAs(std::uintptr_t actor);

// Any thread. Holds an NPC where they stand through their own AI, as the game's talk menu does, and lets them go.
void holdCharacter(std::uintptr_t actor, bool held);
void releaseHolds();
// Game thread: sends what is due.
void tickHolds();

// Game thread. Shows or hides one of the character's outfit parts by the game's own part name. `was` receives how it
// was shown before. False when the part or the feature is not there.
bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr);

}
