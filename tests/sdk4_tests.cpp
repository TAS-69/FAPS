// SDK 4, as the Hold Hands example uses it (docs in its folder: faps-sdk4-spec.md), on the real scene runtime with a
// pretend game: a scene that leaves the player free and walks along with its cast; its speed; a hold whose holder is
// the player outside the scene, their arm reaching too; who may be cast; a short step for the walking NPC; and the
// frame listener it all runs from. sdk4_tests.exe <game folder> <animation>
#include "pretend_game.h"

#include <functional>
#include <thread>

namespace {
double steadyNow = 1000.;
double steadyClock() { return steadyNow; }
void frames(int n, double each = 1. / 60.) {
    for (int i = 0; i < n; ++i) {
        steadyNow += each;
        groundFrame();
        stage::tick();
    }
}

// The pose the game would draw for someone: their build with the scene's pose on, as drawn() has it.
std::vector<Matrix> posedLocals(const Person& p) {
    auto locals = p.build;
    if (!p.pose) return locals;
    const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
        auto m = XMMatrixRotationQuaternion(q(turn));
        m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
        locals[bone] = matrix(m);
    };
    if (!p.pose->jointsOnly) set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
    for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, joint.placed ? &joint.place : nullptr);
    return locals;
}
// A body spot's middle in the world as drawn, measured as F.A.P.S measures anyone (their girth, their build).
XMVECTOR spotWorld(std::uintptr_t actor, int spot) {
    const auto& p = people[actor];
    Fit fit(p.binding);
    Girth girth;
    if (actorGirth(actor, girth)) fit.girth(girth);
    fit.measure(p.build);
    fit.takePose(posedLocals(p));
    return XMVector3Rotate(v(fit.spot(spot).centre) * v(p.place.scale), q(p.place.rotation)) + v(p.place.position);
}

// Where a hand holds another hand: in front of its palm, one palm and one hand thick away (Fit::gripPoint), in the world;
// and a spot's size.
XMVECTOR gripWorld(std::uintptr_t actor, int side, float radius) {
    const auto& p = people[actor];
    Fit fit(p.binding);
    Girth girth;
    if (actorGirth(actor, girth)) fit.girth(girth);
    fit.measure(p.build);
    fit.takePose(posedLocals(p));
    return XMVector3Rotate(v(fit.gripPoint(side, radius)) * v(p.place.scale), q(p.place.rotation)) + v(p.place.position);
}
float spotRadius(std::uintptr_t actor, int spot) {
    const auto& p = people[actor];
    Fit fit(p.binding);
    Girth girth;
    if (actorGirth(actor, girth)) fit.girth(girth);
    fit.measure(p.build);
    return fit.spot(spot).radius;
}

// The hold events, as a mod hears them.
std::vector<std::pair<std::uint32_t, std::uint32_t>> heardEvents;
void FAPS_CALL heardEvent(void*, std::uint32_t event, std::uint32_t detail, const FapsState*) { heardEvents.push_back({event, detail}); }
struct Heard {
    int calls = 0;
    std::shared_ptr<const BodyPose> poseSeen, poseAfter;
    std::function<void()> then;
};
void FAPS_CALL heardFrame(void* user, float) {
    auto& listener = *static_cast<Heard*>(user);
    ++listener.calls;
    listener.poseSeen = people[2].pose;
    if (listener.then) listener.then();
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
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
    const auto file = importMotion(argv[2]);
    if (file.motions.empty() || !woman || !man) return 1;

    // A walk, and one moment of it held still.
    const auto folder = std::filesystem::temp_directory_path() / L"faps-sdk4-test";
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);
    const auto& walk = *file.motions[0];
    auto still = std::make_shared<Motion>(walk);
    for (unsigned f = 1; f < still->frames; ++f) {
        std::copy_n(still->turns.begin(), still->columns, still->turns.begin() + std::ptrdiff_t(f) * still->columns);
        std::copy_n(still->places.begin(), int(sFingers), still->places.begin() + std::ptrdiff_t(f) * sFingers);
    }
    writeMotion(folder / L"motions" / L"walk.motion", walk);
    writeMotion(folder / L"motions" / L"still.motion", *still);
    const auto packOf = [](const char* motion) {
        Pack pack;
        pack.id = std::string("sdk4-") + motion;
        pack.name = motion;
        pack.roles = {{"Partner"}};
        Clip clip;
        clip.motion = motion;
        clip.length = 60.f;
        clip.loop = true;
        clip.blendIn = clip.blendOut = 0.f;
        clip.x = 2.f;  // walking along, the pack places nobody
        pack.clips.push_back(clip);
        pack.ending = Pack::Ending::start;
        pack.tidy();
        return pack;
    };
    const auto walking = std::make_shared<const Pack>(packOf("walk.motion"));
    const auto standing = std::make_shared<const Pack>(packOf("still.motion"));
    const auto dir = std::make_shared<const std::filesystem::path>(folder);
    stage::setClockForTests(&steadyClock);
    triggers::listenEvents(&heardEvent, nullptr, ~0u);
    const auto fresh = [&] {
        people.clear();
        people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};                      // the player
        people[2] = {{{.35f, 0, .75f}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};         // their partner
        people[1].id = "Player";
    };
    const auto castPartner = [] {
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 2;
        return cast;
    };
    stage::PlayFlags walkFlags;
    walkFlags.playerFree = walkFlags.walkAlong = true;

    // ---- PLAYER_FREE and WALK_ALONG ----------------------------------------------------------------------------
    std::puts("A scene that leaves the player free and walks along with its cast");
    {
        fresh();
        stage::open(walking, dir, castPartner(), walkFlags);
        stage::play();
        frames(20);
        const auto status = stage::status();
        check(status.flags.playerFree && status.flags.walkAlong, "the scene says it leaves the player free and walks along");
        check(people[2].pose != nullptr, "the partner is posed");
        check(people[2].moves == 0, "nobody is moved to a mark");
        check(people[2].held, "their AI is held while they're cast");
        const auto hips = joint(people[2], sPelvis);
        const auto off = hips - v(people[2].place.position);
        std::printf("    hips %.2f m from where the game has her (the pack would put her 2 m off)\n", flat(off));
        check(flat(off) < .4f, "she's drawn where the game has her, not where the pack would put her");
        // The game moves her 3 m: she's drawn 3 m on.
        people[2].place.position[0] += 3.f;
        frames(2);
        const auto moved = joint(people[2], sPelvis) - hips;
        std::printf("    the game moved her 3 m; her hips moved %.2f m\n", flat(moved));
        check(std::abs(flat(moved) - 3.f) < .25f, "a role whose character the game moves 3 m is drawn 3 m on");
        // The walk's own travel is taken out: two seconds on, where the game keeps her, she has walked on the spot.
        const auto before = joint(people[2], sPelvis);
        frames(120);
        const auto walked = flat(joint(people[2], sPelvis) - before);
        std::printf("    two seconds of the walk later her hips are %.2f m from where they were\n", walked);
        check(walked < .3f, "a clip that travels plays in place");
        // set_rate(2): the clock goes twice as fast, from now on, with no jump.
        const double t0 = stage::status().time;
        check(stage::setRate(2.), "set_rate takes a scene playing");
        float worstStep = 0.f;
        auto last = joint(people[2], sPelvis);
        for (int i = 0; i < 60; ++i) {
            stage::setRate(i % 2 ? 1.5 : .6);  // every frame, as Hold Hands does
            frames(1);
            const auto now = joint(people[2], sPelvis);
            worstStep = (std::max)(worstStep, length(now - last));
            last = now;
        }
        stage::setRate(2.);
        const double t1 = stage::status().time;
        frames(60);
        const double t2 = stage::status().time;
        std::printf("    a second at rate 2 played %.3f s of the scene; at most %.1f mm a frame while the rate changed every frame\n", t2 - t1,
                    worstStep * 1000.f);
        check(std::abs((t2 - t1) - 2.) < .05, "set_rate(2): the clock moves twice as fast");
        check(t1 > t0 && worstStep < .06f, "a rate changed every frame never jumps the pose");
        stage::close();
        frames(2);
        check(people[2].moves == 0 && !people[2].held, "at the end nobody is moved home, and her AI is let go");
        check(!stage::setRate(1.), "set_rate without a scene says no");
    }

    // ---- Frame listeners and the step --------------------------------------------------------------------------
    std::puts("Frame listeners and a step for the walking partner");
    {
        fresh();
        people[3] = {{{3, 0, 3}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};  // not cast
        people[2].place.position[1] = .5f;
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(5);
        Heard listener;
        check(stage::addFrameListener(&heardFrame, &listener), "a frame listener is added");
        check(stage::addFrameListener(&heardFrame, &listener), "adding it again does nothing more");
        frames(3);
        check(listener.calls == 3, "it's called once a tick");
        stage::tick();  // the game's second frame call, at the same moment
        check(listener.calls == 3, "and once a frame, however many times the game calls in it");
        frames(1);
        check(listener.poseSeen != nullptr && listener.poseSeen != people[2].pose, "before anyone is posed");
        // Steps, from the listener.
        int accepted = 0, refusedFar = 0, refusedPlayer = 0, refusedUncast = 0, twice = 0;
        listener.then = [&] {
            const auto& at = people[2].place.position;
            accepted += stage::stepCharacter(2, {at[0] + .3f, 5.f, at[2]}, .2f);
            twice += stage::stepCharacter(2, {at[0] + .1f, at[1], at[2]}, .2f);
            refusedFar += !stage::stepCharacter(2, {at[0] + .8f, at[1], at[2]}, .2f);
            refusedPlayer += !stage::stepCharacter(1, {people[1].place.position[0] + .1f, 0, 0}, 0.f);
            refusedUncast += !stage::stepCharacter(3, {3.1f, 0, 3}, 0.f);
        };
        const float x0 = people[2].place.position[0];
        frames(1);
        listener.then = nullptr;
        std::printf("    stepped to %.2f m on, height %.2f m\n", people[2].place.position[0] - x0, people[2].place.position[1]);
        check(accepted == 1 && std::abs(people[2].place.position[0] - x0 - .3f) < 1e-4f, "a 0.3 m step is taken");
        check(std::abs(people[2].place.position[1] - .5f) < 1e-6f, "the height is left as the game had it");
        check(twice == 0, "a second step in one frame is refused");
        check(refusedFar == 1, "a 0.8 m step is refused");
        check(refusedPlayer == 1, "the player is never stepped");
        check(refusedUncast == 1, "someone not cast is never stepped");
        const auto drawnAt = joint(people[2], sPelvis);
        check(flat(drawnAt - v(people[2].place.position)) < .4f, "the partner is drawn where they were stepped to");
        bool otherThread = true;
        std::thread([&] { otherThread = stage::stepCharacter(2, people[2].place.position, 0.f); }).join();
        check(!otherThread, "a step from another thread than the game's is refused");
        people[2].drawn = false;
        bool notDrawn = true;
        listener.then = [&] { notDrawn = stage::stepCharacter(2, {people[2].place.position[0] + .1f, 0, people[2].place.position[2]}, 0.f); };
        frames(1);
        listener.then = nullptr;
        people[2].drawn = true;
        check(!notDrawn, "someone the game hasn't drawn a moment ago is never stepped");
        check(stage::removeFrameListener(&heardFrame, &listener), "the listener is removed");
        const int calls = listener.calls;
        frames(3);
        check(listener.calls == calls, "a removed listener is called no more");
        stage::close();
        frames(2);
        // A scene that doesn't walk along steps nobody.
        stage::open(standing, dir, castPartner());
        stage::play();
        frames(3);
        bool stepped = true;
        stage::addFrameListener(&heardFrame, &listener);
        listener.then = [&] { stepped = stage::stepCharacter(2, {people[2].place.position[0] + .1f, 0, people[2].place.position[2]}, 0.f); };
        frames(1);
        listener.then = nullptr;
        stage::removeFrameListener(&heardFrame, &listener);
        check(!stepped, "a scene that doesn't walk along steps nobody");
        stage::close();
        frames(2);
    }

    // ---- The step, hard: a long walk with everything going wrong under it --------------------------------------
    std::puts("Steps through a long walk with the partner flickering out of sight, vanishing and the scene closing");
    {
        fresh();
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(5);
        Heard listener;
        stage::addFrameListener(&heardFrame, &listener);
        unsigned seed = 12345;
        const auto random = [&] {
            seed = seed * 1103515245u + 12345u;
            return static_cast<float>((seed >> 8) & 0xFFFF) / 65535.f;
        };
        int asked = 0, taken = 0, badTaken = 0;
        float longest = 0.f;
        listener.then = [&] {
            const auto at = people[2].place.position;
            const float step = random() * .9f, turn = random() * 6.2832f;
            const bool drawnNow = people[2].drawn && people[2].alive;
            const Vec3 to{at[0] + step * std::sin(turn), random() * 3.f, at[2] + step * std::cos(turn)};
            ++asked;
            const int moves = people[2].moves;
            const bool ok = stage::stepCharacter(2, to, turn);
            if (ok) {
                ++taken;
                longest = (std::max)(longest, step);
                badTaken += !drawnNow || step > .6f || people[2].moves != moves + 1;
            } else {
                badTaken += people[2].moves != moves;  // refused: never written
            }
            stage::stepCharacter(2, to, turn);  // twice in a frame: refused
        };
        for (int i = 0; i < 3000; ++i) {
            people[2].drawn = (i / 37) % 5 != 0;           // out of sight now and then
            if (i == 2000) people[2].alive = false;         // gone (a loading screen)
            if (i == 2100) people[2].alive = true;
            frames(1);
        }
        stage::close();
        bool afterClose = true;
        listener.then = [&] { afterClose = stage::stepCharacter(2, people[2].place.position, 0.f); };
        frames(2);
        listener.then = nullptr;
        stage::removeFrameListener(&heardFrame, &listener);
        std::printf("    %d steps asked, %d taken, the longest %.2f m; %d taken that shouldn't have been\n", asked, taken, longest, badTaken);
        check(taken > 500 && badTaken == 0 && longest <= .6f, "every step taken is short, of someone drawn and alive, once a frame");
        check(!afterClose, "no step once the scene has closed");
    }

    // ---- The ground under a stepped walker is the game's ------------------------------------------------------
    // In game (0.6.93, HH-01 B) the step wrote back the height the walker was drawn at, a frame behind the body, over the
    // game's own settling, and they sank faster each frame. Here the game settles them onto a slope each frame and draws
    // them a frame late: walked 1.5 m down it, they must stand on it, never held at the height they were drawn at.
    std::puts("Walked down a slope, a stepped walker stands on the game's ground");
    {
        fresh();
        const float x0 = people[2].place.position[0], y0 = people[2].place.position[1];
        people[2].ground = [=](float x, float) { return y0 - .1f * (x - x0); };  // 10% down along +x
        people[2].drawnAt = people[2].wasAt = people[2].place.position;
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(5);
        Heard listener;
        stage::addFrameListener(&heardFrame, &listener);
        int taken = 0;
        float worst = 0.f;
        // As a mod walking someone along does: from where F.A.P.S says they stand (character_place), a step on. Read from the
        // drawn place, a frame behind, each step would start a step short.
        float readBehind = 0.f, readOff = 0.f;
        Vec3 lastTo{};
        bool stepped = false;
        listener.then = [&] {
            Vec3 at{};
            float yaw = 0.f;
            if (!stage::characterPlace(2, at, yaw)) return;
            Placement drawn;
            readPlacement(2, drawn);
            if (stepped) {
                readOff = (std::max)(readOff, std::hypot(at[0] - lastTo[0], at[2] - lastTo[2]));
                readBehind = (std::max)(readBehind, std::hypot(drawn.position[0] - lastTo[0], drawn.position[2] - lastTo[2]));
            }
            lastTo = {at[0] + .02f, at[1] + 1.f, at[2]};  // 1.2 m/s; the height asked is ignored
            stepped = stage::stepCharacter(2, lastTo, 0.f);
            taken += stepped;
        };
        for (int i = 0; i < 75; ++i) {
            frames(1);
            const auto& at = people[2].place.position;
            if (i > 2) worst = (std::max)(worst, std::abs(at[1] - people[2].ground(at[0], at[2])));
        }
        std::printf("    read back the next frame: character_place %.1f mm from the step, the drawn place %.1f mm\n", readOff * 1000.f,
                    readBehind * 1000.f);
        check(readOff < .0005f, "character_place answers where a character was just stepped, not where the game draws them a frame late");
        listener.then = nullptr;
        stage::removeFrameListener(&heardFrame, &listener);
        const auto& at = people[2].place.position;
        std::printf("    %d steps, %.2f m along, %.3f m down; the farthest from the ground %.1f mm\n", taken, at[0] - x0, y0 - at[1], worst * 1000.f);
        check(taken >= 70 && at[0] - x0 > 1.4f && worst < .005f, "a stepped walker stays on the game's ground: the step never writes a height");
        stage::close();
        frames(2);
        people[2].ground = nullptr;
    }

    // ---- A wall holds the walker back -----------------------------------------------------------------------------
    // As Hold Hands 0.1.5 walks someone: from its own model of their place, a step a frame, reading character_place only to
    // see whether they've fallen behind. A wall half a metre on stops the body; character_place must say so (and the walker be
    // drawn there) within a step or two of the 10 cm the game may differ by, not only once steps are refused 0.6 m on.
    std::puts("A wall holds a stepped walker back");
    {
        fresh();
        const float x0 = people[2].place.position[0], y0 = people[2].place.position[1];
        people[2].ground = [=](float, float) { return y0; };
        people[2].drawnAt = people[2].wasAt = people[2].place.position;
        people[2].wallX = x0 + .5f;
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(5);
        Heard listener;
        stage::addFrameListener(&heardFrame, &listener);
        Vec3 model = people[2].place.position;
        float worstAhead = 0.f, freeOff = 0.f;
        int frame = 0;
        listener.then = [&] {
            Vec3 at{};
            float yaw = 0.f;
            if (!stage::characterPlace(2, at, yaw)) return;
            if (frame > 2 && model[0] < x0 + .45f) freeOff = (std::max)(freeOff, std::abs(at[0] - model[0]));  // before the wall
            if (frame > 40) worstAhead = (std::max)(worstAhead, at[0] - people[2].wallX);  // well into the wall
            model[0] += .02f;
            if (!stage::stepCharacter(2, model, 0.f)) model = at;  // refused: take the game's place again
            ++frame;
        };
        frames(75);
        listener.then = nullptr;
        stage::removeFrameListener(&heardFrame, &listener);
        std::printf("    before the wall character_place read %.1f mm from the model; at the wall, at most %.0f mm past it\n",
                    freeOff * 1000.f, worstAhead * 1000.f);
        check(freeOff < .0005f, "walking free, character_place answers the step");
        check(worstAhead < .1f + .05f, "held back by a wall, character_place says where the game has them (within its 10 cm and a step)");
        stage::close();
        frames(2);
        people[2].ground = nullptr;
        people[2].wallX = 1e9f;
    }

    // ---- Who may be cast ---------------------------------------------------------------------------------------
    std::puts("Who may be cast");
    {
        fresh();
        people[4] = {{{2, 0, 0}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
        people[5] = {{{2, 0, 1}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, .55f, .8f, .8f)};
        people[6] = {{{2, 0, 2}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
        people[7] = {{{2, 0, 3}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
        people[4].id = "NHW_Adult_Citizen_01";
        people[5].id = "NHW_Short_Citizen_02";
        people[5].drawn = false;
        people[6].id = "NHM_Child_MiddleCitizen_6011";
        people[7].id = "Animal_Wolf_01";
        Fit little(woman);
        little.measure(people[5].build);
        std::printf("    the small body's legs measure %.2f m\n", little.leg());
        check(little.leg() < .70f, "(the small body is a child's size)");
        check(stage::castable(4) == 1, "a grown woman by id and legs can be cast");
        check(stage::castable(5) == -1, "a human body not drawn yet is not known");
        people[5].drawn = true;
        check(stage::castable(5) == 0, "once drawn and measured, legs under 0.70 m: never");
        check(stage::castable(6) == 0, "a child by id: never");
        check(stage::castable(7) == 0, "an animal: never");
        check(stage::castable(1) == 0, "the player: never");
        check(stage::castable(99) == 0, "someone gone: never");
        check(stage::castable(4) == 1 && stage::castable(5) == 0, "the answers are kept");
    }

    // ---- A hold from outside the scene ----------------------------------------------------------------------------
    std::puts("The player holding the partner's hand from outside the scene");
    // The player stands as people do, arms down - the game's own pose of him here is the still moment of the walk - not
    // in his skeleton's T-pose, his hand out at shoulder height.
    std::vector<Matrix> playerStance;
    {
        fresh();
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        stage::open(standing, dir, cast);
        stage::play();
        frames(10);
        playerStance = posedLocals(people[1]);
        stage::close();
        frames(2);
    }
    for (const bool reach : {false, true}) {
        fresh();
        people[1].build = playerStance;
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(10);
        // On the holding side, her right hand 15 cm behind his left as their own animations have them: within reach.
        const auto apart = spotWorld(1, spLHand) - spotWorld(2, spRHand);
        people[2].place.position[0] += XMVectorGetX(apart);
        people[2].place.position[2] += XMVectorGetZ(apart) + .15f;
        frames(5);
        const auto hipsBefore = joint(people[2], sPelvis) - v(people[2].place.position);
        check(stage::holdFromOutside(0, "r_hand", 6, "l_hand", 0.f, 0.f, 1.f, reach) == 0, "nobody's hand is held by someone not there");
        people[6] = {{{1, 0, 1}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
        people[6].id = "NHM_Child_MiddleCitizen_6011";
        check(stage::holdFromOutside(0, "r_hand", 6, "l_hand", 0.f, 0.f, 1.f, reach) == 0, "a child never holds anyone");
        check(stage::holdFromOutside(0, "r_hand", 2, "l_hand", 0.f, 0.f, 1.f, reach) == 0, "someone cast in the scene isn't outside it");
        const auto id = stage::holdFromOutside(0, "r_hand", 1, "l_hand", 0.f, 0.f, 1.f, reach);
        check(id != 0, reach ? "the player holds her hand, their arm reaching too" : "the player holds her hand");
        // They walk on at 1 m/s, together: the game moves both, as the trail and the step would.
        // Her hand goes in front of his palm, as a hand holds a hand in a scene: 0.6.96 put the middles of the two palms
        // together, the hands inside each other ("hand holding position is off", TASx69).
        const float hers = spotRadius(2, spRHand), his = spotRadius(1, spLHand);
        float worstHand = 0.f, worstHips = 0.f, gap = -1.f, closest = 1.f;
        for (int i = 0; i < 90; ++i) {
            people[1].place.position[2] -= 1.f / 60.f;
            people[2].place.position[2] -= 1.f / 60.f;
            frames(1);
            if (i < 5) continue;
            worstHand = (std::max)(worstHand, length(spotWorld(2, spRHand) - gripWorld(1, 0, hers)));
            closest = (std::min)(closest, length(spotWorld(2, spRHand) - spotWorld(1, spLHand)));
            worstHips = (std::max)(worstHips, length(joint(people[2], sPelvis) - v(people[2].place.position) - hipsBefore));
            for (const auto& h : stage::holds())
                if (h.id == id) gap = h.gap;
        }
        std::printf("    %s: her hand %.2f mm from where his holds it at most, the palms %.1f mm apart at the closest (a palm and a "
                    "hand thick: %.1f), her hips %.1f mm from her animation's, the hold's gap %.2f mm\n",
                    reach ? "reaching" : "holding", worstHand * 1000.f, closest * 1000.f, (hers + his) * 1000.f, worstHips * 1000.f, gap * 1000.f);
        check(worstHand < .001f, "her hand stays within 1 mm of where his holds it as they walk");
        check(closest > (hers + his) * .9f, "palm to palm: the hands never sit inside each other");
        check(gap >= 0.f && gap < .001f, "the hold's gap is reported");
        check(worstHips < .02f, "her hips stay on her animation (within 2 cm) at 1 m/s");
        bool outside = false;
        for (const auto& h : stage::holds()) outside = outside || (h.id == id && h.holderRole == -1 && h.heldRole == 0 && h.holderSpot == "l_hand");
        check(outside, "hold_info has it: the holder outside the scene");
        bool began = false;
        for (const auto& [event, detail] : heardEvents) began = began || (event == FAPS_EVENT_HOLD_BEGAN && detail == id);
        check(began, "HOLD_BEGAN is heard");
        if (reach) {
            // Only the player's left arm is posed, over the game's own pose.
            const auto& pose = people[1].pose;
            bool armOnly = pose && pose->jointsOnly && !pose->fit.joints.empty();
            const auto& b = *man;
            const int top = b.at[sLClavicle] >= 0 ? b.at[sLClavicle] : b.at[sLUpperArm];
            std::vector<bool> inArm(b.core.size(), false);
            std::vector<bool> armBone(b.rig->bones.size(), false);
            for (std::size_t c = 0; c < b.core.size(); ++c) {
                inArm[c] = static_cast<int>(c) == top || (b.parent[c] >= 0 && inArm[static_cast<std::size_t>(b.parent[c])]);
                if (inArm[c]) armBone[static_cast<std::size_t>(b.core[c])] = true;
            }
            int outsideArm = 0;
            if (pose)
                for (const auto& joint : pose->fit.joints) outsideArm += !armBone[static_cast<std::size_t>(joint.bone)];
            const auto hisHips = joint(people[1], sPelvis), hisRightHand = joint(people[1], sRHand);
            auto unposed = people[1];
            unposed.pose = nullptr;
            const float moved = length(hisHips - joint(unposed, sPelvis)) + length(hisRightHand - joint(unposed, sRHand));
            std::printf("    his pose: %zu joints, %d outside his left arm; the rest of him %.2f mm from the game's\n", pose ? pose->fit.joints.size() : 0,
                        outsideArm, moved * 1000.f);
            check(armOnly && outsideArm == 0 && moved < 1e-4f, "with REACH, only the player's holding arm differs from the game's pose");
            const float handMoved = length(joint(people[1], sLHand) - joint(unposed, sLHand));
            check(handMoved > .01f, "and that arm reaches");
        } else {
            check(people[1].pose == nullptr, "without REACH, the player is never posed");
        }
        // Let go: it blends out, and nothing stays on the player.
        check(stage::releaseHold(id, .2f), "the hold is let go");
        frames(30);
        bool ended = false;
        for (const auto& [event, detail] : heardEvents) ended = ended || (event == FAPS_EVENT_HOLD_ENDED && detail == id);
        check(ended, "HOLD_ENDED is heard");
        check(people[1].pose == nullptr, "nothing stays on the player once it's let go");
        stage::close();
        frames(2);
        check(people[1].pose == nullptr, "nor once the scene ends");
        // Asked who they are for the hold, they are looked at for 10 s more, and then no longer.
        frames(120, .1);
        check(people[1].pose == nullptr && !people[1].watched, "and a moment later nobody watches them");
    }

    // ---- Holds added through the SDK keep real seconds ---------------------------------------------------------
    std::puts("Added holds keep real seconds");
    {
        fresh();
        stage::open(standing, dir, castPartner(), walkFlags);
        stage::play();
        frames(5);
        stage::setRate(3.);
        const auto id = stage::holdFromOutside(0, "r_hand", 1, "l_hand", 1.f, 0.f, 1.f, false);
        frames(30);  // half a second
        float share = 0.f;
        for (const auto& h : stage::holds())
            if (h.id == id) share = h.share;
        std::printf("    half a second into a 1 s blend at rate 3: %.2f on\n", share);
        check(share > .2f && share < .8f, "a hold's blend is real seconds, whatever the rate");
        stage::close();
        frames(2);
    }

    std::printf(failures ? "%d checks failed\n" : "SDK 4 checks passed\n", failures);
    return failures ? 1 : 0;
}
