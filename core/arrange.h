#pragma once

// How the Studio lays blocks out and what it draws on them: blocks that overlap go on rows of their own; what a clip does
// at its start and its end, which roleAt (core/timeline.cpp) plays by and nothing showed; where its file comes round or
// runs out; and where the small handles on a block go, clear of each other and of the ends it is trimmed by. No window in
// here, so the tests (tests/arrange_tests.cpp) can hold every rule drawn against what is played.

#include "pack.h"
#include "timedrag.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace faps::arrange {

// ---- Rows -------------------------------------------------------------------------------------------------------------

struct Rows {
    std::vector<std::size_t> of;  // by block: its row, from 0
    std::size_t count = 1;        // how many there are; never none, as a lane shows even while it is empty
};
// Every block, given by its start and length, goes on the first row that is free where it begins, so no two on a row
// overlap and every one of them can be seen and taken hold of. Of two that begin together the longer has the upper row.
inline Rows rowsFor(const std::vector<std::pair<float, float>>& startsAndLengths) {
    Rows rows;
    rows.of.resize(startsAndLengths.size());
    std::vector<float> ends;
    for (const auto i : timedrag::layered(startsAndLengths)) {
        const auto [start, length] = startsAndLengths[i];
        std::size_t row = 0;
        // Times are kept to four decimals: less than a thousandth over is not an overlap.
        while (row < ends.size() && ends[row] > start + 1e-3f) ++row;
        if (row == ends.size()) ends.push_back(0.f);
        ends[row] = start + length;
        rows.of[i] = row;
    }
    rows.count = (std::max)(std::size_t{1}, ends.size());
    return rows;
}

// ---- What a clip does at its ends -------------------------------------------------------------------------------------

constexpr float meeting = .02f;    // clips no further apart than this meet (roleAt)
constexpr float smallGap = .25f;   // a gap no wider than this is likely not meant
constexpr float overlapping = meeting;  // over by no more than this they meet too: the later one's own blend (roleAt)

// What the timeline knows of a clip's animation.
struct Source {
    bool there = false;    // its file could be read; one that could not plays nothing
    bool overlay = false;  // it lies over the character's other animation
    double length = 0.;    // seconds
};

enum class Ease {
    cut,    // at once, with no blend
    game,   // from the game's own pose, or back to it, over its own blend (an overlay: from what is under it, or back)
    clip,   // over from the clip it meets: over the later one's Blend in, the earlier one's Blend out not being used
    cross,  // over the overlap with another clip, neither one's own blend being used
    round,  // not at all while its stage, or the whole pack, goes round: it carries on from there
};
// How a clip comes, or how it goes.
struct ClipEnd {
    Ease ease = Ease::cut;
    std::size_t other = 0;       // the clip it meets or overlaps, by its place in the pack
    float from = 0.f, to = 0.f;  // over these seconds of the timeline
    // Whether its own number is what counts, once at least.
    bool own() const { return ease == Ease::game || ease == Ease::round; }
};
inline float eased(float from, float to, float time) {
    const float t = to > from ? std::clamp((time - from) / (to - from), 0.f, 1.f) : 1.f;
    return t * t * (3.f - 2.f * t);
}
// A part of a clip over which one rule holds of how far it is in.
struct Share {
    float since = 0.f, until = 0.f;
    enum class By { full, none, coming, going } by = By::full;
    float from = 0.f, to = 0.f;  // it comes, or goes, over these
};
struct ClipRules {
    ClipEnd in, out;
    // The clip after a small gap, over which the body starts back to the game's pose; `gap` 0 when there is none.
    float gap = 0.f;
    std::size_t after = 0;
    float heldFrom = 0.f;       // from here it holds its last pose, its file having run out; its end when it does not
    std::vector<Share> shares;  // the least of those that hold at a moment is how far in it is
    float weightAt(float time) const {
        float weight = 1.f;
        for (const auto& share : shares) {
            if (time < share.since || time >= share.until) continue;
            const float curve = eased(share.from, share.to, time);
            weight = (std::min)(weight, share.by == Share::By::none ? 0.f : share.by == Share::By::coming ? curve : share.by == Share::By::going ? 1.f - curve : 1.f);
        }
        return weight;
    }
};

inline float endOf(const Clip& clip) { return clip.start + clip.length; }

// `finish`: where the pack ends (Pack::duration); `sources`: every clip's animation, by its place in the pack.
inline ClipRules rulesOf(const Pack& pack, std::size_t index, float finish, const std::vector<Source>& sources) {
    using By = Share::By;
    const auto& clip = pack.clips[index];
    const auto& source = sources[index];
    const float start = clip.start, end = endOf(clip);
    ClipRules rules;
    rules.heldFrom = end;
    if (!source.there) return rules;
    if (!clip.loop && source.length > 0.) {
        const double runsOut = start + (source.length - clip.in) / (std::max)(double(clip.speed), 1e-6);
        if (runsOut < end - meeting) rules.heldFrom = static_cast<float>((std::max)(double(start), runsOut));
    }
    const auto curve = [](Ease ease, std::size_t other, float from, float to) { return ClipEnd{to > from ? ease : Ease::cut, other, from, to}; };
    rules.in = curve(Ease::game, index, start, start + clip.blendIn);
    rules.out = curve(pack.repeat && end >= finish ? Ease::round : Ease::game, index, end - clip.blendOut, end);
    if (source.overlay) {
        // It fades by its own blends whatever is beside it.
        if (rules.in.own()) rules.shares.push_back({start, end, By::coming, rules.in.from, rules.in.to});
        if (rules.out.own()) rules.shares.push_back({start, end, By::going, rules.out.from, rules.out.to});
        return rules;
    }

    struct Other {
        std::size_t at;
        float start, end;
        bool later;  // it begins on this one; the others were there before it
    };
    std::vector<Other> others;  // those it overlaps, if only by a hair
    std::size_t before = index, next = index, follower = index;
    float nearest = smallGap + 1.f, covered = end;
    for (std::size_t i = 0; i < pack.clips.size(); ++i) {
        const auto& other = pack.clips[i];
        if (i == index || other.role != clip.role || !sources[i].there || sources[i].overlay) continue;
        const float from = other.start, to = endOf(other);
        const bool later = from > start || (from == start && i > index);
        if (from < end && to > start) others.push_back({i, from, to, later});
        // Of several it meets, the first in the pack is the one that counts.
        if (from < start && to >= start - meeting && before == index) before = i;
        if (from > start && from <= end + meeting && to >= end - meeting && next == index) next = i;
        if (from <= end + meeting) covered = (std::max)(covered, to);
        else if (from - end < nearest) {
            nearest = from - end;
            follower = i;
        }
    }
    const auto place = [&](std::size_t i) { return pack.clips[i].start; };
    const bool carried = before != index;  // it takes over from another, and never from the game's pose
    if (carried) rules.in = curve(Ease::clip, before, start, start + clip.blendIn);
    if (next != index) rules.out = place(next) >= end - overlapping ? curve(Ease::clip, next, place(next), place(next) + pack.clips[next].blendIn) : ClipEnd{Ease::cut, next, end, end};
    else
        for (const auto& stage : pack.sections)
            if (rules.out.ease == Ease::game && stage.mode == Section::Mode::loop && std::fabs(end - stage.end) < meeting) rules.out.ease = Ease::round;
    // How it comes and goes by itself. Taking over from the one before is all that counts until that is done.
    const ClipEnd comes = rules.in, goes = rules.out;
    const bool overlapped = carried && endOf(pack.clips[before]) > start + overlapping;  // it has come over already, then
    const float ready = carried && !overlapped ? start + clip.blendIn : start;
    // From one moment where a clip begins or ends to the next, the two that began last are played, and cross over their
    // overlap; one that is there by itself goes by its own blends.
    std::vector<float> moments{start, end};
    for (const auto& other : others)
        for (const float moment : {other.start, other.end})
            if (moment > start && moment < end) moments.push_back(moment);
    std::sort(moments.begin(), moments.end());
    for (std::size_t m = 0; m + 1 < moments.size(); ++m) {
        const float since = moments[m], until = moments[m + 1], middle = (since + until) * .5f;
        if (until <= since) continue;
        const Other *over = nullptr, *under = nullptr;
        int later = 0;
        // Where one runs a hair into another that begins on it, only the one that begins is played, and it alone takes over
        // from the other there.
        const auto takenOver = [&](std::size_t at, float itsStart, float itsEnd) {
            const auto by = [&](std::size_t i, float from) { return i != at && (from > itsStart || (from == itsStart && i > at)) && itsEnd - from <= overlapping; };
            return by(index, start) || std::any_of(others.begin(), others.end(), [&](const Other& o) { return middle >= o.start && middle <= o.end && by(o.at, o.start); });
        };
        const bool taken = takenOver(index, start, end);
        for (const auto& other : others) {
            if (middle < other.start || middle > other.end || takenOver(other.at, other.start, other.end)) continue;
            if (taken) {
                ++later;
                over = &other;
            } else if (other.later) {
                ++later;
                over = &other;
            } else if (!under || other.start >= under->start) under = &other;
        }
        if (taken) {
            // It goes on under the one that begins if that takes over from it: from the first in the pack that it meets.
            const auto& heir = pack.clips[over ? over->at : index];
            std::size_t from = 0;
            while (from < index && !(pack.clips[from].role == clip.role && sources[from].there && !sources[from].overlay && pack.clips[from].start < heir.start &&
                                     endOf(pack.clips[from]) >= heir.start - meeting)) ++from;
            if (later == 1 && from == index && start < heir.start && end - heir.start <= meeting && heir.blendIn > 0.f)
                rules.shares.push_back({since, until, By::going, heir.start, heir.start + heir.blendIn});
            else rules.shares.push_back({since, until, By::none});
        } else if (later > 1) rules.shares.push_back({since, until, By::none});
        else if (over) {
            rules.shares.push_back({since, until, By::going, over->start, end});
            if (until >= end) rules.out = curve(Ease::cross, over->at, over->start, end);
        } else if (under) {
            rules.shares.push_back({since, until, By::coming, start, under->end});
            if (since <= start) rules.in = curve(Ease::cross, under->at, start, (std::min)(under->end, end));
            if (until >= end) rules.out = {Ease::cut, under->at, end, end};
        } else {
            if (comes.ease != Ease::cut && !overlapped) rules.shares.push_back({since, until, By::coming, comes.from, comes.to});
            if (goes.own() && until > ready) rules.shares.push_back({(std::max)(since, ready), until, By::going, goes.from, goes.to});
        }
    }
    // Nothing else of theirs plays in a gap, or it would be none.
    if (follower != index && nearest <= smallGap && covered <= end + meeting) {
        rules.gap = nearest;
        rules.after = follower;
    }
    return rules;
}

// Where on the timeline a looping block's file comes round.
inline timedrag::Rounds roundsOf(float start, float in, float speed, double length) {
    if (length <= 1e-3 || speed <= 0.f) return {};
    return {start + (length - std::fmod(double(in), length)) / speed, length / speed};
}
// How often a looping block of this length plays its file.
inline double timesRound(float length, float speed, double file) { return file > 1e-3 ? double(length) * speed / file : 0.; }

// Where a clip's loop blend shows: each time its file comes round, and at the start of a looping stage (or of a pack that
// loops) that it reaches across from end to end. Those between `from` and `to`.
struct Seam {
    float at = 0.f;
    float most = 1.f;  // it takes no longer than this, whatever its number: a quarter of a time round
};
inline std::vector<Seam> seamsOf(const Pack& pack, const Clip& clip, float finish, const Source& source, float from, float to) {
    std::vector<Seam> seams;
    if (!source.there) return seams;
    const float end = endOf(clip);
    const auto spans = [&](float first, float last) { return clip.start <= first + 1e-4f && end >= last - 1e-4f; };
    for (const auto& stage : pack.sections)
        if (stage.mode == Section::Mode::loop && spans(stage.start, stage.end) && stage.start >= from && stage.start <= to) seams.push_back({stage.start, (stage.end - stage.start) * .25f});
    if (pack.repeat && finish > 0.f && spans(0.f, finish) && from <= 0.f && (pack.sections.empty() || pack.sections.front().mode != Section::Mode::loop))
        seams.push_back({0.f, finish * .25f});
    if (const auto rounds = roundsOf(clip.start, clip.in, clip.speed, source.length); clip.loop && rounds.every > 0.) {
        const double first = rounds.first + (std::max)(0., std::ceil((from - rounds.first) / rounds.every)) * rounds.every;
        // Seen from so far off that they run together, they say nothing.
        for (double at = first; at < end - 1e-3 && at <= to && seams.size() < 512; at += rounds.every) seams.push_back({static_cast<float>(at), static_cast<float>(rounds.every * .25)});
    }
    return seams;
}

// ---- Past the scene's end ---------------------------------------------------------------------------------------------

// How much of a block lies past the end of the scene, where nothing plays: a hold, something carried or a looping sound
// does not make the scene any longer.
inline float pastEnd(float start, float length, float finish) { return std::clamp(start + length - finish, 0.f, length); }

// ---- The handles on a block -------------------------------------------------------------------------------------------

// Which of them it has, and where the round ones would sit, in pixels.
struct Handles {
    bool blendIn = false, blendOut = false, loopBlend = false, slip = false, stretch = false;
    double blendInAt = 0., blendOutAt = 0., loopBlendAt = 0.;
};
struct Grip {
    timedrag::Part part = timedrag::Part::whole;
    double from = 0., to = 0.;  // its box, across; it sits in the middle of it
    bool top = true;            // along the block's top edge, or its bottom edge
};
constexpr double gripWide = 12., slipWide = 26., stretchWide = 16.;  // pixels at interface size 100%
constexpr double gripTall = 11.;
// The blends sit along the top where they end and begin, what of its file it plays and how fast in the lower right corner,
// all of them inside the strips at both ends that trim it. The rest of the block is there to be moved by, and all of one
// too narrow for them. `x0` and `x1` are the block, `left` and `right` the view.
inline std::vector<Grip> gripsOf(double x0, double x1, double left, double right, double scale, double handle, const Handles& has) {
    std::vector<Grip> grips;
    const double from = x0 + handle, to = x1 - handle;  // between the ends
    const double wide = gripWide * scale;
    if (to - from < wide * 2. + 8. * scale) return grips;
    const auto shows = [&](double a, double b) { return a >= left - 1e-6 && b <= right + 1e-6; };
    double in = std::clamp(has.blendInAt - wide * .5, from, to - wide), out = std::clamp(has.blendOutAt - wide * .5, from, to - wide);
    if (has.blendIn && has.blendOut && out < in + wide) {
        // Where they would lie over each other they stand side by side, the one that comes in first.
        const double middle = std::clamp((in + out + wide) * .5, from + wide, to - wide);
        in = middle - wide;
        out = middle;
    }
    if (has.blendIn && shows(in, in + wide)) grips.push_back({timedrag::Part::blendIn, in, in + wide, true});
    if (has.blendOut && shows(out, out + wide)) grips.push_back({timedrag::Part::blendOut, out, out + wide, true});
    if (has.loopBlend) {
        // Beside the others where they are in its way, and not at all where there is no room for it.
        double at = std::clamp(has.loopBlendAt - wide * .5, from, to - wide);
        for (int tries = 0; tries < 2; ++tries)
            for (const auto& grip : grips)
                if (grip.part != timedrag::Part::loopBlend && at < grip.to && at + wide > grip.from) at = grip.to;
        bool clear = at + wide <= to;
        for (const auto& grip : grips) clear = clear && (at >= grip.to || at + wide <= grip.from);
        if (clear && shows(at, at + wide)) grips.push_back({timedrag::Part::loopBlend, at, at + wide, true});
    }
    // Along the bottom from the right end, or from the view's edge while that end is out of sight.
    double at = (std::min)(to, right);
    if (has.stretch && at == to && to - from >= (stretchWide + 28.) * scale && shows(to - stretchWide * scale, to)) {
        grips.push_back({timedrag::Part::stretch, to - stretchWide * scale, to, false});
        at = to - (stretchWide + 3.) * scale;
    }
    if (has.slip && at - (std::max)(from, left) >= (slipWide + 28.) * scale) grips.push_back({timedrag::Part::slip, at - slipWide * scale, at, false});
    return grips;
}

}
