// The sounds F.A.P.S works out for a Skyrim scene (core/skysound.h): beats found in made-up distance signals with known
// dips (going round the lap's end, too shallow, too close, flat bottoms, flat and garbage signals) and between pairs of
// characters (one with itself too, feet too); stage plans checked against their rules over thousands of seeds (effects
// never over each other, on OStim's strokes as its intervals allow, moans keeping their gaps across the pattern's end,
// none heard under the voice from the stage before while every later time round stays as planned without it, the
// climax on the first lap only, nothing from a silent character, muffled moans only from muffled sets, every block
// inside its lap and out of its last 0.1 s, stages that play once as one lap, no file twice in a row, the same plan for
// the same seed); climax stages too short for the first lap's moments; stage changes over three stages; effect and
// voice choice; OSoundtracks ini lines; and OStim and SexLab sound folders made for the test, damaged JSON included.
//
// Real data, when given (only read):
//   --sexlab <folder>    a Data folder holding SexLab's Sound\fx\SexLab (SexLab P+ 2.18: 8 classic female voices, 4
//                        male, 6 styles, 9 squish files); a short scene is planned with the real files' lengths
//   --ostim <folder>     OStim Standalone's Data folder: its actions, voice sets and OStim.esp resolved to its WAVs
//   --library <folder>   "Skyrim packs for FAPS": every Ballroom dance gets its song, SexLab is found beside the packs
#include "../core/skysound.h"

#include "../core/json.h"
#include "../core/skyaudio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <process.h>
#include <set>
#include <string>
#include <vector>

using namespace faps::skyrim;
namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what.c_str());
    if (!ok) ++failures;
}
// For checks run thousands of times: only failures are printed, then a count.
struct Tally {
    std::string what;
    long long runs = 0, failed = 0;
    void add(bool ok, const std::string& detail) {
        ++runs;
        if (ok) return;
        if (++failed <= 5) std::printf("  FAIL %s: %s\n", what.c_str(), detail.c_str());
    }
    void report() const {
        check(failed == 0, what + " (" + std::to_string(runs) + " checked, " + std::to_string(failed) + " failed)");
    }
};

constexpr double pi = 3.14159265358979323846;

struct Noise {
    std::uint64_t state;
    std::uint32_t next() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(state >> 33);
    }
    double uniform() { return next() / 4294967296.; }
    double between(double low, double high) { return low + (high - low) * uniform(); }
    int below(int n) { return n > 0 ? static_cast<int>(next() % static_cast<std::uint32_t>(n)) : 0; }
    bool chance(double p) { return uniform() < p; }
};

std::string text(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.4f", value);
    return buffer;
}

std::vector<float> sampled(std::size_t count, double lap, const std::function<double(double)>& at) {
    std::vector<float> out(count);
    for (std::size_t i = 0; i < count; ++i) out[i] = static_cast<float>(at(double(i) * lap / double(count)));
    return out;
}

double gaussian(double t, double centre, double width, double lap) {
    double d = std::fabs(t - centre);
    d = (std::min)(d, lap - d);  // round the lap
    return std::exp(-(d / width) * (d / width));
}

bool near(double a, double b, double within) { return std::fabs(a - b) <= within; }

void writeFile(const fs::path& file, const std::string& bytes) {
    std::error_code ignored;
    fs::create_directories(file.parent_path(), ignored);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string readText(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void put16(std::string& b, std::uint32_t v) {
    b += static_cast<char>(v & 0xFF);
    b += static_cast<char>((v >> 8) & 0xFF);
}
void put32(std::string& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b += static_cast<char>((v >> (8 * i)) & 0xFF);
}

// An uncompressed Skyrim LE archive (version 104) of these files ("folder\name", content), as the format lays it out;
// hashes are left at 0 since F.A.P.S goes by the names.
std::string makeBsa(const std::vector<std::pair<std::string, std::string>>& files) {
    std::vector<std::string> folders;
    for (const auto& file : files) {
        const auto folder = file.first.substr(0, file.first.rfind('\\'));
        if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(folder);
    }
    const auto folderOf = [](const std::string& path) { return path.substr(0, path.rfind('\\')); };
    std::uint32_t folderNames = 0, fileNames = 0;
    for (const auto& folder : folders) folderNames += static_cast<std::uint32_t>(folder.size() + 1);
    for (const auto& file : files) fileNames += static_cast<std::uint32_t>(file.first.size() - file.first.rfind('\\'));
    const std::size_t blocksStart = 36 + 16 * folders.size();
    std::size_t dataStart = blocksStart + fileNames;
    for (const auto& folder : folders) {
        dataStart += 2 + folder.size();
        for (const auto& file : files) dataStart += folderOf(file.first) == folder ? 16 : 0;
    }
    std::string records, blocks, names, data;
    std::vector<std::size_t> blockAt;
    for (const auto& folder : folders) {
        blockAt.push_back(blocksStart + blocks.size());
        blocks += static_cast<char>(folder.size() + 1);
        blocks += folder;
        blocks += '\0';
        for (const auto& [path, content] : files) {
            if (folderOf(path) != folder) continue;
            blocks.append(8, '\0');
            put32(blocks, static_cast<std::uint32_t>(content.size()));
            put32(blocks, static_cast<std::uint32_t>(dataStart + data.size()));
            data += content;
            names += path.substr(path.rfind('\\') + 1);
            names += '\0';
        }
    }
    std::string out("BSA\0", 4);
    put32(out, 104);
    put32(out, 36);
    put32(out, 3);  // folder and file names kept, nothing compressed
    put32(out, static_cast<std::uint32_t>(folders.size()));
    put32(out, static_cast<std::uint32_t>(files.size()));
    put32(out, folderNames);
    put32(out, fileNames);
    put16(out, 2);
    put16(out, 0);
    for (std::size_t i = 0; i < folders.size(); ++i) {
        out.append(8, '\0');
        std::uint32_t count = 0;
        for (const auto& file : files) count += folderOf(file.first) == folders[i] ? 1 : 0;
        put32(out, count);
        put32(out, static_cast<std::uint32_t>(blockAt[i] + fileNames));
    }
    return out + blocks + names + data;
}

// A plugin with no masters and one sound descriptor (SNDR) naming these files, relative to Data\Sound.
std::string makePlugin(std::uint32_t formId, const std::string& editorId, const std::vector<std::string>& files) {
    const auto field = [](const char* type, const std::string& data) {
        std::string out(type, 4);
        put16(out, static_cast<std::uint32_t>(data.size()));
        return out + data;
    };
    const auto record = [](const char* type, std::uint32_t id, const std::string& fields) {
        std::string out(type, 4);
        put32(out, static_cast<std::uint32_t>(fields.size()));
        put32(out, 0);
        put32(out, id);
        put32(out, 0);
        put16(out, 44);
        put16(out, 0);
        return out + fields;
    };
    std::string version("\xd7\xa3\xdb\x3f", 4), counts;
    put32(counts, 1);
    put32(counts, 0x800);
    auto header = record("TES4", 0, field("HEDR", version + counts) + field("CNAM", std::string("F.A.P.S tests", 14)));
    std::string fields = field("EDID", editorId + '\0');
    for (const auto& file : files) fields += field("ANAM", file + '\0');
    const auto descriptor = record("SNDR", formId, fields);
    std::string group = "GRUP";
    put32(group, static_cast<std::uint32_t>(descriptor.size() + 24));
    group += "SNDR";
    put32(group, 0);
    put32(group, 0);
    put32(group, 44);
    return header + group + descriptor;
}

// ---- beats ----------------------------------------------------------------------------------------------------------

void beatSignals() {
    {
        const double lap = 2.;
        const auto d = sampled(120, lap, [&](double t) { return .30 + .05 * std::cos(2. * pi * 3. * t / lap); });
        const auto beats = beatsOf(d, float(lap));
        bool at = beats.times.size() == 3;
        for (std::size_t k = 0; at && k < 3; ++k) at = near(beats.times[k], (double(k) + .5) * lap / 3., .01);
        check(at && near(beats.range, .10, .002), "three even dips in a lap: beats at 0.33, 1.00 and 1.67 s, range 10 cm");
    }
    {
        const double lap = 3.;
        const auto d = sampled(180, lap, [&](double t) { return .4 - .1 * gaussian(t, .03, .15, lap); });
        const auto beats = beatsOf(d, float(lap));
        check(beats.times.size() == 1 && near(beats.times[0], .03, .02), "a dip across the lap's end counts once, where it is");
    }
    {
        const double lap = 3.;
        const auto d = sampled(180, lap, [&](double t) {
            return .4 - .10 * gaussian(t, .5, .12, lap) - .03 * gaussian(t, 1.5, .12, lap) - .008 * gaussian(t, 2.4, .12, lap);
        });
        const auto beats = beatsOf(d, float(lap));
        check(beats.times.size() == 2 && near(beats.times[0], .5, .02) && near(beats.times[1], 1.5, .02),
              "a 3 cm dip is a beat (a quarter of 10 cm is less), a 0.8 cm one isn't");
    }
    {
        const double lap = 2.;
        const auto d = sampled(240, lap, [&](double t) { return .4 - .10 * gaussian(t, .5, .05, lap) - .06 * gaussian(t, .62, .03, lap); });
        const auto beats = beatsOf(d, float(lap));
        check(beats.times.size() == 1 && near(beats.times[0], .5, .03), "two dips 0.12 s apart: only the deeper one");
    }
    {
        const double lap = 2.;
        std::vector<float> d(200);
        for (std::size_t i = 0; i < d.size(); ++i) {
            const double t = double(i) * lap / 200.;
            d[i] = static_cast<float>(t > .8 && t < 1.2 ? .2 : .2 + std::fabs(t - 1.) * .5);
        }
        const auto beats = beatsOf(d, float(lap));
        check(beats.times.size() == 1 && near(beats.times[0], 1., .02), "a flat bottom is one beat, at its middle");
    }
    {
        const double lap = 2.;
        // Two dips of the same depth with a 1 mm bump between: one beat, not two.
        const auto d = sampled(400, lap, [&](double t) {
            return t > .9 && t < 1.1 ? .2 + .001 * gaussian(t, 1., .03, lap) : .2 + std::fabs(t - 1.) * .3 - .03;
        });
        const auto beats = beatsOf(d, float(lap));
        check(beats.times.size() == 1, "two equal dips with a 1 mm bump between: one beat");
    }
    {
        const std::vector<float> flat(100, .3f);
        const auto beats = beatsOf(flat, 2.f);
        check(!beats.rhythm() && beats.range == 0.f, "a flat signal: no rhythm");
        const auto small = sampled(120, 2., [](double t) { return .3 + .0075 * std::cos(2. * pi * 4. * t / 2.); });
        const auto wobble = beatsOf(small, 2.f);
        check(!wobble.rhythm() && near(wobble.range, .015, .001), "a 1.5 cm wobble (under 2 cm): no rhythm, its range still told");
    }
    {
        const double lap = 2.;
        const auto d = sampled(120, lap, [&](double t) { return .30 + .05 * std::cos(2. * pi * 2. * t / lap); });
        const auto peaks = beatsOf(d, float(lap), true);
        check(peaks.times.size() == 2 && near(peaks.times[0], 0., .01) && near(peaks.times[1], 1., .01), "inverse: the furthest moments");
    }
    {
        const auto d = sampled(30, 1., [](double t) { return .3 + .1 * std::cos(2. * pi * 5. * t); });
        check(beatsOf(d, 0.f).times.empty() && beatsOf(d, -1.f).times.empty() && beatsOf(d, std::nanf("")).times.empty(),
              "a lap of 0, below or not a number: no beats");
        auto bad = d;
        bad[7] = std::nanf("");
        check(beatsOf(bad, 1.f).times.empty() && beatsOf({.1f, .3f}, 1.f).times.empty(), "a sample that isn't a number, or under 3 samples: no beats");
    }
    {
        // A long lap (thinned out): 100 dips over 1000 s, 200000 samples.
        const double lap = 1000.;
        const auto d = sampled(200000, lap, [&](double t) { return .3 + .08 * std::cos(2. * pi * 100. * t / lap); });
        const auto start = std::chrono::steady_clock::now();
        const auto beats = beatsOf(d, float(lap));
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        check(beats.times.size() == 100 && near(beats.times[0], 5., .1) && took < 2., "200000 samples: 100 beats found in " + text(took) + " s");
    }
    // Noise: whatever comes back is in the lap, in order, and keeps its gaps.
    Tally noise{"noise: beats in [0, lap), in order, 0.2 s apart round the lap"};
    Noise rng{7};
    for (int round = 0; round < 3000; ++round) {
        const double lap = rng.between(.05, 30.);
        const std::size_t count = std::size_t(3 + rng.below(2000));
        std::vector<float> d(count);
        double walk = .3;
        for (auto& sample : d) {
            walk += rng.between(-.02, .02);
            sample = static_cast<float>(rng.chance(.5) ? walk : rng.between(0., .5));
        }
        const auto beats = beatsOf(d, float(lap), rng.chance(.3));
        bool ok = std::is_sorted(beats.times.begin(), beats.times.end());
        for (std::size_t k = 0; ok && k < beats.times.size(); ++k) {
            ok = beats.times[k] >= 0.f && beats.times[k] < lap;
            if (ok && beats.times.size() > 1) {
                const double next = k + 1 < beats.times.size() ? beats.times[k + 1] : beats.times[0] + lap;
                ok = next - beats.times[k] >= minBeatGap - 1e-4;
            }
        }
        noise.add(ok, "lap " + text(lap) + ", " + std::to_string(count) + " samples");
    }
    noise.report();
}

// Three characters over a 2 s lap, 120 samples. 0 stands still; 1 thrusts into 0 three times a lap (20 cm), and 1's
// head dips to 0's pelvis twice (40 cm); 2 stands far off (so distances to its pelvis barely move), one hand stroking
// 0's pelvis four times (60 cm) and the other hand away.
std::vector<RoleMotion> threeRoles(std::size_t samples = 120, double lap = 2.) {
    std::vector<RoleMotion> roles(3);
    for (std::size_t i = 0; i < samples; ++i) {
        const double t = double(i) * lap / double(samples);
        const auto wave = [&](double cycles) { return std::cos(2. * pi * cycles * t / lap); };
        roles[0].pelvis.push_back({.3f, 1.f, 0.f});
        roles[0].head.push_back({.3f, 1.7f, 0.f});
        roles[1].pelvis.push_back({static_cast<float>(.1 * wave(3.)), 1.f, 0.f});
        roles[1].head.push_back({static_cast<float>(.2 * wave(2.)), 1.f, 0.f});
        roles[1].leftHand.push_back({0.f, 1.f, .3f});
        roles[2].pelvis.push_back({0.f, 1.f, 3.f});
        roles[2].leftHand.push_back({0.f, 1.f, 2.5f});
        roles[2].rightHand.push_back({.3f, static_cast<float>(1. + .35 + .3 * wave(4.)), 0.f});
    }
    return roles;
}

// A footjob over a lap (as OStim names its roles: the actor has the feet, the target the penis): 0 sits, its right foot
// stroking 1's pelvis `strokes` times a lap (20 cm) and its left foot still beside it; 1 stands still. Neither pelvis
// moves, so only the feet have a rhythm.
std::vector<RoleMotion> footjob(int strokes, std::size_t samples = 120, double lap = 2.) {
    std::vector<RoleMotion> roles(2);
    for (std::size_t i = 0; i < samples; ++i) {
        const double t = double(i) * lap / double(samples);
        roles[0].pelvis.push_back({0.f, .5f, 0.f});
        roles[0].head.push_back({0.f, 1.2f, -.2f});
        roles[0].leftHand.push_back({-.3f, .5f, 0.f});
        roles[0].rightHand.push_back({.3f, .5f, 0.f});
        roles[0].leftFoot.push_back({-.2f, .1f, .6f});
        roles[0].rightFoot.push_back({0.f, .9f, static_cast<float>(.7 - .1 * std::cos(2. * pi * strokes * t / lap))});
        roles[1].pelvis.push_back({0.f, .95f, 1.f});
        roles[1].head.push_back({0.f, 1.7f, 1.f});
    }
    return roles;
}

void beatPairs() {
    const auto roles = threeRoles();
    const auto squish = findBeats(roles, 2.f, Signal::pelvis);
    check(squish.a == 0 && squish.b == 1 && squish.times.size() == 3 && near(squish.range, .2, .005) && near(squish.times[0], 0., .01) &&
              near(squish.times[1], 2. / 3., .01),
          "pelvises: the pair moving most (0 and 1), 3 beats, range 20 cm");
    const auto far = findBeats(roles, 2.f, Signal::pelvis, 0, 2);
    check(far.a == 0 && far.b == 2 && !far.rhythm(), "pelvises of 0 and 2 asked for: theirs, no rhythm (under 2 cm)");
    const auto mouth = findBeats(roles, 2.f, Signal::mouth);
    check(mouth.a == 1 && mouth.b == 0 && mouth.times.size() == 2 && near(mouth.range, .4, .005) && near(mouth.times[1], 1., .01),
          "head to pelvis: 1's head and 0's pelvis, 2 beats, range 40 cm");
    const auto hand = findBeats(roles, 2.f, Signal::hand);
    check(hand.a == 2 && hand.b == 0 && hand.times.size() == 4 && near(hand.range, .6, .005), "nearer hand to pelvis: 2's right hand on 0, 4 beats");
    const auto handOn1 = findBeats(roles, 2.f, Signal::hand, 2, 1);
    check(handOn1.a == 2 && handOn1.b == 1 && handOn1.range < hand.range, "a pair asked for by both characters: that pair");
    const auto mix = effectBeats(roles, 2.f, Effect::mix);
    bool apart = !mix.times.empty();
    for (std::size_t k = 0; apart && k < mix.times.size(); ++k) {
        const double next = k + 1 < mix.times.size() ? mix.times[k + 1] : mix.times[0] + 2.;
        apart = next - mix.times[k] >= minBeatGap - 1e-4;
    }
    check(mix.times.size() == 4 && apart && mix.a == 1 && mix.b == 0 && near(mix.range, .4, .005),
          "mix: the head's beats (moving most) joined by the pelvises' where clear of them (" + std::to_string(mix.times.size()) + ")");
    check(effectBeats(roles, 2.f, Effect::suck).a == 1 && effectBeats(roles, 2.f, Effect::none).a == 0 && effectBeats(roles, 2.f, Effect::squirt).a == 0,
          "suck follows head to pelvis; none and squirt the pelvises");

    auto missing = roles;
    missing[1].head.clear();
    check(findBeats(missing, 2.f, Signal::mouth, 1, 0).a == -1, "a head that isn't there: no pair");
    missing[1].pelvis.pop_back();
    const auto uneven = findBeats(missing, 2.f, Signal::pelvis);
    check(uneven.a != 1 && uneven.b != 1, "a pelvis with a sample short: left out");
    missing[0].pelvis[5][1] = std::nanf("");
    check(findBeats(missing, 2.f, Signal::pelvis, 0, 1).a == -1, "a sample that isn't a number: left out");
    check(findBeats({}, 2.f, Signal::pelvis).a == -1, "no characters: nothing");
    const auto still = findBeats(roles, 2.f, Signal::pelvis, 1, 1);
    check(still.a == 1 && still.b == 1 && !still.rhythm(), "a pelvis with itself: that character, no rhythm");

    // A hand on its own pelvis, four strokes a lap (OStim's malemasturbation names no target, so its actor is both).
    std::vector<RoleMotion> alone(2);
    for (std::size_t i = 0; i < 120; ++i) {
        const double t = double(i) * 2. / 120.;
        alone[0].pelvis.push_back({0.f, 1.f, 0.f});
        alone[0].rightHand.push_back({0.f, static_cast<float>(1.15 + .1 * std::cos(2. * pi * 4. * t / 2.)), 0.f});
        alone[1].pelvis.push_back({0.f, .4f, .8f});
    }
    const auto self = findBeats(alone, 2.f, Signal::hand, 0, 0);
    check(self.a == 0 && self.b == 0 && self.times.size() == 4 && near(self.range, .2, .005) && near(self.times[0], .25, .01),
          "a character named as both: its own hand on its own pelvis, 4 strokes (" + std::to_string(self.times.size()) + ")");
    const auto searched = findBeats(alone, 2.f, Signal::hand);
    const auto searchedPelvis = findBeats(alone, 2.f, Signal::pelvis, 0);
    check(searched.a == 0 && searched.b == 1 && searchedPelvis.a == 0 && searchedPelvis.b == 1, "the search for a pair never pairs one with itself");

    // Feet: the nearer foot to the other's pelvis, found by the search or asked for; the other signals don't see it.
    const auto feet = footjob(3);
    const auto foot = findBeats(feet, 2.f, Signal::foot), asked = findBeats(feet, 2.f, Signal::foot, 0, 1);
    bool strokes = foot.times.size() == 3;
    for (std::size_t k = 0; strokes && k < 3; ++k) strokes = near(foot.times[k], (double(k) + .5) * 2. / 3., .01);
    check(foot.a == 0 && foot.b == 1 && foot.signal == Signal::foot && strokes && near(foot.range, .197, .005) && asked.times == foot.times &&
              asked.a == 0 && asked.b == 1,
          "a foot stroking the other's pelvis: 3 beats a lap, at its closest, found by the search and when asked for (" + std::to_string(foot.times.size()) + ")");
    check(!findBeats(feet, 2.f, Signal::pelvis).rhythm() && !findBeats(feet, 2.f, Signal::hand).rhythm() && !findBeats(feet, 2.f, Signal::mouth).rhythm(),
          "the pelvises, hands and heads still: no rhythm in their signals");
    auto bare = feet;
    for (auto& role : bare) {
        role.leftFoot.clear();
        role.rightFoot.clear();
    }
    bare[0].pelvis = feet[0].rightFoot;  // with no feet, the pelvises are all there is to follow
    const auto fallback = findBeats(bare, 2.f, Signal::foot, 0, 1), reverse = findBeats(feet, 2.f, Signal::foot, 1, 0);
    check(fallback.signal == Signal::pelvis && fallback.a == 0 && fallback.b == 1 && fallback.times.size() == 3 &&
              findBeats(bare, 2.f, Signal::foot).signal == Signal::pelvis && reverse.signal == Signal::pelvis && reverse.a == 1 && reverse.b == 0 && !reverse.rhythm(),
          "no feet sampled (here, or on the one asked for): a footjob follows the two pelvises, and says so");
    auto shortFoot = feet;
    shortFoot[0].rightFoot.pop_back();
    const auto oneFoot = findBeats(shortFoot, 2.f, Signal::foot, 0, 1);
    check(oneFoot.signal == Signal::foot && oneFoot.a == 0 && !oneFoot.rhythm(), "a foot with a sample short is left out: the still foot is the nearer one left");
}

// ---- planning -------------------------------------------------------------------------------------------------------

std::vector<std::string> named(const std::string& prefix, int count) {
    std::vector<std::string> out;
    for (int i = 0; i < count; ++i) out.push_back(prefix + std::to_string(i) + ".wav");
    return out;
}

struct Voices {
    Voice femaleClassic, femaleStyle, maleClassic, ostimFemale, empty;
    Voices() {
        femaleClassic.name = "Classic";
        femaleClassic.classic = true;
        femaleClassic.mild = named("fc\\mild\\", 6);
        femaleClassic.medium = named("fc\\medium\\", 6);
        femaleClassic.hot = named("fc\\hot\\", 5);
        femaleStyle.name = "Seductive";
        femaleStyle.mild = femaleStyle.medium = named("fs\\low\\", 8);
        femaleStyle.hot = named("fs\\high\\", 9);
        femaleStyle.muffled = named("fs\\muffled\\", 4);
        femaleStyle.orgasm = named("fs\\orgasm\\", 7);
        femaleStyle.muffledOrgasm = named("fs\\muffled\\orgasm\\", 2);
        maleClassic.name = "Calm";
        maleClassic.female = false;
        maleClassic.classic = true;
        maleClassic.mild = named("mc\\mild\\", 5);
        maleClassic.medium = named("mc\\medium\\", 5);
        maleClassic.hot = maleClassic.medium;
        ostimFemale.name = "OStim female";
        ostimFemale.mild = ostimFemale.medium = ostimFemale.hot = named("of\\moan\\", 10);
        ostimFemale.muffled = named("of\\suck\\", 3);
        ostimFemale.muffledOralOnly = true;
        ostimFemale.muffledDelay = 1.f;
        ostimFemale.orgasm = named("of\\climax\\", 5);
        empty.name = "Empty";
    }
};

// Files' lengths: most a second or a few, some too short to use, some unreadable (0).
float lengthFor(const std::string& file) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const char c : file) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    const double u = double(hash % 10007) / 10007.;
    if (file.find("broken") != std::string::npos) return 0.f;
    if (u < .03) return 0.f;
    if (u < .05) return .03f;  // under the shortest F.A.P.S takes
    return static_cast<float>(.3 + 4.2 * (u - .05) / .95);
}

bool contains(const std::vector<std::string>& list, const std::string& item) { return std::find(list.begin(), list.end(), item) != list.end(); }

const std::vector<std::string>& expectedMoans(const StageSounds& in, const PlanRole& role) {
    static const std::vector<std::string> none;
    if (role.mouthBusy) return role.voice->muffledOralOnly && role.kissOnly ? none : role.voice->muffled;
    return role.voice->moans(moanIntensity(in.stage, in.stages, in.climax, role.submissive, role.voice->classic, role.fast, role.slow));
}

// `after` too, unless told not to: the laps a moan sits out at a stage change are all that busyUntil changes in a
// looping stage.
bool samePlan(const SoundPlan& a, const SoundPlan& b, bool after = true) {
    if (a.laps != b.laps || a.cues.size() != b.cues.size()) return false;
    for (std::size_t i = 0; i < a.cues.size(); ++i) {
        const auto &x = a.cues[i], &y = b.cues[i];
        if (x.kind != y.kind || x.role != y.role || x.file != y.file || x.start != y.start || x.length != y.length || x.volume != y.volume ||
            x.every != y.every || x.phase != y.phase || x.at != y.at || (after && x.after != y.after))
            return false;
    }
    return true;
}

// Whether a cue plays on a lap of its section (0 the first), as core/pack.h Sound plays it with the laps it sits out.
bool playsOn(const SoundCue& cue, int lap) {
    if (lap < cue.after) return false;
    if (cue.every == 1) return true;
    if (cue.every <= 0) return lap == 0;
    return lap % cue.every == cue.phase;
}

// The first lap a cue plays on (-1 for none), and the last at or before `lap` (also as if it sat out none).
int firstLapOf(const SoundCue& cue) {
    if (cue.every <= 0) return cue.after > 0 ? -1 : 0;
    if (cue.every == 1) return cue.after;
    const int from = (std::max)(cue.after, cue.phase);
    return from + ((cue.phase - from) % cue.every + cue.every) % cue.every;
}
int lastLapOf(const SoundCue& cue, int lap, bool sitsOut = true) {
    const int after = sitsOut ? cue.after : 0;
    if (cue.every <= 0) return after == 0 && lap >= 0 ? 0 : -1;
    int out = lap;
    if (cue.every > 1) out -= ((lap - cue.phase) % cue.every + cue.every) % cue.every;
    return out >= after && out >= 0 ? out : -1;
}

// Seconds as planStage takes them from the caller: kept to 0..600, `otherwise` when not a number.
double secondsOr(float value, double otherwise) { return std::isfinite(value) ? std::clamp(double(value), 0., 600.) : otherwise; }

// The laps a looping stage's moan sits out after a voice from the stage before playing to `busy`: the fewest that
// start it after that voice and a breath. More than maxAfter: it is left out.
int sitsOut(const SoundCue& cue, double lap, double busy) {
    const int step = (std::max)(cue.every, 1);
    int last = -1;  // the last lap it would play on too early
    for (int on = cue.phase; busy > 0. && on <= maxAfter + step; on += step) {
        if (on * lap + cue.start >= busy + voiceBreath - 1e-9) break;
        last = on;
    }
    return last + 1;
}

// A looping stage's plan with busyUntil against its plan without: the same cues, but for the laps moans sit out and
// those left out for sitting out more than a pack keeps.
bool sameButSittingOut(const StageSounds& in, const SoundPlan& plan, const SoundPlan& fresh) {
    SoundPlan expected = fresh;
    expected.cues.clear();
    for (const auto& cue : fresh.cues) {
        const double busy = cue.kind == SoundCue::Kind::moan && cue.role >= 0 ? secondsOr(in.roles[std::size_t(cue.role)].busyUntil, 0.) : 0.;
        if (sitsOut(cue, in.lap, busy) <= maxAfter) expected.cues.push_back(cue);
    }
    return samePlan(plan, expected, false);
}

// The lap's beats that are numbers inside the lap, in order.
std::vector<double> validBeats(const StageSounds& in) {
    std::vector<double> out;
    for (const float time : in.beats.times)
        if (std::isfinite(time) && time >= 0.f && time < in.lap) out.push_back(time);
    std::sort(out.begin(), out.end());
    return out;
}

// The beats an effect may start on: those whose stroke (the time since the beat before, going round the lap) is within
// the track's limits.
std::vector<double> strokeBeats(const StageSounds& in) {
    const auto beats = validBeats(in);
    const double least = secondsOr(in.effects.strokeMin, 0.), most = secondsOr(in.effects.strokeMax, 0.);
    std::vector<double> out;
    for (std::size_t i = 0; i < beats.size(); ++i) {
        const double stroke = i > 0 ? beats[i] - beats[i - 1] : beats[i] + in.lap - beats.back();
        if ((least <= 0. || stroke >= least - 1e-9) && (most <= 0. || stroke <= most + 1e-9)) out.push_back(beats[i]);
    }
    return out;
}

// How many different files of a list can be played.
std::size_t playable(const StageSounds& in, const std::vector<std::string>& files) {
    std::set<std::string> out;
    for (const auto& file : files)
        if (in.length && in.length(file) >= .05f) out.insert(file);
    return out.size();
}

// A pattern's last cue in its first's file as it comes round, where another file, unlike both the last's neighbours
// and no longer, was there to take.
bool repeatsRound(const StageSounds& in, const std::vector<const SoundCue*>& cues, const std::vector<std::string>& files) {
    if (cues.size() < 2 || playable(in, files) < 3 || cues.front()->file != cues.back()->file) return false;
    const auto& before = cues[cues.size() - 2]->file;
    return std::any_of(files.begin(), files.end(), [&](const std::string& file) {
        return file != cues.front()->file && file != before && in.length(file) >= .05f && in.length(file) <= cues.back()->fileLength;
    });
}

// Checks a plan against every rule it has to keep. Returns what broke, or "".
std::string planProblems(const StageSounds& in, const SoundPlan& plan) {
    const double lap = in.lap, span = lap * plan.laps;
    const bool round = !in.once;  // the pattern comes round again
    const auto lengthOf = [&](const std::string& file) { return in.length ? double(in.length(file)) : 0.; };
    if (plan.laps != (round ? patternLaps(in.lap) : 1) || plan.laps < 1 || plan.laps > maxPatternLaps) return "laps " + std::to_string(plan.laps);
    if (plan.cues.size() > 1024) return "too many cues";
    std::vector<const SoundCue*> effects, regular;
    std::map<int, std::vector<const SoundCue*>> voices;
    for (const auto& cue : plan.cues) {
        const double file = lengthOf(cue.file);
        if (!(file >= .05) || std::fabs(file - cue.fileLength) > 1e-4) return "a file too short or unreadable was used: " + cue.file;
        if (!(cue.start >= 0.f) || !(cue.start < lap) || cue.start + cue.length > lap + 1e-4) return "a block outside its lap";
        // game/library.cpp moves a block that starts here (as float as it does it); the plan never needs it to.
        if (in.lap - cue.start < .1f) return "a block in its lap's last 0.1 s at " + text(cue.at);
        if (cue.length < .02f - 1e-6 || cue.length >= cue.fileLength || (cue.fileLength - .25 >= .02 && cue.length > cue.fileLength - .25 + 1e-4))
            return "a block's length " + text(cue.length) + " against its sound's " + text(cue.fileLength);
        if (cue.kind == SoundCue::Kind::climax) {
            if (!in.climax) return "a climax cue on a stage that isn't a climax";
            if (cue.every != 0 || cue.phase != 0 || !(cue.at < lap)) return "a climax cue past the first lap";
        } else {
            const int every = plan.laps > 1 ? plan.laps : 1;
            if (cue.every != every || cue.phase < 0 || cue.phase >= plan.laps) return "every/phase " + std::to_string(cue.every) + "/" + std::to_string(cue.phase);
            if (!near(cue.phase * lap + cue.start, cue.at, 1e-3)) return "phase and start don't make its time";
            if (!(cue.at < span)) return "a cue past the pattern";
        }
        if (cue.role < -1 || cue.role >= static_cast<int>(in.roles.size())) return "a role that isn't there";
        if (cue.after != 0 && (cue.kind != SoundCue::Kind::moan || !round)) return "only a looping stage's moans sit out laps";
        if (cue.after < 0 || cue.after > maxAfter) return "sits out " + std::to_string(cue.after) + " laps";
        if (cue.role == -1) {
            if (cue.kind == SoundCue::Kind::moan) return "a moan without a character";
            if (cue.kind == SoundCue::Kind::effect ? !contains(in.effects.files, cue.file) : !contains(in.climaxEffects, cue.file))
                return "an effect not from its list";
            if (cue.volume != (cue.kind == SoundCue::Kind::effect ? effectVolume : climaxVolume)) return "an effect's volume";
            effects.push_back(&cue);
            if (cue.kind == SoundCue::Kind::effect) regular.push_back(&cue);
            continue;
        }
        const auto& role = in.roles[std::size_t(cue.role)];
        if (role.silent || !role.voice) return "a cue for a silent character or one without a voice";
        if (cue.kind == SoundCue::Kind::effect) return "an effect on a character";
        if (cue.kind == SoundCue::Kind::moan) {
            if (!contains(expectedMoans(in, role), cue.file)) return "a moan from the wrong set: " + cue.file;
            if (role.mouthBusy && !contains(role.voice->muffled, cue.file)) return "a muffled moan not from a muffled set";
            if (!role.mouthBusy && contains(role.voice->muffled, cue.file)) return "a muffled sound with the mouth free";
        } else {
            const auto& set = role.mouthBusy ? role.voice->muffledOrgasm : role.voice->orgasm.empty() ? role.voice->moans(Intensity::hot) : role.voice->orgasm;
            if (!contains(set, cue.file)) return "an orgasm from the wrong set: " + cue.file;
            if (!role.climax && std::any_of(in.roles.begin(), in.roles.end(), [](const PlanRole& r) { return r.climax; }))
                return "an orgasm for a character that doesn't climax";
        }
        voices[cue.role].push_back(&cue);
    }
    // Effects never over each other: each waits until the one before has 90% played (and on beats the track's least
    // gap), also across the pattern's end.
    const auto timing = in.effects.timing;
    const double minGap = secondsOr(in.effects.minGap, 1.2);
    const auto beats = validBeats(in);
    for (std::size_t k = 1; k < effects.size(); ++k) {
        const auto& a = *effects[k - 1];
        const auto& b = *effects[k];
        double needed = .9 * a.fileLength;
        if (timing == OStimEffect::Timing::beats && b.kind == SoundCue::Kind::effect) needed = (std::max)(needed, minGap);
        if (timing == OStimEffect::Timing::after && a.kind == SoundCue::Kind::effect) needed = a.fileLength + secondsOr(in.effects.seconds, 0.);
        if (b.at < a.at + needed - 1e-4) return "two effects over each other at " + text(a.at) + " and " + text(b.at);
    }
    if (round && regular.size() > 0) {
        const auto& last = *regular.back();
        double needed = (std::max)(timing == OStimEffect::Timing::beats ? minGap : 0., .9 * last.fileLength);
        if (timing == OStimEffect::Timing::after) needed = last.fileLength + secondsOr(in.effects.seconds, 0.);
        if (regular.front()->at + span < last.at + needed - 1e-4) return "effects over each other across the pattern's end";
    }
    if (round && repeatsRound(in, regular, in.effects.files)) return "the pattern's last effect in its first's file: " + regular.back()->file;
    // On the beats the track's stroke limits keep, when there are beats: on one, moved to a lap's start from one in the
    // last 0.1 s of the lap before, or on the pattern's last lap pulled back to 0.101 s before its end from one there.
    if (timing == OStimEffect::Timing::beats && !beats.empty()) {
        const auto allowed = strokeBeats(in);
        for (const auto* cue : regular) {
            bool onBeat = false;
            for (const double beat : allowed) {
                const bool late = beat > lap - .101 - 1e-3;
                onBeat = onBeat || near(cue->start, beat, 1e-3) || (near(cue->start, 0., 1e-3) && (late || beat < 1e-3)) ||
                         (late && cue->phase == plan.laps - 1 && near(cue->start, lap - .101, 1e-3));
            }
            if (!onBeat) return "an effect off the beat at " + text(cue->at);
        }
    }
    if (timing == OStimEffect::Timing::beats && beats.empty())
        for (std::size_t k = 1; k < regular.size(); ++k)
            if (regular[k]->at < regular[k - 1]->at + 3.5 - 1e-4) return "SexLab's timer under 3.5 s";
    // Each voice keeps its gap after every sound, across the pattern's end too; its orgasm comes first, and its first
    // moan isn't in the orgasm's file. No moan is heard before its voice from the stage before has ended and a breath:
    // in a looping stage the moans too early sit out laps (`after`), the fewest that clear it; a stage that plays once
    // starts its first moan later.
    for (const auto& [index, cues] : voices) {
        const auto& role = in.roles[std::size_t(index)];
        const float own = role.mouthBusy ? role.voice->muffledDelay : role.voice->delay;
        const double delay = own > 0.f ? std::clamp(double(own), .1, 60.) : double(moanDelay(role.sex, in.stage));
        const double busy = secondsOr(role.busyUntil, 0.), clear = busy + voiceBreath;
        std::vector<const SoundCue*> moans;
        for (std::size_t k = 0; k < cues.size(); ++k) {
            if (cues[k]->kind == SoundCue::Kind::climax && k != 0) return "an orgasm after a moan";
            if (cues[k]->kind == SoundCue::Kind::moan) moans.push_back(cues[k]);
            if (k > 0 && cues[k]->at < cues[k - 1]->at + cues[k - 1]->fileLength + delay - 1e-4)
                return "a moan " + text(cues[k]->at - cues[k - 1]->at - cues[k - 1]->fileLength) + " s after the last, under " + text(delay);
        }
        if (moans.empty()) continue;
        const auto& last = *cues.back();
        if (round && last.kind == SoundCue::Kind::moan && moans.front()->at + span < last.at + last.fileLength + delay - 1e-4)
            return "moans too close across the pattern's end";
        for (const auto* moan : moans) {
            if (busy <= 0. && moan->after != 0) return "a moan sits out laps with no voice from the stage before";
            if (busy <= 0.) continue;
            const int heard = firstLapOf(*moan);
            if (heard < 0 || heard * lap + moan->start < clear - 1e-4)
                return "a moan heard at " + text(heard * lap + moan->start) + " under the voice from the stage before (to " + text(busy) + ")";
            const int skipped = moan->after > 0 ? lastLapOf(*moan, moan->after - 1, false) : -1;
            if (moan->after > 0 && (skipped < 0 || skipped * lap + moan->start >= clear + 1e-4))
                return "a moan sits out more laps (" + std::to_string(moan->after) + ") than the voice before needs";
        }
        if (cues.size() > 1 && cues[0]->kind == SoundCue::Kind::climax && cues[1]->file == cues[0]->file && playable(in, expectedMoans(in, role)) > 1)
            return "a moan straight after its orgasm in the same file: " + cues[1]->file;
        if (round && repeatsRound(in, moans, expectedMoans(in, role))) return "the pattern's last moan in its first's file: " + moans.back()->file;
    }
    return {};
}

StageSounds randomStage(Noise& rng, const Voices& voices) {
    StageSounds in;
    const int band = rng.below(10);
    in.lap = static_cast<float>(band < 3 ? rng.between(.25, 1.) : band < 7 ? rng.between(1., 6.) : band < 9 ? rng.between(6., 40.) : rng.between(40., 300.));
    in.stages = 1 + rng.below(6);
    in.climax = rng.chance(.25);
    in.stage = in.climax ? in.stages : rng.below(in.stages);
    const int count = 1 + rng.below(3);
    const Voice* pool[] = {&voices.femaleClassic, &voices.femaleStyle, &voices.maleClassic, &voices.ostimFemale, &voices.empty, nullptr};
    for (int r = 0; r < count; ++r) {
        PlanRole role;
        role.voice = pool[rng.below(6)];
        role.sex = role.voice && !role.voice->female ? Sex::male : rng.chance(.1) ? Sex::creature : Sex::female;
        role.silent = rng.chance(.15);
        role.mouthBusy = rng.chance(.25);
        role.kissOnly = role.mouthBusy && rng.chance(.4);
        role.submissive = rng.chance(.3);
        role.climax = rng.chance(.6);
        role.fast = rng.chance(.25);
        role.slow = rng.chance(.25);
        in.roles.push_back(role);
    }
    const int kind = rng.below(10);
    if (kind < 6) {
        // a steady rhythm
        const int per = 1 + rng.below(4);
        const double offset = rng.uniform() * in.lap / per;
        for (int k = 0; k < per; ++k) in.beats.times.push_back(static_cast<float>(std::fmod(offset + k * double(in.lap) / per, in.lap)));
        std::sort(in.beats.times.begin(), in.beats.times.end());
    } else if (kind < 8) {
        // anything, crowded too
        const int many = rng.below(40);
        for (int k = 0; k < many; ++k) in.beats.times.push_back(static_cast<float>(rng.uniform() * in.lap));
        std::sort(in.beats.times.begin(), in.beats.times.end());
    }
    const int effects = rng.below(10);
    in.effects.files = named(rng.chance(.5) ? "fx\\sex\\" : "fx\\oral\\", effects);
    if (rng.chance(.1)) in.effects.files.push_back("fx\\broken.wav");
    const int timing = rng.below(10);
    in.effects.timing = timing < 7 ? OStimEffect::Timing::beats : timing < 9 ? OStimEffect::Timing::after : OStimEffect::Timing::every;
    in.effects.seconds = static_cast<float>(rng.between(0., 2.));
    if (rng.chance(.7)) in.climaxEffects = named("fx\\orgasm\\", 2);
    in.seed = (std::uint64_t(rng.next()) << 32) | rng.next();
    in.length = lengthFor;
    // SexLab's 1.2 s between effects, OStim's none, anything, or garbage; OStim's stroke limits; a voice still playing
    // from the stage before.
    const int gap = rng.below(5);
    if (gap == 1) in.effects.minGap = 0.f;
    if (gap == 2) in.effects.minGap = static_cast<float>(rng.between(0., 3.));
    if (gap == 3) in.effects.minGap = rng.chance(.5) ? std::nanf("") : -1.f;
    if (rng.chance(.15)) {
        in.effects.strokeMin = static_cast<float>(rng.between(0., 1.5));
        if (rng.chance(.5)) in.effects.strokeMax = in.effects.strokeMin + static_cast<float>(rng.between(0., 2.));
    }
    for (auto& role : in.roles)
        if (rng.chance(.3)) role.busyUntil = rng.chance(.05) ? std::nanf("") : static_cast<float>(rng.between(0., 8.));
    // Now and then a stage that plays once, or a voice from the stage before that outlasts this stage's pattern.
    in.once = rng.chance(.15);
    if (rng.chance(.05) && !in.roles.empty()) in.roles[0].busyUntil = static_cast<float>(rng.between(20., 120.));
    return in;
}

void planning() {
    check(patternLaps(.25f) == 64 && patternLaps(.1f) == 64 && patternLaps(2.f) == 10 && patternLaps(13.f) == 2 && patternLaps(14.f) == 1 &&
              patternLaps(100.f) == 1 && patternLaps(0.f) == 1 && patternLaps(std::nanf("")) == 1,
          "pattern laps: about 20 s, 1 to 64");
    check(moanDelay(Sex::female, 0) == 4.f && moanDelay(Sex::male, 0) == 5.f && moanDelay(Sex::creature, 0) == 3.f && near(moanDelay(Sex::female, 3), 3.4, 1e-6) &&
              moanDelay(Sex::male, 50) == .8f && moanDelay(Sex::female, -4) == 4.f,
          "moan delay: 4 s female, 5 s male, 0.2 s less a stage, never under 0.8 s");
    check(moanIntensity(0, 3, false, false, false, false, false) == Intensity::mild && moanIntensity(1, 3, false, false, false, false, false) == Intensity::medium &&
              moanIntensity(2, 3, false, false, false, false, false) == Intensity::hot && moanIntensity(0, 1, false, false, false, false, false) == Intensity::medium &&
              moanIntensity(3, 3, true, false, false, false, false) == Intensity::hot && moanIntensity(0, 3, false, true, true, false, false) == Intensity::medium &&
              moanIntensity(0, 3, false, true, false, false, false) == Intensity::mild && moanIntensity(0, 3, false, false, false, true, false) == Intensity::medium &&
              moanIntensity(2, 3, false, false, false, false, true) == Intensity::medium && moanIntensity(2, 3, false, false, false, true, false) == Intensity::hot &&
              moanIntensity(0, 0, false, false, false, false, true) == Intensity::mild,
          "intensity: thirds of the scene, climax hot, submissive classic mild -> medium, posfast hotter, posslow milder");

    const Voices voices;
    // A plain stage: two characters, a clear rhythm.
    {
        StageSounds in;
        in.lap = 2.f;
        in.stage = 1;
        in.stages = 3;
        in.roles = {{Sex::female, &voices.femaleStyle}, {Sex::male, &voices.maleClassic}};
        in.beats.times = {.3f, 1.3f};
        in.effects.files = named("fx\\sex\\", 9);
        in.seed = soundSeed("Test pack", 1);
        in.length = [](const std::string& file) { return file.rfind("fx", 0) == 0 ? .9f : 1.5f; };
        const auto plan = planStage(in);
        std::size_t effects = 0, moans[2] = {0, 0};
        for (const auto& cue : plan.cues) {
            if (cue.kind == SoundCue::Kind::effect) ++effects;
            if (cue.kind == SoundCue::Kind::moan) ++moans[cue.role];
        }
        const auto problem = planProblems(in, plan);
        check(plan.laps == 10 && problem.empty(), "a 2 s stage: a 10-lap pattern that keeps every rule" + (problem.empty() ? "" : ": " + problem));
        check(effects == 10 && moans[0] >= 3 && moans[1] >= 2, "beats 1 s apart, effects at least 1.2 s apart: every other beat, 10 effects; " +
                                                                    std::to_string(moans[0]) + " and " + std::to_string(moans[1]) + " moans");
        check(samePlan(plan, planStage(in)), "the same input: the same plan");
        auto other = in;
        other.seed = soundSeed("Another pack", 1);
        check(!samePlan(plan, planStage(other)), "another pack's seed: another plan");
        bool medium = true;
        for (const auto& cue : plan.cues)
            if (cue.kind == SoundCue::Kind::moan && cue.role == 0) medium = medium && contains(voices.femaleStyle.medium, cue.file);
        check(medium, "the middle stage of three: medium moans (P+'s Low)");
    }
    // Climax: two who climax on a 1 s lap.
    {
        StageSounds in;
        in.lap = 1.f;
        in.stage = 3;
        in.stages = 3;
        in.climax = true;
        in.roles = {{Sex::female, &voices.femaleStyle}, {Sex::male, &voices.maleClassic}};
        in.roles[0].climax = in.roles[1].climax = true;
        in.beats.times = {.4f};
        in.effects.files = named("fx\\sex\\", 9);
        in.climaxEffects = named("fx\\orgasm\\", 2);
        in.seed = 99;
        in.length = [](const std::string&) { return 1.1f; };
        const auto plan = planStage(in);
        int climaxes = 0, orgasmEffects = 0;
        for (const auto& cue : plan.cues)
            if (cue.kind == SoundCue::Kind::climax) {
                ++climaxes;
                if (cue.role == -1) ++orgasmEffects;
            }
        const auto problem = planProblems(in, plan);
        check(problem.empty() && climaxes == 3 && orgasmEffects == 1,
              "climax on a 1 s lap: both voices' orgasms and one orgasm effect (the second doesn't fit the first lap)" + (problem.empty() ? "" : ": " + problem));
        bool hot = true;
        for (const auto& cue : plan.cues)
            if (cue.role == 1) hot = hot && contains(voices.maleClassic.hot, cue.file);
        check(hot, "a classic voice with no orgasm set climaxes and moans hot");
    }
    // Mouths.
    {
        StageSounds in;
        in.lap = 3.f;
        in.roles = {{Sex::female, &voices.ostimFemale}, {Sex::female, &voices.femaleClassic}, {Sex::female, &voices.femaleStyle}};
        for (auto& role : in.roles) role.mouthBusy = true;
        in.roles[0].kissOnly = true;
        in.seed = 5;
        in.length = [](const std::string&) { return .8f; };
        auto plan = planStage(in);
        std::set<int> who;
        for (const auto& cue : plan.cues) who.insert(cue.role);
        check(who == std::set<int>{2}, "busy mouths: OStim's sucking sound not for a kiss, a classic voice silent, a style muffled");
        in.roles[0].kissOnly = false;
        plan = planStage(in);
        double gap = 1e9, previous = -1.;
        for (const auto& cue : plan.cues)
            if (cue.role == 0) {
                if (previous >= 0.) gap = (std::min)(gap, double(cue.at) - previous - .8);
                previous = cue.at;
            }
        check(previous >= 0. && near(gap, 1., .61) && planProblems(in, plan).empty(), "OStim's oral sucking sound at its own interval (1 s)");
    }
    // Garbage in.
    {
        StageSounds in;
        in.roles = {{Sex::female, &voices.femaleStyle}};
        in.length = lengthFor;
        in.effects.files = named("fx\\sex\\", 3);
        bool empty = true;
        for (const float lap : {0.f, .2f, -3.f, std::nanf(""), 1e9f, std::numeric_limits<float>::infinity()}) {
            in.lap = lap;
            const auto plan = planStage(in);
            empty = empty && plan.cues.empty() && plan.laps >= 1;
        }
        in.lap = 2.f;
        in.length = nullptr;
        empty = empty && planStage(in).cues.empty();
        in.length = [](const std::string&) { return std::nanf(""); };
        empty = empty && planStage(in).cues.empty();
        check(empty, "laps under 0.25 s, not a number or huge, no lengths: an empty plan");
        in.length = lengthFor;
        in.beats.times = {-1.f, std::nanf(""), 5.f, 1.f, 1.f, 1.f};
        in.effects.seconds = std::nanf("");
        const auto plan = planStage(in);
        check(planProblems(in, plan).empty(), "beats outside the lap, repeated or not numbers: ignored");
        StageSounds crowd;
        crowd.lap = 7000.f;
        crowd.length = [](const std::string&) { return .06f; };
        crowd.effects.files = named("fx\\", 3);
        crowd.effects.timing = OStimEffect::Timing::after;
        crowd.roles = {{Sex::female, &voices.femaleStyle}};
        const auto big = planStage(crowd);
        check(big.cues.size() <= 1024, "a 7000 s lap of 0.06 s sounds: capped at 1024 cues (" + std::to_string(big.cues.size()) + ")");
    }
    // A stroke at a lap's end (the importer moves a block that starts in a lap's last 0.1 s) keeps its effect: on the
    // next lap's start, or on the pattern's last lap a moment earlier.
    {
        StageSounds in;
        in.lap = 15.f;
        in.beats.times = {3.f, 6.f, 9.f, 12.f, 14.99f};
        in.effects.files = named("fx\\hj\\", 9);
        in.length = [](const std::string&) { return .9f; };
        in.seed = 7;
        auto plan = planStage(in);
        bool back = false;
        for (const auto& cue : plan.cues) back = back || near(cue.start, 15. - .101, 1e-4);
        check(plan.laps == 1 && plan.cues.size() == 5 && back && planProblems(in, plan).empty(),
              "a 15 s lap's stroke at 14.99 s keeps its effect, 0.101 s before the lap's end (" + std::to_string(plan.cues.size()) + " effects)");
        in.lap = 10.f;
        in.beats.times = {1.678f, 3.321f, 5.015f, 6.678f, 8.329f, 9.995f};
        plan = planStage(in);
        bool next = false;
        back = false;
        for (const auto& cue : plan.cues) {
            next = next || (cue.phase == 1 && cue.start == 0.f);
            back = back || (cue.phase == 1 && near(cue.start, 10. - .101, 1e-4));
        }
        check(plan.laps == 2 && next && back && planProblems(in, plan).empty(),
              "a 10 s lap's stroke at 9.995 s: on the second lap's start, and 0.101 s before the pattern's end");
    }
    // Climax stages as the importer lays them: nothing in a lap's last 0.1 s for it to move, so no voice is heard over
    // its own orgasm as the stage starts (one did when a moan moved from the pattern's last lap to its first).
    {
        Tally laid{"climax stages: nothing for the importer to move, no voice over itself on the first lap"};
        for (int seed = 0; seed < 3000; ++seed) {
            StageSounds in;
            in.lap = static_cast<float>(.6 + (seed % 71) * .09);
            in.stage = in.stages = 3;
            in.climax = true;
            in.roles = {{Sex::male, &voices.maleClassic}, {Sex::female, &voices.femaleStyle}};
            in.roles[0].climax = in.roles[1].climax = true;
            for (int k = 0; k < 3; ++k) in.beats.times.push_back(static_cast<float>(in.lap * (k + .37) / 3.));
            in.effects.files = named("fx\\sex\\", 9);
            in.climaxEffects = named("fx\\orgasm\\", 2);
            in.length = lengthFor;
            in.seed = soundSeed("Pack " + std::to_string(seed), 3);
            int moved = 0;
            std::vector<std::pair<double, double>> heard[2];  // each voice's sounds on the first lap
            for (auto cue : planStage(in).cues) {
                if (in.lap - cue.start < .1f && cue.every != 0) {  // game/library.cpp addSceneSounds
                    ++moved;
                    cue.start = 0.f;
                    if (cue.every > 1) cue.phase = (cue.phase + 1) % cue.every;
                }
                if (cue.role >= 0 && (cue.every <= 1 || cue.phase == 0)) heard[cue.role].push_back({cue.start, cue.start + cue.fileLength});
            }
            bool over = false;
            for (auto& sounds : heard) {
                std::sort(sounds.begin(), sounds.end());
                for (std::size_t k = 1; k < sounds.size(); ++k) over = over || sounds[k].first < sounds[k - 1].second - 1e-6;
            }
            laid.add(moved == 0 && !over, std::to_string(moved) + " moved (seed " + std::to_string(seed) + ", lap " + text(in.lap) + ")");
        }
        laid.report();
    }
    // Climax laps too short for everyone's moment: each who climaxes gets an orgasm when its moment (0.1 s, 0.45 s,
    // ...) is in the lap, as the planner had it before it kept out of the lap's last 0.1 s, a beat there or none; one
    // that would start in that last moment comes just before it, as the importer used to move it. Nobody's moan comes
    // over their own orgasm.
    {
        const auto climax = [&](float lap, int count, std::vector<float> beats) {
            StageSounds in;
            in.lap = lap;
            in.stage = in.stages = 2;
            in.climax = true;
            for (int r = 0; r < count; ++r) {
                in.roles.push_back({r % 2 ? Sex::male : Sex::female, r % 2 ? &voices.maleClassic : &voices.femaleStyle});
                in.roles.back().climax = true;
            }
            in.beats.times = std::move(beats);
            in.effects.files = named("fx\\sex\\", 9);
            in.climaxEffects = named("fx\\orgasm\\", 2);
            in.length = [](const std::string&) { return 1.5f; };
            in.seed = 99;
            return std::make_pair(in, planStage(in));
        };
        const auto orgasms = [](const SoundPlan& plan, int role) {
            std::vector<double> out;
            for (const auto& cue : plan.cues)
                if (cue.kind == SoundCue::Kind::climax && cue.role == role) out.push_back(cue.start);
            return out;
        };
        Tally room{"short climax laps: an orgasm for each whose moment is in the lap (before its last 0.02 s)"};
        int none = 0, cases = 0, planned = 0;
        for (int step = 0; step <= 30; ++step) {
            const float lap = .25f + .05f * step;
            for (int count = 1; count <= 3; ++count)
                for (int beat = 0; beat < 3; ++beat) {
                    const auto [in, plan] = climax(lap, count, beat == 0 ? std::vector<float>{} : std::vector<float>{lap * (beat == 1 ? .3f : .85f)});
                    int voiced = 0, expected = 0;
                    for (int r = 0; r < count; ++r) {
                        voiced += static_cast<int>(orgasms(plan, r).size());
                        expected += .1 + .35 * r <= lap - .02 ? 1 : 0;
                    }
                    const auto problem = planProblems(in, plan);
                    room.add(voiced == expected && problem.empty(), "lap " + text(lap) + ", " + std::to_string(count) + " climaxing, " + std::to_string(voiced) +
                                                                        " orgasms" + (problem.empty() ? "" : ": " + problem));
                    ++cases;
                    planned += voiced;
                    none += voiced == 0 ? 1 : 0;
                }
        }
        room.report();
        check(none == 0, "no short climax lap is left without an orgasm (" + std::to_string(planned) + " orgasms in " + std::to_string(cases) + " cases)");
        const auto alone = climax(.6f, 1, {.51f}).second, pair = climax(1.f, 2, {.92f}).second, third = climax(.9333f, 2, {.85f}).second;
        const auto at = [](const std::vector<double>& starts, double time) { return starts.size() == 1 && near(starts[0], time, 1e-5); };
        double effect = -1.;
        for (const auto& cue : alone.cues)
            if (cue.kind == SoundCue::Kind::climax && cue.role < 0) effect = cue.start;
        check(at(orgasms(alone, 0), .499) && near(effect, .499, 1e-5) && at(orgasms(pair, 0), .1) && at(orgasms(pair, 1), .899) && at(orgasms(third, 1), .8323),
              "a beat in the lap's last 0.1 s: the orgasm (and its effect) just before it: 0.499 s on a 0.6 s lap, the second at 0.899 s on a 1 s lap");
    }
    // A stage that plays once (the importer keeps only its first lap): one lap, a beat in its last moment keeping its
    // effect just before it, moans to its end though nothing comes round, and every sound its looping plan's first lap
    // has.
    {
        Tally late{"a stage that plays once keeps the effect on a beat in its last 0.1 s"}, first{"a stage that plays once keeps its looping plan's first lap"};
        for (int step = 0; step < 200; ++step) {
            const float lap = .8f + .05f * step;
            for (const float end : {.03f, .05f, .07f, .09f}) {
                StageSounds in;
                in.lap = lap;
                in.once = true;
                in.beats.times = {lap * .25f, lap - end};
                in.effects.files = named("fx\\sex\\", 9);
                in.effects.minGap = 0.f;
                in.length = [](const std::string&) { return .4f; };
                in.seed = 5;
                const auto plan = planStage(in);
                bool kept = false, flat = plan.laps == 1;
                for (const auto& cue : plan.cues) {
                    kept = kept || near(cue.start, lap - .101, 1e-4);
                    flat = flat && cue.every == 1 && cue.phase == 0;
                }
                const auto problem = planProblems(in, plan);
                late.add(kept && flat && problem.empty(), "lap " + text(lap) + ", beat " + text(lap - end) + (problem.empty() ? "" : ": " + problem));
            }
        }
        late.report();
        Noise rng{77};
        int moans = 0, outlasting = 0;
        for (int round = 0; round < 2000; ++round) {
            auto in = randomStage(rng, voices);
            for (auto& role : in.roles) role.busyUntil = 0.f;
            in.once = false;
            const auto looping = planStage(in);
            in.once = true;
            const auto once = planStage(in);
            bool all = true;
            for (const auto& cue : looping.cues) {
                if (cue.phase != 0) continue;
                all = all && std::any_of(once.cues.begin(), once.cues.end(), [&](const SoundCue& other) {
                    return other.kind == cue.kind && other.role == cue.role && other.at == cue.at && other.start == cue.start;
                });
            }
            for (const auto& cue : once.cues)
                if (cue.kind == SoundCue::Kind::moan) {
                    ++moans;
                    // its sound and pause outlast the stage: a pattern that came round would have had no room for it
                    outlasting += cue.fileLength + .8f > in.lap ? 1 : 0;
                }
            const auto problem = planProblems(in, once);
            first.add(all && problem.empty(), "round " + std::to_string(round) + (problem.empty() ? "" : ": " + problem));
        }
        first.report();
        check(moans > 300 && outlasting > 100, "stages that play once: " + std::to_string(moans) + " moans, " + std::to_string(outlasting) +
                                                   " with their sound and pause outlasting the stage");
    }
    // A character still moaning from the stage before: the moans that would start under it sit out the first time
    // round, the rest of the pattern stays as it is, so every later time round keeps its pace (delaying the pattern
    // lengthened one pause in each). A stage that plays once starts its first moan after it instead.
    {
        StageSounds in;
        in.lap = 2.f;
        in.stage = 3;
        in.stages = 5;
        in.roles = {{Sex::male, &voices.maleClassic}, {Sex::female, &voices.femaleStyle}};
        in.beats.times = {.5f, 1.5f};
        in.effects.files = named("fx\\sex\\", 9);
        in.length = [](const std::string& file) { return file.rfind("fx", 0) == 0 ? .9f : 1.6f; };
        in.seed = soundSeed("Leito Cowgirl 2", 3);
        const auto free = planStage(in);
        double planned = 1e9;  // the first moan as planned
        for (const auto& cue : free.cues)
            if (cue.role == 0 && cue.kind == SoundCue::Kind::moan) planned = (std::min)(planned, double(cue.at));
        const double busyUntil = planned + 1., clear = busyUntil + voiceBreath;
        in.roles[0].busyUntil = static_cast<float>(busyUntil);
        const auto busy = planStage(in);
        double heard = 1e9;
        int waiting = 0, untouched = 0;
        for (const auto& cue : busy.cues) {
            if (cue.role == 0 && cue.kind == SoundCue::Kind::moan && firstLapOf(cue) >= 0) heard = (std::min)(heard, firstLapOf(cue) * 2. + cue.start);
            waiting += cue.after > 0 ? 1 : 0;
            untouched += cue.after == 0 && (cue.role != 0 || cue.at >= clear) ? 1 : 0;
        }
        check(planned < 1e8 && samePlan(free, busy, false) && waiting >= 1 && untouched + waiting == static_cast<int>(busy.cues.size()) &&
                  heard >= clear - 1e-4 && planProblems(in, busy).empty(),
              "a voice before playing to " + text(busyUntil) + " s: " + std::to_string(waiting) +
                  " moan(s) before it and a breath sit out the first time round, the pattern otherwise as without it, the first heard at " + text(heard) + " s");
        in.once = true;
        in.lap = 8.f;
        const auto once = planStage(in);
        double soonest = 1e9;
        for (const auto& cue : once.cues)
            if (cue.role == 0 && cue.kind == SoundCue::Kind::moan) soonest = (std::min)(soonest, double(cue.at));
        check(soonest >= clear - 1e-4 && soonest < 8. && planProblems(in, once).empty() &&
                  std::all_of(once.cues.begin(), once.cues.end(), [](const SoundCue& c) { return c.after == 0; }),
              "an 8 s stage that plays once: its first moan after the voice before and a breath (" + text(soonest) + " s), nothing sits out");
        in.once = false;
        in.lap = 2.f;
        in.roles[0].busyUntil = 45.f;  // outlasting the pattern (20 s) twice
        const auto longer = planStage(in);
        heard = 1e9;
        for (const auto& cue : longer.cues)
            if (cue.role == 0 && cue.kind == SoundCue::Kind::moan) heard = (std::min)(heard, firstLapOf(cue) * 2. + cue.start);
        check(samePlan(free, longer, false) && heard >= 45.25 - 1e-4 && planProblems(in, longer).empty() && voiceTails(longer, 2.f, 2)[0] >= 43.f - 1e-4f,
              "a voice before outlasting the pattern: its moans sit out until it ends (first heard at " + text(heard) + " s); the next stage is told it runs on");
        // Longer than a pack lets a block sit out (64 laps, here of 0.25 s): its moans are left out rather than heard
        // over it.
        in.lap = .25f;
        in.beats.times.clear();
        in.roles[0].busyUntil = 0.f;
        const auto quick = planStage(in);
        in.roles[0].busyUntil = 30.f;
        const auto held = planStage(in);
        const auto moansOf = [](const SoundPlan& plan) {
            return std::count_if(plan.cues.begin(), plan.cues.end(), [](const SoundCue& c) { return c.role == 0 && c.kind == SoundCue::Kind::moan; });
        };
        check(moansOf(quick) > 0 && moansOf(held) == 0 && sameButSittingOut(in, held, quick) && planProblems(in, held).empty() &&
                  voiceTails(held, .25f, 2)[0] >= 29.75f - 1e-4f,
              "a voice before longer than 64 laps of 0.25 s: its " + std::to_string(moansOf(quick)) + " moans a pattern left out, the next stage told it runs on");
        // A stage too short to plan (a lap under 0.25 s, such as a P+ stage with a fixed length of 0.2 s) has no sounds of
        // its own, but the voice from the stage before plays on through it: it passes on what is left of that, so the
        // stage after it waits for it too. One too long to plan outlasts any voice; a lap that isn't a positive number
        // lasts no time.
        in.lap = 2.f;
        in.beats.times = {.5f, 1.5f};
        bool passed = true;
        for (const float brief : {.2f, .24f, .01f, 0.f, -1.f, std::nanf(""), 7201.f, 1e30f})
            for (const bool playsOnce : {false, true}) {
                auto between = in;
                between.lap = brief;
                between.once = playsOnce;
                between.roles[0].busyUntil = 3.f;
                between.roles[1].busyUntil = 0.f;
                const auto skipped = planStage(between);
                const auto tails = voiceTails(skipped, brief, 2);
                const double left = brief > 7200.f ? 0. : brief > 0.f ? 3. - brief : 3.;
                passed = passed && skipped.cues.empty() && near(tails[0], left, 1e-5) && tails[1] == 0.f;
            }
        auto between = in;
        between.lap = .2f;
        between.once = true;
        between.roles[0].busyUntil = static_cast<float>(busyUntil + .2);
        const auto left = voiceTails(planStage(between), .2f, 2);
        in.roles[0].busyUntil = left[0];
        const auto after = planStage(in);
        heard = 1e9;
        for (const auto& cue : after.cues)
            if (cue.role == 0 && cue.kind == SoundCue::Kind::moan && firstLapOf(cue) >= 0) heard = (std::min)(heard, firstLapOf(cue) * 2. + cue.start);
        check(passed && planned < clear - 1e-4 && heard >= clear - 1e-4 && heard < 1e8 && planProblems(in, after).empty(),
              "a stage too short to plan passes on what is left of the voice before (" + text(left[0]) + " s of " + text(busyUntil + .2) +
                  " after 0.2 s): the stage after it first moans at " + text(heard) + " s, not at " + text(planned) + " s");
    }
    // OStim plays its thrust on every thrust: 23 beats a 10 s lap, 0.32 s sounds. SexLab's 1.2 s gap takes one in three.
    {
        StageSounds in;
        in.lap = 10.f;
        for (int k = 0; k < 23; ++k) in.beats.times.push_back(static_cast<float>(.2 + k * .4333));
        in.length = [](const std::string&) { return .32f; };
        in.seed = 7;
        OStimEffect thrust;
        thrust.files = named("fx\\ostim\\thrust\\", 11);
        in.effects = effectTrack(thrust);
        const auto every = planStage(in);
        const auto problem = planProblems(in, every);
        in.effects = EffectTrack{};
        in.effects.files = thrust.files;
        const auto sexLab = planStage(in);
        check(every.cues.size() == 46 && problem.empty() && sexLab.cues.size() == 15 && planProblems(in, sexLab).empty(),
              "OStim's peak sound on all 46 thrusts of its pattern (" + std::to_string(every.cues.size()) + "); SexLab's 1.2 s gap, 15 (" +
                  std::to_string(sexLab.cues.size()) + ")" + problem);
    }
    // OStim's bonedistance sound only on strokes within its minInterval and maxInterval, timed from the beat before.
    {
        StageSounds in;
        in.lap = 4.f;
        in.beats.times = {.2f, .6f, 1.8f, 2.2f, 3.4f};  // strokes of 0.8, 0.4, 1.2, 0.4 and 1.2 s
        in.length = [](const std::string&) { return .3f; };
        in.seed = 3;
        OStimEffect rub;
        rub.files = named("fx\\rub\\", 5);
        const auto tenths = [&](float least, float most) {  // where the effects start in the lap
            rub.strokeMin = least;
            rub.strokeMax = most;
            in.effects = effectTrack(rub);
            const auto plan = planStage(in);
            std::set<long> starts;
            for (const auto& cue : plan.cues) starts.insert(std::lround(cue.start * 10.f));
            return planProblems(in, plan).empty() ? starts : std::set<long>{-1};
        };
        check(tenths(.05f, 0.f) == std::set<long>{2, 6, 18, 22, 34} && tenths(1.f, 0.f) == std::set<long>{18, 34} && tenths(.05f, .5f) == std::set<long>{6, 22} &&
                  tenths(.5f, 1.f) == std::set<long>{2} && tenths(2.f, 0.f).empty(),
              "a bonedistance sound: on strokes within its intervals only, none when no stroke is");
    }
    // A classic voice's orgasm is one of its hot moans: its next moan is never the same file. Nor does a pattern of a
    // small set end in its first's file as it comes round, when another file would do.
    {
        Voice neutral;
        neutral.name = "Neutral";
        neutral.female = false;
        neutral.classic = true;
        neutral.mild = named("n\\mild\\", 20);
        neutral.medium = named("n\\medium\\", 20);
        neutral.hot = named("n\\hot\\", 24);
        Tally again{"a classic voice's first moan after its orgasm is another file"}, round{"a 3 to 5 file set's pattern keeps every rule"};
        int left = 0, rounds = 0;
        for (int seed = 0; seed < 3000; ++seed) {
            StageSounds in;
            in.lap = 2.f;
            in.stage = in.stages = 3;
            in.climax = true;
            in.roles = {{Sex::male, &neutral}};
            in.roles[0].climax = true;
            in.length = lengthFor;
            in.seed = soundSeed("Pack " + std::to_string(seed), 3);
            const auto plan = planStage(in);
            const bool other = plan.cues.size() < 2 || plan.cues[0].file != plan.cues[1].file;
            again.add(other, other ? "" : "seed " + std::to_string(seed) + ": " + plan.cues[0].file);
            StageSounds few;
            few.lap = static_cast<float>(.5 + (seed % 97) * .13);
            const int per = 1 + seed % 4;
            for (int k = 0; k < per; ++k) few.beats.times.push_back(static_cast<float>(k * double(few.lap) / per + .05));
            few.effects.files = named("fx\\few\\", 3 + seed % 3);
            few.effects.minGap = 0.f;  // more effects than files
            few.length = lengthFor;
            few.seed = soundSeed("Pack " + std::to_string(seed), 1);
            const auto small = planStage(few);
            const auto problem = planProblems(few, small);
            round.add(problem.empty(), problem + " (seed " + std::to_string(seed) + ")");
            if (small.cues.size() < 3 || playable(few, few.effects.files) < 3) continue;
            ++rounds;
            left += small.cues.front().file == small.cues.back().file ? 1 : 0;
        }
        again.report();
        round.report();
        std::printf("         (patterns of 3 or more files still ending in their first's, no other file fitting: %d of %d)\n", left, rounds);
    }
    // Thousands of stages.
    Tally rules{"stage plans keep every rule"}, same{"the same seed gives the same plan"},
        unchanged{"a looping stage after another: the plan without busyUntil, but for the laps its first moans sit out"};
    Noise rng{2026};
    int differ = 0, compared = 0, withEffects = 0, withMoans = 0, withClimax = 0, once = 0, waiting = 0;
    for (int round = 0; round < 4000; ++round) {
        const auto in = randomStage(rng, voices);
        const auto plan = planStage(in);
        const auto problem = planProblems(in, plan);
        rules.add(problem.empty(), problem + " (round " + std::to_string(round) + ", lap " + text(in.lap) + ")");
        same.add(samePlan(plan, planStage(in)), "round " + std::to_string(round));
        once += in.once ? 1 : 0;
        if (!in.once) {
            auto fresh = in;
            for (auto& role : fresh.roles) role.busyUntil = 0.f;
            unchanged.add(sameButSittingOut(in, plan, planStage(fresh)), "round " + std::to_string(round));
            for (const auto& cue : plan.cues) waiting += cue.after > 0 ? 1 : 0;
        }
        auto reseeded = in;
        reseeded.seed ^= 0x5DEECE66Dull;
        const auto other = planStage(reseeded);
        if (plan.cues.size() > 2) {
            ++compared;
            differ += samePlan(plan, other) ? 0 : 1;
        }
        for (const auto& cue : plan.cues) {
            withEffects += cue.kind == SoundCue::Kind::effect;
            withMoans += cue.kind == SoundCue::Kind::moan;
            withClimax += cue.kind == SoundCue::Kind::climax;
        }
    }
    rules.report();
    same.report();
    unchanged.report();
    check(once > 300 && waiting > 300, "the random stages had stages that play once (" + std::to_string(once) + ") and moans sitting out laps (" +
                                            std::to_string(waiting) + ")");
    check(compared > 1000 && differ * 10 > compared * 9, "another seed changes the plan (" + std::to_string(differ) + " of " + std::to_string(compared) + ")");
    check(withEffects > 10000 && withMoans > 5000 && withClimax > 500,
          "the random stages had effects, moans and climaxes (" + std::to_string(withEffects) + ", " + std::to_string(withMoans) + ", " + std::to_string(withClimax) + ")");
}

// Stage changes over three stages, each planned on its own, the next told how long each voice from the one before
// still plays (voiceTails() into PlanRole::busyUntil). Whichever lap each stage ends on, no character's moan is heard
// while its own sound from the stages before still plays: a voice that outlasts the middle stage's first lap too. An
// orgasm may be: SexLab's is too. A looping stage's later times round are as they would be without the stage before.
void stageChanges() {
    const Voices voices;
    Tally clear{"stage changes: no moan heard over its own character's sound from the stage before"},
        through{"three stages: no moan heard over its character's sound from either stage before"},
        covered{"voiceTails: at least how long each voice plays on, whichever lap the stage ends on (the voice it carried too)"},
        kept{"the next stages keep every rule"}, later{"a looping next stage: as planned without the stage before, but for the laps moans sit out"};
    Noise rng{4242};
    long long cases = 0, chains = 0, without = 0;
    // When a character's sound from a plan ends, seconds into the next stage, if the plan's stage is left at the end of
    // lap `last`: its own cues as they play (laps sat out too), and its voice from the stage before, which ends
    // `carried` seconds into this one.
    const auto endOf = [](const SoundPlan& plan, double lap, int last, int role, double carried) {
        double end = carried - (last + 1) * lap;
        for (const auto& cue : plan.cues) {
            const int on = cue.role == role ? lastLapOf(cue, last) : -1;
            if (on >= 0) end = (std::max)(end, (on - last - 1) * lap + cue.start + cue.fileLength);
        }
        return end;
    };
    // The first moan heard, seconds into the stage.
    const auto firstMoan = [](const SoundPlan& plan, double lap, int role) {
        double at = 1e9;
        for (const auto& cue : plan.cues)
            if (const int heard = cue.role == role && cue.kind == SoundCue::Kind::moan ? firstLapOf(cue) : -1; heard >= 0)
                at = (std::min)(at, heard * lap + cue.start);
        return at;
    };
    for (int round = 0; round < 3000; ++round) {
        auto first = randomStage(rng, voices);
        first.climax = false;
        first.stage = rng.below(first.stages);
        for (auto& role : first.roles) role.busyUntil = 0.f;  // the scene's first stage
        // The same characters and voices; each stage changes what they do.
        const auto following = [&](int stage) {
            auto next = randomStage(rng, voices);
            next.roles = first.roles;
            for (auto& role : next.roles) {
                role.mouthBusy = rng.chance(.25);
                role.silent = rng.chance(.1);
            }
            next.stages = first.stages;
            next.stage = next.climax ? next.stages : (std::min)(stage + 1, next.stages - 1);
            return next;
        };
        auto second = following(first.stage), third = following(second.stage);
        const auto roles = first.roles.size();
        const auto planA = planStage(first);
        const auto tailsA = voiceTails(planA, first.lap, roles);
        const auto unaware = planStage(second);
        for (std::size_t r = 0; r < roles; ++r) second.roles[r].busyUntil = tailsA[r];
        const auto planB = planStage(second);
        const auto tailsB = voiceTails(planB, second.lap, roles);
        for (std::size_t r = 0; r < roles; ++r) third.roles[r].busyUntil = tailsB[r];
        const auto planC = planStage(third);
        auto problem = planProblems(second, planB);
        if (problem.empty()) problem = planProblems(third, planC);
        kept.add(problem.empty(), problem + " (round " + std::to_string(round) + ")");
        if (!second.once) later.add(sameButSittingOut(second, planB, unaware), "round " + std::to_string(round));
        for (int last = 0; last < (first.once ? 1 : 2 * planA.laps); ++last)
            for (std::size_t r = 0; r < roles; ++r) {
                const int role = static_cast<int>(r);
                const double end = endOf(planA, first.lap, last, role, 0.);
                if (end <= 0.) continue;
                ++cases;
                covered.add(end <= tailsA[r] + 1e-4, text(end) + " past " + text(tailsA[r]));
                clear.add(firstMoan(planB, second.lap, role) >= end - 1e-4, "round " + std::to_string(round) + ", last lap " + std::to_string(last));
                without += firstMoan(unaware, second.lap, role) < end - 1e-4 ? 1 : 0;
            }
        // The first stage's voice, whichever lap it ended on, carried through the second into the third.
        for (int last = 0; last < (second.once ? 1 : 2 * planB.laps); ++last)
            for (std::size_t r = 0; r < roles; ++r) {
                const int role = static_cast<int>(r);
                const double end = endOf(planB, second.lap, last, role, tailsA[r]);
                if (end <= 0.) continue;
                ++chains;
                covered.add(end <= tailsB[r] + 1e-4, text(end) + " past " + text(tailsB[r]) + " (second stage)");
                through.add(firstMoan(planC, third.lap, role) >= end - 1e-4, "round " + std::to_string(round) + ", last lap " + std::to_string(last));
            }
    }
    clear.report();
    through.report();
    covered.report();
    kept.report();
    later.report();
    check(without > 0, "without busyUntil, a moan starts over the voice before in " + std::to_string(without) + " of " + std::to_string(cases) +
                           " (stage change, last lap, character) cases; " + std::to_string(chains) + " carried on to a third stage");
}

// ---- choices --------------------------------------------------------------------------------------------------------

void choices() {
    check(slalEffect("Squishing") == Effect::squish && slalEffect(" squishing ") == Effect::squish && slalEffect("SexMix") == Effect::mix &&
              slalEffect("SUCKING") == Effect::suck && slalEffect("Squirting") == Effect::squirt && slalEffect("none") == Effect::none &&
              !slalEffect("") && !slalEffect("Squish"),
          "SLAL's sound names, any case; empty and unknown say nothing");
    using Tags = std::vector<std::string>;
    check(stageEffect("none", "Squishing", {}, {}) == Effect::none && stageEffect("", "Sucking", {}, {}) == Effect::suck &&
              stageEffect("Bogus", "SexMix", {}, {}) == Effect::mix,
          "the SLAL stage's sound first (none included), then the scene's");
    check(stageEffect("", "", {Tags{"pVaginal"}, Tags{"aOral", "bKissing"}}, {"oral"}) == Effect::mix &&
              stageEffect("", "", {Tags{"AORAL"}, Tags{}}, {"vaginal"}) == Effect::suck && stageEffect("", "", {Tags{"aAnal"}}, {}) == Effect::squish,
          "P+ position tags: oral and penetration mix, oral sucks, penetration squishes (and beat the stage's tags)");
    check(stageEffect("", "", {Tags{"bKissing"}}, {"Blowjob", "Vaginal"}) == Effect::mix && stageEffect("", "", {}, {"cunnilingus"}) == Effect::suck &&
              stageEffect("", "", {}, {"Anal"}) == Effect::squish && stageEffect("", "", {Tags{"bKissing"}}, {"kissing", "foreplay"}) == Effect::none,
          "P+ stage tags next; a kiss stays quiet (no 'always squish')");
    check(mouthBusy({"aOral"}) && mouthBusy({"x", "aSuckingToes"}) && mouthBusy({"ADEEPTHROAT"}) && mouthBusy({"aLickingShaft"}) && !mouthBusy({"pOral"}) && !mouthBusy({}),
          "P+'s busy-mouth tags");
    const OStimSounds none;
    const auto action = [](std::string type, int actor, int target = -1) {
        SceneAction a;
        a.type = std::move(type);
        a.actor = actor;
        a.target = target;
        return a;
    };
    check(ostimEffectKind(none, {action("vaginalsex", 0, 1)}) == Effect::squish && ostimEffectKind(none, {action("BlowJob", 1, 0)}) == Effect::suck &&
              ostimEffectKind(none, {action("analsex", 0, 1), action("cunnilingus", 2, 1)}) == Effect::mix &&
              ostimEffectKind(none, {action("kissing", 0, 1), action("holdinghand", 0, 1)}) == Effect::none,
          "OStim without its data: effects from action names");
    auto muted = action("vaginalsex", 0, 1);
    muted.muted = true;
    check(ostimEffectKind(none, {muted}) == Effect::none, "a muted action plays no effect");
    const auto roles = ostimRoles(none, {action("blowjob", 1, 0), action("kissing", 2, 3), action("vaginalsex", 7, 9), action("sex", 4)}, 5);
    check(roles.size() == 5 && roles[1].moan && roles[1].muffled && roles[1].oral && roles[0].moan && !roles[0].muffled && roles[2].muffled && !roles[2].oral &&
              roles[3].muffled && roles[4].moan,
          "OStim without its data: who moans, who is muffled, oral or a kiss; a target left out is the actor; indices out of range ignored");
}

void voicesForScene() {
    std::vector<Voice> voices(6);
    const char* names[] = {"A", "B", "C", "D", "E", "F"};
    for (std::size_t i = 0; i < voices.size(); ++i) {
        voices[i].name = names[i];
        voices[i].female = i < 4;
        voices[i].mild = {std::string(names[i]) + ".wav"};
    }
    voices[3].mild.clear();  // no moans: never picked
    const std::vector<Sex> scene = {Sex::female, Sex::female, Sex::male, Sex::creature, Sex::female, Sex::female};
    const auto picked = pickVoices(voices, scene, "Pack");
    bool ok = picked.size() == 6 && picked[3] == -1 && picked[2] >= 4;
    std::set<int> firstThree;
    for (const int r : {0, 1, 4}) {
        ok = ok && picked[std::size_t(r)] >= 0 && picked[std::size_t(r)] < 3;
        firstThree.insert(picked[std::size_t(r)]);
    }
    check(ok && firstThree.size() == 3 && picked[5] >= 0 && picked[5] < 3, "voices: by sex, each once while others are left, none for a creature or a silent voice");
    check(picked == pickVoices(voices, scene, "Pack"), "the same pack picks the same voices");
    std::set<std::vector<int>> seen;
    for (int pack = 0; pack < 40; ++pack) seen.insert(pickVoices(voices, scene, "Pack " + std::to_string(pack)));
    check(seen.size() > 5, "other packs pick other voices (" + std::to_string(seen.size()) + " ways in 40 packs)");
    check(pickVoices({}, scene, "x") == std::vector<int>(6, -1), "no voices at all: none");
    check(voiceSummary({"Female 1", "Male 1", "Creature"}, {&voices[0], &voices[4], nullptr}) == "Female 1 A, Male 1 E" &&
              voiceSummary({}, {&voices[1]}) == "B" && voiceSummary({"x"}, {}).empty(),
          "the summary: \"Female 1 A, Male 1 E\"");
    check(soundSeed("Pack", 0, 0) != soundSeed("Pack", 1, 0) && soundSeed("Pack", 0, 0) != soundSeed("Pack", 0, 1) &&
              soundSeed("Pack", 0, 0) != soundSeed("Pack ", 0, 0) && soundSeed("Pack", 2, 3) == soundSeed("Pack", 2, 3),
          "seeds differ by pack, stage and role, and repeat");
}

// ---- OSoundtracks -----------------------------------------------------------------------------------------------------

void soundtrackLines(const fs::path& scratch) {
    auto tracks = readSoundtracks(
        "\xEF\xBB\xBF;OSoundtracks-Expansion-Sounds-SA\r\n;SoundKey = Commented|Song|\r\n\r\n[Section]\r\nSoundKey = ShadowmanBallroombachata|senorita|\r\n"
        "soundkey=Upper|Song Two|LOOP\r\n  SoundKey  =  Spaced  |  Song Three  |  5  \r\nSoundKey = NoPlayback|Song Four\r\nSoundKey = KeyOnly\r\n"
        "SoundKey = |NoKey|\r\nSoundKey = NoSong||loop\r\nSoundKey = Commented|Song Five|loop ; a comment\r\nOther = Not|A|Track\r\n"
        "SoundKey = Extra|Song Six|loop|more|fields");
    const auto has = [&](const std::string& key, const std::string& name, bool loop) {
        return std::any_of(tracks.begin(), tracks.end(), [&](const Soundtrack& t) { return t.key == key && t.name == name && t.loop == loop; });
    };
    check(tracks.size() == 6 && has("ShadowmanBallroombachata", "senorita", false) && has("Upper", "Song Two", true) && has("Spaced", "Song Three", false) &&
              has("NoPlayback", "Song Four", false) && has("Commented", "Song Five", true) && has("Extra", "Song Six", true),
          "ini lines: comments, a BOM, CRLF, any case and spacing, loop or once, half lines left out");
    tracks = readSoundtracks("SoundKey = Key|Se\xF1orita|\rSoundKey = Two|B|loop\r");
    check(tracks.size() == 2 && tracks[0].name == "Se\xC3\xB1orita" && tracks[1].loop, "Windows-1252 names and CR-only lines");
    Noise rng{11};
    bool sane = true;
    for (int round = 0; round < 3000; ++round) {
        std::string junk;
        const int size = rng.below(400);
        for (int i = 0; i < size; ++i) junk += rng.chance(.2) ? "SoundKey=|;\r\n "[rng.below(13)] : static_cast<char>(rng.next());
        for (const auto& track : readSoundtracks(junk)) sane = sane && !track.key.empty() && !track.name.empty();
    }
    std::string huge;
    for (int i = 0; i < 200000; ++i) huge += "SoundKey = K" + std::to_string(i) + "|S|\n";
    const auto start = std::chrono::steady_clock::now();
    const auto many = readSoundtracks(huge);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    check(sane && many.size() <= 4096 && took < 2., "garbage and a 3 MB ini: no empty keys or names, at most 4096 songs, quick");

    std::vector<Soundtrack> list(4);
    list[0].key = "ShadowmanBallroomsalsa1";
    list[0].file = "a.wav";
    list[1].key = "shadowmanballroomsalsa10";
    list[2].key = "ShadowmanBallroomSalsa10";
    list[2].file = "b.wav";
    list[3].key = "";
    check(soundtrackFor(list, "ShadowmanBallroomsalsa10-1", {}) == &list[2] && soundtrackFor(list, "Other", {"SHADOWMANBALLROOMSALSA1_1"}) == &list[0] &&
              soundtrackFor(list, "Unrelated", {"Nope"}) == nullptr,
          "matching: the longest key, any case, the scene or a speed; of two the same, the one whose song is there; never an empty key");

    // Songs found in a root's Sound\OSoundtracks.
    const auto root = scratch / "tracks";
    writeFile(root / "OSoundtracks_Test.ini",
              "SoundKey = A|alpha|\nSoundKey = B|beta|loop\nSoundKey = C|gamma|\nSoundKey = D|delta|\nSoundKey = E|missing|\nSoundKey = F|alpha.wav|\n"
              "SoundKey = G|..\\..\\escape|\nSoundKey = H|gamma.ogg|\nSoundKey = I|Mr. Brightside|\n");
    for (const char* file : {"alpha.wav", "beta.mp3", "gamma.ogg", "delta.wav", "delta.ogg", "Mr. Brightside.mp3"})
        writeFile(root / "Sound" / "OSoundtracks" / file, "x");
    writeFile(scratch / "other" / "OSoundtracks_Other.ini", "SoundKey = Z|zeta|\n");
    writeFile(scratch / "other" / "Sound" / "OSoundtracks" / "zeta.wav", "x");
    const Data data({root, scratch / "other"});
    const auto found = soundtracks(data);
    const auto track = [&](const std::string& key) -> const Soundtrack* {
        for (const auto& t : found)
            if (t.key == key) return &t;
        return nullptr;
    };
    const bool ok = found.size() == 10 && track("A")->file == "sound\\osoundtracks\\alpha.wav" && track("B")->file == "sound\\osoundtracks\\beta.mp3" &&
                    track("B")->loop && track("C")->file.empty() && track("C")->problem.find("OGG") != std::string::npos &&
                    track("D")->file == "sound\\osoundtracks\\delta.wav" && track("E")->file.empty() && track("E")->problem.find("not in") != std::string::npos &&
                    track("F")->file == "sound\\osoundtracks\\alpha.wav" && track("G")->file.empty() && !track("G")->problem.empty() &&
                    track("H")->problem.find("OGG") != std::string::npos && track("I")->file == "sound\\osoundtracks\\mr. brightside.mp3" &&
                    track("Z")->root == 1 && track("A")->ini == "OSoundtracks_Test.ini";
    check(ok, "songs: .wav then .mp3, OGG refused by name, missing ones told, nothing outside Sound\\OSoundtracks, each from its own root");
}

// ---- OStim and SexLab folders made for the test -----------------------------------------------------------------------

void madeFolders(const fs::path& scratch) {
    const auto ostim = scratch / "ostim";
    const auto actions = ostim / "SKSE" / "Plugins" / "OStim" / "actions";
    const auto voices = ostim / "SKSE" / "Plugins" / "OStim" / "voice sets";
    writeFile(actions / "Thrusting.json",
              R"({"Aliases": ["thrust", "VaginalSex"], "ACTOR": {"moan": true}, "target": {"moan": true, "muffled": "yes"},
                 "sounds": [{"type": "Peak", "sound": {"mod": "Made.esp", "formid": "0x800"}}, {"type": "peak"}, 7, {"sound": {"mod": "a\\b.esp", "formid": "1"}}],
                 "peak": {"type": "bonedistance", "actorBone": ["NPC R Finger20", "x"], "targetBone": "Gen", "inverse": true, "interval": -4}, "tags": ["oral", 5, "Sexual"]})");
    writeFile(actions / "vaginalsex.json", R"({"actor": {"moan": false}})");
    writeFile(actions / "broken.json", "{\"actor\": {\"moan\": tru");
    writeFile(actions / "array.json", "[1, 2, 3]");
    writeFile(actions / "deep.json", std::string(5000, '[') + std::string(5000, ']'));
    writeFile(actions / "binary.json", std::string("\x00\xFF\xFE{", 4));
    writeFile(actions / "huge.json", "{\"pad\": \"" + std::string(1100000, 'x') + "\"}");
    writeFile(actions / "nested" / "inner.json", "{}");
    writeFile(actions / "notes.txt", "not json");
    writeFile(voices / "female.json", R"({"target": {"mod": "Skyrim.esm", "formid": "0x000001"},
              "moan": {"sound": [{"sound": {"mod": "Made.esp", "formid": "E08"}}], "soundMuffled": [{"condition": {}, "sound": {"mod": "Made.esp", "formid": "0xE15"}, "moanIntervalOverride": 1.5}]},
              "climax": {"sound": {"mod": "Made.esp", "formid": 3598}}})");
    writeFile(voices / "male.json", R"({"target": {"mod": "Skyrim.esm", "formid": "0x0"}, "moan": {"mod": "Made.esp", "formid": "0xE09"}})");
    writeFile(voices / "junk.json", "\"just a string\"");
    const Data data({ostim});
    const auto sounds = ostimSounds(data);
    const auto* thrust = sounds.action("THRUST");
    bool problems = std::any_of(sounds.problems.begin(), sounds.problems.end(), [](const std::string& p) { return p.rfind("broken.json", 0) == 0; }) &&
                    std::any_of(sounds.problems.begin(), sounds.problems.end(), [](const std::string& p) { return p.rfind("deep.json", 0) == 0; }) &&
                    std::any_of(sounds.problems.begin(), sounds.problems.end(), [](const std::string& p) { return p.rfind("huge.json", 0) == 0; }) &&
                    std::any_of(sounds.problems.begin(), sounds.problems.end(), [](const std::string& p) { return p.find("Made.esp 0x800") != std::string::npos; });
    check(sounds.found && sounds.actions.size() == 2 && thrust && thrust->name == "thrusting" && problems && !sounds.actions.count("inner"),
          "OStim folder made for the test: two actions read, broken, too deep, too large and unresolved ones told, no crash");
    check(thrust && thrust->actor.moan && thrust->target.moan && !thrust->target.muffled && thrust->sounds.size() == 1 && thrust->sounds[0].type == "peak" &&
              thrust->sounds[0].sound.id == 0x800 && thrust->sounds[0].files.empty() && thrust->peakInverse && thrust->peakInterval == 0.f &&
              thrust->peakActorBones.size() == 2 && thrust->tags == std::vector<std::string>{"oral", "sexual"} && sounds.action("vaginalsex") &&
              sounds.action("vaginalsex")->name == "vaginalsex",
          "keys in any case, wrong types skipped, an alias never hides an action of that name");
    check(sounds.voices.empty() && sounds.defaultFemale == -1 && sounds.defaultMale == -1, "voice sets whose sounds aren't there are left out");
    OStimVoiceSet set;
    std::string error;
    check(readOStimVoiceSet(readText(voices / "female.json"), "female", set, error) && set.target.id == 1 && set.moan.size() == 1 && set.moan[0].sound.id == 0xE08 &&
              set.muffled.size() == 1 && set.muffled[0].conditional && set.muffled[0].interval == 1.5f && set.climax.size() == 1 && set.climax[0].sound.id == 3598,
          "a voice set: hex with or without 0x, a plain number, conditions and intervals");
    check(readOStimVoiceSet(readText(voices / "male.json"), "male", set, error) && set.target.id == 0 && set.moan.size() == 1 && set.moan[0].sound.id == 0xE09,
          "a form in place of a reaction set (as OStim's default male set writes it)");
    OStimActionType refused;
    check(!readOStimVoiceSet("\"x\"", "x", set, error) && !error.empty() && !readOStimAction("{", "x", refused, error) && refused.name.empty(),
          "not an object, or broken: refused with a reason");
    // Form ids.
    const auto idOf = [&](const std::string& formid) {
        OStimActionType action;
        std::string why;
        readOStimAction(R"({"sounds": [{"type": "loop", "sound": {"mod": "A.esp", "formid": )" + formid + "}}]}", "a", action, why);
        return action.sounds.empty() ? -1LL : static_cast<long long>(action.sounds[0].sound.id);
    };
    check(idOf("\"0xE14\"") == 0xE14 && idOf("\"e14\"") == 0xE14 && idOf("\" 0X0e14 \"") == 0xE14 && idOf("3604") == 3604 && idOf("\"0xFFFFFFFF\"") == 0xFFFFFFFFLL &&
              idOf("\"0x1FFFFFFFF\"") == -1 && idOf("\"xyz\"") == -1 && idOf("-1") == -1 && idOf("1.5") == -1 && idOf("\"\"") == -1 && idOf("\"0x\"") == -1,
          "form ids: hex with or without 0x, numbers; too long, negative, fractions and junk refused");
    // Damaged copies of real-looking files never crash the readers.
    Noise rng{3};
    std::size_t read = 0;
    for (int round = 0; round < 20000; ++round) {
        auto damaged = readText(round % 2 ? actions / "Thrusting.json" : voices / "female.json");
        const int hits = 1 + rng.below(4);
        for (int h = 0; h < hits && !damaged.empty(); ++h) {
            const auto at = std::size_t(rng.below(int(damaged.size())));
            if (rng.chance(.3)) damaged.erase(at, 1 + std::size_t(rng.below(8)));
            else damaged[at] = static_cast<char>(rng.chance(.5) ? "{}[]\",:0x"[rng.below(9)] : static_cast<char>(rng.next()));
        }
        OStimActionType a;
        OStimVoiceSet v;
        std::string why;
        read += readOStimAction(damaged, "x", a, why) ? 1 : 0;
        read += readOStimVoiceSet(damaged, "x", v, why) ? 1 : 0;
    }
    check(true, "20000 damaged action and voice set files: no crash (" + std::to_string(read) + " still read)");

    // OStim's effect for a scene: the first action with a sound that has files.
    OStimSounds made;
    made.found = true;
    OStimActionType hand;
    hand.name = "handjob";
    hand.peak = "bonedistance";
    hand.peakActorBones = {"cme r finger20 [rf20]"};
    hand.peakInverse = true;
    OStimSound peak;
    peak.type = "peak";
    peak.files = {"sound\\fx\\hj\\1.wav"};
    hand.sounds = {peak};
    OStimActionType loop;
    loop.name = "loopy";
    OStimSound looping;
    looping.type = "loop";
    looping.delay = .5f;
    looping.files = {"sound\\fx\\loop.wav"};
    loop.sounds = {looping};
    OStimActionType quiet;
    quiet.name = "quiet";
    quiet.sounds = {peak};
    quiet.sounds[0].files.clear();
    made.actions = {{"handjob", hand}, {"loopy", loop}, {"quiet", quiet}};
    made.aliases = {{"hj", "handjob"}};
    SceneAction a;
    a.type = "quiet";
    SceneAction b;
    b.type = "HJ";
    b.actor = 1;
    b.target = 0;
    auto effect = ostimEffect(made, {a, b}, 2);
    check(effect && effect->action == "handjob" && effect->signal == Signal::hand && effect->inverse && effect->actor == 1 && effect->target == 0 &&
              effect->timing == OStimEffect::Timing::beats,
          "OStim's effect: the first action with files (by alias), its bones making it a hand signal, furthest apart");
    b.muted = true;
    SceneAction c;
    c.type = "loopy";
    effect = ostimEffect(made, {a, b, c}, 2);
    check(effect && effect->action == "loopy" && effect->timing == OStimEffect::Timing::after && effect->seconds == .5f, "a muted action is skipped; a loop sound plays one after another");
    c.actor = 5;
    check(!ostimEffect(made, {c}, 2) && !ostimEffect(OStimSounds{}, {c}, 9), "an actor outside the scene, or no OStim data: none");
    SceneAction self;
    self.type = "handjob";  // no target: the actor's own body, as in malemasturbation
    effect = ostimEffect(made, {self}, 2);
    auto track = effect ? effectTrack(*effect) : EffectTrack{};
    check(effect && effect->actor == 0 && effect->target == 0 && track.files == peak.files && track.timing == OStimEffect::Timing::beats && track.minGap == 0.f &&
              track.strokeMin == 0.f && track.strokeMax == 0.f,
          "no target: the actor with itself; a peak sound on every peak, no fixed gap between them (effectTrack)");
    OStimActionType rub;
    rub.name = "rubbing";
    OStimSound bone;
    bone.type = "bonedistance";
    bone.actorBones = {"npc l hand [lhnd]"};
    bone.files = {"sound\\fx\\rub.wav"};
    bone.minInterval = .3f;
    bone.maxInterval = .9f;
    rub.sounds = {bone};
    made.actions["rubbing"] = rub;
    SceneAction rubbing;
    rubbing.type = "rubbing";
    effect = ostimEffect(made, {rubbing}, 2);
    track = effect ? effectTrack(*effect) : EffectTrack{};
    const bool limited = effect && effect->signal == Signal::hand && track.minGap == 0.f && track.strokeMin == .3f && track.strokeMax == .9f;
    made.actions["rubbing"].sounds[0].minInterval = made.actions["rubbing"].sounds[0].maxInterval = 0.f;
    effect = ostimEffect(made, {rubbing}, 2);
    check(limited && effect && effect->strokeMin == .05f && effect->strokeMax == 0.f,
          "a bonedistance sound: on strokes between its minInterval and maxInterval (OStim's 50 ms and any when not given)");
    OStimActionType soles = hand;
    soles.name = "solejob";
    soles.peakActorBones = {"cme r toe0 [rtoe]", "npc l foot [lft ]"};
    soles.peakInverse = false;
    made.actions["solejob"] = soles;
    SceneAction sole;
    sole.type = "solejob";
    sole.target = 1;
    effect = ostimEffect(made, {sole}, 2);
    made.actions["solejob"].peakActorBones = {"npc r foot [rft ]", "cme r finger20 [rf20]"};
    const auto both = ostimEffect(made, {sole}, 2);
    check(effect && effect->signal == Signal::foot && effect->actor == 0 && effect->target == 1 && both && both->signal == Signal::hand,
          "toes and feet make a foot signal; a hand named with them still makes it a hand signal");

    // SexLab laid out by hand: a loose .wav beats an .xwm of the same name, 002 left out, styles and their names.
    const auto sexlab = scratch / "sexlab" / "Sound" / "fx" / "SexLab";
    for (const char* file : {"fxSex01\\000.wav", "fxSex01\\000.xwm", "fxSex01\\001.fuz", "fxSex01\\002.wav", "fxSex01\\readme.txt", "fxOral01\\a.wav",
                             "fxOrgasm01\\01.wav", "vFemaleMoan05\\mild\\1.wav", "vFemaleMoan05\\medium\\1.wav", "vFemaleMoan12\\hot\\1.wav",
                             "vMaleMoan02\\mild\\1.wav", "vMaleMoanXY\\mild\\1.wav", "vfx\\Shy 2\\Low\\a.wav", "vfx\\Shy 2\\High\\b.wav",
                             "vfx\\Shy 2\\Muffled\\c.wav", "vfx\\Shy 2\\Muffled\\Orgasm\\d.wav", "vfx\\Rebellious\\Low\\e.wav", "vfx\\Warrior\\Low\\f.wav",
                             "vfx\\.Uncut\\Low\\g.wav", "vfx\\new style\\High\\h.wav", "vfx\\Empty\\Other\\i.wav"})
        writeFile(sexlab / file, "x");
    const auto slab = sexLabSounds(Data({scratch / "sexlab"}));
    std::vector<std::string> names;
    for (const auto& voice : slab.voices) names.push_back(voice.name);
    check(slab.found && slab.squish == std::vector<std::string>{"sound\\fx\\sexlab\\fxsex01\\000.wav", "sound\\fx\\sexlab\\fxsex01\\001.fuz"} &&
              slab.suck.size() == 1 && slab.squirt.size() == 1 && slab.effect(Effect::mix).size() == 3 && slab.effect(Effect::none).empty(),
          "SexLab made for the test: 002 left out, .wav over .xwm, .fuz taken, other files ignored");
    check(names == std::vector<std::string>{"Quiet", "Voice 12", "Calm", "Shy (Alt)", "New Style"} && slab.styles && slab.voices[0].hot == slab.voices[0].medium &&
              slab.voices[0].female && !slab.voices[2].female && slab.voices[3].muffled.size() == 1 && slab.voices[3].muffledOrgasm.size() == 1 &&
              slab.voices[3].mild == slab.voices[3].medium && slab.voices[3].hot.size() == 1,
          "voices: classic female then male by number, hot from medium where missing, styles (not Rebellious, Warrior or dot folders)");
    check(!sexLabSounds(Data({scratch / "tracks"})).found && !ostimSounds(Data({scratch / "tracks"})).found && !sexLabSounds(Data()).found,
          "no SexLab or OStim folder: not found");

    // SexLab 1.6x kept in an archive: no styles, files as .xwm and .fuz, with one loose file beside them.
    const auto legacy = scratch / "legacy";
    writeFile(legacy / "SexLab - Sounds.bsa", makeBsa({{"sound\\fx\\sexlab\\fxsex01\\000.xwm", "a"},
                                                       {"sound\\fx\\sexlab\\fxsex01\\001.xwm", "b"},
                                                       {"sound\\fx\\sexlab\\fxsex01\\002.xwm", "c"},
                                                       {"sound\\fx\\sexlab\\fxoral01\\a.fuz", "d"},
                                                       {"sound\\fx\\sexlab\\vfemalemoan01\\mild\\1.xwm", "e"},
                                                       {"sound\\fx\\sexlab\\vfemalemoan01\\hot\\1.xwm", "f"},
                                                       {"sound\\fx\\sexlab\\vmalemoan04\\medium\\1.fuz", "g"}}));
    writeFile(legacy / "Sound" / "fx" / "SexLab" / "fxSex01" / "001.wav", "loose");
    const Data legacyData({legacy});
    const auto old = sexLabSounds(legacyData);
    bool archived = old.found && !old.styles && old.voices.size() == 2 && old.voices[0].name == "Classic" && old.voices[1].name == "Average" &&
                    old.voices[0].medium.empty() && old.voices[0].hot.size() == 1 && old.voices[1].hot == old.voices[1].medium &&
                    old.squish == std::vector<std::string>{"sound\\fx\\sexlab\\fxsex01\\000.xwm", "sound\\fx\\sexlab\\fxsex01\\001.wav"} &&
                    old.suck == std::vector<std::string>{"sound\\fx\\sexlab\\fxoral01\\a.fuz"};
    std::vector<unsigned char> bytes;
    std::string why;
    archived = archived && legacyData.roots()[old.root].read(old.squish[0], bytes, why) && bytes == std::vector<unsigned char>{'a'} &&
               legacyData.roots()[old.root].read(old.squish[1], bytes, why) && bytes.size() == 5;
    check(archived, "SexLab 1.6x in an archive: classic voices only, .xwm and .fuz read from it, a loose .wav over an archived .xwm");

    // OStim with its plugin and its sounds archived: a descriptor's .wav found as the archive's .xwm.
    const auto packed = scratch / "ostim packed";
    writeFile(packed / "Made.esp", makePlugin(0x800, "MadeThrust", {"fx\\made\\thrust_0.wav", "fx\\made\\thrust_1.wav", "fx\\made\\gone.wav"}));
    writeFile(packed / "Made.bsa", makeBsa({{"sound\\fx\\made\\thrust_0.xwm", "x"}, {"sound\\fx\\made\\thrust_1.fuz", "y"}}));
    writeFile(packed / "SKSE" / "Plugins" / "OStim" / "actions" / "thrusting.json", readText(actions / "Thrusting.json"));
    const auto resolved = ostimSounds(Data({packed}));
    const auto* thrusting = resolved.action("thrusting");
    check(thrusting && thrusting->sounds.size() == 1 &&
              thrusting->sounds[0].files == std::vector<std::string>{"sound\\fx\\made\\thrust_0.xwm", "sound\\fx\\made\\thrust_1.fuz"} && resolved.problems.empty(),
          "a descriptor in a plugin resolved to its archived .xwm and .fuz; a file that isn't anywhere left out");
}

// ---- real data ------------------------------------------------------------------------------------------------------

double secondsOf(const Root& root, const std::string& file) {
    std::vector<unsigned char> bytes;
    std::string error;
    PlayableAudio audio;
    if (!root.read(file, bytes, error) || !makePlayable(bytes, audio, error)) return 0.;
    return audio.seconds();
}

void checkSexLab(const SexLabSounds& sounds, const Data& data, const std::string& where) {
    int females = 0, males = 0, styles = 0;
    std::vector<std::string> names;
    for (const auto& voice : sounds.voices) {
        names.push_back(voice.name);
        if (!voice.classic) ++styles;
        else if (voice.female) ++females;
        else ++males;
    }
    const auto& root = data.roots()[sounds.root];
    bool there = true;
    for (const auto& file : sounds.effect(Effect::mix)) there = there && root.contains(file);
    for (const auto& file : sounds.squirt) there = there && root.contains(file);
    for (const auto& voice : sounds.voices)
        for (const auto* set : {&voice.mild, &voice.hot, &voice.muffled, &voice.orgasm, &voice.muffledOrgasm})
            for (const auto& file : *set) there = there && root.contains(file);
    check(sounds.found && females == 8 && males == 4 && styles == 6, where + ": 8 classic female voices, 4 male, 6 styles");
    check(sounds.squish.size() == 9 && std::none_of(sounds.squish.begin(), sounds.squish.end(), [](const std::string& f) { return f.find("\\002.") != std::string::npos; }) &&
              sounds.suck.size() == 7 && sounds.squirt.size() == 2,
          where + ": squish 9 files (no 002), suck 7, squirt 2");
    check(names == std::vector<std::string>{"Classic", "Breathy", "Light", "Stimulated", "Quiet", "Excitable", "Average", "Mature", "Neutral", "Calm", "Rough",
                                            "Average", "Flat", "Rough", "Seductive", "Shy", "Shy (Alt)", "Rebellious (Alt)"},
          where + ": names as SexLab P+ shows them");
    check(there, where + ": every file is there");
    for (const auto& voice : sounds.voices)
        if (voice.name == "Seductive")
            check(voice.mild.size() == 8 && voice.hot.size() == 9 && voice.muffled.size() == 4 && voice.orgasm.size() == 13 && voice.muffledOrgasm.size() == 2,
                  where + ": Seductive: 8 low, 9 high, 4 muffled, 13 orgasm, 2 muffled orgasm");
    for (const auto& voice : sounds.voices)
        if (voice.name == "Quiet") check(voice.hot == voice.medium && !voice.hot.empty(), where + ": Quiet (05) has no hot recordings: medium stands in");
}

void realSexLab(const fs::path& folder) {
    std::printf("SexLab: %s\n", folder.u8string().c_str());
    const Data data({folder});
    const auto sounds = sexLabSounds(data);
    checkSexLab(sounds, data, "SexLab P+");
    if (!sounds.found) return;
    // A short scene planned with the real files' lengths.
    const auto& root = data.roots()[sounds.root];
    std::map<std::string, float> lengths;
    const auto lengthOf = [&](const std::string& file) {
        auto found = lengths.find(file);
        if (found == lengths.end()) found = lengths.emplace(file, static_cast<float>(secondsOf(root, file))).first;
        return found->second;
    };
    const auto picked = pickVoices(sounds.voices, {Sex::female, Sex::male}, "Real test pack");
    const Voice* female = picked[0] >= 0 ? &sounds.voices[std::size_t(picked[0])] : nullptr;
    const Voice* male = picked[1] >= 0 ? &sounds.voices[std::size_t(picked[1])] : nullptr;
    std::printf("         voices: %s\n", voiceSummary({"Female 1", "Male 1"}, {female, male}).c_str());
    const auto roles = threeRoles(240, 2.5);
    std::string problems;
    int cues = 0, unplayable = 0;
    for (int stage = 0; stage < 4; ++stage) {
        StageSounds in;
        in.lap = 2.5f;
        in.stage = stage;
        in.stages = 3;
        in.climax = stage == 3;
        in.roles = {{Sex::female, female}, {Sex::male, male}};
        in.roles[0].climax = in.roles[1].climax = in.climax;
        in.roles[0].mouthBusy = stage == 1;
        const auto effect = stage == 1 ? Effect::mix : Effect::squish;
        in.beats = effectBeats({roles[0], roles[1]}, in.lap, effect);
        in.effects.files = sounds.effect(effect);
        in.climaxEffects = sounds.squirt;
        in.seed = soundSeed("Real test pack", stage);
        in.length = lengthOf;
        const auto plan = planStage(in);
        if (const auto problem = planProblems(in, plan); !problem.empty()) problems += " stage " + std::to_string(stage) + ": " + problem;
        cues += static_cast<int>(plan.cues.size());
        if (stage == 3)
            for (const auto& cue : plan.cues)
                if (cue.kind == SoundCue::Kind::climax)
                    std::printf("         climax: role %d %s at %.2f s, %.2f s long\n", cue.role, cue.file.c_str(), cue.at, cue.fileLength);
    }
    for (const auto& [file, seconds] : lengths) unplayable += seconds > 0.f ? 0 : 1;
    check(problems.empty() && cues > 40 && unplayable == 0, "four stages planned with the real files' lengths: " + std::to_string(cues) + " cues, " +
                                                                 std::to_string(lengths.size()) + " files all playable" + problems);
}

void realOStim(const fs::path& folder) {
    std::printf("OStim: %s\n", folder.u8string().c_str());
    const Data data({folder});
    const auto sounds = ostimSounds(data);
    for (const auto& problem : sounds.problems) std::printf("         problem: %s\n", problem.c_str());
    check(sounds.found && sounds.actions.size() >= 80 && sounds.problems.empty(),
          "OStim's data: " + std::to_string(sounds.actions.size()) + " actions and " + std::to_string(sounds.voices.size()) + " voice sets read, no problems");
    const auto& root = data.roots()[sounds.root];
    const auto allThere = [&](const std::vector<std::string>& files, const char* folderPart) {
        return !files.empty() && std::all_of(files.begin(), files.end(), [&](const std::string& file) {
            return root.contains(file) && file.find(folderPart) != std::string::npos && file.size() > 4 && file.substr(file.size() - 4) == ".wav";
        });
    };
    const auto* vaginal = sounds.action("sex");
    check(vaginal && vaginal->name == "vaginalsex" && vaginal->actor.moan && vaginal->target.moan && !vaginal->target.muffled && vaginal->peak == "bonedistance" &&
              vaginal->peakActorBones == std::vector<std::string>{"npc genitals01 [gen01]"} && vaginal->peakTargetBones == std::vector<std::string>{"vaginadeep1"},
          "vaginalsex (by its alias \"sex\"): both moan, peaks from genitals to VaginaDeep1");
    if (vaginal && !vaginal->sounds.empty()) {
        const auto& peak = vaginal->sounds[0];
        std::printf("         vaginalsex peak sound %s %s: %zu files, %s ... %s\n", peak.sound.plugin.c_str(), peak.type.c_str(), peak.files.size(),
                    peak.files.empty() ? "-" : peak.files.front().c_str(), peak.files.empty() ? "-" : peak.files.back().c_str());
        check(peak.type == "peak" && peak.sound.id == 0xE14 && allThere(peak.files, "sound\\fx\\ostim\\effects\\thrust\\") && peak.files.size() == 11,
              "vaginalsex's peak sound (OStim.esp 0xE14) resolves to the 11 thrust WAVs");
    } else {
        check(false, "vaginalsex has its peak sound");
    }
    const auto* blowjob = sounds.action("BJ");
    check(blowjob && blowjob->actor.moan && blowjob->actor.muffled && hasTag(blowjob->tags, "oral") && blowjob->sounds.empty(),
          "blowjob (by \"BJ\"): the mouth's moans muffled, no effect of its own");
    const auto* female = sounds.defaultFemale >= 0 ? &sounds.voices[std::size_t(sounds.defaultFemale)] : nullptr;
    const auto* male = sounds.defaultMale >= 0 ? &sounds.voices[std::size_t(sounds.defaultMale)] : nullptr;
    if (female)
        std::printf("         OStim female: %zu moans (%s), %zu muffled (%s), %zu climax (%s)\n", female->mild.size(), female->mild.empty() ? "-" : female->mild[0].c_str(),
                    female->muffled.size(), female->muffled.empty() ? "-" : female->muffled[0].c_str(), female->orgasm.size(),
                    female->orgasm.empty() ? "-" : female->orgasm[0].c_str());
    if (male)
        std::printf("         OStim male: %zu moans (%s), %zu climax (%s)\n", male->mild.size(), male->mild.empty() ? "-" : male->mild[0].c_str(), male->orgasm.size(),
                    male->orgasm.empty() ? "-" : male->orgasm[0].c_str());
    check(female && female->female && female->name == "OStim female" && allThere(female->mild, "sound\\fx\\ostim\\actor\\moan\\female\\") && female->mild.size() == 10 &&
              allThere(female->orgasm, "sound\\fx\\ostim\\actor\\climax\\female\\") && female->orgasm.size() == 5 && !female->muffled.empty() &&
              female->muffledOralOnly && female->muffledDelay == 1.f && female->delay == 0.f,
          "the default female voice set: 10 moans, 5 climaxes, its sucking sound for oral only at 1 s");
    check(male && !male->female && male->name == "OStim male" && allThere(male->mild, "sound\\fx\\ostim\\actor\\moan\\male\\") && male->mild.size() == 10 &&
              allThere(male->orgasm, "sound\\fx\\ostim\\actor\\climax\\male\\") && male->orgasm.size() == 5 && male->muffled.empty(),
          "the default male voice set: 10 moans, 5 climaxes");
    SceneAction sex;
    sex.type = "vaginalsex";
    SceneAction kiss;
    kiss.type = "kissing";
    kiss.actor = 1;
    kiss.target = 0;
    SceneAction hand;
    hand.type = "handjob";
    hand.actor = 1;
    hand.target = 0;
    sex.target = 1;
    const auto roles = ostimRoles(sounds, {sex, kiss}, 2);
    check(roles[0].moan && roles[0].muffled && !roles[0].oral && roles[1].muffled && !roles[1].oral, "kissing: both muffled, not oral");
    const auto effect = ostimEffect(sounds, {kiss, hand}, 2);
    check(effect && effect->action == "handjob" && effect->signal == Signal::hand && effect->inverse && effect->actor == 1 && effect->target == 0 &&
              allThere(effect->files, "sound\\fx\\ostim\\effects\\hj\\"),
          "kissing then handjob: the handjob's HJ sounds, on the hand's furthest moments");
    SceneAction alone;
    alone.type = "malemasturbation";  // as OARE's scenes list it: no target
    const auto solo = ostimEffect(sounds, {alone}, 2);
    check(solo && solo->actor == 0 && solo->target == 0 && solo->signal == Signal::hand && effectTrack(*solo).minGap == 0.f &&
              allThere(solo->files, "sound\\fx\\ostim\\effects\\thrust\\"),
          "malemasturbation: the actor's hand on its own body, OStim's thrust on every stroke");
    SceneAction feet;
    feet.type = "footjob";
    feet.target = 1;
    const auto toes = ostimEffect(sounds, {feet}, 2);
    check(toes && toes->signal == Signal::foot && !toes->inverse && toes->actor == 0 && toes->target == 1 && allThere(toes->files, "sound\\fx\\ostim\\effects\\thrust\\"),
          "footjob: its toes (CME R/L Toe0) make a foot signal, the actor's feet to the target, OStim's thrust");
    if (toes) {
        // Played on a footjob made up for the test: OStim's thrust on every stroke of the foot.
        StageSounds in;
        in.lap = 2.f;
        const auto motion = footjob(3);
        in.beats = findBeats(motion, in.lap, toes->signal, toes->actor, toes->target, toes->inverse);
        in.effects = effectTrack(*toes);
        in.length = [](const std::string&) { return .32f; };
        in.seed = soundSeed("Footjob", 0);
        const auto plan = planStage(in);
        const auto problem = planProblems(in, plan);
        check(in.beats.signal == Signal::foot && in.beats.times.size() == 3 && plan.cues.size() == 3u * std::size_t(plan.laps) && problem.empty(),
              "footjob on made-up motion: " + std::to_string(plan.cues.size()) + " thrusts for " + std::to_string(3 * plan.laps) + " strokes of the foot" + problem);
    }
    check(ostimEffectKind(sounds, {sex}) == Effect::squish && ostimEffectKind(sounds, {kiss}) == Effect::none &&
              ostimEffectKind(sounds, {sex, [] { SceneAction b; b.type = "deepthroat"; return b; }()}) == Effect::mix,
          "SexLab's effect from OStim's tags: penetration squish, a kiss none, both mix");
}

void realLibrary(const fs::path& library) {
    std::printf("Library: %s\n", library.u8string().c_str());
    const auto pack = library / "2 Ballroom Dancing (OStim)";
    const auto packData = pack / "meshes" / "actors" / "character" / "animations";
    const std::map<std::string, std::string> songs = {{"bachata", "senorita"},
                                                      {"ballet", "BallroomBalletMusic"},
                                                      {"salsa1", "BallroomSalsaMusic"},
                                                      {"slowfox", "Fly Me To The Moon"},
                                                      {"slowwaltz", "Cant Help Falling in Love"},
                                                      {"tango", "Asi Se Baila El Tango"},
                                                      {"vienese", "Moje jedyne marzenie"}};
    int matched = 0, scenes = 0;
    std::error_code ignored;
    for (auto it = fs::directory_iterator(pack / "IMPORT THESE", ignored); !ignored && it != fs::directory_iterator(); it.increment(ignored)) {
        if (it->path().extension() != ".json") continue;
        ++scenes;
        faps::json::Value scene;
        std::string error;
        std::vector<std::string> animations;
        if (faps::json::parse(readText(it->path()), scene, error))
            if (const auto* speeds = scene.find("speeds"); speeds && speeds->isArray())
                for (const auto& speed : speeds->array)
                    if (const auto* animation = speed.find("animation"); animation && animation->isString()) animations.push_back(animation->string);
        const auto data = Data::around(packData, it->path());
        const auto tracks = soundtracks(data);
        const auto stem = it->path().stem().u8string();
        const auto* track = soundtrackFor(tracks, stem, animations);
        std::string expected;
        for (const auto& [dance, song] : songs)
            if (stem == "ShadowmanBallroom" + dance + "-1") expected = song;
        const bool ok = track && !expected.empty() && track->name == expected && !track->file.empty() && !track->loop &&
                        fs::equivalent(data.roots()[track->root].folder(), pack, ignored);
        double seconds = 0.;
        if (track && !track->file.empty()) seconds = secondsOf(data.roots()[track->root], track->file);
        std::printf("         %s (%s): %s, %.1f s%s\n", stem.c_str(), animations.empty() ? "-" : animations[0].c_str(),
                    track ? (track->file.empty() ? track->problem.c_str() : track->file.c_str()) : "no song", seconds, ok ? "" : "  <- wrong");
        matched += ok && seconds > 60. ? 1 : 0;
    }
    check(scenes == 7 && matched == 7, "Ballroom: all 7 dances get their song (" + std::to_string(matched) + " of " + std::to_string(scenes) + "), each playable");

    // SexLab kept beside the packs, found by walking up from a SexLab pack's scene.
    fs::path scene;
    for (auto it = fs::recursive_directory_iterator(library / "3 Billyy (SexLab)", ignored); !ignored && it != fs::recursive_directory_iterator(); it.increment(ignored))
        if (it->is_regular_file(ignored) && it->path().extension() == ".json") {
            scene = it->path();
            break;
        }
    if (scene.empty()) {
        check(false, "a SexLab scene file in \"3 Billyy (SexLab)\"");
        return;
    }
    const auto data = Data::around({}, scene);
    const auto sounds = sexLabSounds(data);
    check(sounds.found && sounds.folder.filename() == "SexLab Framework", "SexLab's sounds found beside the packs: " + sounds.folder.u8string());
    if (sounds.found) checkSexLab(sounds, data, "the library's SexLab Framework");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto scratch = fs::temp_directory_path() / ("faps-skysound-tests-" + std::to_string(_getpid()));
    std::error_code ignored;
    fs::remove_all(scratch, ignored);
    fs::create_directories(scratch, ignored);
    fs::path sexlab, ostim, library;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::wstring flag = argv[i];
        (flag == L"--sexlab" ? sexlab : flag == L"--ostim" ? ostim : library) = argv[i + 1];
        if (flag != L"--sexlab" && flag != L"--ostim" && flag != L"--library") check(false, "an argument this test knows");
    }
    const auto timed = [](const char* what, auto&& run) {
        const auto start = std::chrono::steady_clock::now();
        run();
        std::printf("         (%s: %.1f s)\n", what, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    };
    timed("beat signals", [] { beatSignals(); });
    timed("beat pairs", [] { beatPairs(); });
    timed("planning", [] { planning(); });
    timed("stage changes", [] { stageChanges(); });
    timed("choices", [] { choices(); });
    timed("voices", [] { voicesForScene(); });
    timed("soundtracks", [&] { soundtrackLines(scratch); });
    timed("made folders", [&] { madeFolders(scratch); });
    if (!sexlab.empty()) timed("SexLab", [&] { realSexLab(sexlab); });
    if (!ostim.empty()) timed("OStim", [&] { realOStim(ostim); });
    if (!library.empty()) timed("library", [&] { realLibrary(library); });
    fs::remove_all(scratch, ignored);
    std::printf("skysound: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
