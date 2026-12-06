#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Developer diagnostics, dev builds only: which of the game's own code writes the transforms of the objects a character
// carries. A few addresses in the player's items are watched for writes with the processor's debug registers, on every
// game thread, for a few seconds; the instructions that wrote them, and the calls they were made from, go to FAPS.log
// as [watch] lines, as offsets into the game. See docs/world-objects-research.md.
namespace faps::watch {

// Starts a watch in the background, unless one is running. Any thread.
void start();
// The same on the hip item's drawn copies: what the scene node it hangs from leads to (needs objects routed).
void startDrawn();
// The same on up to four addresses given by hand (aligned down to 4 bytes).
void startAt(const std::vector<std::uintptr_t>& addresses);
// What the last watch did, for the Settings window.
std::string status();
// The transform sync of the item carried nearest hip height near the player (a sheathed sword), or zero. Any thread.
std::uintptr_t hipItemSync();
// The transform syncs of every item carried near the player.
std::vector<std::uintptr_t> itemSyncs();

}
