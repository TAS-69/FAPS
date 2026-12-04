#include "spots.h"

#include <iterator>

namespace faps {
namespace {
constexpr SpotInfo spots[]{
    {"head", "Head"}, {"neck", "Neck"}, {"chest", "Chest"}, {"l_breast", "Left breast"}, {"r_breast", "Right breast"},
    {"belly", "Belly"}, {"hips", "Hips"}, {"back", "Back"}, {"l_buttock", "Left buttock"}, {"r_buttock", "Right buttock"},
    {"l_shoulder", "Left shoulder"}, {"r_shoulder", "Right shoulder"}, {"l_upper_arm", "Left upper arm"}, {"r_upper_arm", "Right upper arm"},
    {"l_elbow", "Left elbow"}, {"r_elbow", "Right elbow"}, {"l_forearm", "Left forearm"}, {"r_forearm", "Right forearm"},
    {"l_wrist", "Left wrist"}, {"r_wrist", "Right wrist"}, {"l_hand", "Left hand"}, {"r_hand", "Right hand"},
    {"l_thigh", "Left thigh"}, {"r_thigh", "Right thigh"}, {"l_knee", "Left knee"}, {"r_knee", "Right knee"},
    {"l_calf", "Left calf"}, {"r_calf", "Right calf"}, {"l_ankle", "Left ankle"}, {"r_ankle", "Right ankle"},
    {"l_foot", "Left foot"}, {"r_foot", "Right foot"},
};
static_assert(std::size(spots) == spCount);
}

const SpotInfo& spotInfo(int spot) { return spots[spot >= 0 && spot < spCount ? spot : spHead]; }

int spotIndex(std::string_view id) {
    for (int i = 0; i < spCount; ++i) if (id == spots[i].id) return i;
    return -1;
}

int mirrorSpot(int spot) {
    if (spot < 0 || spot >= spCount) return spot;
    const std::string_view id = spots[spot].id;
    if (id.size() < 2 || id[1] != '_' || (id[0] != 'l' && id[0] != 'r')) return spot;
    std::string other(id);
    other[0] = id[0] == 'l' ? 'r' : 'l';
    const int found = spotIndex(other);
    return found < 0 ? spot : found;
}

}
