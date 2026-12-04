// The simulated skeleton (core/sim.h) on the game's own skeletons, without the game: bodies hung by a hold, led by a
// holder, and chained three together keep every joint in range, meet their holds exactly and move smoothly.
// sim_tests.exe <game folder>
#include "../core/archive.h"
#include "../core/sim.h"

#include <DirectXMath.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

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
Vec3 store(FXMVECTOR p) { XMFLOAT3 f; XMStoreFloat3(&f, p); return {f.x, f.y, f.z}; }
float length(FXMVECTOR d) { return XMVectorGetX(XMVector3Length(d)); }

std::vector<Matrix> restBuild(const Rig& rig) {
    std::vector<Matrix> locals;
    for (const auto& bone : rig.bones) {
        auto m = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(bone.bind[0], bone.bind[1], bone.bind[2], bone.bind[3])));
        m.r[3] = XMVectorSet(bone.rest[0], bone.rest[1], bone.rest[2], 1);
        Matrix out;
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(out.data()), m);
        locals.push_back(out);
    }
    return locals;
}

// A standing animation pose of a body, its hips at `at` and turned `yaw` about the vertical.
SimPose standing(const Fit& fit, FXMVECTOR at, float yaw) {
    SimPose pose;
    const auto turn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), yaw);
    for (int s = 0; s < sFingers; ++s) {
        const auto q = fit.referenceTurn(s);
        XMFLOAT4 t;
        XMStoreFloat4(&t, XMQuaternionNormalize(XMQuaternionMultiply(XMVectorSet(q[0], q[1], q[2], q[3]), turn)));
        pose.turn[static_cast<std::size_t>(s)] = {t.x, t.y, t.z, t.w};
    }
    pose.hips = store(at);
    return pose;
}

// The body's weight on the floor: all of it while its lowest part is down, none a hand's breadth up.
float supportOf(const SimBody& body, float floor) {
    float low = 1e9f;
    for (int s = 0; s < sFingers; ++s) low = (std::min)(low, body.place(s)[1]);
    const float t = std::clamp(1.f - (low - floor - .05f) / .12f, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float centreDrift(const SimBody& body, const Vec3& pin) { return length(XMVectorSetY(v(body.centre()) - v(pin), 0.f)); }
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view p) { return p == "character/model/1_pc/2_phw/phw_01.pab" || p == "character/model/1_pc/1_phm/phm_01.pab"; });
    std::shared_ptr<const Binding> woman, man;
    for (const auto& [path, entry] : index) {
        std::string error;
        auto binding = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
        (path.find("phw") != std::string::npos ? woman : man) = binding;
    }
    check(woman && man, "the game's skeletons read");
    if (!woman || !man) return 1;
    Fit herFit(woman), hisFit(man);
    check(herFit.measure(restBuild(*woman->rig)) && hisFit.measure(restBuild(*man->rig)), "the builds measure");
    constexpr float dt = 1.f / 60.f;
    if (const char* speed = std::getenv("FAPS_SIM_SPEED")) simSettings().speed = static_cast<float>(std::atof(speed));

    // ---- Lifted by an ankle: she hangs upside down under it ----
    {
        SimBody her;
        her.build(herFit);
        const auto anim = standing(herFit, XMVectorSet(0, v(herFit.place(sPelvis)).m128_f32[1], 0, 0), 0.f);
        her.animate(anim);
        float floor = 1e9f;
        for (int s = 0; s < sFingers; ++s) floor = (std::min)(floor, her.place(s)[1]);
        floor -= .04f;
        her.floor = floor;
        const auto start = v(her.place(sLFoot));
        const auto top = XMVectorSet(XMVectorGetX(start), floor + 2.3f, XMVectorGetZ(start), 0);
        float worstMiss = 0.f, worstJump = 0.f, worstClamp = 0.f;
        bool inRange = true;
        int settled = -1;  // the frame from which her weight stays within 10 cm of the line under the hold
        Vec3 lastFoot = her.place(sRFoot), lastStep{};
        double spent = 0.;
        for (int frame = 0; frame < 420; ++frame) {
            const float rise = std::clamp(frame / 150.f, 0.f, 1.f);
            const float eased = rise * rise * (3.f - 2.f * rise);
            SimHold hold;
            hold.a = 0;
            hold.slotA = sLFoot;
            hold.pointA = pointOnJoint(sLFoot);
            hold.b = -1;
            hold.place = store(XMVectorLerp(start, top, eased));
            // Her weight goes over to the hold gradually, as the stage does it: no faster than over two thirds of a second.
            const float support = std::clamp(supportOf(her, floor), her.support - 1.5f * dt, her.support + 1.5f * dt);
            her.support = support;
            for (int s = 0; s < sFingers; ++s) her.authority[static_cast<std::size_t>(s)] = .08f + .92f * support;
            her.authority[sPelvis] = .25f;  // a held body's place is the holds' as much as her animation's
            for (const int s : {sLThigh, sLCalf, sLFoot, sLToe}) her.authority[static_cast<std::size_t>(s)] = .02f;
            for (const int s : {sSpine, sSpine1, sSpine2}) her.authority[static_cast<std::size_t>(s)] = .3f + .3f * support;
            her.animate(anim);
            std::vector<SimBody*> group{&her};
            const auto began = std::chrono::steady_clock::now();
            const auto report = solveGroup(group, {hold}, dt);
            spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            worstMiss = (std::max)(worstMiss, length(v(her.place(sLFoot)) - v(hold.place)));
            if (centreDrift(her, her.place(sLFoot)) < .1f && her.support < .01f) {
                if (settled < 0) settled = frame;
            } else settled = -1;
            worstClamp = (std::max)(worstClamp, report.clamped);
            inRange = inRange && withinRange(her);
            const auto step = v(her.place(sRFoot)) - v(lastFoot);
            if (frame > 2 && length(step - v(lastStep)) > worstJump) {
                worstJump = length(step - v(lastStep));
                std::printf("  hang %3d: free foot jerks %.0f mm (support %.2f, clamped %.2f, %d rounds)\n", frame, worstJump * 1000.f, support,
                            report.clamped, report.iterations);
            }
            lastStep = store(step);
            lastFoot = her.place(sRFoot);
            if (std::getenv("FAPS_SIM_TRACE") && frame >= 55 && frame <= 95) {
                const auto f = her.place(sRFoot), c = her.centre();
                std::printf("    %3d support %.2f free foot %.3f %.3f %.3f  hips %.3f %.3f %.3f  centre y %.3f held foot y %.3f knee %.2f hip %.2f %.2f\n", frame, support,
                            f[0], f[1], f[2], her.place(sPelvis)[0], her.place(sPelvis)[1], her.place(sPelvis)[2], c[1], her.place(sLFoot)[1],
                            her.numbers(sLCalf)[0], her.numbers(sLThigh)[0], her.numbers(sLThigh)[1]);
            }
            if (frame % 60 == 0 || frame == 419) {
                const auto hip = her.numbers(sLThigh), knee = her.numbers(sLCalf), spine = her.numbers(sSpine);
                std::printf("  hang %3d: support %.2f  foot %.2f  hips %.2f  head %.2f  free foot %.2f  off the line %.2f m | held hip %.2f %.2f %.2f knee %.2f spine %.2f %.2f\n",
                            frame, support, her.place(sLFoot)[1], her.place(sPelvis)[1], her.place(sHead)[1], her.place(sRFoot)[1],
                            centreDrift(her, hold.place), hip[0], hip[1], hip[2], knee[0], spine[0], spine[1]);
            }
        }
        std::printf("hang by an ankle: held foot %.1f mm from the hold at most, every joint in range: %s, free foot's largest jerk %.0f mm, %.2f ms a frame, settled under the hold %.2f s after she began to rise\n",
                    worstMiss * 1000.f, inRange ? "yes" : "no", worstJump * 1000.f, spent * 1000. / 420., settled * dt);
        check(worstMiss < .001f, "a held foot stays exactly in the hold");
        check(inRange, "every joint stays within its range while hanging");
        // The game's skeleton takes the simulated pose exactly: put on the fit, every joint sits where the body has it.
        {
            Fit copy = herFit;
            std::array<Quat, sCount> turns{};
            std::array<bool, sCount> set{};
            for (int s = 0; s < sFingers; ++s) {
                turns[static_cast<std::size_t>(s)] = her.turn(s);
                set[static_cast<std::size_t>(s)] = woman->has[static_cast<std::size_t>(s)] && woman->at[static_cast<std::size_t>(s)] >= 0;
            }
            copy.setReferenceTurns(turns, set, her.place(sPelvis));
            float apart = 0.f;
            for (int s = 0; s < sFingers; ++s)
                if (set[static_cast<std::size_t>(s)]) apart = (std::max)(apart, length(v(copy.place(s)) - v(her.place(s))));
            std::printf("hang by an ankle: the game's skeleton put in the simulated pose, its joints %.2f mm from the body's\n", apart * 1000.f);
            check(apart < .0005f, "the game's skeleton takes the simulated pose exactly");
        }
        check(her.place(sHead)[1] < her.place(sPelvis)[1] && her.place(sPelvis)[1] < her.place(sLFoot)[1], "lifted by an ankle she hangs upside down");
        check(her.place(sRFoot)[1] < her.place(sLFoot)[1] - .3f, "her free leg hangs lower than the held one");
        check(her.place(sRFoot)[1] < her.place(sRThigh)[1] + .2f, "her free leg falls from her hip rather than pointing up");
        check(centreDrift(her, her.place(sLFoot)) < .3f, "her weight settles under the hold");
        check(worstJump < .03f, "she swings without jerks");
    }

    // ---- A holder leads: he steps back holding her hand; she comes with it, he is not bent for it ----
    {
        SimBody him, her;
        him.build(hisFit);
        her.build(herFit);
        const float hisHips = v(hisFit.place(sPelvis)).m128_f32[1], herHips = v(herFit.place(sPelvis)).m128_f32[1];
        auto hisAnim = standing(hisFit, XMVectorSet(0, hisHips, 0, 0), 0.f);
        const auto herAnim = standing(herFit, XMVectorSet(-.9f, herHips, -.7f, 0), XM_PI);
        him.animate(hisAnim);
        her.animate(herAnim);
        float floor = 1e9f;
        for (int s = 0; s < sFingers; ++s) floor = (std::min)(floor, (std::min)(him.place(s)[1], her.place(s)[1]));
        him.floor = her.floor = floor - .04f;
        him.leads = true;
        him.authority[sRHand] = him.authority[sRForearm] = .5f;
        // Her right hand in his right hand, as they are now.
        SimHold hold;
        hold.a = 1;
        hold.slotA = sRHand;
        hold.pointA = pointOnJoint(sRHand);
        hold.b = 0;
        hold.slotB = sRHand;
        hold.pointB = pointOnJoint(sRHand, him.offsetOf(sRHand, her.place(sRHand)));
        hold.turns = true;
        {
            const auto q = XMQuaternionMultiply(XMVectorSet(her.turn(sRHand)[0], her.turn(sRHand)[1], her.turn(sRHand)[2], her.turn(sRHand)[3]),
                                                XMQuaternionInverse(XMVectorSet(him.turn(sRHand)[0], him.turn(sRHand)[1], him.turn(sRHand)[2], him.turn(sRHand)[3])));
            XMFLOAT4 t;
            XMStoreFloat4(&t, q);
            hold.turnB = {t.x, t.y, t.z, t.w};
        }
        float worstMiss = 0.f, worstChest = 0.f, worstTurn = 0.f;
        bool inRange = true;
        for (int frame = 0; frame < 240; ++frame) {
            const float back = 1.5f * std::clamp(frame / 180.f, 0.f, 1.f);
            hisAnim.hips = {back, hisHips, back * .5f};
            him.animate(hisAnim);
            her.animate(herAnim);
            her.support = supportOf(her, her.floor);
            for (auto& a : her.authority) a = .3f + .7f * her.support;
            her.authority[sPelvis] = .25f;
            for (const int s : {sRUpperArm, sRForearm, sRHand}) her.authority[static_cast<std::size_t>(s)] = .05f;
            std::vector<SimBody*> group{&him, &her};
            const auto report = solveGroup(group, {hold}, dt);
            worstMiss = (std::max)(worstMiss, length(v(her.pointOn(sRHand, {})) - v(him.pointOn(hold.pointB))));
            worstTurn = (std::max)(worstTurn, report.worstTurn);
            // His chest: where his animation puts it, hips carried with it.
            SimBody alone;
            alone.build(hisFit);
            alone.animate(hisAnim);
            worstChest = (std::max)(worstChest, length(v(him.place(sSpine2)) - v(alone.place(sSpine2))));
            inRange = inRange && withinRange(her) && withinRange(him);
        }
        std::printf("holder leads: hands %.1f mm apart at most, turned %.1f deg apart, his chest %.0f mm from his animation, joints in range: %s, she moved %.2f m\n",
                    worstMiss * 1000.f, worstTurn * 57.3f, worstChest * 1000.f, inRange ? "yes" : "no", length(v(her.place(sPelvis)) - v(herAnim.hips)));
        check(worstMiss < .001f, "a held hand stays exactly in the holding hand");
        check(worstChest < .03f, "the holder's own body keeps to his animation");
        check(inRange, "every joint of both stays within its range");
        check(length(v(her.place(sPelvis)) - v(herAnim.hips)) > .5f, "she comes along with his hand");
    }

    // ---- Her animation leads what no hold has: held by a wrist that goes where her animation puts it, her free arm
    // swinging fast and her back bending keep to it exactly ----
    {
        SimBody her;
        her.build(herFit);
        const float hips = v(herFit.place(sPelvis)).m128_f32[1];
        auto anim = standing(herFit, XMVectorSet(0, hips, 0, 0), 0.f);
        const auto still = anim;
        her.animate(anim);
        float floor = 1e9f;
        for (int s = 0; s < sFingers; ++s) floor = (std::min)(floor, her.place(s)[1]);
        her.floor = floor - .04f;
        SimBody alone;
        alone.build(herFit);
        float worst = 0.f;
        for (int frame = 0; frame < 240; ++frame) {
            const float t = frame * dt;
            anim = still;
            const auto swing = XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), .9f * std::sin(t * 2.f * XM_PI * 2.5f));
            const auto bow = XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), .5f * std::sin(t * 2.f * XM_PI * .8f));
            for (int s = 0; s < sFingers; ++s) {
                const bool arm = s == sLUpperArm || s == sLForearm || s == sLHand;
                const bool above = s != sPelvis && s != sLThigh && s != sRThigh && s != sLCalf && s != sRCalf && s != sLFoot && s != sRFoot &&
                                   s != sLToe && s != sRToe;
                auto q = XMVectorSet(still.turn[static_cast<std::size_t>(s)][0], still.turn[static_cast<std::size_t>(s)][1],
                                     still.turn[static_cast<std::size_t>(s)][2], still.turn[static_cast<std::size_t>(s)][3]);
                if (arm) q = XMQuaternionMultiply(q, swing);
                if (above) q = XMQuaternionMultiply(q, bow);
                XMFLOAT4 f;
                XMStoreFloat4(&f, XMQuaternionNormalize(q));
                anim.turn[static_cast<std::size_t>(s)] = {f.x, f.y, f.z, f.w};
            }
            alone.reset();
            alone.animate(anim);
            her.animate(anim);
            her.support = 1.f;
            for (auto& a : her.authority) a = 1.f;
            her.authority[sPelvis] = .25f;
            for (const int s : {sRUpperArm, sRForearm, sRHand}) her.authority[static_cast<std::size_t>(s)] = .05f;
            SimHold hold;
            hold.a = 0;
            hold.slotA = sRHand;
            hold.pointA = pointOnJoint(sRHand);
            hold.place = alone.place(sRHand);
            std::vector<SimBody*> group{&her};
            solveGroup(group, {hold}, dt);
            for (const int s : {sLHand, sHead, sLUpperArm, sRFoot})
                worst = (std::max)(worst, length(v(her.place(s)) - v(alone.place(s))));
        }
        std::printf("animation leads: free arm and head %.1f mm from the animation at most\n", worst * 1000.f);
        check(worst < .005f, "what no hold has keeps to the animation");
    }

    // ---- A cut in her animation starts her body again from it; walking, even over a long frame, does not ----
    {
        SimBody her;
        her.build(herFit);
        const float hips = v(herFit.place(sPelvis)).m128_f32[1];
        float x = 0.f;
        her.animate(standing(herFit, XMVectorSet(x, hips, 0, 0), 0.f));
        for (int frame = 0; frame < 120; ++frame) {
            const float step = frame == 60 ? .25f : 1.f / 60.f;  // one long frame at walking pace
            x += 1.4f * step;
            her.animate(standing(herFit, XMVectorSet(x, hips, 0, 0), 0.f), step);
            std::vector<SimBody*> group{&her};
            solveGroup(group, {}, step);
        }
        const int steady = her.cuts();
        // Somewhere else at once, and turned round: the body is where the animation is the frame it cuts.
        her.animate(standing(herFit, XMVectorSet(x + 2.f, hips, 1.f, 0), XM_PI), 1.f / 60.f);
        std::vector<SimBody*> group{&her};
        solveGroup(group, {}, 1.f / 60.f);
        const float off = length(v(her.place(sHead)) - v(her.animPlace(sHead)));
        std::printf("a cut: walking %d cuts, then a cut taken %s, the head %.1f mm from the animation after it\n", steady,
                    her.cuts() > steady ? "as one" : "as nothing", off * 1000.f);
        check(steady == 0, "steady movement is not taken for a cut");
        check(her.cuts() == steady + 1 && off < .005f, "a cut in the animation starts the body again from it");
    }

    // ---- A shaping mod's wider thighs, measured from her drawn bones: her thighs only ----
    {
        auto locals = restBuild(*woman->rig);
        const auto plain = measureGirth(*woman->rig, locals);
        for (std::size_t i = 0; i < woman->rig->bones.size(); ++i) {
            const auto& name = woman->rig->bones[i].name;
            if (name.find("Thigh") == std::string::npos || name.rfind("Bip01", 0) != 0) continue;
            // Wider across the bone: the two axes its child does not run along.
            int along = 0;
            float longest = 0.f;
            for (std::size_t c = 0; c < woman->rig->bones.size(); ++c) {
                if (woman->rig->bones[c].parent != static_cast<int>(i)) continue;
                for (int k = 0; k < 3; ++k)
                    if (std::abs(locals[c][12 + k]) > longest) {
                        longest = std::abs(locals[c][12 + k]);
                        along = k;
                    }
            }
            float scale[3]{1.3f, 1.3f, 1.3f};
            scale[along] = 1.f;
            auto m = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(locals[i].data()));
            m = XMMatrixScaling(scale[0], scale[1], scale[2]) * m;
            XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(locals[i].data()), m);
        }
        const auto wide = measureGirth(*woman->rig, locals);
        std::printf("girth from drawn bones: unshaped thighs %.2f chest %.2f; shaped thighs %.2f, chest %.2f, calves %.2f\n", plain.thighs, plain.chest, wide.thighs,
                    wide.chest, wide.calves);
        check(std::abs(plain.thighs - 1.f) < .01f && std::abs(plain.chest - 1.f) < .01f, "an unshaped body measures as it is made");
        check(std::abs(wide.thighs - 1.3f) < .02f && std::abs(wide.chest - 1.f) < .01f && std::abs(wide.calves - 1.f) < .01f,
              "a shaping mod's wider thighs measure as wider thighs, and nothing else");
    }

    // ---- Three in a chain: A holds B's wrist, B holds C's ----
    {
        std::vector<SimBody> bodies(3);
        std::vector<SimPose> anims(3);
        const float hips = v(herFit.place(sPelvis)).m128_f32[1];
        for (int b = 0; b < 3; ++b) {
            bodies[static_cast<std::size_t>(b)].build(herFit);
            anims[static_cast<std::size_t>(b)] = standing(herFit, XMVectorSet(b * .75f, hips, 0, 0), 0.f);
            bodies[static_cast<std::size_t>(b)].animate(anims[static_cast<std::size_t>(b)]);
        }
        float floor = 1e9f;
        for (const auto& b : bodies) for (int s = 0; s < sFingers; ++s) floor = (std::min)(floor, b.place(s)[1]);
        for (auto& b : bodies) b.floor = floor - .04f;
        std::vector<SimHold> holds(2);
        for (int k = 0; k < 2; ++k) {
            auto& h = holds[static_cast<std::size_t>(k)];
            h.a = k + 1;  // the held one moves
            h.slotA = sRHand;
            h.pointA = pointOnJoint(sRHand);
            h.b = k;
            h.slotB = sLHand;
            h.pointB = pointOnJoint(sLHand, bodies[static_cast<std::size_t>(k)].offsetOf(sLHand, bodies[static_cast<std::size_t>(k + 1)].place(sRHand)));
        }
        bodies[0].leads = true;
        float worst = 0.f;
        bool inRange = true;
        double spent = 0.;
        for (int frame = 0; frame < 180; ++frame) {
            anims[0].hips = {-.4f * std::clamp(frame / 120.f, 0.f, 1.f), hips, .3f * std::clamp(frame / 120.f, 0.f, 1.f)};
            for (int b = 0; b < 3; ++b) {
                auto& body = bodies[static_cast<std::size_t>(b)];
                body.animate(anims[static_cast<std::size_t>(b)]);
                if (b) {
                    body.support = supportOf(body, body.floor);
                    for (auto& a : body.authority) a = .3f + .7f * body.support;
                    body.authority[sPelvis] = .25f;
                }
            }
            std::vector<SimBody*> group{&bodies[0], &bodies[1], &bodies[2]};
            const auto began = std::chrono::steady_clock::now();
            solveGroup(group, holds, dt);
            spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            for (const auto& h : holds)
                worst = (std::max)(worst, length(v(bodies[static_cast<std::size_t>(h.a)].pointOn(h.pointA)) -
                                                  v(bodies[static_cast<std::size_t>(h.b)].pointOn(h.pointB))));
            for (const auto& b : bodies) inRange = inRange && withinRange(b);
        }
        std::printf("three in a chain: holds %.1f mm apart at most, joints in range: %s, %.2f ms a frame\n", worst * 1000.f, inRange ? "yes" : "no",
                    spent * 1000. / 180.);
        check(worst < .002f, "a chain of holds stays together");
        check(inRange, "a chain's joints stay within range");
    }

    std::printf(failures ? "%d checks failed\n" : "Simulated skeleton checks passed\n", failures);
    return failures ? 1 : 0;
}
