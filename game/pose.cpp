#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "pose.h"

#include "addresses.h"
#include "outsiders.h"
#include "config.h"
#include "mem.h"
#include "routes.h"
#include "world.h"
#include "../core/motion.h"
#include "../core/sim.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

extern "C" {
extern void* FapsFrameNext0;
extern void* FapsFrameNext1;
void FapsFrameEntry0();
void FapsFrameEntry1();
void FapsFrameTick();
}

// The pose pipeline and model layout were worked out for Kliffhanger (motion.cpp, by TAS-69).
namespace faps {
namespace {
using namespace DirectX;
using mem::pointer;
using mem::read;

XMMATRIX load(const Matrix& values) { return XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(values.data())); }
void store(Matrix& values, const XMMATRIX& matrix) { XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(values.data()), matrix); }
bool sane(const Matrix& values) {
    return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e5f; });
}

// A live skeleton, matched to one of the game's.
struct Skeleton {
    std::uint32_t count = 0;
    bool body = false;  // the whole biped, root to feet
    bool toeless = false;  // that but for the toes: the body of someone who has none (bodyIn)
    std::vector<std::int32_t> parents;
    std::vector<std::uint32_t> hashes;
    std::shared_ptr<const Binding> binding;
    std::vector<int> jointOf;  // rig bone -> live joint, -1 when absent
    int root = -1;
    std::uintptr_t bonesAt = 0, hashesAt = 0;  // where its joints and hashes were read from
};

// Whether the skeleton at `address` is still the one read there: as many joints, kept where they were. One let go and
// built again in the same place - a part rebuilt, a model streamed in - is read afresh.
bool unchanged(std::uintptr_t address, const Skeleton& bones) {
    std::uint32_t count = 0;
    return read(address + 0x50, count) && count == bones.count && pointer(address + 0x58) == bones.bonesAt &&
           pointer(address + 0xa8) == bones.hashesAt;
}

struct Reference {
    std::uintptr_t actor = 0, skeleton = 0;
    std::shared_ptr<const Skeleton> bones;
    std::uint64_t seen = 0;  // when an upload last showed it holding that skeleton
    std::uintptr_t locals = 0;  // its local pose buffer ([[reference+0x88]]) then
};

struct Watched {
    // Whose all of this is, by the game's key for them (0 not known). The game gives the memory of a character it lets go
    // of to the next one: what was read of the last must never be taken for the next one's, nor measured as theirs.
    std::uint32_t who = 0;
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;       // rig order
    std::uint64_t seen = 0;           // GetTickCount64 of the last time the game posed them
    std::uint64_t builtAt = 0;        // when the build was last read from what is drawn
    Girth girth;                      // how full the body is drawn, from its bones' scale (shaping mods)
    bool haveGirth = false;
    // Whether a whole body was seen on them (`bodyOf` says of whom), and since when only one without toes was.
    bool whole = false;
    std::uint32_t bodyOf = 0;
    std::uint64_t toelessSince = 0;
    std::shared_ptr<const BodyPose> pose;
    std::uint64_t posedAt = 0, shownAt = 0, uploadedAt = 0;
    unsigned uploads = 0, missed = 0, repaired = 0;  // since the last report: frames, without the pose, put right
    std::uint64_t reportedAt = 0;
    // The game's own pose as it last posed them, before F.A.P.S's, for those asked for (wantOwnPose).
    bool wantsOwn = false;
    std::vector<Matrix> own;  // rig order
    std::uint64_t ownAt = 0;
    Placement ownPlace;
};

SRWLOCK lock = SRWLOCK_INIT;  // guards the next four
std::vector<std::shared_ptr<const Binding>> bindings;
std::unordered_map<std::uintptr_t, Watched> watched;                          // by actor
std::unordered_map<std::uintptr_t, Reference> references;                     // by skeleton reference
std::unordered_map<std::uintptr_t, std::shared_ptr<const Skeleton>> skeletons;  // by skeleton
std::atomic<std::size_t> watchedCount{0}, referenceCount{0};

struct Shared {
    Shared() { AcquireSRWLockShared(&lock); }
    ~Shared() { ReleaseSRWLockShared(&lock); }
};
struct Exclusive {
    Exclusive() { AcquireSRWLockExclusive(&lock); }
    ~Exclusive() { ReleaseSRWLockExclusive(&lock); }
};

std::atomic<unsigned> frameCount{0};  // the game's frames, counted at their start (FapsFrameTick)

constexpr std::uint64_t poseLapse = 400;  // ms without a new pose before the game has the body back

std::shared_ptr<const Skeleton> readSkeleton(std::uintptr_t address) {
    std::uint32_t count = 0, hashCount = 0;
    if (!read(address + 0x50, count) || !count || count > 2048 || !read(address + 0xb0, hashCount) || hashCount != count) return {};
    auto made = std::make_shared<Skeleton>();
    made->count = count;
    struct Row { std::uint32_t index, hash; };
    std::vector<Row> rows(count);
    const auto bones = pointer(address + 0x58), hashes = pointer(address + 0xa8);
    if (!bones || !hashes || !mem::copy(rows.data(), hashes, count * sizeof(Row))) return {};
    made->bonesAt = bones;
    made->hashesAt = hashes;
    made->parents.resize(count);
    made->hashes.assign(count, 0);
    for (std::uint32_t i = 0; i < count; ++i)
        if (!read(bones + i * 0xb0 + 0x84, made->parents[i]) || made->parents[i] < -1 || made->parents[i] >= static_cast<std::int32_t>(i)) return {};
    for (const auto& row : rows) {
        if (row.index >= count) return {};
        made->hashes[row.index] = row.hash >> 8;
    }
    std::unordered_map<std::uint32_t, int> byHash;
    for (std::uint32_t i = 0; i < count; ++i) byHash.emplace(made->hashes[i], static_cast<int>(i));
    // The game skeleton this one holds most of; of those nearly whole, the larger.
    float best = 0.f;
    std::size_t bestShared = 0;
    for (const auto& binding : bindings) {
        std::size_t shared = 0;
        for (const auto& bone : binding->rig->bones) shared += byHash.count(bone.hash);
        const float score = static_cast<float>(shared) / binding->rig->bones.size();
        // A harpy's has few joints besides those any person has, so a part of a person's (a cloak, a sleeve) can hold most of
        // it: it is hers only when it is all there, and most of the part with it. So for any other of a creature's.
        if ((score < .95f || shared * 2 < count) && binding->rig->path.find("/1_pc/") == std::string::npos) continue;
        if (!shared || !(score > best + .005f || (score > best - .005f && shared > bestShared))) continue;
        best = score;
        bestShared = shared;
        made->binding = binding;
    }
    if (!made->binding) return made;
    const auto& rig = *made->binding->rig;
    made->jointOf.assign(rig.bones.size(), -1);
    for (std::size_t i = 0; i < rig.bones.size(); ++i) {
        const auto found = byHash.find(rig.bones[i].hash);
        if (found != byHash.end()) made->jointOf[i] = found->second;
    }
    made->root = made->jointOf[made->binding->root];
    // The whole body: every joint the fit drives is here, in the same order of parents.
    made->body = made->root >= 0 && made->parents[made->root] < 0;
    bool toes = true;
    for (std::size_t c = 0; c < made->binding->core.size() && made->body; ++c) {
        const int slot = made->binding->slot[c], joint = made->jointOf[made->binding->core[c]];
        if (joint < 0) {
            made->body = slot >= sFingers || slot == sLToe || slot == sRToe;
            toes &= slot >= sFingers;
        } else if (made->binding->parent[c] >= 0) {
            made->body = made->parents[joint] == made->jointOf[made->binding->core[made->binding->parent[c]]];
        }
    }
    made->toeless = made->body && !toes;
    made->body = made->body && toes;
    if (count >= 60)
        LOG("A character part with %u joints is %s (%.0f%% of it)%s.", count, rig.path.c_str(), best * 100.f, made->body ? ", the whole body" : made->toeless ? ", a whole body without toes" : "");
    return made;
}

constexpr std::uint64_t toelessAfter = 1500;  // ms

std::shared_ptr<const Skeleton> skeletonAt(std::uintptr_t address) {
    {
        Shared guard;
        if (const auto found = skeletons.find(address); found != skeletons.end() && unchanged(address, *found->second)) return found->second;
    }
    Exclusive guard;
    auto made = readSkeleton(address);
    if (!made) return {};
    if (skeletons.size() > 256) skeletons.clear();
    skeletons[address] = made;
    return made;
}

std::uintptr_t skeletonOf(std::uintptr_t reference) {
    std::uint8_t slot = 0;
    if (!reference || !read(reference + 0x28, slot) || slot > 1) return 0;
    return pointer(pointer(reference + 0x18 + slot * sizeof(void*)) + 0x68);
}

// The heads the game puts on each skeleton, by its path (see setFaceHeads).
std::mutex headLock;
std::unordered_map<std::string, std::shared_ptr<const std::vector<FaceHead>>> headsByRig;

// Turns the body's joints in local matrices. Each joint keeps its own scale, and the joints below it sit where its turn
// alone puts them, so a body mod's scaled thigh cannot lengthen or shorten the shin as the knee bends.
void turnLocals(std::uintptr_t actor, const Skeleton& bones, const BodyPose& pose, std::vector<Matrix>& locals, std::vector<bool>& changed,
                bool withFace = false) {
    changed.assign(locals.size(), false);
    const float w = std::clamp(pose.weight, 0.f, 1.f);
    const float across = pose.placeWeight < 0.f ? w : std::clamp(pose.placeWeight, 0.f, 1.f);
    if (w <= 0.f || pose.binding != bones.binding) return;
    // The face an expression's shape goes on over. The game draws each character's face bones where their head puts them
    // (see FaceHead) - Damiane's up to 13 mm from the shared skeleton's - and her expressions move her face from there:
    // from the skeleton's rest, her face grew and her lids fell short of her eyes wherever an expression went on. The
    // head is told from the face drawn this frame, and checked again every few seconds; with no head of the game's
    // near it, the face's size against the skeleton's (see faceSizeOf), eased over frames, stands in.
    const FaceHead* head = nullptr;
    Vec3 faceSize{1.f, 1.f, 1.f};
    float headApart = 0.f;
    if (withFace && bones.binding && bones.binding->rig) {
        const auto& rig = *bones.binding->rig;
        const int root = rig.find("B_face_com");
        std::vector<Vec3> placed(rig.bones.size(), Vec3{NAN, NAN, NAN}), rests, drawn;
        for (std::size_t b = 0; root >= 0 && b < rig.bones.size(); ++b) {
            if (rig.bones[b].parent != root || b >= bones.jointOf.size()) continue;
            const int joint = bones.jointOf[b];
            if (joint < 0 || static_cast<std::size_t>(joint) >= locals.size()) continue;
            const auto& m = locals[static_cast<std::size_t>(joint)];
            placed[b] = {m[12], m[13], m[14]};
            rests.push_back(rig.bones[b].rest);
            drawn.push_back(placed[b]);
        }
        std::shared_ptr<const std::vector<FaceHead>> heads;
        {
            std::lock_guard guard(headLock);
            if (const auto found = headsByRig.find(rig.path); found != headsByRig.end()) heads = found->second;
        }
        struct Worn {
            std::shared_ptr<const std::vector<FaceHead>> heads;
            int index = -1;
            float apart = 0.f;
            unsigned frames = 0;
        };
        static std::unordered_map<std::uintptr_t, Worn> worn;  // by character; game thread only
        auto& mine = worn[actor];
        if (heads && (mine.heads != heads || ++mine.frames > 300)) {
            mine.heads = heads;
            mine.frames = 0;
            mine.index = matchFaceHead(*heads, rig, placed, &mine.apart);
        }
        if (mine.heads && mine.index >= 0 && static_cast<std::size_t>(mine.index) < mine.heads->size()) {
            head = &(*mine.heads)[static_cast<std::size_t>(mine.index)];
            headApart = mine.apart;
        } else {
            const auto now = faceSizeOf(rests, drawn);
            static std::unordered_map<std::uintptr_t, Vec3> sizes;  // by character; game thread only
            auto [known, fresh] = sizes.try_emplace(actor, now);
            if (!fresh)
                for (int i = 0; i < 3; ++i) known->second[i] += (now[i] - known->second[i]) * .1f;
            faceSize = known->second;
        }
    }
#ifndef FAPS_RELEASE
    // Dev: how far the face the game draws for a character sits from its skeleton's rest, once per character - the face
    // an expression's bones are taken away from.
    if (withFace && bones.binding && bones.binding->rig) {
        static std::set<std::uintptr_t> told;
        if (told.insert(actor).second) {
            const auto& rig = *bones.binding->rig;
            const int root = rig.find("B_face_com");
            std::vector<std::pair<float, std::string>> distant, turned;
            float total = 0.f;
            int count = 0;
            for (std::size_t b = 0; root >= 0 && b < rig.bones.size(); ++b) {
                if (rig.bones[b].parent != root || b >= bones.jointOf.size()) continue;
                const int joint = bones.jointOf[b];
                if (joint < 0 || static_cast<std::size_t>(joint) >= locals.size()) continue;
                XMVECTOR scale, turn, place;
                if (!splitJoint(load(locals[joint]), scale, turn, place)) continue;
                const auto& rest = rig.bones[b];
                const float mm = 1000.f * XMVectorGetX(XMVector3Length(place - XMVectorSet(rest.rest[0], rest.rest[1], rest.rest[2], 0.f)));
                const float dot = std::abs(XMVectorGetX(XMVector4Dot(XMQuaternionNormalize(turn), XMVectorSet(rest.bind[0], rest.bind[1], rest.bind[2], rest.bind[3]))));
                distant.push_back({mm, rest.name});
                turned.push_back({2.f * std::acos(std::clamp(dot, 0.f, 1.f)) * 57.2958f, rest.name});
                total += mm;
                ++count;
            }
            std::sort(distant.rbegin(), distant.rend());
            std::sort(turned.rbegin(), turned.rend());
            std::string text;
            char item[96];
            for (std::size_t k = 0; k < 10 && k < distant.size(); ++k) {
                std::snprintf(item, sizeof item, " %s %.1f mm", distant[k].second.c_str(), distant[k].first);
                text += item;
            }
            text += " | turned:";
            for (std::size_t k = 0; k < 6 && k < turned.size(); ++k) {
                std::snprintf(item, sizeof item, " %s %.1f deg", turned[k].second.c_str(), turned[k].first);
                text += item;
            }
            const char* who = playableName(characterKey(actor));
            DEV_LOG("[face] the drawn face of %s (%s) against its skeleton's rest: %d bones, %.2f mm on average; %s%s (%.2f mm apart in the "
                    "middle); size if no head %.3f %.3f %.3f; furthest:%s", who ? who : "an NPC", rig.path.c_str(), count, count ? total / count : 0.f,
                    head ? "wears head " : "no head of the game's near it", head ? head->name.c_str() : "", 1000.f * headApart, faceSize[0],
                    faceSize[1], faceSize[2], text.c_str());
            // Every face bone's drawn place, in micrometres in its face root's axes, twenty to a line, for fitting offline.
            std::string places;
            int listed = 0;
            for (std::size_t b = 0; root >= 0 && b < rig.bones.size(); ++b) {
                if (rig.bones[b].parent != root || b >= bones.jointOf.size()) continue;
                const int joint = bones.jointOf[b];
                if (joint < 0 || static_cast<std::size_t>(joint) >= locals.size()) continue;
                const auto& m = locals[static_cast<std::size_t>(joint)];
                std::snprintf(item, sizeof item, " %s=%d,%d,%d", rig.bones[b].name.c_str(), static_cast<int>(std::lround(m[12] * 1e6f)),
                              static_cast<int>(std::lround(m[13] * 1e6f)), static_cast<int>(std::lround(m[14] * 1e6f)));
                places += item;
                if (++listed % 20 == 0) {
                    DEV_LOG("[face] drawn places of %s:%s", who ? who : "an NPC", places.c_str());
                    places.clear();
                }
            }
            if (!places.empty()) DEV_LOG("[face] drawn places of %s:%s", who ? who : "an NPC", places.c_str());
        }
    }
#endif
    // Expressions go onto the face the game has drawn this frame - once, where the frame is finished - before the body
    // is posed, so the face rides the head wherever it is put.
    if (withFace && bones.binding && bones.binding->rig)
        for (const auto& move : pose.face) {
            const int joint = move.bone >= 0 && static_cast<std::size_t>(move.bone) < bones.jointOf.size() ? bones.jointOf[move.bone] : -1;
            if (joint < 0 || static_cast<std::size_t>(joint) >= locals.size()) continue;
            if (static_cast<std::size_t>(move.bone) >= bones.binding->rig->bones.size()) continue;
            XMVECTOR scale, turn, place;
            if (!splitJoint(load(locals[joint]), scale, turn, place)) continue;
            // The expression's shape from the bone's rest on the face the character wears (their head's, or the
            // skeleton's at the face's size), and the drawn face taken that far towards it.
            const auto& rest = bones.binding->rig->bones[static_cast<std::size_t>(move.bone)];
            const auto b = static_cast<std::size_t>(move.bone);
            const bool own = head && b < head->known.size() && head->known[b];
            const auto& restTurn = own ? head->turn[b] : rest.bind;
            const auto change = XMQuaternionNormalize(XMVectorSet(move.turn[0], move.turn[1], move.turn[2], move.turn[3]));
            const auto shapeTurn = XMQuaternionNormalize(XMQuaternionMultiply(change, XMQuaternionNormalize(XMVectorSet(restTurn[0], restTurn[1], restTurn[2], restTurn[3]))));
            const auto shapePlace = own ? XMVectorSet(head->place[b][0] + move.shift[0], head->place[b][1] + move.shift[1], head->place[b][2] + move.shift[2], 0.f)
                                  : head ? XMVectorSet(rest.rest[0] + move.shift[0], rest.rest[1] + move.shift[1], rest.rest[2] + move.shift[2], 0.f)
                                         : XMVectorSet((rest.rest[0] + move.shift[0]) * faceSize[0], (rest.rest[1] + move.shift[1]) * faceSize[1],
                                                       (rest.rest[2] + move.shift[2]) * faceSize[2], 0.f);
            const float share = std::clamp(move.weight, 0.f, 1.f) * w;
            if (XMVectorGetX(XMVector4Dot(shapeTurn, turn)) < 0.f) turn = -turn;
            const auto shapeScale = XMVectorClamp(XMVectorSet(move.scale[0], move.scale[1], move.scale[2], 0.f), XMVectorReplicate(.2f), XMVectorReplicate(4.f));
            scale = XMVectorMultiply(scale, XMVectorLerp(XMVectorSet(1, 1, 1, 0), shapeScale, share));
            auto result = XMMatrixScalingFromVector(scale) * XMMatrixRotationQuaternion(XMQuaternionNormalize(XMQuaternionSlerp(turn, shapeTurn, share)));
            result.r[3] = XMVectorSetW(XMVectorLerp(place, shapePlace, share), 1.f);
            Matrix out;
            store(out, result);
            if (!sane(out)) continue;
            locals[joint] = out;
            changed[joint] = true;
        }
    const auto quat = [](const Quat& q) { return XMQuaternionNormalize(XMVectorSet(q[0], q[1], q[2], q[3])); };
    // The root where it belongs in the world, against wherever the character is now.
    Quat rootTurn = pose.fit.rootTurn;
    Vec3 rootPlace = pose.fit.rootPlace;
    Placement here;
    if (pose.inWorld && readDrawnPlacement(actor, here)) {
        const auto turn = XMQuaternionNormalize(XMVectorSet(here.rotation[0], here.rotation[1], here.rotation[2], here.rotation[3]));
        const auto scale = XMVectorSet(here.scale[0], here.scale[1], here.scale[2], 1.f);
        const auto place = XMVector3InverseRotate(XMVectorSet(pose.worldPlace[0] - here.position[0], pose.worldPlace[1] - here.position[1],
                                                             pose.worldPlace[2] - here.position[2], 0.f), turn) / scale;
        const auto root = XMQuaternionMultiply(quat(pose.worldTurn), XMQuaternionInverse(turn));
        if (XMVectorGetX(XMVector3Length(place)) < 60.f) {
            XMFLOAT4 r;
            XMStoreFloat4(&r, root);
            rootTurn = {r.x, r.y, r.z, r.w};
            rootPlace = {XMVectorGetX(place), XMVectorGetY(place), XMVectorGetZ(place)};
        }
    }
    const int top = bones.root;
    if (!pose.jointsOnly && top >= 0 && static_cast<std::size_t>(top) < locals.size()) {
        XMVECTOR scale, prior, where;
        if (splitJoint(load(locals[top]), scale, prior, where)) {
            auto result = XMMatrixScalingFromVector(scale) * XMMatrixRotationQuaternion(XMQuaternionSlerp(prior, quat(rootTurn), w));
            const auto to = XMVectorSet(rootPlace[0], rootPlace[1], rootPlace[2], 0);
            // Across the floor by `across`, up and down by the blend: a body blending out where it walked to stays there.
            const auto at = XMVectorSelect(XMVectorLerp(where, to, across), XMVectorLerp(where, to, w), XMVectorSelectControl(0, 1, 0, 0));
            result.r[3] = XMVectorSetW(at, 1.f);
            Matrix out;
            store(out, result);
            if (sane(out)) {
                locals[top] = out;
                changed[top] = true;
            }
        }
    }
    std::vector<RigidJoint> joints;
    joints.reserve(pose.fit.joints.size());
    for (const auto& joint : pose.fit.joints) {
        const int at = joint.bone >= 0 && static_cast<std::size_t>(joint.bone) < bones.jointOf.size() ? bones.jointOf[joint.bone] : -1;
        if (at >= 0) joints.push_back({at, joint.local, joint.placed, joint.place, joint.size});
    }
    // Below the root, from the root as it now stands.
    std::vector<bool> posed;
    poseRigidly(bones.parents, locals, joints, w, posed);
    for (std::size_t i = 0; i < locals.size(); ++i) changed[i] = changed[i] || posed[i];
}

// The game's own pose of a character asked for, as it posed them just now - before any of F.A.P.S's - and where they
// stood: what a hold from outside a scene reads their hand from and reaches their arm from.
void keepOwnPose(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& locals, std::uint64_t now) {
    {
        Shared guard;
        const auto found = watched.find(actor);
        if (found == watched.end() || !found->second.wantsOwn) return;
    }
    if (!bones.binding || !bones.binding->rig) return;
    Placement stood;
    if (!readPlacement(actor, stood)) return;
    const auto& rig = *bones.binding->rig;
    std::vector<Matrix> own(rig.bones.size());
    for (std::size_t i = 0; i < rig.bones.size(); ++i) {
        const int joint = i < bones.jointOf.size() ? bones.jointOf[i] : -1;
        if (joint >= 0 && static_cast<std::size_t>(joint) < locals.size() && locals[static_cast<std::size_t>(joint)][15] != 0.f) {
            own[i] = locals[static_cast<std::size_t>(joint)];
            continue;
        }
        const auto& bone = rig.bones[i];
        auto rest = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(bone.bind[0], bone.bind[1], bone.bind[2], bone.bind[3])));
        rest.r[3] = XMVectorSet(bone.rest[0], bone.rest[1], bone.rest[2], 1);
        store(own[i], rest);
    }
    Exclusive guard;
    const auto found = watched.find(actor);
    if (found == watched.end() || !found->second.wantsOwn || !found->second.binding) return;
    found->second.own = std::move(own);
    found->second.ownAt = now;
    found->second.ownPlace = stood;
}

std::shared_ptr<const BodyPose> currentPose(std::uintptr_t actor) {
    std::shared_ptr<const BodyPose> pose;
    std::uint32_t of = 0;
    {
        Shared guard;
        const auto found = watched.find(actor);
        if (found == watched.end() || !found->second.pose || GetTickCount64() - found->second.posedAt > poseLapse) return {};
        pose = found->second.pose;
        of = found->second.who;
    }
    // Made for whoever stood there before: never for the one there now.
    const auto who = characterKey(actor);
    if (of && who && who != of) return {};
    return pose;
}

// Keeps the character's build: each joint's length and scale. What is drawn is the better source, since body mods
// reshape the skeleton there, after the game's own animation.
void keepBuild(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& locals, bool drawn) {
    const auto& rig = *bones.binding->rig;
    const auto now = GetTickCount64();
    // How full the body is drawn - its bones' scale across themselves, before it is taken out of the build - read
    // before the lock is taken, the game waiting on it.
    Girth drawnGirth;
    bool measured = false;
    if (drawn) {
        std::vector<Matrix> raw(rig.bones.size());
        measured = true;
        for (std::size_t i = 0; i < rig.bones.size(); ++i) {
            const int joint = bones.jointOf[i];
            if (joint >= 0 && static_cast<std::size_t>(joint) < locals.size() && locals[static_cast<std::size_t>(joint)][15] != 0.f) raw[i] = locals[static_cast<std::size_t>(joint)];
            else if (rig.bones[i].name.rfind("Bip01", 0) == 0) measured = false;
        }
        if (measured) drawnGirth = measureGirth(rig, raw);
    }
    const auto who = characterKey(actor);
    Exclusive guard;
    const auto found = watched.find(actor);
    if (found == watched.end()) return;
    auto& state = found->second;
    if (who && state.who != who) {
        // Another character there now: nothing of the last is theirs, a pose included. (Or the first one seen.)
        const bool wantsOwn = state.wantsOwn, another = state.who || state.binding;
        if (another) state = {};
        state.who = who;
        state.wantsOwn = wantsOwn;
        // The joints of a pose step can still be the last one's: theirs are taken once they are drawn.
        if (another && !drawn) return;
    }
    if (!drawn) {
        state.seen = now;
        if (state.builtAt) return;
    } else state.builtAt = now;
    state.binding = bones.binding;
    state.locals.resize(rig.bones.size());
    // Each bone's true length, whatever scale a body mod gives the joint above it: the fit poses it that way, and so is
    // it drawn (turnLocals).
    const auto rigid = rigidLocals(bones.parents, locals);
    if (drawn && measured) {
        state.girth = drawnGirth;
        state.haveGirth = true;
    }
    for (std::size_t i = 0; i < rig.bones.size(); ++i) {
        const int joint = bones.jointOf[i];
        // The drawn matrix of a joint under a squashed one says nothing; it was left at zero.
        if (joint >= 0 && locals[joint][15] != 0.f) {
            state.locals[i] = rigid[joint];
            continue;
        }
        // A bone this body lacks rests.
        const auto& bone = rig.bones[i];
        auto rest = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(bone.bind[0], bone.bind[1], bone.bind[2], bone.bind[3])));
        rest.r[3] = XMVectorSet(bone.rest[0], bone.rest[1], bone.rest[2], 1);
        store(state.locals[i], rest);
    }
}

// ---- Before the helper bones -----------------------------------------------------------

using Helpers = std::uintptr_t (*)(void*, void*);
void* nextHelpers0 = nullptr;
void* nextHelpers1 = nullptr;

// A character's pose goes into their local pose before the helper bones only if the game drew them within the last
// 150 ms, and only into the local pose buffer they had then. Posed into once the camera had left them (for up to a
// second, into whatever buffer they had), NPCs crashed the game with matrices written into memory it had let go: posing
// only the player, or nobody, or with the camera still, never did. Dev builds can change both: [Debug] InjectDrawnMs
// (20-5000) and InjectSameBuffer (0 or 1). Read again at most once a second.
std::atomic<unsigned long long> injectReadAt{0};
std::atomic<unsigned long long> injectWindow{150};
std::atomic<bool> injectSame{true};
void readInjectSettings() {
#ifndef FAPS_RELEASE
    const auto now = GetTickCount64();
    if (const auto at = injectReadAt.load(std::memory_order_relaxed); at && now - at <= 1000) return;
    injectReadAt.store(now, std::memory_order_relaxed);
    injectWindow.store(static_cast<unsigned long long>(std::clamp(config::number(L"Debug", L"InjectDrawnMs", 150), 20, 5000)), std::memory_order_relaxed);
    injectSame.store(config::number(L"Debug", L"InjectSameBuffer", 1) != 0, std::memory_order_relaxed);
#endif
}
unsigned long long injectDrawnMs() {
    readInjectSettings();
    return injectWindow.load(std::memory_order_relaxed);
}
bool injectSameBuffer() {
    readInjectSettings();
    return injectSame.load(std::memory_order_relaxed);
}

// Dev builds: every 10 s, per character, what the step before the helper bones did - poses written (and how long after
// the game last drew them, at most), skipped as not drawn lately, and how often their local pose buffer was not the one
// they were last drawn with - to see what posing does while the camera leaves the cast.
// And at once, each time it happens (six lines a character in 10 s at most): a character's local pose buffer not the one they were
// drawn with (which, from what, in which frame), and a posed character no longer drawn, or drawn again.
enum class InjectNote { written, notDrawn, otherBuffer };
void noteInject(std::uintptr_t actor, InjectNote note, unsigned long long sinceDrawn, std::uintptr_t wasBuffer = 0, std::uintptr_t isBuffer = 0) {
#ifndef FAPS_RELEASE
    struct Counts {
        unsigned written = 0, notDrawn = 0, otherBuffer = 0;
        unsigned long long longest = 0, since = 0;
        bool away = false;                        // not drawn lately, last we looked
        std::uintptr_t lastWas = 0, lastIs = 0;   // the last buffer change told
        unsigned told = 0;                        // lines told at once this 10 s
    };
    static std::mutex guard;
    static std::unordered_map<std::uintptr_t, Counts> counts;
    std::lock_guard held(guard);
    auto& c = counts[actor];
    const auto now = GetTickCount64();
    const unsigned frame = frameCount.load(std::memory_order_relaxed);
    if (!c.since) c.since = now;
    if (note == InjectNote::written) {
        ++c.written;
        c.longest = (std::max)(c.longest, sinceDrawn);
        if (c.away && c.told++ < 6)
            DEV_LOG("[inject] actor %llx is drawn again (frame %u): posed again.", static_cast<unsigned long long>(actor), frame);
        c.away = false;
    } else if (note == InjectNote::notDrawn) {
        ++c.notDrawn;
        if (!c.away && c.told++ < 6)
            DEV_LOG("[inject] actor %llx not drawn for %llu ms (frame %u): not posed until it is drawn again.", static_cast<unsigned long long>(actor),
                    sinceDrawn, frame);
        c.away = true;
    } else {
        ++c.otherBuffer;
        if ((wasBuffer != c.lastWas || isBuffer != c.lastIs) && c.told++ < 6)
            DEV_LOG("[inject] actor %llx (frame %u): its local pose buffer is %llx, not %llx as when last drawn; %s.", static_cast<unsigned long long>(actor),
                    frame, static_cast<unsigned long long>(isBuffer), static_cast<unsigned long long>(wasBuffer),
                    injectSameBuffer() ? "not posed until drawn with it" : "posed anyway (InjectSameBuffer=0)");
        c.lastWas = wasBuffer;
        c.lastIs = isBuffer;
    }
    if (now - c.since < 10000) return;
    DEV_LOG("[inject] actor %llx: %u poses written (up to %llu ms after it was last drawn), %u skipped as not drawn lately, %u times its local "
            "pose buffer was not the one it was last drawn with",
            static_cast<unsigned long long>(actor), c.written, c.longest, c.notDrawn, c.otherBuffer);
    c = {};
    c.since = now;
    if (counts.size() > 64) counts.clear();
#else
    (void)actor;
    (void)note;
    (void)sinceDrawn;
    (void)wasBuffer;
    (void)isBuffer;
#endif
}

// Dev builds: [Debug] PoseWho - 2 everyone (the default), 1 the player only, 0 nobody - for telling whether posing a
// character (into the game's locals before its helper bones, and into its uploads) bears on a crash, with everything
// else - the scene, the camera, holds and moves - as it is. Read again at most once a second.
bool posing(std::uintptr_t actor) {
#ifndef FAPS_RELEASE
    static std::atomic<unsigned long long> readAt{0};
    static std::atomic<int> who{2};
    const auto now = GetTickCount64();
    if (const auto at = readAt.load(std::memory_order_relaxed); !at || now - at > 1000) {
        readAt.store(now, std::memory_order_relaxed);
        who.store(config::number(L"Debug", L"PoseWho", 2), std::memory_order_relaxed);
    }
    const int w = who.load(std::memory_order_relaxed);
    return w >= 2 || (w == 1 && actor == playerActor());
#else
    (void)actor;
    return true;
#endif
}

void inject(std::uintptr_t instance) {
    const auto reference = pointer(instance + 0xa8);
    if (!reference) return;
    Reference known;
    {
        Shared guard;
        const auto found = references.find(reference);
        if (found == references.end()) return;
        known = found->second;
    }
    // The reference still holds the skeleton it was learnt with, that skeleton is still the one read (as many joints,
    // where they were), and an upload showed it so a moment ago. Its joints are written by the count learnt: with only
    // the skeleton's address checked, one let go and built again there with fewer joints, or a reference let go and its
    // memory taken for another's, had this character's pose written past the end of their joints, into whatever the
    // game kept after them.
    if (!known.bones || !(known.bones->body || known.bones->toeless) || skeletonOf(reference) != known.skeleton) return;
    if (!unchanged(known.skeleton, *known.bones)) {
        static std::atomic<int> told{0};
        if (told.fetch_add(1) < 5)
            LOG("A posed character's skeleton was built again in its place (%u joints learnt); it is left alone until it is learnt again.",
                known.bones->count);
        return;
    }
    const auto now = GetTickCount64();
    const auto buffer = pointer(pointer(reference + 0x88));
    // Only for a character the game drew a moment ago, and (when asked) into the same local pose it had then: away
    // from the camera, the game updates a character less and may keep their pose elsewhere, smaller, or let it go.
    if (now - known.seen > injectDrawnMs()) {
        noteInject(known.actor, InjectNote::notDrawn, now - known.seen);
        return;
    }
    if (buffer != known.locals) {
        noteInject(known.actor, InjectNote::otherBuffer, 0, known.locals, buffer);
        if (injectSameBuffer()) return;
    }
    std::vector<Matrix> locals(known.bones->count);
    if (!buffer || !mem::copy(locals.data(), buffer, locals.size() * sizeof(Matrix))) return;
    keepBuild(known.actor, *known.bones, locals, false);
    keepOwnPose(known.actor, *known.bones, locals, now);
    const auto pose = currentPose(known.actor);
    if (!pose || !posing(known.actor)) return;
    std::vector<bool> changed;
    turnLocals(known.actor, *known.bones, *pose, locals, changed);
    bool any = false;
    for (std::size_t i = 0; i < locals.size(); ++i)
        if (changed[i]) any |= mem::write(buffer + i * sizeof(Matrix), &locals[i], sizeof(Matrix));
    if (any) noteInject(known.actor, InjectNote::written, now - known.seen);
    if (!any) return;
    Exclusive guard;
    if (const auto found = watched.find(known.actor); found != watched.end()) found->second.shownAt = GetTickCount64();
}

std::uintptr_t helpersThrough(void* next, void* helpers, void* instance) {
    if (referenceCount.load(std::memory_order_relaxed)) {
        try { inject(reinterpret_cast<std::uintptr_t>(instance)); } catch (...) { }
    }
    return reinterpret_cast<Helpers>(next)(helpers, instance);
}
std::uintptr_t helpersDetour0(void* helpers, void* instance) { return helpersThrough(nextHelpers0, helpers, instance); }
std::uintptr_t helpersDetour1(void* helpers, void* instance) { return helpersThrough(nextHelpers1, helpers, instance); }

// ---- At the upload ---------------------------------------------------------------------

using Upload = void (*)(void*, void*);
void* nextUpload = nullptr;

// A part of a model in an upload: where its palette of matrices starts (`start`, in matrices from the stream's) and the
// room it has there - up to the next part's start; unknown (~0u) for the last.
struct PartRoute { std::uintptr_t part = 0, reference = 0, skeleton = 0, address = 0; std::uint32_t start = 0, room = ~0u; };
constexpr unsigned maxParts = 128;

std::uintptr_t descriptor(std::uintptr_t record, unsigned stride) {
    if (!record) return 0;
    const auto table = pointer(pointer(record + 0x20) + 0x30);
    std::uint32_t index = 0;
    return table && read(record + 0x30, index) && index <= 0x1000000 ? table + std::size_t(index) * stride : 0;
}

unsigned readParts(std::uintptr_t upload, std::uintptr_t model, std::array<PartRoute, maxParts>& out) {
    // The palette index's place, the stream's and both records' sizes are the upload's own (addresses.cpp); without the
    // game's addresses (the offline tests' pretend game) build 6b0d18e9's.
    static const Addresses firstBuild{};
    const auto* a = addresses();
    if (!a) a = &firstBuild;
    const auto parts = pointer(model + 0x190), stream = pointer(upload + a->uploadStream);
    std::uint32_t count = 0, stride = 0, flags = 0, meshOffset = 0;
    std::uint8_t palette = 0;
    if (!parts || !stream || !read(model + 0x198, count) || !count || count > maxParts || !read(stream + 0x10, stride) ||
        stride != sizeof(Matrix) || !read(model + a->modelPalette, palette) || palette > 22) return 0;
    const auto mesh = descriptor(pointer(pointer(pointer(model + 0x40) + 0x30)), a->meshRecord);
    if (!mesh || !read(mesh + 0x10, flags) || !read(mesh + 0x38, meshOffset) || meshOffset > 0x1000000) return 0;
    const auto buffer = pointer(pointer(stream + 0x28) + ((flags >> 20) & 15) * sizeof(void*));
    const auto destination = buffer ? pointer(buffer + 0x38) : 0;
    if (!destination) return 0;
    unsigned found = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto part = pointer(parts + i * sizeof(void*));
        const auto reference = part ? pointer(part + 0xa8) : 0;
        const auto skeleton = skeletonOf(reference);
        const auto info = descriptor(pointer(pointer(pointer(part + 0xb8) + 0xc0)), a->partRecord);
        std::uint32_t offset = 0;
        if (!skeleton || !info || !read(info + 0x20 + palette * 4u, offset) || offset > 0x1000000 - meshOffset) continue;
        out[found++] = {part, reference, skeleton, destination + std::size_t(meshOffset + offset) * sizeof(Matrix), meshOffset + offset};
    }
    // Each part's palette runs up to where the next one's starts.
    for (unsigned i = 0; i < found; ++i)
        for (unsigned j = 0; j < found; ++j)
            if (out[j].start > out[i].start) out[i].room = (std::min)(out[i].room, out[j].start - out[i].start);
    return found;
}

// A part's matrices are written by its skeleton's joints, joint i at its palette's i-th matrix: only where its palette
// has room for every joint. One with less room (a part whose mesh is skinned to fewer bones than its skeleton has, or
// laid out so at some distance) had its joints written over the next part's matrices, and the last part's past them,
// into whatever the game keeps after them.
bool roomFor(const PartRoute& part, const Skeleton& bones) {
    if (bones.count <= part.room) return true;
    static std::atomic<int> told{0};
    if (told.fetch_add(1) < 5)
        LOG("A character part's palette has room for %u matrices, fewer than its skeleton's %u joints; it is left as the game has it.",
            part.room, bones.count);
    return false;
}

#ifndef FAPS_RELEASE
// Dev: each model's palette layout, once: every part's start, joints and room, for telling whether parts can overlap.
void noteLayout(std::uintptr_t model, const std::array<PartRoute, maxParts>& parts, unsigned count) {
    static std::mutex guard;
    static std::set<std::uintptr_t> seen;
    {
        std::lock_guard held(guard);
        if (seen.size() > 64 || !seen.insert(model).second) return;
    }
    std::string text;
    for (unsigned i = 0; i < count; ++i) {
        std::uint32_t joints = 0;
        read(parts[i].skeleton + 0x50, joints);
        char item[96];
        std::snprintf(item, sizeof item, " | part %u at %u: %u joints, room %s%s", i, parts[i].start, joints,
                      parts[i].room == ~0u ? "to the end" : std::to_string(parts[i].room).c_str(), joints > parts[i].room ? " TOO SMALL" : "");
        text += item;
    }
    DEV_LOG("[palette] model %llx, %u parts%s", static_cast<unsigned long long>(model), count, text.c_str());
}

// Dev: a cast character's model as each upload shows it - its palette index, and its parts (where each starts, and how
// many joints its skeleton has) - and a line whenever that changes: the game laying a character out again (a level of
// detail swapped as the camera moves, a part rebuilt), told with what it was and is, and the frame; and a line when a
// character is drawn with a model other than the ones seen for them before. Six lines a model in 10 s at most.
// Where each part starts is told from where the first does: the game moves a whole model along its buffer now and then
// (Damiane's first part at 1, then 2, then 3, every few frames, all the others with it), which lays nothing out again
// and is followed anyway, since each upload's parts are read afresh.
void noteModel(std::uintptr_t actor, std::uintptr_t model, const std::array<PartRoute, maxParts>& parts, unsigned count) {
    std::uint8_t palette = 0;
    const auto* a = addresses();
    read(model + (a ? a->modelPalette : Addresses{}.modelPalette), palette);
    std::string layout = "palette " + std::to_string(palette) + ":";
    const long long first = count ? static_cast<long long>(parts[0].start) : 0;
    for (unsigned i = 0; i < count; ++i) {
        std::uint32_t joints = 0;
        read(parts[i].skeleton + 0x50, joints);
        layout += " +" + std::to_string(static_cast<long long>(parts[i].start) - first) + "/" + std::to_string(joints);
    }
    struct Seen { std::string layout; unsigned told = 0; unsigned long long since = 0; };
    static std::mutex guard;
    static std::map<std::pair<std::uintptr_t, std::uintptr_t>, Seen> models;  // by actor and model
    std::lock_guard held(guard);
    const unsigned frame = frameCount.load(std::memory_order_relaxed);
    const auto now = GetTickCount64();
    const bool known = models.count({actor, model}) != 0;
    bool others = false;
    if (!known)
        for (const auto& [key, value] : models) others = others || (key.first == actor && key.second != model);
    auto& seen = models[{actor, model}];
    if (now - seen.since > 10000) {
        seen.since = now;
        seen.told = 0;
    }
    if (known && seen.layout != layout && seen.told++ < 6)
        DEV_LOG("[model] actor %llx model %llx (frame %u): laid out again, %s -> %s", static_cast<unsigned long long>(actor),
                static_cast<unsigned long long>(model), frame, seen.layout.c_str(), layout.c_str());
    if (!known && others && seen.told++ < 6)
        DEV_LOG("[model] actor %llx (frame %u): drawn with model %llx (%s), another than before", static_cast<unsigned long long>(actor), frame,
                static_cast<unsigned long long>(model), layout.c_str());
    seen.layout = layout;
    if (models.size() > 512) models.clear();
}
#endif

// What this mod wrote into the upload, so the game starts from its own matrices next time.
struct Saved {
    std::uintptr_t part = 0, address = 0;
    std::vector<std::uint32_t> joints;
    std::vector<Matrix> source, output;
};
std::mutex savedLock;
std::unordered_map<std::uintptr_t, std::vector<Saved>> saved;  // by model
std::atomic<std::size_t> savedCount{0};

void restore(std::uintptr_t upload, std::uintptr_t model) {
    std::lock_guard guard(savedLock);
    const auto rows = saved.find(model);
    if (rows == saved.end()) return;
    std::array<PartRoute, maxParts> parts{};
    const auto count = readParts(upload, model, parts);
    for (const auto& row : rows->second) {
        if (std::none_of(parts.begin(), parts.begin() + count, [&](const PartRoute& p) { return p.part == row.part && p.address == row.address; })) continue;
        for (std::size_t i = 0; i < row.joints.size(); ++i) {
            const auto at = row.address + std::size_t(row.joints[i]) * sizeof(Matrix);
            Matrix live{};
            if (mem::copy(&live, at, sizeof live) && live == row.output[i]) mem::write(at, &row.source[i], sizeof(Matrix));
        }
    }
    saved.erase(rows);
    savedCount.store(saved.size());
}

// Dev builds: [Debug] UploadWrites=0 writes nothing into the game's uploads - no pose, no face, no part following the
// body, nothing put back - so a crash hunt can tell whether those writes (made after the game's upload has run, and
// before its next) bear on it. Bodies are then posed by the helper step alone. Read again at most once a second.
bool uploadWrites() {
#ifndef FAPS_RELEASE
    static std::atomic<unsigned long long> readAt{0};
    static std::atomic<bool> on{true};
    const auto now = GetTickCount64();
    if (const auto at = readAt.load(std::memory_order_relaxed); !at || now - at > 1000) {
        readAt.store(now, std::memory_order_relaxed);
        on.store(config::number(L"Debug", L"UploadWrites", 1) != 0, std::memory_order_relaxed);
    }
    return on.load(std::memory_order_relaxed);
#else
    return true;
#endif
}

bool writePart(const PartRoute& part, const std::vector<Matrix>& before, const std::vector<Matrix>& after, std::vector<Saved>& rows) {
    if (!uploadWrites()) return false;
    Saved row{part.part, part.address, {}, {}, {}};
    for (std::uint32_t i = 0; i < after.size(); ++i) {
        if (after[i] == before[i] || !sane(after[i])) continue;
        row.joints.push_back(i);
        row.source.push_back(before[i]);
        row.output.push_back(after[i]);
    }
    if (row.joints.empty()) return false;
    for (std::size_t i = 0; i < row.joints.size(); ++i)
        if (!mem::write(part.address + std::size_t(row.joints[i]) * sizeof(Matrix), &row.output[i], sizeof(Matrix))) {
            for (std::size_t j = 0; j <= i; ++j) mem::write(part.address + std::size_t(row.joints[j]) * sizeof(Matrix), &row.source[j], sizeof(Matrix));
            return false;
        }
    rows.push_back(std::move(row));
    return true;
}

// Joint by joint from model matrices to locals and back, for a body the game does not run helper bones for.
bool poseUploaded(std::uintptr_t actor, const Skeleton& bones, const BodyPose& pose, std::vector<Matrix>& model) {
    const auto before = model;
    std::vector<Matrix> locals(model.size());
    for (std::size_t i = 0; i < model.size(); ++i) {
        auto local = load(model[i]);
        if (bones.parents[i] >= 0) {
            XMVECTOR determinant;
            const auto inverse = XMMatrixInverse(&determinant, load(model[bones.parents[i]]));
            if (!(std::abs(XMVectorGetX(determinant)) > 1e-9f)) return false;
            local = local * inverse;
        }
        store(locals[i], local);
    }
    std::vector<bool> changed;
    turnLocals(actor, bones, pose, locals, changed, true);
    std::vector<bool> moved(model.size());
    for (std::size_t i = 0; i < model.size(); ++i) {
        const int parent = bones.parents[i];
        moved[i] = changed[i] || (parent >= 0 && moved[parent]);
        if (moved[i]) store(model[i], parent < 0 ? load(locals[i]) : load(locals[i]) * load(model[parent]));
        if (!sane(model[i])) {
            model = before;
            return false;
        }
    }
    return true;
}

// Parts with skeletons of their own (boots, gloves, hair) go where the body went.
void followBody(const Skeleton& bones, const std::unordered_map<std::uint32_t, Matrix>& body, std::vector<Matrix>& model) {
    const auto before = model;
    std::vector<bool> moved(model.size());
    for (std::size_t i = 0; i < model.size(); ++i) {
        if (const auto shared = body.find(bones.hashes[i]); shared != body.end()) {
            model[i] = shared->second;
            moved[i] = model[i] != before[i];
            continue;
        }
        const int parent = bones.parents[i];
        if (parent < 0 || !moved[parent]) continue;
        XMVECTOR determinant;
        const auto inverse = XMMatrixInverse(&determinant, load(before[parent]));
        if (!(std::abs(XMVectorGetX(determinant)) > 1e-9f)) continue;
        store(model[i], load(before[i]) * inverse * load(model[parent]));
        moved[i] = true;
    }
}

// Whether an upload already carries the scene's pose: its root stands where the pose puts it. The game sometimes refreshes a
// character without the step the pose goes in at; those frames would show its own pose where it stands.
void track(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& model, const char* how, const BodyPose* pose, bool injected, bool helped);
void recordProbes(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& model);
std::atomic<std::size_t> probeCount{0};

// Diagnostics: where carried objects' bones and the hands' grips are drawn, in the world, frame by frame - how far each
// object's bone is from the nearest grip drawn in the same frame, the least and the most over each half second.
struct Drawn { unsigned frame = 0; std::vector<XMFLOAT3> grips, objects; };
std::mutex drawnLock;
std::unordered_map<std::uintptr_t, Drawn> drawnBones;
void noteObjects(std::uintptr_t actor, const Skeleton& bones, const BodyPose& pose, const std::vector<Matrix>& model) {
    Placement here;
    if (!bones.binding || !bones.binding->rig || !readPlacement(actor, here)) return;
    const auto turn = XMQuaternionNormalize(XMVectorSet(here.rotation[0], here.rotation[1], here.rotation[2], here.rotation[3]));
    const auto world = [&](int rigBone, XMFLOAT3& out) {
        if (rigBone < 0 || static_cast<std::size_t>(rigBone) >= bones.jointOf.size()) return false;
        const int j = bones.jointOf[static_cast<std::size_t>(rigBone)];
        if (j < 0 || static_cast<std::size_t>(j) >= model.size()) return false;
        const auto& m = model[static_cast<std::size_t>(j)];
        const auto at = XMVectorSet(m[12] * here.scale[0], m[13] * here.scale[1], m[14] * here.scale[2], 0);
        XMStoreFloat3(&out, XMVectorAdd(XMVector3Rotate(at, turn), XMVectorSet(here.position[0], here.position[1], here.position[2], 0)));
        return true;
    };
    Drawn d;
    d.frame = drawnFrame();
    for (const char* name : {"Bip_Weapon_R", "Bip_Weapon_L"}) {
        XMFLOAT3 at;
        if (world(bones.binding->rig->find(name), at)) d.grips.push_back(at);
    }
    for (const int bone : pose.objectBones) {
        XMFLOAT3 at;
        if (world(bone, at)) d.objects.push_back(at);
    }
    struct Span { ULONGLONG from = 0; float low = 1e9f, high = 0.f; int frames = 0; };
    static Span span;
    static int lines = 0;
    std::lock_guard guard(drawnLock);
    drawnBones[actor] = d;
    // Each object drawn this frame against the grips drawn this frame, whichever came first.
    for (const auto& [carrier, c] : drawnBones) {
        if (c.frame != d.frame || c.objects.empty()) continue;
        for (const auto& object : c.objects) {
            float nearest = 1e9f;
            for (const auto& [holder, h] : drawnBones) {
                if (h.frame != d.frame || holder == carrier) continue;
                for (const auto& grip : h.grips)
                    nearest = (std::min)(nearest, XMVectorGetX(XMVector3Length(XMVectorSubtract(XMLoadFloat3(&object), XMLoadFloat3(&grip)))));
            }
            if (nearest > 1e8f) continue;
            if (!span.from) span.from = GetTickCount64();
            span.low = (std::min)(span.low, nearest * 1000.f);
            span.high = (std::max)(span.high, nearest * 1000.f);
            ++span.frames;
        }
    }
    if (!span.from || GetTickCount64() - span.from < 500 || lines > 300) return;
    DEV_LOG("[objects] %d frames: an object's bone was drawn %.1f to %.1f mm from the nearest grip of another character%s", span.frames, span.low,
        span.high, pose.pinObjects ? " (pinned)" : "");
    ++lines;
    span = {};
}

bool carries(const Skeleton& bones, const BodyPose& pose, const std::vector<Matrix>& model) {
    if (bones.root < 0 || static_cast<std::size_t>(bones.root) >= model.size()) return true;
    if (pose.weight < .99f) return true;  // blending in or out: it cannot be told apart this way
    const auto& m = model[static_cast<std::size_t>(bones.root)];
    const float dx = m[12] - pose.fit.rootPlace[0], dy = m[13] - pose.fit.rootPlace[1], dz = m[14] - pose.fit.rootPlace[2];
    return dx * dx + dy * dy + dz * dz < .02f * .02f;
}

// Diagnostics: models of no watched character whose parts hold a bone a carried object hangs on - a weapon drawn as a
// model of its own. Each model is looked at once.
std::mutex partLock;
std::set<std::pair<std::uintptr_t, std::uintptr_t>> logged;
std::set<std::uint32_t> objectHashes;
std::set<std::uintptr_t> scannedModels;
void scanForObjects(std::uintptr_t upload, std::uintptr_t model, std::uintptr_t owner) {
    std::lock_guard guard(partLock);
    if (objectHashes.empty() || scannedModels.size() > 20000 || !scannedModels.insert(model).second) return;
    std::array<PartRoute, maxParts> parts{};
    const auto count = readParts(upload, model, parts);
    for (unsigned i = 0; i < count && logged.size() < 200; ++i) {
        std::uint32_t bones = 0;
        if (!read(parts[i].skeleton + 0x50, bones) || !bones || bones > 64) continue;
        std::shared_ptr<const Skeleton> made;
        {
            Shared bindingsRead;
            made = readSkeleton(parts[i].skeleton);
        }
        if (!made) continue;
        int holds = -1;
        for (std::size_t j = 0; j < made->hashes.size(); ++j) if (objectHashes.count(made->hashes[j])) holds = static_cast<int>(j);
        if (holds < 0) continue;
        logged.insert({model, parts[i].part});
        DEV_LOG("[parts] model %llx of %llx (not watched) part %u at %llx: reference %llx, skeleton %llx, %u bones, object bone joint %d, palette %llx",
            static_cast<unsigned long long>(model), static_cast<unsigned long long>(owner), i, static_cast<unsigned long long>(parts[i].part),
            static_cast<unsigned long long>(parts[i].reference), static_cast<unsigned long long>(parts[i].skeleton), made->count, holds,
            static_cast<unsigned long long>(parts[i].address));
    }
}

// When the game last drew a character, and the player. While a world loads the game uploads characters' models too,
// which counted as drawn: a crashed session's changes were put back in the loading tunnel, 30 s before the world showed.
std::atomic<unsigned long long> characterDrawnAt{0}, playerDrawnAt{0};

// Bodies asked about (askBody), and the model each was last seen drawn with: whose part a character can take goes by
// the body the game draws, so a mod that gives a man a woman's body gives them a woman's parts.
struct SeenBody {
    std::string model;
    unsigned long long at = 0;
};
std::mutex bodyLock;
std::map<std::uintptr_t, unsigned long long> askedBodies;  // bodyLock: when asked
std::map<std::uintptr_t, SeenBody> seenBodies;            // bodyLock
std::map<std::uintptr_t, unsigned long long> unseenSince; // bodyLock: asked about and not drawn since
std::atomic<std::size_t> askedCount{0};

void noteBody(std::uintptr_t upload, std::uintptr_t model, std::uintptr_t actor) {
    {
        std::lock_guard guard(bodyLock);
        if (!askedBodies.count(actor)) return;
    }
    std::array<PartRoute, maxParts> parts{};
    const auto count = readParts(upload, model, parts);
    for (unsigned i = 0; i < count; ++i) {
        const auto bones = skeletonAt(parts[i].skeleton);
        if (!bones || !(bones->body || bones->toeless) || !bones->binding || !bones->binding->rig) continue;
        std::lock_guard guard(bodyLock);
        if (!bones->body) {
            const auto asked = askedBodies.find(actor);
            if (asked == askedBodies.end() || GetTickCount64() - asked->second < toelessAfter) continue;
        }
        seenBodies[actor] = {bones->binding->rig->path, GetTickCount64()};
        unseenSince.erase(actor);
        askedBodies.erase(actor);
        askedCount.store(askedBodies.size());
        return;
    }
}

void afterUpload(std::uintptr_t upload, std::uintptr_t model) {
    const auto owner = actorOfModel(model);
    const auto actor = drawnAs(owner);
    if (!actor) {
        scanForObjects(upload, model, owner);
        return;
    }
    characterDrawnAt.store(GetTickCount64(), std::memory_order_relaxed);
    if (actor == playerActor()) playerDrawnAt.store(GetTickCount64(), std::memory_order_relaxed);
    if (askedCount.load(std::memory_order_relaxed)) noteBody(upload, model, actor);
    {
        Shared guard;
        if (!watched.count(actor)) {
            scanForObjects(upload, model, owner);
            return;
        }
    }
    std::array<PartRoute, maxParts> parts{};
    const auto count = readParts(upload, model, parts);
#ifndef FAPS_RELEASE
    noteLayout(model, parts, count);
    noteModel(actor, model, parts, count);
#endif
    const auto pose = currentPose(actor);
    const auto who = characterKey(actor);
    // Diagnostics: the parts of a character carrying objects, and which hold the bones the objects hang on.
    if (pose && !pose->objectBones.empty() && pose->binding && pose->binding->rig) {
        std::lock_guard guard(partLock);
        auto& wanted = objectHashes;
        wanted.clear();
        for (const int bone : pose->objectBones)
            if (bone >= 0 && static_cast<std::size_t>(bone) < pose->binding->rig->bones.size()) wanted.insert(pose->binding->rig->bones[static_cast<std::size_t>(bone)].hash);
        for (unsigned i = 0; i < count && logged.size() < 200; ++i) {
            if (!logged.insert({model, parts[i].part}).second) continue;
            const auto bones = skeletonAt(parts[i].skeleton);
            if (!bones) continue;
            int holds = -1;
            for (std::size_t j = 0; j < bones->hashes.size(); ++j) if (wanted.count(bones->hashes[j])) holds = static_cast<int>(j);
            DEV_LOG("[parts] actor %llx model %llx part %u at %llx: reference %llx, skeleton %llx, %u bones%s%s, object bone joint %d, palette %llx",
                static_cast<unsigned long long>(actor), static_cast<unsigned long long>(model), i, static_cast<unsigned long long>(parts[i].part),
                static_cast<unsigned long long>(parts[i].reference), static_cast<unsigned long long>(parts[i].skeleton), bones->count,
                bones->binding ? ", bound" : "", bones->body ? ", the body" : "", holds, static_cast<unsigned long long>(parts[i].address));
        }
    }
    // Someone with hooves has no toes, nor has a golem. A body without them is theirs once no whole one was seen on them for a
    // while: anyone else's is a part they wear.
    std::vector<std::shared_ptr<const Skeleton>> live(count);
    bool whole = false, without = false, toeless = false;
    for (unsigned i = 0; i < count; ++i) {
        live[i] = skeletonAt(parts[i].skeleton);
        whole |= live[i] && live[i]->body;
        without |= live[i] && live[i]->toeless;
    }
    if (whole || without) {
        bool known = false;
        {
            Shared guard;
            const auto found = watched.find(actor);
            known = found != watched.end() && found->second.whole && found->second.bodyOf == who;
        }
        if (!known) {
            Exclusive guard;
            if (const auto found = watched.find(actor); found != watched.end()) {
                auto& w = found->second;
                if (w.bodyOf != who || !w.toelessSince) w.toelessSince = GetTickCount64();
                w.bodyOf = who;
                w.whole = whole;
                toeless = !whole && GetTickCount64() - w.toelessSince > toelessAfter;
            }
        }
    }
    std::unordered_map<std::uint32_t, Matrix> body;
    std::vector<Saved> rows;
    std::vector<std::pair<const PartRoute*, std::shared_ptr<const Skeleton>>> others;
    for (unsigned i = 0; i < count; ++i) {
        auto bones = live[i];
        if (!bones || !bones->binding || !roomFor(parts[i], *bones)) continue;
        if (!bones->body && !(toeless && bones->toeless)) {
            others.emplace_back(&parts[i], std::move(bones));
            continue;
        }
        bool fresh = false;
        {
            Exclusive guard;
            auto& entry = references[parts[i].reference];
            // A skeleton read again in the same place is the one learnt only if it has the same joints.
            const bool same = entry.bones && entry.bones->count == bones->count && entry.bones->hashes == bones->hashes;
            if (!same && entry.bones && entry.skeleton == parts[i].skeleton && entry.actor == actor) {
                static std::atomic<int> told{0};
                if (told.fetch_add(1) < 5)
                    LOG("A posed character's skeleton was built again in its place: %u joints, %u before. It is learnt again.", bones->count,
                        entry.bones->count);
            }
            fresh = entry.skeleton != parts[i].skeleton || entry.actor != actor || !same;
            if (fresh) entry = {actor, parts[i].skeleton, bones, 0};
            else entry.bones = bones;
            entry.seen = GetTickCount64();
            entry.locals = pointer(pointer(parts[i].reference + 0x88));
            referenceCount.store(references.size());
        }
        std::vector<Matrix> matrices(bones->count);
        if (!mem::copy(matrices.data(), parts[i].address, matrices.size() * sizeof(Matrix))) continue;
        bool injected = false, due = false, helped = false;
        {
            Shared guard;
            const auto found = watched.find(actor);
            if (found != watched.end()) {
                const auto now = GetTickCount64();
                injected = now - found->second.shownAt < 250;
                helped = now - found->second.seen < 1000;
                due = now - found->second.builtAt > 200 || (who && found->second.who != who);
            }
        }
        if (due) {
            std::vector<Matrix> locals(matrices.size());
            for (std::size_t j = 0; j < matrices.size(); ++j) {
                auto local = load(matrices[j]);
                if (bones->parents[j] >= 0) {
                    XMVECTOR determinant;
                    const auto inverse = XMMatrixInverse(&determinant, load(matrices[bones->parents[j]]));
                    if (!(std::abs(XMVectorGetX(determinant)) > 1e-9f)) continue;
                    local = local * inverse;
                }
                store(locals[j], local);
                if (!sane(locals[j])) locals[j] = {};
            }
            keepBuild(actor, *bones, locals, true);
        }
        // A body the game runs no helper step for is posed here instead, and so is any frame that went out without the pose.
        // The game runs its pose step for characters away from the player only every few frames and draws their last pose
        // in between: every frame is checked, whichever step ran, and one without the scene's pose is posed here.
        const bool missing = pose && !fresh && pose->binding == bones->binding && !carries(*bones, *pose, matrices);
        // A body in a hold is written here every frame too, after the game's own last touches - its feet set on the
        // ground, its hands reaching - which would otherwise pull a held foot or hand out of the other's grip.
        // So is one with an expression on its face: the face goes on here, onto the face the game finished.
        const bool holding = pose && (pose->inWorld || !pose->face.empty() || pose->pinObjects);
        if (pose && ((!injected && !helped) || missing || holding) && !fresh && pose->binding == bones->binding && posing(actor)) {
            const auto before = matrices;
            injected = poseUploaded(actor, *bones, *pose, matrices) && writePart(parts[i], before, matrices, rows);
            if (injected) {
                Exclusive guard;
                if (const auto found = watched.find(actor); found != watched.end()) found->second.uploadedAt = GetTickCount64();
            }
        }
        if (pose && !fresh && pose->binding == bones->binding) noteObjects(actor, *bones, *pose, matrices);
        if (pose && !fresh) {
            Exclusive guard;
            if (const auto found = watched.find(actor); found != watched.end()) {
                auto& w = found->second;
                ++w.uploads;
                // Counted as put right only when it was written (not with posing off, nor with nothing to write).
                if (missing) ++w.missed;
                if (missing && injected) ++w.repaired;
                const auto now = GetTickCount64();
                if (now - w.reportedAt > 10000) {
                    if (w.missed)
                        LOG("A character's pose went out without the scene's %u times in %u frames; %u of those were put right before it was drawn.",
                            w.missed, w.uploads, w.repaired);
                    w.uploads = w.repaired = w.missed = 0;
                    w.reportedAt = now;
                }
            }
        }
        if (pose && !fresh) {
            // Settings > Log every frame (LogFrames), off unless asked for.
            if (simSettings().log) track(actor, *bones, matrices, missing ? "here, the frame went out without it" : injected ? "at the helper step" : "here",
                                pose.get(), injected, helped);
        }
        if (pose && !fresh && probeCount.load(std::memory_order_relaxed)) recordProbes(actor, *bones, matrices);
        if (injected && body.empty())
            for (std::size_t j = 0; j < matrices.size(); ++j) body.emplace(bones->hashes[j], matrices[j]);
    }
    if (pose && !body.empty())
        for (const auto& [part, bones] : others) {
            std::vector<Matrix> matrices(bones->count);
            if (!mem::copy(matrices.data(), part->address, matrices.size() * sizeof(Matrix))) continue;
            const auto before = matrices;
            followBody(*bones, body, matrices);
            writePart(*part, before, matrices, rows);
        }
    if (rows.empty()) return;
    std::lock_guard guard(savedLock);
    saved[model] = std::move(rows);
    savedCount.store(saved.size());
}

// With nobody watched or asked about, whether a world is up still goes by the player being drawn: the journal puts back
// what a crashed session left once they are, right after the game starts. Each upload is looked at until one is the
// player's, then none for a tenth of a second.
std::atomic<unsigned long long> nextDrawnLook{0};
void noteCharacterDrawn(std::uintptr_t model) {
    const auto now = GetTickCount64();
    if (now < nextDrawnLook.load(std::memory_order_relaxed)) return;
    const auto actor = drawnAs(actorOfModel(model));
    if (!actor) return;
    characterDrawnAt.store(now, std::memory_order_relaxed);
    if (actor != playerActor()) return;
    playerDrawnAt.store(now, std::memory_order_relaxed);
    nextDrawnLook.store(now + 100, std::memory_order_relaxed);
}

thread_local bool inside = false;

void uploadDetour(void* upload, void* model) {
    const auto next = reinterpret_cast<Upload>(nextUpload);
    if (inside || !upload || !model) {
        next(upload, model);
        return;
    }
    inside = true;
    const auto u = reinterpret_cast<std::uintptr_t>(upload), m = reinterpret_cast<std::uintptr_t>(model);
    try {
        if (savedCount.load(std::memory_order_relaxed) && uploadWrites()) restore(u, m);
    } catch (...) { }
    next(upload, model);
    try {
        if (watchedCount.load(std::memory_order_relaxed) || askedCount.load(std::memory_order_relaxed)) afterUpload(u, m);
        else noteCharacterDrawn(m);
    } catch (...) { }
    inside = false;
}

std::atomic<void (*)()> frameTick{nullptr};

// Diagnostics: where each watched character is drawn, frame by frame. A drawn body that leaps and comes back is logged
// with what moved - the character's place in the world, or the pose's root within it - and which step posed that frame.
struct Track {
    bool have = false;
    float world[3]{}, place[3]{}, root[3]{};
    unsigned frame = 0, uploadsThisFrame = 0;
    int logged = 0, every = 0;
};
std::mutex trackLock;
std::unordered_map<std::uintptr_t, Track> tracks;

void track(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& model, const char* how, const BodyPose* pose, bool injected, bool helped) {
    if (bones.root < 0 || static_cast<std::size_t>(bones.root) >= model.size()) return;
    Placement here;
    if (!readPlacement(actor, here)) return;
    const auto& m = model[static_cast<std::size_t>(bones.root)];
    const auto rotated = XMVector3Rotate(XMVectorSet(m[12] * here.scale[0], m[13] * here.scale[1], m[14] * here.scale[2], 0),
                                         XMVectorSet(here.rotation[0], here.rotation[1], here.rotation[2], here.rotation[3]));
    const float world[3]{here.position[0] + XMVectorGetX(rotated), here.position[1] + XMVectorGetY(rotated), here.position[2] + XMVectorGetZ(rotated)};
    const unsigned frame = frameCount.load();
    std::lock_guard guard(trackLock);
    auto& t = tracks[actor];
    if (t.frame == frame) ++t.uploadsThisFrame;
    else t.uploadsThisFrame = 1;
    if (t.every < 90 && pose) {
        ++t.every;
        std::uint64_t age = 0;
        {
            Shared look;
            if (const auto found = watched.find(actor); found != watched.end()) age = GetTickCount64() - found->second.posedAt;
        }
        LOG("[frame] %p f%u up%u drawn root (%.3f, %.3f) pose root (%.3f, %.3f) posed %llu ms ago, weight %.2f, injected %d helped %d, %s",
            reinterpret_cast<void*>(actor), frame, t.uploadsThisFrame, m[12], m[14], pose->fit.rootPlace[0], pose->fit.rootPlace[2],
            static_cast<unsigned long long>(age), pose->weight, injected, helped, how);
    }
    if (t.have && t.logged < 60) {
        float leap = 0.f, placeMove = 0.f, rootMove = 0.f;
        for (int i = 0; i < 3; ++i) {
            leap += (world[i] - t.world[i]) * (world[i] - t.world[i]);
            placeMove += (here.position[i] - t.place[i]) * (here.position[i] - t.place[i]);
            rootMove += (m[12 + i] - t.root[i]) * (m[12 + i] - t.root[i]);
        }
        if (leap > .15f * .15f) {
            ++t.logged;
            LOG("[track] %p frame %u (upload %u this frame, last %u): drawn body leapt %.2f m; its place moved %.2f m, its root %.2f m; posed %s. "
                "Place (%.2f, %.2f, %.2f), root (%.2f, %.2f, %.2f).",
                reinterpret_cast<void*>(actor), frame, t.uploadsThisFrame, t.frame, std::sqrt(leap), std::sqrt(placeMove), std::sqrt(rootMove), how,
                here.position[0], here.position[1], here.position[2], m[12], m[13], m[14]);
        }
    }
    t.have = true;
    t.frame = frame;
    for (int i = 0; i < 3; ++i) {
        t.world[i] = world[i];
        t.place[i] = here.position[i];
        t.root[i] = m[12 + i];
    }
}
// `turned`: the turn is this frame's too. A joint that has none to speak of (mirrored, or of no size) keeps its place
// and is served without a turn, never with the turn of an earlier frame.
struct Probe { Vec3 world{}; Quat turn{0.f, 0.f, 0.f, 1.f}; unsigned frame = 0; bool have = false, turned = false; };
std::mutex probeLock;
std::map<std::pair<std::uintptr_t, int>, Probe> probes;

void recordProbes(std::uintptr_t actor, const Skeleton& bones, const std::vector<Matrix>& model) {
    // Where the game draws them, as the pose itself is put (turnLocals): just moved to a mark, a character is drawn
    // where their scene node has them for seconds before the rest of them agrees, and readPlacement gives nothing
    // meanwhile - so a first-person view on their head had nothing to ride. Where both agree, the two read the same.
    Placement here;
    if (!readDrawnPlacement(actor, here)) return;
    const unsigned frame = frameCount.load();
    std::lock_guard guard(probeLock);
    for (auto& [key, probe] : probes) {
        if (key.first != actor || key.second < 0 || static_cast<std::size_t>(key.second) >= bones.jointOf.size()) continue;
        const int joint = bones.jointOf[static_cast<std::size_t>(key.second)];
        if (joint < 0 || static_cast<std::size_t>(joint) >= model.size()) continue;
        const auto& m = model[static_cast<std::size_t>(joint)];
        const auto rotated = XMVector3Rotate(XMVectorSet(m[12] * here.scale[0], m[13] * here.scale[1], m[14] * here.scale[2], 0),
                                             XMVectorSet(here.rotation[0], here.rotation[1], here.rotation[2], here.rotation[3]));
        probe.world = {here.position[0] + XMVectorGetX(rotated), here.position[1] + XMVectorGetY(rotated), here.position[2] + XMVectorGetZ(rotated)};
        // Split as the fit splits joints (core/fit.h): body mods shear a joint a little, which XMMatrixDecompose refuses
        // outright, and the turn then stayed whatever it was frames ago.
        XMVECTOR size, turn, place;
        probe.turned = splitJoint(load(m), size, turn, place);
        if (probe.turned) {
            turn = XMQuaternionNormalize(XMQuaternionMultiply(turn, XMQuaternionNormalize(XMVectorSet(here.rotation[0], here.rotation[1],
                                                                                                    here.rotation[2], here.rotation[3]))));
            probe.turned = !XMVector4IsNaN(turn);
            if (probe.turned) XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(probe.turn.data()), turn);
        }
        probe.frame = frame;
        probe.have = true;
    }
}

std::atomic<int> routeState{0};  // 0 not yet, 1 in place, 2 unavailable

}

#ifdef FAPS_POSE_TESTS
std::uintptr_t helpersForTests(void* helpers, void* instance, std::uintptr_t (*next)(void*, void*)) {
    nextHelpers0 = reinterpret_cast<void*>(next);
    return helpersDetour0(helpers, instance);
}
void uploadForTests(void* upload, void* model, void (*next)(void*, void*)) {
    nextUpload = reinterpret_cast<void*>(next);
    uploadDetour(upload, model);
}
#endif

void setBindings(std::vector<std::shared_ptr<const Binding>> value) {
    Exclusive guard;
    bindings = std::move(value);
    skeletons.clear();
}

void setFaceHeads(const std::string& rigPath, std::vector<FaceHead> heads) {
    auto shared = std::make_shared<const std::vector<FaceHead>>(std::move(heads));
    std::lock_guard guard(headLock);
    headsByRig[rigPath] = std::move(shared);
}

bool ensurePoseRoutes(std::string& status) {
    if (routeState.load() == 1) return true;
    static std::uint64_t next = 0;
    static std::string last;
    status = last;
    if (routeState.load() == 2) return false;
    const auto* a = addresses();
    if (!a) {
        status = addressStatus();
        return false;
    }
    const auto now = GetTickCount64();
    if (now < next) return false;
    next = now + 2000;
    Route routes[]{
        {a->base + a->frameSites[0], reinterpret_cast<void*>(&FapsFrameEntry0), &FapsFrameNext0},
        {a->base + a->frameSites[1], reinterpret_cast<void*>(&FapsFrameEntry1), &FapsFrameNext1},
        {a->base + a->helperSites[0], reinterpret_cast<void*>(&helpersDetour0), &nextHelpers0},
        {a->base + a->helperSites[1], reinterpret_cast<void*>(&helpersDetour1), &nextHelpers1},
        {a->base + a->uploadSite, reinterpret_cast<void*>(&uploadDetour), &nextUpload},
    };
    std::string detail;
    bool again = false;
    if (installRoutes(routes, std::size(routes), detail, again)) {
        routeState.store(1);
        last.clear();
        status.clear();
        LOG("Animation is ready: the game's pose steps are routed%s.",
            reinterpret_cast<std::uintptr_t>(nextUpload) == a->base + a->upload ? "" : " after another mod's");
        static const char* const names[]{"the game's pose step (frame, first call)", "the game's pose step (frame, second call)",
                                         "the game's pose helpers (first call)", "the game's pose helpers (second call)",
                                         "the game's pose upload"};
        for (std::size_t i = 0; i < std::size(routes); ++i) outsiders::watchHook(names[i], reinterpret_cast<const void*>(routes[i].site), routes[i].detour);
        return true;
    }
    last = "Animation cannot start: " + detail + ".";
    status = last;
    if (!again) routeState.store(2);
    static int reported = 0;
    if (reported++ < 5) LOG_ERR("%s", last.c_str());
    return false;
}

void askBody(std::uintptr_t actor) {
    if (!actor) return;
    const auto now = GetTickCount64();
    std::lock_guard guard(bodyLock);
    // Asked of someone never drawn (far off, gone) for long, it stops asking; a body seen lately needs no asking.
    for (auto it = askedBodies.begin(); it != askedBodies.end();) it = now - it->second > 5000 ? askedBodies.erase(it) : std::next(it);
    if (const auto seen = seenBodies.find(actor); seen != seenBodies.end() && now - seen->second.at < 3000) return;
    askedBodies.emplace(actor, now);
    if (unseenSince.size() > 512) unseenSince.clear();
    unseenSince.emplace(actor, now);
    if (seenBodies.size() > 512) seenBodies.clear();
    askedCount.store(askedBodies.size());
}

int drawnLately(std::uintptr_t actor) {
    const auto now = GetTickCount64();
    std::lock_guard guard(bodyLock);
    if (const auto seen = seenBodies.find(actor); seen != seenBodies.end() && now - seen->second.at < 6000) return 1;
    if (const auto unseen = unseenSince.find(actor); unseen != unseenSince.end() && now - unseen->second > 2500) return -1;
    return 0;
}

std::string bodyOf(std::uintptr_t actor) {
    std::lock_guard guard(bodyLock);
    const auto seen = seenBodies.find(actor);
    // A body does not change by itself: what was seen stays known a good while, so a character left alone is not taken
    // for one nobody knows.
    return seen != seenBodies.end() && GetTickCount64() - seen->second.at < 600000 ? seen->second.model : std::string();
}

void watchActor(std::uintptr_t actor, bool on) {
    if (!actor) return;
    Exclusive guard;
    if (on) watched[actor];
    else {
        watched.erase(actor);
        for (auto it = references.begin(); it != references.end();) it = it->second.actor == actor ? references.erase(it) : std::next(it);
    }
    watchedCount.store(watched.size());
    referenceCount.store(references.size());
}

void forgetActors() {
    Exclusive guard;
    watched.clear();
    references.clear();
    skeletons.clear();
    watchedCount.store(0);
    referenceCount.store(0);
}

bool actorBuild(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals) {
    const auto who = characterKey(actor);
    Shared guard;
    const auto found = watched.find(actor);
    if (found == watched.end() || !found->second.binding || found->second.who != who) return false;
    binding = found->second.binding;
    locals = found->second.locals;
    return true;
}

bool actorOwnPose(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals, Placement& stood) {
    Shared guard;
    const auto found = watched.find(actor);
    if (found == watched.end() || !found->second.wantsOwn || !found->second.ownAt || found->second.own.empty() || !found->second.binding) return false;
    if (GetTickCount64() - found->second.ownAt > 250) return false;
    binding = found->second.binding;
    locals = found->second.own;
    stood = found->second.ownPlace;
    return locals.size() == binding->rig->bones.size();
}

void wantOwnPose(std::uintptr_t actor, bool wanted) {
    Exclusive guard;
    const auto found = watched.find(actor);
    if (found == watched.end()) return;
    found->second.wantsOwn = wanted;
    if (!wanted) {
        found->second.own.clear();
        found->second.ownAt = 0;
    }
}

bool actorGirth(std::uintptr_t actor, Girth& girth) {
    Shared guard;
    const auto found = watched.find(actor);
    if (found == watched.end() || !found->second.haveGirth) return false;
    girth = found->second.girth;
    return true;
}

std::uint64_t actorBuiltAgo(std::uintptr_t actor) {
    Shared guard;
    const auto found = watched.find(actor);
    return found == watched.end() || !found->second.builtAt ? ~0ull : GetTickCount64() - found->second.builtAt;
}

std::uint64_t actorSeenAgo(std::uintptr_t actor) {
    Shared guard;
    const auto found = watched.find(actor);
    if (found == watched.end()) return ~0ull;
    const auto last = (std::max)(found->second.seen, found->second.builtAt);
    return last ? GetTickCount64() - last : ~0ull;
}

void setPose(std::uintptr_t actor, std::shared_ptr<const BodyPose> pose) {
    Exclusive guard;
    const auto found = watched.find(actor);
    if (found == watched.end()) return;
    found->second.pose = std::move(pose);
    found->second.posedAt = GetTickCount64();
}

bool poseShown(std::uintptr_t actor) {
    Shared guard;
    const auto found = watched.find(actor);
    const auto now = GetTickCount64();
    return found != watched.end() && found->second.pose && (now - found->second.shownAt < 500 || now - found->second.uploadedAt < 500);
}

void setFrameTick(void (*tick)()) { frameTick.store(tick); }

void probeJoint(std::uintptr_t actor, int rigBone) {
    std::lock_guard guard(probeLock);
    probes.try_emplace({actor, rigBone});
    probeCount.store(probes.size());
}

void clearProbes() {
    std::lock_guard guard(probeLock);
    probes.clear();
    probeCount.store(0);
}

bool drawnJoint(std::uintptr_t actor, int rigBone, Vec3& world, unsigned& frame) {
    std::lock_guard guard(probeLock);
    const auto found = probes.find({actor, rigBone});
    if (found == probes.end() || !found->second.have) return false;
    world = found->second.world;
    frame = found->second.frame;
    return true;
}

bool drawnBone(std::uintptr_t actor, int rigBone, Vec3& world, Quat& turn, unsigned& frame) {
    std::lock_guard guard(probeLock);
    const auto found = probes.find({actor, rigBone});
    if (found == probes.end() || !found->second.have || !found->second.turned) return false;
    world = found->second.world;
    turn = found->second.turn;
    frame = found->second.frame;
    return true;
}

unsigned drawnFrame() { return frameCount.load(); }
unsigned long long lastCharacterDrawn() { return characterDrawnAt.load(std::memory_order_relaxed); }
unsigned long long lastPlayerDrawn() { return playerDrawnAt.load(std::memory_order_relaxed); }

}

extern "C" void FapsFrameTick() {
    faps::frameCount.fetch_add(1);
    if (const auto tick = faps::frameTick.load()) {
        try { tick(); } catch (...) { }
    }
}
