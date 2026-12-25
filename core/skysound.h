#pragma once

#include "skydata.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The sounds a Skyrim scene had in its own framework, worked out for F.A.P.S's import: which of SexLab's or OStim's
// sounds apply, which voice each character gets, an OSoundtracks song for an OStim scene, where the animation's beats
// fall (the moments two bodies meet, found from the motion), and where each sound goes on a stage's loop. Pure logic
// over skydata.h's roots: nothing here decodes or plays a sound, so all of it can be tested without the game. What it
// reads comes from other people's mods, so every count and size is capped and anything that doesn't add up is left
// out, with a reason where the player would want one.
namespace faps::skyrim {

// ---- What plays -------------------------------------------------------------------------------------------------------

// SexLab's sound effects: squishing, sucking, both mixed, squirting (also its orgasm effect).
enum class Effect { none, squish, suck, mix, squirt };
const char* effectName(Effect effect);  // "none", "squish", "suck", "mix", "squirt"

enum class Intensity { mild, medium, hot };

// Futa characters use female voices, as SexLab does.
enum class Sex { female, male, creature };

// One character's voice. Files are relative to Data as their root lists them (.wav, .xwm or .fuz): read them from the
// framework's root (SexLabSounds::root, OStimSounds' Data::holding()).
struct Voice {
    std::string name;    // as the framework shows it: "Classic", "Calm", "Seductive", "Shy (Alt)", "OStim female"
    std::string folder;  // where its files are, relative to Data, for notes
    bool female = true;
    bool classic = false;  // one of SexLab's classic voices: medium stands in for mild when the character is submissive
    std::vector<std::string> mild, medium, hot, muffled, orgasm, muffledOrgasm;
    // Seconds of quiet after each moan (muffled or not); 0 keeps SexLab's pace (moanDelay()). OStim's voice sets may
    // set their own.
    float delay = 0.f, muffledDelay = 0.f;
    // Its muffled sounds are for a mouth busy with oral sex, not a kiss: OStim's default female set plays a sucking
    // sound there, behind a condition F.A.P.S can't test.
    bool muffledOralOnly = false;
    // The moans for an intensity; one with no files falls back to the nearest that has some.
    const std::vector<std::string>& moans(Intensity intensity) const;
};

// ---- SexLab's sound sets ----------------------------------------------------------------------------------------------

// Sound\fx\SexLab as SexLab (1.6x or P+) lays it out, taken whole from the first root that has it.
struct SexLabSounds {
    bool found = false;
    std::size_t root = 0;          // in Data::roots(): read every file from here
    std::filesystem::path folder;  // that root's folder, for notes
    bool styles = false;           // SexLab P+'s voice styles (vfx) are there
    std::vector<std::string> squish, suck, squirt;  // fxSex01 (without 002, which SexLab never plays), fxOral01, fxOrgasm01
    // The classic female voices (vFemaleMoan01..), the classic male ones (vMaleMoan01..), then P+'s female styles.
    std::vector<Voice> voices;
    std::vector<std::string> effect(Effect effect) const;  // mix: squish and suck together
};
SexLabSounds sexLabSounds(const Data& data);

// ---- OStim's sounds ---------------------------------------------------------------------------------------------------
// Read from OStim Standalone's data (SKSE\Plugins\OStim\actions and voice sets, the descriptors in OStim.esp) as its
// README files describe them. F.A.P.S reads them from the player's own install; none of it is shipped.

struct OStimForm {
    std::string plugin;  // "OStim.esp"
    std::uint32_t id = 0;
};

// What an action does for the one in a role (action actor, target or performer). ostimRoles() fills `oral` for a
// scene's characters: their mouth is busy with oral sex (not a kiss).
struct OStimRole {
    bool moan = false, muffled = false, oral = false;
};

struct OStimSound {
    std::string type;  // "peak" (plays on each of the action's peaks), "bonedistance", "loop"; others are kept, unused
    OStimForm sound;   // the sound descriptor
    std::vector<std::string> files;  // its files that are there, relative to Data (filled by ostimSounds())
    std::vector<std::string> actorBones, targetBones;  // bonedistance: plays when these come closest (or furthest)
    bool inverse = false;
    float minInterval = 0.f, maxInterval = 0.f;  // seconds between triggers it accepts, 0 when not set
    float delay = 0.f;                           // loop: seconds of quiet after each
    bool muteWithActor = false, muteWithTarget = false, playerThreadOnly = false;
};

struct OStimActionType {
    std::string name;  // lower case, as its file is named: "vaginalsex"
    std::vector<std::string> aliases, tags;
    OStimRole actor, target, performer;
    std::vector<OStimSound> sounds;
    std::string peak;  // how its peaks are found: "bonedistance", "loop" or "" for none
    std::vector<std::string> peakActorBones, peakTargetBones;
    bool peakInverse = false;
    float peakInterval = 0.f;  // loop peaks: seconds apart
};
// An action's file. False with a reason when it isn't one; `name` is what its file is called.
bool readOStimAction(std::string_view text, std::string_view name, OStimActionType& out, std::string& error);

struct OStimVoiceSound {
    OStimForm sound;
    bool conditional = false;  // it has a condition (a perk) F.A.P.S can't test
    float interval = 0.f;      // moanIntervalOverride, seconds; 0 when not set
};
struct OStimVoiceSet {
    std::string name;  // its "name", or its file's name
    OStimForm target;  // id 1: everyone female, id 0: everyone male; else one character or voice type
    std::vector<OStimVoiceSound> moan, muffled, climax, muffledClimax;
};
bool readOStimVoiceSet(std::string_view text, std::string_view name, OStimVoiceSet& out, std::string& error);

// OStim's own moan interval is a setting in its menu, not in its data, so its voices moan at SexLab's pace
// (moanDelay()) unless a voice set gives a moanIntervalOverride.
struct OStimSounds {
    bool found = false;
    std::size_t root = 0;  // in Data::roots(), where its json files are (each sound file: Data::holding(file, ..., this))
    std::filesystem::path folder;
    std::map<std::string, OStimActionType> actions;  // by name
    std::map<std::string, std::string> aliases;      // alias -> action name
    std::vector<Voice> voices;                       // every voice set with sounds
    int defaultFemale = -1, defaultMale = -1;        // in voices
    std::vector<std::string> problems;               // files left out, "<file>: <reason>"
    // An action type as a scene names it (any case, an alias too); null for one OStim doesn't know, which OStim plays
    // as its empty default action.
    const OStimActionType* action(std::string_view type) const;
};
OStimSounds ostimSounds(const Data& data);

// An action as an OStim scene lists it. -1 for target or performer: the actor, as OStim takes it.
struct SceneAction {
    std::string type;
    int actor = 0, target = -1, performer = -1;
    bool muted = false;  // the scene mutes its sounds
};
// Who moans in an OStim scene, and muffled or not: from OStim's action table when it was found, else from a short list
// of action names F.A.P.S knows (everyone taking part in sex moans; a mouth busy with oral sex or a kiss is muffled).
std::vector<OStimRole> ostimRoles(const OStimSounds& sounds, const std::vector<SceneAction>& actions, int roles);

// ---- Effect choice ----------------------------------------------------------------------------------------------------

// SexLab Animation Loader's sound names, any case: "Squishing", "Sucking", "SexMix", "Squirting", "none". Nothing for an
// empty or unknown name, so the next thing asked decides.
std::optional<Effect> slalEffect(std::string_view sound);
// A SexLab stage's effect, the first that says: the SLAL stage's sound, the SLAL scene's sound, P+'s position tags
// (oral and penetration: mix; oral: suck; penetration: squish), P+'s stage tags (the same); else none. Never P+'s own
// "always squish" fallback: a kiss stays quiet.
Effect stageEffect(std::string_view stageSound, std::string_view sceneSound, const std::vector<std::vector<std::string>>& positionTags,
                   const std::vector<std::string>& stageTags);
// P+ position tags that mean the mouth is busy (aOral, aLickingShaft, aDeepthroat, aSuckingToes).
bool mouthBusy(const std::vector<std::string>& positionTags);
bool hasTag(const std::vector<std::string>& tags, std::string_view tag);  // any case
// SexLab's effect for an OStim scene when OStim's own sounds aren't there: from the actions' tags (OStim's table) or
// their names.
Effect ostimEffectKind(const OStimSounds& sounds, const std::vector<SceneAction>& actions);

// ---- OSoundtracks: songs for OStim scenes -----------------------------------------------------------------------------

struct Soundtrack {
    std::string key, name;  // as the ini writes them: SoundKey = key|name|playback
    bool loop = false;      // playback "loop"; empty or a number plays it once
    std::string file;       // relative to Data, in `root`; empty when it can't be used (see problem)
    std::size_t root = 0;   // in Data::roots()
    std::string ini;        // the ini's file name
    std::string problem;    // why there's no file
};
// SoundKey lines of an OSoundtracks_*.ini (';' starts a comment; any case and spacing). Files are left to soundtracks().
std::vector<Soundtrack> readSoundtracks(std::string_view text);
// Every root's OSoundtracks_*.ini, each song found in its own root's Sound\OSoundtracks: a name without an extension
// as .wav, then .mp3. OGG songs aren't supported: they come back with a problem saying so.
std::vector<Soundtrack> soundtracks(const Data& data);
// The song for an OStim scene: the longest key that starts the scene's id (its file's name, "ShadowmanBallroombachata-1")
// or one of its speeds' animations ("ShadowmanBallroombachata_1"), any case. Null when none does. A start, not the whole
// name: Ballroom Dancing's keys ("ShadowmanBallroombachata") are none of its scenes' ids or animations, and OSoundtracks
// plays the song as OStim enters the dance; the dance's second scene ("-2") gets it too.
const Soundtrack* soundtrackFor(const std::vector<Soundtrack>& tracks, std::string_view scene, const std::vector<std::string>& animations);

// ---- Beats ------------------------------------------------------------------------------------------------------------

using Point = std::array<float, 3>;

// One character's parts over one lap, metres in the scene's space, sampled evenly from the lap's start (60 a second is
// plenty): sample i is at i * lap / count. A part the character doesn't have (no clip, no bone) stays empty; a part with
// another count of samples than its partner's, or with a sample that isn't a number, counts as missing. The feet are
// best sampled at the toes (core/rig.h sLToe, sRToe), the bones OStim's footjob names and the part that rubs, and at
// the ankles (sLFoot, sRFoot) where a clip has no toes.
struct RoleMotion {
    std::vector<Point> pelvis, head, leftHand, rightHand, leftFoot, rightFoot;
};

// Distances between two characters: a's pelvis to b's (squish), a's head to b's pelvis (suck), a's nearer hand to b's
// pelvis (hand), a's nearer foot to b's pelvis (foot).
enum class Signal { pelvis, mouth, hand, foot };

struct Beats {
    std::vector<float> times;  // seconds into the lap, in [0, lap), in order
    float range = 0.f;         // how far the distance moves over the lap, metres, top to bottom
    Signal signal = Signal::pelvis;
    int a = -1, b = -1;  // the characters it came from; -1 when no pair has the parts
    bool rhythm() const { return !times.empty(); }
};

constexpr float minRhythm = .02f;     // a distance moving less than this has no rhythm
constexpr float minProminence = .015f;  // a beat dips at least this far (and a quarter of the range)
constexpr float minBeatGap = .2f;     // seconds between beats

// The beats in one distance signal over a lap: its dips (its peaks when `inverse`), going round the lap, each deep
// enough against what's around it and at least minBeatGap from a deeper one. No beats when it moves less than minRhythm.
Beats beatsOf(const std::vector<float>& distance, float lap, bool inverse = false);
// The beats of a signal between two characters, or (a or b -1) of the pair whose distance moves most. A character
// named as both a and b is paired with itself (a hand on its own pelvis: OStim's malemasturbation names no target); the
// search for the pair never pairs one with itself. Where no pair has feet (they weren't sampled), the foot signal
// follows the pelvises instead, and says so in Beats::signal.
Beats findBeats(const std::vector<RoleMotion>& roles, float lap, Signal signal, int a = -1, int b = -1, bool inverse = false);
// The beats for an effect: squish, squirt and none from the pelvises, suck from head to pelvis, mix from both together.
Beats effectBeats(const std::vector<RoleMotion>& roles, float lap, Effect effect);

// OStim's sound for a scene's actions, when its data was found: the first action not muted with a sound that has files,
// and whose motion makes its beats. OStim plays a "peak" sound on every peak and a "bonedistance" one each time the
// bones part again, so long as the stroke before took between its minInterval and maxInterval (OStim Standalone's
// PeakSoundPlayer and BoneDistanceSoundPlayer); neither waits for the sound before to finish.
struct OStimEffect {
    std::string action;
    std::vector<std::string> files;
    // From the bones it names: fingers and hands -> hand, head and mouth -> mouth, feet and toes -> foot (a footjob),
    // anything else -> pelvis.
    Signal signal = Signal::pelvis;
    bool inverse = false;  // on the furthest moments, not the closest
    int actor = 0, target = 0;
    enum class Timing { beats, after, every } timing = Timing::beats;
    float seconds = 0.f;  // after: quiet after each one; every: start to start
    // bonedistance: seconds the stroke before has to have taken, at least (OStim's 50 ms unless the sound sets
    // minInterval) and at most (maxInterval; 0 for any).
    float strokeMin = 0.f, strokeMax = 0.f;
};
std::optional<OStimEffect> ostimEffect(const OStimSounds& sounds, const std::vector<SceneAction>& actions, int roles);

// ---- Planning a stage -------------------------------------------------------------------------------------------------

constexpr float effectVolume = .9f, moanVolume = 1.f, climaxVolume = 1.f;
constexpr float throughMargin = .25f;  // a block ends this much before its sound does, so it never starts its tail again
constexpr float patternSeconds = 20.f;  // a stage's sounds repeat after about this long
constexpr int maxPatternLaps = 64;
constexpr int maxAfter = 64;  // the most laps a block sits out (core/pack.h Sound::after reads no more)
// A character's first moan in a stage starts at least this long after its voice from the stage before has ended: a
// breath, so the two are heard as two and not one run on, and room for a frame's lateness and the times' rounding.
// Any longer would only keep more of the new stage's first lap quiet.
constexpr float voiceBreath = .25f;

// The laps a stage's pattern of sounds spans: about patternSeconds, 1 to maxPatternLaps.
int patternLaps(float lap);
// SexLab's quiet after each moan: 4 s female, 5 s male, 3 s creature, 0.2 s less each stage, never under 0.8 s.
float moanDelay(Sex sex, int stage);
// How hot a character moans: by the stage's place among the scene's stages (first third mild, middle medium, last
// third hot; the climax stage hot), a classic voice's mild made medium when submissive, then one step hotter on a P+
// posfast stage and one milder on posslow.
Intensity moanIntensity(int stage, int stages, bool climax, bool submissive, bool classic, bool fast, bool slow);

struct PlanRole {
    Sex sex = Sex::female;
    const Voice* voice = nullptr;  // null: no voice
    bool silent = false;           // no moans this stage (SLAL's per-stage silent)
    bool mouthBusy = false;        // muffled moans, or none where the voice has no muffled set
    bool kissOnly = false;         // the mouth is busy with a kiss only (see Voice::muffledOralOnly)
    bool submissive = false;
    bool climax = false;  // climaxes as the stage starts (when the stage is a climax stage)
    bool fast = false, slow = false;  // P+'s posfast / posslow
    // Seconds into this stage until which this character's voice from the stage before still plays (voiceTails() of
    // that stage's plan; 0 for the scene's first stage). No moan of its starts before that and voiceBreath, so it never
    // voices two moans at once as the stage changes: in a looping stage the pattern stays as it would be and the moans
    // too early sit out those first laps (SoundCue::after); a stage that plays once starts its first moan later. Its
    // orgasm doesn't wait: SexLab's doesn't either.
    float busyUntil = 0.f;
};

struct EffectTrack {
    std::vector<std::string> files;
    // beats: on the beats, or SexLab's own timer when there's no rhythm; after: one after another with `seconds` of
    // quiet between (OStim's loop sounds); every: one each `seconds`, start to start (OStim's loop peaks).
    OStimEffect::Timing timing = OStimEffect::Timing::beats;
    float seconds = 0.f;
    // beats: seconds between the starts of two effects, at least, beside waiting for the one before to have 90%
    // played. 1.2 s suits SexLab's long squishes; OStim plays its sounds on every peak, so 0 for its sounds.
    float minGap = 1.2f;
    // beats: an effect only on a beat that comes this many seconds after the beat before, at least and at most (0 for
    // any): OStim's minInterval and maxInterval on a bonedistance sound. No beat qualifying means no effects at all.
    float strokeMin = 0.f, strokeMax = 0.f;
};
// The track for OStim's sound: its files and timing, no fixed gap, and its stroke limits. The importer sets
// StageSounds::effects to this for an OStim scene; SexLab's effects need only `files`.
EffectTrack effectTrack(const OStimEffect& effect);

struct StageSounds {
    float lap = 0.f;  // the stage's section, seconds: its sounds start again each time it goes round
    // The stage plays once and moves on (a SexLab P+ fixed_len stage, an OStim transition): its plan is one lap, and
    // nothing in it has to keep its gaps to a next time round. The importer sets it for a section that doesn't loop.
    bool once = false;
    // This stage's place in the scene (0 first) and how many of the scene's stages aren't climax stages: the climax
    // stage comes after them.
    int stage = 0, stages = 1;
    bool climax = false;  // a climax stage: SexLab's orgasm effect and the voices' orgasms, on the first lap only
    std::vector<PlanRole> roles;
    Beats beats;
    EffectTrack effects;
    std::vector<std::string> climaxEffects;  // SexLab's orgasm effect (SexLabSounds::squirt), one for each who climaxes
    std::uint64_t seed = 0;                  // soundSeed(pack, stage)
    // A file's length in seconds, as decoded; 0 (or less) leaves the file out.
    std::function<float(const std::string& file)> length;
};

struct SoundCue {
    enum class Kind { effect, moan, climax };
    Kind kind = Kind::effect;
    int role = -1;     // the character it belongs to; -1 for the scene's effects (the orgasm effect too)
    std::string file;  // as given in the input
    // Where the importer puts the block: from `start` seconds into the stage's section, `length` long (cut at the
    // section's end and kept throughMargin shorter than the sound), playing through loops, on the laps `every` and
    // `phase` say (core/pack.h Sound). every 0: the first lap only.
    float start = 0.f, length = 0.f, volume = 1.f;
    int every = 1, phase = 0;
    // Laps of the section it sits out before it plays at all: a moan that would start under its character's voice
    // from the stage before (PlanRole::busyUntil) waits for the pattern's next time round. The importer copies it to
    // core/pack.h Sound::after. 0 for every other cue; at most maxAfter (a moan that would have to sit out more is left
    // out of the plan), in practice a few.
    int after = 0;
    float at = 0.f;          // seconds into the pattern
    float fileLength = 0.f;  // the sound's own length
};

struct SoundPlan {
    int laps = 1;  // the pattern's length in laps
    std::vector<SoundCue> cues;  // by time in the pattern
    // For each character, how far its voice from the stage before (PlanRole::busyUntil) runs past this stage's first
    // lap, 0 where it doesn't: a stage left after one lap passes that on to the next (voiceTails()). A stage too short
    // or too long to plan, which gets no cues, passes it on too.
    std::vector<float> carried;
};

// Where a stage's sounds go. Effects start on beats, one at a time: the next waits until the last has 90% played and
// at least EffectTrack::minGap has passed; with no rhythm, SexLab's timer (the first at 3.5 s, then every 3.5 to 4.5 s).
// Each voice moans at its pace (moanDelay(), or the voice's own), starting on a beat when one comes within 0.6 s after
// it is due, and none before PlanRole::busyUntil and voiceBreath (SoundCue::after). The pattern repeats seamlessly: the
// gaps hold across its end too. Nothing starts in a lap's last 0.1 s, where the importer would move it: a start there
// goes to the next lap's start, or on the pattern's last lap (and in a stage that plays once) a moment earlier, as does
// a climax's orgasm (one whose own moment, 0.1 s and 0.35 s more for each before it, isn't in the lap is left out).
// Files are picked from a seeded shuffle, no file twice in a row: nor a moan straight after its character's orgasm in
// the same file, nor (where the set has more than two files) the pattern's last in its first's file as it comes round.
// The same input always gives the same plan.
SoundPlan planStage(const StageSounds& stage);

// How long each character's voice from a planned stage plays on into the next stage, seconds, whichever of the
// pattern's laps the stage ends on: the most any of its moans or orgasms runs past the end of its lap (start +
// fileLength - lap), or its voice from the stage before past this one's first lap (SoundPlan::carried), 0 where none
// does. One for each of `roles` characters. Give them to the next stage's PlanRole::busyUntil.
std::vector<float> voiceTails(const SoundPlan& plan, float lap, std::size_t roles);

// ---- Voices for a scene -----------------------------------------------------------------------------------------------

// A seed from a pack's name, a stage and a role, so an import picks the same every time.
std::uint64_t soundSeed(std::string_view pack, int stage = -1, int role = -1);
// The voice for each role from `voices`: one of its sex, picked by soundSeed(pack, -1, role), each voice at most once
// in a scene while others of that sex are left. -1 for a creature or when there's no voice of its sex.
std::vector<int> pickVoices(const std::vector<Voice>& voices, const std::vector<Sex>& roles, std::string_view pack);
// "Female 1 Seductive, Male 1 Calm": each role's name and its voice's, leaving out roles without a voice.
std::string voiceSummary(const std::vector<std::string>& roleNames, const std::vector<const Voice*>& voices);

}  // namespace faps::skyrim
