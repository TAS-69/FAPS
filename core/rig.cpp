#include "rig.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace faps {
namespace {

template<class T> T number(const Bytes& bytes, std::size_t at) {
    if (at > bytes.size() || sizeof(T) > bytes.size() - at) throw std::runtime_error("The skeleton file is truncated.");
    T value{};
    std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

std::string compact(std::string_view name) {
    const auto split = name.find_last_of(":|/");
    if (split != name.npos) name.remove_prefix(split + 1);
    // Skyrim tags its bones with a short code: "NPC L UpperArm [LUar]".
    if (const auto tag = name.find('['); tag != name.npos && tag > 0) name = name.substr(0, tag);
    std::string result;
    for (char c : name) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) result.push_back(c);
    }
    for (const std::string_view prefix : {"mixamorig", "bip001", "bip01", "ccbase", "jbipc", "jbipl", "jbipr", "jbip",
                                          "def", "valvebiped", "bip", "npc"}) {
        if (result.size() <= prefix.size() || result.compare(0, prefix.size(), prefix) != 0) continue;
        // VRM spells the side in its prefix: J_Bip_L_UpperArm.
        const char side = prefix == "jbipl" ? 'l' : prefix == "jbipr" ? 'r' : 0;
        result.erase(0, prefix.size());
        if (side) result.insert(result.begin(), side);
        break;
    }
    return result;
}

}

Rig readRig(std::string path, const Bytes& bytes) {
    if (number<std::uint32_t>(bytes, 0) != 0x20524150 || number<std::uint16_t>(bytes, 4) != 0x0501)
        throw std::runtime_error("Unsupported skeleton format.");
    const auto count = number<std::uint16_t>(bytes, 0x14);
    if (count < 10 || count > 2048) throw std::runtime_error("The skeleton has an invalid bone count.");
    Rig rig;
    rig.path = std::move(path);
    rig.bones.reserve(count);
    std::size_t at = 0x17;
    for (unsigned i = 0; i < count; ++i) {
        const auto header = number<std::uint32_t>(bytes, at);
        const auto length = header >> 24;
        if (!length || length > 80 || at + 305 + length > bytes.size())
            throw std::runtime_error("The skeleton has an invalid bone record.");
        Bone bone;
        bone.hash = header & 0xffffff;
        bone.name.assign(reinterpret_cast<const char*>(bytes.data() + at + 4), length);
        bone.parent = number<std::int32_t>(bytes, at + 4 + length);
        bone.bind = number<Quat>(bytes, at + 276 + length);
        bone.rest = number<Vec3>(bytes, at + 292 + length);
        const auto& q = bone.bind;
        const float norm = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
        if (bone.parent < -1 || bone.parent >= static_cast<int>(i) || !(std::abs(norm - 1.f) < .04f))
            throw std::runtime_error("The skeleton has an unsupported hierarchy or rest rotation.");
        rig.byHash.emplace(bone.hash, static_cast<std::uint16_t>(i));
        rig.byName.emplace(bone.name, static_cast<std::uint16_t>(i));
        rig.bones.push_back(std::move(bone));
        at += 305 + length;
    }
    // After the records (which start a byte before `at` counts from), when the header's flags have 0x10: each bone's
    // second parent, the bone its skeleton variations keep its places against.
    const auto flags = number<std::uint32_t>(bytes, 0x10);
    const auto table = at - 1;
    if ((flags & 0x10) && table + std::size_t(count) * 4 <= bytes.size())
        for (unsigned i = 0; i < count; ++i) {
            const auto second = number<std::int32_t>(bytes, table + std::size_t(i) * 4);
            if (second >= -1 && second < static_cast<int>(count)) rig.bones[i].second = second;
        }
    return rig;
}

bool rigifyDeform(std::string_view name) {
    const auto split = name.find_last_of(":|/");
    if (split != name.npos) name.remove_prefix(split + 1);
    return name.size() > 4 && name.compare(0, 4, "DEF-") == 0;
}

int slotOf(std::string_view raw, bool numberedSpine) {
    const auto name = compact(raw);
    const auto is = [&](std::initializer_list<std::string_view> names) {
        for (const auto candidate : names) if (name == candidate) return true;
        return false;
    };
    // Rigify numbers its whole trunk: DEF-spine is the hips, DEF-spine.001 to .003 the spine up to the chest, .004 and
    // .005 the neck (the lower leads), .006 the head.
    if (rigifyDeform(raw)) {
        if (is({"spine"})) return sPelvis;
        if (is({"spine001"})) return sSpine;
        if (is({"spine002"})) return sSpine1;
        if (is({"spine003"})) return sSpine2;
        if (is({"spine004"})) return sNeck;
        if (is({"spine005"})) return -1;
        if (is({"spine006"})) return sHead;
    }
    if (is({"pelvis", "hips", "hip"})) return sPelvis;
    if (numberedSpine) {
        if (is({"spine1", "spine01"})) return sSpine;
        if (is({"spine2", "spine02"})) return sSpine1;
        if (is({"spine3", "spine03", "spine4", "spine04", "spine5", "spine05"})) return sSpine2;
    }
    if (is({"spine", "spine01", "abdomen", "waist"})) return sSpine;
    if (is({"spine1", "spine02", "spine001", "chest"})) return sSpine1;
    if (is({"spine2", "spine03", "spine3", "spine04", "spine05", "spine002", "spine003", "upperchest"})) return sSpine2;
    if (is({"neck", "neck01", "neck1"})) return sNeck;
    if (is({"head", "head01"})) return sHead;

    int side = -1;
    // The side sits at either end of the name: LeftArm, arm_l, upper_arm.L.
    const auto sided = [&](std::string_view part) {
        if (part.empty()) return false;
        for (const std::string_view word : {"left", "right", "l", "r"}) {
            if (name.size() != word.size() + part.size()) continue;
            const std::string_view full(name);
            if ((full.substr(0, word.size()) == word && full.substr(word.size()) == part) ||
                (full.substr(0, part.size()) == part && full.substr(part.size()) == word)) {
                side = word.front() == 'l' ? 0 : 1;
                return true;
            }
        }
        return false;
    };
    static constexpr std::pair<std::string_view, int> aliases[] = {
        {"clavicle", sLClavicle}, {"collar", sLClavicle}, {"shoulder", sLClavicle},
        {"arm", sLUpperArm}, {"upperarm", sLUpperArm}, {"uparm", sLUpperArm},
        {"forearm", sLForearm}, {"lowerarm", sLForearm}, {"elbow", sLForearm},
        {"hand", sLHand}, {"wrist", sLHand},
        {"upleg", sLThigh}, {"upperleg", sLThigh}, {"thigh", sLThigh},
        {"leg", sLCalf}, {"lowerleg", sLCalf}, {"shin", sLCalf}, {"calf", sLCalf}, {"knee", sLCalf},
        {"foot", sLFoot}, {"ankle", sLFoot},
        {"toebase", sLToe}, {"toe", sLToe}, {"toes", sLToe}, {"toe0", sLToe}, {"ball", sLToe},
    };
    for (const auto& [part, slot] : aliases)
        if (sided(part))
            return slot + (slot < sLThigh ? (side ? sRClavicle - sLClavicle : 0) : (side ? sRThigh - sLThigh : 0));
    static constexpr std::string_view digits[]{"thumb", "index", "middle", "ring", "pinky"};
    static constexpr std::string_view phalanges[]{"proximal", "intermediate", "distal"};
    static constexpr std::string_view thumbs[]{"thumbmetacarpal", "thumbproximal", "thumbdistal"};
    for (int digit = 0; digit < 5; ++digit)
        for (int joint = 0; joint < 3; ++joint) {
            const auto own = std::string(digits[digit]);
            const auto alternative = digit == 4 ? std::string("little") : own;
            const auto ordinal = std::to_string(joint + 1), zero = "0" + ordinal;
            const auto biped = "finger" + std::to_string(digit) + (joint ? std::to_string(joint) : "");
            // Skyrim numbers every joint: Finger00 is the thumb's first, Finger12 the index's last.
            const auto skyrim = "finger" + std::to_string(digit) + std::to_string(joint);
            if (sided(biped) || sided(skyrim) || sided(own + ordinal) || sided(own + zero) || sided("hand" + own + ordinal) ||
                sided(alternative + ordinal) || sided(alternative + zero) || sided("f" + own + zero) ||
                (digit && sided(alternative + std::string(phalanges[joint]))) ||
                (!digit && sided(thumbs[joint])))
                return finger(side, digit, joint);
        }
    return -1;
}

const char* slotName(int slot) {
    static constexpr const char* names[]{"Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Head",
        "L Clavicle", "L UpperArm", "L Forearm", "L Hand", "R Clavicle", "R UpperArm", "R Forearm", "R Hand",
        "L Thigh", "L Calf", "L Foot", "L Toe", "R Thigh", "R Calf", "R Foot", "R Toe"};
    return slot >= 0 && slot < sFingers ? names[slot] : slot >= sFingers && slot < sCount ? "Finger" : "?";
}


std::string bodySex(const std::string& modelPath) {
    if (modelPath.find("cd_m0047_00_karanda") != std::string::npos) return "female";  // a harpy
    const auto slash = modelPath.find_last_of("/\\");
    const auto file = modelPath.substr(slash == std::string::npos ? 0 : slash + 1);
    const auto kind = file.substr(0, file.find('_'));
    const auto letter = [&](std::size_t i) { return static_cast<char>(std::tolower(static_cast<unsigned char>(kind[i]))); };
    // "phw", or with two letters for the people: "ppdm".
    if ((kind.size() != 3 && !(kind.size() == 4 && letter(0) == 'p')) || file.size() <= kind.size()) return {};
    const char last = letter(kind.size() - 1);
    return last == 'm' ? "male" : last == 'w' ? "female" : std::string();
}

}
