#pragma once

#include "../core/cast.h"
#include "../game/world.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// The Play window's cast: who may take each part and why somebody may not, and the casts a player keeps by name. The rules
// are core/cast.h's; here they are asked of the people the game says are near (Studio::nearby, from nearbyCharacters,
// which stays the only place anybody comes from) and shown. Never a child: the game's own check (stage::castable) says who
// is grown. Somebody it says no to is neither cast nor listed, and somebody it has no answer for yet - the game has not
// drawn them - is listed greyed and not cast, by themselves or by hand, until it has said yes.
namespace faps::ui {

// Everyone in Studio::nearby, one for one and in its order, as the rules ask about them. `offered`: who may be cast without
// being chosen.
std::vector<cast::Person> castPeople(const std::function<bool(const Character&)>& offered);
// The same as last looked at, for what is drawn each frame; and a number that changes when what is known of them does.
// `ask`: have the game asked who is grown among those who may be cast though no pack is chosen, for a filter on who is near.
const std::vector<cast::Person>& castPeople(bool ask);
std::uint64_t castPeopleStamp();

// Whether the game has left this actor behind undrawn while it draws the same character as another.
bool leftBehind(const Character& person);
// `now` is `before` again, as another actor of the game's: they keep the number they are told apart by.
void sameCharacter(std::uintptr_t before, std::uintptr_t now);
// Fills the open parts of the draft's cast, in place of fillParts (core/pack.h), keeping each part's rule: `seats` per part
// an index into `people` or -1, `fixed` those chosen by hand or playing. Somebody chosen by hand who may not have the part
// is let go of, and the player told why. With no rules it casts exactly as fillParts does.
void castFill(std::vector<int>& seats, std::vector<bool>& fixed, const std::vector<cast::Person>& people);
// Whether somebody near is who a part is for, whom Studio::castKey has only by the game's number `key` (the part follows them
// to a new actor, or waits for them): by the game's name for them too, where that is known. An update or another mod can
// give a number to somebody else, and a part kept for one person must not go to a stranger. Nor to anybody the game has not
// said is grown.
bool castFollows(std::size_t role, std::uint32_t key, const Character& person);
// A part taken out of the pack, in the Studio: the parts after it keep who they have, whoever chose them.
void castWithout(std::size_t role);
// Asked as a play begins (Studio::play, with where it is to play from). False while a part is kept open for somebody who is
// being measured just now: the play is put off, and castFrame starts it a frame or two later, when they have the part. With
// the windows closed the scene key is the first time anybody near is looked at.
bool castReady(double from);
// Each frame, whichever window is open, or none (libraryFrame calls it).
void castFrame();

// A part's row in the Play window: its name and the list to choose from (the Outfit and Body buttons follow it there).
void castPart(std::size_t role);
// Under it, only when there is something to say: who may take the part, and why it is open.
void castNote(std::size_t role);
// Under the Play button, so that they never push it down: the casts kept by name, and who may take each part.
void castTools();

}
