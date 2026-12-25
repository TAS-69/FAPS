// The first-person viewer's own head (game/actions.h, viewerHead): while the view is a character's, their headgear is
// hidden - and, asked, their head, hair and face - and everything is put back when the view leaves them, changes to
// another, or simply stops being asked for; nobody else's parts are ever touched; a part a scene's own actions or the
// Outfit panel hold as well goes back to them as they want it; and each part hidden stands in the put-back journal
// meanwhile, so a game that crashes has it back at its next start. Against a pretend game whose wardrobe keeps one hold
// a part, as the real one does.
// viewer_tests.exe - beside which the journal is kept (FAPS\Put back.txt), as beside the game's exe.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/wardrobe.h"
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>

namespace {
using faps::wardrobe::Group;
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

// The pretend game: who wears what, shown or not; and the holds its wardrobe keeps, one a part, each remembering what
// the part was before it was first held.
struct Worn {
    bool visible;
    Group group;
};
std::map<std::uintptr_t, std::map<std::string, Worn>> worn;
struct Held {
    bool was, wanted;
};
std::map<std::pair<std::uintptr_t, std::string>, Held> holds;
std::set<std::uintptr_t> gone;  // characters no longer in the world
bool shows(std::uintptr_t actor, const char* part) { return worn[actor].at(part).visible; }
bool held(std::uintptr_t actor, const char* part) { return holds.count({actor, part}) != 0; }

void dress() {
    worn.clear();
    holds.clear();
    gone.clear();
    worn[1] = {{"Helm", {true, Group::outfit}},     {"Hood", {true, Group::outfit}},        {"Glasses", {true, Group::outfit}},
               {"StrawHat", {true, Group::other}},  {"Headwear_Circlet", {true, Group::other}}, {"Mask", {false, Group::outfit}},
               {"Cloak", {true, Group::outfit}},    {"Upperbody", {true, Group::outfit}},   {"Hatchet", {true, Group::other}},
               {"Sword", {true, Group::gear}},      {"HelmSplitter", {true, Group::gear}},  {"Underwear", {true, Group::underwear}},
               {"Head", {true, Group::body}},       {"Hair_01", {true, Group::body}},       {"Eyelash", {true, Group::body}},
               {"Body", {true, Group::body}}};
    worn[2] = {{"Helm", {true, Group::outfit}}, {"Hood", {true, Group::outfit}}, {"Head", {true, Group::body}}, {"Hair_01", {true, Group::body}}};
}

// The clock the viewer's wish lapses by, and a frame of the game's thread: the director asks again (when it has the
// view), then F.A.P.S's every-frame tick.
unsigned long long now = 100000;
unsigned long long clockNow() { return now; }
struct Asked {
    std::uintptr_t actor = 0;
    bool headgear = false, head = false, asking = false;
} asked;
void frames(int count) {
    for (int i = 0; i < count; ++i) {
        now += 16;
        if (asked.asking) faps::actions::viewerHead(asked.actor, asked.headgear, asked.head);
        faps::actions::tick();
    }
}
void view(std::uintptr_t actor, bool headgear, bool head) {
    asked = {actor, headgear, head, true};
    frames(40);  // the parts are looked through twice a second
}

// What the journal has on disk this moment: the lines a crash now would leave to be put back.
std::set<std::string> journal() {
    std::set<std::string> lines;
    std::ifstream in(faps::config::folder() / L"FAPS" / L"Put back.txt", std::ios::binary);
    std::string line;
    while (std::getline(in, line))
        if (!line.empty() && line[0] != '#') lines.insert(line);
    return lines;
}
}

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
bool actorAlive(std::uintptr_t actor) { return worn.count(actor) && !gone.count(actor); }
std::uint32_t characterKey(std::uintptr_t actor) { return static_cast<std::uint32_t>(actor) * 100; }
std::uintptr_t actorWithKey(std::uint32_t key) { return key / 100; }
bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    if (!worn.count(actor) || !worn[actor].count(part)) return false;
    if (was) *was = worn[actor][part].visible;
    worn[actor][part].visible = visible;
    return true;
}
std::string partTrouble(std::uintptr_t, const std::string&, bool) { return {}; }
const Addresses* addresses() { return nullptr; }
unsigned long long lastCharacterDrawn() { return GetTickCount64(); }
unsigned long long lastPlayerDrawn() { return GetTickCount64(); }
namespace director {
bool cut(const std::string&, float) { return false; }
void release(float) {}
}
namespace wardrobe {
std::vector<Part> parts(std::uintptr_t actor) {
    std::vector<Part> all;
    if (!worn.count(actor)) return all;
    for (const auto& [name, how] : worn[actor]) {
        Part part;
        part.name = name;
        part.visible = how.visible;
        part.group = how.group;
        all.push_back(part);
    }
    return all;
}
bool hold(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    bool before = false;
    if (!showPart(actor, part, visible, &before)) return false;
    auto [it, fresh] = holds.try_emplace({actor, part});
    if (fresh) it->second.was = before;
    it->second.wanted = visible;
    if (was) *was = it->second.was;
    return true;
}
void release(std::uintptr_t actor, const std::string& part) {
    const auto found = holds.find({actor, part});
    if (found == holds.end()) return;
    const bool was = found->second.was;
    holds.erase(found);
    if (actorAlive(actor)) showPart(actor, part, was, nullptr);
}
bool show(std::uintptr_t actor, const std::string& part, bool* was) {
    holds.erase({actor, part});
    return showPart(actor, part, true, was);
}
void givesBack(std::uintptr_t, const std::string&, bool) {}
bool goesBackTo(std::uintptr_t actor, const std::string& part, bool& visible) {
    const auto found = holds.find({actor, part});
    if (found == holds.end()) return false;
    visible = found->second.was;
    return true;
}
void tick() {
    for (const auto& [where, how] : holds)
        if (actorAlive(where.first)) worn[where.first][where.second].visible = how.wanted;
}
}
}

int wmain() {
    using namespace faps;
    DeleteFileW((config::folder() / L"FAPS" / L"Put back.txt").c_str());
    actions::setViewerClockForTests(&clockNow);

    std::puts("Which parts are headgear, and which the head");
    {
        bool all = true, none = true;
        for (const auto* name : {"Helm", "IronHelmet", "Mask", "FaceMask", "Hood", "Glasses", "Hat", "StrawHat", "straw_hat", "HAT_01", "Headwear_Circlet",
                                 "Headgear", "Headband"})
            all = all && actions::isHeadgear(name);
        for (const auto* name : {"Cloak", "Upperbody", "Lowerbody", "Hatchet", "Chatelaine", "What", "Hair", "Sword", "Head", "Underwear", "Necklace", ""})
            none = none && !actions::isHeadgear(name);
        check(all, "a helm, a mask, a hood, glasses, a hat and headwear are headgear, however the name is written");
        check(none, "a cloak, a hatchet, hair and the head itself are not");
        all = none = true;
        for (const auto* name : {"Head", "Hair_01", "Face", "Eye_L", "Eyelash", "Brow", "Lash", "Beard", "Tooth", "Teeth", "Tongue", "Mouth"})
            all = all && actions::isHeadPart(name);
        for (const auto* name : {"Body", "Nude", "Skin", "Headwear_Circlet", "Helm", "Hand", "Upperbody"}) none = none && !actions::isHeadPart(name);
        check(all && none, "the head, hair, face, eyes, brows, lashes, beard, teeth, tongue and mouth are the head; the body and headwear are not");
    }

    std::puts("The viewer's headgear, while the view is theirs");
    dress();
    check(journal().empty(), "(nothing in the journal to begin with)");
    view(1, true, false);
    check(!shows(1, "Helm") && !shows(1, "Hood") && !shows(1, "Glasses") && !shows(1, "StrawHat") && !shows(1, "Headwear_Circlet"), "their helm, hood, glasses, hat and headwear are hidden");
    check(shows(1, "Cloak") && shows(1, "Upperbody") && shows(1, "Hatchet") && shows(1, "Sword") && shows(1, "HelmSplitter") && shows(1, "Underwear"),
          "the rest of what they wear and carry is left alone - a weapon with a helm in its name too");
    check(shows(1, "Head") && shows(1, "Hair_01") && shows(1, "Eyelash") && shows(1, "Body"), "and so is their head, hair and body");
    check(!shows(1, "Mask") && !held(1, "Mask"), "a mask the game keeps hidden anyway is not taken hold of");
    check(shows(2, "Helm") && shows(2, "Hood") && holds.size() == 5, "nobody else's parts are touched");
    check(journal() == std::set<std::string>{"part\t100\tHelm\t1", "part\t100\tHood\t1", "part\t100\tGlasses\t1", "part\t100\tStrawHat\t1",
                                             "part\t100\tHeadwear_Circlet\t1"},
          "each hidden part is in the put-back journal as showing before, for a game that crashes now");
    worn[1]["Helm"].visible = true;  // the game puts the helm back on by itself
    frames(2);
    check(!shows(1, "Helm"), "a helm the game shows again by itself is hidden again");
    frames(300);
    check(!shows(1, "Helm") && !shows(1, "Hood") && holds.size() == 5, "asked for every frame, they stay hidden for as long as the view lasts");

    std::puts("Put back when the view leaves");
    view(0, false, false);
    check(shows(1, "Helm") && shows(1, "Hood") && shows(1, "Glasses") && shows(1, "StrawHat") && shows(1, "Headwear_Circlet"), "everything hidden shows again");
    check(!shows(1, "Mask"), "what was hidden before stays hidden");
    check(holds.empty() && journal().empty(), "nothing is held and the journal is empty");

    std::puts("Put back by itself when nobody asks any more");
    view(1, true, false);
    check(!shows(1, "Helm"), "(hidden again)");
    asked.asking = false;  // the view just stops: a scene over with every window closed, a world closing
    frames(100);           // 1.6 s
    check(!shows(1, "Helm"), "for a moment it stays as it is");
    frames(40);            // past two seconds
    check(shows(1, "Helm") && shows(1, "Hood") && holds.empty() && journal().empty(), "two seconds on, everything is back and nothing is kept");

    std::puts("The head too, as a trial");
    view(1, true, true);
    check(!shows(1, "Helm") && !shows(1, "Head") && !shows(1, "Hair_01") && !shows(1, "Eyelash"), "with it, their head, hair and lashes are hidden beside the headgear");
    check(shows(1, "Body") && shows(1, "Cloak") && shows(2, "Head") && shows(2, "Hair_01"), "their body is not, nor anybody else's head");
    view(1, true, false);
    check(!shows(1, "Helm") && shows(1, "Head") && shows(1, "Hair_01") && shows(1, "Eyelash"), "switched off again, the head is back and the headgear still hidden");
    view(1, false, true);
    check(shows(1, "Helm") && !shows(1, "Head"), "the head alone, the headgear left on");
    view(1, false, false);
    check(shows(1, "Helm") && shows(1, "Head") && holds.empty() && journal().empty(), "neither asked for: nothing hidden, nothing kept");

    std::puts("Another role's eyes");
    view(1, true, false);
    view(2, true, false);
    check(shows(1, "Helm") && shows(1, "Hood") && !shows(2, "Helm") && !shows(2, "Hood"), "the first viewer has theirs back, and the new viewer's is hidden");
    check(journal() == std::set<std::string>{"part\t200\tHelm\t1", "part\t200\tHood\t1"}, "and the journal holds the new viewer's alone");
    gone.insert(2);  // the viewer leaves the world mid-view
    view(0, false, false);
    check(holds.empty() && journal().empty(), "a viewer who has left the world is let go of without harm");
    gone.clear();
    worn[2]["Helm"].visible = worn[2]["Hood"].visible = true;

    std::puts("With a scene's own outfit actions");
    dress();
    view(1, true, false);
    actions::run("outfit.hide", 1, "1", "", true);  // the scene undresses them while the view is theirs
    check(!shows(1, "Helm") && !shows(1, "Cloak") && !shows(1, "Upperbody"), "the scene hides the outfit: the cloak goes, the helm stays hidden");
    view(0, false, false);
    check(!shows(1, "Helm") && !shows(1, "Hood") && !shows(1, "Cloak"), "the view leaves: what the scene hides stays hidden");
    check(shows(1, "StrawHat") && shows(1, "Headwear_Circlet"), "and what only the view hid is back");
    actions::undoAll();
    check(shows(1, "Helm") && shows(1, "Hood") && shows(1, "Cloak") && shows(1, "Upperbody") && holds.empty() && journal().empty(),
          "the scene ends: everything is back as it was before either");

    dress();
    actions::run("outfit.hide", 1, "1", "", true);  // the scene undresses them first
    view(1, true, false);
    check(!shows(1, "Helm") && !shows(1, "StrawHat"), "(the scene's hidden outfit, then the view)");
    actions::run("outfit.hide", 1, "0", "", true);  // and dresses them again mid-view
    frames(40);
    check(shows(1, "Cloak") && shows(1, "Upperbody") && !shows(1, "Helm") && !shows(1, "Hood"), "dressed again by the scene mid-view: the cloak shows, the helm stays out of the picture");
    view(0, false, false);
    check(shows(1, "Helm") && shows(1, "Hood") && shows(1, "Cloak"), "the view leaves: the helm shows, as the scene has it now");
    actions::undoAll();
    check(shows(1, "Helm") && shows(1, "Cloak") && holds.empty() && journal().empty(), "and the scene ending leaves everything as it was");

    dress();
    view(1, true, false);
    actions::run("outfit.hide", 1, "1", "", true);
    actions::run("outfit.hide", 1, "0", "", true);  // undressed and dressed again by the scene, all under the view
    check(shows(1, "Cloak") && !shows(1, "Helm") && !shows(1, "Hood"), "a helm the view hid first stays hidden the moment the scene dresses them again");
    actions::undoAll();  // and the scene ends while the view is still theirs
    check(shows(1, "Cloak") && !shows(1, "Helm") && !shows(1, "Hood"), "the scene ending under the view leaves the view's parts hidden");
    frames(40);
    check(!shows(1, "Helm") && journal().count("part\t100\tHelm\t1") == 1, "and they stay hidden, and in the journal, for as long as the view lasts");
    view(0, false, false);
    check(shows(1, "Helm") && shows(1, "Hood") && holds.empty() && journal().empty(), "the view leaves after the scene: everything is back");

    dress();
    view(1, true, false);
    actions::undoAll();  // a scene ends that never touched their outfit
    frames(2);
    check(!shows(1, "Helm"), "a scene ending under the view takes nothing of the view's back");
    actions::runNow("part.hide", 1, "Helm", "");  // the Outfit panel hides the helm for good
    view(0, false, false);
    check(!shows(1, "Helm") && shows(1, "Hood"), "a helm the Outfit panel hid meanwhile stays hidden when the view leaves");
    actions::runNow("part.show", 1, "Helm", "");
    check(shows(1, "Helm") && holds.empty(), "and shows again when the panel shows it");

    std::puts("A scene that goes round");
    dress();
    const auto lineCount = [] {
        std::ifstream in(config::folder() / L"FAPS" / L"Put back.txt", std::ios::binary);
        int lines = 0;
        for (std::string line; std::getline(in, line);) lines += !line.empty() && line[0] != '#';
        return lines;
    };
    int once = 0;
    bool steady = true, hiddenThroughout = true;
    std::filesystem::file_time_type written{};
    for (int round = 0; round < 6; ++round) {
        actions::run("outfit.hide", 1, "1", "", true);
        actions::run("part.hide", 1, "Sword", "", true);
        actions::run("part.hide", 1, "Mask", "", true);  // not showing to begin with
        hiddenThroughout = hiddenThroughout && !shows(1, "Cloak") && !shows(1, "Sword") && !shows(1, "Mask");
        const auto at = std::filesystem::last_write_time(config::folder() / L"FAPS" / L"Put back.txt");
        if (!round) {
            once = lineCount();
            written = at;
        } else {
            steady = steady && lineCount() == once && at == written;
        }
        Sleep(20);
        frames(3);
    }
    check(once == 6 && hiddenThroughout, "a round of a scene hides the outfit, the sword and a mask, each that showed with its line in the journal");
    check(steady, "round after round the journal keeps those lines and is not even written again");
    // The Outfit panel shows the sword mid-scene, which the scene's next round hides again.
    actions::runNow("part.show", 1, "Sword", "");
    check(shows(1, "Sword"), "(the panel shows the sword)");
    actions::run("part.hide", 1, "Sword", "", true);
    check(!shows(1, "Sword") && lineCount() == once, "hidden again by the next round, still with one line");
    // And the mask, which the player wants to see now.
    actions::runNow("part.show", 1, "Mask", "");
    actions::run("part.hide", 1, "Mask", "", true);
    check(lineCount() == once + 1 && journal().count("part\t100\tMask\t1") == 1 && journal().count("part\t100\tMask\t0") == 0,
          "a part shown in the panel mid-scene is put back as it was shown, in the journal too");
    actions::undoAll();
    check(shows(1, "Cloak") && shows(1, "Helm") && shows(1, "Sword") && shows(1, "Mask") && holds.empty() && journal().empty() && !actions::anythingToUndo(),
          "the scene ends: everything is back and nothing is kept");
    actions::run("part.hide", 1, "Cloak", "", true);
    check(journal() == std::set<std::string>{"part\t100\tCloak\t1"}, "the next scene's changes are kept afresh");
    actions::undoAll();
    check(shows(1, "Cloak") && holds.empty() && journal().empty(), "and put back");

    std::puts("After a crash");
    dress();
    view(1, true, false);
    const auto left = journal();
    check(left.count("part\t100\tHelm\t1") == 1, "(the journal holds the helm while it is hidden)");
    // What the next start does with such a line (journal::tick, once the world is up), on a game that came back with
    // the helm as the crashed session left it.
    worn[1]["Helm"].visible = false;
    holds.clear();
    check(actions::putBack({"part", "100", "Helm", "1"}) && shows(1, "Helm"), "the line a crash leaves puts the helm back on");
    asked.asking = false;
    frames(200);

    std::printf(failures ? "%d viewer checks failed\n" : "Viewer checks passed\n", failures);
    return failures ? 1 : 0;
}
