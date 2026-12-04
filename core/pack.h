#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

// A pack: everything one animation scene needs, in one folder or one .fapspack file. Characters (roles) each have a
// lane of animation clips; sounds, actions and sections share the same timeline.
namespace faps {

struct Role {
    std::string name;
    // Where this character stands in the scene, relative to the first: metres to the left and back, degrees of turn.
    float x = 0.f, z = 0.f, yaw = 0.f;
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
};

struct Sound {
    std::string file;     // file under sounds/
    std::string name;
    float start = 0.f, length = 0.f, in = 0.f;
    float volume = 1.f;
    bool loop = false;
    bool through = false;  // Plays on across a looping section instead of starting again with it.
    bool clock = false;    // Leads the timeline, so the animation keeps exact time with the music.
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

// A face put on a character for a while: one of the game's own expressions (happy, anger, eyes closed...) or the mouth
// open, at a strength from 0 to 1, fading in and out along curves of its own. Expressions that overlap add together.
struct Expression {
    enum class Ease { linear, smooth, easeIn, easeOut, sharp };
    int role = 0;
    std::string face = "happy";  // an expression's name (see faceNames), or "mouth open"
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
const char* easeName(Expression::Ease ease);
// A share 0 to 1 along a fade, eased.
float ease(Expression::Ease how, float share);

struct Pack {
    std::string id, name, author, about, version = "1.0";
    std::vector<Role> roles;
    std::vector<Clip> clips;
    std::vector<Sound> sounds;
    std::vector<Event> events;
    std::vector<Section> sections;
    std::vector<Lock> locks;
    std::vector<Expression> expressions;
    // What happens when it ends: characters stay where the animation leaves them, go back to where they started, or it
    // plays again. Loop is `repeat`; the two are kept the same.
    enum class Ending { start, stay, loop };
    Ending ending = Ending::start;
    bool repeat = false;  // Starts again at the end.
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

// A pack folder holds pack.json, motions/ and sounds/.
bool savePack(const std::filesystem::path& folder, const Pack& pack, std::string& error);
bool loadPack(const std::filesystem::path& folder, Pack& pack, std::string& error);
// Writes a folder's pack to one file for sharing. Only files the pack uses are included.
bool exportPack(const std::filesystem::path& folder, const Pack& pack, const std::filesystem::path& file, std::string& error);
// Unpacks a shared file into a folder of its own under `library`; returns that folder, or empty with a reason.
std::filesystem::path installPack(const std::filesystem::path& file, const std::filesystem::path& library, std::string& error);

// A short folder-safe name.
std::string safeName(std::string text);
// Whether a name found in a pack may be used as a file name: one plain component of a kind packs carry.
bool safeFile(const std::string& name);

}
