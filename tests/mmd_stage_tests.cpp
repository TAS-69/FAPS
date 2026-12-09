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

    // ---- Dancers who come close ---------------------------------------------------------------------------
    // MMD duets, each dancer's motion a file of its own, side by side about a metre apart with their hands at their hips.
    // A hand reaches a partner only where it touches them in the file and stays: one that only comes near them, or
    // passes them in an instant, is left to its dance, and so are hands inside a partner set through them. (Every hand
    // within 14 cm once reached, and pulled the dancers together: in a duet imported one dance at a time, limbs grabbed
    // at each other as the dancers came close.) Hands held in the file are still brought together.
    {
        // The two near hands touch for half a second (touch), come within 4 to 8 cm and stay there (nearby), touch for an
        // instant as the dancers dart in and out (dart); or, holding hands, the dancers stand still with their arms out
        // as MMD's rest has them and the near hands meet between them (hold).
        enum class Kind { touch, nearby, dart, hold };
        const auto dancer = [&](float side, Kind kind) {
            Vmd d;
            const auto key = [&](std::uint32_t frame, float x) {
                for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) d.bones.push_back({bone, frame, {x * side, 0, 0}, identity});
            };
            key(0, 6.f);
            if (kind == Kind::touch) { key(30, 2.6f); key(36, 2.6f); key(66, 6.f); }
            if (kind == Kind::nearby) { key(30, 3.1f); key(60, 3.1f); key(90, 6.f); }
            if (kind == Kind::dart) { key(30, 6.f); key(34, 2.6f); key(38, 6.f); }
            key(120, 6.f);
            const float down = kind == Kind::hold ? 0.f : -40.f;
            d.bones.push_back({L"左腕", 0, zero, axisTurn(0, 0, 1, down)});
            d.bones.push_back({L"右腕", 0, zero, axisTurn(0, 0, 1, -down)});
            return d;
        };
        const auto duetFolder = std::filesystem::temp_directory_path() / L"faps-mmd-duet-test";
        std::filesystem::remove_all(duetFolder, ignored);
        std::filesystem::create_directories(duetFolder / L"motions", ignored);
        const std::pair<Kind, const wchar_t*> kinds[]{{Kind::touch, L"touch"}, {Kind::nearby, L"near"}, {Kind::dart, L"dart"}, {Kind::hold, L"hold"}};
        bool imported = true;
        for (const auto& [kind, name] : kinds)
            for (const int role : {0, 1}) {
                const auto file = std::wstring(name) + (role ? L"2" : L"1");
                write(duetFolder / (file + L".vmd"), dancer(role ? 1.f : -1.f, kind).bytes());
                const auto read = importMotion(duetFolder / (file + L".vmd"));
                imported = imported && read.motions.size() == 1;
                if (read.motions.size() == 1) writeMotion(duetFolder / L"motions" / (file + L".motion"), *read.motions[0]);
            }
        check(imported, "the duets' dances import");
        // Together: in the space their files share, as "Together, in sync" imports them. Apart: each imported on its own
        // onto its character, the second "Left" as far as a player set it.
        const auto duetPack = [&](const wchar_t* name, bool together, float left) {
            Pack d;
            d.id = together ? "duet" : "duet-apart";
            d.name = "Duet";
            d.roles = {{"Character 1"}, {"Character 2", together ? 0.f : left}};
            for (int role = 0; role < 2; ++role) {
                Clip c;
                c.role = role;
                c.motion = std::filesystem::path(std::wstring(name) + (role ? L"2" : L"1") + L".motion").u8string();
                c.name = role ? "E2" : "E1";
                c.length = 4.f;
                c.shared = together;
                d.clips.push_back(c);
            }
            d.tidy();
            return d;
        };
        struct Frame { std::array<XMVECTOR, 4> hands; std::array<XMVECTOR, 2> hips; };
        const auto run = [&](const Pack& d, bool contacts) {
            stage::setPartnerContacts(contacts);
            people.clear();
            people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.3f)}, woman, build(*woman->rig, 1.05f, 1.f, 1.05f)};
            people[2] = {{{101, 20, -50}, {1, 1, 1}, yawed(.3f)}, man, build(*man->rig, 1.f, 1.f, 1.f)};
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(d), std::make_shared<const std::filesystem::path>(duetFolder), cast);
            stage::play();
            std::vector<Frame> frames;
            bool finite = true;
            for (int i = 0; i < 230; ++i) {
                fakeNow += 1. / 60.;
                stage::tick();
                if (!people[1].pose || !people[2].pose) continue;
                for (const auto* p : {&people[1], &people[2]}) {
                    for (const auto& j : p->pose->fit.joints)
                        finite = finite && std::isfinite(j.local[0]) && std::isfinite(j.local[1]) && std::isfinite(j.local[2]) && std::isfinite(j.local[3]);
                    finite = finite && std::isfinite(p->pose->fit.rootPlace[0]) && std::isfinite(p->pose->fit.rootPlace[2]);
                }
                frames.push_back({{joint(people[1], sLHand), joint(people[1], sRHand), joint(people[2], sLHand), joint(people[2], sRHand)},
                                  {joint(people[1], sPelvis), joint(people[2], sPelvis)}});
            }
            stage::close();
            fakeNow += 1. / 60.;
            stage::tick();
            stage::setPartnerContacts(true);
            check(finite, "dancers who come close are posed with finite turns and places");
            return frames;
        };
        // How far partner reach takes a hand, and a dancer, from where the dance alone has them.
        // `through`: a hand's, on the frames their hips are within 20 cm of each other (bodies set through each other).
        struct Moved { float hand = 0.f, dancer = 0.f, closest = 1e9f, through = 0.f; };
        const auto moved = [&](const Pack& d) {
            const auto with = run(d, true), without = run(d, false);
            Moved m;
            for (std::size_t i = 0; i < (std::min)(with.size(), without.size()); ++i) {
                const float apart = flat(without[i].hips[0] - without[i].hips[1]);
                for (std::size_t k = 0; k < 4; ++k) {
                    m.hand = (std::max)(m.hand, length(with[i].hands[k] - without[i].hands[k]));
                    // Against their own hips: the arm reaching, not the dancer moved.
                    const auto& hips = k < 2 ? with[i].hips[0] : with[i].hips[1];
                    const auto& alone = k < 2 ? without[i].hips[0] : without[i].hips[1];
                    if (apart < .2f) m.through = (std::max)(m.through, length((with[i].hands[k] - hips) - (without[i].hands[k] - alone)));
                }
                for (std::size_t k = 0; k < 2; ++k) m.dancer = (std::max)(m.dancer, flat(with[i].hips[k] - without[i].hips[k]));
                m.closest = (std::min)(m.closest, apart);
            }
            return m;
        };
        const auto say = [](const char* what, const Moved& m) {
            std::printf("dancers who %s: hips %.2f m apart at the closest; partner reach moves a hand %.1f cm (%.1f through each other) and a "
                        "dancer %.1f cm\n", what, m.closest, m.hand * 100.f, m.through * 100.f, m.dancer * 100.f);
        };
        if (imported) {
            const auto nearby = moved(duetPack(L"near", true, 0.f)), dart = moved(duetPack(L"dart", true, 0.f)),
                       touch = moved(duetPack(L"touch", true, 0.f));
            const auto through = moved(duetPack(L"touch", false, .08f)), wide = moved(duetPack(L"touch", false, .88f));
            say("come near and stay, hands not touching", nearby);
            say("dart in, hands touching for an instant", dart);
            say("come in, hands touching for half a second", touch);
            say("come in, imported one at a time, Left 0.08", through);
            say("come in, imported one at a time, Left 0.88", wide);
            check(nearby.hand < .01f && nearby.dancer < .01f, "hands that only come near a partner are left to the dance");
            check(dart.hand < .02f && dart.dancer < .01f, "and so are hands that touch them for an instant");
            check(through.through < .01f, "dancers set through each other do not reach for each other there");
            // Holding hands: the near hands meet, whatever their arms.
            const auto with = run(duetPack(L"hold", true, 0.f), true), without = run(duetPack(L"hold", true, 0.f), false);
            const auto nearest = [](const Frame& f) {
                float best = 1e9f;
                for (std::size_t a = 0; a < 2; ++a)
                    for (std::size_t b = 2; b < 4; ++b) best = (std::min)(best, length(f.hands[a] - f.hands[b]));
                return best;
            };
            const float held = with.empty() ? 1e9f : nearest(with.back()), loose = without.empty() ? 1e9f : nearest(without.back());
            std::printf("dancers holding hands: wrists %.1f cm apart with partner reach, %.1f cm without\n", held * 100.f, loose * 100.f);
            check(held < loose - .03f, "hands held in the file are brought together");
        }
    }

    // ---- Faces on the game's own faces -------------------------------------------------------------------
    // An MMD morph moves one part of the face, and so does its block on the game's face: a smirk the smug face's mouth,
    // the rest of the face left as the game has it. Damiane wears her own expressions, as the game makes them for her,
    // rather than the ones every other woman shares (those move about twice as far, and swelled her face).
    {
        const auto& her = *woman->rig;
        const auto areaOf = [&](const char* name) { return faceAreaOf(her, her.find(name)); };
        check(areaOf("B_Eyeside_10_L") == FaceArea::eyes && areaOf("B_Eyeball_R") == FaceArea::eyes && areaOf("B_Lip_03_L") == FaceArea::mouth &&
              areaOf("B_Forehead_13_C") == FaceArea::mouth && areaOf("B_Chin1_05_L") == FaceArea::mouth &&
              areaOf("B_Forehead2_01_L") == FaceArea::brows && areaOf("B_Forehead1_00_R") == FaceArea::brows &&
              areaOf("B_Chin_00_L") == FaceArea::other && areaOf("B_Chin_03_L") == FaceArea::other && areaOf("B_Ear_00_L") == FaceArea::other,
              "the face's bones fall into brows, eyes, mouth, and the cheeks and nose between");
        const auto emotions = archive::scan(argv[1], {".paa"}, [](std::string_view path) { return path.find("/99_facial/99_emotion/") != path.npos; });
        const auto clipOf = [&](const Rig& rig, const std::string& path) -> std::shared_ptr<const FaceClip> {
            const auto found = emotions.find(path);
            std::string error;
            return found == emotions.end() ? nullptr : importFaceClip(path, archive::read(found->second), rig, error);
        };
        const std::string women = "character/motion/1_pc/2_phw/99_facial/99_emotion/f_cd_phw_emo_";
        const std::string men = "character/motion/1_pc/1_phm/99_facial/99_emotion/f_cd_phm_emo_";
        const auto has = [](const FaceClip& clip, const Rig& rig, const char* name) {
            return std::find(clip.bones.begin(), clip.bones.end(), rig.find(name)) != clip.bones.end();
        };
        const auto blink = clipOf(*man->rig, men + "blink_00_0001.paa");
        const auto herHappy = clipOf(her, women + "happy_00_0001_damian.paa");
        check(blink && !has(*blink, *man->rig, "B_Ear_00_L") && has(*blink, *man->rig, "B_Eyeside_02_L"),
              "a face clip's broken track is left out (the men's blink throws the ears 1.7 m)");
        check(herHappy && !has(*herHappy, her, "B_NeckCenter_C") && has(*herHappy, her, "B_Lip_03_L"),
              "and so is Damiane's happy face's, which moves the front of her neck 16 cm");
        const auto herSmug = clipOf(her, women + "smug_00_0001_damian.paa"), sharedSmug = clipOf(her, women + "smug_00_0001.paa");
        check(herSmug && sharedSmug, "the game's smug faces read");

        // The size a face is drawn at: the game draws Damiane's about 9% off her skeleton's, every face bone that much
        // nearer its root, and an expression has to go on at that size (at the skeleton's, her face grew wherever one
        // went on). Read from a drawn face wearing one of the game's expressions, which moves a few bones far.
        {
            const int faceRoot = her.find("B_face_com");
            const auto drawnWith = [&](const FaceClip& c, unsigned frame, const Vec3& size, std::vector<Vec3>& rests) {
                std::vector<Vec3> drawn;
                rests.clear();
                for (std::size_t b = 0; b < her.bones.size(); ++b) {
                    if (her.bones[b].parent != faceRoot) continue;
                    Vec3 place = her.bones[b].rest;
                    const auto at = std::find(c.bones.begin(), c.bones.end(), static_cast<int>(b));
                    if (at != c.bones.end())
                        for (int i = 0; i < 3; ++i) place[i] += c.shifts[frame * c.bones.size() + static_cast<std::size_t>(at - c.bones.begin())][i];
                    for (int i = 0; i < 3; ++i) place[i] *= size[i];
                    rests.push_back(her.bones[b].rest);
                    drawn.push_back(place);
                }
                return drawn;
            };
            const auto fear = clipOf(her, women + "fear_00_0001.paa");
            const auto read = [&](const FaceClip* c, unsigned frame, const Vec3& size) {
                if (!c) return Vec3{};
                std::vector<Vec3> rests;
                const auto drawn = drawnWith(*c, frame, size, rests);
                return faceSizeOf(rests, drawn);
            };
            const auto smaller = faceSizeOf({}, {});
            const auto hers = read(herSmug.get(), 357, {.91f, .91f, .91f});
            const auto askew = read(fear.get(), 0, {.95f, .9f, 1.f});
            const auto own = read(fear.get(), 0, {1.f, 1.f, 1.f});
            std::printf("face sizes read: 0.91 under her smug %.3f %.3f %.3f; 0.95/0.90/1 under fear %.3f %.3f %.3f; 1 under fear %.3f %.3f %.3f\n",
                        hers[0], hers[1], hers[2], askew[0], askew[1], askew[2], own[0], own[1], own[2]);
            const auto within = [](const Vec3& a, const Vec3& b, float by) {
                return std::abs(a[0] - b[0]) < by && std::abs(a[1] - b[1]) < by && std::abs(a[2] - b[2]) < by;
            };
            check(smaller[0] == 1.f && smaller[1] == 1.f && smaller[2] == 1.f, "with no face to read, a face is its skeleton's size");
            check(within(hers, {.91f, .91f, .91f}, .01f), "a face drawn 9% small is read so through an expression");
            check(within(askew, {.95f, .9f, 1.f}, .01f), "and each axis on its own");
            check(own[0] == 1.f && own[1] == 1.f && own[2] == 1.f, "a face drawn at its skeleton's size reads as exactly that, even wearing fear");
        }

        // The head a face wears: the game draws Damiane's face bones where her head's skeleton variation puts them (up to
        // 13 mm from the shared skeleton's), and her expressions move her face from there. Her head is told from the
        // women's heads by her drawn face, even with an expression on it.
        {
            const std::string folder = "character/binary/skeletonvariation/1_pc/2_phw/head/head/";
            const auto variations = archive::scan(argv[1], {".pabc"}, [&](std::string_view p) { return p.substr(0, folder.size()) == folder; });
            std::vector<FaceHead> heads;
            for (const auto& [path, entry] : variations) {
                auto head = readFaceHead(path.substr(folder.size()), archive::read(entry), her);
                if (std::count(head.known.begin(), head.known.end(), true) >= 50) heads.push_back(std::move(head));
            }
            const auto hersAt = std::find_if(heads.begin(), heads.end(), [](const FaceHead& h) { return h.name == "phw_00_head_00_0111.pabc"; });
            std::printf("women's heads read: %zu\n", heads.size());
            check(heads.size() > 100 && hersAt != heads.end(), "the women's heads are read, Damiane's among them");
            if (hersAt != heads.end() && herSmug) {
                const auto& mine = *hersAt;
                const auto known = std::count(mine.known.begin(), mine.known.end(), true);
                // Her drawn face as the game drew it in the game (B_Chin_03_L 13.1 mm off the shared rest, B_Forehead_17_C
                // 12.8 mm...), from her head and with her smug face on it.
                std::vector<Vec3> drawn(her.bones.size(), Vec3{NAN, NAN, NAN});
                const auto n = herSmug->bones.size();
                for (std::size_t b = 0; b < her.bones.size(); ++b) {
                    if (her.bones[b].parent != her.find("B_face_com")) continue;
                    drawn[b] = mine.place[b];
                    const auto at = std::find(herSmug->bones.begin(), herSmug->bones.end(), static_cast<int>(b));
                    if (at != herSmug->bones.end())
                        for (int i = 0; i < 3; ++i) drawn[b][i] += herSmug->shifts[357 * n + static_cast<std::size_t>(at - herSmug->bones.begin())][i];
                }
                const auto chin = her.find("B_Chin_03_L");
                const float chinOff = 1000.f * std::sqrt((mine.place[chin][0] - her.bones[chin].rest[0]) * (mine.place[chin][0] - her.bones[chin].rest[0]) +
                                                         (mine.place[chin][1] - her.bones[chin].rest[1]) * (mine.place[chin][1] - her.bones[chin].rest[1]) +
                                                         (mine.place[chin][2] - her.bones[chin].rest[2]) * (mine.place[chin][2] - her.bones[chin].rest[2]));
                float apart = 0.f;
                const int worn = matchFaceHead(heads, her, drawn, &apart);
                std::printf("Damiane's head: %lld face bones placed, B_Chin_03_L %.1f mm off the shared rest; her drawn face (smug on) taken for %s, %.2f mm "
                            "apart in the middle\n", static_cast<long long>(known), chinOff, worn >= 0 ? heads[static_cast<std::size_t>(worn)].name.c_str() : "the shared rest",
                            1000.f * apart);
                check(known > 150 && chinOff > 12.f && chinOff < 15.f, "her head places her face bones as the game draws them");
                check(worn >= 0 && heads[static_cast<std::size_t>(worn)].name == mine.name, "her face is told to be her head's, smug and all");
                const int tongue = her.find("B_Tongue_00");
                check(tongue >= 0 && her.bones[static_cast<std::size_t>(tongue)].second != her.bones[static_cast<std::size_t>(tongue)].parent &&
                      !mine.known[static_cast<std::size_t>(tongue)], "the tongue, kept against another bone, keeps the skeleton's rest");
            }
        }
        // An ogre's head reshapes its face by up to six centimetres from its skeleton's: all of it is read (cut off at
        // three, its own head kept 77 of its face bones and a wrong head was taken for it), and it is told from the rest.
        {
            const std::string skeleton = "character/model/1_pc/14_ptm/ptm_01.pab", folder = "character/binary/skeletonvariation/1_pc/14_ptm/head/head/";
            const auto files = archive::scan(argv[1], {".pab", ".pabc"}, [&](std::string_view p) { return p == skeleton || p.substr(0, folder.size()) == folder; });
            if (files.count(skeleton)) {
                const auto ogre = readRig(skeleton, archive::read(files.at(skeleton)));
                std::vector<FaceHead> heads;
                for (const auto& [path, entry] : files)
                    if (path != skeleton) heads.push_back(readFaceHead(path.substr(folder.size()), archive::read(entry), ogre));
                const auto own = std::find_if(heads.begin(), heads.end(), [](const FaceHead& h) { return h.name == "cd_ptm_00_head_00_0001.pabc"; });
                const auto known = own == heads.end() ? 0 : std::count(own->known.begin(), own->known.end(), true);
                float apart = 0.f;
                int worn = -1;
                if (own != heads.end()) {
                    std::vector<Vec3> drawn(ogre.bones.size(), Vec3{NAN, NAN, NAN});
                    for (std::size_t b = 0; b < ogre.bones.size(); ++b)
                        if (ogre.bones[b].parent == ogre.find("B_face_com")) drawn[b] = own->place[b];
                    worn = matchFaceHead(heads, ogre, drawn, &apart);
                }
                std::printf("ogre: %zu heads, cd_ptm_00_head_00_0001 places %lld face bones; its face taken for %s\n", heads.size(),
                            static_cast<long long>(known), worn >= 0 ? heads[static_cast<std::size_t>(worn)].name.c_str() : "the skeleton's rest");
                check(known > 150, "an ogre's head is read whole");
                check(worn >= 0 && heads[static_cast<std::size_t>(worn)].name == "cd_ptm_00_head_00_0001.pabc", "and its face is told to be that head's");
            }
        }

        check(stage::readFacesForTests(argv[1]) > 40, "the game's face clips are read for the stage");
        Pack faced;
        faced.id = "faces";
        faced.name = "Faces";
        faced.roles = {{"Dancer"}};
        faced.clips.push_back(clip);
        Expression smirk;
        smirk.face = "smug";
        smirk.part = "mouth";
        smirk.length = 4.f;
        smirk.fadeIn = smirk.fadeOut = 0.f;
        faced.expressions = {smirk};
        faced.tidy();
        // The face the scene puts on a woman of the game's key `key` a second in.
        const auto facesOn = [&](const Pack& p, std::uint32_t key) {
            people.clear();
            people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, woman, build(her, 1, 1, 1)};
            people[1].key = key;
            std::vector<stage::Cast> cast(1);
            cast[0].actor = 1;
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(p), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            for (int i = 0; i < 6; ++i) {
                fakeNow += 1. / 60.;
                stage::tick();
            }
            stage::pause();
            stage::seek(1.);
            fakeNow += 1. / 60.;
            stage::tick();
            std::vector<BodyPose::FaceMove> moves;
            if (people[1].pose) moves = people[1].pose->face;
            stage::close();
            fakeNow += 1. / 60.;
            stage::tick();
            return moves;
        };
        // How far the moves are from a clip at its nearest frame (metres): 0 when they are that clip's shape. A bone the
        // clip does not move stays at rest in it.
        const auto offFrom = [](const std::vector<BodyPose::FaceMove>& moves, const FaceClip& c) {
            float nearest = 1e9f;
            for (unsigned frame = 0; frame < c.frames; ++frame) {
                float worst = 0.f;
                for (const auto& m : moves) {
                    const auto at = std::find(c.bones.begin(), c.bones.end(), m.bone);
                    const Vec3 s = at == c.bones.end() ? Vec3{} : c.shifts[frame * c.bones.size() + static_cast<std::size_t>(at - c.bones.begin())];
                    const float dx = s[0] - m.shift[0], dy = s[1] - m.shift[1], dz = s[2] - m.shift[2];
                    worst = (std::max)(worst, std::sqrt(dx * dx + dy * dy + dz * dz));
                }
                nearest = (std::min)(nearest, worst);
            }
            return nearest;
        };
        const auto areas = [&](const std::vector<BodyPose::FaceMove>& moves) {
            std::array<int, 4> count{};
            for (const auto& m : moves) ++count[static_cast<std::size_t>(faceAreaOf(her, m.bone))];
            return count;
        };
        const auto damiane = facesOn(faced, 4), npc = facesOn(faced, 0);
        Pack whole = faced;
        whole.expressions[0].part.clear();
        const auto wholeFace = facesOn(whole, 4);
        const auto mouthOnly = areas(damiane), all = areas(wholeFace);
        std::printf("a smirk on Damiane: %zu face bones (%d mouth, %d brows, %d eyes, %d between), %.2f mm from her own smug face, %.2f mm "
                    "from the shared one; the whole face moves %zu (%d brows, %d eyes)\n", damiane.size(), mouthOnly[3], mouthOnly[1], mouthOnly[2],
                    mouthOnly[0], 1000.f * offFrom(damiane, *herSmug), 1000.f * offFrom(damiane, *sharedSmug), wholeFace.size(), all[1], all[2]);
        const auto whollyMoved = [&](const std::vector<BodyPose::FaceMove>& moves, FaceArea area) {
            return std::all_of(moves.begin(), moves.end(), [&](const BodyPose::FaceMove& m) { return faceAreaOf(her, m.bone) != area || m.weight > .99f; });
        };
        const auto cheekShare = [&](const std::vector<BodyPose::FaceMove>& moves, const char* name) {
            for (const auto& m : moves)
                if (m.bone == her.find(name)) return m.weight;
            return 0.f;
        };
        check(!damiane.empty() && mouthOnly[1] == 0 && mouthOnly[2] == 0 && mouthOnly[3] > 0 && whollyMoved(damiane, FaceArea::mouth),
              "a smirk moves the mouth, and no brow or eye");
        check(cheekShare(damiane, "B_Chin_03_L") > .4f && cheekShare(damiane, "B_Chin_03_L") < .95f && cheekShare(damiane, "B_Chin_00_L") < .05f,
              "and a share of the cheeks, less the nearer the eyes");
        check(all[1] > 0 && all[2] > 0 && wholeFace.size() > damiane.size(), "the whole smug face moves the brows and eyes as well");
        check(offFrom(damiane, *herSmug) < 1e-4f && offFrom(damiane, *sharedSmug) > 1e-3f, "Damiane's smirk is her own smug face's");
        check(!npc.empty() && offFrom(npc, *sharedSmug) < 1e-4f, "another woman's is the smug face the game's women share");

        // The seam a part leaves where it meets the still face, beyond the clip's own: the largest change of stretch
        // between face bones 4 to 20 mm apart (the difference of their moves over their distance), at the clip's frame
        // the face holds. Cut off at its edge, Damiane's smirk left 0.28 between her mouth and ear (a lump there in the
        // game) and her angry brows 0.52 above the eye.
        const auto seamOf = [&](const std::vector<BodyPose::FaceMove>& moves, const FaceClip& c) {
            const auto count = c.bones.size();
            const auto distance = [](const Vec3& a, const Vec3& b) {
                return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
            };
            unsigned held = 0;
            float nearest = 1e9f;
            for (unsigned frame = 0; frame < c.frames; ++frame) {
                float worst = 0.f;
                for (const auto& m : moves) {
                    const auto at = std::find(c.bones.begin(), c.bones.end(), m.bone);
                    if (at != c.bones.end()) worst = (std::max)(worst, distance(c.shifts[frame * count + static_cast<std::size_t>(at - c.bones.begin())], m.shift));
                }
                if (worst < nearest) nearest = worst, held = frame;
            }
            std::vector<Vec3> part(count), whole(count);
            for (std::size_t b = 0; b < count; ++b) {
                whole[b] = c.shifts[held * count + b];
                for (const auto& m : moves)
                    if (m.bone == c.bones[b]) part[b] = {m.shift[0] * m.weight, m.shift[1] * m.weight, m.shift[2] * m.weight};
            }
            float worst = 0.f;
            for (std::size_t i = 0; i < count; ++i)
                for (std::size_t j = i + 1; j < count; ++j) {
                    const float apart = distance(her.bones[static_cast<std::size_t>(c.bones[i])].rest, her.bones[static_cast<std::size_t>(c.bones[j])].rest);
                    if (apart < .004f || apart > .02f) continue;
                    worst = (std::max)(worst, (distance(part[i], part[j]) - distance(whole[i], whole[j])) / apart);
                }
            return worst;
        };
        Pack angry = faced;
        angry.expressions[0].face = "anger";
        angry.expressions[0].part = "brows";
        const auto angerBrows = facesOn(angry, 4);
        const auto herAnger = clipOf(her, women + "anger_00_0001_damian.paa");
        const float smirkSeam = seamOf(damiane, *herSmug), browSeam = herAnger ? seamOf(angerBrows, *herAnger) : 1e9f;
        std::printf("seams on Damiane: smirk %.2f, angry brows %.2f\n", smirkSeam, browSeam);
        check(smirkSeam < .15f, "a smirk meets her still cheeks without a lump");
        check(browSeam < .2f, "angry brows meet her still eyes without a crease");
        const auto lids = std::none_of(angerBrows.begin(), angerBrows.end(), [&](const BodyPose::FaceMove& m) {
            for (const char* lid : {"B_Eyeside_00_L", "B_Eyeside_01_L", "B_Eyeside_02_L", "B_Eyeside_03_L", "B_Eyeside_04_L"})
                if (m.bone == her.find(lid)) return true;
            return false;
        });
        const auto angerAreas = areas(angerBrows);
        check(!angerBrows.empty() && lids && angerAreas[3] == 0 && angerAreas[0] == 0, "and leave the lids, cheeks and mouth alone");

        // A smirk with the mouth open over it (a song's lip sync): the cheeks give way to the open mouth as the mouth's own
        // bones do, instead of rising with the smirk against the open lower face. The step across the mouth's line: the
        // largest difference between a mouth bone's move and a cheek bone's 4 to 20 mm away, over their distance.
        Pack talking = faced;
        Expression open;
        open.face = "mouth open";
        open.length = 4.f;
        open.fadeIn = open.fadeOut = 0.f;
        talking.expressions.push_back(open);
        talking.tidy();
        const auto smirkTalking = facesOn(talking, 4);
        const auto stepAcrossMouth = [&](const std::vector<BodyPose::FaceMove>& moves) {
            const auto moved = [&](int bone) {
                for (const auto& m : moves)
                    if (m.bone == bone) return Vec3{m.shift[0] * m.weight, m.shift[1] * m.weight, m.shift[2] * m.weight};
                return Vec3{};
            };
            float worst = 0.f;
            for (const int a : herSmug->bones)
                for (const int c : herSmug->bones) {
                    if (faceAreaOf(her, a) != FaceArea::mouth || faceAreaOf(her, c) != FaceArea::other) continue;
                    const auto& ra = her.bones[static_cast<std::size_t>(a)].rest;
                    const auto& rc = her.bones[static_cast<std::size_t>(c)].rest;
                    const float apart = std::sqrt((ra[0] - rc[0]) * (ra[0] - rc[0]) + (ra[1] - rc[1]) * (ra[1] - rc[1]) + (ra[2] - rc[2]) * (ra[2] - rc[2]));
                    if (apart < .004f || apart > .02f) continue;
                    const auto ma = moved(a), mc = moved(c);
                    worst = (std::max)(worst, std::sqrt((ma[0] - mc[0]) * (ma[0] - mc[0]) + (ma[1] - mc[1]) * (ma[1] - mc[1]) + (ma[2] - mc[2]) * (ma[2] - mc[2])) / apart);
                }
            return worst;
        };
        // A blink held shut (MMD's まばたき at full): her eyes-closed clip keys her nose, cheeks and lips at rest beside her
        // lids, and taking those to the skeleton's rest pinched her nose and squashed her cheeks in the game. Only the
        // bones a clip moves are its expression's; the lids close and the rest of her face stays as the game draws it.
        Pack blinking = faced;
        blinking.expressions[0].face = "eyes closed";
        blinking.expressions[0].part.clear();
        const auto shut = facesOn(blinking, 4);
        const auto shutAreas = areas(shut);
        std::printf("a blink on Damiane: %zu face bones (%d eyes, %d mouth, %d brows, %d between)\n", shut.size(), shutAreas[2], shutAreas[3],
                    shutAreas[1], shutAreas[0]);
        check(!shut.empty() && shutAreas[2] == static_cast<int>(shut.size()), "a blink closes her lids and moves nothing else of her face");
        const float talkingStep = stepAcrossMouth(smirkTalking), smirkStep = stepAcrossMouth(damiane);
        std::printf("step across the mouth's line on Damiane: smirk %.2f, smirk with the mouth open %.2f\n", smirkStep, talkingStep);
        check(!smirkTalking.empty() && talkingStep < .3f, "a smirk with the mouth open over it leaves no step at the mouth's line");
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
        // Added in the Studio to the pack being edited, a face file's faces and a camera file's camera come back as what
        // was added, for the Studio's own copy of the pack to take in: 1.0.2 merged only characters, clips and sounds,
        // and saving the Studio's copy dropped the faces and camera again.
        const auto plain = library::importFiles({b / L"motion.vmd"}, false);
        check(!plain.folder.empty() && plain.pack.expressions.empty() && plain.pack.cameras.empty(), "a dance alone has no faces or camera");
        const auto withFaces = library::addAnimation({plain.folder, plain.pack}, a / L"Facials.vmd", 0, 1.f);
        check(withFaces.error.empty() && !withFaces.addedExpressions.empty() &&
              withFaces.addedExpressions.size() == withFaces.pack.expressions.size() && withFaces.addedExpressions[0].start >= 1.f,
              "a face file added to a pack says which faces it added, at the playhead");
        const auto withCamera = library::addAnimation({withFaces.folder, withFaces.pack}, a / L"camera.vmd", 0, 0.f);
        check(withCamera.error.empty() && withCamera.addedCameras.size() == 1 && withCamera.pack.cameras.size() == 1 &&
              withCamera.addedExpressions.empty() && withCamera.pack.expressions.size() == withFaces.pack.expressions.size(),
              "and a camera file its camera, keeping the faces");

        // The drop folder: a dance's folder dropped whole.
        std::filesystem::copy(a, library::dropFolder() / L"Dance A", std::filesystem::copy_options::recursive, ignored);
        const auto dropped = library::importDropped();
        const auto packs = std::count_if(dropped.begin(), dropped.end(), [](const library::Result& r) { return !r.folder.empty(); });
        const bool together = std::any_of(dropped.begin(), dropped.end(), [](const library::Result& r) {
            return !r.folder.empty() && r.pack.cameras.size() == 1 && !r.pack.expressions.empty();
        });
        check(packs == 1 && together, "a dance dropped with its camera and faces makes one pack with all three");
        check(library::importDropped().empty(), "dropped files are taken once");

        // A pack made in the Studio, exported and installed back: one pack, the one made, as it was. F.A.P.S 1.0.3 and
        // before put every new Studio pack in a folder named "Pack" (the pack was moved into the call that made its
        // folder before its name was read), so installing its export, which looks for a folder named after the pack,
        // put a second copy beside it, both with the same id; the Studio then took one copy's clips and sounds into the
        // other, everything twice.
        {
            auto studio = library::newPack("Studio test pack");
            check(studio.folder.filename() == L"Studio test pack", "a new pack's folder is named after it");
            studio = library::addAnimation({studio.folder, studio.pack}, a / L"motion.vmd", 0, 0.f);
            studio = library::addSound({studio.folder, studio.pack}, a / L"song.wav", 0.f);
            auto made = studio.pack;
            const bool built = !studio.folder.empty() && made.clips.size() == 1 && made.sounds.size() == 1;
            check(built, "the Studio pack has its clip and its sound");
            if (built) {
                made.clips[0].loop = true;
                made.clips[0].length = 8.f;
                made.sounds[0].loop = false;
                std::string why;
                savePack(studio.folder, made, why);
                const auto file = library::exportsFolder() / L"Studio test pack.fapspack";
                check(exportPack(studio.folder, made, file, why), "the Studio pack exports");
                const auto sameId = [&] {
                    std::vector<library::Item> found;
                    for (auto& item : library::scan())
                        if (item.pack.id == made.id) found.push_back(std::move(item));
                    return found;
                };
                const auto installed = installPack(file, library::packsFolder(), why);
                auto copies = sameId();
                check(installed == studio.folder && copies.size() == 1, "installing its export replaces it, not a second copy beside it");
                check(copies.size() == 1 && packText(copies[0].pack) == packText(made), "and it comes back as it was exported");
                // A pack a 1.0.3 Studio made sits in a "Pack" folder: installing its export replaces that one too.
                const auto older = library::packsFolder() / L"Pack 7";
                std::error_code moved;
                std::filesystem::rename(studio.folder, older, moved);
                const auto again = installPack(file, library::packsFolder(), why);
                copies = sameId();
                check(!moved && again == older && copies.size() == 1, "a pack in an older Studio's \"Pack\" folder is replaced by its own export");
                check(copies.size() == 1 && copies[0].pack.clips.size() == 1 && copies[0].pack.sounds.size() == 1 && copies[0].pack.clips[0].loop &&
                      !copies[0].pack.sounds[0].loop && std::abs(copies[0].pack.duration() - made.duration()) < 1e-3f,
                      "one clip and one sound, the clip looped and the sound not, as long as it was");
                // A player's export came back with every sound's Loop ticked. Every switch of a sound (Loop, Plays through
                // loops, Keeps the time) and a clip's Loop, each way round, comes back as it was exported and installed,
                // read again from disk as at the next start, and the pack as long as it was.
                int lost = 0;
                for (int flags = 0; flags < 16; ++flags) {
                    auto varied = made;
                    varied.sounds[0].loop = (flags & 1) != 0;
                    varied.sounds[0].through = (flags & 2) != 0;
                    varied.sounds[0].clock = (flags & 4) != 0;
                    varied.clips[0].loop = (flags & 8) != 0;
                    savePack(older, varied, why);
                    const auto out = library::exportsFolder() / L"Studio flags.fapspack";
                    const bool exported = exportPack(older, varied, out, why);
                    const auto into = exported ? installPack(out, library::packsFolder(), why) : std::filesystem::path();
                    const auto back = sameId();
                    const bool same = into == older && back.size() == 1 && packText(back[0].pack) == packText(varied) &&
                                      back[0].pack.sounds[0].loop == varied.sounds[0].loop && back[0].pack.sounds[0].through == varied.sounds[0].through &&
                                      back[0].pack.sounds[0].clock == varied.sounds[0].clock && back[0].pack.clips[0].loop == varied.clips[0].loop &&
                                      std::abs(back[0].pack.clips[0].length - varied.clips[0].length) < 1e-4f &&
                                      std::abs(back[0].pack.duration() - varied.duration()) < 1e-3f;
                    if (!same) {
                        ++lost;
                        std::printf("  sound loop %d through %d clock %d, clip loop %d: came back otherwise\n", flags & 1, (flags >> 1) & 1, (flags >> 2) & 1, (flags >> 3) & 1);
                    }
                }
                check(lost == 0, "every switch of a sound and a clip comes back from export, install and a fresh start as it was");
            }
        }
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
