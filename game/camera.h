#pragma once

#include <array>
#include <string>

// A free camera while a scene plays: the view flies where the user moves it, and the game's own camera comes back
// untouched when the scene ends.
//
// The camera route - the pose update the game camera goes through each frame, and the scene node the renderer views
// from - is ported from Kliffhanger (native_camera.cpp, by TAS-69), itself from FAPS; the camera, scene node and lens
// layout comes from World Builder by Moon-yungg (MIT, see NOTICE-World-Builder.txt).
namespace faps::camera {

// As soon as the game's addresses are known (render thread): keeps room for the route's hooks beside the camera's
// functions, before the game fills the space round its code. Nothing in the game is touched until start().
// Called every frame from then on, it also looks after keepCloseCharacters below: it places the lens hook the first time
// that is wanted, and in dev builds reads the [Debug] keys of the close-character experiment once a second.
void prepare();
// Installs the route the first time; false when this game build lacks it.
bool start();
// Gives the game its camera back at once.
void stop();
bool active();
// What the route is doing, for the panel.
std::string status();
// Why the free camera can never have the view on this game version (its way into the game's camera was not found, or
// could not be hooked), or empty while it has it, is ready, or has yet to try. What needs the free camera says so with
// this, rather than waiting on a scene that will never be filmed.
std::string unavailableWhy();

struct Controls {
    float forward = 0.f, right = 0.f, up = 0.f;  // -1 to 1
    float turnRight = 0.f, turnUp = 0.f;         // radians this frame
    bool fast = false, slow = false;
    float pace = 1.f;  // the player's own multiple of the flying speed
    // The mouse's own movement this frame, in its counts, right and down: for the first-person view, which has a
    // sensitivity of its own (core/pov.h). Flying takes the radians above and never reads these.
    float lookRight = 0.f, lookDown = 0.f;
};
// How fast that flies, metres a second: the player's own multiple of it as Settings has it, Shift and Alt on top.
constexpr float flyingSpeed(const Controls& c) { return (c.fast ? 6.f : c.slow ? .5f : 2.f) * c.pace; }
// Render thread, once a frame while active: moves the free view by `seconds` of these controls.
void fly(const Controls& controls, float seconds);
// Render thread, once a frame while active: puts the free view exactly here (an MMD camera directing it). `forward` and
// `up` are unit vectors in the game's world; flying carries on from this view. `lens`: what it is filmed through,
// vertical degrees, 0 for the game's own (below, The lens): taken up with the view, so a cut changes both in one frame.
void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up, float lens = 0.f);
// The same for a view that rides a character's head (first person): the eye is not held within `reach` of where the
// free camera began, as the game draws a character, and the world round them, wherever they stand. Flying on from such
// a view may come back towards where it began, never go further (as after any view put beyond `reach`).
void ride(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up);
// The view shown now, in the game's world. False while the free camera does not have the view.
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up);
// The same with the view's right, as the game's world has it (its handedness is the game's).
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up, std::array<float, 3>& right);
// How far a view may go from where the free camera began, metres: the game draws the world around where it began.
constexpr float reach = 60.f;

// Whether the game's own HUD steps aside this frame (game/hud.h): the player wants it to, a scene is filmed, and the
// free camera has the view. Who moves that view makes no difference - the player flying, a shot, an MMD camera, another
// mod's rig or a character's own eyes (first person) are all the free camera's views - so nothing here asks. With the
// game's own camera showing, the HUD stays the game's.
constexpr bool hidesHud(bool wanted, bool performing, bool freeCamera, bool hasView) { return wanted && performing && freeCamera && hasView; }

// Keeps characters drawn when the free camera is close to them. The game hides a character its camera comes within
// about 0.8 m of (its "overlap character hide"): each frame its lens composer writes a flag for that into the camera's
// description, and while this is on and the free camera has the view, F.A.P.S clears that flag after the game's own
// routine has written it. The game's own camera is never touched: with the scene stopped or the free camera off, the
// game hides as it always did. Any thread; off by default; it takes hold from the next frame, and the lens hook goes in
// the first time it is wanted and the camera route is there (start()), never before.
// (Seen in game on 2.07.03: with the flag cleared they stay drawn.) Dev builds also take the switch from FAPS.ini [Debug]
// KeepCloseCharacters=1, read again every second, and [Debug] LogLens=1 logs what the lens is given.
void keepCloseCharacters(bool on);
// One line for Settings, one of: "off"; "on and working: ..." (the game set its flag and F.A.P.S cleared it, and how
// often); "on, but the game's hide flag was already clear ..." (then the flag is not what hides them); "on: ..." while it
// waits for a scene or for the free camera; "unavailable: ..." with why.
std::string keepCloseStatus(bool brief = false);
// Whether keeping is on and seen to work: the lens step is routed, and since it was last switched on the game has set
// its hide flag and F.A.P.S has cleared it. Until then directed cameras keep their distance from heads as they always
// have (game/stage.h, keepCloseCharacters). Any thread.
bool keepingClose();
// ---- The lens. The free camera films through the game's own, whatever the game or the player set it to, until a view
// asks for another: an MMD camera has a field of view of its own, frame by frame.
// Whether a view may ask for one: until then, and after, nothing of the game's lens is touched. Any thread.
void letLens(bool on);
// Whether that works here: the lens step is routed and the game's own field of view has been read where it should be.
// False until the free camera first has the view, and on a game version that keeps it elsewhere. Any thread.
bool lensSettable();
// Render thread: another lens for the view as it stands, for one that is flown or ridden. Ends with stop().
void setLens(float degrees);
// The game's own, as last read; 0 until it has been. And what the picture is filmed through now.
float gameLens();
float filmedLens();
// Why no view can have a lens of its own here, or empty.
std::string lensWhyNot();

// Whether keeping is asked for this frame (what ui/menu.cpp passes to keepCloseCharacters): by Settings' switch, and
// by first person whatever the switch says while it has the view of a scene filmed with the free camera - an eye in a
// head is always inside the distance the game hides at.
constexpr bool asksKeepClose(bool setting, bool performing, bool freeCamera, bool firstPersonHasView) {
    return setting || (performing && freeCamera && firstPersonHasView);
}

}
