#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <string>

#include "mmd.h"
#include "pack.h"

// How each kind of animation plays, beyond what its pack says: Settings > Advanced > Animation, saved as [Anim], [Skyrim]
// and [Mmd] in Settings.ini over FAPS.ini. Every value is as made by default, and a pack played with its kind's values as
// made is played as it always was: the very same pack, untouched.
namespace faps::tuning {

// The kinds: game and imported clips (FBX, GLB, glTF, the game's own clips, Studio-made), Skyrim (HKX, SexLab, SexLab P+,
// OStim), and MMD (VMD, VPD).
enum class Group { anim, skyrim, mmd, count };
constexpr std::size_t groupCount = static_cast<std::size_t>(Group::count);
Group groupOf(const std::string& source);
const char* section(Group group);  // "Anim", "Skyrim", "Mmd"
const char* title(Group group);    // as Settings shows it, in English

enum class Key {
    // Every kind.
    speed, blendIn, blendOut, travel, floor, contacts, clearance, reachStrength, reachDistance, face,
    // Skyrim.
    advanceLaps, advanceSeconds, offsets, offsetScale, spacing, height,
    // MMD.
    legIk, armTwist, centre, lipSync, blinks, cameraFov, cameraDistance, cameraKeepAway,
    count
};
constexpr std::size_t keyCount = static_cast<std::size_t>(Key::count);

// When a change shows: at once, in a scene already playing; or for files imported from then on.
enum class Takes { live, import };

struct Field {
    Key key;
    const char* name;   // its key in the INI section
    const char* label;  // in English, as is the next: lang::tr draws them
    const char* tip;
    const char* format; // for a slider; empty for a switch
    float low, high, fallback;
    unsigned groups;    // bit 1 << Group
    Takes takes;
};
const std::array<Field, keyCount>& fields();
const Field& field(Key key);
bool inGroup(const Field& f, Group group);

// One kind's values.
struct Values {
    std::array<float, keyCount> v{};
    Values();  // as made
    float operator[](Key key) const { return v[static_cast<std::size_t>(key)]; }
    float& operator[](Key key) { return v[static_cast<std::size_t>(key)]; }
    bool on(Key key) const { return (*this)[key] >= .5f; }
    bool asMade(Group group) const;  // every value of the kind as made
};

// The values now, for any thread; set by the settings (game/stage) and read by the importers and the stage.
Values current(Group group);
void set(Group group, const Values& values);

// A pack as its kind plays it now: the same pack when its kind's values are all as made, otherwise a copy tuned. Only the
// copy changes: a pack's file never does.
std::shared_ptr<const Pack> tuned(const std::shared_ptr<const Pack>& pack);
std::shared_ptr<const Pack> tuned(const std::shared_ptr<const Pack>& pack, const Values& values);
void tune(Pack& pack, Group group, const Values& values);

// MMD's choices in reading a motion, for VMDs and VPDs imported now.
MmdOptions mmdOptions();

}
