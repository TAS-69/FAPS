// How the player has packs played, on the scene runtime with a pretend game: their own Loop (stage::setLooping), which
// carries a pack over its seam with nothing let go of and nobody standing still, and exact alignment
// (stage::setExactAlignment), which leaves everyone as the animation has them; the faces they chose (SimSettings::
// faceChoice); their own pace, stages moving on by themselves, a picture at a time and the stage picker; and the full-gear
// toggle, as far as the scene decides whose gear is hidden and when it comes back (tests/gear_tests.cpp has what
// happens to it). Each off is as it always was.
// playing_tests.exe <game folder> <animation> <folder of a pack with a hold>
#include "pretend_game.h"
#include "vmd_writer.h"
#include "../core/mmd.h"
#include "../core/timeline.h"

#include <functional>
#include <set>

namespace {
double clockNow = 1000.;
double steadyClock() { return clockNow; }
constexpr double frame = 1. / 60.;

std::shared_ptr<const Binding> man, woman;
std::filesystem::path home;

// What one frame of a scene showed.
struct Shown {
    double time = 0.;                      // where the pack's clock was
    bool seam = false;                     // it had gone round since the last frame
    int section = -1;                      // the stage playing
    bool posed = false, blended = false;   // everyone in the scene's pose; and anyone only partly so (near the game's)
    float weight = 0.f;                    // how far whoever is the least in it is, 0 to 1
    std::vector<std::vector<XMVECTOR>> joints;  // every body joint of every role, in the world
    float face = 0.f;                      // how far the first role's face is taken to its expressions, at the most
    float hold = -1.f;                     // the pack's first hold's share, 0 to 1
    bool simulated = false;
    std::vector<std::string> ran;          // actions run in it
};
std::vector<std::pair<std::uint32_t, std::uint32_t>> heardEvents;  // the scene's holds, as a listening mod hears of them
void FAPS_CALL heardHold(void*, std::uint32_t event, std::uint32_t detail, const FapsState*) { heardEvents.push_back({event, detail}); }
struct Playing {
    std::vector<Shown> frames;
    int undone = 0;       // times what the scene changed was put back while it played
    bool finished = false;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> events;
    std::vector<stage::CameraView> views;
};

struct Body { std::shared_ptr<const Binding> binding; Vec3 at; float yaw; float legs = 1.f, arms = 1.f, trunk = 1.f; };
void stand(const std::vector<Body>& bodies) {
    people.clear();
    std::uintptr_t actor = 0;
    for (const auto& b : bodies) people[++actor] = {{b.at, {1, 1, 1}, yawed(b.yaw)}, b.binding, build(*b.binding->rig, b.legs, b.arms, b.trunk)};
}
void startScene(const Pack& pack, const std::filesystem::path& folder, bool byPlayer) {
    std::vector<stage::Cast> cast(pack.roles.size());
    for (std::size_t i = 0; i < cast.size(); ++i) cast[i].actor = i + 1;
    stage::PlayFlags flags;
    flags.byPlayer = byPlayer;
    ran.clear();
    heardEvents.clear();
    stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast, flags);
    stage::play();
}
Shown look(const Playing& so, bool camera, std::vector<stage::CameraView>* views) {
    Shown f;
    const auto status = stage::status();
    f.time = status.time;
    f.seam = !so.frames.empty() && f.time < so.frames.back().time - 1e-6;
    f.section = status.section;
    f.posed = true;
    f.weight = 1.f;
    for (auto& [actor, p] : people) {
        f.weight = (std::min)(f.weight, p.pose ? p.pose->weight : 0.f);
        if (!p.pose) {
            f.posed = false;
            continue;
        }
        f.blended = f.blended || p.pose->weight < .999f;
        const auto all = drawn(p);
        std::vector<XMVECTOR> mine;
        for (int slot = 0; slot < sFingers; ++slot)
            if (p.binding->bone[slot] >= 0) mine.push_back(all[static_cast<std::size_t>(p.binding->bone[slot])]);
        f.joints.push_back(std::move(mine));
    }
    if (people[1].pose)
        for (const auto& move : people[1].pose->face) f.face = (std::max)(f.face, move.weight);
    for (const auto& hold : stage::holds())
        if (!hold.live) {
            f.hold = hold.share;
            break;
        }
    stage::BodyInfo body;
    for (int role = 0; role < static_cast<int>(people.size()); ++role) f.simulated = f.simulated || (stage::body(role, body) && body.simulated);
    f.ran.swap(ran);
    if (camera && views) {
        stage::CameraView view;
        if (stage::cameraView(45.f, view)) views->push_back(view);
    }
    return f;
}
// Plays a pack for so many seconds of its scene, or until it ends. `each` is called before every frame.
Playing play(const Pack& pack, const std::filesystem::path& folder, const std::vector<Body>& bodies, double seconds, bool byPlayer = true,
             bool camera = false, const std::function<void(double)>& each = {}) {
    stand(bodies);
    const int before = undone;
    startScene(pack, folder, byPlayer);
    Playing so;
    for (double t = 0.; t < seconds; t += frame) {
        clockNow += frame;
        if (each) each(t);
        stage::tick();
        so.events.swap(heardEvents);
        so.finished = stage::status().finished;
        if (so.finished) break;
        so.frames.push_back(look(so, camera, &so.views));
    }
    so.undone = undone - before;
    stage::close();
    clockNow += frame;
    stage::tick();
    return so;
}
// Runs an open scene on so many seconds, `each` after every frame.
void run(double seconds, const std::function<void()>& each = {}) {
    for (double t = 0.; t < seconds - 1e-9; t += frame) {
        clockNow += frame;
        stage::tick();
        if (each) each();
    }
}
void shut() {
    stage::close();
    run(frame);
}

// How a scene moved: the most any joint went in one frame, and the most that changed from one frame to the next, over
// the frames round its seams (from just before one to `after` seconds on, all that a seam takes to be worked off) and
// over all the others, from `from` seconds in, past its first blend from the game's pose, `to` seconds. Not the moment
// after one stage has handed over to the next: their clips' own blends are the pack's, and as they always were.
struct Moved {
    float seam = 0.f, own = 0.f, seamJerk = 0.f, ownJerk = 0.f;
    int seams = 0;
};
Moved measure(const Playing& so, double from, double to = 1e9, double after = 1.25) {
    Moved m;
    const auto& f = so.frames;
    std::vector<char> close(f.size(), 0), handing(f.size(), 0);
    for (std::size_t i = 1; i < f.size(); ++i)
        if (f[i].section != f[i - 1].section && !f[i].seam)
            for (std::size_t k = i; k < f.size() && k < i + static_cast<std::size_t>(.35 / frame); ++k) handing[k] = 1;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (f[i].seam) {
            ++m.seams;
            for (std::size_t k = i > 2 ? i - 2 : 0; k < f.size() && k < i + static_cast<std::size_t>(after / frame); ++k) close[k] = 1;
        }
    const auto start = static_cast<std::size_t>(from / frame);
    for (std::size_t i = (std::max)(start, std::size_t{2}); i < f.size() && static_cast<double>(i) * frame < to; ++i) {
        if (handing[i] || f[i].joints.size() != f[i - 1].joints.size() || f[i].joints.size() != f[i - 2].joints.size()) continue;
        for (std::size_t p = 0; p < f[i].joints.size(); ++p)
            for (std::size_t j = 0; j < f[i].joints[p].size(); ++j) {
                const auto now = f[i].joints[p][j] - f[i - 1].joints[p][j], was = f[i - 1].joints[p][j] - f[i - 2].joints[p][j];
                (close[i] ? m.seam : m.own) = (std::max)(close[i] ? m.seam : m.own, length(now));
                (close[i] ? m.seamJerk : m.ownJerk) = (std::max)(close[i] ? m.seamJerk : m.ownJerk, length(now - was));
            }
    }
    return m;
}
// `own`: the same pack played once with Loop off, away from its blends with the game's pose - its own movement.
void tell(const char* what, const Moved& m, const Moved& own) {
    std::printf("%s: %d seams; the furthest a joint goes in a frame %.1f mm over a seam, %.1f mm in the animation; the largest change of pace %.1f and %.1f mm\n", what,
                m.seams, m.seam * 1000.f, own.own * 1000.f, m.seamJerk * 1000.f, own.ownJerk * 1000.f);
}
// Everyone in the scene's whole pose in every frame from `from` seconds on.
bool wholeThroughout(const Playing& so, double from) {
    for (std::size_t i = static_cast<std::size_t>(from / frame); i < so.frames.size(); ++i)
        if (!so.frames[i].posed || so.frames[i].blended) return false;
    return !so.frames.empty();
}
// The pack's own movement: played once with Loop off, from `from` seconds in to its last blend out.
Moved ownOf(const Pack& pack, const std::filesystem::path& folder, const std::vector<Body>& bodies, double from) {
    auto once = pack;
    once.ending = Pack::Ending::start;
    once.repeat = false;
    stage::setLooping(false);
    const auto m = measure(play(once, folder, bodies, once.duration() + 1.), from, once.duration() - .35);
    stage::setLooping(true);
    return m;
}
bool same(const Playing& a, const Playing& b) {
    if (a.frames.size() != b.frames.size() || a.finished != b.finished || a.undone != b.undone || a.events != b.events) return false;
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        const auto &x = a.frames[i], &y = b.frames[i];
        if (x.time != y.time || x.posed != y.posed || x.blended != y.blended || x.face != y.face || x.ran != y.ran || x.joints.size() != y.joints.size() ||
            std::memcmp(&x.hold, &y.hold, sizeof x.hold) != 0)
            return false;
        for (std::size_t p = 0; p < x.joints.size(); ++p)
            if (std::memcmp(x.joints[p].data(), y.joints[p].data(), x.joints[p].size() * sizeof(XMVECTOR)) != 0) return false;
    }
    return true;
}

Clip whole(const std::string& motion, int role, float length) {
    Clip c;
    c.role = role;
    c.motion = motion;
    c.length = length;
    return c;
}
Pack named(const char* name, std::vector<Role> roles) {
    Pack p;
    p.id = name;
    p.name = name;
    p.roles = std::move(roles);
    return p;
}

// ---- The player's own Loop ------------------------------------------------------------------------------------------

void oneClip(const char* animation) {
    const auto file = importMotion(animation);
    check(!file.motions.empty(), "the animation reads");
    if (file.motions.empty()) return;
    const auto& motion = *file.motions[0];
    writeMotion(home / L"motions" / L"walk.motion", motion);
    // Three quarters of the walk, on the spot: its end is nothing like its start.
    auto pack = named("one-clip", {{"Walker"}});
    auto clip = whole("walk.motion", 0, motion.duration() * .75f);
    clip.inPlace = true;
    pack.clips = {clip};
    pack.tidy();
    const double lap = pack.duration();
    const std::vector<Body> bodies{{man, {4, 1, -3}, .6f}};

    const auto own = ownOf(pack, home, bodies, .4);
    const auto looped = play(pack, home, bodies, lap * 5.5);
    const auto m = measure(looped, .4);
    tell("one clip, looping", m, own);
    check(m.seams >= 3 && !looped.finished && looped.undone == 0, "a pack of one clip goes round and round, and never comes to its end");
    check(wholeThroughout(looped, .4), "with the body in the scene's whole pose throughout: no dip towards the game's own");
    // (A stride cut short at its widest, a metre from foot to foot to make up within a second: a little over.)
    check(m.seam <= own.own * 1.1f, "over a seam nothing moves faster than the clip's own fastest, or hardly");
    check(m.seamJerk <= own.ownJerk * 1.1f, "nor starts or stops more sharply than it does in the clip");

    // The same by the pack's own "Loop": today's loop, which the player's leaves as it is, and jumps over that seam.
    auto repeating = pack;
    repeating.ending = Pack::Ending::loop;
    repeating.tidy();
    stage::setLooping(false);
    const auto todays = play(repeating, home, bodies, lap * 5.5);
    const auto t = measure(todays, .4);
    tell("one clip, the pack's own loop with the player's off", t, own);
    check(t.seams >= 3 && t.seam > own.own * 3.f, "(which shows what these checks see: the pack's own loop does step there)");
    stage::setLooping(true);
    const auto both = measure(play(repeating, home, bodies, lap * 5.5), .4);
    check(both.seams >= 3 && both.seam <= own.own * 1.1f, "a pack that loops by itself goes over its seam as smoothly with the player's Loop on");

    // Another mod's scene ends as it always has, whatever the player chose for their own.
    const auto theirs = play(pack, home, bodies, lap * 3., false);
    check(theirs.finished && theirs.undone == 1, "a pack another mod plays ends at its end, and what it changed is put back");
    stage::setLooping(false);
    const auto asMade = play(pack, home, bodies, lap * 3., false), asMadeToo = play(pack, home, bodies, lap * 3., true);
    check(asMade.finished && same(theirs, asMade) && same(asMade, asMadeToo), "with Loop off a pack plays to its end, frame for frame and bit for bit the same");

    // Two clips, the second a metre and a half on, turned and raised: over the seam the walker comes back, all of a piece.
    auto moving = pack;
    moving.clips.push_back(clip);
    moving.clips[1].start = clip.length;
    moving.clips[1].x = 1.2f;
    moving.clips[1].z = -.9f;
    moving.clips[1].yaw = 100.f;
    moving.clips[1].lift = .2f;
    moving.tidy();
    stage::setLooping(true);
    const auto back = play(moving, home, bodies, moving.duration() * 4.4);
    float leap = 0.f;
    int seams = 0;
    for (std::size_t i = 30; i < back.frames.size(); ++i) {
        seams += back.frames[i].seam;
        if (back.frames[i].time < clip.length)  // (the pack's own way from the first clip to the second is its own)
            for (std::size_t j = 0; j < back.frames[i].joints[0].size(); ++j)
                leap = (std::max)(leap, length(back.frames[i].joints[0][j] - back.frames[i - 1].joints[0][j]));
    }
    std::printf("  brought back a metre and a half and turned 100 degrees over the seam: %.1f mm in a frame at the most\n", leap * 1000.f);
    check(seams >= 3 && leap < own.own * 2.2f, "a pack that ends elsewhere than it starts comes back over the seam without a leap");
    stage::setLooping(false);

    // Switched on in the middle of a scene, and off again: the scene ends at its next end.
    stage::setLooping(false);
    const auto switched = play(pack, home, bodies, lap * 6., true, false, [&](double t) { stage::setLooping(t > lap * .5 && t < lap * 2.5); });
    const auto s = measure(switched, .4);
    check(switched.finished && s.seams == 2 && s.seam <= own.own * 1.1f, "switched on mid-scene it goes round, and off again it ends at the end of that round");
    stage::setLooping(false);
}

// Two stages of their own clips, the first going round until Next, and a last one that plays once.
void stages() {
    auto pack = named("staged", {{"Walker"}});
    const auto file = readMotion(home / L"motions" / L"walk.motion");
    if (!file) return;
    const float length = file->duration();
    auto one = whole("walk.motion", 0, length * .6f), two = one, three = one;
    one.inPlace = two.inPlace = three.inPlace = true;
    two.start = one.length;
    two.in = length * .3f;
    two.length = length * .5f;
    three.start = two.start + two.length;
    three.length = length * .7f;
    pack.clips = {one, two, three};
    pack.sections = {{"One", 0.f, two.start, Section::Mode::loop, "", true}, {"Two", two.start, three.start, Section::Mode::loop, "", true},
                     {"Three", three.start, three.start + three.length, Section::Mode::once, "", true}};
    // An outfit action as the first stage begins, and one in the last.
    pack.events.push_back({0, .1f, -1, "outfit.hide", "1", "", "", true});
    pack.events.push_back({0, three.start + .1f, -1, "part.hide", "Cloak", "", "", true});
    pack.tidy();
    check(pack.sections.size() == 3, "(the staged pack keeps its stages)");
    const std::vector<Body> bodies{{woman, {-2, 0, 7}, -1.2f}};
    std::set<int> seen;
    int fromTheTop = 0, before = -1;
    double nextAt = 2.6 * one.length;
    const auto press = [&](double t) {
        const int now = stage::status().section;
        seen.insert(now);
        fromTheTop += before == 2 && now == 0;
        before = now;
        if (t >= nextAt) {
            stage::trigger();
            nextAt = t + 2.6 * one.length;
        }
    };
    // What the stages' clips do by themselves: each played through on its own.
    Moved own;
    for (const auto& clip : pack.clips) {
        auto alone = named("alone", {{"Walker"}});
        alone.clips = {clip};
        alone.clips[0].start = 0.f;
        alone.tidy();
        const auto its = ownOf(alone, home, bodies, .4);
        own.own = (std::max)(own.own, its.own);
        own.ownJerk = (std::max)(own.ownJerk, its.ownJerk);
    }
    const auto looped = play(pack, home, bodies, 30. * length, true, false, press);
    const auto m = measure(looped, .4);
    tell("stages, looping", m, own);
    check(seen.count(0) && seen.count(1) && seen.count(2) && fromTheTop >= 3 && !looped.finished, "a staged pack goes from its last stage to its first, three times and more");
    check(m.seams >= 6 && wholeThroughout(looped, .4), "with nobody given back to the game at a stage's seam or the pack's");
    // (Stages cut from a walk in mid-stride, a second long: a foot has up to a metre to make up in each on top of its own
    // step, and there is no more time for it. Without the player's Loop it is made up in one frame.)
    check(m.seam <= own.own * 2.f && m.seamJerk <= own.own, "with no leap there");
    int hides = 0, parts = 0;
    for (const auto& f : looped.frames)
        for (const auto& what : f.ran) {
            hides += what == "outfit.hide=1";
            parts += what == "part.hide=Cloak";
        }
    check(hides >= 3 && parts >= 3 && looped.undone == 0, "its outfit actions are given again each round, with nothing put back between");
    stage::setLooping(false);
    before = -1;
    nextAt = 2.6 * one.length;
    const auto once = play(pack, home, bodies, 30. * length, true, false, press);
    check(once.finished && once.undone == 1, "with Loop off the same pack ends after its last stage");
}

// Actions in the last moment of a scene that comes to its own end.
void theLastMoment(const std::filesystem::path& home) {
    auto pack = named("last", {{"Walker"}});
    pack.clips = {whole("walk.motion", 0, .5f)};
    pack.events.push_back({0, .5f, -1, "outfit.hide", "1", "", "", true});
    pack.events.push_back({0, .5f, -1, "part.hide", "Cloak", "", "", false});
    pack.tidy();
    const auto first = undoneAfter.size();
    const auto played = play(pack, home, {{woman, {-2, 0, 7}, -1.2f}}, 2.);
    const auto has = [](const std::vector<std::string>& all, const char* one) { return std::count(all.begin(), all.end(), one); };
    check(played.finished && undoneAfter.size() > first, "a scene with actions in its last moment ends");
    if (undoneAfter.size() <= first) return;
    check(has(undoneAfter[first], "outfit.hide=1") == 1 && has(ran, "outfit.hide=1") == 1, "what it hides there is done before all of it is put back, and only once: nobody stays undressed");
    check(!has(undoneAfter[first], "part.hide=Cloak") && has(ran, "part.hide=Cloak") == 1, "what it is to leave that way comes after, and stays");
}

// A held ankle, held from the first moment of the pack to its last.
void heldOverTheSeam(const std::filesystem::path& folder) {
    std::ifstream in(folder / L"pack.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Pack pack;
    std::string error;
    check(readPackText(text, pack, error) && pack.locks.size() == 1, "the pack with a hold reads");
    if (pack.locks.size() != 1) return;
    // Cut off in the middle of the lift: at the end of a round the held body hangs by its ankle, and at its start lies
    // on the ground.
    constexpr float length = 5.2f;
    for (auto& clip : pack.clips) clip.length = length;
    pack.locks[0].start = 0.f;
    pack.locks[0].length = length;
    pack.tidy();
    const std::vector<Body> bodies{{man, {0, 0, 0}, 0.f}, {woman, {-.9f, 0, -.5f}, 0.f}};

    // How far below whole the hold and the simulated body get, from two seconds in to the last whole round's end.
    const auto kept = [&](const Playing& so) {
        float least = 1.f;
        int loose = 0;
        for (std::size_t i = static_cast<std::size_t>(2. / frame); i < so.frames.size(); ++i) {
            least = (std::min)(least, so.frames[i].hold);
            loose += !so.frames[i].simulated;
        }
        return std::pair{least, loose};
    };
    const auto count = [](const Playing& so, std::uint32_t what) {
        int n = 0;
        for (const auto& [event, detail] : so.events) n += event == what;
        return n;
    };
    const auto own = ownOf(pack, folder, bodies, 2.);
    const int stuckBefore = stuckRestarts;
    const auto looped = play(pack, folder, bodies, length * 4.3);
    const auto m = measure(looped, 2.);
    tell("a hold over the seam, looping", m, own);
    const auto [least, loose] = kept(looped);
    std::printf("  the hold is never below %.3f; the held body is out of the simulation in %d frames; %d began, %d ended\n", least, loose,
                count(looped, FAPS_EVENT_HOLD_BEGAN), count(looped, FAPS_EVENT_HOLD_ENDED));
    check(m.seams >= 3 && wholeThroughout(looped, 2.), "a duet with a hold goes round");
    check(least > .999f && loose == 0 && stuckRestarts == stuckBefore, "the hold keeps its whole share over every seam, and the held body is not started again");
    check(count(looped, FAPS_EVENT_HOLD_BEGAN) == 1 && count(looped, FAPS_EVENT_HOLD_ENDED) == 0, "it began once and never ended");
    // The lifter has the whole lift to undo - what took three seconds, in one - and the held body swings from their hand.
    // As she comes down her head and hands meet the ground, which is as sharp as it gets.
    check(m.seam <= own.own * 1.7f && m.seamJerk <= own.own, "and over the seam she is let down at a pace not much above the lift's own");

    // The same hold in two blocks, one to the end and one from the start: one grip that carries on. (Where the two lie
    // over each other inside the pack the second takes hold afresh, as it always has: not looked at here.)
    auto split = pack;
    split.locks.push_back(split.locks[0]);
    split.locks[0].length = length * .6f;
    split.locks[1].start = length * .4f;
    split.locks[1].length = length * .6f;
    const auto halves = play(split, folder, bodies, length * 4.3);
    const auto h = measure(halves, 2.);
    tell("the hold in two blocks, looping", h, own);
    int looseHalves = 0;
    for (std::size_t i = static_cast<std::size_t>(2. / frame); i < halves.frames.size(); ++i) looseHalves += !halves.frames[i].simulated;
    check(h.seams >= 3 && looseHalves == 0 && h.seam <= m.seam * 1.1f + .001f, "a hold in two blocks that meet over the seam carries on over it");

    // One well inside the pack still comes and goes each round.
    auto inside = pack;
    inside.locks[0].start = 1.f;
    inside.locks[0].length = length - 2.f;
    const auto comesAndGoes = play(inside, folder, bodies, length * 3.3);
    check(kept(comesAndGoes).first < .001f && count(comesAndGoes, FAPS_EVENT_HOLD_BEGAN) >= 3, "a hold that ends well before the seam still lets go, each round");
    // Off: it lets go at the end by its own blend, as it always has.
    stage::setLooping(false);
    auto repeating = pack;
    repeating.ending = Pack::Ending::loop;
    repeating.tidy();
    const auto todays = play(repeating, folder, bodies, length * 2.3);
    check(kept(todays).first < .1f, "(with the player's Loop off a pack that loops by itself lets go at its seam)");
}

// A face held from end to end.
void faceOverTheSeam() {
    const auto file = readMotion(home / L"motions" / L"walk.motion");
    if (!file) return;
    auto pack = named("face", {{"Smiling"}});
    auto clip = whole("walk.motion", 0, 0.f);
    clip.inPlace = clip.loop = true;
    clip.length = 2.5f;
    pack.clips = {clip};
    Expression smile;
    smile.length = clip.length;
    pack.expressions = {smile};
    pack.tidy();
    const std::vector<Body> bodies{{woman, {0, 0, 0}, 0.f}};
    const auto least = [](const Playing& so) {
        float low = 1.f, high = 0.f;
        for (std::size_t i = static_cast<std::size_t>(1. / frame); i < so.frames.size(); ++i) {
            low = (std::min)(low, so.frames[i].face);
            high = (std::max)(high, so.frames[i].face);
        }
        return std::pair{low, high};
    };
    stage::setLooping(true);
    const auto [low, high] = least(play(pack, home, bodies, 2.5 * 4.4));
    std::printf("a face over the seam: between %.3f and %.3f of the way, looping\n", low, high);
    check(high > .5f && low > high * .999f, "a face that spans the seam stays on over it");
    stage::setLooping(false);
    pack.ending = Pack::Ending::loop;
    pack.tidy();
    const auto [lowToday, highToday] = least(play(pack, home, bodies, 2.5 * 4.4));
    std::printf("  between %.3f and %.3f with the pack's own loop\n", lowToday, highToday);
    check(lowToday < highToday * .2f, "(which fades out and in there with the player's Loop off)");
}

// An MMD dance with its camera, its end nothing like its start, and the song running on two seconds after it.
void dance() {
    using namespace vmdtest;
    const V3 zero{};
    const std::array<float, 4> identity{0, 0, 0, 1};
    Vmd steps;
    for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
        steps.bones.push_back({bone, 0, zero, identity});
        steps.bones.push_back({bone, 60, {3, 0, 0}, identity});
        steps.bones.push_back({bone, 120, {5, 0, 1}, identity});
    }
    for (const auto& [at, degrees] : {std::pair{0u, 0.f}, {40u, -25.f}, {80u, 20.f}, {120u, -30.f}})
        steps.bones.push_back({L"上半身", at, zero, axisTurn(1, 0, 0, degrees)});
    for (const auto& [at, degrees] : {std::pair{0u, 0.f}, {30u, 70.f}, {60u, -10.f}, {90u, 60.f}, {120u, 40.f}})
        steps.bones.push_back({L"右腕", at, zero, axisTurn(0, 0, 1, degrees)});
    Vmd camera;
    camera.shots = {{0, -45, {0, 10, 0}, zero, 30}, {60, -40, {3, 10, 0}, zero, 30}, {61, -20, {3, 15, 0}, zero, 30}, {120, -20, {5, 15, 1}, zero, 30}};
    write(home / L"dance.vmd", steps.bytes());
    std::filesystem::create_directories(home / L"cameras");
    write(home / L"cameras" / L"cam.vmd", camera.bytes());
    const auto file = importMotion(home / L"dance.vmd");
    check(file.motions.size() == 1, "the dance imports");
    if (file.motions.empty()) return;
    writeMotion(home / L"motions" / L"dance.motion", *file.motions[0]);
    auto pack = named("dance", {{"Dancer"}});
    pack.clips = {whole("dance.motion", 0, 4.f)};
    pack.cameras.push_back({"cam.vmd", "Camera", 0, 0.f, 4.f, 0.f, 1.f});
    pack.sounds.push_back({"song.wav", "Song", 0.f, 6.f, 0.f, 1.f, false, false, false});
    pack.tidy();
    const double lap = pack.duration();
    check(lap > 5.9, "(the song outlasts the dance)");
    const std::vector<Body> bodies{{woman, {10, 2, 5}, 2.f, 1.1f, .95f, 1.05f}};
    const auto own = ownOf(pack, home, bodies, .5);
    const auto looped = play(pack, home, bodies, lap * 4.3, true, true);
    const auto m = measure(looped, .5);
    tell("a dance with a camera, looping", m, own);
    check(m.seams >= 3 && wholeThroughout(looped, .5), "a dance goes round, and holds its last pose while its song runs on");
    check(m.seam <= own.own && m.seamJerk <= own.ownJerk, "over its seam the dancer moves no faster than in the dance, and no more sharply");
    // The camera films each round as it films the first.
    int filmed = 0;
    for (const auto& f : looped.frames) filmed += f.time < 4.;
    std::printf("  filmed in %zu frames of %d with a camera\n", looped.views.size(), filmed);
    check(static_cast<int>(looped.views.size()) >= filmed - 8, "and its camera films every round");
    // A pause of more than three seconds is the pack's own: the dancer is given back meanwhile, by the clip's own blends.
    pack.sounds[0].length = 9.f;
    pack.tidy();
    const auto longPause = play(pack, home, bodies, pack.duration() * 2.2);
    check(!wholeThroughout(longPause, .5), "after a longer pause than three seconds the dancer is the game's meanwhile, as the pack has it");
    stage::setLooping(false);
}

// The furthest a joint goes in one frame, over the frames from `from` seconds in to `to`.
float fastestOf(const Playing& so, double from, double to = 1e9) {
    float most = 0.f;
    for (std::size_t i = (std::max)(static_cast<std::size_t>(from / frame), std::size_t{1}); i < so.frames.size() && static_cast<double>(i) * frame < to; ++i)
        for (std::size_t p = 0; p < so.frames[i].joints.size() && p < so.frames[i - 1].joints.size(); ++p)
            for (std::size_t j = 0; j < so.frames[i].joints[p].size(); ++j)
                most = (std::max)(most, length(so.frames[i].joints[p][j] - so.frames[i - 1].joints[p][j]));
    return most;
}

// Two poses nothing like each other, half a minute of each: arms out in front, and hanging down.
bool twoPoses() {
    using namespace vmdtest;
    const V3 zero{};
    for (const auto& [name, x, y, z] : {std::tuple{L"out", 0.f, 1.f, 0.f}, {L"down", 0.f, 0.f, 1.f}}) {
        Vmd pose;
        for (const unsigned at : {0u, 900u}) {
            pose.bones.push_back({L"センター", at, zero, {0, 0, 0, 1}});
            pose.bones.push_back({L"左腕", at, zero, y != 0.f ? axisTurn(x, y, z, 80.f) : axisTurn(x, y, z, -40.f)});
            pose.bones.push_back({L"右腕", at, zero, y != 0.f ? axisTurn(x, y, z, -80.f) : axisTurn(x, y, z, 40.f)});
        }
        write(home / (std::wstring(name) + L".vmd"), pose.bytes());
        const auto file = importMotion(home / (std::wstring(name) + L".vmd"));
        if (file.motions.size() != 1) return false;
        writeMotion(home / L"motions" / (std::wstring(name) + L".motion"), *file.motions[0]);
    }
    return true;
}

// Loop turned on or off at any moment of a round's last quarter second or its first: nobody drops out of the scene's
// pose in one frame, or is back in it. Turned off as a round's last blend has been left out, one more round is played.
void switchedNearTheSeam() {
    auto pack = named("switched", {{"Walker"}});
    auto clip = whole("walk.motion", 0, 1.5f);
    clip.inPlace = clip.loop = true;
    pack.clips = {clip};
    Expression smile;
    smile.length = clip.length;
    pack.expressions = {smile};
    pack.tidy();
    const double lap = pack.duration();
    const std::vector<Body> bodies{{woman, {0, 0, 0}, 0.f}};
    // A pack's own blends take an eighth of a second and more: a tenth of the way in a frame is already quick.
    const auto dropOf = [](const Playing& so) {
        float most = 0.f;
        for (std::size_t i = 1; i < so.frames.size(); ++i) most = (std::max)(most, std::abs(so.frames[i].weight - so.frames[i - 1].weight));
        return most;
    };
    stage::setLooping(false);
    const float own = dropOf(play(pack, home, bodies, lap * 1.5));
    const auto last = [&](const Playing& so) { return so.frames.empty() ? 0. : static_cast<double>(so.frames.size()) * frame; };
    float on = 0.f, off = 0.f;
    bool ends = true, goesOn = true;
    for (int k = -15; k <= 15; ++k) {
        // On, a frame at a time over the end of the first round (after which there is nothing to turn on) and the start.
        const double near1 = k < 0 ? lap + k * frame : k * frame;
        const auto turnedOn = play(pack, home, bodies, lap * 2.5, true, false, [&](double t) { stage::setLooping(t >= near1); });
        on = (std::max)(on, dropOf(turnedOn));
        // Too late to leave out the last blend the round just ends, as it would have; otherwise it goes round.
        goesOn = goesOn && (k < 0 ? turnedOn.finished == (last(turnedOn) < lap * 1.5) : !turnedOn.finished);
        // Off, over the seam between the first round and the second.
        stage::setLooping(true);
        const auto turnedOff = play(pack, home, bodies, lap * 5., true, false, [&](double t) { stage::setLooping(t < lap + k * frame); });
        off = (std::max)(off, dropOf(turnedOff));
        ends = ends && turnedOff.finished && last(turnedOff) < lap * 2.3;
    }
    stage::setLooping(false);
    std::printf("Loop turned on or off near a seam: the pose's weight goes %.3f in a frame at the most turning it on, %.3f off, %.3f in the pack's own blends\n", on, off, own);
    check(on <= own * 1.05f + .001f && off <= own * 1.05f + .001f, "Loop turned on or off at any moment near a seam, nobody drops out of the pose or back into it");
    check(ends && goesOn, "and turned off there the pack ends at the end of that round, or of the next");
}

// What Loop carries over a seam besides: a stage's edge that lies a hair off its clip's, somebody who comes into the
// pack late, what lies a little way over the edge of a stage that goes round, and what is carried in a hand.
void seamsBeside() {
    check(twoPoses(), "(the two poses import)");
    stage::setLooping(true);
    const std::vector<Body> one{{man, {0, 0, 0}, 0.f}}, two{{man, {0, 0, 0}, 0.f}, {woman, {2, 0, 0}, 0.f}};
    // Two stages, the edge between them four thousandths of a second before the second one's clip begins, and after.
    for (const float hair : {-.004f, .004f}) {
        auto pack = named("a hair", {{"One"}});
        pack.clips = {whole("out.motion", 0, 1.f), whole("down.motion", 0, 1.5f)};
        pack.clips[1].start = 1.f;
        for (auto& clip : pack.clips) clip.blendIn = clip.blendOut = 0.f;
        pack.sections = {{"One", 0.f, 1.f + hair, Section::Mode::loop, "", false}, {"Two", 1.f + hair, 2.5f, Section::Mode::loop, "", false}};
        pack.tidy();
        float worst = 0.f;
        for (const int first : {1, 0})
            for (int o = 0; o < 6; ++o) {
                const auto so = play(pack, home, one, 5., true, false, [&, at = false](double t) mutable {
                    if (!at && t > .1) stage::seek((first ? 1.2 : .2) + o * .003), at = true;
                });
                worst = (std::max)(worst, fastestOf(so, 1.));
            }
        std::printf("a stage's edge %.0f ms off its clip's: %.1f mm in a frame at the most\n", hair * 1000.f, worst * 1000.f);
        check(worst < .01f, hair < 0.f ? "a stage that starts a hair before its clip goes round without a leap" : "and so does one that ends a hair after its clip");
    }
    // Someone whose part starts nearly half a second into the pack, and another's that ends as long before its end.
    {
        auto pack = named("late", {{"One"}, {"Late"}});
        auto clip = whole("walk.motion", 0, 2.f);
        clip.inPlace = clip.loop = true;
        pack.clips = {clip, clip};
        pack.clips[0].length = 1.6f;
        pack.clips[1].role = 1;
        pack.clips[1].start = .4f;
        pack.clips[1].length = 1.6f;
        pack.tidy();
        const auto so = play(pack, home, two, 7.);
        check(wholeThroughout(so, 1.) && measure(so, 1.).seams >= 2, "someone who comes in late, or is done early, keeps their pose over the pack's seam");
    }
    // A hold, a face and a sword in the hand from a stage once through, that end a tenth of a second into one that goes
    // round; and the same from the other side, beginning a tenth of a second before the end of it.
    for (const bool after : {false, true}) {
        auto pack = named("over the edge", {{"One"}, {"Two", 0.f, -.7f, 180.f}});
        pack.clips = {whole("out.motion", 0, 5.f), whole("out.motion", 1, 5.f)};
        pack.sections = after ? std::vector<Section>{{"Round", 0.f, 2.f, Section::Mode::loop, "", false}, {"Once", 2.f, 5.f, Section::Mode::once, "", false}}
                              : std::vector<Section>{{"Once", 0.f, 2.f, Section::Mode::once, "", false}, {"Round", 2.f, 5.f, Section::Mode::loop, "", false}};
        const float start = after ? 1.9f : .5f, lasts = after ? 2.f : 1.6f;
        Lock hold;
        hold.role = 1;
        hold.part = "r_hand";
        hold.other = 0;
        hold.otherPart = "belly";
        hold.mover = Lock::Mover::first;
        hold.start = start;
        hold.length = lasts;
        hold.blendIn = hold.blendOut = .2f;
        pack.locks = {hold};
        Expression smile;
        smile.start = start;
        smile.length = lasts;
        smile.fadeIn = smile.fadeOut = .2f;
        pack.expressions = {smile};
        Attachment sword;
        sword.object = "back_r";
        sword.to = "r_grip";
        sword.start = start;
        sword.length = lasts;
        sword.blendIn = sword.blendOut = .2f;
        pack.attachments = {sword};
        pack.tidy();
        const int socket = man->rig->find("Bip_Weapon_R_Attach_In");
        float swordStep = 0.f, faceStep = 0.f, holdStep = 0.f, face = 0.f, held = 0.f;
        bool any = false;
        XMVECTOR was{};
        const auto so = play(pack, home, two, 11., true, false, [&](double t) {
            if (t < 1. || !people[1].pose || socket < 0) return;
            const auto now = drawn(people[1])[static_cast<std::size_t>(socket)];
            if (any) swordStep = (std::max)(swordStep, length(now - was));
            was = now;
            any = true;
        });
        int seams = 0;
        for (std::size_t i = static_cast<std::size_t>(1. / frame); i < so.frames.size(); ++i) {
            seams += so.frames[i].seam;
            faceStep = (std::max)(faceStep, std::abs(so.frames[i].face - so.frames[i - 1].face));
            holdStep = (std::max)(holdStep, std::abs(so.frames[i].hold - so.frames[i - 1].hold));
            face = (std::max)(face, so.frames[i].face);
            held = (std::max)(held, so.frames[i].hold);
        }
        std::printf("what lies over the edge of a stage that goes round, %s: a joint %.1f mm in a frame at the most, the sword %.1f mm, the face %.3f, the hold %.3f, over %d seams\n",
                    after ? "at its end" : "at its start", fastestOf(so, 1.) * 1000.f, swordStep * 1000.f, faceStep, holdStep, seams);
        check(seams >= 2 && socket >= 0 && (after || (face > .3f && held > .9f)), "(a stage goes round with something over its edge)");
        // By their own blends: a fifth of a second, a twelfth of the way in a frame and half as much again at its fastest.
        check(holdStep < .14f && faceStep < .14f && fastestOf(so, 1.) < .09f && swordStep < .15f,
              after ? "a hold, a face and a sword that begin just before the end of a stage wait for its last round" : "a hold, a face and a sword that end just after a stage begins do not come back at once every round");
    }
    // A sword in the hand from the pack's first moment to its last.
    {
        auto pack = named("in hand", {{"One"}});
        auto clip = whole("walk.motion", 0, 2.f);
        clip.inPlace = clip.loop = true;
        pack.clips = {clip};
        Attachment sword;
        sword.object = "back_r";
        sword.to = "r_grip";
        sword.length = 2.f;
        pack.attachments = {sword};
        pack.tidy();
        const int socket = man->rig->find("Bip_Weapon_R_Attach_In");
        const auto apart = [&](bool loop) {
            stage::setLooping(loop);
            auto its = pack;
            if (!loop) its.ending = Pack::Ending::loop;
            its.tidy();
            float most = 0.f;
            play(its, home, one, 7., true, false, [&](double t) {
                if (t < 1. || !people[1].pose || socket < 0) return;
                const auto bones = drawn(people[1]);
                most = (std::max)(most, length(bones[static_cast<std::size_t>(socket)] - bones[static_cast<std::size_t>(man->bone[sRHand])]));
            });
            return most;
        };
        const float kept = apart(true), todays = apart(false);
        std::printf("a sword in the hand over the seam: never more than %.0f mm from the wrist, looping; %.0f mm with the pack's own loop\n", kept * 1000.f, todays * 1000.f);
        check(kept < .2f, "a sword held from end to end stays in the hand over the seam");
        check(todays > .25f, "(which goes to the back and returns there with the player's Loop off)");
    }
    stage::setLooping(false);
}

// A view through someone's eyes, over a seam; and where a jump on the clock leaves nothing of a seam behind.
void afterTheSeam() {
    auto pack = named("eyes", {{"Walker"}});
    auto clip = whole("walk.motion", 0, 0.f);
    const auto file = readMotion(home / L"motions" / L"walk.motion");
    if (!file) return;
    clip.length = file->duration() * .75f;
    clip.inPlace = true;
    pack.clips = {clip};
    pack.ending = Pack::Ending::loop;
    pack.tidy();
    const double lap = pack.duration();
    const std::vector<Body> bodies{{man, {4, 1, -3}, .6f}};
    // How often the view was told of a cut, and by how many times the pack had gone round.
    const auto cuts = [&](const Pack& which, bool loop, double seconds) {
        stage::setLooping(loop);
        stand(bodies);
        startScene(which, home, true);
        stage::PovHead head;
        unsigned first = 0, last = 0;
        int seams = 0;
        bool any = false;
        double before = 0.;
        run(seconds, [&] {
            const double now = stage::status().time;
            seams += now < before - 1e-6;
            before = now;
            if (!stage::povHead(0, head)) return;
            if (!any) first = head.cuts;
            any = true;
            last = head.cuts;
        });
        shut();
        stage::setLooping(false);
        return std::pair{any ? static_cast<int>(last - first) : -1, seams};
    };
    const auto carried = cuts(pack, true, lap * 3.5), todays = cuts(pack, false, lap * 3.5);
    check(carried.second == 3 && carried.first == 0, "over a seam Loop carries someone over, a view through their eyes is told of no cut");
    check(todays.second == 3 && todays.first == 3, "over one of the pack's own it is, as always");

    // Someone who walks well away from where they began.
    {
        auto walks = *file;
        for (std::size_t i = 0; i < walks.places.size(); ++i) walks.places[i][2] += 3.f * static_cast<float>(i / sFingers) / walks.fps;
        writeMotion(home / L"motions" / L"away.motion", walks);
        auto away = pack;
        away.clips = {whole("away.motion", 0, walks.duration() * .9f)};
        away.ending = Pack::Ending::start;
        away.tidy();
        const double round = away.duration();
        const auto put = cuts(away, true, round * 2.5);
        check(put.second == 2 && put.first == 2, "and is told of one where someone who had walked away is put back to where they began");
        const auto own = ownOf(away, home, bodies, .4);
        const auto so = play(away, home, bodies, round * 2.6);
        // The pose they were put back in is the one they walked in, all of a piece: every joint goes the same way back.
        float torn = 0.f, back = 0.f, after = 0.f;
        for (std::size_t i = 2; i < so.frames.size(); ++i) {
            const auto &f = so.frames[i], &g = so.frames[i - 1];
            if (f.joints.empty() || g.joints.empty()) continue;
            const auto way = f.joints[0][sPelvis] - g.joints[0][sPelvis];
            if (f.seam) {
                back = (std::max)(back, length(way));
                for (std::size_t j = 0; j < f.joints[0].size(); ++j) torn = (std::max)(torn, length(f.joints[0][j] - g.joints[0][j] - way));
            } else if (static_cast<double>(i) * frame > .4) {
                for (std::size_t j = 0; j < f.joints[0].size(); ++j) after = (std::max)(after, length(f.joints[0][j] - g.joints[0][j]));
            }
        }
        std::printf("someone who walks off: put back %.1f m over the seam, their pose changing by %.1f mm in it; then %.1f mm in a frame at the most, %.1f mm in the animation\n", back, torn * 1000.f,
                    after * 1000.f, own.own * 1000.f);
        check(back > 2.f && torn < own.own * 1.2f, "they are put back there at once, in the pose they walked in");
        check(after <= own.own * 1.4f, "and walk on from there at their own pace, not dragged across the floor");
    }

    // Put elsewhere on the clock a moment after a seam: exactly as if there had been none.
    stage::setLooping(true);
    pack.ending = Pack::Ending::start;
    pack.tidy();
    // Everything shown from the second frame after it on.
    const auto soughtAt = [&](double when) {
        std::size_t at = 0, count = 0;
        const auto so = play(pack, home, bodies, when + 1., true, false, [&](double t) {
            if (!at && t >= when) stage::seek(lap * .3), at = count;
            ++count;
        });
        return std::vector<Shown>(so.frames.begin() + static_cast<std::ptrdiff_t>((std::min)(at + 2, so.frames.size())), so.frames.end());
    };
    const auto fresh = soughtAt(lap * .8), over = soughtAt(lap + .1);
    float off = 0.f;
    int compared = 0;
    for (std::size_t i = 0; i < fresh.size() && i < over.size(); ++i) {
        if (fresh[i].joints.empty() || over[i].joints.empty() || std::abs(fresh[i].time - over[i].time) > 1e-6) continue;
        ++compared;
        for (std::size_t j = 0; j < fresh[i].joints[0].size(); ++j) off = (std::max)(off, length(fresh[i].joints[0][j] - over[i].joints[0][j]));
    }
    std::printf("put elsewhere on the clock a tenth of a second after a seam: %.4f mm from where it is without one, in %d frames\n", off * 1000.f, compared);
    check(compared > 20 && off < 1e-4f, "a jump on the clock leaves nothing of a seam just gone over behind");
    stage::setLooping(false);
}

// ---- Exact alignment ------------------------------------------------------------------------------------------------

void exactly(const std::filesystem::path& folder) {
    std::ifstream in(folder / L"pack.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Pack pack;
    std::string error;
    if (!readPackText(text, pack, error) || pack.locks.empty()) return;
    const std::vector<Body> bodies{{man, {0, 0, 0}, 0.f, 1.05f, .95f, 1.f}, {woman, {-.9f, 0, -.5f}, 0.f}};
    auto bare = pack;
    bare.locks.clear();
    const auto furthest = [](const Playing& a, const Playing& b, double from, double to) {
        float most = 0.f;
        for (std::size_t i = static_cast<std::size_t>(from / frame); i < a.frames.size() && i < b.frames.size() && i < static_cast<std::size_t>(to / frame); ++i)
            for (std::size_t p = 0; p < a.frames[i].joints.size() && p < b.frames[i].joints.size(); ++p)
                for (std::size_t j = 0; j < a.frames[i].joints[p].size(); ++j) most = (std::max)(most, length(a.frames[i].joints[p][j] - b.frames[i].joints[p][j]));
        return most;
    };

    // What the bare animation of a pack is: every setting of touch off by hand, and no hold in the pack.
    const auto kept = stage::simulation();
    const auto bareOf = [&](const Pack& p, const std::filesystem::path& where, const std::vector<Body>& who, double seconds) {
        stage::setExactAlignment(false);
        auto off = kept;
        off.fitContacts = off.fitClearance = false;
        stage::setSimulation(off, false);
        stage::setPartnerContacts(false);
        const auto so = play(p, where, who, seconds);
        stage::setPartnerContacts(true);
        stage::setSimulation(kept, false);
        return so;
    };
    stage::setExactAlignment(false);
    const auto asMade = play(pack, folder, bodies, 8.);
    stage::setExactAlignment(true);
    const auto exact = play(pack, folder, bodies, 8.);
    const auto animation = bareOf(bare, folder, bodies, 8.);
    const float held = furthest(asMade, animation, 2., 8.), left = furthest(exact, animation, 0., 8.);
    std::printf("exact alignment: %.0f mm from the bare animation at the most with holds, %.3f mm with exact alignment\n", held * 1000.f, left * 1000.f);
    check(held > .05f, "(the hold does move them)");
    check(left < 1e-5f, "with exact alignment everyone is where the bare animation has them");
    bool letGo = true, simulated = false;
    for (const auto& f : exact.frames) {
        letGo = letGo && f.hold == 0.f;
        simulated = simulated || f.simulated;
    }
    check(letGo && !simulated && exact.events.empty(), "the pack's hold is off, nobody is simulated, and no hold is told of");
    const auto now = stage::simulation();
    check(now.fitContacts == kept.fitContacts && now.fitClearance == kept.fitClearance && now.on == kept.on && now.fitFloor == kept.fitFloor,
          "the player's own settings are as they were");
    const auto again = play(pack, folder, bodies, 8.);
    check(same(asMade, again), "and off again a pack plays as it did, bit for bit");

    // Partners who touch, hands on each other's chests: whatever their builds they are drawn near enough for it, and
    // their hands to it - and with exact alignment are not. And arms that lie in the body, which are kept out of it.
    {
        using namespace vmdtest;
        const V3 zero{};
        Vmd still;
        still.bones.push_back({L"センター", 0, zero, {0, 0, 0, 1}});
        still.bones.push_back({L"センター", 240, zero, {0, 0, 0, 1}});
        auto arms = still;
        // Out in front of them; and hanging straight down and in, through the hips.
        for (const auto& [arm, side] : {std::pair{L"左腕", 1.f}, {L"右腕", -1.f}}) {
            still.bones.push_back({arm, 0, zero, axisTurn(0, 1, 0, 80.f * side)});
            arms.bones.push_back({arm, 0, zero, axisTurn(0, 0, 1, -65.f * side)});
        }
        write(home / L"reach.vmd", still.bytes());
        write(home / L"hang.vmd", arms.bytes());
        const auto reaching = importMotion(home / L"reach.vmd"), hanging = importMotion(home / L"hang.vmd");
        check(reaching.motions.size() == 1 && hanging.motions.size() == 1, "(the two poses import)");
        if (reaching.motions.size() == 1 && hanging.motions.size() == 1) {
            writeMotion(home / L"motions" / L"reach.motion", *reaching.motions[0]);
            writeMotion(home / L"motions" / L"hang.motion", *hanging.motions[0]);
            auto duet = named("duet", {{"One"}, {"Two", 0.f, -.75f, 180.f}});
            duet.clips = {whole("reach.motion", 0, 6.f), whole("reach.motion", 1, 6.f)};
            duet.clips[0].shared = duet.clips[1].shared = true;
            duet.tidy();
            const std::vector<Body> two{{man, {0, 0, 0}, 0.f, 1.f, 1.1f, 1.f}, {woman, {0, 0, -1.f}, 3.1f, .95f, .85f, 1.f}};
            const auto drawnIn = play(duet, home, two, 3.);
            stage::setExactAlignment(true);
            const auto apart = play(duet, home, two, 3.);
            const auto plain = bareOf(duet, home, two, 3.);
            std::printf("  partners: %.0f mm from the bare animation with their hands reaching, %.3f mm with exact alignment\n",
                        furthest(drawnIn, plain, 1., 3.) * 1000.f, furthest(apart, plain, 0., 3.) * 1000.f);
            check(furthest(drawnIn, plain, 1., 3.) > .02f, "(partners who touch are drawn to each other)");
            check(furthest(apart, plain, 0., 3.) < 1e-5f, "with exact alignment nobody is");
            stage::setExactAlignment(false);
            auto alone = named("hanging", {{"One"}});
            alone.clips = {whole("hang.motion", 0, 6.f)};
            alone.tidy();
            const std::vector<Body> one{{woman, {0, 0, 0}, 0.f}};
            const auto keptOut = play(alone, home, one, 3.);
            stage::setExactAlignment(true);
            const auto through = play(alone, home, one, 3.);
            const auto bareArms = bareOf(alone, home, one, 3.);
            std::printf("  arms in the body: %.0f mm from the bare animation, %.3f mm with exact alignment\n", furthest(keptOut, bareArms, 1., 3.) * 1000.f,
                        furthest(through, bareArms, 0., 3.) * 1000.f);
            check(furthest(keptOut, bareArms, 1., 3.) > .005f, "(arms are kept out of the body)");
            check(furthest(through, bareArms, 0., 3.) < 1e-5f, "and with exact alignment they are not");
            stage::setExactAlignment(false);
            // Turned on where they had been drawn together: back to their places without a step.
            const auto parted = play(duet, home, two, 4., true, false, [&](double t) { stage::setExactAlignment(t > 2.); });
            float step = 0.f;
            for (std::size_t i = static_cast<std::size_t>(1.9 / frame); i < parted.frames.size(); ++i)
                for (std::size_t p = 0; p < parted.frames[i].joints.size(); ++p)
                    for (std::size_t j = 0; j < parted.frames[i].joints[p].size(); ++j) step = (std::max)(step, length(parted.frames[i].joints[p][j] - parted.frames[i - 1].joints[p][j]));
            check(step < furthest(drawnIn, plain, 1., 3.) * .12f + .001f && furthest(parted, plain, 3.4, 4.) < .001f, "turned on, they go back to their places smoothly");
            stage::setExactAlignment(false);
        }
    }

    // Someone a hold, or a partner they touch, has drawn aside, a tenth of a metre and more, is back where the animation
    // has them half a second or so after it is turned on - not a few seconds, as when a hold lets go of them.
    for (const int how : {0, 1, 2}) {
        // By a hold; by one with simulated holds off; by their own reach.
        const bool byHold = how < 2;
        auto settings = kept;
        settings.on = how != 1;
        stage::setSimulation(settings, false);
        auto aside = named("drawn aside", {{"One"}, {"Two", 0.f, byHold ? -1.7f : -.83f, 180.f}});
        aside.clips = {whole("out.motion", 0, 6.f), whole("out.motion", 1, 6.f)};
        aside.clips[0].shared = aside.clips[1].shared = true;
        if (byHold) {
            Lock hold;
            hold.role = 1;
            hold.part = "r_hand";
            hold.other = 0;
            hold.otherPart = "belly";
            hold.mover = how ? Lock::Mover::both : Lock::Mover::first;
            hold.length = 6.f;
            aside.locks = {hold};
        }
        aside.tidy();
        const std::vector<Body> two{{man, {0, 0, 0}, 0.f, 1.f, byHold ? 1.f : .85f, 1.f}, {woman, {0, 0, -1.f}, 3.1f, 1.f, byHold ? 1.f : .85f, 1.f}};
        const auto hips = [](const Playing& x, const Playing& y, double from, double to) {
            float most = 0.f;
            for (std::size_t i = static_cast<std::size_t>(from / frame); i < x.frames.size() && i < y.frames.size() && i < static_cast<std::size_t>(to / frame); ++i)
                for (std::size_t p = 0; p < x.frames[i].joints.size() && p < y.frames[i].joints.size(); ++p)
                    most = (std::max)(most, length(XMVectorSetY(x.frames[i].joints[p][sPelvis] - y.frames[i].joints[p][sPelvis], 0.f)));
            return most;
        };
        stage::setExactAlignment(false);
        const auto drawn = play(aside, home, two, 4.);
        const auto back = play(aside, home, two, 4., true, false, [&](double t) { stage::setExactAlignment(t >= 2.); });
        const auto meant = play(aside, home, two, 4.);
        stage::setExactAlignment(false);
        stage::setSimulation(kept, false);
        const float out = hips(drawn, meant, 1.8, 2.), left = hips(back, meant, 2.6, 4.), step = fastestOf(back, 1.8);
        std::printf("drawn aside by %s: %.0f mm; just over half a second after the switch %.1f mm of it, %.1f mm in a frame at the most\n", how == 0 ? "a hold" : how == 1 ? "a hold with simulated holds off" : "a partner's reach", out * 1000.f,
                    left * 1000.f, step * 1000.f);
        check(out > .1f, "(somebody is drawn aside)");
        check(left < out * .02f + .002f, byHold ? "whoever a hold drew aside is soon back where the animation has them" : "and so is whoever came nearer for a partner's reach");
    }

    // Turned on or off a moment before a stage changes to one of quite another pose, most of the way round for the arms:
    // nobody is thrown about for it.
    for (const auto& [name, x, z, degrees] : {std::tuple{L"round", 0.f, 1.f, -130.f}, {L"over", 1.f, 0.f, -170.f}}) {
        using namespace vmdtest;
        const V3 zero{};
        Vmd pose;
        for (const unsigned at : {0u, 60u}) {
            pose.bones.push_back({L"センター", at, zero, {0, 0, 0, 1}});
            for (const auto& [arm, side] : {std::pair{L"左腕", 1.f}, {L"右腕", -1.f}}) pose.bones.push_back({arm, at, zero, axisTurn(x, 0.f, z * side, degrees * side)});
        }
        write(home / (std::wstring(name) + L".vmd"), pose.bytes());
        const auto other = importMotion(home / (std::wstring(name) + L".vmd"));
        check(other.motions.size() == 1, "(the other pose imports)");
        if (other.motions.size() != 1) continue;
        const auto file = std::string(name[0] == L'r' ? "round" : "over") + ".motion";
        writeMotion(home / L"motions" / file, *other.motions[0]);
        auto both = named("both at once", {{"One"}, {"Two", 0.f, -.75f, 180.f}});
        both.clips = {whole("out.motion", 0, 2.f), whole("out.motion", 1, 2.f), whole(file, 0, 1.f), whole(file, 1, 1.f)};
        both.clips[2].start = both.clips[3].start = 2.f;
        for (auto& clip : both.clips) clip.shared = true;
        both.sections = {{"One", 0.f, 2.f, Section::Mode::once, "", true}, {"Two", 2.f, 3.f, Section::Mode::once, "", true}};
        Lock hold;
        hold.role = 1;
        hold.part = "r_hand";
        hold.other = 0;
        hold.otherPart = "r_shoulder";
        hold.mover = Lock::Mover::first;
        hold.length = 3.f;
        both.locks = {hold};
        both.tidy();
        check(both.locks.size() == 1, "(the pack with a hold over two stages keeps it)");
        const std::vector<Body> two{{man, {0, 0, 0}, 0.f, 1.f, 1.1f, 1.f}, {woman, {0, 0, -1.f}, 3.1f, .95f, .85f, 1.f}};
        // What the change of stage takes by itself, and the switch by itself well before it.
        stage::setExactAlignment(false);
        const float through = fastestOf(play(both, home, two, 2.8), 1.2);
        stage::setExactAlignment(true);
        const float bare = fastestOf(play(both, home, two, 2.8), 1.2);
        float on = 0.f, off = 0.f, alone = 0.f;
        for (int k = 0; k <= 30; k += 2)
            for (const bool to : {true, false}) {
                stage::setExactAlignment(!to);
                const double when = 2. - k * frame;
                const auto so = play(both, home, two, 2.8, true, false, [&](double t) { stage::setExactAlignment(t >= when ? to : !to); });
                (to ? on : off) = (std::max)(to ? on : off, fastestOf(so, 1.2));
            }
        for (const bool to : {true, false}) {
            stage::setExactAlignment(!to);
            alone = (std::max)(alone, fastestOf(play(both, home, two, 1.9, true, false, [&](double t) { stage::setExactAlignment(t >= 1.2 ? to : !to); }), 1.));
        }
        std::printf("switched just before a stage changes: %.1f mm in a frame at the most turning it on, %.1f mm off; the change itself %.1f and %.1f mm, the switch itself %.1f mm\n", on * 1000.f,
                    off * 1000.f, through * 1000.f, bare * 1000.f, alone * 1000.f);
        const float most = (std::max)(through, bare) + alone + .002f;
        check(on <= most && off <= most, "switched on or off just before a stage changes nobody is thrown about");
        stage::setExactAlignment(false);
    }

    // Turned on and off in the middle of the hold: over half a second each way, with no pop.
    stage::setExactAlignment(false);
    const auto switched = play(pack, folder, bodies, 8., true, false, [&](double t) { stage::setExactAlignment(t > 3. && t < 5.); });
    float fastest = 0.f, sharpest = 0.f;
    for (std::size_t i = static_cast<std::size_t>(2.5 / frame); i < switched.frames.size() && i < static_cast<std::size_t>(6.5 / frame); ++i)
        for (std::size_t p = 0; p < switched.frames[i].joints.size(); ++p)
            for (std::size_t j = 0; j < switched.frames[i].joints[p].size(); ++j) {
                const auto step = switched.frames[i].joints[p][j] - switched.frames[i - 1].joints[p][j];
                fastest = (std::max)(fastest, length(step));
                sharpest = (std::max)(sharpest, length(step - (switched.frames[i - 1].joints[p][j] - switched.frames[i - 2].joints[p][j])));
            }
    // An eased way over half a second is at its fastest twice as fast as even: 1.5 to 2 of a thirtieth of the way.
    std::printf("switched mid-hold: %.1f mm a frame at the most, changing by %.1f mm; the way is %.0f mm\n", fastest * 1000.f, sharpest * 1000.f, held * 1000.f);
    check(fastest < held * 2.2f / 30.f + .004f && sharpest < held * .02f + .004f, "switched on and off mid-hold nobody jumps");
    check(furthest(switched, animation, 3.6, 5.) < .002f, "just over half a second after it was turned on they are where the animation has them");
    bool stillHeld = false;
    for (std::size_t i = static_cast<std::size_t>(3.05 / frame); i < static_cast<std::size_t>(4.9 / frame); ++i) stillHeld = stillHeld || switched.frames[i].simulated;
    check(!stillHeld, "from the frame it is turned on nobody is a simulated body any more");
    bool back = false;
    for (std::size_t i = static_cast<std::size_t>(6.5 / frame); i < static_cast<std::size_t>(7.5 / frame) && i < switched.frames.size(); ++i) back = switched.frames[i].hold > .99f && switched.frames[i].simulated;
    check(back, "and turned off, the hold has them again");
    stage::setExactAlignment(false);

    // A hold another mod adds while the scene plays is not the pack's, and stays.
    std::uint32_t added = 0;
    float share = 0.f;
    stage::setExactAlignment(true);
    play(pack, folder, bodies, 5., true, false, [&](double t) {
        if (t > 2. && !added) added = stage::addHold(0, "r_hand", 1, "l_ankle", .3f, 0.f);
        for (const auto& hold : stage::holds())
            if (hold.live) share = hold.share;
    });
    check(added && share > .99f, "a hold added while the scene plays holds on, exact alignment or not");
    stage::setExactAlignment(false);

    // The feet go on meeting the floor by the player's own setting, not by this one.
    stage::setExactAlignment(true);
    auto noFloor = kept;
    noFloor.fitFloor = !kept.fitFloor;
    stage::setSimulation(noFloor, false);
    const auto floorOff = play(pack, folder, bodies, 3.);
    stage::setSimulation(kept, false);
    check(furthest(floorOff, exact, 1., 3.) > 1e-4f, "the feet still follow the player's own \"Feet meet the floor\"");
    stage::setExactAlignment(false);

    // With both on, a pack goes round on its bare animation.
    stage::setExactAlignment(true);
    for (auto& clip : pack.clips) clip.length = 5.2f;
    pack.locks[0].length = 4.4f;
    pack.tidy();
    const auto own = ownOf(pack, folder, bodies, .5);
    const auto both = play(pack, folder, bodies, pack.duration() * 4.3);
    const auto m = measure(both, 1.);
    tell("exact alignment and looping", m, own);
    check(m.seams >= 3 && wholeThroughout(both, 1.) && m.seam < .035f && m.seamJerk < .003f, "exact alignment and looping go together");
    stage::setLooping(false);
    stage::setExactAlignment(false);
}

// ---- The player's choice of faces -----------------------------------------------------------------------------------

// Everyone's faces in one frame, by role.
using Faces = std::vector<std::vector<BodyPose::FaceMove>>;
Faces facesNow() {
    Faces all;
    for (const auto& [actor, p] : people) all.push_back(p.pose ? p.pose->face : std::vector<BodyPose::FaceMove>{});
    return all;
}
bool sameFace(const std::vector<BodyPose::FaceMove>& a, const std::vector<BodyPose::FaceMove>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].bone != b[i].bone || a[i].turn != b[i].turn || a[i].shift != b[i].shift || a[i].weight != b[i].weight || a[i].scale != b[i].scale) return false;
    return true;
}
Expression faceOn(int role, const char* face, float start, float length) {
    Expression e;
    e.role = role;
    e.face = face;
    e.start = start;
    e.length = length;
    e.fadeIn = e.fadeOut = 0.f;
    return e;
}

void chosenFaces() {
    const auto kept = stage::simulation();
    const auto choose = [&](float choice, float gentle = .5f) {
        auto settings = kept;
        settings.faceChoice = choice;
        settings.faceGentle = gentle;
        stage::setSimulation(settings, false);
    };
    check(kept.faceChoice == 0.f, "faces play as the scene says, as made");
    // One with faces for a while: a smile, then a song and eyes shut; one with none at any time.
    auto pack = named("faces", {{"Smiling"}, {"Plain"}});
    pack.clips = {whole("walk.motion", 0, 1.5f), whole("walk.motion", 1, 1.5f)};
    pack.expressions = {faceOn(0, "happy", .2f, .6f), faceOn(0, "mouth open", .9f, .5f)};
    pack.ending = Pack::Ending::loop;
    pack.tidy();
    auto shutEyes = pack;
    shutEyes.expressions = {faceOn(0, "eyes closed", .2f, 1.f)};
    shutEyes.tidy();
    const std::vector<Body> bodies{{woman, {0, 0, 0}, 0.f}, {man, {2, 0, 0}, 0.f}};
    const auto most = [](const std::vector<BodyPose::FaceMove>& face) {
        float high = 0.f;
        for (const auto& move : face) high = (std::max)(high, move.weight);
        return high;
    };
    const auto playFor = [&](const Pack& which, double seconds, const std::function<void(double)>& each = {}) {
        std::vector<Faces> so;
        stand(bodies);
        startScene(which, home, true);
        double t = 0.;
        run(seconds, [&] {
            so.push_back(facesNow());
            if (each) each(t += frame);
        });
        shut();
        return so;
    };
    choose(0.f);
    const auto made = playFor(pack, 4.);
    choose(0.f, .2f);
    const auto madeToo = playFor(pack, 4.);
    bool same = made.size() == madeToo.size(), nobody = true, some = false;
    for (std::size_t i = 0; i < made.size(); ++i) {
        same = same && sameFace(made[i][0], madeToo[i][0]);
        nobody = nobody && made[i][1].empty();
        some = some || !made[i][0].empty();
    }
    check(same && some, "as the scene says, the strength beside the choice changes nothing");
    check(nobody, "and nobody the scene gives no face has one written");

    choose(1.f, .5f);
    const auto softer = playFor(pack, 4.);
    bool halved = true, asWide = true;
    nobody = true;
    int smiles = 0, songs = 0;
    for (std::size_t i = 0; i < made.size(); ++i) {
        nobody = nobody && softer[i][1].empty();
        if (made[i][0].empty() || softer[i][0].size() != made[i][0].size()) continue;
        const double at = std::fmod((static_cast<double>(i) + 1.) * frame, 1.5);
        const bool song = at > .9;
        ++(song ? songs : smiles);
        for (std::size_t m = 0; m < made[i][0].size(); ++m) {
            const auto &a = made[i][0][m], &b = softer[i][0][m];
            if (song) asWide = asWide && a.weight == b.weight && a.turn == b.turn && a.shift == b.shift;
            else halved = halved && a.bone == b.bone && std::abs(b.weight - a.weight * .5f) < 1e-4f;
        }
    }
    check(smiles > 20 && halved, "softer, a smile goes half as far as the scene has it");
    check(songs > 20 && asWide, "a mouth opened to sing is as wide as ever");
    check(nobody, "and still nobody without a face of the scene's has one written");
    choose(0.f);
    const auto shutAsMade = playFor(shutEyes, 1.4);
    choose(1.f, .3f);
    const auto shutSofter = playFor(shutEyes, 1.4);
    bool eyes = true, any = false;
    for (std::size_t i = 0; i < shutAsMade.size(); ++i) {
        eyes = eyes && sameFace(shutAsMade[i][0], shutSofter[i][0]);
        any = any || !shutSofter[i][0].empty();
    }
    check(eyes && any, "nor do eyes the scene shuts hang half open");

    choose(2.f, .5f);
    const auto gentle = playFor(pack, 4.);
    bool mild = true, mouthOnly = true, own = true, rising = true;
    float before = 0.f;
    for (std::size_t i = 0; i < gentle.size(); ++i) {
        own = own && sameFace(gentle[i][0], softer[i][0]);
        const float now = most(gentle[i][1]);
        rising = rising && now >= before - 1e-5f && now - before < .05f;
        before = now;
        mild = mild && now <= .5f + 1e-5f;
        for (const auto& move : gentle[i][1])
            mouthOnly = mouthOnly && faceAreaOf(*man->rig, move.bone) != FaceArea::eyes && faceAreaOf(*man->rig, move.bone) != FaceArea::brows;
    }
    check(own, "gentle, the one with faces has them as softer does, and none between them");
    check(before > .45f && mild && rising, "whoever the scene gives none has a mild one, coming in smoothly and never stronger than chosen");
    check(mouthOnly, "which leaves their eyes and brows, and so their blinks, to the game");

    // Turned back in the middle of a scene.
    choose(2.f, .5f);
    std::vector<Faces> turned = playFor(pack, 4., [&](double t) {
        if (t > 1.9 && t < 1.92) choose(0.f);
    });
    bool back = true, stepped = false;
    for (std::size_t i = 0; i < turned.size(); ++i) {
        if (i) stepped = stepped || std::abs(most(turned[i][1]) - most(turned[i - 1][1])) > .05f;
        if (i * frame > 2.5) back = back && turned[i][1].empty() && sameFace(turned[i][0], made[i][0]);
    }
    check(back && !stepped, "back to as the scene says, the mild face eases away and all is as made, to the bit");

    // A face another mod puts on them takes the mild one's place, and gives it back.
    choose(2.f, .5f);
    stand(bodies);
    startScene(pack, home, true);
    run(1.);
    const auto calm = facesNow()[1];
    const auto id = stage::addExpression(1, "anger", 1.f, .2f, 0.f, .2f, false);
    run(.5);
    const auto cross = facesNow()[1];
    stage::removeExpression(id, .2f);
    run(.5);
    check(!calm.empty() && cross.size() > calm.size() && sameFace(facesNow()[1], calm), "a face another mod adds takes the mild one's place, softened, and gives it back");
    shut();

    // Expressions off is off for these too; and a child is still never posed, so never given a face.
    auto none = kept;
    none.faceChoice = 2.f;
    none.faces = false;
    stage::setSimulation(none, false);
    bool off = true;
    for (const auto& f : playFor(pack, 1.5)) off = off && f[0].empty() && f[1].empty();
    check(off, "with expressions off no face is written, gentle or not");
    choose(2.f, .5f);
    stand({{woman, {0, 0, 0}, 0.f}, {man, {2, 0, 0}, 0.f, .55f, .55f, .55f}});
    startScene(pack, home, true);
    bool posed = false;
    run(1.5, [&] { posed = posed || people[2].pose; });
    check(!posed, "one too small to be an adult is still left out, whatever faces are chosen");
    shut();
    stage::setSimulation(kept, false);
}

// ---- Pace, moving on, a picture at a time and the stage picker ------------------------------------------------------

// Four stages: goes round till its button and plays the round out; holds its last moment; goes round and moves on at
// once; and an end.
Pack fourStages() {
    auto pack = named("stages", {{"Walker"}});
    auto clip = whole("walk.motion", 0, 6.f);
    clip.loop = true;
    pack.clips = {clip};
    const auto stageOf = [](const char* name, float start, float end, Section::Mode mode, bool finish) {
        Section s;
        s.name = name;
        s.start = start;
        s.end = end;
        s.mode = mode;
        s.finish = finish;
        return s;
    };
    pack.sections = {stageOf("Again", 0.f, 1.f, Section::Mode::loop, true), stageOf("Still", 1.f, 2.f, Section::Mode::hold, true),
                     stageOf("Again", 2.f, 3.f, Section::Mode::loop, false), stageOf("Last", 3.f, 6.f, Section::Mode::once, true)};
    Event off;
    off.role = 0;
    off.time = 2.f;
    off.action = "outfit.hide";
    off.value = "1";
    pack.events = {off};
    pack.tidy();
    return pack;
}

void pace() {
    const auto pack = fourStages();
    const std::vector<Body> bodies{{man, {0, 0, 0}, 0.f}};
    // When each stage was reached, seconds into the scene.
    const auto reached = [&](bool byPlayer, double seconds) {
        std::vector<double> at(pack.sections.size(), -1.);
        stand(bodies);
        startScene(pack, home, byPlayer);
        double t = 0.;
        run(seconds, [&] {
            t += frame;
            const auto section = stage::status().section;
            if (section >= 0 && at[static_cast<std::size_t>(section)] < 0.) at[static_cast<std::size_t>(section)] = t;
        });
        shut();
        return at;
    };
    // To a frame or two: a stage is found to be over in the frame after, and each one adds its own.
    const auto near2 = [](double a, double b) { return std::abs(a - b) < .1; };

    check(reached(true, 9.)[1] < 0., "as made, a stage waits for its button as long as it takes");
    stage::setMovesOn(3, 0.f);
    const auto laps = reached(true, 14.);
    check(near2(laps[1], 3.) && near2(laps[2], 4.) && near2(laps[3], 7.), "after three times round each stage moves on, one that holds as it comes to its end");
    check(reached(false, 9.)[1] < 0., "but not in a scene another mod plays");
    stage::setMovesOn(0, 2.5f);
    const auto seconds = reached(true, 14.);
    check(near2(seconds[1], 3.) && near2(seconds[2], 5.5) && near2(seconds[3], 8.), "after two and a half seconds each moves on, the first once its round has played out");
    // A pack whose own kind moves it on: whichever comes first.
    auto kinds = pack;
    kinds.advanceLaps = 2;
    kinds.tidy();
    stage::setMovesOn(5, 0.f);
    stand(bodies);
    startScene(kinds, home, true);
    run(2.5);
    const bool first = stage::status().section == 1;
    shut();
    check(first, "what the pack's own kind has still counts");
    stage::setMovesOn(0, 0.f);

    const auto timeAfter = [&](bool byPlayer, float own, double mods) {
        stand(bodies);
        startScene(pack, home, byPlayer);
        run(.2);
        const double before = stage::status().time;
        stage::setPace(own);
        if (mods != 1.) stage::setRate(mods);
        run(.5);
        const auto now = stage::status();
        shut();
        stage::setPace(1.f);
        return std::pair{now.time - before, now.rate};
    };
    check(near2(timeAfter(true, 1.f, 1.).first, .5) && near2(timeAfter(true, .5f, 1.).first, .25), "at half the speed the scene goes half as far");
    const auto both = timeAfter(true, .5f, 2.);
    check(near2(both.first, .5) && both.second == 2., "a speed a mod sets counts beside the player's, and is not written over");
    check(near2(timeAfter(false, .5f, 1.).first, .5), "and another mod's scene keeps its own");

    // A picture at a time.
    stand(bodies);
    startScene(pack, home, true);
    run(2.5);  // half way through its third time round
    const double at = stage::status().time;
    const auto finished = undone;
    stage::step(1);
    run(frame * 3);
    auto now = stage::status();
    check(!now.playing && std::abs(now.time - at - 1. / 30.) < 1e-6, "a step on pauses, and is one picture");
    for (int i = 0; i < 20; ++i) stage::step(1);
    run(frame);
    now = stage::status();
    check(now.section == 0 && std::abs(now.time - (at + 21. / 30. - 1.)) < 1e-6, "steps go round with the stage");
    for (int i = 0; i < 21; ++i) stage::step(-1);
    run(frame);
    now = stage::status();
    check(now.section == 0 && std::abs(now.time - at) < 1e-6, "and back again the same way");
    stage::play();
    run(frame);
    check(stage::status().playing, "then it plays on from there");
    ran.clear();
    stage::goTo(3);
    run(frame * 2);
    now = stage::status();
    check(now.section == 3 && now.playing && ran == std::vector<std::string>{"outfit.hide=1"}, "the picker goes to a stage by its place, with what was changed by then");
    stage::goTo(2);
    run(frame);
    check(stage::status().section == 2 && std::abs(stage::status().time - 2.) < .04, "and back to one of two with the same name");
    check(!stage::goTo(4), "and nowhere there is no stage");
    stage::goTo(3);
    stage::seek(5.95);
    for (int i = 0; i < 4; ++i) stage::step(1);
    run(frame * 2);
    now = stage::status();
    check(now.open && !now.finished && now.time == now.duration && undone == finished, "stepping to the very end stands on the last picture: only playing ends a scene");
    shut();
    check(!stage::goTo(0), "with no scene there is nowhere to go");
    stage::step(1);

    // Back over the seam of a whole pack that goes round: to the end of the round before, and no further than there is.
    stage::setLooping(true);
    stand(bodies);
    auto round = pack;
    round.sections.clear();
    round.events.clear();
    round.clips[0].length = 2.f;
    round.tidy();
    startScene(round, home, true);
    run(2.2);
    const double inSecond = stage::status().time;
    check(inSecond > .1 && inSecond < .3, "(the pack has gone round)");
    for (int i = 0; i < 9; ++i) stage::step(-1);
    run(frame);
    check(std::abs(stage::status().time - (inSecond + 2. - 9. / 30.)) < 1e-6, "steps back go over the seam of the pack, to the round before");
    for (int i = 0; i < 9; ++i) stage::step(1);
    run(frame);
    check(std::abs(stage::status().time - inSecond) < 1e-6, "and on over it again");
    for (int i = 0; i < 90; ++i) stage::step(-1);
    run(frame);
    check(stage::status().time == 0., "before the first round there is nothing to step back to");
    shut();
    stage::setLooping(false);

    // A stage stepped back in has its rounds before it: the one gone back to is played again before it moves on.
    stage::setMovesOn(4, 0.f);
    const auto leavesAt = [&](int back) {
        stand(bodies);
        startScene(pack, home, true);
        run(2.5);
        for (int i = 0; i < back; ++i) stage::step(-1);
        run(frame);
        stage::play();
        double t = 0., left = -1.;
        run(6., [&] {
            t += frame;
            if (left < 0. && stage::status().section == 1) left = t;
        });
        shut();
        return left;
    };
    check(near2(leavesAt(0), 1.5) && near2(leavesAt(30), 2.5) && near2(leavesAt(60), 3.5), "stepped back over a round, that round counts again before the stage moves on");
    // A pack of one stage that goes round: after so many rounds it is over.
    auto single = pack;
    single.sections = {pack.sections[0]};
    single.sections[0].end = 1.f;
    single.clips[0].length = 1.f;
    single.events.clear();
    single.tidy();
    stage::setMovesOn(3, 0.f);
    stand(bodies);
    startScene(single, home, true);
    run(2.5);
    const bool still = !stage::status().finished;
    run(1.);
    check(single.sections.size() == 1 && still && stage::status().finished, "a pack of one stage that goes round is over after as many rounds");
    shut();
    stage::setMovesOn(0, 0.f);

    // The picker's way over is a stage's: no body jumps.
    stand(bodies);
    startScene(pack, home, true);
    run(1.4);
    float furthestJoint = 0.f;
    auto last = drawn(people[1]);
    stage::goTo(2);
    run(.6, [&] {
        auto here = drawn(people[1]);
        for (int slot = 0; slot < sFingers; ++slot)
            if (const auto bone = people[1].binding->bone[slot]; bone >= 0) furthestJoint = (std::max)(furthestJoint, length(here[static_cast<std::size_t>(bone)] - last[static_cast<std::size_t>(bone)]));
        last = here;
    });
    shut();
    check(furthestJoint < .12f, "everyone goes over to the stage picked, and nobody jumps there");
}

// ---- The full-gear toggle: whose gear is hidden -----------------------------------------------------------------------

void gear() {
    using Who = std::vector<std::uintptr_t>;
    auto pack = named("gear", {{"One"}, {"Two"}});
    pack.clips = {whole("walk.motion", 0, 1.5f), whole("walk.motion", 1, 1.5f)};
    pack.tidy();
    const auto once = pack;
    pack.ending = Pack::Ending::loop;  // so nothing here ends before it is asked to
    pack.tidy();
    const std::vector<Body> bodies{{man, {0, 0, 0}, 0.f}, {woman, {2, 0, 0}, 0.f}, {woman, {4, 0, 0}, 0.f}};
    const auto begin = [&] {
        stand(bodies);
        startScene(pack, home, true);
        run(.2);
    };
    check(!stage::hideGear(true), "with no scene there is nobody's gear to hide");
    begin();
    check(gearOff.empty() && stage::status().cast == 2 && stage::status().gearHidden == 0, "as made nobody's is hidden");
    check(stage::hideGear(true), "in one there is");
    run(frame);
    check(gearOff == Who{1, 2} && stage::status().gearHidden == 2 && stage::gearHidden(2) && !stage::gearHidden(3), "everyone cast, and nobody else");
    check(stage::hideGear(2, false) && !stage::hideGear(3, true), "one of them can have theirs back, and one not in the scene is not the scene's");
    run(frame);
    check(gearOff == Who{1} && stage::status().gearHidden == 1, "which leaves the other's hidden");
    stage::hideGear(true);
    stage::setCast(1, {3});
    run(frame);
    check(gearOff == Who{1, 3}, "someone cast later is covered too, and whoever gave them the part has theirs back");
    people[3].alive = false;
    run(1.);
    check(gearOff == Who{1, 3}, "someone the game loses for a moment is still in it");
    run(3.);
    check(gearOff == Who{1}, "someone gone for good is let go of");
    stage::hideGear(false);
    run(frame);
    check(gearOff.empty(), "turned off, everyone's comes back");
    stage::hideGear(true);
    run(frame);
    shut();
    check(gearOff.empty(), "stopped, it goes with the scene");
    begin();
    check(gearOff.empty(), "and the next begins as made");
    stage::hideGear(1, true);
    run(frame);
    check(gearOff == Who{1}, "one alone is hidden");
    startScene(once, home, true);
    run(frame);
    check(gearOff.empty(), "a scene put in its place has them back");
    stage::hideGear(true);
    run(2.);
    check(stage::status().finished && gearOff.empty() && stage::status().gearHidden == 0, "and so does a scene that comes to its end");
    stage::play();
    run(frame);
    check(gearOff.empty(), "played again, it begins as made");
    shut();
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) {
        return path == "character/model/1_pc/2_phw/phw_01.pab" || path == "character/model/1_pc/1_phm/phm_01.pab";
    });
    std::map<std::string, std::shared_ptr<const Binding>> bindings;
    for (const auto& [path, entry] : index) {
        std::string error;
        bindings[path] = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
    }
    woman = bindings["character/model/1_pc/2_phw/phw_01.pab"];
    man = bindings["character/model/1_pc/1_phm/phm_01.pab"];
    check(woman && man, "the game's skeletons read");
    if (!woman || !man) return 1;
    home = std::filesystem::temp_directory_path() / L"faps-playing-test";
    std::error_code ignored;
    std::filesystem::remove_all(home, ignored);
    std::filesystem::create_directories(home / L"motions", ignored);
    stage::setClockForTests(&steadyClock);
    triggers::listenEvents(heardHold, nullptr, FAPS_EVENT_BIT(FAPS_EVENT_HOLD_BEGAN) | FAPS_EVENT_BIT(FAPS_EVENT_HOLD_ENDED));
    check(stage::readFacesForTests(argv[1]) > 40, "the game's face clips are read for the stage");

    oneClip(std::filesystem::path(argv[2]).string().c_str());
    stages();
    theLastMoment(home);
    heldOverTheSeam(argv[3]);
    faceOverTheSeam();
    dance();
    switchedNearTheSeam();
    seamsBeside();
    afterTheSeam();
    exactly(argv[3]);
    chosenFaces();
    pace();
    gear();

    triggers::forgetEvents(heardHold, nullptr);
    stage::setClockForTests(nullptr);
    std::filesystem::remove_all(home, ignored);
    std::printf(failures ? "%d checks failed\n" : "Playing checks passed\n", failures);
    return failures ? 1 : 0;
}
