// Runs the real scene runtime with a pretend game: two characters of different builds, standing anywhere, facing any
// way. stage_tests.exe <game folder> <animation>
#include "pretend_game.h"

// A clock that moves on the same step every frame, for checks that judge frame-to-frame movement: on the real clock, a
// busy machine's uneven frames read as jerks the scene never made.
double steadyNow = 0.;
double steadyClock() { return steadyNow; }
// It starts at the same moment every run (FAPS_STEADY_START moves it): started at the machine's own clock, the rounding of
// each frame's time changed with how long the machine had been up, and a held body's release came out 16 mm one day
// and 25 mm the next from the same code.
void startSteadyClock() {
    steadyNow = 1000.;
    if (const char* start = std::getenv("FAPS_STEADY_START")) steadyNow = std::atof(start);
    stage::setClockForTests(&steadyClock);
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
        if (steady) stage::setClockForTests(nullptr);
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
    const auto folder = std::filesystem::temp_directory_path() / L"faps-stage-test";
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
        const auto putBack = GetTickCount64();
        while (GetTickCount64() - putBack < 4000) {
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
        const auto opened = GetTickCount64();
        const auto until = [&](unsigned long long ms) {
            while (GetTickCount64() - opened < ms) {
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
        const auto started = GetTickCount64();
        while (GetTickCount64() - started < 6000) {
            Sleep(12);
            stage::tick();
        }
        std::printf("a far move never carried out: %d moves in 6 s\n", people[2].moves);
        check(people[2].moves == 2, "a far move the game does not carry out is sent twice in all");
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
        const auto started = GetTickCount64();
        while (GetTickCount64() - started < 700) {
            Sleep(12);
            stage::tick();
        }
        const double held = stage::status().time;
        while (GetTickCount64() - started < 2600) {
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
        const auto started = GetTickCount64();
        while (GetTickCount64() - started < 1500) {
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
    // A smaller people's adult (a goblin, a dwarf) is not a child: only a human's size says anything, and other
    // peoples' children are known by their ids.
    {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{102, 20, -50}, {1, 1, 1}, yawed(-.7f)}, woman, build(*woman->rig, .6f, .6f, .7f)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        cast[1].id = "NHM_Goblin_Scout_12";
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 40; ++i) {
            Sleep(12);
            stage::tick();
        }
        check(people[2].pose != nullptr, "a goblin-sized adult of a smaller people is posed");
        stage::close();
        stage::tick();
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
        stage::setClockForTests(nullptr);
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
    std::filesystem::remove_all(folder, ignored);
    std::printf(failures ? "%d checks failed\n" : "Stage checks passed\n", failures);
    return failures ? 1 : 0;
}
