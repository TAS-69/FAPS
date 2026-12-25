#pragma once

// What the Studio does to several blocks at once: moved together, moved with all that follows them, taken along by a
// stage's end; nudged from the keyboard; copied, pasted, split and taken out. Worked out on a pack alone, as
// core/timedrag.h is on numbers, so the tests (tests/edits_tests.cpp) can try every case and hold a split block against
// what is played.
//
// Whatever moves is worked out from how it was when the button went down, never from the frame before, as in a drag:
// taken back to where it began, all of it is what it was to the last bit.

#include "arrange.h"
#include "lang.h"
#include "motion.h"
#include "pack.h"
#include "timedrag.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace faps::edits {

// ---- What there is on the timeline ------------------------------------------------------------------------------------

enum class Kind { none, clip, sound, event, section, role, lock, face, camera, shot, object, effect };
// One thing of a pack, by its place in its list.
struct Ref {
    Kind kind = Kind::none;
    std::size_t index = 0;
};
inline bool operator==(const Ref& a, const Ref& b) { return a.kind == b.kind && a.index == b.index; }
inline bool operator<(const Ref& a, const Ref& b) { return a.kind != b.kind ? a.kind < b.kind : a.index < b.index; }
constexpr std::size_t nowhere = static_cast<std::size_t>(-1);

constexpr Kind blockKinds[]{Kind::clip, Kind::sound, Kind::event, Kind::lock, Kind::face, Kind::camera, Kind::shot, Kind::object, Kind::effect};
// Whether it is a block of the lanes. The stages and the characters are what the blocks are laid out by: they are
// selected, and taken away, by themselves.
constexpr bool isBlock(Kind kind) { return kind != Kind::none && kind != Kind::section && kind != Kind::role; }

// Gives `use` the list a kind of block is kept in.
template<class P, class Use> void listOf(P& d, Kind kind, const Use& use) {
    switch (kind) {
    case Kind::clip: use(d.clips); break;
    case Kind::sound: use(d.sounds); break;
    case Kind::event: use(d.events); break;
    case Kind::lock: use(d.locks); break;
    case Kind::face: use(d.expressions); break;
    case Kind::camera: use(d.cameras); break;
    case Kind::shot: use(d.shots); break;
    case Kind::object: use(d.attachments); break;
    case Kind::effect: use(d.effects); break;
    default: break;
    }
}
inline std::size_t countOf(const Pack& d, Kind kind) {
    if (kind == Kind::section) return d.sections.size();
    if (kind == Kind::role) return d.roles.size();
    std::size_t count = 0;
    listOf(d, kind, [&](const auto& list) { count = list.size(); });
    return count;
}
// As many of a kind as a pack can hold: what is past that is left out when its file is read (core/pack.cpp).
constexpr std::size_t mostOf(Kind kind) {
    switch (kind) {
    case Kind::lock: return 1024;
    case Kind::face: return 2048;
    case Kind::camera: return 64;
    case Kind::shot: return 256;
    case Kind::object: case Kind::effect: return 512;
    default: return 4096;
    }
}
constexpr const char* manyOf(Kind kind) {
    switch (kind) {
    // Translators: these stand in "A pack can hold {n} {what} at most, and this would be more."
    case Kind::clip: return TR_MARK("animations");
    case Kind::sound: return TR_MARK("sounds");
    case Kind::event: return TR_MARK("actions");
    case Kind::lock: return TR_MARK("locks");
    case Kind::face: return TR_MARK("expressions");
    case Kind::camera: return TR_MARK("MMD cameras");
    case Kind::shot: return TR_MARK("shots");
    case Kind::object: return TR_MARK("objects");
    default: return TR_MARK("effects");
    }
}
constexpr float leastOf(Kind kind) { return kind == Kind::sound ? timedrag::leastSound : timedrag::leastBlock; }

// A block's place, as the pack has it.
struct Block {
    Ref what;
    timedrag::Times times;  // its start, length, place in its file and speed; its blends are nobody's business here
    int role = -1;          // whose lane it is on: a clip's or an expression's
    bool moment = false;    // an action: it has no length
    bool fixed = false;     // an action that waits for a stage's button: it is wherever that stage ends
    double end() const { return static_cast<double>(times.start) + times.length; }
};
inline bool waits(const Pack& d, const Event& event) { return event.section >= 0 && event.section < static_cast<int>(d.sections.size()); }
// False for what is not there.
inline bool blockOf(const Pack& d, Ref what, Block& out) {
    out = {};
    out.what = what;
    if (!isBlock(what.kind) || what.index >= countOf(d, what.kind)) return false;
    const auto i = what.index;
    if (what.kind == Kind::event) {
        const auto& event = d.events[i];
        out.moment = true;
        out.fixed = waits(d, event);
        out.times.start = out.fixed ? d.sections[static_cast<std::size_t>(event.section)].end : event.time;
        return true;
    }
    const auto span = [&](const auto& x) { out.times.start = x.start, out.times.length = x.length; };
    switch (what.kind) {
    case Kind::clip:
        span(d.clips[i]);
        out.times.in = d.clips[i].in;
        out.times.speed = d.clips[i].speed;
        out.role = d.clips[i].role;
        break;
    case Kind::sound: span(d.sounds[i]); out.times.in = d.sounds[i].in; break;
    case Kind::camera: span(d.cameras[i]); out.times.in = d.cameras[i].in; break;
    case Kind::face: span(d.expressions[i]); out.role = d.expressions[i].role; break;
    case Kind::shot: span(d.shots[i]); break;
    case Kind::object: span(d.attachments[i]); break;
    case Kind::effect: span(d.effects[i]); break;
    default: span(d.locks[i]); break;
    }
    return true;
}
inline void put(Pack& d, const Block& block) {
    const auto i = block.what.index;
    if (block.fixed || i >= countOf(d, block.what.kind)) return;
    const auto span = [&](auto& x) { x.start = block.times.start, x.length = block.times.length; };
    switch (block.what.kind) {
    case Kind::event: d.events[i].time = block.times.start; break;
    case Kind::clip:
        span(d.clips[i]);
        d.clips[i].in = block.times.in;
        d.clips[i].role = block.role;
        break;
    case Kind::sound: span(d.sounds[i]); d.sounds[i].in = block.times.in; break;
    case Kind::camera: span(d.cameras[i]); d.cameras[i].in = block.times.in; break;
    case Kind::face: span(d.expressions[i]); d.expressions[i].role = block.role; break;
    case Kind::shot: span(d.shots[i]); break;
    case Kind::object: span(d.attachments[i]); break;
    case Kind::effect: span(d.effects[i]); break;
    case Kind::lock: span(d.locks[i]); break;
    default: break;
    }
}
inline std::vector<Block> blocksOf(const Pack& d) {
    std::vector<Block> all;
    Block block;
    for (const auto kind : blockKinds)
        for (std::size_t i = 0, count = countOf(d, kind); i < count; ++i)
            if (blockOf(d, {kind, i}, block)) all.push_back(block);
    return all;
}

// ---- What moves along -------------------------------------------------------------------------------------------------

// How a block goes along with something else that is moved: all of it, or only its end or its start.
enum class Goes { whole, start, end };
struct Along {
    Block from;             // as the button went down
    Goes goes = Goes::whole;
    bool onward = false;    // Goes::start: it plays on from the block before it, and goes on doing so
    double plays = 0.;      // for that, how long its file is when it goes round and round; 0 when it does not
};
struct Plan {
    std::vector<Along> blocks;
    std::size_t stages = nowhere;  // from this stage on, the stages' ends go along
    // How far it may all go either way, and the block that allows no more, where it is one that can be no shorter.
    double least = -std::numeric_limits<double>::infinity(), most = std::numeric_limits<double>::infinity();
    Ref stopsBack, stopsOn;
    void noEarlier(double limit, Ref block = {}) { if (limit > least) least = limit, stopsBack = block; }
    void noLater(double limit, Ref block = {}) { if (limit < most) most = limit, stopsOn = block; }
    bool has(Ref what) const { return std::any_of(blocks.begin(), blocks.end(), [&](const Along& a) { return a.from.what == what; }); }
};
constexpr double touching = arrange::meeting;  // nearer to each other than this, two things begin or end together

// Where a block has gone, when what it goes along with has gone `change` seconds.
inline Block moved(const Along& along, double change) {
    Block to = along.from;
    if (change == 0.) return to;
    const double least = leastOf(to.what.kind), start = to.times.start, end = to.end();
    switch (along.goes) {
    case Goes::whole:
        to.times.start = static_cast<float>((std::max)(0., start + change));
        // Against the scene's start it is cut short instead, and its end still goes along.
        if (!to.moment && start + change < 0.) to.times.length = static_cast<float>((std::max)(least, end + change));
        break;
    case Goes::end: to.times.length = static_cast<float>((std::max)(least, to.times.length + change)); break;
    case Goes::start: {
        const double at = std::clamp(start + change, 0., (std::max)(0., end - least));
        to.times.start = static_cast<float>(at);
        to.times.length = static_cast<float>((std::max)(least, end - at));
        if (along.onward) {
            double in = to.times.in + (at - start) * to.times.speed;
            if (in < 0. && along.plays > 0.) in += std::ceil(-in / along.plays) * along.plays;
            to.times.in = static_cast<float>((std::max)(0., in));
        }
        break;
    }
    }
    return to;
}
// The stages from how they were: `one`'s end moved by `change`, and every end from `from` on.
inline void moveStages(Pack& d, const std::vector<Section>& was, std::size_t one, std::size_t from, double change) {
    for (std::size_t i = 0; i < d.sections.size() && i < was.size(); ++i) {
        d.sections[i].start = was[i].start;
        d.sections[i].end = change != 0. && (i == one || i >= from) ? static_cast<float>(static_cast<double>(was[i].end) + change) : was[i].end;
        if (change != 0. && i && (i - 1 == one || i - 1 >= from)) d.sections[i].start = d.sections[i - 1].end;
    }
}

// No further than any of them can go whole.
inline void withinTheTimeline(Plan& plan, const Block& block) {
    plan.noEarlier(-static_cast<double>(block.times.start));
    plan.noLater((std::max)(0., timedrag::lastSecond - block.end()));
}
// Nor further than leaves one that goes along by one end long enough to be a block. Cut off there it would stay behind
// while the rest goes on, and lie across the join, or in another stage than the one it was made for.
inline void withinItsLength(Plan& plan, const Along& along) {
    const double spare = (std::max)(0., static_cast<double>(along.from.times.length) - leastOf(along.from.what.kind));
    if (along.goes == Goes::end) plan.noEarlier(-spare, along.from.what);
    if (along.goes == Goes::start) {
        plan.noLater(spare, along.from.what);
        plan.noEarlier((std::min)(0., along.from.times.length - timedrag::lastSecond));  // nor longer than a pack takes
    }
}
// Several blocks moved together. Actions that wait for a stage's button stay where that button is.
inline Plan together(const Pack& d, const std::vector<Ref>& what) {
    Plan plan;
    Block block;
    for (const auto& one : what)
        if (blockOf(d, one, block) && !block.fixed && !plan.has(one)) {
            plan.blocks.push_back({block});
            withinTheTimeline(plan, block);
        }
    return plan;
}

// The file a block plays, how fast and whether round and round; empty for one that has none.
struct Playing {
    std::string file;
    float speed = 1.f;
    bool loop = false;
};
inline Playing playing(const Pack& d, Ref what) {
    if (what.kind == Kind::clip) return {d.clips[what.index].motion, d.clips[what.index].speed, d.clips[what.index].loop};
    if (what.kind == Kind::sound) return {d.sounds[what.index].file, 1.f, d.sounds[what.index].loop};
    if (what.kind == Kind::camera) return {d.cameras[what.index].file};
    return {};
}
// What the Studio knows of the file a block plays.
struct File {
    double length = 0.;    // in its own seconds; 0 when that is not known
    bool overlay = false;  // it lies over the character's other animation, and comes and goes by its own blends
};
using Files = std::function<File(Ref)>;

// What goes along with a stage's end that is moved: the blocks that begin or end on it. One that reaches from there to
// another stage's end, or to where another block of its lane is, fills that room and goes on filling it: only the end
// that is on the join moves. Anything else goes along whole, and stays as long as it is.
//
// What begins on the join goes on beginning at the same place in its file: most stages have an animation of their own,
// played from its start, and the join put back a second time must bring back just that. Only a block that plays on from
// the one before it, as the halves of one that was split do, still plays on after: nothing is skipped or heard twice.
inline Plan carriedBy(const Pack& d, std::size_t stage, const Files& files = {}) {
    Plan plan;
    if (stage >= d.sections.size()) return plan;
    const double join = d.sections[stage].end;
    const auto all = blocksOf(d);
    const auto near_ = [](double a, double b) { return std::fabs(a - b) <= touching; };
    const auto stands = [&](const Block& mine, double at) {
        if (at <= touching) return true;
        for (const auto& x : d.sections) if (near_(x.end, at)) return true;
        if (mine.what.kind != Kind::clip && mine.what.kind != Kind::camera && mine.what.kind != Kind::shot) return false;
        return std::any_of(all.begin(), all.end(), [&](const Block& other) {
            return other.what.kind == mine.what.kind && other.role == mine.role && !(other.what == mine.what) && other.times.start <= at + touching && other.end() >= at - touching;
        });
    };
    const auto goes = [&](const Block& block) {
        const bool begins = near_(block.times.start, join), ends = near_(block.end(), join);
        if (block.moment || begins == ends) return Goes::whole;  // a moment, or one too short to have two ends
        return ends ? stands(block, block.times.start) ? Goes::end : Goes::whole : stands(block, block.end()) ? Goes::start : Goes::whole;
    };
    for (const auto& block : all) {
        if (block.fixed || (!near_(block.times.start, join) && (block.moment || !near_(block.end(), join)))) continue;
        Along along{block, goes(block)};
        if (along.goes == Goes::start) {
            const auto mine = playing(d, block.what);
            const double long_ = files && !mine.file.empty() ? files(block.what).length : 0.;
            if (!mine.file.empty())
                for (const auto& before : all) {
                    // One that is moved whole ends at the same place in its file as before, and nothing is left out between them.
                    if (before.what.kind != block.what.kind || before.role != block.role || !near_(before.end(), join) || before.what == block.what || goes(before) != Goes::end) continue;
                    const auto theirs = playing(d, before.what);
                    if (theirs.file != mine.file || theirs.speed != mine.speed) continue;
                    double off = before.times.in + static_cast<double>(before.times.length) * theirs.speed - block.times.in;
                    if (theirs.loop && long_ > 0.) off -= std::round(off / long_) * long_;
                    along.onward |= std::fabs(off) <= .05;
                }
            along.plays = mine.loop ? long_ : 0.;
        }
        // Moved whole, it meets the scene's start by being cut short (moved), but nothing goes past the timeline's end.
        if (along.goes == Goes::whole) plan.noLater((std::max)(0., timedrag::lastSecond - block.end()));
        withinItsLength(plan, along);
        plan.blocks.push_back(along);
    }
    return plan;
}

// All that follows a moment, moved along with what is held: every block that begins there or later, on every lane, and
// every stage that ends there or later, with the blocks that end on it. `with` is what already goes along.
inline Plan following(const Pack& d, double from, const std::vector<Ref>& held, Plan with = {}) {
    for (std::size_t i = 0; i < d.sections.size() && with.stages == nowhere; ++i)
        if (d.sections[i].end >= from - touching) with.stages = i;
    if (with.stages != nowhere) {
        // A stage may be shortened, but not away; those after it only move.
        const auto& first = d.sections[with.stages];
        with.noEarlier((std::min)(0., static_cast<double>(first.start) + timedrag::leastStage - first.end));
        with.noLater((std::max)(0., timedrag::lastSecond - d.sections.back().end));
    }
    for (const auto& block : blocksOf(d)) {
        if (block.fixed || std::find(held.begin(), held.end(), block.what) != held.end() || with.has(block.what)) continue;
        if (block.times.start >= from - touching) {
            with.blocks.push_back({block});
            withinTheTimeline(with, block);
            continue;
        }
        for (std::size_t i = with.stages; i < d.sections.size(); ++i)
            if (!block.moment && std::fabs(d.sections[i].end - block.end()) <= touching) {
                with.blocks.push_back({block, Goes::end});
                withinItsLength(with, with.blocks.back());
                break;
            }
    }
    return with;
}
// The same of a stage's end that is held: what begins on it follows it whole, and what ends on it goes along as ever.
inline Plan followingStage(const Pack& d, std::size_t stage, const Files& files = {}) {
    auto with = carriedBy(d, stage, files);
    with.blocks.erase(std::remove_if(with.blocks.begin(), with.blocks.end(), [&](const Along& a) { return a.from.times.start >= d.sections[stage].end - touching; }), with.blocks.end());
    with.stages = stage;
    return following(d, d.sections[stage].end, {}, std::move(with));
}

// Where an arrow key takes something from `at`: the steps a drag lands on, a hundredth of a second or a frame, ten of
// them, or a tenth of one. From between two steps the first is the nearest that way.
inline double nudged(double at, int way, timedrag::Unit unit, bool ten, bool fine) {
    const double steps = timedrag::stepsPerSecond(unit, fine, true), places = at * steps;
    const double to = ten ? std::round(places) + way * 10. : way > 0 ? std::floor(places + .05) + 1. : std::ceil(places - .05) - 1.;
    return to / steps;
}

// ---- Taken out, copied and pasted -------------------------------------------------------------------------------------

inline void remove(Pack& d, std::vector<Ref> what) {
    // From the last of each list, so the places of the others stay right.
    std::sort(what.begin(), what.end());
    what.erase(std::unique(what.begin(), what.end()), what.end());
    for (auto one = what.rbegin(); one != what.rend(); ++one)
        listOf(d, one->kind, [&](auto& list) { if (one->index < list.size()) list.erase(list.begin() + static_cast<std::ptrdiff_t>(one->index)); });
}

// The action that cuts to a camera shot calls it by its name, or by its number from 1: the shot it means, as the game
// looks for it (findShot, game/stage.cpp), or nowhere.
inline bool callsShot(const Event& event) { return event.action == "camera.shot"; }
inline std::size_t shotCalled(const std::vector<Shot>& shots, const std::string& wanted) {
    if (wanted.empty()) return nowhere;
    for (std::size_t i = 0; i < shots.size(); ++i) if (_stricmp(shots[i].name.c_str(), wanted.c_str()) == 0) return i;
    char* end = nullptr;
    const long number = std::strtol(wanted.c_str(), &end, 10);
    return end && *end == 0 && number >= 1 && number <= static_cast<long>(shots.size()) ? static_cast<std::size_t>(number - 1) : nowhere;
}

// Blocks taken from a pack, to be put into this one or another: where they were, and the characters they belong to.
struct Piece {
    Pack blocks;            // the blocks alone, at the times they had, and all the characters of the pack they came from
    double from = 0., to = 0.;  // from the first of them to the last
    std::size_t count = 0;
    // The actions among them that call a camera shot, by their places among them, and which one they meant there: one that
    // was copied with them, by its place, or `nowhere`, and what it is called.
    struct Call {
        std::size_t event = 0, shot = nowhere;
        std::string name;
    };
    std::vector<Call> calls;
};
inline Piece copied(const Pack& d, std::vector<Ref> what) {
    Piece piece;
    piece.blocks.roles = d.roles;
    piece.from = std::numeric_limits<double>::infinity();
    std::sort(what.begin(), what.end());
    what.erase(std::unique(what.begin(), what.end()), what.end());
    Block block;
    for (const auto& one : what) {
        if (!blockOf(d, one, block)) continue;
        listOf(piece.blocks, one.kind, [&](auto& list) {
            listOf(d, one.kind, [&](const auto& from) {
                if constexpr (std::is_same_v<std::decay_t<decltype(list)>, std::decay_t<decltype(from)>>) list.push_back(from[one.index]);
            });
        });
        // One that waited for a stage's button has no stage to wait for elsewhere: it is given that moment as its time.
        if (one.kind == Kind::event) {
            piece.blocks.events.back().section = -1;
            piece.blocks.events.back().time = block.times.start;
        }
        if (one.kind == Kind::event && callsShot(d.events[one.index]))
            if (const auto shot = shotCalled(d.shots, d.events[one.index].value); shot != nowhere) {
                const auto shots = [](const Ref& x) { return x.kind == Kind::shot; };
                const auto first = std::find_if(what.begin(), what.end(), shots), copy = std::find(first, what.end(), Ref{Kind::shot, shot});
                piece.calls.push_back({piece.blocks.events.size() - 1, copy == what.end() ? nowhere : static_cast<std::size_t>(copy - first), d.shots[shot].name});
            }
        piece.from = (std::min)(piece.from, static_cast<double>(block.times.start));
        piece.to = (std::max)(piece.to, block.end());
        ++piece.count;
    }
    if (!piece.count) piece.from = 0.;
    return piece;
}

// The characters a piece's blocks belong to, by their places in the pack it came from: those they are for, and those they
// hold, hand something to or look at.
inline std::set<int> rolesIn(const Pack& blocks) {
    std::set<int> used;
    for (const auto& x : blocks.clips) used.insert(x.role);
    for (const auto& x : blocks.expressions) used.insert(x.role);
    for (const auto& x : blocks.events) used.insert(x.role);
    for (const auto& x : blocks.cameras) used.insert(x.role);
    for (const auto& x : blocks.locks) used.insert({x.role, x.other});
    for (const auto& x : blocks.attachments) used.insert({x.role, x.other});
    for (const auto& x : blocks.shots)
        for (const auto* point : {&x.eye, &x.target})
            if (point->role >= 0) used.insert(point->role);
    // Only a focus is on somebody.
    for (const auto& x : blocks.effects) if (x.kind == "focus") used.insert(x.role);
    return used;
}
// Whom each of them becomes in the pack it is pasted into. What is one character's goes to the one selected, when there
// is one (`picked`, else -1). Otherwise it goes to those of the same place and name, or of the same name, or of the same
// place; or, from places this pack does not have, to its characters in their order. Empty, and `why`, when there are not
// enough of them.
inline std::vector<int> rolesFor(const Pack& to, const Pack& blocks, int picked, std::string& why) {
    const auto used = rolesIn(blocks);
    const int have = static_cast<int>(to.roles.size());
    std::vector<int> whom((std::max)(blocks.roles.size(), std::size_t{1}), 0);
    for (std::size_t i = 0; i < whom.size(); ++i) whom[i] = static_cast<int>(i) < have ? static_cast<int>(i) : 0;
    const auto fits = [&](int role) { return role >= 0 && role < static_cast<int>(whom.size()); };
    if (used.empty() || !std::all_of(used.begin(), used.end(), fits)) return whom;
    const auto at = [](int i) { return static_cast<std::size_t>(i); };
    if (used.size() == 1 && picked >= 0 && picked < have) {
        whom[at(*used.begin())] = picked;
        return whom;
    }
    const auto named = [&](int role) { return blocks.roles[at(role)].name; };
    if (std::all_of(used.begin(), used.end(), [&](int r) { return r < have && to.roles[at(r)].name == named(r); })) {
        for (const int r : used) whom[at(r)] = r;
        return whom;
    }
    std::set<int> taken;
    for (const int r : used)
        for (int i = 0; i < have; ++i)
            if (!taken.count(i) && to.roles[at(i)].name == named(r)) {
                whom[at(r)] = i;
                taken.insert(i);
                break;
            }
    if (taken.size() == used.size()) return whom;
    if (*used.rbegin() < have) {
        for (const int r : used) whom[at(r)] = r;
        return whom;
    }
    if (static_cast<int>(used.size()) <= have) {
        int next = 0;
        for (const int r : used) whom[at(r)] = next++;
        return whom;
    }
    // Translators: "+ Character" is a button.
    why = TR_SAY("These blocks belong to {n} characters, and this pack has {have}. Press + Character first, then paste them again.", {"n", static_cast<int>(used.size())}, {"have", have});
    return {};
}

// Puts a piece into a pack with its first block at `at`, everyone in it as `whom` says (rolesFor), and returns what it
// put there. Nothing at all, and `why`, where the pack could not hold it.
inline std::vector<Ref> paste(Pack& d, const Piece& piece, double at, const std::vector<int>& whom, std::string& why) {
    std::vector<Ref> added;
    if (!piece.count || whom.empty()) return added;
    for (const auto kind : blockKinds)
        if (countOf(piece.blocks, kind) && countOf(d, kind) + countOf(piece.blocks, kind) > mostOf(kind)) {
            why = TR_SAY("A pack can hold {n} {what} at most, and this would be more.", {"n", static_cast<int>(mostOf(kind))}, lang::inner("what", manyOf(kind)));
            return added;
        }
    if (at < 0. || at + piece.to - piece.from > timedrag::lastSecond) {
        why = TR_MARK("That would run past two hours, which is as long as a pack can be.");
        return added;
    }
    auto from = piece.blocks;
    const int last = static_cast<int>(d.roles.size()) - 1;
    const auto become = [&](int& role) { role = role >= 0 && role < static_cast<int>(whom.size()) ? std::clamp(whom[static_cast<std::size_t>(role)], 0, (std::max)(0, last)) : 0; };
    for (auto& x : from.clips) become(x.role);
    for (auto& x : from.expressions) become(x.role);
    for (auto& x : from.events) become(x.role);
    for (auto& x : from.cameras) become(x.role);
    for (auto& x : from.effects) become(x.role);
    for (auto& x : from.locks) become(x.role), become(x.other);
    for (auto& x : from.attachments) become(x.role), become(x.other);
    auto shots = d.shots;  // all there will be
    for (std::size_t i = 0; i < from.shots.size(); ++i) {
        auto& x = from.shots[i];
        for (auto* point : {&x.eye, &x.target}) if (point->role >= 0) become(point->role);
        // A cue is called by its name, which must not mean two of them, and so is any shot one of these actions cuts to.
        if (x.cue || std::any_of(piece.calls.begin(), piece.calls.end(), [&](const Piece::Call& call) { return call.shot == i; })) {
            const auto known = [&](const std::string& name) { return std::any_of(shots.begin(), shots.end(), [&](const Shot& other) { return _stricmp(other.name.c_str(), name.c_str()) == 0; }); };
            const auto name = x.name;
            for (int n = 2; known(x.name); ++n) x.name = name + " " + std::to_string(n);
        }
        shots.push_back(x);
    }
    // An action goes on calling the shot it called, by what that is called now. One that was left behind is called by its
    // name: this pack may have another at its number.
    for (const auto& call : piece.calls) {
        auto& wanted = from.events[call.event].value;
        const auto found = shotCalled(shots, wanted);
        if (call.shot != nowhere) {
            if (found != d.shots.size() + call.shot) wanted = from.shots[call.shot].name;
        } else if (found == nowhere || shots[found].name != call.name) wanted = call.name;
    }
    const double by = at - piece.from;
    for (const auto kind : blockKinds)
        listOf(d, kind, [&](auto& list) {
            listOf(from, kind, [&](auto& blocks) {
                if constexpr (std::is_same_v<std::decay_t<decltype(list)>, std::decay_t<decltype(blocks)>>)
                    for (auto& x : blocks) {
                        list.push_back(std::move(x));
                        const Ref here{kind, list.size() - 1};
                        added.push_back(here);
                    }
            });
        });
    Block block;
    if (by != 0.)
        for (const auto& one : added)
            if (blockOf(d, one, block)) {
                block.times.start = static_cast<float>((std::max)(0., block.times.start + by));
                put(d, block);
            }
    return added;
}
// How much later a copy goes than what it is a copy of: right after it. Actions alone take a second.
inline double after(const Piece& piece) { return piece.to - piece.from > timedrag::leastBlock * .5 ? piece.to - piece.from : 1.; }

// ---- Split ------------------------------------------------------------------------------------------------------------

// Whether a moment cuts a block in two that are both long enough to be blocks. An action has no length, and a cue plays
// when it is called and not at its place: those are never cut.
inline bool cuts(const Pack& d, Ref what, double at) {
    Block block;
    if (!blockOf(d, what, block) || block.moment || (what.kind == Kind::shot && d.shots[what.index].cue)) return false;
    const double least = leastOf(what.kind);
    return at - block.times.start >= least - 1e-6 && block.end() - at >= least - 1e-6;
}
// Whether a cut there takes a clip its Loop blend: one that reaches across a looping stage, or a pack that loops, comes
// over from its end to its start each time that goes round, and neither of its halves does.
inline bool losesLoopBlend(const Pack& d, Ref what, double at) {
    if (what.kind != Kind::clip || !cuts(d, what, at) || d.clips[what.index].loopBlend <= 0.f) return false;
    const auto& clip = d.clips[what.index];
    const auto within = [&](float start, float end) { return clip.start <= start + 1e-4f && arrange::endOf(clip) >= end - 1e-4f && at > start + 1e-4 && at < end - 1e-4; };
    for (const auto& stage : d.sections) if (stage.mode == Section::Mode::loop && within(stage.start, stage.end)) return true;
    return d.repeat && within(0.f, d.duration());
}
// Cuts them in two at a moment, and returns the later halves. Together the halves play as the block did, but for a fade or
// an overlap the cut goes through, and the Loop blend of a stage it goes through (losesLoopBlend): the later one goes on
// in its file from where the first leaves off, and neither fades where they meet. Nothing at all, and `why`, when the pack
// has no room for them.
inline std::vector<Ref> split(Pack& d, std::vector<Ref> what, double at, const Files& files, std::string& why) {
    std::sort(what.begin(), what.end());
    what.erase(std::unique(what.begin(), what.end()), what.end());
    what.erase(std::remove_if(what.begin(), what.end(), [&](const Ref& one) { return !cuts(d, one, at); }), what.end());
    std::vector<Ref> later;
    for (const auto kind : blockKinds)
        if (const auto more = static_cast<std::size_t>(std::count_if(what.begin(), what.end(), [&](const Ref& one) { return one.kind == kind; })); more && countOf(d, kind) + more > mostOf(kind)) {
            why = TR_SAY("A pack can hold {n} {what} at most, and this would be more.", {"n", static_cast<int>(mostOf(kind))}, lang::inner("what", manyOf(kind)));
            return later;
        }
    std::size_t effects = 0;  // put in so far
    for (auto one : what) {
        if (one.kind == Kind::effect) one.index += effects;
        Block first;
        blockOf(d, one, first);
        const double end = first.end();
        const auto file = playing(d, one);
        const auto known = files && !file.file.empty() ? files(one) : File{};
        Block second = first;
        second.times.start = static_cast<float>(at);
        first.times.length = static_cast<float>(at - first.times.start);
        second.times.length = static_cast<float>(end - at);
        double in = first.times.in + (at - first.times.start) * file.speed;
        if (file.loop && known.length > 0.) in = std::fmod(in, known.length);
        second.times.in = static_cast<float>((std::min)(in, timedrag::lastSecond));
        put(d, first);
        listOf(d, one.kind, [&](auto& list) {
            auto copy = list[one.index];
            // Effects lie over each other in their order. The others go to the end, so that an action which calls a shot by
            // its number still means the same one.
            if (one.kind == Kind::effect) {
                list.insert(list.begin() + static_cast<std::ptrdiff_t>(one.index) + 1, std::move(copy));
                second.what.index = one.index + 1;
                ++effects;
            } else {
                list.push_back(std::move(copy));
                second.what.index = list.size() - 1;
            }
        });
        put(d, second);
        const auto i = one.index, k = second.what.index;
        switch (one.kind) {
        // The later one takes over at once. The first keeps its Blend out, which is not used while something follows it and
        // counts again once nothing does; but one that lies over others always goes by its own.
        case Kind::clip:
            d.clips[k].blendIn = 0.f;
            if (known.overlay) d.clips[i].blendOut = 0.f;
            break;
        case Kind::shot: d.shots[k].glide = 0.f; break;
        case Kind::face: d.expressions[i].fadeOut = d.expressions[k].fadeIn = 0.f; break;
        case Kind::effect: d.effects[i].fadeOut = d.effects[k].fadeIn = 0.f; break;
        case Kind::lock: d.locks[i].blendOut = d.locks[k].blendIn = 0.f; break;
        case Kind::object: d.attachments[i].blendOut = d.attachments[k].blendIn = 0.f; break;
        default: break;
        }
        later.push_back(second.what);
    }
    return later;
}

// ---- The files a piece plays ------------------------------------------------------------------------------------------

// Pasted into another pack, a piece brings the files it plays: what each is called there, and which of them were made for
// it. With `why`, nothing was.
struct Brought {
    std::map<std::string, std::string> motions, sounds, cameras;
    std::vector<std::filesystem::path> made;
    std::string why;
};
inline void takeBack(Brought& brought) {
    std::error_code ignored;
    for (const auto& file : brought.made) std::filesystem::remove(longPath(file), ignored);
    brought.made.clear();
}
inline bool sameFile(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code failed;
    const auto size = std::filesystem::file_size(longPath(a), failed);
    if (failed || size != std::filesystem::file_size(longPath(b), failed) || failed) return false;
    std::ifstream one(longPath(a), std::ios::binary), other(longPath(b), std::ios::binary);
    std::vector<char> mine(1 << 16), theirs(1 << 16);
    for (std::uintmax_t left = size; left > 0;) {
        const auto some = static_cast<std::streamsize>((std::min)(left, static_cast<std::uintmax_t>(mine.size())));
        if (!one.read(mine.data(), some) || !other.read(theirs.data(), some) || std::memcmp(mine.data(), theirs.data(), static_cast<std::size_t>(some)) != 0) return false;
        left -= static_cast<std::uintmax_t>(some);
    }
    return true;
}
// Copies them from one pack's folder to another's. A file that is there already is used as it is; another one of the
// same name is never written over, the new one is called "Name 2". It can take a moment: for a thread of its own.
inline Brought bring(const std::filesystem::path& from, const std::filesystem::path& to, const Pack& blocks) {
    Brought brought;
    const auto one = [&](const wchar_t* inside, const std::string& file, std::map<std::string, std::string>& known) {
        if (!brought.why.empty() || known.count(file) || !safeFile(file)) return;
        const auto source = from / inside / std::filesystem::u8path(file), folder = to / inside;
        std::error_code failed;
        if (!std::filesystem::is_regular_file(longPath(source), failed)) {
            brought.why = TR_SAY("\"{file}\" is no longer in the pack it was copied from.", {"file", file});
            return;
        }
        std::filesystem::create_directories(longPath(folder), failed);
        const auto dot = file.find_last_of('.');
        auto stem = file.substr(0, dot);
        const auto type = file.substr(dot);
        for (int n = 1; n < 1000; ++n) {
            const auto number = n == 1 ? std::string() : " " + std::to_string(n);
            // No longer than a name may be (safeFile), and never cut in the middle of a character.
            while (stem.size() + number.size() + type.size() > 160 || (n > 1 && !stem.empty() && stem.back() == ' ')) {
                while (!stem.empty() && (static_cast<unsigned char>(stem.back()) & 0xc0) == 0x80) stem.pop_back();
                if (!stem.empty()) stem.pop_back();
            }
            const auto name = stem + number + type;
            const auto target = folder / std::filesystem::u8path(name);
            if (std::filesystem::exists(longPath(target), failed)) {
                if (!sameFile(source, target)) continue;
                known[file] = name;
                return;
            }
            failed.clear();
            // Counted as made before it is, so that half a file is taken away again too.
            brought.made.push_back(target);
            if (!std::filesystem::copy_file(longPath(source), longPath(target), failed) || failed) break;
            known[file] = name;
            return;
        }
        brought.why = TR_SAY("\"{file}\" could not be copied into this pack.", {"file", file});
    };
    try {
        for (const auto& x : blocks.clips) one(L"motions", x.motion, brought.motions);
        for (const auto& x : blocks.sounds) one(L"sounds", x.file, brought.sounds);
        for (const auto& x : blocks.cameras) one(L"cameras", x.file, brought.cameras);
    } catch (const std::exception&) {
        brought.why = TR_MARK("The files these blocks play could not be copied into this pack.");
    }
    if (!brought.why.empty()) takeBack(brought);
    return brought;
}
inline void rename(Pack& blocks, const Brought& brought) {
    const auto now = [](std::string& file, const std::map<std::string, std::string>& known) {
        if (const auto found = known.find(file); found != known.end()) file = found->second;
    };
    for (auto& x : blocks.clips) now(x.motion, brought.motions);
    for (auto& x : blocks.sounds) now(x.file, brought.sounds);
    for (auto& x : blocks.cameras) now(x.file, brought.cameras);
}

}
