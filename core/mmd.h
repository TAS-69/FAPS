#pragma once

#include "motion.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

// MikuMikuDance motions (VMD) and poses (VPD). The reader, the reference skeleton and its forward kinematics are ported
// from the first FAPS (mmd_motion, mmd_reference; Zero-Clause BSD, by TAS-69). Here a motion is posed on the reference
// skeleton - leg and toe IK included - and handed to the importer as any other skeleton's animation, so fitting,
// contacts and holds treat it as they treat an FBX.
namespace faps {

using MmdCurve = std::array<std::uint8_t, 4>;

// The bones a VMD keys that F.A.P.S reads.
enum class MmdBone {
    pelvis, spine, spine1, spine2, neck, head, leftShoulder, rightShoulder,
    leftArm, rightArm, leftElbow, rightElbow, leftHand, rightHand,
    leftHip, rightHip, leftKnee, rightKnee, leftAnkle, rightAnkle, leftToe, rightToe,
    root, center, groove, waist, leftIk, rightIk, leftIkParent, rightIkParent,
    leftToeIk, rightToeIk, leftArmTwist, rightArmTwist, leftWristTwist, rightWristTwist,
    leftFingers, rightFingers = leftFingers + 15,
    // Shoulder P (肩P) raises a shoulder without turning its arm; eyes and deform ankles (足首D).
    leftShoulderP = rightFingers + 15, rightShoulderP, bothEyes, leftEye, rightEye, leftAnkleD, rightAnkleD,
    count
};

// The face morphs F.A.P.S reads (each under its usual Japanese and English names). Each moves one part of an MMD face,
// as the model's morph panels sort them: eyes (まばたき, 笑い...), brows (にこり, 怒り...) or mouth (あ, ω, にやり...).
enum class MmdExpression {
    blink, leftBlink, rightBlink, eyeSmile, wideEyes, browUp, browDown, browAngry,
    mouthA, mouthI, mouthU, mouthE, mouthO, smile, frown, smirk,
    browSmile,  // にこり: the brows of a smile (a brow morph, not the mouth's)
    count
};

struct MmdKey {
    std::uint32_t frame = 0;
    std::array<float, 3> offset{};
    std::array<float, 4> rotation{0, 0, 0, 1};
    std::array<MmdCurve, 4> curves{};
};

using MmdTrack = std::vector<MmdKey>;
using MmdTracks = std::array<MmdTrack, static_cast<std::size_t>(MmdBone::count)>;
using MmdExpressionTrack = std::vector<std::pair<std::uint32_t, float>>;

// An MMD camera: it looks at `target` from `distance` along its view (usually negative: in front of the target),
// turned by `rotation` (radians: pitch, heading, roll), through a vertical field of view in degrees.
struct MmdCameraKey {
    std::uint32_t frame = 0;
    std::array<float, 3> target{}, rotation{};
    float distance = -45.f;
    float fieldOfView = 30.f;
    bool perspective = true;
    std::array<MmdCurve, 6> curves{};  // x, y, z, rotation, distance, field of view
};
using MmdCameraTrack = std::vector<MmdCameraKey>;

// Grips some models add (手握り, 親指握 to 小指握), which curl the fingers: the left hand's whole grip, then its thumb
// to little finger, then the same for the right.
constexpr std::size_t mmdGripCount = 12;

struct MmdMotion {
    MmdTracks tracks;
    // Adjustment bones some models add (頭調整, センター調整...): each turn and move is added to the bone it adjusts.
    MmdTracks adjust;
    std::array<MmdTrack, mmdGripCount> grips;
    std::array<MmdExpressionTrack, static_cast<std::size_t>(MmdExpression::count)> expressions;
    // IK switches over time: left leg, right leg, left toe, right toe.
    std::array<std::vector<std::pair<std::uint32_t, bool>>, 4> ik;
    MmdCameraTrack camera;
    bool pose = false;  // a VPD: one moment
};

// Reads a VMD, or with `pose` a VPD. Throws std::runtime_error with a reason when the file cannot be read.
MmdMotion readMmd(const std::vector<unsigned char>& data, bool pose);
float sampleMmdCurve(const MmdCurve& curve, float fraction);
// A bone track at a frame (30 a second), with its per-axis interpolation curves.
MmdKey sampleMmdTrack(const MmdTrack& track, float frame);
// The camera at a frame. Keys one frame apart are a cut: the view jumps rather than sweeps between them.
MmdCameraKey sampleMmdCamera(const MmdCameraTrack& track, float frame);
// How many cuts the camera has made by a frame: which shot it is on, counting from 0.
std::size_t mmdShotAt(const MmdCameraTrack& track, float frame);

// A view in MMD space, units: where the eye is, and where it looks and which way is up (unit vectors).
struct MmdView {
    std::array<float, 3> eye{}, forward{}, up{};
    std::array<float, 3> target{};  // what it looks at
    float fieldOfView = 30.f;       // vertical degrees
};
MmdView mmdCameraView(const MmdCameraKey& key);

// For a motion F.A.P.S made from an MMD file, how high MMD's own ground is against the motion's floor, in metres (add
// it to a height of the motion for the height from MMD's ground): the importer puts the floor where the body rests,
// which for a dance on MMD's ground sits just under its toes. 0 for a motion from anything else.
float mmdGroundOffset(const Motion& motion);

// A landmark of the body an MMD camera films: where it is in the camera's MMD space (MMD units), where it is on the
// character it is laid over (metres, the character's model space, whose axes are MMD's: +x left, +y up, -z forward),
// and that character's size around it, in metres per MMD unit.
struct MmdMark {
    std::array<float, 3> source{}, body{};
    float scale = .08f;
};
// An MMD shot laid over a character by landmarks of their body, in order up it as a chain (ground, hips, chest, neck,
// head): each point of the shot is carried from the nearest spot on the source body's chain to the same spot on theirs,
// so a close-up stays on their face and a point beside them keeps its distance from them in their own proportions. The eye then moves along its view about the
// subject, so the subject keeps the size it has in the MMD shot through the game's lens (`gameFieldOfView`, vertical
// degrees), times `distance`. The view comes back in the character's model space, metres. False when unusable.
bool mmdShotOnBody(const MmdCameraKey& key, const std::vector<MmdMark>& marks, float gameFieldOfView, float distance,
                   MmdView& view);
// The nearest a shot comes to what it looks at, metres. The game fades a character out once the camera is within about
// 0.8 m of their head; this keeps clear of that with room for a lean towards the lens.
constexpr float mmdNearestShot = 1.05f;
// How far the camera keeps from the head of anyone else in the scene, so they are not faded out of the shot.
constexpr float mmdClearOthers = .9f;
// The last keyed frame of anything F.A.P.S plays.
std::uint32_t mmdLastFrame(const MmdMotion& motion);
// Keys for the body (any bone F.A.P.S poses), not only a camera or face morphs.
bool mmdHasBody(const MmdMotion& motion);
// Keys for the body that all leave it at rest: a pose or motion that would move no one.
bool mmdKeysBodyAtRest(const MmdMotion& motion);
// The body parts a motion keys when it keys only some of them and not the trunk (centre, hips, spine, legs): a hand
// pose, a head turn, arms waving. Such a motion lays those parts over whatever else the character plays, as MMD lays a
// hand pose over a dance. All false for a motion of the whole body.
std::array<bool, sCount> mmdOverlayParts(const MmdMotion& motion);

// The reference skeleton: a standard MMD model, its rest pose averaged over twelve models.
enum class MmdJoint : unsigned {
    root, center, groove, waist, lowerBody, upperBody, upperBody2, upperBody3, neck, head, headTip,
    leftEye, rightEye, leftShoulder, rightShoulder, leftArm, rightArm, leftArmTwist, rightArmTwist,
    leftElbow, rightElbow, leftWristTwist, rightWristTwist, leftWrist, rightWrist,
    leftHip, rightHip, leftKnee, rightKnee, leftAnkle, rightAnkle, leftToe, rightToe,
    // Five digits per hand, thumb first, each with three joints and a fingertip.
    leftFingers, rightFingers = leftFingers + 20, count = rightFingers + 20
};
constexpr std::size_t mmdJointCount = static_cast<std::size_t>(MmdJoint::count);

constexpr MmdJoint mmdSide(MmdJoint left, std::size_t side) {
    return static_cast<MmdJoint>(static_cast<unsigned>(left) + static_cast<unsigned>(side));
}
constexpr MmdJoint mmdFinger(std::size_t side, unsigned digit, unsigned joint) {
    return static_cast<MmdJoint>(static_cast<unsigned>(side ? MmdJoint::rightFingers : MmdJoint::leftFingers) +
        digit * 4 + joint);
}

// MMD units, the model's own (left-handed, y up, facing -z).
struct MmdRest {
    std::array<std::array<float, 3>, mmdJointCount> position{};
    std::array<int, mmdJointCount> parent{};  // parents come before their children
    std::array<float, 3> at(MmdJoint joint) const { return position[static_cast<std::size_t>(joint)]; }
};
// The reference skeleton, its arms turned to the motion's own model when its twist keys reveal their rest angle.
MmdRest mmdRest(const MmdMotion& motion);

// Every joint at a frame: turned from rest (a DirectX quaternion, model axes) and placed (MMD units).
struct MmdPose {
    std::array<std::array<float, 4>, mmdJointCount> turn{};
    std::array<std::array<float, 3>, mmdJointCount> place{};
};
// Choices in reading a motion, each as made by default (Settings > Advanced > Animation > MMD).
struct MmdOptions {
    bool legIk = true;      // legs follow the foot IK where the motion uses it; off, their own keys alone
    bool twistLock = true;  // arm and wrist twist bones turn only about their limb, as models lock them
    float centre = 1.f;     // how far the centre and groove bones' keys move the body
};
// Forward kinematics with shoulder P, then leg and toe IK as MMD solves them.
void poseMmd(const MmdMotion& motion, const MmdRest& rest, float frame, MmdPose& pose, const MmdOptions& options = {});

// The motion's face morphs as blocks for the face lane: mouth open, eyes closed, and the parts of the happy, anger and
// smug faces that the morphs move (a smirk the smug face's mouth, smiling brows the happy face's brows...).
std::vector<FaceCue> mmdFaces(const MmdMotion& motion);

// A file's name as its author wrote it, in UTF-8: its stem, or with `whole` its extension too. MMD files are mostly
// named in Japanese, and their names often arrive garbled: a zip that does not mark its names as Unicode, unpacked on
// a Windows set to a Western language, turns each Japanese character into two Western ones ("右手グー" becomes
// "ëEÄΦâOü["). Such a name is read back as the Japanese it was; any other is kept as it is.
std::string mmdName(const std::filesystem::path& path, bool whole = false);

}
