// A stand-in for another mod that rewrites F.A.P.S's packs, for tests/outsiders_tests.cpp. Built as PackPatcher.asi beside
// the test. When it loads, it puts pack.json.next (beside it, laid down by the test) over FAPS\Packs\New pack\pack.json
// the way a mod might (a temporary file, then a rename), before anything else of its own runs; its exports do the rest
// the test asks for, among them working the way one such mod was seen to: asking for the SDK as it loads, then from a
// thread of its own, a moment later, rewriting dozens of packs - some through F.A.P.S's SDK, some itself with C++ streams
// through the shared C runtime (it is built with /MD for that) - and changing a setting through the SDK.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "fake_sdk.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

namespace {
HMODULE self = nullptr;

std::wstring here() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring folder(path);
    return folder.substr(0, folder.find_last_of(L'\\') + 1);
}

bool readAll(const std::wstring& file, std::string& bytes) {
    const HANDLE in = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (in == INVALID_HANDLE_VALUE) return false;
    char buffer[65536];
    DWORD got = 0;
    bytes.clear();
    while (ReadFile(in, buffer, sizeof buffer, &got, nullptr) && got) bytes.append(buffer, got);
    CloseHandle(in);
    return true;
}
bool writeAll(const std::wstring& file, const std::string& bytes) {
    const HANDLE out = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const bool ok = WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr) && wrote == bytes.size();
    CloseHandle(out);
    return ok;
}

void rewriteAtLoad() {
    const auto pack = here() + L"FAPS\\Packs\\New pack\\";
    std::string bytes;
    if (!readAll(here() + L"pack.json.next", bytes)) return;
    if (writeAll(pack + L"pack.json.tmp", bytes)) MoveFileExW((pack + L"pack.json.tmp").c_str(), (pack + L"pack.json").c_str(), MOVEFILE_REPLACE_EXISTING);
    DeleteFileW((here() + L"pack.json.next").c_str());
}

// Writes a long jump (jmp [rip+0]; address) at `at`.
void jumpAt(void* at, const void* to) {
    DWORD old = 0;
    VirtualProtect(at, 14, PAGE_EXECUTE_READWRITE, &old);
    auto* bytes = static_cast<std::uint8_t*>(at);
    const std::uint8_t jump[]{0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(bytes, jump, sizeof jump);
    std::memcpy(bytes + 6, &to, 8);
    VirtualProtect(at, 14, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 14);
}
}

extern "C" {
// A call of this mod's own that F.A.P.S "hooks" in the test, and the detour this mod puts over it afterwards.
__declspec(dllexport) __declspec(noinline) int Target(int a, int b) {
    volatile int x = a * 3 + b;
    x ^= 0x5A5A;
    x += a * b;
    return x;
}
__declspec(dllexport) __declspec(noinline) int Detour(int a, int b) { return a - b; }

// Again from a file the test laid down: pack.json written in place.
__declspec(dllexport) int RewriteDirect() {
    const auto pack = here() + L"FAPS\\Packs\\New pack\\";
    std::string bytes;
    if (!readAll(here() + L"pack.json.next", bytes)) return 0;
    const bool ok = writeAll(pack + L"pack.json", bytes);
    DeleteFileW((here() + L"pack.json.next").c_str());
    return ok ? 1 : 0;
}
// A key of Settings.ini, the way an INI-minded mod writes one.
__declspec(dllexport) int SetSetting(const wchar_t* section, const wchar_t* key, const wchar_t* value) {
    return WritePrivateProfileStringW(section, key, value, (here() + L"FAPS\\Settings.ini").c_str()) ? 1 : 0;
}
// A pack of its own, added to F.A.P.S's library.
__declspec(dllexport) int WriteNewPack(const char* text) {
    CreateDirectoryW((here() + L"FAPS\\Packs\\Added").c_str(), nullptr);
    return writeAll(here() + L"FAPS\\Packs\\Added\\pack.json", text) ? 1 : 0;
}
// The way that mod was seen to work: the SDK asked for at once; a moment later, on a thread of its own, packs 0 to
// count/2 - 1 rewritten through the SDK, the rest written by it with C++ streams, and a setting changed through the SDK.
std::thread worker;
__declspec(dllexport) void StartLikeIv(const FakeSdk* sdk, int count) {
    sdk->getApi(2);
    const FakeSdk calls = *sdk;
    worker = std::thread([calls, count] {
        Sleep(300);
        for (int i = 0; i < count / 2; ++i) calls.setPackJson(i);
        for (int i = count / 2; i < count; ++i) {
            const std::wstring file = here() + L"FAPS\\Packs\\IV " + std::to_wstring(i) + L"\\pack.json";
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << calls.textFor(i);
        }
        calls.setSetting("FadeWhilePlaying", 0.);
    });
}
__declspec(dllexport) void WaitLikeIv() {
    if (worker.joinable()) worker.join();
}
// A file of F.A.P.S's that isn't a pack or its settings.
__declspec(dllexport) int WriteOther() { return writeAll(here() + L"FAPS\\Packs\\New pack\\motions\\added.txt", "not a motion") ? 1 : 0; }
// F.A.P.S's own code patched to jump here, and F.A.P.S's hook on Target taken over.
__declspec(dllexport) void PatchCode(void* at) { jumpAt(at, reinterpret_cast<const void*>(&Detour)); }
__declspec(dllexport) void TakeOver() { jumpAt(reinterpret_cast<void*>(&Target), reinterpret_cast<const void*>(&Detour)); }
// The SDK asked for, twice.
__declspec(dllexport) void UseSdk(const void* (*getApi)(std::uint32_t)) {
    getApi(3);
    getApi(3);
}
// A game clip F.A.P.S refuses, asked for three times as a mod retrying would, then another.
// (What each call gave is added up and returned, so no call is made as a jump that would leave this module's name out.)
__declspec(dllexport) int RetryClip(int (*addGameClip)(const char*)) {
    int added = 0;
    for (int i = 0; i < 3; ++i) added += addGameClip("character/motion/1_pc/1_phm/01_npc/walk.paa");
    added += addGameClip("character/motion/1_pc/1_phm/01_npc/run.paa");
    return added + 1;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = instance;
        rewriteAtLoad();
    }
    return TRUE;
}
