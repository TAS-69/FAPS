// F.A.P.S's hand-offs to Hex Appeal, through its published APIs, with a stand-in Hex Appeal (fake_hexappeal.cpp, built
// as HexAppeal.asi beside this test): a scene hides a witch's outfit and underwear, changes her outfit and an option,
// and puts all four back when it ends; and a change a crashed session left in Put back.txt is put back once the world
// is up. Every call is checked as Hex Appeal receives it.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/journal.h"
#include "../game/wardrobe.h"
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

using TakeCalls = void (*)(char*, uint32_t);
using SetWitch = void (*)(int32_t, uint32_t, uint32_t, const char*, uint32_t);
TakeCalls takeCalls = nullptr;

// What Hex Appeal has been asked to change, waiting up to `seconds` for `lines` calls (its calls run on a thread of
// F.A.P.S's own, in order).
std::string calls(int lines, double seconds = 3.) {
    std::string all;
    const auto until = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.);
    for (;;) {
        char text[4096]{};
        takeCalls(text, sizeof text);
        all += text;
        int count = 0;
        for (const char c : all) count += c == '\n';
        if (count >= lines || GetTickCount64() > until) break;
        Sleep(20);
    }
    return all;
}
std::string journalText() {
    std::ifstream in(faps::config::folder() / L"FAPS" / L"Put back.txt", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
int journalLines(const std::string& text) {
    int count = 0;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) count += !line.empty() && line[0] != '#';
    return count;
}
}

// The game, as far as these actions ask it: the player is in the world and drawn.
namespace ml::Log {
void Write(const char*, const char* format, ...) {
    if (!std::getenv("FAPS_TEST_LOG")) return;
    va_list values;
    va_start(values, format);
    std::vprintf(format, values);
    va_end(values);
    std::printf("\n");
}
}
namespace faps {
std::uintptr_t playerActor() { return 1; }
bool actorAlive(std::uintptr_t actor) { return actor == 1; }
std::uint32_t characterKey(std::uintptr_t actor) { return actor == 1 ? 101 : 0; }
std::uintptr_t actorWithKey(std::uint32_t key) { return key == 101 ? 1 : 0; }
bool showPart(std::uintptr_t, const std::string&, bool, bool*) { return false; }
std::string partTrouble(std::uintptr_t, const std::string&, bool) { return {}; }
const Addresses* addresses() { return nullptr; }
unsigned long long lastCharacterDrawn() { return GetTickCount64(); }
unsigned long long lastPlayerDrawn() { return GetTickCount64(); }
namespace director {
bool cut(const std::string&, float) { return false; }
void release(float) {}
}
namespace wardrobe {
std::vector<Part> parts(std::uintptr_t) { return {}; }
bool hold(std::uintptr_t, const std::string&, bool, bool*) { return false; }
void release(std::uintptr_t, const std::string&) {}
bool goesBackTo(std::uintptr_t, const std::string&, bool&) { return false; }
void givesBack(std::uintptr_t, const std::string&, bool) {}
bool show(std::uintptr_t, const std::string&, bool*) { return false; }
void tick() {}
}
}

int wmain() {
    const auto folder = faps::config::folder();
    std::error_code ignored;
    std::filesystem::create_directories(folder / L"FAPS", ignored);
    // A crashed session left witch 2's outfit hidden, and wrote down that it was showing before.
    {
        std::ofstream out(folder / L"FAPS" / L"Put back.txt", std::ios::binary | std::ios::trunc);
        out << "# F.A.P.S\nhexhidden\toutfit\t2\t0\n";
    }
    const auto hex = LoadLibraryW((folder / L"HexAppeal.asi").c_str());
    check(hex != nullptr, "the stand-in Hex Appeal loads");
    if (!hex) return 1;
    takeCalls = reinterpret_cast<TakeCalls>(GetProcAddress(hex, "FakeHex_TakeCalls"));
    const auto set = reinterpret_cast<SetWitch>(GetProcAddress(hex, "FakeHex_Set"));
    set(2, 1, 0, "hexappeal/default", 0);

    // Put back once the world has been up a few seconds.
    std::string back;
    for (int i = 0; i < 160 && back.find("outfit hidden 2 0") == std::string::npos; ++i) {
        faps::journal::tick();
        back += calls(0, 0.);
        Sleep(100);
    }
    std::printf("after a crash: %s", back.empty() ? "(nothing)\n" : back.c_str());
    check(back == "outfit hidden 2 0\n", "a crashed session's hidden outfit is shown again through Hex Appeal");
    check(journalLines(journalText()) == 0, "and leaves Put back.txt");

    // A scene, on witch 0: hide her outfit and her underwear, put on another outfit and set an option.
    set(0, 0, 0, "author/dress", 3);
    faps::actions::run("hexappeal.hide_outfit", 1, "1", "0", true);
    faps::actions::run("hexappeal.hide_underwear", 1, "1", "0", true);
    faps::actions::run("hexappeal.outfit", 1, "other/gown", "0", true);
    faps::actions::run("hexappeal.option", 1, "length=2", "0", true);
    const auto done = calls(4);
    std::printf("during the scene:\n%s", done.c_str());
    check(done == "outfit hidden 0 1\nunderwear hidden 0 1\nwear 0 other/gown\noption 0 other/gown length 2\n",
          "a scene's outfit, underwear, outfit change and option reach Hex Appeal in order");
    const auto kept = journalText();
    check(journalLines(kept) == 4 && kept.find("hexhidden\toutfit\t0\t0") != std::string::npos &&
              kept.find("hexhidden\tunderwear\t0\t0") != std::string::npos && kept.find("hexoutfit\t0\tauthor/dress") != std::string::npos &&
              kept.find("hexcontrol\t0\tother/gown\tlength\t3") != std::string::npos,
          "each is written to Put back.txt with what it was before");

    // The scene ends: everything goes back, the last change first.
    faps::actions::undoAll();
    const auto undone = calls(4);
    std::printf("after the scene:\n%s", undone.c_str());
    check(undone == "option 0 other/gown length 3\nwear 0 author/dress\nunderwear hidden 0 0\noutfit hidden 0 0\n",
          "the end of the scene puts all four back through Hex Appeal, last first");
    check(journalLines(journalText()) == 0, "and Put back.txt is empty again");

    // The same scene going round three times: every round's changes reach Hex Appeal, and what is kept to put back is what
    // there was before the first of them - never the scene's own change from the round before.
    set(0, 0, 0, "author/dress", 3);
    std::string rounds;
    for (int round = 0; round < 3; ++round) {
        faps::actions::run("hexappeal.hide_outfit", 1, "1", "0", true);
        faps::actions::run("hexappeal.hide_underwear", 1, "1", "0", true);
        faps::actions::run("hexappeal.outfit", 1, "other/gown", "0", true);
        faps::actions::run("hexappeal.option", 1, "length=2", "0", true);
        rounds += calls(4);
        const auto now = journalText();
        check(journalLines(now) == 4 && now.find("hexhidden\toutfit\t0\t0") != std::string::npos && now.find("hexhidden\tunderwear\t0\t0") != std::string::npos &&
                  now.find("hexoutfit\t0\tauthor/dress") != std::string::npos && now.find("hexcontrol\t0\tother/gown\tlength\t3") != std::string::npos,
              "round after round Put back.txt holds the four lines of the first");
    }
    check(rounds == done + done + done, "each round's changes reach Hex Appeal");
    faps::actions::undoAll();
    check(calls(4) == undone && calls(1, .3).empty() && journalLines(journalText()) == 0, "the end of the scene puts each back once, as after one round");

    // Show outfit (0) on a witch whose outfit is hidden by the player: shown, and hidden again at the end.
    set(1, 1, 0, "author/dress", 0);
    faps::actions::run("hexappeal.hide_outfit", 1, "0", "1", true);
    const auto shown = calls(1);
    faps::actions::undoAll();
    const auto hiddenAgain = calls(1);
    check(shown == "outfit hidden 1 0\n" && hiddenAgain == "outfit hidden 1 1\n", "Show outfit shows a hidden outfit, and the end of the scene hides it again");

    // An option that is the same for all of them, set for all of them: one thing, put back once to what it was.
    faps::actions::run("hexappeal.option", 1, "author/dress|shared=1", "0", false);
    calls(1);
    faps::actions::run("hexappeal.option", 1, "author/dress|shared=2", "6", true);
    calls(6);
    const auto one = journalText();
    faps::actions::undoAll();
    check(journalLines(one) == 1 && one.find("hexcontrol\t0\tauthor/dress\tshared\t1") != std::string::npos && calls(1) == "option 0 author/dress shared 1\n",
          "an option all witches share is noted once, as it was before the first of them");

    std::filesystem::remove(folder / L"FAPS" / L"Put back.txt", ignored);
    std::printf(failures ? "%d checks failed\n" : "Hex Appeal checks passed\n", failures);
    return failures ? 1 : 0;
}
