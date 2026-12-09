#pragma once

#include <cstdint>
#include <string>
#include <vector>

// FAPS's own item hider: every part a character wears or carries, by the game's names, shown or hidden; and parts held
// the way a scene wants them while it plays, because the game shows some again by itself (drawing a weapon, a helm).
namespace faps::wardrobe {

enum class Group { body, outfit, underwear, gear, other };
const char* groupName(Group group);
Group groupOf(const std::string& part);

struct Part {
    std::string name;
    std::uint32_t key = 0;
    bool visible = false;
    Group group = Group::other;
};
// The character's parts now, from the game. Empty when they cannot be read. Any thread; reads only.
std::vector<Part> parts(std::uintptr_t actor);

// Game thread. Shows or hides a part and keeps it so until released; `was` is what it was before the first hold.
bool hold(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr);
// Game thread. Lets go of one part, or of every part of a character, putting back what was there.
void release(std::uintptr_t actor, const std::string& part);
void releaseAll();
// Game thread. Stops keeping a part as it was held, leaving it as it is now: the game has it again.
void forget(std::uintptr_t actor, const std::string& part);
// Game thread, every frame: puts back what the game showed or hid again by itself.
void tick();

}
