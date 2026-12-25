#include "pov.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace faps::pov {
namespace {
using namespace DirectX;

constexpr float degree = XM_PI / 180.f;
// Level, the look stops a degree short of straight up and straight down. At the pole itself a level view has no
// heading left - every way round is as level as any other - so a look taken through it would have to spin half round
// in a single frame to stay the right way up.
constexpr float levelMost = 89.f * degree;
// Level, a look pitched steeper than this is close enough to straight up or down for a limit that sweeps past it to
// ask for a turn of the look many times its own, which hardly moves where the view faces and spins the picture round.
// There the limits take a look along only where that turns the view no more than this many times what the head itself
// turned in the frame - as it always is short of `steep` - and otherwise only raise or lower it, or leave it behind.
constexpr float steep = 70.f * degree, reachOfTurn = 3.f;
// A look left behind there rests as it is while it is no more than this past the limits straight up or down, and less
// the further from the vertical it is, down to nothing at `steep`: beyond that it is raised or lowered to where it may
// rest, at this rate if the head is not moving it faster. When it cannot be, the limits having gone beyond straight up
// or down, it is turned round to the head's side, once; and once it is turning, it goes on for as long as they are
// beyond by more than a degree. So a head that rocks about the vertical, or rolls a little further over than its back,
// spins nothing.
constexpr float overMost = 10.f * degree, overLeast = 1.f * degree, restRate = 60.f * degree;
// Where the two ways round are this nearly as long as each other, the same one is always taken: the right. Otherwise
// the hair's breadth by which a head is off true would pick, one way one time and the other the next.
constexpr float evenWays = 5.f * degree;
// How fast a level look is turned round to the head's side, radians a second: two turns, so half round in a quarter
// of a second and never in one frame. It is also the most the limits move a look in a frame anywhere else, which the
// heads of animations never reach: there the look keeps to the limits exactly.
constexpr float dragRate = 4.f * XM_PI;
// The player's look is taken in steps no bigger than this, radians, and no more of them than this a frame: each is
// held to the limits from where the one before left it, so a flick of the mouse meets them as a slow push does.
constexpr float lookStep = .25f;
constexpr int lookSteps = 64;

template <std::size_t N>
bool finite(const std::array<float, N>& v) {
    return std::all_of(v.begin(), v.end(), [](float part) { return std::isfinite(part); });
}
XMVECTOR load(const Vec3& v) { return XMVectorSet(v[0], v[1], v[2], 0.f); }
Vec3 store(FXMVECTOR v) { return {XMVectorGetX(v), XMVectorGetY(v), XMVectorGetZ(v)}; }
XMVECTOR loadTurn(const Quat& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); }
Quat storeTurn(FXMVECTOR q) { return {XMVectorGetX(q), XMVectorGetY(q), XMVectorGetZ(q), XMVectorGetW(q)}; }

// A setting as it is used: as made when it is not a number, otherwise within its range.
float setting(float value, Range range, float made) { return std::isfinite(value) ? std::clamp(value, range.low, range.high) : made; }

// A turn of any length as a unit quaternion, and all zeros as no turn. Its largest part is brought to 1 first: the
// squares of a very long or a very short one would overflow or vanish before a square root could be taken.
XMVECTOR unitTurn(const Quat& q) {
    const float most = (std::max)((std::max)(std::abs(q[0]), std::abs(q[1])), (std::max)(std::abs(q[2]), std::abs(q[3])));
    if (!(most > 0.f)) return XMQuaternionIdentity();
    return XMQuaternionNormalize(XMVectorSet(q[0] / most, q[1] / most, q[2] / most, q[3] / most));
}
// The same for a direction; false when it has none.
bool unit(const Vec3& v, XMVECTOR& out) {
    const float most = (std::max)((std::max)(std::abs(v[0]), std::abs(v[1])), std::abs(v[2]));
    if (!(most > 0.f)) return false;
    out = XMVector3Normalize(XMVectorSet(v[0] / most, v[1] / most, v[2] / most, 0.f));
    return true;
}

// An angle brought within half a turn either way.
float wrapped(float angle) { return std::remainder(angle, XM_2PI); }
// The angle between two unit directions.
float between(FXMVECTOR a, FXMVECTOR b) {
    return std::atan2(XMVectorGetX(XMVector3Length(XMVector3Cross(a, b))), XMVectorGetX(XMVector3Dot(a, b)));
}

// A look as the way it faces and the way its top points, in the axes it is measured in (+X left, +Y up, -Z ahead):
// turned `yaw` to the right, then tipped `pitch` up, never rolled.
XMVECTOR lookForward(float yaw, float pitch) {
    return XMVectorSet(-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch), 0.f);
}
XMVECTOR lookUp(float yaw, float pitch) {
    return XMVectorSet(std::sin(yaw) * std::sin(pitch), std::cos(pitch), std::cos(yaw) * std::sin(pitch), 0.f);
}
// The yaw and pitch that face along a direction. False straight up or down, where a direction has no yaw: `yaw` is
// then left as it was.
bool angles(FXMVECTOR forward, float& yaw, float& pitch) {
    const float x = XMVectorGetX(forward), z = XMVectorGetZ(forward), flat = std::hypot(x, z);
    pitch = std::atan2(XMVectorGetY(forward), flat);
    if (flat < 1e-4f) return false;
    yaw = std::atan2(-x, -z);
    return true;
}
// The same for a whole view. Straight up or down its yaw is read from its top instead, which lies flat there: pointing
// back from the heading when the view looks up, along it when the view looks down.
void angles(FXMVECTOR forward, FXMVECTOR up, float& yaw, float& pitch) {
    if (angles(forward, yaw, pitch)) return;
    const float side = pitch > 0.f ? 1.f : -1.f, x = XMVectorGetX(up) * side, z = XMVectorGetZ(up) * side;
    yaw = std::hypot(x, z) > 1e-4f ? std::atan2(x, z) : 0.f;
}

// `share` of the way from one turn to another, the short way round. By the angle between them rather than by their
// parts, so the same share of what is left is taken however small the angle.
XMVECTOR partWay(FXMVECTOR from, FXMVECTOR to, float share) {
    auto by = XMQuaternionMultiply(XMQuaternionConjugate(from), to);
    // A turn and its negative are the same turn: the one with the smaller angle is the short way.
    if (XMVectorGetW(by) < 0.f) by = XMVectorNegate(by);
    const float sine = XMVectorGetX(XMVector3Length(by));
    if (sine < 1e-9f) return to;
    const float angle = 2.f * std::atan2(sine, XMVectorGetW(by));
    return XMQuaternionNormalize(XMQuaternionMultiply(from, XMQuaternionRotationNormal(XMVectorScale(by, 1.f / sine), angle * share)));
}
// How far a head turned from one turn to the next.
float turned(FXMVECTOR from, FXMVECTOR to) {
    const auto by = XMQuaternionMultiply(XMQuaternionConjugate(from), to);
    return 2.f * std::atan2(XMVectorGetX(XMVector3Length(by)), std::abs(XMVectorGetW(by)));
}
// ...and how far it turned round, to its right: by how much the way it faces changed heading, so that neither a nod
// nor a tilt counts. A head facing nearly straight up or down has no heading to speak of - a hair's turn would swing it
// right round - so within 20 degrees of that it is how far the head turned about the world's up instead (a head lying
// on its back and turned round where it lies), with the two blended up to 40 degrees.
float turnedRound(FXMVECTOR from, FXMVECTOR to) {
    auto by = XMQuaternionMultiply(XMQuaternionConjugate(from), to);
    if (XMVectorGetW(by) < 0.f) by = XMVectorNegate(by);
    const float about = 2.f * std::atan2(XMVectorGetY(by), XMVectorGetW(by));
    const auto ahead = XMVectorSet(0, 0, -1, 0), faced = XMVector3Rotate(ahead, from), faces = XMVector3Rotate(ahead, to);
    const float flat = (std::min)(std::hypot(XMVectorGetX(faced), XMVectorGetZ(faced)), std::hypot(XMVectorGetX(faces), XMVectorGetZ(faces)));
    constexpr float none = .3420201f, all = .6427876f;  // the sines of 20 and of 40 degrees
    if (flat <= none) return about;
    const float t = (std::min)(1.f, (flat - none) / (all - none)), share = t * t * (3.f - 2.f * t);
    const float heading = wrapped(std::atan2(-XMVectorGetX(faces), -XMVectorGetZ(faces)) - std::atan2(-XMVectorGetX(faced), -XMVectorGetZ(faced)));
    return about + share * wrapped(heading - about);
}

// A view's forward and up as one turn, to measure the turn between two views.
XMVECTOR turnOf(FXMVECTOR forward, FXMVECTOR up) {
    XMMATRIX axes = XMMatrixIdentity();
    axes.r[0] = XMVector3Cross(up, forward);
    axes.r[1] = up;
    axes.r[2] = forward;
    return XMQuaternionNormalize(XMQuaternionRotationMatrix(axes));
}

// The forward and up of the look as it stands, for the head's turn as the view takes it.
void axes(const State& s, FXMVECTOR turn, XMVECTOR& forward, XMVECTOR& up) {
    forward = lookForward(s.yaw, s.pitch);
    up = lookUp(s.yaw, s.pitch);
    if (!s.tracking) return;
    forward = XMVector3Rotate(forward, turn);
    up = XMVector3Rotate(up, turn);
}

// How far the look may turn from the head's straight ahead, radians either way; all the way round is no limit on its
// yaw at all.
struct Limits {
    float yaw, pitch;
    bool allRound;
};

// A way of facing read on a head: the yaw and pitch that head tracking would need to face it. Along the head's crown
// or out through its chin any yaw serves: 0.
void readOn(FXMVECTOR turn, FXMVECTOR facing, float& yaw, float& pitch) {
    yaw = 0.f;
    angles(XMVector3InverseRotate(facing, turn), yaw, pitch);
}
// Whether a way of facing is past the head's limits, and if it is, the nearest to it that they allow: its yaw and
// pitch on the head each brought within its limit, so both modes stop at the same places on the head. Its yaw is read
// the short way round from `cameFrom`, the yaw the look had on the head before it moved: one that has gone round
// behind the head is brought back to the side it came from, not let out on the other.
bool past(FXMVECTOR turn, const Limits& limits, FXMVECTOR facing, float cameFrom, XMVECTOR& to) {
    float yaw = 0.f, pitch = 0.f;
    readOn(turn, facing, yaw, pitch);
    yaw = cameFrom + wrapped(yaw - cameFrom);
    // A look brought to a limit reads a hair either side of it the next frame: it is not brought there again.
    constexpr float slack = 1e-5f;
    const bool yawPast = !limits.allRound && std::abs(yaw) > limits.yaw + slack;
    if (!yawPast && std::abs(pitch) <= limits.pitch + slack) return false;
    if (yawPast) yaw = std::clamp(yaw, -limits.yaw, limits.yaw);
    to = XMVector3Rotate(lookForward(yaw, std::clamp(pitch, -limits.pitch, limits.pitch)), turn);
    return true;
}
// A yaw on the head as the side of it to be brought back to when there is no saying which it came from. Dead behind
// the head both sides are as near: its right, always.
float sideOf(float yaw) { return std::abs(yaw) > XM_PI - evenWays ? XM_PI : yaw; }
// The pitch on a look's own heading that is nearest to `to`, a way of facing wanted of it: across straight up or
// down from the look, that is straight up or down itself.
float nearestPitch(const State& s, FXMVECTOR to) {
    float yaw = s.yaw, pitch = 0.f;
    angles(to, yaw, pitch);
    const float round = std::cos(wrapped(yaw - s.yaw));
    return round > 0.f ? std::atan2(std::sin(pitch), std::cos(pitch) * round) : std::copysign(XM_PIDIV2, std::abs(pitch) > steep ? pitch : s.pitch);
}

// How far past the head's limits a level look is, by where they want it: 0 within them.
float beyond(FXMVECTOR turn, const Limits& limits, float yaw, float pitch) {
    const auto facing = lookForward(yaw, pitch);
    float onYaw = 0.f, onPitch = 0.f;
    readOn(turn, facing, onYaw, onPitch);
    XMVECTOR to;
    return past(turn, limits, facing, onYaw, to) ? between(facing, to) : 0.f;
}
// How far past the limits a look this steep may rest.
float restAllowed(float pitch) { return overMost * (std::max)(0.f, (std::abs(pitch) - steep) / (XM_PIDIV2 - steep)); }
// Whether a look may be where it is: on the limits (`exact`), or no further past them than it may rest.
bool allowed(const State& s, FXMVECTOR turn, const Limits& limits, float pitch, bool exact) {
    return beyond(turn, limits, s.yaw, pitch) <= (exact ? 0.f : restAllowed(pitch));
}
// The nearest pitch on a look's own heading at which it is allowed, as above, for a look close to straight up or
// down to be raised or lowered to: towards `to`, where the limits want it, or, resting, towards the vertical, where it
// may rest further past them - whichever is the nearer. False when there is none within `reach`.
bool nearestAllowed(const State& s, FXMVECTOR turn, const Limits& limits, FXMVECTOR to, float reach, bool exact, float& nearest) {
    const float aim = nearestPitch(s, to), upright = std::copysign(XM_PIDIV2, s.pitch);
    bool found = false;
    for (const float towards : {aim, upright}) {
        if (towards == s.pitch || (towards != aim && (exact || (aim > s.pitch) == (upright > s.pitch)))) continue;
        float out = s.pitch, in = std::clamp(s.pitch + (towards > s.pitch ? reach : -reach), -levelMost, levelMost);
        if (in == out || !allowed(s, turn, limits, in, exact)) continue;
        for (int halving = 0; halving < 20; ++halving) {
            const float middle = (out + in) * .5f;
            (allowed(s, turn, limits, middle, exact) ? in : out) = middle;
        }
        if (!found || std::abs(in - s.pitch) < std::abs(nearest - s.pitch)) nearest = in;
        found = true;
    }
    return found;
}

// How far straight up (`pole` 1) or straight down (-1) lies beyond the head's limits, and the heading of the nearest
// to it that they allow: the side of it the head is on. False when it is within them.
bool goneOver(FXMVECTOR turn, const Limits& limits, int pole, float& by, float& heading) {
    const auto straight = XMVectorSet(0.f, static_cast<float>(pole), 0.f, 0.f);
    float yaw = 0.f, pitch = 0.f;
    readOn(turn, straight, yaw, pitch);
    XMVECTOR nearest;
    if (!past(turn, limits, straight, sideOf(yaw), nearest)) return false;
    by = between(straight, nearest);
    return angles(nearest, heading, pitch);
}

// A level look after a frame of the head, which takes it along where it has turned away from it past the limits.
// `cameFrom` is the yaw the look had on the head before the head moved, and `headTurned` how far the head turned.
// True when the look is left within the limits.
bool taken(State& s, FXMVECTOR turn, const Limits& limits, float cameFrom, float headTurned, float seconds) {
    XMVECTOR to;
    const auto facing = lookForward(s.yaw, s.pitch);
    if (!past(turn, limits, facing, cameFrom, to)) {
        s.over = 0;
        return true;
    }
    const float most = dragRate * seconds;
    float yaw = s.yaw, pitch = 0.f;
    angles(to, yaw, pitch);  // wanted straight up or down, the look keeps the heading it has: there is none to take
    float byYaw = wrapped(yaw - s.yaw);
    const bool close = std::abs(s.pitch) > steep;
    if (!s.over && close) {
        // Close to straight up or down the limits take the look along only where that turns the view no further than
        // a few times what the head itself turned.
        const float reach = (std::min)(most, reachOfTurn * headTurned + 1e-4f);
        if (std::abs(pitch) <= levelMost && std::abs(byYaw) <= reach && between(facing, to) <= reach) {
            s.yaw = yaw;
            s.pitch = pitch;
            return true;
        }
        // Otherwise the head does not turn the look. It raises or lowers it onto the limits, where that is as near.
        float rest = 0.f;
        if (nearestAllowed(s, turn, limits, to, reach, true, rest)) {
            s.pitch = rest;
            return true;
        }
        // Failing that the look is left past them: it rests as it is, or is raised or lowered towards where it may.
        if (between(facing, to) <= restAllowed(s.pitch)) return false;
        if (nearestAllowed(s, turn, limits, to, most, false, rest)) {
            const float gently = (std::max)(reach, restRate * seconds);
            s.pitch += std::clamp(rest - s.pitch, -gently, gently);
            return false;
        }
    }
    if (s.over || close) {
        // It may rest nowhere on its heading: the limits have gone beyond straight up or down. The look is turned
        // round to the side of it the head is on, its pitch coming away from the vertical as it comes round, so that
        // it arrives on the limit.
        const int pole = s.over ? s.over : s.pitch > 0.f ? 1 : -1;
        float by = 0.f, heading = 0.f;
        if (goneOver(turn, limits, pole, by, heading) && by > overLeast) {
            float left = wrapped(heading - s.yaw), way = left < 0.f ? -1.f : 1.f;
            left = std::abs(left);
            if (way < 0.f && left > XM_PI - evenWays) {
                left = XM_2PI - left;
                way = 1.f;
            }
            if (left > 1e-4f) {
                const float off = XM_PIDIV2 - static_cast<float>(pole) * s.pitch, lift = (by - off) / left;
                // Its turn and its pitch together no faster than dragRate.
                const float step = (std::min)(left, most / std::hypot(1.f, lift));
                const auto along = [&](float part, float& yawThere, float& pitchThere) {
                    yawThere = wrapped(s.yaw + way * step * part);
                    pitchThere = std::clamp(static_cast<float>(pole) * (XM_PIDIV2 - off - lift * step * part), -levelMost, levelMost);
                };
                along(1.f, yaw, pitch);
                // Where the way round meets the limits before its end, it ends there: on them, not a step beyond, so
                // at the same place however long the frames are.
                const bool met = beyond(turn, limits, yaw, pitch) == 0.f;
                if (met) {
                    float out = 0.f, in = 1.f;
                    for (int halving = 0; halving < 20; ++halving) {
                        const float middle = (out + in) * .5f;
                        along(middle, yaw, pitch);
                        (beyond(turn, limits, yaw, pitch) == 0.f ? in : out) = middle;
                    }
                    along(in, yaw, pitch);
                }
                s.yaw = yaw;
                s.pitch = pitch;
                // At its end it has arrived, whatever a rounding makes of the limit it stands on.
                s.over = met || step >= left ? 0 : pole;
                return met;
            }
        }
        s.over = 0;
    }
    if (close) {
        // Or it is turned that way already, or straight up or down is within the limits after all: it is brought
        // along its own heading, no faster than dragRate - towards the vertical when it may rest there, else towards
        // where the limits want it.
        const float upright = std::copysign(levelMost, s.pitch);
        const float aim = allowed(s, turn, limits, upright, false) ? upright : std::clamp(nearestPitch(s, to), -levelMost, levelMost);
        s.pitch += std::clamp(aim - s.pitch, -most, most);
        return false;
    }
    // Anywhere else the limits take the look along with them, its yaw and pitch together no faster than dragRate.
    float byPitch = std::clamp(pitch, -levelMost, levelMost) - s.pitch;
    const float whole = std::hypot(byYaw, byPitch);
    const bool arrives = whole <= most + 1e-6f;
    if (!arrives) {
        byYaw *= most / whole;
        byPitch *= most / whole;
    }
    s.yaw = wrapped(s.yaw + byYaw);
    s.pitch += byPitch;
    return arrives;
}

// One step of the player's own look, level. `kept` is whether the look was within the limits before it, and is set
// when it is after.
void looked(State& s, FXMVECTOR turn, const Limits& limits, float byYaw, float byPitch, bool& kept) {
    float cameFrom = 0.f, pitchOn = 0.f;
    readOn(turn, lookForward(s.yaw, s.pitch), cameFrom, pitchOn);
    const float yawWas = s.yaw, pitchWas = s.pitch;
    const float yawNow = wrapped(s.yaw + byYaw), pitchNow = std::clamp(s.pitch + byPitch, -levelMost, levelMost);
    // How far past the limits a look is, 0 within them; and where they want it.
    XMVECTOR to;
    const auto pastBy = [&](float yaw, float pitch) {
        const auto facing = lookForward(yaw, pitch);
        return past(turn, limits, facing, cameFrom, to) ? (std::max)(between(facing, to), 1e-9f) : 0.f;
    };
    const float had = kept ? 0.f : pastBy(yawWas, pitchWas) + 1e-6f;
    s.yaw = yawNow;
    s.pitch = pitchNow;
    const float has = pastBy(yawNow, pitchNow);
    if (has == 0.f) {
        kept = true;
        return;
    }
    if (kept) {
        // The player's own look stops dead at a limit, however hard they push: it is put on the limit. But not where
        // that is within a degree of straight up or down, or across it: a heading taken from there would throw the
        // picture round.
        float yaw = s.yaw, pitch = 0.f;
        if (angles(to, yaw, pitch) && std::abs(pitch) <= levelMost && std::cos(wrapped(yaw - s.yaw)) > 0.f) {
            s.yaw = yaw;
            s.pitch = pitch;
            return;
        }
    }
    // There, and for a look that was past the limits already - resting close to straight up or down, or on its way
    // back from a head that went right over - a step is taken only as far as it leaves the look no further past them:
    // all of it, or its turn alone, or its pitch alone, or none.
    if (has <= had) return;
    float part = pastBy(yawNow, pitchWas);
    if (part <= had) {
        s.pitch = pitchWas;
    } else if ((part = pastBy(yawWas, pitchNow)) <= had) {
        s.yaw = yawWas;
    } else {
        s.yaw = yawWas;
        s.pitch = pitchWas;
        return;
    }
    if (part == 0.f) kept = true;
}

// Sets the look to face along a view, as nearly as its mode and the limits allow.
void lookAlong(State& s, FXMVECTOR turn, const Limits& limits, FXMVECTOR forward, FXMVECTOR up) {
    s.over = 0;
    if (s.tracking) {
        angles(XMVector3InverseRotate(forward, turn), XMVector3InverseRotate(up, turn), s.yaw, s.pitch);
        if (!limits.allRound) s.yaw = std::clamp(sideOf(s.yaw), -limits.yaw, limits.yaw);
        s.pitch = std::clamp(s.pitch, -limits.pitch, limits.pitch);
        return;
    }
    angles(forward, up, s.yaw, s.pitch);
    s.pitch = std::clamp(s.pitch, -levelMost, levelMost);
    const auto facing = lookForward(s.yaw, s.pitch);
    float onYaw = 0.f, onPitch = 0.f;
    readOn(turn, facing, onYaw, onPitch);
    XMVECTOR to;
    if (!past(turn, limits, facing, sideOf(onYaw), to)) return;
    // Wanted straight up or down, the look keeps the heading it has: there is none to take.
    angles(to, s.yaw, s.pitch);
    s.pitch = std::clamp(s.pitch, -levelMost, levelMost);
}

}

bool update(State& state, const Settings& settings, const Head& head, float mouseRight, float mouseDown, float seconds, View& view) {
    const Settings made;
    const bool overFloor = settings.aboveFloor && head.hasFloor;
    const auto refuse = [&] {
        // Nothing of the frame is taken: the view shown stays, and the next good head carries on from where this was.
        ++state.refused;
        if (state.have) view = state.view;
        return false;
    };
    if (!finite(head.place) || !finite(head.turn) || !finite(head.hasEyes ? head.eyes : head.eyeFromJoint) || (overFloor && !std::isfinite(head.floor)) ||
        !std::isfinite(mouseRight) || !std::isfinite(mouseDown) || !std::isfinite(seconds))
        return refuse();

    const float yawDegrees = setting(settings.yawLimit, yawLimitRange, made.yawLimit);
    const Limits limits{XMConvertToRadians(yawDegrees), XMConvertToRadians(setting(settings.pitchLimit, pitchLimitRange, made.pitchLimit)), yawDegrees >= 179.999f};
    const float smooth = setting(settings.smooth, smoothRange, made.smooth);
    const float perCount = radiansPerPixel * setting(settings.sensitivity, sensitivityRange, made.sensitivity);
    const float mostTurn = lookStep * lookSteps;
    const float turnYaw = std::clamp(mouseRight * perCount, -mostTurn, mostTurn);
    // The mouse pushed away looks up, as the free camera has it, unless inverted.
    const float turnPitch = std::clamp(mouseDown * perCount * (settings.invertY ? 1.f : -1.f), -mostTurn, mostTurn);
    // A frame is never longer than this: a second's hitch eases and drags as a second does, and no more.
    seconds = std::clamp(seconds, 0.f, 1.f);

    // On a copy, so a frame refused at the end leaves nothing half done.
    State s = state;
    const bool first = !s.have;
    const auto raw = unitTurn(head.turn), last = loadTurn(s.turn);

    // The view to carry on from: one asked for, or on changing mode the one last shown, so the change keeps looking
    // the same way.
    bool carried = false;
    XMVECTOR keptForward = g_XMZero, keptUp = g_XMZero;
    if (s.from) {
        keptForward = load(s.fromView.forward);
        keptUp = load(s.fromView.up);
        carried = true;
    } else if (!first && s.tracking != settings.headTracking) {
        axes(s, last, keptForward, keptUp);
        carried = true;
    }

    // The head's turn as the view takes it. Eased, it goes the same share of what is left in the same time at any
    // frame rate - but not from a turn that is none of this head's now: on the first frame, after a cut, and under a
    // view to start from (whose own easing covers the change) it is taken as it is.
    const bool afresh = first || s.cut || s.from;
    auto turn = raw;
    if (!afresh && smooth > 0.f) turn = partWay(last, raw, 1.f - std::exp(-seconds / smooth));
    const auto before = afresh ? turn : last;
    s.turn = storeTurn(turn);
    s.cut = false;
    s.tracking = settings.headTracking;

    // A look set this frame is set outright; otherwise a level look is first taken along by the head.
    bool placed = false;
    if (carried) {
        lookAlong(s, turn, limits, keptForward, keptUp);
        placed = true;
    }
    if (s.recentre || (first && !carried)) {
        // Straight ahead: no look away from the head, or level, the way the head faces now.
        if (s.tracking) s.yaw = s.pitch = 0.f;
        else lookAlong(s, turn, limits, XMVector3Rotate(XMVectorSet(0, 0, -1, 0), turn), XMVector3Rotate(XMVectorSet(0, 1, 0, 0), turn));
        placed = true;
    }
    s.recentre = false;

    // The eye, by the head's turn exactly as it is: never eased, so it stays where it sits in the skull.
    const auto centimetres = [&](float value) { return setting(value, eyeRange, 0.f) * .01f; };
    const auto offset = XMVectorSet(-centimetres(settings.eyeSide), centimetres(settings.eyeUp), -centimetres(settings.eyeForward), 0.f);
    const auto eyePoint = head.hasEyes ? load(head.eyes) : XMVectorAdd(load(head.place), XMVector3Rotate(load(head.eyeFromJoint), raw));
    auto eye = XMVectorAdd(eyePoint, XMVector3Rotate(offset, raw));

    if (s.from) {
        // What lies between the view started from and the head's own, before the player's look this frame is added:
        // it starts whole, so the first frame shows the view started from, and dies away from there.
        s.from = false;
        s.easing = false;
        if (s.fromSeconds > 0.f) {
            XMVECTOR forward, up;
            axes(s, turn, forward, up);
            const auto move = store(XMVectorSubtract(load(s.fromView.eye), eye));
            if (finite(move)) {
                s.easing = true;
                s.easeAt = 0.f;
                s.easeLength = s.fromSeconds;
                s.easeTurn = storeTurn(XMQuaternionMultiply(XMQuaternionConjugate(turnOf(forward, up)), turnOf(keptForward, keptUp)));
                s.easeMove = move;
            }
        }
    } else if (s.easing) {
        s.easeAt += seconds;
        if (s.easeAt >= s.easeLength) s.easing = false;
    }

    if (s.tracking) {
        // All the way round is no limit at all: the look goes round and round.
        s.yaw = limits.allRound ? wrapped(s.yaw + turnYaw) : std::clamp(s.yaw + turnYaw, -limits.yaw, limits.yaw);
        s.pitch = std::clamp(s.pitch + turnPitch, -limits.pitch, limits.pitch);
    } else {
        // The head first: it may turn the look round with it, and where it has turned away past the limits they take
        // the look along.
        bool kept = true;
        if (!placed) {
            float cameFrom = 0.f, pitchOn = 0.f;
            readOn(before, lookForward(s.yaw, s.pitch), cameFrom, pitchOn);
            if (settings.turnWithHead) s.yaw = wrapped(s.yaw + turnedRound(before, turn));
            kept = taken(s, turn, limits, cameFrom, turned(before, turn), seconds);
        }
        // Then the player.
        if (turnYaw != 0.f || turnPitch != 0.f) {
            const int steps = std::clamp(static_cast<int>(std::ceil((std::max)(std::abs(turnYaw), std::abs(turnPitch)) / lookStep)), 1, lookSteps);
            for (int step = 0; step < steps; ++step) looked(s, turn, limits, turnYaw / static_cast<float>(steps), turnPitch / static_cast<float>(steps), kept);
        }
    }

    XMVECTOR forward, up;
    axes(s, turn, forward, up);
    if (s.easing) {
        const float t = s.easeAt / s.easeLength, left = 1.f - t * t * (3.f - 2.f * t);
        const auto eased = XMVectorAdd(eye, XMVectorScale(load(s.easeMove), left));
        if (finite(store(eased))) {
            const auto by = partWay(XMQuaternionIdentity(), loadTurn(s.easeTurn), left);
            forward = XMVector3Rotate(forward, by);
            up = XMVector3Rotate(up, by);
            eye = eased;
        } else {
            // The head has since gone further off than numbers reach from where the view began: the way there is let go.
            s.easing = false;
        }
    }
    // Never under the ground the scene stands on (as the directed cameras keep, game/stage.cpp).
    if (overFloor) eye = XMVectorSetY(eye, (std::max)(XMVectorGetY(eye), head.floor + setting(settings.floorMargin, floorMarginRange, made.floorMargin) * .01f));

    // Unit and square to each other again, whatever the sums above have left of that.
    forward = XMVector3Normalize(forward);
    up = XMVector3Normalize(XMVectorSubtract(up, XMVectorMultiply(forward, XMVector3Dot(up, forward))));
    const View result{store(eye), store(forward), store(up)};
    // An eye point too far off for numbers to hold.
    if (!finite(result.eye) || !finite(result.forward) || !finite(result.up)) return refuse();
    s.view = result;
    s.have = true;
    s.refused = 0;
    state = s;
    view = result;
    return true;
}

void recentre(State& state) { state.recentre = true; }

void cut(State& state) { state.cut = true; }

bool startFrom(State& state, const View& view, float seconds) {
    XMVECTOR forward, up;
    if (!finite(view.eye) || !finite(view.forward) || !finite(view.up) || !unit(view.forward, forward)) return false;
    // Its up made square to its forward. A view with no up to speak of stands upright - or, looking straight up or
    // down, with its top to the world's +Z.
    const auto square = [&](FXMVECTOR v) { return XMVectorSubtract(v, XMVectorMultiply(forward, XMVector3Dot(v, forward))); };
    const auto usable = [](FXMVECTOR v) { return XMVectorGetX(XMVector3LengthSq(v)) > 1e-6f; };
    bool has = unit(view.up, up);
    if (has) {
        up = square(up);
        has = usable(up);
    }
    if (!has) {
        up = square(XMVectorSet(0, 1, 0, 0));
        if (!usable(up)) up = square(XMVectorSet(0, 0, 1, 0));
    }
    state.from = true;
    state.fromView = {view.eye, store(forward), store(XMVector3Normalize(up))};
    state.fromSeconds = std::isfinite(seconds) ? std::clamp(seconds, 0.f, 5.f) : 0.f;
    return true;
}

}
