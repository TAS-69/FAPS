#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// The game's character skeletons (.pab) and the standard humanoid joints they share with imported animations.
namespace faps {

using Bytes = std::vector<unsigned char>;
using Quat = std::array<float, 4>;     // x y z w
using Vec3 = std::array<float, 3>;
using Matrix = std::array<float, 16>;  // Row-major, row vectors: model = local * parent.

struct Bone {
    std::uint32_t hash = 0;  // 24-bit name hash
    std::int32_t parent = -1;
    std::string name;
    Quat bind{0, 0, 0, 1};  // rest rotation relative to the parent
    Vec3 rest{};            // rest position relative to the parent
    // The bone a skeleton variation (.pabc) keeps the bone's places against: its parent, but for a few (the tongue's
    // and the neck's front are kept against other bones). -1 when the skeleton does not say.
    std::int32_t second = -1;
};

struct Rig {
    std::string path;
    std::vector<Bone> bones;
    std::unordered_map<std::uint32_t, std::uint16_t> byHash;
    std::unordered_map<std::string, std::uint16_t> byName;

    int find(std::string_view name) const {
        const auto it = byName.find(std::string(name));
        return it == byName.end() ? -1 : it->second;
    }
};

// Reads a .pab skeleton. Throws std::runtime_error when the bytes are not one.
Rig readRig(std::string path, const Bytes& bytes);
// Whose body a game model is, by its file (character/model/1_pc/2_phw/phw_01.pab: human, woman; 19_ppdm/ppdm_01.pab: a
// man too): "male", "female", or empty when it does not say.
std::string bodySex(const std::string& modelPath);

// The standard humanoid joints. Source skeletons and game skeletons meet here.
enum Slot : int {
    sPelvis, sSpine, sSpine1, sSpine2, sNeck, sHead,
    sLClavicle, sLUpperArm, sLForearm, sLHand,
    sRClavicle, sRUpperArm, sRForearm, sRHand,
    sLThigh, sLCalf, sLFoot, sLToe,
    sRThigh, sRCalf, sRFoot, sRToe,
    sFingers,  // left then right, thumb to little, three joints each
    sCount = sFingers + 2 * 5 * 3
};
constexpr int finger(int side, int digit, int joint) { return sFingers + side * 15 + digit * 3 + joint; }

// The slot a joint name means (Mixamo, Blender and Rigify, Unreal, Unity, VRM, 3ds Max Biped, the game's own), or
// -1. `numberedSpine` reads spine1/2/3 as the three spine joints for skeletons without a plain "spine".
int slotOf(std::string_view name, bool numberedSpine = false);
const char* slotName(int slot);
// A Rigify deform bone (DEF-...). A Rigify export also holds control bones named like body parts (hips, chest, head),
// so a body whose hips are a deform bone is read from deform bones alone.
bool rigifyDeform(std::string_view name);

}
