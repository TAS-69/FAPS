#pragma once

#include "rig.h"

#include <algorithm>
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
    // The parts it lays over the character's other animation (core/mmd.h, mmdOverlayParts): an MMD hand pose or head
    // turn. All false for a motion of the whole body. Alone, an overlay plays as a whole body all the same.
    std::array<bool, sCount> overlay{};
    std::array<Vec3, sCount> rest{};   // The source's own rest stance in body axes, metres.
    std::array<int, sCount> column{};  // slot -> column in `turns`, -1 when absent
    int columns = 0;
    // Per frame, present slots in order: turn from the reference stance, body axes.
    std::vector<Quat> turns;
    // Per frame, every body slot (not fingers): position in body axes, metres above the source's floor, with travel.
    std::vector<Vec3> places;

    float duration() const { return frames > 1 ? (frames - 1) / fps : 0.f; }
    bool overlays() const { return std::find(overlay.begin(), overlay.end(), true) != overlay.end(); }
};

// A face a file asks for over a while, as a block on the Studio's face lane: one of the expression faces ("mouth open",
// "happy"...), seconds from the motion's start.
struct FaceCue {
    std::string face;
    float start = 0.f, length = 0.f, strength = 1.f, fadeIn = 0.f, fadeOut = 0.f;
};

struct MotionFile {
    std::vector<std::shared_ptr<const Motion>> motions;  // Every skeleton of every take.
    std::string error;
    bool shared = false;  // Several skeletons were animated together in one space.
    // Faces for the file's first character (an MMD motion's morphs). A face-only VMD has these and no motions; its
    // `error` then says so, for callers that need a body.
    std::vector<FaceCue> faces;
    // The file is an MMD camera motion (alone, or beside a body): a pack keeps it whole under cameras/.
    bool camera = false;
};

bool isMotionFile(const std::filesystem::path& path);
// FBX, glTF, GLB, MikuMikuDance's VMD and VPD, and Skyrim's HKX.
MotionFile importMotion(const std::filesystem::path& path);
// A path Windows opens even past its old 260-character limit (\\?\ before it), as packs' deep folders need; shorter
// paths as they are.
std::filesystem::path longPath(const std::filesystem::path& path);
// The game's own body clip, made for `rig`. Null with a reason in `error` when it cannot be read.
std::shared_ptr<const Motion> importGameClip(const std::string& name, const Bytes& bytes, const Rig& rig,
                                             std::string& error);
// The skeleton a game clip names, lower case, or empty: many clips leave it out, and their folder says whose they are.
std::string gameClipRig(const Bytes& bytes);
// Where a game clip's tracks start, or 0 when its header is cut short.
std::size_t gameClipTracks(const Bytes& bytes);

// A face clip of the game's: each face bone's change from its rest, frame by frame (30 a second) - its turn, and its
// move in its parent's axes. Changes, so faces can be added together and scaled.
struct FaceClip {
    std::string name;
    unsigned frames = 0;
    std::vector<int> bones;     // rig bones of the face, in order
    std::vector<Quat> turns;    // per frame, per bone
    std::vector<Vec3> shifts;   // per frame, per bone
    std::vector<Vec3> scales;   // per frame, per bone: its scale, 1 at rest (faces stretch lips and lids by it)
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
