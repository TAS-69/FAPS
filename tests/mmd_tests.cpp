// MikuMikuDance motions, poses and cameras: the reader, the reference skeleton's kinematics with leg IK, faces, the
// camera's view, what the importer makes of each kind of file, and cameras in packs. Writes its own small VMD and VPD
// files, so it needs nothing but itself. Pass folders of real MMD files to read every one of them as well.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../core/mmd.h"
#include "../core/pack.h"
#include "vmd_writer.h"

#include <DirectXMath.h>

#include <array>
#include <cmath>
#include <algorithm>
#include <limits>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace faps;
using namespace DirectX;
using namespace vmdtest;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

float distance(const V3& a, const V3& b) { return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }
V3 minus(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float degreesBetween(const V3& a, const V3& b) {
    const float la = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), lb = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    const float c = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (la * lb);
    return std::acos((std::max)(-1.f, (std::min)(1.f, c))) * 180.f / 3.14159265f;
}
std::size_t at(MmdJoint joint) { return static_cast<std::size_t>(joint); }

MmdMotion read(const Vmd& vmd) { return readMmd(vmd.bytes(), false); }

// The shots "A shot laid over a character" lays, as the code laid them on 2026-12-23 before the player's correction of
// MMD cameras was written: the eye, the direction and up as the bits of their floats. What the correction leaves alone
// must still be laid so, to the bit. They are that code's with this compiler and this machine's maths library;
// FAPS_TAKE_PINS=1 prints them afresh instead of checking them, and is not for a change to how a shot is laid.
struct PinnedShot {
    const char* name;
    std::uint32_t bits[9];
};
const PinnedShot pinnedShots[]{
    {"same", {0x00000000, 0x3FAEFC79, 0xBFFEF0AE, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"taller", {0x40400000, 0x3FB87287, 0xC012AC37, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"wider", {0x00000000, 0x3FAEFC79, 0xBFA4A3A6, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"further", {0x00000000, 0x3FAEFC79, 0xC07F557E, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"full", {0x40400000, 0x3F5FD2E9, 0xC066935B, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"tight", {0x00000000, 0x3FAEFC79, 0xBF854679, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {"askew", {0x40868DE5, 0x3F82EB40, 0xBF1AEDF3, 0xBF59F58B, 0x3E974E6D, 0x3EDDDE56, 0x3EB24BEF, 0x3F6FB0ED, 0x3D3B1BC4}},
};
const bool takePins = std::getenv("FAPS_TAKE_PINS") != nullptr;
std::array<std::uint32_t, 9> shotBits(const MmdView& view) {
    std::array<std::uint32_t, 9> bits{};
    std::memcpy(bits.data(), view.eye.data(), 12);
    std::memcpy(bits.data() + 3, view.forward.data(), 12);
    std::memcpy(bits.data() + 6, view.up.data(), 12);
    return bits;
}
void pinShot(const char* name, const MmdView& view) {
    const auto bits = shotBits(view);
    if (takePins) {
        std::printf("    {\"%s\", {", name);
        for (std::size_t i = 0; i < bits.size(); ++i) std::printf("%s0x%08X", i ? ", " : "", bits[i]);
        std::printf("}},\n");
        return;
    }
    for (const auto& pin : pinnedShots) {
        if (std::strcmp(pin.name, name) != 0) continue;
        const bool same = std::equal(bits.begin(), bits.end(), pin.bits);
        if (!same) std::printf("the shot \"%s\" is not laid as pinned\n", name);
        check(same, "a shot is laid over a character bit for bit as before the correction of MMD cameras");
        return;
    }
    check(false, "a shot laid over a character has no pin");
}

}

int main(int argc, char** argv) {
    const V3 zero{};
    const auto identity = std::array<float, 4>{0, 0, 0, 1};

    // ---- Reading -----------------------------------------------------------------------------
    {
        Vmd vmd;
        vmd.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {0, -2, 0}, identity}, {L"左腕", 10, zero, axisTurn(0, 0, 1, 30)}};
        vmd.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"あ", 20, 0}};
        const auto motion = read(vmd);
        check(motion.tracks[static_cast<std::size_t>(MmdBone::center)].size() == 2, "a VMD's Shift-JIS bone names are read");
        check(motion.tracks[static_cast<std::size_t>(MmdBone::leftArm)].size() == 1, "every keyed bone is read");
        check(motion.expressions[static_cast<std::size_t>(MmdExpression::mouthA)].size() == 3, "face morphs are read");
        check(mmdLastFrame(motion) == 30, "the last frame is the last key");
        const auto middle = sampleMmdTrack(motion.tracks[static_cast<std::size_t>(MmdBone::center)], 15.f);
        check(std::abs(middle.offset[1] + 1.f) < 1e-3f, "linear curves interpolate evenly");
        // Each channel keeps its own curve, and each curve its control points: an ease-in on x alone.
        const Curve easeIn{127, 0, 127, 127};
        Vmd eased;
        eased.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {10, 10, 10}, identity, {easeIn, linear, linear, linear}}};
        const auto easedMotion = read(eased);
        const auto easedMiddle = sampleMmdTrack(easedMotion.tracks[static_cast<std::size_t>(MmdBone::center)], 15.f);
        std::printf("eased centre at the middle: %.2f, %.2f, %.2f\n", easedMiddle.offset[0], easedMiddle.offset[1], easedMiddle.offset[2]);
        check(easedMiddle.offset[0] > .6f && easedMiddle.offset[0] < 1.6f, "an ease-in curve on x holds x back");
        check(std::abs(easedMiddle.offset[1] - 5.f) < .05f && std::abs(easedMiddle.offset[2] - 5.f) < .05f, "y and z keep their own curves");
        check(std::abs(sampleMmdCurve(easeIn, .5f) - .11f) < .02f, "a curve is sampled as MMD's bezier");
        bool threw = false;
        try { readMmd({'n', 'o', 'p', 'e'}, false); } catch (const std::exception&) { threw = true; }
        check(threw, "a file without a VMD header is refused");
        auto cut = vmd.bytes();
        cut.resize(cut.size() / 2);
        threw = false;
        try { readMmd(cut, false); } catch (const std::exception&) { threw = true; }
        check(threw, "a truncated VMD is refused");
    }

    // ---- The reference skeleton --------------------------------------------------------------
    const auto rest = mmdRest(MmdMotion{});
    const auto restAt = [&](MmdJoint j) { return rest.at(j); };
    const float thigh = distance(restAt(MmdJoint::leftHip), restAt(MmdJoint::leftKnee));
    const float shin = distance(restAt(MmdJoint::leftKnee), restAt(MmdJoint::leftAnkle));
    check(std::abs(thigh + shin - 9.68f) < .1f, "the reference leg is MMD's standard length");
    MmdPose pose;
    {
        poseMmd(MmdMotion{}, rest, 0.f, pose);
        float worst = 0.f;
        std::size_t worstJoint = 0;
        for (std::size_t i = 0; i < mmdJointCount; ++i) {
            const float off = distance(pose.place[i], rest.position[i]);
            if (off > worst) worst = off, worstJoint = i;
        }
        if (worst >= 1e-3f) std::printf("rest: joint %zu is %.4f units off\n", worstJoint, worst);
        check(worst < 1e-3f, "a motion with no keys stands in the rest pose");
    }

    // ---- Leg IK ---------------------------------------------------------------------------------
    {
        // A squat: the centre drops, the IK keeps the feet where they stand.
        Vmd vmd;
        vmd.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {0, -2, 0}, identity},
                     {L"左足ＩＫ", 0, zero, identity}, {L"右足ＩＫ", 0, zero, identity}};
        const auto motion = read(vmd);
        const auto squatRest = mmdRest(motion);
        poseMmd(motion, squatRest, 30.f, pose);
        float worstAnkle = 0.f, worstLength = 0.f, forward = 0.f;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto hip = pose.place[at(mmdSide(MmdJoint::leftHip, side))], knee = pose.place[at(mmdSide(MmdJoint::leftKnee, side))];
            const auto ankle = pose.place[at(mmdSide(MmdJoint::leftAnkle, side))];
            worstAnkle = (std::max)(worstAnkle, distance(ankle, squatRest.at(mmdSide(MmdJoint::leftAnkle, side))));
            worstLength = (std::max)({worstLength, std::abs(distance(hip, knee) - thigh), std::abs(distance(knee, ankle) - shin)});
            forward = (std::max)(forward, (hip[2] + ankle[2]) * .5f - knee[2]);  // MMD models face -z
        }
        std::printf("squat: ankles %.4f units from their goals, bones within %.4f units, knees %.2f units forward\n", worstAnkle, worstLength, forward);
        check(worstAnkle < .01f, "leg IK keeps the ankles on their goals while the body drops");
        check(worstLength < .001f, "leg IK keeps the thigh and shin lengths");
        check(forward > .5f, "knees bend forward");
        check(std::abs(pose.place[at(MmdJoint::leftHip)][1] - (squatRest.at(MmdJoint::leftHip)[1] - 2.f)) < 1e-3f, "the centre carries the body");
    }
    {
        // A step: the left IK moves forward, the right stays.
        Vmd vmd;
        vmd.bones = {{L"左足ＩＫ", 0, zero, identity}, {L"左足ＩＫ", 30, {0, .5f, -2}, identity}, {L"右足ＩＫ", 0, zero, identity}};
        const auto motion = read(vmd);
        poseMmd(motion, rest, 30.f, pose);
        const auto goal = V3{restAt(MmdJoint::leftAnkle)[0], restAt(MmdJoint::leftAnkle)[1] + .5f, restAt(MmdJoint::leftAnkle)[2] - 2.f};
        check(distance(pose.place[at(MmdJoint::leftAnkle)], goal) < .01f, "a moved IK goal carries the ankle");
        check(distance(pose.place[at(MmdJoint::rightAnkle)], restAt(MmdJoint::rightAnkle)) < .01f, "the other foot stays");
        // The toe IK follows the leg IK: the foot keeps pointing ahead.
        const auto toes = minus(pose.place[at(MmdJoint::leftToe)], pose.place[at(MmdJoint::leftAnkle)]);
        const auto restToes = minus(restAt(MmdJoint::leftToe), restAt(MmdJoint::leftAnkle));
        check(degreesBetween(toes, restToes) < 2.f, "the toe IK keeps the foot as the IK control turns it");
    }
    {
        // Out of reach: the leg points at the goal, straight.
        Vmd vmd;
        vmd.bones = {{L"左足ＩＫ", 0, {0, -8, 0}, identity}, {L"右足ＩＫ", 0, zero, identity}};
        poseMmd(read(vmd), rest, 0.f, pose);
        const auto hip = pose.place[at(MmdJoint::leftHip)], ankle = pose.place[at(MmdJoint::leftAnkle)];
        check(std::abs(distance(hip, ankle) - (thigh + shin)) < .01f, "an out-of-reach goal straightens the leg");
    }
    {
        // IK switched off: the leg follows its own keys.
        Vmd vmd;
        vmd.bones = {{L"左ひざ", 0, zero, axisTurn(1, 0, 0, 60)}, {L"左足ＩＫ", 0, zero, identity}};
        vmd.switches = {{0, L"左足ＩＫ", false}};
        const auto motion = read(vmd);
        check(motion.ik[0].size() == 1 && !motion.ik[0][0].second, "IK switches are read");
        poseMmd(motion, rest, 0.f, pose);
        const auto shinNow = minus(pose.place[at(MmdJoint::leftAnkle)], pose.place[at(MmdJoint::leftKnee)]);
        const auto shinRest = minus(restAt(MmdJoint::leftAnkle), restAt(MmdJoint::leftKnee));
        check(std::abs(degreesBetween(shinNow, shinRest) - 60.f) < 1.f, "with IK off, the knee key bends the leg");
    }
    // ---- Reading choices (Settings > Advanced > Animation > MMD) ----------------------------------
    {
        // The squat again, read with the leg IK off: the feet go down with the body; with the centre at half, the body
        // drops half as far; as made, the very same pose as without options.
        Vmd vmd;
        vmd.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {0, -2, 0}, identity},
                     {L"左足ＩＫ", 0, zero, identity}, {L"右足ＩＫ", 0, zero, identity}};
        const auto motion = read(vmd);
        const auto squatRest = mmdRest(motion);
        MmdPose plain, made;
        poseMmd(motion, squatRest, 30.f, plain);
        poseMmd(motion, squatRest, 30.f, made, MmdOptions{});
        check(std::memcmp(&plain, &made, sizeof plain) == 0, "the reading choices as made pose exactly as without them");
        MmdOptions noIk;
        noIk.legIk = false;
        poseMmd(motion, squatRest, 30.f, pose, noIk);
        const float ankleDrop = squatRest.at(MmdJoint::leftAnkle)[1] - pose.place[at(MmdJoint::leftAnkle)][1];
        std::printf("leg IK off: the left ankle drops %.3f units with the centre\n", ankleDrop);
        check(std::abs(ankleDrop - 2.f) < .01f, "with Leg IK off, the feet go down with the body");
        MmdOptions half;
        half.centre = .5f;
        poseMmd(motion, squatRest, 30.f, pose, half);
        check(std::abs(pose.place[at(MmdJoint::leftHip)][1] - (squatRest.at(MmdJoint::leftHip)[1] - 1.f)) < 1e-3f,
              "Centre and groove at half: the centre carries the body half as far");
    }
    {
        // A twist key that is not about the limb: locked, only its turn about the arm counts and the elbow (on that axis) stays;
        // unlocked, the whole turn swings it.
        Vmd vmd;
        vmd.bones = {{L"左腕捩", 0, zero, axisTurn(0, 1, 0, 40)}};
        const auto motion = read(vmd);
        MmdPose locked, free;
        poseMmd(motion, rest, 0.f, locked);
        MmdOptions unlocked;
        unlocked.twistLock = false;
        poseMmd(motion, rest, 0.f, free, unlocked);
        const float lockedMove = distance(locked.place[at(MmdJoint::leftElbow)], restAt(MmdJoint::leftElbow));
        const float freeMove = distance(free.place[at(MmdJoint::leftElbow)], restAt(MmdJoint::leftElbow));
        std::printf("arm twist: the elbow moves %.3f units locked, %.3f unlocked\n", lockedMove, freeMove);
        check(lockedMove < .01f && freeMove > .1f, "Arm twist correction off lets a twist key turn the arm as written");
    }

    // ---- Arms ------------------------------------------------------------------------------------
    const auto armDirection = [&](const MmdPose& p) { return minus(p.place[at(MmdJoint::leftElbow)], p.place[at(MmdJoint::leftArm)]); };
    const auto restArm = minus(restAt(MmdJoint::leftElbow), restAt(MmdJoint::leftArm));
    {
        Vmd vmd;
        vmd.bones = {{L"左腕", 0, zero, axisTurn(0, 0, 1, 30)}};
        poseMmd(read(vmd), rest, 0.f, pose);
        check(std::abs(degreesBetween(armDirection(pose), restArm) - 30.f) < .5f, "an arm key turns the arm");
    }
    {
        // Shoulder P lifts the shoulder; the arm keeps its direction.
        Vmd vmd;
        vmd.bones = {{L"左肩P", 0, zero, axisTurn(0, 0, 1, 20)}};
        poseMmd(read(vmd), rest, 0.f, pose);
        check(degreesBetween(armDirection(pose), restArm) < .5f, "shoulder P keeps the arm's direction");
        check(distance(pose.place[at(MmdJoint::leftArm)], restAt(MmdJoint::leftArm)) > .05f, "shoulder P moves the arm with the shoulder");
    }
    {
        // A twist keyed about another axis turns only about the limb; the elbow stays on the arm's line.
        Vmd vmd;
        vmd.bones = {{L"左腕捩", 0, zero, axisTurn(0, 1, 0, 40)}};
        poseMmd(read(vmd), rest, 0.f, pose);
        check(degreesBetween(armDirection(pose), restArm) < .5f, "a twist bone only twists");
    }
    {
        // Position keys on a bone a model cannot move are ignored, as MMD ignores them.
        Vmd vmd;
        vmd.bones = {{L"左腕", 0, {4, 0, 0}, identity}, {L"左ひじ", 0, {0, 3, 0}, identity}};
        poseMmd(read(vmd), rest, 0.f, pose);
        check(std::abs(distance(pose.place[at(MmdJoint::leftElbow)], pose.place[at(MmdJoint::leftArm)]) - distance(restAt(MmdJoint::leftElbow), restAt(MmdJoint::leftArm))) < 1e-3f,
              "position keys on turning bones do not stretch them");
    }

    // ---- Bones models add ----------------------------------------------------------------------------
    {
        const auto headWay = [&](const MmdPose& p) { return minus(p.place[at(MmdJoint::headTip)], p.place[at(MmdJoint::head)]); };
        const auto restHead = minus(restAt(MmdJoint::headTip), restAt(MmdJoint::head));
        Vmd nod;
        nod.bones = {{L"頭調整", 0, zero, axisTurn(1, 0, 0, 30)}};
        const auto nodded = read(nod);
        check(nodded.adjust[static_cast<std::size_t>(MmdBone::head)].size() == 1 && mmdHasBody(nodded), "an adjustment bone is read");
        poseMmd(nodded, rest, 0.f, pose);
        check(std::abs(degreesBetween(headWay(pose), restHead) - 30.f) < .5f, "an adjustment bone turns the bone it adjusts");
        nod.bones.push_back({L"頭", 0, zero, axisTurn(1, 0, 0, 20)});
        poseMmd(read(nod), rest, 0.f, pose);
        check(std::abs(degreesBetween(headWay(pose), restHead) - 50.f) < .5f, "an adjustment adds to the bone's own key");
        Vmd lowered;
        lowered.bones = {{L"センター調整", 0, {0, -2, 0}, identity}, {L"左足ＩＫ", 0, zero, identity}, {L"右足ＩＫ", 0, zero, identity}};
        poseMmd(read(lowered), rest, 0.f, pose);
        check(std::abs(pose.place[at(MmdJoint::leftHip)][1] - (restAt(MmdJoint::leftHip)[1] - 2.f)) < 1e-3f, "the centre's adjustment moves the body");
    }
    {
        // A spin of the waist turns the body above the legs; the legs keep their own way.
        Vmd spin;
        spin.bones = {{L"腰", 0, zero, axisTurn(0, 1, 0, 90)}};
        spin.switches = {{0, L"左足ＩＫ", false}, {0, L"右足ＩＫ", false}};
        poseMmd(read(spin), rest, 0.f, pose);
        const auto shoulders = minus(pose.place[at(MmdJoint::leftArm)], pose.place[at(MmdJoint::rightArm)]);
        const auto restShoulders = minus(restAt(MmdJoint::leftArm), restAt(MmdJoint::rightArm));
        check(std::abs(degreesBetween(shoulders, restShoulders) - 90.f) < 1.f, "the waist turns the upper body");
        const auto upperLeg = minus(pose.place[at(MmdJoint::leftKnee)], pose.place[at(MmdJoint::leftHip)]);
        const auto lowerLeg = minus(pose.place[at(MmdJoint::leftAnkle)], pose.place[at(MmdJoint::leftKnee)]);
        check(degreesBetween(upperLeg, minus(restAt(MmdJoint::leftKnee), restAt(MmdJoint::leftHip))) < .5f &&
                  degreesBetween(lowerLeg, minus(restAt(MmdJoint::leftAnkle), restAt(MmdJoint::leftKnee))) < .5f,
              "the waist cancel keeps the legs their own way");
    }
    {
        // A hand's grip curls each joint of every finger but the thumb; a finger's grip curls that finger alone.
        const auto segmentWay = [&](const MmdPose& p, unsigned digit, unsigned joint) {
            return minus(p.place[at(mmdFinger(1, digit, joint + 1))], p.place[at(mmdFinger(1, digit, joint))]);
        };
        const auto restWay = [&](unsigned digit, unsigned joint) {
            return minus(restAt(mmdFinger(1, digit, joint + 1)), restAt(mmdFinger(1, digit, joint)));
        };
        Vmd fist;
        fist.bones = {{L"右手握り", 0, zero, axisTurn(0, 0, -1, 40)}};
        const auto gripped = read(fist);
        check(!gripped.grips[6].empty(), "a hand's grip is read");
        check(!mmdHasBody(gripped), "a grip alone is no one to play, as a twist alone is not");
        poseMmd(gripped, rest, 0.f, pose);
        const auto relative = [&](unsigned digit, unsigned joint) {
            // Each segment's turn against the one before it, so the curl of every joint shows.
            const auto before = joint ? segmentWay(pose, digit, joint - 1) : minus(pose.place[at(mmdFinger(1, digit, 0))], pose.place[at(MmdJoint::rightWrist)]);
            const auto restBefore = joint ? restWay(digit, joint - 1) : minus(restAt(mmdFinger(1, digit, 0)), restAt(MmdJoint::rightWrist));
            return degreesBetween(segmentWay(pose, digit, joint), before) - degreesBetween(restWay(digit, joint), restBefore);
        };
        std::printf("a 40 degree grip curls the index finger %.1f, %.1f and %.1f degrees more at its joints\n", relative(1, 0), relative(1, 1),
                    relative(1, 2));
        check(relative(1, 1) > 30.f && relative(1, 2) > 30.f && relative(4, 1) > 30.f, "a hand's grip curls the fingers");
        check(degreesBetween(segmentWay(pose, 0, 1), restWay(0, 1)) < .5f, "a hand's grip leaves the thumb");
        Vmd point;
        point.bones = {{L"右中指握", 0, zero, axisTurn(0, 0, -1, 40)}};
        poseMmd(read(point), rest, 0.f, pose);
        check(degreesBetween(segmentWay(pose, 2, 1), restWay(2, 1)) > 30.f && degreesBetween(segmentWay(pose, 1, 1), restWay(1, 1)) < .5f,
              "a finger's grip curls that finger alone");
        Vmd shortName;
        shortName.bones = {{L"右薬握り", 0, zero, axisTurn(0, 0, -1, 40)}};
        check(!read(shortName).grips[6 + 1 + 3].empty(), "a finger's grip is read under its short name too");
    }

    // ---- Faces ------------------------------------------------------------------------------------
    {
        Vmd vmd;
        vmd.bones = {{L"上半身", 0, zero, identity}};
        vmd.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"あ", 20, 0}, {L"まばたき", 40, 0}, {L"まばたき", 43, 1}, {L"まばたき", 46, 0}};
        const auto cues = mmdFaces(read(vmd));
        const FaceCue* mouth = nullptr;
        const FaceCue* eyes = nullptr;
        for (const auto& cue : cues) {
            if (cue.face == "mouth open") mouth = &cue;
            if (cue.face == "eyes closed") eyes = &cue;
        }
        check(cues.size() == 2 && mouth && eyes, "a vowel and a blink make two face blocks");
        if (mouth) {
            std::printf("mouth: %.2f s for %.2f s at %.2f, fades %.2f / %.2f s\n", mouth->start, mouth->length, mouth->strength, mouth->fadeIn, mouth->fadeOut);
            check(mouth->strength > .95f && mouth->start < .1f && mouth->length > .5f && mouth->length < .8f, "the mouth block spans the vowel");
            check(mouth->fadeIn > .2f && mouth->fadeOut > .2f, "the mouth block fades as the vowel does");
        }
        if (eyes) check(std::abs(eyes->start - 39.f / 30.f) < .05f && eyes->length < .4f, "the blink block sits on the blink");
        // A long lip sync lets its smaller bends go until it fits what a pack holds.
        Vmd talk;
        talk.bones = {{L"上半身", 0, zero, identity}};
        for (std::uint32_t frame = 0; frame < 30 * 600; frame += 6) talk.morphs.push_back({L"あ", frame, (frame / 6) % 2 ? 1.f : 0.f});
        const auto many = mmdFaces(read(talk));
        check(!many.empty() && many.size() <= 1500, "ten minutes of lip sync stays within what a pack holds");

        // Blocks follow the morph's own curve: a half blink held, full blinks, a slow close. Their sum, in straight
        // fades, is the morph's line within a few hundredths - never a long block held at the curve's peak.
        Vmd eyelids;
        eyelids.bones = {{L"上半身", 0, zero, identity}};
        const std::pair<std::uint32_t, float> keys[]{{0, 1.f}, {40, 1.f}, {44, .31f}, {77, .52f}, {86, .52f}, {92, .23f}, {124, 1.f},
                                                    {127, 1.f}, {160, .49f}, {261, 1.f}, {264, .1f}, {380, .13f}, {384, .86f}, {427, 0.f}};
        for (const auto& [frame, value] : keys) eyelids.morphs.push_back({L"まばたき", frame, value});
        const auto halfShut = read(eyelids);
        Pack shown;
        for (const auto& cue : mmdFaces(halfShut)) {
            Expression e;
            e.face = cue.face;
            e.start = cue.start;
            e.length = cue.length;
            e.strength = cue.strength;
            e.fadeIn = cue.fadeIn;
            e.fadeOut = cue.fadeOut;
            e.easeIn = e.easeOut = Expression::Ease::linear;
            shown.expressions.push_back(e);
        }
        float worstOff = 0.f;
        for (std::uint32_t frame = 0; frame <= 427; ++frame) {
            float sum = 0.f;
            for (const auto& e : shown.expressions) sum += e.weightAt(frame / 30.f);
            const auto& track = halfShut.expressions[static_cast<std::size_t>(MmdExpression::blink)];
            const auto after = std::upper_bound(track.begin(), track.end(), float(frame), [](float t, const auto& k) { return t < k.first; });
            float want = after == track.begin() ? track.front().second : after == track.end() ? track.back().second : 0.f;
            if (after != track.begin() && after != track.end()) {
                const auto& before = *std::prev(after);
                want = before.second + (after->second - before.second) * (frame - before.first) / float(after->first - before.first);
            }
            worstOff = (std::max)(worstOff, std::abs(sum - want));
        }
        std::printf("eyelids: %zu blocks, at most %.3f off the morph's curve\n", shown.expressions.size(), worstOff);
        check(worstOff < .04f, "face blocks add up to the morph's own curve");

        // An eye smile is a smile, not closed eyes: the happy face's eyes.
        Vmd smiling;
        smiling.bones = {{L"上半身", 0, zero, identity}};
        smiling.morphs = {{L"笑い", 0, 0}, {L"笑い", 15, 1}, {L"笑い", 45, 0}};
        const auto smiles = mmdFaces(read(smiling));
        check(!smiles.empty() && std::all_of(smiles.begin(), smiles.end(), [](const FaceCue& c) { return c.face == "happy" && c.part == "eyes"; }),
              "an eye smile makes the happy face's eyes alone");

        // Each morph moves its own part of the face, as on the MMD model, at the morph's own strength: a smirk (にやり) the
        // smug face's mouth, the brows of a smile (にこり) and angry brows (怒り) the happy and anger faces' brows, a
        // smiling mouth (ω) the happy face's mouth. A smirk held through a whole dance once put the game's whole smug
        // face - cheeks pushed up, brows drawn in - on the dancer from start to end, as two crossing 100% blocks.
        Vmd parts;
        parts.bones = {{L"上半身", 0, zero, identity}, {L"上半身", 90, zero, identity}};
        parts.morphs = {{L"にやり", 0, 1},
                        {L"にこり", 0, 0}, {L"にこり", 30, .6f}, {L"にこり", 60, 0},
                        {L"怒り", 0, 0}, {L"怒り", 30, 1}, {L"怒り", 60, 0},
                        {L"ω", 0, 0}, {L"ω", 30, .5f}, {L"ω", 60, 0}};
        const auto partCues = mmdFaces(read(parts));
        const auto cuesOf = [&](const char* face, const char* part) {
            std::vector<FaceCue> found;
            for (const auto& cue : partCues)
                if (cue.face == face && cue.part == part) found.push_back(cue);
            return found;
        };
        const auto strongest = [](const std::vector<FaceCue>& found) {
            float most = 0.f;
            for (const auto& cue : found) most = (std::max)(most, cue.strength);
            return most;
        };
        const auto smirk = cuesOf("smug", "mouth");
        if (!smirk.empty())
            std::printf("smirk held: %zu block, %.2f s for %.2f s at %.2f, fades %.2f / %.2f s\n", smirk.size(), smirk[0].start, smirk[0].length,
                        smirk[0].strength, smirk[0].fadeIn, smirk[0].fadeOut);
        check(smirk.size() == 1 && smirk[0].strength > .99f && smirk[0].start == 0.f && smirk[0].fadeIn == 0.f && smirk[0].fadeOut == 0.f &&
              std::abs(smirk[0].length - 91.f / 30.f) < 1e-3f, "a smirk held through the dance is one block of the smug face's mouth");
        check(cuesOf("smug", "").empty() && cuesOf("happy", "").empty() && cuesOf("anger", "").empty(), "no morph puts a whole expression on the face");
        check(std::abs(strongest(cuesOf("happy", "brows")) - .6f) < .01f, "smiling brows are the happy face's brows, as strong as the morph");
        check(strongest(cuesOf("anger", "brows")) > .99f, "angry brows are the anger face's brows, at the morph's full strength");
        check(std::abs(strongest(cuesOf("happy", "mouth")) - .5f) < .01f, "a smiling mouth is the happy face's mouth");

        // A morph held between a rise and a fall is one block held between its fades.
        Vmd held;
        held.bones = parts.bones;
        held.morphs = {{L"まばたき", 0, 0}, {L"まばたき", 10, .7f}, {L"まばたき", 50, .7f}, {L"まばたき", 60, 0}};
        const auto heldCues = mmdFaces(read(held));
        check(heldCues.size() == 1 && std::abs(heldCues[0].strength - .7f) < 1e-3f && std::abs(heldCues[0].start) < 1e-3f &&
              std::abs(heldCues[0].length - 2.f) < 1e-3f && std::abs(heldCues[0].fadeIn - 1.f / 3.f) < 1e-3f &&
              std::abs(heldCues[0].fadeOut - 1.f / 3.f) < 1e-3f, "a morph held between a rise and a fall is one block");
    }

    // ---- The camera ----------------------------------------------------------------------------
    {
        Vmd vmd;
        vmd.shots = {{0, -45, {0, 10, 0}, {0, 0, 0}, 30}, {30, -45, {0, 10, 0}, {0, 3.14159265f / 2.f, 0}, 30},
                     {60, -20, {0, 12, 0}, {0, 0, 0}, 40}, {61, -20, {5, 12, 0}, {0, 0, 0}, 40}};
        const auto motion = read(vmd);
        check(motion.camera.size() == 4 && !mmdHasBody(motion), "camera keys are read, and a camera is not a body");
        const auto front = mmdCameraView(sampleMmdCamera(motion.camera, 0.f));
        check(distance(front.eye, {0, 10, -45}) < 1e-3f && std::abs(front.forward[2] - 1.f) < 1e-4f, "MMD's camera looks at the model from in front");
        const auto side = mmdCameraView(sampleMmdCamera(motion.camera, 30.f));
        check(distance(side.eye, {45, 10, 0}) < 1e-2f, "a quarter turn of heading puts the camera at the model's left");
        const auto halfway = sampleMmdCamera(motion.camera, 15.f);
        check(std::abs(halfway.rotation[1] - 3.14159265f / 4.f) < 1e-3f, "the camera turns smoothly between keys");
        const auto during = sampleMmdCamera(motion.camera, 60.5f);
        check(std::abs(during.target[0]) < 1e-4f, "keys one frame apart cut instead of sweeping");
        check(std::abs(sampleMmdCamera(motion.camera, 45.f).fieldOfView - 35.f) < .1f, "the field of view eases between keys");

        // A camera's curves are stored in another order than a bone's: an ease-in on its distance alone.
        Vmd easedShot;
        easedShot.shots = {{0, -10, {0, 0, 0}, {0, 0, 0}, 30}, {30, -40, {30, 0, 0}, {0, 0, 0}, 30}};
        easedShot.shots[1].curves[4] = {127, 0, 127, 127};
        const auto easedCamera = sampleMmdCamera(read(easedShot).camera, 15.f);
        std::printf("eased camera at the middle: distance %.2f, target x %.2f\n", easedCamera.distance, easedCamera.target[0]);
        check(easedCamera.distance > -14.f && easedCamera.distance < -12.f, "an ease-in on the camera's distance holds it back");
        check(std::abs(easedCamera.target[0] - 15.f) < .1f, "the camera's target keeps its own curve");

        // Pitch: a positive pitch puts the eye under its target, looking up.
        Vmd pitched;
        pitched.shots = {{0, -45, {0, 10, 0}, {.5f, 0, 0}, 30}};
        const auto under = mmdCameraView(read(pitched).camera[0]);
        check(under.eye[1] < 10.f && under.forward[1] > 0.f, "a positive pitch looks up from below");
    }

    // ---- A shot laid over a character --------------------------------------------------------------
    {
        poseMmd(MmdMotion{}, rest, 0.f, pose);
        const auto& leftHip = pose.place[at(MmdJoint::leftHip)];
        const auto& rightHip = pose.place[at(MmdJoint::rightHip)];
        const V3 sourceHips{(leftHip[0] + rightHip[0]) * .5f, (leftHip[1] + rightHip[1]) * .5f, (leftHip[2] + rightHip[2]) * .5f};
        const V3 sourceChest = pose.place[at(MmdJoint::upperBody2)], sourceNeck = pose.place[at(MmdJoint::neck)];
        const V3 sourceHead = pose.place[at(MmdJoint::head)];
        // A character of MMD's own proportions where the source stands, then one with a trunk 15% longer, standing 3 m
        // away.
        const auto marksFor = [&](float trunk, const V3& standing) {
            const auto body = [&](const V3& at, float stretch) {
                return V3{at[0] * .08f + standing[0], (sourceHips[1] + (at[1] - sourceHips[1]) * stretch) * .08f + standing[1],
                          at[2] * .08f + standing[2]};
            };
            const float upper = .08f * trunk;
            return std::vector<MmdMark>{{{sourceHips[0], 0, sourceHips[2]}, body({sourceHips[0], 0, sourceHips[2]}, 1.f), .08f},
                                        {sourceHips, body(sourceHips, 1.f), .08f},
                                        {sourceChest, body(sourceChest, trunk), upper},
                                        {sourceNeck, body(sourceNeck, trunk), upper},
                                        {sourceHead, body(sourceHead, trunk), upper}};
        };
        const auto offLine = [](const MmdView& view, const V3& point) {
            const auto relative = minus(point, view.eye);
            const float along = relative[0] * view.forward[0] + relative[1] * view.forward[1] + relative[2] * view.forward[2];
            const V3 nearest{view.eye[0] + view.forward[0] * along, view.eye[1] + view.forward[1] * along, view.eye[2] + view.forward[2] * along};
            return distance(point, nearest);
        };
        MmdCameraKey closeUp;
        closeUp.target = sourceHead;
        closeUp.distance = -25.f;  // 2 m: every variant below stays clear of the game's fade zone
        closeUp.fieldOfView = 30.f;
        MmdView same, taller, wider, further;
        const auto own = marksFor(1.f, {0, 0, 0});
        check(mmdShotOnBody(closeUp, own, 30.f, 1.f, same), "a shot lays over a character");
        const auto raw = mmdCameraView(closeUp);
        check(distance(same.eye, {raw.eye[0] * .08f, raw.eye[1] * .08f, raw.eye[2] * .08f}) < .01f,
              "on MMD's own proportions, through MMD's lens, a shot is MMD's own at 8 cm a unit");
        const auto tall = marksFor(1.15f, {3, 0, 0});
        check(mmdShotOnBody(closeUp, tall, 30.f, 1.f, taller), "a shot lays over a taller character");
        std::printf("close-up on a longer trunk: the head %.1f cm off the view line\n", offLine(taller, tall[4].body) * 100.f);
        check(offLine(taller, tall[4].body) < .01f, "a close-up stays on the face whatever the proportions");
        const float sameDistance = distance(same.eye, own[4].body), tallDistance = distance(taller.eye, tall[4].body);
        check(std::abs(tallDistance / sameDistance - 1.15f) < .05f, "the camera stands as far off as the character's size asks");
        check(mmdShotOnBody(closeUp, own, 45.f, 1.f, wider), "a shot lays over a character through a wider lens");
        const float lens = std::tan(15.f * 3.14159265f / 180.f) / std::tan(22.5f * 3.14159265f / 180.f);
        check(std::abs(distance(wider.eye, own[4].body) / sameDistance - lens) < .02f, "a wider game lens brings the camera nearer");
        check(mmdShotOnBody(closeUp, own, 30.f, 2.f, further) && std::abs(distance(further.eye, own[4].body) / sameDistance - 2.f) < .02f,
              "the camera's distance setting moves it further");
        MmdCameraKey wide;
        wide.target = sourceHips;
        wide.distance = -45.f;
        MmdView full;
        check(mmdShotOnBody(wide, tall, 30.f, 1.f, full) && offLine(full, tall[1].body) < .01f, "a full shot stays on the hips");
        check(!mmdShotOnBody(closeUp, {}, 30.f, 1.f, full), "a shot needs landmarks");
        // A 6 degree lens close on the face, as an MMD close-up of a detail: through the game's 45 degrees it would mean
        // standing 12 cm off, inside where the game draws. It stays at the nearest the game draws, on the face.
        MmdCameraKey detail;
        detail.target = sourceHead;
        detail.distance = -8.8f;
        detail.fieldOfView = 6.f;
        MmdView tight;
        check(mmdShotOnBody(detail, own, 45.f, 1.f, tight) && std::abs(distance(tight.eye, own[4].body) - mmdNearestShot) < .02f &&
                  offLine(tight, own[4].body) < .01f,
              "a close-up tighter than the game's lens can go stays at the nearest the game draws");
        // Each of them, to the bit, as before the correction of MMD cameras was written.
        pinShot("same", same);
        pinShot("taller", taller);
        pinShot("wider", wider);
        pinShot("further", further);
        pinShot("full", full);
        pinShot("tight", tight);
        // And one that is neither level nor from in front, through another lens, on the longer trunk: pitched, turned
        // and rolled, so no part of its direction or its up is a round number.
        MmdCameraKey turned = closeUp;
        turned.rotation = {.3f, 1.1f, .2f};
        turned.fieldOfView = 22.f;
        MmdView askew;
        check(mmdShotOnBody(turned, tall, 45.f, 1.3f, askew), "a pitched, turned and rolled shot lays over a character");
        pinShot("askew", askew);
        // Where the game is kept from hiding characters the camera comes close to, the same detail may come as near as it
        // is told: 0.3 m here, as a placed shot may. Told the usual metre it is the shot above to the bit, and so it is
        // told anything that is no distance.
        MmdView nearer;
        check(mmdShotOnBody(detail, own, 45.f, 1.f, nearer, .3f) && std::abs(distance(nearer.eye, own[4].body) - .3f) < .02f &&
                  offLine(nearer, own[4].body) < .01f,
              "told it may, a close-up comes as near as 0.3 m and stays on the face");
        std::printf("a 6 degree close-up through the game's 45: %.3f m from the head as made, %.3f m where close characters are kept drawn\n",
                    distance(tight.eye, own[4].body), distance(nearer.eye, own[4].body));
        for (const float told : {mmdNearestShot, 0.f, -1.f, 1000.f, std::numeric_limits<float>::quiet_NaN()}) {
            MmdView usual;
            check(mmdShotOnBody(detail, own, 45.f, 1.f, usual, told) && shotBits(usual) == shotBits(tight),
                  "told the usual nearest, or nonsense, a close-up keeps the usual metre to the bit");
        }
    }

    // ---- The importer -------------------------------------------------------------------------
    const auto folder = std::filesystem::temp_directory_path() / L"faps-mmd-tests";
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder, ignored);
    {
        Vmd body;
        body.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {0, -2, 0}, identity}, {L"左足ＩＫ", 0, zero, identity},
                      {L"右足ＩＫ", 0, zero, identity}, {L"左腕", 15, zero, axisTurn(0, 0, 1, 40)}};
        body.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"あ", 20, 0}};
        write(folder / L"squat.vmd", body.bytes());
        Vmd faces;
        faces.morphs = body.morphs;
        write(folder / L"faces.vmd", faces.bytes());
        Vmd camera;
        camera.shots = {{0, -45, {0, 10, 0}, {0, 0, 0}, 30}, {90, -30, {0, 12, 0}, {0, .5f, 0}, 30}};
        write(folder / L"camera.vmd", camera.bytes());
        Vmd prop;
        prop.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {1, 0, 0}, identity}};
        write(folder / L"prop.vmd", prop.bytes());
        const std::string vpd = "Vocaloid Pose Data file\r\n\r\nmodel.osm;\r\n2;\r\n\r\nBone0{" + sjis(L"左腕") +
            "\r\n  0.000000,0.000000,0.000000;\r\n  0.000000,0.000000,0.258819,0.965926;\r\n}\r\n\r\nBone1{" + sjis(L"右ひじ") +
            "\r\n  0.000000,0.000000,0.000000;\r\n  0.000000,0.500000,0.000000,0.866025;\r\n}\r\n";
        write(folder / L"pose.vpd", std::vector<unsigned char>(vpd.begin(), vpd.end()));

        check(isMotionFile(L"A.VMD") && isMotionFile(L"b.vpd"), "VMD and VPD files are motion files");
        // Names garbled by a zip unpacked on a Western Windows, read back; real names kept.
        check(mmdName(L"C:/MMD/ëEÄΦâOü[.vpd") == u8"右手グー", "a garbled Japanese name reads back");
        check(mmdName(L"C:/MMD/ëEÄΦâOü[.vpd", true) == u8"右手グー.vpd", "with its extension");
        check(mmdName(L"C:/MMD/右手グー.vpd") == u8"右手グー", "a Japanese name is kept");
        check(mmdName(L"C:/MMD/Elyas.vmd") == "Elyas", "a plain name is kept");
        check(mmdName(L"C:/MMD/Château Pâtisserie.vmd") == u8"Château Pâtisserie", "a French name is kept");
        check(mmdName(L"C:/MMD/Señor Señora.vmd") == u8"Señor Señora", "a Spanish name is kept");
        check(mmdName(L"C:/MMD/Größe.vmd") == u8"Größe", "a German name is kept");
        const auto squat = importMotion(folder / L"squat.vmd");
        check(squat.motions.size() == 1 && squat.error.empty(), "a VMD imports as one character");
        if (!squat.motions.empty()) {
            const auto& m = *squat.motions[0];
            std::printf("squat.vmd: %.2f s, %u frames, %d joints, leg %.3f m\n", m.duration(), m.frames, m.columns, m.leg);
            check(std::abs(m.duration() - 1.f) < .02f, "a VMD lasts to its last key at 30 frames a second");
            check(m.has[sPelvis] && m.has[sLThigh] && m.has[sLFoot] && m.has[sRUpperArm] && m.has[finger(0, 1, 0)], "the MMD skeleton maps onto every body slot");
            check(std::abs(m.leg - .774f) < .01f, "MMD units are 8 cm");
            check(m.name == "squat", "a VMD is named after its file");
            const auto drop = m.places[std::size_t(m.frames - 1) * sFingers + sPelvis][1] - m.places[sPelvis][1];
            check(std::abs(drop + .16f) < .01f, "the centre's 2-unit drop lowers the hips 16 cm");
            const auto feet = m.places[std::size_t(m.frames - 1) * sFingers + sLFoot][1] - m.places[sLFoot][1];
            check(std::abs(feet) < .005f, "the IK keeps the feet down through the squat");
        }
        check(squat.faces.size() == 1 && !squat.camera, "a VMD's own faces come with it");
        const auto facesOnly = importMotion(folder / L"faces.vmd");
        check(facesOnly.motions.empty() && facesOnly.faces.size() == 1 && facesOnly.error.find("face") != std::string::npos,
              "a face-only VMD has faces and says it has no body");
        const auto cameraOnly = importMotion(folder / L"camera.vmd");
        check(cameraOnly.motions.empty() && cameraOnly.camera && cameraOnly.error.find("camera") != std::string::npos,
              "a camera VMD is a camera, not a body");
        const auto propOnly = importMotion(folder / L"prop.vmd");
        check(propOnly.motions.empty() && !propOnly.camera && propOnly.faces.empty(), "a prop's motion is not taken for a body");
        const auto posed = importMotion(folder / L"pose.vpd");
        check(posed.motions.size() == 1 && posed.motions[0]->frames == 1, "a VPD imports as a single pose");

        // An imported motion keeps MMD's own space, 8 cm a unit, its axes and its ground: an MMD camera made for the dance
        // finds the body where it was made to.
        Vmd moved;
        moved.bones = {{L"センター", 0, {5, 0, -10}, identity}, {L"左足ＩＫ", 0, {5, 0, -10}, identity},
                       {L"右足ＩＫ", 0, {5, 0, -10}, identity}, {L"左腕", 0, zero, identity}};
        write(folder / L"moved.vmd", moved.bytes());
        const auto placed = importMotion(folder / L"moved.vmd");
        if (!placed.motions.empty()) {
            const auto& m = *placed.motions[0];
            const auto hips = (restAt(MmdJoint::leftHip)[1] + restAt(MmdJoint::rightHip)[1]) * .5f;
            const auto& pelvis = m.places[sPelvis];
            const auto& head = m.places[sHead];
            std::printf("moved.vmd: pelvis (%.3f, %.3f, %.3f), head (%.3f, %.3f, %.3f), yaw %.3f\n", pelvis[0], pelvis[1], pelvis[2],
                        head[0], head[1], head[2], m.yaw);
            check(std::abs(pelvis[0] - 5 * .08f) < .01f && std::abs(pelvis[2] - (-10 + restAt(MmdJoint::leftHip)[2]) * .08f) < .01f,
                  "an MMD motion's ground plan is MMD's, at 8 cm a unit");
            check(std::abs(pelvis[1] - hips * .08f) < .02f && std::abs(head[1] - restAt(MmdJoint::head)[1] * .08f) < .02f,
                  "an MMD motion's heights are MMD's, from its ground, within 2 cm");
            const float ground = mmdGroundOffset(m);
            std::printf("MMD's ground is %.1f mm from the motion's floor\n", ground * 1000.f);
            check(std::abs(pelvis[1] + ground - hips * .08f) < .002f && std::abs(head[1] + ground - restAt(MmdJoint::head)[1] * .08f) < .002f,
                  "for a dance on MMD's ground, MMD's heights are found again");
            Motion other = m;
            other.leg *= 1.1f;
            check(mmdGroundOffset(other) == 0.f, "a motion from anything else has no MMD ground");
            check(m.places[sLThigh][0] > m.places[sRThigh][0] && m.places[sLToe][2] < m.places[sLFoot][2],
                  "an MMD motion's axes are MMD's: left is +x, the toes point to -z");
        }
        check(!placed.motions.empty(), "a motion moved off MMD's centre imports");
    }

    // ---- Correcting a camera -----------------------------------------------------------------------
    // The pure parts of the player's correction of MMD cameras (game/stage.h, CameraCorrection): the floor a dance
    // really has, the chest landmark matched, and the height a camera's own close-ups ask for.
    {
        // The suites' dance, feet flat on MMD's ground: a slide to the dancer's left over four seconds.
        Vmd flat;
        for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
            flat.bones.push_back({bone, 0, zero, identity});
            flat.bones.push_back({bone, 120, {4, 0, 0}, identity});
        }
        flat.bones.push_back({L"上半身", 0, zero, identity});
        // The same with the feet tipped toes down through MMD's ground for a second of it: the importer takes the floor
        // from where the body rests, so this dance's floor is its toes' lowest, well under MMD's ground.
        Vmd tipped = flat;
        for (const wchar_t* bone : {L"左足ＩＫ", L"右足ＩＫ"}) {
            tipped.bones.push_back({bone, 10, {.33f, 0, 0}, axisTurn(1, 0, 0, -40)});
            tipped.bones.push_back({bone, 40, {1.33f, 0, 0}, axisTurn(1, 0, 0, -40)});
            tipped.bones.push_back({bone, 50, {1.67f, 0, 0}, identity});
        }
        // The same with the mother bone, and the whole model with it, two units down: a dance made on a lowered stage.
        Vmd lowered = flat;
        lowered.bones.push_back({L"全ての親", 0, {0, -2, 0}, identity});
        lowered.bones.push_back({L"全ての親", 120, {0, -2, 0}, identity});
        // And with the feet never still: both going up and down by half a metre all the way through.
        Vmd restless = flat;
        for (const wchar_t* bone : {L"左足ＩＫ", L"右足ＩＫ"})
            for (std::uint32_t frame = 5; frame < 120; frame += 5)
                restless.bones.push_back({bone, frame, {4.f * frame / 120.f, frame % 10 ? 6.f : 0.f, 0}, identity});
        // MMD's ground against a motion's floor as it really is: the head's height in MMD less its height in the motion.
        const auto really = [&](const Vmd& vmd, const Motion& m) {
            const auto source = read(vmd);
            MmdPose posed;
            poseMmd(source, mmdRest(source), 0.f, posed);
            return posed.place[at(MmdJoint::head)][1] * .08f - m.places[sHead][1];
        };
        const auto imported = [&](const Vmd& vmd, const wchar_t* name) {
            write(folder / name, vmd.bytes());
            const auto file = importMotion(folder / name);
            check(file.motions.size() == 1, "a dance for the camera's correction imports");
            return file.motions.empty() ? std::shared_ptr<const Motion>() : file.motions[0];
        };
        const auto flatMotion = imported(flat, L"flat.vmd"), tippedMotion = imported(tipped, L"tipped.vmd"),
                   loweredMotion = imported(lowered, L"lowered.vmd"), restlessMotion = imported(restless, L"restless.vmd");
        if (flatMotion && tippedMotion && loweredMotion && restlessMotion) {
            const float constant = mmdGroundOffset(*flatMotion);
            std::printf("MMD's ground against each dance's floor, mm - as it is / the one constant / as found from the planted ankles:\n"
                        "  feet flat %+.1f / %+.1f / %+.1f; toes tipped %+.1f / %+.1f / %+.1f; mother bone 2 units down %+.1f / %+.1f / %+.1f; "
                        "feet never still %+.1f / %+.1f / %+.1f\n",
                        really(flat, *flatMotion) * 1000.f, constant * 1000.f, mmdGroundOf(*flatMotion) * 1000.f, really(tipped, *tippedMotion) * 1000.f,
                        mmdGroundOffset(*tippedMotion) * 1000.f, mmdGroundOf(*tippedMotion) * 1000.f, really(lowered, *loweredMotion) * 1000.f,
                        mmdGroundOffset(*loweredMotion) * 1000.f, mmdGroundOf(*loweredMotion) * 1000.f, really(restless, *restlessMotion) * 1000.f,
                        mmdGroundOffset(*restlessMotion) * 1000.f, mmdGroundOf(*restlessMotion) * 1000.f);
            check(std::abs(mmdGroundOf(*flatMotion) - constant) < .001f && std::abs(really(flat, *flatMotion) - constant) < .002f,
                  "a dance on MMD's ground: the floor found is the one every dance was taken to have");
            // The fault: the constant is the same for the tipped dance, whose floor the importer put elsewhere.
            const float tippedBy = really(tipped, *tippedMotion) - mmdGroundOffset(*tippedMotion);
            check(mmdGroundOffset(*tippedMotion) == constant && tippedBy < -.05f, "the importer moves a dance's floor to its toes' lowest, and the constant does not follow");
            check(std::abs(mmdGroundOf(*tippedMotion) - really(tipped, *tippedMotion)) < .01f, "the planted ankles say where that dance's floor really is, within a centimetre");
            // What the estimate cannot see, said plainly: the whole model moved, feet and all, reads as a dance on MMD's
            // ground. That is what the player's own offset is for.
            check(really(lowered, *loweredMotion) - constant < -.1f && std::abs(mmdGroundOf(*loweredMotion) - constant) < .001f,
                  "a dance whose whole model was lowered reads as one on MMD's ground: the planted ankles cannot tell");
            check(mmdGroundOf(*restlessMotion) == mmdGroundOffset(*restlessMotion), "feet that are never still say nothing: the constant stands");
            // A dance of three quarters of an hour - the tipped one over and over - is read at frames spread through it,
            // and says the same as the short one; and one whose feet are still for its first tenth alone says nothing.
            {
                Motion longer = *tippedMotion;
                const auto once = tippedMotion->frames;
                longer.places.clear();
                for (int lap = 0; lap < 700; ++lap) longer.places.insert(longer.places.end(), tippedMotion->places.begin(), tippedMotion->places.end());
                longer.frames = once * 700;
                std::printf("a dance of %u frames, the tipped one over and over: found %+.1f mm, the short one %+.1f mm\n", longer.frames, mmdGroundOf(longer) * 1000.f,
                            mmdGroundOf(*tippedMotion) * 1000.f);
                check(longer.frames > 80000 && std::abs(mmdGroundOf(longer) - mmdGroundOf(*tippedMotion)) < .001f, "a very long dance's floor is found from frames spread through it");
                // From a tenth of the way in both feet go slowly up a metre, over and over.
                for (unsigned frame = longer.frames / 10; frame < longer.frames; ++frame)
                    for (const int slot : {sLFoot, sRFoot}) longer.places[std::size_t(frame) * sFingers + slot][1] += static_cast<float>(frame % 4000) * .00025f;
                check(mmdGroundOf(longer) == constant, "and with its feet still for a tenth of it alone, the constant stands");
            }
            // Out of bounds is no floor: planted ankles that would put MMD's ground more than half a metre under the floor.
            Motion carried = *flatMotion;
            for (auto& place : carried.places) place[1] += .7f;
            check(mmdGroundOf(carried) == mmdGroundOffset(carried) && mmdGroundOffset(carried) == constant, "a floor out of bounds is refused: the constant stands");
            Motion other = *tippedMotion;
            other.leg *= 1.1f;
            check(mmdGroundOf(other) == 0.f, "a motion from anything but an MMD file has no MMD ground to find");
            Motion empty = *flatMotion;
            empty.places.clear();
            check(mmdGroundOf(empty) == constant, "a motion with no places kept is not read past its end");

            // The landmarks. A character with the game's own woman's heights (hips 0.972 m, upper chest 1.316, neck
            // 1.555, head 1.668; legs 0.893), standing where the dancer stands at the dance's start.
            MotionSample sample;
            sampleMotion(*flatMotion, 0.f, sample);
            auto body = sample.place;
            const auto stand = [&](int slot, float height) { body[slot] = {sample.place[sPelvis][0], height, sample.place[sPelvis][2]}; };
            stand(sPelvis, .972f);
            stand(sSpine2, 1.316f);
            stand(sNeck, 1.555f);
            stand(sHead, 1.668f);
            const auto asImported = mmdBodyMarks(*flatMotion, sample.place, body, .893f, constant, false);
            const auto matched = mmdBodyMarks(*flatMotion, sample.place, body, .893f, constant, true);
            check(asImported.size() == 4 && matched.size() == 4, "a camera is laid over a body by four landmarks: ground, hips, chest and head");
            if (asImported.size() == 4 && matched.size() == 4) {
                const float sourceHead = asImported[3].source[1] * .08f, sourceChest = asImported[2].source[1] * .08f, sourceHips = asImported[1].source[1] * .08f;
                std::printf("the chest landmark: on the MMD body %.1f cm under the head joint; on the character %.1f cm under it as imported, %.1f cm "
                            "matched\n", (sourceHead - sourceChest) * 100.f, (1.668f - asImported[2].body[1]) * 100.f, (1.668f - matched[2].body[1]) * 100.f);
                check(std::abs(sourceHead - sourceChest - .126f) < .01f && std::abs(asImported[2].body[1] - 1.316f) < 1e-4f,
                      "as imported, the chest is the armpits on an MMD body and the middle of the chest on the game's");
                // Matched, it is as far up the character's spine as it is up the source's.
                const float share = (sourceChest - sourceHips) / (sourceHead - sourceHips);
                check(std::abs((matched[2].body[1] - .972f) / (1.668f - .972f) - share) < .01f, "matched, the chest is the same share of the way from hips to head on both");
                for (std::size_t i = 0; i < 4; ++i)
                    check(asImported[i].source == matched[i].source && asImported[i].scale == matched[i].scale && (i == 2 || asImported[i].body == matched[i].body),
                          "matching the chest moves that one landmark's place on the character and nothing else");
                // A skeleton with no neck joint has it at the hips: the share is then taken along hips, chest and head.
                auto neckless = body;
                neckless[sNeck] = neckless[sPelvis];
                const auto withoutNeck = mmdBodyMarks(*flatMotion, sample.place, neckless, .893f, constant, true);
                check(withoutNeck.size() == 4 && std::abs((withoutNeck[2].body[1] - .972f) / (1.668f - .972f) - share) < .01f,
                      "on a body without a neck joint the chest is matched all the same");
                // A level shot from in front whose line passes 7 cm under the MMD head joint, between chest and head.
                // In proportion (hips to head 49.3 cm on the MMD body, 69.6 on this one) it belongs 9.9 cm under the
                // character's. As imported it lands some 19 cm under; matched, where it belongs.
                const auto passes = [&](const std::vector<MmdMark>& marks, const V3& target) {
                    MmdCameraKey key;
                    key.target = target;
                    key.distance = -25.f;
                    key.fieldOfView = 30.f;
                    MmdView laid;
                    check(mmdShotOnBody(key, marks, 30.f, 1.f, laid), "a shot between chest and head lays over a character");
                    // The height of the view where it passes the character's head.
                    const float depth = (marks[3].body[0] - laid.eye[0]) * laid.forward[0] + (marks[3].body[1] - laid.eye[1]) * laid.forward[1] +
                                        (marks[3].body[2] - laid.eye[2]) * laid.forward[2];
                    return laid.eye[1] + laid.forward[1] * depth;
                };
                const V3 under{asImported[3].source[0], asImported[3].source[1] - .07f / .08f, asImported[3].source[2]};
                const float proportional = 1.668f - .07f * (1.668f - .972f) / (sourceHead - sourceHips);
                const float was = passes(asImported, under), is = passes(matched, under);
                std::printf("a line 7 cm under the MMD head joint: %.1f cm under the character's as imported, %.1f cm matched; %.1f cm in proportion\n",
                            (1.668f - was) * 100.f, (1.668f - is) * 100.f, (1.668f - proportional) * 100.f);
                check(1.668f - was > .17f && 1.668f - was < .22f, "as imported, a line 7 cm under the MMD head lands nearly 20 cm under the character's");
                check(std::abs(is - proportional) < .015f, "matched, it lands where it belongs between their chest and head");
                // And a point level with the head of another dancer, 1.6 m to the side: the head and the chest both answer
                // for it. As imported that pulled it down; matched, it stays level with the character's head.
                const V3 beside{asImported[3].source[0] + 20.f, asImported[3].source[1], asImported[3].source[2]};
                const float besideWas = passes(asImported, beside), besideIs = passes(matched, beside);
                std::printf("a line level with the head, 1.6 m to the side: %.1f cm under the character's head as imported, %.1f cm matched\n",
                            (1.668f - besideWas) * 100.f, (1.668f - besideIs) * 100.f);
                check(1.668f - besideWas > .06f && std::abs(1.668f - besideIs) < .02f, "beside the body, a line level with the head stays level with it once the chest is matched");
                // A shot on the head itself or on the hips was right before and is left where it was.
                const float headWas = passes(asImported, asImported[3].source), headIs = passes(matched, asImported[3].source);
                check(std::abs(headWas - 1.668f) < .005f && std::abs(headIs - 1.668f) < .005f, "a close-up on the head joint stays on it either way");

                // How much a shot is of them: most in the middle of the picture, next to nothing outside it, none behind.
                const auto of = [&](float aside, float distance, float turn = 0.f) {
                    MmdCameraKey key;
                    key.target = {asImported[3].source[0] + aside, asImported[3].source[1], asImported[3].source[2]};
                    key.distance = distance;
                    key.rotation = {0.f, turn, 0.f};
                    key.fieldOfView = 30.f;
                    return mmdShotShare(key, matched);
                };
                check(of(0.f, -25.f) > 20.f * of(5.f, -25.f) && of(5.f, -25.f) > 5.f * of(20.f, -25.f) && of(20.f, -25.f) > 0.f,
                      "a shot is of whoever is in the middle of it");
                check(of(0.f, 25.f) == 0.f, "and not at all of anyone behind the camera");
                float jump = 0.f;
                for (float aside = 0.f; aside < 12.f; aside += .01f) jump = (std::max)(jump, std::abs(of(aside + .01f, -25.f) / of(aside, -25.f) - 1.f));
                check(jump < .05f, "it changes smoothly as the camera pans");
            }

            // The lens a shot is filmed through when the game's can be set: its own.
            MmdCameraKey lens;
            const auto half = [](float degrees) { return std::tan(degrees * 3.14159265f / 360.f); };
            for (const float degrees : {5.f, 14.f, 30.f, 45.f, 100.f}) {
                lens.fieldOfView = degrees;
                check(std::abs(mmdOwnLens(lens, 5.f) - degrees) < 1e-3f, "a shot is filmed through its own field of view");
            }
            // Farther off than the game draws the world: from 40 m, with the same picture of what it looks at.
            lens.fieldOfView = 5.f;
            check(std::abs(half(mmdOwnLens(lens, 120.f)) * 40.f - half(5.f) * 120.f) < 1e-3f, "a camera very far off comes nearer behind a wider lens, with the same picture");
            // Without perspective: a long lens from farther off, as far as it may go.
            lens.fieldOfView = 30.f;
            lens.perspective = false;
            check(std::abs(half(mmdOwnLens(lens, 5.f)) * 4.f - half(30.f)) < 1e-4f, "a camera without perspective films through a lens four times as long");
            check(std::abs(half(mmdOwnLens(lens, 20.f)) * 2.f - half(30.f)) < 1e-4f, "or as long as 40 m allow");
            lens.perspective = true;
            lens.fieldOfView = std::numeric_limits<float>::quiet_NaN();
            check(std::isfinite(mmdOwnLens(lens, 5.f)) && mmdOwnLens(lens, std::numeric_limits<float>::quiet_NaN()) >= mmdLensLeast, "what is no number gives a lens all the same");
        }
    }

    // ---- Cameras in packs -------------------------------------------------------------------------
    {
        Pack pack;
        pack.id = "test";
        pack.name = "Camera test";
        pack.roles = {{"Dancer"}, {"Partner"}};
        pack.cameras.push_back({"shot.vmd", "Shot", 1, 2.f, 30.f, .5f, 1.5f});
        pack.cameras.push_back({"../escape.vmd", "Bad", 0, 0.f, 1.f, 0.f, 1.f});
        pack.tidy();
        check(pack.cameras.size() == 1, "a camera file outside the pack is dropped");
        Pack back;
        std::string error;
        check(readPackText(packText(pack), back, error), "a pack with a camera reads back");
        check(back.cameras.size() == 1 && back.cameras[0].file == "shot.vmd" && back.cameras[0].role == 1 &&
                  std::abs(back.cameras[0].distance - 1.5f) < 1e-4f && std::abs(back.cameras[0].in - .5f) < 1e-4f,
              "a camera keeps its file, character and timing");
        check(std::abs(back.duration() - 32.f) < 1e-3f, "a camera counts toward the pack's length");
        const auto packFolder = folder / L"pack";
        std::filesystem::create_directories(packFolder / L"cameras", ignored);
        std::filesystem::copy_file(folder / L"camera.vmd", packFolder / L"cameras" / L"shot.vmd", ignored);
        check(savePack(packFolder, back, error), "a pack with a camera saves");
        const auto shared = folder / L"shared.fapspack";
        check(exportPack(packFolder, back, shared, error), "a pack with a camera exports");
        const auto library = folder / L"library";
        std::filesystem::create_directories(library, ignored);
        const auto installed = installPack(shared, library, error);
        check(!installed.empty() && std::filesystem::exists(installed / L"cameras" / L"shot.vmd"), "an installed pack brings its camera");
    }
    std::filesystem::remove_all(folder, ignored);

    // ---- Real files, when given -----------------------------------------------------------------
    unsigned bodies = 0, poses = 0, cameras = 0, faceFiles = 0, refused = 0;
    for (int i = 1; i < argc; ++i) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(argv[i], ignored)) {
            if (!entry.is_regular_file() || !isMotionFile(entry.path())) continue;
            const auto type = entry.path().extension().wstring();
            if (_wcsicmp(type.c_str(), L".vmd") != 0 && _wcsicmp(type.c_str(), L".vpd") != 0) continue;
            const auto result = importMotion(entry.path());
            if (!result.motions.empty()) (result.motions[0]->frames == 1 ? poses : bodies)++;
            else if (result.camera) ++cameras;
            else if (!result.faces.empty()) ++faceFiles;
            else ++refused;
            for (const auto& motion : result.motions)
                check(motion->frames > 0 && motion->leg > 0.f, "a real MMD motion has timing and size");
        }
    }
    if (argc > 1) std::printf("real files: %u motions, %u poses, %u cameras, %u face files, %u refused\n", bodies, poses, cameras, faceFiles, refused);

    // ---- Damaged files ----------------------------------------------------------------------------
    // Thousands of broken copies of a dance with a camera and faces, and of a pose: bytes flipped, overwritten, cut
    // short, counts made huge. Each is refused with a reason or read into finite, sane values - never a crash, a hang
    // or an enormous allocation.
    {
        Vmd whole;
        whole.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {1, -2, 3}, axisTurn(0, 1, 0, 40)},
                       {L"左腕", 10, zero, axisTurn(0, 0, 1, 30)}, {L"右足ＩＫ", 5, {0, 1, 0}, identity}, {L"左人指１", 0, zero, axisTurn(0, 0, 1, 50)}};
        whole.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"まばたき", 20, .5f}};
        whole.shots = {{0, -30, {0, 10, 0}, {0, 0, 0}, 30}, {1, -12, {0, 15, 0}, {.1f, .2f, 0}, 25}, {40, -40, {0, 9, 0}, {0, 1, 0}, 40}};
        const auto clean = whole.bytes();
        const std::string pose = "Vocaloid Pose Data file\r\n\r\nmodel.osm;\r\n2;\r\n\r\nBone0{" + sjis(L"左腕") +
            "\r\n  0.000000,0.000000,0.000000;\r\n  0.000000,0.000000,0.258819,0.965926;\r\n}\r\n\r\nBone1{" + sjis(L"右人指１") +
            "\r\n  0.000000,0.000000,0.000000;\r\n  0.000000,0.500000,0.000000,0.866025;\r\n}\r\n";
        const std::vector<unsigned char> cleanPose(pose.begin(), pose.end());
        std::uint32_t seed = 12345;
        const auto next = [&] {
            seed = seed * 1664525u + 1013904223u;
            return seed >> 8;
        };
        int refused = 0, read = 0, insane = 0;
        const auto started = std::chrono::steady_clock::now();
        for (int round = 0; round < 4000; ++round) {
            const bool isPose = round % 4 == 3;
            auto bytes = isPose ? cleanPose : clean;
            const int edits = 1 + static_cast<int>(next() % 4);
            for (int e = 0; e < edits && !bytes.empty(); ++e) {
                const auto at = next() % bytes.size();
                switch (next() % 5) {
                case 0: bytes[at] ^= static_cast<unsigned char>(1u << (next() % 8)); break;
                case 1: bytes[at] = static_cast<unsigned char>(next()); break;
                case 2: bytes.resize(at); break;
                case 3:  // a count or frame made huge
                    for (std::size_t k = 0; k < 4 && at + k < bytes.size(); ++k) bytes[at + k] = 0xff;
                    break;
                default:  // a float made NaN or infinite
                    if (at + 4 <= bytes.size()) {
                        const float bad = next() % 2 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
                        std::memcpy(&bytes[at], &bad, 4);
                    }
                }
            }
            try {
                const auto motion = readMmd(bytes, isPose);
                ++read;
                const auto last = mmdLastFrame(motion);
                bool sane = last <= 108000u;
                (void)mmdHasBody(motion);
                (void)mmdOverlayParts(motion);
                for (const auto& cue : mmdFaces(motion))
                    sane = sane && std::isfinite(cue.start) && std::isfinite(cue.length) && std::isfinite(cue.strength) && cue.length >= 0.f;
                const auto rest = mmdRest(motion);
                MmdPose posed;
                for (const float frame : {0.f, static_cast<float>(last) * .5f, static_cast<float>(last)}) {
                    poseMmd(motion, rest, frame, posed);
                    for (const auto& turn : posed.turn) sane = sane && std::all_of(turn.begin(), turn.end(), [](float x) { return std::isfinite(x); });
                    for (const auto& place : posed.place) sane = sane && std::all_of(place.begin(), place.end(), [](float x) { return std::isfinite(x); });
                    if (!motion.camera.empty()) {
                        const auto key = sampleMmdCamera(motion.camera, frame);
                        const auto view = mmdCameraView(key);
                        (void)mmdShotAt(motion.camera, frame);
                        sane = sane && std::all_of(view.eye.begin(), view.eye.end(), [](float x) { return std::isfinite(x); });
                    }
                }
                if (!sane) ++insane;
            } catch (const std::exception&) {
                ++refused;
            }
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        std::printf("damaged files: %d read, %d refused, %d with bad values, %.2f s\n", read, refused, insane, seconds);
        check(insane == 0, "a damaged file is refused or read into sane values");
        check(read > 100 && refused > 100, "the damage was both harmless and fatal, as it comes");
        check(seconds < 60., "damaged files are dealt with quickly");
    }
    if (failures) std::printf("%d checks failed\n", failures);
    else std::printf("MMD checks passed\n");
    return failures ? 1 : 0;
}
