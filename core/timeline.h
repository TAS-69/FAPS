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
};

class Timeline {
public:
    void load(std::shared_ptr<const Pack> pack);
    const Pack* pack() const { return pack_.get(); }

    void play() { playing_ = true; }
    void pause() { playing_ = false; }
    bool playing() const { return playing_; }
    bool finished() const { return finished_; }
    void seek(double seconds);       // Scrubbing. Clears any pending trigger.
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

    // The current section, or -1 in a pack without sections.
    int section() const { return section_; }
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
        bool jumped = false;   // The scene moved on at once: the pose blends from where it was.
    };
    // Moves the clock on by `seconds` of real time.
    Step advance(double seconds);
    // Moves the clock to where the leading sound is, within a loop's bounds. Small corrections only.
    void follow(double seconds);

    // The last value of every lasting action up to now, so starting midway looks right.
    std::vector<const Event*> stateAt(double seconds) const;

private:
    int sectionAt(double seconds) const;
    void collect(double from, double to, std::vector<const Event*>& out) const;

    std::shared_ptr<const Pack> pack_;
    double time_ = 0., duration_ = 0.;
    double done_ = 0.;  // Actions before this have run: the leading sound may move the clock either way over them.
    double looped_ = 0.;  // seconds the clock went back by loops going round
    bool playing_ = false, finished_ = false, pending_ = false, started_ = false;
    bool lapped_ = false;  // the current section has gone round since it was entered
    double rate_ = 1.;       // set from outside (setRate)
    int laps_ = 0;           // times the current section has gone round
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

}
