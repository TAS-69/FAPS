#pragma once

#include "rig.h"

#include <filesystem>
#include <memory>

// An animation freed from its skeleton: each standard joint's turn away from a common reference stance, and where
// the joints are, in the body's own axes (+X left, +Y up, -Z forward, as the game's models face), floor at y = 0.
namespace faps {

struct Motion {
    std::string name;
    float fps = 60.f;
    unsigned frames = 0;  // Samples; the last one is the end.
    float leg = 1.f;      // Thigh plus shin, metres.
    bool travels = false; // Moves across the ground by more than a step.
    float yaw = 0.f;      // Body axes to the file's shared space: the turn about the vertical.
    std::array<bool, sCount> has{};
    std::array<Vec3, sCount> rest{};   // The source's own rest stance in body axes, metres.
    std::array<int, sCount> column{};  // slot -> column in `turns`, -1 when absent
    int columns = 0;
    // Per frame, present slots in order: turn from the reference stance, body axes.
    std::vector<Quat> turns;
    // Per frame, every body slot (not fingers): position in body axes, metres above the source's floor, with travel.
    std::vector<Vec3> places;

    float duration() const { return frames > 1 ? (frames - 1) / fps : 0.f; }
};

struct MotionFile {
    std::vector<std::shared_ptr<const Motion>> motions;  // Every skeleton of every take.
    std::string error;
    bool shared = false;  // Several skeletons were animated together in one space.
};

bool isMotionFile(const std::filesystem::path& path);
// FBX, glTF and GLB.
MotionFile importMotion(const std::filesystem::path& path);
// The game's own body clip, made for `rig`. Null with a reason in `error` when it cannot be read.
std::shared_ptr<const Motion> importGameClip(const std::string& name, const Bytes& bytes, const Rig& rig,
                                             std::string& error);
// The skeleton a game clip names, lower case, or empty.
std::string gameClipRig(const Bytes& bytes);

// A face clip of the game's: each face bone's change from its rest, frame by frame (30 a second) - its turn, and its
// move in its parent's axes. Changes, so faces can be added together and scaled.
struct FaceClip {
    std::string name;
    unsigned frames = 0;
    std::vector<int> bones;     // rig bones of the face, in order
    std::vector<Quat> turns;    // per frame, per bone
    std::vector<Vec3> shifts;   // per frame, per bone
    float duration() const { return frames > 1 ? (frames - 1) / 30.f : 0.f; }
    // How far the face is from rest at a frame: the sum of its bones' moves, metres, and turns, radians, together.
    float strengthAt(unsigned frame) const;
};
// The face bones of a clip made for `rig` (all below its face's root bone). Null with a reason when it cannot be read.
std::shared_ptr<const FaceClip> importFaceClip(const std::string& name, const Bytes& bytes, const Rig& rig, std::string& error);

// A compact cache, so a library opens at once and packs carry ready motion.
bool writeMotion(const std::filesystem::path& path, const Motion& motion);
std::shared_ptr<const Motion> readMotion(const std::filesystem::path& path);

// A motion at a moment, interpolated.
struct MotionSample {
    std::array<bool, sCount> has{};
    std::array<Quat, sCount> turn{};
    std::array<Vec3, sFingers> place{};
};
void sampleMotion(const Motion& motion, float seconds, MotionSample& out);

// Reference stance: arms level to the sides, legs straight down, palms down. Each skeleton's rest pose is turned
// into it limb by limb, so skeletons that rest with different arms or feet agree on what a turn means.
// `has` and `rest` are the skeleton's rest joints in body axes.
std::array<Quat, sCount> referenceStance(const std::array<bool, sCount>& has, const std::array<Vec3, sCount>& rest);

}
