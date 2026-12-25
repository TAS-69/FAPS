// What the Studio does to several blocks at once (core/edits.h): what a stage's end carries, what follows a block that is
// moved, copying and pasting in one pack and between two, splitting, and that none of it leaves a pack the format does
// not allow, or changes one that is put back.
// edits_tests.exe <folder for a few small files>
#include "../core/edits.h"
#include "../core/timeline.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>

using namespace faps;
using namespace faps::edits;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
bool near(double a, double b, double within = 1e-4) { return std::fabs(a - b) <= within; }

std::map<std::string, Motion> motions;
const Motion* motionOf(const std::string& name) {
    const auto found = motions.find(name);
    return found == motions.end() ? nullptr : &found->second;
}
void motion(const std::string& name, unsigned tenths, bool overlay = false) {
    Motion m;
    m.fps = 10.f;
    m.frames = tenths + 1;
    m.overlay[0] = overlay;
    motions[name] = m;
}
Clip clip(const char* motion, float start, float length, int role = 0, float in = 0.f, float speed = 1.f, bool loop = false) {
    Clip c;
    c.motion = c.name = motion;
    c.role = role;
    c.start = start;
    c.length = length;
    c.in = in;
    c.speed = speed;
    c.loop = loop;
    return c;
}
Sound sound(const char* file, float start, float length, float in = 0.f) {
    Sound s;
    s.file = s.name = file;
    s.start = start;
    s.length = length;
    s.in = in;
    return s;
}
Expression face(int role, float start, float length) {
    Expression e;
    e.role = role;
    e.start = start;
    e.length = length;
    return e;
}
Event event(int role, float time, int section = -1) {
    Event e;
    e.role = role;
    e.time = time;
    e.section = section;
    e.action = "part.hide";
    e.label = "Act";
    return e;
}
Files filesOf(const Pack& d) {
    return [&d](Ref what) -> File {
        if (what.kind != Kind::clip) return {what.kind == Kind::sound ? 5. : 0., false};
        const auto* m = motionOf(d.clips[what.index].motion);
        return m ? File{m->duration(), m->overlays()} : File{};
    };
}
const Along* of(const Plan& plan, Ref what) {
    for (const auto& a : plan.blocks) if (a.from.what == what) return &a;
    return nullptr;
}
void apply(Pack& d, const Plan& plan, const std::vector<Section>& was, std::size_t one, double change) {
    moveStages(d, was, one, plan.stages, change);
    for (const auto& a : plan.blocks) put(d, moved(a, change));
}
bool sound_(const Pack& d) {  // as the format has it: tidy, which every reader does, has nothing to put right
    auto tidied = d;
    tidied.tidy();
    return packText(tidied) == packText(d);
}
Pack random(std::mt19937& dice) {
    const auto some = [&](double most) { return static_cast<float>(std::round((dice() % 10000) / 10000. * most * 1e4) / 1e4); };
    Pack p;
    p.name = "Random";
    for (unsigned i = 0, n = 1 + dice() % 3; i < n; ++i) p.roles.push_back({"Character " + std::to_string(i + 1)});
    const int roles = static_cast<int>(p.roles.size());
    float at = 0.f;
    for (unsigned i = 0, n = dice() % 5; i < n; ++i) {
        const float end = at + .1f + some(8);
        p.sections.push_back({"S" + std::to_string(i), at, end, static_cast<Section::Mode>(dice() % 3)});
        at = end;
    }
    // Half of them on the stages' ends, as in a real pack.
    const auto place = [&](float& start, float& length) {
        if (!p.sections.empty() && dice() % 2) {
            const auto& x = p.sections[dice() % p.sections.size()];
            start = x.start;
            length = (std::max)(.05f, dice() % 2 ? x.end - x.start : some(5));
            if (dice() % 3 == 0) start = (std::max)(0.f, x.end - length);
        } else start = some(30), length = .05f + some(9);
    };
    const char* const names[]{"a.motion", "b.motion", "c.motion", "over.motion"};
    for (unsigned i = 0, n = dice() % 9; i < n; ++i) {
        auto c = clip(names[dice() % 4], 0, 1, static_cast<int>(dice() % roles), dice() % 2 ? some(3) : 0.f, .5f + some(2), dice() % 2 != 0);
        place(c.start, c.length);
        p.clips.push_back(c);
    }
    for (unsigned i = 0, n = dice() % 5; i < n; ++i) {
        auto x = sound("s.wav", 0, 1, some(2));
        place(x.start, x.length);
        x.loop = dice() % 2 != 0;
        p.sounds.push_back(x);
    }
    for (unsigned i = 0, n = dice() % 5; i < n; ++i) {
        auto x = face(static_cast<int>(dice() % roles), 0, 1);
        place(x.start, x.length);
        p.expressions.push_back(x);
    }
    for (unsigned i = 0, n = dice() % 4; i < n; ++i) {
        auto x = event(static_cast<int>(dice() % roles), some(30), dice() % 2 && !p.sections.empty() ? static_cast<int>(dice() % p.sections.size()) : -1);
        if (x.section < 0 && !p.sections.empty() && dice() % 2) x.time = p.sections[dice() % p.sections.size()].end;
        p.events.push_back(x);
    }
    for (unsigned i = 0, n = dice() % 3; i < n; ++i) {
        Lock x;
        x.role = static_cast<int>(dice() % roles);
        x.other = static_cast<int>(dice() % roles);
        place(x.start, x.length);
        p.locks.push_back(x);
        Attachment a;
        a.role = x.other;
        a.other = x.role;
        place(a.start, a.length);
        p.attachments.push_back(a);
        Effect e;
        place(e.start, e.length);
        p.effects.push_back(e);
        Shot s;
        s.target.role = x.other;
        s.name = "Shot " + std::to_string(i + 1);
        s.cue = dice() % 3 == 0;
        place(s.start, s.length);
        p.shots.push_back(s);
        Camera c;
        c.file = "c.vmd";
        place(c.start, c.length);
        p.cameras.push_back(c);
    }
    p.tidy();
    return p;
}
std::vector<Ref> pick(const Pack& p, std::mt19937& dice, unsigned oneIn) {
    std::vector<Ref> some;
    for (const auto& b : blocksOf(p)) if (dice() % oneIn == 0) some.push_back(b.what);
    return some;
}
}

int main(int argc, char** argv) {
    motion("a.motion", 80);
    motion("b.motion", 25);
    motion("c.motion", 160);
    motion("over.motion", 30, true);

    std::printf("---- What a stage's end carries ----\n");
    {
        Pack p;
        p.roles = {{"One"}, {"Two"}};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16, Section::Mode::loop}, {"Third", 16, 24}};
        p.clips = {clip("a.motion", 0, 8), clip("a.motion", 8, 8), clip("a.motion", 0, 24, 1),   // one a stage, and one through all of it
                   clip("c.motion", 16, 8, 0, 0.f)};
        p.expressions = {face(0, 8, 2), face(0, 6, 2), face(1, 3, 2), face(1, 8, 8)};
        p.events = {event(0, 8), event(0, 0, 0), event(0, 9)};
        p.sounds = {sound("step.wav", 8, .5f)};
        p.tidy();
        const auto was = p;
        const auto plan = carriedBy(p, 0);
        check(of(plan, {Kind::clip, 0})->goes == Goes::end && of(plan, {Kind::clip, 1})->goes == Goes::start, "the animations that fill the stages beside it grow and shrink");
        check(!of(plan, {Kind::clip, 2}) && !of(plan, {Kind::clip, 3}) && !of(plan, {Kind::face, 2}) && !of(plan, {Kind::event, 2}), "what does not touch it is left alone, and so is what goes on through it");
        check(of(plan, {Kind::face, 0})->goes == Goes::whole && of(plan, {Kind::face, 1})->goes == Goes::whole && of(plan, {Kind::sound, 0})->goes == Goes::whole, "what is shorter than its stage goes along whole, a footstep as well");
        check(of(plan, {Kind::face, 3})->goes == Goes::start, "an expression that fills a stage grows and shrinks with it too");
        check(of(plan, {Kind::event, 0}) && !of(plan, {Kind::event, 1}), "an action there goes along; one that waits for the button is there anyway");
        apply(p, plan, was.sections, 0, 1.5);
        check(p.sections[0].end == 9.5f && p.sections[1].start == 9.5f && p.sections[1].end == 16.f && p.clips[0].length == 9.5f && p.clips[1].start == 9.5f && p.clips[1].length == 6.5f &&
                  p.clips[1].in == 0.f && p.expressions[0].start == 9.5f && p.expressions[0].length == 2.f && p.expressions[1].start == 7.5f && p.events[0].time == 9.5f && p.sounds[0].start == 9.5f,
              "moved a second and a half later all of it is on it still, and the next stage's animation still begins at its beginning");
        // A second go, back again, from how the first left it.
        const auto then = p.sections;
        apply(p, carriedBy(p, 0), then, 0, -1.5);
        check(packText(p) == packText(was), "and taken back in a second go everything is what it was");
        apply(p, carriedBy(p, 0), was.sections, 0, -2.5);
        const auto shorter = p.sections;
        apply(p, carriedBy(p, 0), shorter, 0, 2.5);
        check(packText(p) == packText(was), "the same the other way");
        // A chain within a stage: the one beside it keeps meeting it.
        p.clips = {clip("a.motion", 0, 8), clip("a.motion", 8, 3), clip("b.motion", 11, 5)};
        check(of(carriedBy(p, 0), {Kind::clip, 1})->goes == Goes::start, "one with another right after it leaves no gap");
        p.clips = {clip("a.motion", 0, 8), clip("a.motion", 8, 3)};
        check(of(carriedBy(p, 0), {Kind::clip, 1})->goes == Goes::whole, "with nothing after it, it goes along whole");
        // One animation cut in two at the join goes on without a break.
        p.clips = {clip("c.motion", 0, 8, 0, .5f, 1.5f), clip("c.motion", 8, 8, 0, 12.5f, 1.5f)};
        const auto cut = carriedBy(p, 0);
        check(of(cut, {Kind::clip, 1})->onward, "the halves of one animation are known");
        apply(p, cut, was.sections, 0, -2.);
        check(near(p.clips[1].start, 6.) && near(p.clips[1].in, 9.5), "and the second plays on from the same place in its file");
        p = was;
        p.clips = {clip("b.motion", 0, 8, 0, 1.f, 1.f, true), clip("b.motion", 8, 8, 0, 1.5f, 1.f, true)};  // 1 + 8 = 9 = 3 rounds of 2.5 and 1.5
        const auto round = carriedBy(p, 0, filesOf(p));
        check(of(round, {Kind::clip, 1})->onward, "also of one that goes round and round");
        const auto roundWas = packText(p);
        apply(p, round, was.sections, 0, -4.);
        check(near(p.clips[1].in, 0.) || near(p.clips[1].in, 2.5), "which goes round backwards too");
        apply(p, round, was.sections, 0, 0.);
        check(packText(p) == roundWas, "and back");
        // Against the start.
        p = was;
        p.expressions = {face(0, 1, 7)};
        apply(p, carriedBy(p, 0), was.sections, 0, -5.);
        check(p.expressions[0].start == 0.f && near(p.expressions[0].length, 3.), "what would begin before the scene is cut short instead");
        // Two sounds in a row before the join: neither is a stage's own, so the one that ends on it goes along whole.
        p = was;
        p.clips.clear();
        p.expressions.clear();
        p.sounds = {sound("step.wav", 4, 2), sound("step.wav", 6, 2)};
        const auto steps = carriedBy(p, 0);
        check(steps.blocks.size() == 2 && of(steps, {Kind::sound, 1})->goes == Goes::whole, "a sound is moved, not stretched, though another ends where it begins");
        apply(p, steps, was.sections, 0, 1.);
        check(p.sounds[1].start == 7.f && p.sounds[1].length == 2.f && p.sounds[0].start == 4.f, "and is as long as it was");
        // Nothing carried goes past the timeline's end.
        p = was;
        p.clips.clear();
        p.expressions.clear();
        p.sounds = {sound("song.wav", 8, 7000)};
        check(near(carriedBy(p, 0).most, 192.), "nor past the two hours a pack can be");
    }
    {
        // What a stage's end carries has to be somewhere when it is let go: it goes no further than leaves each of them a
        // block, on its own side of the join.
        Pack p;
        p.roles = {{"One"}};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16}};
        p.clips = {clip("a.motion", 0, 5), clip("a.motion", 5, 3), clip("a.motion", 8, 4), clip("a.motion", 12, 4)};
        p.tidy();
        const auto was = p;
        auto plan = carriedBy(p, 0);
        check(near(plan.least, -2.95) && plan.stopsBack == Ref{Kind::clip, 1}, "a stage's end goes back no further than the animation that ends on it can be cut short");
        check(near(plan.most, 3.95) && plan.stopsOn == Ref{Kind::clip, 2}, "nor on, past the end of the one that begins there");
        const auto apart = [&] {
            for (std::size_t i = 0; i < 2; ++i) if (arrange::endOf(p.clips[i]) > p.sections[0].end + .002f) return false;
            for (std::size_t i = 2; i < 4; ++i) if (p.clips[i].start < p.sections[1].start - .002f) return false;
            return near(arrange::endOf(p.clips[1]), p.sections[0].end) && near(p.clips[2].start, p.sections[1].start);
        };
        apply(p, plan, was.sections, 0, plan.least);
        check(near(p.sections[0].end, 5.05) && near(p.clips[1].length, .05) && apart() && sound_(p), "at the one limit everything is in its own stage, and begins or ends on the join still");
        apply(p, plan, was.sections, 0, plan.most);
        check(near(p.sections[0].end, 11.95) && near(p.clips[2].length, .05) && apart() && sound_(p), "and at the other");
        // The same of what ends on a stage's end while something else is taken back with all that follows it.
        p = was;
        p.roles.push_back({"Two"});
        p.clips = {clip("a.motion", 5, 2), clip("a.motion", 4, 4, 1)};
        plan = following(p, 5., {{Kind::clip, 0}}, together(p, {{Kind::clip, 0}}));
        check(near(plan.least, -3.95) && plan.stopsBack == Ref{Kind::clip, 1}, "with all that follows, too, nothing is cut short to less than a block");
        apply(p, plan, was.sections, nowhere, plan.least);
        check(near(p.sections[0].end, 4.05) && near(p.clips[1].start, 4.) && near(p.clips[1].length, .05) && sound_(p), "and it ends with its stage to the last");
        // And towards the end of what a pack can be.
        p.sections = {{"First", 0, 8}, {"Second", 8, 7190}};
        p.clips = {clip("a.motion", 0, 5), clip("a.motion", 5, 3)};
        plan = following(p, 5., {{Kind::clip, 1}}, together(p, {{Kind::clip, 1}}));
        check(near(plan.most, 10.), "and no stage goes past two hours with it");
    }
    {
        // The one before is moved, not stretched: it ends at the same place in its file as before, so the one after it, which
        // plays on from there, begins at the same place too.
        Pack p;
        p.roles = {{"One"}};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16}};
        p.clips = {clip("c.motion", 4, 4), clip("c.motion", 8, 8, 0, 4.f)};
        p.tidy();
        const auto was = p;
        const auto plan = carriedBy(p, 0);
        apply(p, plan, was.sections, 0, 2.);
        check(of(plan, {Kind::clip, 0})->goes == Goes::whole && p.clips[0].start == 6.f && p.clips[1].start == 10.f && p.clips[1].in == 4.f, "a cut animation plays on without a jump when its first half is only moved");
        p = was;
        p.clips[0] = clip("c.motion", 0, 8);
        p.clips[1].in = 8.f;
        const auto cut = carriedBy(p, 0);
        apply(p, cut, was.sections, 0, 2.);
        check(near(p.clips[0].length, 10.) && near(p.clips[1].in, 10.), "and when it is stretched");
    }

    std::printf("---- What follows ----\n");
    {
        Pack p;
        p.roles = {{"One"}, {"Two"}};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16}, {"Third", 16, 24}};
        p.clips = {clip("a.motion", 0, 7), clip("a.motion", 9, 3), clip("a.motion", 9, 3, 1), clip("a.motion", 13, 11), clip("a.motion", 8, 8, 1), clip("a.motion", 0, 20, 1)};
        p.expressions = {face(0, 10, 1), face(0, 8.5f, 2)};
        p.events = {event(0, 12), event(0, 8.9f), event(0, 0, 2)};
        p.tidy();
        const auto was = p;
        auto plan = following(p, 9., {{Kind::clip, 1}}, together(p, {{Kind::clip, 1}}));
        check(of(plan, {Kind::clip, 2}) && of(plan, {Kind::clip, 3}) && of(plan, {Kind::face, 0}) && of(plan, {Kind::event, 0}), "all that begins with it or later follows, on every lane");
        check(!of(plan, {Kind::clip, 0}) && !of(plan, {Kind::face, 1}) && !of(plan, {Kind::event, 1}) && !of(plan, {Kind::clip, 5}), "and nothing that began before");
        check(plan.stages == 1 && of(plan, {Kind::clip, 4})->goes == Goes::end, "the stages' ends after it follow, and what fills a stage grows with it");
        check(!of(plan, {Kind::event, 2}), "an action that waits for a button follows its stage");
        apply(p, plan, was.sections, nowhere, 2.);
        check(p.sections[0].end == 8.f && p.sections[1].start == 8.f && p.sections[1].end == 18.f && p.sections[2].start == 18.f && p.sections[2].end == 26.f && p.clips[1].start == 11.f &&
                  p.clips[3].start == 15.f && p.clips[3].length == 11.f && p.clips[4].start == 8.f && p.clips[4].length == 10.f && sound_(p),
              "two seconds more, from there on");
        apply(p, plan, was.sections, nowhere, 0.);
        check(packText(p) == packText(was), "taken back, everything is what it was");
        check(near(plan.least, -7.9), "a stage is not shortened away");
        plan = followingStage(p, 0);
        check(plan.stages == 0 && of(plan, {Kind::clip, 4})->goes == Goes::whole && of(plan, {Kind::face, 1})->goes == Goes::whole, "after a stage's end everything moves whole");
        apply(p, plan, was.sections, 0, 3.);
        check(p.sections[0].end == 11.f && p.sections[1].end == 19.f && p.clips[4].start == 11.f && p.clips[4].length == 8.f && p.clips[0].length == 7.f && sound_(p), "and the stages keep their lengths");
        apply(p, plan, was.sections, 0, 0.);
        check(packText(p) == packText(was), "taken back, everything is what it was");
        check(together(p, {{Kind::clip, 1}, {Kind::event, 2}, {Kind::face, 1}}).blocks.size() == 2 && near(together(p, {{Kind::clip, 1}, {Kind::face, 1}}).least, -8.5), "several go no further than the first of them can");
    }
    {
        std::mt19937 dice(11);
        bool back = true, whole = true, kept = true, apart = true;
        int tried = 0;
        for (int round = 0; round < 4000; ++round) {
            auto p = random(dice);
            const auto was = p;
            const auto text = packText(p);
            Plan plan;
            std::size_t one = nowhere;
            const auto some = pick(p, dice, 3);
            const int which = dice() % 4;
            if (which == 0) plan = together(p, some);
            else if (which == 1 && !p.sections.empty()) plan = carriedBy(p, one = dice() % p.sections.size(), filesOf(was));
            else if (which == 2 && !p.sections.empty()) plan = followingStage(p, one = dice() % p.sections.size(), filesOf(was));
            else if (!some.empty()) {
                double from = 1e9;
                Block b;
                for (const auto& r : some) if (blockOf(p, r, b) && !b.fixed) from = (std::min)(from, static_cast<double>(b.times.start));
                if (from < 1e9) plan = following(p, from, some, together(p, some));
            }
            double least = (std::max)(plan.least, -40.), most = (std::min)(plan.most, 40.);
            if (one != nowhere) {
                least = (std::max)(least, static_cast<double>(p.sections[one].start) + .1 - p.sections[one].end);
                if (which == 1 && one + 1 < p.sections.size()) most = (std::min)(most, static_cast<double>(p.sections[one + 1].end) - .1 - p.sections[one].end);
            }
            for (int k = 0; k < 4; ++k) {
                const double change = std::clamp(-10. + (dice() % 2000) * .01, least, (std::max)(least, most));
                apply(p, plan, was.sections, one, change);
                // Its own limits kept, there is nothing for tidy to put right.
                auto tidied = p;
                tidied.tidy();
                bool same = true;
                const auto a = blocksOf(p), b = blocksOf(tidied);
                for (std::size_t i = 0; i < a.size(); ++i) same = same && near(a[i].times.start, b[i].times.start, 1e-5) && near(a[i].times.length, b[i].times.length, 1e-5) && a[i].times.in == b[i].times.in;
                for (std::size_t i = 0; i < p.sections.size(); ++i) same = same && near(p.sections[i].start, tidied.sections[i].start, 1e-5) && near(p.sections[i].end, tidied.sections[i].end, 1e-5);
                whole = whole && same;
                // Those that move whole keep their distance.
                if (which != 1)
                    for (const auto& along : plan.blocks) {
                        Block now;
                        blockOf(p, along.from.what, now);
                        if (along.goes == Goes::whole && plan.stages != one) kept = kept && near(now.times.start - along.from.times.start, change, 2e-3) && now.times.length == along.from.times.length;
                    }
                apart = apart && std::none_of(a.begin(), a.end(), [](const Block& x) { return x.times.start < 0.f || (!x.moment && x.times.length < .02f); });
                ++tried;
            }
            apply(p, plan, was.sections, one, 0.);
            back = back && packText(p) == text;
        }
        std::printf("  (%d moves of 4000 packs made at random)\n", tried);
        check(back, "whatever is moved however far, taken back the pack is what it was");
        check(whole, "wherever it goes, the pack is one the format allows");
        check(kept, "what moves whole keeps its length and its distance from the rest");
        check(apart, "nothing begins before the scene or is shorter than a block may be");
    }
    {
        const timedrag::Unit seconds, frames{30};
        check(near(nudged(2., 1, seconds, false, false), 2.01) && near(nudged(2., -1, frames, false, false), 59. / 30.) && near(nudged(2., 1, seconds, true, false), 2.1) && near(nudged(2., 1, frames, true, false), 70. / 30.) &&
                  near(nudged(2., 1, seconds, false, true), 2.001) && near(nudged(2., -1, frames, false, true), 599. / 300.),
              "an arrow key is a hundredth of a second or a frame, ten with Shift, a tenth with Alt");
        check(near(nudged(2.0033, 1, seconds, false, false), 2.01) && near(nudged(2.0033, -1, seconds, false, false), 2.), "from between two steps to the nearest that way");
        double at = 0.;
        for (int i = 0; i < 1000; ++i) at = std::round(static_cast<float>(nudged(at, 1, frames, false, false)) * 1e4) / 1e4;
        check(near(at, 1000. / 30., 1e-4), "a thousand frames on it is a thousand frames on, saved each time");
    }

    std::printf("---- Copied and pasted ----\n");
    {
        Pack p;
        p.roles = {{"Lead"}, {"Partner"}};
        p.sections = {{"First", 0, 8}, {"Second", 8, 16}};
        p.clips = {clip("a.motion", 2, 3), clip("b.motion", 3, 4, 1)};
        p.expressions = {face(1, 2.5f, 1)};
        p.events = {event(1, 0, 0)};
        Lock lock;
        lock.start = 4;
        p.locks = {lock};
        Shot cue;
        cue.cue = true;
        cue.name = "Close";
        cue.start = 1;
        p.shots = {cue};
        p.tidy();
        const auto was = p;
        const std::vector<Ref> all{{Kind::clip, 0}, {Kind::clip, 1}, {Kind::face, 0}, {Kind::event, 0}, {Kind::lock, 0}};
        const auto piece = copied(p, all);
        check(packText(p) == packText(was) && piece.count == 5 && near(piece.from, 2.) && near(piece.to, 8.), "copying changes nothing, and knows where the blocks begin and end");
        std::string why;
        auto whom = rolesFor(p, piece.blocks, -1, why);
        auto added = paste(p, piece, 10., whom, why);
        check(added.size() == 5 && p.clips.size() == 4 && p.clips[2].start == 10.f && p.clips[2].role == 0 && p.clips[3].start == 11.f && p.clips[3].role == 1 && near(p.expressions[1].start, 10.5) && sound_(p),
              "pasted, they keep their distance and their characters");
        check(p.events[1].section == -1 && near(p.events[1].time, 16.), "an action that waited for a button gets that moment as its time");
        remove(p, added);
        check(packText(p) == packText(was), "taken out again the pack is what it was");
        check(rolesFor(p, piece.blocks, 1, why) == std::vector<int>{0, 1}, "those of two characters keep them, whoever is selected");
        // One character's go to the one selected.
        const auto alone = copied(p, {{Kind::clip, 0}});
        added = paste(p, alone, 9., rolesFor(p, alone.blocks, 1, why), why);
        check(added.size() == 1 && p.clips.back().role == 1, "one character's blocks go to the character selected");
        remove(p, added);
        added = paste(p, copied(p, {{Kind::shot, 0}}), 9., rolesFor(p, p, -1, why), why);
        check(p.shots.size() == 2 && p.shots[1].name == "Close 2", "a cue gets a name of its own, as it is called by it");
        remove(p, added);
        {
            // Called by an action that is pasted with it, it is still the one called.
            const auto called = [](const Pack& d, std::size_t event) { return shotCalled(d.shots, d.events[event].value); };
            const auto cut = [&](const char* wanted) {
                auto e = event(0, 3);
                e.action = "camera.shot";
                e.value = wanted;
                return e;
            };
            Pack q;
            q.roles = {{"One"}};
            Shot wide = cue, close = cue, far_ = cue;
            wide.name = "Wide", wide.cue = false;
            far_.name = "Far", far_.cue = false;
            q.shots = {wide, close, far_};
            q.events = {cut("close"), cut("2"), cut("Far"), cut("3"), cut("Nobody"), cut("")};
            q.tidy();
            const auto had = packText(q);
            std::vector<Ref> these;
            for (std::size_t i = 0; i < 6; ++i) these.push_back({Kind::event, i});
            auto with = these;
            with.push_back({Kind::shot, 1});
            auto again = paste(q, copied(q, with), 20., {0}, why);
            check(q.shots.size() == 4 && q.shots[3].name == "Close 2" && called(q, 6) == 3 && called(q, 7) == 3 && q.events[6].value == "Close 2", "an action pasted with the cue it calls calls the new one, by whatever that is called");
            check(q.events[8].value == "Far" && q.events[9].value == "3" && q.events[10].value == "Nobody" && q.events[11].value.empty() && q.events[0].value == "close" && q.events[1].value == "2", "what calls another shot goes on as it was, and so does what was there");
            remove(q, again);
            check(packText(q) == had, "taken out again the pack is what it was");
            Pack other;
            other.roles = {{"One"}};
            Shot theirs = cue, more = cue;
            theirs.name = "CLOSE";
            more.name = "Up", more.cue = false;
            other.shots = {theirs, more, more, more};
            other.tidy();
            with.push_back({Kind::shot, 2});
            paste(other, copied(q, with), 5., {0}, why);
            check(other.shots.size() == 6 && called(other, 0) == 4 && called(other, 1) == 4 && called(other, 2) == 5 && called(other, 3) == 5 && other.shots[4].name == "Close 2" && other.shots[5].name == "Far", "in another pack too, where another shot has that name or that number");
            Pack left = other;
            left.shots.resize(4);
            left.events.clear();
            paste(left, copied(q, these), 5., {0}, why);
            check(left.events[1].value == "Close" && left.events[3].value == "Far" && called(left, 3) == nowhere, "one that was left behind is called by its name, not by whatever has its number here");
        }
        // Into packs of other people.
        Pack to;
        to.roles = {{"Partner"}, {"Lead"}, {"Third"}};
        whom = rolesFor(to, piece.blocks, -1, why);
        check(whom.size() == 2 && whom[0] == 1 && whom[1] == 0, "in another pack they go to the characters of the same name");
        to.roles = {{"Her"}, {"Him"}};
        whom = rolesFor(to, piece.blocks, -1, why);
        check(whom.size() == 2 && whom[0] == 0 && whom[1] == 1, "or in the same place");
        to.roles = {{"Alone"}};
        const auto before = packText(to);
        check(rolesFor(to, piece.blocks, -1, why).empty() && !why.empty() && packText(to) == before, "two people's do not go into a pack for one, and it says so");
        std::printf("       \"%s\"\n", why.c_str());
        const auto partner = copied(p, {{Kind::clip, 1}, {Kind::face, 0}});
        why.clear();
        whom = rolesFor(to, partner.blocks, -1, why);
        added = paste(to, partner, 0., whom, why);
        check(added.size() == 2 && to.clips[0].role == 0 && to.expressions[0].role == 0 && why.empty() && sound_(to), "one person's do, whichever they were");
        // As much as a pack can hold.
        Pack full;
        full.roles = {{"One"}};
        for (int i = 0; i < 60; ++i) {
            Camera c;
            c.file = "c.vmd";
            c.start = static_cast<float>(i);
            c.length = 1;
            full.cameras.push_back(c);
        }
        std::vector<Ref> five;
        for (std::size_t i = 0; i < 5; ++i) five.push_back({Kind::camera, i});
        const auto many = copied(full, five);
        check(paste(full, many, 60., {0}, why).empty() && !why.empty() && full.cameras.size() == 60, "never more of a kind than a pack can hold");
        std::printf("       \"%s\"\n", why.c_str());
        why.clear();
        check(paste(full, copied(full, {{Kind::camera, 0}}), 7199.5, {0}, why).empty() && !why.empty(), "nor past the end of its two hours");
    }
    {
        std::mt19937 dice(5);
        bool allowed = true, same = true, fair = true;
        for (int round = 0; round < 3000; ++round) {
            auto from = random(dice);
            auto to = random(dice);
            const auto text = packText(to);
            const auto some = pick(from, dice, 2);
            const auto piece = copied(from, some);
            std::string why;
            const auto whom = rolesFor(to, piece.blocks, dice() % 3 ? -1 : 0, why);
            const auto added = paste(to, piece, (dice() % 5000) * .01, whom, why);
            allowed = allowed && sound_(to) && added.size() == (whom.empty() ? 0 : piece.count);
            for (const auto r : rolesIn(to)) fair = fair && r < static_cast<int>(to.roles.size());
            remove(to, added);
            same = same && packText(to) == text;
        }
        check(allowed, "whatever is pasted wherever, the pack is one the format allows, and all of it is there or none");
        check(fair, "and everything in it is for somebody who is in it");
        check(same, "taken out again, the pack is what it was");
    }

    std::printf("---- Split ----\n");
    {
        Pack p;
        p.roles = {{"One"}};
        Clip c;
        c.motion = "round.motion";
        c.length = 10.f;
        c.loop = true;
        p.clips = {c};
        std::string why;
        const auto later = split(p, {{Kind::clip, 0}}, 8., [](Ref) { File file; file.length = 3.; return file; }, why);
        check(later.size() == 1 && near(p.clips[1].in, 2.), "a file that goes round is gone on with from its time round, not from past its end");
    }
    {
        Pack p;
        p.roles = {{"One"}};
        p.clips = {clip("c.motion", 1, 9, 0, .5f, 1.5f), clip("b.motion", 12, 9, 0, 1.f, 1.f, true)};
        p.sounds = {sound("s.wav", 2, 8, 1)};
        p.events = {event(0, 5)};
        Effect a, b;
        a.start = 0, a.length = 10;
        b.start = 1, b.length = 10;
        p.effects = {a, b};
        Shot first, cue;
        first.start = 0, first.length = 9, first.glide = 1;
        cue.start = 0, cue.length = 9, cue.cue = true;
        p.shots = {first, cue};
        p.tidy();
        std::string why;
        std::vector<Ref> all;
        for (const auto& x : blocksOf(p)) all.push_back(x.what);
        const auto later = split(p, all, 5., filesOf(p), why);
        check(later.size() == 5 && p.clips.size() == 3 && p.events.size() == 1 && p.shots.size() == 3 && sound_(p), "what the moment is in is cut in two; an action, a cue and what is elsewhere are not");
        check(near(p.clips[0].length, 4.) && near(p.clips[2].start, 5.) && near(p.clips[2].length, 5.) && near(p.clips[2].in, 6.5) && p.clips[2].blendIn == 0.f && p.clips[0].blendOut == .25f,
              "the later half goes on in its file where the first leaves off");
        check(p.effects.size() == 4 && p.effects[1].start == 5.f && p.effects[0].start == 0.f && p.effects[2].start == 1.f && p.effects[3].start == 5.f, "effects stay in their order");
        check(split(p, {{Kind::clip, 0}}, 1.02, filesOf(p), why).empty() && split(p, {{Kind::clip, 0}}, 4.98, filesOf(p), why).empty(), "nothing is cut so near its end that no block is left");
        Block half;
        bool places = true;
        for (const auto& r : later) places = places && blockOf(p, r, half) && half.times.start == 5.f;
        check(places, "it says where the later halves are");
    }
    {
        // A stage that has gone round, or a pack: an animation that fills it comes over from its end to its start by its
        // Loop blend. Its halves do not, and that is said (losesLoopBlend); everything else they play as it did.
        std::mt19937 dice(8);
        bool right = true, same = true;
        int lost = 0, kept = 0;
        for (int round = 0; round < 3000; ++round) {
            Pack p;
            p.roles = {{"One"}};
            p.sections = {{"First", 0, 4}, {"Round", 4, 10, dice() % 4 ? Section::Mode::loop : Section::Mode::once}, {"Last", 10, 14}};
            const float start = dice() % 3 ? 4.f : (dice() % 60) * .1f, end = dice() % 3 ? 10.f : start + 1.f + (dice() % 80) * .1f;
            p.clips = {clip("c.motion", start, end - start, 0, (dice() % 200) * .01f)};
            p.clips[0].loopBlend = dice() % 4 ? .3f : 0.f;
            p.clips[0].loop = dice() % 2 != 0;
            p.tidy();
            const auto whole = p;
            const double at = start + .3 + (dice() % 1000) * .001 * (end - start - .6);  // clear of its blends
            std::string why;
            const bool loses = losesLoopBlend(p, {Kind::clip, 0}, at);
            if (split(p, {{Kind::clip, 0}}, at, filesOf(whole), why).empty()) continue;
            Lap lap;
            lap.start = 4.f, lap.end = 10.f;
            lap.lapped = lap.wraps = p.sections[1].mode == Section::Mode::loop;
            bool fades = false;
            for (int k = 0; k < 60; ++k) {
                const double t = 4.0005 + k * .025;
                if (std::fabs(t - at) < 2e-3) continue;
                const auto a = roleAt(whole, 0, t, motionOf, &lap), b = roleAt(p, 0, t, motionOf, &lap);
                float before = 0.f, after = 0.f;
                for (const auto& layer : a) before = (std::max)(before, layer.outgoingWeight);
                for (const auto& layer : b) after = (std::max)(after, layer.outgoingWeight);
                fades = fades || (before > .01f && after <= 0.f);
                same = same && a.size() == b.size() && (a.empty() || (near(a[0].weight, b[0].weight, 1e-3) && near(a[0].seconds, b[0].seconds, 2e-3)));
            }
            right = right && fades == loses;
            ++(loses ? lost : kept);
        }
        std::printf("  (%d lose their Loop blend, %d do not)\n", lost, kept);
        check(lost > 500 && kept > 500 && right, "a cut that takes a stage its Loop blend is known, and no other is taken for one");
        check(same, "on a later time round the halves play the same moments of their file as the whole did");
        Pack p;
        p.roles = {{"One"}};
        p.ending = Pack::Ending::loop;
        p.clips = {clip("c.motion", 0, 10)};
        p.clips[0].loopBlend = .3f;
        p.tidy();
        check(losesLoopBlend(p, {Kind::clip, 0}, 5.) && !losesLoopBlend(p, {Kind::clip, 0}, 20.), "nor a pack that loops");
    }
    {
        // Against what is played: the same animation, as strongly, at the same moment of its file.
        std::mt19937 dice(3);
        bool clips = true, rest = true;
        int cut = 0, looked = 0;
        for (int round = 0; round < 3000; ++round) {
            Pack p;
            p.roles = {{"One"}};
            float at = (dice() % 300) * .01f;
            for (int i = 0; i < 4; ++i) {
                const char* const names[]{"a.motion", "b.motion", "c.motion"};
                auto c = clip(names[dice() % 3], at, 1.f + (dice() % 500) * .01f, 0, (dice() % 200) * .01f, .5f + (dice() % 150) * .01f, dice() % 2 != 0);
                p.clips.push_back(c);
                at += c.length + (dice() % 2 ? 0.f : (dice() % 100) * .01f);
            }
            auto over = clip("over.motion", 1.f + (dice() % 300) * .01f, 4.f);
            over.loop = true;
            p.clips.push_back(over);
            Expression e = face(0, 2, 6);
            Effect f;
            f.start = 2, f.length = 6;
            Attachment o;
            o.start = 2, o.length = 6;
            p.expressions = {e};
            p.effects = {f};
            p.attachments = {o};
            p.tidy();
            const auto whole = p;
            const std::size_t one = dice() % 5;
            const auto& block = whole.clips[one];
            const double moment = block.start + block.blendIn + .06 + (dice() % 1000) * .001 * (std::max)(0.f, block.length - block.blendIn - block.blendOut - .12f);
            std::string why;
            if (split(p, {{Kind::clip, one}}, moment, filesOf(p), why).empty()) continue;
            split(p, {{Kind::face, 0}, {Kind::effect, 0}, {Kind::object, 0}}, 2.6 + (dice() % 480) * .01, filesOf(p), why);
            ++cut;
            for (int k = 0; k < 60; ++k) {
                const double t = (dice() % 25000) * .001;
                // At the very moment of the cut either half may be asked.
                if (std::fabs(t - moment) < 2e-3) continue;
                const auto played = [&](const Pack& d) {
                    std::map<std::pair<std::string, int>, double> found;  // which file, where in it, how strongly
                    for (const auto& layer : roleAt(d, 0, t, motionOf)) found[{layer.clip->motion, static_cast<int>(std::lround(layer.seconds * 1000.))}] += layer.weight;
                    return found;
                };
                const auto was = played(whole), now = played(p);
                bool same = was.size() == now.size();
                for (const auto& [what, weight] : was) {
                    bool found = false;
                    for (const auto& [other, theirs] : now) found |= other.first == what.first && std::abs(other.second - what.second) <= 2 && near(weight, theirs, 1e-3);
                    same = same && found;
                }
                if (!same && clips) std::printf("       clip %zu of round %d cut at %.3f, at %.3f\n", one, round, moment, t);
                clips = clips && same;
                float a = 0, b = 0, c = 0;
                for (const auto& x : p.expressions) a = (std::max)(a, x.weightAt(static_cast<float>(t)));
                for (const auto& x : p.effects) b = (std::max)(b, x.weightAt(static_cast<float>(t)));
                for (const auto& x : p.attachments) c = (std::max)(c, x.weightAt(static_cast<float>(t)));
                rest = rest && near(a, whole.expressions[0].weightAt(static_cast<float>(t)), 1e-4) && near(b, whole.effects[0].weightAt(static_cast<float>(t)), 1e-4) && near(c, whole.attachments[0].weightAt(static_cast<float>(t)), 1e-4);
                ++looked;
            }
        }
        std::printf("  (%d packs with a clip cut in two, asked at %d moments)\n", cut, looked);
        check(cut > 1500 && clips, "a clip cut in two plays just as it did, whatever is before and after it, and so does one that lies over it");
        check(rest, "an expression, an effect and an object come and go just as they did");
    }

    std::printf("---- The files a piece brings ----\n");
    if (argc > 1) {
        const std::filesystem::path root = std::filesystem::absolute(argv[1]);
        std::error_code ignored;
        std::filesystem::remove_all(longPath(root), ignored);
        const auto write = [&](const std::filesystem::path& file, const std::string& text) {
            std::filesystem::create_directories(longPath(file.parent_path()), ignored);
            std::ofstream(longPath(file), std::ios::binary) << text;
        };
        const auto read = [&](const std::filesystem::path& file) {
            std::ifstream in(longPath(file), std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto here = root / L"From", there = root / L"To";
        write(here / L"motions" / L"dance.motion", "the dance");
        write(here / L"motions" / L"bow.motion", "a bow");
        write(here / L"sounds" / L"song.mp3", "la la la");
        write(here / L"cameras" / L"cam.vmd", "a camera");
        write(there / L"motions" / L"dance.motion", "another");       // as long as a dance is not
        write(there / L"motions" / L"dance 2.motion", "The dance");   // and as long, but not the same
        write(there / L"motions" / L"bow.motion", "a bow");           // the same file
        const std::string longName = std::string(150, 'x') + ".motion";
        write(here / L"motions" / longName, "long");
        write(there / L"motions" / longName, "other");
        Pack p;
        p.roles = {{"One"}};
        p.clips = {clip("dance.motion", 0, 1), clip("bow.motion", 1, 1), clip("dance.motion", 2, 1), clip(longName.c_str(), 3, 1)};
        p.sounds = {sound("song.mp3", 0, 1)};
        Camera c;
        c.file = "cam.vmd";
        c.length = 1;
        p.cameras = {c};
        auto brought = bring(here, there, p);
        check(brought.why.empty() && brought.motions["dance.motion"] == "dance 3.motion" && brought.motions["bow.motion"] == "bow.motion" && brought.sounds["song.mp3"] == "song.mp3" && brought.made.size() == 4,
              "a file that is there already is used, and one of the same name that is another is left alone");
        check(read(there / L"motions" / L"dance 3.motion") == "the dance" && read(there / L"motions" / L"dance.motion") == "another" && read(there / L"cameras" / L"cam.vmd") == "a camera", "what is copied is the file");
        check(brought.motions[longName] != longName && safeFile(brought.motions[longName]) && read(there / L"motions" / std::filesystem::u8path(brought.motions[longName])) == "long", "a name that is as long as it may be is still one a pack may have");
        rename(p, brought);
        check(p.clips[0].motion == "dance 3.motion" && p.clips[2].motion == "dance 3.motion" && p.clips[1].motion == "bow.motion", "and the blocks play them by their new names");
        takeBack(brought);
        check(!std::filesystem::exists(there / L"motions" / L"dance 3.motion") && !std::filesystem::exists(there / L"sounds" / L"song.mp3") && std::filesystem::exists(there / L"motions" / L"bow.motion"), "taken back, only what was copied goes");
        p.clips.push_back(clip("gone.motion", 0, 1));
        brought = bring(here, there, p);
        check(!brought.why.empty() && brought.made.empty() && !std::filesystem::exists(there / L"sounds" / L"song.mp3"), "with one of them gone, nothing is brought");
        std::printf("       \"%s\"\n", brought.why.c_str());
        // What was copied before the one that is missing is taken away again.
        Pack two;
        two.roles = {{"One"}};
        two.clips = {clip("dance.motion", 0, 1), clip("gone.motion", 1, 1)};
        brought = bring(here, there, two);
        check(!brought.why.empty() && brought.made.empty() && !std::filesystem::exists(there / L"motions" / L"dance 3.motion") && std::filesystem::exists(there / L"motions" / L"dance 2.motion"), "nor is the first left there when the second is gone");
        std::filesystem::remove_all(longPath(root), ignored);
    }

    std::printf(failures ? "%d FAILED\n" : "All tests of what is done to several blocks passed.\n", failures);
    return failures ? 1 : 0;
}
