#pragma once

#include "../core/fit.h"
#include "../core/sim.h"
#include "../core/pack.h"
#include "../core/timeline.h"
#include "../core/tuning.h"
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

// How a scene is played (the SDK's play_pack_ex). As made, none of it: a scene holds the player and lays itself out.
struct PlayFlags {
    // The scene never takes the player: keys, mouse, camera and HUD stay the game's, and no trigger prompt shows.
    bool playerFree = false;
    // Each role is drawn where the game has its character now, facing their way: no marks, nobody moved at the start
    // or at the end, every clip in place, and the ending a stay.
    bool walkAlong = false;
};

// UI thread. Everything the stage needs is copied, so the caller may go on editing.
void open(std::shared_ptr<const Pack> pack, std::shared_ptr<const std::filesystem::path> folder, std::vector<Cast> cast,
          PlayFlags flags = {});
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
    PlayFlags flags;              // how it was asked to play
};
Status status();

// The pack playing has an MMD camera on its timeline.
bool hasCameras();
// Where the pack's MMD camera puts the view now, in the game's world: each shot laid over the body of the character it
// frames by their landmarks (core/mmd.h, mmdShotOnBody), and moved along its view so the subject keeps its size through
// the game's own lens (`gameFieldOfView`, vertical degrees). False when no camera plays now or the scene is not placed yet.
struct CameraView {
    std::array<float, 3> eye{}, forward{}, up{};
    std::array<float, 3> target{};  // the point it looks at
    // For an MMD camera: its frame (30 a second) and which of its shots that is, counting cuts from 0; its file's name.
    float frame = 0.f;
    int shot = -1;
    std::string name;
};
bool cameraView(float gameFieldOfView, CameraView& view);

// Placed camera shots (core/pack.h, Shot) of the pack playing. The one the timeline is on now, cues aside, or -1.
int shotNow();
// A shot by its name, or its number from 1, or -1.
int findShot(const std::string& nameOrNumber);
// Where a shot puts the view now in the game's world, kept out of the zone where the game fades characters out.
// False when there is no such shot or the scene is not placed yet.
bool shotView(int shot, CameraView& view);
// A copy of a shot of the pack playing.
bool shotOf(int shot, Shot& out);
// Another mod's camera rig (the SDK): a point on any character - cast or not, by actor, at a body spot or "feet" - with
// an offset in their own directions (left, up, back); or, with no actor, fixed in the world at `offset`.
struct RigPoint {
    std::uintptr_t actor = 0;
    std::string spot = "head";
    std::array<float, 3> offset{};
};
bool rigView(const RigPoint& eye, const RigPoint& target, CameraView& view);
// A new shot from a view (the free camera's, say): it stands there, fixed in the scene, and looks at whoever's head,
// chest or hips lies nearest its line of sight, or else at a fixed place ahead. False with no scene placed.
bool shotFromView(const std::array<float, 3>& eye, const std::array<float, 3>& forward, Shot& shot);
// Tells listeners of something that happened to the scene's camera (an event and its detail; sdk/include/faps.h).
void note(std::uint32_t event, std::uint32_t detail);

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
// A hold whose holder is a character outside the scene (the player): `actor`'s `actorSpot` holds role `heldRole`'s
// `heldSpot`, read each frame from where the game draws them. `reach`: their arm reaches too, posed alone over the
// game's own pose. An id as addHold's; 0 when it cannot be (no scene, a child either side, unknown spots).
std::uint32_t holdFromOutside(int heldRole, const std::string& heldSpot, std::uintptr_t actor, const std::string& actorSpot, float blendIn,
                              float seconds, float strength, bool reach);
// The scene's speed from now on, on top of everything else (0.1 to 4; 1 as authored). False with no scene.
bool setRate(double rate);
// Whether F.A.P.S would cast this character: 1 yes, 0 never (a child by id or by legs, not a person, the player,
// gone), -1 not known yet (not drawn and measured: they're watched till they are). Cached; cheap; any thread.
int castable(std::uintptr_t actor);
// Game thread: a character cast in a walk-along scene stepped to `place` (horizontal; the height is the game's),
// facing `yaw`, at most 0.6 m from where the game has them, once a frame. False when refused.
bool stepCharacter(std::uintptr_t actor, const Vec3& place, float yaw);
// SDK 4's character_place: where F.A.P.S stepped them this frame or the last while the game takes the steps, else where the
// game has them (held back by a wall, a crowd). The game draws a body a frame behind what is written into it, so a mod
// stepping someone from where it read them saw them a frame back each time, overshot, and came back: steps went 4 cm on
// and 1 cm back, every other frame (HH-01 B on 0.6.96).
bool characterPlace(std::uintptr_t actor, Vec3& place, float& yaw);
// Called once a frame on the game's thread before anyone is posed, with nothing of F.A.P.S held, `seconds` since the
// last. The same callback and user are one listener; 16 at most.
using FrameListener = void (*)(void* user, float seconds);
bool addFrameListener(FrameListener callback, void* user);
bool removeFrameListener(FrameListener callback, void* user);
// Objects carried (core/pack.h, Attachment) added while the scene plays: role `role`'s carrying bone `object` put on
// role `other`'s `to` (a carrying bone or a body spot), `move` metres and `turn` degrees (yaw, pitch, roll) from it,
// coming in over `blendIn`, for `seconds` (0 or less: till released). Returns its id, 0 when it could not be added.
std::uint32_t addAttachment(int role, const std::string& object, int other, const std::string& to, const Vec3& move, const Vec3& turn,
                            float blendIn, float seconds);
bool releaseAttachment(std::uint32_t id, float blendOut);
int releaseAttachments(float blendOut);
// Puts one added that way elsewhere: `move` and `turn` from its part, as when added, and its `size` (1 as the game
// draws it).
bool moveAttachment(std::uint32_t id, const Vec3& move, const Vec3& turn, float size);
// The part an object goes to, in the game's world this moment (before its own move and turn): its place, and its turn
// (x y z w). False with no scene placed or no such part on them.
bool attachmentPart(const Attachment& a, std::array<float, 3>& place, std::array<float, 4>& turn);
// The screen effects of the scene playing this frame, put together (a neutral look with none): any thread.
ScreenLook screenLook();
// Screen effects added while the scene plays (the SDK): from now, for `seconds` (0 or less: till removed), fading in
// and out as the effect says. Returns its id, 0 when it could not be added. Removing fades it out over `fadeOut`.
std::uint32_t addScreenEffect(const Effect& effect, float seconds);
bool removeScreenEffect(std::uint32_t id, float fadeOut);
int clearScreenEffects(float fadeOut);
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
// Settings > Advanced > Animation: how each kind of animation plays (core/tuning.h), from Settings.ini over FAPS.ini.
// A change shows at once and is saved when `save`; a scene playing takes it on then, as if its pack were edited.
void loadTuning();
void setTuning(tuning::Group group, tuning::Key key, float value, bool save);
// The group's values back to FAPS.ini's, or as made.
void resetTuning(tuning::Group group);
// Settings > Screen effects: off, no scene's effects are put together at all (screenLook stays neutral).
void setScreenEffects(bool on);
void setAudioOffset(float milliseconds);

// Game thread, once a frame.
void tick();
// Tests only: the clock the scene keeps time by, in seconds; null for the real one.
void setClockForTests(double (*clock)());
// Tests only: the faces' clips read from the installed game, as prepareRigs reads them. How many were found.
std::size_t readFacesForTests(const std::filesystem::path& gameFolder);

// Reads the game's skeletons in the background. Call once.
void prepareRigs(const std::filesystem::path& gameFolder);
bool rigsReady(std::string& status);
// The game's own clips, for importing: archive paths containing `text`, at most `limit`.
std::vector<std::string> findGameClips(const std::string& text, std::size_t limit);
std::shared_ptr<const Motion> loadGameClip(const std::string& path, std::string& error);

}
