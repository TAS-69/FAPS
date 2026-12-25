#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// A pack: everything one animation scene needs, in one folder or one .fapspack file. Characters (roles) each have a
// lane of animation clips; sounds, actions and sections share the same timeline.
namespace faps {

namespace json { struct Value; }

// Who may take a part, as a rule rather than a preference (Role::sex below): someone it does not allow is not cast in it,
// neither by hand nor unasked. Its author sets it in the pack, and may lock it for whoever they share the pack with. It
// can only ever narrow who is cast: whether someone may be cast at all is decided before it and apart from it
// (core/cast.h), so no rule can bring in a child.
struct RoleRule {
    enum class Who { anyone, player, notPlayer, named };
    // One of the game's characters: its key and its own name for them, and how they were called when they were chosen,
    // to show while they are not near.
    struct Person {
        std::uint32_t key = 0;
        std::string id, name;
    };
    Who who = Who::anyone;
    std::vector<Person> people;       // with Who::named: any one of these
    std::string sex;                  // "male" or "female": only a man, only a woman
    std::vector<std::string> bodies;  // only someone drawn with one of these skeletons (core/cast.h: "phw")
    bool locked = false;              // the author's: whoever installs the pack cannot change it
    // Whether it asks anything at all. One that does not is not written, locked or not.
    bool asks() const { return who == Who::player || who == Who::notPlayer || (who == Who::named && !people.empty()) || !sex.empty() || !bodies.empty(); }
};
// A rule as a pack keeps it, one JSON object, and back from it. What makes no sense in it is left out.
std::string ruleText(const RoleRule& rule);
RoleRule readRule(const json::Value& object);
// Whose part a rule makes it: "male" or "female" when it asks for that, or when every body it names is of that one; empty
// while it leaves that open, and then the part's own preference still says it.
std::string ruleSex(const RoleRule& rule);
// "male" or "female" for a skeleton the game draws people with ("phw", "ppdm"), by the last letter of its name; empty when
// that does not say. As bodySex (core/rig.h) says of that skeleton's file.
const char* skeletonSex(const std::string& body);

struct Role {
    std::string name;
    // Where this character stands in the scene, relative to the first: metres to the left and back, degrees of turn.
    float x = 0.f, z = 0.f, yaw = 0.f;
    // Whose part it is: "male", "female", or empty for anyone. Default casting puts people in parts made for them. The
    // part's own, whatever its rule says: a rule set and taken off again leaves it as it was (see packText).
    std::string sex;
    // Who may take it at all. As made, anyone: only a rule that asks something is written to the pack.
    RoleRule rule;
};

struct Clip {
    int role = 0;
    std::string motion;   // file under motions/
    std::string name;
    float start = 0.f;    // seconds on the timeline
    float length = 0.f;   // seconds on the timeline
    float in = 0.f;       // seconds into the motion
    float speed = 1.f;
    float blendIn = .25f, blendOut = .25f;
    bool loop = false;
    bool inPlace = false;  // Takes steady travel out, so a walk walks on the spot.
    bool shared = false;   // Placed where the file puts it, so characters animated together stay together.
    float x = 0.f, z = 0.f, yaw = 0.f, lift = 0.f;
    bool floor = true, contacts = true, clearance = true;
    // Set as it plays from its kind's settings (core/tuning.h), never saved: how far the hips carry the body across the
    // floor, and how far apart characters animated together stand, as multiples of the animation's own.
    float travel = 1.f, spacing = 1.f;
    float loopBlend = 0.f; // Timeline seconds to ease from the last pose after a wrap.
    bool holdLast = false; // Keep the last pose under the next clip's blend.
};

struct Sound {
    std::string file;     // file under sounds/
    std::string name;
    float start = 0.f, length = 0.f, in = 0.f;
    float volume = 1.f;
    bool loop = false;
    bool through = false;  // Plays on across a looping section instead of starting again with it.
    bool clock = false;    // Leads the timeline, so the animation keeps exact time with the music.
    // Which times round its looping section it plays, so a pattern can be longer than one lap: 1 every time round, 0 only
    // the first, N the laps where lap % N is `phase` (0 to N-1). Laps count from 0 as the section is entered.
    int every = 1, phase = 0;
    // Laps of its section it sits out before its pattern starts (0 to 64). The pattern still counts from the section's
    // first lap, so a sound that would start over the end of the stage before can sit out that stage's first lap alone
    // rather than one lap in every round of its pattern. Always 0 with `every` 0 (tidy): the first lap is its only one.
    int after = 0;
    // Whether it plays on this time round (0 the first; outside any section it is always 0).
    bool playsOnLap(int lap) const;
};

// An MMD camera on the timeline. While the user lets it, the free camera follows it: its MMD space is laid over the
// scene where the character it follows plays, at that character's size.
struct Camera {
    std::string file;     // the camera's VMD under cameras/, as it came
    std::string name;
    int role = 0;         // the character it frames
    float start = 0.f, length = 0.f, in = 0.f;
    float distance = 1.f; // how far it stands from what it looks at: a multiple of MMD's
};

// A camera placed in the scene, on the Camera lane: it stands at one point and looks at another, each fixed in the
// scene or on a character's body, so it can follow someone and keep them in view wherever the scene is played. It
// plays while the timeline is on it; a cue plays only when it is called (an action at a stage's trigger, or another mod).
struct Shot {
    struct Point {
        int role = -1;              // -1: a fixed place in the scene; otherwise on this character
        std::string spot = "head";  // where on them: a body spot (core/spots.h), or "feet" for where they stand
        // Metres to the left, up and back (behind): from the first character's place in the scene, facing the way they
        // face; or from the spot, in the character's own directions.
        float x = 0.f, y = 0.f, z = 0.f;
    };
    std::string name = "Shot";
    float start = 0.f, length = 4.f;
    Point eye{-1, "head", 0.f, 1.6f, -3.f};  // in front of the first character, at head height
    Point target{0, "chest", 0.f, 0.f, 0.f};
    float glide = 0.f;  // seconds it moves over from the view before it; 0 cuts
    float lag = .15f;   // seconds the camera trails what it follows; 0 keeps exactly with it
    bool cue = false;   // plays only when called, never at its place on the timeline
};

// Something done to a character or by another mod at a moment.
struct Event {
    int role = 0;
    float time = 0.f;
    int section = -1;     // Fires when this section's trigger is pressed instead of at a time; -1 for a time.
    std::string action;   // registered action, such as "hexappeal.outfit"
    std::string value, extra;
    std::string label;
    bool restore = true;  // Put back when the scene ends.
};

// Sections divide the timeline. A loop plays over and over and a hold keeps its last moment until its button is
// pressed; then the scene moves on.
struct Section {
    enum class Mode { once, loop, hold };
    std::string name;
    float start = 0.f, end = 0.f;
    Mode mode = Mode::once;
    std::string button;   // Its button's wording; empty for the pack's.
    bool finish = true;   // The button lets the loop play out first; otherwise it moves on at once.
    // How fast the whole stage plays - animation, sounds (at their own pitch), actions and holds alike: `speed`, times
    // a curve over the stage from its start (0) to its end (1). No curve: even.
    float speed = 1.f;
    struct Key { float at = 0.f, speed = 1.f; };
    std::vector<Key> curve;
    // How fast it plays at a point `along` it, 0 to 1.
    float speedAt(float along) const;
    struct Preset { const char* name; std::vector<Key> keys; };
    static const std::vector<Preset>& presets();
};

// Two body parts held together for a while: a hand on a wrist, two palms, a hand on a hip, a head on a shoulder. Where
// they meet comes from the bodies themselves, so hands of any size hold limbs of any girth on characters of any height.
struct Lock {
    enum class Mover { first, second, both, neither };
    int role = 0;                 // who holds
    std::string part = "r_hand";  // a body spot, by its id (see core/spots.h)
    int other = 1;                // whom
    std::string otherPart = "l_hand";
    float start = 0.f, length = 2.f;
    float blendIn = .3f, blendOut = .3f;
    // Whose part moves to the other's: `second` means the first leads and the second's part follows it, whatever its own
    // animation does - a held wrist goes where the holding hand goes. `both` meet half way; `neither` only closes spacing.
    Mover mover = Mover::second;
    float gap = 0.f;              // metres between the surfaces, beyond touching
    float spacing = .5f;          // how far the scene may move a character so the parts can meet, metres
    float strength = 1.f;
    // How much of the follower's body gives way once a held arm or leg is at the end of its range: 0 the limb alone, 1
    // the collarbone and back bend (and, lying down, the hips lift) as a person's would.
    float give = 1.f;
    float x = 0.f, y = 0.f, z = 0.f;  // by hand: left, up and forward of where they meet, from the second character
    std::string label;
};

// Something a character carries - whatever the game hangs on one of their carrying bones (core/spots.h, carryInfo): a
// sheathed sword, a shield on the back, what a hand holds - put on a part of theirs or of someone else for a while: a
// sword drawn to a hand, a shield onto an arm, a lantern handed over. Where it goes comes from the bodies as they move.
struct Attachment {
    int role = 0;                   // who carries it
    std::string object = "hip_l";  // which carrying bone of theirs (the player's sword)
    int other = 0;                  // whose part it goes to
    std::string to = "r_grip";      // a carrying bone of theirs (a hand's grip...) or a body spot (core/spots.h)
    float start = 0.f, length = 2.f;
    float blendIn = .3f, blendOut = .3f;
    // From there, in that part's own axes: metres, and degrees turned about them.
    float x = 0.f, y = 0.f, z = 0.f;
    float yaw = 0.f, pitch = 0.f, roll = 0.f;
    float size = 1.f;  // how big it is drawn: 1 as the game draws it, 0.1 to 5
    // The game's own sway as it moves. Off, it is fixed to the part it goes to: put there again at the last moment
    // before each frame is drawn, after the game has moved it, so it stays exactly still against that part.
    bool physics = true;
    std::string label;
    // How far it is put there `time` seconds into the timeline: 0 outside its block, easing in and out.
    float weightAt(float time) const;
};

// Moving and turning an object as it is seen, whichever way the part it goes to is turned. `partTurn` is that part's
// turn in the game's world (x y z w); `move` is metres in the world and `turn` a turn in the world about the object's
// own place. Its x, y, z and yaw, pitch, roll change so it lands there.
void nudgeAttachment(Attachment& a, const std::array<float, 4>& partTurn, const std::array<float, 3>& move,
                     const std::array<float, 4>& turn);
// The turn that takes the direction `from` toward `to` (any lengths), by `degrees` (x y z w).
std::array<float, 4> turnTowards(const std::array<float, 3>& from, const std::array<float, 3>& to, float degrees);
// The yaw, pitch and roll of a turn, in degrees, as an Attachment's are put together: roll, then pitch, then yaw.
std::array<float, 3> yawPitchRoll(const std::array<float, 4>& turn);

// Something done to the whole picture for a while - a fade to black and back, a white flash, colour drained or
// heightened, a tint, a blur, the focus held on a part of someone - easing in and out. Effects that overlap add up.
struct Effect {
    std::string kind = "fade";              // one of effectInfo's ids
    float start = 0.f, length = 2.f;
    float fadeIn = .5f, fadeOut = .5f;      // seconds it takes to come and go, within its length
    float amount = 1.f;                     // how much, as its kind takes it (effectInfo)
    std::array<float, 3> colour{0, 0, 0};   // a fade's or a tint's colour: red, green and blue, 0 to 1, as a picker shows them
    int role = 0;                           // a focus: on whom
    std::string spot = "head";              // on which part of them (core/spots.h)
    float radius = .3f;                     // and how many metres around it stay sharp
    std::string label;
    // How far it is on `time` seconds into the timeline: 0 outside its block, easing in and out.
    float weightAt(float time) const;
};

// The kinds of screen effect: its id, what it is called, what its amount is called, the amount's range, what it starts
// at and how it is shown, and whether it has a colour. In English: lang::tr draws what it is called and how its amount is
// shown, lang::trc("effect", ...) what the amount is called.
struct EffectInfo {
    const char* id;
    const char* label;
    const char* amount;
    float low, high, fallback;
    const char* format;
    bool colour;
};
int effectCount();
const EffectInfo& effectInfo(int index);
int effectIndex(const std::string& id);  // -1 for no such kind
// What the Studio calls one, in the player's language: its kind's name, a fade by its colour ("Fade to black", "Flash white").
std::string effectName(const Effect& effect);
// Ready-made effects, for the Studio's + Effect: what each is called and the effect it starts as.
struct EffectPreset {
    const char* name;
    Effect effect;
};
const std::vector<EffectPreset>& effectPresets();

// The picture this moment, every effect on it put together. As made, it changes nothing.
struct ScreenLook {
    std::array<float, 3> fadeColour{0, 0, 0};  // linear light, 1 the game's white
    float fade = 0.f;                          // how far the picture goes to it, 0 to 1
    std::array<float, 3> tintColour{1, 1, 1};  // linear light
    float tint = 0.f;
    float saturation = 1.f, hue = 0.f, exposure = 0.f, contrast = 1.f, warmth = 0.f;  // hue in degrees, exposure in stops
    float blur = 0.f;       // the whole picture: a share of its height
    float focusBlur = 0.f;  // away from the focus
    int focusRole = -1;     // whose part is in focus, -1 none
    std::string focusSpot = "head";
    float focusRadius = .3f;  // metres kept sharp around it
    std::array<float, 3> focusPlace{};  // where it is in the game's world, when the stage has placed it
    bool focusPlaced = false;
    float aberration = 0.f, vignette = 0.f, bars = 0.f;
    bool any() const;
};
// Puts one effect, `weight` of the way on, into the look.
void addEffect(ScreenLook& look, const Effect& effect, float weight);

// A face put on a character for a while: one of the game's own expressions (happy, anger, eyes closed...) or the mouth
// open, at a strength from 0 to 1, fading in and out along curves of its own. Expressions that overlap blend as whole
// faces: they add up to full strength and share the face past it, and an open mouth has the mouth's bones to itself.
struct Expression {
    enum class Ease { linear, smooth, easeIn, easeOut, sharp };
    int role = 0;
    std::string face = "happy";  // an expression's name (see faceNames), or "mouth open"
    // The part of the face it moves: empty for the whole face, or "brows", "eyes" or "mouth" alone (see faceParts), as
    // an MMD morph moves only its own part. The rest of the face stays the game's. The mouth open is always the mouth.
    std::string part;
    float start = 0.f, length = 2.f;
    float strength = 1.f;
    float fadeIn = .4f, fadeOut = .4f;  // seconds
    Ease easeIn = Ease::smooth, easeOut = Ease::smooth;
    // Plays the expression's own motion - its blinks and twitches - looping; off, it holds its strongest moment.
    bool play = false;
    std::string label;
    // How strongly it shows `time` seconds into the timeline: its strength through its fades. 0 outside it.
    float weightAt(float time) const;
};
// The expressions the game's faces have, for the Studio's list.
const std::vector<std::string>& faceNames();
// The parts of the face an expression can keep to, after the whole face (""): "brows", "eyes", "mouth".
const std::vector<std::string>& faceParts();
const char* easeName(Expression::Ease ease);  // in English: lang::trc("easing", ...) draws it
// A share 0 to 1 along a fade, eased.
float ease(Expression::Ease how, float share);

struct Pack {
    std::string id, name, author, about, version = "1.0";
    // What it was made from, for the Play window's lists: FBX, GLB, glTF, MMD, Skyrim HKX, SexLab, Studio. Empty for packs
    // made before F.A.P.S kept it.
    std::string source;
    std::vector<std::string> tags;
    std::vector<Role> roles;
    std::vector<Clip> clips;
    std::vector<Sound> sounds;
    std::vector<Camera> cameras;
    std::vector<Shot> shots;
    std::vector<Event> events;
    std::vector<Section> sections;
    std::vector<Lock> locks;
    std::vector<Expression> expressions;
    std::vector<Attachment> attachments;
    std::vector<Effect> effects;
    // What happens when it ends: characters stay where the animation leaves them, go back to where they started, or it
    // plays again. Loop is `repeat`; the two are kept the same.
    enum class Ending { start, stay, loop };
    Ending ending = Ending::start;
    bool repeat = false;  // Starts again at the end.
    // Set as it plays from its kind's settings (core/tuning.h), never saved: the whole scene's speed; how firmly and from
    // how far hands are taken to partners they touch; a stage that loops until Next stage moving on by itself after so
    // many times round or seconds (0 waits).
    float tempo = 1.f, reachStrength = 1.f, reachDistance = 1.f;
    int advanceLaps = 0;
    float advanceSeconds = 0.f;
    std::string button = "Next stage";  // The buttons' wording where a section has none of its own.

    // What a section's button says.
    const std::string& buttonOf(const Section& section) const { return section.button.empty() ? button : section.button; }
    // What a section's button says, with the stages' own names put in: {this} is this stage, {next} the one after it.
    std::string buttonFor(std::size_t section) const;

    float duration() const;
    // Keeps numbers in range and sections contiguous, and never reorders items. Safe on anything read from disk.
    void tidy();
};

std::string packText(const Pack& pack);
bool readPackText(const std::string& text, Pack& pack, std::string& error);
bool addPackTag(std::vector<std::string>& tags, std::string_view text);
std::vector<std::string> parsePackTags(std::string_view text);

// "male" or "female" when a name says so in a word of its own (Male 1, him, Woman, girl), else empty.
std::string sexInName(const std::string& text);
// Whose part a role is: as the pack says (its rule first), else as its name says, else as its clips' names agree
// ("Kiss - her"). Empty for anyone.
std::string roleSex(const Pack& pack, std::size_t role);

// Someone who could be cast: their sex as far as it is known ("male", "female" or empty), and whether they may be
// cast without being chosen (the player, or someone close by).
struct Candidate {
    std::string sex;
    bool offered = true;
};
// Fills a cast's open parts. `cast` per part: an index into `people`, or -1 when open; `fixed` per part: chosen by hand
// (or playing), never changed. People come in order, the player first and then the nearest; each offered person not
// in the cast yet takes the open part that suits them best: one made for their sex, then one made for anyone, then
// any. Someone who suits no open part waits while someone after them, close by, suits one (the player never waits),
// and then takes what is left. Then the parts it filled itself swap people when that suits both better, as when a body
// turns out to be a woman's after all. Nobody is left out of a part for their sex alone.
// `suits`, when given, has the last word on how well someone suits a part: told the part, the person and what their sex
// alone makes it (0 made for the other, 1 nothing says, 2 made for them), it answers with that or its own, below 0 for
// someone who may not take the part. That is how the parts' rules are kept (core/cast.h).
using PartSuits = std::function<int(std::size_t part, std::size_t person, int bySex)>;
void fillParts(const Pack& pack, const std::vector<Candidate>& people, std::vector<int>& cast, const std::vector<bool>& fixed,
               const PartSuits& suits = {});

// A pack folder holds pack.json, motions/, sounds/ and, when it has cameras, cameras/.
// Told after this library reads or writes a pack's file (`wrote` true for a write): the mod keeps a fingerprint of each
// file as it last saw it, so it can tell when someone else changed one. None by default; any thread.
using FileObserver = void (*)(const std::filesystem::path& file, bool wrote);
void observeFiles(FileObserver observer);
// `patience`: how long to try while something else has its pack.json open (core/replace.h).
bool savePack(const std::filesystem::path& folder, const Pack& pack, std::string& error, std::chrono::milliseconds patience = std::chrono::milliseconds(200));
bool loadPack(const std::filesystem::path& folder, Pack& pack, std::string& error);
// Writes a folder's pack to one file for sharing. Only files the pack uses are included.
bool exportPack(const std::filesystem::path& folder, const Pack& pack, const std::filesystem::path& file, std::string& error);
// Unpacks a shared file into a folder of its own under `library`; returns that folder, or empty with a reason.
// `installed`: the pack as it came, whatever has been written over its pack.json since.
std::filesystem::path installPack(const std::filesystem::path& file, const std::filesystem::path& library, std::string& error, Pack* installed = nullptr);

// A short folder-safe name.
std::string safeName(std::string text);
// Whether a name found in a pack may be used as a file name: one plain component of a kind packs carry.
bool safeFile(const std::string& name);

}
