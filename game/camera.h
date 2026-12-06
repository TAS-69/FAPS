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
void prepare();
// Installs the route the first time; false when this game build lacks it.
bool start();
// Gives the game its camera back at once.
void stop();
bool active();
// What the route is doing, for the panel.
std::string status();

struct Controls {
    float forward = 0.f, right = 0.f, up = 0.f;  // -1 to 1
    float turnRight = 0.f, turnUp = 0.f;         // radians this frame
    bool fast = false, slow = false;
};
// Render thread, once a frame while active: moves the free view by `seconds` of these controls.
void fly(const Controls& controls, float seconds);
// Render thread, once a frame while active: puts the free view exactly here (an MMD camera directing it). `forward` and
// `up` are unit vectors in the game's world; flying carries on from this view.
void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up);
// The view shown now, in the game's world. False while the free camera does not have the view.
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up);
// The same with the view's right, as the game's world has it (its handedness is the game's).
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up, std::array<float, 3>& right);
// How far a view may go from where the free camera began, metres: the game draws the world around where it began.
constexpr float reach = 60.f;

}
