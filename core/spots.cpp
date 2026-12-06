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

namespace {
// Where each sits, from the game's player skeletons at rest: the right hand's sword hangs on the back or the left hip,
// the left hand's shield on the back.
constexpr CarryInfo carried[]{
    {"r_grip", "Right hand's grip", "Bip_Weapon_R"},
    {"l_grip", "Left hand's grip", "Bip_Weapon_L"},
    {"back_r", "Back (the right hand's)", "Bip_Weapon_R_Attach_In"},
    {"back_l", "Back (the left hand's)", "Bip_Weapon_L_Attach_In"},
    {"hip_l", "Left hip (the right hand's)", "B_WeaponIn_R_00"},
    {"hip_r", "Right hip (the left hand's)", "B_WeaponIn_L_00"},
    {"back_upper", "Upper back", "Bip_Weapon_Attach_In_02"},
    {"back_middle", "Middle of the back", "Bip_Weapon_Attach_In_01"},
    {"back_lower", "Lower back", "Bip_Weapon_Attach_In_00"},
    {"waist", "Back of the waist", "Bip_Weapon_Attach_In_Pelvis"},
    {"chest", "Front of the chest", "Bip_Weapon_Attach_In_03"},
    {"side", "Left side", "Bip_Weapon_C"},
};

}

const SpotInfo& spotInfo(int spot) { return spots[spot >= 0 && spot < spCount ? spot : spHead]; }

int carryCount() { return static_cast<int>(std::size(carried)); }
const CarryInfo& carryInfo(int index) { return carried[index >= 0 && index < carryCount() ? index : 0]; }
int carryIndex(std::string_view id) {
    for (int i = 0; i < carryCount(); ++i) if (id == carried[i].id) return i;
    return -1;
}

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
