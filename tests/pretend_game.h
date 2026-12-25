// The game, pretended, for tests that run the scene runtime without it: characters with a place, a build and the pose
// they were last given; actions, sounds and holds that only remember what was asked of them. Include once per program.
#pragma once

#include "../core/archive.h"
#include "../core/children.h"
#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/objects.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/stage.h"
#include "../game/triggers.h"
#include "../core/spots.h"
#include "../core/holds.h"
#include <functional>
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <atomic>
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

// The game's own time in milliseconds, for what it does by itself: the machine's, unless a suite has a clock of its own.
unsigned long long (*gameTicks)() = [] { return static_cast<unsigned long long>(GetTickCount64()); };
struct Person {
    Placement place;
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> build;
    std::shared_ptr<const BodyPose> pose;
    bool alive = true, held = false;
    bool watched = false;  // as the game's, a build is known only for a character being watched
    int moves = 0, firmMoves = 0;
    std::uint32_t key = 0;  // the game's key for who they are (4 Damiane, 1 Kliff); 0 for an NPC of no account
    bool drawn = true;      // the game draws (and updates) them; an NPC it has set aside is in its list but not drawn
    std::string id = "NHW_Adult_Pretend";  // the game's id for them
    std::vector<Matrix> kept{};  // what was last read of them, watched and drawn: out of view it stays that, as in game/pose.cpp
    // The ground under them, as the game settles a walker on it each frame (groundFrame), and where it draws them: a frame
    // behind what was last written into the body, as the game does (HH-01 B: a step read back a frame later read 4 cm short).
    std::function<float(float x, float z)> ground;
    Vec3 drawnAt{}, wasAt{};
    float wallX = 1e9f;  // the game keeps them short of a wall across x (a step past it is held back)
    // On their way along x (m/s), taking no notice of the first holds sent them; and the holds they were sent.
    float strolls = 0.f;
    int deafTo = 0, holds = 0;
    unsigned long long strolledAt = 0;
};
std::map<std::uintptr_t, Person> people;
std::vector<std::string> ran;
std::map<std::uintptr_t, std::vector<std::string>> ranOn;  // the same, by whom it was done to
int undone = 0;
std::vector<std::vector<std::string>> undoneAfter;  // the actions run by then, each time what a scene changed was put back
std::vector<std::uintptr_t> gearOff;  // whose gear the scene had hidden last (stage::hideGear)
double heard = -1;
ULONGLONG heardAt = 0;
bool sounding = false;
double soundLength = 100;  // seconds, what every pretend sound file decodes to
// Sounds voice by voice, for checks that follow several at once (soundsApart on): each voice's file, where in it it
// started and when on soundClock (the scene's test clock), ending soundLength into the file unless it loops. Off, every
// voice shares the one flag above, as the checks written before them expect.
bool soundsApart = false;
double (*soundClock)() = nullptr;
struct PretendVoice { std::filesystem::path file; double from = 0., at = 0.; bool loop = false; };
std::map<std::uint64_t, PretendVoice> voices;
// 'p'lay (from: where in the file), 's'top, 'a'll stopped, 'f'orget (from: its `lately`), 'v'olume (from: the volume)
struct SoundCall { char what; std::uint64_t id; double from; float fade; };
std::vector<SoundCall> soundCalls;
std::vector<std::vector<std::filesystem::path>> forgets;  // each sound::forget's keep list, in turn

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

// What the game would draw: every bone in the world (and, if asked, how each is turned there).
std::vector<XMVECTOR> drawn(const Person& p, std::vector<XMVECTOR>* turns = nullptr) {
    auto locals = p.build;
    if (p.pose) {
        const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
            auto m = XMMatrixRotationQuaternion(q(turn));
            m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
            locals[bone] = matrix(m);
        };
        if (!p.pose->jointsOnly) set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
        // A joint placed against its parent (a carried object's bone) sits there; the rest keep their build's length.
        for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, joint.placed ? &joint.place : nullptr);
    }
    std::vector<XMMATRIX> model;
    std::vector<XMVECTOR> world;
    const auto& bones = p.binding->rig->bones;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        model.push_back(bones[i].parent < 0 ? matrix(locals[i]) : matrix(locals[i]) * model[bones[i].parent]);
        world.push_back(XMVector3Rotate(XMVectorSetW(model[i].r[3], 0) * v(p.place.scale), q(p.place.rotation)) + v(p.place.position));
        if (turns) {
            XMVECTOR size, turn, place;
            XMMatrixDecompose(&size, &turn, &place, model[i]);
            turns->push_back(XMQuaternionNormalize(XMQuaternionMultiply(turn, q(p.place.rotation))));
        }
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
std::uint32_t characterKey(std::uintptr_t actor) { return actorAlive(actor) ? people[actor].key : 0; }
// A move the game carries out late, as it does an NPC's far move: set moveDelay to hold the next moves that long.
ULONGLONG moveDelay = 0;
struct LateMove { std::uintptr_t actor; Vec3 position; Quat rotation; ULONGLONG at; };
std::vector<LateMove> lateMoves;
void carryOutMoves() {
    for (auto it = lateMoves.begin(); it != lateMoves.end();)
        if (gameTicks() >= it->at) {
            people[it->actor].place.position = it->position;
            people[it->actor].place.rotation = it->rotation;
            it = lateMoves.erase(it);
        } else {
            ++it;
        }
}
bool readPlacement(std::uintptr_t actor, Placement& place) {
    carryOutMoves();
    if (!actorAlive(actor)) return false;
    if (auto& p = people[actor]; p.strolls != 0.f) {
        const auto now = gameTicks();
        if (p.strolledAt && (!p.held || p.holds <= p.deafTo)) p.place.position[0] += p.strolls * (now - p.strolledAt) * .001f;
        p.strolledAt = now;
    }
    place = people[actor].place;
    if (people[actor].ground) place.position = people[actor].drawnAt;
    return true;
}
// The game's own frame for those on the ground: drawn where they stood, then settled onto the ground under them.
void groundFrame() {
    for (auto& [actor, p] : people) {
        if (!p.ground) continue;
        p.drawnAt = p.wasAt;
        p.place.position[1] = p.ground(p.place.position[0], p.place.position[2]);
        p.wasAt = p.place.position;
    }
}
bool readDrawnPlacement(std::uintptr_t actor, Placement& place) { return readPlacement(actor, place); }
// As the game does with an NPC: a short move that leaves their other records behind is put back.
bool shortMovesPutBack = false;
bool moveCharacter(std::uintptr_t actor, const Vec3& position, float yaw, bool firm) {
    ++people[actor].moves;
    if (firm) ++people[actor].firmMoves;
    const auto& was = people[actor].place.position;
    const float dx = position[0] - was[0], dz = position[2] - was[2];
    if (shortMovesPutBack && !firm && std::sqrt(dx * dx + dz * dz) < 3.f) return true;
    if (moveDelay && !firm) {
        lateMoves.push_back({actor, position, yawed(yaw), gameTicks() + moveDelay});
        return true;
    }
    people[actor].place.position = position;
    people[actor].place.rotation = yawed(yaw);
    return true;
}
bool stepBody(std::uintptr_t actor, float x, float z, float yaw) {
    if (!actorAlive(actor)) return false;
    ++people[actor].moves;
    people[actor].place.position[0] = (std::min)(x, people[actor].wallX);
    people[actor].place.position[2] = z;
    people[actor].place.rotation = yawed(yaw);
    return true;
}
float facingOf(const Quat& r) { const auto f = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), q(r)); return std::atan2(-XMVectorGetX(f), -XMVectorGetZ(f)); }
void holdCharacter(std::uintptr_t actor, bool held) {
    if (held && !people[actor].held) ++people[actor].holds;
    people[actor].held = held;
}
void holdAgain(std::uintptr_t actor) { people[actor].holds += people[actor].held; }
void releaseHolds() { for (auto& [id, p] : people) p.held = false; }
void tickHolds() {}
void setBindings(std::vector<std::shared_ptr<const Binding>>) {}
void setFaceHeads(const std::string&, std::vector<FaceHead>) {}
void watchActor(std::uintptr_t actor, bool on) {
    if (!people.count(actor)) return;
    people[actor].watched = on;
    if (!on) people[actor].kept.clear();
}
void forgetActors() { for (auto& [id, p] : people) p.watched = false, p.kept.clear(); }
// Bodies here are drawn as their builds have them: their fullness read from those, as the game's would be.
bool actorGirth(std::uintptr_t actor, Girth& girth) {
    if (!people.count(actor) || !people[actor].binding) return false;
    girth = measureGirth(*people[actor].binding->rig, people[actor].build);
    return true;
}
std::uint64_t actorSeenAgo(std::uintptr_t actor) {
    return actorAlive(actor) && people[actor].watched && people[actor].drawn ? 0 : ~0ull;
}
std::uint64_t actorBuiltAgo(std::uintptr_t actor) { return actorSeenAgo(actor); }
bool actorBuild(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals) {
    if (!actorAlive(actor) || !people[actor].watched) return false;
    auto& p = people[actor];
    if (!p.drawn && p.kept.empty()) return false;
    binding = p.binding;
    if (!p.drawn) {
        locals = p.kept;
        return true;
    }
    locals = p.build;
    if (p.pose) {
        const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
            auto m = XMMatrixRotationQuaternion(q(turn));
            m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
            locals[bone] = matrix(m);
        };
        if (!p.pose->jointsOnly) set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
        // A joint placed against its parent (a carried object's bone) sits there; the rest keep their build's length.
        for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, joint.placed ? &joint.place : nullptr);
    }
    p.kept = locals;
    return true;
}
// The game's own pose: their build as it stands, before any pose of the scene's, and where they stand.
bool actorOwnPose(std::uintptr_t actor, std::shared_ptr<const Binding>& binding, std::vector<Matrix>& locals, Placement& stood) {
    if (!actorAlive(actor) || !people[actor].watched || !people[actor].drawn || !people[actor].binding) return false;
    binding = people[actor].binding;
    locals = people[actor].build;
    stood = people[actor].place;
    return true;
}
void wantOwnPose(std::uintptr_t, bool) {}
bool characterId(std::uintptr_t actor, std::string& id) {
    if (!actorAlive(actor)) return false;
    id = people[actor].id;
    return !id.empty();
}
bool humanId(const std::string& id) { return !notPersonsId(id); }
bool childId(const std::string& id) { return childsId(id); }
void setPose(std::uintptr_t actor, std::shared_ptr<const BodyPose> pose) { people[actor].pose = std::move(pose); }
bool poseShown(std::uintptr_t actor) { return people[actor].pose != nullptr; }
void probeJoint(std::uintptr_t, int) {}
void clearProbes() {}
bool drawnJoint(std::uintptr_t, int, Vec3&, unsigned&) { return false; }
bool drawnBone(std::uintptr_t actor, int rigBone, Vec3& world, Quat& turn, unsigned& frame) {
    if (!actorAlive(actor) || !people[actor].binding) return false;
    std::vector<XMVECTOR> turns;
    const auto places = drawn(people[actor], &turns);
    if (rigBone < 0 || static_cast<std::size_t>(rigBone) >= places.size()) return false;
    world = store(places[static_cast<std::size_t>(rigBone)]);
    XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(turn.data()), turns[static_cast<std::size_t>(rigBone)]);
    frame = 0;
    return true;
}
unsigned drawnFrame() { return 0; }
// The pretend game's carried items: standing where they are, or hanging on a character's bone as the game hangs them -
// drawn where the bone was last drawn, so many centimetres off it and turned so against it. Pinned items are put where
// they are asked to be, to see where that is.
namespace objects {
struct PretendHang {
    std::uintptr_t sync = 0, actor = 0;
    int bone = -1;
    XMFLOAT3 place{};
    XMFLOAT4 turn{0.f, 0.f, 0.f, 1.f};
};
std::vector<Seen> pretendItems;
std::vector<PretendHang> pretendHangs;
std::map<std::uintptr_t, std::array<double, 7>> pretendPins;  // sync -> place and turn
bool ready() { return true; }
bool pinAt(std::uintptr_t sync, const double place[3], const float turn[4]) {
    pretendPins[sync] = {place[0], place[1], place[2], turn[0], turn[1], turn[2], turn[3]};
    return true;
}
void unpin(std::uintptr_t sync) { pretendPins.erase(sync); }
std::vector<Seen> itemsNear(const double place[3], float metres) {
    std::vector<Seen> out, all = pretendItems;
    for (const auto& h : pretendHangs) {
        Vec3 at;
        Quat turn;
        unsigned frame;
        if (!drawnBone(h.actor, h.bone, at, turn, frame)) continue;
        Seen item;
        item.sync = h.sync;
        const auto hung = v(at) + XMVector3Rotate(XMLoadFloat3(&h.place), q(turn));
        item.place[0] = XMVectorGetX(hung);
        item.place[1] = XMVectorGetY(hung);
        item.place[2] = XMVectorGetZ(hung);
        XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(item.turn), XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&h.turn), q(turn))));
        all.push_back(item);
    }
    for (const auto& s : all) {
        double d = 0;
        for (int i = 0; i < 3; ++i) d += (s.place[i] - place[i]) * (s.place[i] - place[i]);
        if (d <= double(metres) * metres) out.push_back(s);
    }
    return out;
}
}
namespace actions {
void run(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string&, bool) {
    ran.push_back(id + "=" + value);
    ranOn[actor].push_back(ran.back());
}
void undoAll() {
    ++undone;
    undoneAfter.push_back(ran);
}
void hideGear(const std::vector<std::uintptr_t>& actors) { gearOff = actors; }
std::atomic<unsigned> frames{0};  // the scene runtime calls tick once a frame
void tick() { ++frames; }
void runNow(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string&) {
    ran.push_back("now " + id + "=" + value);
    ranOn[actor].push_back(ran.back());
}
}
namespace sound {
double pretendNow() { return soundClock ? soundClock() : gameTicks() / 1000.; }
void prepare(const std::filesystem::path&) {}
double length(const std::filesystem::path&) { return soundLength; }
bool play(std::uint64_t id, const std::filesystem::path& file, double from, float, bool loop) {
    heard = from;
    heardAt = gameTicks();
    sounding = true;
    voices[id] = {file, from, pretendNow(), loop};
    soundCalls.push_back({'p', id, from, 0.f});
    return true;
}
void stop(std::uint64_t id, float fade) {
    sounding = false;
    voices.erase(id);
    soundCalls.push_back({'s', id, 0., fade});
}
void stopAll() {
    sounding = false;
    voices.clear();
    soundCalls.push_back({'a', 0, 0., 0.f});
}
bool active(std::uint64_t id) {
    if (!soundsApart) return sounding;
    const auto found = voices.find(id);
    return found != voices.end() && (found->second.loop || found->second.from + pretendNow() - found->second.at < soundLength);
}
void setRate(std::uint64_t, double) {}
void setVolume(std::uint64_t id, float volume) { soundCalls.push_back({'v', id, volume, 0.f}); }
std::optional<double> position(std::uint64_t id) {
    if (!soundsApart) {
        if (!sounding) return {};
        return heard + (gameTicks() - heardAt) / 1000.;
    }
    if (!active(id)) return {};
    const auto& voice = voices[id];
    const double at = voice.from + pretendNow() - voice.at;
    return voice.loop ? std::fmod(at, soundLength) : at;
}
void forget(const std::vector<std::filesystem::path>& keep, double lately) {
    forgets.push_back(keep);
    soundCalls.push_back({'f', 0, lately, 0.f});
}
void forget(const std::filesystem::path&) {}
}
}

