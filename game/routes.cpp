#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include "routes.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>

// Follows Kliffhanger's native_interaction.cpp (by TAS-69).
namespace faps {
namespace {

constexpr auto reach = static_cast<std::uintptr_t>((std::numeric_limits<std::int32_t>::max)());
constexpr std::size_t arenaSize = 0x10000;
constexpr std::size_t stride = 16;
constexpr std::size_t maxRoutes = 32;  // in one call

struct {
    unsigned char* start = nullptr;
    std::size_t used = 0;
} arena;
std::mutex lock;

unsigned char* allocateNear(std::uintptr_t low, std::uintptr_t high, std::size_t bytes) {
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const std::uintptr_t granularity = system.dwAllocationGranularity;
    const auto minimum = (std::max)(reinterpret_cast<std::uintptr_t>(system.lpMinimumApplicationAddress), high > reach ? high - reach : 0);
    const auto maximum = (std::min)(reinterpret_cast<std::uintptr_t>(system.lpMaximumApplicationAddress) - bytes, low + reach - bytes);
    const auto align = [granularity](std::uintptr_t at) { return (at + granularity - 1) & ~(granularity - 1); };
    for (auto at = align(minimum); at <= maximum;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<void*>(at), &region, sizeof region)) break;
        const auto end = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize;
        if (region.State == MEM_FREE && end - at >= bytes)
            if (auto* block = VirtualAlloc(reinterpret_cast<void*>(at), bytes, MEM_RESERVE, PAGE_NOACCESS))
                return static_cast<unsigned char*>(block);
        if (end <= at) break;
        at = align(end);
    }
    return nullptr;
}

bool executable(const void* address) {
    MEMORY_BASIC_INFORMATION region{};
    return VirtualQuery(address, &region, sizeof region) && region.State == MEM_COMMIT &&
           !(region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
           (region.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

// Holds every other thread while the call instructions change, and refuses when one is inside an instruction. The
// heap may be held by a paused thread, so nothing here allocates.
struct Pause {
    std::array<HANDLE, 1024> threads{};
    std::size_t count = 0;
    const char* failure = nullptr;

    ~Pause() {
        for (std::size_t i = 0; i < count; ++i) {
            ResumeThread(threads[i]);
            CloseHandle(threads[i]);
        }
    }

    bool hold(const Route* routes, std::size_t amount) {
        const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) {
            failure = "the game's threads could not be listed";
            return false;
        }
        THREADENTRY32 entry{};
        entry.dwSize = sizeof entry;
        const auto process = GetCurrentProcessId(), self = GetCurrentThreadId();
        for (BOOL more = Thread32First(snapshot, &entry); more && !failure; more = Thread32Next(snapshot, &entry)) {
            if (entry.th32OwnerProcessID != process || entry.th32ThreadID == self) continue;
            if (count == threads.size()) {
                failure = "the game has too many threads";
                break;
            }
            const auto thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                                           FALSE, entry.th32ThreadID);
            if (!thread) {
                if (GetLastError() == ERROR_INVALID_PARAMETER) continue;  // It ended.
                failure = "a game thread could not be opened";
                break;
            }
            if (SuspendThread(thread) == DWORD(-1)) {
                const bool ended = WaitForSingleObject(thread, 0) == WAIT_OBJECT_0;
                CloseHandle(thread);
                if (ended) continue;
                failure = "a game thread could not be held";
                break;
            }
            threads[count++] = thread;
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            if (!GetThreadContext(thread, &context)) {
                if (WaitForSingleObject(thread, 0) == WAIT_OBJECT_0) continue;
                failure = "a game thread could not be read";
                break;
            }
            for (std::size_t i = 0; i < amount; ++i)
                if (context.Rip > routes[i].site && context.Rip < routes[i].site + 5) failure = "the game is inside a call being routed";
        }
        CloseHandle(snapshot);
        return !failure;
    }
};

}

void reserveRoutes() {
    std::lock_guard guard(lock);
    if (arena.start) return;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    // Reachable from anywhere in the image.
    arena.start = allocateNear(base, base + nt->OptionalHeader.SizeOfImage, arenaSize);
    if (!arena.start) LOG_ERR("No memory is free near the game's code, so animation may not be able to start.");
}

bool installRoutes(Route* routes, std::size_t count, std::string& detail, bool& again) {
    std::lock_guard guard(lock);
    again = true;
    if (!arena.start) {
        detail = "no memory is free near the game's code";
        again = false;
        return false;
    }
    const std::size_t bytes = (count * stride + 0xfff) / 0x1000 * 0x1000;
    if (arena.used + bytes > arenaSize) {
        detail = "the route memory is used up";
        again = false;
        return false;
    }
    auto* relay = static_cast<unsigned char*>(VirtualAlloc(arena.start + arena.used, bytes, MEM_COMMIT, PAGE_READWRITE));
    if (!relay) {
        detail = "route memory could not be prepared";
        return false;
    }
    std::array<std::array<unsigned char, 5>, maxRoutes> replacement{};
    if (count > replacement.size()) {
        VirtualFree(relay, bytes, MEM_DECOMMIT);
        detail = "too many calls at once";
        again = false;
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto* stub = relay + i * stride;
        constexpr unsigned char jump[]{0xff, 0x25, 0, 0, 0, 0};
        std::memcpy(stub, jump, sizeof jump);
        std::memcpy(stub + sizeof jump, &routes[i].detour, sizeof(void*));
        replacement[i][0] = 0xe8;
        const auto offset = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(routes[i].site + 5));
        std::memcpy(replacement[i].data() + 1, &offset, 4);
    }
    DWORD old = 0;
    char text[160]{};
    bool installed = false;
    if (!VirtualProtect(relay, bytes, PAGE_EXECUTE_READ, &old) || !FlushInstructionCache(GetCurrentProcess(), relay, bytes)) {
        std::snprintf(text, sizeof text, "route memory could not be prepared (Windows error %lu)", GetLastError());
    } else {
        Pause pause;
        if (!pause.hold(routes, count)) {
            std::snprintf(text, sizeof text, "%s", pause.failure);
        } else {
            std::array<DWORD, maxRoutes> protection{};
            std::size_t prepared = 0;
            for (; prepared < count; ++prepared) {
                auto* at = reinterpret_cast<unsigned char*>(routes[prepared].site);
                std::int32_t offset = 0;
                if (*at != 0xe8) {
                    std::snprintf(text, sizeof text, "another mod changed a call this needs");
                    again = false;
                    break;
                }
                std::memcpy(&offset, at + 1, 4);
                auto* destination = at + 5 + offset;
                if (!executable(destination)) {
                    std::snprintf(text, sizeof text, "a call leads nowhere");
                    again = false;
                    break;
                }
                *routes[prepared].next = destination;
                if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &protection[prepared])) {
                    std::snprintf(text, sizeof text, "a call could not be changed (Windows error %lu)", GetLastError());
                    break;
                }
            }
            if (prepared == count) {
                for (std::size_t i = 0; i < count; ++i) {
                    std::memcpy(reinterpret_cast<void*>(routes[i].site), replacement[i].data(), 5);
                    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(routes[i].site), 5);
                }
                installed = true;
            }
            for (std::size_t i = prepared; i; --i) VirtualProtect(reinterpret_cast<void*>(routes[i - 1].site), 5, protection[i - 1], &old);
        }
    }
    if (installed) arena.used += bytes;
    else VirtualFree(relay, bytes, MEM_DECOMMIT);
    detail = text;
    return installed;
}

}
