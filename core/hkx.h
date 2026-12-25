#pragma once

#include "rig.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Havok animation files (.hkx) as Skyrim Special Edition keeps them: binary packfiles of Havok 2010.2 with 64-bit
// pointers. The skeleton (character assets\skeleton.hkx) names the bones, their parents and their rest pose; an
// animation drives them track by track, spline-compressed or not. F.A.P.S's own reader, written from the format's
// structure; it reads only, and refuses anything it cannot vouch for with a reason.
namespace faps::hkx {

struct Transform {
    Vec3 place{};
    Quat turn{0, 0, 0, 1};
};

struct Skeleton {
    std::string name;
    std::vector<std::string> bones;
    std::vector<int> parents;
    std::vector<Transform> rest;
};

// One curve of a track over a block of frames: a B-spline over the block's frames, or a value that holds.
struct Curve {
    int degree = 0;
    std::vector<float> knots;
    std::vector<std::array<float, 4>> points;  // control points; one for a value that holds
};

struct SoundEvent {
    float start = 0.f;
    std::string id;
};

struct Clip {
    float duration = 0.f, frameTime = 1.f / 30.f;
    unsigned frames = 0;
    std::string skeleton;            // the skeleton it was made for, by name
    // Made to be added on top of another animation (Havok's additive blend hint): each track a change from the bone's
    // rest, not a pose. Played alone it is laid on the skeleton's rest pose.
    bool additive = false;
    std::vector<int> trackBones;     // the skeleton bone each track drives
    // Spline-compressed: per block, per track, its place and turn. Uncompressed: one block, every frame a point.
    unsigned framesPerBlock = 0;     // frames a block spans, its last shared with the next
    struct Track { Curve place, turn; };
    std::vector<std::vector<Track>> blocks;
    bool sampled = false;            // uncompressed: points are frames, played straight through
    std::vector<Transform> raw;      // uncompressed: frames x tracks
    std::vector<SoundEvent> sounds;  // timed SoundPlay annotations in a binary clip

    // Where a track's bone is `seconds` into the clip, against its parent, in the file's own space.
    Transform at(std::size_t track, double seconds) const;
    std::size_t tracks() const { return trackBones.size(); }

    // Where the whole character goes over the clip, kept apart from its bones (Havok's extracted motion, an animated
    // reference frame): a walk's steps forward, a turn on the spot. Evenly spaced samples over the clip, each x y z in
    // the file's space and the turn about its up axis in radians. Empty when the clip does not move the character.
    std::vector<std::array<float, 4>> travel;
    // The reference frame `seconds` into the clip, between its samples. Zero without travel.
    std::array<float, 4> travelAt(double seconds) const;
};

// Every skeleton in a file, the body's first. Throws std::runtime_error when the bytes are not a readable packfile.
std::vector<Skeleton> readSkeletons(const Bytes& bytes);
// The animation in a file. Throws std::runtime_error when it cannot be read, saying why.
Clip readClip(const Bytes& bytes);
// Whether the bytes are a Havok packfile at all.
bool isPackfile(const Bytes& bytes);

}
