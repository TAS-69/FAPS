// The game, pretended, for tests that run the scene runtime without it: characters with a place, a build and the pose
// they were last given; actions, sounds and holds that only remember what was asked of them. Include once per program.
#pragma once

#include "../core/archive.h"
#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/stage.h"
#include "../game/triggers.h"
#include "../core/spots.h"
#include "../core/holds.h"
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <windows.h>

using namespace faps;
using namespace DirectX;

namespace {
int failures = 0;
// Held bodies started again for being stuck, and holds left as close as the joints allow - counted from the log.
int stuckRestarts = 0, keptUnreachable = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

struct Person {
    Placement place;
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> build;
    std::shared_ptr<const BodyPose> pose;
    bool alive = true, held = false;
    int moves = 0;
};
std::map<std::uintptr_t, Person> people;
std::vector<std::string> ran;
int undone = 0;
double heard = -1;
ULONGLONG heardAt = 0;
bool sounding = false;

XMVECTOR v(const Vec3& p) { return XMVectorSet(p[0], p[1], p[2], 0); }
XMVECTOR q(const Quat& p) { return XMVectorSet(p[0], p[1], p[2], p[3]); }
Vec3 store(FXMVECTOR p) { XMFLOAT3 f; XMStoreFloat3(&f, p); return {f.x, f.y, f.z}; }
Matrix matrix(const XMMATRIX& m) { Matrix out; XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(out.data()), m); return out; }
XMMATRIX matrix(const Matrix& m) { return XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(m.data())); }

// A build with longer or shorter limbs, and a bone scale as body mods apply.
std::vector<Matrix> build(const Rig& rig, float legs, float arms, float trunk) {
    std::vector<Matrix> out;
    for (const auto& bone : rig.bones) {
        const int slot = slotOf(bone.name);
        const bool leg = slot == sLCalf || slot == sRCalf || slot == sLFoot || slot == sRFoot;
        const bool arm = slot == sLForearm || slot == sRForearm || slot == sLHand || slot == sRHand;
        const bool spine = slot == sSpine1 || slot == sSpine2 || slot == sNeck;
        const float s = leg ? legs : arm ? arms : spine ? trunk : 1.f;
        auto m = XMMatrixRotationQuaternion(XMQuaternionNormalize(q(bone.bind)));
        m.r[3] = XMVectorSet(bone.rest[0] * s, bone.rest[1] * s, bone.rest[2] * s, 1);
        out.push_back(matrix(m));
    }
    return out;
}

// What the game would draw: every bone in the world.
std::vector<XMVECTOR> drawn(const Person& p) {
    auto locals = p.build;
    if (p.pose) {
        const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
            auto m = XMMatrixRotationQuaternion(q(turn));
            m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
            locals[bone] = matrix(m);
        };
        set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
        for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, nullptr);
    }
    std::vector<XMMATRIX> model;
    std::vector<XMVECTOR> world;
    const auto& bones = p.binding->rig->bones;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        model.push_back(bones[i].parent < 0 ? matrix(locals[i]) : matrix(locals[i]) * model[bones[i].parent]);
        world.push_back(XMVector3Rotate(XMVectorSetW(model[i].r[3], 0) * v(p.place.scale), q(p.place.rotation)) + v(p.place.position));
    }
    return world;
}
XMVECTOR joint(const Person& p, int slot) { return drawn(p)[p.binding->bone[slot]]; }
float length(FXMVECTOR d) { return XMVectorGetX(XMVector3Length(d)); }
float flat(FXMVECTOR d) { return length(XMVectorSetY(d, 0)); }
Quat yawed(float yaw) { return {0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}; }
}

// The game, pretended.
// The log goes nowhere, unless FAPS_TEST_LOG asks for it on the console.
namespace ml::Log {
void Write(const char*, const char* format, ...) {
    if (std::strstr(format, " stuck (holds")) ++stuckRestarts;
    if (std::strstr(format, "not started again")) ++keptUnreachable;
    static const bool shown = std::getenv("FAPS_TEST_LOG") != nullptr;
    if (!shown) return;
    va_list values;
    va_start(values, format);
    std::vprintf(format, values);
    va_end(values);
    std::printf("\n");
}
}
namespace faps {
const Addresses* addresses() { static Addresses a; return &a; }
std::uintptr_t playerActor() { return 1; }
bool actorAlive(std::uintptr_t actor) { return people.count(actor) && people[actor].alive; }
bool readPlacement(std::uintptr_t actor, Placement& place) {
    if (!actorAlive(actor)) return false;
    place = people[actor].place;
    return true;
}
bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw) {
    people[actor].place.position = position;
    people[actor].place.rotation = yawed(yaw);
    ++people[actor].moves;
    return true;
}
float facingOf(const Quat& r) { const auto f = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), q(r)); return std::atan2(-XMVectorGetX(f), -XMVectorGetZ(f)); }
void holdCharacter(std::uintptr_t actor, bool held) { people[actor].held = held; }
void releaseHolds() { for (auto& [id, p] : people) p.held = false; }
void tickHolds() {}
void setBindings(std::vector<std::shared_ptr<const Binding>>) {}
void watchActor(std::uintptr_t, bool) {}
void forgetActors() {}
// Bodies here are drawn as their builds have them: their fullness read from those, as the game's would be.
bool actorGirth(std::uintptr_t actor, Girth& girth) {
    if (!people.count(actor) || !people[actor].binding) return false;
    girth = measureGirth(*people[actor].binding->rig, people[actor].build);
    return true;
}
bool actorBuild(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals) {
    if (!actorAlive(actor)) return false;
    auto& p = people[actor];
    binding = p.binding;
    locals = p.build;
    if (p.pose) {
        const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
            auto m = XMMatrixRotationQuaternion(q(turn));
            m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
            locals[bone] = matrix(m);
        };
        set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
        for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, nullptr);
    }
    return true;
}
void setPose(std::uintptr_t actor, std::shared_ptr<const BodyPose> pose) { people[actor].pose = std::move(pose); }
bool poseShown(std::uintptr_t actor) { return people[actor].pose != nullptr; }
void probeJoint(std::uintptr_t, int) {}
void clearProbes() {}
bool drawnJoint(std::uintptr_t, int, Vec3&, unsigned&) { return false; }
unsigned drawnFrame() { return 0; }
namespace actions {
void run(const std::string& id, std::uintptr_t, const std::string& value, const std::string&, bool) { ran.push_back(id + "=" + value); }
void undoAll() { ++undone; }
void tick() {}
void runNow(const std::string& id, std::uintptr_t, const std::string& value, const std::string&) { ran.push_back("now " + id + "=" + value); }
}
namespace sound {
void prepare(const std::filesystem::path&) {}
double length(const std::filesystem::path&) { return 100; }
bool play(std::uint64_t, const std::filesystem::path&, double from, float, bool) { heard = from; heardAt = GetTickCount64(); sounding = true; return true; }
void stop(std::uint64_t, float) { sounding = false; }
void stopAll() { sounding = false; }
bool active(std::uint64_t) { return sounding; }
void setRate(std::uint64_t, double) {}
std::optional<double> position(std::uint64_t) { if (!sounding) return {}; return heard + (GetTickCount64() - heardAt) / 1000.; }
}
}

