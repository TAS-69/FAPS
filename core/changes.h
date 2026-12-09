#pragma once

#include <map>
#include <string>

#include "pack.h"

// What a file of F.A.P.S's looked like, kept as a few fields that matter to a player, so a change someone else made can
// be told in words: "1 sound's Loop turned on, 1 clip 10 s -> 120 s, ending start -> loop".
namespace faps::changes {

using Digest = std::map<std::string, std::string>;

// A pack's fields: how it ends, and each clip's and sound's timing and switches, and how many of each part it has.
Digest ofPack(const Pack& pack);
// An INI file's keys, as "Section.Key".
Digest ofIni(const std::string& text);

// In words, what changed from one to the other; empty when nothing that is told did.
std::string describePack(const Digest& before, const Digest& after);
std::string describeIni(const Digest& before, const Digest& after);

// A digest on one line and back, for keeping between sessions.
std::string flatten(const Digest& digest);
Digest unflatten(const std::string& line);

}
