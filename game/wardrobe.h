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

// Game thread. Shows or hides a part and keeps it so until released; `was` is what it was before the first hold. The game
// shows and hides some parts along with another (a coat's sleeves with the coat): `was` is what such a part was before
// that, and letting go, in whatever order, leaves every part as it was before any was held.
bool hold(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr);
// Game thread. Lets go of one part, or of every part of a character, and puts each back to what the game last asked for
// it: what it was before the hold, unless the game went to show or hide it meanwhile.
void release(std::uintptr_t actor, const std::string& part);
void releaseAll();
// What release() would put a held part back to now. False for a part not held.
bool goesBackTo(std::uintptr_t actor, const std::string& part, bool& visible);
// Game thread. That a held part goes back to this after all, until the game next asks something of it: for one held anew
// whose first hold was lost with its character, and which was hidden then by F.A.P.S's doing, not the game's.
void givesBack(std::uintptr_t actor, const std::string& part, bool visible);
// Game thread. Lets go of a part, held or not, and shows it: the game has it again. `was` is whether it showed before.
bool show(std::uintptr_t actor, const std::string& part, bool* was = nullptr);
// Game thread, every frame: puts back what the game showed or hid again by itself. A character the game loses for a
// moment keeps their holds, and what was let go of meanwhile is put back once they are there again.
void tick();
void setClockForTests(unsigned long long (*clock)());

}
