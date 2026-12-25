#pragma once

#include "../core/fit.h"
#include "../core/motion.h"

#include <memory>
#include <string>
#include <vector>

// Puts fitted poses into the game's own local pose, before it runs its helper bones (twist, knee, elbow and muscle
// bones), builds the pose and simulates what hangs from it. The game drives the rest as it does for its own clips.
namespace faps {

struct Placement;  // game/world.h

// The skeletons poses can be fitted to. Call once, when they have been read from the game's files.
void setBindings(std::vector<std::shared_ptr<const Binding>> bindings);
// The heads the game puts on the skeleton at `rigPath` (see FaceHead): expressions go on over the face of the one a
// character wears, which the drawn face tells. Call when they have been read from the game's files.
void setFaceHeads(const std::string& rigPath, std::vector<FaceHead> heads);

// Render thread. Routes the game's pose steps the first time it is asked to; true once in place.
bool ensurePoseRoutes(std::string& status);

struct BodyPose {
    std::shared_ptr<const Binding> binding;
    Fit::Output fit;
    float weight = 1.f;
    float placeWeight = -1.f;  // how far the body is carried across the floor; below zero, as `weight`
    // Where the body's root belongs in the world. When set, it is put there whenever the body is drawn, wherever the
    // game has moved the character since - a nudge from another character, a step from its own AI.
    bool inWorld = false;
    Vec3 worldPlace{};
    Quat worldTurn{0, 0, 0, 1};
    // Expressions on the face: for each face bone they move (a rig bone), the shape they make together - its change
    // from rest, its turn before its own and its move in its parent's axes - and how far the face is taken there from
    // the face the game draws, 0 to 1. Taken there rather than added on, so the game's own blinks and speech cannot
    // add to an expression's: eyes never shut past shut, and an open mouth is the same open mouth whatever the game's
    // own face was doing.
    struct FaceMove {
        int bone = -1;
        Quat turn{0, 0, 0, 1};
        Vec3 shift{};
        float weight = 0.f;
        Vec3 scale{1.f, 1.f, 1.f};  // its scale in the shape (faces stretch lips and the tongue a little)
    };
    std::vector<FaceMove> face;
    // Carried objects with their physics off: the whole pose is put on again at the last moment before the body is
    // drawn, after the game's own physics has moved the bones they hang on, so they stay fixed to where they go.
    bool pinObjects = false;
    std::vector<int> objectBones;  // the rig bones carried objects hang on this frame
    // Some joints alone: only those in `fit.joints` are posed, the root and everything else left exactly as the game
    // posed them this frame (an arm reaching over the game's own walk).
    bool jointsOnly = false;
};

// Follows a character: their skeleton and build become known once they are drawn.
void watchActor(std::uintptr_t actor, bool watched);
// Asks which game model a character's body is drawn with, without following them; `bodyOf` has it once they have
// been drawn (within a frame or two), empty until then or when it is long out of date.
void askBody(std::uintptr_t actor);
std::string bodyOf(std::uintptr_t actor);
// Whether the game is drawing a character asked about: 1 seen drawn lately, -1 asked about for a while and not drawn
// (an actor the game has left behind, or someone out of sight), 0 not known yet.
int drawnLately(std::uintptr_t actor);
void forgetActors();
// What is known of a watched character: their skeleton and the game's local pose, in the skeleton's bone order.
// False until they have been drawn, and again from the moment another character stands where they did.
bool actorBuild(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals);
// How long ago that was read from what the game drew, in ms: of somebody out of view it stays what was last seen. ~0 when
// it never was.
std::uint64_t actorBuiltAgo(std::uintptr_t actor);
// For a watched character asked for (wantOwnPose): the game's own local pose as it last posed them - this frame's or
// the last, before any pose of F.A.P.S's goes on - in the rig's bone order, and where the character stood then. False
// when they haven't been posed in the last quarter of a second. For someone holding a role's hand from outside a
// scene, whose hand is read from it and whose arm is reached from it.
bool actorOwnPose(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals, Placement& stood);
void wantOwnPose(std::uintptr_t actor, bool wanted);
// How full a character's body is drawn - from its bones' scale, which shaping mods (Instant Surgery and its remake, Hex
// Appeal's bodies) set. False until a drawn frame has been read.
bool actorGirth(std::uintptr_t actor, Girth& girth);
// Milliseconds since the game last posed the character; large when they are not being drawn.
std::uint64_t actorSeenAgo(std::uintptr_t actor);
// Holds this pose until the next, or until `null`. Lapses by itself when not renewed.
void setPose(std::uintptr_t actor, std::shared_ptr<const BodyPose> pose);
bool poseShown(std::uintptr_t actor);

// Where a joint (rig bone) of a watched character was last drawn, in the world, and in which frame: for diagnostics,
// for carried objects, and for the first-person view, which rides the head as drawn. Taken at each upload of a
// character F.A.P.S poses, with where the game draws them then (their place, turn and size).
void probeJoint(std::uintptr_t actor, int rigBone);
void clearProbes();
bool drawnJoint(std::uintptr_t actor, int rigBone, Vec3& world, unsigned& frame);
// The same, with how the joint was turned in the world (x y z w). False too when the joint had no turn to tell in that
// frame (mirrored, or of no size): never an earlier frame's turn.
bool drawnBone(std::uintptr_t actor, int rigBone, Vec3& world, Quat& turn, unsigned& frame);
unsigned drawnFrame();
// When the game last drew any character (GetTickCount64). A loading world uploads models too, so this alone doesn't
// say a world is up.
unsigned long long lastCharacterDrawn();
// When the game last drew the player (GetTickCount64).
unsigned long long lastPlayerDrawn();

// Called on the game thread once a frame, before characters are posed.
void setFrameTick(void (*tick)());

#ifdef FAPS_POSE_TESTS
// Tests: the game's two pose steps as the game calls them (before its helper bones, and at the upload), on memory laid
// out as the game's, each going on to `next` as the game's own would.
std::uintptr_t helpersForTests(void* helpers, void* instance, std::uintptr_t (*next)(void*, void*));
void uploadForTests(void* upload, void* model, void (*next)(void*, void*));
#endif

}
