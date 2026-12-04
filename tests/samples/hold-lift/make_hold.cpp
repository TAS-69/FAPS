// Makes two motions for an in-game hold test: a body lying face down, and a standing body whose right arm sweeps from
// low on its right up over its head to the left: the motions of this hold-lift sample. Built with the project root on
// the include path; make_hold.exe tests\samples\walk.glb tests\samples\hold-lift\motions
#include "core/motion.h"

#include <DirectXMath.h>
#include <cmath>
#include <cstdio>

using namespace faps;
using namespace DirectX;

namespace {
XMVECTOR v(const Vec3& p) { return XMVectorSet(p[0], p[1], p[2], 0); }
Vec3 out3(FXMVECTOR p) { XMFLOAT3 f; XMStoreFloat3(&f, p); return {f.x, f.y, f.z}; }
Quat outQ(FXMVECTOR q) { XMFLOAT4 f; XMStoreFloat4(&f, q); return {f.x, f.y, f.z, f.w}; }
XMVECTOR arcOf(FXMVECTOR a, FXMVECTOR b) {
    const auto x = XMVector3Normalize(a), y = XMVector3Normalize(b);
    const float d = XMVectorGetX(XMVector3Dot(x, y));
    if (d > .99999f) return XMQuaternionIdentity();
    auto axis = XMVector3Cross(x, y);
    if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-10f) axis = XMVectorSet(0, 0, 1, 0);
    return XMQuaternionRotationAxis(XMVector3Normalize(axis), std::acos(std::clamp(d, -1.f, 1.f)));
}
int parentOf(int s) {
    switch (s) {
    case sPelvis: return -1;
    case sLClavicle: case sRClavicle: case sNeck: return sSpine2;
    case sLThigh: case sRThigh: return sPelvis;
    default: return s - 1;
    }
}

struct Pose { std::array<XMVECTOR, sFingers> turn; XMVECTOR pelvis; };

// The reference stance: arms straight out, legs straight down, from the rest's own lengths.
std::array<XMVECTOR, sFingers> stanceOf(const Motion& m) {
    std::array<XMVECTOR, sFingers> p;
    for (int s = 0; s < sFingers; ++s) p[s] = v(m.rest[s]);
    for (int side = 0; side < 2; ++side) {
        const int arm = side ? sRUpperArm : sLUpperArm, leg = side ? sRThigh : sLThigh;
        const auto out = XMVectorSet(side ? -1.f : 1.f, 0, 0, 0), down = XMVectorSet(0, -1, 0, 0);
        const float upper = XMVectorGetX(XMVector3Length(v(m.rest[arm + 1]) - v(m.rest[arm])));
        const float lower = XMVectorGetX(XMVector3Length(v(m.rest[arm + 2]) - v(m.rest[arm + 1])));
        p[arm + 1] = p[arm] + out * upper;
        p[arm + 2] = p[arm + 1] + out * lower;
        const float thigh = XMVectorGetX(XMVector3Length(v(m.rest[leg + 1]) - v(m.rest[leg])));
        const float shin = XMVectorGetX(XMVector3Length(v(m.rest[leg + 2]) - v(m.rest[leg + 1])));
        p[leg + 1] = p[leg] + down * thigh;
        p[leg + 2] = p[leg + 1] + down * shin;
        p[leg + 3] = p[leg + 2] + (v(m.rest[leg + 3]) - v(m.rest[leg + 2]));
    }
    return p;
}

void fill(Motion& m, const std::vector<Pose>& poses, const std::array<XMVECTOR, sFingers>& stance, float floorGap) {
    m.frames = static_cast<unsigned>(poses.size());
    m.turns.clear();
    m.places.clear();
    std::vector<std::array<XMVECTOR, sFingers>> all;
    float low = 1e9f;
    for (const auto& pose : poses) {
        std::array<XMVECTOR, sFingers> place;
        for (int s = 0; s < sFingers; ++s) {
            const int parent = parentOf(s);
            place[s] = parent < 0 ? pose.pelvis : place[parent] + XMVector3Rotate(stance[s] - stance[parent], pose.turn[parent]);
            if (m.has[s]) low = (std::min)(low, XMVectorGetY(place[s]));
        }
        all.push_back(place);
        for (int s = 0; s < sCount; ++s) {
            if (!m.has[s]) continue;
            // Fingers turn with their hand.
            const int from = s < sFingers ? s : (s < sFingers + 15 ? sLHand : sRHand);
            m.turns.push_back(outQ(pose.turn[from]));
        }
    }
    const float lift = floorGap > 0.f ? floorGap - low : 0.f;
    for (auto& place : all)
        for (int s = 0; s < sFingers; ++s) m.places.push_back(out3(place[s] + XMVectorSet(0, lift, 0, 0)));
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const auto file = importMotion(argv[1]);
    if (file.motions.empty()) { std::printf("no motion: %s\n", file.error.c_str()); return 1; }
    const Motion& base = *file.motions[0];
    std::printf("base: %u frames, places per frame %zu, leg %.3f\n", base.frames, base.places.size() / (std::max)(1u, base.frames), base.leg);
    const auto stance = stanceOf(base);
    const float fps = 30.f, seconds = 9.f;
    const int frames = static_cast<int>(seconds * fps) + 1;

    // Lying face down: the whole body turned forward onto the floor, head ahead.
    {
        Motion m = base;
        m.name = "Lie face down";
        m.fps = fps;
        m.travels = false;
        m.yaw = 0.f;
        const auto prone = XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), -XM_PIDIV2);
        std::vector<Pose> poses(static_cast<std::size_t>(frames));
        for (auto& pose : poses) {
            pose.turn.fill(prone);
            // Arms down along the body.
            pose.turn[sLUpperArm] = pose.turn[sLForearm] = pose.turn[sLHand] =
                XMQuaternionMultiply(XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), -XM_PIDIV2 * .9f), prone);
            pose.turn[sRUpperArm] = pose.turn[sRForearm] = pose.turn[sRHand] =
                XMQuaternionMultiply(XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), XM_PIDIV2 * .9f), prone);
            pose.pelvis = XMVector3Rotate(stance[sPelvis], prone);
        }
        fill(m, poses, stance, .09f);
        const auto path = std::filesystem::path(argv[2]) / L"lie.motion";
        std::printf("lying: pelvis at %.2f %.2f %.2f, %s\n", m.places[sPelvis][0], m.places[sPelvis][1], m.places[sPelvis][2],
                    writeMotion(path, m) ? "written" : "NOT written");
    }
    // Standing, the right arm sweeping from low right, over the head, to high left; then back.
    {
        Motion m = base;
        m.name = "Lift over";
        m.fps = fps;
        m.travels = false;
        m.yaw = 0.f;
        const auto low = XMVector3Normalize(XMVectorSet(-.55f, -.75f, -.4f, 0));
        const auto high = XMVector3Normalize(XMVectorSet(.45f, .85f, -.3f, 0));
        std::vector<Pose> poses(static_cast<std::size_t>(frames));
        for (int f = 0; f < frames; ++f) {
            const float t = f / fps;
            // 0-1.5 s low, 1.5-5 s up and over, 5-6.5 s held, 6.5-8.5 s back down.
            float u = t < 1.5f ? 0.f : t < 5.f ? (t - 1.5f) / 3.5f : t < 6.5f ? 1.f : t < 8.5f ? 1.f - (t - 6.5f) / 2.f : 0.f;
            u = u * u * (3.f - 2.f * u);
            auto& pose = poses[static_cast<std::size_t>(f)];
            pose.turn.fill(XMQuaternionIdentity());
            const auto right = arcOf(XMVectorSet(-1, 0, 0, 0), XMVector3Normalize(XMVectorLerp(low, high, u) + XMVectorSet(0, 0, -.25f * std::sin(u * XM_PI), 0)));
            pose.turn[sRUpperArm] = pose.turn[sRForearm] = pose.turn[sRHand] = right;
            pose.turn[sLUpperArm] = pose.turn[sLForearm] = pose.turn[sLHand] = XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), -XM_PIDIV2 * .9f);
            pose.pelvis = stance[sPelvis];
        }
        fill(m, poses, stance, 0.f);
        const auto path = std::filesystem::path(argv[2]) / L"lift.motion";
        std::printf("lifting: %s\n", writeMotion(path, m) ? "written" : "NOT written");
    }
    return 0;
}
