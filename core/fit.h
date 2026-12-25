#pragma once

#include "motion.h"
#include "spots.h"

#include <DirectXMath.h>
#include <optional>

// Fits a motion to one character's actual body: their bone lengths, their slider and mod scaling, their girth.
// Contacts carry over rather than angles: a foot that stands stands, a hand on a hip stays on that hip, and whatever
// holds the body up in the source (feet, hands, knees, back) holds it up here.
namespace faps {

// Scale, turn and place of a joint. Body mods shear joints a little, which XMMatrixDecompose refuses outright; here the
// axes are made square again. False only when there is no joint to speak of.
bool XM_CALLCONV splitJoint(DirectX::FXMMATRIX matrix, DirectX::XMVECTOR& scale, DirectX::XMVECTOR& turn, DirectX::XMVECTOR& place);

// Body mods give joints a scale of their own - a fuller thigh, a broader chest - and composed as plain matrices, that
// scale reaches into the joints below: a bent knee would then lengthen or shorten the shin under a scaled thigh. Posed
// here instead, every joint keeps its own scale while the joints below sit where its turn alone puts them, so a bone
// keeps the length it is drawn with however the joints turn. `parents` come before their children.
//
// The same local matrices without the scale: each joint's turn against its parent's, and its place from its parent in
// the parent's turn alone - the bone's true length. A joint that does not split keeps its own local matrix.
std::vector<Matrix> rigidLocals(const std::vector<int>& parents, const std::vector<Matrix>& locals);

// One joint to pose: its turn against its parent's turn, and where it sits from its parent when `placed`.
struct RigidJoint {
    int joint = -1;
    Quat turn{0, 0, 0, 1};
    bool placed = false;
    Vec3 place{};
    float size = 1.f;  // its scale times this (a carried object drawn bigger); the joints below keep theirs
};
// Poses local matrices by those joints, `weight` of the way from where they are, as above. A top joint (no parent) is
// taken as its local matrix is. `changed` marks every local matrix that was rewritten. False when nothing could be.
bool poseRigidly(const std::vector<int>& parents, std::vector<Matrix>& locals, const std::vector<RigidJoint>& joints, float weight,
                 std::vector<bool>& changed);

// How full the body is beyond its skeleton, which a replaced mesh changes without changing a bone. 1 is the game's.
struct Girth {
    float chest = 1.f, waist = 1.f, hips = 1.f, thighs = 1.f, arms = 1.f, calves = 1.f;
};
// One girth on top of another (a character's measured shape, then the player's own adjustment).
Girth combined(const Girth& a, const Girth& b);
// How full a body is, read from its drawn bones: shaping mods (Instant Surgery and its remake, Hex Appeal's bodies
// through it, others) widen a body by scaling its bones across themselves. Each region's girth is the middle of its
// bones' scale across their length (rig order locals, as drawn, with their scale). 1 where nothing is scaled.
Girth measureGirth(const Rig& rig, const std::vector<Matrix>& locals);

struct FitOptions {
    bool floor = true;      // Supports meet the floor and planted feet stay put.
    bool contacts = true;   // Hands keep their contacts with the body and partners.
    bool clearance = true;  // Arms and thighs stay out of the body.
    float lift = 0.f;       // Metres above the floor, for furniture and props.
};

// A game skeleton prepared for fitting.
struct Binding {
    std::shared_ptr<const Rig> rig;
    int root = -1;                         // The bone that carries the body (Bip01).
    std::array<int, sCount> bone{};        // slot -> rig bone, -1 when absent
    std::vector<int> core;                 // Bones that matter to the body, parents first (rig indices).
    std::vector<int> parent;               // per core bone: core index of its parent, -1 at the top
    std::vector<int> slot;                 // per core bone: its slot, -1 for the bones between
    std::array<int, sCount> at{};          // slot -> core index
    std::vector<Quat> reference;           // per core bone with a slot: model turn in the reference stance
    std::array<Vec3, sCount> rest{};       // rest places, model space
    std::array<bool, sCount> has{};
};
std::shared_ptr<const Binding> bindRig(std::shared_ptr<const Rig> rig, std::string& error);
// Whether a skeleton stands as a person does: trunk and legs upright, and hands with fingers. Of the game's creatures
// with joints of their own a harpy does, and no beast (2.07.03).
bool standsAsPerson(const Binding& binding);

// Local matrices as the game has them now: their scale and length are the character's build.
// `locals` holds one matrix per rig bone, each relative to its parent.
class Fit {
public:
    explicit Fit(std::shared_ptr<const Binding> binding);
    const Binding& binding() const { return *binding_; }

    // Takes the character's build from the game's local pose. False when the pose is not usable.
    bool measure(const std::vector<Matrix>& locals);
    // Stands the measured body in the game's own pose: each joint turned as `locals` has it, the root where it has it.
    // For a character F.A.P.S doesn't pose (one holding a role's hand from outside the scene): where their parts are,
    // and their own pose to reach one arm from. False until measured.
    bool takePose(const std::vector<Matrix>& locals);
    bool measured() const { return measured_; }
    const std::string& problem() const { return problem_; }  // why the last measure was refused
    void girth(const Girth& value) { girth_ = value; }

    // Poses the body for `sample` of a motion whose leg is `sourceLeg` long.
    void solve(const MotionSample& sample, float sourceLeg, const std::array<Vec3, sCount>& sourceRest, const FitOptions& options);

    // Where the body's parts are, and how a point sits against them, for partners.
    struct Touch {
        int part = -1;
        float along = 0.f;
        Vec3 offset{};   // unit direction out of the part, in the part's reference axes
        float gap = 0.f; // metres from the surface
    };
    // The source body's nearest part to a point in the source's body axes.
    std::optional<Touch> sourceTouch(const MotionSample& sample, float leg, const Vec3& point) const;
    // The same spot on this body, model space, at `gap` metres from its surface.
    Vec3 touchPoint(const Touch& touch, float gap) const;
    Vec3 palm(int side) const;                                     // model space
    static Vec3 sourcePalm(const MotionSample& sample, float leg, int side);
    void reach(int side, const Vec3& palmGoal, float weight);      // moves one hand, keeping its turn

    // A body spot as a ball: its middle in model space and its radius in metres, from this body's own sizes.
    struct Ball { Vec3 centre; float radius; };
    Ball spot(int spot) const;
    // Where a spot's middle sits on the joints, however they turn: `along` of the way from joint `from` to joint `to`
    // (`to` below zero: at `from`), then `offset` in the reference axes of joint `turn` (turned as turnOf has it).
    // A point fixed to one joint is just `from` and `turn` that joint.
    struct SpotFrame {
        int from = sPelvis, to = -1, turn = sPelvis;
        float along = 0.f;
        Vec3 offset{};
    };
    SpotFrame spotFrame(int spot) const;
    // The same on the source's body, in its legs, without girth.
    static Ball sourceSpot(const MotionSample& sample, int spot);
    // Brings a spot's middle toward `goal` with whatever moves it: an arm, a leg, the neck, the spine, or the whole body.
    // A held arm or leg goes only as far as its shoulder or hip lets it; past that the body gives way along the spine, by
    // `give` (0 the limb alone, 1 the back bends as a body would). Someone lying down bends from the chest: a leg lifted
    // over their head brings the hips up and arches the back.
    // `bounded` false lets the limb past its joint's range: only for the last few millimetres of a hold that must close.
    // `step` false keeps the body where it is: only the limbs, neck and back reach.
    void drive(int spot, const Vec3& goal, float weight, float give = 1.f, bool bounded = true, bool step = true);
    // The way a spot's part runs (forearm, shin, neck...), model space, unit length.
    Vec3 spotAxis(int spot) const;
    // A hand closes around a part: the palm turns to face it, the fingers run around it and curl, thumb opposite, by
    // `weight`. `centre` and `axis` are the part's middle and direction in this body's model space, `radius` its size.
    void grip(int side, const Vec3& centre, const Vec3& axis, float radius, float weight, bool turnHand = true);
    // The way across a palm, from the thumb's side to the little finger's, model space: what a closed hand holds runs so.
    Vec3 palmAcross(int side) const;

    // A bone as a frame: where its joint is and how it is turned, model space.
    struct Frame { Vec3 place{}; Quat turn{0, 0, 0, 1}; };
    Frame frame(int slot) const;
    // Fuses a hand, foot or head to a frame: its joint brought there by its arm, leg, neck and back, and the bone turned
    // to match. Bounded, the joints stay within their range (the back giving way by `give`) and the bone turns no
    // further from the animation's own turn of it than a wrist, ankle or neck goes; unbounded, it is made exact.
    void fuse(int slot, const Frame& goal, float give, bool bounded);
    // The last small step of a fuse: a hand or foot by its two-joint limb alone, a head or neck by the body, and the bone
    // turned exactly - nothing with a long reach, such as the back, moves for it.
    void settle(int slot, const Frame& goal);
    // Moves the whole body, model space.
    void move(const Vec3& offset);
    // Where the middle of a part `radius` thick sits in a closed hand, model space.
    Vec3 gripPoint(int side, float radius) const;
    // Whether the spot is moved by an arm, for partners' automatic hand contacts.
    static int armOf(int spot);  // 0 left, 1 right, -1 neither

    float scale() const { return scale_; }  // Metres here per source metre.
    float leg() const { return leg_; }
    // Whether the body measured has the bones of the game's child body, at whatever size it is drawn.
    bool childs() const { return childs_; }
    // Its limbs alone: in some of a child's animations the neck is drawn out further than that.
    bool childsLimbs() const { return childsLimbs_; }

    struct Output {
        // Each joint's turn against its parent, and where it sits from its parent - the build the fit was solved with,
        // so a game animation underneath that moves a bone (a hip's sway, a fall) cannot move the body away from it.
        struct Joint { int bone; Quat local; Vec3 place{}; bool placed = false; float size = 1.f; };
        std::vector<Joint> joints;  // local turns
        int root = -1;
        Quat rootTurn{};            // model space
        Vec3 rootPlace{};
        std::array<Vec3, sFingers> place{};
    };
    void finish(Output& out) const;
    // Holds that carry on from one frame to the next. `noteStart` takes this frame's animated pose as the one joint
    // ranges and the back's give are measured from; `adopt` then starts the holds from a pose given before - last
    // frame's held pose - so they go on from where they were rather than finding a new answer each frame.
    void noteStart();
    void adopt(const Output& from);

    // How a limb sits, for checks and the log. `range`: its hip's or shoulder's swing as a share of how far that joint goes
    // that way (1 is the end of its usual range). In degrees: the bend at its knee or elbow; how far that bend leaves the
    // joint's hinge, as a knee folding sideways; how far it goes the wrong way, as a knee bent forward; and the thigh's or
    // upper arm's twist about itself against the hips or chest. Limbs: 0 left arm, 1 right arm, 2 left leg, 3 right leg.
    struct LimbState {
        bool have = false;
        float range = 0.f, bend = 0.f, sideways = 0.f, over = 0.f, twist = 0.f;
        Vec3 along{}, front{};  // the thigh's or upper arm's direction and its front (where a knee points), model space
    };
    LimbState limbState(int limb) const;

    // Hold-led movement on this skeleton keeps to hard limits; the animation's own does not. The limb's swing, its upper
    // bone's twist and its knee's hinge brought back within them (limbs as limbState).
    void constrainLimb(int limb);
    // A hand, foot or head brought toward a place and turn as far as its limb, wrist, ankle or neck goes within those
    // limits - and no further. What is left is the whole body's to close (turnBody, move).
    void reachWithin(int slot, const Frame& goal);
    // A limb no hold has, falling toward the floor by `share` (0 to 1) of the way, as far as its joints let it: a body off
    // the floor lets its free limbs hang. Limbs as limbState.
    void dangle(int limb, float share);
    // For the simulated skeleton (core/sim.h). Where each standard joint sits in the reference stance (legs hanging, arms
    // out, palms down), at this character's own build, hips at the origin: its bone lengths. And each joint's turn from
    // the reference stance, model space, as `turnOf` - the pose read in the simulated skeleton's terms.
    std::array<Vec3, sCount> referencePlaces() const;
    Quat referenceTurn(int slot) const;
    // A whole pose put on this body: each standard joint turned from the reference stance (model space), the hips at
    // `hips`. Joints not set keep their turn against their parent, so fingers ride their hands.
    void setReferenceTurns(const std::array<Quat, sCount>& turns, const std::array<bool, sCount>& set, const Vec3& hips);
    // A joint's turn against its parent, and setting it so (what hangs from it goes with it).
    Quat localTurn(int slot) const;
    void setLocalTurn(int slot, const Quat& local);
    // A joint turned to a model turn exactly (what hangs from it goes with it).
    void setModelTurn(int slot, const Quat& turn) { setTurn(slot, DirectX::XMVectorSet(turn[0], turn[1], turn[2], turn[3]), DirectX::XM_PI); }
    // The whole body turned about one joint, or about a point, by a turn in model space.
    void turnBody(int slot, const Quat& turn);
    void turnBodyAt(const Vec3& pivot, const Quat& turn);
    // How far a limb's upper bone is twisted about itself from another pose of it (its animation's, say): the hip's or
    // shoulder's own rotation, measured about the limb hanging down. Degrees, either way.
    static float twistFrom(const LimbState& now, const LimbState& was);

    // Lowest point of the body above the model's floor, for checks.
    float lowest() const;
    Vec3 place(int slot) const;

private:
    struct State;
    void forward();
    void turnBranch(int core, DirectX::FXMVECTOR turn);
    void turnSlot(int slot, DirectX::FXMVECTOR turn) { if (binding_->at[slot] >= 0) turnBranch(binding_->at[slot], turn); }
    DirectX::XMVECTOR at(int slot) const;
    DirectX::XMVECTOR turnOf(int slot) const;  // from the reference stance
    void shift(DirectX::FXMVECTOR offset);
    void limb(int first, DirectX::FXMVECTOR goal, float weight, DirectX::FXMVECTOR bendHint);
    // The hip's or shoulder's own rotation for a model turn of the limb's upper bone: its twist against the hips or chest,
    // about the limb hanging down. Radians. And the animation's, while a hold has it (false otherwise).
    float twistOf(int first, DirectX::FXMVECTOR turn) const;
    bool animTwist(int first, float& twist) const;
    // Turns the limb's upper bone about itself back to within `most` radians of the animation's twist.
    void untwist(int first, float most);
    // A held limb led to `goal`, within its joint's range, the trunk making up the rest.
    void carry(int spot, DirectX::FXMVECTOR goal, float give, bool bounded);
    // A limb's first bone against its parent: how far from hanging down, which way it leans, and how far it may go.
    bool limbSwing(int first, int parent, float& angle, DirectX::XMVECTOR& flat) const;
    // The limb's swing back within its range, softly from 85% of it, never past a quarter again beyond it.
    void boundSwing(int limb);
    static float limbRoom(bool arm, bool left, DirectX::FXMVECTOR flat);
    // Bends the body at a spine joint: the part beyond it turns about it, or with `fromChest`, the part before it does.
    void bend(int slot, DirectX::FXMVECTOR turn, bool fromChest);
    // Turns one bone (and what hangs from it) to a model turn, no further than `limit` radians from the animation's
    // own turn of it against its parent.
    void setTurn(int slot, DirectX::FXMVECTOR goal, float limit);
    // Turns a joint so a point below it moves toward a goal, by `weight` and at most `limit` radians.
    void aim(int slot, DirectX::FXMVECTOR point, DirectX::FXMVECTOR goal, float weight, float limit);
    struct Part { DirectX::XMVECTOR a, b, turn; float rx, rz, ry; };
    std::optional<Part> part(int index) const;
    std::optional<Part> sourcePart(int index, const MotionSample& sample, float leg) const;
    float surface(const Part& part, DirectX::FXMVECTOR direction) const;
    float gap(const Part& part, DirectX::FXMVECTOR point, float* along = nullptr, DirectX::XMVECTOR* out = nullptr) const;

    std::shared_ptr<const Binding> binding_;
    bool measured_ = false;
    std::string problem_;
    std::vector<DirectX::XMFLOAT3> scale3_, offset_;  // per core bone, local
    std::vector<DirectX::XMFLOAT4> rest_;             // per core bone, local turn the game has (bones between)
    std::vector<DirectX::XMFLOAT4> q_;                // model turns
    std::vector<DirectX::XMFLOAT4X4> m_;              // model matrices
    DirectX::XMFLOAT3 rootPlace_{};
    Girth girth_;
    float leg_ = .85f, scale_ = 1.f;
    bool childs_ = false, childsLimbs_ = false;
    std::array<float, 2> ankle_{}, toe_{};  // rest heights above the floor
    float pelvisRest_ = .95f;
    // This frame's: how far each joint has given way to holds, and how far each limb swung before any hold moved it
    // (left arm, right arm, left leg, right leg; below zero until a hold asks).
    std::array<float, sCount> given_{};
    std::array<float, 4> startSwing_{-1.f, -1.f, -1.f, -1.f};
    std::array<DirectX::XMFLOAT3, 4> startLean_{};  // which way each limb leaned then, in its parent's axes
    std::vector<DirectX::XMFLOAT4> startLocal_;      // per core bone: the animated pose's own local turn, for the back's give
    // Which way round each hand's fingers last ran around what it held: kept, so a grip never flips over between frames.
    std::array<float, 2> gripSign_{0.f, 0.f};
};

}
