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
    const char* label;  // shown
};
const SpotInfo& spotInfo(int spot);
int spotIndex(std::string_view id);  // -1 when unknown
// The same part on the other side, or itself.
int mirrorSpot(int spot);

}
