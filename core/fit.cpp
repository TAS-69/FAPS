#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "fit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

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
Vec3 storeVec(FXMVECTOR q) {
    XMFLOAT3 v;
    XMStoreFloat3(&v, q);
    return {v.x, v.y, v.z};
}
float length(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
float smooth(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
// The turn that takes one direction to another.
XMVECTOR arc(FXMVECTOR from, FXMVECTOR to) {
    const auto a = XMVector3Normalize(from), b = XMVector3Normalize(to);
    const float d = XMVectorGetX(XMVector3Dot(a, b));
    if (d < -.9999f) {
        auto axis = XMVector3Cross(a, XMVectorSet(0, 1, 0, 0));
        if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-6f) axis = XMVector3Cross(a, XMVectorSet(1, 0, 0, 0));
        return XMQuaternionRotationAxis(axis, XM_PI);
    }
    return XMQuaternionNormalize(XMVectorSetW(XMVector3Cross(a, b), 1.f + d));
}

// Body parts, for contacts and clearance.
enum { pHips, pChest, pHead, pLUpperArm, pLForearm, pRUpperArm, pRForearm, pLThigh, pLCalf, pRThigh, pRCalf, pLHand, pRHand, pCount };

struct Spacing { float hip, shoulder, leg; };

struct Radii { float x, y, z; };
Radii radii(int part, const Spacing& s, const Girth& g) {
    const float leg = s.leg;
    switch (part) {
    case pHips: return {(s.hip * .5f + .075f * leg) * g.hips, .11f * leg * g.waist, .125f * leg * g.hips};
    case pChest: return {(s.shoulder * .36f + .02f * leg) * (g.chest * .5f + .5f), .12f * leg, .13f * leg * g.chest};
    case pHead: return {.105f * leg, .115f * leg, .12f * leg};
    case pLUpperArm: case pRUpperArm: return {.052f * leg * g.arms, .052f * leg * g.arms, .052f * leg * g.arms};
    case pLForearm: case pRForearm: return {.04f * leg * g.arms, .04f * leg * g.arms, .04f * leg * g.arms};
    case pLThigh: case pRThigh: return {.092f * leg * g.thighs, .092f * leg * g.thighs, .092f * leg * g.thighs};
    case pLCalf: case pRCalf: return {.06f * leg * g.calves, .06f * leg * g.calves, .06f * leg * g.calves};
    default: return {.032f * leg, .032f * leg, .032f * leg};
    }
}

// A part between two joints: where it starts and ends, and the joint whose turn it takes.
struct PartShape { int from, to, turn; };
PartShape shapeOf(int part) {
    switch (part) {
    case pHips: return {sPelvis, sSpine1, sPelvis};
    case pChest: return {sSpine1, sNeck, sSpine2};
    case pHead: return {sHead, -1, sHead};
    case pLUpperArm: return {sLUpperArm, sLForearm, sLUpperArm};
    case pLForearm: return {sLForearm, sLHand, sLForearm};
    case pRUpperArm: return {sRUpperArm, sRForearm, sRUpperArm};
    case pRForearm: return {sRForearm, sRHand, sRForearm};
    case pLThigh: return {sLThigh, sLCalf, sLThigh};
    case pLCalf: return {sLCalf, sLFoot, sLCalf};
    case pRThigh: return {sRThigh, sRCalf, sRThigh};
    case pRCalf: return {sRCalf, sRFoot, sRCalf};
    case pLHand: return {sLHand, -1, sLHand};
    default: return {sRHand, -1, sRHand};
    }
}
constexpr float palmReach = .1f;  // of the leg, from the wrist to the middle of the palm

// What can hold a body up. Offsets are in reference axes, as parts of the leg.
struct Support {
    int slot;
    float x, z;       // offset, legs
    float radius;     // legs
    int sole;         // 0 none, 1 heel, 2 toe: drops to the floor by the rest height
};
constexpr Support supports[] = {
    {sLFoot, 0, .05f, 0, 1}, {sRFoot, 0, .05f, 0, 1}, {sLToe, 0, -.03f, 0, 2}, {sRToe, 0, -.03f, 0, 2},
    {sLHand, palmReach, 0, .03f, 0}, {sRHand, -palmReach, 0, .03f, 0},
    {sLCalf, 0, 0, .065f, 0}, {sRCalf, 0, 0, .065f, 0}, {sLForearm, 0, 0, .05f, 0}, {sRForearm, 0, 0, .05f, 0},
    {sPelvis, 0, .02f, .14f, 0}, {sSpine2, 0, .03f, .13f, 0}, {sHead, 0, 0, .12f, 0},
};
}

std::shared_ptr<const Binding> bindRig(std::shared_ptr<const Rig> rig, std::string& error) {
    auto binding = std::make_shared<Binding>();
    binding->rig = rig;
    binding->bone.fill(-1);
    binding->at.fill(-1);
    const auto& bones = rig->bones;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        // Only the biped itself: the rig's helper bones carry similar names.
        if (bones[i].name.rfind("Bip01", 0) != 0) continue;
        const int slot = slotOf(bones[i].name);
        if (slot >= 0 && binding->bone[slot] < 0) binding->bone[slot] = static_cast<int>(i);
    }
    for (const int needed : {sPelvis, sLThigh, sLCalf, sLFoot, sRThigh, sRCalf, sRFoot, sLUpperArm, sLForearm, sLHand,
                             sRUpperArm, sRForearm, sRHand, sSpine, sNeck, sHead})
        if (binding->bone[needed] < 0) {
            error = std::string("This skeleton has no ") + slotName(needed) + ".";
            return {};
        }
    std::vector<bool> wanted(bones.size());
    for (const int bone : binding->bone)
        for (int i = bone; i >= 0 && !wanted[i]; i = bones[i].parent) wanted[i] = true;
    binding->root = binding->bone[sPelvis];
    while (bones[binding->root].parent >= 0) binding->root = bones[binding->root].parent;
    std::vector<int> coreOf(bones.size(), -1);
    std::vector<XMVECTOR> turn;
    std::vector<XMMATRIX> world;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        if (!wanted[i]) continue;
        coreOf[i] = static_cast<int>(binding->core.size());
        binding->core.push_back(static_cast<int>(i));
        const int parent = bones[i].parent < 0 ? -1 : coreOf[bones[i].parent];
        binding->parent.push_back(parent);
        const auto found = std::find(binding->bone.begin(), binding->bone.end(), static_cast<int>(i));
        const int slot = found == binding->bone.end() ? -1 : static_cast<int>(found - binding->bone.begin());
        binding->slot.push_back(slot);
        if (slot >= 0) binding->at[slot] = coreOf[i];
        const auto local = load(bones[i].bind);
        turn.push_back(parent < 0 ? local : XMQuaternionMultiply(local, turn[parent]));
        const auto matrix = XMMatrixRotationQuaternion(local) * XMMatrixTranslationFromVector(XMVectorSetW(load(bones[i].rest), 1.f));
        world.push_back(parent < 0 ? matrix : matrix * world[parent]);
        if (slot >= 0) {
            binding->rest[slot] = storeVec(world.back().r[3]);
            binding->has[slot] = true;
        }
    }
    auto align = referenceStance(binding->has, binding->rest);
    binding->reference.resize(binding->core.size());
    for (std::size_t c = 0; c < binding->core.size(); ++c) {
        const int slot = binding->slot[c];
        binding->reference[c] = storeQuat(slot >= 0 ? XMQuaternionMultiply(turn[c], load(align[slot])) : turn[c]);
    }
    return binding;
}

bool standsAsPerson(const Binding& binding) {
    const auto upright = [&](int top, int bottom) {
        const auto along = load(binding.rest[top]) - load(binding.rest[bottom]);
        const float far = XMVectorGetX(XMVector3Length(XMVectorSetW(along, 0.f)));
        return far > 1e-3f && XMVectorGetY(along) > .9f * far;
    };
    return upright(sNeck, sPelvis) && upright(sLThigh, sLFoot) && upright(sRThigh, sRFoot) &&
           std::count(binding.has.begin() + sFingers, binding.has.end(), true) >= 18;
}

Fit::Fit(std::shared_ptr<const Binding> binding) : binding_(std::move(binding)) {
    const auto n = binding_->core.size();
    scale3_.assign(n, {1, 1, 1});
    offset_.resize(n);
    rest_.resize(n);
    q_.resize(n);
    m_.resize(n);
    for (std::size_t c = 0; c < n; ++c) {
        const auto& bone = binding_->rig->bones[binding_->core[c]];
        offset_[c] = {bone.rest[0], bone.rest[1], bone.rest[2]};
        rest_[c] = {bone.bind[0], bone.bind[1], bone.bind[2], bone.bind[3]};
        q_[c] = {0, 0, 0, 1};
    }
}

bool XM_CALLCONV splitJoint(FXMMATRIX matrix, XMVECTOR& scale, XMVECTOR& turn, XMVECTOR& place) {
    const auto x = XMVectorSetW(matrix.r[0], 0.f), y = XMVectorSetW(matrix.r[1], 0.f), z = XMVectorSetW(matrix.r[2], 0.f);
    const float sx = XMVectorGetX(XMVector3Length(x)), sy = XMVectorGetX(XMVector3Length(y)), sz = XMVectorGetX(XMVector3Length(z));
    for (const float s : {sx, sy, sz}) if (!(s > 1e-3f && s < 1e3f)) return false;
    const auto right = x / sx;
    auto up = y / sy;
    up -= right * XMVector3Dot(right, up);
    if (!(XMVectorGetX(XMVector3Length(up)) > .05f)) return false;
    up = XMVector3Normalize(up);
    const auto out = XMVector3Cross(right, up);
    // A mirrored joint has no turn of its own.
    if (!(XMVectorGetX(XMVector3Dot(out, z)) > 0.f)) return false;
    scale = XMVectorSet(sx, sy, sz, 0.f);
    turn = XMQuaternionNormalize(XMQuaternionRotationMatrix(XMMATRIX(right, up, out, XMVectorSet(0, 0, 0, 1))));
    place = XMVectorSetW(matrix.r[3], 0.f);
    return !XMVector4IsNaN(turn) && !XMVector3IsNaN(place);
}

namespace {
XMMATRIX loadMatrix(const Matrix& m) { return XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(m.data())); }
Matrix storeMatrix(FXMMATRIX m) {
    Matrix out;
    XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(out.data()), m);
    return out;
}
bool saneMatrix(const Matrix& m) { return std::all_of(m.begin(), m.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e5f; }); }

// Each joint in the model: its own scale, its turn and its place, from local matrices composed plainly.
struct Split {
    std::vector<XMMATRIX> model;
    std::vector<XMVECTOR> scale, turn, place;
    std::vector<bool> ok;
};
Split splitBody(const std::vector<int>& parents, const std::vector<Matrix>& locals) {
    Split s;
    const auto n = locals.size();
    s.model.resize(n);
    s.scale.resize(n);
    s.turn.resize(n);
    s.place.resize(n);
    s.ok.assign(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        const int parent = i < parents.size() ? parents[i] : -1;
        s.model[i] = parent >= 0 && static_cast<std::size_t>(parent) < i ? loadMatrix(locals[i]) * s.model[parent] : loadMatrix(locals[i]);
        s.ok[i] = saneMatrix(locals[i]) && splitJoint(s.model[i], s.scale[i], s.turn[i], s.place[i]);
    }
    return s;
}
}  // namespace

std::vector<Matrix> rigidLocals(const std::vector<int>& parents, const std::vector<Matrix>& locals) {
    const auto s = splitBody(parents, locals);
    auto out = locals;
    for (std::size_t i = 0; i < locals.size(); ++i) {
        const int parent = i < parents.size() ? parents[i] : -1;
        if (!s.ok[i]) continue;
        if (parent < 0 || static_cast<std::size_t>(parent) >= i) {
            auto m = XMMatrixRotationQuaternion(s.turn[i]);
            m.r[3] = XMVectorSetW(s.place[i], 1.f);
            out[i] = storeMatrix(m);
            continue;
        }
        if (!s.ok[parent]) continue;
        const auto back = XMQuaternionInverse(s.turn[parent]);
        auto m = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMQuaternionMultiply(s.turn[i], back)));
        m.r[3] = XMVectorSetW(XMVector3Rotate(s.place[i] - s.place[parent], back), 1.f);
        out[i] = storeMatrix(m);
    }
    return out;
}

bool poseRigidly(const std::vector<int>& parents, std::vector<Matrix>& locals, const std::vector<RigidJoint>& joints, float weight,
                 std::vector<bool>& changed) {
    const auto n = locals.size();
    changed.assign(n, false);
    const float w = std::clamp(weight, 0.f, 1.f);
    if (w <= 0.f || !n) return false;
    const auto s = splitBody(parents, locals);
    const auto parentOf = [&](std::size_t i) {
        const int parent = i < parents.size() ? parents[i] : -1;
        return parent >= 0 && static_cast<std::size_t>(parent) < i ? parent : -1;
    };
    // Each joint against its parent, turn and place without scale.
    std::vector<XMVECTOR> turn(n), place(n);
    std::vector<bool> posed(n, false);
    std::vector<float> grow(n, 1.f);
    for (std::size_t i = 0; i < n; ++i) {
        const int parent = parentOf(i);
        if (parent < 0 || !s.ok[i] || !s.ok[parent]) continue;
        const auto back = XMQuaternionInverse(s.turn[parent]);
        turn[i] = XMQuaternionNormalize(XMQuaternionMultiply(s.turn[i], back));
        place[i] = XMVector3Rotate(s.place[i] - s.place[parent], back);
    }
    for (const auto& j : joints) {
        if (j.joint < 0 || static_cast<std::size_t>(j.joint) >= n) continue;
        const auto i = static_cast<std::size_t>(j.joint);
        const int parent = parentOf(i);
        if (parent < 0 || !s.ok[i] || !s.ok[parent]) continue;
        const auto goal = XMQuaternionNormalize(XMVectorSet(j.turn[0], j.turn[1], j.turn[2], j.turn[3]));
        if (XMVector4IsNaN(goal)) continue;
        turn[i] = XMQuaternionSlerp(turn[i], goal, w);
        if (j.placed) place[i] = XMVectorLerp(place[i], XMVectorSet(j.place[0], j.place[1], j.place[2], 0.f), w);
        if (std::isfinite(j.size)) grow[i] = 1.f + (std::clamp(j.size, .1f, 5.f) - 1.f) * w;
        posed[i] = true;
    }
    // Down the body: a posed joint, and everything below one, is placed again from its parent's turn alone and keeps its
    // own scale; a joint that does not split rides its parent as its local matrix says.
    std::vector<XMMATRIX> model = s.model;
    std::vector<XMVECTOR> worldTurn = s.turn, worldPlace = s.place;
    std::vector<bool> moved(n, false);
    bool any = false;
    for (std::size_t i = 0; i < n; ++i) {
        const int parent = parentOf(i);
        moved[i] = posed[i] || (parent >= 0 && moved[parent]);
        if (!moved[i]) continue;
        if (s.ok[i] && s.ok[parent]) {
            worldTurn[i] = XMQuaternionNormalize(XMQuaternionMultiply(turn[i], worldTurn[parent]));
            worldPlace[i] = worldPlace[parent] + XMVector3Rotate(place[i], worldTurn[parent]);
            auto m = XMMatrixScalingFromVector(XMVectorScale(s.scale[i], grow[i])) * XMMatrixRotationQuaternion(worldTurn[i]);
            m.r[3] = XMVectorSetW(worldPlace[i], 1.f);
            model[i] = m;
        } else {
            model[i] = loadMatrix(locals[i]) * model[parent];
            XMVECTOR scale, at, where;
            if (s.ok[i] && splitJoint(model[i], scale, at, where)) {
                worldTurn[i] = at;
                worldPlace[i] = where;
            }
        }
        XMVECTOR determinant;
        const auto inverse = XMMatrixInverse(&determinant, model[parent]);
        if (!(std::abs(XMVectorGetX(determinant)) > 1e-12f)) continue;
        const auto local = storeMatrix(model[i] * inverse);
        if (!saneMatrix(local)) continue;
        locals[i] = local;
        changed[i] = true;
        any = true;
    }
    return any;
}

bool Fit::measure(const std::vector<Matrix>& locals) {
    const auto n = binding_->core.size();
    if (locals.size() != binding_->rig->bones.size()) {
        problem_ = "it has another number of bones";
        return false;
    }
    std::vector<XMFLOAT3> scales(n), offsets(n);
    std::vector<XMFLOAT4> turns(n);
    for (std::size_t c = 0; c < n; ++c) {
        const auto& values = locals[binding_->core[c]];
        const auto& bone = binding_->rig->bones[binding_->core[c]];
        XMFLOAT4X4 matrix(values.data());
        XMVECTOR scale, turn, place;
        const bool finite = std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e4f; });
        if (!finite || !splitJoint(XMLoadFloat4x4(&matrix), scale, turn, place)) {
            // A joint something squashed away keeps the length it was made with.
            scale = XMVectorReplicate(1.f);
            turn = load(bone.bind);
            place = load(bone.rest);
        }
        scale = XMVectorClamp(scale, XMVectorReplicate(.05f), XMVectorReplicate(20.f));
        XMStoreFloat3(&scales[c], scale);
        XMStoreFloat4(&turns[c], turn);
        XMStoreFloat3(&offsets[c], place);
    }
    // The build alone: bone lengths in the rest stance.
    const auto oldScale = scale3_;
    const auto oldOffset = offset_;
    scale3_ = scales;
    offset_ = offsets;
    const auto& bones = binding_->rig->bones;
    for (std::size_t c = 0; c < n; ++c) {
        const auto local = load(bones[binding_->core[c]].bind);
        const int parent = binding_->parent[c];
        XMStoreFloat4(&q_[c], parent < 0 ? local : XMQuaternionMultiply(local, XMLoadFloat4(&q_[parent])));
    }
    rootPlace_ = {0, 1, 0};
    forward();
    const auto span = [&](int a, int b) { return length(at(a) - at(b)); };
    const float leg = .5f * (span(sLThigh, sLCalf) + span(sLCalf, sLFoot) + span(sRThigh, sRCalf) + span(sRCalf, sRFoot));
    const float arm = span(sLUpperArm, sLForearm) + span(sLForearm, sLHand);
    // The tallest of the game's people is drawn at some forty times a man's size. Past four metres both legs have to say the
    // same, for a leg misread is as long as it likes.
    const float left = span(sLThigh, sLCalf) + span(sLCalf, sLFoot);
    const bool even = std::abs(left - leg) < .1f * leg;
    if (!(leg > .2f && leg < 60.f) || !(arm > .1f && arm < 60.f) || (leg > 4.f && !even)) {
        scale3_ = oldScale;
        offset_ = oldOffset;
        problem_ = "its legs measure " + std::to_string(leg) + " m and its arm " + std::to_string(arm) + " m";
        return false;
    }
    const auto restSpan = [&](int a, int b) { return length(load(binding_->rest[a]) - load(binding_->rest[b])); };
    const float restLeg = restSpan(sLThigh, sLCalf) + restSpan(sLCalf, sLFoot);
    const float size = leg / (std::max)(.2f, restLeg);
    leg_ = leg;
    // The game's child body (2.07.03) has bone lengths of its own, in proportions no grown body of the game's has: thigh,
    // shin, upper arm and forearm to within 1.5 % of one size (a woman's thigh and shin alone differ by 2.3 % from it, so
    // shorter legs never make her one), and the neck with them. The neck has more room: a child's own animations move the
    // head by some 3 mm (up to 2.9 % of it), and a woman's with legs that short would be 4.6 % below.
    const float limbs[]{.5f * (span(sLThigh, sLCalf) + span(sRThigh, sRCalf)) / .3982f, .5f * (span(sLCalf, sLFoot) + span(sRCalf, sRFoot)) / .4285f,
                        .5f * (span(sLUpperArm, sLForearm) + span(sRUpperArm, sRForearm)) / .3279f,
                        .5f * (span(sLForearm, sLHand) + span(sRForearm, sRHand)) / .2656f};
    const auto [least, most] = std::minmax_element(std::begin(limbs), std::end(limbs));
    const float neck = span(sNeck, sHead) / .1344f / (.25f * (limbs[0] + limbs[1] + limbs[2] + limbs[3]));
    childsLimbs_ = *most <= *least * 1.015f;
    childs_ = childsLimbs_ && neck > .98f && neck < 1.045f;
    for (int side = 0; side < 2; ++side) {
        const int limb = side ? sRThigh : sLThigh;
        const float ankle = binding_->rest[limb + 2][1], toe = binding_->rest[limb + 3][1];
        ankle_[side] = ankle > .02f && ankle < .3f ? ankle * size : .1f * leg;
        // A toe that rests on the floor is still one that was read: the woman's skeleton has it a tenth of a millimetre
        // under. Taken for unread, it was given a sole 2 cm below it, and every standing leg bent at the knee to lift
        // that sole out of the floor.
        toe_[side] = binding_->has[limb + 3] && toe > -.005f && toe < .15f ? toe * size : .025f * leg;
    }
    pelvisRest_ = ankle_[0] + leg + (XMVectorGetY(at(sPelvis)) - XMVectorGetY(at(sLThigh)));
    rest_ = turns;
    measured_ = true;
    return true;
}

bool Fit::takePose(const std::vector<Matrix>& locals) {
    if (!measured_) return false;
    const auto n = binding_->core.size();
    if (locals.size() != binding_->rig->bones.size() || q_.size() != n || rest_.size() != n) return false;
    for (std::size_t c = 0; c < n; ++c) {
        const auto& values = locals[binding_->core[c]];
        XMFLOAT4X4 matrix(values.data());
        XMVECTOR scale, turn, place;
        const bool finite = std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e4f; });
        // A joint the game has squashed away keeps the turn it was measured with.
        if (!finite || !splitJoint(XMLoadFloat4x4(&matrix), scale, turn, place)) {
            turn = XMLoadFloat4(&rest_[c]);
            place = XMLoadFloat3(&offset_[c]);
        }
        const int parent = binding_->parent[c];
        XMStoreFloat4(&q_[c], XMQuaternionNormalize(parent < 0 ? turn : XMQuaternionMultiply(turn, XMLoadFloat4(&q_[parent]))));
        if (parent < 0) XMStoreFloat3(&rootPlace_, place);
    }
    forward();
    return true;
}

XMVECTOR Fit::at(int slot) const {
    const int c = binding_->at[slot];
    if (c >= 0) return XMVectorSetW(XMLoadFloat4x4(&m_[c]).r[3], 0.f);
    // A joint this skeleton lacks sits with its parent joint.
    return slot >= sLToe && slot <= sRToe ? at(slot - 1) : slot == sSpine1 || slot == sSpine2 ? at(slot - 1) : at(sPelvis);
}

XMVECTOR Fit::turnOf(int slot) const {
    const int c = binding_->at[slot];
    if (c < 0) return slot == sSpine1 || slot == sSpine2 || slot == sLToe || slot == sRToe ? turnOf(slot - 1) : XMQuaternionIdentity();
    return XMQuaternionMultiply(XMQuaternionInverse(load(binding_->reference[c])), XMLoadFloat4(&q_[c]));
}

void Fit::forward() {
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int parent = binding_->parent[c];
        const auto turn = XMLoadFloat4(&q_[c]);
        const auto local = parent < 0 ? turn : XMQuaternionMultiply(turn, XMQuaternionInverse(XMLoadFloat4(&q_[parent])));
        auto matrix = XMMatrixScalingFromVector(XMLoadFloat3(&scale3_[c])) * XMMatrixRotationQuaternion(local);
        matrix.r[3] = XMVectorSetW(parent < 0 ? XMLoadFloat3(&rootPlace_) : XMLoadFloat3(&offset_[c]), 1.f);
        if (parent >= 0) matrix = matrix * XMLoadFloat4x4(&m_[parent]);
        XMStoreFloat4x4(&m_[c], matrix);
    }
}

void Fit::turnBranch(int core, FXMVECTOR turn) {
    std::vector<bool> below(q_.size());
    for (std::size_t c = static_cast<std::size_t>(core); c < q_.size(); ++c) {
        below[c] = static_cast<int>(c) == core || (binding_->parent[c] >= 0 && below[binding_->parent[c]]);
        if (below[c]) XMStoreFloat4(&q_[c], XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&q_[c]), turn)));
    }
    forward();
}

void Fit::shift(FXMVECTOR offset) {
    XMStoreFloat3(&rootPlace_, XMLoadFloat3(&rootPlace_) + offset);
    forward();
}

void Fit::limb(int first, FXMVECTOR goal, float weight, FXMVECTOR bendHint) {
    const int middle = first + 1, last = first + 2;
    const auto start = at(first), bend = at(middle), end = at(last);
    const auto target = XMVectorLerp(end, goal, std::clamp(weight, 0.f, 1.f));
    const float upper = length(bend - start), lower = length(end - bend);
    if (upper < 1e-4f || lower < 1e-4f || length(target - end) < 1e-5f) return;
    auto reach = target - start;
    float distance = length(reach);
    if (distance < 1e-4f) return;
    // Never quite straight, so the knee or elbow keeps its side.
    const float limit = (std::max)((upper + lower) * .9995f, length(end - start));
    const float shortest = std::abs(upper - lower) * 1.001f + 1e-4f;
    const float clamped = std::clamp(distance, shortest, limit);
    const auto axis = reach / distance;
    const auto keep = XMLoadFloat4(&q_[binding_->at[last]]);
    auto out = (bend - start) - axis * XMVector3Dot(bend - start, axis);
    // A straight limb has no bend of its own; knees go ahead of the thigh and elbows behind the arm.
    if (length(out) < .02f * upper) out = out + (bendHint - axis * XMVector3Dot(bendHint, axis)) * (.02f * upper);
    if (length(out) < 1e-6f) return;
    out = XMVector3Normalize(out);
    const float along = (upper * upper - lower * lower + clamped * clamped) / (2.f * clamped);
    const float rise = std::sqrt((std::max)(0.f, upper * upper - along * along));
    const auto newBend = start + axis * along + out * rise;
    turnSlot(first, arc(bend - start, newBend - start));
    turnSlot(middle, arc(at(last) - at(middle), start + axis * clamped - at(middle)));
    // The hand or foot keeps the turn it was authored with.
    turnSlot(last, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[last]])), keep));
}

std::optional<Fit::Part> Fit::part(int index) const {
    const auto shape = shapeOf(index);
    if (binding_->at[shape.from] < 0) return {};
    const Spacing spacing{length(at(sLThigh) - at(sRThigh)), length(at(sLUpperArm) - at(sRUpperArm)), leg_};
    const auto r = radii(index, spacing, girth_);
    Part result{at(shape.from), XMVectorZero(), turnOf(shape.turn), r.x, r.z, r.y};
    if (shape.to >= 0) result.b = at(shape.to);
    else if (index == pHead) {
        const auto up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), result.turn);
        result.a += up * (.05f * leg_);
        result.b = result.a + up * (.1f * leg_);
    } else result.b = result.a + XMVector3Rotate(XMVectorSet(index == pLHand ? 1.f : -1.f, 0, 0, 0), result.turn) * (.17f * leg_);
    return result;
}

std::optional<Fit::Part> Fit::sourcePart(int index, const MotionSample& sample, float leg) const {
    const auto shape = shapeOf(index);
    const auto place = [&](int slot) { return load(sample.place[slot]); };
    const Spacing spacing{length(place(sLThigh) - place(sRThigh)), length(place(sLUpperArm) - place(sRUpperArm)), leg};
    const auto r = radii(index, spacing, Girth{});
    Part result{place(shape.from), XMVectorZero(), load(sample.turn[shape.turn]), r.x, r.z, r.y};
    if (shape.to >= 0) result.b = place(shape.to);
    else if (index == pHead) {
        const auto up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), result.turn);
        result.a += up * (.05f * leg);
        result.b = result.a + up * (.1f * leg);
    } else result.b = result.a + XMVector3Rotate(XMVectorSet(index == pLHand ? 1.f : -1.f, 0, 0, 0), result.turn) * (.17f * leg);
    return result;
}

float Fit::surface(const Part& part, FXMVECTOR direction) const {
    const auto local = XMVector3InverseRotate(direction, part.turn);
    const float x = XMVectorGetX(local) / part.rx, y = XMVectorGetY(local) / part.ry, z = XMVectorGetZ(local) / part.rz;
    return 1.f / std::sqrt((std::max)(1e-8f, x * x + y * y + z * z));
}

float Fit::gap(const Part& part, FXMVECTOR point, float* along, XMVECTOR* out) const {
    const auto axis = part.b - part.a;
    const float span = XMVectorGetX(XMVector3LengthSq(axis));
    const float u = span > 1e-8f ? std::clamp(XMVectorGetX(XMVector3Dot(point - part.a, axis)) / span, 0.f, 1.f) : 0.f;
    const auto away = point - (part.a + axis * u);
    const float distance = length(away);
    // A point on the axis itself leaves ahead, where bodies are touched.
    const auto direction = distance > 1e-5f ? away / distance : XMVector3Rotate(XMVectorSet(0, 0, -1, 0), part.turn);
    if (along) *along = u;
    if (out) *out = direction;
    return distance - surface(part, direction);
}

Vec3 Fit::sourcePalm(const MotionSample& sample, float leg, int side) {
    const int hand = side ? sRHand : sLHand;
    return storeVec(load(sample.place[hand]) +
        XMVector3Rotate(XMVectorSet(side ? -1.f : 1.f, 0, 0, 0), load(sample.turn[hand])) * (palmReach * leg));
}

Vec3 Fit::palm(int side) const {
    const int hand = side ? sRHand : sLHand;
    return storeVec(at(hand) + XMVector3Rotate(XMVectorSet(side ? -1.f : 1.f, 0, 0, 0), turnOf(hand)) * (palmReach * leg_));
}

std::optional<Fit::Touch> Fit::sourceTouch(const MotionSample& sample, float leg, const Vec3& point) const {
    Touch best;
    best.gap = std::numeric_limits<float>::infinity();
    for (int index = 0; index < pCount; ++index) {
        const auto shape = sourcePart(index, sample, leg);
        if (!shape) continue;
        float along = 0.f;
        XMVECTOR out;
        const float g = gap(*shape, load(point), &along, &out);
        if (g >= best.gap) continue;
        best = {index, along, storeVec(XMVector3InverseRotate(out, shape->turn)), g};
    }
    if (best.part < 0) return {};
    return best;
}

Vec3 Fit::touchPoint(const Touch& touch, float metres) const {
    const auto shape = part(touch.part);
    if (!shape) return palm(0);
    const auto out = XMVector3Rotate(load(touch.offset), shape->turn);
    return storeVec(shape->a + (shape->b - shape->a) * touch.along + out * (surface(*shape, out) + metres));
}

void Fit::reach(int side, const Vec3& goal, float weight) {
    const int hand = side ? sRHand : sLHand, arm = hand - 2;
    const auto behind = XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2));
    limb(arm, at(hand) + (load(goal) - load(palm(side))), weight, behind);
}

// ---- Spots -----------------------------------------------------------------------------------

namespace {
// Where each spot sits: on a part, part way along it, pushed out by parts of its radii (left, up, back in the part's
// reference axes), with its own size as a part of the leg.
struct SpotShape { int part; float along, x, y, z, size; };
constexpr SpotShape spotShapes[]{
    {pHead, .45f, 0, 0, 0, .105f},        {pChest, 1.f, 0, -.2f, 0, .055f},     {pChest, .5f, 0, 0, -.35f, .13f},
    {pChest, .5f, .45f, 0, -.75f, .068f}, {pChest, .5f, -.45f, 0, -.75f, .068f}, {pHips, 1.f, 0, 0, -.55f, .1f},
    {pHips, .25f, 0, 0, 0, .14f},         {pChest, .45f, 0, 0, .7f, .1f},       {pHips, .1f, .4f, -.2f, .7f, .08f},
    {pHips, .1f, -.4f, -.2f, .7f, .08f},
    {pLUpperArm, .05f, 0, .35f, 0, .06f}, {pRUpperArm, .05f, 0, .35f, 0, .06f}, {pLUpperArm, .5f, 0, 0, 0, .052f},
    {pRUpperArm, .5f, 0, 0, 0, .052f},    {pLUpperArm, 1.f, 0, 0, 0, .045f},    {pRUpperArm, 1.f, 0, 0, 0, .045f},
    {pLForearm, .5f, 0, 0, 0, .04f},      {pRForearm, .5f, 0, 0, 0, .04f},      {pLForearm, 1.f, 0, 0, 0, .032f},
    {pRForearm, 1.f, 0, 0, 0, .032f},     {-1, 0, 0, 0, 0, .022f},              {-1, 0, 0, 0, 0, .022f},
    {pLThigh, .45f, 0, 0, 0, .092f},      {pRThigh, .45f, 0, 0, 0, .092f},      {pLThigh, 1.f, 0, 0, 0, .055f},
    {pRThigh, 1.f, 0, 0, 0, .055f},       {pLCalf, .45f, 0, 0, 0, .06f},        {pRCalf, .45f, 0, 0, 0, .06f},
    {pLCalf, 1.f, 0, 0, 0, .04f},         {pRCalf, 1.f, 0, 0, 0, .04f},         {-2, 0, 0, 0, 0, .045f},
    {-2, 0, 0, 0, 0, .045f},
};
static_assert(std::size(spotShapes) == spCount);
bool leftSide(int spot) { return spotInfo(spot).id[0] == 'l' && spotInfo(spot).id[1] == '_'; }

// The girth a spot follows.
float girthOf(int spot, const Girth& g) {
    switch (spot) {
    case spChest: case spLBreast: case spRBreast: case spBack: return g.chest;
    case spBelly: return g.waist;
    case spHips: case spLButtock: case spRButtock: return g.hips;
    case spLThigh: case spRThigh: return g.thighs;
    case spLUpperArm: case spRUpperArm: case spLForearm: case spRForearm: case spLElbow: case spRElbow: case spLWrist: case spRWrist: return g.arms;
    case spLKnee: case spRKnee: return (g.thighs + g.calves) * .5f;
    case spLCalf: case spRCalf: case spLAnkle: case spRAnkle: return g.calves;
    default: return 1.f;
    }
}

}  // namespace

Girth combined(const Girth& a, const Girth& b) {
    return {a.chest * b.chest, a.waist * b.waist, a.hips * b.hips, a.thighs * b.thighs, a.arms * b.arms, a.calves * b.calves};
}

Girth measureGirth(const Rig& rig, const std::vector<Matrix>& locals) {
    // Which region each bone fills, by its name in the game's rigs.
    enum Region { chest, waist, hips, thighs, arms, calves, none };
    const auto regionOf = [](const std::string& name) {
        if (name.rfind("Bip01", 0) != 0) return none;
        const auto has = [&](const char* part) { return name.find(part) != std::string::npos; };
        if (has("Finger") || has("Hand") || has("Toe") || has("Foot") || has("Ankle") || has("Neck") || has("Head") || has("Weapon") || has("Cloak")) return none;
        if (has("Thigh")) return thighs;
        if (has("Calf")) return calves;
        if (has("UpperArm") || has("Forearm")) return arms;
        if (has("Spine2") || has("Chest_Muscle") || has("Clavicle_Body")) return chest;
        if (has("Spine")) return waist;
        if (has("Pelvis") || has(" Hip")) return hips;
        return none;
    };
    std::vector<std::vector<float>> across(6);
    const auto count = (std::min)(rig.bones.size(), locals.size());
    // Each bone's longest child offset and the axis it runs along, in one pass.
    std::vector<float> longestOf(count, 0.f);
    std::vector<int> alongOf(count, -1);
    for (std::size_t c = 0; c < count; ++c) {
        const int parent = rig.bones[c].parent;
        if (parent < 0 || static_cast<std::size_t>(parent) >= count) continue;
        const auto& m = locals[c];
        const float offset[3]{std::abs(m[12]), std::abs(m[13]), std::abs(m[14])};
        for (int k = 0; k < 3; ++k)
            if (offset[k] > longestOf[static_cast<std::size_t>(parent)]) {
                longestOf[static_cast<std::size_t>(parent)] = offset[k];
                alongOf[static_cast<std::size_t>(parent)] = k;
            }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto region = regionOf(rig.bones[i].name);
        if (region == none) continue;
        XMVECTOR scale, turn, place;
        if (!splitJoint(XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(locals[i].data())), scale, turn, place)) continue;
        // Its length runs toward its child, where it has one: the scale across is the other two; a helper bone with
        // no child is taken whole.
        const int along = alongOf[i];
        const float longest = longestOf[i];
        const float s[3]{XMVectorGetX(scale), XMVectorGetY(scale), XMVectorGetZ(scale)};
        float value = 0.f;
        if (along >= 0 && longest > 1e-4f) value = (s[(along + 1) % 3] + s[(along + 2) % 3]) * .5f;
        else value = (s[0] + s[1] + s[2]) / 3.f;
        if (std::isfinite(value) && value > .3f && value < 4.f) across[region].push_back(value);
    }
    const auto middle = [&](Region r) {
        auto& v = across[r];
        if (v.empty()) return 1.f;
        std::sort(v.begin(), v.end());
        return std::clamp(v[v.size() / 2], .5f, 2.f);
    };
    return {middle(chest), middle(waist), middle(hips), middle(thighs), middle(arms), middle(calves)};
}

namespace {

template<class PartOf, class At, class TurnOf>
Fit::Ball ballOf(int spot, float leg, const Girth& girth, PartOf partOf, At at, TurnOf turnOf) {
    const auto& shape = spotShapes[spot];
    const float size = shape.size * leg * girthOf(spot, girth);
    if (shape.part == -1) {
        // The middle of the palm.
        const int hand = spot == spLHand ? sLHand : sRHand;
        return {storeVec(at(hand) + XMVector3Rotate(XMVectorSet(spot == spLHand ? 1.f : -1.f, 0, 0, 0), turnOf(hand)) * (palmReach * leg)), size};
    }
    if (shape.part == -2) {
        // The middle of the foot, over the arch.
        const int foot = spot == spLFoot ? sLFoot : sRFoot;
        return {storeVec(at(foot) + XMVector3Rotate(XMVectorSet(0, -.035f, -.06f, 0), turnOf(foot)) * leg), size};
    }
    const auto part = partOf(shape.part);
    if (!part) return {storeVec(at(sPelvis)), size};
    const auto offset = XMVector3Rotate(XMVectorSet(shape.x * part->rx, shape.y * part->ry, shape.z * part->rz, 0), part->turn);
    return {storeVec(part->a + (part->b - part->a) * shape.along + offset), size};
}
}

Fit::Ball Fit::spot(int which) const {
    which = std::clamp(which, 0, spCount - 1);
    return ballOf(which, leg_, girth_, [&](int p) { return part(p); }, [&](int s) { return at(s); }, [&](int s) { return turnOf(s); });
}

Fit::SpotFrame Fit::spotFrame(int which) const {
    which = std::clamp(which, 0, spCount - 1);
    const auto& shape = spotShapes[which];
    SpotFrame frame;
    if (shape.part < 0) {
        const int slot = shape.part == -1 ? (which == spLHand ? sLHand : sRHand) : (which == spLFoot ? sLFoot : sRFoot);
        frame.from = frame.turn = slot;
    } else {
        const auto part = shapeOf(shape.part);
        frame.from = part.from;
        frame.to = part.to;
        frame.turn = part.turn;
        frame.along = part.to >= 0 ? shape.along : 0.f;
    }
    auto base = at(frame.from);
    if (frame.to >= 0) base += (at(frame.to) - at(frame.from)) * frame.along;
    frame.offset = storeVec(XMVector3InverseRotate(load(spot(which).centre) - base, turnOf(frame.turn)));
    return frame;
}

Fit::Ball Fit::sourceSpot(const MotionSample& sample, int which) {
    which = std::clamp(which, 0, spCount - 1);
    const auto at = [&](int s) { return load(sample.place[s]); };
    const auto turnOf = [&](int s) { return load(sample.turn[s]); };
    const auto partOf = [&](int index) -> std::optional<Part> {
        const auto shape = shapeOf(index);
        const Spacing spacing{length(at(sLThigh) - at(sRThigh)), length(at(sLUpperArm) - at(sRUpperArm)), 1.f};
        const auto r = radii(index, spacing, Girth{});
        Part result{at(shape.from), XMVectorZero(), turnOf(shape.turn), r.x, r.z, r.y};
        if (shape.to >= 0) result.b = at(shape.to);
        else if (index == pHead) {
            const auto up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), result.turn);
            result.a += up * .05f;
            result.b = result.a + up * .1f;
        } else result.b = result.a + XMVector3Rotate(XMVectorSet(index == pLHand ? 1.f : -1.f, 0, 0, 0), result.turn) * .17f;
        return result;
    };
    return ballOf(which, 1.f, Girth{}, partOf, at, turnOf);
}

int Fit::armOf(int which) {
    switch (which) {
    case spLHand: case spLWrist: case spLForearm: case spLElbow: case spLUpperArm: return 0;
    case spRHand: case spRWrist: case spRForearm: case spRElbow: case spRUpperArm: return 1;
    default: return -1;
    }
}

void Fit::aim(int slot, FXMVECTOR point, FXMVECTOR goal, float weight, float limit) {
    if (binding_->at[slot] < 0 || weight <= 0.f) return;
    const auto pivot = at(slot);
    const auto from = point - pivot, to = goal - pivot;
    if (length(from) < 1e-3f || length(to) < 1e-3f) return;
    auto turn = arc(from, to);
    XMVECTOR axis;
    float angle = 0.f;
    XMQuaternionToAxisAngle(&axis, &angle, turn);
    if (angle > XM_PI) angle -= XM_2PI;
    angle = std::clamp(angle * std::clamp(weight, 0.f, 1.f), -limit, limit);
    if (std::abs(angle) < 1e-5f || length(axis) < 1e-6f) return;
    turnSlot(slot, XMQuaternionRotationAxis(XMVector3Normalize(axis), angle));
}

void Fit::bend(int slot, FXMVECTOR turn, bool fromChest) {
    const int c = binding_->at[slot];
    if (c < 0) return;
    if (!fromChest) {
        turnBranch(c, turn);
        return;
    }
    // The whole body turns about the joint, then everything from the joint up turns back: the chest stays, the hips go.
    const auto pivot = at(slot);
    for (auto& q : q_) XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&q), turn)));
    forward();
    shift(pivot - at(slot));
    turnBranch(c, XMQuaternionInverse(turn));
}

namespace {
// How far a limb's first bone may swing from hanging straight down, in its parent's axes: ahead, behind, out to its own
// side and across the body, radians. A hip barely goes back; a shoulder goes almost anywhere but behind.
constexpr std::array<float, 4> hipRange{2.25f, .3f, .85f, .35f};
constexpr std::array<float, 4> shoulderRange{3.f, .95f, 2.9f, .75f};
// The trunk giving way, nearest the limb first: its share of what is left each round, and the most it gives, radians.
struct Give { int slot; float share, most; };
}

void Fit::carry(int which, FXMVECTOR goal, float give, bool bounded) {
    const bool left = leftSide(which), arm = armOf(which) >= 0;
    const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh);
    const int parent = arm ? sSpine2 : sPelvis;
    if (binding_->at[first] < 0 || binding_->at[first + 1] < 0 || binding_->at[parent] < 0) return;
    const auto& range = arm ? shoulderRange : hipRange;
    const auto here = [&] { return load(spot(which).centre); };
    const auto behind = XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2));
    const auto ahead = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(sPelvis));
    (void)range;
    const int limbIndex = (arm ? 0 : 2) + (left ? 0 : 1);
    // An animation that already swings further keeps what it has: how far it swings is noted before the hold moves it.
    if (startSwing_[static_cast<std::size_t>(limbIndex)] < 0.f) {
        float angle = 0.f;
        XMVECTOR flat = XMVectorSet(0, 0, -1, 0);
        startSwing_[static_cast<std::size_t>(limbIndex)] = limbSwing(first, parent, angle, flat) ? angle / limbRoom(arm, left, flat) : 0.f;
        XMStoreFloat3(&startLean_[static_cast<std::size_t>(limbIndex)], flat);
    }
    const auto bound = [&] { if (bounded) boundSwing(limbIndex); };
    // Where the held spot sits from the ankle, taken once: the middle of a foot is off the line of the shin, and chasing
    // it as the shin turns would turn the shin again, round and round.
    const auto endOffset = here() - at(first + 2);
    const auto moveLimb = [&] {
        switch (which) {
        case spLHand: case spRHand: reach(left ? 0 : 1, storeVec(goal), 1.f); break;
        case spLWrist: case spRWrist: limb(first, at(first + 2) + (goal - here()), 1.f, behind); break;
        case spLFoot: case spRFoot: case spLAnkle: case spRAnkle: limb(first, goal - endOffset, 1.f, ahead); break;
        default:
            // In small steps, each kept within the joint's range: the limb slides along the edge of its range toward the
            // goal. Turned the whole way at once, it could pass straight over the top and be put back within its range
            // on the far side - a thigh thrown from overhead to hanging in a frame.
            for (int step = 0; step < 7; ++step) {
                aim(first, here(), goal, 1.f, arm ? .2f : .175f);
                bound();
            }
            break;
        }
    };
    // With the hip or shoulder where it may be, the knee or elbow folds or opens in its own plane toward the goal.
    const bool folds = which == spLWrist || which == spRWrist || which == spLHand || which == spRHand || which == spLFoot ||
        which == spRFoot || which == spLAnkle || which == spRAnkle;
    const auto fold = [&] {
        if (!folds || binding_->at[first + 2] < 0) return;
        const auto joint = at(first + 1), upper = joint - at(first), lower = at(first + 2) - joint;
        auto axis = XMVector3Cross(upper, lower);
        if (length(axis) < 1e-5f) axis = XMVector3Cross(upper, arm ? -behind : ahead);
        if (length(axis) < 1e-5f) return;
        axis = XMVector3Normalize(axis);
        const auto flat = [&](FXMVECTOR d) { return d - axis * XMVector3Dot(d, axis); };
        const auto from = flat(here() - joint), to = flat(goal - joint);
        if (length(from) < 1e-4f || length(to) < 1e-4f) return;
        const float turn = std::atan2(XMVectorGetX(XMVector3Dot(axis, XMVector3Cross(from, to))), XMVectorGetX(XMVector3Dot(from, to)));
        const float bent = std::acos(std::clamp(XMVectorGetX(XMVector3Dot(XMVector3Normalize(upper), XMVector3Normalize(lower))), -1.f, 1.f));
        const float change = std::clamp(bent + turn, .02f, 2.6f) - bent;
        if (std::abs(change) > 1e-5f) turnSlot(first + 1, XMQuaternionRotationAxis(axis, change));
    };
    // Who gives way. An arm: its collarbone, then the back from the top. A leg of someone lying down: the back from the
    // bottom, the hips most, with the chest staying where it lies. A leg of someone standing: the leg alone.
    // How much the body lies down, eased in between standing and lying so nothing changes all at once.
    const auto trunk = at(sSpine2) - at(sPelvis);
    float lie = 0.f;
    if (!arm && length(trunk) > 1e-3f) {
        const float upright = std::abs(XMVectorGetY(trunk)) / length(trunk);
        lie = std::clamp((.8f - upright) / .25f, 0.f, 1.f);
        // A level back high off the floor is bent over, standing on its legs, not lying on anything.
        const float chest = XMVectorGetY(at(sSpine2)) / (std::max)(leg_, .1f);
        lie *= std::clamp((.65f - chest) / .25f, 0.f, 1.f);
        lie = lie * lie * (3.f - 2.f * lie);
    }
    const bool lying = lie > 0.f;
    std::vector<Give> chain;
    if (arm) chain = {{left ? sLClavicle : sRClavicle, .5f, .45f}, {sSpine2, .3f, .28f}, {sSpine1, .25f, .28f}, {sSpine, .2f, .2f}};
    else if (lying) chain = {{sSpine, .5f, .6f * lie}, {sSpine1, .35f, .35f * lie}, {sSpine2, .25f, .2f * lie}};
    else chain = {{sSpine, .35f, .3f}, {sSpine1, .25f, .2f}};
    give = std::clamp(give, 0.f, 1.f);
    // The other leg of someone lying down stays where it lies: as the hips lift, it bends at the hip and knee instead of
    // rising with them.
    const int otherThigh = left ? sRThigh : sLThigh;
    const bool plant = lying && binding_->at[otherThigh] >= 0 && binding_->at[otherThigh + 2] >= 0;
    const auto otherFoot = plant ? at(otherThigh + 2) : XMVectorZero();
    // The limb ends where a person's would, stopping softly; whatever it could not do the trunk takes, nearest first, a
    // share at a time, and the limb follows again.
    const bool keepEnd = which != spLHand && which != spRHand && which != spLWrist && which != spRWrist && which != spLFoot &&
        which != spRFoot && which != spLAnkle && which != spRAnkle && binding_->at[first + 2] >= 0;
    const auto endTurn = keepEnd ? XMLoadFloat4(&q_[binding_->at[first + 2]]) : XMQuaternionIdentity();
    // A held wrist or ankle: the hand or foot goes with its forearm or shin, at the angle the animation gives it there,
    // rather than keeping its turn in the world while the limb swings around it.
    const bool followEnd = (which == spLWrist || which == spRWrist || which == spLAnkle || which == spRAnkle || which == spLFoot ||
        which == spRFoot) && binding_->at[first + 1] >= 0 && binding_->at[first + 2] >= 0;
    const auto endOnLimb = followEnd ? XMQuaternionMultiply(XMLoadFloat4(&q_[binding_->at[first + 2]]),
                                                            XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[first + 1]])))
                                     : XMQuaternionIdentity();
    const auto settleEnd = [&] {
        if (!followEnd) return;
        const auto want = XMQuaternionMultiply(endOnLimb, XMLoadFloat4(&q_[binding_->at[first + 1]]));
        turnSlot(first + 2, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[first + 2]])), want));
    };
    for (int round = 0; round < 8; ++round) {
        moveLimb();
        bound();
        fold();
        settleEnd();
        if (give <= 0.f) break;
        bool moved = false;
        for (const auto& g : chain) {
            if (binding_->at[g.slot] < 0) continue;
            float& used = given_[static_cast<std::size_t>(g.slot)];
            const float room = g.most * give - used;
            if (room <= 1e-4f) continue;
            const auto pivot = at(g.slot), from = here() - pivot, to = goal - pivot;
            if (length(from) < 1e-3f || length(to) < 1e-3f || length(to - from) < 1e-4f) continue;
            XMVECTOR axis;
            float angle = 0.f;
            XMQuaternionToAxisAngle(&axis, &angle, arc(from, to));
            if (angle > XM_PI) angle -= XM_2PI;
            if (length(axis) < 1e-6f) continue;
            // A back bends forward and back most, to the side less, and twists least.
            const auto frame = turnOf(g.slot);
            auto local = XMVectorMultiply(XMVector3InverseRotate(XMVector3Normalize(axis) * angle, frame), XMVectorSet(1.f, .35f, .5f, 0.f));
            const float size = length(local);
            if (size < 1e-5f) continue;
            const float take = (std::min)(size * g.share, room);
            used += take;
            bend(g.slot, XMQuaternionRotationAxis(XMVector3Rotate(local / size, frame), take), lying);
            moved = true;
        }
        if (!moved) break;
    }
    moveLimb();
    bound();
    fold();
    settleEnd();
    // The middle of a held foot came round a little with the shin; two small steps take up the rest.
    if (which == spLFoot || which == spRFoot)
        for (int step = 0; step < 2; ++step) {
            limb(first, at(first + 2) + (goal - here()), 1.f, ahead);
            bound();
            settleEnd();
        }
    if (plant) {
        // Too far now for the leg to reach, the foot slides along the floor toward the hips rather than lifting.
        const auto hipAt = at(otherThigh);
        const float reachable = (length(at(otherThigh + 1) - hipAt) + length(at(otherThigh + 2) - at(otherThigh + 1))) * .995f;
        auto foot = otherFoot;
        const float height = XMVectorGetY(foot) - XMVectorGetY(hipAt);
        const auto across = XMVectorSetY(foot - hipAt, 0.f);
        const float flat = length(across), most = std::sqrt((std::max)(0.f, reachable * reachable - height * height));
        if (flat > most && flat > 1e-4f) foot = XMVectorSetY(hipAt + across * (most / flat), XMVectorGetY(otherFoot));
        limb(otherThigh, foot, lie, ahead);
    }
    if (keepEnd) turnSlot(first + 2, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[first + 2]])), endTurn));
}

void Fit::move(const Vec3& offset) { shift(load(offset)); }

namespace {
XMVECTOR asVector(FXMVECTOR q) {
    auto r = XMQuaternionNormalize(q);
    if (XMVectorGetW(r) < 0.f) r = XMVectorNegate(r);
    const float w = std::clamp(XMVectorGetW(r), -1.f, 1.f), s = std::sqrt((std::max)(0.f, 1.f - w * w));
    if (s < 1e-6f) return XMVectorZero();
    return XMVectorScale(XMVectorSetW(r, 0.f), 2.f * std::acos(w) / s);
}
XMVECTOR fromVector(FXMVECTOR v) {
    const float angle = length(v);
    return angle < 1e-7f ? XMQuaternionIdentity() : XMQuaternionRotationAxis(XMVectorScale(v, 1.f / angle), angle);
}
}

Vec3 Fit::palmAcross(int side) const {
    return storeVec(XMVector3Rotate(XMVectorSet(0, 0, 1, 0), turnOf(side ? sRHand : sLHand)));
}

Fit::Frame Fit::frame(int slot) const {
    Frame f;
    const int c = binding_->at[slot];
    if (c < 0) return f;
    f.place = storeVec(at(slot));
    f.turn = storeQuat(XMLoadFloat4(&q_[c]));
    return f;
}

void Fit::setTurn(int slot, FXMVECTOR goal, float limit) {
    const int c = binding_->at[slot];
    if (c < 0) return;
    const int parent = binding_->parent[c];
    const auto above = parent < 0 ? XMQuaternionIdentity() : XMLoadFloat4(&q_[parent]);
    const auto wanted = XMQuaternionMultiply(XMQuaternionNormalize(goal), XMQuaternionInverse(above));
    const auto base = startLocal_.size() == q_.size() ? XMLoadFloat4(&startLocal_[c])
                                                      : XMQuaternionMultiply(XMLoadFloat4(&q_[c]), XMQuaternionInverse(above));
    auto change = asVector(XMQuaternionMultiply(XMQuaternionInverse(base), wanted));
    const float angle = length(change);
    // Softly: freely to 85% of the limit, then less and less, to a quarter again past it.
    const float soft = limit * .85f, most = (std::min)(limit * 1.25f, XM_PI);
    if (limit < XM_PI && angle > soft && angle > 1e-6f) {
        const float allowed = soft + (most - soft) * (1.f - std::exp(-(angle - soft) / (most - soft)));
        change = XMVectorScale(change, allowed / angle);
    }
    const auto model = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionMultiply(base, fromVector(change)), above));
    turnSlot(slot, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[c])), model));
}

void Fit::settle(int slot, const Frame& goal) {
    if (binding_->at[slot] < 0) return;
    const auto place = load(goal.place), turn = load(goal.turn);
    int first = -1;
    switch (slot) {
    case sLHand: first = sLUpperArm; break;
    case sRHand: first = sRUpperArm; break;
    case sLFoot: first = sLThigh; break;
    case sRFoot: first = sRThigh; break;
    default: break;
    }
    if (first >= 0) {
        const bool arm = first == sLUpperArm || first == sRUpperArm;
        const auto hint = arm ? XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2)) : XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(sPelvis));
        limb(first, place, 1.f, hint);
    } else {
        shift(place - at(slot));
    }
    setTurn(slot, turn, XM_PI);
}

void Fit::fuse(int slot, const Frame& goal, float give, bool bounded) {
    if (binding_->at[slot] < 0) return;
    int carried = -1, first = -1;
    float limit = 1.f;
    switch (slot) {
    case sLHand: carried = spLWrist; first = sLUpperArm; limit = 1.2f; break;
    case sRHand: carried = spRWrist; first = sRUpperArm; limit = 1.2f; break;
    case sLFoot: carried = spLAnkle; first = sLThigh; limit = .9f; break;
    case sRFoot: carried = spRAnkle; first = sRThigh; limit = .9f; break;
    case sHead: carried = spHead; limit = 1.f; break;
    case sNeck: carried = spNeck; limit = .7f; break;
    default: return;
    }
    const auto place = load(goal.place), turn = load(goal.turn);
    for (int round = 0; round < 2; ++round) {
        // The carried spot sits a little off the joint; it is brought so the joint lands on its place, then the bone turns.
        const auto offset = load(spot(carried).centre) - at(slot);
        if (slot == sHead || slot == sNeck) drive(carried, storeVec(place + offset), 1.f, give, bounded, false);
        else carry(carried, place + offset, give, bounded);
        setTurn(slot, turn, bounded ? limit : XM_PI);
    }
    if (bounded) return;
    // Exact: what the limb, neck or back still left is closed by the limb straight on, or by the body itself.
    if (first >= 0) {
        const bool arm = first == sLUpperArm || first == sRUpperArm;
        const auto hint = arm ? XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2)) : XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(sPelvis));
        limb(first, place, 1.f, hint);
        setTurn(slot, turn, XM_PI);
    }
    // Further still is the scene's to close, moving whole bodies, so two holds on one body are kept together.
}

bool Fit::limbSwing(int first, int parent, float& angle, XMVECTOR& flat) const {
    const auto bone = at(first + 1) - at(first);
    if (length(bone) < 1e-4f) return false;
    const auto local = XMVector3InverseRotate(XMVector3Normalize(bone), turnOf(parent));
    angle = std::acos(std::clamp(-XMVectorGetY(local), -1.f, 1.f));
    flat = XMVectorSet(XMVectorGetX(local), 0, XMVectorGetZ(local), 0);
    flat = length(flat) < 1e-5f ? XMVectorSet(0, 0, -1, 0) : XMVector3Normalize(flat);
    return true;
}

void Fit::boundSwing(int limbIndex) {
    const bool arm = limbIndex < 2, left = limbIndex % 2 == 0;
    const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh), parent = arm ? sSpine2 : sPelvis;
    if (binding_->at[first] < 0 || binding_->at[first + 1] < 0 || binding_->at[parent] < 0) return;
    const auto index = static_cast<std::size_t>(limbIndex);
    // An animation that already swings further keeps what it has: the range only stops the hold taking it further.
    auto& start = startSwing_[index];
    if (start < 0.f) {
        float angle = 0.f;
        XMVECTOR flat = XMVectorSet(0, 0, -1, 0);
        start = limbSwing(first, parent, angle, flat) ? angle / limbRoom(arm, left, flat) : 0.f;
        XMStoreFloat3(&startLean_[index], flat);
    }
    const float stretch = (std::max)(1.f, start);
    float angle = 0.f;
    XMVECTOR flat;
    if (!limbSwing(first, parent, angle, flat)) return;
    // Pulled toward straight opposite hanging down, which way the limb leans cannot be told - a hair either side of
    // overhead is front or back - so it keeps leaning the way the animation has it, and never snaps across.
    float pole = std::clamp((angle - 2.3f) / (XM_PI - .2f - 2.3f), 0.f, 1.f);
    pole = pole * pole * (3.f - 2.f * pole);
    if (pole > 0.f) {
        const auto lean = XMVectorLerp(flat, XMLoadFloat3(&startLean_[index]), pole);
        flat = length(lean) > 1e-3f ? XMVector3Normalize(lean) : XMLoadFloat3(&startLean_[index]);
    }
    // A held limb's range eases out past its usual end: from 85% of it the joint gives less and less, up to a quarter
    // again beyond it and never further, so a body pulled to its limit is pliable rather than stopped dead.
    const float room = (std::min)(limbRoom(arm, left, flat) * stretch, XM_PI - .05f);
    const float most = (std::min)(room * 1.25f, XM_PI - .05f);
    const float soft = (std::min)((std::max)(room * .85f, start * room / stretch), most - .02f);
    if (angle <= soft) return;
    const float allowed = (std::min)(angle, soft + (most - soft) * (1.f - std::exp(-(angle - soft) / (most - soft))));
    if (allowed >= angle - 1e-5f) return;
    const auto frame = turnOf(parent);
    const auto down = XMVector3Rotate(XMVectorSet(0, -1, 0, 0), frame), toward = XMVector3Rotate(flat, frame);
    turnSlot(first, arc(at(first + 1) - at(first), down * std::cos(allowed) + toward * std::sin(allowed)));
}

void Fit::constrainLimb(int limbIndex) {
    const bool arm = limbIndex < 2, left = limbIndex % 2 == 0;
    const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh);
    const int middle = first + 1, last = first + 2;
    if (binding_->at[first] < 0 || binding_->at[middle] < 0 || binding_->at[last] < 0) return;
    // The hip or shoulder: no further round than its range, and no more wrung about itself than it turns.
    boundSwing(limbIndex);
    untwist(first, arm ? 1.2f : .7f);
    // The knee: a hinge. The shin folds back from the thigh in the thigh's own plane, no further than a knee folds, and
    // never forward of straight or out to the side.
    if (!arm) {
        const auto thighTurn = turnOf(first);
        const auto shin = at(last) - at(middle);
        if (length(shin) < 1e-4f) return;
        auto local = XMVector3Normalize(XMVector3InverseRotate(shin, thighTurn));
        float y = XMVectorGetY(local), z = XMVectorGetZ(local);
        const float bent = std::atan2((std::max)(z, 0.f), -y);  // from straight on down the thigh, toward the back
        const float allowed = std::clamp(bent, 0.f, 2.6f);
        const float x = XMVectorGetX(local);
        if (std::abs(x) < 1e-3f && z >= -1e-3f && bent <= 2.6f) return;
        y = -std::cos(allowed);
        z = std::sin(allowed);
        local = XMVectorSet(0, y, z, 0);
        turnSlot(middle, arc(shin, XMVector3Rotate(local, thighTurn)));
    } else {
        // An elbow: no more than an elbow folds.
        const auto upper = at(middle) - at(first), lower = at(last) - at(middle);
        if (length(upper) < 1e-4f || length(lower) < 1e-4f) return;
        const float bent = std::acos(std::clamp(XMVectorGetX(XMVector3Dot(XMVector3Normalize(upper), XMVector3Normalize(lower))), -1.f, 1.f));
        if (bent <= 2.6f) return;
        auto axis = XMVector3Cross(upper, lower);
        if (length(axis) < 1e-5f) return;
        turnSlot(middle, XMQuaternionRotationAxis(XMVector3Normalize(axis), 2.6f - bent));
    }
}

void Fit::reachWithin(int slot, const Frame& goal) {
    if (binding_->at[slot] < 0) return;
    const auto place = load(goal.place), turn = load(goal.turn);
    int first = -1, limbIndex = -1;
    float endLimit = 1.f;
    switch (slot) {
    case sLHand: first = sLUpperArm; limbIndex = 0; endLimit = 1.2f; break;
    case sRHand: first = sRUpperArm; limbIndex = 1; endLimit = 1.2f; break;
    case sLFoot: first = sLThigh; limbIndex = 2; endLimit = .9f; break;
    case sRFoot: first = sRThigh; limbIndex = 3; endLimit = .9f; break;
    case sHead: endLimit = 1.f; break;
    case sNeck: endLimit = .7f; break;
    default: break;
    }
    if (first >= 0) {
        const bool arm = limbIndex < 2;
        const auto hint = arm ? XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2)) : XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(sPelvis));
        limb(first, place, 1.f, hint);
        constrainLimb(limbIndex);
    }
    // The hand, foot or head turns toward the turn it is held at, as far as a wrist, ankle or neck turns from the
    // animation's; the rest is the whole body's.
    setTurn(slot, turn, endLimit);
}

void Fit::dangle(int limbIndex, float share) {
    share = std::clamp(share, 0.f, 1.f);
    if (share <= 0.f) return;
    const bool arm = limbIndex < 2, left = limbIndex % 2 == 0;
    const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh);
    const int middle = first + 1, last = first + 2;
    if (binding_->at[first] < 0 || binding_->at[middle] < 0 || binding_->at[last] < 0) return;
    const auto down = XMVectorSet(0, -1, 0, 0);
    // Turned toward straight down about a steady axis: for a bone pointing nearly straight up the shortest way down is
    // any way at all, and it is taken about the bone's own side axis, so it never swaps sides from frame to frame.
    const auto toward = [&](int slot, FXMVECTOR bone, float amount) {
        if (length(bone) < 1e-4f) return;
        const auto along = XMVector3Normalize(bone);
        const float angle = std::acos(std::clamp(XMVectorGetX(XMVector3Dot(along, down)), -1.f, 1.f));
        auto axis = XMVector3Cross(along, down);
        if (length(axis) < .3f) {
            auto side = XMVector3Rotate(XMVectorSet(1, 0, 0, 0), turnOf(slot));
            side = side - along * XMVector3Dot(side, along);
            if (length(side) < 1e-3f) return;
            // The side axis, signed so the turn goes the short way where there is one.
            axis = length(axis) > 1e-5f && XMVectorGetX(XMVector3Dot(axis, side)) < 0.f ? -side : side;
        }
        turnSlot(slot, XMQuaternionRotationAxis(XMVector3Normalize(axis), angle * amount));
    };
    toward(first, at(middle) - at(first), share);
    // The knee or elbow lets its lower bone hang too, a little less than the upper one.
    toward(middle, at(last) - at(middle), share * .7f);
    constrainLimb(limbIndex);
}

std::array<Vec3, sCount> Fit::referencePlaces() const {
    Fit standing = *this;
    for (std::size_t c = 0; c < standing.q_.size(); ++c)
        standing.q_[c] = binding_->slot[c] >= 0 ? XMFLOAT4(binding_->reference[c][0], binding_->reference[c][1], binding_->reference[c][2],
                                                            binding_->reference[c][3])
                                                : XMFLOAT4(0, 0, 0, 1);
    standing.rootPlace_ = {0, 0, 0};
    standing.forward();
    const auto hips = standing.at(sPelvis);
    std::array<Vec3, sCount> places{};
    for (int slot = 0; slot < sCount; ++slot) places[static_cast<std::size_t>(slot)] = storeVec(standing.at(slot) - hips);
    return places;
}

Quat Fit::referenceTurn(int slot) const { return storeQuat(turnOf(slot)); }

void Fit::setReferenceTurns(const std::array<Quat, sCount>& turns, const std::array<bool, sCount>& set, const Vec3& hips) {
    const auto before = q_;
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int parent = binding_->parent[c], slot = binding_->slot[c];
        if (slot >= 0 && set[static_cast<std::size_t>(slot)]) {
            XMStoreFloat4(&q_[c], XMQuaternionNormalize(XMQuaternionMultiply(load(binding_->reference[c]), load(turns[static_cast<std::size_t>(slot)]))));
            continue;
        }
        if (parent < 0) continue;
        const auto local = XMQuaternionMultiply(XMLoadFloat4(&before[c]), XMQuaternionInverse(XMLoadFloat4(&before[parent])));
        XMStoreFloat4(&q_[c], XMQuaternionNormalize(XMQuaternionMultiply(local, XMLoadFloat4(&q_[parent]))));
    }
    forward();
    shift(load(hips) - at(sPelvis));
}

Quat Fit::localTurn(int slot) const {
    const int c = binding_->at[slot];
    if (c < 0) return {0, 0, 0, 1};
    const int parent = binding_->parent[c];
    return storeQuat(parent < 0 ? XMLoadFloat4(&q_[c]) : XMQuaternionMultiply(XMLoadFloat4(&q_[c]), XMQuaternionInverse(XMLoadFloat4(&q_[parent]))));
}

void Fit::setLocalTurn(int slot, const Quat& local) {
    const int c = binding_->at[slot];
    if (c < 0) return;
    const int parent = binding_->parent[c];
    const auto model = XMQuaternionNormalize(parent < 0 ? load(local) : XMQuaternionMultiply(load(local), XMLoadFloat4(&q_[parent])));
    if (XMVector4IsNaN(model)) return;
    turnSlot(slot, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[c])), model));
}

void Fit::turnBody(int slot, const Quat& turn) {
    if (binding_->at[slot] < 0) return;
    turnBodyAt(storeVec(at(slot)), turn);
}

void Fit::turnBodyAt(const Vec3& pivotPlace, const Quat& turn) {
    const auto by = XMQuaternionNormalize(load(turn));
    if (XMVector4IsNaN(by) || binding_->at[sPelvis] < 0) return;
    // A point fixed to the body at the pivot, followed through the turn.
    const auto pivot = load(pivotPlace);
    const auto hips = at(sPelvis);
    const auto from = XMVector3InverseRotate(pivot - hips, XMLoadFloat4(&q_[binding_->at[sPelvis]]));
    for (auto& q : q_) XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&q), by)));
    forward();
    const auto moved = at(sPelvis) + XMVector3Rotate(from, XMLoadFloat4(&q_[binding_->at[sPelvis]]));
    shift(pivot - moved);
}

Fit::LimbState Fit::limbState(int which) const {
    LimbState state;
    const bool arm = which < 2, left = which % 2 == 0;
    const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh), parent = arm ? sSpine2 : sPelvis;
    if (binding_->at[first] < 0 || binding_->at[first + 1] < 0 || binding_->at[first + 2] < 0 || binding_->at[parent] < 0) return state;
    float angle = 0.f;
    XMVECTOR flat;
    if (!limbSwing(first, parent, angle, flat)) return state;
    const auto upper = at(first + 1) - at(first), lower = at(first + 2) - at(first + 1);
    if (length(upper) < 1e-4f || length(lower) < 1e-4f) return state;
    state.have = true;
    state.range = angle / limbRoom(arm, left, flat);
    const auto degrees = [](float radians) { return radians * 57.2958f; };
    state.bend = degrees(std::acos(std::clamp(XMVectorGetX(XMVector3Dot(XMVector3Normalize(upper), XMVector3Normalize(lower))), -1.f, 1.f)));
    // The lower bone in the upper bone's own axes, as they were in the reference stance (legs hanging, knees ahead; arms
    // out to the sides, palms down): a knee folds its shin straight back about its thigh's side axis, an elbow its
    // forearm forward about the upward one.
    const auto local = XMVector3Normalize(XMVector3InverseRotate(lower, turnOf(first)));
    const float x = XMVectorGetX(local), y = XMVectorGetY(local), z = XMVectorGetZ(local);
    if (!arm) {
        state.sideways = degrees(std::atan2(std::abs(x), std::sqrt(y * y + z * z)));
        state.over = z < 0.f ? degrees(std::atan2(-z, (std::max)(-y, 1e-4f))) : 0.f;
    } else {
        const float out = left ? x : -x;
        state.sideways = degrees(std::atan2(std::abs(y), std::sqrt(x * x + z * z)));
        state.over = z > 0.f ? degrees(std::atan2(z, (std::max)(out, 1e-4f))) : 0.f;
    }
    const float twist = twistOf(first, XMLoadFloat4(&q_[binding_->at[first]]));
    state.twist = degrees(twist);
    state.along = storeVec(XMVector3Normalize(upper));
    // A knee points ahead of the thigh (-Z in its reference axes); an elbow behind the upper arm (+Z).
    state.front = storeVec(XMVector3Rotate(XMVectorSet(0, 0, arm ? 1.f : -1.f, 0), turnOf(first)));
    return state;
}

float Fit::twistFrom(const LimbState& now, const LimbState& was) {
    if (!now.have || !was.have) return 0.f;
    float turned = now.twist - was.twist;
    while (turned > 180.f) turned -= 360.f;
    while (turned < -180.f) turned += 360.f;
    return turned;
}

float Fit::twistOf(int first, FXMVECTOR turn) const {
    const bool arm = first == sLUpperArm || first == sRUpperArm;
    const int cf = binding_->at[first];
    if (cf < 0) return 0.f;
    const auto mine = XMQuaternionMultiply(XMQuaternionInverse(load(binding_->reference[cf])), turn);
    auto relative = XMQuaternionMultiply(mine, XMQuaternionInverse(turnOf(arm ? sSpine2 : sPelvis)));
    // An arm's reference is held out to the side; its rotation is measured from it hanging down instead.
    if (arm) relative = XMQuaternionMultiply(XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), first == sLUpperArm ? XM_PIDIV2 : -XM_PIDIV2), relative);
    float twist = 2.f * std::atan2(XMVectorGetX(XMVector3Dot(relative, XMVectorSet(0, -1, 0, 0))), XMVectorGetW(relative));
    if (twist > XM_PI) twist -= XM_2PI;
    if (twist < -XM_PI) twist += XM_2PI;
    return twist;
}

bool Fit::animTwist(int first, float& twist) const {
    if (startLocal_.size() != q_.size()) return false;
    const int cf = binding_->at[first];
    if (cf < 0) return false;
    const int cp = binding_->parent[cf];
    const auto parentTurn = cp < 0 ? XMQuaternionIdentity() : XMLoadFloat4(&q_[cp]);
    twist = twistOf(first, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&startLocal_[cf]), parentTurn)));
    return true;
}

void Fit::untwist(int first, float most) {
    float anim = 0.f;
    if (!animTwist(first, anim) || binding_->at[first + 1] < 0) return;
    float turned = twistOf(first, XMLoadFloat4(&q_[binding_->at[first]])) - anim;
    if (turned > XM_PI) turned -= XM_2PI;
    if (turned < -XM_PI) turned += XM_2PI;
    const float excess = turned - std::clamp(turned, -most, most);
    const auto along = at(first + 1) - at(first);
    if (std::abs(excess) < 1e-4f || length(along) < 1e-4f) return;
    turnSlot(first, XMQuaternionRotationAxis(XMVector3Normalize(along), -excess));
}

float Fit::limbRoom(bool arm, bool left, FXMVECTOR flat) {
    const auto& range = arm ? shoulderRange : hipRange;
    const float fore = -XMVectorGetZ(flat), side = (left ? 1.f : -1.f) * XMVectorGetX(flat);
    const float a = fore >= 0.f ? range[0] : range[1], b = side >= 0.f ? range[2] : range[3];
    return 1.f / std::sqrt(fore * fore / (a * a) + side * side / (b * b) + 1e-12f);
}

void Fit::noteStart() {
    for (int limb = 0; limb < 4; ++limb) {
        const bool arm = limb < 2, left = limb % 2 == 0;
        const int first = arm ? (left ? sLUpperArm : sRUpperArm) : (left ? sLThigh : sRThigh), parent = arm ? sSpine2 : sPelvis;
        float angle = 0.f;
        XMVECTOR flat = XMVectorSet(0, 0, -1, 0);
        const bool have = binding_->at[first] >= 0 && binding_->at[first + 1] >= 0 && binding_->at[parent] >= 0 && limbSwing(first, parent, angle, flat);
        startSwing_[static_cast<std::size_t>(limb)] = have ? angle / limbRoom(arm, left, flat) : 0.f;
        XMStoreFloat3(&startLean_[static_cast<std::size_t>(limb)], flat);
    }
    startLocal_.resize(q_.size());
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int parent = binding_->parent[c];
        XMStoreFloat4(&startLocal_[c], parent < 0 ? XMLoadFloat4(&q_[c]) : XMQuaternionMultiply(XMLoadFloat4(&q_[c]), XMQuaternionInverse(XMLoadFloat4(&q_[parent]))));
    }
}

void Fit::adopt(const Output& from) {
    std::vector<int> index(binding_->rig->bones.size(), -1);
    for (std::size_t i = 0; i < from.joints.size(); ++i)
        if (from.joints[i].bone >= 0 && static_cast<std::size_t>(from.joints[i].bone) < index.size()) index[static_cast<std::size_t>(from.joints[i].bone)] = static_cast<int>(i);
    const auto before = q_;
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int bone = binding_->core[c], parent = binding_->parent[c];
        XMVECTOR local;
        if (bone == binding_->root) {
            local = load(from.rootTurn);
            rootPlace_ = {from.rootPlace[0], from.rootPlace[1], from.rootPlace[2]};
        } else if (binding_->slot[c] >= 0 && index[static_cast<std::size_t>(bone)] >= 0) {
            local = load(from.joints[static_cast<std::size_t>(index[static_cast<std::size_t>(bone)])].local);
        } else {
            local = parent < 0 ? XMLoadFloat4(&before[c]) : XMQuaternionMultiply(XMLoadFloat4(&before[c]), XMQuaternionInverse(XMLoadFloat4(&before[parent])));
        }
        XMStoreFloat4(&q_[c], XMQuaternionNormalize(parent < 0 || bone == binding_->root ? local : XMQuaternionMultiply(local, XMLoadFloat4(&q_[parent]))));
    }
    forward();
    // What the back has given already, against the animation, counts toward what it may give.
    if (startLocal_.size() == q_.size())
        for (const int slot : {sSpine, sSpine1, sSpine2, sLClavicle, sRClavicle}) {
            const int c = binding_->at[slot];
            if (c < 0 || binding_->parent[c] < 0) continue;
            const auto now = XMQuaternionMultiply(XMLoadFloat4(&q_[c]), XMQuaternionInverse(XMLoadFloat4(&q_[binding_->parent[c]])));
            const float dot = std::abs(XMVectorGetX(XMQuaternionDot(XMQuaternionNormalize(now), XMLoadFloat4(&startLocal_[c]))));
            given_[static_cast<std::size_t>(slot)] = 2.f * std::acos(std::clamp(dot, 0.f, 1.f));
        }
}

Vec3 Fit::gripPoint(int side, float radius) const {
    const int hand = side ? sRHand : sLHand;
    const auto palmFace = XMVector3Rotate(XMVectorSet(0, -1, 0, 0), turnOf(hand));
    return storeVec(load(palm(side)) + palmFace * (spot(side ? spRHand : spLHand).radius + radius));
}

Vec3 Fit::spotAxis(int which) const {
    which = std::clamp(which, 0, spCount - 1);
    const auto& shape = spotShapes[which];
    XMVECTOR axis;
    if (shape.part == -1) axis = XMVector3Rotate(XMVectorSet(which == spLHand ? 1.f : -1.f, 0, 0, 0), turnOf(which == spLHand ? sLHand : sRHand));
    else if (shape.part == -2) axis = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(which == spLFoot ? sLFoot : sRFoot));
    else {
        const auto p = part(shape.part);
        axis = p ? p->b - p->a : XMVectorSet(0, 1, 0, 0);
    }
    return storeVec(length(axis) > 1e-6f ? XMVector3Normalize(axis) : XMVectorSet(0, 1, 0, 0));
}

void Fit::grip(int side, const Vec3& centrePlace, const Vec3& axisDirection, float radius, float weight, bool turnHand) {
    weight = std::clamp(weight, 0.f, 1.f);
    const int hand = side ? sRHand : sLHand;
    if (weight <= 0.f || binding_->at[hand] < 0) return;
    const auto centre = load(centrePlace);
    auto axis = load(axisDirection);
    if (length(axis) < 1e-6f) return;
    axis = XMVector3Normalize(axis);
    // The palm faces the part's middle; the fingers run around it, across its length, the way they point now.
    if (turnHand) {
        const auto frame = turnOf(hand);
        const auto fingers = XMVector3Rotate(XMVectorSet(side ? -1.f : 1.f, 0, 0, 0), frame);
        const auto palmFace = XMVector3Rotate(XMVectorSet(0, -1, 0, 0), frame);
        auto toward = centre - load(palm(side));
        toward = toward - axis * XMVector3Dot(toward, axis);
        if (length(toward) > 1e-4f) {
            toward = XMVector3Normalize(toward);
            auto around = XMVector3Cross(axis, toward);
            // The fingers keep the side they ran around last time unless the hand has clearly turned the other way.
            const float along = XMVectorGetX(XMVector3Dot(around, fingers));
            float& sign = gripSign_[static_cast<std::size_t>(side)];
            if (sign == 0.f || along * sign < -.5f) sign = along < 0.f ? -1.f : 1.f;
            if (sign < 0.f) around = -around;
            const auto first = arc(palmFace, toward);
            const auto turned = XMVector3Rotate(fingers, first);
            auto second = arc(turned - toward * XMVector3Dot(turned, toward), around);
            auto turn = XMQuaternionMultiply(first, second);
            // A wrist turns only so far; the rest is the arm's, which the reach that follows sees to.
            XMVECTOR turnAxis;
            float angle = 0.f;
            XMQuaternionToAxisAngle(&turnAxis, &angle, turn);
            if (angle > XM_PI) angle -= XM_2PI;
            angle = std::clamp(angle * weight, -1.3f, 1.3f);
            if (length(turnAxis) > 1e-6f && std::abs(angle) > 1e-4f) turnSlot(hand, XMQuaternionRotationAxis(XMVector3Normalize(turnAxis), angle));
        }
    }
    // Fingers curl around it, more for a wrist than a thigh; the thumb closes from the other side.
    const float wrap = std::clamp(.035f / (std::max)(radius, .01f), .45f, 1.1f);
    const auto frame = turnOf(hand);
    const auto curlAxis = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), frame);
    const auto thumbAxis = XMVector3Rotate(XMVectorSet(1, 0, 0, 0), frame);
    static constexpr float bends[3]{.55f, .8f, .6f}, thumbBends[3]{.25f, .45f, .45f};
    for (int digit = 0; digit < 5; ++digit) {
        float total = 0.f;
        for (int joint = 0; joint < 3; ++joint) {
            const int slot = finger(side, digit, joint);
            const int c = binding_->at[slot];
            if (c < 0) continue;
            XMVECTOR curl;
            if (digit == 0) {
                total += thumbBends[joint] * wrap;
                curl = XMQuaternionRotationAxis(thumbAxis, -total);
            } else {
                total += bends[joint] * wrap;
                curl = XMQuaternionRotationAxis(curlAxis, side ? total : -total);
            }
            const auto held = XMQuaternionMultiply(load(binding_->reference[c]), XMQuaternionMultiply(frame, curl));
            XMStoreFloat4(&q_[c], XMQuaternionNormalize(XMQuaternionSlerp(XMLoadFloat4(&q_[c]), held, weight)));
        }
    }
    forward();
}

void Fit::drive(int which, const Vec3& goalPlace, float weight, float give, bool bounded, bool step) {
    if (which < 0 || which >= spCount || weight <= 0.f) return;
    weight = (std::min)(weight, 1.f);
    const auto goal = load(goalPlace);
    const auto here = [&] { return load(spot(which).centre); };
    // Arms and legs are carried, within their joints' range.
    const bool limbSpot = armOf(which) >= 0 || (which >= spLThigh && which <= spRFoot);
    if (limbSpot) {
        carry(which, XMVectorLerp(here(), goal, weight), give, bounded);
        if (which == spLHand || which == spRHand || which == spLWrist || which == spRWrist || which == spLFoot || which == spRFoot ||
            which == spLAnkle || which == spRAnkle)
            return;
        // A knee or an elbow still short of a goal too far from the hip or shoulder: the body leans or steps for it.
        if (step) shift(XMVectorMultiply(XMVectorLerp(here(), goal, weight) - here(), XMVectorSet(1.f, .5f, 1.f, 0.f)));
        return;
    }
    const bool left = leftSide(which);
    const auto behind = XMVector3Rotate(XMVectorSet(0, -.3f, 1, 0), turnOf(sSpine2));
    const auto ahead = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turnOf(sPelvis));
    const auto keepTurn = [&](int slot, auto&& move) {
        const auto keep = XMLoadFloat4(&q_[binding_->at[slot]]);
        move();
        turnSlot(slot, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[slot]])), keep));
    };
    switch (which) {
    case spLHand: case spRHand:
        reach(which == spRHand ? 1 : 0, goalPlace, weight);
        break;
    case spLWrist: case spRWrist: {
        const int arm = left ? sLUpperArm : sRUpperArm;
        limb(arm, at(arm + 2) + (goal - here()), weight, behind);
        break;
    }
    case spLUpperArm: case spRUpperArm: case spLElbow: case spRElbow: case spLForearm: case spRForearm: {
        const int arm = left ? sLUpperArm : sRUpperArm;
        // Turning the arm keeps the spot's distance from the shoulder; the collarbone and spine make up the rest.
        keepTurn(arm + 2, [&] {
            aim(arm, here(), goal, weight, 1.4f);
            aim(left ? sLClavicle : sRClavicle, here(), goal, weight, .35f);
            aim(sSpine2, here(), goal, weight, .25f);
            aim(arm, here(), goal, weight, 1.4f);
        });
        break;
    }
    case spLShoulder: case spRShoulder: {
        const int clavicle = left ? sLClavicle : sRClavicle;
        aim(clavicle, here(), goal, weight, .35f);
        aim(sSpine2, here(), goal, weight, .3f);
        aim(sSpine1, here(), goal, weight, .25f);
        break;
    }
    case spLFoot: case spRFoot: case spLAnkle: case spRAnkle: {
        const int thigh = left ? sLThigh : sRThigh;
        limb(thigh, at(thigh + 2) + (goal - here()), weight, ahead);
        break;
    }
    case spLThigh: case spRThigh: case spLKnee: case spRKnee: case spLCalf: case spRCalf: {
        const int thigh = left ? sLThigh : sRThigh;
        keepTurn(thigh + 2, [&] { aim(thigh, here(), goal, weight, 1.2f); });
        break;
    }
    case spHead: case spNeck:
        aim(sNeck, here(), goal, weight, .55f);
        aim(sSpine2, here(), goal, weight, .3f);
        aim(sSpine1, here(), goal, weight, .2f);
        break;
    case spChest: case spLBreast: case spRBreast: case spBack:
        aim(sSpine1, here(), goal, weight, .3f);
        aim(sSpine, here(), goal, weight, .25f);
        break;
    default:
        // Hips, belly and buttocks: the whole body comes.
        if (step) shift((goal - here()) * weight);
        return;
    }
    // What turning cannot reach - a knee further from its hip, a chest further from the waist - the body leans or steps
    // for: across the floor fully, up and down by half, so feet leave the floor only as much as a person's would.
    if (which != spLHand && which != spRHand && which != spLWrist && which != spRWrist && which != spLFoot && which != spRFoot &&
        which != spLAnkle && which != spRAnkle)
        if (step) shift(XMVectorMultiply((goal - here()) * weight, XMVectorSet(1.f, .5f, 1.f, 0.f)));
}

void Fit::solve(const MotionSample& sample, float sourceLeg, const std::array<Vec3, sCount>& sourceRest, const FitOptions& options) {
    const auto& bones = binding_->rig->bones;
    const float s = scale_ = leg_ / (std::max)(1e-4f, sourceLeg);
    given_.fill(0.f);
    startSwing_.fill(-1.f);
    // The animation's pose a hold goes by is this frame's, noted after the solve; a solve has none.
    startLocal_.clear();
    // Turns first: every joint takes the source's turn away from the common stance.
    const auto bodyTurn = sample.has[sPelvis] ? load(sample.turn[sPelvis]) : XMQuaternionIdentity();
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int slot = binding_->slot[c], parent = binding_->parent[c];
        if (slot >= 0 && sample.has[slot]) {
            XMStoreFloat4(&q_[c], XMQuaternionMultiply(load(binding_->reference[c]), load(sample.turn[slot])));
        } else if (binding_->core[c] == binding_->root) {
            XMStoreFloat4(&q_[c], XMQuaternionMultiply(load(binding_->reference[c]), bodyTurn));
        } else {
            // Fingers the source lacks keep the game's; joints between keep their rest.
            const auto local = slot >= sFingers ? XMLoadFloat4(&rest_[c]) : load(bones[binding_->core[c]].bind);
            XMStoreFloat4(&q_[c], parent < 0 ? local : XMQuaternionMultiply(local, XMLoadFloat4(&q_[parent])));
        }
    }
    rootPlace_ = {};
    forward();
    // Standing hips stand at this body's own height; the nearer the source's come to the floor, the more the height
    // scales plainly, so lying down lies down.
    const float sourcePelvisRest = (std::max)(.1f * sourceLeg, sourceRest[sPelvis][1]);
    const auto hips = load(sample.place[sPelvis]);
    const float standing = smooth(XMVectorGetY(hips) / sourcePelvisRest);
    const auto wanted = XMVectorSet(XMVectorGetX(hips) * s,
        XMVectorGetY(hips) * s + (pelvisRest_ - sourcePelvisRest * s) * standing, XMVectorGetZ(hips) * s, 0);
    shift(wanted - at(sPelvis));

    const auto sourcePoint = [&](const Support& support) {
        const bool toe = support.sole == 2;
        const float drop = support.sole ? -sourceRest[support.slot][1] : 0.f;
        (void)toe;
        return load(sample.place[support.slot]) + XMVector3Rotate(
            XMVectorSet(support.x * sourceLeg, drop, support.z * sourceLeg, 0), load(sample.turn[support.slot]));
    };
    const auto point = [&](const Support& support) {
        const int side = support.slot == sRFoot || support.slot == sRToe ? 1 : 0;
        const float drop = support.sole == 1 ? -ankle_[side] : support.sole == 2 ? -toe_[side] : 0.f;
        return at(support.slot) + XMVector3Rotate(XMVectorSet(support.x * leg_, drop, support.z * leg_, 0), turnOf(support.slot));
    };
    // A wider or narrower stance than the source's hips belongs to the body, not to the dance.
    const auto stance = [&](int slot) {
        const int limb = slot >= sRThigh ? sRThigh : sLThigh;
        const auto here = at(limb) - at(sPelvis), there = (load(sample.place[limb]) - load(sample.place[sPelvis])) * s;
        return XMVectorSetY(here - there, 0.f);
    };
    constexpr std::size_t count = std::size(supports);
    std::array<float, count> weight{};
    std::array<XMVECTOR, count> goal{};
    if (options.floor) {
        auto pull = XMVectorZero();
        float total = 0.f;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& support = supports[i];
            const bool has = support.slot < sFingers && sample.has[support.slot];
            if (!has && !(support.sole == 2 && sample.has[support.slot - 1])) continue;
            const auto from = sourcePoint(support);
            const float clearance = XMVectorGetY(from) - support.radius * sourceLeg;
            weight[i] = smooth(1.f - clearance / (.07f * sourceLeg));
            auto to = from * s;
            if (support.slot >= sLThigh) to += stance(support.slot);
            goal[i] = XMVectorSetY(to, (std::max)(clearance * s, -.01f * leg_) + support.radius * leg_);
            if (weight[i] <= 0.f) continue;
            pull += (goal[i] - point(support)) * weight[i];
            total += weight[i];
        }
        if (total > 1e-3f) shift(pull / total * (std::min)(1.f, total));
        // The trunk and knees never sink below the floor further than the source's do.
        float rise = 0.f;
        for (std::size_t i = 6; i < count; ++i) {
            const auto& support = supports[i];
            if (support.slot == sLForearm || support.slot == sRForearm || !sample.has[support.slot]) continue;
            const float authored = (XMVectorGetY(sourcePoint(support)) - support.radius * sourceLeg) * s;
            rise = (std::max)(rise, (std::min)(authored, 0.f) - (XMVectorGetY(point(support)) - support.radius * leg_));
        }
        if (rise > 0.f) shift(XMVectorSet(0, rise, 0, 0));
    }
    if (options.lift != 0.f) shift(XMVectorSet(0, options.lift, 0, 0));
    const auto lift = XMVectorSet(0, options.lift, 0, 0);

    const auto ahead = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), bodyTurn);
    for (int side = 0; side < 2 && options.floor; ++side) {
        const std::size_t heel = side, toe = 2 + side;
        const float total = weight[heel] + weight[toe];
        auto change = XMVectorZero();
        float strength = 0.f;
        if (total > 1e-3f) {
            change = ((goal[heel] + lift - point(supports[heel])) * weight[heel] +
                      (goal[toe] + lift - point(supports[toe])) * weight[toe]) / total;
            strength = (std::min)(1.f, total);
        }
        const int ankle = side ? sRFoot : sLFoot;
        if (strength > 0.f) limb(ankle - 2, at(ankle) + change, strength, ahead);
        // Whatever the legs do, soles stay above the ground.
        const float low = (std::min)(XMVectorGetY(point(supports[heel])), XMVectorGetY(point(supports[toe]))) - options.lift;
        if (low < -.004f) limb(ankle - 2, at(ankle) + XMVectorSet(0, -low, 0, 0), 1.f, ahead);
    }

    if (options.clearance && sample.has[sLThigh] && sample.has[sRThigh]) {
        // Thighs fuller than the source's part as much as they need.
        const auto left = part(pLThigh), right = part(pRThigh);
        const auto sourceLeft = sourcePart(pLThigh, sample, sourceLeg), sourceRight = sourcePart(pRThigh, sample, sourceLeg);
        const auto middle = [](const Part& p) { return XMVectorLerp(p.a, p.b, .55f); };
        const float have = length(middle(*left) - middle(*right)) - left->rx - right->rx;
        const float authored = (length(middle(*sourceLeft) - middle(*sourceRight)) - sourceLeft->rx - sourceRight->rx) * s;
        const float need = std::clamp((std::min)(authored, 0.f) - have, 0.f, .12f * leg_) * .5f;
        if (need > .002f) {
            const auto across = XMVector3Normalize(middle(*left) - middle(*right));
            for (int side = 0; side < 2; ++side) {
                const int first = side ? sRThigh : sLThigh;
                const auto out = side ? -across : across;
                const auto foot = at(first + 2);
                const auto keep = XMLoadFloat4(&q_[binding_->at[first + 2]]);
                const auto thigh = at(first + 1) - at(first);
                turnSlot(first, arc(thigh, thigh + out * (need / .55f)));
                turnSlot(first + 2, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[first + 2]])), keep));
                const float planted = (std::min)(1.f, weight[side] + weight[2 + side]);
                // A planted foot follows by half, as a person widens a stance; a free one swings with the thigh.
                if (planted > 0.f) limb(first, XMVectorLerp(foot, at(first + 2), .5f) * XMVectorSet(1, 0, 1, 0) +
                                                XMVectorSet(0, XMVectorGetY(foot), 0, 0), planted, ahead);
            }
        }
    }

    for (int side = 0; side < 2; ++side) {
        const int hand = side ? sRHand : sLHand, arm = hand - 2;
        if (!sample.has[arm] || !sample.has[hand]) continue;
        const auto from = sourcePalm(sample, sourceLeg, side);
        const std::size_t floor = 4 + side;
        auto change = XMVectorZero();
        float strength = 0.f;
        if (options.floor && weight[floor] > 0.f) {
            change = (goal[floor] + lift - point(supports[floor])) * weight[floor];
            strength = weight[floor];
        }
        if (options.contacts) {
            Touch touch;
            touch.gap = std::numeric_limits<float>::infinity();
            for (int index = 0; index < pCount; ++index) {
                if (index == (side ? pRUpperArm : pLUpperArm) || index == (side ? pRForearm : pLForearm) || index == (side ? pRHand : pLHand)) continue;
                const auto shape = sourcePart(index, sample, sourceLeg);
                if (!shape) continue;
                float along = 0.f;
                XMVECTOR out;
                const float g = gap(*shape, load(from), &along, &out);
                if (g < touch.gap) touch = {index, along, storeVec(XMVector3InverseRotate(out, shape->turn)), g};
            }
            if (touch.part >= 0) {
                float close = smooth(1.f - (touch.gap - .02f * sourceLeg) / (.13f * sourceLeg));
                // Two hands meeting each go half way.
                if (touch.part == pLHand || touch.part == pRHand) close *= .5f;
                if (close > 0.f) {
                    const auto spot = touchPoint(touch, (std::max)(touch.gap, -.01f * sourceLeg) * s);
                    change += (load(spot) - load(palm(side))) * close;
                    strength += close;
                }
            }
        }
        if (strength > 1e-3f) reach(side, storeVec(load(palm(side)) + change / strength), (std::min)(1.f, strength));

        if (options.floor) {
            // Hands and elbows stay above the floor too. The wrist lifts with the palm; an elbow swings up about the
            // line from shoulder to wrist and, when that is not enough, the hand comes up with it.
            const float palmLow = XMVectorGetY(point(supports[floor])) - supports[floor].radius * leg_ - options.lift;
            if (palmLow < -.004f) reach(side, storeVec(load(palm(side)) + XMVectorSet(0, -palmLow, 0, 0)), 1.f);
            const auto elbowLow = [&] { return XMVectorGetY(at(arm + 1)) - .04f * leg_ - options.lift; };
            if (elbowLow() < -.004f) {
                const auto axis = at(hand) - at(arm), lever = at(arm + 1) - at(arm);
                float best = 0.f, height = XMVectorGetY(at(arm + 1));
                for (int step = 1; step <= 12 && height < .04f * leg_ + options.lift; ++step)
                    for (const float sign : {1.f, -1.f}) {
                        const float y = XMVectorGetY(at(arm) + XMVector3Rotate(lever, XMQuaternionRotationAxis(axis, sign * step * .12f)));
                        if (y > height + .001f) {
                            height = y;
                            best = sign * step * .12f;
                        }
                    }
                if (best != 0.f && length(axis) > 1e-3f) {
                    const auto keep = XMLoadFloat4(&q_[binding_->at[hand]]);
                    turnSlot(arm, XMQuaternionRotationAxis(axis, best));
                    turnSlot(hand, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[hand]])), keep));
                }
                const float left = elbowLow();
                if (left < -.004f) {
                    const auto lower = at(arm + 1) - at(arm);
                    turnSlot(arm, arc(lower, lower + XMVectorSet(0, -left, 0, 0)));
                }
            }
        }
        if (!options.clearance) continue;
        // Never deeper in the body than the source is.
        for (const int index : {pHips, pChest, pHead, side ? pLThigh : pRThigh, side ? pRThigh : pLThigh}) {
            const auto here = part(index), there = sourcePart(index, sample, sourceLeg);
            if (!here || !there) continue;
            XMVECTOR out;
            const float now = gap(*here, load(palm(side)), nullptr, &out), authored = gap(*there, load(from)) * s;
            const float need = (std::min)(authored, 0.f) - now;
            if (need > .003f) reach(side, storeVec(load(palm(side)) + out * (std::min)(need, .15f * leg_)), 1.f);
        }
        // The elbow swings out about the shoulder-to-wrist line when it sinks into the ribs.
        const auto chest = part(pChest);
        const auto sourceChest = sourcePart(pChest, sample, sourceLeg);
        const float elbowAuthored = (std::min)(gap(*sourceChest, load(sample.place[arm + 1])) * s, 0.f);
        const auto sunk = [&] { return elbowAuthored - gap(*chest, at(arm + 1)) ; };
        if (sunk() > .004f && chest) {
            const auto axis = at(hand) - at(arm);
            const auto lever = at(arm + 1) - at(arm);
            if (length(axis) > 1e-3f) {
                float best = 0.f, bestDepth = sunk();
                for (int step = 1; step <= 10 && bestDepth > .002f; ++step)
                    for (const float sign : {1.f, -1.f}) {
                        const float angle = sign * step * .11f;
                        const auto elbow = at(arm) + XMVector3Rotate(lever, XMQuaternionRotationAxis(axis, angle));
                        const float depth = elbowAuthored - gap(*chest, elbow);
                        if (depth < bestDepth - .001f) {
                            bestDepth = depth;
                            best = angle;
                        }
                    }
                if (best != 0.f) {
                    const auto keep = XMLoadFloat4(&q_[binding_->at[hand]]);
                    turnSlot(arm, XMQuaternionRotationAxis(axis, best));
                    turnSlot(hand, XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&q_[binding_->at[hand]])), keep));
                }
            }
        }
    }
}

void Fit::finish(Output& out) const {
    out.joints.clear();
    out.root = binding_->root;
    for (std::size_t c = 0; c < q_.size(); ++c) {
        const int bone = binding_->core[c], parent = binding_->parent[c];
        const auto turn = XMLoadFloat4(&q_[c]);
        if (bone == binding_->root) {
            out.rootTurn = storeQuat(turn);
            out.rootPlace = {rootPlace_.x, rootPlace_.y, rootPlace_.z};
            continue;
        }
        if (binding_->slot[c] < 0) continue;
        out.joints.push_back({bone, storeQuat(parent < 0 ? turn : XMQuaternionMultiply(turn, XMQuaternionInverse(XMLoadFloat4(&q_[parent])))),
                              storeVec(XMLoadFloat3(&offset_[c])), parent >= 0});
    }
    for (int slot = 0; slot < sFingers; ++slot) out.place[slot] = storeVec(at(slot));
}

float Fit::lowest() const {
    float low = std::numeric_limits<float>::infinity();
    for (const auto& support : supports) {
        const int side = support.slot == sRFoot || support.slot == sRToe ? 1 : 0;
        const float drop = support.sole == 1 ? -ankle_[side] : support.sole == 2 ? -toe_[side] : 0.f;
        const auto p = at(support.slot) + XMVector3Rotate(XMVectorSet(support.x * leg_, drop, support.z * leg_, 0), turnOf(support.slot));
        low = (std::min)(low, XMVectorGetY(p) - support.radius * leg_);
    }
    return low;
}

Vec3 Fit::place(int slot) const { return storeVec(at(slot)); }

}
