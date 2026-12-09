#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <psapi.h>

#include "outsiders.h"

#include "config.h"
#include "../core/changes.h"
#include "../core/pack.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <vector>

#pragma comment(lib, "psapi.lib")

namespace faps::outsiders {
namespace {

std::filesystem::path home;  // bin64\FAPS
std::wstring homeLower;      // the same, lower case, ending in a backslash
std::filesystem::path settingsFile;
HMODULE self = nullptr;
std::atomic<bool> started{false};
bool watching = false;

std::wstring lower(std::wstring text) {
    for (auto& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}
std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>((std::max)(n, 0)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
std::string timeNow() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char text[16];
    std::snprintf(text, sizeof text, "%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
    return text;
}

// ---- Modules ---------------------------------------------------------------------------------------------------------

HMODULE moduleAt(const void* address) {
    HMODULE module = nullptr;
    if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                        static_cast<LPCWSTR>(address), &module))
        return nullptr;
    return module;
}
std::wstring modulePath(HMODULE module) {
    wchar_t path[MAX_PATH * 2]{};
    const auto n = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return n ? std::wstring(path, n) : std::wstring();
}
std::wstring moduleName(HMODULE module) { return std::filesystem::path(modulePath(module)).filename().wstring(); }

struct UNICODE_STRING {
    USHORT Length, MaximumLength;
    PWSTR Buffer;
};
std::mutex systemLock;
std::map<HMODULE, bool> systemModules;
// Whether a module is Windows' own. No lock of this file's is held while Windows is asked (it may want the loader's).
bool systemModule(HMODULE module) {
    {
        std::lock_guard held(systemLock);
        const auto found = systemModules.find(module);
        if (found != systemModules.end()) return found->second;
    }
    static const std::wstring windows = [] {
        wchar_t path[MAX_PATH]{};
        const auto n = GetWindowsDirectoryW(path, MAX_PATH);
        return lower(std::wstring(path, n)) + L"\\";
    }();
    const bool system = lower(modulePath(module)).rfind(windows, 0) == 0;
    std::lock_guard held(systemLock);
    if (systemModules.size() > 2048) systemModules.clear();
    systemModules[module] = system;
    return system;
}

// Reads memory that may not be there.
bool copyMemory(void* to, const void* from, std::size_t size) {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Where an instruction leads, when it is a jump or a call (the ways a patch or a hook starts); 0 otherwise.
std::uintptr_t jumpTarget(const std::uint8_t* at) {
    std::uint8_t b[16]{};
    if (!copyMemory(b, at, sizeof b)) return 0;
    std::int32_t rel = 0;
    std::uint64_t value = 0;
    const auto p = reinterpret_cast<std::uintptr_t>(at);
    if (b[0] == 0xE9 || b[0] == 0xE8) {
        std::memcpy(&rel, b + 1, 4);
        return p + 5 + rel;
    }
    if (b[0] == 0xEB) return p + 2 + static_cast<std::int8_t>(b[1]);
    if (b[0] == 0xFF && b[1] == 0x25) {
        std::memcpy(&rel, b + 2, 4);
        return copyMemory(&value, reinterpret_cast<const void*>(p + 6 + rel), 8) ? static_cast<std::uintptr_t>(value) : 0;
    }
    if (b[0] == 0x48 && b[1] == 0xB8 && b[10] == 0xFF && b[11] == 0xE0) {
        std::memcpy(&value, b + 2, 8);
        return static_cast<std::uintptr_t>(value);
    }
    if (b[0] == 0x49 && b[1] == 0xBB && b[10] == 0x41 && b[11] == 0xFF && b[12] == 0xE3) {
        std::memcpy(&value, b + 2, 8);
        return static_cast<std::uintptr_t>(value);
    }
    if (b[0] == 0x68 && b[5] == 0xC7 && b[6] == 0x44 && b[7] == 0x24 && b[8] == 0x04 && b[13] == 0xC3) {
        std::uint32_t lo = 0, hi = 0;
        std::memcpy(&lo, b + 1, 4);
        std::memcpy(&hi, b + 9, 4);
        return (std::uintptr_t(hi) << 32) | lo;
    }
    return 0;
}
// A jump's destination, followed through relay stubs that live outside any module, to the module behind them.
std::uintptr_t landing(std::uintptr_t target) {
    for (int hop = 0; hop < 4 && target && !moduleAt(reinterpret_cast<const void*>(target)); ++hop) {
        const auto next = jumpTarget(reinterpret_cast<const std::uint8_t*>(target));
        if (!next) break;
        target = next;
    }
    return target;
}
std::string place(std::uintptr_t address) {
    const auto module = moduleAt(reinterpret_cast<const void*>(address));
    char text[320];
    if (!module) std::snprintf(text, sizeof text, "%p", reinterpret_cast<void*>(address));
    else std::snprintf(text, sizeof text, "%s+0x%llX", narrow(moduleName(module)).c_str(),
                       static_cast<unsigned long long>(address - reinterpret_cast<std::uintptr_t>(module)));
    return text;
}

// ---- What other mods have done -------------------------------------------------------------------------------------------

struct Finding {
    std::set<std::string> files;
    int code = 0;                 // places in F.A.P.S's own code patched (not its detours' starts)
    std::set<std::string> calls;  // calls it hooked after F.A.P.S did
    bool sdkSeen = false;
    std::uint32_t sdk = 0;        // the SDK version it asked for, once it has
};
std::mutex findingsLock;
std::map<std::string, Finding> findings;
// The module whose SDK call is running on this thread, and which call: F.A.P.S's saves meanwhile are its doing.
thread_local HMODULE sdkModule = nullptr;
thread_local const char* sdkWhat = nullptr;  // by module; "another program" for a change no module could be named for

// ---- Library files -------------------------------------------------------------------------------------------------------

struct Print {
    std::wstring rel;  // its path under bin64\FAPS, as written
    std::uint64_t size = 0, time = 0, hash = 0;
    std::string digest;
};
std::mutex printsLock;
std::map<std::wstring, Print> prints;  // by path under bin64\FAPS, lower case
bool printsDirty = false;

std::wstring relativeOf(const std::filesystem::path& file) {
    const auto full = file.lexically_normal().wstring();
    if (lower(full).rfind(homeLower, 0) != 0) return {};
    return full.substr(homeLower.size());
}
// bin64\FAPS, once: in DllMain in the game (before any mod loaded after F.A.P.S writes there), at start otherwise.
void setHome(const std::filesystem::path& bin) {
    home = (bin / L"FAPS").lexically_normal();
    settingsFile = home / L"Settings.ini";
    auto lowered = lower(home.wstring());
    if (lowered.empty() || lowered.back() != L'\\') lowered += L'\\';
    homeLower = lowered;
}
bool tracked(const std::wstring& key) {
    return key == L"settings.ini" || (key.rfind(L"packs\\", 0) == 0 && key.size() > 10 && key.compare(key.size() - 10, 10, L"\\pack.json") == 0);
}
std::uint64_t fnv(const std::vector<char>& bytes) {
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : bytes) h = (h ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
    return h;
}
bool statOf(const std::filesystem::path& file, std::uint64_t& size, std::uint64_t& time) {
    std::error_code e;
    size = std::filesystem::file_size(file, e);
    if (e) return false;
    const auto when = std::filesystem::last_write_time(file, e);
    if (e) return false;
    time = static_cast<std::uint64_t>(when.time_since_epoch().count());
    return true;
}
Print take(const std::filesystem::path& file, const std::wstring& key) {
    Print p;
    p.rel = relativeOf(file);
    statOf(file, p.size, p.time);
    std::ifstream in(file, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
    p.hash = fnv(bytes);
    const std::string text(bytes.begin(), bytes.end());
    if (key == L"settings.ini") {
        p.digest = changes::flatten(changes::ofIni(text));
    } else {
        Pack pack;
        std::string error;
        if (readPackText(text, pack, error)) p.digest = changes::flatten(changes::ofPack(pack));
    }
    return p;
}

// Who wrote a file under bin64\FAPS last, as the file calls of other mods told it.
struct Wrote {
    std::string module, at;
    unsigned long long tick = 0;
};
std::mutex writersLock;
std::map<std::wstring, Wrote> writers;  // by path under bin64\FAPS, lower case

Wrote writerOf(const std::wstring& key, bool take) {
    std::lock_guard held(writersLock);
    const auto found = writers.find(key);
    if (found == writers.end() || GetTickCount64() - found->second.tick > 120000) return {};
    auto by = found->second;
    if (take) writers.erase(found);
    return by;
}

void noteFinding(const std::string& module, const std::string& file) {
    std::lock_guard held(findingsLock);
    findings[module].files.insert(file);
}

// Compares a file with what F.A.P.S last saw of it, and tells a change it did not make itself. One at a time: the folder
// watch and a library scan may come to the same change together, and it is told once.
std::mutex examineLock;
void examine(const std::filesystem::path& file, bool sinceLastSession) {
    std::lock_guard one(examineLock);
    const auto rel = relativeOf(file);
    const auto key = lower(rel);
    if (rel.empty() || !tracked(key)) return;
    std::uint64_t size = 0, time = 0;
    if (!statOf(file, size, time)) {
        // Gone: a pack deleted (F.A.P.S's own Studio may do that) is left untold, and seen afresh if it comes back.
        std::error_code e;
        if (!std::filesystem::exists(file, e) && !e) {
            std::lock_guard held(printsLock);
            if (prints.erase(key)) printsDirty = true;
        }
        return;
    }
    Print was;
    bool known = false;
    {
        std::lock_guard held(printsLock);
        const auto found = prints.find(key);
        known = found != prints.end();
        if (known) was = found->second;
    }
    if (known && was.size == size && was.time == time) return;
    const auto now = take(file, key);
    {
        std::lock_guard held(printsLock);
        prints[key] = now;
        printsDirty = true;
    }
    if (!known) {
        // New to the record: one another mod in the game wrote (a pack it added, or one it rewrote before F.A.P.S had
        // read it) is told, with nothing earlier to compare it with.
        const auto by = writerOf(key, true);
        if (!by.module.empty()) {
            LOG("[outside] %s wrote %s at %s; it is new to F.A.P.S's record, so there is nothing earlier to compare it with.",
                by.module.c_str(), narrow(rel).c_str(), by.at.c_str());
            noteFinding(by.module, narrow(rel));
        }
        return;
    }
    if (now.hash == was.hash) return;
    auto what = key == L"settings.ini" ? changes::describeIni(changes::unflatten(was.digest), changes::unflatten(now.digest))
                                       : changes::describePack(changes::unflatten(was.digest), changes::unflatten(now.digest));
    if (what.empty()) what = "nothing F.A.P.S tells apart (names, faces or other parts)";
    const auto shown = narrow(rel);
    const auto by = writerOf(key, true);
    if (!by.module.empty()) {
        LOG("[outside] %s wrote %s at %s: %s.", by.module.c_str(), shown.c_str(), by.at.c_str(), what.c_str());
        noteFinding(by.module, shown);
    } else if (sinceLastSession) {
        LOG("[outside] %s was changed outside F.A.P.S since the last session: %s.", shown.c_str(), what.c_str());
        noteFinding("another program", shown);
    } else {
        LOG("[outside] %s was changed outside F.A.P.S while the game ran, by another program or a mod it couldn't name: %s.",
            shown.c_str(), what.c_str());
        noteFinding("another program", shown);
    }
}

std::filesystem::path stateFile() { return home / L"Watched files.txt"; }

void loadState() {
    std::ifstream in(stateFile(), std::ios::binary);
    std::string line;
    std::lock_guard held(printsLock);
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> fields;
        std::size_t at = 0;
        for (int i = 0; i < 4; ++i) {
            const auto tab = line.find('\t', at);
            if (tab == std::string::npos) break;
            fields.push_back(line.substr(at, tab - at));
            at = tab + 1;
        }
        if (fields.size() < 4) continue;
        Print p;
        p.size = std::strtoull(fields[1].c_str(), nullptr, 10);
        p.time = std::strtoull(fields[2].c_str(), nullptr, 10);
        p.hash = std::strtoull(fields[3].c_str(), nullptr, 16);
        p.digest = line.substr(at);
        const int n = MultiByteToWideChar(CP_UTF8, 0, fields[0].c_str(), static_cast<int>(fields[0].size()), nullptr, 0);
        std::wstring key(static_cast<std::size_t>((std::max)(n, 0)), L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, fields[0].c_str(), static_cast<int>(fields[0].size()), key.data(), n);
        p.rel = key;
        prints[lower(key)] = std::move(p);
    }
}
void saveState() {
    std::map<std::wstring, Print> copy;
    {
        std::lock_guard held(printsLock);
        if (!printsDirty) return;
        printsDirty = false;
        copy = prints;
    }
    std::error_code ignored;
    std::filesystem::create_directories(home, ignored);
    std::ofstream out(stateFile(), std::ios::binary | std::ios::trunc);
    out << "# F.A.P.S: its library files as it last saw them, to tell a change another mod or program made. Safe to delete.\n";
    for (const auto& [key, p] : copy) {
        char numbers[96];
        std::snprintf(numbers, sizeof numbers, "\t%llu\t%llu\t%llx\t", static_cast<unsigned long long>(p.size),
                      static_cast<unsigned long long>(p.time), static_cast<unsigned long long>(p.hash));
        out << narrow(p.rel.empty() ? key : p.rel) << numbers << p.digest << '\n';
    }
}

// The packs and Settings.ini as they are now, for those not seen before.
std::size_t baseline() {
    std::vector<std::filesystem::path> files{settingsFile};
    std::error_code e;
    for (std::filesystem::directory_iterator it(home / L"Packs", e), end; !e && it != end; it.increment(e))
        if (it->is_directory(e)) files.push_back(it->path() / L"pack.json");
    std::size_t seen = 0;
    for (const auto& file : files) {
        const auto key = lower(relativeOf(file));
        if (key.empty() || !std::filesystem::exists(file, e)) continue;
        {
            std::lock_guard held(printsLock);
            if (prints.count(key)) continue;
        }
        examine(file, false);
        ++seen;
    }
    return seen;
}

// ---- Other mods' file calls ------------------------------------------------------------------------------------------------
//
// Each other mod's own import table entries for the Windows file calls that write (and the C runtime's, for mods that
// use it) are pointed at a thin stand-in that notes who wrote under bin64\FAPS, then calls what the entry held before.
// Nothing shared is patched: the functions themselves, and every other mod's hooks on them, are left as they are.

enum Fn {
    fCreateFileW, fCreateFileA, fCreateFile2, fMoveFileExW, fMoveFileExA, fMoveFileW, fMoveFileA, fReplaceFileW, fCopyFileW,
    fCopyFileExW, fDeleteFileW, fWriteProfileW, fWriteProfileA, fnCount
};
constexpr const char* fnNames[fnCount]{"CreateFileW", "CreateFileA", "CreateFile2", "MoveFileExW", "MoveFileExA", "MoveFileW",
                                       "MoveFileA", "ReplaceFileW", "CopyFileW", "CopyFileExW", "DeleteFileW",
                                       "WritePrivateProfileStringW", "WritePrivateProfileStringA"};
std::array<void*, fnCount> fallback{};

struct Patched {
    HMODULE module = nullptr;
    std::array<void*, fnCount> originals{};
};
SRWLOCK patchedLock = SRWLOCK_INIT;
std::vector<Patched> patched;
std::set<HMODULE> visited;  // modules looked at already
std::mutex visitLock;

void* original(Fn fn, const void* caller) {
    const auto module = moduleAt(caller);
    void* found = nullptr;
    AcquireSRWLockShared(&patchedLock);
    for (const auto& p : patched)
        if (p.module == module) {
            found = p.originals[fn];
            break;
        }
    ReleaseSRWLockShared(&patchedLock);
    return found ? found : fallback[fn];
}

// The first module on the stack, past this file's own stand-in, that isn't Windows': the one writing. None when that is
// F.A.P.S (through a module of Windows' it called). Whoever called that module doesn't matter: a mod writing F.A.P.S's
// files from a callback F.A.P.S made is still that mod writing.
std::string writerModule() {
    void* frames[48]{};
    const auto n = RtlCaptureStackBackTrace(1, 48, frames, nullptr);
    USHORT i = 0;
    while (i < n && moduleAt(frames[i]) == self) ++i;
    for (; i < n; ++i) {
        const auto module = moduleAt(frames[i]);
        if (!module || systemModule(module)) continue;
        return module == self ? std::string() : narrow(moduleName(module));
    }
    return {};
}
void noteWrite(const wchar_t* path) {
    if (!path || homeLower.empty()) return;
    wchar_t full[1024]{};
    const auto n = GetFullPathNameW(path, 1024, full, nullptr);
    if (!n || n >= 1024) return;
    const auto f = lower(std::wstring(full, n));
    if (f.rfind(homeLower, 0) != 0) return;
    const auto who = writerModule();
    if (who.empty()) return;
    std::lock_guard held(writersLock);
    if (writers.size() > 4096) writers.clear();
    writers[f.substr(homeLower.size())] = {who, timeNow(), GetTickCount64()};
}
void noteWriteA(const char* path) {
    if (!path) return;
    wchar_t wide[1024]{};
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, wide, 1024)) noteWrite(wide);
}
bool writes(DWORD access, DWORD disposition) {
    return (access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE)) != 0 ||
           disposition == CREATE_ALWAYS || disposition == TRUNCATE_EXISTING;
}

HANDLE WINAPI hkCreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags, HANDLE templ) {
    const auto next = reinterpret_cast<decltype(&CreateFileW)>(original(fCreateFileW, _ReturnAddress()));
    if (writes(access, disposition)) noteWrite(name);
    return next(name, access, share, sa, disposition, flags, templ);
}
HANDLE WINAPI hkCreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags, HANDLE templ) {
    const auto next = reinterpret_cast<decltype(&CreateFileA)>(original(fCreateFileA, _ReturnAddress()));
    if (writes(access, disposition)) noteWriteA(name);
    return next(name, access, share, sa, disposition, flags, templ);
}
HANDLE WINAPI hkCreateFile2(LPCWSTR name, DWORD access, DWORD share, DWORD disposition, LPCREATEFILE2_EXTENDED_PARAMETERS extra) {
    const auto next = reinterpret_cast<decltype(&CreateFile2)>(original(fCreateFile2, _ReturnAddress()));
    if (writes(access, disposition)) noteWrite(name);
    return next(name, access, share, disposition, extra);
}
BOOL WINAPI hkMoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags) {
    const auto next = reinterpret_cast<decltype(&MoveFileExW)>(original(fMoveFileExW, _ReturnAddress()));
    noteWrite(to);
    return next(from, to, flags);
}
BOOL WINAPI hkMoveFileExA(LPCSTR from, LPCSTR to, DWORD flags) {
    const auto next = reinterpret_cast<decltype(&MoveFileExA)>(original(fMoveFileExA, _ReturnAddress()));
    noteWriteA(to);
    return next(from, to, flags);
}
BOOL WINAPI hkMoveFileW(LPCWSTR from, LPCWSTR to) {
    const auto next = reinterpret_cast<decltype(&MoveFileW)>(original(fMoveFileW, _ReturnAddress()));
    noteWrite(to);
    return next(from, to);
}
BOOL WINAPI hkMoveFileA(LPCSTR from, LPCSTR to) {
    const auto next = reinterpret_cast<decltype(&MoveFileA)>(original(fMoveFileA, _ReturnAddress()));
    noteWriteA(to);
    return next(from, to);
}
BOOL WINAPI hkReplaceFileW(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD flags, LPVOID a, LPVOID b) {
    const auto next = reinterpret_cast<decltype(&ReplaceFileW)>(original(fReplaceFileW, _ReturnAddress()));
    noteWrite(replaced);
    return next(replaced, replacement, backup, flags, a, b);
}
BOOL WINAPI hkCopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists) {
    const auto next = reinterpret_cast<decltype(&CopyFileW)>(original(fCopyFileW, _ReturnAddress()));
    noteWrite(to);
    return next(from, to, failIfExists);
}
BOOL WINAPI hkCopyFileExW(LPCWSTR from, LPCWSTR to, LPPROGRESS_ROUTINE progress, LPVOID data, LPBOOL cancel, DWORD flags) {
    const auto next = reinterpret_cast<decltype(&CopyFileExW)>(original(fCopyFileExW, _ReturnAddress()));
    noteWrite(to);
    return next(from, to, progress, data, cancel, flags);
}
BOOL WINAPI hkDeleteFileW(LPCWSTR name) {
    const auto next = reinterpret_cast<decltype(&DeleteFileW)>(original(fDeleteFileW, _ReturnAddress()));
    noteWrite(name);
    return next(name);
}
BOOL WINAPI hkWriteProfileW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file) {
    const auto next = reinterpret_cast<decltype(&WritePrivateProfileStringW)>(original(fWriteProfileW, _ReturnAddress()));
    noteWrite(file);
    return next(section, key, value, file);
}
BOOL WINAPI hkWriteProfileA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file) {
    const auto next = reinterpret_cast<decltype(&WritePrivateProfileStringA)>(original(fWriteProfileA, _ReturnAddress()));
    noteWriteA(file);
    return next(section, key, value, file);
}
const std::array<void*, fnCount> stand{reinterpret_cast<void*>(&hkCreateFileW), reinterpret_cast<void*>(&hkCreateFileA),
    reinterpret_cast<void*>(&hkCreateFile2), reinterpret_cast<void*>(&hkMoveFileExW), reinterpret_cast<void*>(&hkMoveFileExA),
    reinterpret_cast<void*>(&hkMoveFileW), reinterpret_cast<void*>(&hkMoveFileA), reinterpret_cast<void*>(&hkReplaceFileW),
    reinterpret_cast<void*>(&hkCopyFileW), reinterpret_cast<void*>(&hkCopyFileExW), reinterpret_cast<void*>(&hkDeleteFileW),
    reinterpret_cast<void*>(&hkWriteProfileW), reinterpret_cast<void*>(&hkWriteProfileA)};

bool fileDll(const char* name) {
    std::string n(name);
    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return n == "kernel32.dll" || n == "kernelbase.dll" || n.rfind("api-ms-win-core-file-", 0) == 0 ||
           n.rfind("api-ms-win-core-kernel32-legacy", 0) == 0 || n.rfind("api-ms-win-core-privateprofile", 0) == 0;
}

// One module's import table entries for the file calls: found, published with what they held, then pointed here.
int patchImports(HMODULE module) {
    const auto base = reinterpret_cast<std::uint8_t*>(module);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!copyMemory(&dos, base, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || !copyMemory(&nt, base + dos.e_lfanew, sizeof nt) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64)
        return 0;
    const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return 0;
    // Only what lies inside the module's own image is read: a packed or odd module is left alone, never followed out.
    const std::uint64_t imageSize = nt.OptionalHeader.SizeOfImage;
    const auto inside = [&](std::uint64_t rva, std::uint64_t bytes) { return rva && rva + bytes <= imageSize; };
    if (!inside(dir.VirtualAddress, sizeof(IMAGE_IMPORT_DESCRIPTOR))) return 0;
    struct Slot { void** at; Fn fn; };
    std::vector<Slot> slots;
    Patched entry;
    entry.module = module;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
         inside(static_cast<std::uint64_t>(reinterpret_cast<std::uint8_t*>(d) - base), sizeof *d) && d->Name; ++d) {
        if (!inside(d->Name, 1) || !d->OriginalFirstThunk || !d->FirstThunk || !inside(d->OriginalFirstThunk, 8) || !inside(d->FirstThunk, 8))
            continue;
        if (!fileDll(reinterpret_cast<const char*>(base + d->Name))) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
        auto* entries = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
        for (; inside(static_cast<std::uint64_t>(reinterpret_cast<std::uint8_t*>(names) - base), 8) &&
               inside(static_cast<std::uint64_t>(reinterpret_cast<std::uint8_t*>(entries) - base), 8) && names->u1.AddressOfData;
             ++names, ++entries) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            if (!inside(names->u1.AddressOfData, sizeof(IMAGE_IMPORT_BY_NAME) + 32)) continue;
            const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            for (int f = 0; f < fnCount; ++f) {
                if (std::strcmp(reinterpret_cast<const char*>(byName->Name), fnNames[f]) != 0) continue;
                void** at = reinterpret_cast<void**>(&entries->u1.Function);
                // Not bound yet (the module is still loading): left for a later look.
                if (*at != stand[f] && !moduleAt(*at)) return -1;
                if (*at != stand[f]) {
                    entry.originals[f] = *at;
                    slots.push_back({at, static_cast<Fn>(f)});
                }
                break;
            }
        }
    }
    if (slots.empty()) return 0;
    AcquireSRWLockExclusive(&patchedLock);
    patched.push_back(entry);
    ReleaseSRWLockExclusive(&patchedLock);
    int done = 0;
    for (const auto& slot : slots) {
        DWORD old = 0;
        if (!VirtualProtect(slot.at, sizeof(void*), PAGE_READWRITE, &old)) continue;
        InterlockedExchangePointer(slot.at, stand[slot.fn]);
        VirtualProtect(slot.at, sizeof(void*), old, &old);
        ++done;
    }
    return done;
}

std::size_t patchModules() {
    if (!watching) return 0;
    std::lock_guard held(visitLock);
    std::size_t looked = 0;
    HMODULE modules[1024]{};
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &needed)) return 0;
    const auto count = (std::min<DWORD>)(needed / sizeof(HMODULE), static_cast<DWORD>(std::size(modules)));
    const auto exe = GetModuleHandleW(nullptr);
    for (DWORD i = 0; i < count; ++i) {
        const auto module = modules[i];
        if (module == self || module == exe || visited.count(module)) continue;
        visited.insert(module);
        const auto name = lower(moduleName(module));
        // The C runtime's own calls carry what mods built on it write; any other Windows module is left alone.
        if (systemModule(module) && name != L"ucrtbase.dll") continue;
        ++looked;
        if (patchImports(module) < 0) visited.erase(module);
    }
    return looked;
}

// Each module as it loads, from DllMain on: a mod loaded after F.A.P.S is looked at before its own start runs.
struct DllNotice {
    ULONG flags;
    const UNICODE_STRING* full;
    const UNICODE_STRING* base;
    void* dllBase;
    ULONG size;
};
VOID CALLBACK moduleLoaded(ULONG reason, const DllNotice* notice, PVOID) {
    if (reason != 1 || !notice || !notice->dllBase || !watching) return;
    const auto module = static_cast<HMODULE>(notice->dllBase);
    // Never waits: a look already under way elsewhere takes this module in its next round instead.
    std::unique_lock held(visitLock, std::try_to_lock);
    if (!held || visited.count(module)) return;
    const auto name = lower(moduleName(module));
    if (systemModule(module) && name != L"ucrtbase.dll") {
        visited.insert(module);
        return;
    }
    if (patchImports(module) >= 0) visited.insert(module);
}

// ---- F.A.P.S's own code and hooks ------------------------------------------------------------------------------------------

struct Code {
    std::uint8_t* start = nullptr;
    std::vector<std::uint8_t> pristine;
} code;
std::set<std::size_t> toldSites;
std::mutex codeLock;  // one look at F.A.P.S's code at a time

// F.A.P.S's hooks: each call it hooked (where it leads into F.A.P.S, watched for another mod's hook over it) and its
// detours (their first bytes, where another mod's hook on the same call may land).
struct Watched {
    std::string name;
    const std::uint8_t* at = nullptr;
    std::array<std::uint8_t, 16> bytes{};
    bool told = false;
};
std::mutex hooksLock;
std::vector<Watched> hooked;
std::vector<std::pair<const std::uint8_t*, std::string>> detours;

void keepCode() {
    const auto base = reinterpret_cast<std::uint8_t*>(self);
    if (!base) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        if (section->Characteristics & IMAGE_SCN_CNT_CODE) {
            code.start = base + section->VirtualAddress;
            code.pristine.assign(code.start, code.start + section->Misc.VirtualSize);
            return;
        }
}

void checkCode() {
    std::lock_guard one(codeLock);
    const auto n = code.pristine.size();
    if (!n) return;
    const auto selfName = narrow(moduleName(self));
    for (std::size_t block = 0; block < n; block += 4096) {
        const auto size = (std::min<std::size_t>)(4096, n - block);
        if (std::memcmp(code.start + block, code.pristine.data() + block, size) == 0) continue;
        for (std::size_t i = block; i < block + size;) {
            if (code.start[i] == code.pristine[i]) {
                ++i;
                continue;
            }
            std::size_t end = i + 1, same = 0;
            while (end < n && same < 16) {
                same = code.start[end] == code.pristine[end] ? same + 1 : 0;
                ++end;
            }
            const auto length = end - same - i;
            // The start of one of F.A.P.S's own detours: another mod hooking the same call after it, through F.A.P.S's
            // hook (some hooking libraries follow a jump already there to the function it leads to). A hook chain, not
            // a change to F.A.P.S.
            std::size_t entry = i;
            std::string call;
            {
                std::lock_guard held(hooksLock);
                for (const auto& [at, name] : detours) {
                    const auto offset = static_cast<std::size_t>(at - code.start);
                    if (at >= code.start && offset <= i && i < offset + 6) {
                        entry = offset;
                        call = name;
                        break;
                    }
                }
            }
            const auto rva = static_cast<std::size_t>(code.start + entry - reinterpret_cast<std::uint8_t*>(self));
            if (toldSites.insert(rva).second) {
                const auto target = landing(jumpTarget(code.start + entry));
                const auto by = target ? moduleAt(reinterpret_cast<const void*>(target)) : nullptr;
                const auto patcher = by && by != self ? narrow(moduleName(by)) : std::string();
                if (!call.empty()) {
                    LOG("[outside] %s hooked %s after F.A.P.S, so its hook runs in front of F.A.P.S's (%s+0x%zX -> %s). Both still run as "
                        "long as its hook passes the call on, as hooks do; this is normal when two mods hook the same call.",
                        patcher.empty() ? "A mod F.A.P.S couldn't name" : patcher.c_str(), call.c_str(), selfName.c_str(), rva,
                        target ? place(target).c_str() : "somewhere outside any module");
                    std::lock_guard held(findingsLock);
                    findings[patcher.empty() ? std::string("another program") : patcher].calls.insert(call);
                } else {
                    if (!patcher.empty())
                        LOG("[outside] F.A.P.S's own code at %s+0x%zX (%zu bytes) was patched by %s (it now jumps to %s).", selfName.c_str(),
                            rva, length, patcher.c_str(), place(target).c_str());
                    else
                        LOG("[outside] F.A.P.S's own code at %s+0x%zX (%zu bytes) was patched, by a mod F.A.P.S couldn't name.",
                            selfName.c_str(), rva, length);
                    std::lock_guard held(findingsLock);
                    ++findings[patcher.empty() ? std::string("another program") : patcher].code;
                }
            }
            i = end;
        }
    }
}

void checkHooks() {
    std::lock_guard held(hooksLock);
    for (auto& w : hooked) {
        if (w.told) continue;
        std::array<std::uint8_t, 16> now{};
        if (!copyMemory(now.data(), w.at, now.size()) || now == w.bytes) continue;
        const auto target = landing(jumpTarget(w.at));
        const auto by = target ? moduleAt(reinterpret_cast<const void*>(target)) : nullptr;
        if (by == self) {
            w.bytes = now;  // F.A.P.S placed it again itself
            continue;
        }
        w.told = true;
        const auto taker = by ? narrow(moduleName(by)) : std::string();
        if (!target) {
            LOG("[outside] F.A.P.S's hook on %s (%s) was undone after F.A.P.S placed it (it no longer leads anywhere), by a mod F.A.P.S "
                "couldn't name.", w.name.c_str(), place(reinterpret_cast<std::uintptr_t>(w.at)).c_str());
        } else if (!taker.empty()) {
            LOG("[outside] %s hooked %s after F.A.P.S, so its hook runs in front of F.A.P.S's (%s -> %s). Both still run as long as its "
                "hook passes the call on, as hooks do; this is normal when two mods hook the same call.",
                taker.c_str(), w.name.c_str(), place(reinterpret_cast<std::uintptr_t>(w.at)).c_str(), place(target).c_str());
        } else {
            LOG("[outside] F.A.P.S's hook on %s (%s) was changed after F.A.P.S placed it, by a mod F.A.P.S couldn't name.", w.name.c_str(),
                place(reinterpret_cast<std::uintptr_t>(w.at)).c_str());
        }
        std::lock_guard findingsHeld(findingsLock);
        findings[taker.empty() ? std::string("another program") : taker].calls.insert(w.name);
    }
}

// ---- The folder watch and the round ----------------------------------------------------------------------------------------

std::mutex pendingLock;
std::map<std::wstring, unsigned long long> pending;  // relative path as given -> when it changed
std::set<std::pair<std::string, std::wstring>> toldOther;

void processPending(bool now) {
    std::vector<std::wstring> due;
    {
        std::lock_guard held(pendingLock);
        const auto tick = GetTickCount64();
        for (auto it = pending.begin(); it != pending.end();) {
            if (now || tick - it->second > 400) {
                due.push_back(it->first);
                it = pending.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (const auto& rel : due) {
        const auto key = lower(rel);
        if (tracked(key)) {
            examine(home / rel, false);
            continue;
        }
        // Any other file of F.A.P.S's: said once, when another mod in the game is known to have written it.
        if (key.size() > 4 && key.compare(key.size() - 4, 4, L".tmp") == 0) continue;
        const auto by = writerOf(key, false);
        if (by.module.empty() || !toldOther.insert({by.module, key}).second) continue;
        std::error_code e;
        const bool gone = !std::filesystem::exists(home / rel, e) && !e;
        LOG("[outside] %s %s %s at %s.", by.module.c_str(), gone ? "deleted" : "wrote", narrow(rel).c_str(), by.at.c_str());
        noteFinding(by.module, narrow(rel));
    }
}

DWORD WINAPI watchFolder(LPVOID) {
    const HANDLE folder = CreateFileW(home.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (folder == INVALID_HANDLE_VALUE) return 0;
    alignas(DWORD) static std::uint8_t buffer[64 * 1024];
    for (;;) {
        DWORD got = 0;
        if (!ReadDirectoryChangesW(folder, buffer, sizeof buffer, TRUE,
                                   FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE, &got, nullptr, nullptr))
            break;
        std::lock_guard held(pendingLock);
        const auto tick = GetTickCount64();
        if (!got) {
            // Too many at once to list: every tracked file is looked at again.
            std::lock_guard printsHeld(printsLock);
            for (const auto& [key, print] : prints) pending[print.rel.empty() ? key : print.rel] = tick;
            continue;
        }
        for (DWORD at = 0;;) {
            const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer + at);
            pending[std::wstring(info->FileName, info->FileNameLength / sizeof(wchar_t))] = tick;
            if (!info->NextEntryOffset) break;
            at += info->NextEntryOffset;
        }
    }
    CloseHandle(folder);
    return 0;
}

std::string lastSummary;
std::mutex summaryLock;

std::string summaryLine() {
    const auto lines = summary();
    if (lines.empty()) return "none seen";
    std::string text;
    for (const auto& line : lines) text += (text.empty() ? "" : " | ") + line;
    return text;
}

DWORD WINAPI watchRound(LPVOID) {
    {
        auto at = GetTickCount64();
        if (watching) {
            const auto modules = patchModules();
            LOG("[outside] Looked at the %zu mods and libraries loaded before F.A.P.S for their file calls (%llu ms).", modules,
                GetTickCount64() - at);
        }
        at = GetTickCount64();
        const auto seen = baseline();
        if (seen) LOG("[outside] %zu files new to F.A.P.S's record were read for it (%llu ms).", seen, GetTickCount64() - at);
    }
    const auto began = GetTickCount64();
    unsigned long long lastModules = 0, lastCode = 0, lastSave = 0;
    bool summed = false, codeTold = false;
    int problems = 0;
    // Each step on its own: one that meets a problem (a file that can't be read, say) is told once, and the watch goes on.
    const auto step = [&](const char* what, auto&& work) {
        try {
            work();
        } catch (const std::exception& e) {
            if (problems++ < 3) LOG("[outside] The watch met a problem (%s: %s) and goes on.", what, e.what());
        } catch (...) {
            if (problems++ < 3) LOG("[outside] The watch met a problem (%s) and goes on.", what);
        }
    };
    for (;;) {
        const auto now = GetTickCount64(), age = now - began;
        step("files", [] { processPending(false); });
        if (now - lastModules >= (age < 120000 ? 2000ull : 30000ull)) {
            lastModules = now;
            step("mods", [] { patchModules(); });
        }
        if (age >= 5000 && now - lastCode >= 30000) {
            lastCode = now;
            step("code", [] {
                checkCode();
                checkHooks();
            });
            // Once, so a log shows the check ran: F.A.P.S's code and hooks as they are.
            if (!codeTold) {
                codeTold = true;
                std::size_t hooks = 0, kept = 0;
                {
                    std::lock_guard held(hooksLock);
                    hooks = hooked.size();
                    kept = detours.size();
                }
                bool changed = false;
                {
                    std::lock_guard one(codeLock);
                    changed = !toldSites.empty();
                }
                LOG("[outside] F.A.P.S's own code (%zu KB) and its %zu hooks (%zu detours) checked: %s.", code.pristine.size() / 1024, hooks,
                    kept, changed ? "what changed is told above" : "nothing changed");
            }
        }
        if (!summed && age >= 60000) {
            summed = true;
            step("summary", [] { logSummary("after the first minute", true); });
        }
        if (now - lastSave >= 2000) {
            lastSave = now;
            step("record", [] { saveState(); });
        }
        Sleep(200);
    }
}

void readFallbacks() {
    const HMODULE kernelBase = GetModuleHandleW(L"kernelbase.dll"), kernel32 = GetModuleHandleW(L"kernel32.dll");
    for (int f = 0; f < fnCount; ++f) {
        void* p = kernelBase ? reinterpret_cast<void*>(GetProcAddress(kernelBase, fnNames[f])) : nullptr;
        if (!p && kernel32) p = reinterpret_cast<void*>(GetProcAddress(kernel32, fnNames[f]));
        fallback[f] = p;
    }
}

}  // namespace

void start(const std::filesystem::path& bin) {
    if (started.exchange(true)) return;
    const auto began = GetTickCount64();
    // Set already when F.A.P.S loaded in the game (early), for the file calls of mods loading after it.
    if (homeLower.empty()) setHome(bin);
    if (!self) {
        self = moduleAt(reinterpret_cast<const void*>(&start));
        keepCode();
        readFallbacks();
    }
    observeFiles(&sawFile);
    config::settingsWritten = &settingsWritten;
    loadState();
    // Since the last session: each file it saw, as it is now (a file's size and time alone, unless it changed).
    std::vector<std::wstring> known;
    {
        std::lock_guard held(printsLock);
        for (const auto& [key, print] : prints) known.push_back(print.rel.empty() ? key : print.rel);
    }
    for (const auto& key : known) examine(home / key, true);
    watching = config::number(L"Settings", L"WatchOtherMods", 1) != 0;
    if (watching) {
        if (const auto thread = CreateThread(nullptr, 0, &watchFolder, nullptr, 0, nullptr)) CloseHandle(thread);
    } else {
        LOG("[outside] WatchOtherMods=0: other mods' file calls and F.A.P.S's folder are not watched; its own code still is.");
    }
    LOG("[outside] Watching for other mods touching F.A.P.S (%zu files known from the last session, %llu ms).", known.size(),
        GetTickCount64() - began);
    // The rest - the packs not seen before, and the mods loaded before F.A.P.S - on its own thread, so F.A.P.S's start
    // isn't held up by a large library.
    if (const auto thread = CreateThread(nullptr, 0, &watchRound, nullptr, 0, nullptr)) CloseHandle(thread);
}

void sawFile(const std::filesystem::path& file, bool wrote) {
    if (!started.load()) return;
    const auto key = lower(relativeOf(file));
    if (key.empty() || !tracked(key)) return;
    if (!wrote) {
        examine(file, false);
        return;
    }
    writerOf(key, true);  // F.A.P.S wrote it last, whoever wrote before
    const auto p = take(file, key);
    Print was;
    bool known = false;
    {
        std::lock_guard held(printsLock);
        const auto found = prints.find(key);
        known = found != prints.end();
        if (known) was = found->second;
        prints[key] = p;
        printsDirty = true;
    }
    // F.A.P.S saved it because another module asked through the SDK: told as that module's doing.
    if (!sdkModule || sdkModule == self) return;
    const auto who = narrow(moduleName(sdkModule));
    const auto shown = narrow(p.rel.empty() ? relativeOf(file) : p.rel);
    if (!known) {
        LOG("[outside] %s had F.A.P.S make %s through the SDK (%s) at %s.", who.c_str(), shown.c_str(), sdkWhat ? sdkWhat : "a call",
            timeNow().c_str());
    } else {
        if (p.hash == was.hash) return;
        auto what = key == L"settings.ini" ? changes::describeIni(changes::unflatten(was.digest), changes::unflatten(p.digest))
                                           : changes::describePack(changes::unflatten(was.digest), changes::unflatten(p.digest));
        if (what.empty()) what = "nothing F.A.P.S tells apart (names, faces or other parts)";
        LOG("[outside] %s had F.A.P.S save %s through the SDK (%s) at %s: %s.", who.c_str(), shown.c_str(), sdkWhat ? sdkWhat : "a call",
            timeNow().c_str(), what.c_str());
    }
    noteFinding(who, shown);
}

SdkCall::SdkCall(const void* returnAddress, const char* what) {
    if (sdkModule) return;  // the outer call is the one told
    const auto module = moduleAt(returnAddress);
    if (!module || module == self) return;
    sdkCaller(returnAddress, 0);
    sdkModule = module;
    sdkWhat = what;
    outer_ = true;
}
SdkCall::~SdkCall() {
    if (!outer_) return;
    sdkModule = nullptr;
    sdkWhat = nullptr;
}

void settingsWritten() { sawFile(settingsFile, true); }

void sdkCaller(const void* returnAddress, std::uint32_t version) {
    const auto module = moduleAt(returnAddress);
    if (!module || module == self) return;
    const auto name = narrow(moduleName(module));
    {
        std::lock_guard held(findingsLock);
        auto& f = findings[name];
        // Told once a module, and once more if it first called without saying which version it asked for.
        if (f.sdkSeen && (f.sdk || !version)) return;
        f.sdkSeen = true;
        if (version) f.sdk = version;
    }
    if (version) LOG("[outside] %s uses the F.A.P.S SDK (version %u).", name.c_str(), static_cast<unsigned>(version));
    else LOG("[outside] %s uses the F.A.P.S SDK.", name.c_str());
}

void sdkRefused(const void* returnAddress, const char* what, const std::string& subject, const std::string& reason) {
    const auto module = moduleAt(returnAddress);
    const auto name = module ? narrow(moduleName(module)) : std::string("A mod");
    static std::mutex toldLock;
    static std::set<std::string> told;
    {
        std::lock_guard held(toldLock);
        if (told.size() > 4096 || !told.insert(name + '|' + what + '|' + subject + '|' + reason).second) return;
    }
    LOG("[sdk] %s's %s(%s) was refused: %s", name.c_str(), what, subject.c_str(), reason.empty() ? "no reason given" : reason.c_str());
}

void early(void* module) {
    if (self) return;
    self = static_cast<HMODULE>(module);
    keepCode();
    readFallbacks();
    setHome(config::folder());
    // Whether to watch is read here already, straight from the files, as config's own reading would: Settings.ini, then
    // FAPS.ini.
    const auto bin = config::folder();
    const auto own = (bin / L"FAPS" / L"Settings.ini").wstring(), shipped = (bin / L"FAPS.ini").wstring();
    int watch = static_cast<int>(GetPrivateProfileIntW(L"Settings", L"WatchOtherMods", -1, own.c_str()));
    if (watch < 0) watch = static_cast<int>(GetPrivateProfileIntW(L"Settings", L"WatchOtherMods", 1, shipped.c_str()));
    watching = watch != 0;
    if (!watching) return;
    using Register = LONG(NTAPI*)(ULONG, PVOID, PVOID, PVOID*);
    if (const auto ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (const auto reg = reinterpret_cast<Register>(GetProcAddress(ntdll, "LdrRegisterDllNotification"))) {
            static PVOID cookie = nullptr;
            reg(0, reinterpret_cast<PVOID>(&moduleLoaded), nullptr, &cookie);
        }
}

void logSummary(const char* when, bool always) {
    const auto line = summaryLine();
    std::lock_guard held(summaryLock);
    if (line == lastSummary && !lastSummary.empty()) {
        if (always) LOG("[outside] Other mods touching F.A.P.S, %s: as at start (%s).", when, line.c_str());
        return;
    }
    lastSummary = line;
    LOG("[outside] Other mods touching F.A.P.S, %s: %s.", when, line.c_str());
}

void watchHook(const char* name, const void* address, const void* detour) {
    const std::string call = name ? name : "a call";
    std::lock_guard held(hooksLock);
    // Its detour, when it is F.A.P.S's own code: another mod's hook on the same call may land on its first bytes.
    const auto* entry = static_cast<const std::uint8_t*>(detour);
    if (entry && code.start && entry >= code.start && entry < code.start + code.pristine.size() &&
        std::none_of(detours.begin(), detours.end(), [&](const auto& d) { return d.first == entry; }))
        detours.emplace_back(entry, call);
    if (!address) return;
    Watched w;
    w.name = call;
    w.at = static_cast<const std::uint8_t*>(address);
    if (!copyMemory(w.bytes.data(), address, w.bytes.size())) return;
    for (auto& existing : hooked)
        if (existing.at == w.at) {
            existing = w;
            return;
        }
    hooked.push_back(std::move(w));
}

std::vector<std::string> summary() {
    std::lock_guard held(findingsLock);
    std::vector<std::string> lines;
    for (const auto& [module, f] : findings) {
        std::vector<std::string> parts;
        if (!f.files.empty()) {
            std::string files;
            int shown = 0;
            for (const auto& file : f.files) {
                if (shown++ == 3) break;
                files += (files.empty() ? "" : ", ") + file;
            }
            if (f.files.size() > 3) files += " and " + std::to_string(f.files.size() - 3) + " more";
            parts.push_back("changed " + std::to_string(f.files.size()) + " of F.A.P.S's files (" + files + ")" +
                            (f.files.size() >= 10 ? ", many at once, like one mod's rewrite of the whole library" : ""));
        }
        if (f.code) parts.push_back("patched F.A.P.S's own code at " + std::to_string(f.code) + (f.code == 1 ? " place" : " places"));
        if (!f.calls.empty()) {
            std::string calls;
            for (const auto& call : f.calls) calls += (calls.empty() ? "" : ", ") + call;
            parts.push_back(std::string(f.calls.size() == 1 ? "hooked the same call as F.A.P.S (" : "hooked the same calls as F.A.P.S (") + calls + ")");
        }
        if (f.sdkSeen) parts.push_back(f.sdk ? "uses the SDK (version " + std::to_string(f.sdk) + ")" : std::string("uses the SDK"));
        std::string line = module + ": ";
        for (std::size_t i = 0; i < parts.size(); ++i) line += (i ? "; " : "") + parts[i];
        lines.push_back(line);
    }
    return lines;
}

void checkNowForTests() {
    patchModules();
    if (const auto seen = baseline()) LOG("[outside] %zu files new to F.A.P.S's record were read for it.", seen);
    processPending(true);
    checkCode();
    checkHooks();    printsDirty = true;
    saveState();
}

std::filesystem::path stateFileForTests() { return stateFile(); }

}
