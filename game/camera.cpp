#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include <DirectXMath.h>
#include <intrin.h>

#include "camera.h"

#include "addresses.h"
#include "outsiders.h"
#include "config.h"
#include "mem.h"
#include "world.h"
#include "../core/lang.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace faps::camera {
namespace {

using PoseUpdate = void*(__fastcall*)(void*, const float*, const float*, const float*, const float*, const float*, void*);
using SceneUpdate = void (*)(void*, const float*, unsigned char, unsigned char);
// The lens composer takes four arguments and returns nothing, as far as its code on build 6b2386b5 shows (Kliffhanger
// hooks it so). The detour all the same hands on two arguments more and hands back whatever comes back in rax: the
// function is known by its first bytes alone, and those would read the same on a game update that gave it a fifth
// argument or a result, which a detour of exactly four and void would then lose.
using ComposeLens = std::uintptr_t (*)(void*, const void*, void*, void*, void*, void*);
using Vector = std::array<float, 3>;
using Rotation = std::array<float, 16>;
using Transform = std::array<float, 12>;

constexpr std::uint32_t managerScene = 0x40;  // the camera manager's scene node

enum class Route { untried, installed, unavailable };
std::atomic<Route> route{Route::untried};
std::string unavailable;
PoseUpdate originalPose = nullptr;
SceneUpdate originalScene = nullptr;
ComposeLens originalLens = nullptr;

// MinHook puts a hook's trampoline within 1 GB of the function it hooks, and the game sits at a fixed address and fills
// the space round its code as the world loads: by the first scene there can be no room left (MinHook's "memory alloc",
// 9), and the free camera never starts. So 64 KB beside the camera's functions is kept as soon as they are found, and
// handed to MinHook just before the route goes in. Render thread only, as prepare() and start() are.
constexpr std::uintptr_t hookReach = 0x40000000;  // MinHook's own limit, either way
constexpr std::uintptr_t keptSize = 0x10000;      // one allocation granule
void* keptRoom = nullptr;
bool roomLooked = false;
ULONGLONG retryAt = 0;  // after a route that found no room: when to try again
bool toldNoRoom = false;

// A free granule-aligned 64 KB within MinHook's reach of both functions, nearest first, or 0.
std::uintptr_t freeRoomNear(std::uintptr_t low, std::uintptr_t high) {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const std::uintptr_t granule = info.dwAllocationGranularity ? info.dwAllocationGranularity : keptSize;
    const std::uintptr_t lowest = high > hookReach ? high - hookReach + granule : granule;
    const std::uintptr_t highest = low + hookReach - keptSize - granule;
    const auto fits = [&](std::uintptr_t at) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m) || m.State != MEM_FREE) return false;
        return at + keptSize <= reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize;
    };
    // Downward from below the lower function, then upward from above the higher.
    for (std::uintptr_t at = (low & ~(granule - 1)) - granule; at >= lowest && at < low;) {
        if (fits(at)) return at;
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m)) break;
        // Free but ending too soon: the granule below may fit. In use: below the whole allocation.
        const auto base = m.State == MEM_FREE ? at : reinterpret_cast<std::uintptr_t>(m.AllocationBase);
        if (base < granule) break;
        at = (base & ~(granule - 1)) - granule;
    }
    for (std::uintptr_t at = (high + granule) & ~(granule - 1); at <= highest;) {
        if (fits(at)) return at;
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m)) break;
        at = (reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize + granule - 1) & ~(granule - 1);
    }
    return 0;
}

template<class T> bool read(const void* at, T& value) noexcept { return mem::copy(&value, reinterpret_cast<std::uintptr_t>(at), sizeof(T)); }

float dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector cross(const Vector& a, const Vector& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Vector unit(Vector v) {
    const auto size = std::sqrt(dot(v, v));
    if (!std::isfinite(size) || size < 1e-4f) return {};
    for (auto& axis : v) axis /= size;
    return v;
}

struct Basis { Vector position{}, right{}, up{}, forward{}; };

bool valid(const Basis& b) {
    const auto isUnit = [](const Vector& v) { return std::abs(dot(v, v) - 1.f) < .01f; };
    return isUnit(b.right) && isUnit(b.up) && isUnit(b.forward) && std::abs(dot(b.right, b.up)) < .01f && std::abs(dot(b.right, b.forward)) < .01f &&
           std::abs(dot(b.up, b.forward)) < .01f &&
           std::all_of(b.position.begin(), b.position.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e6f; });
}
// +1 when the game's right is up x forward.
float handedness(const Basis& b) { return dot(cross(b.up, b.forward), b.right) < 0.f ? -1.f : 1.f; }

struct State {
    bool active = false, captured = false, showing = false;
    void* object = nullptr;
    Basis game, shown, home;  // the game's own view, what is shown, and where flying began
    Vector velocity{};        // flying, metres a second: eases towards what the keys ask
    Vector handedPosition{}, handedEye{}, handedNode{};  // what the pose and scene steps were last handed, for the log
    float lens = 0.f;  // what the view shown is filmed through, vertical degrees; 0: the game's own lens
};

// A position kept within `reach` of where the free camera began. A view already further (a director put it there)
// may come back, never go further.
// Dev builds: [Debug] CameraReach (metres, 60 by default) brings that in, to tell whether views far from where the
// game's camera was bear on the crashes seen with the camera directed. Read again at most once a second.
float reachNow() {
#ifndef FAPS_RELEASE
    static unsigned long long readAt = 0;
    static float metres = reach;
    const auto now = GetTickCount64();
    if (!readAt || now - readAt > 1000) {
        readAt = now;
        metres = static_cast<float>(std::clamp(config::number(L"Debug", L"CameraReach", static_cast<int>(reach)), 2, static_cast<int>(reach)));
    }
    return metres;
#else
    return reach;
#endif
}
Vector withinReach(const Vector& from, const Vector& to, const Vector& home) {
    const Vector away{to[0] - home[0], to[1] - home[1], to[2] - home[2]};
    const Vector before{from[0] - home[0], from[1] - home[1], from[2] - home[2]};
    const float distance = std::sqrt(dot(away, away)), limit = (std::max)(reachNow(), std::sqrt(dot(before, before)));
    if (!(distance > limit)) return to;
    return {home[0] + away[0] / distance * limit, home[1] + away[1] / distance * limit, home[2] + away[2] / distance * limit};
}
struct Scene {
    std::uintptr_t manager = 0, object = 0;
    ULONGLONG nextSearch = 0;
    bool sampled = false, matched = false, ready = false;
    Transform sample{};
    DirectX::XMFLOAT4X4 relativeBasis{};
    Vector relativePosition{};
    Basis applied{};
    float lens = 0.f;  // the lens of the view applied: taken up with it, so a cut changes both in one frame
};

SRWLOCK lock = SRWLOCK_INIT;
State state;
Scene scene;
std::atomic<std::uintptr_t> watchedScene{0};
std::atomic<std::uintptr_t> learnedType{0};
// The game camera whose pose F.A.P.S replaced last: set and cleared with the lock held, so the lens step, which asks
// whose view a camera shows, can pass every other camera by without the lock.
std::atomic<void*> viewCamera{nullptr};
// Who moved the view last, as far as this file can tell: 1 fly() (the user), 2 aim() (whoever directs), 3 ride() (a
// character's own eyes). For the log.
std::atomic<int> movedBy{0};

struct Locked {
    Locked() { AcquireSRWLockExclusive(&lock); }
    ~Locked() { ReleaseSRWLockExclusive(&lock); }
};

// [Debug] SplitViewCm and SplitViewWhich (dev builds, read with the experiment's other keys further down): one part of
// what the game is handed stands that many centimetres behind the view shown, along it, and the rest keeps the near
// eye. It is for telling which of them the game measures a close character from, and whether the picture is drawn from
// another: `pose` moves the pose step's position and eye, `position` and `eye` one of the two, `scene` the node the
// renderer views from. A point straight behind sees all the near one does, so nothing should drop out of the picture.
enum class Split : int { none, pose, position, eye, scene };
std::atomic<int> splitWhich{0}, splitCm{0};
// How far back `part` stands now, metres: 0 unless the keys ask.
float splitBack(Split part) {
    const auto which = static_cast<Split>(splitWhich.load(std::memory_order_relaxed));
    const bool back = which == part || (which == Split::pose && (part == Split::position || part == Split::eye));
    return back ? static_cast<float>(splitCm.load(std::memory_order_relaxed)) / 100.f : 0.f;
}

bool gameCamera(const void* camera) {
    const auto* a = addresses();
    if (!a || !camera) return false;
    const auto current = mem::pointer(a->base + a->cameraCurrent);
    std::uintptr_t type = 0;
    if (current != reinterpret_cast<std::uintptr_t>(camera) || !read(camera, type)) return false;
    std::uintptr_t none = 0;
    if (type >= a->base && type < a->base + 0x20000000 && learnedType.compare_exchange_strong(none, type)) LOG("Camera: found the game camera.");
    return type == learnedType.load();
}

// The camera manager's class: the build's RTTI gives it, or (game build 6b196c20 has none) learnManager does.
std::atomic<std::uintptr_t> learnedManager{0};

bool isManager(std::uintptr_t object) {
    const auto* a = addresses();
    const auto type = !a ? 0 : a->cameraManager ? a->base + a->cameraManager : learnedManager.load();
    return type && object >= 0x10000 && object < 0x800000000000ull && mem::pointer(object) == type;
}

// Without RTTI, the camera manager is the one object under the world root whose scene node holds the game camera's own
// position (within a metre, as three floats anywhere in the node's first 1 KB): the node the free camera carries along.
// Two candidates that both hold it, or none, and nothing is learned.
template<class Roots> void learnManager(const Addresses* a, const Roots& roots) {
    if (a->cameraManager || learnedManager.load()) return;
    const auto camera = mem::pointer(a->base + a->cameraCurrent);
    float at[3]{};
    if (!camera || !mem::copy(at, camera + 0xc8, sizeof at) || !std::isfinite(at[0] + at[1] + at[2])) return;
    std::uintptr_t found = 0;
    for (const auto candidate : roots) {
        const auto type = candidate >= 0x10000 && candidate < 0x800000000000ull ? mem::pointer(candidate) : 0;
        const auto node = type >= a->base + 0x1000 && type < a->base + a->size ? mem::pointer(candidate + managerScene) : 0;
        std::array<float, 0x100> floats{};
        if (!node || !mem::copy(floats.data(), node, sizeof floats)) continue;
        bool holds = false;
        for (std::size_t i = 0; i + 3 <= floats.size() && !holds; ++i)
            holds = std::abs(floats[i] - at[0]) < 1.f && std::abs(floats[i + 1] - at[1]) < 1.f && std::abs(floats[i + 2] - at[2]) < 1.f;
        if (!holds) continue;
        if (found && found != type) return;
        found = type;
    }
    std::uintptr_t none = 0;
    if (found && learnedManager.compare_exchange_strong(none, found))
        LOG("Camera: learned the camera manager's class from the live game: game+%llx.", static_cast<unsigned long long>(found - a->base));
}

// With the lock held: the camera manager under the world root, and its scene node.
void findScene() {
    const auto* a = addresses();
    if (!isManager(scene.manager)) {
        const auto now = GetTickCount64();
        if (now < scene.nextSearch) return;
        scene.nextSearch = now + 2000;
        scene.manager = 0;
        const auto root = mem::pointer(a->base + a->worldRoot);
        std::array<std::uintptr_t, 0x800 / sizeof(void*)> roots{};
        if (!root || !mem::copy(roots.data(), root, sizeof roots)) return;
        learnManager(a, roots);
        for (const auto candidate : roots)
            if (isManager(candidate)) {
                scene.manager = candidate;
                break;
            }
    }
    const auto object = scene.manager ? mem::pointer(scene.manager + managerScene) : 0;
    if (object != scene.object) {
        scene.object = object;
        watchedScene.store(object);
        scene.sampled = scene.matched = scene.ready = false;
        state.captured = false;
    }
}

DirectX::XMMATRIX basisMatrix(const Basis& v) {
    const auto& r = v.right;
    const auto& u = v.up;
    const auto& f = v.forward;
    return {r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, 0, 0, 0, 1};
}

// With the lock held: how the scene node sits against the camera, so it can be carried along with any view.
bool relate(const Basis& view) {
    using namespace DirectX;
    if (!scene.sampled) return false;
    const auto& t = scene.sample;
    const auto q = XMVectorSet(t[3], t[4], t[5], t[6]);
    const float length = XMVectorGetX(XMVector4LengthSq(q));
    if (!std::isfinite(length) || std::abs(length - 1.f) > .05f) return false;
    short tile[2]{};
    std::memcpy(tile, &t[10], sizeof tile);
    const Vector offset{t[7] + tile[0] * 1000.f - view.position[0], t[8] - view.position[1], t[9] + tile[1] * 1000.f - view.position[2]};
    if (!std::isfinite(dot(offset, offset)) || dot(offset, offset) > 25.f) return false;
    XMStoreFloat4x4(&scene.relativeBasis, XMMatrixRotationQuaternion(XMQuaternionNormalize(q)) * XMMatrixTranspose(basisMatrix(view)));
    scene.relativePosition = {dot(offset, view.right), dot(offset, view.up), dot(offset, view.forward)};
    return true;
}

void updateScene(void* object, const float* transform, unsigned char a, unsigned char b) {
    using namespace DirectX;
    const auto address = reinterpret_cast<std::uintptr_t>(object);
    const auto watched = watchedScene.load();
    if (!watched || (address != watched && address + 0x28 != watched)) {
        originalScene(object, transform, a, b);
        return;
    }
    alignas(16) Transform adjusted{};
    bool replace = false;
    {
        Locked held;
        if (state.active && scene.object && (address == scene.object || address + 0x28 == scene.object) &&
            mem::copy(adjusted.data(), reinterpret_cast<std::uintptr_t>(transform), 44)) {
            if (!scene.matched) {
                scene.sample = adjusted;
                scene.sampled = true;
            } else if (state.showing) {
                const auto& view = state.shown;
                XMFLOAT4 turn{};
                XMStoreFloat4(&turn, XMQuaternionNormalize(XMQuaternionRotationMatrix(XMLoadFloat4x4(&scene.relativeBasis) * basisMatrix(view))));
                std::memcpy(&adjusted[3], &turn, sizeof turn);
                Vector position = view.position;
                // [Debug] SplitViewWhich=scene: this node stands back along the view and the pose keeps the near eye.
                if (const float back = splitBack(Split::scene); back != 0.f)
                    for (unsigned axis = 0; axis < 3; ++axis) position[axis] -= view.forward[axis] * back;
                for (unsigned axis = 0; axis < 3; ++axis)
                    position[axis] += scene.relativePosition[0] * view.right[axis] + scene.relativePosition[1] * view.up[axis] +
                                      scene.relativePosition[2] * view.forward[axis];
                state.handedNode = position;
                const short tile[]{static_cast<short>(position[0] / 1000.f), static_cast<short>(position[2] / 1000.f)};
                adjusted[7] = position[0] - tile[0] * 1000.f;
                adjusted[8] = position[1];
                adjusted[9] = position[2] - tile[1] * 1000.f;
                std::memcpy(&adjusted[10], tile, sizeof tile);
                scene.applied = view;
                scene.lens = state.lens;
                scene.ready = true;
                replace = true;
            }
        }
    }
    originalScene(object, replace ? adjusted.data() : transform, a, b);
}

// The pose update builds the view matrix the game also culls with from the rotation and `eye`; both move with the view
// shown, so the world around the free camera is drawn, not the world around the game's.
void* __fastcall updatePose(void* object, const float* rotation, const float* position, const float* a, const float* tilePosition, const float* eye,
                            void* tail) {
    alignas(32) Rotation nextRotation{};
    alignas(16) Vector nextPosition{}, nextTile{}, nextEye{};
    bool replace = false;
    {
        Locked held;
        Vector enginePosition{}, engineTile{}, engineEye{};
        if (state.active && gameCamera(object) && read(rotation, nextRotation) && read(position, enginePosition) && read(tilePosition, engineTile) &&
            read(eye, engineEye)) {
            findScene();
            const Basis game{enginePosition, {nextRotation[0], nextRotation[4], nextRotation[8]}, {nextRotation[1], nextRotation[5], nextRotation[9]},
                             {nextRotation[2], nextRotation[6], nextRotation[10]}};
            const bool good = valid(game);
            if (good) state.game = game;
            if (!state.captured || state.object != object) {
                state.object = object;
                state.showing = false;
                scene.ready = false;
                state.captured = good && relate(game);
                scene.matched = state.captured;
                if (state.captured) {
                    // Flying starts from exactly what the game shows.
                    state.shown = state.home = game;
                    state.showing = true;
                    LOG("Camera: the free camera has the view.");
                }
            }
            if (state.captured && state.showing && scene.ready) {
                const auto& view = scene.applied;
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    nextRotation[axis * 4] = view.right[axis];
                    nextRotation[axis * 4 + 1] = view.up[axis];
                    nextRotation[axis * 4 + 2] = view.forward[axis];
                }
                nextPosition = view.position;
                // [Debug] SplitViewWhich=pose, position or eye: the position, the eye the view matrix is built from, or
                // both stand back along the view, and the scene node keeps the near eye. Without it both are the view's.
                Vector eyeAt = view.position;
                const float positionBack = splitBack(Split::position), eyeBack = splitBack(Split::eye);
                for (std::size_t axis = 0; axis < 3 && (positionBack != 0.f || eyeBack != 0.f); ++axis) {
                    nextPosition[axis] -= view.forward[axis] * positionBack;
                    eyeAt[axis] -= view.forward[axis] * eyeBack;
                }
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    nextTile[axis] = nextPosition[axis] - (enginePosition[axis] - engineTile[axis]);
                    nextEye[axis] = engineEye[axis] + (eyeAt[axis] - enginePosition[axis]);
                }
                state.handedPosition = nextPosition;
                state.handedEye = nextEye;
                replace = true;
            }
        }
        // Whose view this camera shows, for the lens step: F.A.P.S's only while its pose is replaced here.
        if (replace) viewCamera.store(object, std::memory_order_relaxed);
        else if (viewCamera.load(std::memory_order_relaxed) == object) viewCamera.store(nullptr, std::memory_order_relaxed);
    }
    return originalPose(object, replace ? nextRotation.data() : rotation, replace ? nextPosition.data() : position, a,
                        replace ? nextTile.data() : tilePosition, replace ? nextEye.data() : eye, tail);
}

// ---- Close characters ---------------------------------------------------------------------------------------------
// The game hides a character its camera comes within about 0.8 m of. The camera's description carries a flag for it
// ("_useOverlapCharacterHide"), and the lens composer, which fills that description each frame, writes the flag last of
// all, at description + lensHideFlag (0xBC on game build 6b2386b5). keepCloseCharacters clears it again once the game's
// routine has run: for the one camera whose pose F.A.P.S is replacing, while that camera is the one the game uses, and
// for no other. Seen in game on 2.07.03 to be what hides them; the [Debug] keys further down are what that was found out
// with, and for a look at what else it might be should an update change it.
// The hook follows Kliffhanger's composeLens (native_camera.cpp, by TAS-69), which sets depth of field in the same
// description after the same routine.
// The same step films a view through a lens of its own (setLens): the description's field of view is written over for
// that one camera, that frame, and so is the projection matrix the routine made of it and hands back beside it, which is
// what the picture is drawn with. (The angle alone, written on its own, changed nothing to be seen: dev 0.6.106.) The
// game fills both anew every frame, with its own or the player's, so there is nothing to put back: once F.A.P.S writes no
// more, the next frame is the game's.

enum class Lens { untried, installed, unavailable };
std::atomic<Lens> lens{Lens::untried};
std::mutex lensLock;
std::string lensWhy;        // lensLock: what made it unavailable
int lensTries = 0;          // render thread, as the next
ULONGLONG lensRetryAt = 0;

std::atomic<bool> keepAsked{false};   // keepCloseCharacters(): what Settings asks
std::atomic<bool> keepKey{false};     // [Debug] KeepCloseCharacters, dev builds
std::atomic<bool> keepEvery{false};   // [Debug] KeepCloseCharacters=2, dev builds: see lensDone
std::atomic<bool> keepOn{false};      // either of the first two
std::atomic<bool> lensLogged{false};  // [Debug] LogLens, dev builds
std::atomic<bool> lensAsked{false};   // letLens(): a view may ask for a lens of its own
std::atomic<bool> lensBusy{false};    // any of those three on: all the detour looks at while none is
// The game's own field of view as it last filled it for the camera F.A.P.S films through, vertical degrees; 0 until
// one has been read that can be one. And whether the last lens of F.A.P.S's own could be written.
std::atomic<float> gamesLens{0.f};
std::atomic<bool> lensRefused{false};
// How many calls in a row could not be written: one alone says nothing, and would leave the rest of a scene without lenses.
std::atomic<int> lensRefusals{0};
constexpr int refusalsToBelieve = 10;

// The description's other fields, as build 6b2386b5's composer fills them. How far each lies before the hide flag, whose
// own place is read from the game's code: fields before the flag have moved with it so far.
constexpr std::uint32_t flagToFieldOfView = 0xbc - 0x9c, flagToNearClip = 0xbc - 0xb4, flagToFarClip = 0xbc - 0xb8;
// The field of view in a description, vertical degrees, or 0 where what is there and in the two clips beside it cannot
// be those: another game version may have moved them, and then nothing is written.
float lensIn(std::uintptr_t flagAt) noexcept {
    float degrees = 0.f, nearest = 0.f, farthest = 0.f;
    if (!mem::read(flagAt - flagToFieldOfView, degrees) || !mem::read(flagAt - flagToNearClip, nearest) || !mem::read(flagAt - flagToFarClip, farthest))
        return 0.f;
    const bool sound = degrees >= 5.f && degrees <= 150.f && nearest > 1e-3f && nearest < 5.f && farthest > 50.f && farthest < 1e8f;
    return sound ? degrees : 0.f;
}
// The projection matrix the routine hands back with a description (its third argument), as build 6b2386b5 makes it: row by
// row, one over the tangent of half the field of view fifth, the same over the picture's shape first, and depth reversed
// without a far end. The field of view it draws, or 0 where it is no such matrix.
using Projection = std::array<float, 16>;
float drawnThrough(const Projection& m) noexcept {
    for (const int i : {1, 2, 3, 4, 6, 7, 8, 9, 12, 13, 15})
        if (!(std::abs(m[i]) < 1e-3f)) return 0.f;
    if (!(std::abs(m[11] - 1.f) < 1e-3f) || !(m[0] > 0.f) || !(m[5] > 0.f)) return 0.f;
    const float shape = m[5] / m[0];
    return shape > .2f && shape < 10.f ? 2.f * std::atan(1.f / m[5]) * 57.29578f : 0.f;
}
// Whether the routine had no camera to go by and left the matrix as it was handed in, the identity: what the description
// then says of a lens is nobody's, and there is nothing to change.
bool filledNothing(const void* projection) noexcept {
    Projection m{};
    return projection && mem::read(reinterpret_cast<std::uintptr_t>(projection), m) && m[0] == 1.f && m[5] == 1.f && m[10] == 1.f && m[15] == 1.f;
}
// Whether a description and its matrix are filled for one and the same field of view, `own` degrees.
bool lensAgrees(const void* projection, float own) noexcept {
    Projection m{};
    return own > 0.f && projection && mem::read(reinterpret_cast<std::uintptr_t>(projection), m) && std::abs(drawnThrough(m) - own) < .05f;
}
// Both changed from `own` degrees to `wanted`: both or neither. False where they are not what they are taken to be.
bool filmThrough(std::uintptr_t fieldAt, void* projection, float own, float wanted) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(projection);
    Projection m{};
    if (!lensAgrees(projection, own) || !mem::read(at, m)) return false;
    const auto before = m;
    const float nearer = std::tan(own * .5f / 57.29578f) / std::tan(wanted * .5f / 57.29578f);
    m[0] *= nearer;
    m[5] *= nearer;
    if (!mem::write(at, m.data(), sizeof m)) return false;
    if (mem::write(fieldAt, &wanted, sizeof wanted)) return true;
    mem::write(at, before.data(), sizeof before);
    return false;
}
// Since keeping was last switched on, for the view F.A.P.S had: the flag set by the game and cleared, found clear
// already, and not reached at all.
std::atomic<std::uint64_t> flagCleared{0}, flagClear{0}, flagFailed{0};

// With the lock held: whether `camera` shows F.A.P.S's view now - the camera the pose step is replacing, and still the
// one the game uses.
bool oursNow(const Addresses& a, const void* camera) {
    return state.active && state.captured && state.showing && scene.ready && state.object == camera &&
           mem::pointer(a.base + a.cameraCurrent) == reinterpret_cast<std::uintptr_t>(camera);
}

#ifndef FAPS_RELEASE
void tellLens(const Addresses& a, std::uintptr_t caller, const void* camera, const void* projection, const void* description, bool ours,
              bool readable, unsigned char before, bool wrote);
#endif

// After the game's own lens routine, on a call that has anything to do. The flag is read and written guarded: a
// description that is not where it is taken to be costs a count, not the game.
__declspec(noinline) void lensDone(void* camera, void* projection, void* description, std::uintptr_t caller) noexcept {
    const auto* a = addresses();
    if (!a || !a->lensHideFlag || !camera || !description) return;
    const auto flagAt = reinterpret_cast<std::uintptr_t>(description) + a->lensHideFlag;
    unsigned char before = 0;
    const bool readable = mem::read(flagAt, before);
    bool ours = false, wrote = false;
    // [Debug] KeepCloseCharacters=2 (dev builds) clears the flag in every description the composer fills while F.A.P.S
    // has the view, whichever camera it is filled for: to tell a flag that does nothing from the wrong camera's flag.
    const bool every = keepEvery.load(std::memory_order_relaxed);
    if (every || camera == viewCamera.load(std::memory_order_relaxed)) {
        // With the lock held from the look to the write, so stop() cannot hand the view back in between: once it has
        // returned, nothing more is written.
        Locked held;
        const auto filmed = viewCamera.load(std::memory_order_relaxed);
        ours = camera == filmed && oursNow(*a, camera);
        const bool during = ours || (every && filmed && oursNow(*a, filmed));
        if (during && keepOn.load(std::memory_order_relaxed)) {
            const unsigned char clear = 0;
            if (readable && before) wrote = mem::write(flagAt, &clear, 1);
            auto& count = wrote ? flagCleared : readable && !before ? flagClear : flagFailed;
            count.fetch_add(1, std::memory_order_relaxed);
        }
        if (ours && !filledNothing(projection)) {
            const float own = lensIn(flagAt), wanted = lensAsked.load(std::memory_order_relaxed) ? scene.lens : 0.f;
            if (own > 0.f) gamesLens.store(own, std::memory_order_relaxed);
            // Without a lens to set, looked at as well once it was refused: as it should be again, the next shot has its own.
            const bool refused = lensRefused.load(std::memory_order_relaxed);
            if (wanted > 0.f ? filmThrough(flagAt - flagToFieldOfView, projection, own, wanted) : refused && lensAgrees(projection, own)) {
                lensRefusals.store(0, std::memory_order_relaxed);
                lensRefused.store(false, std::memory_order_relaxed);
            } else if (wanted > 0.f && lensRefusals.fetch_add(1, std::memory_order_relaxed) + 1 >= refusalsToBelieve)
                lensRefused.store(true, std::memory_order_relaxed);
        }
    }
    // The game's own is read once before that too, so that the first view with a lens has it from its first frame.
    if (!ours && gamesLens.load(std::memory_order_relaxed) <= 0.f && mem::pointer(a->base + a->cameraCurrent) == reinterpret_cast<std::uintptr_t>(camera) &&
        !filledNothing(projection))
        if (const float own = lensIn(flagAt); own > 0.f) gamesLens.store(own, std::memory_order_relaxed);
#ifndef FAPS_RELEASE
    if (lensLogged.load(std::memory_order_relaxed)) tellLens(*a, caller, camera, projection, description, ours, readable, before, wrote);
#else
    (void)caller;
#endif
}

// The game's routine always runs first and is handed everything as it came. With keeping, lenses and the log all off,
// one look at a flag is all that follows.
std::uintptr_t composeLens(void* camera, const void* view, void* projection, void* description, void* fifth, void* sixth) {
    const auto result = originalLens(camera, view, projection, description, fifth, sixth);
    if (lensBusy.load(std::memory_order_relaxed)) lensDone(camera, projection, description, reinterpret_cast<std::uintptr_t>(_ReturnAddress()));
    return result;
}

void lensUnavailable(const std::string& why) {
    {
        std::lock_guard held(lensLock);
        lensWhy = why;
    }
    lens.store(Lens::unavailable);
    LOG("Camera: the game's lens can't be reached here (%s): it hides characters close to the camera as it always did, and MMD cameras "
        "film through its own lens.",
        why.c_str());
}

// The exe is protected and the addresses come from its file on disk, so the composer's first bytes in memory are held
// against the file's before anything is hooked. As Kliffhanger's matchesFunction: the same bytes; or another mod's jump
// over the first of them (the longest such detour ends within 16 bytes) and the file's bytes after it, and then
// MinHook chains this hook before that mod's.
bool lensAsOnDisk(const Addresses& a) {
    unsigned char now[Addresses::lensHeadSize]{};
    if (!mem::copy(now, a.base + a.lensComposer, sizeof now)) return false;
    if (std::memcmp(now, a.lensHead, sizeof now) == 0) return true;
    const bool relative = now[0] == 0xe9, absolute = now[0] == 0xff && now[1] == 0x25;
    const bool byRegister = now[0] == 0x48 && now[1] == 0xb8 && now[10] == 0xff && now[11] == 0xe0;
    constexpr std::size_t patched = 16;
    return (relative || absolute || byRegister) && std::memcmp(now + patched, a.lensHead + patched, sizeof now - patched) == 0;
}

// Render thread. Places the lens hook the first time something wants it (keeping close characters, a lens, or the log), once
// the camera route is in: without the route F.A.P.S never has the view, and there is nothing here for it to do. Whoever
// never asks never has the game's lens routed. Once placed it stays, passing everything through while off.
void placeLens() {
    if (lens.load() != Lens::untried || route.load() != Route::installed || !lensBusy.load()) return;
    const auto now = GetTickCount64();
    if (now < lensRetryAt) return;
    const auto* a = addresses();
    if (!a) return;
    if (!a->lensComposer || !a->lensHideFlag) return lensUnavailable(TR_MARK("this game version's lens code was not found"));
    if (!lensAsOnDisk(*a)) return lensUnavailable(TR_MARK("the game's lens code in memory is not what its file on disk has"));
    auto* target = reinterpret_cast<void*>(a->base + a->lensComposer);
    const auto made = MH_CreateHook(target, reinterpret_cast<void*>(&composeLens), reinterpret_cast<void**>(&originalLens));
    const auto enabled = made == MH_OK ? MH_EnableHook(target) : MH_UNKNOWN;
    if (made != MH_OK || enabled != MH_OK) {
        if (made == MH_OK) MH_RemoveHook(target);
        originalLens = nullptr;
        // No room near the game's code just now: as with the route, there may be a little later.
        if (made == MH_ERROR_MEMORY_ALLOC && ++lensTries < 5) {
            lensRetryAt = now + 10000;
            return;
        }
        // Translators: {create} and {enable} are numbers for whoever helps with it; those two words stay as they are.
        return lensUnavailable(TR_SAY("the lens step could not be hooked (create {create}, enable {enable})", {"create", int(made)}, {"enable", int(enabled)}));
    }
    lens.store(Lens::installed);
    LOG("Camera: the lens step is routed (game+%llx, the hide flag at +0x%x of what it fills).",
        static_cast<unsigned long long>(a->lensComposer), a->lensHideFlag);
    outsiders::watchHook("the free camera's lens step", target, reinterpret_cast<const void*>(&composeLens));
}

// What the lens detour goes by, from the two switches. Any thread.
void settleKeep() {
    std::lock_guard held(lensLock);
    const bool on = keepAsked.load() || keepKey.load();
    if (keepOn.load() != on) {
        if (on) {
            flagCleared.store(0);
            flagClear.store(0);
            flagFailed.store(0);
            LOG("Camera: close characters are kept drawn while the free camera has the view.");
        } else {
            LOG("Camera: close characters are left to the game again (while it was on, the game's hide flag was cleared %llu times and found "
                "clear already %llu).",
                static_cast<unsigned long long>(flagCleared.load()), static_cast<unsigned long long>(flagClear.load()));
        }
        keepOn.store(on);
    }
    lensBusy.store(on || lensAsked.load() || lensLogged.load());
}

#ifndef FAPS_RELEASE
// ---- The experiment's log and probes (dev builds only) --------------------------------------------------------------

// The description's fields for the log, by where the hide flag is.
constexpr std::uint32_t flagToDepthOfField = 0xbc - 0xa0;

// An address as the log gives it: game+RVA inside the game's image. Outside it - a call that came through another mod's
// hook on the composer - the address itself. No allocation: tellLens runs on the game's threads.
struct Where { char text[48]{}; };
Where where(const Addresses& a, std::uintptr_t address) {
    Where at;
    if (address >= a.base && address - a.base < a.size)
        std::snprintf(at.text, sizeof at.text, "game+%llx", static_cast<unsigned long long>(address - a.base));
    else
        std::snprintf(at.text, sizeof at.text, "%llx (outside the game)", static_cast<unsigned long long>(address));
    return at;
}

// Who has F.A.P.S's view, as far as this file can tell; which director it is, director.cpp knows.
const char* movedText() {
    switch (movedBy.load(std::memory_order_relaxed)) {
    case 1: return "flown by hand";
    case 2: return "aimed by a director: an MMD camera, a shot or a rig";
    case 3: return "riding a character's head: first person";
    default: return "not moved yet";
    }
}

// [Debug] LogLens: what each caller of the lens composer was given for each camera - told when first seen, once a
// second after that, and when it changes (a fifth of a second apart at most, so a flag that flickers cannot flood).
struct LensSeen {
    std::uintptr_t caller = 0, camera = 0, description = 0;
    bool current = false, ours = false, readable = false;
    unsigned char before = 0, after = 0, depthOfField = 0;
    float fieldOfView = 0.f, drawn = 0.f, nearClip = 0.f, farClip = 0.f;
};
struct LensRow {
    LensSeen last;
    ULONGLONG toldAt = 0, seenAt = 0;
    unsigned calls = 0, set = 0, cleared = 0, changes = 0;  // since it was last told
};
std::mutex lensLogLock;
std::array<LensRow, 16> lensRows;  // lensLogLock, as the two after it
std::size_t lensRowCount = 0;
bool lensRowsFull = false;

void tellLens(const Addresses& a, std::uintptr_t caller, const void* camera, const void* projection, const void* description, bool ours,
              bool readable, unsigned char before, bool wrote) {
    LensSeen now;
    now.caller = caller;
    now.camera = reinterpret_cast<std::uintptr_t>(camera);
    now.description = reinterpret_cast<std::uintptr_t>(description);
    now.current = mem::pointer(a.base + a.cameraCurrent) == now.camera;
    now.ours = ours;
    now.readable = readable;
    now.before = before;
    now.after = wrote ? static_cast<unsigned char>(0) : before;
    const auto flagAt = now.description + a.lensHideFlag;
    mem::read(flagAt - flagToFieldOfView, now.fieldOfView);
    if (Projection m{}; projection && mem::read(reinterpret_cast<std::uintptr_t>(projection), m)) now.drawn = drawnThrough(m);
    mem::read(flagAt - flagToDepthOfField, now.depthOfField);
    mem::read(flagAt - flagToNearClip, now.nearClip);
    mem::read(flagAt - flagToFarClip, now.farClip);
    char line[768]{};
    bool overflowed = false;
    {
        std::lock_guard held(lensLogLock);
        const auto tick = GetTickCount64();
        LensRow* row = nullptr;
        for (std::size_t i = 0; i < lensRowCount && !row; ++i)
            if (lensRows[i].last.caller == caller && lensRows[i].last.camera == now.camera) row = &lensRows[i];
        const bool first = !row;
        if (first) {
            // A new caller or camera takes a free row, or one not heard from for five seconds (a camera long gone).
            if (lensRowCount < lensRows.size()) row = &lensRows[lensRowCount++];
            else
                for (auto& old : lensRows)
                    if (!row && tick - old.seenAt > 5000) row = &old;
            if (row) *row = {};
        }
        if (!row) {
            overflowed = !lensRowsFull;
            lensRowsFull = true;
        } else {
            const auto& was = row->last;
            if (!first && (was.current != now.current || was.ours != now.ours || was.readable != now.readable || was.before != now.before ||
                           was.after != now.after || was.nearClip != now.nearClip || was.farClip != now.farClip))
                ++row->changes;
            ++row->calls;
            if (readable && before) ++row->set;
            if (wrote) ++row->cleared;
            row->last = now;
            row->seenAt = tick;
            const auto since = tick - row->toldAt;
            if (first || since >= 1000 || (row->changes && since >= 200)) {
                char who[96]{}, flag[32]{}, span[32]{}, changed[64]{};
                if (ours) std::snprintf(who, sizeof who, "has F.A.P.S's view (%s)", movedText());
                else if (now.current) std::snprintf(who, sizeof who, "is the game's current camera, with the game's own view");
                else std::snprintf(who, sizeof who, "is not the game's current camera");
                if (readable) std::snprintf(flag, sizeof flag, "%u -> %u", unsigned(now.before), unsigned(now.after));
                else std::snprintf(flag, sizeof flag, "unreadable");
                if (!first) std::snprintf(span, sizeof span, " in %.1f s", static_cast<double>(since) / 1000.);
                if (row->changes > 1) std::snprintf(changed, sizeof changed, "; it changed %u times since the last line", row->changes);
                // Where the description is: a caller's own (on its stack), or something that stays - then worth knowing
                // whether it is the camera's scene node, which F.A.P.S already carries along.
                const auto* stack = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
                const auto node = watchedScene.load();
                const char* place = now.description >= reinterpret_cast<std::uintptr_t>(stack->StackLimit) &&
                                            now.description < reinterpret_cast<std::uintptr_t>(stack->StackBase)
                                        ? " (on the caller's stack)"
                                    : !node                           ? ""
                                    : now.description == node         ? " (the camera's scene node)"
                                    : now.description + 0x28 == node  ? " (0x28 before the camera's scene node)"
                                    : now.description == node + 0x28  ? " (0x28 into the camera's scene node)"
                                                                      : "";
                std::snprintf(line, sizeof line,
                              "[lens] %s: %u call%s%s; camera %llx %s; description %llx%s; field of view %.2f, drawn through %.2f, near %.3f, far %.0f, depth of "
                              "field %u; hide flag %s (the game set it %u time%s, F.A.P.S cleared it %u)%s.",
                              where(a, caller).text, row->calls, row->calls == 1 ? "" : "s", span, static_cast<unsigned long long>(now.camera), who,
                              static_cast<unsigned long long>(now.description), place, now.fieldOfView, now.drawn, now.nearClip, now.farClip,
                              unsigned(now.depthOfField), flag, row->set, row->set == 1 ? "" : "s", row->cleared, changed);
                row->toldAt = tick;
                row->calls = row->set = row->cleared = row->changes = 0;
            }
        }
    }
    if (line[0]) DEV_LOG("%s", line);
    if (overflowed) DEV_LOG("[lens] more callers and cameras at once than the log keeps (%zu): the rest go untold.", lensRows.size());
}

const char* splitName(Split which) {
    switch (which) {
    case Split::pose: return "pose (position and eye)";
    case Split::position: return "pose's position";
    case Split::eye: return "pose's eye";
    case Split::scene: return "scene node";
    default: return "nothing";
    }
}

// [Debug] LogLens, render thread: a line when the view changes hands, and once a second while F.A.P.S has it where that
// view is - to work out afterwards how close it was to whom - and what a split view handed the game.
void tellView() {
    static ULONGLONG toldAt = 0;
    static int was = -1;
    if (!lensLogged.load(std::memory_order_relaxed)) return;
    const auto now = GetTickCount64();
    Basis shown, game;
    Vector position{}, eye{}, node{};
    void* filmed = nullptr;
    bool ours = false;
    {
        Locked held;
        ours = state.active && state.captured && state.showing && scene.ready;
        filmed = state.object;
        shown = state.shown;
        game = state.game;
        position = state.handedPosition;
        eye = state.handedEye;
        node = state.handedNode;
    }
    if (int(ours) == was && (!ours || now - toldAt < 1000)) return;
    toldAt = now;
    was = ours;
    const auto status = keepCloseStatus();
    if (!ours) {
        DEV_LOG("[lens] view: the game's own. Close characters: %s.", status.c_str());
        return;
    }
    const Vector apart{shown.position[0] - game.position[0], shown.position[1] - game.position[1], shown.position[2] - game.position[2]};
    DEV_LOG("[lens] view: F.A.P.S's, %s, through the game's camera %llx; eye (%.2f, %.2f, %.2f) looking (%.2f, %.2f, %.2f), %.2f m from the "
            "game's own. Close characters: %s.",
            movedText(), static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(filmed)), shown.position[0], shown.position[1],
            shown.position[2], shown.forward[0], shown.forward[1], shown.forward[2], std::sqrt(dot(apart, apart)), status.c_str());
    const auto which = static_cast<Split>(splitWhich.load());
    if (which != Split::none)
        DEV_LOG("[split] %d cm back for the %s: the pose step was handed position (%.2f, %.2f, %.2f) and eye (%.2f, %.2f, %.2f), the scene node "
                "(%.2f, %.2f, %.2f).",
                splitCm.load(), splitName(which), position[0], position[1], position[2], eye[0], eye[1], eye[2], node[0], node[1], node[2]);
}

// ---- [Debug] LogCharacterHide: the same feature's per-character side, read only -------------------------------------
// The game's character table has a field its own reader names "_useHideCameraOverlap", loaded as one byte at +0x30 of
// the record it fills, among one-byte fields from +0x1B to +0x32 (game+0x180049d on build 6b2386b5). Whether that
// record is the one reached here - a table row's record, as world.cpp's readIdentity reaches it - is assumed, not known.
// So this tells the bytes round it, once for each kind of character near the player, to be looked at: if they read as
// switches, 0 and 1, it very likely is. Nothing is ever written there.
std::atomic<bool> charactersLogged{false};
std::atomic<std::uintptr_t> tableGlobal{0};
std::atomic<bool> tableSearching{false}, tableLost{false};

// The character table's global where the build's code does not give it (6b196c20 and later): found in the game's data
// by what the table holds, as world.cpp's findTableGlobal finds it and keeps to itself - rows of 0x30 bytes at +0x18 and
// their count at +0x20, the first row Kliff's, its record holding its key and index 0. Every read is guarded.
std::uintptr_t findCharacterTable(const Addresses& a) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!mem::read(a.base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0xf00 ||
        !mem::read(a.base + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.NumberOfSections > 96)
        return 0;
    const auto sections = a.base + dos.e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (unsigned s = 0; s < nt.FileHeader.NumberOfSections; ++s) {
        IMAGE_SECTION_HEADER section{};
        if (!mem::read(sections + s * sizeof section, section)) return 0;
        if (!(section.Characteristics & IMAGE_SCN_MEM_WRITE) || (section.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const auto start = a.base + section.VirtualAddress;
        for (std::uintptr_t at = start; at + 8 <= start + section.Misc.VirtualSize; at += 8) {
            const auto table = mem::pointer(at);
            if (table < 0x10000 || table >= 0x800000000000ull || (table & 7) || (table >= a.base && table < a.base + a.size)) continue;
            std::uint32_t count = 0, length = 0, key = 0, recordKey = 0, recordIndex = 1;
            if (!mem::read(table + 0x20, count) || count < 500 || count > 200000) continue;
            const auto rows = mem::pointer(table + 0x18);
            const auto label = rows ? mem::pointer(rows + 8) : 0;
            const auto chars = label ? mem::pointer(label) : 0;
            char name[6]{};
            if (!chars || !mem::read(label + 8, length) || length != 5 || !mem::copy(name, chars, 5) || std::strcmp(name, "Kliff") != 0) continue;
            const auto record = mem::pointer(rows + 0x20);
            if (record && mem::read(rows, key) && mem::read(record, recordKey) && mem::read(record + 4, recordIndex) && key && recordKey == key &&
                recordIndex == 0)
                return at;
        }
    }
    return 0;
}

// The character table, or 0 while it is being looked for (on a thread of its own, as world.cpp looks: every two
// seconds, here for half a minute, since by the time anyone asks the game has long loaded its tables).
std::uintptr_t characterTable(const Addresses& a) {
    if (a.characterTable) return mem::pointer(a.base + a.characterTable);
    if (const auto global = tableGlobal.load(std::memory_order_acquire)) return mem::pointer(global);
    bool idle = false;
    if (!a.size || tableLost.load() || !tableSearching.compare_exchange_strong(idle, true)) return 0;
    try {
        std::thread([&a] {
            for (int tries = 0; tries < 15; ++tries) {
                if (const auto global = findCharacterTable(a)) {
                    tableGlobal.store(global, std::memory_order_release);
                    DEV_LOG("[hide] the character table's global is game+%llx.", static_cast<unsigned long long>(global - a.base));
                    return;
                }
                Sleep(2000);
            }
            tableLost.store(true);
            DEV_LOG("[hide] the character table was not found in the game's data: there is nothing to tell.");
        }).detach();
    } catch (...) {
        tableLost.store(true);
    }
    return 0;
}

// The record of the character an actor is, reached as world.cpp's readIdentity reaches it: the table's row for the
// index the actor's character component carries, checked against the key the game gave for the actor. 0 when anything
// on the way is not as expected.
std::uintptr_t characterRecord(const Addresses& a, std::uintptr_t actor, std::uint32_t key) {
    const auto components = mem::pointer(actor + 0x68);
    const auto character = components ? mem::pointer(components + 0x20) : 0;
    std::uint16_t index = 0xffff;
    if (!character || !mem::read(character + 0x30, index) || index == 0xffff) return 0;
    const auto table = characterTable(a);
    std::uint32_t count = 0, rowKey = 0, recordKey = 0, recordIndex = 0;
    if (!table || !mem::read(table + 0x20, count) || index >= count) return 0;
    const auto rows = mem::pointer(table + 0x18);
    const auto row = rows ? rows + std::uintptr_t(index) * 0x30 : 0;
    const auto record = row ? mem::pointer(row + 0x20) : 0;
    if (!record || !mem::read(record, recordKey) || recordKey != key || !mem::read(row, rowKey) || rowKey != key ||
        !mem::read(record + 4, recordIndex) || recordIndex != index)
        return 0;
    return record;
}

// Render thread, every two seconds while asked: each kind of character near the player, once (64 kinds at most).
void tellCharacters() {
    static ULONGLONG lookAt = 0;
    static std::vector<std::uint32_t> told;
    constexpr std::size_t most = 64;
    if (!charactersLogged.load(std::memory_order_relaxed) || told.size() >= most) return;
    const auto now = GetTickCount64();
    const auto* a = addresses();
    if (now < lookAt || !a) return;
    lookAt = now + 2000;
    for (const auto& who : nearbyCharacters(30.f)) {
        if (!who.key || std::find(told.begin(), told.end(), who.key) != told.end()) continue;
        const auto record = characterRecord(*a, who.actor, who.key);
        unsigned char bytes[0x20]{};  // record + 0x18 to + 0x37
        if (!record || !mem::copy(bytes, record + 0x18, sizeof bytes)) continue;  // the table may not be found yet: asked again
        told.push_back(who.key);
        char hex[sizeof bytes * 3 + 1]{};
        for (std::size_t i = 0; i < sizeof bytes; ++i) std::snprintf(hex + i * 3, 4, "%02X ", bytes[i]);
        hex[sizeof bytes * 3 - 1] = 0;
        DEV_LOG("[hide] %s (%s, key %u): record %llx, +0x18 to +0x37: %s; +0x30, \"_useHideCameraOverlap\" if this is the record the game's "
                "reader fills: %u.",
                who.name.c_str(), who.id.c_str(), who.key, static_cast<unsigned long long>(record), hex, unsigned(bytes[0x18]));
        if (told.size() == most) {
            DEV_LOG("[hide] %zu kinds of character told: no more this session.", most);
            break;
        }
    }
}

// The experiment's keys in FAPS.ini [Debug] (or FAPS\Settings.ini), read again at most once a second, render thread:
//   KeepCloseCharacters=1  the switch itself, until Settings has it; 2: for every camera the lens composer fills while
//                          F.A.P.S has the view, not only the one it films through (see lensDone)
//   LogLens=1              [lens] lines: what the lens composer is given and what became of its hide flag
//   SplitViewCm=N          1 to 300: part of the view stands N cm back (see Split, above)
//   SplitViewWhich=        pose (as without it), position, eye or scene: which part
//   LogCharacterHide=1     [hide] lines: the character records' bytes, once per kind of character near the player
void readKeys() {
    static ULONGLONG readAt = 0;
    static std::string told = "KeepCloseCharacters=0, LogLens=0, SplitViewCm=0, LogCharacterHide=0";
    const auto now = GetTickCount64();
    if (readAt && now - readAt <= 1000) return;
    readAt = now;
    const int keep = std::clamp(config::number(L"Debug", L"KeepCloseCharacters", 0), 0, 2);
    const bool logged = config::number(L"Debug", L"LogLens", 0) != 0;
    const bool characters = config::number(L"Debug", L"LogCharacterHide", 0) != 0;
    const int cm = std::clamp(config::number(L"Debug", L"SplitViewCm", 0), 0, 300);
    const auto side = config::text(L"Debug", L"SplitViewWhich", L"pose");
    const auto says = [&](const wchar_t* word) { return _wcsicmp(side.c_str(), word) == 0; };
    // A side that is none of the four is no split at all, rather than a guess at which was meant.
    const Split which = cm == 0         ? Split::none
                        : says(L"pose")     ? Split::pose
                        : says(L"position") ? Split::position
                        : says(L"eye")      ? Split::eye
                        : says(L"scene")    ? Split::scene
                                            : Split::none;
    char text[240]{};
    if (cm == 0)
        std::snprintf(text, sizeof text, "KeepCloseCharacters=%d, LogLens=%d, SplitViewCm=0, LogCharacterHide=%d", keep, logged, characters);
    else if (which == Split::none)
        std::snprintf(text, sizeof text,
                      "KeepCloseCharacters=%d, LogLens=%d, SplitViewCm=%d with a SplitViewWhich that is none of pose, position, eye, scene (so no "
                      "split), LogCharacterHide=%d",
                      keep, logged, cm, characters);
    else
        std::snprintf(text, sizeof text, "KeepCloseCharacters=%d, LogLens=%d, SplitViewCm=%d for the %s, LogCharacterHide=%d", keep, logged, cm,
                      splitName(which), characters);
    if (told != text) {
        told = text;
        DEV_LOG("[lens] FAPS.ini [Debug]: %s.", text);
    }
    keepKey.store(keep != 0);
    keepEvery.store(keep == 2);
    const bool wasLogged = lensLogged.exchange(logged);
    splitWhich.store(static_cast<int>(which));
    splitCm.store(which == Split::none ? 0 : cm);
    charactersLogged.store(characters);
    settleKeep();
    const auto* a = addresses();
    if (logged && !wasLogged && a) {
        std::string sites;
        for (std::uint32_t i = 0; i < a->lensSiteCount; ++i) sites += std::string(i ? ", " : "") + where(*a, a->base + a->lensSites[i]).text;
        DEV_LOG("[lens] logging the lens composer: %s, its hide flag at +0x%x of the description it fills, %u direct call%s in the game's file%s%s.",
                a->lensComposer ? where(*a, a->base + a->lensComposer).text : "not found on this game version", a->lensHideFlag, a->lensSiteCount,
                a->lensSiteCount == 1 ? "" : "s", sites.empty() ? "" : ": ", sites.c_str());
    }
}
#endif

// Every frame, render thread (from prepare()).
void lensTick() {
#ifndef FAPS_RELEASE
    readKeys();
#endif
    placeLens();
#ifndef FAPS_RELEASE
    tellView();
    tellCharacters();
#endif
}

bool install() {
    const auto* a = addresses();
    if (!a || !a->cameraPose || !a->cameraScene || !a->cameraCurrent || !a->worldRoot) {
        unavailable = TR_MARK("this game version's camera was not found");
        route.store(Route::unavailable);
        return false;
    }
    auto* pose = reinterpret_cast<void*>(a->base + a->cameraPose);
    auto* sceneTarget = reinterpret_cast<void*>(a->base + a->cameraScene);
    // The room kept for the hooks goes back just before MinHook looks for some.
    if (keptRoom) {
        VirtualFree(keptRoom, 0, MEM_RELEASE);
        keptRoom = nullptr;
    }
    const auto poseHook = MH_CreateHook(pose, reinterpret_cast<void*>(&updatePose), reinterpret_cast<void**>(&originalPose));
    const auto sceneHook = MH_CreateHook(sceneTarget, reinterpret_cast<void*>(&updateScene), reinterpret_cast<void**>(&originalScene));
    const bool queued = poseHook == MH_OK && sceneHook == MH_OK && MH_QueueEnableHook(pose) == MH_OK && MH_QueueEnableHook(sceneTarget) == MH_OK;
    const auto applied = queued ? MH_ApplyQueued() : MH_UNKNOWN;
    if (!queued || applied != MH_OK) {
        if (poseHook == MH_OK) MH_RemoveHook(pose);
        if (sceneHook == MH_OK) MH_RemoveHook(sceneTarget);
        // No room near the game's code: the game may give some back later, so the next scene, or this one in a little
        // while, tries again. Anything else will not change.
        if (poseHook == MH_ERROR_MEMORY_ALLOC || sceneHook == MH_ERROR_MEMORY_ALLOC) {
            if (!toldNoRoom)
                LOG_ERR("Camera: no room near the game's code for the route's hooks (pose %d, scene %d); trying again every 10 s while "
                        "a scene wants the free camera.",
                        int(poseHook), int(sceneHook));
            toldNoRoom = true;
            retryAt = GetTickCount64() + 10000;
            return false;
        }
        LOG_ERR("Camera: the route could not be installed (pose %d, scene %d, apply %d).", int(poseHook), int(sceneHook), int(applied));
        unavailable = TR_MARK("the camera could not be hooked");
        route.store(Route::unavailable);
        return false;
    }
    route.store(Route::installed);
    LOG("Camera: the route is installed.");
    outsiders::watchHook("the free camera's pose step", pose, reinterpret_cast<const void*>(&updatePose));
    outsiders::watchHook("the free camera's scene step", sceneTarget, reinterpret_cast<const void*>(&updateScene));
    // The lens step goes in with the route when it is already wanted; asked for later, from prepare(). The route does
    // not wait on it or fail with it.
    placeLens();
    return true;
}

}

void prepare() {
    lensTick();
    if (roomLooked || route.load() != Route::untried) return;
    const auto* a = addresses();
    if (!a || !a->cameraPose || !a->cameraScene) return;
    roomLooked = true;
    const auto pose = a->base + a->cameraPose, sceneTarget = a->base + a->cameraScene;
    const auto at = freeRoomNear((std::min)(pose, sceneTarget), (std::max)(pose, sceneTarget));
    keptRoom = at ? VirtualAlloc(reinterpret_cast<void*>(at), keptSize, MEM_RESERVE, PAGE_NOACCESS) : nullptr;
    if (keptRoom)
        LOG("Camera: room for the route's hooks is kept at %p, %+lld MB from the camera's code.", keptRoom,
            (static_cast<long long>(reinterpret_cast<std::uintptr_t>(keptRoom)) - static_cast<long long>(pose)) / (1 << 20));
    else
        LOG_ERR("Camera: found no room near the camera's code to keep for its hooks; the route will look again at the first scene.");
}

bool start() {
    if (route.load() == Route::unavailable) return false;
    if (route.load() == Route::untried && (GetTickCount64() < retryAt || !install())) return false;
    Locked held;
    if (!state.active) {
        state = {};
        scene = {};
        watchedScene.store(0);
        viewCamera.store(nullptr);
        movedBy.store(0);
        lensRefused.store(false);
        lensRefusals.store(0);
        state.active = true;
    }
    return true;
}

void stop() {
    Locked held;
    if (state.active) LOG("Camera: the game has its camera back.");
    state = {};
    scene = {};
    watchedScene.store(0);
    // From here the lens step leaves every camera's description as the game filled it.
    viewCamera.store(nullptr);
    movedBy.store(0);
}

bool active() {
    Locked held;
    return state.active && state.showing;
}

std::string status() {
    switch (route.load()) {
    // Translators: how the free camera stands, after "Camera:". Ready: it can be used.
    case Route::installed: return active() ? TR_MARK("in use") : TR_MARK("ready");
    case Route::unavailable: return TR_SAY("unavailable: {why}", lang::inner("why", unavailable));
    // Translators: how the free camera stands, after "Camera:".
    default: return toldNoRoom ? TR_MARK("no room yet to hook the game's camera; trying again") : TR_MARK("starts with the first scene");
    }
}

std::string unavailableWhy() { return route.load() == Route::unavailable ? unavailable : std::string(); }

void fly(const Controls& c, float seconds) {
    Locked held;
    if (!state.active || !state.showing || !(seconds > 0.f)) return;
    movedBy.store(1, std::memory_order_relaxed);
    // A long frame (a hitch, a load) moves as a short one does, never in one leap, and never drops what was asked.
    seconds = (std::min)(seconds, .1f);
    auto view = state.shown;
    const float hand = handedness(state.game);
    // Look: turn about the world's up, then tilt, never past straight up or down.
    const Vector up{0.f, 1.f, 0.f};
    auto flatRight = unit({view.right[0], 0.f, view.right[2]});
    if (dot(flatRight, flatRight) < .5f) flatRight = unit(cross(up, view.forward));
    auto forward = view.forward;
    if (c.turnRight != 0.f) {
        const float cs = std::cos(c.turnRight), sn = std::sin(c.turnRight);
        // Turning right brings the forward toward the right; the right turns on with it.
        for (int i = 0; i < 3; ++i) forward[i] = view.forward[i] * cs + flatRight[i] * sn;
        forward = unit(forward);
    }
    if (c.turnUp != 0.f) {
        const float pitch = std::asin(std::clamp(forward[1], -1.f, 1.f));
        const float next = std::clamp(pitch + c.turnUp, -1.45f, 1.45f);
        const auto flat = unit({forward[0], 0.f, forward[2]});
        if (dot(flat, flat) > .5f) forward = unit({flat[0] * std::cos(next), std::sin(next), flat[2] * std::cos(next)});
    }
    Basis next;
    next.forward = forward;
    next.right = unit(cross(up, forward));
    for (auto& axis : next.right) axis *= hand;
    next.up = unit(cross(forward, next.right));
    for (auto& axis : next.up) axis *= hand;
    // Move: along where it looks, sideways, and straight up or down. The speed eases in and out, so starting and
    // stopping are smooth at any frame rate.
    const float top = flyingSpeed(c);
    const float ease = 1.f - std::exp(-seconds * 12.f);
    next.position = view.position;
    for (int i = 0; i < 3; ++i) {
        const float wanted = ((next.forward[i] * c.forward + next.right[i] * c.right) + up[i] * c.up) * top;
        state.velocity[i] += (wanted - state.velocity[i]) * ease;
        if (std::abs(state.velocity[i]) < 1e-4f && wanted == 0.f) state.velocity[i] = 0.f;
        next.position[i] += state.velocity[i] * seconds;
    }
    // Never so far from where it began that the game stops drawing the world around it.
    next.position = withinReach(view.position, next.position, state.home.position);
    if (valid(next)) state.shown = next;
}

namespace {
// A lens as asked for: the game's own (0) for anything that can be none.
float lensFrom(float degrees) { return std::isfinite(degrees) && degrees > 0.f ? std::clamp(degrees, 1.f, 150.f) : 0.f; }

// A directed view put: `by` says who for the log (movedBy), `bounded` whether the eye is held within reach.
void put(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up, int by, bool bounded, const float* degrees) {
    Locked held;
    if (!state.active || !state.showing) return;
    movedBy.store(by, std::memory_order_relaxed);
    const float hand = handedness(state.game);
    Basis next;
    next.forward = unit(forward);
    next.right = unit(cross(up, next.forward));
    for (auto& axis : next.right) axis *= hand;
    next.up = unit(cross(next.forward, next.right));
    for (auto& axis : next.up) axis *= hand;
    // As far as flying may go, so the game keeps drawing the world around the view - but for a view on a character's
    // own head, which is wherever the game draws them.
    next.position = bounded ? withinReach(state.home.position, eye, state.home.position) : eye;
    // Flying from here starts at rest.
    state.velocity = {};
    if (!valid(next)) return;
    state.shown = next;
    if (degrees) state.lens = lensFrom(*degrees);
}
}

void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up, float degrees) {
    put(eye, forward, up, 2, true, &degrees);
}

void ride(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up) { put(eye, forward, up, 3, false, nullptr); }

bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up) {
    Locked held;
    if (!state.active || !state.showing) return false;
    eye = state.shown.position;
    forward = state.shown.forward;
    up = state.shown.up;
    return true;
}

bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up, std::array<float, 3>& right) {
    Locked held;
    if (!state.active || !state.showing) return false;
    eye = state.shown.position;
    forward = state.shown.forward;
    up = state.shown.up;
    right = state.shown.right;
    return true;
}

void keepCloseCharacters(bool on) {
    if (keepAsked.exchange(on) != on) settleKeep();
}

void letLens(bool on) {
    if (lensAsked.exchange(on) != on) settleKeep();
}

bool lensSettable() {
    return lensAsked.load() && lens.load() == Lens::installed && gamesLens.load() > 0.f && !lensRefused.load();
}

void setLens(float degrees) {
    Locked held;
    state.lens = state.active ? lensFrom(degrees) : 0.f;
}

float gameLens() { return gamesLens.load(); }

float filmedLens() {
    Locked held;
    return state.active && state.showing && state.lens > 0.f && lensAsked.load() && !lensRefused.load() ? state.lens : gamesLens.load();
}

std::string lensWhyNot() {
    const auto* a = addresses();
    if (a && (!a->lensComposer || !a->lensHideFlag)) return TR_MARK("this game version's lens code was not found");
    if (lens.load() == Lens::unavailable) {
        std::lock_guard held(lensLock);
        return lensWhy;
    }
    return lensRefused.load() ? TR_MARK("the game's lens is not where it was") : std::string();
}

// Brief, for the player: whether it works. In full, with the counts and why not, for the Developer block and the log.
std::string keepCloseStatus(bool brief) {
    const auto* a = addresses();
    if (brief) {
        // Translators: here and below, whether characters stay drawn when the camera is close, after "Close characters:".
        if (a && (!a->lensComposer || !a->lensHideFlag)) return TR_MARK("not with this version of the game");
        if (lens.load() == Lens::unavailable) {
            std::lock_guard held(lensLock);  // another mod has changed that code, say: which it is helps the player
            return TR_SAY("unavailable: {why}", lang::inner("why", lensWhy));
        }
        if (!keepOn.load()) return TR_MARK("off");
        if (route.load() == Route::unavailable) return TR_MARK("no, as the free camera is unavailable");
        if (lens.load() != Lens::installed) return TR_MARK("on, from the first scene you film");
        if (flagCleared.load()) return TR_MARK("on and working");
        if (flagClear.load()) return TR_MARK("on; the game has hidden nobody so far");
        return flagFailed.load() ? TR_MARK("on, but the game did not take it") : TR_MARK("on, waiting for the free camera");
    }
    if (a && (!a->lensComposer || !a->lensHideFlag)) return TR_SAY("unavailable: {why}", lang::inner("why", TR_MARK("this game version's lens code was not found")));
    if (lens.load() == Lens::unavailable) {
        std::lock_guard held(lensLock);
        return TR_SAY("unavailable: {why}", lang::inner("why", lensWhy));
    }
    // Translators: after "Close characters:". Keeping them drawn is switched off.
    if (!keepOn.load()) return TR_MARK("off");
    // Without the camera route F.A.P.S never has the view, and the lens step is never placed: that scene never comes.
    // Translators: after "Close characters:". Keeping them drawn is.
    if (route.load() == Route::unavailable) return TR_SAY("unavailable: the free camera is unavailable ({why})", lang::inner("why", unavailable));
    // Translators: after "Close characters:". Keeping them drawn is switched on.
    if (lens.load() != Lens::installed) return TR_MARK("on: starts with the first scene filmed with the free camera");
    const auto cleared = static_cast<unsigned long long>(flagCleared.load()), clear = static_cast<unsigned long long>(flagClear.load()),
               failed = static_cast<unsigned long long>(flagFailed.load());
    // The counts climb with every frame, but are said anew once a second: each is a message lang::shown() has to remember,
    // and it remembers only so many.
    static std::mutex saying;
    static std::string said;
    static std::uint64_t saidAt = 0;
    static int saidOf = -1;
    const auto now = GetTickCount64();
    const int which = cleared ? (clear ? 0 : 1) : clear ? 2 : failed ? 3 : 4;
    std::lock_guard held(saying);
    if (which == saidOf && now - saidAt < 1000) return said;
    saidOf = which;
    saidAt = now;
    switch (which) {
    case 0: {
        // Translators: {clear} in "... cleared it 3 times ({clear})", about the game's flag for hiding a character.
        const auto already = TRN_SAY(clear, "it was already clear {n} time", "it was already clear {n} times", {"n", clear});
        // Translators: after "Close characters:". The flag is the game's mark for hiding a character near the camera.
        said = TRN_SAY(cleared, "on and working: the game set its hide flag and F.A.P.S cleared it {n} time ({clear})",
                       "on and working: the game set its hide flag and F.A.P.S cleared it {n} times ({clear})", {"n", cleared}, lang::inner("clear", already));
        break;
    }
    case 1:
        // Translators: after "Close characters:". The flag is the game's mark for hiding a character near the camera.
        said = TRN_SAY(cleared, "on and working: the game set its hide flag and F.A.P.S cleared it {n} time",
                       "on and working: the game set its hide flag and F.A.P.S cleared it {n} times", {"n", cleared});
        break;
    case 2:
        // Translators: after "Close characters:". The flag is the game's mark for hiding a character near the camera.
        said = TRN_SAY(clear, "on, but the game's hide flag was already clear ({n} time): there was nothing for F.A.P.S to clear",
                       "on, but the game's hide flag was already clear ({n} times): there was nothing for F.A.P.S to clear", {"n", clear});
        break;
    case 3:
        // Translators: after "Close characters:". The flag is the game's mark for hiding a character near the camera.
        said = TRN_SAY(failed, "on, but the game's hide flag could not be reached ({n} time)", "on, but the game's hide flag could not be reached ({n} times)",
                       {"n", failed});
        break;
    default:
        // Translators: after "Close characters:". Keeping them drawn is switched on.
        said = TR_MARK("on: waiting for the free camera to have the view");
    }
    return said;
}

bool keepingClose() { return keepOn.load() && lens.load() == Lens::installed && flagCleared.load() > 0; }

}
