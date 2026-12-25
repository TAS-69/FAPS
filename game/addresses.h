#pragma once

#include <cstdint>
#include <string>

// Where things are in the running game, found by code signature so a small game update does not need a new build.
// Every required address must match exactly once in the right kind of section, or nothing in the game is touched.
namespace faps {

struct Addresses {
    std::uintptr_t base = 0;
    std::uint32_t stamp = 0, size = 0;  // size: the image's, for telling the game's own vtables from anything else

    // Classes, by their runtime type names. 0 where the build has no RTTI for one (game build 6b196c20 dropped it from
    // exactly these): then world.cpp and camera.cpp learn the class from the live game, by structure and back-pointers.
    std::uintptr_t control = 0, manager = 0, container = 0, player = 0, actor = 0, owner = 0;
    // The character table's global: 0 where its code is not found, and then found in the game's data (world.cpp).
    std::uintptr_t managerGlobal = 0, characterTable = 0;
    std::string learned;  // what is learned in game instead, for the log

    // Call sites this mod routes, and what they call.
    std::uintptr_t frameSites[2]{}, frame = 0;
    std::uintptr_t helperSites[2]{}, helpers = 0;
    std::uintptr_t uploadSite = 0, upload = 0;
    // Where the upload reads a model's parts from, read out of its own first instructions (game build 6b196c20 moved
    // the first two and grew the mesh records): the model's palette index, the upload's matrix stream, and the size of a
    // mesh record and of a part's skinning record. The values here are build 6b0d18e9's, kept where the code differs.
    std::uint32_t modelPalette = 0x2bc, uploadStream = 0x3e8, meshRecord = 0x80, partRecord = 0x7c;

    // Optional: each feature waits without its own.
    std::uintptr_t buildAiEvent = 0, waitStart = 0, waitEnd = 0;
    // Other AI events by name, for trying what holds an NPC whose job keeps them moving (camp NPCs); 0 where not found.
    static constexpr const char* aiEventNames[]{"OnFocusCharacterStart", "OnFocusCharacterEnd", "OnInteraction_Dialog_Start",
        "OnInteraction_Dialog_End", "OnAttractDialog_Start", "OnAttractDialog_End", "OnSequencer_Control_AIInteraction",
        "OnSequencer_AiEnd_Wait", "OnNavigationPause", "OnPauseExit", "OnTalkTree_Start", "OnDialog_Cancel"};
    static constexpr std::size_t aiEventCount = sizeof aiEventNames / sizeof aiEventNames[0];
    std::uintptr_t aiEvents[aiEventCount]{};
    std::uintptr_t partSet = 0, partGet = 0, intern = 0;
    // The game's own part switch (what partSet hands its key to) and every direct call to it: routed while a scene holds
    // parts, so the game cannot show a hidden shield or bow again behind the scene's back. Optional; without them a held
    // part is only put back after the game changed it.
    static constexpr std::uint32_t maxSwitchSites = 32;
    std::uintptr_t partSwitch = 0, partSwitchSites[maxSwitchSites]{};
    std::uint32_t partSwitchSiteCount = 0;
    std::uintptr_t internTable = 0;
    // The camera route, for the free camera: the camera's pose and scene node updates, the camera in use, the world's
    // root and the camera manager's class.
    std::uintptr_t cameraPose = 0, cameraScene = 0, cameraCurrent = 0, worldRoot = 0, cameraManager = 0;  // the game's interned names, by key: part names for the item hider
    // A transform sync component's update from the scene node it follows: how a carried item (a gimmick: a sword, a
    // quiver) gets its transform against its carrier each frame (docs/world-objects-research.md).
    std::uintptr_t itemTransform = 0;
    // A scene node's world transform, worked out from what it hangs on (and handed to its cached copy), and that
    // caching step: what the game draws an item with.
    std::uintptr_t nodeWorld = 0, nodeWorldCache = 0;
    // The game's HUD pass, renderHud(renderer, pass, first, last), and its one call: routed to hide the HUD while the
    // free camera has the view. Optional.
    std::uintptr_t renderHud = 0, hudSite = 0;
    // The lens composer, composeLens(camera, first, second, description): fills a camera's description each frame (field
    // of view, clip planes, depth of field) and ends by storing the game's "overlap character hide" flag in it. Routed
    // so a close free camera can keep characters drawn (camera.cpp). With it: where that last store puts the flag in
    // the description, read out of the instruction itself; the function's first bytes as the file on disk has them, up
    // to and including its sub rsp,frame, which the running code is checked against before anything is hooked; and
    // every direct call to it, for the log. Optional.
    static constexpr std::uint32_t lensHeadSize = 34, maxLensSites = 8;
    std::uintptr_t lensComposer = 0, lensSites[maxLensSites]{};
    std::uint32_t lensHideFlag = 0, lensSiteCount = 0;
    unsigned char lensHead[lensHeadSize]{};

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
