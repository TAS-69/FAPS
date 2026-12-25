#include "spots.h"

#include "lang.h"

#include <iterator>

namespace faps {
namespace {
constexpr SpotInfo spots[]{
    {"head", TRC_MARK("body part", "Head")}, {"neck", TRC_MARK("body part", "Neck")}, {"chest", TRC_MARK("body part", "Chest")},
    {"l_breast", TRC_MARK("body part", "Left breast")}, {"r_breast", TRC_MARK("body part", "Right breast")},
    {"belly", TRC_MARK("body part", "Belly")}, {"hips", TRC_MARK("body part", "Hips")}, {"back", TRC_MARK("body part", "Back")},
    {"l_buttock", TRC_MARK("body part", "Left buttock")}, {"r_buttock", TRC_MARK("body part", "Right buttock")},
    {"l_shoulder", TRC_MARK("body part", "Left shoulder")}, {"r_shoulder", TRC_MARK("body part", "Right shoulder")},
    {"l_upper_arm", TRC_MARK("body part", "Left upper arm")}, {"r_upper_arm", TRC_MARK("body part", "Right upper arm")},
    {"l_elbow", TRC_MARK("body part", "Left elbow")}, {"r_elbow", TRC_MARK("body part", "Right elbow")},
    {"l_forearm", TRC_MARK("body part", "Left forearm")}, {"r_forearm", TRC_MARK("body part", "Right forearm")},
    {"l_wrist", TRC_MARK("body part", "Left wrist")}, {"r_wrist", TRC_MARK("body part", "Right wrist")},
    {"l_hand", TRC_MARK("body part", "Left hand")}, {"r_hand", TRC_MARK("body part", "Right hand")},
    {"l_thigh", TRC_MARK("body part", "Left thigh")}, {"r_thigh", TRC_MARK("body part", "Right thigh")},
    {"l_knee", TRC_MARK("body part", "Left knee")}, {"r_knee", TRC_MARK("body part", "Right knee")},
    {"l_calf", TRC_MARK("body part", "Left calf")}, {"r_calf", TRC_MARK("body part", "Right calf")},
    {"l_ankle", TRC_MARK("body part", "Left ankle")}, {"r_ankle", TRC_MARK("body part", "Right ankle")},
    {"l_foot", TRC_MARK("body part", "Left foot")}, {"r_foot", TRC_MARK("body part", "Right foot")},
};
static_assert(std::size(spots) == spCount);
}

namespace {
// Where each sits, from the game's player skeletons at rest: the right hand's sword hangs on the back or the left hip,
// the left hand's shield on the back.
constexpr CarryInfo carried[]{
    // Translators: from here on where a character carries things. "Back (the right hand's)" is the place on the back for what
    // the right hand draws.
    {"r_grip", TR_MARK("Right hand's grip"), "Bip_Weapon_R"},
    {"l_grip", TR_MARK("Left hand's grip"), "Bip_Weapon_L"},
    {"back_r", TR_MARK("Back (the right hand's)"), "Bip_Weapon_R_Attach_In"},
    {"back_l", TR_MARK("Back (the left hand's)"), "Bip_Weapon_L_Attach_In"},
    {"hip_l", TR_MARK("Left hip (the right hand's)"), "B_WeaponIn_R_00"},
    {"hip_r", TR_MARK("Right hip (the left hand's)"), "B_WeaponIn_L_00"},
    {"back_upper", TR_MARK("Upper back"), "Bip_Weapon_Attach_In_02"},
    {"back_middle", TR_MARK("Middle of the back"), "Bip_Weapon_Attach_In_01"},
    {"back_lower", TR_MARK("Lower back"), "Bip_Weapon_Attach_In_00"},
    {"waist", TR_MARK("Back of the waist"), "Bip_Weapon_Attach_In_Pelvis"},
    {"chest", TR_MARK("Front of the chest"), "Bip_Weapon_Attach_In_03"},
    {"side", TR_MARK("Left side"), "Bip_Weapon_C"},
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
