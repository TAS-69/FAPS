// Packs, sharing and the timeline, without the game.
#include "../core/fit.h"
#include "../core/pack.h"
#include "../core/timeline.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>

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
        odd.clips[0].start == 0 && odd.clips[0].role == 0 && odd.events[0].section == -1 && odd.roles.size() == 1, "odd values are put in range");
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
        for (int i = 0; i < 333; ++i) { steady.advance(.0171); total += .0171; }
        check(near(steady.time(), 2. + std::fmod(total, 2.), 1e-6), "loops keep exact time");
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
    }
    std::printf(failures ? "%d checks failed\n" : "Pack and timeline checks passed\n", failures);
    return failures ? 1 : 0;
}
