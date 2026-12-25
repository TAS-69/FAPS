#pragma once

#include <string>
#include <string_view>

// The places on a body that locks hold: every key part, both sides.
namespace faps {

enum Spot : int {
    spHead, spNeck, spChest, spLBreast, spRBreast, spBelly, spHips, spBack, spLButtock, spRButtock,
    spLShoulder, spRShoulder, spLUpperArm, spRUpperArm, spLElbow, spRElbow, spLForearm, spRForearm,
    spLWrist, spRWrist, spLHand, spRHand,
    spLThigh, spRThigh, spLKnee, spRKnee, spLCalf, spRCalf, spLAnkle, spRAnkle, spLFoot, spRFoot,
    spCount
};

struct SpotInfo {
    const char* id;     // stored in packs; never changes
    const char* label;  // in English: lang::trc("body part", ...) draws it
};
const SpotInfo& spotInfo(int spot);
int spotIndex(std::string_view id);  // -1 when unknown
// The same part on the other side, or itself.
int mirrorSpot(int spot);

// The bones a character carries things on: what each hand holds, and where the game hangs sheathed weapons, shields and
// gear. Whatever hangs on one goes wherever that bone is put (core/pack.h, Attachment). The same bones, by the same
// names, on the game's people: what a character has on each depends on what they carry.
struct CarryInfo {
    const char* id;     // stored in packs; never changes
    const char* label;  // in English: lang::tr draws it
    const char* bone;   // the game's bone
};
int carryCount();
const CarryInfo& carryInfo(int index);
int carryIndex(std::string_view id);  // -1 when unknown

}
