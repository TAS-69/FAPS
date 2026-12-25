#pragma once

// What part of the timeline the Studio shows, and getting about it: zooming about the pointer, fitting a stage or a block,
// following the playhead, the small overview of the whole scene, and the playhead moved from the keyboard. Worked out from
// numbers alone, as core/timedrag.h is, so the tests (tests/arrange_tests.cpp) can try every case.
//
// Pixels here are those at interface size 100%, so the timeline shows the same seconds at any size.

#include "timedrag.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace faps::timeview {

struct Look {
    double perSecond = 60.;  // pixels a second
    double scroll = 0.;      // the second at the left edge
    double seconds(double offset) const { return scroll + offset / perSecond; }
    double x(double seconds) const { return (seconds - scroll) * perSecond; }
};

constexpr double closest = 2400.;  // pixels a second: a frame at 30 a second is then 80 wide
constexpr double lead = 16.;       // pixels left free before the timeline's start, so what begins there can be taken hold of
// As far out as the wheel goes: the whole scene with room to spare, or as far as it always went.
inline double furthest(double extent, double width) { return std::clamp(extent > 0. ? width / extent * .7 : 4., .05, 4.); }

// No further to the left than a little before the start, and to the right only as long as the scene still shows.
inline double kept(double scroll, double perSecond, double extent, double width) {
    const double least = -lead / perSecond;
    return std::clamp(scroll, least, (std::max)(least, extent - width * .25 / perSecond));
}
// Nearer or further by a factor, what is `offset` pixels in staying where it is seen. `now` is the view as drawn, `going`
// where it is on its way to: several notches of the wheel add up.
inline Look zoomed(const Look& now, const Look& going, double factor, double offset, double extent, double width) {
    Look to;
    to.perSecond = std::clamp(going.perSecond * factor, furthest(extent, width), closest);
    to.scroll = kept(now.seconds(offset) - offset / to.perSecond, to.perSecond, extent, width);
    return to;
}
// From one time to another, with a little room on both sides.
inline Look fitted(double from, double to, double width) {
    const double margin = (std::min)(lead * 1.5, width * .1), span = (std::max)(to - from, 1e-3);
    Look look;
    look.perSecond = std::clamp((width - margin * 2.) / span, .05, closest);
    look.scroll = (std::max)((from + to) * .5 - width * .5 / look.perSecond, -lead / look.perSecond);
    return look;
}
// How a pack is first seen: from its start at sixty pixels a second, and a short one as large as the timeline is wide.
// One with nothing on it yet (`extent` 0) is not enlarged: what is put on it first may be a dance of three minutes.
inline Look opening(double extent, double width) {
    auto look = extent > 0. ? fitted(0., extent, width) : Look{};
    look.perSecond = std::clamp(look.perSecond, Look{}.perSecond, 480.);
    look.scroll = -lead / look.perSecond;
    return look;
}
// Moved no more than it takes for `at` to show, `margin` pixels clear of the edges.
inline double showing(const Look& look, double at, double width, double margin) {
    margin = (std::min)(margin, width * .25);
    const double x = look.x(at);
    double scroll = look.scroll;
    if (x < margin) scroll = at - margin / look.perSecond;
    else if (x > width - margin) scroll = at - (width - margin) / look.perSecond;
    return (std::max)(scroll, (std::min)(look.scroll, -lead / look.perSecond));
}
// Whether the playhead has left the part of the view it is followed in, and the view that has it near the left again.
inline bool strayed(const Look& look, double playhead, double width) {
    const double x = look.x(playhead);
    return x < -.5 || x > width * .92;
}
inline double caughtUp(const Look& look, double playhead, double width) { return (std::max)(playhead - width * .15 / look.perSecond, -lead / look.perSecond); }

// The view as drawn, on its way to where it is wanted: a zoom or a jump takes about a tenth of a second, which the eye can
// follow. Its left edge and its seconds a pixel go in step, so whatever stands still in both views stands still between.
class Sight {
public:
    const Look& now() const { return now_; }
    const Look& going() const { return to_; }
    bool moving() const { return moving_; }
    void set(const Look& look) {
        now_ = to_ = look;
        moving_ = false;
    }
    void go(const Look& look) {
        to_ = look;
        moving_ = true;
    }
    // Moved on by hand while it may still be on its way.
    void along(double seconds) {
        now_.scroll += seconds;
        to_.scroll += seconds;
    }
    void step(double seconds) {
        if (!moving_) return;
        const double share = 1. - std::exp(-(std::max)(seconds, 0.) / .035);
        now_.scroll += (to_.scroll - now_.scroll) * share;
        now_.perSecond = 1. / (1. / now_.perSecond + (1. / to_.perSecond - 1. / now_.perSecond) * share);
        // Near enough that nobody sees the rest.
        if (std::fabs(to_.scroll - now_.scroll) * to_.perSecond < .3 && std::fabs(to_.perSecond / now_.perSecond - 1.) < 5e-4) set(to_);
    }

private:
    Look now_, to_;
    bool moving_ = false;
};

// ---- The overview -----------------------------------------------------------------------------------------------------

// The whole scene in one strip, with the part in view as a box: taken by its middle it moves the view, by an end it lets
// in more or less of the scene.
struct Overview {
    double left = 0., width = 1., extent = 1.;  // drawn from here, so wide, for so many seconds
    double x(double seconds) const { return left + std::clamp(seconds / extent, 0., 1.) * width; }
    double seconds(double x) const { return std::clamp((x - left) / width, 0., 1.) * extent; }
};
// The view with its left or right edge, or both, moved by so many seconds from how it was.
inline Look pulled(const Look& was, timedrag::Part part, double seconds, double extent, double width) {
    double from = was.scroll, to = was.seconds(width);
    if (part != timedrag::Part::end) from += seconds;
    if (part != timedrag::Part::start) to += seconds;
    if (part == timedrag::Part::whole) return {was.perSecond, kept(from, was.perSecond, extent, width)};
    const double least = width / closest, most = width / furthest(extent, width);
    if (part == timedrag::Part::start) from = std::clamp(from, to - most, to - least);
    else to = std::clamp(to, from + least, from + most);
    Look look;
    look.perSecond = width / (to - from);
    look.scroll = (std::max)(from, -lead / look.perSecond);
    return look;
}

// ---- The playhead from the keyboard -----------------------------------------------------------------------------------

// A step: a tenth of a second, or a frame while times show as frames. `fine` is a tenth of that.
inline double keyStep(timedrag::Unit unit, bool fine) { return (unit.frames > 0 ? 1. / unit.frames : .1) * (fine ? .1 : 1.); }
// One step on (`way` 1) or back (-1), or ten of them. From between two steps the next one is the nearest that way;
// as near to a step as a float leaves it is on it.
inline double stepped(double at, int way, timedrag::Unit unit, bool ten, bool fine, double last) {
    const double step = keyStep(unit, fine), places = at / step;
    const double to = ten ? std::round(places) + way * 10. : way > 0 ? std::floor(places + .05) + 1. : std::ceil(places - .05) - 1.;
    return std::clamp(to * step, 0., (std::max)(0., last));
}
// The next place something begins or ends, that way; the start or `last` when there is none.
inline double nextStop(const std::vector<double>& stops, double at, int way, double last) {
    double found = way > 0 ? (std::max)(0., last) : 0.;
    for (const double stop : stops) {
        if (stop < 0. || stop > last) continue;
        if (way > 0 ? stop > at + 1e-3 && stop < found : stop < at - 1e-3 && stop > found) found = stop;
    }
    return found;
}

}
