#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "compat.h"

#include "../core/lang.h"
#include "../overlay/core/log.h"

#include <atomic>
#include <filesystem>

namespace faps::compat {
namespace {

// A mod's plugin, whether loaded in this game, or only lying in its folder (bin64) unloaded.
struct Found {
    bool loaded = false, present = false;
    HMODULE module = nullptr;
};
Found plugin(const wchar_t* file) {
    Found f;
    f.module = GetModuleHandleW(file);
    f.loaded = f.module != nullptr;
    wchar_t self[MAX_PATH]{};
    HMODULE mine = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&plugin), &mine) &&
        GetModuleFileNameW(mine, self, MAX_PATH)) {
        std::error_code ignored;
        f.present = f.loaded || std::filesystem::exists(std::filesystem::path(self).parent_path() / file, ignored);
    }
    return f;
}

// A versioned export, there and inside that plugin's own code.
bool exported(HMODULE module, const char* name) {
    if (!module) return false;
    const auto address = reinterpret_cast<const void*>(GetProcAddress(module, name));
    HMODULE owner = nullptr;
    return address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                         reinterpret_cast<LPCWSTR>(address), &owner) &&
           owner == module;
}

std::atomic<bool> logged{false};
}

bool bodyPhysics() {
    const auto f = plugin(L"BodyPhysics.asi");
    return f.loaded && exported(f.module, "TwoReasonsEditorPoseAppliedV1");
}

std::vector<std::string> describe() {
    std::vector<std::string> lines;
    // Two Reasons' body physics: optional. FAPS writes only the standard skeleton's joints, its root and the face's
    // bones - never a breast, buttock or thigh spring bone - and gives each character its pose at the game's helper
    // step, before the step Two Reasons springs from; so the springs follow FAPS's poses as they do the game's own.
    {
        const auto f = plugin(L"BodyPhysics.asi");
        if (f.loaded && exported(f.module, "TwoReasonsEditorPoseAppliedV1"))
            lines.push_back(TR_MARK("Two Reasons body physics: loaded - it springs from the pose FAPS gives each character, holds and all."));
        else if (f.loaded)
            lines.push_back(TR_MARK("Body physics (BodyPhysics.asi): loaded, but not a Two Reasons version FAPS knows; FAPS still never writes its bones."));
        else if (f.present)
            lines.push_back(TR_MARK("Two Reasons body physics: in the game's folder but not loaded - enable it in your mod manager and restart."));
        else
            lines.push_back(TR_MARK("Two Reasons body physics: not installed (optional)."));
    }
    // Translators: these stand in "{mod}: loaded - {what}."
    const struct { const wchar_t* file; const char* name; const char* with; } others[]{
        {L"HexAppeal.asi", "Hex Appeal", TR_MARK("its outfit and body actions are offered in pack timelines")},
        {L"WitchingHour.asi", "Witching Hour", TR_MARK("its summoned witches can be cast in any role")},
        {L"InstantSurgery.asi", "Instant Surgery", TR_MARK("bodies it reshapes are measured as they are drawn")},
        {L"Kliffhanger.asi", "Kliffhanger", TR_MARK("works alongside")},
    };
    for (const auto& o : others) {
        const auto f = plugin(o.file);
        if (!f.present) continue;
        lines.push_back(f.loaded ? TR_SAY("{mod}: loaded - {what}.", {"mod", o.name}, lang::inner("what", o.with)) : TR_SAY("{mod}: in the game's folder but not loaded.", {"mod", o.name}));
    }
    if (!logged.exchange(true))
        for (const auto& line : lines) LOG("[compat] %s", line.c_str());
    return lines;
}

}
