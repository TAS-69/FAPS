#pragma once

#include "fit.h"

#include <array>
#include <vector>

// The simulated skeleton (docs/simulated-skeleton.md): a body of the standard joints at a character's own bone lengths,
// simulated apart from the game. Its pose is a short list of numbers - where the hips are and how they turn, and each
// joint's swing and twist (a hinge's one angle) - that are clamped to each joint's range after every step, so movement
// the holds cause can never take a joint past it. Bodies joined by holds are solved together, each frame, against their
// animations, gravity, inertia and the floor, the holds pinning them together exactly.
namespace faps {

// A body's pose in the scene's axes: where the hips are, how they turn, and every standard joint's turn from the
// reference stance (legs hanging, arms out to the sides, palms down) - as Fit::referenceTurn has it. Fingers are not
// simulated; they ride their hands.
struct SimPose {
    Vec3 hips{};
    std::array<Quat, sFingers> turn{};
};

// A point on a body, as a spot sits on its joints (Fit::SpotFrame): so a hold on a spot holds exactly that spot,
// however the joints around it turn.
using SimPoint = Fit::SpotFrame;
inline SimPoint pointOnJoint(int slot, const Vec3& offset = {}) {
    SimPoint p;
    p.from = p.turn = slot;
    p.offset = offset;
    return p;
}

class SimBody {
public:
    // Bone lengths and which joints this skeleton has, from a measured fit.
    void build(const Fit& fit);
    bool built() const { return built_; }

    // This frame's animation pose, `seconds` after the last. The first one, one after `reset`, or one the animation cut
    // to (a joint jumping further than any movement goes in that time) is taken as the body's pose too.
    void animate(const SimPose& anim, float seconds = 1.f / 60.f);
    void reset() { started_ = false; }
    bool started() const { return started_; }
    int cuts() const { return cuts_; }  // how often the animation cut away and the body started again from it

    // How strongly the animation holds each joint (per slot): 1 as a body holds its own pose, more for a body that leads
    // (a holder's animation is not to be bent), near 0 where a hold has the limb. And the body's weight on the floor:
    // 1, the animation places and turns it; 0, it is off the floor, and gravity and its holds have it.
    std::array<float, sFingers> authority{};
    float support = 1.f;
    float floor = 0.f;  // the floor's height under it, scene
    float trunk = .12f; // how far its trunk's middle line keeps from another's: half the two trunks' depth, metres
    // A body that leads - it holds others and nobody holds it - keeps exactly to its animation. Only the wrists of the
    // hands it holds with give (each hand's numbers and its forearm's twist, as their authority allows), when what
    // they hold cannot turn as far as the hand does; and, holding a body held more than once, the arms, when that
    // body's own joints cannot meet all its holds.
    bool leads = false;
    // Its limbs' damping, as a share of the settings' (1 as made): more while one of its holds comes or goes.
    float limbDamping = 1.f;

    const SimPose& pose() const { return pose_; }
    const SimPose& animation() const { return anim_; }
    // Where the animation alone has a joint, and how it turns it, on this body.
    Vec3 animPlace(int slot) const { return animPlaces_[static_cast<std::size_t>(slot)]; }
    Quat animTurn(int slot) const { return animPose_.turn[static_cast<std::size_t>(slot)]; }
    Vec3 place(int slot) const;
    Quat turn(int slot) const;
    // A point fixed to a joint (`offset` in the joint's reference axes), where it is now; a point on the body, where it
    // is now and where its animation has it.
    Vec3 pointOn(int slot, const Vec3& offset) const;
    Vec3 pointOn(const SimPoint& point) const;
    Vec3 animPointOn(const SimPoint& point) const;
    // That point's offset for a place in the scene, and a frame's turn against the joint's.
    Vec3 offsetOf(int slot, const Vec3& place) const;
    // Diagnostics: a joint's numbers, and where the body's weight is centred.
    std::array<float, 3> numbers(int slot) const;
    Vec3 centre() const;
    // The lowest of the body's surface, as it is or as its animation has it: what touches the floor.
    float lowest(bool animation) const;

    // ---- What the solver uses ----
    // Each joint's numbers: [0] and [1] its swing (a hinge's angle in [0]), [2] its twist.
    struct Numbers {
        Vec3 hips{};
        Quat hipsTurn{0, 0, 0, 1};
        std::array<Vec3, sFingers> joint{};
    };
    Numbers numbers_{}, animNumbers_{}, animWas_{};  // the pose, its animation's, and the animation's last frame
    void pose(const Numbers& n, SimPose& out, std::array<Vec3, sFingers>& places) const;
    void clamp(Numbers& n) const;
    void decompose(const SimPose& pose, Numbers& out) const;
    std::array<Vec3, sFingers> places_{};       // current joint places
    std::array<Vec3, sFingers> animPlaces_{};   // the animation's, on this body
    SimPose animPose_{};
    std::array<Vec3, sFingers> before_{}, speed_{};  // last frame's places and their velocity, for inertia
    bool hasSpeed_ = false;
    std::array<bool, sFingers> has_{};
    std::array<Vec3, sFingers> offset_{};       // from the parent joint, reference axes
    std::array<Vec3, sFingers> hinge_{};        // a hinge joint's axis, reference axes, learnt from the animation

    bool built_ = false, started_ = false;
    int cuts_ = 0;
    SimPose pose_{}, anim_{};
};

// Every setting of the simulated skeleton, changeable while scenes play (F.A.P.S Settings, FAPS.ini [Simulation]).
// Weights are multiples of FAPS's own: 1 is as made.
struct SimSettings {
    bool on = true;             // holds solved on simulated skeletons; off, on the fitted pose as before
    // How fast a body moves under its holds and its weight - swinging, falling, following the hand, going back to its
    // animation: 1 as first made, 2 twice as fast. Every damping is divided by it, and the weight goes over to the holds
    // that much faster.
    float speed = 2.f;
    bool gravity = true;
    float gravityScale = 1.f;   // how strongly what is off the floor is pulled down
    bool limits = true;         // hold-led movement kept within each joint's range
    float endStiffness = 1.f;   // joints stiffening toward the ends of their ranges
    bool damping = true;        // all damping below, at once
    float jointDamping = 1.f;   // limbs turning away from their animation
    float swingDamping = 1.f;   // a body off the floor swinging as a whole
    float returnDamping = 1.f;  // a body standing on its animation going back to it
    bool cushion = true;        // what comes down onto the floor slows near it and does not skate
    bool apart = true;          // bodies' trunks keep apart
    float gripTurn = 1.f;       // how firmly a grip keeps the held part's turn
    bool exact = true;          // the last exact step: holds meet and grips keep their turn exactly
    float holderWrist = .5f;    // how much of its animation a holding wrist keeps (1: it never gives)
    float heldPlace = .25f;     // how much of its animation a held body's place and turn keep
    float heldLimb = .03f;      // how much of its animation a held limb keeps, pivot to hold
    float letGoTime = 3.f;      // seconds at most a body let go stays simulated, falling and coming back
    bool log = false;           // every frame to FAPS.log (for testing; the log grows quickly)

    // ---- Advanced ----
    // Rotation limits: how far each region's joints may be moved by holds, as a multiple of a body's own range (the
    // animation's own movement is never limited); and how far any joint twists about itself.
    float rangeSpine = 1.f, rangeNeck = 1.f, rangeShoulders = 1.f, rangeElbows = 1.f, rangeWrists = 1.f;
    float rangeHips = 1.f, rangeKnees = 1.f, rangeAnkles = 1.f, rangeTwist = 1.f;
    float softFrom = .75f;      // where a range's end begins to stiffen, as a share of the range
    // The solve: its rounds a frame (more: closer, slower), the most any number moves in one round, how firmly holds
    // pin (a multiple), and how much of its speed a body keeps from one 60th of a second to the next.
    float rounds = 6.f, stepLimit = .12f, holdFirmness = 1.f, keepSpeed = .95f;
    // Buffers and thresholds: a joint of the animation jumping this far in a frame is a cut (metres); a body's lowest
    // part this high over its animation's starts, and this high fully, to lift its weight off the floor (metres); held
    // parts this far apart or grips turned this far (degrees) for this many frames is stuck; a body let go is back on its
    // animation within this distance (metres); the floor cushion's depth (metres); bodies' trunk spacing (a multiple).
    float cutDistance = .35f, liftStart = .03f, liftFull = .15f;
    float stuckGap = .02f, stuckTurn = 20.f, stuckFrames = 3.f, settleDrift = .01f, cushionZone = .15f, trunkSpacing = 1.f;
    // Easing and blending: the curve holds come in and let go along (0 linear, 1 smooth, 2 ease in, 3 ease out, 4 sharp);
    // how long, and along which curve, a body blends after a jump in the timeline; and from where a let-go ran out.
    float holdEase = 1.f, jumpBlend = .3f, jumpEase = 1.f, letGoBlend = .3f;
    // Fitting animation to each body, beyond what each pack asks: feet meet the floor, hands keep their contacts, arms
    // and thighs stay out of the body; characters animated together share one scale.
    bool fitFloor = true, fitContacts = true, fitClearance = true, sharedScale = true;
    // Parts as thick as the body is drawn: a shaping mod's wider thighs, fuller chest - grips and contacts fit them.
    bool measureGirth = true;
    // Faces: expressions shown at all, and how strongly (a multiple).
    bool faces = true;
    float faceStrength = 1.f;
    // How the player has them: as the scene says (0); softer (1), its expressions at `faceGentle` of their strength; or
    // gentle (2), that and a mild face for whoever the scene gives none.
    float faceChoice = 0.f, faceGentle = .5f;
};
SimSettings& simSettings();

// Two bodies held together: a point on one body meets a point on another - or, with `b` below zero, a fixed place in
// the scene - and, with `turns`, a joint's frame on the one keeps to a joint's frame on the other.
struct SimHold {
    int a = -1;
    SimPoint pointA;
    int slotA = sPelvis;  // the joint whose frame turns with the hold
    Quat turnA{0, 0, 0, 1};
    int b = -1;
    SimPoint pointB;
    int slotB = sPelvis;
    Quat turnB{0, 0, 0, 1};
    Vec3 place{};       // with b < 0
    bool turns = false;
    // 0 to 1: a hold coming in. Its first point is brought that share of the way from where its own animation has it
    // to the second.
    float weight = 1.f;
    // 1 to 0: a hold letting go. It holds less and less firmly, so the body is left to its weight and its animation
    // rather than pulled anywhere.
    float grip = 1.f;
};

struct SimReport {
    float worstMiss = 0.f;    // metres a hold's points were apart after the solve, before the last exact step
    float worstTurn = 0.f;    // radians a turning hold's frames were apart at the end
    float clamped = 0.f;      // radians the clamp took off the joints in all, at the last step
    int iterations = 0;
};

// Solves every body joined by `holds` together for one frame of `seconds`. Bodies held by others are, at the end, moved
// as a whole so every hold on them meets exactly (the first body of a hold, `a`, is the one moved; a hold within one
// body is left to the solve).
SimReport solveGroup(std::vector<SimBody*>& bodies, const std::vector<SimHold>& holds, float seconds);

// The joints' ranges, for checks: a joint's numbers within its own range (true) for a pose.
bool withinRange(const SimBody& body, float slack = 1e-3f);

}
