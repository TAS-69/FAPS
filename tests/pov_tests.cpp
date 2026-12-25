// The first-person view's arithmetic (core/pov.h), without the game: the eye on the head and its offsets along the
// head's own axes; the head's turn, pitch and tilt carried into the view with head tracking, and a level horizon
// without; the look's limits measured on the head in both modes; the mouse's sensitivity and invert; recentring; the
// floor; easing the head's turn at any frame rate, and a head that cuts; a head turning right round in pitch, yaw and
// roll without a jump of the view; a level look under a head that folds right over or rolls over where it lies; a
// level look that turns round with the head; heads lying on their back and face down; what is not a number refused; a
// view to start from, on the same head and on another's; and a long run of anything at all that keeps forward and up
// unit and square.
// pov_tests.exe
#include "../core/pov.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <utility>

using namespace faps;

namespace {
int checks = 0, failures = 0;
void check(bool ok, const char* what) {
    ++checks;
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}

// The checks' own arithmetic: in doubles and by the plain rotation formulas, so that nothing here leans on the code
// it checks.
constexpr double pi = 3.14159265358979323846;
double rad(double degrees) { return degrees * pi / 180.; }
double deg(double radians) { return radians * 180. / pi; }
struct V { double x, y, z; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V of(const Vec3& v) { return {v[0], v[1], v[2]}; }
// A head at rest (core/motion.h): +X to its left, +Y up through its crown, -Z out through its face.
const V left{1, 0, 0}, above{0, 1, 0}, ahead{0, 0, -1};

// A vector turned about a unit axis, by the right-hand rule (Rodrigues' formula).
V turned(V v, V axis, double degrees) {
    const double c = std::cos(rad(degrees)), s = std::sin(rad(degrees));
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1. - c));
}
// The same turn as a quaternion, x y z w.
Quat about(V axis, double degrees) {
    const double s = std::sin(rad(degrees) / 2.);
    return {static_cast<float>(axis.x * s), static_cast<float>(axis.y * s), static_cast<float>(axis.z * s), static_cast<float>(std::cos(rad(degrees) / 2.))};
}
// One turn and then another as one: the Hamilton product second x first.
Quat then(const Quat& first, const Quat& second) {
    const double ax = second[0], ay = second[1], az = second[2], aw = second[3], bx = first[0], by = first[1], bz = first[2], bw = first[3];
    return {static_cast<float>(aw * bx + ax * bw + ay * bz - az * by), static_cast<float>(aw * by - ax * bz + ay * bw + az * bx),
            static_cast<float>(aw * bz + ax * by - ay * bx + az * bw), static_cast<float>(aw * bw - ax * bx - ay * by - az * bz)};
}
// A vector turned back by a quaternion of any length: into the axes of the head it turns.
V unturned(V v, const Quat& q) {
    const double x = q[0], y = q[1], z = q[2], n = std::sqrt(x * x + y * y + z * z + static_cast<double>(q[3]) * q[3]);
    const V u{-x / n, -y / n, -z / n};
    const double w = q[3] / n;
    const V t = cross(u, v) * 2.;
    return v + t * w + cross(u, t);
}

// A head tilted `roll` to its right about the way it faces, then tipped `pitch` up, then turned `yaw` to its right,
// degrees: as the quaternion the view is given, and as what becomes of a direction of the head at rest.
Quat headTurn(double yaw, double pitch, double roll) { return then(then(about({0, 0, 1}, roll), about({1, 0, 0}, pitch)), about({0, 1, 0}, yaw)); }
V carried(V v, double yaw, double pitch, double roll) { return turned(turned(turned(v, {0, 0, 1}, roll), {1, 0, 0}, pitch), {0, 1, 0}, yaw); }

// Degrees between two directions.
double between(V a, V b) {
    const V c = cross(a, b);
    return deg(std::atan2(std::sqrt(dot(c, c)), dot(a, b)));
}
double between(const Vec3& a, const Vec3& b) { return between(of(a), of(b)); }
double length(const Vec3& v) { return std::sqrt(dot(of(v), of(v))); }

bool near(const Vec3& got, V want, double tolerance = 1e-5) {
    const bool ok = std::abs(got[0] - want.x) < tolerance && std::abs(got[1] - want.y) < tolerance && std::abs(got[2] - want.z) < tolerance;
    if (!ok) std::printf("        got (%.6f, %.6f, %.6f), wanted (%.6f, %.6f, %.6f)\n", got[0], got[1], got[2], want.x, want.y, want.z);
    return ok;
}
bool near(double got, double want, double tolerance) {
    const bool ok = std::abs(got - want) < tolerance;
    if (!ok) std::printf("        got %.6f, wanted %.6f\n", got, want);
    return ok;
}
bool under(double got, double most) {
    const bool ok = got <= most;
    if (!ok) std::printf("        got %.6f, wanted no more than %.6f\n", got, most);
    return ok;
}
bool same(const pov::View& a, const pov::View& b) { return a.eye == b.eye && a.forward == b.forward && a.up == b.up; }
bool finite(const pov::View& v) {
    for (const auto* part : {&v.eye, &v.forward, &v.up})
        for (const float number : *part)
            if (!std::isfinite(number)) return false;
    return true;
}

// A view's forward read on a head: how far to the head's right of its straight ahead, and how far up, degrees.
void onHead(const Vec3& forward, V headLeft, V headAbove, V headAhead, double& yaw, double& pitch) {
    const V f = of(forward);
    yaw = deg(std::atan2(-dot(f, headLeft), dot(f, headAhead)));
    pitch = deg(std::atan2(dot(f, headAbove), std::hypot(dot(f, headLeft), dot(f, headAhead))));
}
// A level view's right lies flat: how far it is from that, as the height of up x forward (0 when level).
double tilt(const pov::View& v) { return std::abs(cross(of(v.up), of(v.forward)).y); }
// Where a view faces in the world: its heading, degrees to the right of -Z, and how far up.
double heading(const pov::View& v) { return deg(std::atan2(-static_cast<double>(v.forward[0]), -static_cast<double>(v.forward[2]))); }
double pitchOf(const pov::View& v) { return deg(std::atan2(static_cast<double>(v.forward[1]), std::hypot(v.forward[0], v.forward[2]))); }
// Two headings apart, the short way round.
double apart(double a, double b) { return std::abs(std::remainder(a - b, 360.)); }
// The one turn that carries a view's forward and up on to another's, degrees: never less than either moves.
double turnBetween(const pov::View& a, const pov::View& b) {
    const double trace = dot(of(a.forward), of(b.forward)) + dot(of(a.up), of(b.up)) + dot(cross(of(a.up), of(a.forward)), cross(of(b.up), of(b.forward)));
    return deg(std::acos((std::max)(-1., (std::min)(1., (trace - 1.) / 2.))));
}

// A view being run: frames at 60 a second unless said.
struct Run {
    pov::State state;
    pov::Settings settings;
    pov::Head head;
    pov::View view;
    bool step(float right = 0.f, float down = 0.f, float seconds = 1.f / 60.f) { return pov::update(state, settings, head, right, down, seconds, view); }
    void face(double yaw, double pitch, double roll) { head.turn = headTurn(yaw, pitch, roll); }
};
Run level() {
    Run r;
    r.settings.headTracking = false;
    return r;
}

void identity() {
    for (const bool tracking : {true, false}) {
        Run r;
        r.settings.headTracking = tracking;
        r.head.place = {1.f, 1.6f, -2.f};
        const bool made = r.step();
        check(made && near(r.view.eye, {1, 1.6, -2}) && near(r.view.forward, {0, 0, -1}) && near(r.view.up, {0, 1, 0}) && r.state.have && r.state.refused == 0,
              tracking ? "a head at rest, head tracking: the eye on the joint, looking along -Z, +Y up" : "a head at rest, level: the same view");
    }
}

void carries() {
    const auto view = [](double yaw, double pitch, double roll) {
        Run r;
        r.face(yaw, pitch, roll);
        r.step();
        return r.view;
    };
    auto v = view(30, 0, 0);
    check(near(v.forward, {-.5, 0, -.8660254}) && near(v.up, {0, 1, 0}), "head tracking: a head turned 30 degrees right looks along (-0.5, 0, -0.866), upright");
    v = view(0, 20, 0);
    check(near(v.forward, {0, .3420201, -.9396926}) && near(v.up, {0, .9396926, .3420201}),
          "head tracking: a head tipped 20 degrees up looks along (0, 0.342, -0.940), its top tipped back");
    v = view(0, 0, 40);
    check(near(v.forward, {0, 0, -1}) && near(v.up, {-.6427876, .7660444, 0}),
          "head tracking: a head tilted 40 degrees to its right looks ahead with up at (-0.643, 0.766, 0)");
    v = view(30, 20, 40);
    check(near(v.forward, {-.4698463, .3420201, -.8137977}) && near(v.up, {-.4256691, .7198463, .5482947}) &&
              near(v.forward, carried(ahead, 30, 20, 40)) && near(v.up, carried(above, 30, 20, 40)),
          "head tracking: turn, pitch and tilt together all carry through");

    // The player's look goes on top, in the head's own axes: 100 counts are 0.22 radians.
    Run r;
    r.face(30, 0, 0);
    r.step(100.f, 0.f);
    check(near(r.view.forward, {-std::sin(rad(30) + .22), 0, -std::cos(rad(30) + .22)}), "head tracking: a look to the right adds to the head's turn");
    Run tilted;
    tilted.face(0, 0, 90);
    tilted.step(100.f, 0.f);
    check(near(tilted.view.forward, {0, -.2182296, -.9758974}) && near(tilted.view.up, {-1, 0, 0}),
          "head tracking: on a head lying on its right ear, a look to its right looks down at the floor");
}

void levelHorizon() {
    Run r = level();
    r.face(0, 0, 40);
    r.step();
    check(near(r.view.forward, {0, 0, -1}) && near(r.view.up, {0, 1, 0}), "level: a head tilted 40 degrees leaves the view upright");
    Run all = level();
    all.face(30, 20, 40);
    all.head.place = {0.f, 1.6f, 0.f};
    all.step();
    check(near(all.view.forward, {-.4698463, .3420201, -.8137977}) && near(all.view.up, {.1710101, .9396926, .2961981}) && tilt(all.view) < 1e-6,
          "level: it starts along the head's forward, its tilt taken out (up 0.171, 0.940, 0.296)");
    // From there the look is the player's: the head nods, shakes and tilts within the limits and the view stays.
    const auto began = all.view;
    double moved = 0.;
    for (int frame = 1; frame <= 120; ++frame) {
        all.face(30 + 25 * std::sin(frame * .1), 20 - 15 * std::sin(frame * .07), 40 * std::cos(frame * .05));
        all.head.place = {.01f * frame, 1.6f, 0.f};
        all.step();
        moved = (std::max)(moved, (std::max)(between(all.view.forward, began.forward), between(all.view.up, began.up)));
    }
    check(under(moved, 1e-3) && near(all.view.eye, {1.2, 1.6, 0}), "level: a head moving within the limits leaves the look alone, and the eye rides it");
    Run looks = level();
    looks.step(100.f, 0.f);
    const bool right = near(looks.view.forward, {-.2182296, 0, -.9758974}) && near(looks.view.up, {0, 1, 0});
    looks.step(-100.f, -100.f);
    check(right && near(looks.view.forward, {0, .2182296, -.9758974}) && near(looks.view.up, {0, .9758974, .2182296}),
          "level: 100 counts right looks 0.22 radians right, 100 counts up looks 0.22 radians up");
}

void limits() {
    double yaw = 0., pitch = 0.;
    const V l = carried(left, 50, 15, 25), u = carried(above, 50, 15, 25), a = carried(ahead, 50, 15, 25);
    const auto push = [](Run& r, float right, float down) {
        for (int frame = 0; frame < 10; ++frame) r.step(right, down);  // 5000 counts: 11 radians
    };
    {
        Run r;
        r.face(50, 15, 25);
        push(r, 500.f, 0.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        bool ok = near(yaw, 90, 1e-3) && near(pitch, 0, 1e-3);
        push(r, 0.f, -500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        // Straight out to the side and up, the yaw is read from a forward with next to nothing ahead: the pitch says it.
        ok = ok && near(pitch, 60, 1e-3) && near(r.state.yaw, rad(90), 1e-5) && near(r.state.pitch, rad(60), 1e-5);
        push(r, -500.f, 0.f);
        push(r, 0.f, 500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        check(ok && near(pitch, -60, 1e-3) && near(r.state.yaw, rad(-90), 1e-5),
              "head tracking: the look stops 90 degrees to either side of a tilted head's ahead and 60 up or down");
    }
    {
        Run r;
        r.face(50, 15, 25);
        r.settings.yawLimit = 40.f;
        r.settings.pitchLimit = 25.f;
        push(r, 500.f, -500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        const bool ok = near(yaw, 40, 1e-3) && near(pitch, 25, 1e-3);
        push(r, -500.f, 500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        check(ok && near(yaw, -40, 1e-3) && near(pitch, -25, 1e-3), "head tracking: limits of 40 and 25 degrees are kept on the head");
    }
    {
        // An upright head turned 50 degrees: 90 to its right is a heading of 140.
        Run r = level();
        r.face(50, 0, 0);
        r.step();
        push(r, 500.f, 0.f);
        const bool side = near(r.view.forward, {-.6427876, 0, .7660444}) && near(r.view.up, {0, 1, 0});
        push(r, 0.f, -500.f);
        check(side && near(r.view.forward, {-.3213938, .8660254, .3830222}) && near(r.view.up[1], .5, 1e-5) && tilt(r.view) < 1e-6,
              "level: the look stops 90 degrees to the side of the head's ahead (heading 140), and 60 up");
    }
    {
        Run r = level();
        r.face(50, 15, 25);
        r.step();
        push(r, 500.f, 0.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        bool ok = near(yaw, 90, 1e-2) && std::abs(pitch) < 60.01 && tilt(r.view) < 1e-6 && r.view.up[1] > 0.f;
        push(r, -500.f, 0.f);
        push(r, -500.f, 0.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        ok = ok && near(yaw, -90, 1e-2) && std::abs(pitch) < 60.01 && tilt(r.view) < 1e-6;
        pov::recentre(r.state);
        r.step();
        push(r, 0.f, -500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        ok = ok && near(pitch, 60, 1e-2) && std::abs(yaw) < 90.01 && tilt(r.view) < 1e-6 && r.view.up[1] > 0.f;
        push(r, 0.f, 500.f);
        push(r, 0.f, 500.f);
        onHead(r.view.forward, l, u, a, yaw, pitch);
        check(ok && near(pitch, -60, 1e-2) && std::abs(yaw) < 90.01 && tilt(r.view) < 1e-6 && r.view.up[1] > 0.f,
              "level: on a tilted head the same limits are met on the head's own axes, the horizon still level");
    }
    {
        // The head turns away from a look left where it was: past 90 degrees it takes the look along.
        Run r = level();
        r.step();
        bool kept = true;
        for (int turn = 2; turn <= 150; turn += 2) {
            r.face(turn, 0, 0);
            r.step();
            kept = kept && near(r.view.forward, {-std::sin(rad((std::max)(0, turn - 90))), 0, -std::cos(rad((std::max)(0, turn - 90)))}, 1e-4);
        }
        check(kept && near(r.view.forward, {-.8660254, 0, -.5}, 1e-4), "level: a head turning away takes the look with it at the limit (150 degrees: heading 60)");
    }
    {
        // Limits of 180 and 90 are no limits: with head tracking the look goes round and round (11 radians are a turn
        // and three quarters, less a hair), and level, nothing the head does takes the look along.
        Run r;
        r.settings.yawLimit = 180.f;
        r.settings.pitchLimit = 90.f;
        push(r, 500.f, 0.f);
        const double round = std::remainder(11., 2. * pi);
        const bool goesRound = near(r.view.forward, {-std::sin(round), 0, -std::cos(round)}, 1e-4) && near(r.view.forward, {.9999902, 0, -.0044257}, 1e-4);
        Run free = level();
        free.settings.yawLimit = 180.f;
        free.settings.pitchLimit = 90.f;
        free.step(100.f, -100.f);
        const auto began = free.view;
        double moved = 0.;
        for (int turn = 5; turn <= 720; turn += 5) {
            free.face(turn, turn * .5, turn * .25);
            free.step();
            moved = (std::max)(moved, (std::max)(between(free.view.forward, began.forward), between(free.view.up, began.up)));
        }
        check(goesRound && under(moved, 1e-3), "limits of 180 and 90 degrees are none: the look goes all the way round, and level no head takes it along");
    }
    {
        // A flick of the mouse far past the limit ends at the limit, not round the other side.
        Run r = level();
        r.step();
        r.step(2500.f, 0.f);  // 5.5 radians: 315 degrees
        check(near(r.view.forward, {-1, 0, 0}, 1e-4), "level: one flick of 315 degrees ends at the limit on the side it went");
    }
    {
        // The same with a limit so nearly all the way round that what is shut off behind the head is narrower than a
        // flick's own steps: walked slowly up to the limit and then flicked, the look stays on the side it came from, in
        // either mode and on either side.
        bool stays = true;
        double worst = 0.;
        for (const bool tracking : {false, true})
            for (const float limit : {170.f, 175.f, 179.f})
                for (const float side : {1.f, -1.f}) {
                    Run r;
                    r.settings.headTracking = tracking;
                    r.settings.yawLimit = limit;
                    r.step();
                    for (int frame = 0; frame < 700; ++frame) r.step(5.f * side, 0.f);  // 3500 counts: 7.7 radians
                    onHead(r.view.forward, left, above, ahead, yaw, pitch);
                    stays = stays && near(yaw, limit * side, 1e-3);
                    for (const float flick : {20.f, 60.f, 113.f, 400.f, 1000.f, 5000.f}) {
                        Run f = r;
                        f.step(flick * side, 0.f);
                        onHead(f.view.forward, left, above, ahead, yaw, pitch);
                        worst = (std::max)(worst, std::abs(yaw - limit * side));
                    }
                }
        check(stays && under(worst, 1e-3),
              "with a yaw limit of 170, 175 or 179 degrees a flick at the limit stays there: it does not come out on the other side of the head");
    }
}

void offsets() {
    for (const bool tracking : {true, false}) {
        Run r;
        r.settings.headTracking = tracking;
        r.settings.eyeSide = 3.f;
        r.settings.eyeUp = 4.f;
        r.settings.eyeForward = 5.f;
        r.head.place = {10.f, 1.6f, 20.f};
        r.step();
        bool ok = near(r.view.eye, {9.97, 1.64, 19.95});
        // Lying on its right ear: its right is down, its crown to the world's -X.
        r.face(0, 0, 90);
        r.step();
        ok = ok && near(r.view.eye, {9.96, 1.57, 19.95});
        // Tipped right back, face to the sky: its crown to the world's +Z, its face up.
        r.face(0, 90, 0);
        r.step();
        ok = ok && near(r.view.eye, {9.97, 1.65, 20.04});
        r.face(35, -20, 15);
        r.step();
        ok = ok && near(r.view.eye, V{10, 1.6, 20} + carried(left, 35, -20, 15) * -.03 + carried(above, 35, -20, 15) * .04 + carried(ahead, 35, -20, 15) * .05);
        check(ok, tracking ? "head tracking: the eye's centimetres go along the head's own right, crown and face, however it is turned"
                           : "level: the eye's centimetres go along the head's own axes just the same");
    }
}

void eyeballs() {
    Run r;
    r.head.place = {0.f, 1.6f, 0.f};
    r.head.hasEyes = true;
    r.head.eyes = {.01f, 1.66f, -.09f};
    r.step();
    bool ok = near(r.view.eye, {.01, 1.66, -.09});
    r.settings.eyeForward = 2.f;
    r.settings.eyeUp = -1.f;
    r.step();
    ok = ok && near(r.view.eye, {.01, 1.65, -.11});
    r.face(0, 0, 90);
    r.step();
    ok = ok && near(r.view.eye, {.02, 1.66, -.11});
    r.head.hasEyes = false;
    r.step();
    check(ok && near(r.view.eye, {.01, 1.6, -.02}), "the middle between the eyeballs is the eye when the rig has it, the centimetres on top, in the head's axes");

    // The same point given once, as where it sits from the joint in the head's own axes at rest (a model's: +X to its
    // left, +Y up, -Z out through its face): 1 cm to its left, 6 cm up and 9 cm forward.
    for (const bool tracking : {true, false}) {
        Run j;
        j.settings.headTracking = tracking;
        j.settings.smooth = .3f;
        j.head.place = {2.f, 1.6f, -3.f};
        j.head.eyeFromJoint = {.01f, .06f, -.09f};
        j.step();
        bool carriedWith = near(j.view.eye, {2.01, 1.66, -3.09});
        // Lying on its right ear: its left is up, its crown to the world's -X.
        j.face(0, 0, 90);
        j.step();
        carriedWith = carriedWith && near(j.view.eye, {1.94, 1.61, -3.09});
        j.face(35, -20, 15);
        j.head.place = {5.f, 1.2f, 4.f};
        j.step();
        const V rigEye = V{5, 1.2, 4} + carried(left, 35, -20, 15) * .01 + carried(above, 35, -20, 15) * .06 + carried(ahead, 35, -20, 15) * .09;
        carriedWith = carriedWith && near(j.view.eye, rigEye);
        // The centimetres go on top of it, and the drawn middle, when given, takes its place.
        j.settings.eyeSide = 3.f;
        j.settings.eyeUp = 4.f;
        j.settings.eyeForward = 5.f;
        j.step();
        carriedWith = carriedWith && near(j.view.eye, rigEye + carried(left, 35, -20, 15) * -.03 + carried(above, 35, -20, 15) * .04 + carried(ahead, 35, -20, 15) * .05);
        j.settings.eyeSide = j.settings.eyeUp = j.settings.eyeForward = 0.f;
        j.head.hasEyes = true;
        j.head.eyes = {5.5f, 1.3f, 4.5f};
        j.step();
        check(carriedWith && near(j.view.eye, {5.5, 1.3, 4.5}),
              tracking ? "head tracking: an eye point given from the joint in the head's own axes is carried by the head's turn as it is, never eased"
                       : "level: the same");
    }
}

void mouse() {
    const auto after = [](float sensitivity, bool invert, float right, float down) {
        Run r;
        r.settings.sensitivity = sensitivity;
        r.settings.invertY = invert;
        r.step(right, down);
        return r.view.forward;
    };
    check(near(after(1.f, false, 100.f, 0.f), {-.2182296, 0, -.9758974}), "sensitivity 1: 100 counts turn 0.22 radians, the free camera's 0.0022 a count");
    check(near(after(2.f, false, 100.f, 0.f), {-.4259395, 0, -.9047516}) && near(after(.5f, false, 100.f, 0.f), {-.1097783, 0, -.9939561}),
          "sensitivity 2 turns twice as far, 0.5 half as far");
    check(near(after(1.f, false, 0.f, 100.f), {0, -.2182296, -.9758974}) && near(after(1.f, false, 0.f, -100.f), {0, .2182296, -.9758974}),
          "the mouse pulled back looks down, pushed away looks up");
    check(near(after(1.f, true, 0.f, 100.f), {0, .2182296, -.9758974}) && near(after(1.f, true, 100.f, 0.f), {-.2182296, 0, -.9758974}),
          "inverted, the mouse pulled back looks up; left and right stay as they are");
    check(near(after(0.f, false, 500.f, 500.f), {0, 0, -1}), "sensitivity 0: the mouse does not look");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    check(near(after(nan, false, 100.f, 0.f), {-.2182296, 0, -.9758974}) && near(after(-3.f, false, 100.f, 0.f), {0, 0, -1}) &&
              near(after(1000.f, false, 10.f, 0.f), {-.2182296, 0, -.9758974}),
          "a sensitivity that is not a number counts as 1, one below 0 as 0, one above 10 as 10");
    Run l = level();
    l.settings.sensitivity = 2.f;
    l.settings.invertY = true;
    l.step(50.f, 100.f);
    check(near(l.view.forward, {-std::sin(.22) * std::cos(.44), std::sin(.44), -std::cos(.22) * std::cos(.44)}), "level: the same sensitivity and invert");
}

void recentres() {
    Run r;
    r.face(40, 10, 0);
    r.step(300.f, -200.f);
    const bool away = between(of(r.view.forward), carried(ahead, 40, 10, 0)) > 30.;
    pov::recentre(r.state);
    r.step();
    check(away && near(r.view.forward, carried(ahead, 40, 10, 0)) && near(r.view.up, carried(above, 40, 10, 0)) && r.state.yaw == 0.f && r.state.pitch == 0.f,
          "head tracking: recentre puts the look back to the head's straight ahead");
    Run l = level();
    l.step();
    l.face(70, 0, 0);
    l.step(-300.f, 150.f);
    const bool off = between(of(l.view.forward), carried(ahead, 70, 0, 0)) > 30.;
    pov::recentre(l.state);
    l.step();
    bool ok = off && near(l.view.forward, {-.9396926, 0, -.3420201}) && near(l.view.up, {0, 1, 0});
    l.face(0, 25, 30);
    l.step(200.f, 200.f);
    pov::recentre(l.state);
    l.step();
    check(ok && near(l.view.forward, {0, .4226183, -.9063078}) && near(l.view.up, {0, .9063078, .4226183}),
          "level: recentre faces the way the head does now (heading 70; then 25 degrees up), the horizon level");
}

void floors() {
    Run r;
    r.head.place = {1.f, .02f, 2.f};
    r.head.hasFloor = true;
    r.head.floor = 0.f;
    r.step();
    bool ok = near(r.view.eye, {1, .05, 2});
    r.settings.floorMargin = 12.f;
    r.step();
    ok = ok && near(r.view.eye, {1, .12, 2});
    r.head.place = {1.f, .5f, 2.f};
    r.step();
    ok = ok && near(r.view.eye, {1, .5, 2});
    r.head.floor = 10.f;
    r.settings.floorMargin = 5.f;
    r.step();
    check(ok && near(r.view.eye, {1, 10.05, 2}), "the eye is kept 5 cm (or the margin set) above the floor, and left alone above that");
    r.head.place = {1.f, .02f, 2.f};
    r.head.floor = 0.f;
    r.settings.aboveFloor = false;
    r.step();
    ok = near(r.view.eye, {1, .02, 2});
    r.settings.aboveFloor = true;
    r.head.hasFloor = false;
    r.step();
    check(ok && near(r.view.eye, {1, .02, 2}), "switched off, or in a scene without a floor, the eye goes where the head is");
    // The eye's centimetres count before the floor does: an eye set 10 cm down from a head 12 cm up is lifted.
    Run low = level();
    low.head.place = {0.f, .12f, 0.f};
    low.head.hasFloor = true;
    low.settings.eyeUp = -10.f;
    low.step();
    check(near(low.view.eye, {0, .05, 0}), "an eye set below the head is kept above the floor too");
}

// A head that jumps 60 degrees and stays: how far the view still has to go after `seconds`, at `fps` frames a second.
double leftAfter(float smooth, int fps, double seconds) {
    Run r;
    r.settings.smooth = smooth;
    r.step(0.f, 0.f, 1.f / fps);
    r.face(60, 0, 0);
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds * fps)); ++frame) r.step(0.f, 0.f, 1.f / fps);
    return between(of(r.view.forward), carried(ahead, 60, 0, 0));
}
// A head turning steadily: how far the view trails it after `seconds`.
double lagAfter(float smooth, int fps, double rate, double seconds) {
    Run r;
    r.settings.smooth = smooth;
    r.step(0.f, 0.f, 1.f / fps);
    const int frames = static_cast<int>(std::lround(seconds * fps));
    for (int frame = 1; frame <= frames; ++frame) {
        r.face(rate * frame / fps, 0, 0);
        r.step(0.f, 0.f, 1.f / fps);
    }
    return between(of(r.view.forward), carried(ahead, rate * seconds, 0, 0));
}

void smoothing() {
    // Half a second at a fifth of a second's easing leaves e^-2.5 of 60 degrees: 4.9251.
    const double at30 = leftAfter(.2f, 30, .5), at60 = leftAfter(.2f, 60, .5), at144 = leftAfter(.2f, 144, .5);
    std::printf("        left after 0.5 s: %.4f, %.4f, %.4f degrees at 30, 60 and 144 frames a second\n", at30, at60, at144);
    check(near(at30, 4.9251, .01) && near(at60, 4.9251, .01) && near(at144, 4.9251, .01),
          "eased over 0.2 s, a head's jump of 60 degrees has 4.925 left after half a second at 30, 60 and 144 frames a second");
    check(leftAfter(.2f, 60, .1) > leftAfter(.2f, 60, .2) && leftAfter(.2f, 60, .2) > leftAfter(.2f, 60, 1.) && under(leftAfter(.2f, 60, 4.), .01),
          "the eased turn closes on the head's and arrives");
    check(under(leftAfter(0.f, 60, 1. / 60.), 1e-4), "not eased, the view is on the head's turn the same frame");
    Run fresh;
    fresh.settings.smooth = .5f;
    fresh.face(60, 20, 10);
    fresh.step();
    check(near(fresh.view.forward, carried(ahead, 60, 20, 10)) && near(fresh.view.up, carried(above, 60, 20, 10)),
          "eased, the first frame of all is on the head's turn: there is nothing to ease from");
    // Trailing a head that turns at 90 degrees a second by 0.15 s is 13.5 degrees. A frame's own length shows as half
    // a frame's turn at most (1.5 degrees at 30 frames a second).
    const double lag30 = lagAfter(.15f, 30, 90., 2.), lag60 = lagAfter(.15f, 60, 90., 2.), lag144 = lagAfter(.15f, 144, 90., 2.);
    std::printf("        trailing a steady turn: %.3f, %.3f, %.3f degrees at 30, 60 and 144 frames a second\n", lag30, lag60, lag144);
    check(std::abs(lag30 - lag60) < 1.5 && std::abs(lag30 - lag144) < 1.5 && std::abs(lag60 - lag144) < 1.5 && near(lag144, 13.5, .5) && near(lag30, 13.5, 1.5),
          "following a steady turn it trails by the same 13.5 degrees, to within half a frame's turn, at each frame rate");
    // Only the turn is eased: the eye is exactly on the head the frame the head moves.
    Run r;
    r.settings.smooth = .5f;
    r.settings.eyeForward = 10.f;
    r.step();
    r.face(60, 0, 0);
    r.head.place = {3.f, 1.f, -4.f};
    r.step();
    check(near(r.view.eye, V{3, 1, -4} + carried(ahead, 60, 0, 0) * .1) && between(of(r.view.forward), carried(ahead, 60, 0, 0)) > 55.,
          "easing never touches the eye: it is on the moved head at once while the view is still turning");
    // Half a second is the longest: e^-1 of 60 degrees is left after it, 22.07, whatever longer is asked for. A head
    // spinning at 300 degrees a second is then 150 degrees ahead of the eased turn at most (147.5 once a frame's own 5
    // degrees are taken: 5 / (e^(1/30) - 1)), short of the half turn past which the short way round to it would be
    // backwards: the view goes round with it and never turns back.
    check(near(leftAfter(5.f, 60, .5), 22.0728, .01) && near(leftAfter(.5f, 60, .5), 22.0728, .01) && pov::smoothRange.high == .5f,
          "easing is over half a second at the longest: asked for 5 s, a jump of 60 degrees has 22.07 left after half a second");
    Run spin;
    spin.settings.smooth = 5.f;
    spin.step();
    int back = 0;
    double round = 0., was = 0.;
    for (int frame = 1; frame <= 300; ++frame) {
        spin.face(5. * frame, 0, 0);
        spin.step();
        const double by = std::remainder(heading(spin.view) - was, 360.);
        if (by < -1e-3) ++back;
        round += by;
        was = heading(spin.view);
    }
    std::printf("        eased as long as may be, under a head spinning at 300 degrees a second for 5 s: round by %.1f of 1500 degrees, back %d times\n", round, back);
    check(back == 0 && near(round, 1500. - 5. / (std::exp(1. / 30.) - 1.), .1),
          "and a head spinning at 300 degrees a second is followed round, 147.5 degrees behind, never backwards");
}

// A head that cuts: the turn it has is taken at once, not eased from the old.
void cuts() {
    Run r;
    r.settings.smooth = .3f;
    r.step(100.f, 0.f);  // the look 0.22 radians to the right
    r.face(150, 0, 0);
    Run eased = r;
    eased.step();
    pov::cut(r.state);
    r.step();
    const bool atOnce = near(r.view.forward, {-std::sin(rad(150) + .22), 0, -std::cos(rad(150) + .22)}) && near(r.state.yaw, .22, 1e-6) && r.state.pitch == 0.f;
    // Only the once: the head turning on is eased again, e^(-1/18) of its 30 degrees left after a frame.
    r.face(180, 0, 0);
    r.step();
    check(atOnce && between(of(eased.view.forward), carried(ahead, 150, 0, 0)) > 100. && !r.state.cut &&
              near(between(of(r.view.forward), V{-std::sin(rad(180) + .22), 0, -std::cos(rad(180) + .22)}), 30. * std::exp(-1. / 18.), .01),
          "head tracking: after a cut the view is on the head's new turn the same frame, the look kept, and eases again from there");
    // Level, the look is the player's own in the world: a cut leaves it where it is, even one that turns with the head.
    Run l = level();
    l.settings.smooth = .3f;
    l.settings.turnWithHead = true;
    l.settings.yawLimit = 180.f;
    l.settings.pitchLimit = 90.f;
    l.step(100.f, -50.f);
    const auto before = l.view;
    l.face(150, 20, 10);
    l.head.place = {1.f, 2.f, 3.f};
    Run turning = l;
    turning.step();
    pov::cut(l.state);
    l.step();
    check(between(l.view.forward, before.forward) < 1e-3 && between(l.view.up, before.up) < 1e-3 && near(l.view.eye, {1, 2, 3}) &&
              between(turning.view.forward, before.forward) > 5.,
          "level: a cut moves the eye and leaves the look, which a head that only turned would have taken round with it");
}

// The largest change of a view's forward and of its up from one frame to the next over a run, degrees, and whether up
// ever pointed below the horizon.
struct Changes {
    double forward = 0., up = 0.;
    bool upright = true, whole = true;
    Vec3 lastForward{}, lastUp{};
    bool begun = false;
    void take(const pov::View& v) {
        if (begun) {
            forward = (std::max)(forward, between(v.forward, lastForward));
            up = (std::max)(up, between(v.up, lastUp));
        }
        upright = upright && v.up[1] >= 0.f;
        whole = whole && finite(v) && std::abs(length(v.forward) - 1.) < 1e-5 && std::abs(length(v.up) - 1.) < 1e-5 && std::abs(dot(of(v.forward), of(v.up))) < 1e-5;
        lastForward = v.forward;
        lastUp = v.up;
        begun = true;
    }
};
// A head turned right round twice about one of its axes, `step` degrees a frame, `fps` frames a second. With `signs`,
// every other frame is given the same turn as its negative quaternion.
Changes sweep(Run& r, V axis, double step, bool signs = false, int fps = 60) {
    Changes c;
    c.take(r.view);
    for (int frame = 1; frame * step <= 720.; ++frame) {
        r.head.turn = about(axis, frame * step);
        if (signs && frame % 2)
            for (auto& part : r.head.turn) part = -part;
        r.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        c.take(r.view);
    }
    return c;
}

void continuity() {
    const V pitch{1, 0, 0}, yaw{0, 1, 0}, roll{0, 0, 1};
    const char* const names[] = {"pitch", "yaw", "roll"};
    const V axes[] = {pitch, yaw, roll};
    // Head tracking, the look 25 degrees right and 15 up of the head, the head going round 2 degrees a frame: neither
    // forward nor up ever moves more than those 2 degrees in a frame, and the view does go round with it.
    bool smoothly = true, moves = true, eased = true, eitherSign = true, whole = true;
    for (int a = 0; a < 3; ++a) {
        Run r;
        r.step(200.f, -120.f);
        const auto plain = sweep(r, axes[a], 2.);
        std::printf("        head tracking, %s: forward %.4f, up %.4f degrees a frame at most\n", names[a], plain.forward, plain.up);
        smoothly = smoothly && under(plain.forward, 2.01) && under(plain.up, 2.01);
        moves = moves && (std::max)(plain.forward, plain.up) > 1.9 &&
                near(r.view.forward, {-std::sin(.44) * std::cos(.264), std::sin(.264), -std::cos(.44) * std::cos(.264)}, 1e-4);
        whole = whole && plain.whole;
        Run e;
        e.settings.smooth = .1f;
        e.step(200.f, -120.f);
        const auto easedTurn = sweep(e, axes[a], 2.);
        eased = eased && under(easedTurn.forward, 2.01) && under(easedTurn.up, 2.01) && easedTurn.whole;
        Run s;
        s.settings.smooth = .1f;
        s.step(200.f, -120.f);
        const auto flipped = sweep(s, axes[a], 2., true);
        eitherSign = eitherSign && near(flipped.forward, easedTurn.forward, 1e-3) && near(flipped.up, easedTurn.up, 1e-3) &&
                     between(s.view.forward, e.view.forward) < 1e-3;
    }
    check(smoothly && whole,
          "head tracking: a head going right round twice in pitch, in yaw and in roll never moves forward or up more than its own 2 degrees a frame");
    check(moves, "and the view goes round with it, back to where it began");
    check(eased, "the same with the head's turn eased");
    check(eitherSign, "and with every other turn given as its negative quaternion: the same views");

    // Level. In yaw the look is taken along at the limit; in roll it is not touched at all.
    Run y = level();
    y.step();
    const auto round = sweep(y, yaw, 2.);
    std::printf("        level, yaw: forward %.4f, up %.4f degrees a frame at most\n", round.forward, round.up);
    check(under(round.forward, 2.01) && under(round.up, .001) && round.upright && round.whole && near(y.view.forward, {1, 0, 0}, 1e-4),
          "level: a head going right round in yaw takes the look along smoothly, upright throughout");
    Run t = level();
    t.step();
    const auto rolled = sweep(t, roll, 2.);
    Run side = level();
    side.step(620.f, 0.f);  // 78 degrees to the right, where a rolling head's limits come past
    const auto dragged = sweep(side, roll, 2.);
    std::printf("        level, roll: forward %.4f, up %.4f straight ahead; %.4f, %.4f looking 78 degrees aside\n", rolled.forward, rolled.up, dragged.forward,
                dragged.up);
    check(under(rolled.forward, .001) && under(rolled.up, .001) && under(dragged.forward, 2.01) && under(dragged.up, 2.01) && dragged.upright && dragged.whole,
          "level: a head rolling right round leaves a look ahead alone, and moves a look at its limits no faster than it rolls");
    // In pitch a level look cannot follow over the top without turning half round: it is turned there at two turns a
    // second (12 degrees a frame at 60, 24 at 30, 5 at 144), never in one frame, and never upside down. The head goes
    // over at the same 120 degrees a second each time. (What a look does on the way is in `over` below.)
    Run p = level();
    p.step();
    const auto over = sweep(p, pitch, 2.);
    Run p30 = level();
    p30.step(0.f, 0.f, 1.f / 30.f);
    const auto over30 = sweep(p30, pitch, 4., false, 30);
    Run p144 = level();
    p144.step(0.f, 0.f, 1.f / 144.f);
    const auto over144 = sweep(p144, pitch, 120. / 144., false, 144);
    std::printf("        level, pitch: forward %.4f, up %.4f degrees a frame at most at 60 frames a second; %.4f, %.4f at 30; %.4f, %.4f at 144\n",
                over.forward, over.up, over30.forward, over30.up, over144.forward, over144.up);
    check(over.upright && over.whole && over30.upright && over30.whole && over144.upright && over144.whole,
          "level: a head going right over in pitch never turns the view upside down");
    check(under(over.forward, 12.01) && under(over.up, 12.01) && under(over30.forward, 24.01) && under(over30.up, 24.01) &&
              under(over144.forward, 5.01) && under(over144.up, 5.01) && over.up > 11.9 && over30.up > 23.9 && over144.up > 4.9,
          "and the view comes round at two turns a second at any frame rate: 12 degrees a frame at 60, 24 at 30, 5 at 144, never half a turn in one");
    double headYaw = 0., headPitch = 0.;
    onHead(p.view.forward, left, above, ahead, headYaw, headPitch);
    check(std::abs(headYaw) < 90.01 && std::abs(headPitch) < 60.01 && tilt(p.view) < 1e-6, "and ends within the limits of the head, level");
}

// A level look under a head that goes over the top of it. `at` gives the head's turn for each frame; the look is left
// to the head throughout.
struct Under {
    Changes changes;
    double turnedRight = 0., turnedLeft = 0.;  // how far the view's heading went round each way, degrees
    pov::View view;
};
template <typename At>
Under beneath(Run r, int frames, int fps, At at) {
    Under u;
    u.changes.take(r.view);
    for (int frame = 1; frame <= frames; ++frame) {
        r.head.turn = at(static_cast<double>(frame) / fps);
        const double was = heading(r.view);
        r.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        const double by = std::remainder(heading(r.view) - was, 360.);
        (by > 0. ? u.turnedRight : u.turnedLeft) += std::abs(by);
        u.changes.take(r.view);
    }
    u.view = r.view;
    return u;
}

void over() {
    // A head folding forward at 60 degrees a second, to `far` degrees in all, and after a second there coming back up;
    // `tilted` and `turned` are how far off true it is, degrees. With the limits as made the look is pressed down by
    // the head's upper limit, 60 degrees above where the head faces: straight down at a fold of 150.
    const auto fold = [](double far, double tilted, double turned) {
        return [=](double seconds) {
            const double down = far / 60., at = seconds < down ? seconds * 60. : seconds < down + 1. ? far : (std::max)(0., far - (seconds - down - 1.) * 60.);
            return headTurn(turned, -at, tilted);
        };
    };
    const auto begun = [](int fps) {
        Run r = level();
        r.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        return r;
    };
    // To 165 degrees the limit has gone 15 degrees beyond straight down: the look is turned round to face the way the
    // head does, a heading of 180, on the limit 75 degrees down - half a turn, once. Back upright, the head's lower
    // limit has pressed it down through the vertical again and it is turned back: ahead, 60 degrees down.
    bool bottom = true, upright = true, once = true, rate = true, rightWay = true;
    for (const int fps : {30, 60, 144}) {
        const auto down = beneath(begun(fps), static_cast<int>(std::lround((165. / 60. + .9) * fps)), fps, fold(165, 0, 0));
        const auto back = beneath(begun(fps), static_cast<int>(std::lround((2 * 165. / 60. + 2.) * fps)), fps, fold(165, 0, 0));
        std::printf("        folded to 165 degrees at %d frames a second: heading %.3f, pitch %.3f, turned %.2f right and %.2f left; upright again %.3f, %.3f; "
                    "up %.3f degrees a frame at most\n",
                    fps, heading(down.view), pitchOf(down.view), down.turnedRight, down.turnedLeft, heading(back.view), pitchOf(back.view), back.changes.up);
        bottom = bottom && near(apart(heading(down.view), 180.), 0., .02) && near(pitchOf(down.view), -75., .02);
        upright = upright && near(apart(heading(back.view), 0.), 0., .02) && near(pitchOf(back.view), -60., .02);
        once = once && near(down.turnedRight, 180., .05) && under(down.turnedLeft, .05) && near(back.turnedRight, 360., .5) && under(back.turnedLeft, .5);
        rate = rate && under(back.changes.up, 720. / fps + .02) && under(back.changes.forward, 720. / fps + .02);
        rightWay = rightWay && back.changes.upright && back.changes.whole;
    }
    check(bottom, "level: under a head folded over to 165 degrees the look is turned round to the head's side, heading 180 and 75 degrees down, at 30, 60 and 144 frames a second alike");
    check(upright, "and back upright it is turned back to face ahead, 60 degrees down, at each frame rate alike");
    check(once && rate && rightWay, "each time once, half round to the right and no more, at two turns a second, never upside down");
    // A hair off true either way - tilted a hundredth of a degree, turned a thousandth - it goes round the same way and
    // to the same place: the hair does not pick. (On its way down to the vertical the look follows the limit a hair to
    // one side of it, which is a few degrees of heading by the time it is within a degree or two.)
    bool same = true;
    for (const auto& off : {std::pair{.01, 0.}, std::pair{-.01, 0.}, std::pair{0., .001}, std::pair{0., -.001}}) {
        const auto down = beneath(begun(60), 219, 60, fold(165, off.first, off.second));
        same = same && near(apart(heading(down.view), 180.), 0., .1) && near(pitchOf(down.view), -75., .02) && down.turnedRight > 179. && under(down.turnedRight, 186.) &&
               under(down.turnedLeft, 6.);
    }
    check(same, "a head a hair off true to either side turns the look round the same way, to the same place");
    // Folded right over, to 180 degrees, the limit is 30 degrees beyond straight down and the look comes away from the
    // vertical as it comes round, to arrive on it: heading 180 and 60 degrees down, at each frame rate alike.
    bool rightOver = true;
    for (const int fps : {30, 60, 144}) {
        const auto down = beneath(begun(fps), static_cast<int>(std::lround(3.9 * fps)), fps, fold(180, 0, 0));
        rightOver = rightOver && near(apart(heading(down.view), 180.), 0., .02) && near(pitchOf(down.view), -60., .02) && near(down.turnedRight, 180., .05) &&
                    under(down.turnedLeft, .05) && under(down.changes.up, 720. / fps + .02) && under(down.changes.forward, 720. / fps + .02) && down.changes.upright;
    }
    check(rightOver, "under a head folded right over to 180 degrees it is turned round the same, on to the limit 60 degrees down");
    // To 162 degrees, 12 beyond: turned round as well, to 78 degrees down.
    const auto to162 = beneath(begun(60), 222, 60, fold(162, 0, 0));
    check(near(apart(heading(to162.view), 180.), 0., .02) && near(pitchOf(to162.view), -78., .02) && near(to162.turnedRight, 180., .05),
          "and under one folded to 162 degrees, with the limit 12 degrees beyond straight down");
    // Short of that nothing is turned: at 155 degrees, 5 beyond straight down, the look rests a degree short of it
    // with the heading it had, and the picture never turns at all.
    const auto short155 = beneath(begun(60), 215, 60, fold(155, 0, 0));
    const auto short155Back = beneath(begun(60), 430, 60, fold(155, 0, 0));
    check(near(apart(heading(short155.view), 0.), 0., .01) && near(pitchOf(short155.view), -89., .01) && under(short155Back.turnedRight + short155Back.turnedLeft, .01) &&
              under(short155Back.changes.up, 1.001) && near(pitchOf(short155Back.view), -60., .01),
          "under a head folded to 155 degrees the look rests straight down as it is: no turn of the picture, there or back");
    // Resting there, past the limit, the look is still the player's to move - but no further past it. Pulled up on
    // the side it is on, away from the limit, it stays; turned half round to the head's side, it turns.
    Run resting = begun(60);
    for (int frame = 1; frame <= 180; ++frame) {
        resting.face(0, -(std::min)(frame, 155), 0);
        resting.step();
    }
    resting.step(0.f, -500.f);
    bool players = near(apart(heading(resting.view), 0.), 0., .01) && near(pitchOf(resting.view), -89., .01);
    for (int frame = 0; frame < 4; ++frame) resting.step(357.f, 0.f);  // 1428 counts: half a turn
    players = players && near(apart(heading(resting.view), 180.), 0., .1) && near(pitchOf(resting.view), -89., .01);
    // (Turned back again towards the side it came from it would go further past the limit: that turn is not taken.)
    Run turnedBack = resting;
    turnedBack.step(-357.f, 0.f);
    players = players && near(apart(heading(turnedBack.view), 180.), 0., .1);
    // There the limits allow it from 85 degrees down to 35 up (60 either side of where the head faces, 25 down): it
    // comes up freely, 63 degrees for 500 counts, and pushed down again stops dead on the limit it came in by.
    resting.step(0.f, -500.f);
    players = players && near(apart(heading(resting.view), 180.), 0., .1) && near(pitchOf(resting.view), -89. + deg(1.1), .02);
    for (int frame = 0; frame < 4; ++frame) resting.step(0.f, 500.f);
    check(players && near(apart(heading(resting.view), 180.), 0., .1) && near(pitchOf(resting.view), -85., .02),
          "a look resting past the limit is the player's to turn and to bring back within it, not to take further past");

    // A head lying on its right side, facing -Z, that rolls over its back at 60 degrees a second (about its body, the
    // world's X) and then rocks 2.5 degrees either way. Its limit to the right pushes the look up to the sky: straight
    // up when it has rolled 180 degrees, on to its other side.
    const auto roll = [](double far) {
        return [=](double seconds) {
            const double over = far / 60., at = seconds < over ? seconds * 60. : far + (seconds < over + .5 ? 0. : 2.5 * std::sin((seconds - over - .5) * 12.));
            return then(about({0, 0, 1}, 90), about({1, 0, 0}, at));
        };
    };
    const auto lain = [](int fps) {
        Run r = level();
        r.face(0, 0, 90);
        r.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        return r;
    };
    // What becomes of a direction of that head at rest when it has rolled so far.
    const auto rolledBy = [](V v, double degrees) { return turned(carried(v, 0, 0, 90), {1, 0, 0}, degrees); };
    // Rolled 178 or 185 degrees and rocking there, the sky stays as it is overhead: the look is raised by what the head
    // rolls and no more, and its heading never changes.
    bool still = true;
    for (const double far : {178., 185.}) {
        const auto rocked = beneath(lain(60), static_cast<int>(far) + 150, 60, roll(far));
        std::printf("        rolled over %.0f degrees and rocking: heading %.3f, pitch %.3f, up %.3f degrees a frame at most\n", far, heading(rocked.view), pitchOf(rocked.view),
                    rocked.changes.up);
        still = still && under(rocked.turnedRight + rocked.turnedLeft, .01) && under(rocked.changes.up, 1.001) && under(rocked.changes.forward, 1.001) &&
                pitchOf(rocked.view) > 87.9 && rocked.changes.upright;
    }
    check(still, "level: a head on its side that rolls over to 178 or 185 degrees and rocks there raises the look to the sky and spins nothing");
    // Rolled 200 degrees, 20 beyond: turned round once to the head's side, heading 180, and then on the limit, which
    // the rocking leaves 22.5 degrees beyond straight up at its furthest.
    bool rolled = true;
    for (const int fps : {30, 60, 144}) {
        const auto far = beneath(lain(fps), static_cast<int>(std::lround((200. / 60. + 2.5) * fps)), fps, roll(200));
        std::printf("        rolled over 200 degrees at %d frames a second: heading %.3f, pitch %.3f, turned %.2f right and %.2f left\n", fps, heading(far.view),
                    pitchOf(far.view), far.turnedRight, far.turnedLeft);
        rolled = rolled && near(apart(heading(far.view), 180.), 0., .02) && near(pitchOf(far.view), 67.5, .05) && near(far.turnedRight, 180., .05) && under(far.turnedLeft, .05) &&
                 under(far.changes.up, 720. / fps + .02) && far.changes.upright;
    }
    check(rolled, "rolled over 200 degrees it is turned round to the head's side once, and ends on the limit at 30, 60 and 144 frames a second alike");

    // The same head rolling under a look 6 degrees off straight up towards its crown (the world's -X): its limit sweeps
    // past that look sideways, which to follow it would have to turn a quarter round for 6 degrees of the head's roll.
    // It is left where it is instead, resting past the limit, until the limit is too far beyond straight up to rest
    // under: then it is turned round to the head's side like any other.
    Run aside = level();
    aside.face(0, 90, 90);
    pov::startFrom(aside.state, {{0.f, 0.f, 0.f}, {-.1045285f, .9945219f, 0.f}, {0.f, 1.f, 0.f}}, 0.f);
    aside.step();
    const bool placed = near(apart(heading(aside.view), 90.), 0., .01) && near(pitchOf(aside.view), 84., .01);
    const auto swept = beneath(aside, 96, 60, [](double seconds) { return then(about({0, 0, 1}, 90), about({1, 0, 0}, 90. + seconds * 60.)); });
    // 8.5 degrees past, more than a look 6 degrees from the vertical may rest by (7): it has been raised to where it
    // may - 3 degrees from the vertical, where 8.5 is allowed - and is still not turned.
    const auto raised = beneath(aside, 150, 60, [](double seconds) { return then(about({0, 0, 1}, 90), about({1, 0, 0}, (std::min)(90. + seconds * 60., 188.5))); });
    const auto beyond = beneath(aside, 150, 60, [](double seconds) { return then(about({0, 0, 1}, 90), about({1, 0, 0}, (std::min)(90. + seconds * 60., 205.))); });
    std::printf("        a limit sweeping sideways past a look 6 degrees off straight up: moved %.4f degrees while it went 6 degrees past; 25 degrees past, heading %.3f, "
                "pitch %.3f\n",
                (std::max)(swept.changes.forward, swept.changes.up), heading(beyond.view), pitchOf(beyond.view));
    std::printf("        8.5 degrees past: heading %.3f, pitch %.3f, %.3f degrees a frame at most\n", heading(raised.view), pitchOf(raised.view), raised.changes.forward);
    check(placed && under(swept.changes.forward, 1e-3) && under(swept.changes.up, 1e-3), "a limit that sweeps sideways past a look close to straight up leaves it where it is");
    check(near(apart(heading(raised.view), 90.), 0., .01) && near(pitchOf(raised.view), 87., .1) && under(raised.changes.forward, 3.001) && under(raised.changes.up, 3.001),
          "past what it may rest by, the look is raised towards the vertical to where it may, no faster than 3 times the head, and still not turned");
    check(near(apart(heading(beyond.view), 180.), 0., .02) && near(pitchOf(beyond.view), 65., .02) && near(beyond.turnedRight, 90., .05) && under(beyond.turnedLeft, .05) &&
              under(beyond.changes.up, 12.02) && beyond.changes.upright,
          "and it is taken round to the head's side only once the limit is 10 degrees beyond straight up");

    // A limit that sweeps past a look aslant: here one 8 degrees off straight up on a heading of 45 degrees, which the
    // limit reaches when the head has rolled 174.3 degrees. Taken along as anywhere else it would turn 5 times as fast
    // as the head rolls; raised on its own heading it keeps to the limit all the same, 1.4 times as fast: 2.83 degrees
    // off straight up when the head has rolled 178 (the angle whose tangent is tan 2 / cos 45).
    Run aslant = level();
    aslant.face(0, 90, 90);
    pov::startFrom(aslant.state, {{0.f, 0.f, 0.f}, {-.0984086f, .9902681f, -.0984086f}, {0.f, 1.f, 0.f}}, 0.f);
    aslant.step();
    bool onLimit = near(apart(heading(aslant.view), 45.), 0., .01) && near(pitchOf(aslant.view), 82., .01);
    Changes slid;
    slid.take(aslant.view);
    double headYaw = 0., headPitch = 0.;
    for (int frame = 1; frame <= 88; ++frame) {
        aslant.head.turn = then(about({0, 0, 1}, 90), about({1, 0, 0}, 90. + frame));
        aslant.step();
        slid.take(aslant.view);
        onHead(aslant.view.forward, rolledBy(left, 90. + frame), rolledBy(above, 90. + frame), rolledBy(ahead, 90. + frame), headYaw, headPitch);
        if (frame >= 85) onLimit = onLimit && near(headYaw, 90., .01);
    }
    check(onLimit && near(apart(heading(aslant.view), 45.), 0., .01) && near(pitchOf(aslant.view), 90. - deg(std::atan(std::tan(rad(2)) / std::cos(rad(45)))), .02) &&
              under(slid.up, 1.5) && under(slid.forward, 1.5),
          "a limit that sweeps aslant past a look close to straight up raises it on its own heading and keeps it on the limit");

    // A head that cuts to where the limit is 8.5 degrees beyond a look resting 6 degrees off straight up: more than it
    // may rest by there. With no turn of the head to go by, it is raised to where it may at 60 degrees a second - a
    // degree a frame - not fetched in one.
    Run cutTo = aside;
    cutTo.head.turn = then(about({0, 0, 1}, 90), about({1, 0, 0}, 188.5));
    pov::cut(cutTo.state);
    cutTo.step();
    Changes brought;
    brought.take(cutTo.view);
    for (int frame = 0; frame < 30; ++frame) {
        cutTo.step();
        brought.take(cutTo.view);
    }
    check(near(apart(heading(cutTo.view), 90.), 0., .01) && near(pitchOf(cutTo.view), 87., .1) && under(brought.forward, 1.001) && brought.forward > .999,
          "a look left further past the limit than it may rest, under a head that is still, is brought to where it may at a degree a frame");

    // A way round that meets the limits before its end stops on them, at the same place whatever the frame rate: a
    // look 14 degrees off straight up towards the crown, and a head that cuts to where the limit is 11 degrees beyond.
    // It may rest nowhere on its heading, so it is turned towards the head's side - and is within the limit again
    // some 20 degrees short of it, standing on the limit to the head's right.
    double met[3] = {};
    bool meets = true;
    int at = 0;
    for (const int fps : {30, 60, 144}) {
        Run wide = level();
        wide.face(0, 90, 90);
        pov::startFrom(wide.state, {{0.f, 0.f, 0.f}, {-.2419219f, .9702957f, 0.f}, {0.f, 1.f, 0.f}}, 0.f);
        wide.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        wide.head.turn = then(about({0, 0, 1}, 90), about({1, 0, 0}, 191));
        pov::cut(wide.state);
        for (int frame = 0; frame < fps; ++frame) wide.step(0.f, 0.f, 1.f / static_cast<float>(fps));
        onHead(wide.view.forward, rolledBy(left, 191), rolledBy(above, 191), rolledBy(ahead, 191), headYaw, headPitch);
        met[at++] = heading(wide.view);
        meets = meets && near(headYaw, 90., .01) && heading(wide.view) > 150. && heading(wide.view) < 170. && tilt(wide.view) < 1e-6;
    }
    std::printf("        a way round that meets the limit before its end: stops at a heading of %.3f, %.3f and %.3f at 30, 60 and 144 frames a second\n", met[0], met[1], met[2]);
    check(meets && near(met[0], met[1], .02) && near(met[2], met[1], .02), "a look turned round stops where its way first meets the limit, at 30, 60 and 144 frames a second alike");

    // Where taking the look along turns it no faster than the head turns, it is taken along as anywhere else: a head
    // free to look straight up, turning round under a look 80 degrees up, has it by the limit at its left all the way.
    Run turns = level();
    turns.settings.pitchLimit = 90.f;
    turns.step(0.f, -635.f);  // 1.397 radians up: 80.04 degrees
    const auto round = sweep(turns, {0, 1, 0}, 2.);
    check(near(apart(heading(turns.view), 270.), 0., .01) && near(pitchOf(turns.view), deg(1.397), .01) && under(round.up, 2.001) && under(round.forward, 2.001) && round.upright,
          "a head turning round under a look 80 degrees up takes it round at its limit, no faster than it turns itself");
}

// Level, with the look set to turn round with the head.
void turnsWithHead() {
    // A dancer spinning: a turn and a half at 180 degrees a second. The look, 0.22 radians to the right of where the
    // head faces, stays just there, so the view goes round with the head and no faster.
    Run r = level();
    r.settings.turnWithHead = true;
    r.step(100.f, 0.f);
    Changes c;
    c.take(r.view);
    for (int frame = 1; frame <= 180; ++frame) {
        r.face(3. * frame, 0, 0);
        r.step();
        c.take(r.view);
    }
    Run fixed = level();
    fixed.step(100.f, 0.f);
    for (int frame = 1; frame <= 180; ++frame) {
        fixed.face(3. * frame, 0, 0);
        fixed.step();
    }
    check(near(r.view.forward, {-std::sin(rad(540) + .22), 0, -std::cos(rad(540) + .22)}, 1e-4) && near(r.view.up, {0, 1, 0}) && under(c.forward, 3.001) &&
              c.forward > 2.999 && near(between(of(fixed.view.forward), carried(ahead, 540, 0, 0)), 90., .01),
          "level, turning with the head: after a spin of a turn and a half the look is where it was on the head; left to itself it is at the limit, over the shoulder");
    // Only the head's turning round does it: a nod and a tilt leave the view as still as ever.
    const auto began = r.view;
    double moved = 0.;
    for (int frame = 1; frame <= 120; ++frame) {
        r.head.turn = then(then(about({0, 0, 1}, 30 * std::sin(frame * .05)), about({1, 0, 0}, 20 * std::sin(frame * .07))), about({0, 1, 0}, 540));
        r.step();
        moved = (std::max)(moved, (std::max)(between(r.view.forward, began.forward), between(r.view.up, began.up)));
    }
    check(under(moved, 1e-3), "and a head that nods and tilts where it stands does not move it");
    // A head lying on its back, face to the sky, and turned a quarter round where it lies: the view straight up keeps
    // its top towards the crown - the world's +Z before, +X after.
    Run back = level();
    back.settings.turnWithHead = true;
    back.face(0, 90, 0);
    back.step();
    for (int frame = 1; frame <= 45; ++frame) {
        back.head.turn = then(about({1, 0, 0}, 90), about({0, 1, 0}, 2. * frame));
        back.step();
    }
    check(near(back.view.forward, {-.0174524, .9998477, 0}) && near(back.view.up, {.9998477, .0174524, 0}),
          "a head turned round where it lies on its back turns the view of the sky round with it");
    // But one that only stirs there does not swing it about: the way a head faces has no heading to speak of so near
    // straight up - here it goes right round the vertical, 2 or 3 degrees off it - and only what the head turns about
    // the world's up counts.
    Changes stirred;
    stirred.take(back.view);
    for (int frame = 1; frame <= 240; ++frame) {
        back.head.turn =
            then(then(about({0, 0, 1}, 3 * std::sin(frame * .21)), about({1, 0, 0}, 90 + 2 * std::sin(frame * .13))), about({0, 1, 0}, 90 + 3 * std::sin(frame * .17)));
        back.step();
        stirred.take(back.view);
    }
    // About the world's up it turns by its own turn there and by its tilt, about the way it faces: 3 x 0.17 + 3 x 0.21
    // degrees a frame at most, 1.14.
    check(under(stirred.up, 1.15) && stirred.up > .5 && under(stirred.forward, .1) && stirred.upright && stirred.whole,
          "and one that stirs where it lies moves the view no more than it stirs, though the way it faces goes right round the vertical");
}

void lying() {
    // On its back: the face to the sky, the crown to the world's +Z. Face down: the face to the floor, the crown to -Z.
    Run back;
    back.face(0, 90, 0);
    back.head.place = {0.f, .12f, 0.f};
    back.step();
    Run down;
    down.face(0, -90, 0);
    down.step();
    check(near(back.view.forward, {0, 1, 0}) && near(back.view.up, {0, 0, 1}) && near(down.view.forward, {0, -1, 0}) && near(down.view.up, {0, 0, -1}),
          "head tracking: a head on its back looks straight up, one face down straight down, each with its crown as up");
    // A degree short of straight up and down: forward (0, 0.99985, -0.01745).
    Run levelBack = level();
    levelBack.face(0, 90, 0);
    levelBack.step();
    Run levelDown = level();
    levelDown.face(0, -90, 0);
    levelDown.step();
    check(near(levelBack.view.forward, {0, .9998477, -.0174524}) && near(levelBack.view.up, {0, .0174524, .9998477}) &&
              near(levelDown.view.forward, {0, -.9998477, -.0174524}) && near(levelDown.view.up, {0, .0174524, -.9998477}),
          "level: the same heads look a degree short of straight up and down, up still above the horizon");
    // Straight up and down a forward has no heading of its own: it is the body's, read from where the crown points,
    // so the top of the view is towards the crown on a head face up and away from it on a head face down. Here the
    // body is turned 40 degrees.
    Run turnedBack = level();
    turnedBack.face(40, 90, 0);
    turnedBack.step();
    Run turnedDown = level();
    turnedDown.face(40, -90, 0);
    turnedDown.step();
    check(near(turnedBack.view.forward, {-.0112182, .9998477, -.0133693}) && near(turnedBack.view.up, {.6426897, .0174524, .7659277}) &&
              near(turnedDown.view.forward, {-.0112182, -.9998477, -.0133693}) && near(turnedDown.view.up, {-.6426897, .0174524, -.7659277}),
          "level: lying on a body turned 40 degrees they keep that heading, taken from the crown");
    // The head stirs as it lies: with head tracking the view stirs no more than it does; level, not at all.
    Changes tracked, levelled;
    for (int frame = 1; frame <= 240; ++frame) {
        const auto turn =
            then(then(about({0, 0, 1}, 3 * std::sin(frame * .21)), about({1, 0, 0}, 90 + 2 * std::sin(frame * .13))), about({0, 1, 0}, 3 * std::sin(frame * .17)));
        back.head.turn = levelBack.head.turn = turn;
        back.step();
        levelBack.step();
        tracked.take(back.view);
        levelled.take(levelBack.view);
    }
    std::printf("        a head stirring on its back: head tracking %.4f, %.4f; level %.4f, %.4f degrees a frame at most\n", tracked.forward, tracked.up,
                levelled.forward, levelled.up);
    // The stirring's own speed: 3 x 0.21 + 2 x 0.13 + 3 x 0.17 degrees a frame at most, 1.4.
    check(under(tracked.forward, 1.4) && under(tracked.up, 1.4) && tracked.whole && under(levelled.forward, 1e-3) && under(levelled.up, 1e-3) && levelled.upright &&
              levelled.whole,
          "a head stirring where it lies never jumps the view: 1.4 degrees a frame with head tracking, still when level");
    // Looking round from a head on its back, level: the view turns by what the mouse turns it and never goes over.
    Changes looking;
    for (int frame = 0; frame < 600; ++frame) {
        levelBack.step(30.f * static_cast<float>(std::sin(frame * .05)), 30.f * static_cast<float>(std::cos(frame * .031)));
        looking.take(levelBack.view);
    }
    std::printf("        looking round from it, level: forward %.4f, up %.4f degrees a frame at most\n", looking.forward, looking.up);
    // 30 counts each way are 0.066 radians each: 5.4 degrees between them at most.
    check(looking.upright && looking.whole && under(looking.forward, 5.4) && under(looking.up, 5.4),
          "level: looking round from a head on its back stays upright and turns no faster than the mouse");
    // The pole itself, from an upright head free to look anywhere: pushed up and up, the view stops a degree short;
    // turned there, it turns by just that much.
    Run pole = level();
    pole.settings.pitchLimit = 90.f;
    pole.settings.yawLimit = 180.f;
    pole.step();
    for (int frame = 0; frame < 20; ++frame) pole.step(0.f, -500.f);
    const bool up = near(pole.view.forward, {0, .9998477, -.0174524}) && near(pole.view.up, {0, .0174524, .9998477});
    const auto before = pole.view;
    pole.step(100.f, 0.f);
    const bool turns = near(between(pole.view.up, before.up), deg(.22), .01) && under(between(pole.view.forward, before.forward), .23);
    for (int frame = 0; frame < 40; ++frame) pole.step(0.f, 500.f);
    check(up && turns && near(pole.view.forward, {-std::sin(.22) * .0174524, -.9998477, -std::cos(.22) * .0174524}) && pole.view.up[1] > 0.f,
          "level: pushed straight up and then straight down the view stops a degree short each way, never over, and turns there by the mouse alone");
    // A limit that passes half a degree beyond straight up: a head tipped 30.5 degrees back, the look free 60 above
    // where it faces. Pushed up, the look stops a degree short of the vertical; turned round there, it has the two
    // thirds of the way round on which that degree stays within the limit (120 degrees either side of the head's
    // heading) and stops dead at their ends - within one step of the mouse, 2.5 degrees - with no throw of the picture.
    Run brim = level();
    brim.face(0, 30.5, 0);
    brim.step();
    for (int frame = 0; frame < 20; ++frame) brim.step(0.f, -500.f);
    bool stops = near(pitchOf(brim.view), 89., .01) && near(apart(heading(brim.view), 0.), 0., .01);
    for (const float side : {1.f, -1.f}) {
        Changes turning;
        turning.take(brim.view);
        for (int frame = 0; frame < 240; ++frame) {
            brim.step(20.f * side, 0.f);  // 0.044 radians: 2.52 degrees
            turning.take(brim.view);
        }
        stops = stops && near(pitchOf(brim.view), 89., .01) && heading(brim.view) * side > 117.4 && heading(brim.view) * side < 120.01 && under(turning.up, 2.53) &&
                turning.upright && turning.whole;
    }
    check(stops, "level: turned round straight up under a limit that passes just beyond it, the look stops dead where the limit does, with no throw of the picture");
}

void refusals() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    {
        Run r;
        r.head.place = {nan, 0.f, 0.f};
        const pov::View given{{7.f, 8.f, 9.f}, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}};
        r.view = given;
        const bool made = r.step();
        check(!made && !r.state.have && r.state.refused == 1 && same(r.view, given),
              "a first head that is not a number is refused: none is counted as made, and the view given is left as it was");
    }
    Run r;
    r.settings.smooth = .1f;
    r.head.hasEyes = true;
    r.head.eyes = {.1f, 1.7f, .2f};
    r.head.hasFloor = true;
    r.face(20, 10, 5);
    r.step(40.f, 10.f);
    const auto good = r.view;
    const auto kept = r.state;
    const auto goodHead = r.head;
    bool all = true;
    int count = 0;
    const auto refused = [&](float right = 0.f, float down = 0.f, float seconds = 1.f / 60.f) {
        const bool made = r.step(right, down, seconds);
        ++count;
        all = all && !made && same(r.view, good) && r.state.refused == count && r.state.yaw == kept.yaw && r.state.pitch == kept.pitch && r.state.turn == kept.turn;
        r.view = {};
        r.head = goodHead;
    };
    r.head.place = {0.f, nan, 0.f};
    refused();
    r.head.place = {inf, 0.f, 0.f};
    refused();
    r.head.turn = {0.f, 0.f, nan, 1.f};
    refused();
    r.head.turn = {0.f, -inf, 0.f, 1.f};
    refused();
    r.head.eyes = {0.f, 0.f, nan};
    refused();
    r.head.floor = nan;
    refused();
    refused(nan);
    refused(0.f, inf);
    refused(0.f, 0.f, nan);
    check(all && count == 9,
          "a place, turn, eye middle, floor, mouse movement or time that is not a number: the frame is refused, the last view given, each counted");
    const bool made = r.step();
    check(made && r.state.refused == 0 && same(r.state.view, r.view) && between(r.view.forward, good.forward) < 1.,
          "the next good frame carries on, and the count starts again");
    // What is not used is not looked at.
    r.head.hasEyes = false;
    r.head.eyes = {nan, nan, nan};
    r.settings.aboveFloor = false;
    r.head.floor = nan;
    check(r.step() && finite(r.view), "an eye middle the rig has not, or a floor not kept to, may be anything");

    {
        // The rig's own eye point is looked at when it is the one used, and an eye too far off for numbers to hold is
        // refused at the very last, with nothing of the frame kept: not the look, not the turn, nor what was asked.
        Run e;
        e.settings.smooth = .1f;
        e.head.place = {1.f, 1.6f, 2.f};
        e.head.eyeFromJoint = {0.f, .06f, -.09f};
        e.face(20, 10, 5);
        e.step(40.f, 10.f);
        const auto seen = e.view;
        const auto held = e.state;
        e.head.eyeFromJoint = {0.f, nan, 0.f};
        const bool notANumber = !e.step() && same(e.view, seen) && e.state.refused == 1;
        e.head.place = {3e38f, 0.f, 0.f};
        e.head.eyeFromJoint = {3e38f, 0.f, 0.f};
        e.head.turn = {0.f, 0.f, 0.f, 1.f};
        pov::recentre(e.state);
        pov::cut(e.state);
        e.view = {};
        const bool tooFar = !e.step(300.f, 200.f) && same(e.view, seen) && e.state.refused == 2 && e.state.yaw == held.yaw && e.state.pitch == held.pitch &&
                            e.state.turn == held.turn && same(e.state.view, seen) && e.state.recentre && e.state.cut;
        e.head.place = {1.f, 1.6f, 2.f};
        e.head.eyeFromJoint = {nan, inf, nan};
        e.head.hasEyes = true;
        e.head.eyes = {1.f, 1.7f, 2.f};
        check(notANumber && tooFar && e.step() && near(e.view.eye, {1, 1.7, 2}) && e.state.refused == 0 && !e.state.recentre && !e.state.cut,
              "an eye point from the joint that is not a number, or too far off for numbers, refuses the frame whole; one not used may be anything");
    }

    // Quaternions of any length; all zeros is no turn.
    const auto with = [](Quat turn, bool tracking) {
        Run q;
        q.settings.headTracking = tracking;
        q.head.turn = turn;
        q.step(60.f, -30.f);
        return q.view;
    };
    const auto scaled = [](Quat turn, float by) {
        for (auto& part : turn) part *= by;
        return turn;
    };
    bool lengths = true;
    for (const bool tracking : {true, false}) {
        const auto unit = with(headTurn(35, -20, 15), tracking);
        for (const float by : {37.f, -1.f, 1e-20f, 1e25f, 3e-39f})
            lengths = lengths && between(with(scaled(headTurn(35, -20, 15), by), tracking).forward, unit.forward) < 1e-3 &&
                      between(with(scaled(headTurn(35, -20, 15), by), tracking).up, unit.up) < 1e-3;
        lengths = lengths && same(with({0.f, 0.f, 0.f, 0.f}, tracking), with({0.f, 0.f, 0.f, 1.f}, tracking));
    }
    Run zero;
    zero.head.turn = {0.f, 0.f, 0.f, 0.f};
    zero.step();
    check(lengths && near(zero.view.forward, {0, 0, -1}) && near(zero.view.up, {0, 1, 0}),
          "a quaternion of any length - 37, 1e-20, 1e25, the smallest there is - turns as its unit one does, and all zeros not at all");

    // Settings that are not numbers count as made; the ends of the scale are still views.
    Run s;
    s.settings.eyeUp = nan;
    s.settings.yawLimit = nan;
    s.settings.pitchLimit = inf;
    s.settings.smooth = nan;
    s.settings.floorMargin = nan;
    s.head.hasFloor = true;
    s.head.place = {0.f, .01f, 0.f};
    bool settingsOk = s.step(5000.f, -5000.f) && near(s.view.eye, {0, .05, 0}) && near(s.state.yaw, rad(90), 1e-5) && near(s.state.pitch, rad(60), 1e-5);
    Run far;
    far.head.place = {3e38f, -3e38f, 1e30f};
    far.head.hasFloor = true;
    far.head.floor = -3.4e38f;
    far.settings.eyeForward = 1e30f;
    settingsOk = settingsOk && far.step(1e38f, -1e38f, 1e38f) && finite(far.view) && near(length(far.view.forward), 1, 1e-5) && near(length(far.view.up), 1, 1e-5);
    check(settingsOk, "settings that are not numbers count as made, and the largest numbers there are still give a whole view");
}

void starts() {
    // Taking the view from a free camera two metres off, looking another way, tilted: the first frame is that view,
    // it goes over without a jump, and after the time given it is the head's own.
    const pov::View from{{2.f, 1.2f, 1.5f}, {.6f, -.3f, -.7f}, {.2f, 1.f, .1f}};  // not unit, not square: made so
    for (const bool tracking : {true, false}) {
        Run r;
        r.settings.headTracking = tracking;
        r.head.place = {0.f, 1.6f, 0.f};
        r.face(25, 10, 15);
        Run plain = r;
        const bool asked = pov::startFrom(r.state, from, .4f);
        r.step();
        const V f = of(from.forward) * (1. / length(from.forward));
        V u = of(from.up) + f * -dot(of(from.up), f);
        u = u * (1. / std::sqrt(dot(u, u)));
        const bool first = near(r.view.eye, {2, 1.2, 1.5}) && near(r.view.forward, f) && near(r.view.up, u);
        Changes c;
        c.take(r.view);
        double step = 0.;
        auto last = r.view.eye;
        for (int frame = 0; frame < 30; ++frame) {
            r.step();
            c.take(r.view);
            step = (std::max)(step, std::sqrt(dot(of(r.view.eye) + of(last) * -1., of(r.view.eye) + of(last) * -1.)));
            last = r.view.eye;
        }
        // The same head started from the same view with no time given - the look alone set: where it has to end.
        pov::startFrom(plain.state, from, 0.f);
        plain.step();
        std::printf("        starting from a view, %s: eye %.4f m, forward %.4f, up %.4f degrees a frame at most\n", tracking ? "head tracking" : "level", step,
                    c.forward, c.up);
        // 2.5 m and under 80 degrees over 0.4 s, eased in and out: at most 1.5 times the even speed, 0.16 m and 5 degrees.
        check(asked && first && !r.state.easing && near(r.view.eye, {0, 1.6, 0}) && near(r.view.forward, of(plain.view.forward)) &&
                  near(r.view.up, of(plain.view.up)) && under(step, .16) && under(c.forward, 5.) && under(c.up, 5.) && c.whole,
              tracking ? "head tracking: started from another view, the first frame is that view and it eases to the head's own in the time given"
                       : "level: started from another view, the same");
    }
    {
        // The look alone: level takes the forward of the view it starts from, its tilt left behind; head tracking takes
        // it as a look on the head.
        Run r = level();
        pov::startFrom(r.state, from, 0.f);
        r.step();
        const V f = of(from.forward) * (1. / length(from.forward));
        const bool levelTakes = near(r.view.forward, f) && tilt(r.view) < 1e-6 && r.view.up[1] > 0.f && near(r.view.eye, {0, 0, 0});
        Run t;
        t.face(25, 10, 15);
        pov::startFrom(t.state, from, 0.f);
        t.step();
        check(levelTakes && near(t.view.forward, f), "with no time given the look alone is set: the view faces the way the one it started from did");
        // Out of reach it goes as near as the limits allow: a view looking back over the left shoulder ends 90 degrees
        // to the left.
        Run back;
        pov::startFrom(back.state, {{0.f, 0.f, 0.f}, {.1f, 0.f, 1.f}, {0.f, 1.f, 0.f}}, 0.f);
        back.step();
        check(near(back.view.forward, {1, 0, 0}), "a view the limits do not allow is met as nearly as they do");
        // Dead behind, both sides are as near: it is the right in either mode, and still the right a hair - 3 degrees -
        // to the left of dead behind, where a rounding would otherwise pick.
        bool right = true;
        for (const bool tracking : {true, false})
            for (const float x : {0.f, .0524f}) {
                Run behind;
                behind.settings.headTracking = tracking;
                pov::startFrom(behind.state, {{0.f, 0.f, 0.f}, {x, 0.f, 1.f}, {0.f, 1.f, 0.f}}, 0.f);
                behind.step();
                right = right && near(behind.view.forward, {-1, 0, 0});
            }
        check(right, "one that faces dead behind the head, or within a hair of it, is met on the head's right, always");
    }
    {
        // Taking the view on to another character's head: a partner facing the viewer. What is on screen is role A's
        // view, a little right and up of a heading of 20 degrees; the new head, 80 cm off, faces 200, 10 degrees down
        // and tilted 12, so that view looks out behind it, 7.6 degrees to the left of dead behind.
        const auto partner = [](Run& r) {
            r.head.place = {.6f, 1.5f, -.5f};
            r.face(200, -10, 12);
        };
        const V partnerAhead = carried(ahead, 200, -10, 12);
        bool begins = true, eases = true, ends = true, alone = true, recentred = true;
        for (const bool tracking : {true, false})
            for (const float smooth : {0.f, .2f}) {
                Run a;
                a.settings.headTracking = tracking;
                a.settings.smooth = smooth;
                a.head.place = {0.f, 1.6f, 0.f};
                a.face(20, 0, 0);
                for (int frame = 0; frame < 30; ++frame) a.step(2.f, -1.f);
                const auto shown = a.view;
                // The view from a head over a take-over of 0.4 s and half a second after: its first frame, the most
                // forward turns in a frame, and where it ends.
                struct Taken {
                    pov::View first, last;
                    Changes changes;
                    bool easing = false;
                };
                const auto take = [&](Run& r) {
                    Taken t;
                    partner(r);
                    r.step();
                    t.first = r.view;
                    t.changes.take(r.view);
                    for (int frame = 0; frame < 54; ++frame) {
                        r.step();
                        t.changes.take(r.view);
                    }
                    t.last = r.view;
                    t.easing = r.state.easing;
                    return t;
                };
                // Afresh, then started from what is on screen: the look keeps facing that way in the world as nearly as
                // the limits allow - which, behind the new head, is at the limit to its left, over the shoulder.
                Run b = a;
                b.state = {};
                pov::startFrom(b.state, shown, .4f);
                const auto taken = take(b);
                // Where it has to end: the same head with the look alone set, no time given.
                Run plain = a;
                plain.state = {};
                pov::startFrom(plain.state, shown, 0.f);
                const auto wanted = take(plain);
                const double turn = between(shown.forward, wanted.last.forward), whole = turnBetween(shown, wanted.last);
                double headYaw = 0., headPitch = 0.;
                onHead(taken.last.forward, carried(left, 200, -10, 12), carried(above, 200, -10, 12), partnerAhead, headYaw, headPitch);
                std::printf("        on to a partner's head, %s%s: %.1f degrees of forward to ease (a turn of %.1f), %.3f a frame at most; ends %.2f to the right on the head\n",
                            tracking ? "head tracking" : "level", smooth > 0.f ? ", eased" : "", turn, whole, taken.changes.forward, headYaw);
                begins = begins && near(taken.first.eye, of(shown.eye), 1e-4) && between(taken.first.forward, shown.forward) < 1e-2 && between(taken.first.up, shown.up) < 1e-2;
                // Eased in and out over 24 frames, forward and up as one turn: at most 1.5 times that turn's even speed,
                // and not all at once at the end.
                eases = eases && turn > 60. && under(taken.changes.forward, 1.5 * whole / 24. + .1) && under(taken.changes.up, 1.5 * whole / 24. + .1) &&
                        taken.changes.forward > turn / 24. && taken.changes.whole;
                ends = ends && !taken.easing && near(taken.last.eye, of(wanted.last.eye), 1e-5) && between(taken.last.forward, wanted.last.forward) < 1e-2 &&
                       between(taken.last.up, wanted.last.up) < 1e-2 && near(headYaw, -90., .05);
                // Started from it without starting afresh, the head's turn is still taken as it is, not eased from role
                // A's: the same views.
                Run c = a;
                pov::startFrom(c.state, shown, .4f);
                const auto unreset = take(c);
                alone = alone && between(unreset.first.forward, shown.forward) < 1e-2 && near(unreset.changes.forward, taken.changes.forward, 1e-3) &&
                        between(unreset.last.forward, taken.last.forward) < 1e-3 && between(unreset.last.up, taken.last.up) < 1e-3;
                // Afresh, started from it and recentred: from the view on screen to the new head's own straight ahead.
                Run d = a;
                d.state = {};
                pov::startFrom(d.state, shown, .4f);
                pov::recentre(d.state);
                const auto centred = take(d);
                const double round = turnBetween(shown, centred.last);
                recentred = recentred && near(centred.first.eye, of(shown.eye), 1e-4) && between(centred.first.forward, shown.forward) < 1e-2 &&
                            between(centred.first.up, shown.up) < 1e-2 && under(centred.changes.forward, 1.5 * round / 24. + .1) &&
                            centred.changes.forward > 1.5 * between(of(shown.forward), partnerAhead) / 24. - 1. && !centred.easing &&
                            near(centred.last.eye, {.6, 1.5, -.5}, 1e-5) && near(centred.last.forward, partnerAhead, 1e-4) &&
                            (tracking ? near(centred.last.up, carried(above, 200, -10, 12), 1e-4) : tilt(centred.last) < 1e-6 && centred.last.up[1] > 0.f);
            }
        check(begins, "on to another character's head: started from the view on screen, the first frame is that view, with the head's turn eased or not");
        check(eases, "the way it faces eases over to the new head's in the time given, never faster than 1.5 times the even speed");
        check(ends, "and ends where the look alone would have been set: facing as the old view did as nearly as the limits allow, at the limit over the new head's left shoulder");
        check(alone, "started from it without starting afresh, the new head's turn is still taken as it is, not eased from the old head's");
        check(recentred, "started afresh, from the view on screen and recentred, it ends on the new head's own straight ahead");
    }
    {
        // Changing mode keeps looking the same way without being asked: only the tilt goes or comes.
        Run r;
        r.face(25, 10, 15);
        r.step(150.f, -90.f);
        const auto tracked = r.view;
        r.settings.headTracking = false;
        r.step();
        const bool toLevel = between(r.view.forward, tracked.forward) < 1e-3 && tilt(r.view) < 1e-6 &&
                             near(r.view.up[1], std::cos(std::asin(tracked.forward[1])), 1e-5);
        r.settings.headTracking = true;
        r.step();
        check(toLevel && between(r.view.forward, tracked.forward) < 1e-3 && between(r.view.up, tracked.up) < 1e-3,
              "changing mode keeps the look where it was, both ways");
    }
    {
        // Changing mode from the very view on screen: the frame after is the frame before, and the tilt goes out and
        // comes back in over the time given - 30 degrees of it over 0.3 s, so never 3 degrees in a frame.
        Run r;
        r.face(25, 10, 30);
        r.step(150.f, -90.f);
        const auto tracked = r.view;
        Changes c;
        c.take(r.view);
        r.settings.headTracking = false;
        pov::startFrom(r.state, r.view, .3f);
        r.step();
        const bool unbroken = between(r.view.forward, tracked.forward) < 1e-3 && between(r.view.up, tracked.up) < 1e-3;
        c.take(r.view);
        for (int frame = 0; frame < 30; ++frame) {
            r.step();
            c.take(r.view);
        }
        const bool levelled = tilt(r.view) < 1e-6 && between(r.view.up, tracked.up) > 20.;
        r.settings.headTracking = true;
        pov::startFrom(r.state, r.view, .3f);
        for (int frame = 0; frame < 30; ++frame) {
            r.step();
            c.take(r.view);
        }
        std::printf("        changing mode from the view on screen: forward %.4f, up %.4f degrees a frame at most\n", c.forward, c.up);
        check(unbroken && levelled && under(c.forward, .01) && under(c.up, 3.) && c.whole && between(r.view.up, tracked.up) < 1e-3 &&
                  between(r.view.forward, tracked.forward) < 1e-3,
              "changing mode from the view on screen eases the tilt out and back in, with no jump either way");
    }
    {
        // A way from the view started from that numbers cannot hold is let go rather than refused for ever.
        Run far;
        far.head.place = {3e38f, 0.f, 0.f};
        pov::startFrom(far.state, {{0.f, 0.f, 0.f}, {0.f, 0.f, -1.f}, {0.f, 1.f, 0.f}}, .5f);
        const bool began = far.step() && far.state.easing && near(far.view.eye, {0, 0, 0});
        far.head.place = {-3e38f, 0.f, 0.f};
        check(began && far.step() && finite(far.view) && !far.state.easing && far.view.eye[0] == -3e38f,
              "a head gone further from the view started from than numbers reach: the view is made on the head, the easing dropped");
    }
    const float nan = std::numeric_limits<float>::quiet_NaN();
    pov::State s;
    const Vec3 origin{}, none{}, levelAhead{0.f, 0.f, -1.f}, upright{0.f, 1.f, 0.f};
    check(!pov::startFrom(s, {origin, none, upright}, .3f) && !pov::startFrom(s, {{nan, 0.f, 0.f}, levelAhead, upright}, .3f) &&
              !pov::startFrom(s, {origin, {0.f, nan, -1.f}, upright}, .3f) && !s.from && pov::startFrom(s, {origin, {0.f, 1e30f, 0.f}, none}, nan) && s.from &&
              near(s.fromView.forward, {0, 1, 0}) && near(s.fromView.up, {0, 0, 1}) && s.fromSeconds == 0.f,
          "a view with no forward, or with a part that is not a number, is not started from; one with no up is stood upright");
}

void anything() {
    // Thousands of frames of anything: heads at any turn and length of quaternion, far from the origin, both modes
    // changed at any time, recentred, cut, started from any view, at any frame length.
    std::mt19937 engine(20261223u);
    const auto unit = [&] { return static_cast<float>(engine() >> 8) / 16777216.f; };
    const auto within = [&](float range) { return (unit() * 2.f - 1.f) * range; };
    const auto chance = [&](float share) { return unit() < share; };
    int frames = 0, notMade = 0;
    double worstLength = 0., worstSquare = 0., worstTilt = 0., lowestUp = 1., worstFloor = 0., worstYaw = 0., worstPitch = 0.;
    bool allFinite = true;
    for (int run = 0; run < 400; ++run) {
        Run r;
        r.settings.headTracking = chance(.5f);
        r.settings.turnWithHead = chance(.5f);
        r.settings.eyeSide = within(30.f);
        r.settings.eyeUp = within(30.f);
        r.settings.eyeForward = within(30.f);
        r.settings.sensitivity = unit() * 3.f;
        r.settings.invertY = chance(.5f);
        r.settings.yawLimit = chance(.2f) ? 180.f : unit() * 180.f;
        r.settings.pitchLimit = chance(.2f) ? 90.f : unit() * 90.f;
        r.settings.smooth = chance(.5f) ? 0.f : unit() * .5f;
        r.settings.aboveFloor = chance(.8f);
        r.settings.floorMargin = unit() * 20.f;
        Quat turn{within(1.f), within(1.f), within(1.f), within(1.f)};
        for (int frame = 0; frame < 50; ++frame) {
            // The head: mostly moving on a little, sometimes anywhere at all, sometimes no quaternion at all.
            if (chance(.1f)) turn = {within(1.f), within(1.f), within(1.f), within(1.f)};
            else for (auto& part : turn) part += within(.05f);
            r.head.turn = turn;
            if (chance(.05f)) r.head.turn = {0.f, 0.f, 0.f, 0.f};
            const float size = std::pow(10.f, within(6.f));
            for (auto& part : r.head.turn) part *= size;
            r.head.place = {within(500.f), within(50.f), within(500.f)};
            r.head.eyeFromJoint = {within(.1f), within(.1f), within(.1f)};
            r.head.hasEyes = chance(.5f);
            r.head.eyes = {r.head.place[0] + within(.1f), r.head.place[1] + within(.1f), r.head.place[2] + within(.1f)};
            r.head.hasFloor = chance(.7f);
            r.head.floor = r.head.place[1] + within(.5f);
            if (chance(.03f)) r.settings.headTracking = !r.settings.headTracking;
            if (chance(.03f)) pov::recentre(r.state);
            if (chance(.03f)) pov::cut(r.state);
            if (chance(.03f)) {
                const Vec3 eye{within(500.f), within(50.f), within(500.f)}, forward{within(1.f), within(1.f), within(1.f)}, up{within(1.f), within(1.f), within(1.f)};
                pov::startFrom(r.state, {eye, forward, up}, unit() * .5f);
            }
            const float lengths[] = {1.f / 30.f, 1.f / 60.f, 1.f / 144.f, 0.f, .5f};
            const bool made = r.step(chance(.3f) ? 0.f : within(400.f), chance(.3f) ? 0.f : within(400.f), lengths[engine() % 5]);
            ++frames;
            if (!made) ++notMade;
            const auto& v = r.view;
            allFinite = allFinite && finite(v);
            worstLength = (std::max)(worstLength, (std::max)(std::abs(length(v.forward) - 1.), std::abs(length(v.up) - 1.)));
            worstSquare = (std::max)(worstSquare, std::abs(dot(of(v.forward), of(v.up))));
            if (r.settings.aboveFloor && r.head.hasFloor)
                worstFloor = (std::max)(worstFloor, static_cast<double>(r.head.floor) + r.settings.floorMargin * .01 - v.eye[1]);
            if (r.state.easing) continue;
            if (!r.settings.headTracking) {
                // Level: the horizon is level and up is above it.
                worstTilt = (std::max)(worstTilt, tilt(v));
                lowestUp = (std::min)(lowestUp, static_cast<double>(v.up[1]));
            } else {
                // Head tracking: the look is within its limits on the head as the view takes it.
                const V local = unturned(of(v.forward), r.state.turn);
                const double pitch = deg(std::atan2(local.y, std::hypot(local.x, local.z)));
                worstPitch = (std::max)(worstPitch, std::abs(pitch) - r.settings.pitchLimit);
                // Looking along the head's crown there is no yaw to read.
                if (std::hypot(local.x, local.z) > .05) worstYaw = (std::max)(worstYaw, std::abs(deg(std::atan2(-local.x, -local.z))) - r.settings.yawLimit);
            }
        }
    }
    std::printf("        %d frames: length off by %.2g, square off by %.2g; level: tilt %.2g, lowest up %.4f; under the floor's margin by %.2g m; "
                "past the limits by %.2g and %.2g degrees\n",
                frames, worstLength, worstSquare, worstTilt, lowestUp, worstFloor, worstYaw, worstPitch);
    check(frames == 20000 && notMade == 0 && allFinite, "20,000 frames of anything finite: every one makes a view, every number of it finite");
    check(under(worstLength, 1e-5) && under(worstSquare, 1e-5), "forward and up are unit length and square to each other in every one");
    check(under(worstTilt, 1e-5) && lowestUp >= .0174, "level: the horizon is level and up is above it in every one (never less than a degree's worth)");
    check(under(worstFloor, 1e-4), "the eye is never under the floor's margin");
    check(under(worstYaw, .01) && under(worstPitch, .01), "head tracking: the look is never past its limits on the head");
}
}

int main() {
    identity();
    carries();
    levelHorizon();
    limits();
    offsets();
    eyeballs();
    mouse();
    recentres();
    floors();
    smoothing();
    cuts();
    continuity();
    over();
    turnsWithHead();
    lying();
    refusals();
    starts();
    anything();
    std::printf("pov: %d checks, %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}
