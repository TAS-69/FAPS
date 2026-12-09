#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Other mods touching F.A.P.S, told in FAPS.log and in Settings > Advanced, so a player's log shows at a glance who
// changed what: a pack or Settings.ini rewritten by someone else (with what changed, field by field, and who wrote it
// when that was another mod in the game), F.A.P.S's own code patched, one of its hooks taken over after it, and mods
// using its SDK. For support: release builds keep all of it.
namespace faps::outsiders {

// In DllMain, before any mod loaded after F.A.P.S runs: keeps F.A.P.S's code as loaded, and has each module that loads
// from then on looked at as it loads, so a mod writing F.A.P.S's files from its very start can still be named.
void early(void* self);

// At start, with the game's bin64 folder: keeps F.A.P.S's code as loaded, compares the library with what the last
// session left, and starts watching. [Settings] WatchOtherMods=0 leaves other mods' file calls and the folder alone.
void start(const std::filesystem::path& bin);

// F.A.P.S itself read or wrote one of its files (core/pack.h's observer), or wrote Settings.ini.
void sawFile(const std::filesystem::path& file, bool wrote);
void settingsWritten();

// Another module asked for the SDK: once per module.
void sdkCaller(const void* returnAddress, std::uint32_t version);

// An SDK call another module made that F.A.P.S refused, with why: told in FAPS.log once for each module, call, subject
// and reason ("[sdk] HoldHands.asi's add_game_clip(character/...) was refused: ..."), so a mod retrying shows once.
void sdkRefused(const void* returnAddress, const char* what, const std::string& subject, const std::string& reason);

// An SDK call another module made, for as long as it runs: what F.A.P.S saves meanwhile on this thread (a pack, its
// settings) is told as that module's doing, field by field, and F.A.P.S's record of the file takes it on only then.
class SdkCall {
public:
    SdkCall(const void* returnAddress, const char* what);
    ~SdkCall();
    SdkCall(const SdkCall&) = delete;
    SdkCall& operator=(const SdkCall&) = delete;
private:
    bool outer_ = false;
};

// One of F.A.P.S's hooks, just placed: told once if it later leads somewhere else (another mod hooked it after F.A.P.S).
// `detour` is F.A.P.S's function the call now leads to: another mod's hook on the same call may land on its first bytes
// instead, which is a hook chain, not a patch of F.A.P.S. Either may be null.
void watchHook(const char* name, const void* address, const void* detour = nullptr);

// Who has touched F.A.P.S this session, one line a module, for Settings > Advanced; and the same in FAPS.log.
std::vector<std::string> summary();
// `always`: told even when nothing changed since the last summary, so a log shows the watch is still running.
void logSummary(const char* when, bool always = false);

// Tests: look again now (modules, code, hooks, files), and the record's file.
void checkNowForTests();
std::filesystem::path stateFileForTests();

}
