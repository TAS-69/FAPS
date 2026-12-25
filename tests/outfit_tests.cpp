// The Outfit panel's changes against a game that shows a character's weapons again by itself, as Crimson Desert does about
// a second after they are hidden. 0.6.93's "Hide weapons" hid them once, and the shield came back (TASx69, Kliff out of a
// scene). What the panel hides stays hidden until it is shown there again; what it shows is the game's again.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/director.h"
#include "../game/wardrobe.h"
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

// The pretend game: Kliff's parts, shown or not, and which F.A.P.S keeps as it wants them.
std::map<std::string, bool> shown{{"Shield", true}, {"Bow", true}, {"Sword", true}, {"Cloak", true}};
std::map<std::string, bool> held;
// The game's own refresh: a character's weapons go back on, a second after they're hidden.
void gameShowsWeapons() {
    for (const auto* weapon : {"Shield", "Bow", "Sword"}) shown[weapon] = true;
}
// A frame: the game does its own, then F.A.P.S's every-frame tick.
void frame(bool gameRefreshes) {
    if (gameRefreshes) gameShowsWeapons();
    faps::wardrobe::tick();
}
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    if (!std::getenv("FAPS_TEST_LOG")) return;
    va_list values;
    va_start(values, format);
    std::vprintf(format, values);
    va_end(values);
    std::printf("\n");
}
}
namespace faps {
std::uintptr_t playerActor() { return 1; }
bool actorAlive(std::uintptr_t actor) { return actor == 1; }
std::uint32_t characterKey(std::uintptr_t actor) { return actor == 1 ? 1 : 0; }
std::uintptr_t actorWithKey(std::uint32_t key) { return key == 1 ? 1 : 0; }
bool showPart(std::uintptr_t, const std::string& part, bool visible, bool* was) {
    if (!shown.count(part)) return false;
    if (was) *was = shown[part];
    shown[part] = visible;
    return true;
}
std::string partTrouble(std::uintptr_t, const std::string&, bool) { return {}; }
const Addresses* addresses() { return nullptr; }
unsigned long long lastCharacterDrawn() { return GetTickCount64(); }
unsigned long long lastPlayerDrawn() { return GetTickCount64(); }
namespace director {
bool cut(const std::string&, float) { return false; }
void release(float) {}
}
namespace wardrobe {
std::vector<Part> parts(std::uintptr_t) {
    std::vector<Part> all;
    for (const auto& [name, visible] : shown) {
        Part part;
        part.name = name;
        part.visible = visible;
        part.group = name == "Cloak" ? Group::outfit : Group::gear;
        all.push_back(part);
    }
    return all;
}
bool hold(std::uintptr_t, const std::string& part, bool visible, bool* was) {
    if (!shown.count(part)) return false;
    if (was) *was = shown[part];
    held[part] = visible;
    shown[part] = visible;
    return true;
}
void release(std::uintptr_t, const std::string& part) { held.erase(part); }
bool goesBackTo(std::uintptr_t, const std::string&, bool&) { return false; }
void givesBack(std::uintptr_t, const std::string&, bool) {}
bool show(std::uintptr_t, const std::string& part, bool* was) {
    held.erase(part);
    if (!shown.count(part)) return false;
    if (was) *was = shown[part];
    shown[part] = true;
    return true;
}
void tick() {
    for (const auto& [part, visible] : held) shown[part] = visible;
}
}
}

int wmain() {
    using faps::actions::runNow;
    std::puts("Hide weapons from the Outfit panel, out of a scene");
    runNow("outfit.gear", 1, "1", "");
    check(!shown["Shield"] && !shown["Bow"] && !shown["Sword"], "the weapons are hidden");
    for (int i = 0; i < 120; ++i) frame(i % 30 == 0);
    check(!shown["Shield"] && !shown["Bow"] && !shown["Sword"], "and stay hidden through two seconds of the game showing them again");
    check(shown["Cloak"], "the outfit is left as it was");

    std::puts("Show weapons");
    runNow("outfit.gear", 1, "0", "");
    check(shown["Shield"] && shown["Bow"] && shown["Sword"], "the weapons show");
    shown["Sword"] = false;  // the game puts a weapon away by itself
    for (int i = 0; i < 30; ++i) frame(false);
    check(!shown["Sword"] && held.empty(), "and the game has them again: F.A.P.S keeps nothing");

    std::puts("One part, from its tick box");
    runNow("part.hide", 1, "Shield", "");
    for (int i = 0; i < 60; ++i) frame(i % 30 == 0);
    check(!shown["Shield"] && shown["Bow"], "an unticked shield stays hidden; the bow comes back as the game has it");
    runNow("part.show", 1, "Shield", "");
    check(shown["Shield"] && held.empty(), "ticked again, it shows and is let go of");

    std::printf(failures ? "%d outfit checks failed\n" : "Outfit checks passed\n", failures);
    return failures ? 1 : 0;
}
