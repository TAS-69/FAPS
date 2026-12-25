// Runs the real scene runtime with a pretend game: two characters of different builds, standing anywhere, facing any
// way. stage_tests.exe <game folder> <animation>
#include "pretend_game.h"

#include <chrono>
#include <mutex>
#include <set>

// A clock that moves on the same step every frame, for checks that judge frame-to-frame movement: on the real clock, a
// busy machine's uneven frames read as jerks the scene never made.
double steadyNow = 0.;
double steadyClock() { return steadyNow; }
unsigned long long steadyTicks() { return static_cast<unsigned long long>(steadyNow * 1000.); }
// It starts at the same moment every run (FAPS_STEADY_START moves it): started at the machine's own clock, the rounding of
// each frame's time changed with how long the machine had been up, and a held body's release came out 16 mm one day
// and 25 mm the next from the same code.
void startSteadyClock() {
    steadyNow = 1000.;
    if (const char* start = std::getenv("FAPS_STEADY_START")) steadyNow = std::atof(start);
    stage::setClockForTests(&steadyClock);
}
// The clock of every other check: it moves on once a frame, by as long as the frame took but never more than a frame should
// take. Each frame of a busy computer takes several times as long as it should, and on the machine's clock a scene of two
// seconds was over before it was looked at. Here it takes as many frames to play as on a free one.
double evenClock() {
    static std::mutex lock;
    static double now = 1000.;
    static auto last = std::chrono::steady_clock::now();
    static unsigned frame = 0;
    std::lock_guard guard(lock);
    if (frame == actions::frames) return now;
    frame = actions::frames;
    const auto at = std::chrono::steady_clock::now();
    now += (std::min)(std::chrono::duration<double>(at - last).count(), .017);
    last = at;
    return now;
}
// The same in milliseconds, for a check that waits for something the scene does after so long.
unsigned long long evenTicks() { return static_cast<unsigned long long>(evenClock() * 1000.); }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    stage::setClockForTests(&evenClock);
    gameTicks = &evenTicks;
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
    if (file.motions.empty() || !woman || !man) { std::printf("%s\n", file.error.c_str()); return 1; }

    // A pack played through from a folder (FAPS_PACK_DIR, holding pack.json and motions\): every body part of both
    // characters goes on smoothly from frame to frame. Any leap is printed with its moment and part.
    // It also runs in a process of its own (FAPS_ONLY_PACK=1): the checks before it run on the real clock, and nothing
    // they leave behind may decide how it plays.
    const auto playPack = [&](const char* dir) {
        std::ifstream in(std::filesystem::path(dir) / "pack.json", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Pack played;
        std::string error;
        check(readPackText(text, played, error), "the pack reads");
        played.repeat = false;
        played.ending = Pack::Ending::start;
        if (std::getenv("FAPS_NO_CONTACTS")) stage::setPartnerContacts(false);
        people.clear();
        people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{-.9f, 0, -.5f}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        // FAPS_REAL_CLOCK=1 plays it on the real clock, as the game does.
        const bool steady = !std::getenv("FAPS_REAL_CLOCK");
        if (steady) startSteadyClock();
        stage::open(std::make_shared<const Pack>(played), std::make_shared<const std::filesystem::path>(dir), cast);
        stage::play();
        static const struct { int who; int slot; const char* name; } parts[]{
            {1, sRHand, "his right hand"}, {1, sRForearm, "his right forearm"}, {1, sSpine2, "his chest"}, {1, sHead, "his head"},
            {2, sLFoot, "her left foot"}, {2, sLCalf, "her left knee"}, {2, sPelvis, "her hips"}, {2, sRFoot, "her right foot"},
            {2, sSpine2, "her chest"},
        };
        // A jerk: a part whose movement changes all at once between one frame and the next - a leap, or a stop dead.
        // Fast, even movement is the animation's; a jerk is not.
        std::vector<XMVECTOR> last(std::size(parts)), velocity(std::size(parts), XMVectorZero());
        int seen = 0;
        float worst = 0.f;
        int leaps = 0;
        // A frame the game draws a character without the scene's pose, once the scene is under way: for that frame they
        // stand in the game's own pose, and the picture pops.
        int unposed = 0;
        stage::tick();
        const int undoneAtStart = undone;
        // FAPS_NEXT_EVERY=seconds presses Next that often, so a pack of looping stages is played through, every stage
        // going round a few times.
        const double nextEvery = std::getenv("FAPS_NEXT_EVERY") ? std::atof(std::getenv("FAPS_NEXT_EVERY")) : 0.;
        auto nextAt = GetTickCount64() + static_cast<ULONGLONG>(nextEvery * 1000.);
        for (int i = 0; i < (nextEvery > 0. ? 20000 : 2000) && !stage::status().finished; ++i) {
            Sleep(5);
            if (steady) steadyNow += 1. / 150.;
            if (nextEvery > 0. && GetTickCount64() >= nextAt) {
                stage::trigger();
                nextAt = GetTickCount64() + static_cast<ULONGLONG>(nextEvery * 1000.);
            }
            stage::tick();
            if (!people[1].pose || !people[2].pose) {
                // (The pack's very last moment is the game's again by design: its last clip has eased out to it.)
                if (seen > 0 && !stage::status().finished && stage::status().time < played.duration() - 1e-3 && unposed++ < 20)
                    std::printf("  at %.3f s %s drawn without the scene's pose\n", stage::status().time, people[1].pose ? "she was" : "he was");
                continue;
            }
            const double t = stage::status().time;
            for (std::size_t k = 0; k < std::size(parts); ++k) {
                const auto at = joint(people[parts[k].who], parts[k].slot);
                if (seen >= 1) {
                    const auto moved = at - last[k];
                    if (seen >= 2 && t > .1) {
                        const float jerk = length(moved - velocity[k]);
                        worst = (std::max)(worst, jerk);
                        if (jerk > (std::getenv("FAPS_JERK") ? std::atof(std::getenv("FAPS_JERK")) : .025) && leaps++ < (std::getenv("FAPS_JERK_LINES") ? std::atoi(std::getenv("FAPS_JERK_LINES")) : 40))
                            std::printf("  jerk at %.3f s: %s moved %.0f mm, %.0f mm unlike the frame before\n", t, parts[k].name,
                                        length(moved) * 1000.f, jerk * 1000.f);
                    }
                    velocity[k] = moved;
                }
                last[k] = at;
            }
            ++seen;
        }
        std::printf("pack %s: largest jerk of any part between frames %.0f mm, %d over 25 mm; %d frame(s) without the scene's pose\n",
                    played.name.c_str(), worst * 1000.f, leaps, unposed);
        check(leaps == 0, "a pack plays without jerks");
        check(unposed == 0, "once under way, every frame of a pack carries the scene's pose");
        if (steady) stage::setClockForTests(&evenClock);
        // What the scene changed (the outfit, weapons) is put back as it reaches its end, not only once it is stopped.
        check(stage::status().finished && undone > undoneAtStart, "a scene that reaches its end puts back what it changed");
        stage::close();
        stage::tick();
    };
    if (std::getenv("FAPS_ONLY_PACK")) {
        if (const char* dir = std::getenv("FAPS_PACK_DIR")) playPack(dir);
        std::printf(failures ? "%d checks failed\n" : "Stage pack checks passed\n", failures);
        return failures ? 1 : 0;
    }


    // The game's own clips, in each header the game uses: Kliff's mostly name no skeleton (their folder does), some
    // have no description either, and Damiane's name theirs. Each imports and moves. The last five have no transforms in
    // their header (flags 0x02, 0x0a, 0x4a; 1.0.3 refused them all or read them wrong) and the walks move NPC twist
    // bones the player's skeleton leaves out: the plain adult walks and idle Hold Hands first asked for.
    {
        const std::pair<const char*, bool> clips[]{
            {"character/motion/1_pc/1_phm/01_npc/cd_ss00053_16_dancemusic_00_4act_phm_end_00.paa", true},
            {"character/motion/1_pc/1_phm/cd_phm_lk_sanimal_move_wallup90to150_150_150cm_walkfast_l_end_00.paa", true},
            {"character/motion/1_pc/1_phm/02_mission/cd_seq_10_demenissrecover_pom_loop_00.paa", true},
            {"character/motion/1_pc/2_phw/01_npc/cd_ss00053_16_dancemusic_00_4act_phw_end_00.paa", false},
            {"character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_move_walk_f_ing_00.paa", true},
            {"character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_move_walkfast_f_ing_00.paa", true},
            {"character/motion/1_pc/2_phw/01_npc/cd_phw_adult_00_00_nor_std_idle_00.paa", false},
            {"character/motion/1_pc/1_phm/01_npc/cd_phm_scary_00_00_nor_std_hideandseek_ing_00.paa", true},
            {"character/motion/1_pc/1_phm/cd_phm_cup_00_00_nor_move_run_ing_00.paa", true},
        };
        // And two the game's clips F.A.P.S can't play, each saying why: a held bow's, and one with no flags at all.
        const std::pair<const char*, const char*> refused[]{
            {"character/motion/1_pc/1_phm/weapon/4_bow/cd_phm_bow_01_02_aim_example_nor_std_turn360_r_00_at_bow_00.paa", "holds"},
            {"character/motion/1_pc/1_phm/cd_phm_basic_01_00_att_nor_comb_2_move_f_handl_punch_00.paa", "flags 0x00"},
        };
        const auto paa = archive::scan(argv[1], {".paa"}, [&](std::string_view path) {
            for (const auto& [clip, male] : clips) if (path == clip) return true;
            for (const auto& [clip, why] : refused) if (path == clip) return true;
            return false;
        });
        for (const auto& [clip, why] : refused) {
            const auto found = paa.find(clip);
            if (found == paa.end()) {
                std::printf("  game clip missing: %s\n", clip);
                continue;
            }
            std::string error;
            const auto motion = importGameClip("clip", archive::read(found->second), *man->rig, error);
            std::printf("  game clip %s: %s\n", std::strrchr(clip, '/') + 1, motion ? "imported" : error.c_str());
            check(!motion && error.find(why) != error.npos, "a game clip F.A.P.S can't play says why");
        }
        int imported = 0;
        for (const auto& [clip, male] : clips) {
            const auto found = paa.find(clip);
            if (found == paa.end()) {
                std::printf("  game clip missing: %s\n", clip);
                continue;
            }
            const auto bytes = archive::read(found->second);
            std::string error;
            const auto motion = importGameClip("clip", bytes, *(male ? man : woman)->rig, error);
            // Moving: some frame turns some part away from the first (a loop ends where it began).
            bool moves = false;
            if (motion)
                for (unsigned f = 1; f < motion->frames && !moves; ++f)
                    for (std::size_t i = 0; i < motion->columns && !moves; ++i) {
                        const auto& a = motion->turns[i];
                        const auto& b = motion->turns[f * motion->columns + i];
                        moves = std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) + std::abs(a[3] - b[3]) > .01f;
                    }
            std::printf("  game clip %s: %s, %u frames%s\n", std::strrchr(clip, '/') + 1, motion ? "imported" : error.c_str(),
                        motion ? motion->frames : 0u, moves ? ", moving" : "");
            if (motion && moves) ++imported;
        }
        check(imported == int(std::size(clips)), "the game's clips import, with their skeleton named or not, and transforms in the header or not");
    }

    // Two characters animated in one space: the second faces the first, close enough that the first's palm rests on
    // the second's chest at the start.
    // A folder of this run's own: another run of the suite at the same time took its files away.
    const auto folder = std::filesystem::temp_directory_path() / (L"faps-stage-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    auto lead = std::make_shared<Motion>(*file.motions[0]);
    // One moment, held, so distances can be checked whenever they are measured.
    for (unsigned f = 1; f < lead->frames; ++f) {
        std::copy_n(lead->turns.begin(), lead->columns, lead->turns.begin() + std::ptrdiff_t(f) * lead->columns);
        std::copy_n(lead->places.begin(), int(sFingers), lead->places.begin() + std::ptrdiff_t(f) * sFingers);
    }
    auto partner = std::make_shared<Motion>(*lead);
    partner->yaw = lead->yaw + XM_PI;
    MotionSample sample;
    sampleMotion(*lead, 0, sample);
    // Their hands reach forward: turn both arms so they point ahead.
    const auto armAhead = [](Motion& m) {
        for (unsigned f = 0; f < m.frames; ++f)
            for (const int slot : {sRUpperArm, sRForearm, sRHand})
                if (m.column[slot] >= 0) {
                    const auto turn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), -XM_PIDIV2);
                    XMFLOAT4 value;
                    XMStoreFloat4(&value, turn);
                    m.turns[f * m.columns + m.column[slot]] = {value.x, value.y, value.z, value.w};
                }
        for (unsigned f = 0; f < m.frames; ++f) {
            auto* place = &m.places[f * sFingers];
            const float upper = length(v(m.rest[sRForearm]) - v(m.rest[sRUpperArm])), fore = length(v(m.rest[sRHand]) - v(m.rest[sRForearm]));
            place[sRForearm] = store(v(place[sRUpperArm]) + XMVectorSet(0, 0, -upper, 0));
            place[sRHand] = store(v(place[sRForearm]) + XMVectorSet(0, 0, -fore, 0));
        }
    };
    armAhead(*lead);
    const auto shoulder = lead->places[sRUpperArm], hand = lead->places[sRHand];
    const float reach = std::abs(hand[2] - shoulder[2]) + .1f * lead->leg;
    check(reach > .2f * lead->leg, "the source's arm reaches ahead");
    // In the file's space the partner stands `gap` ahead of the lead.
    const float gap = std::abs(lead->places[sPelvis][2] - hand[2]) + .1f * lead->leg + .16f * lead->leg;
    const auto toFile = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), lead->yaw);
    const auto leadSpot = XMVector3Rotate(XMVectorSet(lead->places[sPelvis][0], 0, lead->places[sPelvis][2], 0), toFile);
    const auto ahead = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), toFile);
    // The palm's line passes the middle of the partner's chest.
    const auto side = XMVector3Rotate(XMVectorSet(1, 0, 0, 0), toFile) * (hand[0] - lead->places[sPelvis][0]);
    const auto partnerSpot = leadSpot + ahead * gap + side;
    const auto inPartner = XMVector3Rotate(partnerSpot, XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), -partner->yaw));
    const float dx = XMVectorGetX(inPartner) - partner->places[sPelvis][0], dz = XMVectorGetZ(inPartner) - partner->places[sPelvis][2];
    for (auto& place : partner->places) {
        place[0] += dx;
        place[2] += dz;
    }
    writeMotion(folder / L"motions" / L"lead.motion", *lead);
    writeMotion(folder / L"motions" / L"partner.motion", *partner);

    Pack pack;
    pack.id = "stage";
    pack.name = "Duet";
    pack.roles = {{"Lead"}, {"Partner"}};
    for (int role = 0; role < 2; ++role) {
        Clip clip;
        clip.role = role;
        clip.motion = role ? "partner.motion" : "lead.motion";
        clip.length = (std::max)(2.f, lead->duration());
        clip.loop = true;
        clip.shared = true;
        clip.blendIn = clip.blendOut = 0.f;
        pack.clips.push_back(clip);
    }
    pack.events.push_back({1, .1f, -1, "test.action", "now", "", "", true});
    {
        // The lead's palm rests on the partner's chest in the file: that is a hold.
        Pack scan = pack;
        scan.tidy();
        const auto holds = findHolds(scan, [&](const std::string& name) -> const Motion* { return name == "lead.motion" ? lead.get() : partner.get(); });
        const bool palm = std::any_of(holds.begin(), holds.end(), [](const Lock& l) {
            return l.role == 0 && l.part == "r_hand" && l.other == 1 && (l.otherPart == "chest" || l.otherPart == "l_breast" || l.otherPart == "r_breast");
        });
        for (const auto& l : holds) std::printf("found hold: %s, %.1f s\n", l.label.c_str(), l.length);
        check(palm, "the palm on the partner's chest is found as a hold");
    }
    pack.sounds.push_back({"song.wav", "Song", 0, 100, 0, 1, false, false, true});
    pack.tidy();

    struct Case { float legs, arms, trunk; Vec3 at; float yaw; };
    const Case cases[]{{1, 1, 1, {3, 0, 2}, .4f}, {1.15f, .85f, 1.1f, {-6, 0, 5}, 2.2f}, {.85f, 1.2f, .95f, {1, .3f, -4}, -1.3f}};
    float worstGap = 0, worstStand = 0, worstFacing = 0, worstSpace = 0;
    for (const auto& c : cases) {
        people.clear();
        ran.clear();
        sounding = false;
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{100 + c.at[0], 20 + c.at[1], -50 + c.at[2]}, {1, 1, 1}, yawed(c.yaw)}, woman, build(*woman->rig, c.legs, c.arms, c.trunk)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 90; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[1].pose && people[2].pose, "both characters are posed");
        if (!people[1].pose || !people[2].pose) break;
        check(people[2].held && people[2].moves == 1 && !people[1].held && people[1].moves == 0, "the partner takes their mark and the player is left alone");
        check(ran.size() == 1 && ran[0] == "test.action=now", "a timed action runs once");
        // Wherever they stood: the lead plays where they stand, and the partner faces them.
        worstStand = (std::max)(worstStand, flat(joint(people[1], sPelvis) - v(people[1].place.position)));
        const auto facing = [&](const Person& p) {
            const auto across = joint(p, sLThigh) - joint(p, sRThigh);
            return std::atan2(XMVectorGetZ(across), XMVectorGetX(across));
        };
        worstFacing = (std::max)(worstFacing, std::abs(std::remainder(facing(people[1]) - facing(people[2]) - XM_PI, XM_2PI)) * 57.3f);
        // Feet on the lead's ground, both of them.
        for (auto& [id, p] : people)
            for (const int foot : {sLFoot, sRFoot}) {
                const float height = XMVectorGetY(joint(p, foot)) - 20.f;
                if (!(height > .0f && height < .35f)) std::printf("foot height %.3f\n", height);
                check(height > .0f && height < .35f, "feet are at ankle height on the shared ground");
            }
        // The palm is on the partner's chest, at the source's distance whatever their builds.
        const auto palmOf = joint(people[1], sRHand) + XMVector3Normalize(joint(people[1], sRHand) - joint(people[1], sRForearm)) * .089f;
        const auto a = joint(people[2], sSpine1), b = joint(people[2], sNeck);
        const auto axis = b - a;
        const float u = std::clamp(XMVectorGetX(XMVector3Dot(palmOf - a, axis)) / XMVectorGetX(XMVector3LengthSq(axis)), 0.f, 1.f);
        const float distance = length(palmOf - (a + axis * u));
        worstGap = (std::max)(worstGap, std::abs(distance - .12f));
        worstSpace = (std::max)(worstSpace, flat(joint(people[1], sPelvis) - joint(people[2], sPelvis)));
        std::printf("legs %.2f arms %.2f: palm %.3f m from the partner's spine, %.2f m between hips\n", c.legs, c.arms, distance,
            flat(joint(people[1], sPelvis) - joint(people[2], sPelvis)));

        // The player is pushed while performing; the pose stays where the scene is.
        const auto before = joint(people[1], sPelvis);
        people[1].place.position[0] += .8f;
        people[1].place.rotation = yawed(2.f);
        Sleep(12);
        stage::tick();
        check(flat(joint(people[1], sPelvis) - before) < .05f, "a character who is moved stays in the scene");

        // Edits show at once and the clock carries on.
        auto changed = pack;
        changed.roles[1].yaw = 30.f;
        const double time = stage::status().time;
        stage::edit(std::make_shared<const Pack>(changed));
        Sleep(12);
        stage::tick();
        check(stage::status().playing && std::abs(stage::status().time - time) < .2, "an edit keeps the time and goes on playing");

        // Someone unloading mid-scene does not stop the other.
        people[2].alive = false;
        Sleep(12);
        stage::tick();
        check(people[1].pose != nullptr && stage::status().playing, "one character leaving does not stop the scene");
        people[2].alive = true;
        stage::tick();

        const int undoneBefore = undone;
        const auto home = Vec3{100 + c.at[0], 20 + c.at[1], -50 + c.at[2]};
        stage::close();
        stage::tick();
        check(!people[1].pose && !people[2].pose && !people[2].held && undone > undoneBefore && !sounding, "closing gives everyone back");
        check(length(v(people[2].place.position) - v(home)) > .05f, "the partner is let go where they stand, not moved back");
        check(!stage::status().open, "closing ends the scene");
    }
    // Two characters swapping roles mid-scene come as two changes, one after the other: the one the first hands over is
    // still watched, held and posed after the second, and both play their new parts. (Let go by the second, they were
    // never drawn for the scene again and it waited for them, posing no one.)
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{102, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 40; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[1].pose && people[2].pose, "both characters are posed before the swap");
        stage::Cast first, second;
        first.actor = 2;
        second.actor = 1;
        stage::setCast(0, first);
        stage::setCast(1, second);
        people[1].pose.reset();
        people[2].pose.reset();
        for (int i = 0; i < 60; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[1].watched && people[2].watched, "characters who swap roles are both still watched");
        check(people[1].pose && people[2].pose, "characters who swap roles both play their new parts");
        stage::close();
        stage::tick();
    }
    // The game can take a character moved to their mark back where it had them (moved home by a scene that just
    // ended, and out again within seconds): they are moved again, and stay.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{106, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        const Vec3 home = people[2].place.position;
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 20 && people[2].moves == 0; ++i) {
            Sleep(12);
            stage::tick();
        }
        const Vec3 mark = people[2].place.position;
        people[2].place.position = home;  // the game puts her back
        // A far move is sent again after 3 s, not at once: the game may still be carrying the first one out.
        const auto putBack = evenTicks();
        while (evenTicks() - putBack < 4000) {
            Sleep(12);
            stage::tick();
        }
        const float dx = people[2].place.position[0] - mark[0], dz = people[2].place.position[2] - mark[2];
        check(people[2].moves >= 2 && std::sqrt(dx * dx + dz * dz) < .5f, "a character the game takes off their mark is moved back onto it");
        stage::close();
        stage::tick();
    }
    // Every move writes a character's body again, so as few as will do. Two camp crashes came after an NPC whose move
    // did not take was moved again and again: one the game had set aside 10 m off (not drawing them), moved eight times
    // in 12 s, and one moved far, sixteen times. An NPC near the scene whom the game does not draw is left a moment (the
    // game may draw them where they stand), then moved once - and never again while it does not draw them (left alone
    // for good, NPCs out of the camera's view never joined the scene); a far move the game does not carry out is sent
    // twice in all; and someone standing within half a metre of their mark is not moved (the pose puts them there).
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{106, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        people[2].drawn = false;
        const Vec3 home = people[2].place.position;
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        const auto opened = evenTicks();
        const auto until = [&](unsigned long long ms) {
            while (evenTicks() - opened < ms) {
                Sleep(12);
                stage::tick();
            }
        };
        until(700);
        check(people[2].moves == 0 && !people[2].held, "an NPC near the scene whom the game does not draw is left a moment");
        const double waited = stage::status().time;
        until(2400);
        check(people[2].moves == 1 && people[2].held, "then held and moved once");
        const double began = stage::status().time;
        std::printf("an undrawn partner: the scene's clock at %.2f s while she is awaited, %.2f s once she is on her mark\n", waited, began);
        check(waited < .05 && began > .3, "and the scene waits for them, rather than having them appear partway through");
        const Vec3 mark = people[2].place.position;
        const Quat markTurn = people[2].place.rotation;
        // The game does not carry the move out while it does not draw her: she is not moved again.
        people[2].place.position = home;
        until(6400);
        std::printf("an undrawn NPC near the scene: %d move(s) in 6.4 s\n", people[2].moves);
        check(people[2].moves == 1, "and not moved again while the game does not draw them");
        stage::close();
        stage::tick();

        // The same scene again, the partner already standing on their mark: not moved.
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{mark[0] + .2f, mark[1], mark[2] - .1f}, {1, 1, 1}, markTurn}, woman, build(*woman->rig, 1, 1, 1)};
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 60; ++i) {
            Sleep(12);
            stage::tick();
        }
        std::printf("partner 0.22 m from the mark: %d moves\n", people[2].moves);
        check(people[2].moves == 0 && people[2].held, "a partner standing on their mark is held but not moved again");
        stage::close();
        stage::tick();

        // A far move the game never carries out: sent twice in all over 6 s, not every 0.7 s.
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{120, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        moveDelay = 600000;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        const auto started = evenTicks();
        while (evenTicks() - started < 6000) {
            Sleep(12);
            stage::tick();
        }
        std::printf("a far move never carried out: %d moves in 6 s\n", people[2].moves);
        check(people[2].moves == 2, "a far move the game does not carry out is sent twice in all");
        moveDelay = 0;
        lateMoves.clear();
        stage::close();
        stage::tick();

        // One the game keeps where they are for now, a few metres off (on a cart's seat: seven seconds in game): the scene
        // begins without waiting for that, and their pose is on the mark from where they are drawn.
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{105, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        moveDelay = 600000;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        const auto seated = evenTicks();
        const auto till = [&](unsigned long long ms) {
            while (evenTicks() - seated < ms) {
                Sleep(12);
                stage::tick();
            }
        };
        till(900);
        const double early = stage::status().time;
        till(2600);
        const double after = stage::status().time;
        std::printf("a partner the game keeps 5 m off: the clock at %.2f s after 0.9 s, %.2f s after 2.6 s, %d moves\n", early, after, people[2].moves);
        check(early < .05 && after > .8, "a partner seated close by keeps the scene waiting a moment, not until the game lets them up");
        check(people[2].pose && people[2].moves == 1 && people[2].place.position[0] == 105.f, "they are posed from where they are drawn, and moved no more often for it");
        check(people[2].pose && people[2].pose->placeWeight == 1.f && people[2].pose->inWorld, "on their mark from their first frame on, not sliding there as the pose blends in");
        moveDelay = 0;
        lateMoves.clear();
        stage::close();
        stage::tick();
    }
    // A scene left open while the player travels 600 m (a finished scene played again at the next camp): its partner
    // gone with the place they stood, someone there takes the part, and is brought to their mark THERE - not sent back
    // to where the scene was played before, outside what the game has loaded (NPCs moved that far came apart).
    // And no one is moved farther than 80 m to a mark: one cast that far off stays where they stand.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{102, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 40; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[2].moves >= 1, "the partner is moved to their mark");
        // Travelled: the player 600 m on, the partner gone, a woman there cast in her part.
        people[1].place.position[0] += 600.f;
        people[2].alive = false;
        people[3] = {{{702, 20, -48}, {1, 1, 1}, yawed(.2f)}, woman, build(*woman->rig, 1, 1, 1)};
        stage::Cast there;
        there.actor = 3;
        stage::setCast(1, there);
        float farthest = 0.f;
        for (int i = 0; i < 60; ++i) {
            const Vec3 before = people[3].place.position;
            Sleep(12);
            stage::tick();
            const float mx = people[3].place.position[0] - before[0], mz = people[3].place.position[2] - before[2];
            farthest = (std::max)(farthest, std::sqrt(mx * mx + mz * mz));
        }
        const float px = people[3].place.position[0] - people[1].place.position[0], pz = people[3].place.position[2] - people[1].place.position[2];
        std::printf("travelled 600 m with the scene open: the new partner was moved %.1f m at most and stands %.1f m from the player\n",
                    farthest, std::sqrt(px * px + pz * pz));
        check(people[3].moves >= 1 && std::sqrt(px * px + pz * pz) < 5.f, "after travel, the scene is laid out where the player is and its partner brought there");
        check(farthest < 80.f, "and no one is sent back to where it was played before");
        stage::close();
        stage::tick();

        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{300, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 40; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[2].moves == 0 && people[2].place.position[0] == 300.f, "someone 200 m from their mark is not moved there");
        stage::close();
        stage::tick();
    }
    // A far move the game carries out late: the scene's clock holds its first moment until the partner is drawn on
    // their mark, so both start together, and then runs.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{130, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        moveDelay = 1200;
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        const auto started = evenTicks();
        while (evenTicks() - started < 700) {
            Sleep(12);
            stage::tick();
        }
        const double held = stage::status().time;
        while (evenTicks() - started < 2600) {
            Sleep(12);
            stage::tick();
        }
        const double ran = stage::status().time;
        moveDelay = 0;
        std::printf("a late move: the clock at %.2f s while she was on her way, %.2f s once she was there\n", held, ran);
        check(held < .05 && ran > .5, "the scene waits for a partner the game moves late, then plays");
        stage::close();
        stage::tick();
    }
    // Started again a moment after the last scene, a partner can stand under a metre from their new mark. The game puts
    // a short move back unless every record of their place moves with it: the move is made firm, and they get there.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{130, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 20 && people[2].moves == 0; ++i) {
            Sleep(12);
            stage::tick();
        }
        const Vec3 mark = people[2].place.position;
        stage::close();
        stage::tick();
        people[2].place.position = {mark[0] + .65f, mark[1], mark[2] + .65f};
        people[2].moves = people[2].firmMoves = 0;
        shortMovesPutBack = true;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        const auto started = evenTicks();
        while (evenTicks() - started < 1500) {
            Sleep(12);
            stage::tick();
        }
        shortMovesPutBack = false;
        const float dx = people[2].place.position[0] - mark[0], dz = people[2].place.position[2] - mark[2];
        std::printf("a short move: %d moves, %d firm, %.2f m from the mark, the clock at %.2f s\n", people[2].moves, people[2].firmMoves,
                    std::sqrt(dx * dx + dz * dz), stage::status().time);
        check(people[2].firmMoves >= 1 && std::sqrt(dx * dx + dz * dz) < .1f && stage::status().time > .5,
              "a partner under a metre from their mark is moved there firmly, and the scene plays");
        stage::close();
        stage::tick();
    }
    // Never a child: a body too small to be an adult's is left out of the scene, however it was chosen - not posed, not
    // held - while the adult in it plays on.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{102, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, .6f, .6f, .7f)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 40; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[1].pose != nullptr, "the adult plays with a child-sized body cast beside them");
        check(!people[2].pose, "a child-sized body is never posed");
        check(!people[2].held, "a child-sized body is never held");
        stage::close();
        stage::tick();
    }
    // Whoever may not be cast, by every way into a scene there is: neither held, moved, stepped, undressed nor posed, not
    // for one frame and not before it is known who they are; and a grown person as before.
    {
        startSteadyClock();
        // Legs of this share of hers are 0.89 m, 0.61 m (a dwarf as the game makes them) and 0.58 m (a child).
        constexpr float grown = 1.f, dwarf = .689f, tiny = .65f;
        const auto somebody = [&](const char* id, float legs) {
            Person p{{{3, 0, 2}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, legs, legs < .9f ? .8f : 1.f, legs < .9f ? .8f : 1.f)};
            p.id = id;
            return p;
        };
        // Somebody drawn with the game's child body, at a size: its own bone lengths.
        const auto childBodied = [&](const char* id, float size) {
            auto p = somebody(id, grown);
            const auto& bones = woman->rig->bones;
            for (std::size_t i = 0; i < bones.size(); ++i) {
                const int slot = slotOf(bones[i].name);
                const float length = slot == sLCalf || slot == sRCalf ? .398f : slot == sLFoot || slot == sRFoot ? .4285f
                    : slot == sLForearm || slot == sRForearm ? .328f : slot == sLHand || slot == sRHand ? .2655f : slot == sHead ? .134f : 0.f;
                const auto rest = XMVectorSet(bones[i].rest[0], bones[i].rest[1], bones[i].rest[2], 0);
                if (length <= 0.f) continue;
                auto m = matrix(p.build[i]);
                m.r[3] = XMVectorSetW(XMVector3Normalize(rest) * length * size, 1);
                p.build[i] = matrix(m);
            }
            return p;
        };
        Pack two;
        two.id = "who";
        two.name = "Who";
        two.roles = {{"Lead"}, {"Partner", 1.f}};
        for (int role = 0; role < 2; ++role) {
            Clip clip;
            clip.role = role;
            clip.motion = role ? "partner.motion" : "lead.motion";
            clip.length = 60.f;
            clip.loop = true;
            clip.blendIn = clip.blendOut = 0.f;
            two.clips.push_back(clip);
        }
        for (const float at : {0.f, .5f}) {
            Event event;
            event.role = 1;
            event.time = at;
            event.action = "outfit.hide";
            event.value = at > 0.f ? "2" : "1";
            two.events.push_back(event);
        }
        two.tidy();
        const auto played = std::make_shared<const Pack>(two);
        const auto where = std::make_shared<const std::filesystem::path>(folder);
        const auto start = [&](Person partner) {
            people.clear();
            people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
            people[2] = std::move(partner);
            ranOn.clear();
            gearOff.clear();
        };
        // What has been done to somebody, over every frame since they were last asked about.
        std::map<std::uintptr_t, bool> touched;
        const auto look = [&] {
            for (auto& [actor, p] : people)
                touched[actor] = touched[actor] || p.held || p.pose || p.moves || !ranOn[actor].empty() ||
                                 std::find(gearOff.begin(), gearOff.end(), actor) != gearOff.end();
        };
        const auto frames = [&](int count) {
            for (int i = 0; i < count; ++i) {
                steadyNow += 1. / 60.;
                stage::tick();
                look();
            }
        };
        const auto stop = [&] {
            stage::close();
            frames(2);
            touched.clear();
        };
        // As the windows cast (with the id of whom they show), and as another mod does (an address alone).
        const auto castOf = [&](bool named) {
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            if (named) cast[1].id = people[2].id;
            return cast;
        };
        const auto open = [&](bool named, stage::PlayFlags flags = {}) {
            touched.clear();
            stage::open(played, where, castOf(named), flags);
            stage::play();
        };
        struct Who {
            const char* id;
            float legs;
            bool may;
            float childBody = 0.f;  // drawn with a child's body, so large
        };
        const Who whos[]{
            {"NHW_Adult_Citizen_01", grown, true},
            {"NGM_Goblin_Market_4303", .9f, true},        // 0.80 m
            {"NDM_Citizen_5421", dwarf, true},
            {"NDW_Citizen_5521", .594f, true},            // 0.53 m
            {"NDM_Of_A_Later_Update_1", dwarf, false},    // one nobody has looked at yet
            {"Kliff", grown, true},                       // the characters people play, when somebody else is played
            {"Damian", .94f, true},
            {"Oongka", grown, true},
            {"NHW_Citizen_3818", .92f, true},             // a grown woman with a high voice
            {"NHM_Unique_Grimtok_4950", dwarf, true},     // dwarves by other ids
            {"NHM_Unique_Robot_Worker_1", dwarf, true},
            {"NHM_Unique_Grimtok_4951", dwarf, false},    // but nobody else that small
            {"NHW_Tenant", tiny, false},
            {"NGM_Goblin_Market_4303", tiny, true},      // made small by a slider, and as grown as before
            {"Kliff", .5f, true},
            {"Damian", tiny, true},
            {"NHW_Unique_Modesty_Witch_Store", tiny, true},
            {"NHW_WhiteCrow_Witch_6622", .4f, true},
            {"NHW_Unique_Maegu_3452", tiny, true},       // one a pack for Hex Appeal brings
            {"NGM_Goblin_Market_99999", tiny, false},    // nobody the game's files have: only their legs can say
            {"NHW_Unique_Maegu_3452", grown, false, 1.f},           // a child's body on somebody grown, by another mod
            {"NHW_Unique_Modesty_Witch_Store", grown, false, .7f},
            {"NHW_Of_A_Later_Update_1", grown, false, 1.f},         // or on somebody not known, tall enough by their legs
            {"NDM_Citizen_5421", grown, false, .7f},
            {"NLM_Unique_Ponto_200200012", tiny, false}, // children of the game's, tagged so in its table alone
            {"NLM_Unique_mushroom_200200023", tiny, false},
            {"NLW_Unique_Bilwise_200200003", tiny, false},
            {"Character_Narration", tiny, false},
            {"NLM_Unique_Ponto_200200012", grown, false}, // and whatever a body mod makes of their legs
            {"NHM_Noble_3004", grown, false},
            {"NHM_Criminal_PickPocket_8", grown, false},  // a child's face on a grown body
            {"NHW_CrowBrotherhood_DualDagger_53179", grown, false},
            {"NHM_Child_MiddleCitizen_6011", grown, false},
            {"NHW_Citizen_RunawayGirl", grown, false},
            {"NDM_Child_1", dwarf, false},
            {"NGM_Child_01", tiny, false},
        };
        for (const auto& who : whos)
            for (const bool named : {false, true}) {
                const auto what = [&](const char* how) { return std::string(who.id) + (named ? " cast in the windows " : " cast by another mod ") + how; };
                start(who.childBody > 0.f ? childBodied(who.id, who.childBody) : somebody(who.id, who.legs));
                open(named);
                frames(60);
                if (who.may) {
                    check(people[2].pose && people[2].held && people[2].moves, what("plays").c_str());
                    check(ranOn[2] == std::vector<std::string>{"outfit.hide=1", "outfit.hide=2"}, what("has done what the pack does").c_str());
                } else {
                    stage::hideGear(true);
                    const bool alone = stage::hideGear(2, true);
                    frames(5);
                    check(!touched[2] && !alone && !stage::gearHidden(2), what("is left alone").c_str());
                    check(people[1].pose != nullptr && stage::status().cast == 1 && !stage::status().message.empty(), what("is left out, and it is said; the scene plays").c_str());
                    check(stage::castable(2) == 0, what("may never be cast").c_str());
                }
                stop();
            }
        // The first in the scene left out: it is laid out round the next.
        start(somebody("NHM_Child_1", grown));
        {
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 2;
            cast[1].actor = 1;
            touched.clear();
            stage::open(played, where, cast);
            stage::play();
            frames(60);
            check(people[1].pose && !touched[2] && stage::status().time > .5, "with a child given the first part the scene plays without them");
            stop();
        }
        // Not drawn yet, nobody can say whether they are grown: the scene waits a while, and nothing is done with them; seen
        // to be small, never.
        enum { little, soon, late };
        for (const int which : {little, soon, late}) {
            const char* const names[]{"NHW_Tenant_1", "NHW_Tenant_2", "NHW_Tenant_5"};
            auto hidden = somebody(names[which], which == little ? tiny : grown);
            hidden.drawn = false;
            start(hidden);
            open(false);
            frames(300);
            check(!touched[2] && stage::status().time == 0. && stage::castable(2) == -1, "someone not drawn yet is waited for, and left alone until it is known that they are grown");
            check(!stage::stepCharacter(2, {3.02f, 0.f, 2.f}, 0.f), "nor stepped");
            if (which == soon) {
                people[2].drawn = true;
                frames(100);
                check(people[2].pose && people[2].held && ranOn[2].size() == 2, "drawn, and grown, they play from the start");
                stop();
                continue;
            }
            frames(540);
            check(!touched[2] && stage::status().time > .6, "after a while the scene goes on without them");
            people[2].drawn = true;
            frames(60);
            if (which == little) check(!touched[2], "drawn at last and too small, they are left alone");
            else check(people[2].pose && people[2].held && ranOn[2] == std::vector<std::string>{"outfit.hide=2"}, "drawn at last and grown, they join it, and are as the pack has them by then");
            stop();
        }
        // On their way somewhere as the scene begins, and their AI takes no notice of the first hold: held again they stand,
        // and are brought back to their mark. One it never holds is let go on, after a few tries. (The pretend game walks them
        // by the same clock as the frames here. One move may be the watch over their mark as the scene begins: keepMarks.)
        gameTicks = &steadyTicks;
        for (const int deaf : {0, 1, 99}) {
            auto passer = somebody("NHW_Adult_Citizen_01", grown);
            passer.strolls = .95f;
            passer.deafTo = deaf;
            start(passer);
            open(false);
            frames(1);
            const auto mark = people[2].place.position;
            const auto off = [&] { return std::hypot(people[2].place.position[0] - mark[0], people[2].place.position[2] - mark[2]); };
            const int moved = people[2].moves;
            float farthest = 0.f;
            for (int i = 0; i < 1200; ++i) {
                frames(1);
                farthest = (std::max)(farthest, off());
            }
            std::printf("walking on through %d holds: held %d times, moved %d times more, up to %.2f m from their mark, %.2f m at the end\n", deaf, people[2].holds,
                        people[2].moves - moved, farthest, off());
            if (deaf == 0) check(people[2].holds == 1 && people[2].moves == moved && farthest < .1f, "someone who stands when held is held once and moved no more");
            else if (deaf == 1) check(people[2].holds == 2 && farthest < 4.f && off() < .1f && people[2].moves - moved <= 2, "someone who walks on though held is held again and brought back");
            else check(people[2].holds == 6 && people[2].moves - moved <= 1, "someone it cannot hold is let be after five more tries");
            check(people[2].pose != nullptr && stage::status().time > 15., "and the scene plays on meanwhile");
            stop();
        }
        // Walked far off, the game carries the move back out in its own time: it is not written into meanwhile.
        {
            auto passer = somebody("NHW_Adult_Citizen_01", grown);
            passer.strolls = 1.9f;
            passer.deafTo = 3;
            start(passer);
            open(false);
            frames(1);
            const auto mark = people[2].place.position;
            const auto off = [&] { return std::hypot(people[2].place.position[0] - mark[0], people[2].place.position[2] - mark[2]); };
            const auto there = [&] {
                const int moved = people[2].moves;
                for (int i = 0; i < 1800 && people[2].moves == moved; ++i) frames(1);
                return people[2].moves - moved;
            };
            frames(120);
            moveDelay = 2000;
            const int once = there();
            const float away = off();
            frames(150);
            const int during = people[2].moves;
            frames(600);
            std::printf("brought back from %.1f m off, a move the game takes 2 s over: moved %d times by the end\n", away, once + people[2].moves - during);
            check(once == 1 && away > 3.f && off() < .1f && people[2].moves == during, "brought back from far off they are moved once, however long the game takes over it");
            stop();
            moveDelay = 0;
            lateMoves.clear();
        }
        // One of the game's own people it never draws, however they are moved: the scene begins without them after five
        // seconds. Drawn, but not on their mark, they are waited for as long as ever.
        for (const bool drawn : {false, true}) {
            auto posted = somebody("NHM_Unique_GreyMane_Cook", grown);
            posted.drawn = drawn;
            posted.place.position = {40.f, 0.f, 0.f};
            start(posted);
            moveDelay = 1000000;
            open(false);
            frames(270);
            check(stage::status().time == 0., "somebody on their way to their mark is waited for");
            frames(60);
            check(drawn ? stage::status().time == 0. : stage::status().time > 0., drawn ? "for longer while the game draws them" : "but not for long when the game does not draw them at all");
            frames(450);
            check(stage::status().time > 0., "nor for ever");
            stop();
            moveDelay = 0;
            lateMoves.clear();
        }
        gameTicks = &evenTicks;
        // One of the game's own people, whom the game has never drawn: known for who they are, nothing has to be seen of them.
        // A mount is not, though it has every joint a person has; and somebody unknown is measured in passing, before anyone asks.
        for (const bool drawn : {false, true}) {
            auto cook = somebody("NHM_Unique_GreyMane_Cook", grown);
            cook.drawn = drawn;
            start(cook);
            check(stage::castable(2) == 1, drawn ? "somebody the game's files know may be cast" : "at once, though nothing of them has been drawn");
            start(somebody("Riding_Bear_1", grown));
            check(stage::castable(2) == 0, "a riding bear never");
        }
        {
            auto stranger = somebody("NHW_Tenant_9", grown);
            stranger.drawn = false;
            start(stranger);
            stage::getToKnow(2);
            frames(5);
            people[2].drawn = true;
            stage::getToKnow(2);
            people[2].drawn = false;
            check(stage::castable(2) == 1, "somebody unknown, seen in passing, is known when they are asked for");
        }
        // Undrawn, but measured before: they are fetched, as ever.
        start(somebody("NHW_Adult_Citizen_05", grown));
        stage::castable(2);
        check(stage::castable(2) == 1, "a grown person may be cast");
        for (int i = 0; i < 60 * 150; ++i) {  // longer than an answer nobody asks for was kept
            steadyNow += 1. / 60.;
            stage::tick();
        }
        people[2].drawn = false;
        open(true);
        frames(150);
        check(people[2].held && people[2].moves == 1, "someone known to be grown is fetched from where the game does not draw them");
        stop();
        // Put in by set_cast in the middle of a scene.
        for (const char* id : {"NHM_Child_MiddleCitizen_6011", "NHW_Tenant"}) {
            start(somebody("NHW_Adult_Citizen_01", grown));
            people[3] = somebody(id, std::strstr(id, "Child") ? grown : tiny);
            open(true);
            frames(10);
            stage::Cast child;
            child.actor = 3;
            stage::setCast(1, child);
            frames(60);
            check(!touched[3] && !people[2].held && people[1].pose, "a child put into a scene by another mod is left out of it");
            stop();
        }
        // Another has the address of somebody cast: the game gives a character's memory to the next one it brings in. Named
        // by the windows and gone before the scene opens; or gone while it plays, with a pack edited since.
        for (const float legs : {tiny, grown}) {
            start(somebody("NHW_Adult_Citizen_01", grown));
            const auto chosen = castOf(true);
            people[2] = somebody("NHW_Adult_Citizen_02", legs);
            touched.clear();
            stage::open(played, where, chosen);
            stage::play();
            frames(60);
            check(!touched[2] && stage::status().cast == 1, "someone else at the address of somebody chosen is not taken for them");
            stop();
            for (const bool edited : {false, true}) {
                start(somebody("NHW_Adult_Citizen_01", grown));
                open(true);
                frames(20);
                check(people[2].pose && people[2].held, "a grown woman plays");
                auto child = somebody("NHM_Child_MiddleCitizen_6011", legs);
                child.watched = true;
                people[2] = child;
                ranOn.clear();
                touched.clear();
                frames(1);
                check(!touched[2] && stage::status().message.find("left") != std::string::npos, "a child has her address: she has left, and nothing is done with them");
                if (edited) stage::edit(played);
                stage::hideGear(true);
                frames(60);
                check(!touched[2] && stage::status().cast == 1 && people[1].pose, "nor in any frame after it");
                stop();
                check(!people[2].pose && !people[2].held && !people[2].moves, "nor as the scene ends");
            }
        }
        // An action from outside a scene (the SDK's run_action, the Outfit panel).
        start(somebody("NHM_Child_1", grown));
        for (const char* action : {"outfit.hide", "outfit.underwear", "outfit.gear", "outfit.all", "outfit.wear", "part.hide"})
            check(!stage::runNow(action, 2, "Cloak"), "a child is undressed by no action");
        check(stage::runNow("outfit.all", 2, "0") && stage::runNow("part.show", 2, "Cloak"), "but dressed again by any");
        frames(2);
        check(ranOn[2] == std::vector<std::string>{"now outfit.all=0", "now part.show=Cloak"}, "and that is all that is done");
        for (const float legs : {tiny, grown}) {
            auto unseen = somebody(legs < 1.f ? "NHW_Tenant_3" : "NHW_Tenant_4", legs);
            unseen.drawn = false;
            start(unseen);
            check(stage::runNow("outfit.hide", 2, "1") && stage::runNow("outfit.hide", 2, "0"), "someone not known yet");
            frames(30);
            check(ranOn[2].empty(), "is undressed no sooner than they are");
            people[2].drawn = true;
            frames(3);
            check(ranOn[2] == (legs < 1.f ? std::vector<std::string>{"now outfit.hide=0"} : std::vector<std::string>{"now outfit.hide=1", "now outfit.hide=0"}),
                  "and in the order it was asked for, or not at all");
        }
        start(somebody("Horse_01", grown));
        check(stage::runNow("part.hide", 2, "Saddle"), "a horse's saddle is no clothing");
        check(stage::runNow("outfit.hide", 1, "1"), "the player's own is theirs");
        frames(2);
        // Known as grown, and drawn with a child's body: nothing is taken off them out of a scene either, nor do they hold.
        start(childBodied("NHW_Unique_Maegu_3452", .8f));
        stage::runNow("outfit.hide", 2, "1");
        frames(40);
        check(ranOn[2].empty() && !stage::runNow("outfit.hide", 2, "1") && stage::castable(2) == 0, "somebody drawn with a child's body is undressed by no action, whoever they are");
        {
            auto far_ = somebody("NHW_Unique_Modesty_Witch_Store", grown);
            far_.drawn = false;
            start(far_);
            check(stage::runNow("outfit.hide", 2, "1"), "a grown woman out of the camera's view");
            frames(5);
            check(ranOn[2].empty(), "is given a moment to be drawn");
            frames(60);
            check(ranOn[2] == std::vector<std::string>{"now outfit.hide=1"}, "and is not kept waiting for it");
        }
        // People no list has, by the game's own files (core/census.h).
        {
            static Census census;
            census.people.clear();
            const auto person = [&](const char* id, bool isGrown, bool isLikely, bool isChild = false, bool byFace = false) {
                Census::Person one;
                one.grown = isGrown, one.likely = isLikely, one.child = isChild, one.face = byFace;
                one.build = isGrown ? 'w' : '.';
                census.people[lowered(id)] = one;
            };
            person("NDW_Of_A_Dlc_1", true, false);
            person("NDW_Of_A_Dlc_2", false, true);
            person("NHM_Of_A_Dlc_3", false, true); person("NHM_Of_A_Dlc_4", false, true);
            person("NHM_Hero_Of_A_Dlc", false, false, true);
            person("NHM_Hero_With_A_Face", false, false, true, true);
            person("NHM_Hero_Grown", true, false);
            liveCensus = &census;
            start(somebody("NDW_Of_A_Dlc_1", dwarf));
            open(true);
            frames(60);
            check(people[2].pose && ranOn[2].size() == 2, "a new dwarf the game's files call grown plays at once");
            stop();
            // Only half is said of them, and they are small: looked at for some seconds first.
            start(somebody("NDW_Of_A_Dlc_2", dwarf));
            const auto until = [&](int most) {
                int waited = 0;
                while (stage::castable(2) < 0 && waited < most) frames(1), ++waited;
                return waited / 60.f;
            };
            check(stage::castable(2) == -1, "one of whom half is said is not known at one look");
            const float took = until(60 * 30);
            std::printf("small, and half known: looked at for %.1f s\n", took);
            check(stage::castable(2) == 1 && took > 7.f && took < 12.f, "but after a few");
            start(somebody("NDW_Of_A_Dlc_2", grown));
            check(stage::castable(2) == 1, "and at once when they are tall");
            // In one of those moments a child's body shows.
            start(somebody("NHM_Of_A_Dlc_3", dwarf));
            stage::castable(2);
            frames(150);
            check(stage::castable(2) == -1, "(still being looked at)");
            const auto was = people[2].build;
            people[2].build = childBodied("NHM_Of_A_Dlc_3", .7f).build;
            until(60 * 30);
            check(stage::castable(2) == 0, "one look is enough for a no");
            people[2].build = was;
            frames(60 * 40);
            check(stage::castable(2) == 0, "and it stands, whatever they look like later");
            // Seen for a moment only, in an animation that hides a child's body (the shins 15 % longer): out of view what is
            // known of them stays that one moment, however often it is looked at.
            {
                start(childBodied("NHM_Of_A_Dlc_4", .7f));
                const auto plain = people[2].build;
                for (std::size_t i = 0; i < people[2].build.size(); ++i)
                    if (const int slot = slotOf(woman->rig->bones[i].name); slot == sLFoot || slot == sRFoot)
                        for (int k = 12; k < 15; ++k) people[2].build[i][k] *= 1.15f;
                stage::castable(2);
                frames(3);
                check(stage::castable(2) == -1, "(not told by one moment)");
                people[2].drawn = false;
                people[2].build = plain;
                until(60 * 40);
                check(stage::castable(2) == -1, "out of view nobody becomes known");
                open(false);
                frames(60 * 14);
                check(!touched[2], "nor is anything done with them");
                stop();
                people[2].drawn = true;
                until(60 * 40);
                check(stage::castable(2) == 0, "in view again they are seen for the child they are");
            }
            // Whom the player plays, when that is none of the three.
            for (const char* id : {"NHM_Hero_Of_A_Dlc", "NHM_Hero_With_A_Face", "NHM_Hero_Grown", "Kliff"}) {
                const bool child = std::strstr(id, "Of_A_Dlc") != nullptr;
                start(somebody("NHW_Adult_Citizen_01", grown));
                people[1].id = id;
                open(false);
                frames(40);
                check((people[1].pose != nullptr) != child, child ? "a child the player plays is in no scene" : "anyone else they play is");
                check(stage::runNow("outfit.hide", 1, "1") != child, child ? "nor undressed" : "with their clothes theirs");
                stop();
            }
            // The same hero, small by sliders; and with a child's body.
            start(somebody("NHW_Adult_Citizen_01", grown));
            people[1] = somebody("NHM_Hero_Grown", tiny);
            open(false);
            frames(40);
            check(people[1].pose != nullptr, "a new hero is as grown when they are small");
            stop();
            start(somebody("NHW_Adult_Citizen_01", grown));
            people[1] = childBodied("NHM_Hero_Grown", .8f);
            open(false);
            frames(40);
            check(people[1].pose == nullptr, "but not with a child's body");
            check(!stage::runNow("outfit.hide", 1, "1") && ranOn[1].empty(), "and nothing is taken off them out of it");
            stop();
            // Found out in the middle of a scene, and by a hand held from outside it.
            start(somebody("NHW_Adult_Citizen_01", grown));
            people[1] = childBodied("NHM_Hero_Later", .8f);
            people[1].drawn = false;
            {
                std::vector<stage::Cast> cast(2);
                cast[0].actor = 2;
                cast[1].actor = 1;
                stage::open(played, where, cast);
                stage::play();
                frames(60);
                people[1].drawn = true;
                frames(60);
                check(ranOn[1].empty() && !people[1].pose, "nor by a scene before their body was seen");
                stop();
                start(somebody("NHW_Adult_Citizen_01", grown));
                people[1] = childBodied("NHM_Hero_Later_Still", .8f);
                people[1].place = {{3.3f, 0, 2}, {1, 1, 1}, yawed(0.f)};
                cast[0] = {};
                cast[1].actor = 2;
                stage::PlayFlags walking;
                walking.playerFree = walking.walkAlong = true;
                stage::open(played, where, cast, walking);
                stage::play();
                frames(10);
                stage::holdFromOutside(1, "l_hand", 1, "r_hand", 0.f, 60.f, 1.f, true);
                frames(20);
                check(!people[1].pose, "nor is their arm posed to hold a hand");
                stop();
            }
            liveCensus = nullptr;
        }
        // Several parts hidden of somebody who is not drawn for the first seconds: all of them, in order, once they are. And
        // whoever is found to have a child's body has nothing done to them that was about to be.
        {
            auto parts = two;
            parts.events.clear();
            const char* const names[]{"Cloak", "Helm", "Hand", "Foot", "Upperbody"};
            for (const auto* name : names) {
                Event event;
                event.role = 1;
                event.action = "part.hide";
                event.value = name;
                parts.events.push_back(event);
            }
            parts.tidy();
            auto cook = somebody("NHM_Unique_GreyMane_Cook", grown);
            cook.drawn = false;
            start(cook);
            stage::open(std::make_shared<const Pack>(parts), where, castOf(false));
            stage::play();
            frames(150);
            check(ranOn[2].empty(), "(not before)");
            people[2].drawn = true;
            frames(10);
            std::vector<std::string> all;
            for (const auto* name : names) all.push_back(std::string("part.hide=") + name);
            check(ranOn[2] == all, "every part a pack hides comes off somebody drawn late");
            stop();
            auto later = two;
            later.sections.resize(2);
            later.sections[0].start = 0.f, later.sections[0].end = 5.f;
            later.sections[1].start = 5.f, later.sections[1].end = 60.f;
            later.clips[1].start = 10.f, later.clips[1].length = 50.f;
            later.events.resize(1);
            later.events[0].time = 5.f;
            later.tidy();
            start(somebody("NHW_Of_A_Later_Update_7", grown));
            stage::open(std::make_shared<const Pack>(later), where, castOf(false));
            stage::play();
            frames(60);
            people[2].build = childBodied("NHW_Of_A_Later_Update_7", 1.f).build;
            stage::goTo(1);
            stage::setCast(1, castOf(false)[1]);
            frames(3);
            check(ranOn[2].empty(), "nothing is done any more to somebody just found to have a child's body");
            stop();
        }
        // A walk along: stepped only once they are known to be grown; and a hand held from outside, by one whose address a
        // child has a moment later.
        stage::PlayFlags along;
        along.playerFree = along.walkAlong = true;
        start(somebody("NHW_Adult_Citizen_01", grown));
        people[3] = somebody("NHW_Adult_Citizen_07", grown);
        open(true, along);
        frames(5);
        check(stage::stepCharacter(2, {3.02f, 0.f, 2.f}, 0.f), "a grown walker is stepped");
        stage::castable(3);
        const auto hold = stage::holdFromOutside(1, "l_hand", 3, "r_hand", 0.f, 60.f, 1.f, true);
        frames(20);
        check(hold && people[3].pose, "a grown character outside the scene reaches for a hand in it");
        {
            auto child = somebody("NHM_Child_MiddleCitizen_6011", tiny);
            child.watched = true;
            people[3] = child;
            touched.clear();
            frames(30);
            check(!touched[3], "a child at their address does not");
        }
        stop();
        stage::setClockForTests(&evenClock);
    }
    std::printf("Worst: stands %.0f mm off the mark, faces %.1f deg off, palm %.0f mm from the chest's surface\n", worstStand * 1000, worstFacing, worstGap * 1000);
    check(worstStand < .12f, "the lead plays where they stand");
    check(worstFacing < 3.f, "partners face each other");
    check(worstGap < .06f, "hands meet the partner's body");
    // Locks: wrists held, a hand on a breast, whatever the builds; the reacher comes over when an arm is too short.
    {
        struct LockCase { const char* part; const char* other; Lock::Mover mover; float apart, legs, arms; float yaw = 180.f; };
        const LockCase lockCases[]{
            {"r_hand", "l_wrist", Lock::Mover::second, .9f, 1.f, 1.f},
            {"r_wrist", "l_wrist", Lock::Mover::both, 1.1f, 1.f, 1.f},
            {"r_wrist", "l_wrist", Lock::Mover::first, 1.6f, 1.15f, .85f},
            {"l_hand", "r_hand", Lock::Mover::both, 1.f, .9f, 1.2f},
            {"r_hand", "l_breast", Lock::Mover::first, .9f, 1.f, 1.f},
            {"r_hand", "head", Lock::Mover::first, .8f, 1.1f, .9f},
            {"l_foot", "r_calf", Lock::Mover::first, .9f, 1.f, 1.f},
            // Her back to him, her ankle held at his waist: her hip cannot take it there, so his hand comes down to it.
            {"r_hand", "l_ankle", Lock::Mover::second, .45f, 1.f, 1.f, 0.f},
        };
        for (const auto& lc : lockCases) {
            Pack held;
            held.id = "locks";
            held.name = "Locks";
            held.roles = {{"Lead"}, {"Partner", 0.f, -lc.apart, lc.yaw}};
            for (int role = 0; role < 2; ++role) {
                Clip clip;
                clip.role = role;
                clip.motion = role ? "partner.motion" : "lead.motion";
                clip.length = 30.f;
                clip.loop = true;
                clip.blendIn = clip.blendOut = 0.f;
                held.clips.push_back(clip);
            }
            Lock lock;
            lock.part = lc.part;
            lock.otherPart = lc.other;
            lock.mover = lc.mover;
            lock.length = 30.f;
            lock.blendIn = lock.blendOut = 0.f;
            lock.spacing = 1.5f;
            held.locks = {lock};
            held.tidy();
            people.clear();
            people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
            people[2] = {{{0, 0, -lc.apart}, {1, 1, 1}, yawed(XMConvertToRadians(lc.yaw))}, woman, build(*woman->rig, lc.legs, lc.arms, 1)};
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            stage::open(std::make_shared<const Pack>(held), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            // The held part and the hand never leap between frames, from the first moment of the hold.
            float leap = 0.f;
            XMVECTOR lastFoot = XMVectorZero(), lastHand = XMVectorZero();
            bool haveLast = false;
            for (int i = 0; i < 160; ++i) {
                Sleep(6);
                stage::tick();
                if (!people[1].pose || !people[2].pose) continue;
                const auto foot = joint(people[2], sLFoot), hand = joint(people[1], sRHand);
                if (haveLast) {
                    const float stepNow = (std::max)(length(foot - lastFoot), length(hand - lastHand));
                    if (std::getenv("FAPS_LEAP_TRACE") && stepNow > .02f) std::printf("    tick %d: foot %.0f mm, hand %.0f mm\n", i, length(foot - lastFoot) * 1000.f, length(hand - lastHand) * 1000.f);
                    // A hold that starts at once (no blend) takes its first few frames to bring the bodies together.
                    if (i > 6) leap = (std::max)(leap, stepNow);
                }
                lastFoot = foot;
                lastHand = hand;
                haveLast = true;
            }
            std::printf("  largest step of a held foot or holding hand between frames %.1f mm\n", leap * 1000.f);
            check(leap < .05f, "held parts never leap between frames");
            check(people[1].pose && people[2].pose, "locked characters are posed");
            if (!people[1].pose || !people[2].pose) break;
            const auto jointOf = [&](Person& who, const char* id) {
                const int spot = spotIndex(id);
                const int slot = spot == spLWrist || spot == spLHand ? sLHand : spot == spRWrist || spot == spRHand ? sRHand
                    : spot == spLFoot || spot == spLAnkle ? sLFoot : spot == spRFoot ? sRFoot : spot == spRCalf ? sRCalf : spot == spHead ? sHead : sSpine2;
                return joint(who, slot);
            };
            const float apartNow = length(jointOf(people[1], lc.part) - jointOf(people[2], lc.other));
            std::printf("lock %s to %s (%s): joints %.3f m apart\n", lc.part, lc.other,
                lc.mover == Lock::Mover::both ? "both reach" : lc.mover == Lock::Mover::second ? "the first leads" : "first reaches", apartNow);
            const auto gaps = stage::status().lockGaps;
            const float surfaces = gaps.empty() ? 1.f : gaps[0];
            std::printf("  surfaces %.1f mm apart\n", surfaces * 1000.f);
            check(std::abs(surfaces) < .01f, "locked parts meet, surface to surface");
            if (std::string(lc.other) == "l_ankle") {
                // Her hip stays within what a hip does, however the hold takes her - lifted off her feet by it, she hangs
                // forward from it: the thigh's swing no further than the end of the hip's range.
                Fit drawn(woman);
                drawn.measure(build(*woman->rig, lc.legs, lc.arms, 1));
                drawn.adopt(people[2].pose->fit);
                const auto leg = drawn.limbState(2);
                std::printf("  her hip at %.2f of its range, her knee bent %.0f deg\n", leg.range, leg.bend);
                check(leg.have && leg.range < 1.05f, "a held leg stays within its hip's range while the hand stays on it");
            }
            const float came = length(XMVectorSet(people[1].pose->fit.rootPlace[0], 0, people[1].pose->fit.rootPlace[2], 0));
            if (people[1].moves != 0 || came >= 1.6f) std::printf("  the first came %.2f m, moved %d times\n", came, people[1].moves);
            check(people[1].moves == 0 && came < 1.6f, "a character comes no further than the lock allows");
            stage::close();
            stage::tick();
        }
    }
    // Played again and again without walking off, while the bodies placed round the player nudge her a little each time:
    // the scene stays where it was. Laid out afresh round where she stood each time, everyone's marks crept 0.14 m a play.
    // Walked off, it is laid out round where she stands now.
    {
        people.clear();
        people[1] = {{{10, 0, 10}, {1, 1, 1}, yawed(.3f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{11.5f, 0, 9}, {1, 1, 1}, yawed(2.f)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> pair(2);
        pair[0].actor = 1;
        pair[1].actor = 2;
        const auto playOnce = [&] {
            stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), pair);
            stage::play();
            for (int i = 0; i < 60; ++i) {
                Sleep(12);
                stage::tick();
            }
            const auto at = people[2].pose ? joint(people[2], sPelvis) : XMVectorZero();
            stage::close();
            stage::tick();
            return at;
        };
        const auto first = playOnce();
        float crept = 0.f;
        for (int play = 1; play < 4; ++play) {
            people[1].place.position[0] += .14f;  // nudged by the bodies round her
            crept = (std::max)(crept, flat(playOnce() - first));
        }
        std::printf("played four times, nudged 0.14 m between plays: the partner drawn %.0f mm from where she was first\n", crept * 1000.f);
        check(crept < .01f, "a scene played again without walking off stays where it was");
        people[1].place.position[0] += 1.f;
        const float followed = flat(playOnce() - first);
        std::printf("walked off: the partner drawn %.2f m from where she was first\n", followed);
        check(followed > 1.f, "walked off, a scene is laid out round where the player stands now");

        // A dance that carries the player along a metre every play (Roly Poly at the camp: the marks went 4.4 m the same
        // way in five plays). Where the last play left her, the scene is laid out as it was first; walked 2 m off from
        // there, anew.
        const auto playCarried = [&] {
            stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), pair);
            stage::play();
            for (int i = 0; i < 60; ++i) {
                Sleep(12);
                if (i == 30) people[1].place.position[2] += 1.f;  // the dance takes her a metre on
                stage::tick();
            }
            const auto at = people[2].pose ? joint(people[2], sPelvis) : XMVectorZero();
            stage::close();
            stage::tick();
            return at;
        };
        const auto carriedFirst = playCarried();
        float drifted = 0.f;
        for (int play = 1; play < 5; ++play) drifted = (std::max)(drifted, flat(playCarried() - carriedFirst));
        std::printf("played five times, carried a metre each play: the partner drawn %.0f mm from where she was first\n", drifted * 1000.f);
        check(drifted < .01f, "a scene played again where the last play left the player stays where it was");
        people[1].place.position[0] += 2.f;
        const float walkedOff = flat(playCarried() - carriedFirst);
        std::printf("walked 2 m off from where the last play left her: the partner drawn %.2f m from where she was first\n", walkedOff);
        check(walkedOff > 1.5f, "walked off from where the last play left the player, a scene is laid out anew");
    }
    // Next stage pressed where the next stage faces the other way, swaying a little (a stage that moves on at once, with
    // no crossfade): through the jump's blend the body turns round one way, steadily. Decided again every frame, the way
    // round flipped as the new pose swayed either side of half a turn from the old one, and the body shook.
    {
        auto turned = std::make_shared<Motion>(*lead);
        const auto up = XMVectorSet(0, 1, 0, 0);
        for (unsigned f = 0; f < turned->frames; ++f) {
            const auto spin = XMQuaternionRotationAxis(up, XM_PI + XMConvertToRadians(8.f * std::sin(f / turned->fps * XM_2PI / .4f)));
            auto* place = &turned->places[std::size_t(f) * sFingers];
            const auto middle = XMVectorSet(place[sPelvis][0], 0, place[sPelvis][2], 0);
            for (int slot = 0; slot < sFingers; ++slot) place[slot] = store(XMVector3Rotate(v(place[slot]) - middle, spin) + middle);
            for (int slot = 0; slot < sCount; ++slot) {
                if (turned->column[slot] < 0) continue;
                auto& t = turned->turns[std::size_t(f) * turned->columns + std::size_t(turned->column[slot])];
                XMFLOAT4 value;
                XMStoreFloat4(&value, XMQuaternionMultiply(XMVectorSet(t[0], t[1], t[2], t[3]), spin));
                t = {value.x, value.y, value.z, value.w};
            }
        }
        writeMotion(folder / L"motions" / L"turned.motion", *turned);
        Pack stages;
        stages.id = "stages";
        stages.name = "Stages";
        stages.roles = {{"Lead"}};
        Clip front;
        front.role = 0;
        front.motion = "lead.motion";
        front.start = 0;
        front.length = 2;
        front.loop = true;
        front.blendIn = front.blendOut = 0.f;
        Clip behind = front;
        behind.motion = "turned.motion";
        behind.start = 2;
        stages.clips = {front, behind};
        Section one;
        one.name = "One";
        one.start = 0;
        one.end = 2;
        one.mode = Section::Mode::loop;
        one.finish = false;
        Section two = one;
        two.name = "Two";
        two.start = 2;
        two.end = 4;
        stages.sections = {one, two};
        stages.tidy();
        people.clear();
        people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        std::vector<stage::Cast> alone(1);
        alone[0].actor = 1;
        startSteadyClock();
        stage::open(std::make_shared<const Pack>(stages), std::make_shared<const std::filesystem::path>(folder), alone);
        stage::play();
        float worst = 0.f, turnedBy = 0.f;
        XMVECTOR last{}, moved{}, before = XMQuaternionIdentity();
        int seen = 0;
        const auto rootTurn = [&] {
            const auto& r = people[1].pose->fit.rootTurn;
            return XMQuaternionNormalize(XMVectorSet(r[0], r[1], r[2], r[3]));
        };
        for (int i = 0; i < 330; ++i) {
            Sleep(2);
            steadyNow += 1. / 150.;
            if (i == 150) {
                if (people[1].pose) before = rootTurn();
                stage::trigger();
            }
            stage::tick();
            if (!people[1].pose) continue;
            const auto at = joint(people[1], sRHand);
            if (seen >= 2 && i > 150) worst = (std::max)(worst, length((at - last) - moved));
            if (seen >= 1) moved = at - last;
            last = at;
            ++seen;
        }
        // How far the body turned from before Next: the turn between its root then and now.
        if (people[1].pose) turnedBy = XMConvertToDegrees(2.f * std::acos((std::min)(1.f, std::abs(XMVectorGetX(XMVector4Dot(before, rootTurn()))))));
        std::printf("Next stage into a pose half a turn round: the hand's largest jerk through the blend %.0f mm, turned %.0f deg\n",
                    worst * 1000.f, turnedBy);
        check(seen > 100 && worst < .025f, "a jump's blend into a pose half a turn round turns the body steadily one way");
        stage::setClockForTests(&evenClock);
        stage::close();
        stage::tick();
    }
    if (const char* dir = std::getenv("FAPS_PACK_DIR"))
        if (!std::getenv("FAPS_PACK_APART")) playPack(dir);
    // A walk goes on smoothly: the body never leaps between frames, also when it is measured again from what is drawn.
    {
        const auto walkFile = importMotion(argc > 3 ? argv[3] : argv[2]);
        if (!walkFile.motions.empty()) {
            writeMotion(folder / L"motions" / L"walk.motion", *walkFile.motions[0]);
            Pack walk;
            walk.id = "walk";
            walk.name = "Walk";
            walk.roles = {{"Walker"}};
            Clip clip;
            clip.motion = "walk.motion";
            clip.length = (std::max)(2.f, walkFile.motions[0]->duration());
            clip.blendIn = clip.blendOut = 0.f;
            walk.clips = {clip};
            walk.tidy();
            people.clear();
            people[2] = {{{10, 0, 10}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
            std::vector<stage::Cast> cast(1);
            cast[0].actor = 2;
            stage::open(std::make_shared<const Pack>(walk), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            float worst = 0.f, last[3]{};
            bool have = false;
            int worstAt = -1;
            for (int i = 0; i < 120; ++i) {
                Sleep(16);
                stage::tick();
                if (!people[2].pose) continue;
                const auto& r = people[2].pose->fit.rootPlace;
                if (have) {
                    const float step = std::sqrt((r[0] - last[0]) * (r[0] - last[0]) + (r[2] - last[2]) * (r[2] - last[2]));
                    if (std::getenv("FAPS_WALK_TRACE")) std::printf("  tick %d root %.3f %.3f step %.3f\n", i, r[0], r[2], step);
                    if (step > worst) {
                        worst = step;
                        worstAt = i;
                    }
                }
                std::copy(r.begin(), r.end(), last);
                have = true;
            }
            std::printf("walk: largest step between frames %.3f m (tick %d)\n", worst, worstAt);
            check(worst < .08f, "a walk never leaps between frames");
            stage::close();
            stage::tick();
            // Stay where it ends: the walker is stood where the walk took them, and is not taken back home.
            walk.ending = Pack::Ending::stay;
            walk.clips[0].blendOut = .25f;  // as imported clips have: the pose has blended away on the last frame
            {
                // The sample walks on the spot; this one goes forward as it walks, a metre and a bit each second.
                Motion onward = *walkFile.motions[0];
                const std::size_t slots = onward.frames ? onward.places.size() / onward.frames : 0;
                for (unsigned f = 0; f < onward.frames; ++f)
                    for (std::size_t slot = 0; slot < slots; ++slot) onward.places[f * slots + slot][2] -= 1.2f * f / onward.fps;
                onward.travels = true;
                writeMotion(folder / L"motions" / L"walk_far.motion", onward);
                walk.clips[0].motion = "walk_far.motion";
            }
            walk.tidy();
            people[2] = {{{10, 0, 10}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
            stage::open(std::make_shared<const Pack>(walk), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            Vec3 lastRoot{};
            for (int i = 0; i < 400 && !stage::status().finished; ++i) {
                Sleep(16);
                stage::tick();
                if (people[2].pose) lastRoot = people[2].pose->fit.rootPlace;
            }
            const auto at = people[2].place.position;
            const float walked = std::sqrt((at[0] - 10) * (at[0] - 10) + (at[2] - 10) * (at[2] - 10));
            const float rootFar = std::sqrt(lastRoot[0] * lastRoot[0] + lastRoot[2] * lastRoot[2]);
            std::printf("stay: walked %.2f m in the animation, stood %.2f m from the start\n", rootFar, walked);
            check(stage::status().finished && people[2].moves >= 1 && rootFar > 1.f && std::abs(walked - rootFar) < .15f, "a walker stays where the walk ended");
            stage::close();
            stage::tick();
            const auto after = people[2].place.position;
            check(std::abs(after[0] - at[0]) < 1e-3f && std::abs(after[2] - at[2]) < 1e-3f, "and is not taken back home");
            // A partner whose part carries them off is stood in the middle of where it takes them: the game draws and
            // lights them by that. Where they are seen is the animation's as ever.
            Pack pair = walk;
            pair.ending = Pack::Ending::start;
            pair.roles = {{"Lead"}, {"Partner", 1.f, 0.f, 0.f}};
            pair.clips[0].role = 1;
            pair.clips.push_back(pair.clips[0]);
            pair.clips[1].role = 0;
            pair.clips[1].inPlace = true;
            pair.tidy();
            // One who dances three metres off from the start, as in a group dance.
            Motion away = *readMotion(folder / L"motions" / std::filesystem::u8path(pair.clips[0].motion));
            const std::size_t each = away.frames ? away.places.size() / away.frames : 0;
            for (auto& place : away.places) place[0] += 3.f;
            check(each > 0 && writeMotion(folder / L"motions" / L"away.motion", away), "a dance three metres off is written");
            // One who starts on one side of the others and dances the rest on the other, and one who walks up to them.
            const auto moved = [&](const wchar_t* name, const std::function<float(float)>& side) {
                Motion motion = *walkFile.motions[0];
                const std::size_t slots = motion.frames ? motion.places.size() / motion.frames : 0;
                for (unsigned f = 0; f < motion.frames; ++f)
                    for (std::size_t slot = 0; slot < slots; ++slot) motion.places[f * slots + slot][0] += side(static_cast<float>(f) / motion.frames);
                motion.travels = true;
                return writeMotion(folder / L"motions" / name, motion);
            };
            check(moved(L"across.motion", [](float t) { return t < .1f ? -1.9f : 1.8f; }) &&
                  moved(L"joins.motion", [](float t) { return t < .2f ? 3.f * (1.f - t / .2f) : 0.f; }), "a dance across and one who walks up are written");
            const auto walks = pair.clips[0].motion;
            float begins = 0.f, blendIn = pair.clips[0].blendIn;
            const auto stood = [&](bool carried, bool far_, float& off, float& seen, float& lead, const char* file = "away.motion") {
                pair.clips[0].motion = far_ ? file : walks;
                pair.clips[0].inPlace = !carried;
                pair.clips[0].shared = far_;  // the dancers of one file, each where it has them
                pair.clips[0].start = begins;
                pair.clips[0].blendIn = blendIn;
                people.clear();
                people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
                people[2] = {{{103, 20, -50}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
                std::vector<stage::Cast> both(2);
                both[0].actor = 1;
                both[1].actor = 2;
                stage::open(std::make_shared<const Pack>(pair), std::make_shared<const std::filesystem::path>(folder), both);
                for (int i = 0; i < 40; ++i) {
                    Sleep(12);
                    stage::tick();
                }
                const auto& p = people[2];
                off = std::hypot(p.place.position[0] - 101.f, p.place.position[2] + 50.f);
                lead = std::hypot(people[1].place.position[0] - 100.f, people[1].place.position[2] + 50.f);
                const auto root = p.pose ? XMVector3Rotate(XMVectorSet(p.pose->fit.rootPlace[0], 0, p.pose->fit.rootPlace[2], 0),
                                                           XMVectorSet(p.place.rotation[0], p.place.rotation[1], p.place.rotation[2], p.place.rotation[3]))
                                         : XMVectorReplicate(99.f);
                seen = std::hypot(p.place.position[0] + XMVectorGetX(root) - 101.f, p.place.position[2] + XMVectorGetZ(root) + 50.f);
                stage::close();
                stage::tick();
            };
            float off = 0.f, seen = 0.f, lead = 0.f, plainOff = 0.f, plainSeen = 0.f, plainLead = 0.f, farOff = 0.f, farSeen = 0.f, farLead = 0.f;
            stood(true, false, off, seen, lead);
            stood(false, false, plainOff, plainSeen, plainLead);
            stood(true, true, farOff, farSeen, farLead);
            std::printf("carried off %.2f m by the walk: stood %.2f m from the pack's spot, seen %.2f m from it at the start; on the spot: %.2f and %.2f m; three metres off: %.2f and %.2f m\n",
                        rootFar, off, seen, plainOff, plainSeen, farOff, farSeen);
            check(farOff > 2.5f && farOff < 4.05f && farLead < .01f, "a partner whose part is danced metres off stands there");
            check(farSeen > 2.f && farSeen < 4.f, "and is seen where the animation has them");
            check(off < .06f && std::abs(seen - plainSeen) < .05f, "one who walks off from the pack's spot starts from it");
            check(plainOff < .06f && lead < .01f && plainLead < .01f, "one whose part stays put stands where the pack says, and the first where they stood");
            float acrossOff = 0.f, slowOff = 0.f, lateOff = 0.f, any = 0.f;
            stood(true, true, acrossOff, seen, any, "across.motion");
            blendIn = 4.f;
            stood(true, true, slowOff, seen, any, "across.motion");
            blendIn = pair.clips[1].blendIn;
            begins = 1.5f;
            stood(true, true, lateOff, seen, any, "joins.motion");
            std::printf("starts on one side, danced on the other: stood %.2f m from the pack's spot, %.2f m with a slow blend in; joins later: %.2f m\n",
                        acrossOff, slowOff, lateOff);
            check(acrossOff > .9f && acrossOff < 1.8f && std::abs(slowOff - acrossOff) < .05f, "one who starts on one side and dances on the other stands where they dance");
            check(lateOff > 2.5f && lateOff < 3.6f, "one whose part begins later waits where it begins");
            // Wherever they are stood, they are seen where their animation begins from the first frame it has them, and
            // never slide there: one who crosses over, one who walks up from the very start, one whose clip the pack puts
            // a metre off. And that is the same as putting the part there.
            begins = 0.f;
            const auto slid = [&](const char* file, bool shared, float partX, float clipX, float& standing) {
                pair.roles[1].x = partX;
                pair.clips[0].x = clipX;
                pair.clips[0].motion = file ? file : walks;
                pair.clips[0].inPlace = false;
                pair.clips[0].shared = shared;
                pair.clips[0].start = 0.f;
                pair.clips[0].blendIn = .3f;
                people.clear();
                people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
                people[2] = {{{103, 20, -50}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, 1, 1, 1)};
                std::vector<stage::Cast> both(2);
                both[0].actor = 1;
                both[1].actor = 2;
                stage::open(std::make_shared<const Pack>(pair), std::make_shared<const std::filesystem::path>(folder), both);
                stage::play();
                float most = 0.f;
                bool have = false;
                for (int i = 0; i < 30; ++i) {
                    Sleep(10);
                    stage::tick();
                    const auto& p = people[2];
                    if (!p.pose || stage::status().time <= 0.) continue;
                    // As the game draws it: between where they stand and the pose's place, by its share of that.
                    const float share = p.pose->placeWeight < 0.f ? p.pose->weight : p.pose->placeWeight;
                    const auto root = XMVector3Rotate(XMVectorSet(p.pose->fit.rootPlace[0], 0, p.pose->fit.rootPlace[2], 0),
                                                      XMVectorSet(p.place.rotation[0], p.place.rotation[1], p.place.rotation[2], p.place.rotation[3]));
                    // How far from where the animation has them that is: what they have yet to slide.
                    have = true;
                    most = (std::max)(most, std::hypot(XMVectorGetX(root), XMVectorGetZ(root)) * (1.f - share));
                }
                standing = std::hypot(people[2].place.position[0] - 100.f, people[2].place.position[2] + 50.f);
                stage::close();
                stage::tick();
                return have ? most : 99.f;
            };
            check(moved(L"comes.motion", [](float t) { return t < .5f ? 3.f * (1.f - t / .5f) : 0.f; }), "one who walks up from the start is written");
            float standsAcross = 0.f, standsComes = 0.f, standsPart = 0.f, standsClip = 0.f;
            const float slideAcross = slid("across.motion", true, 1.f, 0.f, standsAcross), slideComes = slid("comes.motion", true, 0.f, 0.f, standsComes);
            const float slidePart = slid(nullptr, false, 1.f, 0.f, standsPart), slideClip = slid(nullptr, false, 0.f, 1.f, standsClip);
            std::printf("slid as they blend in: across %.2f m, walking up %.2f m, put by the part %.2f m, by the clip %.2f m (standing at %.2f and %.2f m)\n", slideAcross, slideComes,
                        slidePart, slideClip, standsPart, standsClip);
            check(slideAcross < .5f && slideComes < .5f && slidePart < .5f && slideClip < .5f, "nobody slides to where their animation begins");
            check(std::abs(standsPart - standsClip) < .02f && std::abs(standsPart - 1.f) < .1f, "a spot given to the clip is as good as one given to the part");
        }
    }
    // Triggers from other mods, and what their listeners hear.
    {
        static std::vector<unsigned> told;
        static std::string button;
        const auto listener = [](void*, std::uint32_t event, const FapsState* state) {
            told.push_back(event);
            if (event == FAPS_EVENT_WAITING) button = state->button;
        };
        check(triggers::listen(listener, nullptr) && !triggers::listen(listener, nullptr), "a listener is added once");
        Pack loop;
        loop.id = "id";
        loop.name = "Loop";
        loop.roles = {{"Lead"}};
        loop.sections = {{"Dance", 0.f, 60.f, Section::Mode::loop, "Go on", false}, {"Bow", 60.f, 61.f}};
        stage::open(std::make_shared<const Pack>(loop), std::make_shared<const std::filesystem::path>(folder), {});
        stage::play();
        const auto step = [] {
            Sleep(12);
            stage::tick();
        };
        step();
        step();
        check(button == "Go on" && stage::status().sectionName == "Dance", "a listener hears which trigger waits");
        check(!stage::trigger("Something else") && stage::status().waiting, "another name does not press it");
        check(stage::trigger("go ON"), "its button's name does, in any case");
        check(!stage::trigger(), "it is pressed once");
        step();
        step();
        check(stage::status().section == 1, "the scene moves on");
        stage::close();
        step();
        const std::vector<unsigned> wanted{FAPS_EVENT_OPENED, FAPS_EVENT_SECTION, FAPS_EVENT_WAITING, FAPS_EVENT_TRIGGERED, FAPS_EVENT_SECTION, FAPS_EVENT_CLOSED};
        check(told == wanted, "a listener hears everything once, in order");
        if (told != wanted) for (const auto event : told) std::printf("heard %u\n", event);
        // Pressed and stopped in the same frame, as another mod may: the press is still heard, before the close.
        told.clear();
        stage::open(std::make_shared<const Pack>(loop), std::make_shared<const std::filesystem::path>(folder), {});
        stage::play();
        step();
        step();
        check(stage::trigger() && (stage::close(), true), "pressed and stopped at once");
        step();
        const std::vector<unsigned> atOnce{FAPS_EVENT_OPENED, FAPS_EVENT_SECTION, FAPS_EVENT_WAITING, FAPS_EVENT_TRIGGERED, FAPS_EVENT_CLOSED};
        check(told == atOnce, "a press in the frame a scene stops is heard, before it closes");
        if (told != atOnce) for (const auto event : told) std::printf("heard %u\n", event);
        check(triggers::forget(listener, nullptr) && !triggers::forget(listener, nullptr), "a listener is removed once");
        triggers::showPrompt("a", false);
        triggers::showPrompt("b", false);
        triggers::showPrompt("a", true);
        check(triggers::promptHidden(), "the prompt stays hidden while anyone hides it");
        triggers::showPrompt("b", true);
        check(!triggers::promptHidden(), "and comes back after");
        FapsState state{};
        stage::Status long_;
        long_.packName = std::string(127, 'x') + "\xc3\xa9";
        triggers::describe(long_, state);
        check(std::string(state.pack_name) == std::string(127, 'x'), "a long name is cut whole");
    }
    // Sounds through a scene's stages, voice by voice, on the scene's own clock (pretend_game.h: soundsApart).
    {
        startSteadyClock();
        soundClock = &steadyClock;
        soundsApart = true;
        const auto frame = [] {
            steadyNow += 1. / 60.;
            stage::tick();
        };
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60. + .5); ++i) frame();
        };
        // One character holding still, the scene played until its clock has started. The sounds' voices are 1000 + their
        // place in the pack. `from`: started there, as the Play window's Ctrl+click starts a scene partway.
        const auto openScene = [&](const Pack& p, bool fresh = true, double from = -1.) {
            if (fresh) {
                people.clear();
                people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
            }
            std::vector<stage::Cast> cast(1);
            cast[0].actor = 1;
            stage::open(std::make_shared<const Pack>(p), std::make_shared<const std::filesystem::path>(folder), cast);
            if (from >= 0.) stage::seek(from);
            stage::play();
            for (int i = 0; i < 300 && stage::status().time <= 0.; ++i) frame();
        };
        const auto playsSince = [](std::size_t mark, std::uint64_t id) {
            std::vector<double> from;
            for (std::size_t i = mark; i < soundCalls.size(); ++i)
                if (soundCalls[i].what == 'p' && soundCalls[i].id == id) from.push_back(soundCalls[i].from);
            return from;
        };
        const auto fadeOf = [](std::uint64_t id) {
            float fade = -1.f;
            for (const auto& call : soundCalls) if (call.what == 's' && call.id == id) fade = call.fade;
            return fade;
        };
        const auto withSounds = [](std::vector<Section> sections, std::initializer_list<Sound> list) {
            Pack p;
            p.id = "sound-laps";
            p.name = "Sounds";
            p.roles = {{"Lead"}};
            p.sections = std::move(sections);
            Clip held;
            held.motion = "lead.motion";
            held.length = p.sections.back().end;
            held.loop = true;
            held.blendIn = held.blendOut = 0.f;
            p.clips = {held};
            p.sounds = list;
            p.tidy();
            return p;
        };
        const std::vector<Section> oneStage{{"Stage", 0.f, 2.f, Section::Mode::loop}};
        // An imported song: from the stage's start, the first lap only, played on through the laps after it.
        Sound song{"song.wav", "Song", 0.f, 2.f};
        song.through = true;
        song.every = 0;
        Sound tail = song;  // a song's tail as F.A.P.S 1.0.5 laid it: on every lap
        tail.file = "tail.wav";
        tail.every = 1;
        Sound repeating = tail;  // the same, looping
        repeating.file = "repeat.wav";
        repeating.loop = true;
        Sound hit{"hit.wav", "Hit", 0.f, 2.f};  // a sound of the stage's own, every lap
        soundLength = 10.;

        // As the scene finishes, only a 1.0.5 song's tail plays on to its own end; the rest fade out with the scene.
        auto laid = withSounds(oneStage, {song, tail, repeating});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        check(voices.count(1000) && voices.count(1001) && voices.count(1002), "songs play on through the stage's second lap");
        stage::trigger();
        run(2.);
        check(stage::status().finished, "the last lap played out, the scene finishes");
        check(!voices.count(1000) && fadeOf(1000) >= .5f, "an imported song stops, fading, when the scene finishes");
        check(!voices.count(1002) && fadeOf(1002) >= .5f, "and so does a looping one, which would never end");
        check(voices.count(1001) == 1, "a song's tail as F.A.P.S 1.0.5 laid it still plays on to its own end");
        stage::close();
        frame();

        // Paused on a later lap, a song played through its laps carries on from where it was.
        laid = withSounds(oneStage, {song, hit});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        stage::pause();
        steadyNow += 1. / 60.;
        const auto at = sound::position(1000);
        stage::tick();
        check(at && *at > 2.2 && !voices.count(1000) && !voices.count(1001), "a pause on the stage's second lap stops its sounds");
        run(1.);
        auto mark = soundCalls.size();
        const double time = stage::status().time;
        stage::play();
        frame();
        const auto resumed = playsSince(mark, 1000), restarted = playsSince(mark, 1001);
        check(at && resumed.size() == 1 && std::abs(resumed[0] - *at) < 1e-6, "played again, the song goes on from where it was");
        check(restarted.size() == 1 && std::abs(restarted[0] - (time + 1. / 60.)) < 1e-3, "and the stage's own sound starts at its place in the stage, as before");
        stage::close();
        frame();

        // A song laid for a stage's first lap, its block running on over the next stage: it is not started again,
        // midway, on the next stage's first lap once it has ended.
        Sound across = song;
        across.length = 4.f;
        laid = withSounds({{"Stage 1", 0.f, 2.f, Section::Mode::loop, "", false}, {"Stage 2", 2.f, 4.f, Section::Mode::loop}}, {across});
        soundLength = 2.5;
        soundCalls.clear();
        openScene(laid);
        run(3.);
        check(!sound::active(1000), "the song has ended");
        mark = soundCalls.size();
        stage::trigger();
        run(.5);
        check(stage::status().section == 1 && playsSince(mark, 1000).empty(), "a first-lap song does not start again on the next stage's first lap");
        stage::close();
        frame();
        soundLength = 10.;

        // An edit keeps the count of laps: a first-lap-only sound does not play again, and a pressed Next stays pressed.
        Sound climax{"climax.wav", "Climax", 0.f, 1.f};
        climax.every = 0;
        laid = withSounds(oneStage, {climax});
        soundCalls.clear();
        openScene(laid);
        run(4.3);
        check(playsSince(0, 1000).size() == 1 && !voices.count(1000), "a first-lap-only sound played once, on the first lap");
        mark = soundCalls.size();
        stage::edit(std::make_shared<const Pack>(laid));
        run(.2);
        check(playsSince(mark, 1000).empty(), "an edit on a later lap does not play it again");
        stage::trigger();
        stage::edit(std::make_shared<const Pack>(laid));
        check(stage::status().pending, "an edit keeps a Next already pressed");
        stage::close();
        frame();

        // An edit to the sounds leaves a song playing through a lap its pattern skips: its volume changed, or another block
        // moved, it goes on where it is (stopping every voice, as before, left it silent for the rest of the scene). A
        // block moved where it is due starts again at its new place, as before; a sound given another file stops.
        const auto stopsSince = [](std::size_t mark, std::uint64_t id) {
            int stops = 0;
            for (std::size_t i = mark; i < soundCalls.size(); ++i) stops += soundCalls[i].what == 's' && soundCalls[i].id == id;
            return stops;
        };
        const auto volumeSince = [](std::size_t mark, std::uint64_t id) {
            double volume = -1.;
            for (std::size_t i = mark; i < soundCalls.size(); ++i)
                if (soundCalls[i].what == 'v' && soundCalls[i].id == id) volume = soundCalls[i].from;
            return volume;
        };
        laid = withSounds(oneStage, {song, hit});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        mark = soundCalls.size();
        auto edited = laid;
        edited.sounds[0].volume = .5f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(voices.count(1000) && playsSince(mark, 1000).empty() && !stopsSince(mark, 1000) && std::abs(volumeSince(mark, 1000) - .5) < 1e-6,
              "a song's volume changed on its second lap: it plays on, at the new volume");
        check(voices.count(1001) && playsSince(mark, 1001).empty() && !stopsSince(mark, 1001), "and a sound the edit left alone plays on too");
        mark = soundCalls.size();
        edited.sounds[1].start = .5f;
        edited.sounds[1].length = 1.5f;
        stage::edit(std::make_shared<const Pack>(edited));
        frame();
        const auto movedFrom = playsSince(mark, 1001);
        check(voices.count(1000) && playsSince(mark, 1000).empty() && !stopsSince(mark, 1000), "another block moved, the song plays on");
        check(movedFrom.size() == 1 && std::abs(movedFrom[0] - (stage::status().time - .5)) < 1e-3, "and the block moved starts again at its new place, as before");
        mark = soundCalls.size();
        edited.sounds[0].start = .25f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(voices.count(1000) && playsSince(mark, 1000).empty() && !stopsSince(mark, 1000), "the song's own block moved on a lap it does not start on: it plays on");
        mark = soundCalls.size();
        edited.sounds[0].file = "other.wav";
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(!voices.count(1000) && stopsSince(mark, 1000) == 1 && playsSince(mark, 1000).empty(), "given another file, it stops");
        stage::close();
        frame();

        // Paused, an edit keeps where the song was: played again, it goes on from there.
        laid = withSounds(oneStage, {song});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        stage::pause();
        steadyNow += 1. / 60.;
        const auto pausedAt = sound::position(1000);
        stage::tick();
        edited = laid;
        edited.sounds[0].volume = .5f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.5);
        mark = soundCalls.size();
        stage::play();
        frame();
        auto from = playsSince(mark, 1000);
        check(pausedAt && from.size() == 1 && std::abs(from[0] - *pausedAt) < 1e-6, "an edit while paused keeps the song's place: played again, it goes on from it");
        stage::close();
        frame();

        // The playhead dragged (stage::scrub): a moment of what it is over is heard, several in a second, then it is quiet.
        laid = withSounds(oneStage, {song});
        soundCalls.clear();
        openScene(laid);
        run(.2);
        stage::pause();
        frame();
        mark = soundCalls.size();
        for (int i = 0; i < 60; ++i) {
            stage::scrub(.5 + .01 * i);
            frame();
        }
        const auto bits = playsSince(mark, 1000);
        check(bits.size() >= 11 && bits.size() <= 15 && std::is_sorted(bits.begin(), bits.end()) && bits.back() - bits.front() > .4 && voices.count(1000) == 1,
              "dragging the playhead, moments of the song are heard along the way");
        std::printf("       %zu heard in a second, from %.2f to %.2f\n", bits.size(), bits.empty() ? 0. : bits.front(), bits.empty() ? 0. : bits.back());
        run(.3);
        check(!voices.count(1000) && playsSince(mark, 1000).size() <= bits.size() + 1, "held still it is quiet again");
        mark = soundCalls.size();
        stage::seek(1.);
        run(.2);
        check(playsSince(mark, 1000).empty(), "a seek is as silent as ever");
        stage::scrub(1.2);
        frame();
        mark = soundCalls.size();
        stage::play();
        frame();
        check(playsSince(mark, 1000).size() == 1, "and played from there it is started once");
        run(.3);
        check(voices.count(1000) == 1, "and plays on");
        stage::close();
        frame();

        // As the Studio does it: the scene is paused and its clock put elsewhere between two frames, a press of the ruler or
        // an arrow key while it plays. Where nothing sounds, it is quiet; over something else, only that is heard.
        for (const bool looping : {false, true}) {
            Sound early = song, late = hit;
            early.start = 0.f;
            early.length = 2.f;
            early.loop = looping;
            late.start = 5.f;
            late.length = 1.f;
            Pack apart;
            apart.id = "sound-apart";
            apart.name = "Apart";
            apart.roles = {{"Lead"}};
            Clip held;
            held.motion = "lead.motion";
            held.length = 8.f;
            held.loop = true;
            held.blendIn = held.blendOut = 0.f;
            apart.clips = {held};
            apart.sounds = {early, late};
            apart.tidy();
            for (const double to : {4., 5.2}) {
                soundCalls.clear();
                openScene(apart);
                run(1.);
                check(voices.count(1000) == 1, "a sound plays");
                stage::pause();
                stage::scrub(to);
                frame();
                check(!voices.count(1000) && voices.count(1001) == (to > 5. ? 1u : 0u), "the timeline pressed elsewhere as it plays, it stops at once");
                run(1.);
                check(std::none_of(voices.begin(), voices.end(), [](const auto& voice) { return sound::active(voice.first); }) || to > 5., "and all is quiet");
                stage::close();
                frame();
            }
        }

        // A song's block moved past the playhead on a lap it is due (the Studio's drag, or Starts typed): its voice, out of
        // step with the block now, stops, and the song starts from its own start once the clock reaches the block, as in
        // F.A.P.S 1.0.5. Kept on, it went on from its old place. The same for a song on every lap, as 1.0.5 laid one, and
        // paused: played again, it does not go on from where the pause left it.
        const std::vector<Section> longStage{{"Stage", 0.f, 4.f, Section::Mode::loop}};
        for (const int every : {0, 1}) {
            for (const bool paused : {false, true}) {
                Sound movedSong = song;
                movedSong.length = 4.f;
                movedSong.every = every;
                laid = withSounds(longStage, {movedSong});
                soundCalls.clear();
                openScene(laid);
                run(1.);
                if (paused) {
                    stage::pause();
                    frame();
                }
                mark = soundCalls.size();
                edited = laid;
                edited.sounds[0].start = 2.5f;
                edited.sounds[0].length = 1.5f;
                stage::edit(std::make_shared<const Pack>(edited));
                if (paused) stage::play();
                run(.5);
                const bool waits = !voices.count(1000) && playsSince(mark, 1000).empty() && (paused || stopsSince(mark, 1000) == 1);
                run(1.2);  // the clock reaches the block's new start
                from = playsSince(mark, 1000);
                const auto said = std::string(every ? "a song on every lap" : "a first-lap song") + ", its block moved past the playhead" +
                                  (paused ? " while paused" : "") + ": it stops, and starts from its own start once the clock is in its block";
                check(stage::status().time > 2.5 && waits && from.size() == 1 && from[0] < .05 && voices.count(1000) == 1, said.c_str());
                stage::close();
                frame();
            }
        }

        // The same moved on into the next stage, on a lap its pattern skips: nothing would have started it yet, so it stops,
        // and starts from its own start once the clock is in its block there. Kept on, it went on from its old place over
        // the rest of the stage, and on through its new block.
        const std::vector<Section> twoStages{{"Stage 1", 0.f, 2.f, Section::Mode::loop, "", false}, {"Stage 2", 2.f, 4.f, Section::Mode::loop}};
        laid = withSounds(twoStages, {song});
        soundCalls.clear();
        openScene(laid);
        run(2.5);  // the first stage's second lap: the song plays on from its first
        mark = soundCalls.size();
        edited = laid;
        edited.sounds[0].start = 2.5f;
        edited.sounds[0].length = 1.5f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        const bool movedOnStops = !voices.count(1000) && stopsSince(mark, 1000) == 1 && playsSince(mark, 1000).empty();
        stage::trigger();
        run(1.);
        from = playsSince(mark, 1000);
        check(movedOnStops && stage::status().section == 1 && from.size() == 1 && from[0] < .05 && voices.count(1000) == 1,
              "a song's block moved on into the next stage on a lap it does not start on: it stops, and starts from its own start there");
        stage::close();
        frame();

        // A song carried on into the next stage, its block moved within its own stage: it plays on, past its block, as it
        // would have from the block's new place.
        Sound early = song;
        early.length = 1.5f;
        laid = withSounds(twoStages, {early});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        stage::trigger();
        run(1.);  // the next stage's first lap, the song still playing
        mark = soundCalls.size();
        edited = laid;
        edited.sounds[0].start = .25f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(stage::status().section == 1 && voices.count(1000) && playsSince(mark, 1000).empty() && !stopsSince(mark, 1000),
              "a song carried on into the next stage, its block moved within its own: it plays on");
        stage::close();
        frame();

        // Started on the next stage by the end of its block reaching into it, then moved wholly into the stage before: it
        // was not carried on from there, so it stops, as any sound moved where its block is due.
        Sound reaching = hit;
        reaching.through = true;
        reaching.start = 1.5f;
        reaching.length = 1.5f;
        soundLength = 1.;
        laid = withSounds(twoStages, {reaching});
        soundCalls.clear();
        openScene(laid);
        run(2.6);  // the first stage's second lap, the sound from its first ended
        stage::trigger();
        run(.2);
        from = playsSince(0, 1000);
        const bool startedThere = stage::status().section == 1 && voices.count(1000) && !from.empty() && from.back() > .4 && from.back() < .6;
        mark = soundCalls.size();
        edited = laid;
        edited.sounds[0].start = 0.f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(startedThere && !voices.count(1000) && stopsSince(mark, 1000) == 1 && playsSince(mark, 1000).empty(),
              "a sound started on the next stage by its block reaching into it, moved wholly into the stage before: it stops");
        stage::close();
        frame();
        soundLength = 10.;

        // A song laid over three stages, as an import lays one over a scene's speeds.
        const std::vector<Section> threeStages{{"Stage 1", 0.f, 2.f, Section::Mode::loop, "", false},
                                               {"Stage 2", 2.f, 4.f, Section::Mode::loop, "", false},
                                               {"Stage 3", 4.f, 6.f, Section::Mode::loop}};
        Sound over = song;
        over.length = 6.f;
        laid = withSounds(threeStages, {over});
        soundCalls.clear();
        openScene(laid);
        run(.5);
        mark = soundCalls.size();
        stage::seek(3.);
        frame();
        from = playsSince(mark, 1000);
        check(stage::status().section == 1 && from.size() == 1 && std::abs(from[0] - stage::status().time) < 1e-3,
              "put by hand into a later stage, midway through a song laid over several, it plays from its own place there");
        run(1.);
        stage::pause();
        steadyNow += 1. / 60.;
        const auto pausedThere = sound::position(1000);
        stage::tick();
        run(.5);
        mark = soundCalls.size();
        stage::play();
        frame();
        from = playsSince(mark, 1000);
        check(pausedThere && from.size() == 1 && std::abs(from[0] - *pausedThere) < 1e-6, "paused on that stage and played again, it goes on from where it was");
        run(6.5);
        check(stage::status().section == 1 && !sound::active(1000), "it plays to its end on that stage");
        mark = soundCalls.size();
        stage::trigger();
        run(.5);
        check(stage::status().section == 2 && playsSince(mark, 1000).empty(), "having played to its end, it does not start again on the stage after");
        run(2.5);
        check(playsSince(mark, 1000).empty(), "nor on a later lap of it");
        stage::close();
        frame();

        // Started partway from the Play window, on the third stage: the song plays from its own place there too.
        soundCalls.clear();
        openScene(laid, true, 4.5);
        run(.5);
        from = playsSince(0, 1000);
        check(stage::status().section == 2 && from.size() == 1 && from[0] > 4.5 - 1e-3 && from[0] < 4.6,
              "started partway on a later stage, a song laid over several plays from its own place there");
        stage::close();
        frame();

        // Next pressed while it plays: it plays on into the next stage, neither stopped nor started again.
        openScene(laid);
        run(2.5);
        mark = soundCalls.size();
        stage::trigger();
        run(1.);
        check(stage::status().section == 1 && voices.count(1000) && playsSince(mark, 1000).empty() && !stopsSince(mark, 1000),
              "Next pressed while a song over several stages plays: it plays on into the next stage");
        stage::close();
        frame();

        // Ended on the next stage, reached by Next: a first-lap song is not started again there, while a song laid by hand
        // on every lap (F.A.P.S 1.0.5's only kind) still starts again at its place, as it did then.
        Sound handLaid = over;
        handLaid.every = 1;
        soundLength = 4.;
        for (const bool firstLap : {true, false}) {
            laid = withSounds(threeStages, {firstLap ? over : handLaid});
            openScene(laid);
            run(3.);  // the first stage's second lap, 3 s into the song
            stage::trigger();
            run(.5);
            mark = soundCalls.size();
            run(1.);  // it ends 4 s in, a second into the next stage
            from = playsSince(mark, 1000);
            if (firstLap) check(stage::status().section == 1 && from.empty(), "a first-lap song that ends on the stage after its own is not started again");
            else check(stage::status().section == 1 && !from.empty() && from[0] > 2.8 && from[0] < 3.2,
                       "a song on every lap that ends there starts again at its place, as in F.A.P.S 1.0.5");
            stage::close();
            frame();
        }

        // A scene that starts over at its end plays a first-lap song again from its start each time round, once it ended.
        soundLength = 2.5;
        laid = withSounds(threeStages, {over});
        laid.ending = Pack::Ending::loop;
        laid.tidy();
        openScene(laid);
        run(1.);
        stage::trigger();
        run(.5);
        stage::trigger();
        run(.5);
        mark = soundCalls.size();
        stage::trigger();
        run(2.5);
        from = playsSince(mark, 1000);
        check(laid.repeat && stage::status().section == 0 && from.size() == 1 && from[0] < .1, "a scene that starts over plays its first-lap song again from the start");
        stage::close();
        frame();
        soundLength = 10.;

        // A block listed before a song taken out (the Studio's Delete), then put back (Ctrl+Z), on a lap the song's pattern
        // skips: the song keeps its voice and plays on, neither stopped nor started again, and later edits to it reach that
        // voice. Told by its place in the list alone, it was cut and stayed silent for the rest of the scene.
        laid = withSounds(oneStage, {hit, song});  // the song's voice is 1001
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        mark = soundCalls.size();
        edited = laid;
        edited.sounds.erase(edited.sounds.begin());
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(voices.count(1001) && playsSince(mark, 1001).empty() && !stopsSince(mark, 1001) && !voices.count(1000) && stopsSince(mark, 1000) == 1,
              "a block listed before a song taken out on a lap the song's pattern skips: the song plays on, the block stops");
        mark = soundCalls.size();
        stage::edit(std::make_shared<const Pack>(laid));
        run(.25);
        std::set<std::uint64_t> started;
        for (std::size_t i = mark; i < soundCalls.size(); ++i)
            if (soundCalls[i].what == 'p') started.insert(soundCalls[i].id);
        check(voices.count(1001) && !stopsSince(mark, 1001) && started.size() == 1 && !started.count(1001) && voices.size() == 2,
              "put back, the song still plays on, and the block starts again on a voice of its own");
        mark = soundCalls.size();
        edited = laid;
        edited.sounds[1].volume = .5f;
        stage::edit(std::make_shared<const Pack>(edited));
        run(.1);
        check(voices.count(1001) && !stopsSince(mark, 1001) && std::abs(volumeSince(mark, 1001) - .5) < 1e-6, "and its volume changed after reaches its voice");
        stage::close();
        frame();

        // Of two blocks alike, the one taken out is the one whose voice stops.
        laid = withSounds(oneStage, {hit, song, hit});
        soundCalls.clear();
        openScene(laid);
        run(.5);
        mark = soundCalls.size();
        edited = laid;
        edited.sounds.erase(edited.sounds.begin());
        stage::edit(std::make_shared<const Pack>(edited));
        run(.25);
        check(stopsSince(mark, 1000) == 1 && !stopsSince(mark, 1001) && !stopsSince(mark, 1002) && voices.count(1001) && voices.count(1002) &&
                  playsSince(mark, 1002).empty(),
              "of two blocks alike, the one taken out stops, and the other plays on");
        stage::close();
        frame();

        // Paused there, the same: played again, the song goes on from where the pause left it.
        laid = withSounds(oneStage, {hit, song});
        soundCalls.clear();
        openScene(laid);
        run(2.5);
        stage::pause();
        steadyNow += 1. / 60.;
        const auto pausedSong = sound::position(1001);
        stage::tick();
        edited = laid;
        edited.sounds.erase(edited.sounds.begin());
        stage::edit(std::make_shared<const Pack>(edited));
        run(.5);
        mark = soundCalls.size();
        stage::play();
        frame();
        from = playsSince(mark, 1001);
        check(pausedSong && from.size() == 1 && std::abs(from[0] - *pausedSong) < 1e-6,
              "a block listed before a song taken out while paused: played again, the song goes on from where it was");
        stage::close();
        frame();

        // A song over several stages that has played to its end, a block listed before it taken out: it still does not
        // start again, midway, on the next stage.
        soundLength = 2.5;
        laid = withSounds(threeStages, {hit, over});
        soundCalls.clear();
        openScene(laid);
        run(3.);
        edited = laid;
        edited.sounds.erase(edited.sounds.begin());
        stage::edit(std::make_shared<const Pack>(edited));
        run(.1);
        mark = soundCalls.size();
        stage::trigger();
        run(1.);
        check(stage::status().section == 1 && std::none_of(soundCalls.begin() + static_cast<std::ptrdiff_t>(mark), soundCalls.end(), [](const SoundCall& c) { return c.what == 'p'; }),
              "a song that played out, a block listed before it taken out, does not start again on the next stage");
        stage::close();
        frame();
        soundLength = 10.;

        // A sound told to sit out its stage's first lap plays from the second.
        Sound sitOut = hit;
        sitOut.after = 1;
        laid = withSounds(oneStage, {sitOut});
        soundCalls.clear();
        openScene(laid);
        run(1.);
        check(playsSince(0, 1000).empty(), "a sound that sits out the first lap is silent on it");
        run(1.5);
        check(playsSince(0, 1000).size() == 1, "and plays on the second");
        stage::close();
        frame();

        // A scene put away lets go of the sounds decoded for it, but for the next scene's (after it stops them all).
        forgets.clear();
        soundCalls.clear();
        openScene(withSounds(oneStage, {song}));
        run(.2);
        openScene(withSounds(oneStage, {hit}), false);
        const auto all = std::find_if(soundCalls.begin(), soundCalls.end(), [](const SoundCall& c) { return c.what == 'a'; });
        const auto forgot = std::find_if(soundCalls.begin(), soundCalls.end(), [](const SoundCall& c) { return c.what == 'f'; });
        check(forgets.size() == 1 && forgets[0] == std::vector<std::filesystem::path>{folder / L"sounds" / L"hit.wav"} &&
              forgot != soundCalls.end() && forgot->from > 0. && all < forgot,
              "a scene replaced lets go of its sounds after stopping them, keeping the next scene's");
        stage::close();
        frame();
        check(forgets.size() == 2 && forgets[1].empty(), "a scene stopped keeps none but those asked for lately");

        soundsApart = false;
        soundClock = nullptr;
        soundLength = 100;
        stage::setClockForTests(&evenClock);
    }
    std::filesystem::remove_all(folder, ignored);
    std::printf(failures ? "%d checks failed\n" : "Stage checks passed\n", failures);
    return failures ? 1 : 0;
}
