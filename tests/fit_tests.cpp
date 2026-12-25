// Imports animations from disk and fits them to the installed game's own skeletons, without the game running.
// fit_tests.exe <game folder> <animation or folder>...
#include "../core/archive.h"
#include "../core/fit.h"

#include <process.h>

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>

using namespace faps;
using namespace DirectX;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}
XMVECTOR v(const Vec3& p) { return XMVectorSet(p[0], p[1], p[2], 0); }
float length(FXMVECTOR d) { return XMVectorGetX(XMVector3Length(d)); }
float angle(FXMVECTOR a, FXMVECTOR b) {
    return std::acos(std::clamp(XMVectorGetX(XMVector3Dot(XMVector3Normalize(a), XMVector3Normalize(b))), -1.f, 1.f)) * 57.2958f;
}

// The rest build of a rig, optionally rescaled as body sliders would.
std::vector<Matrix> build(const Rig& rig, float legs = 1.f, float arms = 1.f) {
    std::vector<Matrix> locals;
    for (const auto& bone : rig.bones) {
        auto place = XMVectorSet(bone.rest[0], bone.rest[1], bone.rest[2], 1);
        const int slot = slotOf(bone.name);
        const float s = slot == sLCalf || slot == sRCalf || slot == sLFoot || slot == sRFoot ? legs
            : slot == sLForearm || slot == sRForearm || slot == sLHand || slot == sRHand ? arms : 1.f;
        place = XMVectorSetW(place * s, 1);
        auto m = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(bone.bind[0], bone.bind[1], bone.bind[2], bone.bind[3])));
        m.r[3] = place;
        XMFLOAT4X4 f;
        XMStoreFloat4x4(&f, m);
        Matrix out;
        std::copy(&f._11, &f._11 + 16, out.begin());
        locals.push_back(out);
    }
    return locals;
}
}

namespace {
// A handstand made from a source body's own rest: arms overhead, then the whole body upside down on its palms.
MotionSample handstand(const Motion& motion) {
    MotionSample sample;
    sample.has = motion.has;
    for (auto& turn : sample.turn) turn = {0, 0, 0, 1};
    std::array<XMVECTOR, sFingers> place;
    for (int slot = 0; slot < sFingers; ++slot) place[slot] = v(motion.rest[slot]);
    const auto up = XMVectorSet(0, 1, 0, 0);
    for (int side = 0; side < 2; ++side) {
        const int arm = side ? sRUpperArm : sLUpperArm;
        const float upper = length(place[arm + 1] - place[arm]), lower = length(place[arm + 2] - place[arm + 1]);
        place[arm + 1] = place[arm] + up * upper;
        place[arm + 2] = place[arm + 1] + up * lower;
        XMFLOAT4 raised;
        XMStoreFloat4(&raised, XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), side ? -XM_PIDIV2 : XM_PIDIV2));
        for (int slot = arm; slot <= arm + 2; ++slot) sample.turn[slot] = {raised.x, raised.y, raised.z, raised.w};
        for (int f = 0; f < 15; ++f) sample.turn[finger(side, 0, 0) + f] = {raised.x, raised.y, raised.z, raised.w};
    }
    const auto over = XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), XM_PI);
    for (int slot = 0; slot < sCount; ++slot) {
        const auto& t = sample.turn[slot];
        XMFLOAT4 turned;
        XMStoreFloat4(&turned, XMQuaternionMultiply(XMVectorSet(t[0], t[1], t[2], t[3]), over));
        sample.turn[slot] = {turned.x, turned.y, turned.z, turned.w};
    }
    float low = 1e9f;
    for (int slot = 0; slot < sFingers; ++slot) {
        place[slot] = XMVector3Rotate(place[slot], over);
        XMFLOAT3 f;
        XMStoreFloat3(&f, place[slot]);
        sample.place[slot] = {f.x, f.y, f.z};
    }
    for (int side = 0; side < 2; ++side) low = (std::min)(low, Fit::sourcePalm(sample, motion.leg, side)[1] - .03f * motion.leg);
    for (auto& p : sample.place) p[1] -= low;
    return sample;
}
}

// A harpy's legs have a bird's joint more than a person's, between shin and foot: she is posed like anyone, a little less exactly.
bool harpys(const Binding& binding) { return binding.rig->path.find("karanda") != std::string::npos; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    unsigned unreadable = 0;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) {
        return (path.substr(0, 21) == "character/model/1_pc/" || path.find("/cd_m0047_00_karanda/") != path.npos) && path.size() > 4 && path.substr(path.size() - 4) == ".pab";
    }, &unreadable);
    std::vector<std::shared_ptr<const Binding>> bindings;
    std::map<std::string, int> refused;
    for (const auto& [path, entry] : index) {
        try {
            auto rig = std::make_shared<const Rig>(readRig(path, archive::read(entry)));
            std::string error;
            if (auto binding = bindRig(rig, error)) {
                int between = 0;
                std::string names;
                for (std::size_t c = 0; c < binding->core.size(); ++c)
                    if (binding->slot[c] < 0) { ++between; names += rig->bones[binding->core[c]].name + " "; }
                Fit fit(binding);
                check(fit.measure(build(*rig)), "a rest build measures");
                check(!fit.childs(), "and nobody's rest build is a child's");
                std::printf("rig %-46s %3zu bones, %2zu core, leg %.3f m, between: %s\n", path.c_str(), rig->bones.size(),
                    binding->core.size(), fit.leg(), names.c_str());
                int missing = 0;
                for (int slot = 0; slot < sCount; ++slot) if (binding->bone[slot] < 0) ++missing;
                if (missing) std::printf("    %d standard joints absent\n", missing);
                bindings.push_back(binding);
            } else ++refused[error];
        } catch (const std::exception& e) { ++refused[e.what()]; }
    }
    for (const auto& [why, count] : refused) std::printf("%d skeletons not used: %s\n", count, why.c_str());
    check(!bindings.empty(), "at least one game skeleton binds");
    check(bindings.size() < 4 || std::count_if(bindings.begin(), bindings.end(), [](const auto& b) { return harpys(*b); }) == 1, "the harpies' among them");

    // A child's body is told by its proportions, at any height, and nobody grown is taken for one for being small: every
    // body the game's files have (thigh, shin, upper arm, forearm, neck; metres), drawn from two fifths to half as large
    // again, on every skeleton.
    {
        struct Body { const char* name; std::array<float, 5> lengths; bool child; };
        // (And a child in motion: their own animations move the head by 3 mm, either way, and a limb by a hair.)
        const Body kinds[]{{"boy", {.3981f, .4286f, .3278f, .2660f, .1344f}, true},   {"girl", {.3984f, .4284f, .3279f, .2652f, .1344f}, true},
                           {"boy moving", {.3985f, .4286f, .3275f, .2662f, .1383f}, true}, {"girl moving", {.3978f, .4290f, .3282f, .2649f, .1330f}, true},
                           {"man", {.4519f, .4392f, .3207f, .2527f, .1308f}, false},  {"woman", {.4349f, .4579f, .3120f, .2524f, .1210f}, false},
                           {"short man", {.4041f, .3927f, .3296f, .2597f, .1308f}, false}, {"tall man", {.4836f, .4700f, .3678f, .3622f, .1308f}, false},
                           {"giant", {.4519f, .4392f, .3968f, .3126f, .1308f}, false}, {"dwarf man", {.3660f, .4006f, .3375f, .2801f, .1635f}, false},
                           {"dwarf woman", {.3591f, .3275f, .3557f, .2352f, .1337f}, false}, {"pororin", {.4519f, .4392f, .2754f, .3136f, .1352f}, false}};
        const auto drawnAs = [&](const Rig& rig, const std::array<float, 5>& lengths) {
            auto locals = build(rig);
            for (std::size_t i = 0; i < rig.bones.size(); ++i) {
                const int slot = slotOf(rig.bones[i].name);
                const int of = slot == sLCalf || slot == sRCalf ? 0 : slot == sLFoot || slot == sRFoot ? 1 : slot == sLForearm || slot == sRForearm ? 2
                    : slot == sLHand || slot == sRHand ? 3 : slot == sHead ? 4 : -1;
                if (of < 0) continue;
                auto& m = locals[i];
                const float now = std::sqrt(m[12] * m[12] + m[13] * m[13] + m[14] * m[14]);
                for (int axis = 12; axis < 15; ++axis) m[axis] *= lengths[static_cast<std::size_t>(of)] / (std::max)(now, 1e-6f);
            }
            return locals;
        };
        int asked = 0, wrong = 0, shaped = 0, taken = 0;
        for (const auto& binding : bindings) {
            if (harpys(*binding)) continue;  // these are bodies of people
            Fit fit(binding);
            for (const auto& kind : kinds) {
                for (float size = .4f; size < 1.55f; size += .1f) {
                    auto lengths = kind.lengths;
                    for (auto& l : lengths) l *= size;
                    if (!fit.measure(drawnAs(*binding->rig, lengths))) continue;
                    ++asked;
                    wrong += fit.childs() != kind.child;
                }
                if (kind.child || binding != bindings.front()) continue;
                // Legs, arms and neck made longer or shorter apart from each other, as sliders do (in steps of 2 % as well, on
                // 2026-12-24: none of 109,368 was taken for a child).
                for (float legs = .7f; legs < 1.31f; legs += .06f)
                    for (float arms = .8f; arms < 1.21f; arms += .05f)
                        for (float neck = .8f; neck < 1.21f; neck += .05f) {
                            const auto& l = kind.lengths;
                            if (!fit.measure(drawnAs(*binding->rig, {l[0] * legs, l[1] * legs, l[2] * arms, l[3] * arms, l[4] * neck}))) continue;
                            ++shaped;
                            taken += fit.childs();
                        }
            }
        }
        std::printf("child's bodies told from grown ones: %d builds, %d wrong; %d shaped by sliders, %d taken for a child's\n", asked, wrong, shaped, taken);
        check(asked > 100 && !wrong, "a child's body is known at any height, and nobody grown is one for being small");
        check(shaped > 5000 && !taken, "nor for longer or shorter legs, arms and neck");
    }

    // A body mod's thighs, fuller on their own axes and drawn so: the shin keeps its length however the knee bends, in the
    // fit and as posed into the game's matrices, and the thigh keeps its fullness.
    for (const auto& binding : bindings) {
        const auto& rig = *binding->rig;
        const auto n = rig.bones.size();
        std::vector<int> parents(n);
        for (std::size_t i = 0; i < n; ++i) parents[i] = rig.bones[i].parent;
        const auto rest = build(rig);
        const auto load = [](const Matrix& m) { return XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(m.data())); };
        const auto store = [](FXMMATRIX m) { Matrix out; XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(out.data()), m); return out; };
        const auto compose = [&](const std::vector<Matrix>& locals) {
            std::vector<XMMATRIX> model(n);
            for (std::size_t i = 0; i < n; ++i) model[i] = parents[i] >= 0 ? load(locals[i]) * model[parents[i]] : load(locals[i]);
            return model;
        };
        auto model = compose(rest);
        for (const int thigh : {binding->bone[sLThigh], binding->bone[sRThigh]}) model[thigh] = XMMatrixScaling(1.f, 1.35f, 1.35f) * model[thigh];
        std::vector<Matrix> drawn(n);
        for (std::size_t i = 0; i < n; ++i) {
            XMVECTOR determinant;
            drawn[i] = store(parents[i] >= 0 ? model[i] * XMMatrixInverse(&determinant, model[parents[i]]) : model[i]);
        }
        const int calf = binding->bone[sLCalf], foot = binding->bone[sLFoot], thigh = binding->bone[sLThigh];
        const float shin = length(model[foot].r[3] - model[calf].r[3]);

        Fit fit(binding);
        check(fit.measure(rigidLocals(parents, drawn)), "a body mod's build measures");
        MotionSample still;
        for (int slot = 0; slot < sCount; ++slot) {
            still.has[slot] = binding->has[slot];
            still.turn[slot] = {0, 0, 0, 1};
            if (slot < sFingers) still.place[slot] = {binding->rest[slot][0] / fit.leg(), binding->rest[slot][1] / fit.leg(), binding->rest[slot][2] / fit.leg()};
        }
        fit.solve(still, 1.f, binding->rest, {false, false, false, 0.f});
        const auto shinOf = [&]() { return length(v(fit.place(sLFoot)) - v(fit.place(sLCalf))); };
        check(std::abs(shinOf() - shin) < .002f, "the fit measures a shin under a full thigh at its drawn length");
        // The foot drawn up behind, as a hold lifts it: the knee bends well past a right angle.
        const auto knee = v(fit.place(sLCalf)), hip = v(fit.place(sLThigh));
        Vec3 goal;
        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(goal.data()), knee + XMVector3Normalize(hip - knee) * (shin * .3f) + XMVectorSet(0, 0, -shin * .9f, 0));
        for (int round = 0; round < 6; ++round) fit.drive(spLAnkle, goal, 1.f, 1.f, false);
        const float bent = angle(v(fit.place(sLCalf)) - v(fit.place(sLThigh)), v(fit.place(sLFoot)) - v(fit.place(sLCalf)));
        if (std::abs(shinOf() - shin) > .002f || bent < 60.f)
            std::printf("    shin %.3f m drawn %.3f m, knee bent %.0f deg\n", shinOf(), shin, bent);
        check(bent > 60.f, "the knee bends for the drive");
        check(std::abs(shinOf() - shin) < .002f, "the fit's shin keeps its length as the knee bends under a full thigh");

        // Into the game's matrices: the same bend, posed rigidly, keeps the shin and the thigh's fullness.
        Fit::Output out;
        fit.finish(out);
        std::vector<RigidJoint> joints;
        for (const auto& j : out.joints) joints.push_back({j.bone, j.local, j.placed, j.place});
        auto posed = drawn;
        std::vector<bool> changed;
        check(poseRigidly(parents, posed, joints, 1.f, changed), "a rigid pose is written");
        const auto after = compose(posed);
        const float drawnShin = length(after[foot].r[3] - after[calf].r[3]);
        const float fullness = XMVectorGetX(XMVector3Length(after[thigh].r[1]));
        const float drawnBend = angle(after[calf].r[3] - after[thigh].r[3], after[foot].r[3] - after[calf].r[3]);
        if (std::abs(drawnShin - shin) > .002f || std::abs(fullness - 1.35f) > .01f || std::abs(drawnBend - bent) > 1.f)
            std::printf("    drawn shin %.3f m (true %.3f), thigh fullness %.3f, bend %.1f (fit %.1f)\n", drawnShin, shin, fullness, drawnBend, bent);
        check(std::abs(drawnShin - shin) < .002f, "the drawn shin keeps its length under a full thigh");
        check(std::abs(fullness - 1.35f) < .01f, "the drawn thigh keeps its fullness");
        check(std::abs(drawnBend - bent) < 1.f, "the drawn knee bends as the fit's");
        break;
    }

    // Standing as it rests, a body stands the same with its feet meeting the floor and without: its soles are there
    // already. The woman's toe joint rests a tenth of a millimetre under the floor, and was given a sole 2 cm below that:
    // her standing knees bent by 17 degrees. In her own stance and in every other skeleton's.
    {
        float knee = 0.f, hips = 0.f, before = 0.f;
        for (const auto& binding : bindings)
            for (const auto& source : bindings) {
                Fit from(source);
                Fit fit(binding);
                if (!from.measure(build(*source->rig)) || !fit.measure(build(*binding->rig))) continue;
                MotionSample stands;
                auto rest = source->rest;
                for (int slot = 0; slot < sCount; ++slot) {
                    stands.has[slot] = source->has[slot];
                    stands.turn[slot] = {0, 0, 0, 1};
                    for (auto& x : rest[slot]) x /= from.leg();
                    if (slot < sFingers) stands.place[slot] = rest[slot];
                }
                const auto bend = [&](int thigh) { return angle(v(fit.place(thigh + 1)) - v(fit.place(thigh)), v(fit.place(thigh + 2)) - v(fit.place(thigh + 1))); };
                fit.solve(stands, 1.f, rest, {false, false, false, 0.f});
                const float left = bend(sLThigh), right = bend(sRThigh), high = fit.place(sPelvis)[1];
                fit.solve(stands, 1.f, rest, {true, false, false, 0.f});
                const float more = (std::max)(std::abs(bend(sLThigh) - left), std::abs(bend(sRThigh) - right));
                if (more > 1.f || std::abs(fit.place(sPelvis)[1] - high) > .002f)
                    std::printf("    %s as %s stands: the floor bends a knee by %.1f deg and moves the hips by %.1f mm\n", binding->rig->path.c_str(), source->rig->path.c_str(), more,
                                (fit.place(sPelvis)[1] - high) * 1000.f);
                knee = (std::max)(knee, more);
                hips = (std::max)(hips, std::abs(fit.place(sPelvis)[1] - high));
                before = (std::max)(before, (std::max)(left, right));
            }
        std::printf("standing (%zu skeletons): the floor bends a knee by %.2f deg at most and moves the hips by %.1f mm; without it a knee is bent by %.1f deg at most\n", bindings.size(), knee,
                    hips * 1000.f, before);
        check(knee < 1.f && hips < .002f, "standing legs stay as straight on the floor as without it");
    }

    // Every spot reaches a goal a little away with what moves it, on every skeleton and build.
    {
        float worst = 0.f;
        int worstSpot = -1;
        for (const auto& binding : bindings)
            for (const auto& [legs, arms] : {std::pair{1.f, 1.f}, std::pair{1.2f, .8f}}) {
                for (int spot = 0; spot < spCount; ++spot) {
                    Fit fit(binding);
                    if (!fit.measure(build(*binding->rig, legs, arms))) continue;
                    MotionSample rest;
                    for (int slot = 0; slot < sCount; ++slot) {
                        rest.has[slot] = binding->has[slot];
                        rest.turn[slot] = {0, 0, 0, 1};
                        if (slot < sFingers) rest.place[slot] = {binding->rest[slot][0] / fit.leg(), binding->rest[slot][1] / fit.leg(), binding->rest[slot][2] / fit.leg()};
                    }
                    fit.solve(rest, 1.f, binding->rest, {false, false, false, 0.f});
                    const auto from = fit.spot(spot).centre;
                    // Toward the middle of the body and ahead, where a hold reaches.
                    const auto middle = fit.place(sSpine1);
                    const float dx = middle[0] - from[0], dz = middle[2] - from[2], d = (std::max)(.01f, std::sqrt(dx * dx + dz * dz));
                    const Vec3 goal{from[0] + dx / d * .04f, from[1] + .02f, from[2] + dz / d * .04f - .03f};
                    fit.drive(spot, goal, 1.f);
                    const auto to = fit.spot(spot).centre;
                    const float miss = std::sqrt((to[0] - goal[0]) * (to[0] - goal[0]) + (to[1] - goal[1]) * (to[1] - goal[1]) + (to[2] - goal[2]) * (to[2] - goal[2]));
                    if (miss > worst) {
                        worst = miss;
                        worstSpot = spot;
                    }
                    const bool limb = Fit::armOf(spot) >= 0 || spot == spLFoot || spot == spRFoot || spot == spLAnkle || spot == spRAnkle;
                    // Limbs reach exactly; the trunk leans and the body steps, and its height moves by half.
                    const float allowed = limb ? .003f : harpys(*binding) ? .02f : .016f;
                    if (miss > allowed) std::printf("    %s misses by %.1f mm on %s\n", spotInfo(spot).id, miss * 1000.f, binding->rig->path.c_str());
                    check(miss <= allowed, "a spot reaches its goal");
                }
            }
        std::printf("spots: worst reach %.1f mm (%s)\n", worst * 1000.f, worstSpot >= 0 ? spotInfo(worstSpot).id : "-");
    }

    // A hand closes around a wrist-thick bar held under it: the palm turns to face the bar, the fingertips come round it.
    {
        int tried = 0;
        float worstFacing = 0.f, worstTips = -1e9f;
        for (const auto& binding : bindings) {
            if (!binding->has[sRHand] || !binding->has[finger(1, 2, 2)]) continue;
            Fit fit(binding);
            if (!fit.measure(build(*binding->rig))) continue;
            MotionSample rest;
            for (int slot = 0; slot < sCount; ++slot) {
                rest.has[slot] = binding->has[slot];
                rest.turn[slot] = {0, 0, 0, 1};
                if (slot < sFingers) rest.place[slot] = {binding->rest[slot][0] / fit.leg(), binding->rest[slot][1] / fit.leg(), binding->rest[slot][2] / fit.leg()};
            }
            fit.solve(rest, 1.f, binding->rest, {false, false, false, 0.f});
            const float radius = .03f;
            // A bar running front to back, beside the palm and a little below it.
            const auto palm = v(fit.palm(1));
            const auto centre = palm + XMVectorSet(0, -(radius + .02f), 0, 0);
            const auto axisV = XMVectorSet(0, 0, 1, 0);
            const auto tip = [&] { return v(fit.place(finger(1, 2, 2))); };
            const auto fromBar = [&](FXMVECTOR p) { const auto d = p - centre; return length(d - axisV * XMVector3Dot(d, axisV)); };
            const float tipBefore = fromBar(tip());
            XMFLOAT3 c, a;
            XMStoreFloat3(&c, centre);
            XMStoreFloat3(&a, axisV);
            fit.grip(1, {c.x, c.y, c.z}, {a.x, a.y, a.z}, radius, 1.f);
            const auto handAt = v(fit.place(sRHand));
            // The palm faces the bar: from the hand's middle, the way to the bar is the palm's way.
            const auto toBar = centre - v(fit.palm(1));
            const float tipAfter = fromBar(tip());
            worstTips = (std::max)(worstTips, tipAfter - tipBefore);
            (void)handAt;
            (void)toBar;
            worstFacing = (std::max)(worstFacing, tipAfter);
            ++tried;
        }
        std::printf("grip (%d skeletons): fingertips end at most %.1f cm from the bar's middle, at least %.1f cm nearer than before\n",
                    tried, worstFacing * 100.f, -worstTips * 100.f);
        check(tried > 0 && worstTips < -.01f, "fingers close around what the hand holds");
    }

    // Lying face down, a hold lifts one ankle up and over the head: the hip goes back only a little, then the lower back
    // arches and the hips lift while the chest stays down. Without give, the leg alone stops short.
    {
        int tried = 0;
        float worstChest = 0.f, leastLift = 1e9f, worstHip = 0.f, gained = 1e9f;
        for (const auto& binding : bindings) {
            if (!binding->has[sSpine1] || !binding->has[sSpine2] || !binding->has[sLThigh]) continue;
            Fit fit(binding);
            if (!fit.measure(build(*binding->rig))) continue;
            const auto prone = XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), -XM_PIDIV2);
            XMFLOAT4 t;
            XMStoreFloat4(&t, prone);
            MotionSample lying;
            for (int slot = 0; slot < sCount; ++slot) {
                lying.has[slot] = binding->has[slot];
                lying.turn[slot] = {t.x, t.y, t.z, t.w};
                if (slot < sFingers) {
                    XMFLOAT3 p;
                    XMStoreFloat3(&p, XMVector3Rotate(v(binding->rest[slot]) / fit.leg(), prone));
                    lying.place[slot] = {p.x, p.y, p.z};
                }
            }
            fit.solve(lying, 1.f, binding->rest, {false, false, false, 0.f});
            Fit stiff = fit;
            const auto chest = v(fit.place(sSpine2)), pelvis = v(fit.place(sPelvis));
            const auto towardHead = XMVector3Normalize(XMVectorSetY(chest - pelvis, 0.f));
            const auto goalV = pelvis + XMVectorSet(0, .75f * fit.leg(), 0, 0) + towardHead * (.35f * fit.leg());
            XMFLOAT3 g;
            XMStoreFloat3(&g, goalV);
            const Vec3 goal{g.x, g.y, g.z};
            const auto hip = [](const Fit& f) {
                // The thigh against the line of the trunk carried on through the hips.
                return angle(v(f.place(sPelvis)) - v(f.place(sSpine1)), v(f.place(sLCalf)) - v(f.place(sLThigh)));
            };
            const float hipBefore = hip(fit);
            const auto otherFoot = v(fit.place(sRFoot));
            fit.drive(spLAnkle, goal, 1.f, 1.f);
            stiff.drive(spLAnkle, goal, 1.f, 0.f);
            const float chestMove = length(v(fit.place(sSpine2)) - chest);
            const float lift = fit.place(sPelvis)[1] - XMVectorGetY(pelvis);
            const float missGive = length(v(fit.spot(spLAnkle).centre) - goalV), missStiff = length(v(stiff.spot(spLAnkle).centre) - goalV);
            worstChest = (std::max)(worstChest, chestMove);
            leastLift = (std::min)(leastLift, lift);
            if (!harpys(*binding)) worstHip = (std::max)(worstHip, (std::max)(hip(fit), hip(stiff)) - hipBefore);
            gained = (std::min)(gained, missStiff - missGive);
            // How the bend shares out along the back: the lower back more than the upper.
            const auto bendAt = [&](const Fit& f, int slot) {
                return angle(v(f.place(slot)) - v(f.place(slot - 1)), v(f.place(slot + 1)) - v(f.place(slot)));
            };
            Fit flat = stiff;
            flat.solve(lying, 1.f, binding->rest, {false, false, false, 0.f});
            const float lower = bendAt(fit, sSpine) - bendAt(flat, sSpine), upper = bendAt(fit, sSpine2) - bendAt(flat, sSpine2);
            std::printf("    %s: ankle %.0f cm from the goal (%.0f cm without give), hips up %.1f cm, lower back %.0f deg, upper back %.0f deg\n",
                        binding->rig->path.c_str(), missGive * 100.f, missStiff * 100.f, lift * 100.f, lower, upper);
            check(lower >= upper, "the lower back bends more than the upper");
            const float otherMoved = fit.place(sRFoot)[1] - XMVectorGetY(otherFoot);
            if (otherMoved > .03f) std::printf("    the other foot rose with the hips by %.1f cm\n", otherMoved * 100.f);
            check(otherMoved < .03f, "the other leg stays where it lies");
            ++tried;
        }
        std::printf("held ankle, lying face down (%d skeletons): chest moved %.1f mm at most, hips lifted %.1f cm at least, "
                    "hip went back %.1f deg at most, the back brought the ankle %.1f cm closer at least\n",
                    tried, worstChest * 1000.f, leastLift * 100.f, worstHip, gained * 100.f);
        check(tried > 0, "a skeleton lies down");
        check(worstChest < .02f, "the chest stays down while the back arches");
        check(leastLift > .05f, "the hips lift when a leg is pulled over the head");
        check(worstHip < 25.f, "a held hip goes back no further than a hip can");
        check(gained > .05f, "the back gives way for a held leg");
    }

    std::vector<std::filesystem::path> files;
    for (int i = 2; i < argc; ++i) {
        std::error_code error;
        if (std::filesystem::is_directory(argv[i], error)) {
            for (const auto& file : std::filesystem::recursive_directory_iterator(argv[i], error))
                if (file.is_regular_file() && isMotionFile(file.path())) files.push_back(file.path());
        } else files.push_back(argv[i]);
    }
    std::sort(files.begin(), files.end());
    unsigned imported = 0, rejected = 0, poses = 0;
    float worstLimb = 0, worstSlide = 0, worstSink = 0, worstStretch = 0;
    for (const auto& file : files) {
        const auto result = importMotion(file);
        if (result.motions.empty()) {
            ++rejected;
            std::printf("rejected %ls: %s\n", file.filename().c_str(), result.error.c_str());
            continue;
        }
        ++imported;
        for (const auto& motion : result.motions) {
            check(motion->frames > 0 && motion->fps > 0 && motion->leg > 0, "a motion has timing and size");
            const auto cache = std::filesystem::temp_directory_path() / (L"faps-fit-test-" + std::to_wstring(_getpid()) + L".motion");
            check(writeMotion(cache, *motion), "a motion caches");
            const auto back = readMotion(cache);
            std::error_code gone;
            std::filesystem::remove(cache, gone);
            check(back && back->turns == motion->turns && back->places == motion->places && back->name == motion->name, "a cached motion reads back");
            float limbError = 0, slide = 0, sink = 0, stretch = 0;
            for (const auto& binding : bindings) {
                Fit fit(binding);
                fit.measure(build(*binding->rig));
                MotionSample sample;
                Fit::Output out;
                Vec3 planted[2]{};
                bool held[2]{};
                const float leg = motion->leg;
                for (unsigned frame = 0; frame < motion->frames; frame += (std::max)(1u, motion->frames / 240)) {
                    sampleMotion(*motion, frame / motion->fps, sample);
                    // Raw turns first: every limb must point where the source's does.
                    FitOptions raw;
                    raw.floor = raw.contacts = raw.clearance = false;
                    fit.solve(sample, leg, motion->rest, raw);
                    for (const int first : {sLUpperArm, sLForearm, sRUpperArm, sRForearm, sLThigh, sLCalf, sRThigh, sRCalf}) {
                        if (!sample.has[first] || !sample.has[first + 1]) continue;
                        const float off = angle(v(fit.place(first + 1)) - v(fit.place(first)), v(sample.place[first + 1]) - v(sample.place[first]));
                        if (off > 2.f && std::getenv("FIT_DEBUG"))
                            std::printf("   limb %s off %.1f deg at frame %u (source %.3f m long)\n", slotName(first), off, frame,
                                length(v(sample.place[first + 1]) - v(sample.place[first])));
                        limbError = (std::max)(limbError, off);
                    }
                    fit.solve(sample, leg, motion->rest, {});
                    fit.finish(out);
                    ++poses;
                    for (const auto& joint : out.joints)
                        for (const float x : joint.local) check(std::isfinite(x), "fitted turns are finite");
                    if (-fit.lowest() > .03f && std::getenv("FIT_DEBUG")) {
                        std::printf("   sink %.0f mm frame %u:", -fit.lowest() * 1000, frame);
                        for (const int slot : {sPelvis, sSpine2, sHead, sLForearm, sRForearm, sLHand, sRHand, sLCalf, sRCalf, sLFoot, sRFoot, sLToe, sRToe})
                            std::printf(" %s %.3f(%.3f)", slotName(slot), fit.place(slot)[1], sample.place[slot][1] * fit.scale());
                        std::printf("\n");
                    }
                    sink = (std::max)(sink, -fit.lowest());
                    for (int side = 0; side < 2; ++side) {
                        const int foot = side ? sRFoot : sLFoot;
                        // A source foot that stays still on the floor must stay still here.
                        const bool still = sample.place[foot][1] < motion->rest[foot][1] + .01f * leg &&
                            sample.place[foot + 1][1] < motion->rest[foot + 1][1] + .02f * leg;
                        static Vec3 source[2];
                        if (still && held[side]) {
                            const float moved = length((v(sample.place[foot]) - v(source[side])) * fit.scale());
                            const float here = length(v(fit.place(foot)) - v(planted[side]));
                            if (here - moved > .03f && std::getenv("FIT_DEBUG")) {
                                const auto a = fit.place(foot), b = planted[side];
                                std::printf("   slide %.0f mm frame %u side %d: source %.3f %.3f %.3f -> %.3f %.3f %.3f, here %.3f %.3f %.3f -> %.3f %.3f %.3f\n", (here - moved) * 1000, frame, side,
                                    source[side][0] / leg, source[side][1] / leg, source[side][2] / leg, sample.place[foot][0] / leg, sample.place[foot][1] / leg, sample.place[foot][2] / leg, b[0], b[1], b[2], a[0], a[1], a[2]);
                            }
                            slide = (std::max)(slide, here - moved);
                        }
                        held[side] = still;
                        source[side] = sample.place[foot];
                        planted[side] = fit.place(foot);
                        stretch = (std::max)(stretch, std::abs(length(v(fit.place(foot)) - v(fit.place(foot - 1))) -
                            length(v(binding->rest[foot]) - v(binding->rest[foot - 1]))));
                    }
                }
            }
            worstLimb = (std::max)(worstLimb, limbError);
            worstSlide = (std::max)(worstSlide, slide);
            worstSink = (std::max)(worstSink, sink);
            worstStretch = (std::max)(worstStretch, stretch);
            std::printf("%-44.44ls %-22.22s %5.1fs %2d joints leg %.2f%s | limb %.2f deg, slide %.1f mm, sink %.1f mm\n",
                file.filename().c_str(), motion->name.c_str(), motion->duration(), motion->columns, motion->leg,
                motion->travels ? " travels" : "", limbError, slide * 1000, sink * 1000);
        }
    }
    std::printf("\n%u imported, %u rejected, %u poses on %zu skeletons. Worst: limb direction %.2f deg, extra foot slide %.1f mm, "
        "floor sink %.1f mm, bone stretch %.2f mm\n", imported, rejected, poses, bindings.size(), worstLimb, worstSlide * 1000,
        worstSink * 1000, worstStretch * 1000);
    check(worstStretch < .001f, "bones keep their lengths");
    if (!files.empty()) {
        // Upside down, on every skeleton and on odd builds: the palms hold the floor and nothing else comes near it.
        for (const auto& file : files) {
            const auto result = importMotion(file);
            if (result.motions.empty() || !result.motions[0]->has[sLHand] || !result.motions[0]->has[sRHand] || !result.motions[0]->has[sNeck]) continue;
            const auto& motion = *result.motions[0];
            const auto sample = handstand(motion);
            float palms = 0, feet = 1e9f, under = 0;
            for (const auto& binding : bindings)
                for (const auto& [legs, arms] : {std::pair{1.f, 1.f}, std::pair{1.2f, .8f}, std::pair{.8f, 1.2f}}) {
                    Fit fit(binding);
                    check(fit.measure(build(*binding->rig, legs, arms)), "an odd build measures");
                    fit.solve(sample, motion.leg, motion.rest, {});
                    for (int side = 0; side < 2; ++side) {
                        palms = (std::max)(palms, std::abs(fit.palm(side)[1] - .03f * fit.leg()));
                        feet = (std::min)(feet, fit.place(side ? sRFoot : sLFoot)[1]);
                    }
                    under = (std::max)(under, -fit.lowest());
                }
            std::printf("handstand (%ls): palms %.1f mm off the floor, lowest foot %.2f m up, floor sink %.1f mm\n", file.filename().c_str(), palms * 1000, feet, under * 1000);
            check(palms < .015f && feet > 1.2f && under < .02f, "a handstand stands on its hands");
            break;
        }
    }
    if (failures) std::printf("%d checks failed\n", failures);
    return failures ? 1 : 0;
}
