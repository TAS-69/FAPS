// A stand-in Hex Appeal for hexappeal_tests: built as HexAppeal.asi, it answers the wardrobe, outfit visibility and
// base underwear APIs (sdk/include/HexAppealWardrobe.h) as Hex Appeal does, keeps each witch's state, and notes every
// call that changes something, one line each, for the test to read.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../sdk/include/HexAppealWardrobe.h"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace {
std::mutex lock;
std::string calls;
std::uint32_t outfitHidden[6]{}, underwearHidden[6]{};
char worn[6][96]{};
std::uint32_t option[6]{};
std::uint32_t shared = 0;  // the option called "shared", which is the same for all of them
// As Hex Appeal is once its wardrobe has started. Until then (as 1.2.2 has it) it takes no change and says so, but for two
// answers: an option is at its default, and a witch told to wear the default outfit has it on, with nothing done.
bool ready = true;

void note(const std::string& line) {
    std::lock_guard held(lock);
    calls += line + "\n";
}
bool witchOk(int32_t w) { return w >= 0 && w < 6; }

int HA_CALL getOutfit(int32_t w, HA_OutfitVisibilityState* s) {
    if (!witchOk(w) || !s) return HA_INVALID;
    if (!ready) return HA_NOT_READY;
    s->hidden = outfitHidden[w];
    return HA_OK;
}
int HA_CALL setOutfit(int32_t w, uint32_t hidden) {
    if (!ready) return HA_NOT_READY;
    if (w < 0) {
        for (int i = 0; i < 6; ++i) outfitHidden[i] = hidden;
    } else if (witchOk(w)) {
        outfitHidden[w] = hidden;
    } else {
        return HA_INVALID;
    }
    note("outfit hidden " + std::to_string(w) + " " + std::to_string(hidden));
    return HA_OK;
}
int HA_CALL getUnderwear(int32_t w, HA_BaseUnderwearState* s) {
    if (!witchOk(w) || !s) return HA_INVALID;
    if (!ready) return HA_NOT_READY;
    s->hidden = underwearHidden[w];
    return HA_OK;
}
int HA_CALL setUnderwear(int32_t w, uint32_t hidden) {
    if (!ready) return HA_NOT_READY;
    if (w < 0) {
        for (int i = 0; i < 6; ++i) underwearHidden[i] = hidden;
    } else if (witchOk(w)) {
        underwearHidden[w] = hidden;
    } else {
        return HA_INVALID;
    }
    note("underwear hidden " + std::to_string(w) + " " + std::to_string(hidden));
    return HA_OK;
}
int HA_CALL effective(int32_t, const char*, const char*, HA_EffectiveControlValue*) { return HA_NOT_FOUND; }
int HA_CALL registerOutfit(const HA_Outfit*, uint64_t*) { return HA_UNAVAILABLE; }
int HA_CALL setAvailable(uint64_t, uint32_t, const char*) { return HA_UNAVAILABLE; }
int HA_CALL unregisterOutfit(uint64_t) { return HA_UNAVAILABLE; }
int HA_CALL selectOutfit(int32_t w, const char* outfit) {
    if (!witchOk(w) || !outfit) return HA_INVALID;
    if (!ready) return std::strcmp(outfit, "hexappeal/default") == 0 ? HA_OK : HA_UNAVAILABLE;
    strncpy_s(worn[w], outfit, _TRUNCATE);
    note("wear " + std::to_string(w) + " " + outfit);
    return HA_OK;
}
int HA_CALL getSelection(int32_t w, HA_Selection* s) {
    if (!witchOk(w) || !s) return HA_INVALID;
    if (!ready) return HA_NOT_READY;
    s->witch = static_cast<uint32_t>(w);
    strncpy_s(s->outfit, worn[w][0] ? worn[w] : "hexappeal/default", _TRUNCATE);
    return HA_OK;
}
int HA_CALL setControl(int32_t w, const char* outfit, const char* control, uint32_t value) {
    if (!witchOk(w) || !outfit || !control) return HA_INVALID;
    if (!ready) return HA_UNAVAILABLE;
    (std::strcmp(control, "shared") == 0 ? shared : option[w]) = value;
    note("option " + std::to_string(w) + " " + outfit + " " + control + " " + std::to_string(value));
    return HA_OK;
}
int HA_CALL getControl(int32_t w, const char*, const char* control, HA_ControlValue* v) {
    if (!witchOk(w) || !v) return HA_INVALID;
    const bool all = std::strcmp(control, "shared") == 0;
    v->scope = all ? HA_GLOBAL : HA_PER_WITCH;
    v->value = !ready ? 0 : all ? shared : option[w];
    return HA_OK;
}
int HA_CALL lastError(char* buffer, uint32_t capacity) {
    if (buffer && capacity) buffer[0] = 0;
    return HA_OK;
}

const HA_OutfitVisibilityAPI visibilityApi{sizeof(HA_OutfitVisibilityAPI), 1, getOutfit, setOutfit};
const HA_BaseUnderwearAPI underwearApi{sizeof(HA_BaseUnderwearAPI), 1, getUnderwear, setUnderwear, effective};
const HA_WardrobeAPI wardrobeApi{sizeof(HA_WardrobeAPI), 1, registerOutfit, setAvailable, unregisterOutfit, selectOutfit,
                                 getSelection, setControl, getControl, lastError};
}

extern "C" {
__declspec(dllexport) const HA_OutfitVisibilityAPI* HA_CALL HexAppeal_GetOutfitVisibilityAPI(uint32_t) { return &visibilityApi; }
__declspec(dllexport) const HA_BaseUnderwearAPI* HA_CALL HexAppeal_GetBaseUnderwearAPI(uint32_t) { return &underwearApi; }
__declspec(dllexport) const HA_WardrobeAPI* HA_CALL HexAppeal_GetWardrobeAPI(uint32_t) { return &wardrobeApi; }

// For the test: the calls noted since the last look (and forgotten), and a witch's state set without a note.
__declspec(dllexport) void FakeHex_TakeCalls(char* buffer, uint32_t capacity) {
    std::lock_guard held(lock);
    if (!buffer || !capacity) return;
    strncpy_s(buffer, capacity, calls.c_str(), _TRUNCATE);
    calls.clear();
}
__declspec(dllexport) void FakeHex_Ready(uint32_t is) { ready = is != 0; }
__declspec(dllexport) void FakeHex_Set(int32_t w, uint32_t outfit, uint32_t underwear, const char* wearing, uint32_t value) {
    if (!witchOk(w)) return;
    outfitHidden[w] = outfit;
    underwearHidden[w] = underwear;
    strncpy_s(worn[w], wearing ? wearing : "", _TRUNCATE);
    option[w] = value;
}
}
