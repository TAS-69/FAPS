#pragma once

#include "motion.h"
#include "pack.h"

#include <functional>
#include <memory>

// One clock for a whole scene. Every character, sound and action reads the same moment, so they cannot drift apart.
namespace faps {

// A stage that loops, as the blends at its edges need it: once it has gone round, its start carries straight on from its
// own end - not from the game's pose or the stage before - and while it will go round again, its end does not let go.
struct Lap {
    float start = 0.f, end = 0.f;
    bool lapped = false;  // it has gone round since it was entered
    bool wraps = false;   // it goes round again at its end
    bool packWrapped = false; // The whole pack went round; only clip polish uses this.
    // The player's own Loop (Timeline::setLooping): the whole pack goes round again at its end, `finish`, and whatever
    // lies over the seam of a lap - the pack's, or a looping stage's - carries on over it.
    bool loops = false;
    // Which of the seams behind were carried over so: the pack's own start, since the clock was last put anywhere by
    // hand, and the start of the looping stage it is in, the last time round. They stay as they were made when Loop is
    // turned on or off after them, or everything still coming in there would do so again.
    bool round = false, over = false;
    float finish = 0.f;
    // Whether blocks may lie over a seam at all. As made none does, and nothing is worked out for it.
    bool carries() const { return loops || round || over; }
};

// Which edges of a block (a hold, a face, something carried) lie at the seam of a lap the player's Loop carries over,
// with a block like it on the seam's other side - often the same one, reaching from end to end. There it neither lets
// go nor comes in again. `alike`: whether another block goes on with what this one does. `letsGo`: how long this one
// takes to let go.
struct Carried {
    bool in = false, out = false;
    // The block's edges as they are to be taken: brought onto the seam where they fell a hair short of it, or where the
    // block goes on beyond it and there is nothing on the other side to meet it.
    float from = 0.f, to = 0.f;
};
template <class Block, class Alike>
Carried carriedOver(const std::vector<Block>& blocks, const Block& block, const Lap& lap, float letsGo, Alike&& alike) {
    constexpr float hair = .02f;  // as clips that meet are told (roleAt): times are kept to four decimals
    const auto end = [](const Block& b) { return b.start + b.length; };
    Carried c{false, false, block.start, end(block)};
    if (!lap.carries()) return c;
    const auto begins = [&](const Block& b, float at) { return b.start <= at + hair && end(b) > at; };
    const auto ends = [&](const Block& b, float at) { return end(b) >= at - hair && b.start < at; };
    if (lap.lapped ? lap.over : lap.round) {
        const float start = lap.lapped ? lap.start : 0.f, finish = lap.lapped ? lap.end : lap.finish;
        if (begins(block, start))
            for (const auto& other : blocks) c.in = c.in || (ends(other, finish) && alike(other));
        if (c.in) c.from = c.from < start ? c.from : start;
        // One from the stage before that runs on into this one, and is over by its end: it was off as the lap ended, so
        // it comes in again from the seam, by its own blend, rather than all at once. What was letting go there already
        // had its moment the first time through.
        else if (block.start < start && end(block) > start) {
            c.from = start;
            if (end(block) - start <= letsGo + hair) c.from = c.to = start - 1.f;
        }
    }
    if (!lap.loops) return c;
    const float start = lap.wraps ? lap.start : 0.f, finish = lap.wraps ? lap.end : lap.finish;
    if (ends(block, finish))
        for (const auto& other : blocks) c.out = c.out || (begins(other, start) && alike(other));
    if (c.out) c.to = c.to > finish ? c.to : finish;
    // The same at the other end: one that runs on into the next stage, and is not on at this one's start, lets go
    // before the seam.
    else if (lap.wraps && block.start < finish && c.to > finish) c.to = finish;
    return c;
}
// The same block with its edges so: `in` and `out` are where it keeps its blends.
template <class Block, class Alike>
Block carriedBlock(const std::vector<Block>& blocks, const Block& block, const Lap& lap, float Block::*in, float Block::*out, Alike&& alike) {
    const auto over = carriedOver(blocks, block, lap, block.*out, alike);
    auto kept = block;
    kept.start = over.from;
    kept.length = over.to - over.from;
    if (over.in) kept.*in = 0.f;
    if (over.out) kept.*out = 0.f;
    return kept;
}

class Timeline {
public:
    void load(std::shared_ptr<const Pack> pack);
    // The pack edited while it plays: loaded again and moved to the same time, as load() then seek() would. Still in the
    // section it was in, the clock keeps its count of laps there and a Next already pressed, so an edit is not a new
    // start of the stage (its first-lap sounds would play again). Playing or not is the caller's, as after load().
    void reload(std::shared_ptr<const Pack> pack);
    const Pack* pack() const { return pack_.get(); }

    void play() { playing_ = true; }
    void pause() { playing_ = false; }
    bool playing() const { return playing_; }
    bool finished() const { return finished_; }
    void seek(double seconds);       // Scrubbing. Clears any pending trigger.
    // The player's own Loop, for as long as the scene plays and never part of the pack: at its end the pack goes round
    // to its start, whatever its own ending is, and flow() runs on over the seam. Off, as made, the clock is as it always
    // was. Kept through load() and reload().
    // `settled`: whether the change makes no difference at this very moment. Where it does - someone is letting go for
    // the end, or would be - it waits for the seam, so nobody drops back to the game's pose, or out of it, in one frame:
    // turned on there, that one seam is as the pack has it, and turned off, the pack goes round once more.
    void setLooping(bool on, bool settled = true) {
        if (settled) carries_ = on;
        loops_ = on || carries_;
    }
    bool looping() const { return loops_; }    // the clock goes round at the pack's end
    bool carrying() const { return carries_; } // and what lies over a seam carries on over it
    double time() const { return time_; }
    // The clock as played: it moves with time() but not back when a loop goes round, so what carries on from frame to
    // frame (a body's simulation, a spring) does not start again at every loop. A seek or the whole scene starting over
    // moves it with time().
    double flow() const { return time_ + looped_; }
    double duration() const { return duration_; }
    // How fast the scene plays now: the current stage's speed at this point of it, times the pack's tempo and the rate set
    // from outside. 1 as authored.
    double rate() const;
    // The whole scene's speed from outside (the SDK's set_rate), on top of everything else, from now on: 1 as authored.
    // Kept when the pack is loaded again (an edit); a new scene starts at 1. Changing it never jumps the clock.
    void setRate(double rate) { rate_ = rate; }
    double outsideRate() const { return rate_; }
    // The player's own pace, on top of all that and apart from the rate, which a mod may be setting: 1 as made. Never
    // part of the pack; kept through load() and reload().
    void setPace(double pace) { pace_ = pace; }
    // The player's own moving on: a stage waiting for its button goes on by itself after `laps` times round, or
    // `seconds` of real time, whichever comes first; 0, as made, never for that one. A stage that holds its last moment
    // goes round no time but its first, so with `laps` it goes on once it has come to its end. Beside what the pack's
    // kind has (Pack::advanceLaps), and never part of the pack; kept through load() and reload().
    void setMovesOn(int laps, float seconds) {
        ownLaps_ = laps;
        ownSeconds_ = seconds;
    }

    // The current section, or -1 in a pack without sections.
    int section() const { return section_; }
    // How many times the current section has gone round since it was entered: 0 the first time through, again after a
    // seek or the whole pack starting over, and outside any section (a pack without sections, or past the last one's
    // end). It counts on in the same advance() that reports the wrap, so whatever reads it after that step (the sounds'
    // lap patterns) sees the new lap from the wrap's own frame.
    int laps() const;
    // True when the section waits for its button.
    bool waiting() const;
    const Section* waitingFor() const;
    bool pending() const { return pending_; }  // The button was pressed and the loop is playing out.
    void trigger();
    // The looping stage the clock is in, if it is in one.
    Lap lap() const;

    struct Step {
        std::vector<const Event*> fired;
        bool wrapped = false;  // A loop went round.
        bool carried = false;  // The player's own Loop carries everything on over that seam.
        bool jumped = false;   // The scene moved on at once: the pose blends from where it was.
    };
    // Moves the clock on by `seconds` of real time.
    Step advance(double seconds);
    // One picture on or back, by hand: moves the clock by `seconds` of the scene itself, whatever its speed, playing or
    // not. Unlike a seek it stays in the time round it is in, so a looping stage's start still carries on from its own
    // end, and a pack that has gone round is stepped back over its start onto the end of the round before. Forwards it
    // plays what lies between, actions too, but never on past the pack's end; backwards it only goes.
    Step step(double seconds);
    // Moves the clock to where the leading sound is, within a loop's bounds. Small corrections only.
    void follow(double seconds);

    // The last value of every lasting action up to now, so starting midway looks right.
    std::vector<const Event*> stateAt(double seconds) const;

private:
    int sectionAt(double seconds) const;
    bool movesOn() const;
    void collect(double from, double to, std::vector<const Event*>& out) const;

    std::shared_ptr<const Pack> pack_;
    double time_ = 0., duration_ = 0.;
    double done_ = 0.;  // Actions before this have run: the leading sound may move the clock either way over them.
    double looped_ = 0.;  // seconds the clock went back by loops going round
    bool playing_ = false, finished_ = false, pending_ = false, started_ = false;
    bool lapped_ = false;  // the current section has gone round since it was entered
    bool repeated_ = false;
    bool loops_ = false, carries_ = false;  // the player's own Loop (setLooping)
    bool round_ = false, over_ = false;     // the seams behind it carried over (Lap::round, Lap::over)
    double rate_ = 1.;       // set from outside (setRate)
    double pace_ = 1.;       // the player's (setPace)
    int ownLaps_ = 0;        // the player's (setMovesOn)
    float ownSeconds_ = 0.f;
    int laps_ = 0;           // times the current section has gone round
    int rounds_ = 0;         // times the whole pack has gone round since the clock was last put anywhere by hand
    double inSection_ = 0.;  // real seconds since the current section was entered
    int section_ = -1;
    std::vector<const Event*> queued_;
};

// What a role does at a moment: up to two clips blending. Empty when none plays.
struct RoleLayer {
    const Clip* clip = nullptr;
    float seconds = 0.f;  // into the motion
    float weight = 0.f;
    // Laid over the others (Motion::overlay): its parts take its pose by `weight`, the rest of the body the others'.
    bool overlay = false;
    float sourceTime = 0.f; // Source time before applying the clip's loop.
    float incomingTime = 0.f, outgoingTime = 0.f, outgoingWeight = 0.f; // A stage lap's seam.
    bool frozen = false;
};
// `lap`: the looping stage the clock is in (Timeline::lap()), so a lap carries on from itself; none for a moment
// looked at on its own.
std::vector<RoleLayer> roleAt(const Pack& pack, int role, double seconds,
                              const std::function<const Motion*(const std::string&)>& motion, const Lap* lap = nullptr);

// Blends layers into one sample in units of the leg, so motions made for different bodies mix.
struct RoleSample {
    MotionSample sample;                 // places in legs
    std::array<Vec3, sCount> rest{};     // legs
    float weight = 0.f;                  // how far the scene holds the body, 0 to 1
    float leg = 1.f;                     // the source's leg, in its file's metres
    float x = 0.f, z = 0.f, yaw = 0.f;   // placement in the scene: metres and radians
    float lift = 0.f;
    bool floor = true, contacts = true, clearance = true, shared = false;
};
bool sampleRole(const Pack& pack, int role, const std::vector<RoleLayer>& layers, float sharedScale,
                const std::function<const Motion*(const std::string&)>& motion, RoleSample& out);

// A body carried over the seam of a loop. The last pose of one time round is seldom exactly the first of the next. What
// lies between them is taken up in the frame the clock goes round - the body moves on as it was moving, and comes to the
// new lap's pace within a moment - and worked off on top of the new lap's own movement, so nothing jumps, nothing stands
// still and nothing starts or stops dead. It takes longer the further the body has to go, so that it hardly ever moves
// faster for this than it does in the animation. Everything after the sample - the fit, partners' hands, holds and
// simulated bodies - then sees one unbroken animation.
class SeamCarry {
public:
    // This frame's sample, `seconds` of play after the last frame's (0 while paused). `seam`: the clock went round in
    // this frame. `lap`: how long a time round is, seconds. True when the sample's own rules for the fit (its floor, its
    // contacts) are not the last's: those change at once, so the finished pose needs a blend of its own.
    bool over(RoleSample& sample, float seconds, bool seam, float lap);
    void clear() { *this = {}; }
    // Something of a seam is still being worked off: the Loop turned off meanwhile, that goes on to its end.
    bool carrying() const { return span_ > 0.f; }
    // Whether the body was put elsewhere in the last frame: an animation that walks away starts every time round where
    // it began, and is not dragged back there across the floor.
    bool putBack() const { return putBack_; }

private:
    bool have_ = false, moving_ = false;  // `last_` and `before_` hold a frame's sample
    bool putBack_ = false;
    RoleSample last_, before_;
    float between_ = 0.f;                 // seconds from `before_` to `last_`
    float fastest_ = 0.f;                 // how fast the body has moved, legs a second
    // What is still to be worked off, and how far that has come.
    float at_ = 0.f, span_ = 0.f;
    std::array<Quat, sCount> turn_{};
    std::array<Vec3, sFingers> place_{};  // beyond where the turn of the part it hangs from takes it
    std::array<Vec3, sCount> rest_{};
    float x_ = 0.f, z_ = 0.f, yaw_ = 0.f, lift_ = 0.f;
    // How fast each part goes, a second: a turn about its axis, legs, metres and radians. As the old lap ended, and by
    // how much that is another pace than the new one's; found in the new lap's second frame (`first_` is its first).
    struct Pace {
        std::array<Vec3, sCount> spin{};
        std::array<Vec3, sFingers> move{};
        float x = 0.f, z = 0.f, yaw = 0.f;
    } pace_, push_;
    bool pacing_ = false;
    RoleSample first_;
};

}
