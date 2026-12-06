// Drives the wardrobe's held-part guard against a pretend part switch: the game's own changes that go against a held
// part are left out, F.A.P.S's own pass, and everything else goes through as asked.
#include "../game/addresses.h"
#include "../game/routes.h"
#include "../game/wardrobe.h"
#include "../game/world.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace ml::Log {
std::vector<std::string> lines;
void Write(const char* level, const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    lines.push_back(text);
    std::printf("  [%s] %s\n", level, text);
}
}

namespace {
struct KeyList { const std::uint32_t* keys; std::uint32_t count, rest; };
using Entry = void (*)(void*, const KeyList*, std::uint8_t, std::uint8_t, std::uint64_t, std::uint64_t, std::uint8_t);

// The pretend game: per holder, per key, shown or not; and what the switch was last asked.
std::map<std::pair<std::uintptr_t, std::uint32_t>, bool> state;
std::vector<std::uint32_t> lastKeys;
int switchCalls = 0;
void pretendSwitch(void* holder, const KeyList* list, std::uint8_t visible, std::uint8_t, std::uint64_t, std::uint64_t, std::uint8_t seventh) {
    ++switchCalls;
    lastKeys.assign(list->keys, list->keys + list->count);
    if (seventh != 7) std::printf("  !! seventh argument lost\n");
    for (std::uint32_t i = 0; i < list->count; ++i) state[{reinterpret_cast<std::uintptr_t>(holder), list->keys[i]}] = visible != 0;
}

std::vector<void*> detours;
faps::Addresses fake;
thread_local bool own = false;

// A character's memory, as the wardrobe walks it: actor+0x68 -> +0x40 -> +0x130 renderer -> [0] -> +8 -> +0xb0 holder.
struct Body {
    alignas(16) unsigned char actor[0x100]{}, components[0x100]{}, control[0x200]{}, renderer[0x40]{}, first[0x40]{}, inner[0x100]{};
    unsigned char holderA[0x100]{}, holderB[0x100]{};
    void link(unsigned char* holder) {
        const auto put = [](unsigned char* at, std::size_t offset, const void* value) {
            const auto v = reinterpret_cast<std::uintptr_t>(value);
            std::memcpy(at + offset, &v, 8);
        };
        put(actor, 0x68, components);
        put(components, 0x40, control);
        put(control, 0x130, renderer);
        put(renderer, 0, first);
        put(first, 8, inner);
        put(inner, 0xb0, holder);
    }
    std::uintptr_t id() { return reinterpret_cast<std::uintptr_t>(actor); }
};
Body kliff, witch;
std::uintptr_t holderOfBody(Body& b) {
    std::uintptr_t h = 0;
    std::memcpy(&h, b.inner + 0xb0, 8);
    return h;
}

std::map<std::string, std::uint32_t> keys{{"Shield", 11}, {"Bow", 12}, {"Helm", 13}, {"Quiver", 14}};

// What the game itself would do: call the switch through one of its routed sites.
void gameSwitch(std::size_t site, std::uintptr_t holder, std::vector<std::uint32_t> list, bool visible) {
    KeyList l{list.data(), static_cast<std::uint32_t>(list.size()), 0};
    reinterpret_cast<Entry>(detours[site])(reinterpret_cast<void*>(holder), &l, visible ? 1 : 0, 3, 0, 0, 7);
}

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
bool shownNow(Body& b, const char* part) { return state[{holderOfBody(b), keys[part]}]; }
}

namespace faps {
const Addresses* addresses() { return &fake; }
bool installRoutes(Route* routes, std::size_t count, std::string&, bool&) {
    for (std::size_t i = 0; i < count; ++i) {
        detours.push_back(routes[i].detour);
        *routes[i].next = reinterpret_cast<void*>(&pretendSwitch);
    }
    return true;
}
bool actorAlive(std::uintptr_t actor) { return actor == kliff.id() || actor == witch.id(); }
std::uint32_t partKey(const std::string& part) { return keys.count(part) ? keys[part] : 0; }
bool ownPartChange() { return own; }
// F.A.P.S's own switching goes through partSet, so through the last routed site, marked as its own.
bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    Body& b = actor == kliff.id() ? kliff : witch;
    const auto key = partKey(part);
    const auto holder = holderOfBody(b);
    if (was) *was = state[{holder, key}];
    if (state[{holder, key}] == visible) return true;
    own = true;
    if (detours.empty()) state[{holder, key}] = visible;
    else gameSwitch(detours.size() - 1, holder, {key}, visible);
    own = false;
    return true;
}
}

int main() {
    using namespace faps;
    fake.base = 0x140000000;
    fake.partSwitch = 0x30daee0;
    fake.partSwitchSiteCount = 3;
    fake.partSwitchSites[0] = 0x3f770d;
    fake.partSwitchSites[1] = 0x30fb374;
    fake.partSwitchSites[2] = 0x31950a2;
    kliff.link(kliff.holderA);
    witch.link(witch.holderA);
    const auto k = holderOfBody(kliff), w = holderOfBody(witch);
    for (const auto& [name, key] : keys) {
        state[{k, key}] = true;
        state[{w, key}] = true;
    }

    std::printf("A scene hides Kliff's shield and bow\n");
    bool was = false;
    check(wardrobe::hold(kliff.id(), "Shield", false, &was) && was, "the shield is held, and was showing");
    check(detours.size() == 3, "every call to the switch is routed at the first hold");
    check(!shownNow(kliff, "Shield"), "F.A.P.S's own hide went through the guard");
    check(wardrobe::hold(kliff.id(), "Bow", false), "the bow is held");

    std::printf("The game puts the shield back on his back\n");
    switchCalls = 0;
    gameSwitch(0, k, {keys["Shield"]}, true);
    check(switchCalls == 0 && !shownNow(kliff, "Shield"), "the game's show is left out entirely");

    std::printf("The game shows shield, helm and bow together\n");
    gameSwitch(1, k, {keys["Shield"], keys["Helm"], keys["Bow"]}, true);
    check(switchCalls == 1 && lastKeys == std::vector<std::uint32_t>{keys["Helm"]}, "only the helm goes through");
    check(!shownNow(kliff, "Shield") && !shownNow(kliff, "Bow") && shownNow(kliff, "Helm"), "shield and bow stay hidden");

    std::printf("The game hides the shield (as the scene wants)\n");
    switchCalls = 0;
    gameSwitch(0, k, {keys["Shield"]}, false);
    check(switchCalls == 1, "a change that agrees with the hold goes through");

    std::printf("The witch's shield is not held\n");
    gameSwitch(0, w, {keys["Shield"]}, false);
    check(!shownNow(witch, "Shield"), "another character's same part goes through");
    gameSwitch(0, w, {keys["Shield"]}, true);

    std::printf("A part held shown: the scene shows the witch's quiver after the game hid it\n");
    state[{w, keys["Quiver"]}] = false;
    check(wardrobe::hold(witch.id(), "Quiver", true, &was) && !was, "held shown, was hidden");
    gameSwitch(2, w, {keys["Quiver"]}, false);
    check(shownNow(witch, "Quiver"), "the game's hide of a part held shown is left out");

    std::printf("The log names each part the game went for, once\n");
    ml::Log::lines.clear();
    wardrobe::tick();
    int named = 0;
    for (const auto& line : ml::Log::lines)
        if (line.find("by itself") != std::string::npos) ++named;
    check(named == 3, "shield, bow and quiver are named");
    gameSwitch(0, k, {keys["Shield"]}, true);
    ml::Log::lines.clear();
    wardrobe::tick();
    named = 0;
    for (const auto& line : ml::Log::lines)
        if (line.find("by itself") != std::string::npos) ++named;
    check(named == 0, "and not again");

    std::printf("Kliff gets a new look while held (a new part holder)\n");
    kliff.link(kliff.holderB);
    const auto k2 = holderOfBody(kliff);
    state[{k2, keys["Shield"]}] = true;
    state[{k2, keys["Bow"]}] = true;
    Sleep(300);
    wardrobe::tick();
    check(!shownNow(kliff, "Shield") && !shownNow(kliff, "Bow"), "the quarter-second check hides them on the new look");
    gameSwitch(0, k2, {keys["Shield"]}, true);
    check(!shownNow(kliff, "Shield"), "and the guard follows the new holder");
    gameSwitch(0, k, {keys["Shield"]}, true);
    check(state[{k, keys["Shield"]}], "the old holder is let go");

    std::printf("A long list goes through untouched\n");
    std::vector<std::uint32_t> many(100, 99);
    many[50] = keys["Shield"];
    switchCalls = 0;
    gameSwitch(0, k2, many, true);
    check(switchCalls == 1 && lastKeys.size() == 100, "more than 64 keys: passed as asked (tick puts it back)");
    state[{k2, keys["Shield"]}] = false;

    std::printf("The scene ends\n");
    wardrobe::release(kliff.id(), "Shield");
    check(shownNow(kliff, "Shield"), "F.A.P.S puts the shield back");
    gameSwitch(0, k2, {keys["Shield"]}, false);
    check(!shownNow(kliff, "Shield"), "and the game may hide it again");
    gameSwitch(0, k2, {keys["Shield"]}, true);
    wardrobe::releaseAll();
    check(shownNow(kliff, "Bow") && !shownNow(witch, "Quiver"), "release all puts back what each was");
    switchCalls = 0;
    gameSwitch(0, k2, {keys["Bow"]}, false);
    gameSwitch(1, w, {keys["Quiver"]}, true);
    check(switchCalls == 2 && !shownNow(kliff, "Bow") && shownNow(witch, "Quiver"), "nothing is held back once nothing is held");

    std::printf("%s\n", failures ? "Held part checks FAILED" : "Held part checks passed");
    return failures ? 1 : 0;
}
