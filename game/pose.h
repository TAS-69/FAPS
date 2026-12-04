#pragma once

#include "../core/fit.h"

#include <memory>
#include <string>
#include <vector>

// Puts fitted poses into the game's own local pose, before it runs its helper bones (twist, knee, elbow and muscle
// bones), builds the pose and simulates what hangs from it. The game drives the rest as it does for its own clips.
namespace faps {

// The skeletons poses can be fitted to. Call once, when they have been read from the game's files.
void setBindings(std::vector<std::shared_ptr<const Binding>> bindings);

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
    // Expressions on the face: each face bone's change (a rig bone; its turn before its own, and its move in its
    // parent's axes), all expressions already added together and scaled. Put on the face the game draws, its own blinks
    // and speech included.
    struct FaceMove {
        int bone = -1;
        Quat turn{0, 0, 0, 1};
        Vec3 shift{};
    };
    std::vector<FaceMove> face;
};

// Follows a character: their skeleton and build become known once they are drawn.
void watchActor(std::uintptr_t actor, bool watched);
void forgetActors();
// What is known of a watched character: their skeleton and the game's local pose, in the skeleton's bone order.
// False until they have been drawn.
bool actorBuild(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals);
// How full a character's body is drawn - from its bones' scale, which shaping mods (Instant Surgery and its remake, Hex
// Appeal's bodies) set. False until a drawn frame has been read.
bool actorGirth(std::uintptr_t actor, Girth& girth);
// Milliseconds since the game last posed the character; large when they are not being drawn.
std::uint64_t actorSeenAgo(std::uintptr_t actor);
// Holds this pose until the next, or until `null`. Lapses by itself when not renewed.
void setPose(std::uintptr_t actor, std::shared_ptr<const BodyPose> pose);
bool poseShown(std::uintptr_t actor);

// Diagnostics: where a joint (rig bone) of a watched character was last drawn, in the world, and in which frame.
void probeJoint(std::uintptr_t actor, int rigBone);
void clearProbes();
bool drawnJoint(std::uintptr_t actor, int rigBone, Vec3& world, unsigned& frame);
unsigned drawnFrame();

// Called on the game thread once a frame, before characters are posed.
void setFrameTick(void (*tick)());

}
