#pragma once

#include <string>

// The game's own HUD - minimap, quest trackers, prompts, markers - hidden while the free camera has the view, the way
// the game's barber screen hides it. The game's one call to its HUD pass is routed (chained after any other mod's route
// there, such as Kliffhanger's for dialogue), the first time the HUD is to be hidden; the pass itself is left as it is.
// Follows Kliffhanger's HUD hiding (native_interaction.cpp, by TAS-69).
namespace faps::hud {

// Every frame: whether the HUD is hidden from this frame on. The first `true` installs the route (tried again once a
// second, five times at most, when the game is busy); `false` draws the HUD as the game does from the next frame.
void hide(bool hidden);
// Whether the HUD is hidden now.
bool hidden();
// One line for Settings: whether hiding works here, and why not.
std::string status();

}
