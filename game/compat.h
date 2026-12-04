#pragma once

#include <string>
#include <vector>

// Other mods FAPS works with when they are there, none of them needed: what is loaded, and how FAPS goes with it.
namespace faps::compat {

// One line for each optional mod found in the game's folder or loaded, such as "Two Reasons body physics: loaded -
// it springs from the pose FAPS gives each character". Logged the first time it is asked for.
std::vector<std::string> describe();

// Two Reasons' body physics (BodyPhysics.asi, its versioned TwoReasons... exports), loaded in this game.
bool bodyPhysics();

}
