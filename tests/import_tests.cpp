// Files as people export them from Blender, and a few written by hand (tests/samples/import, each one's making in the
// README there): the ways an export used to come in reversed, mis-limbed or lying down, each beside a twin that always
// came in right and must go on doing so. import_tests.exe <samples folder>
//
// Every sample is the same simple character, and most play the same three poses half a second apart:
//   0 s    its rest pose, a T
//   0.5 s  LEFT arm up, right arm and RIGHT knee forward, hips turned 30 degrees to its left
//   1 s    kneeling: leaning 25 degrees forward, shins and toes pointing back
// (the others say what they play). Each check measures where the limbs point and the trunk faces against where they
// were posed.
#include "../core/motion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok    " : "FAILED", what.c_str());
    if (!ok) ++failures;
}

// The notes a player is given, word for word.
const std::string restWorkedFbx = "The FBX holds no rest pose, so one was worked out from its frames.";
const std::string restWorkedGltf = "The glTF holds no rest pose, so one was worked out from its frames.";
const std::string restBuiltFbx = "The FBX holds no rest pose, so one was worked out from the skeleton's own shape, standing as a person does: "
                                 "arms and legs point as they were posed, the back, neck, shoulders and feet may sit off. Export GLB, or "
                                 "select the mesh with the armature.";
const std::string restBuiltGltf = "The glTF holds no rest pose, so one was worked out from the skeleton's own shape, standing as a person does: "
                                  "arms and legs point as they were posed, the back, neck, shoulders and feet may sit off. Export it with its mesh.";
const std::string restLostGltf = "The glTF holds no rest pose and no frame of it stands straight, so the body may lean or turn. Export it with "
                                 "its mesh.";
const std::string mirrored = "The skeleton is mirrored: its left bones are on its right. It plays as the bones are named.";
const std::string stoodUp = "The scene lay flat, as a Z-up export does, and was stood up. In Blender's glTF export keep +Y Up ticked; "
                            "lay a character down with its bones, not the armature object.";
const std::string neverMoves = "The animation never leaves its rest pose, so nothing moves. In Blender, export in Pose Position, not Rest "
                               "Position, and bake or sample IK keys.";
const std::string keysOutside = "The animation only keys bones outside the body, so the limbs keep their rest pose. In Blender's glTF "
                                "export, keep Sampling Animations on.";

// What is measured of a pose: where the eight long bones point, and which way the pelvis, its top, the chest and the
// head face. Body axes: +X the character's left, +Y up, -Z forward.
enum Part { lUpperArm, lForearm, rUpperArm, rForearm, lThigh, lShin, rThigh, rShin, pelvisAhead, pelvisUp, chestAhead, headAhead, partCount };
constexpr int limbCount = pelvisAhead;
struct Measured { int slot; Vec3 reference; };  // the joint whose turn says it, and where the part points in the reference stance
const Measured measured[partCount] = {
    {sLUpperArm, {1, 0, 0}}, {sLForearm, {1, 0, 0}}, {sRUpperArm, {-1, 0, 0}}, {sRForearm, {-1, 0, 0}},
    {sLThigh, {0, -1, 0}}, {sLCalf, {0, -1, 0}}, {sRThigh, {0, -1, 0}}, {sRCalf, {0, -1, 0}},
    {sPelvis, {0, 0, -1}}, {sPelvis, {0, 1, 0}}, {sSpine2, {0, 0, -1}}, {sHead, {0, 0, -1}}};
using Pose = std::array<Vec3, partCount>;
// As Blender showed them when the samples were made (its own numbers, five places).
const Pose rest{{{.99727f, 0, .07387f}, {.99705f, 0, -.0767f}, {-.99727f, 0, .07387f}, {-.99705f, 0, -.0767f},
                 {0, -.99887f, -.04757f}, {0, -.99875f, .04994f}, {0, -.99887f, -.04757f}, {0, -.99875f, .04994f},
                 {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, {0, 0, -1}}};
const Pose armUp{{{.14762f, .98414f, -.09841f}, {0, .94386f, -.33035f}, {-.26833f, -.35777f, -.89443f}, {.18814f, .28222f, -.94072f},
                  {.02378f, -.99887f, -.04119f}, {-.02497f, -.99875f, .04325f}, {-.09397f, -.32889f, -.93968f}, {0, -.98894f, .14834f},
                  {.5f, 0, -.86603f}, {0, 1, 0}, {.5f, 0, -.86603f}, {.5f, 0, -.86603f}}};
const Pose kneeling{{{.2519f, -.60455f, -.75569f}, {0, -.28735f, -.95783f}, {-.25482f, -.91737f, -.30579f}, {-.09535f, -.95346f, -.28604f},
                     {.04939f, -.98773f, -.14816f}, {0, -.07974f, .99682f}, {-.04939f, -.98773f, -.14816f}, {0, -.07974f, .99682f},
                     {0, -.42262f, -.90631f}, {0, .90631f, -.42262f}, {0, -.42262f, -.90631f}, {0, -.42262f, -.90631f}}};
// A skeleton whose own rest pose bends its knees 30 degrees (make_blender_more.py): that rest pose, then legs straight
// with the hips turned 40 degrees to its left and both arms forward, then the rest pose with the left arm up.
const Pose bentRest{{{.99727f, 0, .07387f}, {.99705f, 0, -.0767f}, {-.99727f, 0, .07387f}, {-.99705f, 0, -.0767f},
                     {0, -.86603f, -.5f}, {0, -.86603f, .5f}, {0, -.86603f, -.5f}, {0, -.86603f, .5f},
                     {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, {0, 0, -1}}};
const Pose straightTurned{{{.28222f, -.18814f, -.94072f}, {.14457f, -.14095f, -.9794f}, {-.28222f, -.18814f, -.94072f}, {-.13603f, -.17651f, -.97485f},
                           {0, -1, 0}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0},
                           {.64279f, 0, -.76604f}, {0, 1, 0}, {.64279f, 0, -.76604f}, {.64279f, 0, -.76604f}}};
const Pose bentArmUp{{{.14762f, .98414f, -.09841f}, {0, .94386f, -.33035f}, {-.99727f, 0, .07387f}, {-.99705f, 0, -.0767f},
                      {0, -.86603f, -.5f}, {0, -.86603f, .5f}, {0, -.86603f, -.5f}, {0, -.86603f, .5f},
                      {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, {0, 0, -1}}};
// As make_hand_glb.py --truth gives them: the rest pose laid flat on its back (head to the back) and on its face (head
// to the front), and a jump: legs straight, arms up and out.
const Pose onItsBack{{{.99727f, -.07387f, 0}, {.99705f, .0767f, 0}, {-.99727f, -.07387f, 0}, {-.99705f, .0767f, 0},
                      {0, .04757f, -.99887f}, {0, -.04994f, -.99875f}, {0, .04757f, -.99887f}, {0, -.04994f, -.99875f},
                      {0, 1, 0}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}}};
const Pose onItsFace{{{.99727f, .07387f, 0}, {.99705f, -.0767f, 0}, {-.99727f, .07387f, 0}, {-.99705f, -.0767f, 0},
                      {0, -.04757f, .99887f}, {0, .04994f, .99875f}, {0, -.04757f, .99887f}, {0, .04994f, .99875f},
                      {0, -1, 0}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}}};
const Pose jump{{{.6f, .8f, 0}, {.59764f, .7876f, -.15004f}, {-.6f, .8f, 0}, {-.59764f, .7876f, -.15004f},
                 {0, -.99887f, -.04757f}, {0, -.99875f, .04994f}, {0, -.99887f, -.04757f}, {0, -.99875f, .04994f},
                 {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, {0, 0, -1}}};
// A dancer waiting to begin (make_hand_glb.py): standing with the hips turned 4 degrees to its left, arms hanging and
// not alike.
const Pose waiting{{{.11877f, -.98976f, -.07918f}, {.04939f, -.98773f, -.14816f}, {-.19588f, -.9794f, .04897f}, {-.09901f, -.99015f, -.09901f},
                    {.00332f, -.99887f, -.04745f}, {-.00348f, -.99875f, .04982f}, {.00332f, -.99887f, -.04745f}, {-.00348f, -.99875f, .04982f},
                    {.06976f, 0, -.99756f}, {0, 1, 0}, {.06976f, 0, -.99756f}, {.06976f, 0, -.99756f}}};
// A bow of 40 degrees from the waist with the head turned 50 degrees to its left, arms hanging (make_blender.py's pose C).
const Pose bow{{{.28222f, -.94072f, -.18814f}, {.08909f, -.89087f, -.44544f}, {-.28222f, -.94072f, -.18814f}, {-.08909f, -.89087f, -.44544f},
                {0, -.99887f, -.04757f}, {0, -.99875f, .04994f}, {0, -.99887f, -.04757f}, {0, -.99875f, .04994f},
                {0, 0, -1}, {0, 1, 0}, {0, -.64279f, -.76604f}, {.58682f, -.64279f, -.4924f}}};
// Standing with knees and elbows locked 6 degrees past straight, and again with the hips turned 10 degrees to its right;
// standing with its back turned; an animal as it stands, and turned 20 degrees; in flight, legs straight, and reaching
// ahead with the left arm (all make_hand_glb.py's).
const Pose locked{{{.11877f, -.98976f, -.07918f}, {.11909f, -.99244f, .02977f}, {-.19588f, -.9794f, .04897f}, {-.19375f, -.96873f, .155f},
                   {0, -.9992f, .03997f}, {0, -.99789f, -.06486f}, {0, -.9992f, .03997f}, {0, -.99789f, -.06486f},
                   {.06976f, 0, -.99756f}, {0, 1, 0}, {.06976f, 0, -.99756f}, {.06976f, 0, -.99756f}}};
const Pose lockedTurned{{{.23287f, -.93149f, -.27945f}, {.23852f, -.95407f, -.18127f}, {-.14552f, -.97014f, .19403f}, {-.14183f, -.9455f, .29311f},
                         {0, -.9992f, .03997f}, {0, -.99789f, -.06486f}, {0, -.9992f, .03997f}, {0, -.99789f, -.06486f},
                         {-.17365f, 0, -.98481f}, {0, 1, 0}, {-.17365f, 0, -.98481f}, {-.17365f, 0, -.98481f}}};
const Pose backTurned{{{-.28604f, -.95346f, -.09535f}, {-.28636f, -.95653f, .05519f}, {.19518f, -.9759f, .09759f}, {.20849f, -.94691f, .24474f},
                       {.00826f, -.99887f, .04684f}, {-.00867f, -.99875f, -.04918f}, {0, -.92848f, .37139f}, {-.01676f, -.95969f, .28055f},
                       {.17365f, 0, .98481f}, {0, 1, 0}, {.17365f, 0, .98481f}, {.17365f, 0, .98481f}}};
const Pose animal{{{0, -.94868f, .31623f}, {0, -.99837f, -.05705f}, {0, -.94868f, .31623f}, {0, -.99837f, -.05705f},
                   {0, -.92848f, -.37139f}, {0, -.92848f, .37139f}, {0, -.92848f, -.37139f}, {0, -.92848f, .37139f},
                   {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, {0, 0, -1}}};
const Pose animalTurned{{{-.10816f, -.94868f, .29716f}, {.01951f, -.99837f, -.05361f}, {-.10816f, -.94868f, .29716f}, {.01951f, -.99837f, -.05361f},
                         {.12702f, -.92848f, -.34899f}, {-.12702f, -.92848f, .34899f}, {.12702f, -.92848f, -.34899f}, {-.12702f, -.92848f, .34899f},
                         {.34202f, 0, -.93969f}, {0, 1, 0}, {.34202f, 0, -.93969f}, {.34202f, 0, -.93969f}}};
const Pose flying{{{.99727f, .05659f, .04748f}, {.99705f, -.05875f, -.0493f}, {-.99727f, .05659f, .04748f}, {-.99705f, -.05875f, -.0493f},
                   {0, -.6785f, .7346f}, {0, -.60373f, .79719f}, {0, -.6785f, .7346f}, {0, -.60373f, .79719f},
                   {0, -.76604f, -.64279f}, {0, .64279f, -.76604f}, {0, -.76604f, -.64279f}, {0, -.76604f, -.64279f}}};
const Pose flyingReach{{{.25916f, .43193f, -.86387f}, {.23041f, .29799f, -.92634f}, {-.99727f, .05659f, .04748f}, {-.99705f, -.05875f, -.0493f},
                        {0, -.6785f, .7346f}, {0, -.60373f, .79719f}, {0, -.6785f, .7346f}, {0, -.60373f, .79719f},
                        {0, -.76604f, -.64279f}, {0, .64279f, -.76604f}, {0, -.76604f, -.64279f}, {0, -.76604f, -.64279f}}};
struct Moment { float seconds; const Pose* pose; };
const std::vector<Moment> threePoses{{0.f, &rest}, {.5f, &armUp}, {1.f, &kneeling}};
const std::vector<Moment> bentTake{{0.f, &bentRest}, {.5f, &straightTurned}, {1.f, &bentArmUp}};
const std::vector<Moment> liesDown{{0.f, &rest}, {.5f, &armUp}, {1.f, &onItsBack}};
const std::vector<Moment> kneels{{0.f, &kneeling}, {.5f, &armUp}, {1.f, &kneeling}};
const std::vector<Moment> flies{{0.f, &flying}, {.5f, &flyingReach}, {1.f, &flying}};

Vec3 turned(const Vec3& v, const Quat& q) {
    const Vec3 u{q[0], q[1], q[2]};
    const auto cross = [](const Vec3& a, const Vec3& b) { return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    const auto t = cross(u, v), tt = cross(u, t);
    return {v[0] + 2 * (q[3] * t[0] + tt[0]), v[1] + 2 * (q[3] * t[1] + tt[1]), v[2] + 2 * (q[3] * t[2] + tt[2])};
}
float degreesBetween(const Vec3& a, const Vec3& b) {
    const float d = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) /
                    std::sqrt((a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) * (b[0] * b[0] + b[1] * b[1] + b[2] * b[2]));
    return std::acos(std::clamp(d, -1.f, 1.f)) * 57.29578f;
}

// How far a motion is from the poses it should show at their moments, in degrees: the worst of its limbs, and of its trunk.
struct Off { float limbs = 0.f, trunk = 0.f; };
Off offFrom(const Motion& motion, const std::vector<Moment>& moments) {
    Off off;
    for (const auto& moment : moments) {
        MotionSample sample;
        sampleMotion(motion, moment.seconds, sample);
        for (int part = 0; part < partCount; ++part) {
            const auto slot = static_cast<std::size_t>(measured[part].slot);
            // A part the motion has no joint for is as wrong as can be.
            const float angle = sample.has[slot] ? degreesBetween(turned(measured[part].reference, sample.turn[slot]), (*moment.pose)[static_cast<std::size_t>(part)]) : 180.f;
            (part < limbCount ? off.limbs : off.trunk) = (std::max)(part < limbCount ? off.limbs : off.trunk, angle);
        }
    }
    return off;
}

// The largest angle between two motions' turns, joint for joint and sample for sample; 180 when they are not alike.
float turnsApart(const Motion& a, const Motion& b) {
    if (a.frames != b.frames || a.columns != b.columns || a.has != b.has) return 180.f;
    float most = 0.f;
    for (std::size_t i = 0; i < a.turns.size(); ++i) {
        const auto& p = a.turns[i];
        const auto& q = b.turns[i];
        const float d = std::abs(p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3]);
        most = (std::max)(most, 2.f * std::acos((std::min)(d, 1.f)) * 57.29578f);
    }
    return most;
}

std::filesystem::path samples;
struct Imported {
    MotionFile file;
    const Motion* motion = nullptr;  // its first, when it has one
};
// Imports a sample and says what came of it. `notes`: what the player must be told, in order; none for a file that
// needed nothing. `motions`: how many it holds, take by take and character by character.
Imported sample(const char* name, const char* what, const std::vector<std::string>& notes, std::size_t motions = 1) {
    Imported result;
    result.file = importMotion(samples / name);
    std::printf("%s: %s\n", name, what);
    check(result.file.motions.size() == motions && result.file.error.empty(), (motions == 1 ? "it imports, as one motion" : "it imports, as " + std::to_string(motions) + " motions") +
                                                                                   (result.file.error.empty() ? std::string() : ": " + result.file.error));
    if (!result.file.motions.empty()) result.motion = result.file.motions[0].get();
    std::string said;
    for (const auto& note : result.file.notes) said += "\n           \"" + note + "\"";
    check(result.file.notes == notes, (notes.empty() ? "it comes with no note" : notes.size() == 1 ? "it comes with its note" : "it comes with its notes") +
                                      (result.file.notes == notes ? std::string() : said.empty() ? ": none came" : ": these came" + said));
    return result;
}
// The motion plays `moments` as posed: within a degree, its trunk within `trunk`.
void posed(const Imported& imported, const std::vector<Moment>& moments, const char* what, float trunk = 1.f) {
    if (!imported.motion) return check(false, what);
    const auto off = offFrom(*imported.motion, moments);
    char text[200];
    std::snprintf(text, sizeof text, "%s: limbs within %.1f deg, trunk within %.1f", what, off.limbs, off.trunk);
    check(off.limbs < 1.f && off.trunk < trunk, text);
}
// A foot lies where it should at a moment: the line its toes lead along in the reference stance, level and ahead,
// points `wanted` to within so many degrees. A rest pose with the foot at another slope tips that line by as much. A
// forearm's is the line across it to the side its thumb is on, a shin's the line across it to the front.
void footed(const Imported& imported, int slot, float seconds, const Vec3& wanted, float within, const char* what) {
    if (!imported.motion) return check(false, what);
    MotionSample now;
    sampleMotion(*imported.motion, seconds, now);
    const float off = now.has[static_cast<std::size_t>(slot)] ? degreesBetween(turned({0, 0, -1}, now.turn[static_cast<std::size_t>(slot)]), wanted) : 180.f;
    char text[200];
    std::snprintf(text, sizeof text, "%s: within %.1f deg", what, off);
    check(off < within, text);
}
// One of a sample's motions, to measure it alone.
Imported motionOf(const Imported& imported, std::size_t which) {
    Imported one;
    if (which < imported.file.motions.size()) one.motion = imported.file.motions[which].get();
    return one;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("import_tests.exe <samples folder>\n");
        return 1;
    }
    samples = argv[1];

    std::printf("An FBX of the armature alone has no rest pose: it rests in whatever frame was showing in Blender\n");
    const auto standing = sample("fbx_default_f1.fbx", "exported with the rest frame showing", {});
    posed(standing, threePoses, "it plays as posed");
    check(standing.motion && std::abs(standing.motion->yaw) < .01f, "it faces as it was made to");
    // The frame that kneels: toes behind the hips, so the file was read as mirrored and every pose played back to front.
    const auto knelt = sample("fbx_default_f25.fbx", "the same scene exported with the kneeling frame showing", {restWorkedFbx});
    posed(knelt, threePoses, "it plays as posed");
    check(knelt.motion && std::abs(knelt.motion->yaw) < .01f, "it faces as it was made to, not the other way");
    if (standing.motion && knelt.motion) {
        char text[120];
        const float apart = turnsApart(*standing.motion, *knelt.motion);
        std::snprintf(text, sizeof text, "it is the motion the rest frame's export gives: turns within %.2f deg of it", apart);
        check(apart < 1.f, text);
    } else check(false, "it is the motion the rest frame's export gives");
    // One pose, kneeling, was its own rest pose, and its lean lost with that: its skeleton's shape says how it leans.
    const auto onePose = sample("fbx_single_pose_kneel.fbx", "a single kneeling pose", {restBuiltFbx});
    posed(onePose, {{0.f, &kneeling}}, "it plays as posed, shins pointing back and leaning forward");
    // With the mesh selected too, the skin's bind pose is the rest pose whatever frame is showing.
    const auto skinned = sample("fbx_mesh_f25.fbx", "the armature with its skinned mesh, the kneeling frame showing", {});
    posed(skinned, threePoses, "it plays as posed");
    check(skinned.motion && std::abs(skinned.motion->yaw) < .01f, "it faces as it was made to");
    // No toes say which way this one faces, and its header declares left-handed axes: its nodes are a mirror image for
    // that alone. Read rightly as it is; a mirrored transform must not be taken for a mirrored character.
    posed(sample("fbx_lefthanded_notoes.fbx", "an FBX that declares left-handed axes, without toe bones", {}), threePoses, "it plays as posed");
    // A rest pose need not be a stance: this skeleton's own bends its knees. Its take stands straight in between,
    // turned 40 degrees, which is nearer a stance than its rest pose and must not be taken for it.
    const auto bent = sample("fbx_bent_rest_f1.fbx", "a skeleton that rests on bent legs, exported with its rest frame showing", {});
    posed(bent, bentTake, "it plays as posed");
    check(bent.motion && std::abs(bent.motion->yaw) < .01f, "it faces as it was made to");

    std::printf("glTF nodes no skin binds rest in whatever pose the file was written in\n");
    // Resting flat on its back while its frames stand: a rest pose to work out, not a Z-up scene to stand up.
    posed(sample("hand_rest_lying.glb", "nodes that rest lying down, a take that stands", {restWorkedGltf}), threePoses, "it plays as posed");
    posed(sample("hand_rest_kneeling_skin.glb", "nodes that rest kneeling, under a skin that binds the T", {}), threePoses, "it plays as posed");
    const auto bentNodes = sample("hand_bent_rest.glb", "nodes that rest on bent legs with no skin: a rest pose all the same", {});
    posed(bentNodes, bentTake, "it plays as posed");
    check(bentNodes.motion && std::abs(bentNodes.motion->yaw) < .01f, "it faces as it was made to");
    // The only frame that stands is a jump, toes pointed down and a hair's breadth back: taken for the rest pose, it
    // was read as mirrored and everything played back to front. No frame is a rest pose here, so the skeleton's shape
    // gives one; and the jump's feet, pointed, are not taken for feet flat on the floor.
    const auto jumped = sample("hand_jump_toes_back.glb", "nodes that rest in the arm-up pose; the take is that pose, a jump with pointed toes, the kneel", {restBuiltGltf});
    posed(jumped, {{0.f, &armUp}, {.5f, &jump}, {1.f, &kneeling}}, "it plays as posed");
    check(jumped.motion && std::abs(jumped.motion->yaw) < .01f, "it faces as it was made to, not as the pose it rests in does");
    footed(jumped, sLFoot, 0.f, armUp[pelvisAhead], 15.f, "the foot it stands on is flat, near enough");
    // Lying down, then a kneel with its toes behind it: the kneel is the nearer a stance, and no rest pose either.
    const auto lain = sample("hand_lie_then_kneel.glb", "nodes that rest lying down; the take lies, kneels and lies", {restBuiltGltf});
    posed(lain, {{0.f, &onItsBack}, {.5f, &kneeling}, {1.f, &onItsBack}}, "it plays as posed, lying on its back and all");
    check(lain.motion && std::abs(lain.motion->yaw) < .01f, "it faces as it was made to");

    std::printf("With no rest pose and no frame that is one, the skeleton's own shape gives it\n");
    // The frame showing when the armature was exported stood, as a dance's first frame does: near enough a stance to be
    // kept for the rest pose, which turned the whole dance by the 4 degrees the dancer was turned as it waited.
    const auto waited = sample("hand_stands_uneven.glb", "nodes that rest in a waiting stance, hips turned 4 degrees and arms not alike", {restBuiltGltf});
    posed(waited, {{0.f, &waiting}, {.5f, &armUp}, {1.f, &kneeling}}, "it plays as posed");
    check(waited.motion && std::abs(waited.motion->yaw) < .01f, "it faces as it was made to, not as it waits");
    footed(waited, sLFoot, 0.f, waiting[pelvisAhead], 1.f, "its left foot is flat where it stands");
    footed(waited, sRFoot, 0.f, waiting[pelvisAhead], 1.f, "its right foot too");
    // A character is modelled facing along its parent's axes when that is turned, not the file's.
    const auto turnedRound = sample("hand_turned_parent.glb", "kneeling nodes under a parent turned 30 degrees", {restBuiltGltf});
    posed(turnedRound, {{0.f, &kneeling}, {.5f, &armUp}, {1.f, &kneeling}}, "it plays as posed");
    check(turnedRound.motion && std::abs(turnedRound.motion->yaw + .5236f) < .01f, "it faces along its parent's axes");
    // Mirrored against its names with no toes to show it: how its knees fold says which side is its left.
    posed(sample("hand_mirrored_notoes_kneeling.glb", "a skeleton without toes under a root scaled -1 on X, its nodes kneeling", {restBuiltGltf, mirrored}),
          {{0.f, &kneeling}, {.5f, &armUp}, {1.f, &kneeling}}, "it plays as its bones are named");
    // An FBX of one pose rests in that pose: taken for the rest pose, the bow and the turned head were gone.
    posed(sample("fbx_single_pose_bow.fbx", "a single pose: a bow from the waist, the head turned", {restBuiltFbx}), {{0.f, &bow}},
          "it plays as posed, the bow and the turned head too");
    // A rest pose is even to a thousandth of a leg, not to nothing (the game's own skeletons are 0.0007 out): it stays.
    posed(sample("hand_rest_nearly_even.glb", "nodes that rest in a T with one hand 0.6 mm high", {}), threePoses, "it plays as posed: a rest pose all the same");

    std::printf("What a skeleton's shape and its takes may not be taken to say\n");
    // Knees locked past straight fold the wrong way by a little, which read as a mirrored skeleton: the whole animation
    // came in back to front. The toes say which way it faces; and an elbow locked so is no arm turned round.
    const auto stiff = sample("hand_knees_locked.glb", "nodes that rest standing, knees and elbows locked 6 degrees past straight", {restBuiltGltf});
    posed(stiff, {{0.f, &locked}, {.5f, &lockedTurned}, {1.f, &locked}}, "it plays as posed, and is not taken for mirrored");
    check(stiff.motion && std::abs(stiff.motion->yaw) < .01f, "it faces as it was made to");
    footed(stiff, sLForearm, 0.f, {.0701f, -.0987f, -.9927f}, 20.f, "its left thumb is ahead of its arm");
    footed(stiff, sRForearm, 0.f, {-.088f, -.2171f, -.9722f}, 20.f, "its right one too");
    footed(stiff, sLCalf, 0.f, {.0701f, .1145f, -.991f}, 20.f, "nor is a knee: its left shin is not turned about");
    footed(stiff, sLFoot, 0.f, locked[pelvisAhead], 1.f, "its foot is flat");
    // With feet pointed as well, neither knees nor toes say much: they are weighed together.
    posed(sample("hand_mirrored_flying.glb", "a skeleton under a root scaled -1 on X, in flight with legs straight and feet pointed", {restBuiltGltf, mirrored}), flies,
          "it plays as its bones are named");
    const auto pointed = sample("hand_pointed_flying.glb", "one that is not mirrored, its toes past the line of its shins", {restBuiltGltf});
    posed(pointed, flies, "it plays as posed, and is not taken for mirrored");
    check(pointed.motion && std::abs(pointed.motion->yaw) < .01f, "it faces as it was made to");
    // An FBX from Maya or MotionBuilder holds its rest pose in its joints' own orientations. Its arms not quite alike, it
    // was taken for a frame, and its curved back stood up straight.
    posed(sample("hand_rest_in_orientations.fbx", "a rest pose in the joints' orientations, one arm 3 degrees lower; the kneeling frame showing", {}), kneels,
          "it plays as posed, its back as its maker curved it");
    // A skeleton may be uneven in itself, which is no pose.
    posed(sample("hand_uneven_skeleton.glb", "nodes that rest in the T of a skeleton with one leg 4 cm longer, its hips joint 8 mm off the middle", {}), threePoses,
          "it plays as posed: a rest pose all the same");
    // Legs that rest bent and straighten without their feet tip the toes up: it stands, and its feet are not flat.
    const auto tipped = sample("hand_straightens_toes_up.glb", "nodes that rest standing with the toes 9 degrees up, as its bent legs straighten in the take", {restBuiltGltf});
    posed(tipped, bentTake, "it plays as posed");
    footed(tipped, sLFoot, 0.f, bentRest[pelvisAhead], 15.f, "on bent legs its foot is flat, near enough");
    // In Blender a hips bone may point down, and any bone be rolled. The neck of this skeleton is upright, not leaning 15
    // degrees ahead as most are, and a head with axes of its own goes by the neck.
    posed(sample("hand_own_axes.glb", "a hips bone upside down, one of the back rolled a quarter turn, the head's tipped forward", {restBuiltGltf}), kneels,
          "it plays as posed, but for its head", 16.f);
    // Not every bone on a toe is its end.
    const auto toes = sample("hand_toe_bones.glb", "a leaf bone standing straight up on the left toe, a joint for each toe on the right", {restBuiltGltf});
    posed(toes, kneels, "it plays as posed");
    footed(toes, sLToe, .5f, armUp[pelvisAhead], 15.f, "its left toe lies along the floor where it stands");
    footed(toes, sRToe, 0.f, {0, -.53f, .848f}, 15.f, "its right toe follows its foot where it kneels");
    // How a take begins says nothing of which way a character was made to face, nor do the axes of a root bone.
    const auto begun = sample("hand_begins_turned.glb", "nodes that rest with the back turned, as the take begins, under a Z-up armature as Blender's are", {restBuiltGltf});
    posed(begun, {{0.f, &backTurned}, {.5f, &armUp}, {1.f, &kneeling}}, "it plays as posed, its back turned to begin with");
    check(begun.motion && std::abs(begun.motion->yaw) < .01f, "it faces as it was made to");
    const auto rolled = sample("hand_rolled_root.glb", "kneeling nodes under a root bone rolled 30 degrees, keyed as every bone is", {restBuiltGltf});
    posed(rolled, kneels, "it plays as posed");
    check(rolled.motion && std::abs(rolled.motion->yaw) < .01f, "it faces as it was made to, not along the root bone's axes");
    // Only people rest standing. An animal is left in the pose its nodes hold, and the player told of it.
    posed(sample("hand_animal.glb", "an animal: back level, long neck and shins; nodes that rest as it stands", {restLostGltf}),
          {{0.f, &animal}, {.5f, &animalTurned}, {1.f, &animal}}, "it plays from the pose its nodes hold, and is not stood up like a person");
    sample("hand_no_legs.glb", "a skeleton without legs, resting with its arms not alike: nothing to work a rest pose out from, and nothing amiss", {});

    std::printf("Each character gets a rest pose of its own\n");
    // One rests kneeling and one with an arm up, as two armatures exported with the last frame showing do, and each is
    // keyed by a take of its own: no frame has both standing, but each stands at the start of its own take.
    const auto two = sample("hand_two_own_takes.glb", "two characters resting in posed frames, a take each", {restWorkedGltf}, 4);
    posed(motionOf(two, 0), threePoses, "the first plays its take as posed");
    posed(motionOf(two, 3), threePoses, "the second plays its take as posed");

    std::printf("A pole target or helper bone named like a joint must not take the joint's place\n");
    const auto poleFirst = sample("hand_knee_pole_under_hips_first.glb", "poles LeftKnee and RightKnee under the hips, ahead of the legs in the file", {});
    posed(poleFirst, threePoses, "it plays as posed");
    check(poleFirst.motion && std::abs(poleFirst.motion->leg - .821f) < .01f, "its leg is thigh and shin, not thigh and pole");
    posed(sample("hand_knee_pole_under_hips_after.glb", "the same poles after the legs in the file", {}), threePoses, "it plays as posed");
    posed(sample("hand_bip_helpers_first.glb", "the game's bone names with its helpers Knee, Ankle and Elbow ahead of the real joints", {}), threePoses,
          "it plays as posed");
    posed(sample("hand_wrist_helper_first.glb", "helpers LeftWrist and RightWrist ahead of the hands, which alone have a finger", {}), threePoses,
          "it plays as posed");

    std::printf("A scene left Z-up is stood up; one a root already turns is left alone\n");
    posed(sample("hand_zup_noroot.glb", "Z-up as it is, with no root to turn it", {stoodUp}), threePoses, "it plays as posed");
    posed(sample("hand_zup_rootconv.glb", "Z-up under a root that turns it, as exporters write it", {}), threePoses, "it plays as posed");
    // A Z-up take that ends flat on its back: with +Y taken for up that last frame stands, and it alone. Under a skin
    // the rest pose says enough; without one the frames with their backs up say it.
    posed(sample("hand_zup_lies_down_skin.glb", "Z-up under a skin, a take that ends lying on its back", {stoodUp}), liesDown, "it plays as posed");
    posed(sample("hand_zup_lies_down.glb", "the same without the skin", {stoodUp}), liesDown, "it plays as posed");
    // +Y up after all: the nodes rest flat on the face, as a Z-up rest pose lies, but most of the take is upright as it is.
    posed(sample("hand_prone_then_stands.glb", "+Y up, nodes that rest lying on the face, a take that gets up", {restWorkedGltf}),
          {{0.f, &onItsFace}, {.5f, &kneeling}, {1.f, &rest}}, "it plays as posed, and is not stood up");

    std::printf("What else the player is told\n");
    // Mirrored against its names, with toes to show it: the bone named left moves the character's left, as ever.
    posed(sample("hand_mirrored_toes.glb", "a skeleton under a root scaled -1 on X", {mirrored}), threePoses, "it plays as its bones are named");
    posed(sample("glb_restposition_f25.glb", "exported with the armature in Rest Position", {neverMoves}),
          {{0.f, &rest}, {.5f, &rest}, {1.f, &rest}}, "it stays in its rest pose, as the file has it");
    sample("glb_ik_nosampling.glb", "an action keyed on IK controls, exported with Sampling Animations off", {keysOutside});

    std::printf("%s\n", failures ? "Import checks FAILED" : "Import checks passed");
    return failures ? 1 : 0;
}
