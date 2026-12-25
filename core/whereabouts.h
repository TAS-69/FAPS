#pragma once

// Whether the game's records of where a character stands bear each other out, so that the place can be taken as theirs.
// The game keeps several: the scene node it draws them from, their control's own, and their body's (the transform sync).
// While it streams, one of them can read as nowhere or as somewhere they have left, so no single one is believed.
#include <algorithm>
#include <cmath>

namespace faps::whereabouts {
using Place = float[3];

inline bool agree(const float* a, const float* b, float within) {
    for (int i = 0; i < 3; ++i) if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || !(std::abs(a[i] - b[i]) <= within)) return false;
    return true;
}

// The control's record is filled in the first time they move. Until then it is three zeroes: somebody who has stood or sat
// in one spot since they were loaded (a shopkeeper in her hut, as the player comes by fast travel) has it empty for minutes,
// with every other record right.
inline bool empty(const Place& kept) { return kept[0] == 0.f && kept[1] == 0.f && kept[2] == 0.f; }

// `node` is where the scene node has them and `kept` their control's record, both in the world's metres; `body` where
// their body stands, or null when that cannot be read or is not theirs. `within`: how far apart they may be on each axis.
// An empty record bears nothing out, and the body has to do it, to the metre.
inline bool borneOut(const Place& node, const Place& kept, const float* body, float within) {
    if (!empty(kept)) return agree(node, kept, within);
    const bool nowhere = std::abs(node[0]) + std::abs(node[2]) < 1e-3f;
    return body && !nowhere && agree(node, body, std::min(within, 1.f));
}
}
