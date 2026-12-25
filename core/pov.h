#pragma once

#include "rig.h"

// A first-person view: the camera sits in a character's own head and rides the head joint as it is drawn, whatever
// moves the character - an FBX or glTF clip, an MMD dance, a Skyrim scene. With head tracking the view turns as the head
// does (its pitch, its turn and its tilt) with the player's look on top; without, the eye still rides the head, but the
// horizon stays level and the look is the player's own.
//
// Only the arithmetic is here, apart from the game, so it is tested alone (tests/pov_tests.cpp): once a frame the head's
// place and turn in the world, the settings and the mouse's movement go in, and the eye, forward and up that camera::aim
// takes come out. What it keeps to: the view never flips over or spins, the eye never goes under the floor, a head that
// moves smoothly gives a view that moves smoothly, and nothing that is not a number reaches the camera.
namespace faps::pov {

// How far one count of the mouse turns the look at a sensitivity of 1, radians: the free camera's own (ui/menu.cpp), so
// looking round feels the same in both. (On the level, that is. Looking up or down, the free camera's heading turns
// faster for the same counts, as it turns towards its own right; here a count is always this much of heading.)
constexpr float radiansPerPixel = .0022f;

// The ends of each setting's scale, for the sliders and the settings' table to share with `update`.
struct Range {
    float low, high;
};
constexpr Range eyeRange{-100.f, 100.f}, sensitivityRange{0.f, 10.f}, yawLimitRange{0.f, 180.f}, pitchLimitRange{0.f, 90.f},
    smoothRange{0.f, .5f}, floorMarginRange{0.f, 100.f};

// The player's settings, each as made. A value that is not a number counts as made, one out of range as the nearest
// in range.
struct Settings {
    // On, true head tracking: the view takes the head's pitch, turn and tilt. Off, a level horizon and a free look.
    bool headTracking = true;
    // Level only: the look turns round with the head - by as much as the way the head faces turns round, so a character
    // who turns round takes the view round with them, while a nod or a tilt still leaves it be. (A head facing nearly
    // straight up or down: by as much as it turns about the world's up.) Off, the look stays where the player left it
    // in the world until the limits take it along.
    bool turnWithHead = false;
    // Where the eye sits from the rig's own eye point (Head), in the head's own axes, centimetres: to its right, up
    // through its crown, and out through its face. -100 to 100.
    float eyeSide = 0.f, eyeUp = 0.f, eyeForward = 0.f;
    float sensitivity = 1.f;  // the mouse's, 0 to 10: 1 turns as the free camera does
    bool invertY = false;     // the mouse pulled back looks up
    // How far the look may turn from the head's own straight ahead, degrees either way, in both modes: so the view
    // never turns to look out through the back of the skull. Yaw 0 to 180 (180: all the way round), pitch 0 to 90.
    float yawLimit = 90.f, pitchLimit = 60.f;
    // The head's turn eased over about this long, seconds, 0 to 0.5; 0 follows it exactly. The turn alone: the eye
    // always sits exactly where the head is, or it would drift out of the skull on every nod. No longer than half a
    // second: the eased turn goes the short way round to the head's, so a head that spins more than half a turn ahead
    // of it is followed backwards, and at half a second it takes a spin of nearly a turn a second to get so far.
    float smooth = 0.f;
    // The eye kept at least this far above the floor the scene stands on, centimetres, 0 to 100.
    bool aboveFloor = true;
    float floorMargin = 5.f;
};

// The viewer's head as drawn this frame, in the game's world: metres, +Y up.
struct Head {
    Vec3 place{};  // the head joint
    // The head's turn from its rest, in the world: as made, a head upright and facing the world's -Z with +X to its
    // left (a model's own axes, core/motion.h). Of any length; all zeros is taken as no turn.
    Quat turn{0, 0, 0, 1};
    // The rig's own eye point, which the settings' centimetres then go on top of. Either where it sits from the head
    // joint in the head's own axes at rest - a model's, +X to its left, +Y up, -Z out through its face - in metres:
    // measured once for a rig (the middle between its eyeball joints, or the Fit's head ball on a rig without them) and
    // given the same every frame, it is carried by the head's turn and cannot be a frame older than the head it rides.
    // As made, the head joint itself.
    Vec3 eyeFromJoint{};
    // Or the middle between the two eyeball joints as drawn this frame, in the world: used in place of the above.
    bool hasEyes = false;
    Vec3 eyes{};
    // The height of the floor the scene stands on, when it has one.
    bool hasFloor = false;
    float floor = 0.f;
};

// A view as camera::aim takes it: where the eye is, which way it looks and which way is up. `forward` and `up` are
// unit vectors square to each other.
struct View {
    Vec3 eye{}, forward{0, 0, -1}, up{0, 1, 0};
};

// What a view keeps from one frame to the next. As made it starts afresh, looking straight ahead from the first head
// it is given. One state is one character's head: start afresh (`state = {}`) for another's, before anything else is
// asked of it.
struct State {
    // The player's look, radians: yaw to the right, pitch up. With head tracking, away from the head's straight ahead;
    // level, in the world (a yaw of 0 faces -Z).
    float yaw = 0.f, pitch = 0.f;
    bool have = false;  // a view has been made
    View view;          // the last one made
    int refused = 0;    // how many frames in a row have been refused since
    // update's own.
    bool tracking = true;    // which of the two `yaw` and `pitch` are
    bool recentre = false;   // asked for
    bool cut = false;        // asked for
    Quat turn{0, 0, 0, 1};   // the head's turn as the view takes it: eased
    int over = 0;            // level: the look is being turned round straight up (1) or straight down (-1)
    bool from = false;       // a view to start from, asked for
    View fromView;
    float fromSeconds = 0.f;
    bool easing = false;     // what was left between that view and the head's own, dying away
    float easeAt = 0.f, easeLength = 0.f;
    Quat easeTurn{0, 0, 0, 1};
    Vec3 easeMove{};
};

// Once a frame: the view from `head`, `seconds` after the last, the mouse having moved `mouseRight` and `mouseDown`
// counts since (as the overlay sums them, before any sensitivity).
//
// With head tracking the view is the head's turn times the look, so a head lying down, bent over or turning right over
// carries the view with it without a jump.
//
// Level, up is always the world's and the look is the player's own, which the head only takes along where it turns
// away past the limits. The look stops a degree short of straight up and down, where a level view has no heading left
// to keep. Within 20 degrees of them a limit that sweeps past can ask for a turn of the look many times its own, which
// would spin the picture round: there the limits take the look along only where that turns the view no more than three
// times as far as the head itself turned, and otherwise only raise or lower it. A look they leave behind rests where
// it is, up to 10 degrees past them (less the further from the vertical). Only one that can rest nowhere on its
// heading, the limits having gone some 10 degrees beyond straight up or down, is turned round to the head's side: under
// a head folded over or thrown back further than about 160 degrees with the limits as made, one that goes right over
// in a flip, one lying on its side that rolls on past its back or its front by as much. It is turned once, at two
// turns a second, the same way round whenever both ways are as long (to the right), and ends on the limit, at the same
// place wherever it began and at whatever frame rate. A head that only rocks about the vertical turns nothing.
//
// False when the frame was refused - a place, turn, eye point, floor, mouse movement or time that is not a number.
// `view` is then the last one made, or left as it was given before there was any: aim only at a view that was made.
// Nothing else is taken from the frame, and `state.refused` counts such frames in a row.
bool update(State& state, const Settings& settings, const Head& head, float mouseRight, float mouseDown, float seconds, View& view);

// The look back to straight ahead - the way the head faces - from the next frame on, in either mode.
void recentre(State& state);

// The head has cut - a scrub, another stage, a loop come round: the next frame takes its turn as it is, not eased from
// the old one, which the limits would otherwise be measured from for as long as the easing took. The look is kept.
void cut(State& state);

// Starts from a view already on screen (the free camera's, the other mode's, another character's head), so that taking
// the view never snaps. From the next frame the look faces the way `view` does in the world, as nearly as the mode and
// the limits allow (dead behind the head, that is at the limit to its right); what is left between the two - the way to
// the new head, a tilt the mode does not keep, a forward the limits do not allow - then dies away over `seconds` (0:
// the look alone is set). That frame also takes the head's turn as it is, as after `cut`.
//
// It keeps the way the old view faced, which on another character's head - a partner facing the viewer - is behind
// the new head, so the look ends at a limit, over the shoulder. For another head: `state = {}`, then `startFrom`, then
// `recentre` to end looking the way the new head does. Give it a time, or glide to its views from outside (the
// director's own glide) with 0 here: both together only take longer.
//
// False, and nothing asked, when `view` is not one: a part that is not a number, or no forward.
bool startFrom(State& state, const View& view, float seconds);

}
