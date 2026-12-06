#pragma once

#include <cstdint>
#include <string>
#include <vector>

// What a timeline event can do: show or hide outfit parts, change Hex Appeal outfits, and anything another mod has
// registered through the SDK. Every change is put back when the scene ends unless its event says otherwise.
namespace faps::actions {

struct Info {
    std::string id, label, group;
    std::string valueLabel, valueHint;  // empty label: takes no value
    std::string extraLabel, extraHint;
    std::vector<std::string> extraChoices;  // values "0", "1", ... in order; empty for free text
    bool available = true;
    std::string why;  // when not available
};
std::vector<Info> list();

// Game thread. `restore` remembers what was there before, for undo.
void run(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore);
// Game thread. Puts back everything remembered, latest first.
void undoAll();
// Any thread: runs undo at the next tick if the scene's world went away.
bool anythingToUndo();

// Game thread, every frame: keeps parts the scene hid hidden.
void tick();
// Game thread. Puts back one change an earlier session's scene left (journal.h): false when it cannot be yet (the character
// or the mod is not there yet).
bool putBack(const std::vector<std::string>& fields);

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

}
