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
// Game thread. The loaded actor who is that character, or zero.
std::uintptr_t actorWithKey(std::uint32_t key);
// The player of a loaded world, or zero: the character the player controls, who need not be the one the game lists.
std::uintptr_t playerActor();
// "Kliff", "Damiane" or "Oongka" for the playable characters' keys, else null.
const char* playableName(std::uint32_t key);
// The player first, then characters within `metres`, nearest first. Walks the game's list; call it about once a second.
std::vector<Character> nearbyCharacters(float metres);
// The children that near, nearest first, whom nothing else here ever lists (people: an animal's young are none). For tests
// in the game (the Developer block).
std::vector<Character> childrenNear(float metres);
// Why a character is not in nearbyCharacters(metres), for the log; empty when they would be.
std::string whyNotNearby(std::uintptr_t actor, float metres);
// True while the actor is loaded and still the character it was.
bool actorAlive(std::uintptr_t actor);
// The game's id for a character ("NHW_Adult_..."), as the cast lists read it. False when it cannot be read.
bool characterId(std::uintptr_t actor, std::string& id);
// By that id: a person (not an animal, monster, horse or gimmick), and a child (core/children.h).
bool humanId(const std::string& id);
bool childId(const std::string& id);
bool readPlacement(std::uintptr_t actor, Placement& placement);
// Where the game draws a character: their scene node alone. Just after a character is moved the game can take seconds
// to bring the rest of them along (an NPC away from the player is updated now and then), and readPlacement waits for
// both to agree; a pose has to go where the body is drawn meanwhile.
bool readDrawnPlacement(std::uintptr_t actor, Placement& placement);
// Game thread. Stands an NPC somewhere, facing `yaw` radians. Never the player. False when it cannot be done safely.
// `firm` is for a short move (a few metres): the game takes a long one as a teleport and catches up, but puts a short
// one back unless every record of the character's place is moved with it.
bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw, bool firm = false);
// Game thread. A walking NPC's step: across to x, z (the world's), facing `yaw`, in their transform sync and physics
// body only. The height is never written: it stays the game's, which keeps them on the ground, stairs and slopes, as
// Kliffhanger's walker does. False when it cannot be done safely.
bool stepBody(std::uintptr_t actor, float x, float z, float yaw);
// The turn about the vertical a rotation faces, radians.
float facingOf(const Quat& rotation);
// The character a drawn model belongs to, or zero.
std::uintptr_t actorOfModel(std::uintptr_t model);
// The character a body drawn as `actor` belongs to: after a switch to Damiane or Oongka, while the game's listed player
// (Kliff) stands nowhere, the played character's body can be drawn as his, and is theirs.
std::uintptr_t drawnAs(std::uintptr_t actor);

// The game's objects ("gimmicks": pots, beehives, a carried sword or quiver) are actors too. Items carried near a
// character: gimmicks whose own place is a small offset against a carrier, made within 15 m of where the character
// stands. Whose they are is not known yet (docs/world-objects-research.md).
std::vector<std::uintptr_t> itemsOf(std::uintptr_t owner);
// An actor's transform sync component, or zero: + 0x98 scale, turn, place (tile-relative, or against its owner).
std::uintptr_t transformSyncOf(std::uintptr_t actor);
// A gimmick actor's gimmick component, or zero: + 0x94 scale, turn, place in world metres; + 0x18 its scene object.
std::uintptr_t gimmickOf(std::uintptr_t actor);

// Any thread. Holds an NPC where they stand through their own AI, as the game's talk menu does, and lets them go.
void holdCharacter(std::uintptr_t actor, bool held);
// The same once more, for one held already whose own AI took no notice of it.
void holdAgain(std::uintptr_t actor);
void releaseHolds();
// Game thread: sends what is due.
void tickHolds();

// Game thread. Shows or hides one of the character's outfit parts by the game's own part name. `was` receives how it
// was shown before. False when the part or the feature is not there.
bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr);
// The game's key for a part's name; 0 when it has none.
std::uint32_t partKey(const std::string& part);
// True on a thread while F.A.P.S itself is switching a part, so its own changes pass where the game's are held back.
bool ownPartChange();
// Why showPart fails for this character and part, for the log: the first step that does.
std::string partTrouble(std::uintptr_t actor, const std::string& part, bool visible);

}
