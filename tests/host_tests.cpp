// F.A.P.S loaded where it isn't the game. The ASI loader in bin64 loads every .asi into each process started from there,
// the game's crash reporter (crashpad_handler.exe) too, which runs the whole session. There F.A.P.S must do nothing: its SDK
// answers no one, and it starts no thread and writes no file. In 0.6.93 the SDK answered there, and a mod calling it made
// bin64\Packs and bin64\Removed (an unstarted library's folders, taken from wherever that process stood).
// host_tests.exe <FAPS.asi> <scratch folder>: the scratch folder stands in for bin64 and is the process's working folder.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include "../sdk/include/faps.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

std::vector<std::wstring> listing(const std::filesystem::path& folder) {
    std::vector<std::wstring> names;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        names.push_back(it->path().lexically_relative(folder).wstring());
    std::sort(names.begin(), names.end());
    return names;
}

// This process's threads; with `module`, only those that started in its code (Windows adds loader and pool threads of
// its own as a module loads).
int threads(HMODULE module = nullptr) {
    using Query = LONG(NTAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
    static const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
    std::uintptr_t low = 0, high = 0;
    if (module) {
        const auto base = reinterpret_cast<std::uintptr_t>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        low = base;
        high = base + nt->OptionalHeader.SizeOfImage;
    }
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 entry{sizeof entry};
    int count = 0;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
        if (!module) {
            ++count;
            continue;
        }
        const auto thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
        std::uintptr_t start = 0;
        if (thread && query) query(thread, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, nullptr);
        if (thread) CloseHandle(thread);
        count += start >= low && start < high;
    }
    CloseHandle(snapshot);
    return count;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const std::filesystem::path asi = argv[1], bin = std::filesystem::absolute(argv[2]);
    std::error_code ignored;
    // As a player's crash reporter has it: without the SDK tests' variable.
    SetEnvironmentVariableW(L"FAPS_SDK_OUTSIDE_GAME_FOR_TESTS", nullptr);
    std::filesystem::remove_all(bin, ignored);
    std::filesystem::create_directories(bin, ignored);
    std::filesystem::copy_file(asi, bin / L"FAPS.asi", ignored);
    SetCurrentDirectoryW(bin.c_str());
    std::printf("FAPS.asi in a process that isn't the game (%ls)\n", asi.filename().c_str());
    const auto before = listing(bin);
    const int threadsBefore = threads();
    const auto module = LoadLibraryW((bin / L"FAPS.asi").c_str());
    check(module != nullptr, "it loads, as the ASI loader would load it");
    if (!module) return 1;
    Sleep(1500);

    using GetApi = const FapsApi*(FAPS_CALL*)(std::uint32_t);
    using Trigger = int(FAPS_CALL*)();
    using TriggerNamed = int(FAPS_CALL*)(const char*);
    const auto getApi = reinterpret_cast<GetApi>(GetProcAddress(module, "Faps_GetApi"));
    const auto trigger = reinterpret_cast<Trigger>(GetProcAddress(module, "Faps_Trigger"));
    const auto triggerNamed = reinterpret_cast<TriggerNamed>(GetProcAddress(module, "Faps_TriggerNamed"));
    const auto isWaiting = reinterpret_cast<Trigger>(GetProcAddress(module, "Faps_IsWaiting"));
    check(getApi && trigger && triggerNamed && isWaiting, "its SDK entries are still there, for a mod looking for them");
    const FapsApi* table = nullptr;
    for (std::uint32_t version = 1; version <= FAPS_VERSION && getApi && !table; ++version) table = getApi(version);
    check(!table, "but the SDK answers no one there: Faps_GetApi gives no table");
    // What a mod did with the table there in game: made a pack (and later took it away).
    if (table && table->new_pack) {
        char id[64]{};
        const int made = table->new_pack("Host test", id, sizeof id);
        std::printf("    new_pack in this process: %d\n", made);
    }
    check(!trigger || !trigger(), "Faps_Trigger does nothing");
    check(!triggerNamed || !triggerNamed("Bow"), "Faps_TriggerNamed does nothing");
    check(!isWaiting || !isWaiting(), "Faps_IsWaiting says no");
    Sleep(300);
    const int threadsAfter = threads(), own = threads(module);
    std::printf("    threads: %d before loading, %d after, %d of them started in FAPS.asi\n", threadsBefore, threadsAfter, own);
    check(own == 0, "it keeps no thread of its own running");
    auto after = listing(bin);
    std::vector<std::wstring> added;
    for (const auto& name : after)
        if (std::find(before.begin(), before.end(), name) == before.end() && name != L"FAPS.asi") added.push_back(name);
    for (const auto& name : added) std::printf("    written: %ls\n", name.c_str());
    check(added.empty(), "and it writes nothing where it stands: no log, library, settings or record");
    std::printf(failures ? "%d host checks failed\n" : "Host checks passed\n", failures);
    // Not unloaded: a module that started a thread (as 0.6.93 did) can't be unloaded under it safely.
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), failures ? 1 : 0);
    return failures ? 1 : 0;
}
