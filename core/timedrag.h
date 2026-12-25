#pragma once

// Dragging on the Studio's timeline, worked out from numbers alone: which second is under the pointer, how far a drag
// has gone, where what is held lands, and how a time is written. No window, no mouse and no game in here, so the tests
// (tests/timedrag_tests.cpp) can try every case, and every lane drags by the same rules.
//
// A drag is always worked out from how things stood when the button went down, never from the frame before. So nothing
// drifts, and the pointer taken back to where it was puts everything back exactly, to the last bit of every number.
//
// How the pieces go together, for a handle of any kind:
//   Hold    what the drag holds: the times that move with the pointer, and how far they may go either way
//   Travel  how far the pointer has taken it, in seconds of the timeline (a tenth of that while Alt is held)
//   land    where it comes to rest: caught by something near, or on the step the numbers use
//   Drag    the three together, from the press to the letting go: one change, in seconds, each frame
//   placed  the block's new times, from its old ones and that one change
// A block's handles are its Parts: holdOf says what each of them holds, and placed puts the change to use. A blend's holds
// the moment the blend ends. A slip's holds no time at all (nothing on the timeline moves), only its limits. A stretch
// holds the end. What goes along with it - the others of a group, what a stage's end carries, all that follows while Shift
// is held - is given the one change too, and only adds its limits to the drag's (core/edits.h).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace faps::timedrag {

// ---- Seconds and pixels -----------------------------------------------------------------------------------------------

struct View {
    double left = 0.;        // the pixel the timeline begins at
    double perSecond = 60.;  // pixels a second
    double scroll = 0.;      // the second at `left`
    double x(double seconds) const { return left + (seconds - scroll) * perSecond; }
    double seconds(double x) const { return (x - left) / perSecond + scroll; }
};

// How far a drag has gone. It counts what is under the pointer, not the pixels the pointer went, so turning the wheel or
// moving the view in the middle of a drag leaves what is held under the pointer. Only whether it is a drag at all is told
// by the pointer's own pixels: the view may be on its way somewhere as the button goes down, and a click is a click then too.
class Travel {
public:
    // The pointer went down at `at`, on the pixel `x`. `already`: how far it has gone by that alone, for something that
    // jumps to the pointer when pressed, as the playhead does.
    void begin(double at, double x, double already = 0.) {
        last_ = at;
        from_ = x;
        gone_ = already;
        moved_ = already != 0.;
    }
    // The pointer is at `at` now, on the pixel `x`. Held `fine`, a tenth of the way counts, from the moment the key goes down until it
    // comes up, so what is held never jumps as the key is pressed or let go. A drag starts once the pointer is more than
    // `slack` pixels from where it went down: a hand that shakes a little on a click moves nothing.
    void follow(double at, double x, bool fine, double slack) {
        gone_ += (at - last_) * (fine ? .1 : 1.);
        last_ = at;
        if (std::fabs(x - from_) > slack) moved_ = true;
    }
    // The view moved on by so many seconds under it, and what is held goes with the view: all of the way, even fine.
    void along(double seconds) {
        last_ += seconds;
        gone_ += seconds;
    }
    // From here on it has gone `gone`, wherever the pointer is.
    void rest(double gone) { gone_ = gone; }
    bool moved() const { return moved_; }
    double gone() const { return moved_ ? gone_ : 0.; }

private:
    double from_ = 0.;  // the pixel the pointer went down on
    double last_ = 0., gone_ = 0.;
    bool moved_ = false;
};

// The view moving on by itself while something is held near its left or right edge, so a drag can go further than what
// shows. A block picked up close to an edge does not set it off: only going nearer the edge than where the button went
// down does, or coming back to the edge after leaving it.
class EdgeScroll {
public:
    void begin(double x, double left, double right, double margin) {
        before_ = depth(left + margin - x, margin);
        after_ = depth(x - (right - margin), margin);
    }
    // How fast it should go: below 0 to the left, 1 for full speed to the right.
    double follow(double x, double left, double right, double margin) {
        const double toLeft = depth(left + margin - x, margin), toRight = depth(x - (right - margin), margin);
        before_ = (std::min)(before_, toLeft);
        after_ = (std::min)(after_, toRight);
        return (toRight - after_) - (toLeft - before_);
    }

private:
    static double depth(double into, double margin) { return margin > 0. ? std::clamp(into / margin, 0., 1.) : 0.; }
    double before_ = 0., after_ = 0.;
};

// ---- How times are shown, and the steps they move in ------------------------------------------------------------------

struct Unit {
    int frames = 0;  // frames a second; 0 shows seconds
};

// How many steps a second a drag moves in. What shows is what is stored: hundredths of a second, as the number fields
// have, or whole frames while times show as frames. Fine moves in a tenth of that, and so do frames with snapping off.
inline double stepsPerSecond(Unit unit, bool fine, bool snapping) {
    if (unit.frames > 0) return unit.frames * (fine || !snapping ? 10. : 1.);
    return fine ? 1000. : 100.;
}
inline double onStep(double seconds, double steps) { return steps > 0. ? std::round(seconds * steps) / steps : seconds; }

// How a time's number is written: two decimals of a second, three when it does not fall on a hundredth; whole frames,
// or one decimal when it does not fall on a frame.
inline int decimalsFor(double seconds, Unit unit) {
    const double value = unit.frames > 0 ? seconds * unit.frames : seconds * 100.;
    const bool whole = std::fabs(value - std::round(value)) < .05;
    return unit.frames > 0 ? (whole ? 0 : 1) : (whole ? 2 : 3);
}
// "12.40 s" or "372 f". `sign` puts a + before what is not below 0, for a change.
inline std::string timeText(double seconds, Unit unit, bool sign = false) {
    char text[48];
    double value = unit.frames > 0 ? seconds * unit.frames : seconds;
    const int decimals = decimalsFor(seconds, unit);
    // Never "-0.00".
    if (std::fabs(value) < .5 * std::pow(10., -decimals)) value = 0.;
    std::snprintf(text, sizeof text, sign ? "%+.*f %s" : "%.*f %s", decimals, value, unit.frames > 0 ? "f" : "s");
    return text;
}

// The ruler's marks: a label every `step` seconds, and `parts` - 1 marks without one between two labels.
struct Ticks {
    double step = 1.;
    int parts = 1;
};
// Labels at least `apart` pixels from each other, and marks at least `least`.
inline Ticks ticksFor(double perSecond, double apart, double least, Unit unit) {
    std::vector<double> steps;  // in hundredths of a second, or in frames, so that dividing them is exact
    const double hundredths = unit.frames > 0 ? unit.frames : 100.;
    if (unit.frames > 0) {
        for (const int n : {1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30})
            if (n < unit.frames && unit.frames % n == 0) steps.push_back(n);
        for (const int n : {1, 2, 5, 10, 30, 60, 120, 300, 600}) steps.push_back(double(n) * unit.frames);
    } else steps = {1, 2, 5, 10, 25, 50, 100, 200, 500, 1000, 3000, 6000, 12000, 30000, 60000};
    std::size_t label = 0;
    // A label's step is never under a tenth of a second: its text would have no room.
    while (label + 1 < steps.size() && (steps[label] / hundredths * perSecond < apart || (unit.frames <= 0 && steps[label] < 10))) ++label;
    Ticks made{steps[label] / hundredths, 1};
    for (std::size_t i = 0; i < label; ++i) {
        const double parts = steps[label] / steps[i];
        if (parts != std::floor(parts) || steps[i] / hundredths * perSecond < least) continue;
        made.parts = static_cast<int>(parts);
        break;
    }
    return made;
}

// ---- The music's beats ------------------------------------------------------------------------------------------------

struct Beats {
    float perMinute = 0.f;  // 0: not known
    float first = 0.f;      // where one of them falls, in seconds of the timeline
    double period() const { return perMinute > 0.f ? 60. / perMinute : 0.; }
    // The beat nearest a time, never one before the timeline's start.
    double nearest(double seconds) const {
        const double p = period();
        if (p <= 0.) return seconds;
        double at = first + std::round((seconds - first) / p) * p;
        while (at < -1e-9) at += p;
        return (std::max)(0., at);
    }
};

// The beats someone tapped along to: the times of the presses, in order. Every press counts toward the tempo, so the
// longer they tap the nearer it comes. False until there are four, or when they are too uneven to be one tempo.
inline bool beatsFromTaps(const std::vector<double>& taps, Beats& out) {
    const std::size_t n = taps.size();
    if (n < 4) return false;
    // The line through the presses: each one's place in the row against its time.
    const double middle = (n - 1) * .5;
    double mean = 0., across = 0., down = 0.;
    for (const double t : taps) mean += t / n;
    for (std::size_t i = 0; i < n; ++i) {
        across += (i - middle) * (taps[i] - mean);
        down += (i - middle) * (i - middle);
    }
    const double period = across / down;
    if (!(period >= .15 && period <= 3.)) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (std::fabs(taps[i] - (mean + (i - middle) * period)) > period * .3) return false;
    // To a tenth of a beat a minute, which is as near as a hand comes; the number can be put right after.
    out.perMinute = static_cast<float>(std::round(600. / period) / 10.);
    const double exact = out.period();
    double first = std::fmod(mean - middle * exact, exact);
    if (first < 0.) first += exact;
    out.first = static_cast<float>(std::round(first * 1000.) / 1000.);
    return true;
}

// ---- What a drag may be caught by -------------------------------------------------------------------------------------

struct Target {
    double at = 0.;
    std::string name;  // what the readout says when it catches something: "Meets the end of Turning"
    double alone = std::numeric_limits<double>::infinity();  // for one of a kind that comes in crowds: how far off the nearest other is (crowd)
};
// Moments that come round and round: where a block's own file starts again as it loops.
struct Rounds {
    double first = 0., every = 0.;  // every 0: there are none
    double nearest(double seconds) const { return every > 0. ? first + (std::max)(0., std::round((seconds - first) / every)) * every : seconds; }
};
struct Catch {
    bool on = false;                               // off, nothing catches; the steps still count
    const std::vector<Target>* targets = nullptr;  // edges, the playhead, the stages' ends
    const Beats* beats = nullptr;                  // null: they catch nothing
    double reach = 0.;                             // how near counts, in seconds
    double apart = 0.;                             // a target with others of its kind nearer to it than this catches nothing
    const Rounds* rounds = nullptr;                // null: there are none
    double home = 0.;                              // this near to where it was, in seconds, it goes back there; 0: it does not
};
// `pixels` either way as drawn, but never more than a quarter of a second, or a timeline zoomed far out would have
// everything stick to everything.
inline double reachOf(double pixels, double perSecond) { return perSecond > 0. ? (std::min)(pixels / perSecond, .25) : 0.; }
// The playhead is caught by less than a block is: by what has room about it, whatever it is. Scrubbing goes over everything
// there is, and among blocks close together it would stick to one after another on its way.
inline void apart(std::vector<Target>& targets) {
    std::vector<double> at;
    for (const auto& target : targets) at.push_back(target.at);
    std::sort(at.begin(), at.end());
    for (auto& target : targets) {
        // Things that begin or end together are one place to stop at.
        const auto after = std::upper_bound(at.begin(), at.end(), target.at + 1e-3), before = std::lower_bound(at.begin(), at.end(), target.at - 1e-3);
        if (after != at.end()) target.alone = (std::min)(target.alone, *after - target.at);
        if (before != at.begin()) target.alone = (std::min)(target.alone, target.at - *(before - 1));
    }
}
// Works out how much room each target from the `first` on has about it. They are the starts and ends of blocks, two and
// two. An import can bring hundreds of expressions, some only pixels from the next: were every one to catch, nothing
// else could be put anywhere between them. Those stand back until zooming in has set them apart. A block's own other
// end is no crowd, and nor is a block that begins just where this one ends.
inline void crowd(std::vector<Target>& targets, std::size_t first) {
    std::vector<std::size_t> order;
    for (std::size_t i = first; i < targets.size(); ++i) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return targets[a].at < targets[b].at; });
    const auto look = [&](std::size_t k, std::ptrdiff_t way) {
        auto& mine = targets[order[k]];
        for (auto i = static_cast<std::ptrdiff_t>(k) + way; i >= 0 && i < static_cast<std::ptrdiff_t>(order.size()); i += way) {
            const auto other = order[static_cast<std::size_t>(i)];
            const double off = std::fabs(targets[other].at - mine.at);
            if (off >= mine.alone) return;
            if (off > 1e-3 && (other - first) / 2 != (order[k] - first) / 2) mine.alone = off;
        }
    };
    for (std::size_t k = 0; k < order.size(); ++k) {
        look(k, -1);
        look(k, 1);
    }
}

struct Hold {
    std::vector<double> edges;  // the times that move with the pointer; the first is the one put on a step
    double least = -std::numeric_limits<double>::infinity(), most = std::numeric_limits<double>::infinity();  // the change's limits
    // For a handle whose number is not a time on the timeline (how long a blend is, where in its file a clip starts):
    // that number, and how much of it a second of the drag is. It is then the number that lands on a step.
    double value = std::numeric_limits<double>::quiet_NaN(), rate = 1.;
};
enum class Caught { nothing, target, beat, round, home };
struct Landing {
    double change = 0.;   // from how it stood when the button went down
    bool caught = false;  // by something it came near,
    double at = 0.;       // there,
    std::string name;     // which, when it is a target, says this
    Caught by = Caught::nothing;
};
// Where it comes to rest, having gone `gone` seconds.
inline Landing land(double gone, const Hold& hold, const Catch& by, double steps) {
    Landing out;
    const double least = (std::min)(hold.least, 0.), most = (std::max)(hold.most, 0.);
    const double wanted = std::clamp(gone, least, most);
    if (by.on) {
        double nearest = by.reach;
        const auto meet = [&](double edge, double at, Caught what, const std::string& name) {
            const double off = std::fabs(at - (edge + wanted)), change = at - edge;
            // Nothing pulls it further than it would have to go back: where it was is a place to return to as well.
            if (off >= nearest || off > std::fabs(wanted) + 1e-9 || change < least - 1e-9 || change > most + 1e-9) return;
            nearest = off;
            out = {change, true, at, name, what};
        };
        static const std::string none;
        for (const double edge : hold.edges) {
            if (by.targets)
                for (const auto& target : *by.targets)
                    if (target.alone >= by.apart) meet(edge, target.at, Caught::target, target.name);
            if (by.beats && by.beats->perMinute > 0.f) meet(edge, by.beats->nearest(edge + wanted), Caught::beat, none);
            if (by.rounds && by.rounds->every > 0.) meet(edge, by.rounds->nearest(edge + wanted), Caught::round, none);
        }
        // Where it was itself, unless something is nearer: a block taken to another lane keeps its time that way.
        if (std::fabs(wanted) < by.home && (!out.caught || std::fabs(wanted) <= nearest)) return {0., true, hold.edges.empty() ? 0. : hold.edges.front(), {}, Caught::home};
        if (out.caught) return out;
    }
    // Less than half a step is no change at all, so a time between two steps is kept as it is until it is really moved.
    if (std::fabs(wanted * hold.rate) * steps < .5) return out;
    const double number = !std::isnan(hold.value) ? hold.value : hold.edges.empty() ? 0. : hold.edges.front();
    out.change = std::clamp((onStep(number + wanted * hold.rate, steps) - number) / hold.rate, least, most);
    return out;
}

// The pointer, this frame.
struct Pointer {
    double at = 0.;     // the second under it
    double x = 0.;      // the pixel it is on
    double slack = 4.;  // pixels it may stray before a press is a drag
    bool fine = false;  // Alt is held
};
// One drag, from the press until the button comes up.
class Drag {
public:
    // `already`: how far the press alone took it (Travel::begin).
    void begin(double at, double x, Hold hold, double already = 0.) {
        hold_ = std::move(hold);
        travel_.begin(at, x, already);
        landed_ = {};
        landed_.change = already;
        fine_ = seen_ = false;
    }
    // What goes along with it can be more or less from one frame to the next, and how far it all may go with it.
    void limits(double least, double most) {
        hold_.least = least;
        hold_.most = most;
    }
    // How much further it can go before a limit stops it: to later times, or to earlier ones.
    double room(bool later) const {
        return (std::max)(0., later ? (std::max)(hold_.most, 0.) - travel_.gone() : travel_.gone() - (std::min)(hold_.least, 0.));
    }
    // The view moved on by itself (EdgeScroll), by so many seconds: what is held stays where it is on the screen, held
    // fine or not. Called before follow.
    void along(double seconds) { travel_.along(seconds); }
    // Where it has come to. `by` is what the player has switched on: nothing catches a fine drag.
    const Landing& follow(const Pointer& p, Unit unit, Catch by) {
        if (p.fine) {
            // Fine starts from where it is seen, not from where the pointer would have it had nothing caught it.
            if (!fine_) {
                travel_.rest(landed_.change);
                kept_ = seen_ ? landed_.change : std::numeric_limits<double>::infinity();
            }
            fine_ = true;
            rest_ = p.x;
        } else if (fine_ && std::fabs(p.x - rest_) > p.slack) fine_ = false;  // or Alt let go before the button would undo it
        travel_.follow(p.at, p.x, fine_, p.slack);
        const bool snapping = by.on;
        by.on = snapping && !fine_;
        const double steps = stepsPerSecond(unit, fine_, snapping);
        // Alt pressed on what has just met an edge must not move it off that edge, onto a step: only the pointer does.
        if (fine_ && std::fabs((travel_.gone() - kept_) * hold_.rate) * steps < .5) landed_ = {kept_};
        else landed_ = travel_.moved() ? land(travel_.gone(), hold_, by, steps) : Landing{};
        seen_ = true;
        return landed_;
    }
    bool moved() const { return travel_.moved(); }
    bool fine() const { return fine_; }
    const Landing& landed() const { return landed_; }

private:
    Hold hold_;
    Travel travel_;
    Landing landed_;
    double rest_ = 0.;  // the pixel the pointer was on when Alt was last held
    double kept_ = 0.;  // how far it had gone when Alt went down
    bool fine_ = false;
    bool seen_ = false;  // it has been followed since it was taken hold of
};

// ---- Blocks -----------------------------------------------------------------------------------------------------------

struct Times {
    float start = 0.f, length = 0.f;  // seconds on the timeline
    float in = 0.f;                   // seconds into its file, for a block that plays one from somewhere in it
    float speed = 1.f;                // how fast it goes through that file
    float blendIn = 0.f, blendOut = 0.f;  // seconds it takes to come and to go: its blends, fades or glide
    float loopBlend = 0.f;                // and to go round
};
inline bool operator==(const Times& a, const Times& b) {
    return a.start == b.start && a.length == b.length && a.in == b.in && a.speed == b.speed && a.blendIn == b.blendIn && a.blendOut == b.blendOut && a.loopBlend == b.loopBlend;
}
inline bool operator!=(const Times& a, const Times& b) { return !(a == b); }

constexpr double lastSecond = 7200.;   // two hours: as far as a pack's times go (Pack::tidy)
constexpr float leastBlock = .05f;     // the shortest a block may be
constexpr float leastSound = .02f;     // a sound may be shorter: a click, a footstep
constexpr float leastStage = .1f;      // and a stage must be longer
constexpr double leastSpeed = .05, mostSpeed = 8.;  // how slowly and how fast a clip goes through its file

// What holds for one kind of block.
struct Rules {
    bool ends = true;          // it has a length, and ends to drag; false: a moment (an action, the playhead)
    bool file = false;         // trimmed at its start, it starts that much further into its file
    float speed = 1.f;         // how fast it went through that file as it was taken hold of
    float least = leastBlock;
    double last = lastSecond;  // as late as an edge may go
    double plays = 0.;         // how long that file is, in its own seconds; 0 when that is not known
    bool loops = false;        // it goes round and round
    float mostBlend = 10.f;    // as long as its blends may be, and never longer than it is itself
    double seam = 0.;          // where on the timeline the loop blend held begins,
    float mostLoopBlend = 1.f; // and as long as it may be
};
// The whole of it, or one of its handles: its start or end trimmed; the end of its blend in, the start of its blend out,
// or the end of its loop blend; which part of its file it plays (slip); how fast, by pulling it longer or shorter
// (stretch).
enum class Part { whole, start, end, blendIn, blendOut, loopBlend, slip, stretch };

inline Hold holdOf(const Times& t, const Rules& r, Part part) {
    const double start = t.start, end = start + t.length;
    const auto most = [](double now, double limit) { return (std::max)(now, limit); };  // what is past its limit already is left there
    switch (part) {
    case Part::start: {
        // Not before the timeline begins, nor before the file does, nor longer than a pack takes: one that begins far into
        // it may last past the two hours, and would be cut down to them under the hand.
        const double least = (std::max)(-start, (std::min)(0., t.length - lastSecond));
        return {{start}, r.file ? (std::max)(least, -double(t.in) / (std::max)(double(r.speed), 1e-6)) : least, double(t.length) - r.least};
    }
    case Part::end: return {{end}, double(r.least) - t.length, r.last - end};
    case Part::blendIn: return {{start + t.blendIn}, -double(t.blendIn), most(t.blendIn, (std::min)(r.mostBlend, t.length)) - t.blendIn, t.blendIn, 1.};
    case Part::blendOut: return {{end - t.blendOut}, t.blendOut - most(t.blendOut, (std::min)(r.mostBlend, t.length)), t.blendOut, t.blendOut, -1.};
    case Part::loopBlend: return {{r.seam + t.loopBlend}, -double(t.loopBlend), most(t.loopBlend, r.mostLoopBlend) - t.loopBlend, t.loopBlend, 1.};
    case Part::slip: {
        // What it plays goes with the hand: taken to the right, it starts earlier in its file. One that loops goes round.
        const double speed = (std::max)(double(r.speed), 1e-6);
        if (r.loops && r.plays > 0.) return {{}, -lastSecond, lastSecond, t.in, -speed};
        return {{}, (t.in - most(t.in, r.plays > 0. ? r.plays : lastSecond)) / speed, t.in / speed, t.in, -speed};
    }
    case Part::stretch: {
        // The same part of its file over a new length, no faster and no slower than a clip may go.
        const double file = double(t.length) * r.speed;
        return {{end}, (std::max)(double(r.least), file / mostSpeed) - t.length, (std::min)(r.last - end, file / leastSpeed - t.length)};
    }
    default: return r.ends ? Hold{{start, end}, -start, r.last - start} : Hold{{start}, -start, r.last - start};
    }
}
inline Times placed(const Times& from, const Rules& r, Part part, double change) {
    if (change == 0.) return from;
    Times t = from;
    const double end = double(from.start) + from.length;
    switch (part) {
    case Part::start:
        t.start = static_cast<float>((std::max)(0., from.start + change));
        t.length = static_cast<float>((std::max)(double(r.least), end - t.start));  // its end stays where it is
        if (r.file) t.in = static_cast<float>((std::max)(0., from.in + change * r.speed));
        break;
    case Part::end: t.length = static_cast<float>((std::max)(double(r.least), from.length + change)); break;
    case Part::blendIn: t.blendIn = static_cast<float>((std::max)(0., from.blendIn + change)); break;
    case Part::blendOut: t.blendOut = static_cast<float>((std::max)(0., from.blendOut - change)); break;
    case Part::loopBlend: t.loopBlend = static_cast<float>((std::max)(0., from.loopBlend + change)); break;
    case Part::slip: {
        double in = from.in - change * r.speed;
        if (r.loops && r.plays > 0. && (in < 0. || (in >= r.plays && in > from.in))) in -= std::floor(in / r.plays) * r.plays;
        t.in = static_cast<float>((std::max)(0., in));
        break;
    }
    case Part::stretch:
        t.length = static_cast<float>((std::max)(double(r.least), from.length + change));
        t.speed = static_cast<float>(std::clamp(double(from.length) * from.speed / t.length, leastSpeed, mostSpeed));
        break;
    default: t.start = static_cast<float>((std::max)(0., from.start + change)); break;
    }
    return t;
}

// How far a narrow block's handles may reach out before it and after it, in pixels: no further than leaves the blocks
// beside it their own.
struct Room {
    double before = std::numeric_limits<double>::infinity(), after = std::numeric_limits<double>::infinity();
};
inline bool narrow(double x0, double x1, double handle) { return x1 - x0 < handle * 3.; }
// Another block of its row, drawn from other0 to other1. A wide one's handles are inside it, a narrow one's outside, so
// the gap between two narrow ones is shared.
inline void leaveRoom(Room& room, double x0, double x1, double other0, double other1, double handle) {
    const bool slim = narrow(other0, other1, handle);
    const auto less = [](double& now, double than) { now = (std::min)(now, (std::max)(0., than)); };
    // Half a pixel is touching: times are kept to a pack's four decimals.
    if (other1 <= x0 + .5) less(room.before, (x0 - other1) * (slim ? .5 : 1.));
    else if (other0 < x0 - .5) less(room.before, x0 - other0 - (slim ? 0. : handle));  // it lies over that one's body
    if (other0 >= x1 - .5) less(room.after, (other0 - x1) * (slim ? .5 : 1.));
    else if (other1 > x1 + .5) less(room.after, other1 - x1 - (slim ? 0. : handle));
}

// Where on a block, drawn from x0 to x1, the pointer takes hold of what. The ends have a handle each, inside the block.
// A block too narrow for that has them just outside, so the whole of it is still there to move it by. Where a block
// beside it leaves no room for one there, that one is a third of the block, or there is none if that is too little to
// take hold of: zooming in brings it back.
struct Zones {
    double x0 = 0., x1 = 0.;      // the block
    double from = 0., to = 0.;    // everywhere it can be taken hold of
    double startTo = 0., endFrom = 0.;  // its start's handle is before the one, its end's after the other
    Part at(double x) const { return x < startTo ? Part::start : x >= endFrom ? Part::end : Part::whole; }
};
inline Zones zonesOf(double x0, double x1, double handle, bool ends, const Room& room = {}) {
    if (!ends) return {x0, x1, x0, x1, x0, x1 + 1.};
    if (!narrow(x0, x1, handle)) return {x0, x1, x0, x1, x0 + handle, x1 - handle};
    const double least = handle * .4, third = (x1 - x0) / 3.;
    Zones z{x0, x1, x0, x1, x0, x1 + 1.};
    if (room.before >= least) z.from = x0 - (std::min)(room.before, handle);
    else if (third >= least) z.startTo = x0 + third;
    if (room.after >= least) {
        z.to = x1 + (std::min)(room.after, handle);
        z.endFrom = x1;
    } else if (third >= least) z.endFrom = x1 - third;
    return z;
}

// The order to draw blocks of one row in, by their places in the list: by start, and of two that start together the
// longer first. One that lies over part of another is then drawn after it, so every one of them shows somewhere, and
// what is seen on top is what the mouse takes hold of.
inline std::vector<std::size_t> layered(const std::vector<std::pair<float, float>>& startsAndLengths) {
    std::vector<std::size_t> order(startsAndLengths.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const auto &x = startsAndLengths[a], &y = startsAndLengths[b];
        return x.first != y.first ? x.first < y.first : x.second > y.second;
    });
    return order;
}

}
