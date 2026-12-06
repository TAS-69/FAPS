// MMD cameras on the stage: a dance and the camera made for it, played on the game's skeletons with other builds,
// standing anywhere and facing any way. The camera must frame the character as the MMD shot framed the dancer: close-ups
// on the face, full shots on the hips, a side shot from their side, and never under the ground. Then the library: a
// dance imported or dropped takes the camera and face files beside it, when there is no doubt which.
// mmd_stage_tests.exe <game folder>
#include "pretend_game.h"
#include "vmd_writer.h"
#include "../core/mmd.h"
#include "../game/director.h"
#include "../game/library.h"

namespace {
double fakeNow = 0.;
double fakeClock() { return fakeNow; }
}
// The free camera, as the director drives it: where it was last aimed.
namespace faps::camera {
std::array<float, 3> aimedEye{}, aimedForward{}, aimedUp{};
bool aimed = false;
int flown = 0;
void fly(const Controls&, float) { ++flown; }
void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up) {
    aimedEye = eye;
    aimedForward = forward;
    aimedUp = up;
    aimed = true;
}
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up) {
    if (!aimed) return false;
    eye = aimedEye;
    forward = aimedForward;
    up = aimedUp;
    return true;
}
}
namespace {
std::vector<std::pair<std::uint32_t, std::uint32_t>> cameraEvents;
void FAPS_CALL heardCamera(void*, std::uint32_t event, std::uint32_t detail, const FapsState*) { cameraEvents.push_back({event, detail}); }
}
namespace faps::sound {
State state(const std::filesystem::path&, std::string*) { return State::ready; }
bool isSoundFile(const std::filesystem::path& path) {
    return _wcsicmp(path.extension().c_str(), L".wav") == 0 || _wcsicmp(path.extension().c_str(), L".mp3") == 0;
}
}

int wmain(int argc, wchar_t** argv) {
    using namespace vmdtest;
    if (argc < 2) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) {
        return path == "character/model/1_pc/2_phw/phw_01.pab" || path == "character/model/1_pc/1_phm/phm_01.pab";
    });
    std::map<std::string, std::shared_ptr<const Binding>> bindings;
    for (const auto& [path, entry] : index) {
        std::string error;
        bindings[path] = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
    }
    const auto woman = bindings["character/model/1_pc/2_phw/phw_01.pab"], man = bindings["character/model/1_pc/1_phm/phm_01.pab"];
    check(woman && man, "the game's skeletons read");
    if (!woman || !man) return 1;
    stage::setClockForTests(&fakeClock);

    // The dance: a slide to the dancer's left over four seconds, the feet going with it, bowing from the second second.
    const V3 zero{};
    const auto identity = std::array<float, 4>{0, 0, 0, 1};
    Vmd dance;
    for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
        dance.bones.push_back({bone, 0, zero, identity});
        dance.bones.push_back({bone, 120, {4, 0, 0}, identity});
    }
    dance.bones.push_back({L"上半身", 0, zero, identity});
    dance.bones.push_back({L"上半身", 60, zero, identity});
    dance.bones.push_back({L"上半身", 100, zero, axisTurn(1, 0, 0, -25)});
    dance.bones.push_back({L"上半身", 120, zero, axisTurn(1, 0, 0, -25)});

    // Where the dancer's head and hips are in MMD's space, frame by frame, as a camera author aims at them.
    const auto source = readMmd(dance.bytes(), false);
    const auto sourceRest = mmdRest(source);
    const auto sourceAt = [&](float frame, bool head) {
        MmdPose pose;
        poseMmd(source, sourceRest, frame, pose);
        if (head) return pose.place[static_cast<std::size_t>(MmdJoint::head)];
        const auto& l = pose.place[static_cast<std::size_t>(MmdJoint::leftHip)];
        const auto& r = pose.place[static_cast<std::size_t>(MmdJoint::rightHip)];
        return V3{(l[0] + r[0]) * .5f, (l[1] + r[1]) * .5f, (l[2] + r[2]) * .5f};
    };
    constexpr float halfTurn = 1.5707963f;
    Vmd camera;
    camera.shots = {{0, -12, sourceAt(0, true), zero, 30},         // close-up, from in front
                    {50, -12, sourceAt(50, true), zero, 30},
                    {51, -45, sourceAt(51, false), zero, 30},      // cut: the whole body
                    {80, -45, sourceAt(80, false), {0, halfTurn, 0}, 30},  // swung round to their left
                    {81, -45, sourceAt(81, false), {1.3f, 0, 0}, 30},      // cut: from far below the ground
                    {82, -12, sourceAt(82, true), zero, 30},       // cut: close on the bowing face
                    {100, -12, sourceAt(100, true), zero, 30}};

    const auto folder = std::filesystem::temp_directory_path() / L"faps-mmd-stage-test";
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);
    std::filesystem::create_directories(folder / L"cameras", ignored);
    write(folder / L"dance.vmd", dance.bytes());
    write(folder / L"cameras" / L"cam.vmd", camera.bytes());
    const auto file = importMotion(folder / L"dance.vmd");
    check(file.motions.size() == 1, "the dance imports");
    if (file.motions.empty()) return 1;
    writeMotion(folder / L"motions" / L"dance.motion", *file.motions[0]);

    Pack pack;
    pack.id = "mmdstage";
    pack.name = "MMD camera";
    pack.roles = {{"Dancer"}};
    Clip clip;
    clip.motion = "dance.motion";
    clip.name = "Dance";
    clip.length = 4.f;
    clip.blendIn = clip.blendOut = 0.f;
    pack.clips.push_back(clip);
    pack.cameras.push_back({"cam.vmd", "Camera", 0, 0.f, 3.5f, 0.f, 1.f});
    // Placed shots: one fixed in front of the dancer, one that follows their face from two metres, one far too close.
    {
        Shot front;
        front.name = "Front";
        front.eye = {-1, "head", 0.f, 1.6f, -3.f};
        front.target = {0, "head", 0.f, 0.f, 0.f};
        front.length = 4.f;
        front.lag = 0.f;
        Shot follow = front;
        follow.name = "Follow";
        follow.cue = true;
        follow.eye = {0, "head", 0.f, .2f, -2.f};
        Shot close = follow;
        close.name = "Too close";
        close.eye = {0, "head", 0.f, 0.f, -.3f};
        pack.shots = {front, follow, close};
    }
    // The sword on the back drawn to the right hand, for the dance's first three seconds.
    {
        Attachment drawn;
        drawn.object = "back_r";
        drawn.to = "r_grip";
        drawn.start = 0.f;
        drawn.length = 3.f;
        drawn.blendIn = drawn.blendOut = 0.f;
        drawn.physics = false;  // fixed: the game's item hanging there is drawn exactly where the socket goes
        // Then drawn again, and a second block of it moving it 10 cm along the grip, coming in over 0.4 s: half way in,
        // it is 5 cm along, carried on from the first rather than from the back.
        Attachment again = drawn;
        again.physics = true;
        again.start = 3.2f;
        again.length = 1.5f;
        Attachment along = again;
        along.start = 3.4f;
        along.length = 1.f;
        along.blendIn = .4f;
        along.z = .1f;
        pack.attachments = {drawn, along, again};
        // A fade to black from half a second, and the focus on the first character's head throughout.
        Effect fade;
        fade.start = .5f;
        fade.length = 2.f;
        Effect focus;
        focus.kind = "focus";
        focus.amount = 2.f;
        focus.length = 5.f;
        focus.fadeIn = focus.fadeOut = 0.f;
        pack.effects = {fade, focus};
    }
    pack.tidy();
    check(pack.cameras.size() == 1, "the pack keeps its camera");

    struct Case { std::shared_ptr<const Binding> binding; float legs, arms, trunk; Vec3 at; float yaw; };
    const Case cases[]{{man, 1, 1, 1, {0, 0, 0}, 0.f}, {woman, 1.15f, .9f, 1.1f, {30, 5, -20}, 2.f}, {man, .85f, 1.1f, .9f, {-12, 0, 40}, -1.f}};
    float worstFace = 0.f, worstHips = 0.f, worstDistance = 0.f;
    for (const auto& c : cases) {
        people.clear();
        people[1] = {{{100 + c.at[0], 20 + c.at[1], -50 + c.at[2]}, {1, 1, 1}, yawed(c.yaw)}, c.binding,
                     build(*c.binding->rig, c.legs, c.arms, c.trunk)};
        // A pretend item hanging 12 cm off the back socket and turned 40 degrees against it, as the game would draw a
        // sword there: wherever the socket is drawn.
        const int backSocket = c.binding->rig->find("Bip_Weapon_R_Attach_In");
        objects::pretendItems.clear();
        objects::pretendHangs.clear();
        objects::pretendPins.clear();
        const auto itemOff = XMVectorSet(.05f, -.1f, .04f, 0.f);
        const auto itemTurn = XMQuaternionRotationRollPitchYaw(.7f, .2f, -.3f);
        if (backSocket >= 0) {
            objects::PretendHang hang;
            hang.sync = 0x77;
            hang.actor = 1;
            hang.bone = backSocket;
            XMStoreFloat3(&hang.place, itemOff);
            XMStoreFloat4(&hang.turn, itemTurn);
            objects::pretendHangs.push_back(hang);
        }
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        fakeNow = 10.;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 6; ++i) {
            fakeNow += 1. / 60.;
            stage::tick();
        }
        stage::pause();
        check(people[1].pose != nullptr, "the dancer is posed");
        if (!people[1].pose) break;
        const float ground = 20.f + c.at[1];
        const auto& me = people[1];
        const auto at = [&](float frame) {
            stage::seek(frame / 30.);
            fakeNow += 1. / 60.;
            stage::tick();
            stage::CameraView view;
            const bool have = stage::cameraView(30.f, view);
            return std::make_pair(have, view);
        };
        const auto offLine = [](const stage::CameraView& view, FXMVECTOR point) {
            const auto eye = v(view.eye), forward = XMVector3Normalize(v(view.forward));
            const auto relative = point - eye;
            return length(relative - forward * XMVectorGetX(XMVector3Dot(relative, forward)));
        };
        const auto leftOf = [&] { return XMVector3Normalize(XMVectorSetY(joint(me, sLThigh) - joint(me, sRThigh), 0)); };
        const auto aheadOf = [&] { return XMVector3Cross(XMVectorSet(0, 1, 0, 0), leftOf()); };
        // Their size against the MMD dancer's: legs, and the trunk for shots of the face.
        const float leg = length(joint(me, sLThigh) - joint(me, sLCalf)) + length(joint(me, sLCalf) - joint(me, sLFoot));
        const float size = leg / file.motions[0]->leg;

        for (const float frame : {0.f, 25.f, 50.f, 82.f, 100.f}) {
            const auto [have, view] = at(frame);
            check(have, "a close-up plays");
            if (!have) continue;
            const auto head = joint(me, sHead);
            const float off = offLine(view, head), away = length(head - v(view.eye));
            worstFace = (std::max)(worstFace, off);
            const auto toEye = XMVector3Normalize(v(view.eye) - head);
            if (off > .03f) std::printf("frame %.0f: the head is %.1f cm off the view line\n", frame, off * 100.f);
            check(off < .03f, "a close-up stays on the face");
            check(XMVectorGetX(XMVector3Dot(toEye, aheadOf())) > .7f, "a close-up from in front is in front of them");
            check(view.up[1] > .9f, "a level shot keeps the view upright");
            // Twelve MMD units at their size, give or take how their trunk differs from their legs.
            const float meant = 12.f * .08f * size;
            worstDistance = (std::max)(worstDistance, std::abs(away / meant - 1.f));
            check(std::abs(away / meant - 1.f) < .2f, "a close-up stands as far off as their size asks");
            check(away > mmdNearestShot - .01f, "a close-up keeps out of the zone where the game fades a character out");
        }
        for (const float frame : {51.f, 65.f, 80.f}) {
            const auto [have, view] = at(frame);
            check(have, "a full shot plays");
            if (!have) continue;
            const auto hips = joint(me, sPelvis);
            const float off = offLine(view, hips);
            worstHips = (std::max)(worstHips, off);
            if (off > .04f) std::printf("frame %.0f: the hips are %.1f cm off the view line\n", frame, off * 100.f);
            check(off < .04f, "a full shot stays on the hips");
            if (frame == 80.f) {
                const auto toEye = XMVector3Normalize(XMVectorSetY(v(view.eye) - hips, 0));
                check(XMVectorGetX(XMVector3Dot(toEye, leftOf())) > .95f, "a quarter turn of heading films them from their left");
            }
        }
        {
            const auto [have, view] = at(81.f);
            check(have && view.eye[1] >= ground + .05f - 1e-3f, "a shot from below stops at the ground");
        }
        {
            const auto [have, view] = at(3.8f * 30.f);
            check(!have, "after its block the camera lets go");
        }
        // ---- Placed shots ----
        {
            const auto [had, mmd] = at(50.f);
            (void)had;
            (void)mmd;
            check(stage::shotNow() == 0, "the timeline is on the fixed shot");
            check(stage::findShot("follow") == 1 && stage::findShot("2") == 1 && stage::findShot("nothing") == -1 && stage::findShot("4") == -1,
                  "shots are found by name and number");
            stage::CameraView front, follow, close;
            const bool haveFront = stage::shotView(0, front), haveFollow = stage::shotView(1, follow), haveClose = stage::shotView(2, close);
            check(haveFront && haveFollow && haveClose, "each shot gives a view");
            const auto head = joint(me, sHead);
            if (haveClose) check(length(v(close.eye) - head) > mmdNearestShot - .01f, "a shot too near a face backs out of the fade zone");
            if (haveFront) {
                // The head spot is the middle of the head, a little above the head's joint.
                const auto aim = v(front.target);
                const auto toEye = XMVector3Normalize(XMVectorSetY(v(front.eye) - head, 0));
                check(length(aim - head) < .15f && XMVectorGetY(aim - head) > 0.f && offLine(front, aim) < .01f, "a shot looks at the head it is set on");
                check(XMVectorGetX(XMVector3Dot(toEye, aheadOf())) > .9f, "a shot placed in front stands in front of them");
                const float away = length(v(front.eye) - aim);
                check(away > 2.6f && away < 3.6f, "it stands where it was placed");
                check(front.up[1] > .99f, "a placed shot is upright");
                Shot made;
                check(stage::shotFromView(front.eye, front.forward, made) && made.target.role == 0 && made.eye.role < 0 &&
                          std::abs(made.eye.x) < .01f && std::abs(made.eye.y - 1.6f) < .01f && std::abs(made.eye.z + 3.f) < .01f,
                      "a shot made from that view stands there and looks at the dancer");
            }
            // Another mod's rig on the cast dancer: behind them, looking at the head.
            stage::RigPoint eye, target;
            eye.actor = 1;
            eye.spot = "feet";
            eye.offset = {0.f, 1.5f, 3.f};
            target.actor = 1;
            target.spot = "head";
            stage::CameraView rig;
            check(stage::rigView(eye, target, rig) && XMVectorGetX(XMVector3Dot(XMVector3Normalize(XMVectorSetY(v(rig.eye) - head, 0)), aheadOf())) < -.9f &&
                      offLine(rig, v(rig.target)) < .01f && length(v(rig.target) - head) < .15f,
                  "a rig behind the dancer stands behind them, looking at their head");
            if (haveFollow) {
                const auto aim = v(follow.target);
                const float away = length(v(follow.eye) - aim);
                std::printf("shots: the head spot %.1f cm above the head joint; follow %.3f m from it; too close kept %.3f m from the head\n",
                            XMVectorGetY(aim - head) * 100.f, away, haveClose ? length(v(close.eye) - head) : 0.f);
                check(std::abs(away - 2.01f) < .02f && offLine(follow, aim) < .01f, "a follow shot keeps its distance from the face");
                // Later in the dance they have moved: the follow shot moves with them.
                const auto [had2, mmd2] = at(110.f);
                (void)had2;
                (void)mmd2;
                stage::CameraView later;
                check(stage::shotView(1, later) && std::abs(length(v(later.eye) - v(later.target)) - away) < .02f &&
                          length(v(later.target) - aim) > .1f,
                      "and goes with them as they move");
            }
        }
        // ---- A carried object ----
        {
            const auto& rig = *me.binding->rig;
            const int socket = rig.find("Bip_Weapon_R_Attach_In"), grip = rig.find("Bip_Weapon_R");
            check(socket >= 0 && grip >= 0, "the skeleton has the right hand's back socket and grip");
            if (socket >= 0 && grip >= 0) {
                const auto [had, mmd] = at(45.f);
                (void)had;
                (void)mmd;
                auto world = drawn(me);
                // At 1.5 s the fade to black is all the way on, and the focus sits on the first character's head.
                const auto look = stage::screenLook();
                const float off = look.focusPlaced ? length(v(look.focusPlace) - joint(me, sHead)) : 99.f;
                std::printf("screen: fade %.2f, focus %.0f cm from the head joint\n", look.fade, off * 100.f);
                check(look.fade > .99f && look.fadeColour[0] == 0.f, "the fade to black is on");
                check(look.focusPlaced && off < .25f && look.focusRole == 0, "the focus is on the first character's head");
                const float apart = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                // The block has its physics off: the item found on the socket is pinned to it as it hung there, so it
                // goes where the game would draw it on the socket in the hand - but with no sway.
                const auto pinned = objects::pretendPins.find(0x77);
                check(pinned != objects::pretendPins.end(), "a fixed object's item is pinned");
                if (pinned != objects::pretendPins.end()) {
                    const auto at = XMVectorSet(static_cast<float>(pinned->second[0]), static_cast<float>(pinned->second[1]),
                                                static_cast<float>(pinned->second[2]), 0.f);
                    const auto turned = XMVectorSet(static_cast<float>(pinned->second[3]), static_cast<float>(pinned->second[4]),
                                                    static_cast<float>(pinned->second[5]), static_cast<float>(pinned->second[6]));
                    const auto hanging = objects::itemsNear(pinned->second.data(), 1.f);
                    const auto hung = std::find_if(hanging.begin(), hanging.end(), [](const objects::Seen& s) { return s.sync == 0x77; });
                    check(hung != hanging.end(), "the pretend game hangs the item on the socket in the hand");
                    if (hung != hanging.end()) {
                        const auto there = XMVectorSet(static_cast<float>(hung->place[0]), static_cast<float>(hung->place[1]),
                                                       static_cast<float>(hung->place[2]), 0.f);
                        const auto thereTurn = XMVectorSet(hung->turn[0], hung->turn[1], hung->turn[2], hung->turn[3]);
                        const float off = length(at - there), turnedBy = 2.f * std::acos((std::min)(1.f, std::abs(XMVectorGetX(XMVector4Dot(turned, thereTurn)))));
                        std::printf("fixed: the item pinned %.2f cm and %.2f degrees from where it hangs on the socket in the hand\n", off * 100.f,
                                    XMConvertToDegrees(turnedBy));
                        check(off < .005f && turnedBy < XMConvertToRadians(.5f), "and follows the socket to the hand, held as it hung");
                    }
                }
                // And when the block is over, the socket is back on the back.
                const auto [had2, mmd2] = at(93.f);
                (void)had2;
                (void)mmd2;
                world = drawn(me);
                const float home = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                std::printf("carried: the back socket %.2f cm from the grip while drawn, %.0f cm after\n", apart * 100.f, home * 100.f);
                check(apart < .005f, "the object on the back goes to the hand's grip");
                check(home > .2f, "and goes back afterwards");
                check(!objects::pretendPins.count(0x77), "a fixed object's item is let go when its block ends");
                // The screen effects of that moment (at 3.1 s): the fade is over, the focus on the head stays.
                const auto after = stage::screenLook();
                check(after.fade == 0.f && after.focusBlur > .019f, "the fade has gone and the focus stays");
                const auto [had3, mmd3] = at(108.f);
                (void)had3;
                (void)mmd3;
                world = drawn(me);
                const float along = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                std::printf("carried: half way into a second block, %.2f cm along the grip\n", along * 100.f);
                check(std::abs(along - .05f) < .004f, "a second block of the same object carries on from where the first put it");
            }
        }
        // ---- The director ----
        if (&c == &cases[0]) {
            triggers::listenEvents(heardCamera, nullptr, FAPS_EVENT_BIT(FAPS_EVENT_CAMERA) | FAPS_EVENT_BIT(FAPS_EVENT_SHOT));
            cameraEvents.clear();
            stage::seek(1.);
            stage::play();
            const auto status = stage::status();
            director::Options options;
            options.mmd = false;
            options.shots = true;
            options.takeBack = 3.f;
            options.scene = status.serial;
            const auto frame = [&](bool touched) {
                fakeNow += 1. / 60.;
                stage::tick();
                director::update(1.f / 60.f, {}, touched, options);
            };
            frame(false);
            stage::CameraView front;
            stage::shotView(0, front);
            auto now = director::info();
            check(now.who == director::Who::shot && now.shot == 0 && length(v(camera::aimedEye) - v(front.eye)) < .01f, "the timeline's shot has the view");
            frame(true);
            const int flownBefore = camera::flown;
            frame(false);
            now = director::info();
            check(now.who == director::Who::user && now.waiting == director::Who::shot && camera::flown > flownBefore, "moving takes the camera");
            check(now.takeBackIn > 2.5f && now.takeBackIn <= 3.f, "and the shot waits to take it back");
            stage::pause();
            for (int i = 0; i < 200; ++i) frame(false);
            now = director::info();
            check(now.who == director::Who::shot, "left still, the camera goes back to the shot");
            check(director::cut("Follow", 2.f), "a cue is cut to");
            frame(false);
            now = director::info();
            check(now.who == director::Who::shot && now.shot == 1 && now.shotName == "Follow", "the cut shows it");
            director::release(0.f);
            frame(false);
            check(director::info().shot == 0, "released, the timeline's shot comes back");
            director::Rig rig;
            rig.eye.actor = 1;
            rig.eye.spot = "feet";
            rig.eye.offset = {0.f, 1.5f, 3.f};
            rig.target.actor = 1;
            rig.lag = 0.f;
            director::rig(rig);
            frame(false);
            check(director::info().who == director::Who::mod, "a mod's rig goes ahead of the pack's shots");
            director::release(0.f);
            frame(false);
            fakeNow += 1. / 60.;
            stage::tick();
            const bool toldCamera = std::any_of(cameraEvents.begin(), cameraEvents.end(), [](const auto& e) { return e.first == FAPS_EVENT_CAMERA && e.second == FAPS_CAMERA_MOD; });
            const bool toldShot = std::any_of(cameraEvents.begin(), cameraEvents.end(), [](const auto& e) { return e.first == FAPS_EVENT_SHOT && e.second == 2; });
            check(toldCamera && toldShot, "listeners hear the view change hands and a shot begin");
            triggers::forgetEvents(heardCamera, nullptr);
            director::reset();
        }
        std::printf("build %.2f/%.2f/%.2f at (%.0f, %.0f, %.0f) facing %.1f: size %.2f\n", c.legs, c.arms, c.trunk, c.at[0], c.at[1],
                    c.at[2], c.yaw, size);
        stage::close();
        fakeNow += 1. / 60.;
        stage::tick();
    }
    std::printf("worst: face %.1f cm off the view line, hips %.1f cm, close-up distance %.0f%% off\n", worstFace * 100.f,
                worstHips * 100.f, worstDistance * 100.f);

    // A duet whose two dances end apart: the camera films the first dancer, whose dance ends a second before the camera
    // does. It goes on filming them, laid over their dance's last moment, rather than stopping where it was.
    {
        Pack shorter = pack;
        shorter.shots.clear();
        shorter.attachments.clear();
        shorter.effects.clear();
        shorter.clips[0].length = 2.5f;
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        fakeNow = 10.;
        stage::open(std::make_shared<const Pack>(shorter), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 6; ++i) {
            fakeNow += 1. / 60.;
            stage::tick();
        }
        stage::pause();
        const auto at = [&](float seconds) {
            stage::seek(seconds);
            fakeNow += 1. / 60.;
            stage::tick();
            stage::CameraView view;
            const bool have = stage::cameraView(30.f, view);
            return std::make_pair(have, view);
        };
        const auto [during, a] = at(2.f);
        const auto [after, b] = at(3.f);
        std::printf("a camera past its dancer's dance: %s at 2 s, %s at 3 s\n", during ? "films" : "stops", after ? "films" : "stops");
        check(during && after, "the camera goes on filming a dancer whose dance has ended");
        if (after) {
            const auto head = v(people[1].place.position) + XMVectorSet(0, 1.5f, 0, 0);
            check(length(v(b.eye) - head) < 8.f, "and still films where they stand");
        }
        stage::close();
        fakeNow += 1. / 60.;
        stage::tick();
    }
    std::filesystem::remove_all(folder, ignored);

    // ---- Importing a dance with its camera and faces -------------------------------------------------
    {
        const auto home = std::filesystem::temp_directory_path() / L"faps-mmd-library-test";
        std::filesystem::remove_all(home, ignored);
        library::setHome(home);
        Vmd faces;
        faces.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"あ", 20, 0}};
        // A mouth saved from a full model: every bone keyed at rest beside the lip sync. It moves no one.
        Vmd mouth = faces;
        for (const wchar_t* bone : {L"センター", L"上半身", L"首", L"頭", L"左腕", L"右腕", L"左足", L"右足"}) mouth.bones.push_back({bone, 0, zero, identity});
        Vmd prop;
        prop.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {1, 0, 0}, identity}};
        const auto lay = [&](const std::filesystem::path& where, std::initializer_list<std::pair<const wchar_t*, const Vmd*>> files) {
            std::filesystem::create_directories(where, ignored);
            for (const auto& [name, vmd] : files) write(where / name, vmd->bytes());
        };
        const auto a = home / L"Downloads" / L"Dance A", b = home / L"Downloads" / L"Dance B", c = home / L"Downloads" / L"Dance C";
        lay(a, {{L"motion.vmd", &dance}, {L"Facials.vmd", &faces}, {L"camera.vmd", &camera}, {L"stage.vmd", &prop}});
        lay(b, {{L"motion.vmd", &dance}, {L"camera.vmd", &camera}, {L"camera (smaller models).vmd", &camera}});
        lay(c, {{L"motion.vmd", &dance}, {L"Mouth.vmd", &mouth}});
        // Music: one song beside dance A, two beside dance B (a song and its instrumental).
        const auto song = [&](const std::filesystem::path& where) { write(where, std::vector<unsigned char>(64, 0)); };
        song(a / L"song.wav");
        song(b / L"song.wav");
        song(b / L"song (off vocal).wav");

        auto made = library::importFiles({a / L"motion.vmd"}, false);
        check(made.error.empty() && made.pack.clips.size() == 1 && made.pack.cameras.size() == 1 && !made.pack.expressions.empty(),
              "a dance chosen alone takes the camera and faces beside it");
        check(made.pack.sounds.size() == 1 && made.pack.sounds[0].start == 0.f && made.pack.sounds[0].in == 0.f && made.pack.sounds[0].clock,
              "and its music, from the dance's first frame, keeping the time");
        // The pretend song is 100 s long; the dance and its camera end at 4 s, and the song with them, as in MMD.
        check(!made.pack.sounds.empty() && std::abs(made.pack.sounds[0].length - made.pack.duration()) < 1e-3f && made.pack.duration() < 10.f,
              "a song longer than the dance ends with it");
        check(made.note.find("Facials.vmd") != std::string::npos && made.note.find("camera.vmd") != std::string::npos &&
              made.note.find("song.wav") != std::string::npos, "it says which files came with it");
        std::printf("%s\n", made.note.c_str());
        made = library::importFiles({a / L"motion.vmd", a / L"camera.vmd"}, true);
        check(made.pack.cameras.size() == 1 && made.pack.roles.size() == 1, "a camera chosen with its dance comes once");
        made = library::importFiles({a / L"motion.vmd", a / L"song.wav"}, true);
        check(made.pack.sounds.size() == 1 && made.pack.roles.size() == 1 && made.pack.sounds[0].clock, "music chosen with its dance comes once");
        made = library::importFiles({b / L"motion.vmd"}, false);
        check(made.error.empty() && made.pack.cameras.empty(), "of two cameras beside a dance, neither is guessed");
        check(made.pack.sounds.empty(), "of two songs beside a dance, neither is guessed");
        made = library::importFiles({b / L"motion.vmd", b / L"song (off vocal).wav"}, true);
        check(made.pack.sounds.size() == 1 && made.pack.sounds[0].name == "song (off vocal)", "the song chosen with it is the one");
        // Two dancers from one folder, imported together, are named after it.
        made = library::importFiles({a / L"motion.vmd", a / L"Facials.vmd", b / L"motion.vmd"}, true);
        check(made.pack.name == "motion", "dancers from two folders are named after the first");
        std::filesystem::copy_file(a / L"motion.vmd", a / L"motion 2.vmd", ignored);
        made = library::importFiles({a / L"motion.vmd", a / L"motion 2.vmd"}, true);
        check(made.pack.name == "Dance A" && made.pack.roles.size() == 2, "dancers from one folder are named after it");
        std::filesystem::remove(a / L"motion 2.vmd", ignored);
        made = library::importFiles({b / L"song.wav"}, true);
        check(made.folder.empty() && made.error.find("goes with a dance") != std::string::npos, "music alone is no dance");
        made = library::importFiles({c / L"motion.vmd"}, false);
        check(made.pack.roles.size() == 1 && !made.pack.expressions.empty(), "a mouth saved from a full model is the dance's faces");
        made = library::importFiles({c / L"Mouth.vmd"}, false);
        check(made.folder.empty() && !made.error.empty(), "a mouth alone is no one to play");

        // The drop folder: a dance's folder dropped whole.
        std::filesystem::copy(a, library::dropFolder() / L"Dance A", std::filesystem::copy_options::recursive, ignored);
        const auto dropped = library::importDropped();
        const auto packs = std::count_if(dropped.begin(), dropped.end(), [](const library::Result& r) { return !r.folder.empty(); });
        const bool together = std::any_of(dropped.begin(), dropped.end(), [](const library::Result& r) {
            return !r.folder.empty() && r.pack.cameras.size() == 1 && !r.pack.expressions.empty();
        });
        check(packs == 1 && together, "a dance dropped with its camera and faces makes one pack with all three");
        check(library::importDropped().empty(), "dropped files are taken once");
        std::filesystem::remove_all(home, ignored);
    }
    // ---- Overlays: a hand pose laid over a dance ----------------------------------------------------
    {
        const auto home = std::filesystem::temp_directory_path() / L"faps-mmd-overlay-test";
        std::filesystem::remove_all(home, ignored);
        std::filesystem::create_directories(home / L"Dance", ignored);
        library::setHome(home / L"library");
        // The dance raises the left arm 70 degrees; the pose curls the left index finger 60 degrees at each joint.
        Vmd raised = dance;
        raised.bones.push_back({L"左腕", 0, zero, axisTurn(0, 0, 1, 70)});
        raised.bones.push_back({L"左腕", 120, zero, axisTurn(0, 0, 1, 70)});
        Vmd fist;
        for (const wchar_t* bone : {L"左人指１", L"左人指２", L"左人指３"}) fist.bones.push_back({bone, 0, zero, axisTurn(0, 0, 1, -60)});
        write(home / L"Dance" / L"motion.vmd", raised.bytes());
        write(home / L"Dance" / L"fist.vmd", fist.bytes());
        const auto danceFile = importMotion(home / L"Dance" / L"motion.vmd");
        const auto fistFile = importMotion(home / L"Dance" / L"fist.vmd");
        check(danceFile.motions.size() == 1 && !danceFile.motions[0]->overlays(), "a dance is a whole body");
        check(fistFile.motions.size() == 1 && fistFile.motions[0]->overlays(), "a finger pose is an overlay");
        if (fistFile.motions.size() == 1) {
            const auto& o = fistFile.motions[0]->overlay;
            check(o[static_cast<std::size_t>(finger(0, 1, 0))] && o[static_cast<std::size_t>(finger(0, 1, 2))] && !o[sLHand] &&
                  !o[static_cast<std::size_t>(finger(1, 1, 0))] && !o[sLUpperArm], "it lays over the keyed finger alone");
        }
        if (danceFile.motions.size() == 1 && fistFile.motions.size() == 1) {
            std::map<std::string, const Motion*> motions{{"dance", danceFile.motions[0].get()}, {"fist", fistFile.motions[0].get()}};
            const auto lookup = [&](const std::string& name) -> const Motion* {
                const auto it = motions.find(name);
                return it == motions.end() ? nullptr : it->second;
            };
            Pack pack;
            pack.roles = {{"Dancer"}};
            Clip under;
            under.motion = "dance";
            under.length = 4.f;
            under.blendIn = under.blendOut = 0.f;
            Clip over = under;
            over.motion = "fist";
            over.start = 1.f;
            over.length = 2.f;
            pack.clips = {under, over};
            const auto layers = roleAt(pack, 0, 2.0, lookup);
            check(layers.size() == 2 && !layers[0].overlay && layers[1].overlay && layers[0].weight == 1.f && layers[1].weight == 1.f,
                  "the dance plays in full under the pose");
            RoleSample both, alone;
            Pack plain = pack;
            plain.clips.pop_back();
            const bool sampled = sampleRole(pack, 0, layers, 1.f, lookup, both) && sampleRole(plain, 0, roleAt(plain, 0, 2.0, lookup), 1.f, lookup, alone);
            check(sampled, "both sample");
            const auto q = [](const Quat& v) { return XMVectorSet(v[0], v[1], v[2], v[3]); };
            const auto angle = [&](FXMVECTOR a, FXMVECTOR b) {
                return 2.f * std::acos(std::clamp(std::abs(XMVectorGetX(XMVector4Dot(a, b))), 0.f, 1.f)) * 57.29578f;
            };
            const auto bend = [&](const MotionSample& s, int slot, int parent) { return XMQuaternionMultiply(q(s.turn[slot]), XMQuaternionInverse(q(s.turn[parent]))); };
            MotionSample pose;
            sampleMotion(*fistFile.motions[0], 0.f, pose);
            const int first = finger(0, 1, 0), second = finger(0, 1, 1);
            const float armKept = angle(q(both.sample.turn[sLUpperArm]), q(alone.sample.turn[sLUpperArm]));
            const float handKept = angle(q(both.sample.turn[sLHand]), q(alone.sample.turn[sLHand]));
            const float knuckle = angle(bend(both.sample, first, sLHand), bend(pose, first, sLHand));
            const float middle = angle(bend(both.sample, second, first), bend(pose, second, first));
            const float otherHand = angle(q(both.sample.turn[finger(1, 1, 0)]), q(alone.sample.turn[finger(1, 1, 0)]));
            std::printf("overlay: arm %.2f deg, hand %.2f deg from the dance; knuckle %.2f, middle joint %.2f deg from the pose; other hand %.2f deg\n",
                        armKept, handKept, knuckle, middle, otherHand);
            check(armKept < .01f && handKept < .01f, "the raised arm and the hand stay the dance's");
            check(knuckle < .1f && middle < .1f, "the finger bends as the pose bends it, on the dance's hand");
            check(otherHand < .01f, "the other hand is left alone");
            const auto before = roleAt(pack, 0, .5, lookup);
            check(before.size() == 1 && !before[0].overlay, "before the pose only the dance plays");
            // Alone, the pose is a whole body.
            Pack single;
            single.roles = {{"Dancer"}};
            single.clips = {over};
            single.clips[0].start = 0.f;
            const auto lone = roleAt(single, 0, 1.0, lookup);
            check(lone.size() == 1 && !lone[0].overlay, "a pose alone plays as a whole body");
        }
        // Picked with its dance, the pose lies over the dance's character.
        const auto made = library::importFiles({home / L"Dance" / L"fist.vmd", home / L"Dance" / L"motion.vmd"}, true);
        check(made.error.empty() && made.pack.roles.size() == 1 && made.pack.clips.size() == 2 &&
              made.pack.clips[0].role == 0 && made.pack.clips[1].role == 0, "picked with its dance, the pose joins the dancer");
        check(made.note.find("lies over") != std::string::npos, "and the window says so");
        std::printf("%s\n", made.note.c_str());
        std::filesystem::remove_all(home, ignored);
    }
    if (failures) std::printf("%d checks failed\n", failures);
    else std::printf("MMD stage checks passed\n");
    return failures ? 1 : 0;
}
