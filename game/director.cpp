#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <DirectXMath.h>

#include "director.h"
#include "config.h"

#include "../sdk/include/faps.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace faps::director {
namespace {
using namespace DirectX;
using V3 = std::array<float, 3>;

XMVECTOR load(const V3& v) { return XMVectorSet(v[0], v[1], v[2], 0.f); }
V3 store(FXMVECTOR v) { return {XMVectorGetX(v), XMVectorGetY(v), XMVectorGetZ(v)}; }
float smooth(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

struct State {
    double clock = 0.;           // seconds of scene with the free camera, render thread
    unsigned scene = 0;
    // Asked for from any thread.
    bool cutAsked = false, releaseAsked = false;
    std::string cutWanted;
    float cutSeconds = 0.f, releaseGlide = 0.f;
    bool rigOn = false;
    Rig rigNow;
    // Taken up on the render thread.
    int cutShot = -1;
    double cutUntil = 0.;
    double userUntil = -1.;      // the user has the camera until then
    float nextGlide = 0.f;       // the next director's view glides in over at least this
    // The view directed, followed with its lag: where it stands, what it looks at, which way is up.
    bool have = false;
    V3 eye{}, target{}, up{0.f, 1.f, 0.f};
    Who last = Who::game;        // the director last frame (user while the user had it)
    int lastShot = -1, lastMmdShot = -1;
    // A glide under way, from the view shown when it began.
    bool gliding = false;
    double glideStart = 0.;
    float glideLength = 0.f;
    V3 glideEye{}, glideForward{}, glideUp{};
    Info info;
};

std::mutex lock;
State state;

void tell(std::uint32_t event, std::uint32_t detail) { stage::note(event, detail); }

}

// Dev builds: [Debug] CameraCutGlideMs (0, cuts as cuts) glides an MMD camera's own cuts over that long, so the view
// never jumps metres in one frame - for telling whether the game's own reaction to jumps of the view bears on the
// crashes seen with the camera directed. Read again at most once a second.
float cutGlide() {
#ifndef FAPS_RELEASE
    static unsigned long long readAt = 0;
    static float glide = 0.f;
    const auto now = GetTickCount64();
    if (!readAt || now - readAt > 1000) {
        readAt = now;
        glide = std::clamp(config::number(L"Debug", L"CameraCutGlideMs", 0), 0, 3000) / 1000.f;
    }
    return glide;
#else
    return 0.f;
#endif
}

void update(float seconds, const camera::Controls& controls, bool touched, const Options& options) {
    seconds = std::clamp(std::isfinite(seconds) ? seconds : 0.f, 0.f, .1f);
    std::lock_guard guard(lock);
    auto& s = state;
    if (options.scene != s.scene) {
        // A new scene: the last one's cuts, rigs and views are over.
        const auto asked = s.cutAsked ? s.cutWanted : std::string();
        const float askedSeconds = s.cutSeconds;
        const bool rigOn = s.rigOn;
        const auto rigNow = s.rigNow;
        s = {};
        s.scene = options.scene;
        // A rig set or a cut asked for just as the scene opened carries on into it.
        s.rigOn = rigOn;
        s.rigNow = rigNow;
        if (!asked.empty()) {
            s.cutAsked = true;
            s.cutWanted = asked;
            s.cutSeconds = askedSeconds;
        }
    }
    s.clock += seconds;
    if (s.releaseAsked) {
        s.releaseAsked = false;
        s.cutShot = -1;
        s.rigOn = false;
        s.nextGlide = (std::max)(s.nextGlide, s.releaseGlide);
    }
    if (s.cutAsked) {
        s.cutAsked = false;
        const int found = stage::findShot(s.cutWanted);
        Shot shot;
        if (found >= 0 && stage::shotOf(found, shot)) {
            s.cutShot = found;
            s.cutUntil = s.clock + (s.cutSeconds > 0.f ? s.cutSeconds : shot.length);
        }
    }
    if (s.cutShot >= 0 && s.clock >= s.cutUntil) s.cutShot = -1;
    if (touched) s.userUntil = options.takeBack > 0.f ? s.clock + options.takeBack : 1e300;

    // Who would direct now, and the view they give.
    stage::CameraView raw;
    Who director = Who::game;
    int shot = -1;
    float glide = 0.f, lag = 0.f;
    Shot placed;
    if (s.rigOn && stage::rigView(s.rigNow.eye, s.rigNow.target, raw)) {
        director = Who::mod;
        glide = s.rigNow.glide;
        lag = s.rigNow.lag;
    } else if (s.cutShot >= 0 && stage::shotOf(s.cutShot, placed) && stage::shotView(s.cutShot, raw)) {
        director = Who::shot;
        shot = s.cutShot;
    } else if (options.shots && (shot = stage::shotNow()) >= 0 && stage::shotOf(shot, placed) && stage::shotView(shot, raw)) {
        director = Who::shot;
    } else {
        shot = -1;
        if (options.mmd && stage::cameraView(options.fieldOfView, raw)) director = Who::mmd;
    }
    if (director == Who::shot) {
        glide = placed.glide;
        lag = placed.lag;
    }

    auto& info = s.info;
    info.live = true;
    const Who before = info.who;
    if (director == Who::game || s.clock < s.userUntil) {
        // The user flies; whoever directs waits.
        camera::fly(controls, seconds);
        info.who = Who::user;
        info.waiting = director;
        info.takeBackIn = director != Who::game && s.userUntil < 1e299 ? static_cast<float>((std::max)(0., s.userUntil - s.clock)) : 0.f;
        s.last = Who::user;
        s.lastShot = -1;
        s.gliding = false;
        s.have = false;
    } else {
        const bool mmdCut = director == Who::mmd && s.last == Who::mmd && raw.shot != s.lastMmdShot;
        const bool changed = director != s.last || shot != s.lastShot || mmdCut;
        if (changed || !s.have) {
            float g = glide;
            // Coming back from the user, or after a release, it glides rather than jumps.
            if (s.last == Who::user) g = (std::max)(g, .8f);
            g = (std::max)(g, s.nextGlide);
            s.nextGlide = 0.f;
            // An MMD camera's own cuts are cuts (in dev builds, [Debug] CameraCutGlideMs glides them instead).
            if (mmdCut) g = cutGlide();
            V3 eye, forward, up;
            if (g > 0.f && camera::view(eye, forward, up)) {
                s.gliding = true;
                s.glideStart = s.clock;
                s.glideLength = g;
                s.glideEye = eye;
                s.glideForward = forward;
                s.glideUp = up;
            } else s.gliding = false;
            s.eye = raw.eye;
            s.target = raw.target;
            s.up = raw.up;
            s.have = true;
            if (director == Who::shot) tell(FAPS_EVENT_SHOT, static_cast<std::uint32_t>(shot + 1));
            if (director == Who::mmd && raw.shot != s.lastMmdShot) tell(FAPS_EVENT_CAMERA_CUT, static_cast<std::uint32_t>(std::lround(raw.frame)));
        } else {
            // Following what it films, trailing by its lag.
            const float follow = lag > 1e-3f ? 1.f - std::exp(-seconds / lag) : 1.f;
            const auto ease = [&](V3& now, const V3& to) { now = store(XMVectorLerp(load(now), load(to), follow)); };
            ease(s.eye, raw.eye);
            ease(s.target, raw.target);
            ease(s.up, raw.up);
        }
        V3 eye = s.eye, forward = raw.forward, up = raw.up;
        if (director != Who::mmd || lag > 0.f) {
            const auto toward = load(s.target) - load(s.eye);
            if (XMVectorGetX(XMVector3LengthSq(toward)) > 1e-6f) forward = store(XMVector3Normalize(toward));
            up = store(XMVector3Normalize(load(s.up)));
        }
        if (s.gliding) {
            const float t = smooth(static_cast<float>((s.clock - s.glideStart) / (std::max)(1e-3f, s.glideLength)));
            eye = store(XMVectorLerp(load(s.glideEye), load(eye), t));
            forward = store(XMVector3Normalize(XMVectorLerp(load(s.glideForward), load(forward), t)));
            up = store(XMVector3Normalize(XMVectorLerp(load(s.glideUp), load(up), t)));
            if (t >= 1.f) s.gliding = false;
        }
        camera::aim(eye, forward, up);
        info.who = director;
        info.waiting = Who::game;
        info.takeBackIn = 0.f;
        s.last = director;
        s.lastShot = shot;
    }
    if (director == Who::mmd) s.lastMmdShot = raw.shot;
    info.shot = director == Who::shot ? shot : -1;
    info.shotName = director == Who::shot ? raw.name : std::string();
    info.mmdName = director == Who::mmd ? raw.name : std::string();
    info.mmdFrame = director == Who::mmd ? raw.frame : 0.f;
    camera::view(info.eye, info.forward, info.up);
    if (info.who != before) tell(FAPS_EVENT_CAMERA, static_cast<std::uint32_t>(info.who));
}

void reset() {
    std::lock_guard guard(lock);
    const bool was = state.info.live;
    state = {};
    (void)was;
}

bool cut(const std::string& nameOrNumber, float seconds) {
    if (nameOrNumber.empty() || stage::findShot(nameOrNumber) < 0) return false;
    std::lock_guard guard(lock);
    state.cutAsked = true;
    state.cutWanted = nameOrNumber;
    state.cutSeconds = std::isfinite(seconds) ? seconds : 0.f;
    return true;
}

void rig(const Rig& value) {
    std::lock_guard guard(lock);
    state.rigOn = true;
    state.rigNow = value;
    state.rigNow.glide = std::clamp(std::isfinite(value.glide) ? value.glide : 0.f, 0.f, 30.f);
    state.rigNow.lag = std::clamp(std::isfinite(value.lag) ? value.lag : 0.f, 0.f, 5.f);
}

void release(float glide) {
    std::lock_guard guard(lock);
    state.releaseAsked = true;
    state.releaseGlide = std::clamp(std::isfinite(glide) ? glide : 0.f, 0.f, 30.f);
}

Info info() {
    std::lock_guard guard(lock);
    return state.info;
}

}
