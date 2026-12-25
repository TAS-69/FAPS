#pragma once

#include <cstdint>
#include <string>
#include <vector>

// What a timeline event can do: show or hide outfit parts, change Hex Appeal outfits, and anything another mod has
// registered through the SDK. Every change is put back when the scene ends unless its event says otherwise.
namespace faps::actions {

// All it says is in English, as packs and other mods have it: lang::tr draws it.
struct Info {
    std::string id, label, group;
    std::string valueLabel, valueHint;  // empty label: takes no value
    std::string extraLabel, extraHint;
    std::vector<std::string> extraChoices;  // values "0", "1", ... in order; empty for free text
    bool available = true;
    std::string why;  // when not available
};
std::vector<Info> list();

// What an action's value says of hiding: "0", "off", "no" and "show" show again; anything else hides.
inline bool yes(const std::string& value) { return !(value == "0" || value == "off" || value == "no" || value == "show"); }

// Game thread. `restore` remembers what was there before, for undo.
void run(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore);
// Game thread. Puts back everything remembered, latest first, and with it whatever hideGear has hidden.
void undoAll();
// The full-gear toggle (stage::hideGear). Game thread, every frame, with everyone whose gear is to be out of the picture
// now: whoever is new among them has everything they wear and carry hidden - outfit, underwear, weapons and gear, and the
// parts in no group of their own, never the body - and whoever is no longer there has it back, each part as the game
// last asked for it, or as the pack's own actions or the Outfit panel want it. Other mods' handlers and Hex Appeal hear
// outfit.hide, outfit.underwear and outfit.gear, as from a pack's timeline. Meanwhile what the pack does to the same
// clothes is kept, and shows once the toggle is off.
void hideGear(const std::vector<std::uintptr_t>& actors);
// Any thread: runs undo at the next tick if the scene's world went away.
bool anythingToUndo();

// Game thread, every frame: keeps parts the scene hid hidden.
void tick();
// Game thread. Puts back one change an earlier session's scene left (journal.h): false when it cannot be yet (the character
// or the mod is not there yet), and for what is asked of Hex Appeal, which answers on a thread of its own: the journal is
// told there, once it has (journal::settled). `late`: the world has been up for minutes, and what Hex Appeal still does not
// know by now - an outfit taken out of the game since - it never will.
bool putBack(const std::vector<std::string>& fields, bool late = false);

// Another mod's own way of doing one of these actions - its transmog, its item hider. Tried before Hex Appeal and before
// FAPS's own; returns nonzero when it took the action. `undo` is 1 when the scene ends and the change goes back.
using Handler = int (*)(void* user, void* actor, const char* action, const char* value, const char* extra, int undo);
bool addHandler(const std::string& action, Handler handler, void* user);
bool removeHandler(const std::string& action, Handler handler, void* user);
// Runs an action at once, outside any scene, without putting it back. Game thread.
void runNow(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra);

// Registered by other mods (see sdk/include/faps.h). The callback runs on the game thread.
using Callback = void (*)(void* user, void* actor, const char* value, const char* extra, int undo);
bool add(const std::string& id, const std::string& label, const std::string& group, const std::string& valueLabel, Callback callback, void* user);
bool remove(const std::string& id);

// The first-person view's own head (game/director.h). Any thread, asked again every frame the view is `actor`'s: with
// `headgear`, what they wear on their head and showing is hidden (a helmet, hat, mask, hood, glasses, by the game's
// part names: isHeadgear below); with `head`, their head, hair and face too (a trial: what the game then draws of them is
// not known for every character). Taken up on the game's thread within a quarter of a second, and put back the same
// way when another actor or none is asked for - and by itself once nobody has asked for two seconds, so a view that
// simply stops (a scene ended, the game closing a world) leaves nothing hidden. Each part hidden is in the put-back
// journal meanwhile (journal.h), so a game that crashes has it back at the next start. Only ever `actor`'s parts; a
// part the scene's own actions or hideGear hold is handed back to them as they want it. Hex Appeal's witches are left alone while
// Hex Appeal is loaded: their outfits are its own, not parts.
void viewerHead(std::uintptr_t actor, bool headgear, bool head);
// Whether a part's name (the game's) says it is worn on the head: Helm, Hat, Mask, Hood, Glasses, Headwear... By name
// alone, as the wardrobe sorts parts into its groups: the game's own list of what is headgear is not known.
bool isHeadgear(const std::string& part);
// Whether a part of the body group is of the head itself, by its name's start: Head, Hair, Face, Eye, Brow, Lash,
// Beard, Teeth, Tongue, Mouth.
bool isHeadPart(const std::string& part);
// Tests only: the clock a wish lapses by, in milliseconds; null for the real one.
void setViewerClockForTests(unsigned long long (*clock)());

}
