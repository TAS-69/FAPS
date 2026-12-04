#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include <DirectXMath.h>

#include "camera.h"

#include "addresses.h"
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
};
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

bool isManager(std::uintptr_t object) {
    const auto* a = addresses();
    return a && object >= 0x10000 && object < 0x800000000000ull && mem::pointer(object) == a->base + a->cameraManager;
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
    if (!a || !a->cameraPose || !a->cameraScene || !a->cameraCurrent || !a->worldRoot || !a->cameraManager) {
        unavailable = "this game version's camera was not found";
        route.store(Route::unavailable);
        return false;
    }
    auto* pose = reinterpret_cast<void*>(a->base + a->cameraPose);
    auto* sceneTarget = reinterpret_cast<void*>(a->base + a->cameraScene);
    const auto poseHook = MH_CreateHook(pose, reinterpret_cast<void*>(&updatePose), reinterpret_cast<void**>(&originalPose));
    const auto sceneHook = MH_CreateHook(sceneTarget, reinterpret_cast<void*>(&updateScene), reinterpret_cast<void**>(&originalScene));
    const bool queued = poseHook == MH_OK && sceneHook == MH_OK && MH_QueueEnableHook(pose) == MH_OK && MH_QueueEnableHook(sceneTarget) == MH_OK;
    const auto applied = queued ? MH_ApplyQueued() : MH_UNKNOWN;
    if (!queued || applied != MH_OK) {
        if (poseHook == MH_OK) MH_RemoveHook(pose);
        if (sceneHook == MH_OK) MH_RemoveHook(sceneTarget);
        LOG_ERR("Camera: the route could not be installed (pose %d, scene %d, apply %d).", int(poseHook), int(sceneHook), int(applied));
        unavailable = "the camera could not be hooked";
        route.store(Route::unavailable);
        return false;
    }
    route.store(Route::installed);
    LOG("Camera: the route is installed.");
    return true;
}

}

bool start() {
    if (route.load() == Route::unavailable) return false;
    if (route.load() == Route::untried && !install()) return false;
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
    default: return "Starts with the first scene";
    }
}

void fly(const Controls& c, float seconds) {
    Locked held;
    if (!state.active || !state.showing || !(seconds > 0.f) || seconds > .25f) return;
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
    // Move: along where it looks, sideways, and straight up or down.
    const float speed = (c.fast ? 6.f : c.slow ? .5f : 2.f) * seconds;
    next.position = view.position;
    for (int i = 0; i < 3; ++i)
        next.position[i] += (next.forward[i] * c.forward + next.right[i] * c.right) * speed + up[i] * c.up * speed;
    // Never so far from where it began that the game stops drawing the world around it.
    Vector away{next.position[0] - state.home.position[0], next.position[1] - state.home.position[1], next.position[2] - state.home.position[2]};
    const float distance = std::sqrt(dot(away, away));
    constexpr float reach = 30.f;
    if (distance > reach)
        for (int i = 0; i < 3; ++i) next.position[i] = state.home.position[i] + away[i] / distance * reach;
    if (valid(next)) state.shown = next;
}

}
