#pragma once

#include "stage.h"
#include "../sdk/include/faps.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// What other mods are told about the scene, and whether one of them shows the trigger button instead of FAPS.
namespace faps::triggers {

// Any thread.
bool listen(FapsListener callback, void* user);
bool forget(FapsListener callback, void* user);
// Listeners that choose their events (a mask of 1u << event) and are told each one's detail.
bool listenEvents(FapsEventListener callback, void* user, std::uint32_t mask);
bool forgetEvents(FapsEventListener callback, void* user);
void showPrompt(const std::string& owner, bool shown);
bool promptHidden();
void describe(const stage::Status& status, FapsState& state);

// Game thread, after the scene moved on, with nothing held: what changed, and what else happened.
// `happened`: the scene playing's events since the last frame; `ended`: those of a scene stopped since, told before it
// is heard to close.
void update(const stage::Status& now, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& happened = {},
            const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ended = {});

}
