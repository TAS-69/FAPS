#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>  // RegGetValueW: where Skyrim Special Edition is installed
#pragma comment(lib, "advapi32.lib")
#include "motion.h"

#include "hkx.h"
#include "mmd.h"
#include "../vendor/ufbx/ufbx.h"
#define CGLTF_IMPLEMENTATION
#include "../vendor/cgltf/cgltf.h"

#include <DirectXMath.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <mutex>
#include <numeric>
#include <stdexcept>

namespace faps {
namespace {
using namespace DirectX;
constexpr auto fileLimit = std::size_t{192} * 1024 * 1024;
constexpr std::size_t nodeLimit = 32768;
constexpr unsigned takeLimit = 64;
constexpr auto none = static_cast<std::size_t>(-1);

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
bool finite(FXMVECTOR v) { return !XMVector4IsNaN(v) && !XMVector4IsInfinite(v); }

// ---- A skeleton as a file describes it -------------------------------------------------

struct Joint {
    std::string name;
    std::size_t parent = none;
    XMMATRIX rest = XMMatrixIdentity();  // relative to the parent
    int priority = 0;                    // skinned or marked bones win over controls of the same name
};

struct Scene {
    std::vector<Joint> joints;
    std::vector<std::size_t> ordered;  // parents first
    std::vector<XMMATRIX> restWorld, world;
};

struct Body {
    std::size_t hips = none;
    std::array<std::size_t, sCount> joint{};
    XMMATRIX facing = XMMatrixIdentity();  // rows: the body's left, up and back in file space
    float leg = 0.f, floor = 0.f;
    std::string label;
};

XMMATRIX rotationOf(const XMMATRIX& matrix) {
    // Axes rather than a decomposition, so a mirrored or sheared armature still gives a clean turn.
    const auto x = XMVector3Normalize(matrix.r[0]);
    const auto z = XMVector3Normalize(XMVector3Cross(x, matrix.r[1]));
    if (!finite(x) || !finite(z) || XMVectorGetX(XMVector3LengthSq(z)) < .5f)
        throw std::runtime_error("A source joint has a collapsed transform.");
    return {XMVectorSetW(x, 0), XMVectorSetW(XMVector3Cross(z, x), 0), XMVectorSetW(z, 0), XMVectorSet(0, 0, 0, 1)};
}

void order(Scene& scene) {
    const auto count = scene.joints.size();
    if (!count || count > nodeLimit) throw std::runtime_error("The file's skeleton is empty or too large.");
    scene.restWorld.resize(count);
    scene.world.resize(count);
    std::vector<unsigned char> marks(count);
    const std::function<void(std::size_t, unsigned)> visit = [&](std::size_t i, unsigned depth) {
        if (depth > 256 || marks[i] == 1) throw std::runtime_error("The file's skeleton hierarchy is invalid.");
        if (marks[i] == 2) return;
        marks[i] = 1;
        const auto& joint = scene.joints[i];
        if (joint.parent != none) visit(joint.parent, depth + 1);
        scene.restWorld[i] = joint.parent == none ? joint.rest : joint.rest * scene.restWorld[joint.parent];
        marks[i] = 2;
        scene.ordered.push_back(i);
    };
    for (std::size_t i = 0; i < count; ++i) visit(i, 0);
}

XMVECTOR restAt(const Scene& scene, std::size_t joint) { return scene.restWorld[joint].r[3]; }

// Reads one body under `hips`; false when it is not a humanoid.
bool readBody(const Scene& scene, std::size_t hips, Body& body) {
    body.hips = hips;
    body.joint.fill(none);
    std::vector<bool> below(scene.joints.size());
    const auto under = [&](std::size_t top) {
        for (const auto i : scene.ordered)
            below[i] = i == top || (scene.joints[i].parent != none && below[scene.joints[i].parent]);
    };
    under(hips);
    // Some skeletons hang the spine beside the pelvis, both under a centre of mass (Skyrim's NPC COM): then the body is
    // everything under that centre.
    const auto trunk = [&] {
        for (std::size_t i = 0; i < scene.joints.size(); ++i)
            if (below[i] && i != hips) {
                const int slot = slotOf(scene.joints[i].name);
                if (slot == sSpine || slot == sSpine1 || slot == sSpine2 || slot == sNeck || slot == sHead) return true;
            }
        return false;
    };
    if (!trunk() && scene.joints[hips].parent != none) {
        under(scene.joints[hips].parent);
        if (!trunk()) under(hips);
    }
    bool plain = false, third = false;
    for (std::size_t i = 0; i < scene.joints.size(); ++i) {
        if (!below[i]) continue;
        const auto numbered = slotOf(scene.joints[i].name, true), usual = slotOf(scene.joints[i].name, false);
        plain |= usual == sSpine && numbered != sSpine;
        third |= numbered == sSpine2;
    }
    const bool numberedSpine = third && !plain;
    // A Rigify body: its deform bones alone (its controls are named like body parts too).
    const bool rigify = rigifyDeform(scene.joints[hips].name);
    const auto assign = [&] {
        body.joint.fill(none);
        for (const auto i : scene.ordered) {
            if (!below[i] || (rigify && !rigifyDeform(scene.joints[i].name))) continue;
            const int slot = i == hips ? int(sPelvis) : slotOf(scene.joints[i].name, numberedSpine);
            if (slot < 0 || (slot == sPelvis && i != hips)) continue;
            auto& held = body.joint[slot];
            // The joint nearest the hips wins among equals: twist and end bones sit below.
            if (held == none || scene.joints[i].priority > scene.joints[held].priority) held = i;
        }
    };
    const auto has = [&](int slot) { return body.joint[slot] != none; };
    const auto limbs = [&] {
        return std::pair{has(sLThigh) && has(sLCalf) && has(sRThigh) && has(sRCalf), has(sLUpperArm) && has(sRUpperArm)};
    };
    assign();
    // Rigify's exports hang the limbs off its helper bones (ORG-, MCH-), beside the hips rather than under them: its
    // body is as far up its armature as its arms and legs are.
    if (rigify)
        for (auto top = scene.joints[hips].parent; top != none; top = scene.joints[top].parent) {
            if (const auto [l, a] = limbs(); l && a) break;
            under(top);
            assign();
        }
    const auto [legs, arms] = limbs();
    if (!legs && !arms) return false;

    auto left = XMVectorSet(1, 0, 0, 0);
    for (const auto& [l, r] : {std::pair{sLThigh, sRThigh}, std::pair{sLUpperArm, sRUpperArm}}) {
        if (!has(l) || !has(r)) continue;
        const auto width = XMVectorSetY(restAt(scene, body.joint[l]) - restAt(scene, body.joint[r]), 0.f);
        if (XMVectorGetX(XMVector3LengthSq(width)) < 1e-10f) continue;
        left = XMVector3Normalize(width);
        break;
    }
    // Files are right-handed with y up, so left x up is forward. A toe pointing the other way means the file is
    // mirrored; turns convert by conjugation, so a mirrored basis is fine.
    const auto up = XMVectorSet(0, 1, 0, 0);
    const auto ahead = XMVector3Cross(left, up);
    float toes = 0.f;
    for (const auto& [foot, toe] : {std::pair{sLFoot, sLToe}, std::pair{sRFoot, sRToe}}) {
        if (!has(foot) || !has(toe)) continue;
        const auto reach = XMVectorSetY(restAt(scene, body.joint[toe]) - restAt(scene, body.joint[foot]), 0.f);
        if (XMVectorGetX(XMVector3LengthSq(reach)) > 1e-10f)
            toes += XMVectorGetX(XMVector3Dot(XMVector3Normalize(reach), ahead));
    }
    const auto back = toes < -.35f ? ahead : -ahead;
    body.facing = {left, up, XMVectorSetW(back, 0), XMVectorSet(0, 0, 0, 1)};

    const auto span = [&](int a, int b) {
        return has(a) && has(b) ? XMVectorGetX(XMVector3Length(restAt(scene, body.joint[a]) - restAt(scene, body.joint[b]))) : 0.f;
    };
    body.leg = has(sLFoot) ? span(sLThigh, sLCalf) + span(sLCalf, sLFoot) : 0.f;
    if (body.leg < 1e-4f && has(sRFoot)) body.leg = span(sRThigh, sRCalf) + span(sRCalf, sRFoot);
    if (body.leg < 1e-4f) body.leg = (span(sLUpperArm, sLForearm) + span(sLForearm, sLHand)) * 1.6f;
    if (body.leg < 1e-4f) return false;
    // The rest pose's ground: just under the toes, or an ankle's height under the ankles.
    float floor = std::numeric_limits<float>::infinity();
    for (const int slot : {sLToe, sRToe})
        if (has(slot)) floor = (std::min)(floor, XMVectorGetY(restAt(scene, body.joint[slot])) - .025f * body.leg);
    for (const int slot : {sLFoot, sRFoot})
        if (has(slot)) floor = (std::min)(floor, XMVectorGetY(restAt(scene, body.joint[slot])) - .085f * body.leg);
    body.floor = std::isfinite(floor) ? floor : XMVectorGetY(restAt(scene, hips)) - body.leg * 1.1f;
    for (auto root = hips; root != none; root = scene.joints[root].parent)
        if (scene.joints[root].parent != none || root == hips) body.label = scene.joints[root].name;
    return true;
}

std::vector<Body> findBodies(const Scene& scene) {
    std::vector<std::size_t> hips;
    for (const auto i : scene.ordered) {
        if (slotOf(scene.joints[i].name) != sPelvis) continue;
        bool nested = false;
        for (auto p = scene.joints[i].parent; p != none && !nested; p = scene.joints[p].parent)
            nested = std::find(hips.begin(), hips.end(), p) != hips.end();
        if (!nested) hips.push_back(i);
    }
    // In a Rigify export its "hips" control is a hips too: the deform bones are the body.
    if (std::any_of(hips.begin(), hips.end(), [&](std::size_t i) { return rigifyDeform(scene.joints[i].name); }))
        hips.erase(std::remove_if(hips.begin(), hips.end(), [&](std::size_t i) { return !rigifyDeform(scene.joints[i].name); }), hips.end());
    std::vector<Body> bodies;
    for (const auto i : hips) {
        Body body;
        if (readBody(scene, i, body)) bodies.push_back(body);
    }
    if (bodies.empty())
        throw std::runtime_error("No humanoid skeleton was found. Export the deform bones with recognisable names.");
    return bodies;
}

XMVECTOR shortestArc(FXMVECTOR from, FXMVECTOR to) {
    const auto a = XMVector3Normalize(from), b = XMVector3Normalize(to);
    const float d = XMVectorGetX(XMVector3Dot(a, b));
    if (d < -.9999f) {
        auto axis = XMVector3Cross(a, XMVectorSet(0, 1, 0, 0));
        if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-6f) axis = XMVector3Cross(a, XMVectorSet(1, 0, 0, 0));
        return XMQuaternionRotationAxis(axis, XM_PI);
    }
    const auto cross = XMVector3Cross(a, b);
    return XMQuaternionNormalize(XMVectorSetW(cross, 1.f + d));
}

// The turn carrying the frame (direction, hint) onto another.
XMVECTOR frameArc(FXMVECTOR fromDirection, FXMVECTOR fromHint, FXMVECTOR toDirection, GXMVECTOR toHint) {
    const auto frame = [](FXMVECTOR direction, FXMVECTOR hint) {
        const auto x = XMVector3Normalize(direction);
        const auto z = XMVector3Normalize(XMVector3Cross(x, hint));
        return XMMATRIX(XMVectorSetW(x, 0), XMVectorSetW(XMVector3Cross(z, x), 0), XMVectorSetW(z, 0), XMVectorSet(0, 0, 0, 1));
    };
    return XMQuaternionRotationMatrix(XMMatrixTranspose(frame(fromDirection, fromHint)) * frame(toDirection, toHint));
}

// Fills joints a skeleton lacks from its neighbours, so every body slot has a place.
void fillPlaces(const std::array<bool, sCount>& has, Vec3* place, float leg) {
    const auto set = [&](int slot, FXMVECTOR value) { if (!has[slot]) place[slot] = storeVec(value); };
    const auto at = [&](int slot) { return load(place[slot]); };
    const auto up = XMVectorSet(0, 1, 0, 0);
    const auto hips = has[sPelvis] ? at(sPelvis) : XMVectorSet(0, leg * 1.1f, 0, 0);
    set(sPelvis, hips);
    const auto shoulders = has[sLUpperArm] && has[sRUpperArm] ? (at(sLUpperArm) + at(sRUpperArm)) * .5f : hips + up * (leg * .6f);
    set(sNeck, has[sHead] ? XMVectorLerp(shoulders, at(sHead), .4f) : shoulders + up * (leg * .05f));
    set(sHead, at(sNeck) + up * (leg * .1f));
    set(sSpine, XMVectorLerp(hips, at(sNeck), .18f));
    set(sSpine1, XMVectorLerp(at(sSpine), at(sNeck), .35f));
    set(sSpine2, XMVectorLerp(at(sSpine), at(sNeck), .65f));
    for (int side = 0; side < 2; ++side) {
        const int arm = side ? sRClavicle : sLClavicle, limb = side ? sRThigh : sLThigh;
        const auto across = XMVectorSet(side ? -1.f : 1.f, 0, 0, 0);
        set(arm + 1, at(sSpine2) + across * (leg * .2f));
        set(arm, XMVectorLerp(at(sSpine2), at(arm + 1), .3f));
        set(arm + 2, at(arm + 1) + across * (leg * .33f));
        set(arm + 3, at(arm + 2) + (at(arm + 2) - at(arm + 1)) * .95f);
        set(limb, at(sPelvis) + across * (leg * .11f));
        set(limb + 1, at(limb) - up * (leg * .5f));
        set(limb + 2, at(limb + 1) - up * (leg * .5f));
        set(limb + 3, at(limb + 2) + XMVectorSet(0, -.06f * leg, -.15f * leg, 0));
    }
}

// Bakes one body over one take.
template<class Evaluate>
std::shared_ptr<Motion> bake(std::string name, double begin, double end, Scene& scene, const Body& body,
                             const Evaluate& evaluate) {
    if (!std::isfinite(begin) || !std::isfinite(end) || end < begin || end - begin > 1800.)
        throw std::runtime_error("An animation is longer than 30 minutes or has invalid times.");
    auto motion = std::make_shared<Motion>();
    const double length = end - begin;
    // Long clips sample at 30 a second; the sampling is interpolated either way.
    const double rate = length > 150. ? 30. : 60.;
    const auto intervals = static_cast<unsigned>((std::max)(1., std::ceil(length * rate - 1e-6)));
    motion->name = std::move(name);
    motion->frames = length > 0. ? intervals + 1 : 1;
    motion->fps = length > 0. ? static_cast<float>(intervals / length) : 30.f;
    const auto toBody = XMMatrixTranspose(body.facing);
    const auto ahead = XMVector3TransformNormal(XMVectorSet(0, 0, -1, 0), body.facing);
    // Files are right-handed and the game is left-handed; the shared space flips z.
    motion->yaw = std::atan2(-XMVectorGetX(ahead), XMVectorGetZ(ahead));

    motion->column.fill(-1);
    for (int slot = 0; slot < sCount; ++slot) {
        motion->has[slot] = body.joint[slot] != none;
        if (motion->has[slot]) motion->column[slot] = motion->columns++;
    }
    const auto inBody = [&](FXMVECTOR place) { return XMVector3TransformNormal(XMVectorSetW(place, 0), toBody); };
    std::array<XMVECTOR, sCount> reference{};
    {
        const auto center = inBody(restAt(scene, body.hips));
        for (int slot = 0; slot < sCount; ++slot)
            if (motion->has[slot]) {
                auto place = inBody(restAt(scene, body.joint[slot])) - XMVectorSetY(center, 0.f);
                motion->rest[slot] = storeVec(place - XMVectorSet(0, body.floor, 0, 0));
            }
        fillPlaces(motion->has, motion->rest.data(), body.leg);
        const auto align = referenceStance(motion->has, motion->rest);
        for (int slot = 0; slot < sCount; ++slot) {
            if (!motion->has[slot]) continue;
            const auto rest = XMQuaternionRotationMatrix(body.facing * rotationOf(scene.restWorld[body.joint[slot]]) * toBody);
            reference[slot] = XMQuaternionInverse(XMQuaternionMultiply(rest, load(align[slot])));
        }
    }
    motion->leg = body.leg;
    motion->turns.reserve(std::size_t(motion->frames) * motion->columns);
    motion->places.reserve(std::size_t(motion->frames) * sFingers);
    std::vector<float> lows;
    for (unsigned frame = 0; frame < motion->frames; ++frame) {
        evaluate(motion->frames > 1 ? begin + length * frame / intervals : begin);
        std::array<Vec3, sFingers> places{};
        for (int slot = 0; slot < sCount; ++slot) {
            if (!motion->has[slot]) continue;
            const auto& world = scene.world[body.joint[slot]];
            const auto turn = XMQuaternionRotationMatrix(body.facing * rotationOf(world) * toBody);
            auto relative = XMQuaternionMultiply(reference[slot], turn);
            if (!finite(relative) || !finite(world.r[3])) throw std::runtime_error("The animation holds invalid values.");
            // Neighbouring samples keep one hemisphere, so interpolation never takes the long way.
            if (frame) {
                const auto& before = motion->turns[motion->turns.size() - motion->columns];
                if (XMVectorGetX(XMVector4Dot(relative, XMVectorSet(before[0], before[1], before[2], before[3]))) < 0.f)
                    relative = -relative;
            }
            motion->turns.push_back(storeQuat(relative));
            if (slot < sFingers) places[slot] = storeVec(inBody(world.r[3]));
        }
        fillPlaces(motion->has, places.data(), body.leg);
        const float leg = body.leg;
        float low = std::numeric_limits<float>::infinity();
        for (int side = 0; side < 2; ++side) {
            const int limb = side ? sRThigh : sLThigh, arm = side ? sRClavicle : sLClavicle;
            low = (std::min)({low, places[limb + 2][1] - .085f * leg, places[limb + 3][1] - .025f * leg,
                              places[limb + 1][1] - .065f * leg, places[arm + 3][1] - .035f * leg, places[arm + 2][1] - .05f * leg});
        }
        low = (std::min)({low, places[sPelvis][1] - .15f * leg, places[sHead][1] - .12f * leg});
        lows.push_back(low);
        motion->places.insert(motion->places.end(), places.begin(), places.end());
    }
    // The file's floor is wherever the body rests when it rests, unless it plays wholly above the ground (a bed, a
    // jump): then the rest stance's floor stands.
    const auto rank = lows.begin() + static_cast<std::ptrdiff_t>(lows.size() / 50);
    std::nth_element(lows.begin(), rank, lows.end());
    const float seen = *rank;
    const float floor = seen < body.floor + .25f * body.leg ? seen : body.floor;
    for (auto& place : motion->places) place[1] -= floor;
    const auto flat = [&](unsigned frame) {
        const auto& p = motion->places[std::size_t(frame) * sFingers + sPelvis];
        return XMVectorSet(p[0], 0, p[2], 0);
    };
    float reach = 0.f;
    for (unsigned frame = 0; frame < motion->frames; ++frame)
        reach = (std::max)(reach, XMVectorGetX(XMVector3Length(flat(frame) - flat(0))));
    motion->travels = reach > .9f * body.leg;
    return motion;
}

void append(MotionFile& file, const std::string& take, Scene& scene, const std::vector<Body>& bodies, double begin,
            double end, const std::function<void(double)>& evaluate) {
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        auto name = take;
        if (bodies.size() > 1) name += (name.empty() ? "" : " - ") + (bodies[i].label.empty() ? "Character " + std::to_string(i + 1) : bodies[i].label);
        file.motions.push_back(bake(std::move(name), begin, end, scene, bodies[i], evaluate));
    }
    file.shared |= bodies.size() > 1;
}

// ---- FBX -------------------------------------------------------------------------------

XMMATRIX fbxMatrix(const ufbx_matrix& m) {
    XMMATRIX matrix;
    for (unsigned row = 0; row < 4; ++row)
        matrix.r[row] = XMVectorSet(float(m.cols[row].x), float(m.cols[row].y), float(m.cols[row].z), row == 3 ? 1.f : 0.f);
    return matrix;
}

// How far a rest pose is from a neutral stance: legs down, back upright, arms level with each other. Exports often
// rest in whatever frame was showing, so a file's candidate rests are compared and the most neutral one is used.
float restDistance(const Scene& scene, const std::vector<Body>& bodies) {
    float worst = 0.f;
    for (const auto& body : bodies) {
        float total = 0.f;
        const auto has = [&](int slot) { return body.joint[slot] != none; };
        const auto at = [&](int slot) { return restAt(scene, body.joint[slot]); };
        const auto away = [](FXMVECTOR d, FXMVECTOR wanted) {
            if (XMVectorGetX(XMVector3LengthSq(d)) < 1e-14f) return 1.f;
            return 1.f - XMVectorGetX(XMVector3Dot(XMVector3Normalize(d), wanted));
        };
        const auto up = XMVectorSet(0, 1, 0, 0);
        for (const auto& [a, b] : {std::pair{sLThigh, sLCalf}, std::pair{sLCalf, sLFoot}, std::pair{sRThigh, sRCalf}, std::pair{sRCalf, sRFoot}})
            if (has(a) && has(b)) total += away(at(b) - at(a), -up);
        const int top = has(sNeck) ? sNeck : sHead;
        if (has(sPelvis) && has(top)) total += 2.f * away(at(top) - at(sPelvis), up);
        if (has(sLUpperArm) && has(sRUpperArm) && has(sLForearm) && has(sRForearm)) {
            const auto mirror = [&](FXMVECTOR d) { return d - body.facing.r[0] * (2.f * XMVectorGetX(XMVector3Dot(d, body.facing.r[0]))); };
            const auto left = at(sLForearm) - at(sLUpperArm), right = at(sRForearm) - at(sRUpperArm);
            total += away(mirror(right), XMVector3Normalize(left));
        }
        worst = (std::max)(worst, total);
    }
    return worst;
}

// Keeps the most neutral of several rest poses (world matrices per joint).
void chooseRest(Scene& scene, std::vector<Body>& bodies, const std::vector<std::vector<XMMATRIX>>& candidates) {
    float best = bodies.empty() ? std::numeric_limits<float>::infinity() : restDistance(scene, bodies);
    for (const auto& candidate : candidates) {
        Scene trial = scene;
        trial.restWorld = candidate;
        try {
            auto found = findBodies(trial);
            if (!bodies.empty() && found.size() != bodies.size()) continue;
            const float distance = restDistance(trial, found);
            if (distance >= best - .02f) continue;
            best = distance;
            scene.restWorld = candidate;
            bodies = std::move(found);
        } catch (const std::runtime_error&) {
            // A candidate that collapses a joint is not a rest pose.
        }
    }
}

MotionFile loadFbx(const std::filesystem::path& path) {
    ufbx_load_opts options{};
    options.file_format = UFBX_FILE_FORMAT_FBX;
    options.ignore_embedded = true;
    options.node_depth_limit = 256;
    options.temp_allocator.memory_limit = fileLimit * 4;
    options.result_allocator.memory_limit = fileLimit * 4;
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0;
    options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_COMPENSATE;
    ufbx_error error{};
    const auto filename = path.u8string();
    const std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> source(
        ufbx_load_file(filename.c_str(), &options, &error), &ufbx_free_scene);
    if (!source)
        throw std::runtime_error(std::string("The FBX could not be read. ") + (error.description.data ? error.description.data : ""));
    if (source->nodes.count > nodeLimit || source->anim_stacks.count > takeLimit)
        throw std::runtime_error("The FBX holds too many nodes or takes.");
    if (!source->anim_stacks.count) throw std::runtime_error("The FBX holds no animation. Export it with baked animation.");
    Scene scene;
    scene.joints.resize(source->nodes.count);
    std::vector<const ufbx_node*> nodes(source->nodes.count);
    for (const auto* node : source->nodes) {
        nodes[node->typed_id] = node;
        scene.joints[node->typed_id] = {std::string(node->name.data, node->name.length),
            node->parent ? static_cast<std::size_t>(node->parent->typed_id) : none, fbxMatrix(node->node_to_parent), node->bone ? 2 : 0};
    }
    order(scene);
    auto bodies = findBodies(scene);
    std::vector<std::vector<XMMATRIX>> candidates;
    const auto fill = [&](std::vector<XMMATRIX> world, const std::vector<bool>& known, const std::vector<XMMATRIX>& locals) {
        for (const auto i : scene.ordered) {
            const auto parent = scene.joints[i].parent;
            if (!known[i]) world[i] = parent == none ? locals[i] : locals[i] * world[parent];
        }
        candidates.push_back(std::move(world));
    };
    std::vector<XMMATRIX> locals;
    for (const auto& joint : scene.joints) locals.push_back(joint.rest);
    if (source->skin_clusters.count) {
        // The skin's bind pose.
        auto world = scene.restWorld;
        std::vector<bool> known(scene.joints.size());
        for (const auto* cluster : source->skin_clusters) {
            if (!cluster->bone_node) continue;
            const auto id = cluster->bone_node->typed_id;
            world[id] = fbxMatrix(cluster->bind_to_world);
            known[id] = true;
        }
        fill(std::move(world), known, locals);
    }
    for (const auto* pose : source->poses) {
        if (!pose->is_bind_pose) continue;
        auto world = scene.restWorld;
        std::vector<bool> known(scene.joints.size());
        for (const auto& bone : pose->bone_poses) {
            if (!bone.bone_node) continue;
            world[bone.bone_node->typed_id] = fbxMatrix(bone.bone_to_world);
            known[bone.bone_node->typed_id] = true;
        }
        fill(std::move(world), known, locals);
    }
    {
        // Joint orientations alone: skeletons built with a T-pose stand in it when every joint is unturned.
        auto neutral = locals;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const auto* node = nodes[i];
            if (!node->bone || node->is_root) continue;
            auto transform = node->local_transform;
            const auto turn = [&](const char* name) {
                const auto degrees = ufbx_find_vec3(&node->props, name, ufbx_zero_vec3);
                return ufbx_euler_to_quat(degrees, UFBX_ROTATION_ORDER_XYZ);
            };
            auto post = turn("PostRotation");
            post.x = -post.x;
            post.y = -post.y;
            post.z = -post.z;
            transform.rotation = ufbx_quat_mul(turn("PreRotation"), post);
            neutral[i] = fbxMatrix(ufbx_transform_to_matrix(&transform));
        }
        fill(scene.restWorld, std::vector<bool>(scene.joints.size()), neutral);
    }
    chooseRest(scene, bodies, candidates);
    std::vector<bool> relevant(scene.joints.size());
    for (const auto& body : bodies)
        for (const auto joint : body.joint)
            for (auto i = joint; i != none && !relevant[i]; i = scene.joints[i].parent) relevant[i] = true;
    MotionFile file;
    for (const auto* stack : source->anim_stacks) {
        bool moves = false;
        for (const auto* layer : stack->layers)
            for (const auto& prop : layer->anim_props)
                moves |= prop.element->type == UFBX_ELEMENT_NODE && prop.element->typed_id < relevant.size() &&
                         relevant[prop.element->typed_id];
        if (!moves) continue;
        append(file, std::string(stack->name.data, stack->name.length), scene, bodies, stack->time_begin, stack->time_end,
            [&](double time) {
                for (const auto i : scene.ordered) {
                    if (!relevant[i]) continue;
                    const auto* node = nodes[i];
                    auto evaluated = node->node_to_parent;
                    if (!node->is_root) {
                        const auto transform = ufbx_evaluate_transform(stack->anim, node, time);
                        evaluated = ufbx_transform_to_matrix(&transform);
                    }
                    const auto parent = scene.joints[i].parent;
                    const auto local = fbxMatrix(evaluated);
                    scene.world[i] = parent == none ? local : local * scene.world[parent];
                }
            });
    }
    return file;
}

// ---- glTF ------------------------------------------------------------------------------

struct GltfFiles {
    std::filesystem::path directory;
    std::size_t bytes = 0, allocated = 0;
};

void* gltfAllocate(void* context, cgltf_size size) {
    auto& files = *static_cast<GltfFiles*>(context);
    constexpr std::size_t alignment = alignof(std::max_align_t);
    if (size > fileLimit * 2u - files.allocated) return nullptr;
    auto* block = static_cast<unsigned char*>(std::malloc(size + alignment));
    if (!block) return nullptr;
    std::memcpy(block, &size, sizeof(size));
    files.allocated += size;
    return block + alignment;
}

void gltfFree(void* context, void* pointer) {
    if (!pointer) return;
    auto* block = static_cast<unsigned char*>(pointer) - alignof(std::max_align_t);
    cgltf_size size;
    std::memcpy(&size, block, sizeof(size));
    static_cast<GltfFiles*>(context)->allocated -= size;
    std::free(block);
}

// Buffers load only from the file's own folder.
cgltf_result gltfRead(const cgltf_memory_options* memory, const cgltf_file_options* file, const char* name,
                      cgltf_size* size, void** data) {
    try {
        auto& files = *static_cast<GltfFiles*>(file->user_data);
        std::error_code error;
        const auto path = std::filesystem::canonical(std::filesystem::u8path(name), error);
        const auto relative = path.lexically_relative(files.directory);
        if (error || relative.empty() || *relative.begin() == L".." || !std::filesystem::is_regular_file(path, error))
            return cgltf_result_file_not_found;
        const auto length = std::filesystem::file_size(path, error);
        if (error || !length || length > fileLimit - files.bytes || (*size && *size > length)) return cgltf_result_io_error;
        const auto count = *size ? *size : static_cast<cgltf_size>(length);
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return cgltf_result_io_error;
        void* result = memory->alloc_func(memory->user_data, count);
        if (!result) return cgltf_result_out_of_memory;
        if (!stream.read(static_cast<char*>(result), static_cast<std::streamsize>(count))) {
            memory->free_func(memory->user_data, result);
            return cgltf_result_io_error;
        }
        files.bytes += count;
        *size = count;
        *data = result;
        return cgltf_result_success;
    } catch (...) { return cgltf_result_io_error; }
}

void gltfRelease(const cgltf_memory_options* memory, const cgltf_file_options*, void* data, cgltf_size) {
    memory->free_func(memory->user_data, data);
}

bool accessorRange(const cgltf_buffer_view* view, std::size_t offset, std::size_t count, std::size_t stride, std::size_t element) {
    return view && count && stride >= element && element && offset <= view->size && element <= view->size - offset &&
           count - 1 <= (view->size - offset - element) / stride;
}

void checkBounds(const cgltf_data& data) {
    for (std::size_t i = 0; i < data.buffer_views_count; ++i) {
        const auto& view = data.buffer_views[i];
        if (!view.buffer || view.offset > view.buffer->size || view.size > view.buffer->size - view.offset)
            throw std::runtime_error("A glTF buffer view exceeds its buffer.");
    }
    for (std::size_t i = 0; i < data.accessors_count; ++i) {
        const auto& accessor = data.accessors[i];
        const auto size = cgltf_calc_size(accessor.type, accessor.component_type);
        if (!accessor.count || !size || (accessor.buffer_view &&
            !accessorRange(accessor.buffer_view, accessor.offset, accessor.count, accessor.stride, size)))
            throw std::runtime_error("A glTF accessor exceeds its buffer view.");
        if (!accessor.is_sparse) continue;
        const auto& sparse = accessor.sparse;
        const auto index = cgltf_component_size(sparse.indices_component_type);
        if (sparse.count > accessor.count || (index != 1 && index != 2 && index != 4) ||
            !accessorRange(sparse.indices_buffer_view, sparse.indices_byte_offset, sparse.count, index, index) ||
            !accessorRange(sparse.values_buffer_view, sparse.values_byte_offset, sparse.count, accessor.stride, size))
            throw std::runtime_error("A glTF sparse accessor exceeds its buffer view.");
    }
}

struct GltfTrack {
    std::size_t node;
    cgltf_animation_path_type path;
    cgltf_interpolation_type interpolation;
    std::size_t width;
    std::vector<float> times, values;
};

XMVECTOR keyValue(const GltfTrack& track, std::size_t key) {
    const auto* value = track.values.data() + key * track.width;
    return XMVectorSet(value[0], value[1], value[2], track.width == 4 ? value[3] : 0);
}

XMVECTOR sampleTrack(const GltfTrack& track, float time) {
    const auto after = static_cast<std::size_t>(std::upper_bound(track.times.begin(), track.times.end(), time) - track.times.begin());
    const auto previous = after ? after - 1 : 0;
    const bool cubic = track.interpolation == cgltf_interpolation_type_cubic_spline;
    auto value = keyValue(track, cubic ? previous * 3 + 1 : previous);
    if (after && after < track.times.size() && track.interpolation != cgltf_interpolation_type_step) {
        const auto duration = track.times[after] - track.times[previous];
        const auto t = (time - track.times[previous]) / duration;
        if (cubic)
            value = XMVectorHermite(value, keyValue(track, previous * 3 + 2) * duration, keyValue(track, after * 3 + 1),
                                    keyValue(track, after * 3) * duration, t);
        else if (track.path == cgltf_animation_path_type_rotation)
            value = XMQuaternionSlerp(XMQuaternionNormalize(value), XMQuaternionNormalize(keyValue(track, after)), t);
        else
            value = XMVectorLerp(value, keyValue(track, after), t);
    }
    return value;
}

MotionFile loadGltf(const std::filesystem::path& path) {
    const auto canonical = std::filesystem::canonical(path);
    GltfFiles files{canonical.parent_path()};
    cgltf_options options{};
    options.memory = {&gltfAllocate, &gltfFree, &files};
    options.file = {&gltfRead, &gltfRelease, &files};
    cgltf_data* data = nullptr;
    const auto filename = canonical.u8string();
    if (cgltf_parse_file(&options, filename.c_str(), &data) != cgltf_result_success)
        throw std::runtime_error("The glTF or GLB could not be parsed.");
    const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> source(data, &cgltf_free);
    if (source->nodes_count > nodeLimit || source->animations_count > takeLimit)
        throw std::runtime_error("The glTF holds too many nodes or takes.");
    std::size_t declared = 0;
    for (std::size_t i = 0; i < source->buffers_count; ++i) {
        if (source->buffers[i].size > fileLimit - declared) throw std::runtime_error("The glTF's buffers are too large.");
        declared += source->buffers[i].size;
    }
    if (cgltf_load_buffers(&options, data, filename.c_str()) != cgltf_result_success)
        throw std::runtime_error("A glTF buffer is missing. Keep its buffers beside it, or export a GLB.");
    checkBounds(*data);
    if (cgltf_validate(data) != cgltf_result_success) throw std::runtime_error("The glTF holds invalid data.");
    if (!source->animations_count) throw std::runtime_error("The glTF holds no animation.");
    struct Trs { XMVECTOR translation, rotation, scale; };
    Scene scene;
    std::vector<Trs> defaults;
    for (std::size_t i = 0; i < source->nodes_count; ++i) {
        const auto& node = source->nodes[i];
        XMFLOAT4X4 matrix;
        cgltf_node_transform_local(&node, &matrix._11);
        scene.joints.push_back({node.name ? node.name : "", node.parent ? static_cast<std::size_t>(node.parent - source->nodes) : none,
                                XMLoadFloat4x4(&matrix)});
        defaults.push_back({XMVectorSet(node.translation[0], node.translation[1], node.translation[2], 0),
            XMVectorSet(node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]),
            XMVectorSet(node.scale[0], node.scale[1], node.scale[2], 0)});
    }
    for (std::size_t i = 0; i < source->skins_count; ++i)
        for (std::size_t j = 0; j < source->skins[i].joints_count; ++j)
            scene.joints[source->skins[i].joints[j] - source->nodes].priority = 2;
    order(scene);
    auto bodies = findBodies(scene);
    {
        // The skins' inverse bind matrices are the modelled rest pose; nodes may rest in any frame.
        auto world = scene.restWorld;
        bool any = false;
        for (std::size_t i = 0; i < source->skins_count; ++i) {
            const auto& skin = source->skins[i];
            if (!skin.inverse_bind_matrices || skin.inverse_bind_matrices->count != skin.joints_count) continue;
            for (std::size_t j = 0; j < skin.joints_count; ++j) {
                XMFLOAT4X4 matrix;
                if (!cgltf_accessor_read_float(skin.inverse_bind_matrices, j, &matrix._11, 16)) continue;
                XMVECTOR determinant;
                const auto bind = XMMatrixInverse(&determinant, XMLoadFloat4x4(&matrix));
                if (!(std::abs(XMVectorGetX(determinant)) > 1e-12f)) continue;
                world[skin.joints[j] - source->nodes] = bind;
                any = true;
            }
        }
        if (any) chooseRest(scene, bodies, {world});
    }
    std::vector<bool> relevant(scene.joints.size());
    for (const auto& body : bodies)
        for (const auto joint : body.joint)
            for (auto i = joint; i != none && !relevant[i]; i = scene.joints[i].parent) relevant[i] = true;
    MotionFile file;
    auto local = defaults;
    std::vector<bool> animated(scene.joints.size());
    for (std::size_t take = 0; take < source->animations_count; ++take) {
        const auto& clip = source->animations[take];
        std::vector<GltfTrack> tracks;
        double begin = std::numeric_limits<double>::infinity(), end = 0;
        std::size_t keyValues = 0;
        std::fill(animated.begin(), animated.end(), false);
        for (std::size_t i = 0; i < clip.channels_count; ++i) {
            const auto& channel = clip.channels[i];
            const auto type = channel.target_path;
            if (!channel.target_node || (type != cgltf_animation_path_type_rotation &&
                type != cgltf_animation_path_type_translation && type != cgltf_animation_path_type_scale)) continue;
            const auto node = static_cast<std::size_t>(channel.target_node - source->nodes);
            if (!relevant[node]) continue;
            const auto& sampler = *channel.sampler;
            const std::size_t width = type == cgltf_animation_path_type_rotation ? 4 : 3;
            const auto count = sampler.input->count;
            const auto factor = sampler.interpolation == cgltf_interpolation_type_cubic_spline ? 3u : 1u;
            if (!count || count > 4'000'000 || sampler.output->count != count * factor ||
                cgltf_num_components(sampler.output->type) != width || sampler.input->type != cgltf_type_scalar ||
                keyValues + count * (1 + factor * width) > 8'000'000 || channel.target_node->has_matrix)
                throw std::runtime_error("A glTF animation channel has invalid keys.");
            keyValues += count * (1 + factor * width);
            GltfTrack track{node, type, sampler.interpolation, width, std::vector<float>(count), std::vector<float>(count * factor * width)};
            if (cgltf_accessor_unpack_floats(sampler.input, track.times.data(), track.times.size()) != track.times.size() ||
                cgltf_accessor_unpack_floats(sampler.output, track.values.data(), track.values.size()) != track.values.size() ||
                track.times.front() < 0 ||
                std::adjacent_find(track.times.begin(), track.times.end(), std::greater_equal<float>()) != track.times.end() ||
                !std::all_of(track.times.begin(), track.times.end(), [](float x) { return std::isfinite(x); }) ||
                !std::all_of(track.values.begin(), track.values.end(), [](float x) { return std::isfinite(x); }))
                throw std::runtime_error("A glTF animation track has invalid times or values.");
            animated[node] = true;
            begin = (std::min)(begin, double(track.times.front()));
            end = (std::max)(end, double(track.times.back()));
            tracks.push_back(std::move(track));
        }
        if (tracks.empty()) continue;
        append(file, clip.name && *clip.name ? clip.name : "Take " + std::to_string(take + 1), scene, bodies, begin, end,
            [&](double time) {
                local = defaults;
                for (const auto& track : tracks) {
                    const auto value = sampleTrack(track, static_cast<float>(time));
                    auto& transform = local[track.node];
                    if (track.path == cgltf_animation_path_type_translation) transform.translation = value;
                    else if (track.path == cgltf_animation_path_type_scale) transform.scale = value;
                    else if (XMVectorGetX(XMVector4LengthSq(value)) > 1e-12f) transform.rotation = XMQuaternionNormalize(value);
                }
                for (const auto i : scene.ordered) {
                    const auto& transform = local[i];
                    const auto matrix = animated[i] ? XMMatrixScalingFromVector(transform.scale) *
                        XMMatrixRotationQuaternion(transform.rotation) * XMMatrixTranslationFromVector(transform.translation) : scene.joints[i].rest;
                    const auto parent = scene.joints[i].parent;
                    scene.world[i] = parent == none ? matrix : matrix * scene.world[parent];
                }
            });
    }
    return file;
}

// ---- Skyrim (Havok) ---------------------------------------------------------------------

// Skyrim measures in its own units, 1.42875 cm, with z up and characters facing +y; files here are y-up metres with
// the body's left on +x. Both are right-handed, so the change is a turn: (x, y, z) -> (-x, z, y).
constexpr float skyrimUnit = .0142875f;
XMVECTOR skyrimPlace(const Vec3& p) { return XMVectorSet(-p[0] * skyrimUnit, p[2] * skyrimUnit, p[1] * skyrimUnit, 0); }
XMVECTOR skyrimTurn(const Quat& q) { return XMVectorSet(-q[0], q[2], q[1], q[3]); }

std::vector<unsigned char> readAll(const std::filesystem::path& path) {
    std::ifstream in(longPath(path), std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
    if (bytes.empty()) throw std::runtime_error("The file could not be opened.");
    return bytes;
}

// Skyrim's skeleton for a clip: the one in the clip's own meshes\actors\<race> folder when it lies in one, else Skyrim
// Special Edition's (XP32 Maximum Skeleton, as SexLab and OStim packs expect, is a loose file there).
std::filesystem::path skyrimSkeleton(const std::filesystem::path& clip) {
    std::error_code ignored;
    const auto found = [&](const std::filesystem::path& candidate) { return std::filesystem::is_regular_file(candidate, ignored); };
    const std::filesystem::path assets = L"character assets", file = L"skeleton.hkx";
    for (auto folder = clip.parent_path(); !folder.empty(); folder = folder.parent_path()) {
        for (const auto& candidate : {folder / assets / file, folder / L"actors" / L"character" / assets / file,
                                      folder / L"meshes" / L"actors" / L"character" / assets / file})
            if (found(candidate)) return candidate;
        if (folder == folder.root_path()) break;
    }
    const auto inData = std::filesystem::path(L"Data") / L"meshes" / L"actors" / L"character" / assets / file;
    for (const auto* key : {L"SOFTWARE\\WOW6432Node\\Bethesda Softworks\\Skyrim Special Edition", L"SOFTWARE\\Bethesda Softworks\\Skyrim Special Edition"}) {
        wchar_t folder[1024]{};
        DWORD size = sizeof folder;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"installed path", RRF_RT_REG_SZ, nullptr, folder, &size) == ERROR_SUCCESS &&
            found(std::filesystem::path(folder) / inData))
            return std::filesystem::path(folder) / inData;
    }
    const auto steam = std::filesystem::path(L"C:/Program Files (x86)/Steam/steamapps/common/Skyrim Special Edition") / inData;
    return found(steam) ? steam : std::filesystem::path();
}

// A Skyrim animation (.hkx) on Skyrim's skeleton, handed over as any file's skeleton: its bones keep their names
// (NPC L UpperArm [LUar] and so on), in metres, y up.
MotionFile loadHkx(const std::filesystem::path& path) {
    // Skyrim keeps each race's animations under meshes\actors\<race>: anything but a character's is a creature's.
    std::wstring race;
    for (auto part = path.begin(); part != path.end(); ++part)
        if (_wcsicmp(part->c_str(), L"actors") == 0 && std::next(part) != path.end()) race = std::next(part)->wstring();
    if (!race.empty() && _wcsicmp(race.c_str(), L"character") != 0)
        throw std::runtime_error("This is a creature's animation (" + std::filesystem::path(race).u8string() +
                                 "). F.A.P.S plays animations made for people.");
    const auto clip = hkx::readClip(readAll(path));
    const auto where = skyrimSkeleton(path);
    if (where.empty())
        throw std::runtime_error("Skyrim's skeleton was not found. F.A.P.S reads Skyrim animations on Skyrim Special Edition's own "
                                 "skeleton (character assets\\skeleton.hkx, XP32 Maximum Skeleton for SexLab and OStim packs): install "
                                 "Skyrim Special Edition, or keep the animation in its pack's meshes\\actors\\character folder beside one.");
    const auto skeletons = hkx::readSkeletons(readAll(where));
    const hkx::Skeleton* skeleton = &skeletons.front();
    for (const auto& s : skeletons)
        if (!clip.skeleton.empty() && s.name == clip.skeleton) skeleton = &s;
    // XP32 Maximum Skeleton keeps adding bones after the standard ones (breasts, genitals, belly...): a clip made for a
    // newer one moves bones this skeleton lacks. Those are left still; the body's bones come first in every version.
    std::vector<int> trackOf(skeleton->bones.size(), -1);
    std::size_t driven = 0;
    for (std::size_t t = 0; t < clip.tracks(); ++t) {
        const int bone = clip.trackBones[t];
        if (bone < 0 || std::size_t(bone) >= trackOf.size()) continue;
        ++driven;
        trackOf[std::size_t(bone)] = int(t);
    }
    if (driven < 40)
        throw std::runtime_error("The animation moves bones Skyrim's skeleton here does not have: it was made for another skeleton (a creature's?).");
    Scene scene;
    for (std::size_t i = 0; i < skeleton->bones.size(); ++i) {
        const auto& rest = skeleton->rest[i];
        const int parent = skeleton->parents[i];
        scene.joints.push_back({skeleton->bones[i], parent < 0 ? none : std::size_t(parent),
                                XMMatrixRotationQuaternion(skyrimTurn(rest.turn)) * XMMatrixTranslationFromVector(skyrimPlace(rest.place))});
    }
    order(scene);
    const auto bodies = findBodies(scene);
    MotionFile file;
    append(file, "", scene, bodies, 0., double(clip.duration), [&](double time) {
        // The character's travel, kept apart from the bones in Skyrim (a walk's steps, a turn on the spot), carries the
        // whole skeleton: a turn about Skyrim's up, then the move.
        auto carried = XMMatrixIdentity();
        if (!clip.travel.empty()) {
            const auto f = clip.travelAt(time);
            const float half = f[3] * .5f;
            carried = XMMatrixRotationQuaternion(skyrimTurn({0.f, 0.f, std::sin(half), std::cos(half)})) *
                      XMMatrixTranslationFromVector(skyrimPlace({f[0], f[1], f[2]}));
        }
        for (const auto i : scene.ordered) {
            auto local = scene.joints[i].rest;
            if (trackOf[i] >= 0) {
                const auto at = clip.at(std::size_t(trackOf[i]), time);
                if (clip.additive) {
                    // A change from the bone's rest: its turn after the rest's, its move on top.
                    const auto& rest = skeleton->rest[i];
                    local = XMMatrixRotationQuaternion(XMQuaternionMultiply(skyrimTurn(at.turn), skyrimTurn(rest.turn))) *
                            XMMatrixTranslationFromVector(skyrimPlace(rest.place) + skyrimPlace(at.place));
                } else {
                    local = XMMatrixRotationQuaternion(skyrimTurn(at.turn)) * XMMatrixTranslationFromVector(skyrimPlace(at.place));
                }
            }
            const auto parent = scene.joints[i].parent;
            scene.world[i] = parent == none ? local * carried : local * scene.world[parent];
        }
    });
    return file;
}

// ---- MikuMikuDance ---------------------------------------------------------------------

// A VMD or VPD posed on the reference MMD skeleton (core/mmd.h), handed over as any file's skeleton: standard joint
// names, right-handed metres. MMD units are the common 8 cm; MMD space is left-handed and faces -z, so z flips.
namespace {
std::mutex mmdOptionsLock;
MmdOptions mmdImport;
}
void setMmdImport(const MmdOptions& options) {
    std::lock_guard held(mmdOptionsLock);
    mmdImport = options;
}

MotionFile loadMmd(const std::filesystem::path& path) {
    MmdOptions options;
    {
        std::lock_guard held(mmdOptionsLock);
        options = mmdImport;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("The file could not be opened.");
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
    if (bytes.empty()) throw std::runtime_error("The file is empty.");
    const auto mmd = readMmd(bytes, _wcsicmp(path.extension().c_str(), L".vpd") == 0);
    MotionFile file;
    file.faces = mmdFaces(mmd);
    file.camera = !mmd.camera.empty();
    if (!mmdHasBody(mmd)) {
        file.error = file.camera ? "This VMD moves a camera, not a body. Add it to a pack in the Studio, where it can direct the free camera."
            : !file.faces.empty() ? "This VMD only has face keys. Import it together with its dance, or add it to a character in the Studio."
            : mmdKeysBodyAtRest(mmd) ? (mmd.pose ? "Every bone in this pose is at rest, so it would not move anyone."
                                                 : "Every bone in this motion stays at rest, so it would not move anyone.")
            : "The file has no keys for a humanoid's bones.";
        return file;
    }
    const auto rest = mmdRest(mmd);
    static constexpr float unit = .08f;
    const auto toFile = [](const std::array<float, 3>& v) { return XMVectorSet(v[0] * unit, v[1] * unit, -v[2] * unit, 0.f); };
    using J = MmdJoint;
    constexpr auto hipsMiddle = J::count;  // the middle of the two hips: where other skeletons put theirs
    struct Bone { std::string name; std::size_t parent; J place, turn; };
    std::vector<Bone> bones{{"Hips", none, hipsMiddle, J::lowerBody}, {"Spine", 0, J::upperBody, J::upperBody},
                            {"Spine1", 1, J::upperBody2, J::upperBody2}, {"Spine2", 2, J::upperBody3, J::upperBody3},
                            {"Neck", 3, J::neck, J::neck}, {"Head", 4, J::head, J::head}};
    for (std::size_t side = 0; side < 2; ++side) {
        const std::string name = side ? "Right" : "Left";
        const auto pick = [side](J left) { return mmdSide(left, side); };
        const auto add = [&](const std::string& part, std::size_t parent, J place, J turn) {
            bones.push_back({name + part, parent, place, turn});
            return bones.size() - 1;
        };
        const auto shoulder = add("Shoulder", 3, pick(J::leftShoulder), pick(J::leftShoulder));
        // The arm takes its twist control's turn, the forearm its wrist twist's: MMD splits each limb's roll in two.
        const auto arm = add("Arm", shoulder, pick(J::leftArm), pick(J::leftArmTwist));
        const auto forearm = add("ForeArm", arm, pick(J::leftElbow), pick(J::leftWristTwist));
        const auto hand = add("Hand", forearm, pick(J::leftWrist), pick(J::leftWrist));
        static constexpr const char* digits[]{"Thumb", "Index", "Middle", "Ring", "Pinky"};
        for (unsigned digit = 0; digit < 5; ++digit) {
            auto parent = hand;
            for (unsigned joint = 0; joint < 3; ++joint)
                parent = add(std::string("Hand") + digits[digit] + std::to_string(joint + 1), parent, mmdFinger(side, digit, joint),
                             mmdFinger(side, digit, joint));
        }
        const auto thigh = add("UpLeg", 0, pick(J::leftHip), pick(J::leftHip));
        const auto shin = add("Leg", thigh, pick(J::leftKnee), pick(J::leftKnee));
        const auto foot = add("Foot", shin, pick(J::leftAnkle), pick(J::leftAnkle));
        add("ToeBase", foot, pick(J::leftToe), pick(J::leftToe));
    }
    const auto restAt = [&](J joint) {
        if (joint != hipsMiddle) return toFile(rest.at(joint));
        return (toFile(rest.at(J::leftHip)) + toFile(rest.at(J::rightHip))) * .5f;
    };
    Scene scene;
    for (const auto& bone : bones) {
        const auto offset = restAt(bone.place) - (bone.parent == none ? XMVectorZero() : restAt(bones[bone.parent].place));
        scene.joints.push_back({bone.name, bone.parent, XMMatrixTranslationFromVector(offset), 2});
    }
    order(scene);
    auto bodies = findBodies(scene);
    // The floor is found from the poses as for any file: many motions dip below MMD's y = 0 (a stage, a lowered root).
    MmdPose pose;
    const auto evaluate = [&](double seconds) {
        poseMmd(mmd, rest, static_cast<float>(seconds * 30.), pose, options);
        for (std::size_t i = 0; i < bones.size(); ++i) {
            const auto& turn = pose.turn[static_cast<std::size_t>(bones[i].turn)];
            const auto q = XMQuaternionNormalize(XMVectorSet(-turn[0], -turn[1], turn[2], turn[3]));
            const auto place = bones[i].place == hipsMiddle
                ? (toFile(pose.place[static_cast<std::size_t>(J::leftHip)]) + toFile(pose.place[static_cast<std::size_t>(J::rightHip)])) * .5f
                : toFile(pose.place[static_cast<std::size_t>(bones[i].place)]);
            scene.world[i] = XMMatrixRotationQuaternion(q) * XMMatrixTranslationFromVector(place);
        }
    };
    append(file, "", scene, bodies, 0., mmdLastFrame(mmd) / 30., evaluate);
    // A hand pose or head turn lays those parts over the character's other animation.
    const auto parts = mmdOverlayParts(mmd);
    for (auto& motion : file.motions) {
        auto& made = const_cast<Motion&>(*motion);
        for (int slot = 0; slot < sCount; ++slot) made.overlay[static_cast<std::size_t>(slot)] = parts[static_cast<std::size_t>(slot)] && made.has[static_cast<std::size_t>(slot)];
    }
    return file;
}

// ---- The game's clips ------------------------------------------------------------------

template<class T> T number(const Bytes& bytes, std::size_t at) {
    if (at > bytes.size() || sizeof(T) > bytes.size() - at) throw std::runtime_error("The game clip is truncated.");
    T value{};
    std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

template<std::size_t Size> struct Key {
    std::uint16_t frame = 0;
    std::array<float, Size> value{};
};

class Reader {
public:
    Reader(const Bytes& bytes, std::size_t at) : bytes_(bytes), at_(at) {}
    template<class T> T read() {
        const auto value = number<T>(bytes_, at_);
        at_ += sizeof(T);
        return value;
    }
    bool complete() const { return at_ == bytes_.size(); }
private:
    const Bytes& bytes_;
    std::size_t at_;
};

template<std::size_t Size> std::vector<Key<Size>> readChannel(Reader& reader, float limit) {
    const auto count = reader.read<std::uint16_t>();
    if (count && (count > 8192 || reader.read<std::uint16_t>() != 0)) throw std::runtime_error("Unsupported game clip.");
    std::vector<Key<Size>> keys;
    for (unsigned i = 0; i < count; ++i) {
        Key<Size> key;
        key.frame = i ? reader.read<std::uint16_t>() : 0;
        if (key.frame > 8192 || (!keys.empty() && key.frame <= keys.back().frame)) throw std::runtime_error("Unsupported game clip.");
        for (auto& value : key.value) {
            value = PackedVector::XMConvertHalfToFloat(reader.read<std::uint16_t>());
            if (!std::isfinite(value) || std::abs(value) > limit) throw std::runtime_error("Unsupported game clip.");
        }
        keys.push_back(key);
    }
    return keys;
}

// Root bones keep their translation as full floats.
std::vector<Key<3>> readWideChannel(Reader& reader) {
    const auto count = reader.read<std::uint16_t>();
    if (count > 8192) throw std::runtime_error("Unsupported game clip.");
    std::vector<Key<3>> keys;
    for (unsigned i = 0; i < count; ++i) {
        Key<3> key;
        key.frame = reader.read<std::uint16_t>();
        reader.read<std::uint16_t>();
        for (auto& value : key.value) {
            value = reader.read<float>();
            if (!std::isfinite(value) || std::abs(value) > 4096.f) throw std::runtime_error("Unsupported game clip.");
        }
        if (!keys.empty() && key.frame <= keys.back().frame) throw std::runtime_error("Unsupported game clip.");
        keys.push_back(key);
    }
    return keys;
}

template<std::size_t Size> std::array<float, Size> keyAt(const std::vector<Key<Size>>& track, float frame, const std::array<float, Size>& rest) {
    if (track.empty()) return rest;
    const auto after = std::upper_bound(track.begin(), track.end(), frame, [](float time, const auto& key) { return time < key.frame; });
    if (after == track.begin()) return after->value;
    const auto& left = *std::prev(after);
    if (after == track.end()) return left.value;
    const auto amount = (frame - left.frame) / static_cast<float>(after->frame - left.frame);
    if constexpr (Size == 4) return storeQuat(XMQuaternionSlerp(load(left.value), load(after->value), amount));
    else {
        auto result = left.value;
        for (std::size_t i = 0; i < Size; ++i) result[i] += (after->value[i] - result[i]) * amount;
        return result;
    }
}

}

std::array<Quat, sCount> referenceStance(const std::array<bool, sCount>& has, const std::array<Vec3, sCount>& rest) {
    std::array<Quat, sCount> align;
    align.fill({0, 0, 0, 1});
    const auto at = [&](int slot) { return load(rest[slot]); };
    const auto down = XMVectorSet(0, -1, 0, 0);
    for (int side = 0; side < 2; ++side) {
        const auto out = XMVectorSet(side ? -1.f : 1.f, 0, 0, 0);
        const int arm = (side ? sRClavicle : sLClavicle) + 1, limb = side ? sRThigh : sLThigh;
        const auto aim = [&](int slot, int next, FXMVECTOR direction) {
            if (!has[slot] || !has[next]) return false;
            const auto d = at(next) - at(slot);
            if (XMVectorGetX(XMVector3LengthSq(d)) < 1e-8f) return false;
            align[slot] = storeQuat(shortestArc(d, direction));
            return true;
        };
        aim(arm, arm + 1, out);
        if (!aim(arm + 1, arm + 2, out)) align[arm + 1] = align[arm];
        aim(limb, limb + 1, down);
        if (!aim(limb + 1, limb + 2, down)) align[limb + 1] = align[limb];
        // Feet keep their rest slope to the floor and only turn to point ahead.
        if (has[limb + 2] && has[limb + 3]) {
            const auto toe = XMVectorSetY(at(limb + 3) - at(limb + 2), 0.f);
            if (XMVectorGetX(XMVector3LengthSq(toe)) > 1e-8f) align[limb + 2] = storeQuat(shortestArc(toe, XMVectorSet(0, 0, -1, 0)));
        }
        align[limb + 3] = align[limb + 2];
        // The hand: knuckles level along the arm, palm down. The thumb's side is ahead, -Z.
        const int hand = arm + 2, middle = finger(side, 2, 0), index = finger(side, 1, 0), little = finger(side, 4, 0);
        align[hand] = align[arm + 1];
        if (has[hand] && has[middle]) {
            const auto reach = at(middle) - at(hand);
            if (has[index] && has[little] && XMVectorGetX(XMVector3LengthSq(at(index) - at(little))) > 1e-8f)
                align[hand] = storeQuat(frameArc(reach, at(index) - at(little), out, XMVectorSet(0, 0, -1, 0)));
            else
                align[hand] = storeQuat(shortestArc(reach, out));
        }
        const auto turned = load(align[hand]);
        for (int digit = 0; digit < 5; ++digit)
            for (int joint = 0; joint < 3; ++joint) {
                const int slot = finger(side, digit, joint);
                align[slot] = align[hand];
                if (!digit || !has[slot]) continue;  // Thumbs rest at every angle; they keep their own.
                const int next = joint < 2 ? slot + 1 : -1;
                if (next >= 0 && has[next]) {
                    const auto d = XMVector3Rotate(at(next) - at(slot), turned);
                    if (XMVectorGetX(XMVector3LengthSq(d)) > 1e-9f)
                        align[slot] = storeQuat(XMQuaternionMultiply(turned, shortestArc(d, out)));
                } else if (joint) align[slot] = align[slot - 1];
            }
    }
    return align;
}

void sampleMotion(const Motion& motion, float seconds, MotionSample& out) {
    out.has = motion.has;
    const float last = static_cast<float>(motion.frames ? motion.frames - 1 : 0);
    const float at = std::clamp(std::isfinite(seconds) ? seconds * motion.fps : 0.f, 0.f, last);
    const auto before = static_cast<std::size_t>(at);
    const auto after = (std::min)(before + 1, static_cast<std::size_t>(last));
    const float t = at - static_cast<float>(before);
    for (int slot = 0; slot < sCount; ++slot) {
        const int column = motion.column[slot];
        if (column < 0) {
            out.turn[slot] = {0, 0, 0, 1};
            continue;
        }
        const auto& a = motion.turns[before * motion.columns + column];
        const auto& b = motion.turns[after * motion.columns + column];
        out.turn[slot] = storeQuat(XMQuaternionSlerp(load(a), load(b), t));
    }
    for (int slot = 0; slot < sFingers; ++slot) {
        const auto& a = motion.places[before * sFingers + slot];
        const auto& b = motion.places[after * sFingers + slot];
        for (int i = 0; i < 3; ++i) out.place[slot][i] = a[i] + (b[i] - a[i]) * t;
    }
}

void setMmdImportOptions(const MmdOptions& options) { setMmdImport(options); }

bool isMotionFile(const std::filesystem::path& path) {
    const auto type = path.extension().wstring();
    for (const auto* known : {L".fbx", L".glb", L".gltf", L".vmd", L".vpd", L".hkx"})
        if (_wcsicmp(type.c_str(), known) == 0) return true;
    return false;
}

std::filesystem::path longPath(const std::filesystem::path& path) {
    const auto& text = path.native();
    if (text.size() < 240 || text.rfind(L"\\\\?\\", 0) == 0 || !path.is_absolute()) return path;
    return std::filesystem::path(L"\\\\?\\" + path.lexically_normal().make_preferred().native());
}

MotionFile importMotion(const std::filesystem::path& givenPath) {
    try {
        const auto path = longPath(givenPath);
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || !size) return {{}, "The file could not be opened."};
        if (size > fileLimit) return {{}, "The file is larger than 192 MB. Export the skeleton and animation without meshes."};
        const auto type = path.extension().wstring();
        const bool mmd = _wcsicmp(type.c_str(), L".vmd") == 0 || _wcsicmp(type.c_str(), L".vpd") == 0;
        auto file = mmd ? loadMmd(path) : _wcsicmp(type.c_str(), L".fbx") == 0 ? loadFbx(path)
                  : _wcsicmp(type.c_str(), L".hkx") == 0 ? loadHkx(path) : loadGltf(path);
        if (file.motions.empty()) {
            // A VMD of faces or a camera alone still has those for a pack; it just has no body.
            if (file.error.empty()) file.error = "The file has no animation on a humanoid skeleton.";
            return file;
        }
        for (auto& motion : file.motions) {
            auto& name = const_cast<Motion&>(*motion).name;
            // Exporters' default take names say nothing; the file's own name does.
            if (name.empty() || name == "Take 001" || name == "mixamo.com" || name == "Take 1" || name == "Unreal Take")
                name = mmdName(path);
        }
        return file;
    } catch (const std::exception& problem) {
        return {{}, problem.what()};
    }
}

std::string gameClipRig(const Bytes& bytes) {
    if (bytes.size() < 0x80) return {};
    const auto limit = (std::min)(bytes.size(), std::size_t{1024});
    const std::string_view header(reinterpret_cast<const char*>(bytes.data()), limit);
    const auto start = header.find("character/");
    if (start == header.npos || !start) return {};
    const auto end = header.find(".pab", start + 10);
    if (end == header.npos) return {};
    const auto path = header.substr(start, end + 4 - start);
    if (static_cast<unsigned char>(header[start - 1]) != path.size()) return {};
    std::string lower(path);
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return lower;
}

// Where a game clip's tracks start. Its header: an optional description (byte 19's top bit; its length at 20), two
// transforms when flag 0x01 or 0x04 is set (80 bytes: flags 0x07 and 0x0f have them, 0x02 and 0x0a don't), a float, the
// skeleton's path only when flag 0x40 is set (a length byte, then the path), then 13 bytes, or 21. Most of Kliff's
// clips, and some of everyone's, leave the path out: their folder says whose they are.
std::size_t gameClipTracks(const Bytes& bytes) {
    if (bytes.size() < 0x80) return 0;
    std::size_t at = (bytes[19] & 0x80) ? 22 + number<std::uint16_t>(bytes, 20) : 20;
    at += (bytes[16] & 0x05) ? 84 : 4;
    if ((bytes[16] & 0x40) && at < bytes.size()) at += 1 + bytes[at];
    at += bytes[17] ? 21 : 13;
    return at < bytes.size() ? at : 0;
}

std::shared_ptr<const Motion> importGameClip(const std::string& name, const Bytes& bytes, const Rig& rig, std::string& error) {
    try {
        if (bytes.size() < 0x80 || number<std::uint32_t>(bytes, 0) != 0x20524150 || number<std::uint16_t>(bytes, 4) != 0x0302)
            throw std::runtime_error("Unsupported game clip.");
        // The flags: 0x40 names the skeleton, 0x20 is a held item's clip (a bow's string, a fishing rod), 0x01/0x04
        // bring two transforms in the header; the layouts read are 0x02, 0x07, 0x0a and 0x0f (of 131,000 player-class
        // clips on 6b0d18e9, all but some 1,600 with no flags at all, and the items').
        const auto flags = bytes[16] & 0x7f;
        const bool named = flags & 0x40;
        char why[96];
        if (flags & 0x20) throw std::runtime_error("This game clip moves something a character holds (a bow, a rod), not a body.");
        if ((bytes[17] & ~1u) || ((flags & 0x0f) != 0x02 && (flags & 0x0f) != 0x07 && (flags & 0x0f) != 0x0a && (flags & 0x0f) != 0x0f)) {
            std::snprintf(why, sizeof why, "This game clip's format is not supported (flags 0x%02x).", unsigned(bytes[16]));
            throw std::runtime_error(why);
        }
        if (named && gameClipRig(bytes) != rig.path) throw std::runtime_error("This game clip is for " + gameClipRig(bytes) + ", another skeleton.");
        const auto start = gameClipTracks(bytes);
        if (!start) throw std::runtime_error("Unsupported game clip.");
        Reader reader(bytes, start);
        struct Track { std::vector<Key<4>> rotation; std::vector<Key<3>> translation; };
        std::vector<Track> tracks(rig.bones.size());
        std::vector<bool> seen(rig.bones.size());
        unsigned last = 0, known = 0, unknown = 0, moved = 0;
        while (!reader.complete()) {
            auto hash = static_cast<std::uint32_t>(reader.read<std::uint16_t>());
            hash |= static_cast<std::uint32_t>(reader.read<std::uint8_t>()) << 16;
            // A bone this skeleton doesn't have (an NPC's clip moves twist bones the player's skeleton leaves out) is
            // read past; the clip must still read through to its last byte.
            const auto found = rig.byHash.find(hash);
            const bool have = found != rig.byHash.end();
            if (have && seen[found->second]) throw std::runtime_error("Unsupported game clip.");
            readChannel<3>(reader, 4.f);
            Track track;
            track.rotation = readChannel<4>(reader, 1.1f);
            track.translation = have && rig.bones[found->second].parent < 0 ? readWideChannel(reader) : readChannel<3>(reader, 64.f);
            if (!reader.complete()) reader.read<std::uint8_t>();
            if (!have) {
                ++unknown;
                continue;
            }
            seen[found->second] = true;
            ++known;
            if (slotOf(rig.bones[found->second].name) >= 0 || rig.bones[found->second].name == "Bip01") {
                ++moved;
                if (!track.rotation.empty()) last = (std::max)(last, unsigned(track.rotation.back().frame));
                if (!track.translation.empty()) last = (std::max)(last, unsigned(track.translation.back().frame));
            }
            tracks[found->second] = std::move(track);
        }
        if (!moved && known) throw std::runtime_error("This game clip moves only a face (an expression), not a body.");
        if (!moved || unknown > known) throw std::runtime_error("This game clip is for another skeleton: it moves few of this one's bones.");
        // The clip's skeleton stands in the game's own axes, so its "file" space is already the body's: -Z is the
        // game's forward, and the shared handedness flip is undone by presenting it mirrored.
        Scene scene;
        for (const auto& bone : rig.bones)
            scene.joints.push_back({bone.name, bone.parent < 0 ? none : static_cast<std::size_t>(bone.parent),
                XMMatrixRotationQuaternion(load(bone.bind)) * XMMatrixTranslationFromVector(load(bone.rest))});
        order(scene);
        const auto hips = rig.find("Bip01 Pelvis");
        Body body;
        if (hips < 0 || !readBody(scene, static_cast<std::size_t>(hips), body))
            throw std::runtime_error("This game skeleton is not a humanoid.");
        body.facing = XMMatrixIdentity();
        auto motion = bake(name, 0., (std::max)(1u, last) / 30., scene, body, [&](double time) {
            const auto frame = static_cast<float>(time * 30.);
            for (const auto i : scene.ordered) {
                const auto& bone = rig.bones[i];
                const auto turn = XMQuaternionMultiply(load(keyAt(tracks[i].rotation, frame, Quat{0, 0, 0, 1})), load(bone.bind));
                const auto offset = XMVector3Rotate(load(keyAt(tracks[i].translation, frame, Vec3{})), load(bone.bind));
                const auto local = XMMatrixRotationQuaternion(turn) * XMMatrixTranslationFromVector(XMVectorSetW(load(bone.rest) + offset, 1.f));
                scene.world[i] = bone.parent < 0 ? local : local * scene.world[bone.parent];
            }
        });
        motion->yaw = 0.f;
        return motion;
    } catch (const std::exception& problem) {
        error = problem.what();
        return {};
    }
}

float FaceClip::strengthAt(unsigned frame) const {
    if (frame >= frames || bones.empty()) return 0.f;
    float total = 0.f;
    for (std::size_t b = 0; b < bones.size(); ++b) {
        const auto& t = turns[frame * bones.size() + b];
        const auto& m = shifts[frame * bones.size() + b];
        total += 2.f * std::acos(std::clamp(std::abs(t[3]), 0.f, 1.f)) * .02f + std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    }
    return total;
}

std::shared_ptr<const FaceClip> importFaceClip(const std::string& name, const Bytes& bytes, const Rig& rig, std::string& error) {
    try {
        if (bytes.size() < 0x80 || number<std::uint32_t>(bytes, 0) != 0x20524150 || number<std::uint16_t>(bytes, 4) != 0x0302)
            throw std::runtime_error("Unsupported game clip.");
        const auto flags = bytes[16] & 0x7f;
        if ((bytes[17] & ~1u) || (flags != 0x4a && flags != 0x4f) || gameClipRig(bytes) != rig.path)
            throw std::runtime_error("This face clip is for another skeleton.");
        const int root = rig.find("B_face_com");
        if (root < 0) throw std::runtime_error("This skeleton has no face.");
        // The face: every bone below its root.
        std::vector<bool> face(rig.bones.size());
        for (std::size_t i = 0; i < rig.bones.size(); ++i) {
            const int parent = rig.bones[i].parent;
            face[i] = parent >= 0 && (parent == root || face[static_cast<std::size_t>(parent)]);
        }
        const std::string_view header(reinterpret_cast<const char*>(bytes.data()), (std::min)(bytes.size(), std::size_t{1024}));
        const auto start = header.find(".pab", header.find("character/")) + 4;
        Reader reader(bytes, start + (bytes[17] ? 21 : 13));
        struct Track { std::vector<Key<3>> scale; std::vector<Key<4>> rotation; std::vector<Key<3>> translation; };
        std::vector<Track> tracks(rig.bones.size());
        std::vector<bool> seen(rig.bones.size());
        unsigned last = 0;
        while (!reader.complete()) {
            auto hash = static_cast<std::uint32_t>(reader.read<std::uint16_t>());
            hash |= static_cast<std::uint32_t>(reader.read<std::uint8_t>()) << 16;
            const auto found = rig.byHash.find(hash);
            if (found == rig.byHash.end() || seen[found->second]) throw std::runtime_error("Unsupported game clip.");
            seen[found->second] = true;
            Track track;
            track.scale = readChannel<3>(reader, 4.f);
            track.rotation = readChannel<4>(reader, 1.1f);
            track.translation = rig.bones[found->second].parent < 0 ? readWideChannel(reader) : readChannel<3>(reader, 64.f);
            if (face[found->second]) {
                if (!track.scale.empty()) last = (std::max)(last, unsigned(track.scale.back().frame));
                if (!track.rotation.empty()) last = (std::max)(last, unsigned(track.rotation.back().frame));
                if (!track.translation.empty()) last = (std::max)(last, unsigned(track.translation.back().frame));
            }
            tracks[found->second] = std::move(track);
            if (!reader.complete()) reader.read<std::uint8_t>();
        }
        auto clip = std::make_shared<FaceClip>();
        clip->name = name;
        // The furthest a face bone goes is about 4 cm (a shout's lips); a track moving one twice that is broken.
        const auto broken = [](const std::vector<Key<3>>& moves) {
            return std::any_of(moves.begin(), moves.end(), [](const Key<3>& key) {
                const float reach = key.value[0] * key.value[0] + key.value[1] * key.value[1] + key.value[2] * key.value[2];
                return !(reach <= .08f * .08f);
            });
        };
        for (std::size_t i = 0; i < rig.bones.size(); ++i)
            if (face[i] && (!tracks[i].scale.empty() || !tracks[i].rotation.empty() || !tracks[i].translation.empty()) &&
                !broken(tracks[i].translation))
                clip->bones.push_back(static_cast<int>(i));
        if (clip->bones.empty()) throw std::runtime_error("This clip moves no face.");
        clip->frames = last + 1;
        clip->turns.resize(static_cast<std::size_t>(clip->frames) * clip->bones.size());
        clip->shifts.resize(clip->turns.size());
        clip->scales.resize(clip->turns.size());
        for (unsigned frame = 0; frame < clip->frames; ++frame)
            for (std::size_t b = 0; b < clip->bones.size(); ++b) {
                const auto i = static_cast<std::size_t>(clip->bones[b]);
                const auto& bone = rig.bones[i];
                // The clip's turn is applied before the rest turn, and its move turned by it: as the body clips are read.
                clip->turns[frame * clip->bones.size() + b] = keyAt(tracks[i].rotation, static_cast<float>(frame), Quat{0, 0, 0, 1});
                clip->shifts[frame * clip->bones.size() + b] =
                    storeVec(XMVector3Rotate(load(keyAt(tracks[i].translation, static_cast<float>(frame), Vec3{})), load(bone.bind)));
                clip->scales[frame * clip->bones.size() + b] = keyAt(tracks[i].scale, static_cast<float>(frame), Vec3{1.f, 1.f, 1.f});
            }
        return clip;
    } catch (const std::exception& problem) {
        error = problem.what();
        return {};
    }
}

FaceArea faceAreaOf(const Rig& rig, int bone) {
    if (bone < 0 || static_cast<std::size_t>(bone) >= rig.bones.size()) return FaceArea::other;
    const auto& name = rig.bones[static_cast<std::size_t>(bone)].name;
    const auto starts = [&](const char* prefix) { return name.rfind(prefix, 0) == 0; };
    if (starts("B_Eyeside") || starts("B_Eyeball")) return FaceArea::eyes;
    if (starts("B_Lip") || starts("B_Tooth") || starts("B_Tongue") || starts("B_Jaw")) return FaceArea::mouth;
    if (starts("B_Ear")) return FaceArea::other;
    // By place, not name: the rig names the middle of the lower lip and the chin B_Forehead_11_C to _17_C, and a smile's
    // cheeks beside the nose B_Chin_00.
    const int root = rig.find("B_face_com"), eye = rig.find("B_Eyeball_L"), lip = rig.find("B_Lip_00_L");
    if (root < 0 || eye < 0 || lip < 0 || rig.bones[static_cast<std::size_t>(bone)].parent != root)
        return starts("B_Chin") ? FaceArea::mouth : FaceArea::other;
    const float height = rig.bones[static_cast<std::size_t>(bone)].rest[1];
    const float eyes = rig.bones[static_cast<std::size_t>(eye)].rest[1], top = rig.bones[static_cast<std::size_t>(lip)].rest[1];
    if (height < top + .25f * (eyes - top)) return FaceArea::mouth;
    return height > eyes ? FaceArea::brows : FaceArea::other;
}

float faceShareOf(const Rig& rig, int bone, FaceArea part) {
    if (part == FaceArea::other) return 1.f;
    const auto area = faceAreaOf(rig, bone);
    const int root = rig.find("B_face_com"), eye = rig.find("B_Eyeball_L"), lip = rig.find("B_Lip_00_L");
    if (root < 0 || eye < 0 || lip < 0 || rig.bones[static_cast<std::size_t>(bone)].parent != root) return area == part ? 1.f : 0.f;
    // Heights in the face: the mouth's line (see faceAreaOf), the lowest lid, the eyes' middle and the lids' crease.
    const float eyes = rig.bones[static_cast<std::size_t>(eye)].rest[1], top = rig.bones[static_cast<std::size_t>(lip)].rest[1];
    const float line = top + .25f * (eyes - top);
    float lid = eyes;
    for (const auto& b : rig.bones)
        if (b.parent == root && b.name.rfind("B_Eyeside", 0) == 0) lid = (std::min)(lid, b.rest[1]);
    if (!(lid > line)) return area == part ? 1.f : 0.f;
    const float crease = eyes + (eyes - lid), from = eyes + .5f * (crease - eyes);
    const float height = rig.bones[static_cast<std::size_t>(bone)].rest[1];
    if (area == part) return 1.f;
    switch (part) {
    case FaceArea::mouth: return area == FaceArea::other ? std::clamp((lid - height) / (lid - line), 0.f, 1.f) : 0.f;
    case FaceArea::eyes: return area == FaceArea::other && height < lid ? std::clamp((height - line) / (lid - line), 0.f, 1.f) : 0.f;
    case FaceArea::brows: return area == FaceArea::eyes ? std::clamp((height - from) / (crease - from), 0.f, 1.f) : 0.f;
    default: return 0.f;
    }
}

Vec3 faceSizeOf(const std::vector<Vec3>& rest, const std::vector<Vec3>& drawn) {
    Vec3 size{1.f, 1.f, 1.f};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        std::vector<float> ratios;
        for (std::size_t b = 0; b < rest.size() && b < drawn.size(); ++b)
            if (std::abs(rest[b][axis]) > .04f && std::isfinite(drawn[b][axis])) ratios.push_back(drawn[b][axis] / rest[b][axis]);
        if (ratios.size() < 8) continue;
        std::nth_element(ratios.begin(), ratios.begin() + static_cast<std::ptrdiff_t>(ratios.size() / 2), ratios.end());
        const float middle = ratios[ratios.size() / 2];
        if (std::isfinite(middle) && std::abs(middle - 1.f) > .015f) size[axis] = std::clamp(middle, .7f, 1.3f);
    }
    return size;
}

FaceHead readFaceHead(const std::string& name, const std::vector<unsigned char>& bytes, const Rig& rig) {
    FaceHead head;
    head.name = name;
    head.place.resize(rig.bones.size());
    head.turn.resize(rig.bones.size());
    head.known.assign(rig.bones.size(), false);
    for (std::size_t b = 0; b < rig.bones.size(); ++b) {
        head.place[b] = rig.bones[b].rest;
        head.turn[b] = rig.bones[b].bind;
    }
    // "PAR " and a count at 0x10; from 0x14, records of 196 bytes: the bone's 32-bit id (its 24-bit hash above the low
    // byte), then 48 floats, the local turn at 35-38 and the local place at 39-41.
    constexpr std::size_t header = 0x14, record = 196;
    if (bytes.size() < header || std::memcmp(bytes.data(), "PAR ", 4) != 0) return head;
    std::uint32_t count = 0;
    std::memcpy(&count, bytes.data() + 0x10, 4);
    const int root = rig.find("B_face_com");
    if (root < 0 || count > (bytes.size() - header) / record) return head;
    for (std::uint32_t k = 0; k < count; ++k) {
        const auto* r = bytes.data() + header + std::size_t(k) * record;
        std::uint32_t id = 0;
        std::memcpy(&id, r, 4);
        const auto found = rig.byHash.find(id >> 8);
        if (found == rig.byHash.end() || rig.bones[found->second].parent != root) continue;
        // A record is kept against the bone's second parent: only those kept against the face's root (all but the
        // tongue and the neck's front) are places in the face. A skeleton that does not say: within a few centimetres.
        const auto& bone = rig.bones[found->second];
        if (bone.second >= 0 && bone.second != root) continue;
        float f[48];
        std::memcpy(f, r + 4, sizeof f);
        const auto b = found->second;
        const Vec3 place{f[39], f[40], f[41]};
        Quat turn{f[35], f[36], f[37], f[38]};
        const auto& rest = bone.rest;
        const float off = std::sqrt((place[0] - rest[0]) * (place[0] - rest[0]) + (place[1] - rest[1]) * (place[1] - rest[1]) +
                                    (place[2] - rest[2]) * (place[2] - rest[2]));
        const float length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
        // A head reshapes a face by centimetres (an ogre's by up to six from its skeleton's).
        if (!(off < (bone.second >= 0 ? .15f : .03f)) || !(std::abs(length - 1.f) < .01f)) continue;
        for (auto& c : turn) c /= length;
        head.place[b] = place;
        head.turn[b] = turn;
        head.known[b] = true;
    }
    return head;
}

int matchFaceHead(const std::vector<FaceHead>& heads, const Rig& rig, const std::vector<Vec3>& drawn, float* distance) {
    const int root = rig.find("B_face_com");
    const auto middle = [&](const auto& placeOf) {
        std::vector<float> d;
        for (std::size_t b = 0; b < rig.bones.size() && b < drawn.size(); ++b) {
            if (rig.bones[b].parent != root || !std::isfinite(drawn[b][0])) continue;
            const auto& p = placeOf(b);
            d.push_back(std::sqrt((drawn[b][0] - p[0]) * (drawn[b][0] - p[0]) + (drawn[b][1] - p[1]) * (drawn[b][1] - p[1]) +
                                  (drawn[b][2] - p[2]) * (drawn[b][2] - p[2])));
        }
        if (d.size() < 16) return std::numeric_limits<float>::infinity();
        std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
        return d[d.size() / 2];
    };
    if (root < 0) return -1;
    int best = -1;
    float nearest = middle([&](std::size_t b) { return rig.bones[b].rest; });
    for (std::size_t h = 0; h < heads.size(); ++h) {
        if (heads[h].place.size() != rig.bones.size()) continue;
        const float d = middle([&](std::size_t b) { return heads[h].place[b]; });
        if (d < nearest) nearest = d, best = static_cast<int>(h);
    }
    if (distance) *distance = nearest;
    return best;
}

FaceArea faceAreaNamed(const std::string& part) {
    return part == "brows" ? FaceArea::brows : part == "eyes" ? FaceArea::eyes : part == "mouth" ? FaceArea::mouth : FaceArea::other;
}

// ---- Cache -----------------------------------------------------------------------------

namespace {
constexpr std::uint32_t cacheMagic = 0x314d5346;  // "FSM1"
}

bool writeMotion(const std::filesystem::path& path, const Motion& motion) {
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    const auto temporary = std::filesystem::path(path.wstring() + L".tmp");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        const auto put = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
        put(cacheMagic);
        put(static_cast<std::uint32_t>(motion.name.size()));
        out.write(motion.name.data(), static_cast<std::streamsize>(motion.name.size()));
        put(motion.fps);
        put(motion.frames);
        put(motion.leg);
        put(motion.yaw);
        put(static_cast<std::uint32_t>(motion.travels));
        // A slot's byte: 1 present, 3 present and laid over other animation. Older readers take any nonzero as present.
        for (int slot = 0; slot < sCount; ++slot) put(static_cast<std::uint8_t>(motion.has[slot] ? (motion.overlay[slot] ? 3 : 1) : 0));
        put(motion.rest);
        out.write(reinterpret_cast<const char*>(motion.turns.data()), static_cast<std::streamsize>(motion.turns.size() * sizeof(Quat)));
        out.write(reinterpret_cast<const char*>(motion.places.data()), static_cast<std::streamsize>(motion.places.size() * sizeof(Vec3)));
        if (!out) return false;
    }
    std::filesystem::rename(temporary, path, ignored);
    if (ignored) {
        std::filesystem::remove(path, ignored);
        std::filesystem::rename(temporary, path, ignored);
    }
    return !ignored;
}

std::shared_ptr<const Motion> readMotion(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > std::size_t{512} * 1024 * 1024) return {};
    std::ifstream in(path, std::ios::binary);
    const auto get = [&](auto& value) { return static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof(value))); };
    auto motion = std::make_shared<Motion>();
    std::uint32_t magic = 0, length = 0, travels = 0;
    if (!get(magic) || magic != cacheMagic || !get(length) || length > 4096) return {};
    motion->name.resize(length);
    if (!in.read(motion->name.data(), length) || !get(motion->fps) || !get(motion->frames) || !get(motion->leg) ||
        !get(motion->yaw) || !get(travels)) return {};
    motion->travels = travels != 0;
    motion->column.fill(-1);
    for (int slot = 0; slot < sCount; ++slot) {
        std::uint8_t has = 0;
        if (!get(has)) return {};
        motion->has[slot] = has != 0;
        motion->overlay[slot] = has == 3;
        if (has) motion->column[slot] = motion->columns++;
    }
    if (!get(motion->rest) || !motion->frames || motion->frames > 200000 || !(motion->fps > 0.f) || !std::isfinite(motion->fps) ||
        !(motion->leg > 1e-4f) || !std::isfinite(motion->leg)) return {};
    const auto turns = std::size_t(motion->frames) * motion->columns, places = std::size_t(motion->frames) * sFingers;
    const auto here = in.tellg();
    if (here < 0 || turns * sizeof(Quat) + places * sizeof(Vec3) != size - static_cast<std::size_t>(here)) return {};
    motion->turns.resize(turns);
    motion->places.resize(places);
    if (!in.read(reinterpret_cast<char*>(motion->turns.data()), static_cast<std::streamsize>(turns * sizeof(Quat))) ||
        !in.read(reinterpret_cast<char*>(motion->places.data()), static_cast<std::streamsize>(places * sizeof(Vec3)))) return {};
    const auto sane = [](const auto& values) {
        return std::all_of(values.begin(), values.end(), [](const auto& v) {
            return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x) && std::abs(x) < 1e5f; });
        });
    };
    if (!sane(motion->turns) || !sane(motion->places) || !sane(motion->rest)) return {};
    return motion;
}

}
