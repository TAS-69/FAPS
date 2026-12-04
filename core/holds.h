#pragma once

#include "pack.h"
#include "timeline.h"

#include <functional>
#include <string>
#include <vector>

// Finds where an animation already has one character holding another - a hand on a wrist, palms together, a foot on a
// calf - and turns each steady contact into a lock, so it keeps holding whatever the bodies.
namespace faps {

std::vector<Lock> findHolds(const Pack& pack, const std::function<const Motion*(const std::string&)>& motion);

// "Lead's right hand on Partner's left wrist".
std::string describeLock(const Pack& pack, const Lock& lock);

}
