#pragma once

#include <string>

// A free camera while a scene plays: the view flies where the user moves it, and the game's own camera comes back
// untouched when the scene ends.
//
// The camera route - the pose update the game camera goes through each frame, and the scene node the renderer views
// from - is ported from Kliffhanger (native_camera.cpp, by TAS-69), itself from FAPS; the camera, scene node and lens
// layout comes from World Builder by Moon-yungg (MIT, see NOTICE-World-Builder.txt).
namespace faps::camera {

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

}
