#pragma once

#include "hkx.h"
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
// "happy"...), seconds from the motion's start. `part` keeps it to the brows, the eyes or the mouth (see faceParts);
// empty, the whole face.
struct FaceCue {
    std::string face, part;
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
    std::vector<hkx::SoundEvent> skyrimSounds;
    // What the player should hear about a file that did import, a sentence each: what an FBX or glTF had to be read
    // around (no rest pose of its own, a mirrored skeleton, a scene left Z-up) and takes that will not move anyone.
    // Empty for a file that needed none of it.
    std::vector<std::string> notes;
};

bool isMotionFile(const std::filesystem::path& path);
// How VMDs and VPDs are read from now on (Settings > Advanced > Animation > MMD); as made until set. Any thread.
struct MmdOptions;
void setMmdImportOptions(const MmdOptions& options);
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
// A bone the clip throws further than any face reaches is left out: a few of the game's clips carry a broken track (the
// men's blink sends the ears 1.7 m off, Damiane's happy face the front of her neck 16 cm).
std::shared_ptr<const FaceClip> importFaceClip(const std::string& name, const Bytes& bytes, const Rig& rig, std::string& error);

// The part of the face a face bone of `rig` belongs to. The eyes are the lids and eyeballs; the mouth the lips, teeth,
// tongue and jaw, and the face below a line a quarter of the way from the top of the upper lip up to the eyes (the skin
// of the lower lip, chin and jaw, whatever the rig calls it); the brows every other bone above the middle of the eyes.
// The cheeks and nose between are none of them: only a whole face moves them.
enum class FaceArea { other, brows, eyes, mouth };
FaceArea faceAreaOf(const Rig& rig, int bone);
// How much of an expression kept to `part` a face bone of `rig` takes, 0 to 1: all of it in its own part, and a share
// fading out across the skin the part borders, so the part meets the still face without a step. Cut off at its edge, a
// smirk's lower face rose against still cheeks and left a lump between the mouth and the ear. The mouth's share fades
// out across the cheeks up to the lowest lid, the eyes' share down across them the other way (the two add up to all of
// it there), and the brows' share reaches down over the eyes' bones from halfway up the eyes to the lids' crease (the
// eyes' middle as far above it as the lowest lid is below), leaving the lids themselves to the eyes. `other` is the
// whole face: 1 everywhere.
float faceShareOf(const Rig& rig, int bone, FaceArea part);
// A face block's part ("brows", "eyes", "mouth") as an area; `other` for the whole face.
FaceArea faceAreaNamed(const std::string& part);

// The size the game draws a face at against its skeleton's rest, by axis of the face's root: from where its face bones
// sit at rest and where they are drawn, the middle of the drawn-to-rest ratios of the bones well off the root on that
// axis (an expression moves a few bones far; the middle keeps clear of them). The game draws some faces smaller or
// larger than their skeleton - Damiane's about 9% off, every face bone that much nearer its root - so an expression's
// shape has to be put on at that size: at the skeleton's, her face grew wherever an expression went on. 1 within 1.5%
// (faces drawn at their skeleton's size, give or take the expression on them), never beyond 0.7 to 1.3.
Vec3 faceSizeOf(const std::vector<Vec3>& rest, const std::vector<Vec3>& drawn);

// A head's own face: where its face bones sit at rest, and how they turn, from the head's skeleton variation (.pabc,
// under character/binary/skeletonvariation/.../head/head/). Every head the game puts on a skeleton has its face bones in
// places of its own - Damiane's up to 13 mm from the shared skeleton's, her face narrower and smaller - and the game's
// expressions move a face from there. Bones the variation leaves out, or keys against another bone than their parent (the
// tongue, the neck), keep the skeleton's rest: `known` is false for them.
struct FaceHead {
    std::string name;
    std::vector<Vec3> place;  // by rig bone
    std::vector<Quat> turn;   // by rig bone
    std::vector<bool> known;  // by rig bone: the variation places it
};
// The face of the head whose variation `bytes` is, for `rig`; no known bone when it is none.
FaceHead readFaceHead(const std::string& name, const std::vector<unsigned char>& bytes, const Rig& rig);
// Which of `heads` a drawn face wears (`drawn` by rig bone; a bone's place is not finite where it was not drawn): the
// one nearest it over the face bones, by the middle of their distances, which the few bones an expression moves far do
// not sway. -1 when no head is nearer than the skeleton's own rest. `distance` gets the middle distance of the one taken.
int matchFaceHead(const std::vector<FaceHead>& heads, const Rig& rig, const std::vector<Vec3>& drawn, float* distance = nullptr);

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
