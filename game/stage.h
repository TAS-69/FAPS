#pragma once

#include "../core/fit.h"
#include "../core/sim.h"
#include "../core/pack.h"
#include "../core/pov.h"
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
    std::string id;  // the character's game name: whoever else is at that address is not who was chosen
};

// How a scene is played (the SDK's play_pack_ex). As made, none of it: a scene holds the player and lays itself out.
struct PlayFlags {
    // The scene never takes the player: keys, mouse, camera and HUD stay the game's, and no trigger prompt shows.
    bool playerFree = false;
    // Each role is drawn where the game has its character now, facing their way: no marks, nobody moved at the start
    // or at the end, every clip in place, and the ending a stay.
    bool walkAlong = false;
    // Played from F.A.P.S's own windows and keys, not by another mod: the player's own Loop counts (setLooping). A mod
    // that plays a pack waits for it to end.
    bool byPlayer = false;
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
void scrub(double seconds);  // As seek, while someone drags the playhead: a moment of what sounds there is heard too.
// Pauses, and moves the clock `frames` pictures on (or back, below 0), a thirtieth of a second of the scene each.
void step(int frames);
// Presses the trigger the scene waits for; with a name, only when the section or its button is called that, in any case.
bool trigger(const std::string& named = {});
void close();                // Gives everyone back to the game and puts every change back.
// Any thread: runs an action on the game's next frame, outside any scene, and leaves it as it is. False when it would
// undress someone who may never be (a child); on someone not known to be grown yet it waits till they are.
bool runNow(const std::string& action, std::uintptr_t actor, const std::string& value, const std::string& extra = {});
// The full-gear toggle: everything the cast wear and carry out of the picture, or back - outfit, underwear, weapons and
// gear, and what is in no group of its own; never the body (actions::hideGear). For everyone cast now or later in the
// scene, or for one of them. It is the scene's: when that stops, ends or is replaced, the world goes away, or a character
// leaves it, each part is back as the game last asked for it. False with no scene or one that has ended, or for someone
// not in it. Any thread; taken up in the next frame.
bool hideGear(bool hidden);
bool hideGear(std::uintptr_t actor, bool hidden);
bool gearHidden(std::uintptr_t actor);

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
    int cast = 0, gearHidden = 0; // roles with someone in them (nobody left out of the scene), and how many of those the full-gear toggle has
    double rate = 1.;             // the speed a mod has set (setRate)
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
    float fieldOfView = 0.f;  // the lens it is to be filmed through, vertical degrees; 0: the game's own
};
// Whether the game's lens can be set to a view's `fieldOfView` (camera::lensSettable and the player's setting, told here
// each frame): an MMD camera then stands where MMD has it and films through its own lens, shot by shot. Off, as made,
// it films through the game's lens from nearer or farther. Any thread.
void filmThroughOwnLens(bool possible);
bool cameraView(float gameFieldOfView, CameraView& view);
// The player's correction of MMD cameras (Settings and the Play window, which tell it here each frame; nothing of it
// is ever kept in a pack). Off, as made, cameraView films exactly as it always has. On:
// - `automatic` lays the camera over the body anew: by the floor each dance really has (core/mmd.h, mmdGroundOf)
//   instead of one floor for every dance, and with the chest landmark put where the dancer's own chest is on their
//   body (mmdBodyMarks). That is a change to how shots are carried, so it can move a view more than up or down.
// - `offset` is the player's own, metres up (+) or down, on top of that or without it: by height alone too. The eye
//   and what it looks at go up or down together, with no turn, no change of lens and nothing sideways, before the
//   eye is kept clear of heads and of the ground - so where it was already being backed away from a head, or stopped
//   at the ground, it still is.
// Any thread; taken up from the next view.
struct CameraCorrection {
    bool on = false, automatic = true;
    float offset = 0.f;  // metres, kept within 0.6 either way
};
void correctCamera(const CameraCorrection& correction);
// What the automatic correction found for the MMD camera block the timeline is on (or else the pack's first): how far the
// view rises (+) for the filmed role's dance's own floor, metres, at their character's size. False with no scene or no
// MMD camera in it, or while the correction or its automatic part is off.
struct CameraAuto {
    bool known = false;
    float floor = 0.f;
    bool nobody = false;     // the camera's role has nobody in it who can be filmed
    bool measuring = false;  // not known yet: whoever is cast there is still being measured
};
bool cameraAuto(CameraAuto& found);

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

// The head a first-person view rides (core/pov.h): role `role`'s head joint and its turn from rest, in the game's world,
// as the game last drew them - whatever moves the character (an FBX or glTF clip, an MMD dance, a Skyrim scene), with
// the scene's blends, its holds, the simulated skeleton or none, the game's own late touches and the size the character
// is drawn at all in it, since it is read off the drawn bone: the newest recording of it, which is of the frame last
// drawn. The scene's own pose of them stands in - the Fit's head, put in the world as the scene places them - where
// the drawn head is not to be had: not recorded yet (the first ask comes a frame before the first recording), no
// longer being recorded (the game has stopped drawing them), come back but not yet steadily, or read far from where
// the scene has that head. The eye point is a fixed offset from the joint, measured once for a rig: the middle between
// its two eyeball joints at rest, or on a rig without them the Fit's head ball. Never kept out of anyone's fade zone:
// an eye belongs in its head. False when the role has nobody to look through (no such role, nobody cast, not posed
// yet, a child) or the scene is not placed.
struct PovHead {
    pov::Head head;
    std::uintptr_t actor = 0;  // whose head it is
    bool drawn = false;        // read off the drawn bone; false: from the scene's own pose of them
    // Goes up each time the scene's clock is put elsewhere at once - a scrub, a stage going round or moved on from, the
    // pack starting again - so a view riding the head takes the jump as a cut (pov::cut), not as a turn of the head.
    unsigned cuts = 0;
    // This head is of the clock as the last of those left it. A scrub is asked between two frames and the head moves
    // a frame or two after, once posed and drawn: until then the head served is still the one from before the cut.
    bool settled = true;
};
bool povHead(int role, PovHead& out);
// The roles of the scene playing, for choosing whose eyes: each one's name, whether a character is cast in it who can
// be looked through (never a child), and whether that is the player. Empty with no scene.
struct RoleInfo {
    std::string name;
    bool cast = false, player = false;
};
std::vector<RoleInfo> roles();
// Whether the game is kept from hiding characters the camera comes close to (camera::keepingClose, told here each
// frame, as the stage never asks the camera itself). While it is, placed shots and rigs need only keep out of a
// head (0.3 m from its joint), not out of the 0.8 m zone the game hides characters in (1.05 m from the head filmed,
// 0.9 m from the others); otherwise they keep exactly those distances. MMD cameras keep them always: they were made for
// other dancers, and nobody placed them that near. Any thread.
void keepCloseCharacters(bool kept);
// How far a placed shot or a rig keeps from the head it films and from other heads now, metres (the Camera keep-away setting
// aside, which can only widen them).
float nearestToSubject();
float nearestToOthers();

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
// gone), -1 not known yet (nobody the game's own files know, and not drawn yet: they're watched till they are and
// measured then). Cached; cheap; any thread.
int castable(std::uintptr_t actor);
// The same asked in passing, with nobody waiting for the answer: whoever cannot be known by their id is looked at as soon
// as the game draws them. Nothing for anyone known by it, or whose answer is there already.
void getToKnow(std::uintptr_t actor);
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
// The same by its place among them, for the player: names need not differ. Everyone goes over to it with the blend a
// stage moved on to has. False when there is none.
bool goTo(std::size_t section);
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
// The player's own Loop, for the scene they play from F.A.P.S's own windows (PlayFlags::byPlayer; never one walking
// along): at its end the pack goes round to its start with nobody given back to the game between, whatever its own
// ending is, and every seam - the pack's, and those of its looping stages - is carried over: what the end of a lap
// leaves a body apart from its start is worked off as it moves on, holds, faces and carried things that lie over the
// seam stay on, and simulated bodies go on as they were. Sounds and cameras go round as they do for a pack that loops
// by itself. Play-time only: neither the pack nor its files know of it. Taken up in the next frame, so off in the middle
// of a scene, that scene ends at its end as the pack has it. Any thread.
void setLooping(bool on);
// The player's own pace and their stages moving on by themselves (Timeline::setPace, setMovesOn), for the scenes they
// play themselves, as the Loop above: 1, and 0 and 0, as made. Never in a pack. Any thread; from the next frame on.
void setPace(float pace);
void setMovesOn(int laps, float seconds);
// Exact alignment: everyone stands and moves as the animation has them, and nothing done for the sake of touch bends
// them. While it is on, the pack's holds let go (and with them the simulated skeletons and what they drag along), hands
// neither reach for partners nor keep their contacts, nobody is drawn towards a partner, and arms and thighs are not
// kept clear of the body. An override: the settings of all those are left as the player has them, and count again once
// it is off. Left on: one shared scale, marks, SexLab's own offsets, the feet meeting the floor (the player's own
// setting), and holds added while the scene plays or by a character outside it. Turned on or off in the middle of a
// scene, everyone goes over to the other pose over half a second. Any thread; taken up in the next frame.
void setExactAlignment(bool on);
bool exactAlignment();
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
