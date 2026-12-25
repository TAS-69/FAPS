// How the Studio lays blocks out, what it draws on them and what it shows of the timeline (core/arrange.h and
// core/timeview.h). Every rule drawn is held against what is played: roleAt (core/timeline.cpp) is asked what a character
// does at moment after moment of packs made at random, and the drawn weight of each clip has to be the played one.
#include "../core/arrange.h"
#include "../core/timeline.h"
#include "../core/timeview.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>

using namespace faps;
using namespace faps::arrange;
using timedrag::Part;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
bool near(double a, double b, double within = 1e-4) { return std::fabs(a - b) <= within; }

// Animations of so many tenths of a second, by name.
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
Source sourceOf(const Clip& clip) {
    const auto* m = motionOf(clip.motion);
    return m ? Source{true, m->overlays(), m->duration()} : Source{};
}
Clip clip(const char* motion, float start, float length, float in = .25f, float out = .25f, int role = 0) {
    Clip c;
    c.motion = c.name = motion;
    c.role = role;
    c.start = start;
    c.length = length;
    c.blendIn = in;
    c.blendOut = out;
    return c;
}
std::vector<Source> sourcesOf(const Pack& pack) {
    std::vector<Source> sources;
    for (const auto& c : pack.clips) sources.push_back(sourceOf(c));
    return sources;
}
ClipRules rules(const Pack& pack, std::size_t i) { return rulesOf(pack, i, pack.duration(), sourcesOf(pack)); }
float played(const Pack& pack, std::size_t i, double seconds, const Lap* lap = nullptr) {
    float weight = 0.f;
    for (const auto& layer : roleAt(pack, pack.clips[i].role, seconds, motionOf, lap))
        if (layer.clip == &pack.clips[i]) weight += layer.weight;
    return weight;
}
}

int main() {
    motion("a", 40);
    motion("b", 25);
    motion("c", 80);
    motion("over", 30, true);

    // ---- Rows ----
    {
        const auto rows = rowsFor({{0.f, 4.f}, {4.f, 2.f}, {3.f, 5.f}, {3.5f, .2f}, {8.f, 1.f}});
        check(rows.of == std::vector<std::size_t>({0, 0, 1, 2, 0}) && rows.count == 3, "blocks that overlap go on rows of their own, those that only meet stay on one");
        check(rowsFor({}).count == 1, "an empty lane has a row");
        check(rowsFor({{1.f, 1.f}, {1.f, 3.f}}).of == std::vector<std::size_t>({1, 0}), "of two that begin together the longer has the upper row");
        check(rowsFor({{0.f, 1.6667f}, {1.6666f, 1.f}}).count == 1, "a hair over, as four decimals leave it, is no overlap");
        std::mt19937 dice(7);
        bool apart = true, tight = true;
        for (int round = 0; round < 400; ++round) {
            std::vector<std::pair<float, float>> blocks(1 + dice() % 60);
            for (auto& b : blocks) b = {(dice() % 400) * .05f, .05f + (dice() % 60) * .05f};
            const auto r = rowsFor(blocks);
            std::size_t most = 0;
            for (std::size_t i = 0; i < blocks.size(); ++i) {
                std::size_t here = 0;
                for (std::size_t j = 0; j < blocks.size(); ++j) {
                    const float endI = blocks[i].first + blocks[i].second, endJ = blocks[j].first + blocks[j].second;
                    here += blocks[j].first <= blocks[i].first + 1e-4f && endJ > blocks[i].first + 2e-3f;
                    if (i != j && r.of[i] == r.of[j]) apart = apart && (std::min)(endI, endJ) - (std::max)(blocks[i].first, blocks[j].first) < 2e-3f;
                }
                most = (std::max)(most, here);
            }
            tight = tight && r.count == most;
        }
        check(apart, "no two blocks on one row overlap, whatever they are, so each can be taken hold of");
        check(tight, "and there are no more rows than blocks at one moment");
    }

    // ---- What a clip does at its ends ----
    {
        Pack p;
        p.roles = {{"One"}, {"Two"}};
        p.clips = {clip("a", 1.f, 3.f), clip("b", 4.f, 2.f, .5f), clip("c", 10.f, 3.f)};
        auto first = rules(p, 0), second = rules(p, 1);
        check(first.in.ease == Ease::game && near(first.in.to, 1.25) && first.out.ease == Ease::clip && first.out.other == 1 && near(first.out.to, 4.5) && !first.out.own(),
              "a clip that meets the next is taken over by it, and its own Blend out is not used");
        check(second.in.ease == Ease::clip && second.in.other == 0 && near(second.in.to, 4.5) && second.out.ease == Ease::game && near(second.out.from, 5.75),
              "the next comes in over it, and goes back to the game's pose at its end");
        p.clips[1].start = 4.019f;
        check(rules(p, 0).out.ease == Ease::clip && rules(p, 0).gap == 0.f, "19 ms apart they still meet");
        p.clips[1].start = 3.981f;
        check(rules(p, 0).out.ease == Ease::clip && rules(p, 1).in.ease == Ease::clip && near(rules(p, 1).in.to, 4.481), "and 19 ms over they meet too, the next coming in by its own blend");
        p.clips[1].start = 3.979f;
        check(rules(p, 0).out.ease == Ease::cross && rules(p, 1).in.ease == Ease::cross, "21 ms over they overlap");
        p.clips[1].start = 4.021f;
        check(rules(p, 0).out.ease == Ease::game && near(rules(p, 0).gap, .021) && rules(p, 0).after == 1 && rules(p, 1).in.ease == Ease::game,
              "21 ms apart there is a gap, and the body starts back to the game's pose in it");
        p.clips[1].start = 4.3f;
        check(rules(p, 0).gap == 0.f, "one of .3 s is taken as meant");
        p.clips[1].start = 3.5f;
        first = rules(p, 0);
        second = rules(p, 1);
        check(first.out.ease == Ease::cross && near(first.out.from, 3.5) && near(first.out.to, 4.) && second.in.ease == Ease::cross && near(second.in.to, 4.) && !second.in.own(),
              "overlapping, they cross over the overlap");
        p.clips[1].role = 1;
        check(rules(p, 0).out.ease == Ease::game && rules(p, 1).in.ease == Ease::game, "another character's clip has nothing to do with it");
        p.clips[1] = clip("over", 3.5f, 2.f);
        check(rules(p, 0).out.ease == Ease::game && rules(p, 1).in.ease == Ease::game && near(rules(p, 1).out.from, 5.25), "nor has one that lies over it, which fades by its own blends");
        p.clips[1] = clip("missing", 4.f, 2.f);
        check(rules(p, 0).out.ease == Ease::game, "nor one whose animation is not there");
        p.clips = {clip("a", 1.f, 3.f, 0.f, 0.f)};
        check(rules(p, 0).in.ease == Ease::cut && rules(p, 0).out.ease == Ease::cut, "with no blends it comes and goes at once");
        p.clips = {clip("c", 1.f, 8.f), clip("a", 3.f, 2.f)};
        check(rules(p, 1).in.ease == Ease::cross && rules(p, 1).out.ease == Ease::cut && rules(p, 1).out.other == 0 && rules(p, 0).in.ease == Ease::game && rules(p, 0).out.ease == Ease::game && rules(p, 0).out.own(),
              "one all inside another comes over it and is gone at once, and the one around it has its own blends");
        p.sections = {{"Once", 0, 4}, {"Round", 4, 8, Section::Mode::loop}};
        p.clips = {clip("a", 0.f, 4.f), clip("c", 4.f, 4.f)};
        check(rules(p, 1).out.ease == Ease::round && rules(p, 1).out.own() && rules(p, 0).out.ease == Ease::clip, "at the end of a looping stage there is no blend while it goes round");
        p.sections.clear();
        p.repeat = true;
        check(rules(p, 1).out.ease == Ease::round, "nor at the end of a pack that loops");

        // Where its file runs out.
        p.repeat = false;
        p.clips = {clip("a", 1.f, 6.f), clip("a", 10.f, 6.f)};
        p.clips[1].loop = true;
        check(near(rules(p, 0).heldFrom, 5.) && near(rules(p, 1).heldFrom, 16.), "a clip longer than its file holds its last pose from where it runs out, one that loops never does");
        p.clips[0].in = 1.f;
        p.clips[0].speed = 2.f;
        check(near(rules(p, 0).heldFrom, 2.5), "sooner when it starts later in its file, and faster");
        const auto layers = roleAt(p, 0, 2.6, motionOf);
        check(layers.size() == 1 && near(layers[0].seconds, 4.) && near(roleAt(p, 0, 2.4, motionOf)[0].seconds, 3.8), "as it is played");
    }

    // ---- The drawn weight is the played one ----
    {
        std::mt19937 dice(11);
        const auto some = [&](float step, int most) { return static_cast<float>(dice() % most) * step; };
        int moments = 0, wrong = 0, crossed = 0, met = 0, gone = 0, dropped = 0;
        for (int round = 0; round < 3000; ++round) {
            Pack p;
            p.roles = {{"One"}, {"Two"}};
            const int count = 1 + static_cast<int>(dice() % 5);
            float at = some(.25f, 4);
            for (int i = 0; i < count; ++i) {
                const float length = .5f + some(.25f, 12);
                p.clips.push_back(clip(dice() % 5 ? "a" : "over", at, length, some(.1f, 8), some(.1f, 8), dice() % 8 ? 0 : 1));
                // It meets the next (a hair apart or a hair over too), laps over it, lies all under it, or leaves a gap.
                const int how = static_cast<int>(dice() % 6);
                at = (std::max)(0.f, at + length + (how == 0 ? 0.f : how == 1 ? (dice() % 2 ? .015f : -.015f) : how == 2 ? -some(.25f, 8) : how == 5 ? -some(.25f, 16) : how == 3 ? .1f : some(.25f, 8)));
            }
            const float finish = p.duration();
            const auto sources = sourcesOf(p);
            for (std::size_t i = 0; i < p.clips.size(); ++i) {
                const auto r = rulesOf(p, i, finish, sources);
                const auto& c = p.clips[i];
                crossed += r.in.ease == Ease::cross;
                met += r.in.ease == Ease::clip;
                gone += r.gap > 0.f;
                for (const auto& share : r.shares) dropped += share.by == Share::By::none;
                if (sourceOf(c).overlay) continue;  // with nothing under it, it plays as a whole body, by the same blends
                for (int k = 1; k < 40; ++k) {
                    const float t = c.start + c.length * k / 40.f + .0013f;
                    if (t >= endOf(c) - 1e-4f) continue;
                    bool edge = false;
                    for (const auto& other : p.clips) {
                        // On an edge of another clip, which one plays is a matter of the last bit.
                        edge = edge || std::fabs(other.start - t) < 1e-3f || std::fabs(endOf(other) - t) < 1e-3f;
                    }
                    if (edge) continue;
                    const float drawn = r.weightAt(t), real = played(p, i, t);
                    ++moments;
                    if (std::fabs(drawn - real) > 2e-3f && ++wrong <= 5) std::printf("       round %d clip %d at %.4f: drawn %.4f, played %.4f\n", round, static_cast<int>(i), t, drawn, real);
                }
            }
        }
        std::printf("       %d moments: %d crossings, %d meetings, %d small gaps, %d with three at once; %d wrong\n", moments, crossed, met, gone,
                    dropped, wrong);
        check(moments > 50000 && crossed > 200 && met > 200 && gone > 100 && dropped > 50, "packs of every kind were tried");
        check(wrong == 0, "and every clip is drawn as far in as it is played, at every moment");
    }
    {
        // On a looping stage's later laps, and at its seam.
        Pack p;
        p.roles = {{"One"}};
        p.sections = {{"Round", 0, 4, Section::Mode::loop}, {"Out", 4, 6}};
        p.clips = {clip("a", 0.f, 4.f), clip("b", 4.f, 2.f)};
        p.clips[0].loopBlend = .4f;
        const Lap lap{0.f, 4.f, true, true};
        const auto seams = [&](float from, float to) { return seamsOf(p, p.clips[0], p.duration(), sourceOf(p.clips[0]), from, to); };
        check(seams(-1.f, 100.f).size() == 1 && seams(-1.f, 100.f)[0].at == 0.f && near(seams(-1.f, 100.f)[0].most, 1.), "a clip across a looping stage has a seam at the stage's start");
        const auto outgoing = [&](double t) { return roleAt(p, 0, t, motionOf, &lap)[0].outgoingWeight; };
        check(outgoing(.1) > 0.f && outgoing(.41) == 0.f, "where its loop blend is played, for as long as it says");
        p.clips[0].loopBlend = 3.f;
        check(outgoing(.99) > 0.f && outgoing(1.01) == 0.f, "and never for more than a quarter of the lap");
        p.sections.clear();
        check(seams(-1.f, 100.f).empty(), "one that does not go round has none");
        p.clips = {clip("a", 1.f, 11.f)};
        p.clips[0].loop = true;
        p.clips[0].in = 1.f;
        p.clips[0].speed = 2.f;
        const auto rounds = seams(0.f, 100.f);
        check(rounds.size() == 5 && near(rounds[0].at, 2.5) && near(rounds[4].at, 10.5) && near(rounds[0].most, .5), "one whose file loops has one each time it comes round");
        check(near(roleAt(p, 0, 2.49, motionOf)[0].seconds, 3.98, 1e-3) && near(roleAt(p, 0, 2.51, motionOf)[0].seconds, .02, 1e-3), "just where it does");
        check(seams(5.f, 7.f).size() == 1, "only those in view are worked out");
        const auto r = roundsOf(1.f, 1.f, 2.f, 4.);
        check(near(r.nearest(3.), 2.5) && near(r.nearest(0.), 2.5) && near(r.nearest(8.9), 8.5) && near(timesRound(11.f, 2.f, 4.), 5.5), "and the nearest of them to any moment");
        check(near(pastEnd(10.f, 5.f, 12.f), 3.) && pastEnd(10.f, 5.f, 20.f) == 0.f && pastEnd(30.f, 5.f, 20.f) == 5.f, "how much of a block lies past the scene's end");
    }

    // ---- The handles on a block ----
    {
        std::mt19937 dice(3);
        const auto some = [&](double from, double to) { return from + (to - from) * (dice() % 10001) / 10000.; };
        bool clear = true, inside = true, wide = true, once = true;
        int slips = 0, blends = 0, loops = 0, none = 0;
        for (int i = 0; i < 40000; ++i) {
            const double scale = some(.75, 2.), handle = 8. * scale, x0 = some(-400., 900.), x1 = x0 + some(1., 700.) * scale, left = 0., right = 800.;
            const Handles has{dice() % 3 != 0, dice() % 3 != 0, dice() % 3 == 0, dice() % 2 == 0, dice() % 2 == 0, some(x0, x1), some(x0, x1), some(x0, x1)};
            const auto grips = gripsOf(x0, x1, left, right, scale, handle, has);
            none += grips.empty();
            wide = wide && (grips.empty() || x1 - x0 >= 48. * scale - 1e-6);
            for (std::size_t a = 0; a < grips.size(); ++a) {
                const auto& g = grips[a];
                inside = inside && g.from >= x0 + handle - 1e-6 && g.to <= x1 - handle + 1e-6 && g.from >= left - 1e-6 && g.to <= right + 1e-6 && g.to > g.from;
                for (std::size_t b = a + 1; b < grips.size(); ++b) {
                    clear = clear && (g.top != grips[b].top || g.from >= grips[b].to - 1e-6 || grips[b].from >= g.to - 1e-6);
                    once = once && g.part != grips[b].part;
                }
                slips += g.part == Part::slip;
                loops += g.part == Part::loopBlend;
                blends += g.part == Part::blendIn || g.part == Part::blendOut;
            }
        }
        check(clear, "no two handles on a block lie over each other");
        check(inside, "and none over the ends it is trimmed by, or out of view");
        check(wide && none > 1000, "a block less than 48 pixels wide has none: all of it is there to move it by");
        check(once && slips > 1000 && blends > 1000 && loops > 1000, "each is there once, when there is room");
        const auto same = gripsOf(0., 200., 0., 800., 1., 8., {true, true, false, false, false, 100., 100.});
        check(same.size() == 2 && near(same[0].to, 100.) && near(same[1].from, 100.) && same[0].part == Part::blendIn, "a blend in that ends where the blend out begins has its handle beside the other's");
        const auto corner = gripsOf(0., 200., 0., 800., 1., 8., {true, true, false, false, false, 0., 200.});
        check(corner.size() == 2 && near(corner[0].from, 8.) && near(corner[1].to, 192.), "one of no length sits just inside the end, clear of the trim");
        const auto across = gripsOf(-5000., 5000., 0., 800., 1., 8., {false, false, false, true, true});
        check(across.size() == 1 && across[0].part == Part::slip && near(across[0].to, 800.), "the slip is at the view's edge while the block's end is out of sight");
        const auto both = gripsOf(0., 200., 0., 800., 1., 8., {false, false, false, true, true});
        bool free = both.size() == 2;
        for (const auto& g : both) free = free && !g.top && g.from > 140.;
        check(free, "in its corner while that shows, the middle of the block left to move it by");
    }

    // ---- The view ----
    {
        using namespace faps::timeview;
        const Look look{60., 3.};
        const Look in = zoomed(look, look, 1.2, 250., 100., 1000.);
        check(near(in.perSecond, 72.) && near(in.seconds(250.), look.seconds(250.), 1e-9), "zoomed about the pointer, the second under it stays");
        Sight sight;
        sight.set(look);
        bool still = true;
        for (int notch = 0; notch < 12; ++notch) {
            sight.go(zoomed(sight.now(), sight.going(), notch < 6 ? 1.2 : 1. / 1.2, 250., 100., 1000.));
            for (int frame = 0; frame < 2; ++frame) {
                sight.step(1. / 60.);
                still = still && near(sight.now().seconds(250.), look.seconds(250.), 1e-6);
            }
        }
        for (int frame = 0; frame < 60; ++frame) sight.step(1. / 60.);
        check(still && !sight.moving() && near(sight.now().perSecond, 60., 1e-6) && near(sight.now().scroll, 3., 1e-6), "all of the way there too, notch on notch, and back is back");
        sight.go({600., 40.});
        sight.step(1.);
        check(!sight.moving() && sight.now().perSecond == 600. && sight.now().scroll == 40., "it gets there");
        bool kept_ = true, fits = true;
        std::mt19937 dice(5);
        for (int i = 0; i < 4000; ++i) {
            const double extent = .5 + dice() % 7200, width = 200. + dice() % 3000;
            const Look now{furthest(extent, width) + dice() % 900, kept(dice() % 7300 * 1., 60., extent, width)};
            for (const double by : {.2, .83, 1.2, 9.}) {
                const auto to = zoomed(now, now, by, dice() % 200, extent, width);
                kept_ = kept_ && to.perSecond >= furthest(extent, width) - 1e-9 && to.perSecond <= closest && to.scroll >= -lead / to.perSecond - 1e-9;
            }
            const double from = dice() % 1000 * .1, span = .05 + dice() % 2000 * .1;
            const auto fit = fitted(from, from + span, width);
            fits = fits && fit.x(from) >= -1e-6 && fit.x(from + span) <= width + 1e-6 && (fit.perSecond == closest || fit.x(from + span) - fit.x(from) > width * .75);
        }
        check(kept_, "the wheel never leaves the scene");
        check(fits, "and a fit shows all of what it fits, as large as it goes");
        const auto brief = opening(5.5, 1000.), song = opening(210., 1000.), pose = opening(1., 1000.);
        check(brief.x(5.5) <= 1000. && brief.x(5.5) > 800. && near(brief.x(0.), lead), "a short pack is first seen whole, as wide as the timeline");
        check(near(song.perSecond, 60.) && near(song.x(0.), lead), "a long one from its start");
        check(pose.perSecond == 480. && opening(0., 50.).perSecond >= 60., "and one of a moment no larger than is of use");
        const auto empty = opening(0., 1000.);
        check(empty.perSecond == 60. && empty.scroll < 0., "a new pack, with nothing on it yet, is not enlarged: its first animation may be a long one");
        check(kept(-5., 60., 100., 1000.) == -lead / 60. && near(kept(500., 60., 100., 1000.), 100. - 250. / 60.), "the view stops a little before the start, and while the end still shows");
        check(near(showing(look, 4., 1000., 24.), 3.) && near(showing(look, 1., 1000., 24.), .6) && near(showing(look, 30., 1000., 24.), 30. - 976. / 60.), "brought into view by no more than it takes");
        check(strayed(look, 2.9, 1000.) && strayed(look, 19., 1000.) && !strayed(look, 5., 1000.) && near(caughtUp(look, 19., 1000.), 16.5), "the playhead is followed when it leaves the view, either way");
        const Overview all{100., 500., 50.};
        check(near(all.x(25.), 350.) && near(all.seconds(350.), 25.) && all.seconds(0.) == 0. && all.x(80.) == 600., "the overview: a second and its place, there and back");
        const Look seen{100., 10.};  // ten seconds of it
        const auto by = [&](Part part, double seconds) { return pulled(seen, part, seconds, 50., 1000.); };
        check(near(by(Part::whole, 5.).scroll, 15.) && by(Part::whole, 5.).perSecond == 100., "its box dragged moves the view");
        check(near(by(Part::end, 10.).perSecond, 50.) && near(by(Part::end, 10.).scroll, 10.) && near(by(Part::start, 5.).perSecond, 200.) && near(by(Part::start, 5.).seconds(1000.), 20.),
              "its ends let in more or less, the other end staying");
        check(near(by(Part::end, -50.).perSecond, closest, 1e-6) && by(Part::start, 50.).perSecond > closest - 1., "and never turn it inside out");
    }

    // ---- The playhead from the keyboard ----
    {
        using namespace faps::timeview;
        const timedrag::Unit seconds, frames{30};
        check(near(stepped(2., 1, seconds, false, false, 24.), 2.1) && near(stepped(2., -1, seconds, false, false, 24.), 1.9) && near(stepped(2., 1, frames, false, false, 24.), 61. / 30.),
              "a step is a tenth of a second, or a frame");
        check(near(stepped(2., 1, seconds, true, false, 24.), 3.) && near(stepped(2., -1, seconds, false, true, 24.), 1.99) && near(stepped(2., 1, frames, true, false, 24.), 70. / 30.),
              "Shift is ten of them, Alt a tenth of one");
        check(near(stepped(2.0333, 1, seconds, false, false, 24.), 2.1) && near(stepped(2.0333, -1, seconds, false, false, 24.), 2.) && near(stepped(2.0333, 1, seconds, true, false, 24.), 3.),
              "from between two steps the next is the nearest that way");
        check(stepped(23.95, 1, seconds, false, false, 24.) == 24. && stepped(.05, -1, seconds, false, false, 24.) == 0. && stepped(24., 1, seconds, true, false, 24.) == 24., "no further than the scene goes");
        double at = 0.;
        for (int i = 0; i < 1000; ++i) at = static_cast<float>(stepped(at, 1, frames, false, false, 100.));
        check(near(at, 1000. / 30., 1e-4), "a thousand steps are a thousand frames, through a float each time");
        const std::vector<double> stops{0., 4., 2.5, 9., 4.0004, 40.};
        check(nextStop(stops, 2.5, 1, 24.) == 4. && nextStop(stops, 4., 1, 24.) == 9. && nextStop(stops, 9., 1, 24.) == 24. && nextStop(stops, 4., -1, 24.) == 2.5 && nextStop(stops, 1., -1, 24.) == 0. && nextStop(stops, 50., -1, 24.) == 9.,
              "from one place where something begins or ends to the next, and no further than the scene");
    }

    std::printf(failures ? "%d FAILED\n" : "All timeline layout tests passed.\n", failures);
    return failures ? 1 : 0;
}
