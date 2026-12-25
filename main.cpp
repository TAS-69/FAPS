#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>

#include "game/actions.h"
#include "game/addresses.h"
#include "game/config.h"
#include "game/host.h"
#include "game/library.h"
#include "game/outsiders.h"
#include "game/people.h"
#include "game/routes.h"
#include "game/stage.h"
#include "game/world.h"
#include "overlay/core/log.h"
#include "overlay/core/settings.h"
#include "overlay/hooks/dx12_hook.h"
#include "overlay/hooks/placed.h"
#include "ui/menu.h"
#include "version.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <mutex>

namespace {
std::mutex logLock;
HANDLE logFile = INVALID_HANDLE_VALUE;

void openLog(const std::filesystem::path& folder) {
    std::error_code ignored;
    for (auto place : {folder, std::filesystem::temp_directory_path(ignored)}) {
        const auto path = place / L"FAPS.log";
        logFile = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (logFile != INVALID_HANDLE_VALUE) return;
    }
}
}

namespace ml::Log {
void Write(const char* level, const char* format, ...) {
    char message[2048]{}, line[2200]{};
    va_list args;
    va_start(args, format);
    vsnprintf_s(message, sizeof message, _TRUNCATE, format, args);
    va_end(args);
    SYSTEMTIME t{};
    GetLocalTime(&t);
    const int count = std::snprintf(line, sizeof line, "%02d:%02d:%02d.%03d [%s] %s\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, level, message);
    std::lock_guard lock(logLock);
    DWORD written = 0;
    if (logFile != INVALID_HANDLE_VALUE && count > 0)
        WriteFile(logFile, line, (std::min)(static_cast<DWORD>(count), static_cast<DWORD>(sizeof line - 1)), &written, nullptr);
}
}

namespace faps {
bool hostIsGame() {
    static const bool game = [] {
        wchar_t exe[MAX_PATH]{};
        const auto length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        return length && length < MAX_PATH && _wcsicmp(std::filesystem::path(exe).filename().c_str(), L"CrimsonDesert.exe") == 0;
    }();
    return game;
}
}

namespace {
using namespace faps;

std::filesystem::path modulePath(HMODULE module) {
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return length && length < std::size(path) ? std::filesystem::path(path) : std::filesystem::path();
}

// ---- Start ---------------------------------------------------------------------------------

DWORD WINAPI start(LPVOID instance) {
    const auto game = modulePath(nullptr);
    if (game.empty() || _wcsicmp(game.filename().c_str(), L"CrimsonDesert.exe") != 0) return 0;
    const auto bin = game.parent_path();
    openLog(bin);
    LOG("FAPS %s.", FAPS_VERSION_TEXT);
    outsiders::start(bin);
    people::start(bin.parent_path());
    ml::hooks::g_hookPlaced = &outsiders::watchHook;
    reserveRoutes();
    startAddresses();
    ui::configure(bin);
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        LOG_ERR("The overlay could not start (%d).", static_cast<int>(init));
        return 0;
    }
    auto& overlay = ml::Settings::Get();
    // With Kliffhanger loaded the swapchain is left alone, as before. With Hex Appeal it is wrapped as with nothing
    // else loaded: Hex Appeal 1.1.8 wraps the game's swapchain itself (with DLSS's Streamline), and left unwrapped here,
    // the window drew through the present hook on Hex Appeal's wrapper, which no frame went through: it never opened.
    // Wrapped, this mod's wrapper sits outside Hex Appeal's, and each frame reaches both.
    if (GetModuleHandleW(L"Kliffhanger.asi")) overlay.wrapSwapChain = 0;
    const bool reshade = config::number(L"Settings", L"UseReShadeEvents", 1) != 0;
    if (!ml::hooks::InstallDX12Hooks(static_cast<HMODULE>(instance), reshade)) LOG_ERR("The overlay is unavailable.");
    outsiders::logSummary("at start");
    return 0;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        // Only in the game. Anywhere else (the game's crash reporter, which the ASI loader also loads every .asi into)
        // F.A.P.S starts nothing: no thread, hook, log or file.
        if (!hostIsGame()) return TRUE;
        // F.A.P.S's code as loaded is kept, and mods loading after it are looked at as they load.
        outsiders::early(instance);
        if (const auto thread = CreateThread(nullptr, 0, start, instance, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
