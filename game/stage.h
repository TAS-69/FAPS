#pragma once

#include "../core/fit.h"
#include "../core/sim.h"
#include "../core/pack.h"
#include "../core/timeline.h"
#include "world.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Plays a pack in the game: one clock, every character, sound and action reading it.
namespace faps::stage {

// A pack's motions, read once and shared between the player and the builder.
class Motions {
public:
    void folder(const std::filesystem::path& value);
    const std::filesystem::path& folder() const { return folder_; }
    // Null while it is missing. Reads from disk the first time.
    const Motion* get(const std::string& name);
    void lookAgain();  // for files that were missing
private:
    std::filesystem::path folder_;
    std::vector<std::pair<std::string, std::shared_ptr<const Motion>>> loaded_;
};

struct Cast {
    std::uintptr_t actor = 0;
    Girth girth;
    std::string id;  // the character's game name, for remembering their girth
};

// UI thread. Everything the stage needs is copied, so the caller may go on editing.
void open(std::shared_ptr<const Pack> pack, std::shared_ptr<const std::filesystem::path> folder, std::vector<Cast> cast);
// The same pack edited: keeps the time, the cast and what plays.
void edit(std::shared_ptr<const Pack> pack);
void setCast(std::size_t role, const Cast& cast);
void play();
void pause();
void seek(double seconds);   // Scrubbing: the pose holds at that moment.
// Presses the trigger the scene waits for; with a name, only when the section or its button is called that, in any case.
bool trigger(const std::string& named = {});
void close();                // Gives everyone back to the game and puts every change back.
// Any thread: runs an action on the game's next frame, outside any scene, and leaves it as it is.
void runNow(const std::string& action, std::uintptr_t actor, const std::string& value, const std::string& extra = {});

struct Status {
    bool open = false, playing = false, finished = false;
    double time = 0., duration = 0.;
    int section = -1;
    bool waiting = false, pending = false;
    std::string button;
    std::string packId, packName, sectionName, nextSectionName;
    unsigned serial = 0;     // another for each scene
    unsigned triggers = 0;   // triggers taken so far
    std::string message;     // what is in the way, if anything
    std::vector<bool> shown; // per role: drawn with the scene's pose
    std::vector<float> lockGaps;  // per lock of the pack: metres between its parts' surfaces now; negative inside, NaN when it is not holding
};
Status status();

// The simulated skeleton's settings (core/sim.h): what they are, and changing them - at once, for the scene playing -
// and, with `save`, in FAPS\Settings.ini (game/config.h).
SimSettings simulation();
void setSimulation(const SimSettings& settings, bool save);
// The same one at a time, by FAPS.ini's key ("Speed", "RangeKnees"...): each with what it is called, where it shows, the
// range it takes and what it is now (switches 0 or 1). False for a key there is no such setting.
struct SettingInfo {
    std::string key, label, group;
    bool flag = false;
    float low = 0.f, high = 1.f, fallback = 0.f, value = 0.f;
};
std::vector<SettingInfo> simulationSettings();
bool setSimulationSetting(const std::string& key, float value, bool save);
void resetSimulation(const std::string& group, bool save);  // group empty: every one

// While a scene plays: holds and faces added to it at once, beyond its pack's - each with an id of its own (0 when it
// could not be added). `seconds` at or below zero: until released. Releasing lets go over `blendOut` seconds.
std::uint32_t addHold(int holderRole, const std::string& holderSpot, int heldRole, const std::string& heldSpot, float blendIn, float seconds,
                      float strength = 1.f);
bool releaseHold(std::uint32_t id, float blendOut);
int releaseAddedHolds(float blendOut);
std::uint32_t addExpression(int role, const std::string& face, float strength, float fadeIn, float seconds, float fadeOut, bool play);
bool removeExpression(std::uint32_t id, float fadeOut);
int clearExpressions(int role, float fadeOut);  // role below zero: everyone's
// Every hold of the scene now, its pack's (numbered from 1) and those added (their ids), and how each stands.
struct HoldInfo {
    std::uint32_t id = 0;
    bool live = false;
    int holderRole = 0, heldRole = 0;
    std::string holderSpot, heldSpot, label;
    float share = 0.f, gap = 0.f;  // how far it is on, 0 to 1; metres between the parts' surfaces (NaN when not holding)
};
std::vector<HoldInfo> holds();
// The scene's sections, and moving to one by its name (or button's wording).
std::vector<std::string> sections();
bool goToSection(const std::string& name);
// A role's simulated body now.
struct BodyInfo {
    bool simulated = false, leads = false, held = false;
    float support = 1.f, drift = 0.f, hipsOff = 0.f;
};
bool body(int role, BodyInfo& out);
// What happened since last asked, for listeners: (event, detail) - FAPS_EVENT_HOLD_BEGAN and _ENDED with the hold's
// number or id, _CUT and _STUCK with the role's number from 1. Game thread.
std::vector<std::pair<std::uint32_t, std::uint32_t>> takeEvents();
// The same for scenes stopped or replaced since: what they had happen in their last frame.
std::vector<std::pair<std::uint32_t, std::uint32_t>> takeEndedEvents();

void setPartnerContacts(bool on);
void setAudioOffset(float milliseconds);

// Game thread, once a frame.
void tick();
// Tests only: the clock the scene keeps time by, in seconds; null for the real one.
void setClockForTests(double (*clock)());

// Reads the game's skeletons in the background. Call once.
void prepareRigs(const std::filesystem::path& gameFolder);
bool rigsReady(std::string& status);
// The game's own clips, for importing: archive paths containing `text`, at most `limit`.
std::vector<std::string> findGameClips(const std::string& text, std::size_t limit);
std::shared_ptr<const Motion> loadGameClip(const std::string& path, std::string& error);

}
