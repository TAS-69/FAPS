#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "sim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <tuple>

namespace faps {
namespace {
using namespace DirectX;

XMVECTOR load(const Quat& q) { return XMQuaternionNormalize(XMVectorSet(q[0], q[1], q[2], q[3])); }
XMVECTOR load(const Vec3& v) { return XMVectorSet(v[0], v[1], v[2], 0.f); }
Quat storeQuat(FXMVECTOR q) {
    XMFLOAT4 v;
    XMStoreFloat4(&v, XMQuaternionNormalize(q));
    return {v.x, v.y, v.z, v.w};
}
Vec3 storeVec(FXMVECTOR v) {
    XMFLOAT3 f;
    XMStoreFloat3(&f, v);
    return {f.x, f.y, f.z};
}
float length(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }

// A turn as a vector along its axis, as long as its angle; and back.
XMVECTOR vectorOf(FXMVECTOR q) {
    auto n = XMQuaternionNormalize(q);
    if (XMVectorGetW(n) < 0.f) n = XMVectorNegate(n);
    const float w = (std::min)(1.f, XMVectorGetW(n));
    const float angle = 2.f * std::acos(w);
    const float s = std::sqrt((std::max)(0.f, 1.f - w * w));
    if (s < 1e-6f) return XMVectorScale(XMVectorSetW(n, 0.f), 2.f);
    return XMVectorScale(XMVectorSetW(n, 0.f), angle / s);
}
XMVECTOR turnOf(FXMVECTOR v) {
    const float angle = length(v);
    if (angle < 1e-7f) return XMQuaternionIdentity();
    return XMQuaternionRotationAxis(XMVectorScale(v, 1.f / angle), angle);
}
// The turn about `axis` that `q` makes, radians, either way.
float twistAbout(FXMVECTOR q, FXMVECTOR axis) {
    float t = 2.f * std::atan2(XMVectorGetX(XMVector3Dot(q, axis)), XMVectorGetW(q));
    if (t > XM_PI) t -= XM_2PI;
    if (t < -XM_PI) t += XM_2PI;
    return t;
}

// ---- The joints ----------------------------------------------------------------------------------------------------
// Each joint, in the reference stance's axes (+X left, +Y up, -Z ahead): which joint it hangs from, what kind it is, the
// way its bone runs (a), the two ways it swings (u, v: a turn about u or v, positive one way), and its range: how far it
// swings each way about u and v, how far it twists from the animation's own twist, and a hinge's range of fold.
enum Kind { root, ball, hinge };
struct Joint {
    int parent;
    Kind kind;
    XMFLOAT3 a, u, v;
    float upU, downU, upV, downV;  // swing range: + and - about u, + and - about v
    float twist;                   // either way from the animation's
    float low, high;               // a hinge's fold
    XMFLOAT3 fold;                 // a hinge's axis, until the animation shows its own
    float mass;                    // share of the body's weight at this joint
    float radius;                  // how thick the body is here, for the floor
};
constexpr float d = 1.f;
const std::array<Joint, sFingers>& joints() {
    // Spine: leaning back about +X, to the right about +Z. Shoulders and arms: up about u, forward about v. Thighs:
    // ahead about +X, out (to its own side) about v. Feet: toes up about +X, inward about v.
    static const std::array<Joint, sFingers> all{{
        {-1, root, {0, d, 0}, {d, 0, 0}, {0, 0, d}, 0, 0, 0, 0, 0, 0, 0, {}, .14f, .11f},                           // pelvis
        {sPelvis, ball, {0, d, 0}, {d, 0, 0}, {0, 0, d}, .3f, .45f, .3f, .3f, .3f, 0, 0, {}, .1f, .1f},               // spine
        {sSpine, ball, {0, d, 0}, {d, 0, 0}, {0, 0, d}, .3f, .45f, .3f, .3f, .3f, 0, 0, {}, .1f, .1f},                // spine1
        {sSpine1, ball, {0, d, 0}, {d, 0, 0}, {0, 0, d}, .25f, .4f, .25f, .25f, .3f, 0, 0, {}, .12f, .11f},           // spine2
        {sSpine2, ball, {0, d, 0}, {d, 0, 0}, {0, 0, d}, .5f, .6f, .45f, .45f, .7f, 0, 0, {}, .03f, .05f},            // neck
        {sNeck, ball, {0, d, 0}, {d, 0, 0}, {0, 0, d}, .4f, .45f, .35f, .35f, .6f, 0, 0, {}, .08f, .1f},              // head
        {sSpine2, ball, {d, 0, 0}, {0, 0, d}, {0, d, 0}, .35f, .15f, .35f, .25f, .2f, 0, 0, {}, .02f, .05f},          // left collarbone
        {sLClavicle, ball, {d, 0, 0}, {0, 0, d}, {0, d, 0}, 1.7f, 1.8f, 2.5f, .9f, 1.2f, 0, 0, {}, .03f, .05f},       // left upper arm
        {sLUpperArm, hinge, {d, 0, 0}, {0, 0, d}, {0, d, 0}, 0, 0, 0, 0, 1.3f, 0, 2.6f, {0, d, 0}, .02f, .04f},       // left forearm
        {sLForearm, ball, {d, 0, 0}, {0, 0, d}, {0, d, 0}, 1.1f, 1.f, .5f, .5f, .2f, 0, 0, {}, .01f, .03f},           // left hand
        {sSpine2, ball, {-d, 0, 0}, {0, 0, -d}, {0, -d, 0}, .35f, .15f, .35f, .25f, .2f, 0, 0, {}, .02f, .05f},       // right collarbone
        {sRClavicle, ball, {-d, 0, 0}, {0, 0, -d}, {0, -d, 0}, 1.7f, 1.8f, 2.5f, .9f, 1.2f, 0, 0, {}, .03f, .05f},    // right upper arm
        {sRUpperArm, hinge, {-d, 0, 0}, {0, 0, -d}, {0, -d, 0}, 0, 0, 0, 0, 1.3f, 0, 2.6f, {0, -d, 0}, .02f, .04f},   // right forearm
        {sRForearm, ball, {-d, 0, 0}, {0, 0, -d}, {0, -d, 0}, 1.1f, 1.f, .5f, .5f, .2f, 0, 0, {}, .01f, .03f},        // right hand
        {sPelvis, ball, {0, -d, 0}, {d, 0, 0}, {0, 0, d}, 2.25f, .35f, .85f, .35f, .7f, 0, 0, {}, .1f, .08f},         // left thigh
        {sLThigh, hinge, {0, -d, 0}, {d, 0, 0}, {0, 0, d}, 0, 0, 0, 0, .1f, 0, 2.6f, {-d, 0, 0}, .05f, .06f},         // left shin
        {sLCalf, ball, {0, 0, -d}, {d, 0, 0}, {0, d, 0}, .45f, .9f, .35f, .35f, .3f, 0, 0, {}, .015f, .04f},          // left foot
        {sLFoot, hinge, {0, 0, -d}, {d, 0, 0}, {0, d, 0}, 0, 0, 0, 0, 0, -.5f, 1.f, {d, 0, 0}, 0, .03f},              // left toes
        {sPelvis, ball, {0, -d, 0}, {d, 0, 0}, {0, 0, -d}, 2.25f, .35f, .85f, .35f, .7f, 0, 0, {}, .1f, .08f},        // right thigh
        {sRThigh, hinge, {0, -d, 0}, {d, 0, 0}, {0, 0, -d}, 0, 0, 0, 0, .1f, 0, 2.6f, {-d, 0, 0}, .05f, .06f},        // right shin
        {sRCalf, ball, {0, 0, -d}, {d, 0, 0}, {0, -d, 0}, .45f, .9f, .35f, .35f, .3f, 0, 0, {}, .015f, .04f},         // right foot
        {sRFoot, hinge, {0, 0, -d}, {d, 0, 0}, {0, -d, 0}, 0, 0, 0, 0, 0, -.5f, 1.f, {d, 0, 0}, 0, .03f},             // right toes
    }};
    return all;
}

XMVECTOR v3(const XMFLOAT3& f) { return XMVectorSet(f.x, f.y, f.z, 0.f); }

// How far the settings let a joint go, as a multiple of its range (its swing or fold), and of its twist.
float rangeScale(int slot) {
    const auto& s = simSettings();
    float scale = 1.f;
    switch (slot) {
    case sSpine: case sSpine1: case sSpine2: scale = s.rangeSpine; break;
    case sNeck: case sHead: scale = s.rangeNeck; break;
    case sLClavicle: case sRClavicle: case sLUpperArm: case sRUpperArm: scale = s.rangeShoulders; break;
    case sLForearm: case sRForearm: scale = s.rangeElbows; break;
    case sLHand: case sRHand: scale = s.rangeWrists; break;
    case sLThigh: case sRThigh: scale = s.rangeHips; break;
    case sLCalf: case sRCalf: scale = s.rangeKnees; break;
    case sLFoot: case sRFoot: case sLToe: case sRToe: scale = s.rangeAnkles; break;
    default: break;
    }
    return std::clamp(scale, .05f, 4.f);
}
float twistScale() { return std::clamp(simSettings().rangeTwist, .05f, 4.f); }

// The turn a joint's numbers make, against its parent, in reference axes: its twist about its bone, then its swing (a
// hinge's fold about its axis).
XMVECTOR relOf(const Joint& j, const Vec3& hingeAxis, const Vec3& n) {
    if (j.kind == root) return XMQuaternionIdentity();
    const auto twist = XMQuaternionRotationAxis(v3(j.a), n[2]);
    const auto bend = j.kind == hinge ? XMQuaternionRotationAxis(XMVector3Normalize(load(hingeAxis)), n[0])
                                      : turnOf(v3(j.u) * n[0] + v3(j.v) * n[1]);
    return XMQuaternionNormalize(XMQuaternionMultiply(twist, bend));
}
Vec3 numbersOf(const Joint& j, const Vec3& hingeAxis, FXMVECTOR rel) {
    if (j.kind == root) return {};
    const float twist = twistAbout(rel, v3(j.a));
    const auto rest = XMQuaternionMultiply(XMQuaternionInverse(XMQuaternionRotationAxis(v3(j.a), twist)), rel);
    if (j.kind == hinge) return {twistAbout(rest, XMVector3Normalize(load(hingeAxis))), 0.f, twist};
    const auto swing = vectorOf(rest);
    return {XMVectorGetX(XMVector3Dot(swing, v3(j.u))), XMVectorGetX(XMVector3Dot(swing, v3(j.v))), twist};
}

// A joint with its ranges as the settings have them.
Joint scaledJoint(int slot) {
    auto j = joints()[static_cast<std::size_t>(slot)];
    const float r = rangeScale(slot), t = twistScale();
    j.upU *= r;
    j.downU *= r;
    j.upV *= r;
    j.downV *= r;
    j.twist *= t;
    if (j.kind == hinge) {
        j.high = j.low + (j.high - j.low) * r;
    }
    return j;
}

// ---- Weights of the solve ----
constexpr float basePinWeight = 2000.f, basePinTurnWeight = 400.f;
constexpr float animWeight = 6.f, twistShare = .6f;
constexpr float hipsPlaceWeight = 60.f, hipsTurnWeight = 25.f;
constexpr float inertiaWeight = 120.f;
constexpr float floorWeight = 400.f, baseApartWeight = 300.f;
// A joint of the animation jumping this far in one frame is a cut - or, over a long frame, moving faster than this.
constexpr float cutSpeed = 6.f;

// How close two segments come.
float closest(FXMVECTOR a0, FXMVECTOR a1, FXMVECTOR b0, GXMVECTOR b1) {
    const auto d1 = a1 - a0, d2 = b1 - b0, r = a0 - b0;
    const float a = XMVectorGetX(XMVector3Dot(d1, d1)), e = XMVectorGetX(XMVector3Dot(d2, d2)), f = XMVectorGetX(XMVector3Dot(d2, r));
    float u = 0.f, t = 0.f;
    if (a > 1e-8f && e > 1e-8f) {
        const float c = XMVectorGetX(XMVector3Dot(d1, r)), bb = XMVectorGetX(XMVector3Dot(d1, d2)), denom = a * e - bb * bb;
        u = denom > 1e-8f ? std::clamp((bb * f - c * e) / denom, 0.f, 1.f) : 0.f;
        t = (bb * u + f) / e;
        if (t < 0.f) {
            t = 0.f;
            u = std::clamp(-c / a, 0.f, 1.f);
        } else if (t > 1.f) {
            t = 1.f;
            u = std::clamp((bb - c) / a, 0.f, 1.f);
        }
    } else if (e > 1e-8f) t = std::clamp(f / e, 0.f, 1.f);
    else if (a > 1e-8f) u = std::clamp(-XMVectorGetX(XMVector3Dot(d1, r)) / a, 0.f, 1.f);
    return XMVectorGetX(XMVector3Length((a0 + d1 * u) - (b0 + d2 * t)));
}
// Joints stiffen toward the ends of their ranges, as real ones do: from this share of the range on, past the animation's
// own reach, a joint resists going further, so a falling limb slows before its limit instead of stopping dead at it.
// And they move as a living body's do, not a rag doll's: a joint resists turning fast (its numbers changing from one
// frame to the next), which settles a swing and softens a fall.
float tuned(const char* name, float value) {
    char key[64];
    std::snprintf(key, sizeof key, "FAPS_SIM_%s", name);
    if (const char* text = std::getenv(key)) return static_cast<float>(std::atof(text));
    return value;
}
const float baseEndWeight = tuned("END", 6.f);
const float baseJointDamping = tuned("DAMPING", 25.f);
// Off the floor a body swings about its holds, but as a person does, not a rag doll: its turning is damped. And what
// comes down onto the floor slows as it nears it and does not skate along it.
// A body standing on its animation, pulled from it by a hold and let go, goes back to it over a moment, not at once:
// how far it is from its animation changes no faster than this lets it (a quarter of a second or so).
const float baseHipsDamping = tuned("HIPS_DAMPING", 230.f), baseHipsSpinDamping = tuned("HIPS_SPIN_DAMPING", 95.f);
// What the animation stands, kneels, sits or lies on stays planted where it is on the floor while the body's weight
// is on it - a body pulled leans or tips over its feet rather than lifting off them - unless a hold has that part.
const float plantWeight = tuned("PLANT", 0.f), plantNear = .04f;
// A body standing on the floor is heavy: lifting it off costs, so a hold that pulls it tips it over what it stands on, or
// bends it, before it lifts it - and lifts it once nothing else will do.
const float liftWeight = tuned("LIFT", 0.f);
const float baseSwingDamping = tuned("SWING", 30.f), baseCushion = tuned("CUSHION", 300.f);
constexpr float baseGravity = 9.81f;

}  // namespace

// ---- A body ------------------------------------------------------------------------------------------------------

void SimBody::build(const Fit& fit) {
    const auto places = fit.referencePlaces();
    const auto& binding = fit.binding();
    const auto& all = joints();
    for (int s = 0; s < sFingers; ++s) {
        const auto i = static_cast<std::size_t>(s);
        has_[i] = binding.has[i] && binding.at[i] >= 0;
        const int parent = all[i].parent;
        offset_[i] = parent < 0 ? Vec3{} : storeVec(load(places[i]) - load(places[static_cast<std::size_t>(parent)]));
        hinge_[i] = {all[i].fold.x, all[i].fold.y, all[i].fold.z};
        authority[i] = 1.f;
    }
    trunk = .14f * fit.leg();
    built_ = true;
    started_ = false;
}

void SimBody::pose(const Numbers& n, SimPose& out, std::array<Vec3, sFingers>& places) const {
    const auto& all = joints();
    std::array<XMVECTOR, sFingers> turns{};
    std::array<XMVECTOR, sFingers> at{};
    turns[0] = load(n.hipsTurn);
    at[0] = load(n.hips);
    for (int s = 1; s < sFingers; ++s) {
        const auto i = static_cast<std::size_t>(s);
        const auto p = static_cast<std::size_t>(all[i].parent);
        const auto rel = has_[i] ? relOf(all[i], hinge_[i], n.joint[i]) : XMQuaternionIdentity();
        turns[i] = XMQuaternionNormalize(XMQuaternionMultiply(rel, turns[p]));
        at[i] = at[p] + XMVector3Rotate(load(offset_[i]), turns[p]);
    }
    out.hips = storeVec(at[0]);
    for (std::size_t i = 0; i < turns.size(); ++i) {
        out.turn[i] = storeQuat(turns[i]);
        places[i] = storeVec(at[i]);
    }
}

void SimBody::decompose(const SimPose& p, Numbers& out) const {
    const auto& all = joints();
    out.hips = p.hips;
    out.hipsTurn = p.turn[0];
    for (int s = 1; s < sFingers; ++s) {
        const auto i = static_cast<std::size_t>(s);
        if (!has_[i]) {
            out.joint[i] = {};
            continue;
        }
        const auto rel = XMQuaternionMultiply(load(p.turn[i]), XMQuaternionInverse(load(p.turn[static_cast<std::size_t>(all[i].parent)])));
        out.joint[i] = numbersOf(all[i], hinge_[i], rel);
    }
}

void SimBody::clamp(Numbers& n) const {
    const auto& all = joints();
    for (int s = 1; s < sFingers; ++s) {
        const auto i = static_cast<std::size_t>(s);
        const auto j = scaledJoint(s);
        auto& x = n.joint[i];
        const auto& a = animNumbers_.joint[i];
        if (!has_[i]) {
            x = {};
            continue;
        }
        // Twist: so far either way from the animation's own.
        x[2] = std::clamp(x[2], a[2] - j.twist, a[2] + j.twist);
        if (j.kind == hinge) {
            x[0] = std::clamp(x[0], (std::min)(j.low, a[0]), (std::max)(j.high, a[0]));
            x[1] = 0.f;
            continue;
        }
        // Swing: within the joint's range, an ellipse each quarter of its own size; an animation already further keeps
        // its reach, the range growing with it the way it leans.
        const auto reach = [&](const Vec3& p) {
            const float ru = p[0] >= 0.f ? j.upU : j.downU, rv = p[1] >= 0.f ? j.upV : j.downV;
            return std::sqrt(p[0] * p[0] / (ru * ru + 1e-9f) + p[1] * p[1] / (rv * rv + 1e-9f));
        };
        const float allowed = (std::max)(1.f, reach(a));
        const float now = reach(x);
        if (now > allowed) {
            x[0] *= allowed / now;
            x[1] *= allowed / now;
        }
    }
}

void SimBody::animate(const SimPose& anim, float seconds) {
    // The animation cut to somewhere else - the hips turned a third of the way round in one frame, or (below) any joint
    // jumping more than a forearm's length - starts the body again from it: carried on from where it was, it would be
    // solved toward a pose far off, from the wrong side of every joint.
    const auto wasPlaces = animPlaces_;
    if (started_) {
        const float turned = 2.f * std::acos(std::clamp(std::abs(XMVectorGetX(XMQuaternionDot(load(anim.turn[0]), load(anim_.turn[0])))), 0.f, 1.f));
        if (turned > 1.f) {
            started_ = false;
            ++cuts_;
        }
    }
    anim_ = anim;
    const auto& all = joints();
    // A hinge's axis is the one its animation folds it about, wherever the skeleton's reference has it; a straight joint
    // keeps the one it had.
    for (int s = 1; s < sFingers; ++s) {
        const auto i = static_cast<std::size_t>(s);
        if (all[i].kind != hinge || !has_[i]) continue;
        const auto rel = XMQuaternionMultiply(load(anim.turn[i]), XMQuaternionInverse(load(anim.turn[static_cast<std::size_t>(all[i].parent)])));
        const auto bone = v3(all[i].a);
        const auto folded = XMVector3Rotate(bone, rel);
        // Folded well, the animation's own axis exactly, so the body keeps to it; nearly straight, where its axis says
        // little, eased toward it.
        const auto across = XMVector3Cross(bone, folded);
        const float clear = length(across);
        if (clear > .1f) {
            // The way it folds stays the way that joint folds: an animation bending it a little past straight (a knee
            // locked back) gives the opposite axis, and taken as it is, a hold would then fold the joint backward.
            auto learnt = XMVector3Normalize(across);
            if (XMVectorGetX(XMVector3Dot(learnt, v3(all[i].fold))) < 0.f) learnt = XMVectorNegate(learnt);
            const float take = std::clamp((clear - .1f) / .2f, 0.f, 1.f);
            hinge_[i] = storeVec(XMVector3Normalize(XMVectorLerp(load(hinge_[i]), learnt, take)));
        } else {
            // Straight, the animation says nothing of its axis: it goes back, over a moment, to the way that joint folds
            // in the body at rest - rather than keeping whatever an earlier pose bent it about, which a hold folding
            // it now would fold it sideways along.
            hinge_[i] = storeVec(XMVector3Normalize(XMVectorLerp(load(hinge_[i]), v3(all[i].fold), (std::min)(1.f, 6.f * seconds))));
        }
    }
    decompose(anim, animNumbers_);
    pose(animNumbers_, animPose_, animPlaces_);
    if (started_)
        for (std::size_t i = 0; i < sFingers; ++i)
            if ((has_[i] || !i) && length(load(animPlaces_[i]) - load(wasPlaces[i])) > (std::max)(simSettings().cutDistance, cutSpeed * seconds)) {
                started_ = false;
                ++cuts_;
                break;
            }
    if (!started_) {
        numbers_ = animNumbers_;
        pose(numbers_, pose_, places_);
        before_ = places_;
        speed_ = {};
        hasSpeed_ = false;
        started_ = true;
    }
}

Vec3 SimBody::place(int slot) const { return places_[static_cast<std::size_t>(slot)]; }
Quat SimBody::turn(int slot) const { return pose_.turn[static_cast<std::size_t>(slot)]; }
Vec3 SimBody::pointOn(int slot, const Vec3& offset) const {
    return storeVec(load(place(slot)) + XMVector3Rotate(load(offset), load(turn(slot))));
}
namespace {
XMVECTOR pointAt(const std::array<Vec3, sFingers>& places, const SimPose& pose, const SimPoint& p) {
    auto base = load(places[static_cast<std::size_t>(p.from)]);
    if (p.to >= 0) base += (load(places[static_cast<std::size_t>(p.to)]) - base) * p.along;
    return base + XMVector3Rotate(load(p.offset), load(pose.turn[static_cast<std::size_t>(p.turn)]));
}
}
Vec3 SimBody::pointOn(const SimPoint& point) const { return storeVec(pointAt(places_, pose_, point)); }
Vec3 SimBody::animPointOn(const SimPoint& point) const { return storeVec(pointAt(animPlaces_, animPose_, point)); }
Vec3 SimBody::offsetOf(int slot, const Vec3& at) const {
    return storeVec(XMVector3InverseRotate(load(at) - load(place(slot)), load(turn(slot))));
}
std::array<float, 3> SimBody::numbers(int slot) const {
    const auto& n = numbers_.joint[static_cast<std::size_t>(slot)];
    return {n[0], n[1], n[2]};
}

Vec3 SimBody::centre() const {
    const auto& all = joints();
    auto sum = XMVectorZero();
    float mass = 0.f;
    for (std::size_t i = 0; i < sFingers; ++i) {
        if (!has_[i] && i) continue;
        sum += load(places_[i]) * all[i].mass;
        mass += all[i].mass;
    }
    return storeVec(sum / (std::max)(mass, 1e-6f));
}

float SimBody::lowest(bool animation) const {
    const auto& all = joints();
    const auto& at = animation ? animPlaces_ : places_;
    float low = 1e9f;
    for (std::size_t i = 0; i < sFingers; ++i)
        if (has_[i] || !i) low = (std::min)(low, at[i][1] - all[i].radius);
    return low;
}

bool withinRange(const SimBody& body, float slack) {
    auto n = body.numbers_;
    body.clamp(n);
    for (std::size_t i = 0; i < n.joint.size(); ++i)
        for (int k = 0; k < 3; ++k)
            if (std::abs(n.joint[i][static_cast<std::size_t>(k)] - body.numbers_.joint[i][static_cast<std::size_t>(k)]) > slack) return false;
    return true;
}

// ---- The group's solve ------------------------------------------------------------------------------------------------

namespace {

// One number the solve may change: a body's hips place (0-2) or turn (3-5, a small turn after the current one), or a
// joint's number.
struct Unknown {
    int body, slot, which;  // slot -1: the hips
};

float& numberAt(const Unknown& u, std::vector<SimBody::Numbers>& n, std::vector<XMFLOAT3>& turn) {
    auto& b = n[static_cast<std::size_t>(u.body)];
    if (u.slot < 0) return u.which < 3 ? b.hips[static_cast<std::size_t>(u.which)] : (&turn[static_cast<std::size_t>(u.body)].x)[u.which - 3];
    return b.joint[static_cast<std::size_t>(u.slot)][static_cast<std::size_t>(u.which)];
}

void apply(const std::vector<Unknown>& unknowns, const std::vector<float>& x, std::vector<SimBody::Numbers>& n,
           std::vector<XMFLOAT3>& turn) {
    for (std::size_t k = 0; k < unknowns.size(); ++k) {
        const auto& u = unknowns[k];
        auto& b = n[static_cast<std::size_t>(u.body)];
        if (u.slot < 0) {
            if (u.which < 3) b.hips[static_cast<std::size_t>(u.which)] = x[k];
            else (&turn[static_cast<std::size_t>(u.body)].x)[u.which - 3] = x[k];
        } else b.joint[static_cast<std::size_t>(u.slot)][static_cast<std::size_t>(u.which)] = x[k];
    }
}

// Solves the normal equations A x = b (A symmetric, positive): Cholesky. False when it is not.
bool solveNormal(std::vector<double>& a, std::vector<double>& b, int n) {
    for (int j = 0; j < n; ++j) {
        double sum = a[static_cast<std::size_t>(j * n + j)];
        for (int k = 0; k < j; ++k) sum -= a[static_cast<std::size_t>(j * n + k)] * a[static_cast<std::size_t>(j * n + k)];
        if (!(sum > 1e-12)) return false;
        const double root = std::sqrt(sum);
        a[static_cast<std::size_t>(j * n + j)] = root;
        for (int i = j + 1; i < n; ++i) {
            double s = a[static_cast<std::size_t>(i * n + j)];
            for (int k = 0; k < j; ++k) s -= a[static_cast<std::size_t>(i * n + k)] * a[static_cast<std::size_t>(j * n + k)];
            a[static_cast<std::size_t>(i * n + j)] = s / root;
        }
    }
    for (int i = 0; i < n; ++i) {
        double s = b[static_cast<std::size_t>(i)];
        for (int k = 0; k < i; ++k) s -= a[static_cast<std::size_t>(i * n + k)] * b[static_cast<std::size_t>(k)];
        b[static_cast<std::size_t>(i)] = s / a[static_cast<std::size_t>(i * n + i)];
    }
    for (int i = n - 1; i >= 0; --i) {
        double s = b[static_cast<std::size_t>(i)];
        for (int k = i + 1; k < n; ++k) s -= a[static_cast<std::size_t>(k * n + i)] * b[static_cast<std::size_t>(k)];
        b[static_cast<std::size_t>(i)] = s / a[static_cast<std::size_t>(i * n + i)];
    }
    return true;
}

}  // namespace

SimSettings& simSettings() {
    static SimSettings settings;
    return settings;
}

SimReport solveGroup(std::vector<SimBody*>& bodies, const std::vector<SimHold>& holds, float seconds) {
    SimReport report;
    const float dt = std::clamp(seconds, 1.f / 240.f, 1.f / 15.f);
    // This frame's weights, from the settings. Damping weighs as its square, so a body twice as fast has every damping
    // weight divided by the square root of two.
    const auto& set = simSettings();
    const float slow = set.damping ? 1.f / std::sqrt(std::clamp(set.speed, .05f, 20.f)) : 0.f;
    const float jointDamping = baseJointDamping * (std::max)(0.f, set.jointDamping) * slow;
    const float swingDamping = baseSwingDamping * (std::max)(0.f, set.swingDamping) * slow;
    const float hipsDamping = baseHipsDamping * (std::max)(0.f, set.returnDamping) * slow;
    const float hipsSpinDamping = baseHipsSpinDamping * (std::max)(0.f, set.returnDamping) * slow;
    const float cushion = set.cushion ? baseCushion * (set.damping ? slow : 1.f) : 0.f;
    const float endWeight = set.limits ? baseEndWeight * (std::max)(0.f, set.endStiffness) : 0.f;
    const float gravity = set.gravity ? baseGravity * (std::max)(0.f, set.gravityScale) : 0.f;
    const float apartWeight = set.apart ? baseApartWeight : 0.f;
    const float pinTurnWeight = basePinTurnWeight * (std::max)(0.f, set.gripTurn);
    const float pinWeight = basePinWeight * std::clamp(set.holdFirmness, .05f, 20.f);
    const float endStarts = std::clamp(set.softFrom, .05f, 1.f);
    const float cushionZone = (std::max)(set.cushionZone, .01f);
    const float keepSpeed = std::clamp(set.keepSpeed, 0.f, 1.f);
    const float trunkSpacing = (std::max)(set.trunkSpacing, 0.f);
    const auto& all = joints();
    const auto count = bodies.size();
    if (!count) return report;

    // A body that leads takes its animation as it is, but for the wrists it holds with - and, holding a body held more
    // than once, whose holds its own joints cannot all meet, the arms: they keep last frame's give.
    std::vector<std::array<bool, sFingers>> gives(count), reaches(count);
    std::vector<int> heldBy(count, 0);
    for (const auto& h : holds)
        if (h.a >= 0 && h.a < static_cast<int>(count) && h.a != h.b) ++heldBy[static_cast<std::size_t>(h.a)];
    for (const auto& h : holds) {
        for (const auto& [body, slot, other] : {std::tuple{h.a, h.slotA, h.b}, std::tuple{h.b, h.slotB, h.a}}) {
            if (body < 0 || body >= static_cast<int>(count) || !bodies[static_cast<std::size_t>(body)]->leads) continue;
            if (slot != sLHand && slot != sRHand) continue;
            gives[static_cast<std::size_t>(body)][static_cast<std::size_t>(slot)] = true;
            if (other >= 0 && other < static_cast<int>(count) && heldBy[static_cast<std::size_t>(other)] > 1)
                reaches[static_cast<std::size_t>(body)][static_cast<std::size_t>(slot)] = true;
        }
    }
    for (std::size_t b = 0; b < count; ++b) {
        auto& body = *bodies[b];
        if (!body.leads) continue;
        auto n = body.animNumbers_;
        for (const int hand : {sLHand, sRHand}) {
            if (!gives[b][static_cast<std::size_t>(hand)]) continue;
            const auto h = static_cast<std::size_t>(hand), f = static_cast<std::size_t>(all[h].parent);
            n.joint[h] = body.numbers_.joint[h];
            n.joint[f][2] = body.numbers_.joint[f][2];
            if (reaches[b][h]) {
                const auto u = static_cast<std::size_t>(all[f].parent);
                n.joint[f][0] = body.numbers_.joint[f][0];
                n.joint[u] = body.numbers_.joint[u];
            }
        }
        body.clamp(n);
        body.numbers_ = n;
        body.pose(n, body.pose_, body.places_);
    }

    // The unknowns: every body's hips and every joint number it has - a leading body's only its giving wrists.
    std::vector<Unknown> unknowns;
    for (std::size_t b = 0; b < count; ++b) {
        const auto& body = *bodies[b];
        if (body.leads) {
            for (const int hand : {sLHand, sRHand}) {
                const auto h = static_cast<std::size_t>(hand);
                if (!gives[b][h] || !body.has_[h]) continue;
                unknowns.push_back({static_cast<int>(b), hand, 0});
                unknowns.push_back({static_cast<int>(b), hand, 1});
                unknowns.push_back({static_cast<int>(b), hand, 2});
                const int forearm = all[h].parent, upper = all[static_cast<std::size_t>(forearm)].parent;
                if (body.has_[static_cast<std::size_t>(forearm)]) unknowns.push_back({static_cast<int>(b), forearm, 2});
                if (!reaches[b][h]) continue;
                if (body.has_[static_cast<std::size_t>(forearm)]) unknowns.push_back({static_cast<int>(b), forearm, 0});
                if (body.has_[static_cast<std::size_t>(upper)])
                    for (int w = 0; w < 3; ++w) unknowns.push_back({static_cast<int>(b), upper, w});
            }
            continue;
        }
        for (int w = 0; w < 6; ++w) unknowns.push_back({static_cast<int>(b), -1, w});
        for (int s = 1; s < sFingers; ++s) {
            if (!body.has_[static_cast<std::size_t>(s)]) continue;
            const auto& j = all[static_cast<std::size_t>(s)];
            unknowns.push_back({static_cast<int>(b), s, 0});
            if (j.kind == ball) unknowns.push_back({static_cast<int>(b), s, 1});
            if (j.twist > 0.f) unknowns.push_back({static_cast<int>(b), s, 2});
        }
    }
    const int n = static_cast<int>(unknowns.size());

    // Where each body's points are expected this frame from its motion so far: carried on by its velocity, and pulled
    // down by as much of gravity as the floor does not hold up.
    std::vector<std::array<Vec3, sFingers>> expected(count);
    for (std::size_t b = 0; b < count; ++b) {
        const auto& body = *bodies[b];
        const float fall = gravity * dt * dt * (1.f - std::clamp(body.support, 0.f, 1.f));
        for (std::size_t i = 0; i < sFingers; ++i) {
            const auto carried = body.hasSpeed_ ? XMVectorScale(load(body.speed_[i]), dt) : XMVectorZero();
            expected[b][i] = storeVec(load(body.before_[i]) + carried - XMVectorSet(0, fall, 0, 0));
        }
    }

    std::vector<SimBody::Numbers> startNumbers(count);
    for (std::size_t b = 0; b < count; ++b) {
        startNumbers[b] = bodies[b]->numbers_;
        if (!bodies[b]->hasSpeed_) bodies[b]->animWas_ = bodies[b]->animNumbers_;
    }
    // Every body starts the solve within its ranges. They move with its animation, so last frame's numbers can lie
    // outside this frame's (a cut, a quick change of pose); left so, every step the solve tries is snapped back into
    // them, costs more than it gains, and the solve goes nowhere. (Its damping still measures from where it was.)
    if (set.limits)
        for (std::size_t b = 0; b < count; ++b) {
            auto& body = *bodies[b];
            if (body.leads) continue;
            auto n = body.numbers_;
            body.clamp(n);
            body.numbers_ = n;
            body.pose(n, body.pose_, body.places_);
        }

    // The residuals: every term the solve weighs, weighted - each body's own in a block of its own, then the holds', so a
    // change to one body's numbers recomputes only its block and the holds.
    std::vector<SimPose> poses(count);
    std::vector<std::array<Vec3, sFingers>> places(count);
    const auto shapeBody = [&](std::size_t b, const SimBody::Numbers& num, const XMFLOAT3& t, SimPose& pose, std::array<Vec3, sFingers>& at) {
        auto shaped = num;
        shaped.hipsTurn = storeQuat(XMQuaternionMultiply(load(num.hipsTurn), turnOf(XMLoadFloat3(&t))));
        bodies[b]->pose(shaped, pose, at);
    };
    const auto bodyTerms = [&](std::size_t b, const SimBody::Numbers& num, const SimPose& pose, const std::array<Vec3, sFingers>& at, float* out) {
        const auto& body = *bodies[b];
        const auto& anim = body.animNumbers_;
        const float support = std::clamp(body.support, 0.f, 1.f);
        const float lead = std::clamp(body.authority[0], 0.f, 20.f);
        int e = 0;
        // The animation, joint by joint, as strongly as it holds each.
        for (int s = 1; s < sFingers; ++s) {
            const auto i = static_cast<std::size_t>(s);
            if (!body.has_[i]) continue;
            const float k = animWeight * std::clamp(body.authority[i], 0.f, 20.f);
            const auto& x = num.joint[i];
            out[e++] = k * (x[0] - anim.joint[i][0]);
            if (all[i].kind == ball) out[e++] = k * (x[1] - anim.joint[i][1]);
            if (all[i].twist > 0.f) out[e++] = k * twistShare * (x[2] - anim.joint[i][2]);
        }
        // Turning away from the animation no faster than a body does (moving with it, as fast as it likes).
        const auto& was = startNumbers[b];
        const auto& animWas = body.animWas_;
        for (int s = 1; s < sFingers; ++s) {
            const auto i = static_cast<std::size_t>(s);
            if (!body.has_[i]) continue;
            const float k = jointDamping * std::clamp(body.limbDamping, 0.f, 4.f);  // (a leading body's joints, its animation's but for what gives, never change from it)
            const auto change = [&](int c) {
                const auto at = static_cast<std::size_t>(c);
                return k * ((num.joint[i][at] - was.joint[i][at]) - (anim.joint[i][at] - animWas.joint[i][at]));
            };
            out[e++] = change(0);
            out[e++] = all[i].kind == ball ? change(1) : 0.f;
            out[e++] = all[i].twist > 0.f ? change(2) : 0.f;
        }
        // The ends of the joints' ranges.
        for (int s = 1; s < sFingers; ++s) {
            const auto i = static_cast<std::size_t>(s);
            if (!body.has_[i]) continue;
            const auto j = scaledJoint(s);
            const auto& x = num.joint[i];
            const auto& a = anim.joint[i];
            float bend = 0.f;
            if (j.kind == hinge) {
                const float low = (std::min)(j.low, a[0]), high = (std::max)(j.high, a[0]), range = (std::max)(high - low, .1f);
                const float from = (std::max)(high - (1.f - endStarts) * range, a[0]), to = (std::min)(low + (1.f - endStarts) * range, a[0]);
                bend = ((std::max)(0.f, x[0] - from) + (std::max)(0.f, to - x[0])) / range;
            } else if (j.kind == ball) {
                const auto reach = [&](const Vec3& p) {
                    const float ru = p[0] >= 0.f ? j.upU : j.downU, rv = p[1] >= 0.f ? j.upV : j.downV;
                    return std::sqrt(p[0] * p[0] / (ru * ru + 1e-9f) + p[1] * p[1] / (rv * rv + 1e-9f));
                };
                const float own = reach(a);
                bend = (std::max)(0.f, reach(x) - (std::max)(endStarts * (std::max)(1.f, own), own));
            }
            out[e++] = endWeight * bend;
            out[e++] = j.twist > 0.f ? endWeight * (std::max)(0.f, std::abs(x[2] - a[2]) / j.twist - endStarts) : 0.f;
        }
        // Its place and turn, as far as its weight is on the floor and the animation has them.
        const float place = hipsPlaceWeight * support * lead, spin = hipsTurnWeight * support * lead;
        for (int c = 0; c < 3; ++c) out[e++] = place * (pose.hips[static_cast<std::size_t>(c)] - body.anim_.hips[static_cast<std::size_t>(c)]);
        const auto off = vectorOf(XMQuaternionMultiply(XMQuaternionInverse(load(body.anim_.turn[0])), load(pose.turn[0])));
        out[e++] = spin * XMVectorGetX(off);
        out[e++] = spin * XMVectorGetY(off);
        out[e++] = spin * XMVectorGetZ(off);
        // Inertia and gravity: each joint's share of the weight where its motion carries it, as far as the body is off
        // the floor. (On it, and for a body that leads, the animation moves it.)
        const float carry = body.leads ? 0.f : inertiaWeight * (1.f - support);
        for (std::size_t i = 0; i < sFingers; ++i) {
            const float m = std::sqrt(all[i].mass) * carry;
            if (all[i].mass <= 0.f) continue;
            for (int c = 0; c < 3; ++c) out[e++] = m * (at[i][static_cast<std::size_t>(c)] - expected[b][i][static_cast<std::size_t>(c)]);
        }
        // The floor: nothing goes through it.
        const float under = body.leads ? 0.f : floorWeight;
        for (std::size_t i = 0; i < sFingers; ++i) out[e++] = under * (std::max)(0.f, body.floor + all[i].radius - at[i][1]);
        // Its weight, as far as the floor has it: its lowest part kept down.
        {
            float low = 1e9f, animLow = 1e9f;
            for (std::size_t i = 0; i < sFingers; ++i) {
                if (!body.has_[i] && i) continue;
                low = (std::min)(low, at[i][1] - all[i].radius);
                animLow = (std::min)(animLow, body.animPlaces_[i][1] - all[i].radius);
            }
            out[e++] = (body.leads ? 0.f : liftWeight * support) * (std::max)(0.f, low - animLow);
        }
        // What its animation has on the floor, planted there while its weight is on it.
        for (std::size_t i = 0; i < sFingers; ++i) {
            const float above = body.animPlaces_[i][1] - all[i].radius - body.floor;
            const float near = std::clamp(1.f - above / plantNear, 0.f, 1.f);
            const float k = body.leads || !body.has_[i] ? 0.f : plantWeight * support * near * std::clamp(body.authority[i], 0.f, 1.f);
            for (int c = 0; c < 3; ++c) out[e++] = k * (at[i][static_cast<std::size_t>(c)] - body.animPlaces_[i][static_cast<std::size_t>(c)]);
        }
        // Nearing it, slowed and held back from sliding, as far as the body is off it.
        const float free = body.leads ? 0.f : 1.f - support;
        for (std::size_t i = 0; i < sFingers; ++i) {
            const float above = body.before_[i][1] - body.floor - all[i].radius;
            const float near = std::clamp(1.f - above / cushionZone, 0.f, 1.f);
            const float k = cushion * free * near * near;
            for (int c = 0; c < 3; ++c) out[e++] = k * (at[i][static_cast<std::size_t>(c)] - body.before_[i][static_cast<std::size_t>(c)]);
        }
        // How far it is from its animation's place and turn, changing slowly while the floor has it.
        {
            const float frames = std::sqrt(1.f / (std::max)(dt * 60.f, .1f));
            const float kp = body.leads ? 0.f : hipsDamping * support * frames, kt = body.leads ? 0.f : hipsSpinDamping * support * frames;
            const auto& was = startNumbers[b];
            const auto& animWas = body.animWas_;
            const auto off = (load(pose.hips) - load(body.anim_.hips)) - (load(was.hips) - load(animWas.hips));
            out[e++] = kp * XMVectorGetX(off);
            out[e++] = kp * XMVectorGetY(off);
            out[e++] = kp * XMVectorGetZ(off);
            const auto turnOff = vectorOf(XMQuaternionMultiply(XMQuaternionInverse(load(body.anim_.turn[0])), load(pose.turn[0]))) -
                                 vectorOf(XMQuaternionMultiply(XMQuaternionInverse(load(animWas.hipsTurn)), load(was.hipsTurn)));
            out[e++] = kt * XMVectorGetX(turnOff);
            out[e++] = kt * XMVectorGetY(turnOff);
            out[e++] = kt * XMVectorGetZ(turnOff);
        }
        // Its turning as a whole, damped.
        {
            const auto turned = vectorOf(XMQuaternionMultiply(XMQuaternionInverse(load(startNumbers[b].hipsTurn)), load(pose.turn[0])));
            const float k = swingDamping * free;
            out[e++] = k * XMVectorGetX(turned);
            out[e++] = k * XMVectorGetY(turned);
            out[e++] = k * XMVectorGetZ(turned);
        }
        return e;
    };
    std::vector<float> animApart(count * count, 0.f);
    for (std::size_t i = 0; i < count; ++i)
        for (std::size_t j = i + 1; j < count; ++j)
            animApart[i * count + j] = closest(load(bodies[i]->animPlace(sPelvis)), load(bodies[i]->animPlace(sHead)), load(bodies[j]->animPlace(sPelvis)),
                                               load(bodies[j]->animPlace(sHead))) - .01f;
    const auto holdTerms = [&](float* out) {
        int e = 0;
        for (const auto& h : holds) {
            if (h.a < 0 || h.a >= static_cast<int>(count) || h.weight <= 0.f) continue;
            const auto ta = load(poses[static_cast<std::size_t>(h.a)].turn[static_cast<std::size_t>(h.slotA)]);
            const auto pa = pointAt(places[static_cast<std::size_t>(h.a)], poses[static_cast<std::size_t>(h.a)], h.pointA);
            XMVECTOR pb, tb = XMQuaternionIdentity();
            const bool other = h.b >= 0 && h.b < static_cast<int>(count);
            if (other) {
                tb = load(poses[static_cast<std::size_t>(h.b)].turn[static_cast<std::size_t>(h.slotB)]);
                pb = pointAt(places[static_cast<std::size_t>(h.b)], poses[static_cast<std::size_t>(h.b)], h.pointB);
            } else pb = load(h.place);
            const auto& A = *bodies[static_cast<std::size_t>(h.a)];
            const float w = std::clamp(h.weight, 0.f, 1.f);
            const auto animTa = load(A.animTurn(h.slotA));
            if (w < 1.f) pb = XMVectorLerp(load(A.animPointOn(h.pointA)), pb, w);
            // Letting go, it holds as firmly as the body's own weight and animation by half way, and not at all at the end.
            const float g = std::clamp(h.grip, 0.f, 1.f);
            const float k = g >= .999f ? pinWeight : (std::min)(pinWeight, 40.f * std::sqrt(g / (1.f - g)));
            const auto miss = pa - pb;
            out[e++] = k * XMVectorGetX(miss);
            out[e++] = k * XMVectorGetY(miss);
            out[e++] = k * XMVectorGetZ(miss);
            if (h.turns && other) {
                const auto fa = XMQuaternionMultiply(load(h.turnA), ta);
                auto fb = XMQuaternionMultiply(load(h.turnB), tb);
                if (w < 1.f) fb = XMQuaternionSlerp(XMQuaternionMultiply(load(h.turnA), animTa), fb, w);
                // Two of each frame's axes, compared: smooth however far apart they are. (A turn's own angle flips side
                // at half a turn, and a solve starting from a body turned nearly that far had nothing to go on.) Near
                // together it weighs as the angle does.
                const float kt = pinTurnWeight * std::sqrt(g) * .7071f;
                for (const auto axis : {XMVectorSet(1, 0, 0, 0), XMVectorSet(0, 1, 0, 0)}) {
                    const auto apart = XMVector3Rotate(axis, fa) - XMVector3Rotate(axis, fb);
                    out[e++] = kt * XMVectorGetX(apart);
                    out[e++] = kt * XMVectorGetY(apart);
                    out[e++] = kt * XMVectorGetZ(apart);
                }
            }
        }
        // Bodies do not pass through each other: their trunks - hips to head - keep their depth apart (or as close as
        // their animations have them, if closer).
        for (std::size_t i = 0; i < count; ++i)
            for (std::size_t j = i + 1; j < count; ++j) {
                const auto& p = places[i];
                const auto& q = places[j];
                const float d = closest(load(p[sPelvis]), load(p[sHead]), load(q[sPelvis]), load(q[sHead]));
                out[e++] = apartWeight * (std::max)(0.f, (std::min)((bodies[i]->trunk + bodies[j]->trunk) * trunkSpacing, animApart[i * count + j]) - d);
            }
        return e;
    };
    // The layout: each body's block, then the holds'.
    std::vector<int> blockAt(count + 1);
    std::vector<float> scratch(4096);
    {
        int at = 0;
        for (std::size_t b = 0; b < count; ++b) {
            shapeBody(b, bodies[b]->numbers_, XMFLOAT3{0, 0, 0}, poses[b], places[b]);
            blockAt[b] = at;
            at += bodyTerms(b, bodies[b]->numbers_, poses[b], places[b], scratch.data());
        }
        blockAt[count] = at;
    }
    const int holdCount = holdTerms(scratch.data());
    const int m = blockAt[count] + holdCount;
    const auto residuals = [&](const std::vector<SimBody::Numbers>& nums, const std::vector<XMFLOAT3>& turn, std::vector<float>& r) {
        r.assign(static_cast<std::size_t>(m), 0.f);
        for (std::size_t b = 0; b < count; ++b) {
            shapeBody(b, nums[b], turn[b], poses[b], places[b]);
            bodyTerms(b, nums[b], poses[b], places[b], r.data() + blockAt[b]);
        }
        holdTerms(r.data() + blockAt[count]);
    };

    // Levenberg-Marquardt from where the bodies are, every step clamped to the joints' ranges. Numbers already at a
    // limit and pushed further by a step are left out of it, so the rest of the body moves instead of the step stalling
    // against the limit.
    std::vector<SimBody::Numbers> nums(count);
    std::vector<XMFLOAT3> turn(count, XMFLOAT3{0, 0, 0});
    for (std::size_t b = 0; b < count; ++b) nums[b] = bodies[b]->numbers_;
    const auto pack = [&](const std::vector<SimBody::Numbers>& from, const std::vector<XMFLOAT3>& t) {
        std::vector<float> x(static_cast<std::size_t>(n));
        for (std::size_t k = 0; k < unknowns.size(); ++k) {
            const auto& u = unknowns[k];
            const auto& b = from[static_cast<std::size_t>(u.body)];
            x[k] = u.slot < 0 ? (u.which < 3 ? b.hips[static_cast<std::size_t>(u.which)] : (&t[static_cast<std::size_t>(u.body)].x)[u.which - 3])
                              : b.joint[static_cast<std::size_t>(u.slot)][static_cast<std::size_t>(u.which)];
        }
        return x;
    };
    std::vector<float> r, trial;
    residuals(nums, turn, r);
    const auto costOf = [](const std::vector<float>& v) {
        double c = 0;
        for (const float e : v) c += double(e) * e;
        return c;
    };
    double cost = costOf(r);
    double lambda = 1e-4;
    const int rounds = std::clamp(static_cast<int>(std::lround(set.rounds)), 1, 30);
    std::vector<double> jacobian, normal(static_cast<std::size_t>(n * n)), gradient(static_cast<std::size_t>(n));
    std::vector<std::vector<int>> rowUses(static_cast<std::size_t>(m));
    std::array<float, 4096> column{};
    for (int round = 0; round < rounds; ++round) {
        ++report.iterations;
        const auto x = pack(nums, turn);
        jacobian.assign(static_cast<std::size_t>(m) * static_cast<std::size_t>(n), 0.);
        constexpr float step = 1e-3f;
        SimPose shaped;
        std::array<Vec3, sFingers> at{};
        for (int k = 0; k < n; ++k) {
            const auto& u = unknowns[static_cast<std::size_t>(k)];
            const auto b = static_cast<std::size_t>(u.body);
            // Only this body changes: its block, and the holds with it in place of its old pose.
            float& number = numberAt(u, nums, turn);
            const float kept = number;
            number += step;
            const auto one = nums[b];
            const auto oneTurn = turn[b];
            number = kept;
            shapeBody(b, one, oneTurn, shaped, at);
            const int count0 = bodyTerms(b, one, shaped, at, column.data());
            for (int e = 0; e < count0; ++e)
                jacobian[static_cast<std::size_t>(blockAt[b] + e) * static_cast<std::size_t>(n) + static_cast<std::size_t>(k)] = (column[static_cast<std::size_t>(e)] - r[static_cast<std::size_t>(blockAt[b] + e)]) / step;
            const auto keepPose = poses[b];
            const auto keepPlaces = places[b];
            poses[b] = shaped;
            places[b] = at;
            holdTerms(column.data());
            poses[b] = keepPose;
            places[b] = keepPlaces;
            for (int e = 0; e < holdCount; ++e)
                jacobian[static_cast<std::size_t>(blockAt[count] + e) * static_cast<std::size_t>(n) + static_cast<std::size_t>(k)] = (column[static_cast<std::size_t>(e)] - r[static_cast<std::size_t>(blockAt[count] + e)]) / step;
        }
        std::fill(normal.begin(), normal.end(), 0.);
        std::fill(gradient.begin(), gradient.end(), 0.);
        for (int e = 0; e < m; ++e) {
            const double* row = &jacobian[static_cast<std::size_t>(e) * static_cast<std::size_t>(n)];
            auto& uses = rowUses[static_cast<std::size_t>(e)];
            uses.clear();
            for (int i = 0; i < n; ++i) if (row[i] != 0.) uses.push_back(i);
            for (const int i : uses) {
                gradient[static_cast<std::size_t>(i)] -= row[i] * r[static_cast<std::size_t>(e)];
                for (const int j : uses) if (j <= i) normal[static_cast<std::size_t>(i * n + j)] += row[i] * row[j];
            }
        }
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < i; ++j) normal[static_cast<std::size_t>(j * n + i)] = normal[static_cast<std::size_t>(i * n + j)];
        // Numbers at a limit the step would push further: out of this step.
        std::vector<bool> held(static_cast<std::size_t>(n), false);
        for (int k = 0; k < n; ++k) {
            const auto& u = unknowns[static_cast<std::size_t>(k)];
            if (!set.limits || u.slot < 0 || gradient[static_cast<std::size_t>(k)] == 0.) continue;
            const float push = gradient[static_cast<std::size_t>(k)] > 0. ? 1e-3f : -1e-3f;
            auto one = nums[static_cast<std::size_t>(u.body)];
            one.joint[static_cast<std::size_t>(u.slot)][static_cast<std::size_t>(u.which)] += push;
            bodies[static_cast<std::size_t>(u.body)]->clamp(one);
            const float got = one.joint[static_cast<std::size_t>(u.slot)][static_cast<std::size_t>(u.which)] - x[static_cast<std::size_t>(k)];
            if (std::abs(got) < std::abs(push) * .5f) held[static_cast<std::size_t>(k)] = true;
        }
        for (int k = 0; k < n; ++k) {
            if (!held[static_cast<std::size_t>(k)]) continue;
            for (int j = 0; j < n; ++j) {
                normal[static_cast<std::size_t>(k * n + j)] = 0.;
                normal[static_cast<std::size_t>(j * n + k)] = 0.;
            }
            normal[static_cast<std::size_t>(k * n + k)] = 1.;
            gradient[static_cast<std::size_t>(k)] = 0.;
        }
        bool improved = false;
        for (int attempt = 0; attempt < 8 && !improved; ++attempt) {
            auto a = normal;
            auto g = gradient;
            for (int i = 0; i < n; ++i) a[static_cast<std::size_t>(i * n + i)] += lambda * (normal[static_cast<std::size_t>(i * n + i)] + 1e-6);
            if (!solveNormal(a, g, n)) {
                lambda *= 10.;
                continue;
            }
            // No number moves further than this in one step: the turns are far from straight lines beyond it.
            const double reach = std::clamp(static_cast<double>(set.stepLimit), .005, 1.);
            double largest = 0.;
            for (int i = 0; i < n; ++i) largest = (std::max)(largest, std::abs(g[static_cast<std::size_t>(i)]));
            if (largest > reach)
                for (auto& value : g) value *= reach / largest;
            auto moved = x;
            for (int i = 0; i < n; ++i) moved[static_cast<std::size_t>(i)] += static_cast<float>(g[static_cast<std::size_t>(i)]);
            auto nm = nums;
            auto nt = turn;
            apply(unknowns, moved, nm, nt);
            float clamped = 0.f;
            for (std::size_t b = 0; b < count; ++b) {
                const auto before = nm[b];
                if (set.limits) bodies[b]->clamp(nm[b]);
                for (std::size_t i = 0; i < before.joint.size(); ++i)
                    for (int c = 0; c < 3; ++c) clamped += std::abs(before.joint[i][static_cast<std::size_t>(c)] - nm[b].joint[i][static_cast<std::size_t>(c)]);
            }
            residuals(nm, nt, trial);
            const double next = costOf(trial);
            static const bool debug = std::getenv("FAPS_SIM_DEBUG") != nullptr;
            if (debug) {
                int heldCount = 0;
                for (const bool h : held) heldCount += h;
                double step = 0.;
                for (int i = 0; i < n; ++i) step = (std::max)(step, std::abs(g[static_cast<std::size_t>(i)]));
                std::printf("      lm round %d attempt %d: cost %.6g -> %.6g, lambda %.1e, largest step %.4f, %d of %d held, clamped %.3f\n", round, attempt, cost, next,
                            lambda, step, heldCount, n, clamped);
            }
            if (next < cost) {
                if (cost - next < 1e-7 * cost) round = rounds;  // nothing more to gain this frame
                nums = nm;
                turn = nt;
                r = trial;
                cost = next;
                report.clamped = clamped;
                lambda = (std::max)(1e-7, lambda * .3);
                improved = true;
            } else lambda *= 10.;
        }
        if (!improved) break;
    }

    // The bodies take what was found, their hips' small turns folded in.
    for (std::size_t b = 0; b < count; ++b) {
        nums[b].hipsTurn = storeQuat(XMQuaternionMultiply(load(nums[b].hipsTurn), turnOf(XMLoadFloat3(&turn[b]))));
        bodies[b]->numbers_ = nums[b];
        bodies[b]->pose(nums[b], bodies[b]->pose_, bodies[b]->places_);
    }
    // The last step: each held body moved as a whole so its holds meet exactly. Bodies holding nothing but held are
    // moved; a body's holds are averaged when it has several.
    std::vector<XMVECTOR> shift(count, XMVectorZero());
    std::vector<int> shares(count, 0);
    for (const auto& h : holds) {
        if (h.a < 0 || h.a >= static_cast<int>(count) || h.weight <= 0.f || h.grip < .999f || h.a == h.b) continue;
        const auto& A = *bodies[static_cast<std::size_t>(h.a)];
        const auto pa = load(A.pointOn(h.pointA));
        auto pb = h.b >= 0 && h.b < static_cast<int>(count) ? load(bodies[static_cast<std::size_t>(h.b)]->pointOn(h.pointB)) : load(h.place);
        if (h.weight < 1.f) pb = XMVectorLerp(load(A.animPointOn(h.pointA)), pb, h.weight);
        report.worstMiss = (std::max)(report.worstMiss, length(pa - pb));
        shift[static_cast<std::size_t>(h.a)] += pb - pa;
        ++shares[static_cast<std::size_t>(h.a)];
        if (h.turns && h.b >= 0 && h.b < static_cast<int>(count)) {
            const auto fa = XMQuaternionMultiply(load(h.turnA), load(A.turn(h.slotA)));
            const auto fb = XMQuaternionMultiply(load(h.turnB), load(bodies[static_cast<std::size_t>(h.b)]->turn(h.slotB)));
            report.worstTurn = (std::max)(report.worstTurn, length(vectorOf(XMQuaternionMultiply(XMQuaternionInverse(fb), fa))));
        }
    }
    for (std::size_t b = 0; b < count; ++b) {
        if (!shares[b] || bodies[b]->leads || !set.exact) continue;
        auto& body = *bodies[b];
        const auto by = shift[b] / static_cast<float>(shares[b]);
        body.numbers_.hips = storeVec(load(body.numbers_.hips) + by);
        body.pose(body.numbers_, body.pose_, body.places_);
    }
    // A body held by one hold alone, a turning one, is then turned as a whole about the held point by what little the
    // solve left between the held part's turn and the hand's: the part keeps its turn in the hand exactly.
    for (std::size_t b = 0; b < count; ++b) {
        if (shares[b] != 1 || bodies[b]->leads || !set.exact) continue;
        int on = 0;
        const SimHold* only = nullptr;
        for (const auto& h : holds)
            if (h.a == static_cast<int>(b) && h.weight > 0.f && h.a != h.b) {
                ++on;
                only = &h;
            }
        if (on != 1 || !only->turns || only->grip < .999f || only->weight < .999f || only->b < 0 || only->b >= static_cast<int>(count)) continue;
        auto& body = *bodies[b];
        const auto& other = *bodies[static_cast<std::size_t>(only->b)];
        const auto fa = XMQuaternionMultiply(load(only->turnA), load(body.turn(only->slotA)));
        const auto fb = XMQuaternionMultiply(load(only->turnB), load(other.turn(only->slotB)));
        const auto by = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionInverse(fa), fb));
        if (2.f * std::acos(std::clamp(std::abs(XMVectorGetW(by)), 0.f, 1.f)) > .3f) continue;
        const auto pivot = load(body.pointOn(only->pointA));
        body.numbers_.hipsTurn = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(load(body.numbers_.hipsTurn), by)));
        body.numbers_.hips = storeVec(pivot + XMVector3Rotate(load(body.numbers_.hips) - pivot, by));
        body.pose(body.numbers_, body.pose_, body.places_);
    }
    // Their motion, for the next frame.
    for (std::size_t b = 0; b < count; ++b) {
        auto& body = *bodies[b];
        for (std::size_t i = 0; i < sFingers; ++i) {
            const auto moved = (load(body.places_[i]) - load(body.before_[i])) / dt;
            body.speed_[i] = storeVec(moved * std::pow(keepSpeed, dt * 60.f));
            body.before_[i] = body.places_[i];
        }
        body.hasSpeed_ = true;
        body.animWas_ = body.animNumbers_;
    }
    return report;
}

}
