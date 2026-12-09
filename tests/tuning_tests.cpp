// How each kind of animation plays (core/tuning.h): as made, a pack plays as the very same pack; each setting does what
// Settings > Advanced > Animation says; and a pack's file never changes.
#include "../core/pack.h"
#include "../core/timeline.h"
#include "../core/tuning.h"

#include <cmath>
#include <cstring>
#include <cstdio>
#include <memory>
#include <string>

using namespace faps;
using namespace faps::tuning;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
bool near(double a, double b, double tolerance = 1e-3) { return std::abs(a - b) < tolerance; }

// A walk: 2 m forward over 2 s, the hips at 0.9 m.
std::shared_ptr<Motion> walk() {
    auto motion = std::make_shared<Motion>();
    motion->fps = 30.f;
    motion->frames = 61;
    motion->leg = .9f;
    motion->column.fill(-1);
    motion->has[sPelvis] = true;
    motion->column[sPelvis] = 0;
    motion->columns = 1;
    for (unsigned f = 0; f < motion->frames; ++f) {
        motion->turns.push_back({0, 0, 0, 1});
        const float along = 2.f * static_cast<float>(f) / 60.f;
        for (int slot = 0; slot < sFingers; ++slot) motion->places.push_back({.1f, .9f + .01f * slot, along});
    }
    return motion;
}

Pack pack(const char* source) {
    Pack p;
    p.id = "tuning";
    p.name = "Tuning";
    p.source = source;
    p.roles = {{"One"}, {"Two", .5f, 0.f, 180.f}};
    for (int role = 0; role < 2; ++role) {
        Clip c;
        c.role = role;
        c.motion = "walk.motion";
        c.length = 2.f;
        c.x = role ? -.4f : .2f;
        c.z = role ? .3f : 0.f;
        c.lift = .05f;
        c.yaw = role ? 10.f : 0.f;
        c.shared = role == 1;
        p.clips.push_back(c);
    }
    p.clips[1].blendIn = .6f;  // timed by its animator
    Expression mouth;
    mouth.face = "mouth open";
    mouth.strength = .8f;
    Expression blink;
    blink.face = "eyes closed";
    Expression happy;
    happy.face = "happy";
    happy.strength = .5f;
    p.expressions = {mouth, blink, happy};
    return p;
}

void groups() {
    std::puts("Which kind each pack is");
    check(groupOf("FBX") == Group::anim && groupOf("GLB") == Group::anim && groupOf("glTF") == Group::anim && groupOf("Studio") == Group::anim &&
              groupOf("") == Group::anim && groupOf("Other") == Group::anim,
          "game and imported clips, Studio packs and packs from before F.A.P.S kept a source");
    check(groupOf("Skyrim HKX") == Group::skyrim && groupOf("SexLab") == Group::skyrim && groupOf("SexLab P+") == Group::skyrim &&
              groupOf("OStim") == Group::skyrim,
          "Skyrim: HKX, SexLab, SexLab P+, OStim");
    check(groupOf("MMD") == Group::mmd, "MMD");
}

void asMade() {
    std::puts("As made");
    for (const char* source : {"FBX", "SexLab", "MMD"}) {
        const auto original = std::make_shared<const Pack>(pack(source));
        check(tuned(original, Values()) == original, (std::string("as made, a pack from ") + source + " is the very same pack").c_str());
    }
    for (std::size_t g = 0; g < groupCount; ++g) check(Values().asMade(static_cast<Group>(g)), "every group's values start as made");
    // A value of another group doesn't make a pack's own differ.
    Values skyrimOnly;
    skyrimOnly[Key::advanceLaps] = 3.f;
    const auto fbx = std::make_shared<const Pack>(pack("FBX"));
    check(tuned(fbx, skyrimOnly) == fbx, "a Skyrim-only setting leaves an FBX pack as it is");
    // Every key has its field, in order, with as-made inside its range.
    bool ordered = true;
    for (std::size_t i = 0; i < keyCount; ++i) {
        const auto& f = fields()[i];
        ordered = ordered && static_cast<std::size_t>(f.key) == i && f.fallback >= f.low && f.fallback <= f.high && f.groups;
    }
    check(ordered, "the table lists every setting once, each as made within its range");
    Values wild;
    wild[Key::speed] = 100.f;
    wild[Key::floor] = .3f;
    set(Group::anim, wild);
    check(current(Group::anim)[Key::speed] == 3.f && current(Group::anim)[Key::floor] == 0.f, "values are kept within their ranges");
    set(Group::anim, Values());
}

void speedAndStages() {
    std::puts("Speed and Next stage by itself");
    auto p = pack("SexLab");
    p.clips.resize(1);
    p.clips[0].length = 30.f;
    {
        auto fast = p;
        tune(fast, Group::skyrim, [] { Values v; v[Key::speed] = 2.f; return v; }());
        Timeline t;
        t.load(std::make_shared<const Pack>(fast));
        t.play();
        for (int i = 0; i < 30; ++i) t.advance(1. / 30.);
        check(near(t.time(), 2.) && near(t.rate(), 2.), "Speed 2 plays a second's worth in half a second, and sounds follow its rate");
    }
    // Stages: two of 10 s, the first looping until Next stage.
    p.sections = {{"One", 0.f, 10.f, Section::Mode::loop}, {"Two", 10.f, 30.f, Section::Mode::once}};
    p.sections[0].finish = false;
    const auto played = [&](const Values& v, double seconds) {
        auto copy = p;
        tune(copy, Group::skyrim, v);
        Timeline t;
        t.load(std::make_shared<const Pack>(copy));
        t.play();
        for (double s = 0.; s < seconds; s += .05) t.advance(.05);
        return t.section();
    };
    check(played(Values(), 100.) == 0, "as made, a stage that loops waits for Next stage");
    Values laps;
    laps[Key::advanceLaps] = 2.f;
    check(played(laps, 19.) == 0 && played(laps, 21.) == 1, "Next stage after 2 times round: on in the third time round");
    // A stage whose Next stage lets the time round play out (SexLab's stages): still twice round, not three times.
    p.sections[0].finish = true;
    check(played(laps, 19.) == 0 && played(laps, 21.) == 1, "a stage that plays out its round goes round twice too, not three times");
    Values one;
    one[Key::advanceLaps] = 1.f;
    check(played(one, 9.) == 0 && played(one, 11.) == 1, "and once round with Next stage after 1 lap");
    p.sections[0].finish = false;
    Values seconds;
    seconds[Key::advanceSeconds] = 15.f;
    check(played(seconds, 14.) == 0 && played(seconds, 16.) == 1, "Next stage after 15 s: on after 15 s");
    {
        auto copy = p;
        Values both = seconds;
        both[Key::speed] = 2.f;
        tune(copy, Group::skyrim, both);
        Timeline t;
        t.load(std::make_shared<const Pack>(copy));
        t.play();
        for (double s = 0.; s < 16.; s += .05) t.advance(.05);
        check(t.section() == 1, "the seconds are real seconds, whatever the speed");
    }
    {
        auto copy = p;
        tune(copy, Group::anim, laps);  // not Skyrim: the setting isn't its kind's
        Timeline t;
        t.load(std::make_shared<const Pack>(copy));
        t.play();
        for (double s = 0.; s < 100.; s += .05) t.advance(.05);
        check(t.section() == 0, "Next stage by itself is Skyrim's alone");
    }
}

void blendsAndSwitches() {
    std::puts("Blends, fitting switches, faces");
    Values v;
    v[Key::blendIn] = 1.f;
    v[Key::blendOut] = .1f;
    v[Key::floor] = 0.f;
    v[Key::face] = .5f;
    auto p = pack("FBX");
    p.clips[0].contacts = false;
    tune(p, Group::anim, v);
    check(near(p.clips[0].blendIn, 1.) && near(p.clips[0].blendOut, .1) && near(p.clips[1].blendIn, .6) && near(p.clips[1].blendOut, .1),
          "blends left at the usual 0.25 s take the group's; one an animator timed keeps its own");
    check(!p.clips[0].floor && !p.clips[1].floor && !p.clips[0].contacts && p.clips[1].contacts,
          "a switch off turns that off; on, it leaves each clip's own");
    check(near(p.expressions[0].strength, .4) && near(p.expressions[1].strength, .5) && near(p.expressions[2].strength, .25),
          "face strength scales every expression");
    Values mmd;
    mmd[Key::lipSync] = .5f;
    mmd[Key::blinks] = 0.f;
    auto dance = pack("MMD");
    tune(dance, Group::mmd, mmd);
    check(near(dance.expressions[0].strength, .4) && near(dance.expressions[1].strength, 0.) && near(dance.expressions[2].strength, .5),
          "MMD: lip sync scales the open mouth, blinks off keeps the eyes open, the rest as they were");
    auto fbx = pack("FBX");
    tune(fbx, Group::anim, mmd);
    check(near(fbx.expressions[0].strength, .8) && near(fbx.expressions[1].strength, 1.), "lip sync and blinks are MMD's alone");
}

void places() {
    std::puts("Offsets, spacing, height, travel");
    Values v;
    v[Key::offsetScale] = .5f;
    v[Key::height] = 10.f;
    v[Key::spacing] = 1.2f;
    auto p = pack("SexLab");
    tune(p, Group::skyrim, v);
    check(near(p.clips[1].x, -.2) && near(p.clips[1].z, .15) && near(p.clips[1].yaw, 10.) && near(p.clips[1].lift, .025 + .1),
          "offsets at half move each actor half as far, turns as they are, and the height raises everyone");
    check(near(p.clips[1].spacing, 1.2), "spacing goes to every clip");
    Values off;
    off[Key::offsets] = 0.f;
    auto q = pack("SexLab");
    tune(q, Group::skyrim, off);
    check(q.clips[1].x == 0.f && q.clips[1].z == 0.f && q.clips[1].lift == 0.f && q.clips[1].yaw == 0.f, "offsets off: nobody is moved by them");
    auto r = pack("FBX");
    tune(r, Group::anim, off);
    check(near(r.clips[1].x, -.4) && near(r.clips[1].yaw, 10.), "an FBX pack's own places aren't SexLab offsets");

    // Travel, as the stage samples a role.
    const auto motionOne = walk();
    const auto motion = [&](const std::string& name) -> const Motion* { return name == "walk.motion" ? motionOne.get() : nullptr; };
    const auto sampleAt = [&](const Pack& pack, int role, double seconds) {
        RoleSample out;
        sampleRole(pack, role, roleAt(pack, role, seconds, motion), 1.f, motion, out);
        return out;
    };
    const auto plain = pack("FBX");
    const auto same = [](const RoleSample& a, const RoleSample& b) {
        return std::memcmp(a.sample.place.data(), b.sample.place.data(), sizeof a.sample.place) == 0 &&
               std::memcmp(a.sample.turn.data(), b.sample.turn.data(), sizeof a.sample.turn) == 0 && a.x == b.x && a.z == b.z &&
               a.yaw == b.yaw && a.lift == b.lift && a.weight == b.weight;
    };
    // Every setting of the kind as made but one that isn't travel: the tuned copy samples exactly as the pack itself.
    Values other;
    other[Key::face] = .5f;
    const auto copy = tuned(std::make_shared<const Pack>(plain), other);
    check(copy.get() != nullptr && same(sampleAt(plain, 0, 1.5), sampleAt(*copy, 0, 1.5)) && same(sampleAt(plain, 1, .7), sampleAt(*copy, 1, .7)),
          "travel and spacing as made sample exactly as before");
    const auto made = sampleAt(plain, 0, 1.5);
    Values half;
    half[Key::travel] = .5f;
    auto halved = plain;
    tune(halved, Group::anim, half);
    const auto h = sampleAt(halved, 0, 1.5);
    std::printf("    hips forward at 1.5 s: %.3f legs as made, %.3f at half travel\n", made.sample.place[sPelvis][2], h.sample.place[sPelvis][2]);
    check(near(h.sample.place[sPelvis][2], made.sample.place[sPelvis][2] * .5, 1e-4) && near(h.sample.place[sPelvis][1], made.sample.place[sPelvis][1], 1e-6),
          "Travel at half: the hips go half as far, at the same height");
    Values none;
    none[Key::travel] = 0.f;
    auto still = plain;
    tune(still, Group::anim, none);
    check(near(sampleAt(still, 0, 1.5).sample.place[sPelvis][2], 0., 1e-5), "Travel 0: the hips stay over their starting spot");
    // Spacing: the shared clip's place in the space the actors share.
    auto spaced = pack("SexLab");
    Values wide;
    wide[Key::spacing] = 1.5f;
    auto spacedPack = spaced;
    tune(spacedPack, Group::skyrim, wide);
    const auto before = sampleAt(spaced, 1, .5), after = sampleAt(spacedPack, 1, .5);
    const double spotBefore = before.x - spaced.roles[1].x - spaced.clips[1].x, spotAfter = after.x - spaced.roles[1].x - spacedPack.clips[1].x;
    std::printf("    the second actor's spot from the shared space: %.3f m as made, %.3f m at 1.5\n", spotBefore, spotAfter);
    check(std::abs(spotBefore) > .01 && near(spotAfter, spotBefore * 1.5, 1e-4), "Spacing 1.5 sets actors animated together half as far apart again");
}

void neverSaved() {
    std::puts("A pack's file");
    Values v;
    v[Key::speed] = 2.f;
    v[Key::travel] = .5f;
    v[Key::reachStrength] = 0.f;
    auto p = pack("SexLab");
    const auto before = packText(p);
    tune(p, Group::skyrim, v);
    check(p.tempo == 2.f && p.clips[0].travel == .5f && packText(p) == before, "speed, travel and reach are never written into pack.json");
    Pack back;
    std::string error;
    check(readPackText(before, back, error) && back.tempo == 1.f && back.clips[0].travel == 1.f, "and a pack read is as made");
}
}

int main() {
    groups();
    asMade();
    speedAndStages();
    blendsAndSwitches();
    places();
    neverSaved();
    std::printf("tuning: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
