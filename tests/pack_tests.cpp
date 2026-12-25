// Packs, sharing and the timeline, without the game.
#include "../core/fit.h"
#include "../core/pack.h"
#include "../core/timeline.h"

#include <DirectXMath.h>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <thread>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}
bool near(double a, double b, double tolerance = 1e-3) { return std::abs(a - b) < tolerance; }

std::shared_ptr<Motion> still(float leg, float seconds, float height) {
    auto motion = std::make_shared<Motion>();
    motion->fps = 30.f;
    motion->frames = static_cast<unsigned>(seconds * 30.f) + 1;
    motion->leg = leg;
    motion->column.fill(-1);
    motion->has[sPelvis] = true;
    motion->column[sPelvis] = 0;
    motion->columns = 1;
    for (unsigned f = 0; f < motion->frames; ++f) {
        motion->turns.push_back({0, 0, 0, 1});
        for (int slot = 0; slot < sFingers; ++slot) motion->places.push_back({f * .01f, height, 0.f});
    }
    return motion;
}

Pack sample() {
    Pack pack;
    pack.id = "test-pack";
    pack.name = "Duet \"one\" \xc3\xa9t\xc3\xa9";
    pack.roles = {{"Lead"}, {"Partner", .4f, -.9f, 180.f}};
    for (int role = 0; role < 2; ++role) {
        Clip a;
        a.role = role;
        a.motion = role ? "b.motion" : "a.motion";
        a.start = 0;
        a.length = 4;
        Clip b = a;
        b.start = 4;
        b.length = 2;
        b.motion = "a.motion";
        pack.clips.push_back(a);
        pack.clips.push_back(b);
    }
    pack.sounds.push_back({"song.mp3", "Song", 0, 6, 0, .8f, false, false, true});
    pack.events.push_back({0, 1.5f, -1, "part.hide", "Cloak", "", "Cloak off", true});
    pack.events.push_back({1, 0.f, 1, "hexappeal.outfit", "x/y", "2", "Change", true});
    pack.sections = {{"Intro", 0, 2, Section::Mode::once}, {"Groove", 2, 4, Section::Mode::loop, "Next", true},
                     {"Pose", 4, 5, Section::Mode::hold, "Go", false}, {"Out", 5, 6}};
    // A follow shot and a cue, and a sword handed from one to the other.
    Shot follow;
    follow.name = "Follow";
    follow.eye = {0, "head", .3f, .1f, -1.4f};
    follow.target = {1, "r_hand", 0.f, 0.f, 0.f};
    follow.glide = .8f;
    follow.lag = .25f;
    Shot cue = follow;
    cue.name = "Wide";
    cue.cue = true;
    cue.eye = {-1, "head", 0.f, 1.6f, -4.f};
    pack.shots = {follow, cue};
    Attachment sword;
    sword.role = 0;
    sword.object = "back_r";
    sword.other = 1;
    sword.to = "l_grip";
    sword.start = 1.f;
    sword.x = .02f;
    sword.yaw = 90.f;
    sword.size = 1.5f;
    sword.label = "The sword handed over";
    pack.attachments = {sword};
    // A fade to white and back, and the focus on the second character's right hand.
    Effect white;
    white.colour = {1, 1, 1};
    white.start = 2.f;
    white.length = 3.f;
    Effect focus;
    focus.kind = "focus";
    focus.amount = 2.f;
    focus.role = 1;
    focus.spot = "r_hand";
    focus.radius = .2f;
    focus.label = "On her hand";
    pack.effects = {white, focus};
    return pack;
}
}

int main() {
    const auto folder = std::filesystem::temp_directory_path() / L"faps-pack-test";
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::string error;

    // Saving, loading and sharing.
    auto pack = sample();
    pack.tags = parsePackTags(" Dance, partner work, , DANCE, ");
    check(pack.tags == std::vector<std::string>{"Dance", "partner work"}, "tag lists trim and deduplicate, and keep full labels");
    pack.tidy();
    const auto home = folder / L"mine";
    check(savePack(home, pack, error), "a pack saves");
    Pack back;
    check(loadPack(home, back, error) && packText(back) == packText(pack), "a saved pack reads back the same");
    for (const auto* file : {L"motions/a.motion", L"motions/b.motion", L"sounds/song.mp3"}) {
        std::ofstream out(home / file, std::ios::binary);
        out << "content of " << std::filesystem::path(file).filename().u8string() << std::string(1000, '\0');
    }
    const auto shared = folder / L"duet.fapspack";
    check(exportPack(home, pack, shared, error), "a pack exports");
    const auto installed = installPack(shared, folder / L"library", error);
    check(!installed.empty() && loadPack(installed, back, error) && packText(back) == packText(pack), "an exported pack installs the same");
    check(std::filesystem::file_size(installed / L"sounds" / L"song.mp3", ignored) == std::filesystem::file_size(home / L"sounds" / L"song.mp3", ignored), "a pack's files come with it");
    check(installPack(shared, folder / L"library", error) == installed, "installing the same pack again replaces it");
    // Its pack.json open elsewhere for a moment, as a virus scanner has it: waited for. For good: refused, and nothing is lost.
    {
        const auto held = [&](int milliseconds, const auto& act) {
            std::ifstream reading(installed / L"pack.json", std::ios::binary);
            std::thread closes([&] {
                std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
                reading.close();
            });
            const auto began = std::chrono::steady_clock::now();
            const bool did = act();
            const auto took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            closes.join();
            return std::pair{did, took};
        };
        const auto install = [&] { return installPack(shared, folder / L"library", error) == installed; };
        Pack kept;
        const auto save = [&] { return loadPack(installed, kept, error) && savePack(installed, kept, error); };
        const auto brief = held(400, install), saved = held(60, save), never = held(4500, install), notSaved = held(1000, save);
        // Tried again from the game's own frame, a file that would not go before is not waited for at all.
        const auto again = held(300, [&] { return loadPack(installed, kept, error) && savePack(installed, kept, error, std::chrono::milliseconds(0)); });
        std::printf("tried again without patience: %d after %.3f s\n", again.first, again.second);
        check(!again.first && again.second < .1, "a file refused before is tried once more, not waited for");
        std::printf("pack.json held 0.4 s: installed %d after %.2f s; 0.06 s: saved %d after %.2f s; held on: %d after %.2f s and %d after %.2f s\n",
                    brief.first, brief.second, saved.first, saved.second, never.first, never.second, notSaved.first, notSaved.second);
        check(brief.first && saved.first, "a pack is installed and saved though something has its pack.json open for a moment");
        check(!never.first && never.second < 4. && !notSaved.first && notSaved.second < .5 && loadPack(installed, kept, error) && installPack(shared, folder / L"library", error) == installed,
              "held for good it is refused, not waited for for ever, and the pack is as it was");
    }
    std::filesystem::remove(home / L"motions" / L"b.motion", ignored);
    check(!exportPack(home, pack, folder / L"bad.fapspack", error) && !std::filesystem::exists(folder / L"bad.fapspack"), "a pack with a missing file does not export");
    {
        // A pack that tries to write outside its folder, and damaged packs.
        std::ifstream in(shared, std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(in)), {});
        auto evil = bytes;
        for (auto at = evil.find("motions/a.motion"); at != evil.npos; at = evil.find("motions/a.motion", at)) evil.replace(at, 16, "..\\..\\evil.asi.x");
        std::ofstream(folder / L"evil.fapspack", std::ios::binary) << evil;
        check(installPack(folder / L"evil.fapspack", folder / L"library2", error).empty(), "a pack cannot write outside its folder");
        auto damaged = bytes;
        damaged[damaged.find("content of a") + 3] ^= 1;
        std::ofstream(folder / L"damaged.fapspack", std::ios::binary) << damaged;
        check(installPack(folder / L"damaged.fapspack", folder / L"library3", error).empty(), "a damaged pack is refused");
        check(std::filesystem::is_empty(folder / L"library3", ignored), "and nothing of it is left in the library");
        {
            // Over the same pack in the library: that one stays what it was, as its pack.json is the last to go in.
            const auto there = installPack(shared, folder / L"library3", error);
            Pack mine, after;
            loadPack(there, mine, error);
            mine.about = "What it was";
            savePack(there, mine, error);
            check(installPack(folder / L"damaged.fapspack", folder / L"library3", error).empty() && loadPack(there, after, error) && after.about == "What it was",
                  "installed over the same pack, a damaged one leaves its pack.json as it was");
        }
        for (std::size_t cut = 0; cut < bytes.size(); cut += 37) {
            std::ofstream(folder / L"cut.fapspack", std::ios::binary | std::ios::trunc) << bytes.substr(0, cut);
            check(installPack(folder / L"cut.fapspack", folder / L"library4", error).empty(), "a truncated pack is refused");
        }
    }
    for (const auto* bad : {"../a.motion", "a/b.motion", "a.exe", "con.wav", "a.motion ", ".motion", "a:b.wav", ""})
        check(!safeFile(bad), "unsafe file names are refused");
    check(safeFile("My Song.mp3") && safeFile("walk_01.motion"), "ordinary file names are accepted");
    Pack odd;
    check(readPackText("{\"format\":1,\"clips\":[{\"motion\":\"a.motion\",\"start\":-5,\"length\":1e30,\"role\":99}],\"events\":[{\"section\":7}]}", odd, error) &&
        odd.clips[0].start == 0 && odd.clips[0].role == 0 && odd.events[0].section == -1 && odd.roles.size() == 1 && odd.tags.empty(),
        "odd values are put in range and old packs need no tags");
    check(readPackText(R"({"format":1,"tags":[" Turn ","turn",false," ","look, listen"]})", odd, error) &&
        odd.tags == std::vector<std::string>{"Turn", "look, listen"}, "tag arrays skip empty and invalid entries and preserve punctuation");
    {
        Pack legacy;
        const std::string about = "From the SexLab pack Duets. Tags: Dance, Slow, DANCE,";
        check(readPackText(R"({"format":1,"source":"SexLab","about":"From the SexLab pack Duets. Tags: Dance, Slow, DANCE,"})", legacy, error) &&
            legacy.about == about && legacy.tags == std::vector<std::string>{"Dance", "Slow"}, "old SexLab pack tags are recovered from the description");
        legacy.tags.clear();
        check(readPackText(packText(legacy), legacy, error) && legacy.about == about && legacy.tags.empty(),
            "clearing recovered tags keeps them empty on reload");
        check(readPackText(R"({"format":1,"source":"OStim","about":"From the OStim pack Duets. Tags: dance hand hold."})", legacy, error) &&
            legacy.tags.empty(), "old OStim tag boundaries are left in the description");
    }
    {
        Pack worded;
        check(readPackText("{\"format\":1,\"sections\":[{\"end\":1,\"mode\":\"loop\"},{\"end\":2,\"mode\":\"hold\",\"button\":\"Finish the dance\"}]}", worded, error) &&
              worded.buttonOf(worded.sections[0]) == "Next stage" && worded.buttonOf(worded.sections[1]) == "Finish the dance", "buttons say Next stage unless a section says otherwise");
        worded.button = "Continue";
        Pack again;
        check(readPackText(packText(worded), again, error) && again.buttonOf(again.sections[0]) == "Continue" && again.sections[0].button.empty() &&
              again.buttonOf(again.sections[1]) == "Finish the dance", "a pack's own wording is kept");
        again.button = "  ";
        again.tidy();
        check(again.button == "Next stage", "a pack's wording is never blank");
    }
    check(!readPackText("{\"format\":9}", odd, error) && !readPackText("[", odd, error), "unknown formats are refused");

    // The clock: once, loop until the button, hold, on.
    Timeline timeline;
    timeline.load(std::make_shared<const Pack>(pack));
    check(near(timeline.duration(), 6), "a scene lasts as long as its content");
    timeline.play();
    std::size_t fired = 0;
    const auto run = [&](double seconds) {
        bool wrapped = false, jumped = false;
        for (int i = 0; i < static_cast<int>(std::lround(seconds / .01)); ++i) {
            const auto step = timeline.advance(.01);
            fired += step.fired.size();
            wrapped |= step.wrapped;
            jumped |= step.jumped;
        }
        return std::pair{wrapped, jumped};
    };
    run(2.5);
    check(near(timeline.time(), 2.5, .011) && timeline.section() == 1 && timeline.waiting() && fired == 1, "time, sections and events advance");
    check(run(4).first && timeline.section() == 1 && near(timeline.time(), 2.5, .02), "a loop goes round until its button");
    timeline.trigger();
    check(timeline.pending() && !timeline.waiting(), "a button press is remembered");
    run(.01);
    check(fired == 2, "a section's action fires with its button");
    check(!run(1.5).second && timeline.section() == 2 && near(timeline.time(), 4.02, .03), "a finishing loop plays out, then moves on");
    run(3);
    check(near(timeline.time(), 5) && timeline.waiting(), "a hold keeps its last moment");
    timeline.trigger();
    check(run(.01).second && timeline.section() == 3 && near(timeline.time(), 5, .02), "a button can move on at once");
    run(2);
    check(timeline.finished() && !timeline.playing() && near(timeline.time(), 6), "a scene ends");
    timeline.seek(3.2);
    check(timeline.section() == 1 && !timeline.finished() && timeline.stateAt(3.2).size() == 1 && timeline.stateAt(1.).empty(), "scrubbing lands in the right section and state");
    timeline.play();
    timeline.follow(3.25);
    check(near(timeline.time(), 3.25), "the clock follows its leading sound");
    timeline.follow(9.);
    check(near(timeline.time(), 3.25), "but never jumps to it");
    {
        // A loop is seamless whatever the frame time: the time lost at the end is kept at the start.
        Timeline steady;
        steady.load(std::make_shared<const Pack>(pack));
        steady.seek(2.);
        steady.play();
        double total = 0;
        const double flowStart = steady.flow();
        double lastFlow = flowStart;
        bool flowsOn = true;
        for (int i = 0; i < 333; ++i) {
            steady.advance(.0171);
            total += .0171;
            flowsOn &= steady.flow() > lastFlow && steady.flow() - lastFlow < .0172;
            lastFlow = steady.flow();
        }
        check(near(steady.time(), 2. + std::fmod(total, 2.), 1e-6), "loops keep exact time");
        // What carries on from frame to frame (a body's simulation) must not see a loop going round as a jump back.
        check(flowsOn && near(steady.flow() - flowStart, total, 1e-6), "the clock as played runs on through loops");
        steady.seek(2.5);
        check(steady.flow() < lastFlow, "a seek moves the clock as played");
    }

    // Two characters read the same moment.
    const auto a = still(.8f, 4.f, 1.f), b = still(1.6f, 4.f, 2.f);
    const auto motion = [&](const std::string& name) { return name == "a.motion" ? a.get() : name == "b.motion" ? b.get() : nullptr; };
    for (const double t : {0.4, 1.7, 3.33}) {
        const auto lead = roleAt(pack, 0, t, motion), partner = roleAt(pack, 1, t, motion);
        check(lead.size() == 1 && partner.size() == 1 && lead[0].seconds == partner[0].seconds, "every character reads the same moment");
    }
    const auto join = roleAt(pack, 1, 4.1, motion);
    float total = 0;
    for (const auto& layer : join) total += layer.weight;
    check(join.size() == 2 && near(total, 1), "clips that meet blend without letting go of the body");
    RoleSample role;
    check(sampleRole(pack, 1, join, 1.f, motion, role) && near(role.sample.place[sPelvis][1], 1.25, 1e-3) && near(role.weight, 1), "motions of different sizes blend by leg length");
    check(near(role.x, .4) && near(role.z, -.9) && near(std::abs(role.yaw), 3.14159, 1e-3), "a role stands where the pack puts it");
    auto edge = roleAt(pack, 0, .05, motion);
    check(edge.size() == 1 && edge[0].weight < .2f, "the first clip eases in from the game");
    check(roleAt(pack, 0, 6., motion).size() == 1, "the last moment still shows its clip");
    // Stages whose times are kept to four decimals (a SexLab scene's 0.8333 s stages) leave a hairline gap between one
    // clip's end and the next one's start. Every moment in it still shows a clip, fully: with none, the character was
    // drawn in the game's own pose for a frame at every stage change.
    {
        Pack stages;
        stages.roles = {{"Lead"}};
        Clip first;
        first.role = 0;
        first.motion = "a.motion";
        first.start = .8333f;
        first.length = .8333f;
        Clip next = first;
        next.start = 1.6667f;
        stages.clips = {first, next};
        bool covered = true;
        for (const double t : {1.66660, 1.66662, 1.66665, 1.66668, 1.6667}) {
            float weight = 0.f;
            for (const auto& layer : roleAt(stages, 0, t, motion)) weight += layer.weight;
            if (!near(weight, 1., 1e-3)) {
                covered = false;
                std::printf("  at %.5f s the clips weigh %.3f\n", t, weight);
            }
        }
        check(covered, "a hairline gap between two stages' clips still shows the body in a clip");
    }
    // The same hair the other way round, one clip running a few milliseconds into the next: they meet, and the next takes
    // over by its own blend. Crossed over their overlap they changed places within one frame, which is a cut.
    {
        for (const float over : {0.f, .0004f, .002f, .005f, .0167f, .0195f, .05f}) {
            for (const bool backwards : {false, true}) {
                Pack stages;
                stages.roles = {{"Lead"}};
                Clip first;
                first.role = 0;
                first.motion = "a.motion";
                first.length = 2.f;
                first.loop = true;
                Clip next = first;
                next.motion = "b.motion";
                next.start = 2.f - over;
                next.blendIn = .25f;
                if (backwards) stages.clips = {next, first};
                else stages.clips = {first, next};
                float steepest = 0.f, before = 0.f, uneven = 0.f;
                for (double t = 1.9; t < 2.4; t += 1. / 120.) {
                    float all = 0.f, of = 0.f;
                    for (const auto& layer : roleAt(stages, 0, t, motion)) {
                        all += layer.weight;
                        if (layer.clip->motion == "b.motion") of += layer.weight;
                    }
                    uneven = (std::max)(uneven, std::abs(all - 1.f));
                    steepest = (std::max)(steepest, of - before);
                    before = of;
                }
                const bool meets = over < .02f;
                if (!(uneven < 1e-3f) || (steepest < .1f) != meets)
                    std::printf("  %.1f ms over: the next comes in by up to %.2f a frame, all weights %.3f off one\n", over * 1000.f, steepest, uneven);
                check(uneven < 1e-3f, "the body is never let go of between clips that run into each other");
                check((steepest < .1f) == meets, "clips over by a hair meet, and the next takes over by its own blend; over by more, they cross over their overlap");
            }
        }
    }

    // With another lying under both, the one that runs a hair into the next is only gone, and the next comes over the one
    // under them from nothing; it had the body to itself for that hair.
    {
        Pack three;
        three.roles = {{"Lead"}};
        Clip under;
        under.role = 0;
        under.motion = "a.motion";
        under.length = 6.f;
        under.loop = true;
        Clip first = under, next = under;
        first.start = 1.f;
        first.length = 1.015f;
        next.motion = "b.motion";
        next.start = 2.f;
        next.length = 4.f;
        three.clips = {under, first, next};
        const auto layers = roleAt(three, 0, 2.008, motion);
        check(layers.size() == 2 && layers[1].clip->motion == "b.motion" && layers[1].weight < .01f && near(layers[0].weight + layers[1].weight, 1.), "over a clip under them both the next comes in from nothing");
    }

    // A stage change between poses nearly half a turn apart (a kiss into all fours): the crossfade turns the body one way
    // round, steadily, while the new clip moves. Decided frame by frame, the way round flipped as the new clip's turn
    // crossed half a turn from the old one, and the body shook by up to half a metre a frame for the whole crossfade.
    {
        const auto turning = [](float degrees, float wobble) {
            auto m = std::make_shared<Motion>();
            m->fps = 30.f;
            m->frames = 61;
            m->column.fill(-1);
            m->has[sPelvis] = true;
            m->column[sPelvis] = 0;
            m->columns = 1;
            for (unsigned f = 0; f < m->frames; ++f) {
                // About the vertical, with a slow sway of `wobble` degrees either way.
                const float a = (degrees + wobble * std::sin(f / 30.f * 6.2831853f / .4f)) * .0087266463f;  // half, in radians
                m->turns.push_back({0, std::sin(a), 0, std::cos(a)});
                for (int slot = 0; slot < sFingers; ++slot) m->places.push_back({0.f, 1.f, 0.f});
            }
            return m;
        };
        const auto stand = turning(0.f, 0.f), round = turning(180.f, 8.f);
        const auto source = [&](const std::string& name) { return name == "stand.motion" ? stand.get() : name == "round.motion" ? round.get() : nullptr; };
        Pack change;
        change.roles = {{"Lead"}};
        Clip first;
        first.role = 0;
        first.motion = "stand.motion";
        first.start = 0;
        first.length = 2;
        Clip second = first;
        second.motion = "round.motion";
        second.start = 2;
        second.blendIn = .5f;
        change.clips = {first, second};
        float worst = 0.f;
        Quat last{};
        bool have = false;
        for (double t = 1.9; t < 2.7; t += 1. / 150.) {
            RoleSample now;
            if (!sampleRole(change, 0, roleAt(change, 0, t, source), 1.f, source, now)) continue;
            const auto& q = now.sample.turn[sPelvis];
            if (have) {
                const float d = std::abs(q[0] * last[0] + q[1] * last[1] + q[2] * last[2] + q[3] * last[3]);
                worst = (std::max)(worst, 2.f * std::acos((std::min)(1.f, d)) * 57.29578f);
            }
            last = q;
            have = true;
        }
        std::printf("crossfade half a turn round: the body turns at most %.1f deg a frame (at 150 a second)\n", worst);
        check(have && worst < 8.f, "a crossfade between poses half a turn apart turns the body steadily one way");
    }

    // Stages that loop until Next stage, one clip each (as a SexLab scene imports): entering a stage blends, but a lap
    // carries straight on from its own end - the body never eases back to the game's pose, or to the stage before, at
    // every lap.
    {
        Pack staged;
        staged.roles = {{"A"}};
        Clip first, second;
        first.motion = second.motion = "a.motion";
        first.start = 0.f;
        first.length = 1.f;
        second.start = 1.f;
        second.length = 1.f;
        staged.clips = {first, second};
        Section one, two;
        one.start = 0.f;
        one.end = 1.f;
        two.start = 1.f;
        two.end = 2.f;
        one.mode = two.mode = Section::Mode::loop;
        staged.sections = {one, two};
        Timeline clock;
        clock.load(std::make_shared<const Pack>(staged));
        clock.play();
        const auto weightAt = [&](double t) {
            const auto lap = clock.lap();
            float held = 0.f;
            const auto layers = roleAt(staged, 0, t, motion, &lap);
            for (const auto& layer : layers) if (layer.clip == &staged.clips[1] || (layers.size() == 1 && layer.clip == &staged.clips[0])) held = layer.weight;
            return std::pair{held, layers.size()};
        };
        check(!clock.lap().lapped && clock.lap().wraps && weightAt(.05).first < .2f, "entering the first stage eases in from the game");
        for (int i = 0; i < 110; ++i) clock.advance(.01);
        check(clock.lap().lapped && near(clock.time(), .1, .02), "a stage that went round knows it");
        check(near(weightAt(.05).first, 1.f) && weightAt(.05).second == 1, "a lap of the first stage holds the body from its start");
        clock.trigger();
        for (int i = 0; i < 95; ++i) clock.advance(.01);
        check(clock.section() == 1 && !clock.lap().lapped && weightAt(1.05).second == 2, "entering the next stage blends from the stage before");
        for (int i = 0; i < 100; ++i) clock.advance(.01);
        check(clock.section() == 1 && clock.lap().lapped && weightAt(1.05).second == 1 && near(weightAt(1.05).first, 1.f),
              "a lap of a later stage does not blend from the stage before again");
        check(near(weightAt(1.97).first, 1.f), "the last stage keeps hold of the body at its end while it goes round");
        clock.trigger();
        check(!clock.lap().wraps && weightAt(1.97).first < .5f, "and lets go at its end once it is finishing");
    }

    {
        auto moved = still(1.f, 1.f, 1.f);
        for (unsigned frame = 0; frame < moved->frames; ++frame) {
            const auto along = static_cast<float>(frame) / (moved->frames - 1);
            moved->places[std::size_t(frame) * sFingers + sPelvis][1] += along;
            moved->turns[frame] = {std::sin(along * .5f), 0.f, 0.f, std::cos(along * .5f)};
        }
        Pack loops;
        loops.roles = {{"Lead"}};
        Clip looping;
        looping.motion = "moving.motion";
        looping.length = 4.f;
        looping.in = .25f;
        looping.speed = .5f;
        looping.loop = looping.inPlace = true;
        looping.blendIn = looping.blendOut = 0.f;
        loops.clips = {looping};
        const auto source = [&](const std::string&) { return moved.get(); };
        const auto poseAt = [&](double time, const Lap* lap = nullptr) {
            RoleSample pose;
            check(sampleRole(loops, 0, roleAt(loops, 0, time, source, lap), 1.f, source, pose), "loop has a body to sample");
            return pose.sample;
        };
        check(near(poseAt(1.5).place[sPelvis][1], 1.f), "an unsmoothed loop keeps the authored cut");
        loops.clips[0].loopBlend = .20f;
        const auto before = poseAt(1.4999), after = poseAt(1.5);
        check(near(before.place[sPelvis][1], after.place[sPelvis][1]) &&
              near(before.turn[sPelvis][0], after.turn[sPelvis][0]), "source wrap holds the outgoing joint positions and rotations");
        check(near(after.place[sPelvis][0], 0.f) && near(poseAt(1.7).place[sPelvis][1], 1.1f),
              "smoothing keeps in-place travel and gets back to the unshifted source clock");
        const Lap first{0.f, .8f, false, true}, returning{0.f, .8f, true, true};
        const auto end = poseAt(.7999, &first), start = poseAt(0., &returning);
        check(near(end.place[sPelvis][1], start.place[sPelvis][1]) && near(end.turn[sPelvis][0], start.turn[sPelvis][0]) &&
              near(poseAt(0., &first).place[sPelvis][1], 1.25f), "a stage wrap blends from its own end, only after the first lap");

        Pack repeating = loops;
        repeating.repeat = true;
        repeating.clips[0].length = .8f;
        Timeline clock;
        clock.load(std::make_shared<const Pack>(repeating));
        clock.play();
        check(!clock.lap().packWrapped, "a pack plays its opening normally");
        clock.advance(.5);
        clock.advance(.31);
        const auto rewind = clock.lap();
        RoleSample whole;
        check(rewind.packWrapped && sampleRole(repeating, 0, roleAt(repeating, 0, 0., source, &rewind), 1.f, source, whole) &&
              near(whole.sample.place[sPelvis][1], end.place[sPelvis][1]), "a whole-pack wrap blends a clip spanning the pack");
        clock.seek(0.);
        check(!clock.lap().packWrapped, "seeking to the start previews the first lap");

        Clip earlier = loops.clips[0];
        earlier.start = .4f;
        loops.clips.push_back(earlier);
        const auto overlapping = roleAt(loops, 0, 0., source, &returning);
        check(overlapping.size() == 1 && overlapping[0].outgoingWeight == 0.f,
              "a stage passes through the existing blend when a second body clip plays at one edge");

        auto overlay = std::make_shared<Motion>(*moved);
        overlay->overlay[sHead] = true;
        earlier.motion = "overlay.motion";
        earlier.start = 0.f;
        earlier.length = .8f;
        earlier.blendIn = earlier.blendOut = .25f;
        loops.clips[1] = earlier;
        const auto withOverlay = [&](const std::string& name) { return name == earlier.motion ? overlay.get() : moved.get(); };
        const auto overlayStart = roleAt(loops, 0, 0., withOverlay, &returning);
        const auto overlayEnd = roleAt(loops, 0, .7999, withOverlay, &first);
        const auto fullOverlay = [](const RoleLayer& layer) { return layer.overlay && near(layer.weight, 1.f); };
        check(std::any_of(overlayStart.begin(), overlayStart.end(), fullOverlay) &&
              std::any_of(overlayEnd.begin(), overlayEnd.end(), fullOverlay), "a polished overlay keeps its weight across the stage wrap");

        loops.clips[0].length = 1.5f;
        loops.clips[0].holdLast = true;
        Clip next = looping;
        next.start = 1.5f;
        next.blendIn = .2f;
        next.in = 0.f;
        loops.clips[1] = next;
        const auto cut = roleAt(loops, 0, 1.55, source);
        check(cut.size() == 2 && cut[0].frozen && near(cut[0].seconds, moved->duration()),
              "an end-to-end cut can hold the outgoing pose even when its source ends exactly at a wrap");
        Pack saved;
        check(readPackText(packText(loops), saved, error) && saved.clips.size() == 2 && near(saved.clips[0].loopBlend, .20f) &&
              saved.clips[0].holdLast && !saved.clips[1].holdLast, "polish controls save in the existing clip format");
    }

    std::filesystem::remove_all(folder, ignored);
    // The leading sound moves the clock over an action, back and forth: it runs once.
    {
        Pack nudged;
        nudged.roles = {{"A"}};
        nudged.sounds = {{"a.wav", "a", 0, 10}};
        nudged.events = {{0, 1.f, -1, "test.once", "", "", "", true}, {0, 2.f, -1, "test.twice", "", "", "", true}};
        Timeline t;
        t.load(std::make_shared<const Pack>(nudged));
        t.play();
        int once = 0, second = 0;
        const auto step = [&](double seconds) {
            for (const auto* event : t.advance(seconds).fired) ++(event->action == "test.once" ? once : second);
        };
        step(.5);
        step(.45);
        step(.06);   // 1.01: over it
        t.follow(.95);
        step(.1);    // over it again
        check(once == 1, "a clock nudged back does not repeat an action");
        t.follow(1.2);
        step(.4);
        step(.35);   // 1.95
        t.follow(2.1);
        step(.01);
        check(second == 1, "a clock nudged forward does not skip an action");
        t.seek(.9);
        t.play();
        step(.2);
        check(once == 2, "scrubbing back plays it again");
    }
    // A stage's speed and curve: kept in the pack, and the clock runs at it.
    {
        Pack paced;
        paced.sections = {{"Slow", 0, 4, Section::Mode::once}, {"Fast", 4, 8, Section::Mode::once}};
        paced.sections[0].speed = .5f;
        paced.sections[1].curve = Section::presets()[3].keys;
        paced.tidy();
        Pack back;
        std::string why;
        check(readPackText(packText(paced), back, why) && back.sections[0].speed == .5f && back.sections[1].curve.size() == 3 &&
              near(back.sections[1].curve[1].speed, 1.3, 1e-3), "a stage's speed and curve are kept");
        check(near(back.sections[1].speedAt(0.f), .75, 1e-3) && near(back.sections[1].speedAt(.5f), 1.3, 1e-3) &&
              back.sections[1].speedAt(.25f) > .75f && back.sections[1].speedAt(.25f) < 1.3f, "a curve passes through its keys and between them");
        Timeline t;
        t.load(std::make_shared<const Pack>(back));
        t.play();
        for (int i = 0; i < 100; ++i) t.advance(.01);
        std::printf("half speed: 1 s of real time is %.3f s of the scene\n", t.time());
        check(near(t.time(), .5, .01), "a half-speed stage plays at half speed");
        for (int i = 0; i < 1000 && t.section() == 0; ++i) t.advance(.01);
        double real = 0.;
        while (t.section() == 1 && !t.finished() && real < 20.) {
            t.advance(.01);
            real += .01;
        }
        std::printf("the swelling stage's 4 s took %.2f s\n", real);
        check(real > 3.2 && real < 4.8, "a curved stage takes the time its curve gives");
    }
    // Expressions: kept in the pack, and their strength through their fades.
    {
        Pack faced;
        faced.roles = {{"One"}, {"Two"}};
        Expression smile;
        smile.role = 1;
        smile.face = "happy";
        smile.start = 1.f;
        smile.length = 4.f;
        smile.strength = .6f;
        smile.fadeIn = 1.f;
        smile.fadeOut = 2.f;
        smile.easeIn = Expression::Ease::linear;
        smile.easeOut = Expression::Ease::easeOut;
        smile.play = true;
        Expression mouth = smile;
        mouth.face = "mouth open";
        mouth.easeIn = Expression::Ease::sharp;
        faced.expressions = {smile, mouth};
        Expression odd;
        odd.face = "no such face";
        odd.strength = 7.f;
        faced.expressions.push_back(odd);
        faced.tidy();
        check(faced.expressions[2].face == "happy" && faced.expressions[2].strength == 1.f, "an unknown face or strength is put right");
        Pack back;
        std::string why;
        check(readPackText(packText(faced), back, why) && back.expressions.size() == 3 && back.expressions[0].role == 1 &&
              back.expressions[0].face == "happy" && back.expressions[1].face == "mouth open" && back.expressions[0].play &&
              back.expressions[1].easeIn == Expression::Ease::sharp && back.expressions[0].easeOut == Expression::Ease::easeOut &&
              near(back.expressions[0].fadeOut, 2., 1e-4) && packText(back) == packText(faced), "expressions are kept");
        const auto& e = back.expressions[0];
        check(e.weightAt(.5f) == 0.f && near(e.weightAt(1.5f), .3, 1e-3) && near(e.weightAt(2.5f), .6, 1e-3) && e.weightAt(5.5f) == 0.f &&
              e.weightAt(4.f) > 0.f && e.weightAt(4.f) < .6f, "an expression fades in and out at its strength");
        check(near(back.duration(), 5., 1e-4), "an expression counts toward the pack's length");

        // The part of the face an expression keeps to: kept, and only written when it keeps to one.
        check(packText(faced).find("\"part\"") == std::string::npos, "a whole face is written as before");
        Pack parted = faced;
        parted.expressions[0].part = "mouth";
        parted.expressions[1].part = "brows";  // the mouth open is always the mouth
        parted.expressions[2].part = "nose";
        parted.tidy();
        check(parted.expressions[0].part == "mouth" && parted.expressions[1].part.empty() && parted.expressions[2].part.empty(),
              "an unknown part, or a part of the mouth open, is the whole face");
        Pack partBack;
        check(readPackText(packText(parted), partBack, why) && partBack.expressions[0].part == "mouth" &&
              packText(partBack) == packText(parted), "the part of the face an expression keeps to is kept");
    }
    // Screen effects.
    {
        check(effectCount() == 12 && effectIndex("fade") == 0 && effectIndex("bars") == 11 && effectIndex("nothing") < 0,
              "the kinds of screen effect");
        bool known = true;
        for (const auto& preset : effectPresets()) known &= effectIndex(preset.effect.kind) >= 0;
        check(known && effectPresets().size() >= 16, "every ready-made effect is of a known kind");
        Pack odd;
        odd.roles.resize(2);
        Effect wild;
        wild.kind = "sparkles";
        wild.amount = 9.f;
        wild.colour = {2.f, -1.f, .5f};
        wild.role = 7;
        wild.spot = "elbow of the soul";
        odd.effects = {wild};
        odd.tidy();
        const auto& tidied = odd.effects[0];
        check(tidied.kind == "fade" && tidied.amount == 1.f && tidied.colour[0] == 1.f && tidied.colour[1] == 0.f && tidied.role == 1 &&
              tidied.spot == "head", "an effect read from anywhere is put in range");
        // Put together: two half fades lay one over the other; colour strength multiplies; the stronger focus holds.
        ScreenLook look;
        check(!look.any(), "no effects, no change");
        Effect black;
        black.amount = .5f;
        Effect white = black;
        white.colour = {1, 1, 1};
        addEffect(look, black, 1.f);
        addEffect(look, white, 1.f);
        check(near(look.fade, .75, 1e-5) && near(look.fadeColour[0], 2. / 3., 1e-4), "fades lay one over the other");
        Effect vivid;
        vivid.kind = "saturation";
        vivid.amount = 2.f;
        addEffect(look, vivid, .5f);
        addEffect(look, vivid, 1.f);
        check(near(look.saturation, 3., 1e-5), "colour strength multiplies, by how far each is on");
        Effect soft, sharp;
        soft.kind = sharp.kind = "focus";
        soft.amount = 1.f;
        sharp.amount = 3.f;
        sharp.role = 1;
        sharp.spot = "r_hand";
        addEffect(look, soft, 1.f);
        addEffect(look, sharp, 1.f);
        check(look.focusRole == 1 && look.focusSpot == "r_hand" && near(look.focusBlur, .03, 1e-6) && look.any(), "the stronger focus holds");
        Effect flash;
        flash.colour = {1, 1, 1};
        flash.length = .4f;
        check(effectName(flash) == "Flash white" && effectName(Effect{}) == "Fade to black" && effectName(vivid) == "More colour",
              "effects are named by what they do");
        Effect timed;
        timed.start = 1.f;
        timed.length = 2.f;
        timed.fadeIn = timed.fadeOut = .5f;
        check(timed.weightAt(.9f) == 0.f && near(timed.weightAt(1.25f), .5, 1e-4) && timed.weightAt(2.f) == 1.f &&
              near(timed.weightAt(2.75f), .5, 1e-4) && timed.weightAt(3.1f) == 0.f, "an effect fades in and out within its block");
    }
    // Carried objects moved and turned as they are seen.
    {
        using namespace DirectX;
        const auto q = [](float yaw, float pitch, float roll) {
            XMFLOAT4 t;
            XMStoreFloat4(&t, XMQuaternionRotationRollPitchYaw(XMConvertToRadians(pitch), XMConvertToRadians(yaw), XMConvertToRadians(roll)));
            return std::array<float, 4>{t.x, t.y, t.z, t.w};
        };
        bool kept = true;
        for (const auto& [yaw, pitch, roll] : std::vector<std::array<float, 3>>{{0, 0, 0}, {30, 20, -45}, {-120, 70, 160}, {179, -60, 10}, {45, -89, 0}}) {
            const auto angles = yawPitchRoll(q(yaw, pitch, roll));
            kept &= near(angles[0], yaw, .01) && near(angles[1], pitch, .01) && near(angles[2], roll, .01);
        }
        check(kept, "a turn comes apart into the yaw, pitch and roll it was made of");
        // A part turned a quarter about the up axis and tipped: a move along the world's x lands along x in the world.
        const auto part = q(90.f, 30.f, 0.f);
        Attachment nudged;
        nudged.x = .1f;
        nudged.yaw = 20.f;
        nudged.pitch = 10.f;
        const auto partTurn = XMVectorSet(part[0], part[1], part[2], part[3]);
        const auto worldOf = [&](const Attachment& x) { return XMVector3Rotate(XMVectorSet(x.x, x.y, x.z, 0), partTurn); };
        const auto before = worldOf(nudged);
        nudgeAttachment(nudged, part, {.05f, 0.f, 0.f}, {0, 0, 0, 1});
        const auto moved = worldOf(nudged) - before;
        check(near(XMVectorGetX(moved), .05, 1e-4) && near(XMVectorGetY(moved), 0, 1e-4) && near(XMVectorGetZ(moved), 0, 1e-4) &&
              near(nudged.yaw, 20, 1e-3) && near(nudged.pitch, 10, 1e-3), "a move as seen goes that way in the world, whatever the part's turn");
        // Turned a quarter about the world's up: the object's own forward, in the world, turns with it.
        const auto ownWorld = [&](const Attachment& x) {
            const auto own = XMQuaternionRotationRollPitchYaw(XMConvertToRadians(x.pitch), XMConvertToRadians(x.yaw), XMConvertToRadians(x.roll));
            return XMVector3Rotate(XMVectorSet(0, 0, 1, 0), XMQuaternionMultiply(own, partTurn));
        };
        const auto facing = ownWorld(nudged);
        const auto spin = turnTowards({0, 0, 1}, {1, 0, 0}, 90.f);
        nudgeAttachment(nudged, part, {0, 0, 0}, spin);
        const auto spun = XMVector3Rotate(facing, XMVectorSet(spin[0], spin[1], spin[2], spin[3]));
        check(XMVectorGetX(XMVector3Length(ownWorld(nudged) - spun)) < 1e-4f, "a turn as seen turns it that way in the world");
        const auto toward = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), XMVectorSet(spin[0], spin[1], spin[2], spin[3]));
        check(XMVectorGetX(toward) > .999f, "turning from one direction toward another moves the first onto the second");
        // A joint posed at twice its size: drawn twice as big, the joint below it where its turn alone puts it.
        const std::vector<int> parents{-1, 0, 1};
        std::vector<Matrix> locals(3);
        for (auto& m : locals) {
            m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            m[13] = .5f;  // half a metre up from its parent
        }
        std::vector<RigidJoint> joints{{1, {0, 0, 0, 1}, false, {}, 2.f}};
        std::vector<bool> changed;
        auto posed = locals;
        check(poseRigidly(parents, posed, joints, 1.f, changed), "a joint is posed at a size");
        XMMATRIX model[3];
        for (int i = 0; i < 3; ++i) {
            const auto local = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(posed[static_cast<std::size_t>(i)].data()));
            model[i] = i ? local * model[i - 1] : local;
        }
        const float grown = XMVectorGetX(XMVector3Length(model[1].r[0])), below = XMVectorGetX(XMVector3Length(model[2].r[0]));
        check(near(grown, 2., 1e-4) && near(below, 1., 1e-4) && near(XMVectorGetY(model[2].r[3]), 1.5, 1e-4),
              "it is drawn twice as big and the joint below keeps its own size and place");
    }
    // Whose part is whose, and who is cast in it.
    {
        check(sexInName("Male 1") == "male" && sexInName("Female 2") == "female", "SexLab's and OStim's part names say whose they are");
        check(sexInName("1 Holding hands - her") == "female" && sexInName("Kiss - him") == "male", "a clip named for her or him says so");
        check(sexInName("Character 1").empty() && sexInName("Mother").empty() && sexInName("Shepherd").empty() && sexInName("Human").empty(),
              "words that only contain her or man say nothing");
        check(sexInName("him and her").empty(), "a name that says both says nothing");
        check(bodySex("character/model/1_pc/1_phm/phm_01.pab") == "male" && bodySex("character/model/1_pc/2_phw/phw_01.pab") == "female",
              "the game's man's and woman's bodies are told apart");
        check(bodySex("character/model/1_pc/19_ppdm/ppdm_01.pab") == "male" && bodySex("character\\model\\1_pc\\20_ppdw\\PPDW_01.pab") == "female" && std::string(skeletonSex("ppdm")) == "male",
              "so are those of a people whose name takes two letters");
        check(bodySex("character/model/1_pc/9_xyz/monster.pab").empty() && bodySex("cd_m0071_00_lamia.pab").empty() && bodySex("team_01.pab").empty() && bodySex("ppdm").empty() && bodySex("").empty(), "other models say nothing");

        Pack duet;
        duet.roles = {{"Character 1"}, {"Character 2"}};
        duet.clips.resize(4);
        duet.clips[0].role = 0, duet.clips[0].name = "1 Holding hands - her";
        duet.clips[1].role = 1, duet.clips[1].name = "1 Holding hands - him";
        duet.clips[2].role = 0, duet.clips[2].name = "Kiss";
        duet.clips[2].motion = "3 Kiss - her.motion";
        duet.clips[3].role = 1, duet.clips[3].name = "Doggy";
        check(roleSex(duet, 0) == "female" && roleSex(duet, 1) == "male", "a part's clips say whose it is");
        duet.roles[1].sex = "female";
        check(roleSex(duet, 1) == "female", "what the pack says wins over its clips");
        duet.roles[1].sex.clear();
        {
            Pack round;
            std::string why;
            round.roles = {{"Him"}, {"Character 2"}};
            round.roles[1].sex = "female";
            check(readPackText(packText(round), round, why) && round.roles[1].sex == "female" && round.roles[0].sex.empty(), "a part's sex is kept in the pack");
        }

        // The player (a man) and a woman nearby, in a pack whose first part is hers: he takes his.
        std::vector<int> cast(2, -1);
        fillParts(duet, {{"male", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 1 && cast[1] == 0, "the player is cast in the part made for him, not the first");
        // Damiane plays: she takes hers, the man nearby his.
        cast.assign(2, -1);
        fillParts(duet, {{"female", true}, {"male", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "a woman player is cast in her part");
        // Two women: nobody is left out for being a woman; the player still comes first.
        cast.assign(2, -1);
        fillParts(duet, {{"female", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "two women still fill both parts");
        // Nothing known of anyone: the player first, as before.
        cast.assign(2, -1);
        fillParts(duet, {{"", true}, {"", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "unknown bodies are cast in order");
        // A pack that says nothing: the player first, as before.
        Pack plain;
        plain.roles = {{"Character 1"}, {"Character 2"}};
        cast.assign(2, -1);
        fillParts(plain, {{"male", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "a pack that says nothing casts in order");
        // Someone's body becomes known after they were cast: the parts filled turn the right way round.
        cast = {0, 1};
        fillParts(duet, {{"male", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 1 && cast[1] == 0, "parts cast before the bodies were known are swapped once they are");
        // ...but not a part chosen by hand.
        cast = {0, 1};
        fillParts(duet, {{"male", true}, {"female", true}}, cast, {true, false});
        check(cast[0] == 0 && cast[1] == 1, "a part chosen by hand keeps whoever was chosen");
        // Someone far off is not cast unasked; a gap is filled by whoever suits it next.
        cast.assign(2, -1);
        fillParts(duet, {{"male", true}, {"female", false}, {"female", true}}, cast, {false, false});
        check(cast[0] == 2 && cast[1] == 0, "only people close by are cast unasked");
        // A body-swapped player (a man drawn with a woman's body) is a woman to the cast.
        cast.assign(2, -1);
        fillParts(duet, {{"female", true}, {"", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "the player's drawn body decides, whoever they play");
        // A player who plays the man, a man nearest and a woman a step farther: she takes the woman's part, not him.
        cast.assign(2, -1);
        fillParts(duet, {{"male", true}, {"male", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 2 && cast[1] == 0, "a woman close by takes the woman's part before a nearer man");
        // ...and someone whose body is not known yet suits it too.
        cast.assign(2, -1);
        fillParts(duet, {{"male", true}, {"male", true}, {"", true}}, cast, {false, false});
        check(cast[0] == 2 && cast[1] == 0, "an unknown body takes an open part before someone it does not suit");
        // With nobody else close by, the nearer man still fills it.
        cast.assign(2, -1);
        fillParts(duet, {{"male", true}, {"male", true}, {"female", false}}, cast, {false, false});
        check(cast[0] == 1 && cast[1] == 0, "with nobody suited close by, the nearest fills the part");
        // The player is never passed over, even for a part not made for them.
        cast.assign(2, -1);
        Pack women;
        women.roles = {{"Female 1"}, {"Female 2"}};
        fillParts(women, {{"male", true}, {"female", true}, {"female", true}}, cast, {false, false});
        check(cast[0] == 0 && cast[1] == 1, "the player is cast first even in a part not made for them");
    }

    // Sounds with lap patterns: a pattern longer than one time round a looping stage, as imported Skyrim scenes lay their
    // sounds out (Every N laps, on lap `phase` of them).
    {
        std::string why;
        const auto lapsOf = [](const Sound& s, int count) {
            std::vector<int> on;
            for (int lap = 0; lap < count; ++lap)
                if (s.playsOnLap(lap)) on.push_back(lap);
            return on;
        };
        Sound always, firstOnly, third;
        firstOnly.every = 0;
        third.every = 3;
        third.phase = 2;
        check(lapsOf(always, 5) == std::vector<int>{0, 1, 2, 3, 4}, "a sound plays on every lap unless told otherwise");
        check(lapsOf(firstOnly, 5) == std::vector<int>{0}, "Every 0 plays on the first lap only");
        check(lapsOf(third, 9) == std::vector<int>{2, 5, 8}, "Every 3 from lap 2 plays on laps 2, 5 and 8");
        Sound wild;
        wild.every = -7;
        wild.phase = 40;
        check(lapsOf(wild, 4) == std::vector<int>{0} && firstOnly.playsOnLap(-3), "counts not tidied yet never divide by nothing");
        wild.every = 4;
        check(lapsOf(wild, 200).empty(), "a lap past the pattern's length is never due");
        // Laps sat out first: none before lap `after`, and the pattern still counted from the section's first lap.
        Sound fromSecond, thirdLater = third, firstSatOut = firstOnly;
        fromSecond.after = 1;
        thirdLater.after = 3;
        firstSatOut.after = 1;
        check(always.after == 0 && lapsOf(fromSecond, 4) == std::vector<int>{1, 2, 3}, "a sound sits out no laps unless told; told one, it plays from the second");
        check(lapsOf(thirdLater, 12) == std::vector<int>{5, 8, 11}, "sitting laps out does not move its pattern: Every 3 from lap 2, after 3, plays on 5, 8 and 11");
        check(lapsOf(firstSatOut, 4).empty() && !fromSecond.playsOnLap(-1), "a first-lap sound that sits out the first lap never plays");

        // Written only where it differs; format 2 only for a pack that has a pattern.
        Pack flat;
        flat.id = "lap-pattern-test";
        flat.name = "Laps";
        flat.sounds.push_back({"hit.wav", "Hit", 1.f, .5f});
        flat.tidy();
        const auto flatText = packText(flat);
        check(flatText.rfind("{\n  \"format\": 1,", 0) == 0 && flatText.find("\"every\"") == std::string::npos &&
              flatText.find("\"phase\"") == std::string::npos && flatText.find("\"after\"") == std::string::npos,
              "sounds without a pattern are written as before, as format 1");
        Pack patterned = flat;
        patterned.sounds.push_back(flat.sounds[0]);
        patterned.sounds.push_back(flat.sounds[0]);
        patterned.sounds[1].every = 4;
        patterned.sounds[1].phase = 3;
        patterned.sounds[2].every = 0;
        patterned.tidy();
        const auto patternText = packText(patterned);
        std::size_t everyKeys = 0;
        for (auto at = patternText.find("\"every\""); at != std::string::npos; at = patternText.find("\"every\"", at + 1)) ++everyKeys;
        check(patternText.rfind("{\n  \"format\": 2,", 0) == 0 && everyKeys == 2 && patternText.find("\"every\": 4, \"phase\": 3}") != std::string::npos &&
              patternText.find("\"every\": 0}") != std::string::npos, "a pack with a lap pattern is format 2, and only patterns are written");
        Pack patternBack;
        check(readPackText(patternText, patternBack, why) && patternBack.sounds.size() == 3 && patternBack.sounds[0].every == 1 &&
              patternBack.sounds[0].phase == 0 && patternBack.sounds[1].every == 4 && patternBack.sounds[1].phase == 3 &&
              patternBack.sounds[2].every == 0 && patternBack.sounds[2].phase == 0 && packText(patternBack) == patternText,
              "lap patterns read back the same");
        {
            // Saved, shared and installed, the patterns come along.
            const auto lapRoot = std::filesystem::temp_directory_path() / L"faps-pack-test-laps";
            std::filesystem::remove_all(lapRoot, ignored);
            Pack loaded, installedLaps;
            const bool saved = savePack(lapRoot / L"mine", patterned, why) && loadPack(lapRoot / L"mine", loaded, why);
            std::ofstream(lapRoot / L"mine" / L"sounds" / L"hit.wav", std::ios::binary) << "RIFF";
            const bool shares = exportPack(lapRoot / L"mine", patterned, lapRoot / L"laps.fapspack", why);
            const auto landed = installPack(lapRoot / L"laps.fapspack", lapRoot / L"library", why);
            check(saved && packText(loaded) == patternText && shares && !landed.empty() && loadPack(landed, installedLaps, why) &&
                  packText(installedLaps) == patternText, "lap patterns are saved, exported and installed with the pack");
            std::filesystem::remove_all(lapRoot, ignored);
        }
        patternBack.sounds[1].every = 1;
        patternBack.sounds[1].phase = 0;
        patternBack.sounds[2].every = 1;
        check(packText(patternBack).rfind("{\n  \"format\": 1,", 0) == 0, "a pack whose patterns are all taken off is format 1 again");
        check(readPackText(R"({"format":2,"sounds":[{"file":"a.wav","every":3,"phase":1},{"file":"b.wav"}]})", patternBack, why) &&
              patternBack.sounds.size() == 2 && patternBack.sounds[0].every == 3 && patternBack.sounds[0].phase == 1 &&
              patternBack.sounds[1].every == 1 && patternBack.sounds[1].phase == 0, "format 2 packs are read");
        check(readPackText(R"({"format":1,"sounds":[{"file":"a.wav","every":2,"phase":1}]})", patternBack, why) &&
              patternBack.sounds[0].every == 2 && patternBack.sounds[0].phase == 1, "a hand-written format 1 pack may use patterns too");
        for (const char* text : {R"({"format":3,"sounds":[]})", R"({"format":0})", R"({"sounds":[]})", R"({"format":"2"})", R"({"format":2.6})"}) {
            why.clear();
            check(!readPackText(text, patternBack, why) && why == "This pack needs a newer FAPS.", "other formats are refused as needing a newer F.A.P.S");
        }
        check(patternBack.sounds.size() == 1 && patternBack.sounds[0].every == 2, "a refused pack leaves the one read before alone");

        // Out of range in a file: put in range by tidy.
        check(readPackText(R"({"format":2,"sounds":[{"file":"a.wav","every":-5,"phase":3},{"file":"a.wav","every":1e30,"phase":-9},)"
                           R"({"file":"a.wav","every":4,"phase":9},{"file":"a.wav","every":1,"phase":2},{"file":"a.wav","every":2.6,"phase":"x"},)"
                           R"({"file":"a.wav","every":true,"phase":null},{"file":"a.wav","every":64,"phase":1e30}]})", patternBack, why) &&
              patternBack.sounds.size() == 7 &&
              patternBack.sounds[0].every == 0 && patternBack.sounds[0].phase == 0 &&
              patternBack.sounds[1].every == 64 && patternBack.sounds[1].phase == 0 &&
              patternBack.sounds[2].every == 4 && patternBack.sounds[2].phase == 3 &&
              patternBack.sounds[3].every == 1 && patternBack.sounds[3].phase == 0 &&
              patternBack.sounds[4].every == 3 && patternBack.sounds[4].phase == 0 &&
              patternBack.sounds[5].every == 1 && patternBack.sounds[5].phase == 0 &&
              patternBack.sounds[6].every == 64 && patternBack.sounds[6].phase == 63, "lap patterns read from a file are put in range");
        Pack clamped;
        clamped.sounds.push_back({"a.wav"});
        clamped.sounds[0].every = 99;
        clamped.sounds[0].phase = 99;
        clamped.tidy();
        check(clamped.sounds[0].every == 64 && clamped.sounds[0].phase == 63, "tidy keeps Every to 64 laps and the lap within it");
        clamped.sounds[0].after = 99;
        clamped.tidy();
        const int satHigh = clamped.sounds[0].after;
        clamped.sounds[0].after = -4;
        clamped.tidy();
        check(satHigh == 64 && clamped.sounds[0].after == 0, "tidy keeps the laps sat out to 0 to 64");
        // A first-lap-only sound that sat out the first lap would never play: tidy lets it have its lap, also from a file.
        clamped.sounds[0].every = 0;
        clamped.sounds[0].after = 3;
        clamped.tidy();
        const int firstOnlySat = clamped.sounds[0].after;
        clamped.sounds[0].every = 2;
        clamped.sounds[0].after = 3;
        clamped.tidy();
        check(firstOnlySat == 0 && clamped.sounds[0].after == 3 && clamped.sounds[0].playsOnLap(4) && !clamped.sounds[0].playsOnLap(2),
              "tidy takes the laps sat out off a first-lap-only sound, and leaves them on any other");
        Pack firstOnlyRead;
        check(readPackText(R"({"format":2,"sounds":[{"file":"a.wav","every":0,"after":2},{"file":"a.wav","every":-3,"after":5}]})", firstOnlyRead, why) &&
              firstOnlyRead.sounds.size() == 2 && firstOnlyRead.sounds[0].every == 0 && firstOnlyRead.sounds[0].after == 0 &&
              firstOnlyRead.sounds[0].playsOnLap(0) && firstOnlyRead.sounds[1].every == 0 && firstOnlyRead.sounds[1].after == 0 &&
              packText(firstOnlyRead).find("\"after\"") == std::string::npos,
              "a first-lap-only sound read from a file sitting out laps plays on the first lap, and is written without them");

        // Laps sat out are written only where there are some, and make a pack format 2 on their own.
        Pack sitting = flat;
        sitting.sounds.push_back(flat.sounds[0]);
        sitting.sounds.push_back(flat.sounds[0]);
        sitting.sounds[1].every = 4;
        sitting.sounds[1].after = 1;
        sitting.sounds[2].after = 2;
        sitting.tidy();
        const auto sittingText = packText(sitting);
        std::size_t afterKeys = 0;
        for (auto at = sittingText.find("\"after\""); at != std::string::npos; at = sittingText.find("\"after\"", at + 1)) ++afterKeys;
        Pack sittingBack;
        check(sittingText.rfind("{\n  \"format\": 2,", 0) == 0 && afterKeys == 2 && sittingText.find("\"every\": 4, \"after\": 1}") != std::string::npos &&
              sittingText.find("\"clock\": false, \"after\": 2}") != std::string::npos, "laps sat out are written where there are some, as format 2");
        check(readPackText(sittingText, sittingBack, why) && sittingBack.sounds.size() == 3 && sittingBack.sounds[0].after == 0 &&
              sittingBack.sounds[1].after == 1 && sittingBack.sounds[1].every == 4 && sittingBack.sounds[2].after == 2 &&
              sittingBack.sounds[2].every == 1 && packText(sittingBack) == sittingText, "laps sat out read back the same");
        sittingBack.sounds[1].every = 1;
        sittingBack.sounds[1].after = 0;
        sittingBack.sounds[2].after = 0;
        check(packText(sittingBack).rfind("{\n  \"format\": 1,", 0) == 0, "with none left, the pack is format 1 again");
        check(readPackText(R"({"format":2,"sounds":[{"file":"a.wav","after":-3},{"file":"a.wav","after":1e30},{"file":"a.wav","after":"x"},)"
                           R"({"file":"a.wav","after":7},{"file":"a.wav","after":2.6}]})", sittingBack, why) &&
              sittingBack.sounds.size() == 5 && sittingBack.sounds[0].after == 0 && sittingBack.sounds[1].after == 64 &&
              sittingBack.sounds[2].after == 0 && sittingBack.sounds[3].after == 7 && sittingBack.sounds[4].after == 3,
              "laps sat out read from a file are put in range");

        // Damaged text: refused, or read with every pattern in range. Never more.
        bool sane = true;
        int readable = 0;
        const auto saneRead = [&](const std::string& text) {
            Pack partial;
            if (!readPackText(text, partial, why)) return;
            ++readable;
            for (const auto& s : partial.sounds)
                sane &= s.every >= 0 && s.every <= 64 && s.phase >= 0 && s.phase <= (std::max)(0, s.every - 1) && s.after >= 0 && s.after <= 64 &&
                        (s.every != 0 || s.after == 0);
        };
        for (const auto* text : {&patternText, &sittingText}) {
            for (std::size_t cut = 0; cut < text->size(); ++cut) saneRead(text->substr(0, cut));
            for (std::size_t at = 0; at < text->size(); ++at)
                for (const char c : {'9', '-', 'e', '"', '}', ',', '\0'}) {
                    auto mangled = *text;
                    mangled[at] = c;
                    saneRead(mangled);
                }
        }
        check(sane && readable > 0, "a damaged pack with patterns is refused or read in range");

        // The clock counts the times round; the sounds read the count after it moved, so a wrap's own frame is already
        // the new lap's.
        Pack staged;
        staged.sections = {{"Intro", 0.f, 1.f}, {"Stage 1", 1.f, 3.f, Section::Mode::loop}, {"Outro", 3.f, 4.f}};
        Sound offBeat{"a.wav", "A", 1.f, .5f};  // the stage's first half second, every other lap from the second
        offBeat.every = 2;
        offBeat.phase = 1;
        Sound opening{"b.wav", "B", 1.f, .5f};  // the first lap only
        opening.every = 0;
        Sound late{"c.wav", "C", 2.f, .5f};  // the stage's second second, every third lap from the third
        late.every = 3;
        late.phase = 2;
        staged.sounds = {offBeat, opening, late};
        staged.tidy();
        Timeline lapClock;
        lapClock.load(std::make_shared<const Pack>(staged));
        lapClock.play();
        check(lapClock.laps() == 0, "a scene starts on its first lap");
        std::vector<int> wrapLaps;
        std::vector<std::vector<int>> heardOn(staged.sounds.size());
        bool countsOnlyAtWraps = true, offBeatOnItsWrap = false;
        int was = 0;
        for (int i = 0; i < 60 * 8 + 30; ++i) {
            const auto step = lapClock.advance(1. / 60.);
            const int lap = lapClock.laps();
            if (step.wrapped) wrapLaps.push_back(lap);
            else countsOnlyAtWraps &= lap == was;
            was = lap;
            for (std::size_t k = 0; k < staged.sounds.size(); ++k) {
                const auto& s = staged.sounds[k];
                const double into = lapClock.time() - s.start;
                if (into >= 0. && into < s.length && s.playsOnLap(lap)) {
                    if (heardOn[k].empty() || heardOn[k].back() != lap) heardOn[k].push_back(lap);
                    if (k == 0 && step.wrapped && lap == 1) offBeatOnItsWrap = true;
                }
            }
        }
        check(wrapLaps == std::vector<int>{1, 2, 3} && countsOnlyAtWraps && lapClock.section() == 1, "the count goes up by one at each wrap, and only then");
        check(offBeatOnItsWrap, "a sound at the stage's start plays from the very frame its lap comes round");
        check(heardOn[0] == std::vector<int>{1, 3} && heardOn[1] == std::vector<int>{0} && heardOn[2] == std::vector<int>{2},
              "each sound is heard on its own laps of the stage");
        lapClock.trigger();
        for (int i = 0; i < 60 * 2 && lapClock.section() == 1; ++i) lapClock.advance(1. / 60.);
        check(lapClock.section() == 2 && lapClock.laps() == 0, "the next section starts counting from 0");
        lapClock.seek(2.);
        check(lapClock.section() == 1 && lapClock.laps() == 0, "a seek starts the count again");
        lapClock.play();
        for (int i = 0; i < 60 * 4; ++i) lapClock.advance(1. / 60.);
        check(lapClock.laps() == 2, "and it counts on from there");

        // The whole pack starting over starts the count over.
        staged.ending = Pack::Ending::loop;
        staged.tidy();
        lapClock.load(std::make_shared<const Pack>(staged));
        lapClock.play();
        for (int i = 0; i < 60 * 4; ++i) lapClock.advance(1. / 60.);
        lapClock.trigger();
        bool restarted = false;
        for (int i = 0; i < 60 * 4 && !restarted; ++i) {
            const auto step = lapClock.advance(1. / 60.);
            restarted = step.wrapped && lapClock.section() == 0;
        }
        check(restarted && lapClock.laps() == 0, "a pack that plays again starts its count again");

        // Past a looping last section that played out, the clock is in no section: lap 0.
        Pack tail;
        tail.sections = {{"Stage 1", 0.f, 2.f, Section::Mode::loop}};
        tail.sounds = {{"a.wav", "A", 0.f, 3.f}};
        tail.tidy();
        lapClock.load(std::make_shared<const Pack>(tail));
        lapClock.play();
        for (int i = 0; i < 60 * 5; ++i) lapClock.advance(1. / 60.);
        check(lapClock.laps() == 2, "a last section counts its laps too");
        lapClock.trigger();
        bool past = false, pastFirst = false;
        for (int i = 0; i < 60 * 4 && !past; ++i) {
            lapClock.advance(1. / 60.);
            if (lapClock.time() > 2. && lapClock.section() == 0 && !lapClock.finished()) {
                past = true;
                pastFirst = lapClock.laps() == 0;
            }
        }
        check(past && pastFirst, "after the last section, the time to the pack's end is lap 0");

        // A pack without sections is always on lap 0, even playing again.
        Pack sectionless;
        sectionless.sounds = {{"a.wav", "A", 0.f, 1.f}};
        sectionless.ending = Pack::Ending::loop;
        sectionless.tidy();
        lapClock.load(std::make_shared<const Pack>(sectionless));
        lapClock.play();
        bool wrappedOpen = false, alwaysFirst = true;
        for (int i = 0; i < 60 * 3; ++i) {
            wrappedOpen |= lapClock.advance(1. / 60.).wrapped;
            alwaysFirst &= lapClock.laps() == 0;
        }
        check(wrappedOpen && alwaysFirst, "a pack without sections is always on its first lap");
    }

    // A last stage's final Next finishes the scene however the frames fall. A sound block may end a hair past its stage
    // (its start and length each written to four decimals), which makes the pack that much longer than the stage: the
    // frame that ended the lap left the clock just past the stage's end, and the next went back into it and round again,
    // so Next was needed once more.
    {
        Pack spill;
        spill.sections = {{"Stage 1", 0.f, 1.1333f, Section::Mode::loop}, {"Stage 2", 1.1333f, 2.3666f, Section::Mode::loop}};
        Sound tail{"a.wav", "A", 2.f, .3667f};
        tail.every = 4;
        tail.phase = 1;
        spill.sounds = {tail};
        spill.tidy();
        const auto spilling = std::make_shared<const Pack>(spill);
        const double last = spill.sections.back().start, lap = spill.sections.back().end - last;
        check(spill.duration() > spill.sections.back().end, "a sound block can end a hair past its stage");
        Timeline clock;
        int unfinished = 0, waitedPast = 0;
        for (const double fps : {60., 144.})
            for (unsigned seed = 1; seed <= 400; ++seed) {
                clock.load(spilling);
                clock.seek(last + .01);
                clock.play();
                unsigned random = seed;
                const double pressAt = 1. + std::fmod(seed * .6180339887, 1.) * lap;  // anywhere in a lap
                bool pressed = false;
                for (double real = 0.; real < 4. * lap + 2. && !clock.finished();) {
                    if (!pressed && real >= pressAt) {
                        clock.trigger();
                        pressed = true;
                    }
                    // Frames a tenth longer or shorter than even, as a game's are.
                    random = random * 1664525u + 1013904223u;
                    const double frame = (1. + ((random >> 8) / double(1u << 24) - .5) * .2) / fps;
                    real += frame;
                    clock.advance(frame);
                    if (clock.time() > spill.sections.back().end && !clock.finished() && clock.waiting()) ++waitedPast;
                }
                if (!clock.finished()) ++unfinished;
            }
        if (unfinished) std::printf("%d of 800 final Next presses did not finish the scene\n", unfinished);
        check(unfinished == 0, "a last stage's final Next always finishes the scene, however the frames fall");
        check(waitedPast == 0, "playing out past the last stage, nothing waits for Next");
    }

    // An edit while the scene plays loads the pack again at the same time: on the same stage it keeps the count of laps
    // (a first-lap-only sound would play again) and a Next already pressed.
    {
        Pack staged;
        staged.sections = {{"Stage 1", 0.f, 1.f, Section::Mode::loop}, {"Stage 2", 1.f, 2.f, Section::Mode::loop}};
        staged.tidy();
        const auto stages = std::make_shared<const Pack>(staged);
        Timeline clock;
        clock.load(stages);
        clock.play();
        for (int i = 0; i < 60 * 3 + 20; ++i) clock.advance(1. / 60.);
        const double time = clock.time();
        check(clock.section() == 0 && clock.laps() == 3, "the clock has gone round the first stage three times");
        clock.reload(stages);
        check(!clock.playing() && clock.time() == time && clock.section() == 0 && clock.laps() == 3 && clock.lap().lapped,
              "an edit keeps the time and the count of laps on the same stage");
        clock.trigger();
        clock.reload(stages);
        check(clock.pending(), "and a Next already pressed");
        clock.play();
        for (int i = 0; i < 60 && clock.section() == 0; ++i) clock.advance(1. / 60.);
        check(clock.section() == 1 && clock.laps() == 0, "which then moves on, counting the next stage's laps from 0");
        for (int i = 0; i < 60 * 2 + 20; ++i) clock.advance(1. / 60.);
        check(clock.section() == 1 && clock.laps() == 2, "twice round the second stage");
        // The edit moved the first stage's end past the time: the clock is in another stage now, counted afresh.
        Pack moved = staged;
        moved.sections[0].end = moved.sections[1].start = 1.6f;
        moved.tidy();
        clock.trigger();
        clock.reload(std::make_shared<const Pack>(moved));
        check(clock.section() == 0 && clock.laps() == 0 && !clock.pending(), "an edit that puts the time in another stage starts its count");
    }

    // Reinstalling a pack never writes into a sound it shares with another pack (an identical imported sound is one file,
    // hard-linked into each pack that has it): the reours pack gets a new file of its own, the others keep theirs.
    {
        const auto root = std::filesystem::temp_directory_path() / L"faps-pack-test-links";
        std::filesystem::remove_all(root, ignored);
        const auto write = [](const std::filesystem::path& file, const char* text) { std::ofstream(file, std::ios::binary | std::ios::trunc) << text; };
        const auto read = [](const std::filesystem::path& file) {
            std::ifstream in(file, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), {});
        };
        Pack linked;
        linked.id = "linked-sound-test";
        linked.name = "Linked";
        linked.sounds.push_back({"moan.wav", "Moan", 0.f, 1.f});
        linked.tidy();
        const auto library = root / L"library", ours = library / L"Linked", other = library / L"Other", newer = root / L"newer";
        std::string why;
        bool made = savePack(ours, linked, why) && savePack(newer, linked, why);
        write(ours / L"sounds" / L"moan.wav", "OLD SOUND");
        std::filesystem::create_directories(other / L"sounds", ignored);
        std::error_code unlinked;
        std::filesystem::create_hard_link(ours / L"sounds" / L"moan.wav", other / L"sounds" / L"moan.wav", unlinked);
        // A later release of the same pack, its sound changed.
        write(newer / L"sounds" / L"moan.wav", "NEW SOUND");
        made = made && !unlinked && exportPack(newer, linked, root / L"Linked.fapspack", why);
        const auto landed = made ? installPack(root / L"Linked.fapspack", library, why) : std::filesystem::path();
        check(made && landed == ours, "a later release of a pack installs over it");
        check(read(ours / L"sounds" / L"moan.wav") == "NEW SOUND" && read(other / L"sounds" / L"moan.wav") == "OLD SOUND",
              "reinstalling a pack leaves alone a sound it shared with another pack");
        check(!std::filesystem::exists(ours / L"sounds" / L"moan.wav.part", ignored), "and leaves no half-written file behind");
        std::filesystem::remove_all(root, ignored);
    }

    std::printf(failures ? "%d checks failed\n" : "Pack and timeline checks passed\n", failures);
    return failures ? 1 : 0;
}
