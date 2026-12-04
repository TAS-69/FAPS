#pragma once

#include <cstdint>
#include <string>

// Where things are in the running game, found by code signature so a small game update does not need a new build.
// Every required address must match exactly once in the right kind of section, or nothing in the game is touched.
namespace faps {

struct Addresses {
    std::uintptr_t base = 0;
    std::uint32_t stamp = 0;

    // Classes, by their runtime type names.
    std::uintptr_t control = 0, manager = 0, container = 0, player = 0, actor = 0, owner = 0;
    std::uintptr_t managerGlobal = 0, characterTable = 0;

    // Call sites this mod routes, and what they call.
    std::uintptr_t frameSites[2]{}, frame = 0;
    std::uintptr_t helperSites[2]{}, helpers = 0;
    std::uintptr_t uploadSite = 0, upload = 0;

    // Optional: each feature waits without its own.
    std::uintptr_t buildAiEvent = 0, waitStart = 0, waitEnd = 0;
    std::uintptr_t partSet = 0, partGet = 0, intern = 0;
    std::uintptr_t internTable = 0;
    // The camera route, for the free camera: the camera's pose and scene node updates, the camera in use, the world's
    // root and the camera manager's class.
    std::uintptr_t cameraPose = 0, cameraScene = 0, cameraCurrent = 0, worldRoot = 0, cameraManager = 0;  // the game's interned names, by key: part names for the item hider

    bool ready = false;
    std::string detail;   // what stopped it, or a summary
    std::string missing;  // optional features that are unavailable
};

// Resolves every address against an executable on disk. Used by the mod and by the offline check.
Addresses resolveAddresses(const wchar_t* executable);

// The running game's addresses. `startAddresses` looks them up on its own thread; `addresses` is empty until then.
void startAddresses();
const Addresses* addresses();       // null until resolved and ready
std::string addressStatus();        // one line for the panel

}
