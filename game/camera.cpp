#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include <DirectXMath.h>

#include "camera.h"

#include "addresses.h"
#include "outsiders.h"
#include "config.h"
#include "mem.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace faps::camera {
namespace {

using PoseUpdate = void*(__fastcall*)(void*, const float*, const float*, const float*, const float*, const float*, void*);
using SceneUpdate = void (*)(void*, const float*, unsigned char, unsigned char);
using Vector = std::array<float, 3>;
using Rotation = std::array<float, 16>;
using Transform = std::array<float, 12>;

constexpr std::uint32_t managerScene = 0x40;  // the camera manager's scene node

enum class Route { untried, installed, unavailable };
std::atomic<Route> route{Route::untried};
std::string unavailable;
PoseUpdate originalPose = nullptr;
SceneUpdate originalScene = nullptr;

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
};

SRWLOCK lock = SRWLOCK_INIT;
State state;
Scene scene;
std::atomic<std::uintptr_t> watchedScene{0};
std::atomic<std::uintptr_t> learnedType{0};

struct Locked {
    Locked() { AcquireSRWLockExclusive(&lock); }
    ~Locked() { ReleaseSRWLockExclusive(&lock); }
};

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
                for (unsigned axis = 0; axis < 3; ++axis)
                    position[axis] += scene.relativePosition[0] * view.right[axis] + scene.relativePosition[1] * view.up[axis] +
                                      scene.relativePosition[2] * view.forward[axis];
                const short tile[]{static_cast<short>(position[0] / 1000.f), static_cast<short>(position[2] / 1000.f)};
                adjusted[7] = position[0] - tile[0] * 1000.f;
                adjusted[8] = position[1];
                adjusted[9] = position[2] - tile[1] * 1000.f;
                std::memcpy(&adjusted[10], tile, sizeof tile);
                scene.applied = view;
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
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    nextTile[axis] = nextPosition[axis] - (enginePosition[axis] - engineTile[axis]);
                    nextEye[axis] = engineEye[axis] + (nextPosition[axis] - enginePosition[axis]);
                }
                replace = true;
            }
        }
    }
    return originalPose(object, replace ? nextRotation.data() : rotation, replace ? nextPosition.data() : position, a,
                        replace ? nextTile.data() : tilePosition, replace ? nextEye.data() : eye, tail);
}

bool install() {
    const auto* a = addresses();
    if (!a || !a->cameraPose || !a->cameraScene || !a->cameraCurrent || !a->worldRoot) {
        unavailable = "this game version's camera was not found";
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
        unavailable = "the camera could not be hooked";
        route.store(Route::unavailable);
        return false;
    }
    route.store(Route::installed);
    LOG("Camera: the route is installed.");
    outsiders::watchHook("the free camera's pose step", pose, reinterpret_cast<const void*>(&updatePose));
    outsiders::watchHook("the free camera's scene step", sceneTarget, reinterpret_cast<const void*>(&updateScene));
    return true;
}

}

void prepare() {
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
}

bool active() {
    Locked held;
    return state.active && state.showing;
}

std::string status() {
    switch (route.load()) {
    case Route::installed: return active() ? "Free camera" : "Ready";
    case Route::unavailable: return "Unavailable: " + unavailable;
    default: return toldNoRoom ? "No room yet to hook the game's camera; trying again" : "Starts with the first scene";
    }
}

void fly(const Controls& c, float seconds) {
    Locked held;
    if (!state.active || !state.showing || !(seconds > 0.f)) return;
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
    const float top = c.fast ? 6.f : c.slow ? .5f : 2.f;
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

void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up) {
    Locked held;
    if (!state.active || !state.showing) return;
    const float hand = handedness(state.game);
    Basis next;
    next.forward = unit(forward);
    next.right = unit(cross(up, next.forward));
    for (auto& axis : next.right) axis *= hand;
    next.up = unit(cross(next.forward, next.right));
    for (auto& axis : next.up) axis *= hand;
    // As far as flying may go, so the game keeps drawing the world around the view.
    next.position = withinReach(state.home.position, eye, state.home.position);
    // Flying from here starts at rest.
    state.velocity = {};
    if (valid(next)) state.shown = next;
}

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

}
