#pragma once

#include "motion.h"
#include "pack.h"

#include <functional>
#include <memory>

// One clock for a whole scene. Every character, sound and action reads the same moment, so they cannot drift apart.
namespace faps {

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
    double duration() const { return duration_; }
    // How fast the scene plays now: the current stage's speed at this point of it. 1 as authored.
    double rate() const;

    // The current section, or -1 in a pack without sections.
    int section() const { return section_; }
    // True when the section waits for its button.
    bool waiting() const;
    const Section* waitingFor() const;
    bool pending() const { return pending_; }  // The button was pressed and the loop is playing out.
    void trigger();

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
    bool playing_ = false, finished_ = false, pending_ = false, started_ = false;
    int section_ = -1;
    std::vector<const Event*> queued_;
};

// What a role does at a moment: up to two clips blending. Empty when none plays.
struct RoleLayer {
    const Clip* clip = nullptr;
    float seconds = 0.f;  // into the motion
    float weight = 0.f;
};
std::vector<RoleLayer> roleAt(const Pack& pack, int role, double seconds,
                              const std::function<const Motion*(const std::string&)>& motion);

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
