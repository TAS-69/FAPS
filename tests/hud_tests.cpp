// Hiding the game's HUD while the free camera has the view, on a call laid out as the game's: a call site that calls
// the HUD pass with (renderer, pass, first, last). F.A.P.S routes that call and, while hiding, hands the pass an empty
// range, which the game's pass draws nothing for. Another mod may route the same call (Kliffhanger does, to hide the HUD
// in dialogue): whichever routed it first, both must still work, each passing on to what was there before it.
// And when it hides (camera::hidesHud, the gate ui/menu.cpp asks every frame): while a scene is filmed and the free
// camera has the view, whoever moves that view - a character's own eyes (first person) as much as the player flying.
// hud_tests.exe alone | faps-first | other-first | missing - each a fresh start, since a route stays for good.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../game/addresses.h"
#include "../game/camera.h"
#include "../game/hud.h"
#include "../game/routes.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

std::string lastLog;

// The game's HUD pass: what it was asked to draw.
int drawnFirst = -1, drawnLast = -1, passes = 0;
void gameHud(void*, int, int first, int last) {
    drawnFirst = first;
    drawnLast = last;
    ++passes;
}
using HudPass = void (*)(void*, int, int, int);

// The game's call to it, in the test's own code so routes reach it: sub rsp,28h; call gameHud; add rsp,28h; ret.
#pragma section(".hudcall", read, execute)
__declspec(allocate(".hudcall")) unsigned char gameCall[16]{0x48, 0x83, 0xec, 0x28, 0xe8, 0, 0, 0, 0, 0x48, 0x83, 0xc4, 0x28, 0xc3, 0xcc, 0xcc};
std::uintptr_t site() { return reinterpret_cast<std::uintptr_t>(gameCall) + 4; }

void aimCall() {
    DWORD old = 0;
    VirtualProtect(gameCall, sizeof gameCall, PAGE_EXECUTE_READWRITE, &old);
    const auto offset = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(&gameHud) - static_cast<std::intptr_t>(site() + 5));
    std::memcpy(gameCall + 5, &offset, 4);
    VirtualProtect(gameCall, sizeof gameCall, old, &old);
    FlushInstructionCache(GetCurrentProcess(), gameCall, sizeof gameCall);
}

// A frame's HUD pass: the game asks for layers 5 to 9.
bool drawsAll() {
    drawnFirst = drawnLast = -1;
    reinterpret_cast<HudPass>(reinterpret_cast<void*>(gameCall))(nullptr, 2, 5, 9);
    return drawnFirst == 5 && drawnLast == 9;
}
bool drawsNothing() {
    drawnFirst = drawnLast = -1;
    reinterpret_cast<HudPass>(reinterpret_cast<void*>(gameCall))(nullptr, 2, 5, 9);
    return drawnFirst == 5 && drawnLast == 5;
}

// Another mod's route on the same call, as Kliffhanger's: it empties the range while it hides, then passes on.
void* otherNext = nullptr;
bool otherHides = false;
int otherSawLast = -1;
void otherMod(void* renderer, int pass, int first, int last) {
    otherSawLast = last;
    reinterpret_cast<HudPass>(otherNext)(renderer, pass, first, otherHides ? first : last);
}
bool routeOther() {
    Route route{site(), reinterpret_cast<void*>(&otherMod), &otherNext};
    std::string detail;
    bool again = false;
    return installRoutes(&route, 1, detail, again);
}

Addresses known;
}

// The watch on F.A.P.S's hooks (game/outsiders.cpp) has its own tests.
namespace faps::outsiders {
void watchHook(const char*, const void*, const void*) {}
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    char text[512]{};
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
    lastLog = text;
    if (std::getenv("FAPS_TEST_LOG")) std::printf("%s\n", text);
}
}

extern "C" void FapsFrameTick() {}

namespace faps {
const Addresses* addresses() { return &known; }
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "alone";
    aimCall();
    reserveRoutes();
    known.base = 0;
    known.renderHud = reinterpret_cast<std::uintptr_t>(&gameHud);
    known.hudSite = site();
    known.ready = true;
    if (mode == "missing") known.renderHud = known.hudSite = 0;

    check(drawsAll(), "before anything, the game draws its whole HUD");
    hud::hide(false);
    check(drawsAll(), "not asked to hide, nothing is routed and the HUD is drawn");
    check(hud::status().find("starts with") == 0, "before the first filmed scene, Settings says hiding starts with it");

    if (mode == "missing") {
        hud::hide(true);
        check(drawsAll(), "a game version without the HUD pass keeps its HUD");
        check(!hud::hidden(), "and nothing says it is hidden");
        check(hud::status().find("unavailable") == 0, "Settings says hiding is unavailable");
        check(lastLog.find("can't be hidden") != std::string::npos, "the log says the HUD can't be hidden");
        hud::hide(true);
        check(drawsAll(), "asked again, it still leaves the game alone");
    }
    if (mode == "other-first") {
        check(routeOther(), "another mod routes the call first");
        check(drawsAll(), "the other mod's route draws the HUD while it isn't hiding");
    }
    if (mode != "missing") {
        hud::hide(true);
        check(hud::hidden(), "asked to hide, the HUD is hidden");
        check(drawsNothing(), "hidden, the HUD pass gets an empty range");
        const bool after = mode == "other-first";
        check((hud::status().find("after another mod") != std::string::npos) == after, "Settings says whether it is routed after another mod");
        check((lastLog.find("after another mod") != std::string::npos) == after, "and so does the log");
        hud::hide(false);
        check(!hud::hidden(), "not asked to hide, it is shown");
        check(drawsAll(), "shown again, the whole HUD is drawn from the next frame");
        check(hud::status().find("ready") == 0, "Settings says ready");
        hud::hide(true);
        check(drawsNothing(), "hidden again with no second route");
        hud::hide(false);
        // The gate, frame by frame as ui/menu.cpp has it: (the setting, a scene filmed, the free camera wanted, the free
        // camera has the view). Nothing in it asks who moves the view, so a frame of first person is a frame of the
        // free camera's like any other: the HUD is hidden through it, and back the frame the view is the game's again.
        static_assert(camera::hidesHud(true, true, true, true), "filmed with the free camera, the HUD hides - first person included");
        static_assert(!camera::hidesHud(false, true, true, true) && !camera::hidesHud(true, false, true, true) &&
                          !camera::hidesHud(true, true, false, true) && !camera::hidesHud(true, true, true, false),
                      "switched off, no scene, the free camera off, or the game's own camera showing: the HUD stays");
        // Beside it, what asks the game to keep close characters drawn (camera::asksKeepClose, as ui/menu.cpp passes it
        // to camera::keepCloseCharacters each frame): (Settings' switch, a scene filmed, the free camera wanted, first
        // person has the view). The switch alone asks; so does first person whatever the switch says, but only as a
        // view of a scene filmed with the free camera.
        static_assert(camera::asksKeepClose(true, false, false, false) && camera::asksKeepClose(true, true, true, false),
                      "Settings' switch asks, scene or no scene");
        static_assert(camera::asksKeepClose(false, true, true, true), "first person asks by itself, with the switch off");
        static_assert(!camera::asksKeepClose(false, true, true, false) && !camera::asksKeepClose(false, false, true, true) &&
                          !camera::asksKeepClose(false, true, false, true) && !camera::asksKeepClose(false, false, false, false),
                      "with the switch off, nothing asks without first person, a scene and the free camera together");
        struct Frame {
            bool setting, performing, freeCamera, hasView;
            const char* what;
        };
        const Frame frames[]{{true, false, true, false, "no scene yet: the HUD is the game's"},
                             {true, true, true, false, "the scene has begun, the free camera not yet taken the view: still the game's"},
                             {true, true, true, true, "the player flies the free camera: hidden"},
                             {true, true, true, true, "first person takes that view: hidden, as before"},
                             {true, true, true, true, "first person through another role's eyes: hidden still"},
                             {true, true, true, true, "back to flying: hidden"},
                             {true, true, false, false, "the free camera switched off mid-scene: the HUD is back"},
                             {true, true, true, true, "and on again: hidden"},
                             {false, true, true, true, "the setting switched off: the HUD is back"},
                             {true, false, true, false, "the scene over: the HUD is the game's"}};
        for (const auto& frame : frames) {
            const bool hides = camera::hidesHud(frame.setting, frame.performing, frame.freeCamera, frame.hasView);
            hud::hide(hides);
            check(hud::hidden() == hides && (hides ? drawsNothing() : drawsAll()), frame.what);
        }
        hud::hide(false);
    }
    if (mode == "faps-first") {
        check(routeOther(), "another mod routes the call after F.A.P.S");
        check(drawsAll(), "neither hiding: the whole HUD is drawn");
        hud::hide(true);
        check(drawsNothing(), "F.A.P.S hiding under the other mod's route: an empty range");
        check(otherSawLast == 9, "the other mod still sees the game's own range");
        hud::hide(false);
        otherHides = true;
        check(drawsNothing(), "the other mod hiding on its own (dialogue): an empty range");
        otherHides = false;
        check(drawsAll(), "both done: the whole HUD is drawn");
    }
    if (mode == "other-first") {
        hud::hide(false);
        otherHides = true;
        check(drawsNothing(), "the other mod hiding under F.A.P.S's route (dialogue): an empty range");
        hud::hide(true);
        check(drawsNothing(), "both hiding: an empty range");
        otherHides = false;
        check(drawsNothing(), "F.A.P.S alone hiding, before the other mod: an empty range");
        check(otherSawLast == 5, "the other mod is handed the empty range");
        hud::hide(false);
        check(drawsAll(), "both done: the whole HUD is drawn");
    }
    std::printf("%s (%s): %s\n", "HUD hiding", mode.c_str(), failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
