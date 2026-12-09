// Other mods touching F.A.P.S (game/outsiders.h), as a player's FAPS.log would show it. The test stands in for F.A.P.S in
// the game: its folder for bin64, its own code for FAPS.asi's. PackPatcher.asi (tests/fake_packpatcher.cpp) stands in for
// a mod that rewrites packs as it loads, the case that had players chasing a looping bug F.A.P.S never made.
//   first            a session: the mod's writes named and told field by field, F.A.P.S's own writes left out, another
//                    program's write while running, F.A.P.S's code patched, a hook taken over, the SDK, the summary
//   outside-between  another program, between sessions (no F.A.P.S running)
//   second           the next session: what changed since the last one
//   nowatch          WatchOtherMods=0: the change is still told, without a name
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include "../core/pack.h"
#include "../game/config.h"
#include "../game/outsiders.h"
#include "fake_sdk.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

namespace fs = std::filesystem;
using namespace faps;

namespace {
std::mutex logLock;
std::vector<std::string> logLines;
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    char message[2048]{};
    va_list args;
    va_start(args, format);
    vsnprintf_s(message, sizeof message, _TRUNCATE, format, args);
    va_end(args);
    std::lock_guard held(logLock);
    logLines.push_back(message);
    std::printf("    log: %s\n", message);
}
}

namespace {
int failures = 0;
void expect(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what.c_str());
    if (!ok) ++failures;
}
int lines(std::initializer_list<const char*> parts) {
    std::lock_guard held(logLock);
    int n = 0;
    for (const auto& line : logLines) {
        bool all = true;
        for (const auto* part : parts) all = all && line.find(part) != std::string::npos;
        n += all;
    }
    return n;
}
int outsideLines() { return lines({"[outside]"}); }

fs::path bin() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return fs::path(path).parent_path();
}
fs::path packFolder() { return bin() / L"FAPS" / L"Packs" / L"New pack"; }
fs::path settings() { return bin() / L"FAPS" / L"Settings.ini"; }

// The pack as each step leaves it.
Pack variant(int step) {
    Pack p;
    p.id = "outsiders-test";
    p.name = "New pack";
    p.roles.resize(1);
    p.clips.resize(2);
    for (int i = 0; i < 2; ++i) {
        p.clips[i].motion = "dance.motion";
        p.clips[i].name = i ? "Second" : "First";
        p.clips[i].start = 10.f * static_cast<float>(i);
        p.clips[i].length = 10.f;
    }
    p.sounds.resize(1);
    p.sounds[0].file = "song.ogg";
    p.sounds[0].name = "Song";
    p.sounds[0].length = 20.f;
    if (step >= 1) {  // the mod, as it loads
        p.sounds[0].loop = true;
        p.clips[0].length = 120.f;
        p.clips[1].start = 120.f;
        p.ending = Pack::Ending::loop;
        p.repeat = true;
    }
    if (step >= 2) p.clips[0].blendIn = p.clips[0].blendOut = 1.f;  // the mod again, later
    if (step >= 3) p.clips[1].loop = true;                            // F.A.P.S's own save
    if (step >= 4) p.clips[1].speed = 2.f;                            // another program, while running
    if (step >= 5) {                                                  // another program, between sessions
        p.ending = Pack::Ending::stay;
        p.repeat = false;
    }
    return p;
}
void writeFile(const fs::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}
// What the stand-in mod puts over pack.json next.
void stageNext(int step) { writeFile(bin() / L"pack.json.next", packText(variant(step))); }

// The stand-in mod's exports.
struct Mod {
    HMODULE module = nullptr;
    int (*rewriteDirect)() = nullptr;
    int (*setSetting)(const wchar_t*, const wchar_t*, const wchar_t*) = nullptr;
    int (*writeOther)() = nullptr;
    void (*patchCode)(void*) = nullptr;
    void (*takeOver)() = nullptr;
    void (*useSdk)(const void* (*)(std::uint32_t)) = nullptr;
    int (*retryClip)(int (*)(const char*)) = nullptr;
    int (*writeNewPack)(const char*) = nullptr;
    void* target = nullptr;
    bool load() {
        module = LoadLibraryW((bin() / L"PackPatcher.asi").c_str());
        if (!module) return false;
        const auto get = [&](auto& fn, const char* name) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(module, name)); };
        get(rewriteDirect, "RewriteDirect");
        get(setSetting, "SetSetting");
        get(writeOther, "WriteOther");
        get(patchCode, "PatchCode");
        get(takeOver, "TakeOver");
        get(useSdk, "UseSdk");
        get(retryClip, "RetryClip");
        get(writeNewPack, "WriteNewPack");
        target = reinterpret_cast<void*>(GetProcAddress(module, "Target"));
        return rewriteDirect && setSetting && writeOther && patchCode && takeOver && useSdk && retryClip && writeNewPack && target;
    }
};

// The folder watch tells a change after a short settle; then everything is looked at again.
void settle() {
    Sleep(1200);
    outsiders::checkNowForTests();
}

// Stand-ins for F.A.P.S's SDK entry, a piece of its own code, and its detour.
__declspec(noinline) const void* getApi(std::uint32_t version) {
    outsiders::sdkCaller(_ReturnAddress(), version);
    return nullptr;
}
// As api.cpp's add_game_clip does with a clip the importer refuses.
__declspec(noinline) int addGameClip(const char* path) {
    outsiders::sdkRefused(_ReturnAddress(), "add_game_clip", path, "This game clip's format is not supported (flags 0x00).");
    return 0;
}
volatile int sink = 0;
__declspec(noinline) int victim(int a) {
    for (int i = 0; i < a; ++i) sink = sink * 31 + i;
    return sink;
}
__declspec(noinline) int ownDetour(int a, int b) { return a + b + sink; }
// Another detour of F.A.P.S's, one a mod's hook on the same call lands on (hooking libraries that follow a jump already
// at a call's start to the function it leads to).
__declspec(noinline) int chained(int a) {
    for (int i = 0; i < a; ++i) sink = sink * 17 + i * 3;
    return sink;
}
void jumpAt(void* at, const void* to) {
    DWORD old = 0;
    VirtualProtect(at, 14, PAGE_EXECUTE_READWRITE, &old);
    auto* bytes = static_cast<std::uint8_t*>(at);
    const std::uint8_t jump[]{0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(bytes, jump, sizeof jump);
    std::memcpy(bytes + 6, &to, 8);
    VirtualProtect(at, 14, old, &old);
}

void freshFolder() {
    std::error_code ignored;
    fs::remove_all(bin() / L"FAPS", ignored);
    fs::create_directories(packFolder() / L"motions", ignored);
    std::string error;
    savePack(packFolder(), variant(0), error);
    WritePrivateProfileStringW(L"Settings", L"Volume", L"80", settings().c_str());
}

void first() {
    std::puts("A session with a mod that rewrites packs");
    freshFolder();
    stageNext(1);
    outsiders::early(GetModuleHandleW(nullptr));
    outsiders::start(bin());
    expect(lines({"[outside] Watching for other mods touching F.A.P.S (0 files known from the last session, "}) == 1 &&
               lines({"wrote"}) == 0 && lines({"changed outside"}) == 0,
           "nothing is told at a first start, with nothing to compare with");
    outsiders::checkNowForTests();  // the library read for the record, which start leaves to the watch's own thread
    expect(lines({"files new to F.A.P.S's record were read for it"}) >= 1, "and the packs not seen before are read off the start");

    Mod mod;
    expect(mod.load(), "the stand-in mod loads");
    Pack now;
    std::string error;
    expect(loadPack(packFolder(), now, error) && now.ending == Pack::Ending::loop && now.sounds[0].loop,
           "it rewrote the pack as it loaded");
    settle();
    expect(lines({"PackPatcher.asi wrote Packs\\New pack\\pack.json at ", "1 sound's Loop turned on", "1 clip 10 s -> 120 s (First)",
                  "ending start -> loop"}) == 1,
           "the rewrite at its load is told once, naming the mod and what changed");

    // A library scan finds the next one before the folder watch does.
    stageNext(2);
    mod.rewriteDirect();
    loadPack(packFolder(), now, error);
    expect(lines({"PackPatcher.asi wrote Packs\\New pack\\pack.json at ", "1 clip's blend in/out 0.25/0.25 s -> 1/1 s"}) == 1,
           "a library scan tells a later rewrite, named");
    settle();
    expect(lines({"1 clip's blend in/out"}) == 1, "and the folder watch doesn't tell it again");

    mod.setSetting(L"Settings", L"Volume", L"35");
    settle();
    expect(lines({"PackPatcher.asi wrote Settings.ini at ", "Settings.Volume 80 -> 35"}) == 1, "a Settings.ini key it wrote is told");

    mod.writeOther();
    settle();
    expect(lines({"PackPatcher.asi wrote Packs\\New pack\\motions\\added.txt at "}) == 1, "another file of F.A.P.S's it wrote is told");

    mod.writeNewPack(packText(variant(0)).c_str());
    settle();
    expect(lines({"PackPatcher.asi wrote Packs\\Added\\pack.json at ", "it is new to F.A.P.S's record, so there is nothing earlier"}) == 1,
           "a pack it added is told, named");

    // F.A.P.S's own writes are its own.
    const int before = outsideLines();
    savePack(packFolder(), variant(3), error);
    config::write(L"Settings", L"Volume", L"50");
    settle();
    expect(outsideLines() == before, "F.A.P.S's own pack save and setting are not told");

    // Another program, while the game runs.
    wchar_t command[MAX_PATH + 32]{};
    std::swprintf(command, std::size(command), L"\"%s\" outside-running", (bin() / L"outsiders_tests.exe").c_str());
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    expect(CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != 0, "another program starts");
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    settle();
    expect(lines({"Packs\\New pack\\pack.json was changed outside F.A.P.S while the game ran, by another program or a mod it couldn't name",
                  "1 clip's speed changed"}) == 1,
           "another program's change while running is told without a name");

    // F.A.P.S's own code, patched.
    mod.patchCode(reinterpret_cast<void*>(&victim));
    settle();
    expect(lines({"F.A.P.S's own code at outsiders_tests.exe+0x", "was patched by PackPatcher.asi (it now jumps to PackPatcher.asi+0x"}) == 1,
           "F.A.P.S's code patched is told, with where it now jumps");
    settle();
    expect(lines({"F.A.P.S's own code at"}) == 1, "once");

    // One of F.A.P.S's hooks, taken over afterwards.
    jumpAt(mod.target, reinterpret_cast<const void*>(&ownDetour));
    outsiders::watchHook("the test call", mod.target, reinterpret_cast<const void*>(&ownDetour));
    settle();
    expect(lines({"hooked the test call"}) == 0, "a hook still leading to F.A.P.S is not told");
    mod.takeOver();
    settle();
    expect(lines({"PackPatcher.asi hooked the test call after F.A.P.S, so its hook runs in front of F.A.P.S's (PackPatcher.asi+0x",
                  "-> PackPatcher.asi+0x", "Both still run", "normal when two mods hook the same call"}) == 1,
           "the hook taken over is told as a hook chain, naming who hooked");

    // Another mod's hook on a call F.A.P.S hooked, landing on F.A.P.S's detour itself: a hook chain, not a patch.
    outsiders::watchHook("the test chain", nullptr, reinterpret_cast<const void*>(&chained));
    mod.patchCode(reinterpret_cast<void*>(&chained));
    settle();
    expect(lines({"PackPatcher.asi hooked the test chain after F.A.P.S, so its hook runs in front of F.A.P.S's (outsiders_tests.exe+0x",
                  "-> PackPatcher.asi+0x", "Both still run"}) == 1 &&
               lines({"F.A.P.S's own code at"}) == 1,
           "a hook landing on F.A.P.S's own detour is told as a hook chain, not as F.A.P.S's code patched");

    mod.useSdk(&getApi);
    expect(lines({"PackPatcher.asi uses the F.A.P.S SDK (version 3)"}) == 1, "the SDK used is told once per module");
    mod.retryClip(&addGameClip);
    expect(lines({"[sdk] PackPatcher.asi's add_game_clip(character/motion/1_pc/1_phm/01_npc/walk.paa) was refused: "
                  "This game clip's format is not supported (flags 0x00)."}) == 1,
           "a refused SDK call is told with the mod, the clip and why, once however often it's retried");
    expect(lines({"[sdk] PackPatcher.asi's add_game_clip(character/motion/1_pc/1_phm/01_npc/run.paa) was refused"}) == 1,
           "and another clip refused is told too");

    const auto summary = outsiders::summary();
    bool modLine = false, otherLine = false;
    for (const auto& line : summary) {
        std::printf("    summary: %s\n", line.c_str());
        modLine = modLine || (line.rfind("PackPatcher.asi: ", 0) == 0 && line.find("changed 4 of F.A.P.S's files") != std::string::npos &&
                              line.find("patched F.A.P.S's own code at 1 place") != std::string::npos &&
                              line.find("hooked the same calls as F.A.P.S (the test call, the test chain)") != std::string::npos &&
                              line.find("uses the SDK (version 3)") != std::string::npos);
        otherLine = otherLine || line == "another program: changed 1 of F.A.P.S's files (Packs\\New pack\\pack.json)";
    }
    expect(modLine && otherLine && summary.size() == 2, "the summary has one line for the mod, one for the other program");
    outsiders::logSummary("at the end of the test");
    expect(lines({"Other mods touching F.A.P.S, at the end of the test: PackPatcher.asi: "}) == 1, "and the log has it");
    expect(fs::exists(outsiders::stateFileForTests()), "the files as F.A.P.S last saw them are kept for the next session");
    // The watch's own thread checked F.A.P.S's code 5 s in, and said so once (the test has run longer than that).
    expect(lines({"F.A.P.S's own code (", "checked: what changed is told above"}) + lines({"F.A.P.S's own code (", "checked: nothing changed"}) == 1,
           "the watch's first look at F.A.P.S's code is told, so a log shows the watch ran");
}

void outside(int step, bool settingToo) {
    writeFile(packFolder() / L"pack.json", packText(variant(step)));
    if (settingToo) WritePrivateProfileStringW(L"Settings", L"Volume", L"60", settings().c_str());
}

void second() {
    std::puts("The next session");
    outsiders::early(GetModuleHandleW(nullptr));
    outsiders::start(bin());
    expect(lines({"Packs\\New pack\\pack.json was changed outside F.A.P.S since the last session: ", "ending loop -> stay"}) == 1,
           "a pack changed between sessions is told at start");
    expect(lines({"Settings.ini was changed outside F.A.P.S since the last session: ", "Settings.Volume 50 -> 60"}) == 1,
           "and Settings.ini");
    outsiders::logSummary("at start");
    expect(lines({"Other mods touching F.A.P.S, at start: another program: changed 2 of F.A.P.S's files"}) == 1, "the summary has them");
    outsiders::checkNowForTests();  // kept for the next session, as two seconds of play would
}

void nowatch() {
    std::puts("WatchOtherMods=0");
    WritePrivateProfileStringW(L"Settings", L"WatchOtherMods", L"0", settings().c_str());
    stageNext(1);
    outsiders::early(GetModuleHandleW(nullptr));
    outsiders::start(bin());
    expect(lines({"WatchOtherMods=0: other mods' file calls and F.A.P.S's folder are not watched"}) == 1, "the log says other mods aren't watched");
    Mod mod;
    expect(mod.load(), "the stand-in mod loads");
    Pack now;
    std::string error;
    loadPack(packFolder(), now, error);
    expect(lines({"Packs\\New pack\\pack.json was changed outside F.A.P.S while the game ran, by another program or a mod it couldn't name",
                  "ending stay -> loop"}) == 1,
           "its rewrite is still told at the next library scan, without the name");
    expect(lines({"PackPatcher.asi wrote"}) == 0, "and its file calls were left alone");
    mod.useSdk(&getApi);
    expect(lines({"PackPatcher.asi uses the F.A.P.S SDK (version 3)"}) == 1, "the SDK is still told");
}

// ---- A mod working as the one players met was seen to (tests/fake_packpatcher.cpp, StartLikeIv) ---------------------------

constexpr int ivPacks = 40;
fs::path ivFolder(int index) { return bin() / L"FAPS" / L"Packs" / (L"IV " + std::to_wstring(index)); }
// F.A.P.S's SDK calls as api.cpp has them: what they save is the calling module's doing.
__declspec(noinline) int sdkSetPackJson(int index) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "set_pack_json");
    std::string error;
    return savePack(ivFolder(index), variant(1), error) ? 1 : 0;
}
__declspec(noinline) const char* sdkTextFor(int) {
    static thread_local std::string text;
    text = packText(variant(1));
    return text.c_str();
}
__declspec(noinline) int sdkSetSetting(const char* key, double value) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "set_setting");
    const std::string k = key;
    config::save(L"Settings", std::wstring(k.begin(), k.end()).c_str(), static_cast<int>(value), 1);
    return 1;
}

void likeIv() {
    std::puts("A mod that asks for the SDK, then rewrites dozens of packs from its own thread");
    freshFolder();
    std::string error;
    for (int i = 0; i < ivPacks; ++i) {
        std::error_code ignored;
        fs::create_directories(ivFolder(i) / L"motions", ignored);
        savePack(ivFolder(i), variant(0), error);
    }
    outsiders::early(GetModuleHandleW(nullptr));
    outsiders::start(bin());
    outsiders::checkNowForTests();  // the record, read on the watch's own thread in the game
    HMODULE module = LoadLibraryW((bin() / L"PackPatcher.asi").c_str());
    const auto startLikeIv = reinterpret_cast<void (*)(const FakeSdk*, int)>(GetProcAddress(module, "StartLikeIv"));
    const auto waitLikeIv = reinterpret_cast<void (*)()>(GetProcAddress(module, "WaitLikeIv"));
    expect(startLikeIv && waitLikeIv, "the stand-in mod loads");
    if (!startLikeIv || !waitLikeIv) return;
    outsiders::checkNowForTests();  // the watch's look at mods every 2 s
    const FakeSdk sdk{&getApi, &sdkSetPackJson, &sdkTextFor, &sdkSetSetting};
    startLikeIv(&sdk, ivPacks);
    waitLikeIv();
    settle();
    Sleep(800);
    settle();
    expect(lines({"PackPatcher.asi uses the F.A.P.S SDK (version 2)"}) == 1, "it asked for the SDK");
    expect(lines({"PackPatcher.asi had F.A.P.S save Packs\\IV ", "through the SDK (set_pack_json)", "1 sound's Loop turned on",
                  "1 clip 10 s -> 120 s (First)", "ending start -> loop"}) == ivPacks / 2,
           "every pack it had F.A.P.S save through the SDK is told as its doing, with what changed");
    expect(lines({"PackPatcher.asi wrote Packs\\IV ", "1 sound's Loop turned on", "ending start -> loop"}) == ivPacks / 2,
           "every pack it wrote itself with C++ streams, from its own thread, is told, named");
    expect(lines({"PackPatcher.asi had F.A.P.S save Settings.ini through the SDK (set_setting)", "Settings.FadeWhilePlaying=0 added"}) == 1,
           "the setting it changed through the SDK is told");
    expect(lines({"couldn't name"}) == 0 && lines({"[outside] Packs\\IV "}) == 0, "and nothing of it is told without a name");
    // F.A.P.S's own save of one of those packs afterwards is its own. (Only lines about that pack are counted: the watch's
    // own heartbeat, five seconds in, can land in this window.)
    const int before = lines({"[outside]", "IV 0\\pack.json"});
    savePack(ivFolder(0), variant(3), error);
    settle();
    expect(lines({"[outside]", "IV 0\\pack.json"}) == before, "F.A.P.S's own save after it isn't told");
    const auto summary = outsiders::summary();
    for (const auto& line : summary) std::printf("    summary: %s\n", line.c_str());
    expect(summary.size() == 1 && summary[0].rfind("PackPatcher.asi: changed 41 of F.A.P.S's files", 0) == 0 &&
               summary[0].find("uses the SDK (version 2)") != std::string::npos,
           "the summary has it: 40 packs and Settings.ini, and the SDK");
}
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "first";
    if (mode == "outside-running") {
        outside(4, false);
        return 0;
    }
    if (mode == "outside-between") {
        outside(5, true);
        return 0;
    }
    if (mode == "first") first();
    else if (mode == "second") second();
    else if (mode == "nowatch") nowatch();
    else if (mode == "iv") likeIv();
    else {
        std::printf("unknown mode %s\n", mode.c_str());
        return 2;
    }
    std::printf("%s: %d failure(s)\n", mode.c_str(), failures);
    std::fflush(stdout);
    // Threads of the watch are still running: leave at once.
    TerminateProcess(GetCurrentProcess(), failures ? 1 : 0);
    return failures ? 1 : 0;
}
