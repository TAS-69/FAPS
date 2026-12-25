#pragma once

#include "motion.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Skyrim's adult animation packs, read where they lie: SexLab Animation Loader's scene lists (SLAnims\json\*.json) and
// the FNIS lists that name each actor's clip for each stage. The clips themselves are .hkx (core/hkx.h).
namespace faps::skyrim {

// Skyrim's unit in metres: 1.42875 cm.
constexpr float unit = .0142875f;

struct ClipSound {
    std::string file;
    float start = 0.f, length = 0.f, volume = 1.f;
};

struct ClipMedia {
    std::vector<FaceCue> faces;
    std::optional<std::vector<ClipSound>> sounds;  // explicit audio cues, including an empty array
};

bool parseClipMedia(std::string_view source, ClipMedia& out, std::string& error);
bool isClipMediaPath(const std::filesystem::path& path);
// An absent companion is normal. A present companion with invalid data is reported independently of its clip.
bool readClipMedia(const std::filesystem::path& clip, ClipMedia& out, std::string& error);

struct Stage {
    std::string event;  // <id>_A<actor>_S<stage>, the FNIS event naming the clip
    // Where the actor stands this stage, from the scene's centre: Skyrim units forward, to the side and up, degrees turned.
    float forward = 0.f, side = 0.f, up = 0.f, rotate = 0.f;
    bool silent = false, openMouth = false, strapOn = false;
    int sos = 0;  // the schlong's bend this stage (SOS/TNG), when set
    bool hasSos = false;
};

struct Actor {
    std::string type;  // Male, Female, CreatureMale, CreatureFemale
    std::string race;  // creatures only
    int cum = 0;
    std::vector<Stage> stages;
    bool creature() const { return type.rfind("Creature", 0) == 0; }
    bool female() const { return type == "Female" || type == "CreatureFemale"; }
};

struct StageInfo {
    int number = 0;
    float timer = 0.f;  // seconds, 0 when the pack leaves it to SexLab
    std::string sound;
};

struct Scene {
    std::string id, name, tags, sound, creatureRace, error;
    std::vector<Actor> actors;
    std::vector<StageInfo> stages;
    std::size_t stageCount() const;
    float timerOf(std::size_t stage) const;  // 0 when not set
};

struct Category {
    std::string name;
    std::vector<Scene> scenes;
};

// A SexLab Animation Loader scene list. False with a reason when the text is not one.
bool readSlal(std::string_view text, Category& out, std::string& error);

// An FNIS list: each event's clip file as written, keyed by the event in lower case, with any animated objects (-o).
struct FnisEntry {
    std::string file;
    std::vector<std::string> objects;
};
std::unordered_map<std::string, FnisEntry> readFnisList(std::string_view text);

// The clips a pack's scene list can use, by event in lower case: from the FNIS lists under the pack's
// meshes\actors\character\animations, and every .hkx there by its own name.
struct Clips {
    std::unordered_map<std::string, std::filesystem::path> byEvent;
    std::unordered_map<std::string, std::vector<std::string>> objects;
    std::filesystem::path folder;  // where they were looked for
};
Clips findClips(const std::filesystem::path& sceneList);

// Whether a JSON file is a SexLab Animation Loader scene list (it lists "animations" with "actors").
bool looksLikeSlal(const std::filesystem::path& file);

// ---- OStim NG: one scene a file, SKSE\Plugins\OStim\scenes\**\*.json --------------------------
// Each speed is an animation of its own; actor N's clip is the FNIS event <animation>_<N>.
struct OStimActor {
    std::string sex;  // male, female, any
    int sosBend = 0;
    bool hasSosBend = false;
    float scale = 1.f;
    bool feetOnGround = true;
    std::vector<std::string> tags;
};
struct OStimAction {
    std::string type;  // vaginalsex, kissing, holdinghand...
    int actor = 0, target = -1, performer = -1;
    bool muted = false;  // the scene keeps the action's sounds quiet
};
struct OStimSpeed {
    std::string animation;
    float playbackSpeed = 1.f;
};
struct OStimScene {
    std::string name, modPack, destination, furniture;
    float length = 0.f;
    int defaultSpeed = 0;
    std::vector<OStimSpeed> speeds;
    std::vector<OStimActor> actors;
    std::vector<OStimAction> actions;
    std::vector<std::string> tags, leadsTo;
    bool transition() const { return !destination.empty(); }
};
bool readOStimScene(std::string_view text, OStimScene& out, std::string& error);

// ---- SexLab P+: SexLab Scene Builder files, SKSE\SexLab\Registry\Source\*.slsb.json ------------
// Offsets are Skyrim's own axes: x to the right, y forward, z up, r degrees turned.
struct Offset {
    float x = 0.f, y = 0.f, z = 0.f, r = 0.f;
};
struct SlsbPosition {
    bool male = false, female = false, futa = false, submissive = false;
    std::string race;
    float scale = 1.f;
    bool human() const { return race.empty() || race == "Human"; }
};
struct SlsbStagePosition {
    std::vector<std::string> events;
    std::string objects;  // animated objects, comma-separated
    Offset offset;
    bool climax = false;
    bool stripEverything = false, stripNothing = false;
    std::vector<std::string> tags;  // what this position does this stage: pVaginal, aOral... (its sounds go by them)
};
struct SlsbStage {
    std::string id, name;
    std::vector<SlsbStagePosition> positions;
    std::vector<std::string> tags, next;  // where the scene can go on from here
    float fixedLength = 0.f;               // seconds, 0 to wait for the player
};
struct SlsbScene {
    std::string id, name, root;
    std::vector<SlsbPosition> positions;
    std::vector<SlsbStage> stages;
    std::vector<std::string> tags, furniture;
    Offset furnitureOffset;
    // The stages from the root, each going on to its first way on, each once.
    std::vector<const SlsbStage*> path() const;
    bool branches() const;  // a stage has more than one way on
};
struct SlsbPack {
    std::string name, author;
    std::string prefix;  // prefix_hash: a P+ pack's own FNIS lists put it before every event name
    std::vector<SlsbScene> scenes;
};
bool readSlsb(std::string_view text, SlsbPack& out, std::string& error);

// Which of the scene files above a JSON file is, by its contents.
enum class SceneFile { none, slal, ostim, slsb };
SceneFile sceneFileKind(const std::filesystem::path& file);

std::string lower(std::string_view text);

}
