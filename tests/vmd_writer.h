// Small MikuMikuDance files for tests: VMD motions (bones, face morphs, camera, IK switches) written as MMD writes them.
#pragma once

#include <windows.h>

#include <DirectXMath.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace vmdtest {

using V3 = std::array<float, 3>;
// An interpolation curve as MMD shows it: its two control points, x1, y1, x2, y2, 0 to 127.
using Curve = std::array<unsigned char, 4>;
constexpr Curve linear{20, 20, 107, 107};

inline std::array<float, 4> axisTurn(float x, float y, float z, float degrees) {
    using namespace DirectX;
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationAxis(XMVector3Normalize(XMVectorSet(x, y, z, 0)), XMConvertToRadians(degrees)));
    return {q.x, q.y, q.z, q.w};
}

// Shift-JIS, as MMD writes names.
inline std::string sjis(const wchar_t* text) {
    const int size = WideCharToMultiByte(932, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(size > 0 ? size - 1 : 0, '\0');
    if (size > 1) WideCharToMultiByte(932, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

struct Vmd {
    struct Bone {
        std::wstring name;
        std::uint32_t frame;
        V3 offset;
        std::array<float, 4> turn;
        std::array<Curve, 4> curves{linear, linear, linear, linear};  // x, y, z, rotation
    };
    struct Morph { std::wstring name; std::uint32_t frame; float weight; };
    struct Shot {
        std::uint32_t frame;
        float distance;
        V3 target, rotation;
        std::uint32_t fov;
        std::array<Curve, 6> curves{linear, linear, linear, linear, linear, linear};  // x, y, z, rotation, distance, view
    };
    struct Switch { std::uint32_t frame; std::wstring name; bool on; };
    std::vector<Bone> bones;
    std::vector<Morph> morphs;
    std::vector<Shot> shots;
    std::vector<Switch> switches;

    std::vector<unsigned char> bytes() const {
        std::vector<unsigned char> out;
        const auto put = [&](const void* data, std::size_t size) {
            const auto* p = static_cast<const unsigned char*>(data);
            out.insert(out.end(), p, p + size);
        };
        const auto text = [&](const std::string& value, std::size_t size) {
            std::string padded = value.substr(0, size);
            padded.resize(size, '\0');
            put(padded.data(), size);
        };
        const auto u32 = [&](std::uint32_t v) { put(&v, 4); };
        const auto f32 = [&](float v) { put(&v, 4); };
        text("Vocaloid Motion Data 0002", 30);
        text("Test model", 20);
        u32(static_cast<std::uint32_t>(bones.size()));
        for (const auto& b : bones) {
            text(sjis(b.name.c_str()), 15);
            u32(b.frame);
            for (const float v : b.offset) f32(v);
            for (const float v : b.turn) f32(v);
            // Four rows of sixteen: x1 of each channel, then y1, x2 and y2; the rows are repeated, shifted, by MMD.
            unsigned char curves[64]{};
            for (int channel = 0; channel < 4; ++channel)
                for (int control = 0; control < 4; ++control) curves[channel + control * 4] = b.curves[channel][control];
            put(curves, 64);
        }
        u32(static_cast<std::uint32_t>(morphs.size()));
        for (const auto& m : morphs) {
            text(sjis(m.name.c_str()), 15);
            u32(m.frame);
            f32(m.weight);
        }
        u32(static_cast<std::uint32_t>(shots.size()));
        for (const auto& s : shots) {
            u32(s.frame);
            f32(s.distance);
            for (const float v : s.target) f32(v);
            for (const float v : s.rotation) f32(v);
            // A camera stores each channel's curve as x1, x2, y1, y2.
            unsigned char curves[24]{};
            for (int channel = 0; channel < 6; ++channel) {
                const auto& c = s.curves[channel];
                curves[channel * 4 + 0] = c[0];
                curves[channel * 4 + 1] = c[2];
                curves[channel * 4 + 2] = c[1];
                curves[channel * 4 + 3] = c[3];
            }
            put(curves, 24);
            u32(s.fov);
            const unsigned char perspective = 0;
            put(&perspective, 1);
        }
        u32(0);  // lights
        u32(0);  // self-shadow
        u32(static_cast<std::uint32_t>(switches.size()));
        for (const auto& s : switches) {
            u32(s.frame);
            const unsigned char shown = 1;
            put(&shown, 1);
            u32(1);
            text(sjis(s.name.c_str()), 20);
            const unsigned char on = s.on ? 1 : 0;
            put(&on, 1);
        }
        return out;
    }
};

inline void write(const std::filesystem::path& file, const std::vector<unsigned char>& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}
