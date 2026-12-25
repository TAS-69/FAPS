#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <DirectXMath.h>

#include "director.h"
#include "actions.h"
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

// A view's forward and up as one turn (of a frame whose -Z is ahead and +Y up), and back again: first person's glides
// go from one view to the next by the turn between them. Mixing the two forwards as shots do passes through nothing at
// all when they face opposite ways - and a camera in front of a character, taking their eyes, faces exactly opposite.
XMVECTOR turnOf(const V3& forward, const V3& up) {
    auto ahead = load(forward), above = load(up);
    if (XMVectorGetX(XMVector3LengthSq(ahead)) < 1e-8f) return XMQuaternionIdentity();
    ahead = XMVector3Normalize(ahead);
    above -= ahead * XMVector3Dot(above, ahead);
    // No up to speak of: the world's, or looking straight up or down, the world's +Z.
    for (const auto other : {XMVectorSet(0, 1, 0, 0), XMVectorSet(0, 0, 1, 0)}) {
        if (XMVectorGetX(XMVector3LengthSq(above)) > 1e-8f) break;
        above = other - ahead * XMVector3Dot(other, ahead);
    }
    above = XMVector3Normalize(above);
    const auto back = XMVectorNegate(ahead);
    const XMMATRIX frame(XMVector3Cross(above, back), above, back, XMVectorSet(0, 0, 0, 1));
    const auto turn = XMQuaternionNormalize(XMQuaternionRotationMatrix(frame));
    return XMVector4IsNaN(turn) ? XMQuaternionIdentity() : turn;
}
void viewOf(FXMVECTOR turn, V3& forward, V3& up) {
    forward = store(XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turn));
    up = store(XMVector3Rotate(XMVectorSet(0, 1, 0, 0), turn));
}

// First person's glides, seconds: on to a head (from the free camera, a shot, or another head), between its two
// modes, and from the head as drawn to the scene's own pose of it or back - millimetres apart as a rule, much more
// while the scene blends from one pose to another. And how long the view's tilt takes to ease level once first person
// ends, before the user flies on.
constexpr float povGlide = .5f, povModeGlide = .35f, povSourceEase = .25f, povSettle = .35f, povReturn = .5f;
// How long the game's own lens takes to come back once the user has the view of an MMD camera with one of its own.
constexpr float lensEase = .6f;
// Farther than this from the view it took over from, in metres, first person switched off steps back instead.
constexpr float povReturnReach = 15.f;
// A head that gives no view for this many frames running (it reads as nothing a camera could be put on) has first
// person stand down until it does.
constexpr int povRefusedMost = 30;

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
    float glideLens = 0.f;       // the lens it began with
    float lens = 0.f;            // the lens the view is filmed through, vertical degrees; 0: the game's own
    V3 glideEye{}, glideForward{}, glideUp{};
    float lensHomeFrom = 0.f, lensHomeAt = 0.f;  // easing back to the game's own lens: from which, and how far along (0 to 1)
    // First person: its look and easing (core/pov.h), and what it was riding last frame - whose head, in which mode,
    // read off the drawn bone or not, and the scene's count of cuts - to see each of them change.
    pov::State pov;
    int povRole = -1;
    std::uintptr_t povActor = 0;
    bool povTracking = true, povDrawn = false;
    unsigned povCuts = 0;
    bool povCut = false;          // the scene has cut, and the head it moved has not been served yet
    bool povAimed = false;        // this frame's head gave a view (a head that did not leaves the camera as it is)
    bool recentreAsked = false;   // from any thread
    bool viewerAsked = false;     // the viewer's own head is being kept out of the picture (actions::viewerHead)
    // First person just ended: the view's tilt easing level where it stands, before the user flies on from it.
    bool settling = false;
    double settleStart = 0.;
    V3 settleEye{}, settleForward{}, settleUp{};
    // Switched off, first person goes back to the view it took over from: inside a head is no place to fly on from.
    bool beforePov = false;
    V3 beforeEye{}, beforeForward{}, beforeUp{};
    bool returning = false;
    double returnStart = -10.;
    Info info;
};

std::mutex lock;
State state;

void tell(std::uint32_t event, std::uint32_t detail) { stage::note(event, detail); }

// With the lock held: a glide begins from the view on screen, over `length` seconds.
void glideFromShown(State& s, float length) {
    V3 eye{}, forward{}, up{};
    s.gliding = length > 0.f && camera::view(eye, forward, up);
    if (!s.gliding) return;
    s.glideStart = s.clock;
    s.glideLength = length;
    s.glideEye = eye;
    s.glideForward = forward;
    s.glideUp = up;
    s.glideLens = s.lens;
}

// A lens between two, by how large each makes things; 0 is the game's own.
float lensBetween(float from, float to, float t, const Options& options) {
    if (from == to) return to;
    const float own = camera::gameLens() > 0.f ? camera::gameLens() : options.fieldOfView;
    const auto half = [&](float lens) { return std::tan(std::clamp(lens > 0.f ? lens : own, 1.f, 150.f) * XM_PI / 360.f); };
    if (t >= 1.f) return to;
    return std::atan(std::exp(std::log(half(from)) + (std::log(half(to)) - std::log(half(from))) * t)) * 360.f / XM_PI;
}

// With the lock held, once a frame with the view nobody's but the user's (flying, or first person): the game's own lens,
// eased back to when an MMD camera had it.
void lensHome(State& s, float seconds, const Options& options) {
    if (s.lens > 0.f) {
        if (s.lensHomeAt <= 0.f) s.lensHomeFrom = s.lens;
        s.lensHomeAt += (std::min)(seconds, .1f) / lensEase;
        s.lens = s.lensHomeAt >= 1.f ? 0.f : lensBetween(s.lensHomeFrom, 0.f, smooth(s.lensHomeAt), options);
    }
    if (s.lens <= 0.f) s.lensHomeAt = 0.f;
    camera::setLens(s.lens);
}

// With the lock held, once a frame while first person is asked for: true while it has the view, with `view` what its
// head gives this frame (s.povAimed: whether it gave one).
bool povStep(State& s, const Options& options, const camera::Controls& controls, float seconds, pov::View& view) {
    stage::PovHead source;
    if (!stage::povHead(options.povRole, source)) return false;
    const bool taking = s.last != Who::pov;
    const bool another = !taking && (options.povRole != s.povRole || source.actor != s.povActor);
    float glide = 0.f;
    if (taking || another) s.povCut = false;
    // The scene's clock put elsewhere: the head is wherever that moment has it, at once, and the look is kept. A scrub
    // is heard of here before the head it moved is posed and drawn, so it stays a cut until that head is the one served.
    if (source.cuts != s.povCuts || !source.settled) s.povCut = true;
    const bool cut = s.povCut;
    if (taking || another) {
        // Another head than the view was on: afresh, so it ends looking the way this head does, and the picture is
        // carried over from the one on screen by the glide.
        s.pov = {};
        glide = povGlide;
    } else {
        if (options.povSettings.headTracking != s.povTracking && s.pov.have) {
            // The other mode keeps looking the way this one did; the tilt it takes on or lets go of glides.
            pov::startFrom(s.pov, s.pov.view, 0.f);
            glide = povModeGlide;
        }
        if (source.drawn != s.povDrawn && s.pov.have && !cut) {
            // The head read from the other of its two sources. The look is left alone: set to keep facing the way
            // the old view did, it would keep what lay between the two heads for good, and mid-blend that is tens of
            // degrees. The picture is carried over from the one on screen instead, in no less time than a glide
            // already under way has left.
            const float left = s.gliding ? static_cast<float>(s.glideStart + s.glideLength - s.clock) : 0.f;
            glide = (std::max)({glide, povSourceEase, left});
        }
    }
    if (cut) {
        pov::cut(s.pov);
        s.povCut = !source.settled;
    }
    if (s.recentreAsked) pov::recentre(s.pov);
    s.povAimed = pov::update(s.pov, options.povSettings, source.head, controls.lookRight, controls.lookDown, seconds, view);
    // No view yet, or none for too long: the free camera carries on as if first person were not asked for.
    if (!s.povAimed && (!s.pov.have || s.pov.refused > povRefusedMost)) return false;
    // From the view on screen, which is still the one before: the camera is put only after this.
    if (glide > 0.f) glideFromShown(s, glide);
    if (taking) s.beforePov = camera::view(s.beforeEye, s.beforeForward, s.beforeUp);
    s.povRole = options.povRole;
    s.povActor = source.actor;
    s.povTracking = options.povSettings.headTracking;
    s.povDrawn = source.drawn;
    s.povCuts = source.cuts;
    return true;
}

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
        // Whoever's eyes the view was in the last scene has their own head back.
        if (s.viewerAsked) actions::viewerHead(0, false, false);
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
    // First person first: with the view, the mouse is its look and never the user taking the camera back.
    pov::View seen;
    const bool first = options.pov && povStep(s, options, controls, seconds, seen);
    s.recentreAsked = false;
    // It ended this frame. Its role with nobody to look through: the view is the user's where it stands, as if they had
    // taken it, its tilt eased level before they fly on. Switched off: whoever directs has the view back, or it glides
    // back to the one first person took over from, and the hand still on the mouse does not break that off.
    if (!first && s.last == Who::pov) {
        if (options.pov) {
            touched = true;
            s.settling = camera::view(s.settleEye, s.settleForward, s.settleUp);
            s.settleStart = s.clock;
        } else {
            s.userUntil = -1.;
            s.returnStart = s.clock;
            s.returning = camera::view(s.settleEye, s.settleForward, s.settleUp);
            const auto away = load(s.beforeEye) - load(s.settleEye);
            // Where it was may be far behind by now: a scene that walks, a stage somewhere else. A step back, then.
            if (!s.beforePov || XMVectorGetX(XMVector3Length(away)) > povReturnReach) {
                const float flat = std::hypot(s.settleForward[0], s.settleForward[2]);
                s.beforeForward = flat > .2f ? V3{s.settleForward[0] / flat, 0.f, s.settleForward[2] / flat} : V3{0.f, 0.f, 1.f};
                s.beforeEye = {s.settleEye[0] - s.beforeForward[0] * 2.f, s.settleEye[1] + .2f, s.settleEye[2] - s.beforeForward[2] * 2.f};
            }
            // Flying keeps the world's up. (A view straight up or down has none, and keeps its own.)
            if (std::abs(s.beforeForward[1]) < .98f) s.beforeUp = {0.f, 1.f, 0.f};
        }
    }
    if (!first && s.clock - s.returnStart < povReturn) touched = false;
    if (touched && !first) s.userUntil = options.takeBack > 0.f ? s.clock + options.takeBack : 1e300;

    // Who would direct now, and the view they give.
    stage::CameraView raw;
    Who director = Who::game;
    int shot = -1;
    float glide = 0.f, lag = 0.f;
    Shot placed;
    if (first) {
        // Nobody is asked while first person has the view: it would be a view worked out every frame for no one.
    } else if (s.rigOn && stage::rigView(s.rigNow.eye, s.rigNow.target, raw)) {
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
    if (first) {
        if (s.povAimed) {
            V3 eye = seen.eye, forward = seen.forward, up = seen.up;
            if (s.gliding) {
                const float t = smooth(static_cast<float>((s.clock - s.glideStart) / (std::max)(1e-3f, s.glideLength)));
                if (t >= 1.f) s.gliding = false;
                else {
                    eye = store(XMVectorLerp(load(s.glideEye), load(eye), t));
                    viewOf(XMQuaternionSlerp(turnOf(s.glideForward, s.glideUp), turnOf(forward, up), t), forward, up);
                }
            }
            camera::ride(eye, forward, up);
        }
        lensHome(s, seconds, options);
        info.who = Who::pov;
        info.waiting = Who::game;
        info.takeBackIn = 0.f;
        s.last = Who::pov;
        s.lastShot = -1;
        s.have = false;
        s.settling = s.returning = false;
    } else if (director == Who::game || s.clock < s.userUntil) {
        // The user flies; whoever directs waits. Fresh from first person, the view's tilt eases level first, where it
        // stands: level is the world's up, as flying keeps it, and flying would otherwise right it in a single frame.
        if (s.settling) {
            const float t = smooth(static_cast<float>((s.clock - s.settleStart) / povSettle));
            V3 forward = s.settleForward, up = s.settleUp;
            const auto tilted = turnOf(forward, up), level = turnOf(forward, {0.f, 1.f, 0.f});
            // Nothing to ease in a view that is level already (a level horizon's always is), nor in one looking
            // straight up or down, which has no level to ease to.
            if (t >= 1.f || std::abs(forward[1]) > .98f || std::abs(XMVectorGetX(XMVector4Dot(tilted, level))) > .99999f) s.settling = false;
            else {
                viewOf(XMQuaternionSlerp(tilted, level, t), forward, up);
                camera::ride(s.settleEye, forward, up);
            }
        }
        if (s.returning) {
            const float t = smooth(static_cast<float>((s.clock - s.returnStart) / povReturn));
            V3 forward = s.beforeForward, up = s.beforeUp;
            viewOf(XMQuaternionSlerp(turnOf(s.settleForward, s.settleUp), turnOf(forward, up), t), forward, up);
            camera::ride(store(XMVectorLerp(load(s.settleEye), load(s.beforeEye), t)), forward, up);
            if (t >= 1.f) s.returning = false;
        } else if (!s.settling) camera::fly(controls, seconds);
        lensHome(s, seconds, options);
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
            if (s.last == Who::user || s.last == Who::pov) g = (std::max)(g, .8f);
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
                s.glideLens = s.lens;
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
        s.lens = raw.fieldOfView;
        s.lensHomeAt = 0.f;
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
            s.lens = lensBetween(s.glideLens, raw.fieldOfView, t, options);
            if (t >= 1.f) s.gliding = false;
        }
        camera::aim(eye, forward, up, s.lens);
        info.who = director;
        info.waiting = Who::game;
        info.takeBackIn = 0.f;
        s.last = director;
        s.lastShot = shot;
        s.settling = s.returning = false;
    }
    info.povRole = first ? s.povRole : -1;
    info.povWaiting = options.pov && !first;
    info.povDrawn = first && s.povDrawn;
    // The viewer's own headgear, and head, out of the picture for as long as the view is theirs: asked for again each
    // frame, as it lapses by itself when nobody asks (a scene that ends, a game that stops drawing).
    if (first && (options.povHideHeadgear || options.povHideHead)) {
        actions::viewerHead(s.povActor, options.povHideHeadgear, options.povHideHead);
        s.viewerAsked = true;
    } else if (s.viewerAsked) {
        actions::viewerHead(0, false, false);
        s.viewerAsked = false;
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
    // Whoever's eyes the view was has their own head back at once.
    if (state.viewerAsked) actions::viewerHead(0, false, false);
    camera::setLens(0.f);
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

void recentre() {
    std::lock_guard guard(lock);
    state.recentreAsked = true;
}

Info info() {
    std::lock_guard guard(lock);
    return state.info;
}

}
