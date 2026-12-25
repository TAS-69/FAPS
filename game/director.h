#pragma once

#include "camera.h"
#include "stage.h"

#include <array>
#include <cstdint>
#include <string>

// Who has the view while a scene plays, and how the view goes from one to the next: the user flying the free camera,
// another mod's rig (the SDK), a placed shot (the pack's timeline, or a cut to one), or the pack's MMD camera. The user
// always comes first: moving or looking takes the camera, and whoever directs takes it back, gliding, once the user has
// left it still for a while.
//
// And first person: the view from a character's own eyes, riding their head as the game draws it (core/pov.h for the
// arithmetic, stage::povHead for the head). It is the user's own choice, so while it is asked for and its role has
// somebody to look through it has the view ahead of everyone: looking round is its own look, not the user taking the
// camera, and the keys that fly move nothing. Taking the view, changing whose eyes and changing its mode all glide;
// the scene's clock put elsewhere (a scrub, a stage going round) is a cut that keeps the look. When it ends - switched
// off, or nobody left to look through - the view stays where it is for the user to fly on from, its tilt eased level.
namespace faps::director {

// The same numbers as FAPS_CAMERA_* (sdk/include/faps.h).
enum class Who : std::uint32_t { game = 0, user = 1, mmd = 2, shot = 3, mod = 4, pov = 5 };

struct Options {
    bool mmd = false;          // the pack's MMD camera may direct
    bool shots = true;         // the pack's placed shots may direct
    float fieldOfView = 45.f;  // the game's, vertical degrees, for MMD cameras filmed without a lens of their own
    float takeBack = 3.f;      // seconds the user leaves it still before a director takes it back; 0: it stays theirs
    unsigned scene = 0;        // the scene's serial: a new scene ends the old one's cuts and rigs
    // First person.
    bool pov = false;            // asked for
    int povRole = 0;             // whose eyes: a role of the scene, from 0
    pov::Settings povSettings;   // head tracking or a level horizon, the eye's place, the look's feel and limits
    // While it has the view, the viewer's own headgear is hidden, and (a trial) their head, hair and face too, so
    // neither fills the picture from inside; put back as soon as it has not (actions::viewerHead).
    bool povHideHeadgear = true, povHideHead = false;
};

// Render thread, once a frame while a scene plays and the free camera has the view. `touched`: the user moved or looked
// this frame.
void update(float seconds, const camera::Controls& controls, bool touched, const Options& options);
// The scene ended or the free camera let go: cuts and rigs end with it.
void reset();

// Any thread. Cuts to a placed shot of the pack playing, by name or number from 1, for `seconds` (0 or less: its own
// length), whatever the timeline shows. False when the pack has no such shot.
bool cut(const std::string& nameOrNumber, float seconds);
// Another mod directs the view with this rig until it lets go: where it stands and what it looks at, the seconds it
// glides over from the view before (0 cuts), and the seconds it trails what it follows (0 keeps exactly with it).
struct Rig {
    stage::RigPoint eye, target;
    float glide = 0.f, lag = .15f;
};
void rig(const Rig& rig);
// Ends a cut and another mod's rig; the view glides back over `glide` seconds.
void release(float glide);
// Any thread. First person looks straight ahead again, the way its head faces, from the next frame.
void recentre();

struct Info {
    bool live = false;          // a scene plays with the free camera
    Who who = Who::game;
    int shot = -1;              // the placed shot showing, from 0
    std::string shotName, mmdName;
    float mmdFrame = 0.f;
    std::array<float, 3> eye{}, forward{}, up{};
    Who waiting = Who::game;    // while the user has it: who takes it back
    float takeBackIn = 0.f;     // and in how many seconds, if they leave it still
    int povRole = -1;           // while first person has the view: whose eyes, a role from 0
    bool povWaiting = false;    // first person is asked for, and its role has nobody to look through just now
    bool povDrawn = false;      // first person rides the head as drawn; false: the scene's own pose of it (stage::povHead)
};
Info info();

}
