// The full-gear toggle (game/actions.h, hideGear) on F.A.P.S's own wardrobe and journal, against a pretend game with
// characters' parts in memory as the game keeps them and one switch that shows and hides them: everything worn and
// carried goes, the body never; each part goes back to what the game last asked for it, whichever way the toggle goes
// off - so what was hidden before stays hidden, and a weapon sheathed meanwhile is not drawn again; a pack's own outfit
// actions, the Outfit panel and the first-person view go on beside it; other mods and a stand-in Hex Appeal
// (fake_hexappeal.cpp) hear the three actions they always have; and all of it stands in the put-back journal meanwhile.
// gear_tests.exe - beside which the journal is kept (FAPS\Put back.txt), as beside the game's exe.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../game/actions.h"
#include "../game/addresses.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/routes.h"
#include "../game/wardrobe.h"
#include "../game/world.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

// The names the game keeps, by key.
constexpr std::uint32_t nameRoom = 0x2ffff;
std::vector<std::string> names{""};
std::vector<unsigned char> nameTable;  // the capacity, then sixteen bytes a name
std::uint32_t keyOf(const std::string& name) {
    for (std::uint32_t i = 1; i < names.size(); ++i)
        if (names[i] == name) return i;
    return 0;
}

// A character: actor+0x68 -> +0x40 -> +0x130 renderer -> [0] -> +8 -> +0xb0 the holder, whose rows (+0x58, +0x60 of
// them) are each a name's key and an entry with its layers (+0x70) and whether it is off (+0x92).
struct Row {
    std::uint32_t key, pad;
    unsigned char* entry;
};
struct Person {
    alignas(16) unsigned char actor[0x100]{}, components[0x100]{}, control[0x200]{}, renderer[0x40]{}, first[0x40]{}, inner[0x100]{}, holder[0x100]{};
    std::vector<Row> rows;
    std::vector<std::unique_ptr<unsigned char[]>> entries;
    std::uint32_t key = 0;
    bool alive = true;
    std::uintptr_t id() const { return reinterpret_cast<std::uintptr_t>(actor); }
    static void put(unsigned char* at, std::size_t offset, const void* value) {
        const auto v = reinterpret_cast<std::uintptr_t>(value);
        std::memcpy(at + offset, &v, 8);
    }
    Person() {
        put(actor, 0x68, components);
        put(components, 0x40, control);
        put(control, 0x130, renderer);
        put(renderer, 0, first);
        put(first, 8, inner);
        put(inner, 0xb0, holder);
    }
    void wear(const std::string& name, bool visible) {
        if (!keyOf(name)) names.push_back(name);
        entries.push_back(std::make_unique<unsigned char[]>(0x100));
        rows.push_back({keyOf(name), 0, entries.back().get()});
        put(holder, 0x58, rows.data());
        const auto count = static_cast<std::uint32_t>(rows.size());
        std::memcpy(holder + 0x60, &count, 4);
        set(keyOf(name), visible);
    }
    unsigned char* entry(std::uint32_t part) {
        for (auto& row : rows)
            if (row.key == part) return row.entry;
        return nullptr;
    }
    void set(std::uint32_t part, bool visible) {
        const std::uint32_t layers = 1u << 18 | (visible ? 1u << 2 : 0u);
        if (auto* at = entry(part)) std::memcpy(at + 0x70, &layers, 4);
    }
    bool shows(const char* name) {
        std::uint32_t layers = 0;
        if (const auto* at = entry(keyOf(name))) std::memcpy(&layers, at + 0x70, 4);
        return (layers & (1u << 2)) != 0;
    }
    // Everything that shows, in a line.
    std::string look() {
        std::string all;
        for (const auto& row : rows)
            if (shows(names[row.key].c_str())) all += (all.empty() ? "" : " ") + names[row.key];
        return all;
    }
};
std::vector<std::unique_ptr<Person>> people;
Person* personOf(std::uintptr_t actor) {
    for (auto& p : people)
        if (p->id() == actor) return p.get();
    return nullptr;
}
Person* holderOwner(void* holder) {
    for (auto& p : people)
        if (p->holder == holder) return p.get();
    return nullptr;
}

// The game's part switch, and its calls, routed as F.A.P.S has them.
struct KeyList {
    const std::uint32_t* keys;
    std::uint32_t count, rest;
};
using Switch = void (*)(void*, const KeyList*, std::uint8_t, std::uint8_t, std::uint64_t, std::uint64_t, std::uint8_t);
std::vector<void*> detours;
int switches = 0;
// The parts the game switches along with another, in the same call: a coat's sleeves and skirt (Damiane's, dev 0.6.106).
const std::map<std::string, std::vector<const char*>> along{{"Upperbody", {"Upperbody_Acc", "Lowerbody"}}};
void partSwitch(void* holder, const KeyList* list, std::uint8_t visible, std::uint8_t, std::uint64_t, std::uint64_t, std::uint8_t) {
    ++switches;
    if (auto* p = holderOwner(holder))
        for (std::uint32_t i = 0; i < list->count; ++i) {
            p->set(list->keys[i], visible != 0);
            if (list->keys[i] >= names.size()) continue;
            if (const auto with = along.find(names[list->keys[i]]); with != along.end())
                for (const auto* part : with->second) p->set(keyOf(part), visible != 0);
        }
}
thread_local bool own = false;
void throughSwitch(Person& p, const std::vector<std::uint32_t>& keys, bool visible) {
    const KeyList list{keys.data(), static_cast<std::uint32_t>(keys.size()), 0};
    if (detours.empty()) partSwitch(p.holder, &list, visible, 0, 0, 0, 0);
    else reinterpret_cast<Switch>(detours[0])(p.holder, &list, visible, 0, 0, 0, 0);
}
// The game's own change: a weapon drawn or sheathed, a lantern put away.
void game(Person& p, const char* part, bool visible) { throughSwitch(p, {keyOf(part)}, visible); }

unsigned long long now = 100000;
unsigned long long clockNow() { return now; }
std::vector<std::uintptr_t> bare;  // whose gear the scene has hidden, as stage.cpp tells it every frame
void frames(int count) {
    for (int i = 0; i < count; ++i) {
        now += 16;
        faps::actions::hideGear(bare);
        faps::actions::tick();
    }
}
constexpr int moment = 40;  // frames: past the twice-a-second looks

std::string journalText() {
    std::ifstream in(faps::config::folder() / L"FAPS" / L"Put back.txt", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
int journalLines() {
    int count = 0;
    std::istringstream in(journalText());
    for (std::string line; std::getline(in, line);) count += !line.empty() && line[0] != '#';
    return count;
}

// The stand-in Hex Appeal's calls, waited for (they are made on a thread of F.A.P.S's own).
using TakeCalls = void (*)(char*, std::uint32_t);
using SetWitch = void (*)(std::int32_t, std::uint32_t, std::uint32_t, const char*, std::uint32_t);
TakeCalls takeCalls = nullptr;
SetWitch setWitch = nullptr;
std::string calls(int lines, double seconds = 3.) {
    std::string all;
    const auto until = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.);
    for (;;) {
        char text[4096]{};
        takeCalls(text, sizeof text);
        all += text;
        int count = 0;
        for (const char c : all) count += c == '\n';
        if (count >= lines || GetTickCount64() > until) return all;
        Sleep(10);
    }
}

// Another mod's own way of doing an outfit action.
std::vector<std::string> modHeard;
int modTakes(void*, void*, const char* action, const char* value, const char*, int undo) {
    modHeard.push_back(std::string(action) + "=" + value + (undo ? " undone" : ""));
    return 1;
}
// One that says whether the character it is handed is still in the world.
int modLooks(void*, void* actor, const char* action, const char* value, const char*, int undo) {
    const auto* p = personOf(reinterpret_cast<std::uintptr_t>(actor));
    modHeard.push_back(std::string(action) + "=" + value + (undo ? " undone" : "") + (!actor ? ", nobody" : p && p->alive ? "" : ", gone"));
    return 1;
}
int modListens(void*, void*, const char* action, const char* value, const char*, int undo) {
    modHeard.push_back(std::string(action) + "=" + value + (undo ? " undone" : ""));
    return 0;
}

// Someone dressed as Kliff might be: a shield on the back, a bow Item Hider has hidden, an empty hood.
Person& someone(std::uint32_t key) {
    people.push_back(std::make_unique<Person>());
    auto& p = *people.back();
    p.key = key;
    p.wear("Head", true);
    p.wear("Hair_01", true);
    p.wear("Body", true);
    p.wear("Upperbody", true);
    p.wear("Helm", true);
    p.wear("Hood", false);
    p.wear("Necklace_01", true);
    p.wear("Underwear", true);
    p.wear("Shield", true);
    p.wear("Bow", false);
    p.wear("Lantern", true);
    p.wear("Scarf", true);
    p.wear("Bracelet", false);
    return p;
}
// Someone in a coat with sleeves and a skirt of its own, as Damiane is; `order`: which the game has first.
const std::string coat = "Body Cloak Upperbody Upperbody_Acc Lowerbody Foot", bareCoat = "Body";
Person& inCoat(std::uint32_t key, bool sleevesFirst = false, bool sleeves = true) {
    people.push_back(std::make_unique<Person>());
    auto& p = *people.back();
    p.key = key;
    p.wear("Body", true);
    p.wear("Cloak", true);
    if (sleevesFirst) p.wear("Upperbody_Acc", sleeves), p.wear("Lowerbody", true);
    p.wear("Upperbody", true);
    if (!sleevesFirst) p.wear("Upperbody_Acc", sleeves), p.wear("Lowerbody", true);
    p.wear("Foot", true);
    // (Worn, one part after the other: none takes another along.)
    return p;
}
const std::string dressed = "Head Hair_01 Body Upperbody Helm Necklace_01 Underwear Shield Lantern Scarf";
const std::string stripped = "Head Hair_01 Body";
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
Addresses fake;
const Addresses* addresses() { return &fake; }
bool installRoutes(Route* routes, std::size_t count, std::string&, bool&) {
    for (std::size_t i = 0; i < count; ++i) {
        detours.push_back(routes[i].detour);
        *routes[i].next = reinterpret_cast<void*>(&partSwitch);
    }
    return true;
}
std::uintptr_t playerActor() { return people.empty() ? 0 : people[0]->id(); }
bool actorAlive(std::uintptr_t actor) {
    const auto* p = personOf(actor);
    return p && p->alive;
}
std::uint32_t characterKey(std::uintptr_t actor) { return actorAlive(actor) ? personOf(actor)->key : 0; }
std::uintptr_t actorWithKey(std::uint32_t key) {
    for (auto& p : people)
        if (p->alive && p->key == key) return p->id();
    return 0;
}
std::uint32_t partKey(const std::string& part) { return keyOf(part); }
bool ownPartChange() { return own; }
bool showPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was) {
    auto* p = personOf(actor);
    if (!p || !p->alive || !p->entry(keyOf(part))) return false;
    const bool before = p->shows(part.c_str());
    if (was) *was = before;
    if (before == visible) return true;
    own = true;
    throughSwitch(*p, {keyOf(part)}, visible);
    own = false;
    return true;
}
std::string partTrouble(std::uintptr_t, const std::string&, bool) { return {}; }
unsigned long long lastCharacterDrawn() { return GetTickCount64(); }
unsigned long long lastPlayerDrawn() { return 0; }
namespace director {
bool cut(const std::string&, float) { return false; }
void release(float) {}
}
}

// A start after the game went down with a scene on: what it left is in the file before anything asks the journal.
int afterCrash() {
    using namespace faps;
    const auto folder = config::folder();
    const auto file = folder / L"FAPS" / L"Put back.txt";
    std::error_code ignored;
    std::filesystem::create_directories(file.parent_path(), ignored);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << "# F.A.P.S\nhexhidden\toutfit\t3\t0\nhexhidden\tunderwear\t3\t1\npart\t101\tHelm\t1\n"
                                                               "hexoutfit\t2\tauthor/dress\nhexhidden\toutfit\t1\t0\nhexoutfit\t4\thexappeal/default\n"
                                                               // As a version before 1.0.6 could leave it: a pack had hidden it, and then the toggle.
                                                               "hexhidden\toutfit\t5\t0\nhexhidden\toutfit\t5\t1\n"
                                                               // And in the wrong order: its tenth note came before its ninth.
                                                               "hexhidden\toutfit\t0\t1\nhexhidden\toutfit\t0\t0\n";
    constexpr int written = 10;  // as the file has them, the two said twice over among them
    const auto has = [](const char* line) { return journalText().find(line) != std::string::npos; };
    const auto wait = [](double seconds, const std::function<bool()>& until) {
        const auto end = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.);
        do {
            actions::tick();
            if (until()) return true;
            Sleep(10);
        } while (GetTickCount64() < end);
        return false;
    };
    someone(101);
    std::printf("Started again after a crash, with witches undressed\n");
    check(!wait(.6, [&] { return journalLines() != written; }), "without Hex Appeal all of it stays written down");
    const auto hex = LoadLibraryW((folder / L"HexAppeal.asi").c_str());
    check(hex != nullptr, "the stand-in Hex Appeal loads");
    if (!hex) return 1;
    takeCalls = reinterpret_cast<TakeCalls>(GetProcAddress(hex, "FakeHex_TakeCalls"));
    setWitch = reinterpret_cast<SetWitch>(GetProcAddress(hex, "FakeHex_Set"));
    const auto ready = reinterpret_cast<void (*)(std::uint32_t)>(GetProcAddress(hex, "FakeHex_Ready"));
    // It has them as the crash left them, and takes no change yet.
    ready(0);
    setWitch(0, 1, 0, "", 0);
    setWitch(3, 1, 1, "", 0);
    setWitch(1, 1, 0, "", 0);
    setWitch(2, 0, 0, "author/scene", 0);
    setWitch(4, 0, 0, "author/scene", 0);
    setWitch(5, 1, 0, "", 7);
    check(!wait(.8, [&] { return journalLines() != written; }), "nor while it is not ready: it refuses, or says it has done what it has not, and is asked again");
    // A scene of that moment: what cannot be put back is not changed either.
    actions::run("hexappeal.outfit", 0, "author/other", "5", true);
    actions::run("hexappeal.option", 0, "author/dress|length=2", "5", true);
    actions::run("hexappeal.hide_underwear", 0, "1", "5", true);
    check(calls(1, .3).empty() && !has("hexcontrol") && !has("hexoutfit\t5") && !has("underwear\t5"), "a scene changes nothing of hers meanwhile, and notes nothing wrong of how it was");
    actions::undoAll();
    // The toggle on one of them before that, and off: how she was is what the crashed session noted, not how it left her.
    auto& witch = someone(1002940);
    const auto undress = [&](bool on) {
        actions::hideGear(on ? std::vector<std::uintptr_t>{witch.id()} : std::vector<std::uintptr_t>{});
        Sleep(60);
    };
    undress(true);
    check(has("hexhidden\toutfit\t1\t0") && !has("hexhidden\toutfit\t1\t1"), "a scene that undresses her now goes by how she was before the crash");
    ready(1);
    check(wait(3., [&] {
              undress(true);
              return !has("\t3\t") && !has("hexoutfit") && !has("\t5\t") && has("hexhidden\tunderwear\t1\t0");
          }),
          "ready, it puts them back at once, with no world up yet");
    const auto heard = calls(8);
    check(heard.find("outfit hidden 3 0\n") != std::string::npos && heard.find("underwear hidden 3 1\n") != std::string::npos && heard.find("wear 2 author/dress\n") != std::string::npos,
          "her outfit shown, her underwear hidden as it was, and the other in her own dress");
    check(heard.find("wear 4 hexappeal/default\n") != std::string::npos, "a third in the outfit she has from the start");
    check(heard.find("outfit hidden 5 0\n") != std::string::npos && heard.find("outfit hidden 5 1\n") == std::string::npos, "one noted twice over is as the first note has her: dressed");
    check(heard.find("outfit hidden 0 0\n") != std::string::npos && heard.find("outfit hidden 0 1\n") == std::string::npos, "and dressed when the notes stand the other way about");
    const auto undressed = heard.rfind("outfit hidden 1 1\n"), dressed_ = heard.rfind("outfit hidden 1 0\n");
    check(undressed != std::string::npos && (dressed_ == std::string::npos || dressed_ < undressed) && has("hexhidden\toutfit\t1\t0"),
          "and the one in the scene is undressed now, as the toggle had asked before it was ready");
    check(has("part\t101\tHelm\t1"), "what a character wears waits for the world");
    ready(0);
    undress(false);
    check(has("hexhidden\toutfit\t1\t0"), "the scene over while it refuses, she is still written down");
    ready(1);
    check(wait(2., [&] { return !has("hexhidden"); }) && calls(1).find("outfit hidden 1 0\n") != std::string::npos, "and dressed as soon as it takes it");
    check(calls(1, .6).empty(), "once");
    DeleteFileW(file.c_str());
    std::printf(failures ? "%d checks FAILED\n" : "After-a-crash checks passed\n", failures);
    return failures ? 1 : 0;
}

int wmain(int argc, wchar_t**) {
    if (argc > 1) return afterCrash();
    using namespace faps;
    const auto folder = config::folder();
    std::error_code ignored;
    DeleteFileW((folder / L"FAPS" / L"Put back.txt").c_str());
    actions::setViewerClockForTests(&clockNow);
    wardrobe::setClockForTests(&clockNow);
    auto& kliff = someone(101);
    auto& guard = someone(102);
    auto& passer = someone(103);
    auto& damiane = inCoat(104);
    auto& sleevesFirst = inCoat(105, true);
    auto& sleeveless = inCoat(106, false, false);
    // The names, in the game's table once everyone has theirs.
    nameTable.assign(8 + 16 * 64, 0);
    static unsigned char interned[0x100]{};
    const auto lay = [&] {
        const std::uint64_t room = nameRoom;
        std::memcpy(nameTable.data(), &room, 8);
        for (std::size_t i = 1; i < names.size(); ++i) {
            static std::map<std::size_t, std::unique_ptr<char[]>> text;
            auto& at = text[i];
            if (!at) {
                at = std::make_unique<char[]>(128);
                strcpy_s(at.get(), 128, names[i].c_str());
            }
            Person::put(nameTable.data() + 8, i * 16, at.get());
        }
        Person::put(interned, 0x58, nameTable.data() + 8);
    };
    names.reserve(64);
    lay();
    static const void* internedAt = interned;
    fake.base = reinterpret_cast<std::uintptr_t>(&internedAt) - 0x1000;
    fake.internTable = 0x1000;
    fake.partSet = 1;
    fake.partSwitch = 0x30daee0;
    fake.partSwitchSiteCount = 1;
    fake.partSwitchSites[0] = 0x3f770d;
    const auto id = kliff.id(), other = guard.id();
    check(wardrobe::parts(id).size() == 13 && kliff.look() == dressed, "the pretend game's parts are read as the game's are");

    std::printf("Off, as made\n");
    switches = 0;
    frames(moment * 3);
    check(switches == 0 && detours.empty() && journalText().empty(), "nothing is touched, routed or written down");

    std::printf("Everyone's gear out of the picture\n");
    bare = {id, other};
    frames(1);
    check(kliff.look() == stripped && guard.look() == stripped, "outfit, underwear, weapons, gear and the scarf go in one frame; the body stays");
    check(passer.look() == dressed, "someone not in the scene keeps theirs");
    check(journalLines() == 14, "each part that showed stands in the put-back journal, and none that did not");
    switches = 0;
    frames(moment * 3);
    check(switches == 0 && journalLines() == 14, "and then nothing more is done");
    bare = {id};
    frames(1);
    check(guard.look() == dressed && kliff.look() == stripped && journalLines() == 7, "one who leaves the scene has theirs back at once, the other not");
    bare.clear();
    frames(1);
    check(kliff.look() == dressed && journalLines() == 0, "off, everything is as it was: the hood, the bow and the bracelet still hidden");

    std::printf("A coat whose sleeves and skirt the game switches along with it\n");
    const auto lady = damiane.id();
    const auto now_ = [](Person& p, std::initializer_list<const char*> parts) {
        for (const auto* part : parts)
            if (!p.shows(part)) return false;
        return true;
    };
    bare = {lady, sleevesFirst.id(), sleeveless.id()};
    frames(1);
    check(damiane.look() == bareCoat && sleevesFirst.look() == bareCoat && sleeveless.look() == bareCoat, "all of it goes");
    check(journalText().find("Upperbody_Acc\t1") != std::string::npos && journalText().find("Lowerbody\t1") != std::string::npos, "sleeves and skirt stand in the journal as showing");
    frames(moment * 10);
    bare.clear();
    frames(1);
    check(damiane.look() == coat, "and all of it is back: she has her arms");
    check(now_(sleevesFirst, {"Upperbody", "Upperbody_Acc", "Lowerbody"}), "whichever of them the game has first");
    check(now_(sleeveless, {"Upperbody", "Lowerbody"}) && !sleeveless.shows("Upperbody_Acc"), "sleeves that did not show before stay hidden");
    frames(moment * 2);
    check(damiane.look() == coat && journalLines() == 0, "and stays so");
    for (int round = 0; round < 3; ++round) {
        actions::run("outfit.hide", lady, "1", "", true);
        frames(moment);
        actions::run("outfit.hide", lady, "0", "", true);
        frames(moment);
    }
    check(damiane.look() == coat, "a pack that undresses her and dresses her again, round after round");
    actions::run("outfit.hide", lady, "1", "", true);
    frames(moment);
    check(damiane.look() == bareCoat, "undressed once more");
    bare = {lady};
    frames(moment);
    actions::undoAll();
    bare.clear();
    frames(1);
    check(damiane.look() == coat && journalLines() == 0, "the scene over, she is dressed");
    actions::run("part.hide", lady, "Upperbody", "", true);
    frames(moment);
    check(!damiane.shows("Upperbody"), "a pack hides the coat alone");
    actions::undoAll();
    frames(moment);
    check(damiane.look() == coat, "and its sleeves and skirt are back with it");
    actions::run("part.hide", lady, "Upperbody_Acc", "", true);
    actions::run("part.hide", lady, "Upperbody", "", true);
    frames(moment);
    actions::undoAll();
    frames(moment);
    check(damiane.look() == coat, "sleeves first, then the coat");
    // The Outfit panel.
    actions::runNow("part.hide", lady, "Upperbody", "");
    frames(moment);
    actions::runNow("part.show", lady, "Upperbody", "");
    frames(moment);
    check(damiane.look() == coat, "unticked and ticked in the Outfit panel");
    actions::runNow("part.hide", lady, "Upperbody_Acc", "");
    actions::runNow("part.hide", lady, "Upperbody", "");
    frames(moment);
    actions::runNow("part.show", lady, "Upperbody", "");
    frames(moment);
    check(damiane.shows("Upperbody") && damiane.shows("Lowerbody") && !damiane.shows("Upperbody_Acc"), "sleeves unticked there stay hidden when the coat is ticked again");
    actions::runNow("part.show", lady, "Upperbody_Acc", "");
    frames(moment);
    actions::runNow("outfit.hide", lady, "1", "");
    frames(moment);
    actions::runNow("outfit.hide", lady, "0", "");
    frames(moment);
    check(damiane.look() == coat, "the whole outfit hidden and shown there");
    actions::runNow("part.hide", lady, "Upperbody", "");
    bare = {lady};
    frames(moment);
    bare.clear();
    frames(moment);
    check(!damiane.shows("Upperbody") && !damiane.shows("Upperbody_Acc") && damiane.shows("Cloak"), "a coat hidden there before stays hidden with its sleeves after the toggle");
    actions::runNow("part.show", lady, "Upperbody", "");
    frames(moment);
    check(damiane.look() == coat, "and comes back whole");
    // The game's own say still counts.
    bare = {lady};
    frames(1);
    game(damiane, "Cloak", false);
    frames(moment);
    bare.clear();
    frames(1);
    check(!damiane.shows("Cloak") && now_(damiane, {"Upperbody", "Upperbody_Acc", "Lowerbody"}), "a cloak the game takes off meanwhile stays off, and nothing else does");
    game(damiane, "Cloak", true);
    // The game dresses her anew while it is all hidden.
    bare = {lady};
    frames(1);
    game(damiane, "Upperbody", true);
    frames(moment);
    check(damiane.look() == bareCoat, "a coat the game puts on her again stays out of the picture, sleeves and all");
    bare.clear();
    frames(1);
    check(damiane.look() == coat && journalLines() == 0, "and is back whole");
    // Gone for a moment, and let go of meanwhile.
    bare = {lady};
    frames(moment);
    damiane.alive = false;
    frames(10);
    bare.clear();
    frames(5);
    damiane.alive = true;
    frames(moment);
    check(damiane.look() == coat, "let go of while the game had lost her, she is dressed once she is back");

    std::printf("What the game does meanwhile\n");
    bare = {id};
    frames(1);
    game(kliff, "Shield", false);  // taken in hand, or put away
    game(kliff, "Bow", true);      // drawn
    game(kliff, "Bow", false);     // and sheathed again
    frames(1);
    check(kliff.look() == stripped, "a bow the game goes to show stays out of the picture");
    bare.clear();
    frames(1);
    check(!kliff.shows("Shield") && !kliff.shows("Bow") && kliff.shows("Lantern"), "a shield the game put away is not drawn again, nor a bow sheathed; the rest is back");
    game(kliff, "Shield", true);
    bare = {id};
    frames(1);
    game(kliff, "Bow", true);
    frames(moment);
    check(journalText().find("Bow") != std::string::npos, "a bow the game has out by now is written down as showing");
    bare.clear();
    frames(1);
    check(kliff.shows("Bow") && kliff.shows("Shield"), "and is back with the rest");
    game(kliff, "Bow", false);
    check(!kliff.shows("Bow"), "after that the game has the parts to itself");
    // A list of parts too long to thin out goes through whole.
    bare = {id};
    frames(1);
    std::vector<std::uint32_t> many(90, 999);
    many[40] = keyOf("Helm");
    throughSwitch(kliff, many, true);
    frames(moment);
    Sleep(260);
    frames(1);
    check(!kliff.shows("Helm"), "a long list of the game's shows a part no longer than the next look");
    bare.clear();
    frames(1);
    check(kliff.look() == dressed, "and all is back");

    std::printf("Beside a pack's own actions\n");
    actions::run("outfit.hide", id, "1", "", true);
    bare = {id};
    frames(1);
    bare.clear();
    frames(1);
    check(!kliff.shows("Upperbody") && !kliff.shows("Helm") && kliff.shows("Shield") && kliff.shows("Underwear"), "the toggle off, what the pack hid stays hidden and the rest is back");
    bare = {id};
    frames(1);
    actions::run("outfit.hide", id, "0", "", true);
    actions::run("outfit.gear", id, "1", "", true);
    frames(moment);
    check(kliff.look() == stripped, "while it is on, what the pack shows again waits");
    bare.clear();
    frames(1);
    check(kliff.shows("Upperbody") && kliff.shows("Helm") && !kliff.shows("Shield") && !kliff.shows("Lantern"), "and is seen once it is off, as is what the pack hid meanwhile");
    bare = {id};
    frames(1);
    actions::undoAll();
    check(kliff.look() == dressed && journalLines() == 0, "the scene over, all of it is back, and the journal is empty");
    bare.clear();
    frames(moment);
    check(kliff.look() == dressed, "and stays so");
    // A pack that shows what was hidden, and one that goes round.
    bare = {id};
    for (int round = 0; round < 3; ++round) {
        actions::run("part.show", id, "Hood", "", true);
        actions::run("part.hide", id, "Helm", "", true);
        frames(moment);
    }
    check(kliff.look() == stripped, "round after round");
    actions::undoAll();
    bare.clear();
    frames(1);
    check(kliff.look() == dressed && journalLines() == 0, "a hood the pack showed is hidden again as it was before");

    std::printf("Beside the Outfit panel\n");
    actions::runNow("part.hide", id, "Helm", "");
    bare = {id};
    frames(1);
    actions::undoAll();
    bare.clear();
    frames(1);
    check(!kliff.shows("Helm") && kliff.shows("Upperbody"), "what was hidden there before stays hidden after the scene, as it always has");
    actions::runNow("part.show", id, "Helm", "");
    bare = {id};
    frames(1);
    actions::runNow("part.show", id, "Scarf", "");
    frames(moment * 2);
    check(kliff.shows("Scarf") && !kliff.shows("Helm"), "one part ticked back on there shows, though the rest stays hidden");
    actions::runNow("part.hide", id, "Scarf", "");
    bare.clear();
    frames(1);
    check(!kliff.shows("Scarf") && kliff.shows("Helm"), "and ticked off, it is the panel's");
    actions::runNow("part.show", id, "Scarf", "");
    actions::runNow("outfit.all", passer.id(), "1", "");
    check(passer.look() == stripped, "the action for someone in no scene hides the lot");
    actions::runNow("outfit.all", passer.id(), "0", "");
    check(passer.look() == dressed, "and shows what it hid, and nothing else");

    std::printf("Beside the first-person view\n");
    bare = {id};
    for (int i = 0; i < moment; ++i) {
        actions::viewerHead(id, true, false);
        frames(1);
    }
    bare.clear();
    for (int i = 0; i < moment; ++i) {
        actions::viewerHead(id, true, false);
        frames(1);
        if (kliff.shows("Helm")) break;
    }
    check(!kliff.shows("Helm") && kliff.shows("Upperbody"), "the viewer's own helmet stays out of their view as the rest comes back");
    actions::viewerHead(0, false, false);
    frames(moment);
    check(kliff.look() == dressed && journalLines() == 0, "and is back with the view gone");

    std::printf("Gone from the world\n");
    bare = {id, other};
    frames(1);
    guard.alive = false;
    frames(5);
    guard.alive = true;
    for (auto& row : guard.rows) guard.set(row.key, names[row.key] != "Hood" && names[row.key] != "Bow" && names[row.key] != "Bracelet");
    frames(moment);
    check(guard.look() == stripped, "someone back after a moment, dressed anew, is covered again");
    bare.clear();
    frames(1);
    check(guard.look() == dressed && journalLines() == 0, "and has theirs back");
    bare = {other};
    frames(1);
    guard.alive = false;
    bare.clear();
    frames(moment * 6);
    check(journalLines() == 0, "nothing is kept for someone gone for good");
    // Another in their place in memory, whom the game keeps a helmet hidden on.
    guard.alive = true;
    guard.key = 204;
    for (auto& row : guard.rows) guard.set(row.key, names[row.key] == "Upperbody" || names[row.key] == "Body");
    frames(moment * 2);
    actions::runNow("outfit.hide", other, "0", "");
    check(!guard.shows("Helm") && guard.shows("Upperbody"), "a newcomer in their place in memory is not shown what the game keeps hidden");

    // As they were at the start, whatever a check before left.
    const auto afresh = [&](Person& p) {
        bare.clear();
        frames(1);
        actions::undoAll();
        p.alive = true;
        frames(moment);
        for (auto& row : p.rows) p.set(row.key, names[row.key] != "Hood" && names[row.key] != "Bow" && names[row.key] != "Bracelet");
    };
    const auto lostForAMoment = [&](Person& p) {
        p.alive = false;
        frames(3);
        p.alive = true;
        frames(moment);
    };

    std::printf("What the game puts away while it is hidden\n");
    // The Outfit window's "Hide everything" and "Show everything" for someone in no scene.
    actions::runNow("outfit.all", id, "1", "");
    frames(moment);
    game(kliff, "Shield", false);
    frames(moment);
    actions::runNow("outfit.all", id, "0", "");
    frames(1);
    check(!kliff.shows("Shield") && kliff.shows("Helm") && kliff.shows("Lantern"), "everything shown again in the panel, a shield the game put away meanwhile stays away");
    game(kliff, "Shield", true);
    check(kliff.shows("Shield"), "and comes out when the game takes it out");
    game(kliff, "Shield", false);
    actions::runNow("part.show", id, "Shield", "");
    check(kliff.shows("Shield"), "that one part ticked on there shows, whatever the game has done with it");
    actions::runNow("part.hide", id, "Shield", "");
    actions::runNow("part.show", id, "Shield", "");
    afresh(kliff);
    // A pack's own "show the weapons again", with the toggle on.
    bare = {id};
    frames(moment);
    game(kliff, "Shield", false);
    frames(moment);
    actions::run("outfit.gear", id, "0", "", true);
    frames(1);
    bare.clear();
    frames(1);
    check(!kliff.shows("Shield") && kliff.shows("Lantern"), "a pack that shows the weapons while the toggle is on does not bring out one put away");
    game(kliff, "Shield", true);
    game(kliff, "Shield", false);
    check(!kliff.shows("Shield"), "nor hold it out afterwards");
    actions::undoAll();
    frames(1);
    check(!kliff.shows("Shield"), "nor once the scene is over");
    afresh(kliff);

    std::printf("Someone the game loses for a moment\n");
    bare = {id};
    frames(moment);
    lostForAMoment(kliff);
    check(kliff.look() == stripped, "back, they are covered as before");
    game(kliff, "Shield", false);
    frames(moment);
    bare.clear();
    frames(1);
    check(!kliff.shows("Shield") && kliff.shows("Helm") && kliff.shows("Scarf"), "a shield put away since is not drawn again, and the rest is back");
    afresh(kliff);
    bare = {id};
    frames(moment);
    game(kliff, "Bow", true);
    frames(moment);
    lostForAMoment(kliff);
    game(kliff, "Bow", false);
    frames(moment);
    bare.clear();
    frames(1);
    check(!kliff.shows("Bow") && kliff.shows("Shield"), "nor a bow drawn before and sheathed since");
    afresh(kliff);
    for (const bool toggle : {false, true}) {
        actions::run("outfit.hide", id, "1", "", true);
        if (toggle) bare = {id};
        frames(moment);
        lostForAMoment(kliff);
        check(!kliff.shows("Helm") && !kliff.shows("Upperbody"), "an outfit the pack hides is still hidden after a moment away");
        bare.clear();
        actions::undoAll();
        frames(1);
        check(kliff.look() == dressed && journalLines() == 0, toggle ? "and with the toggle on as well" : "and is back when the scene ends");
        afresh(kliff);
    }
    // The scene ends while they are away.
    actions::run("outfit.hide", id, "1", "", true);
    frames(moment);
    kliff.alive = false;
    frames(3);
    actions::undoAll();
    frames(3);
    kliff.alive = true;
    frames(moment);
    check(kliff.look() == dressed, "a scene that ends while they are away has it back once they are there again");
    afresh(kliff);

    std::printf("The journal, for a game that crashes\n");
    actions::run("outfit.gear", id, "1", "", true);
    frames(moment);
    const int hidden = journalLines();
    game(kliff, "Shield", false);
    frames(moment);
    check(journalText().find("Shield") == std::string::npos && journalText().find("Lantern\t1") != std::string::npos && journalLines() == hidden - 1,
          "a shield the pack hid and the game has put away since is not in it: started again, the game may have it on the back");
    game(kliff, "Shield", true);
    frames(moment);
    check(!kliff.shows("Shield") && journalText().find("Shield\t1") != std::string::npos && journalLines() == hidden, "and is again once the game has it out");
    actions::undoAll();
    actions::run("part.show", id, "Hood", "", true);
    frames(moment);
    check(journalText().find("Hood\t0") != std::string::npos, "a hood the pack shows that was hidden all along is in it as hidden");
    afresh(kliff);

    std::printf("Another mod's own way\n");
    actions::addHandler("outfit.hide", modTakes, nullptr);
    for (int round = 0; round < 5; ++round) {
        actions::run("outfit.hide", id, "1", "", true);
        actions::run("outfit.hide", other, "1", "", true);
        actions::run("outfit.hide", id, "0", "", true);
        frames(moment);
    }
    check(modHeard.size() == 15, "a mod is asked for what a pack that goes round does, every round");
    modHeard.clear();
    actions::undoAll();
    check(modHeard == std::vector<std::string>{"outfit.hide=0 undone", "outfit.hide=1 undone", "outfit.hide=1 undone"}, "and to undo each of it once, the last first");
    modHeard.clear();
    actions::run("outfit.hide", id, "1", "", true);
    actions::undoAll();
    check(modHeard.size() == 2 && modHeard.back() == "outfit.hide=1 undone", "and again in the next scene");
    actions::removeHandler("outfit.hide", modTakes, nullptr);
    modHeard.clear();
    // The pack wants it shown meanwhile, and they leave the world before the toggle goes off.
    actions::addHandler("outfit.hide", modLooks, nullptr);
    bare = {id};
    frames(1);
    actions::run("outfit.hide", id, "0", "", true);
    frames(1);
    kliff.alive = false;
    frames(200);
    bare.clear();
    frames(1);
    bool gone = false;
    for (const auto& heard : modHeard) gone = gone || heard.find("gone") != std::string::npos;
    check(!gone && modHeard.size() == 2, "no mod is handed somebody who has left the world, whatever the pack still wanted of them");
    actions::removeHandler("outfit.hide", modLooks, nullptr);
    modHeard.clear();
    afresh(kliff);
    actions::addHandler("outfit.hide", modTakes, nullptr);
    actions::addHandler("outfit.gear", modListens, nullptr);
    bare = {id};
    frames(moment * 2);
    check(modHeard == std::vector<std::string>{"outfit.hide=1", "outfit.gear=1"} && kliff.shows("Upperbody") && !kliff.shows("Shield"),
          "it hears each action once under the name it always had, and what it takes F.A.P.S leaves alone");
    modHeard.clear();
    bare.clear();
    frames(1);
    check(modHeard == std::vector<std::string>{"outfit.hide=1 undone"} && kliff.look() == dressed, "and is asked to undo it, as for a scene");
    modHeard.clear();
    actions::run("outfit.hide", id, "1", "", true);
    bare = {id};
    frames(1);
    check(modHeard == std::vector<std::string>{"outfit.hide=1", "outfit.gear=1"}, "what it hid for the pack already it is not asked again");
    bare.clear();
    frames(1);
    check(modHeard.size() == 2, "nor to undo: that is the pack's");
    actions::undoAll();
    check(modHeard.back() == "outfit.hide=1 undone", "until the scene ends");
    modHeard.clear();
    bare = {id};
    frames(1);
    actions::run("outfit.hide", id, "0", "", true);
    actions::run("outfit.hide", id, "1", "", true);
    frames(1);
    check(modHeard == std::vector<std::string>{"outfit.hide=1", "outfit.gear=1"}, "what the pack asks of it meanwhile waits");
    bare.clear();
    frames(1);
    check(modHeard.size() == 2, "wanting it hidden too, the pack keeps it so");
    actions::undoAll();
    check(modHeard.size() == 3 && modHeard.back() == "outfit.hide=1 undone", "and it is undone once, with the scene");
    actions::removeHandler("outfit.hide", modTakes, nullptr);
    actions::removeHandler("outfit.gear", modListens, nullptr);

    std::printf("One of Hex Appeal's witches\n");
    const auto hex = LoadLibraryW((folder / L"HexAppeal.asi").c_str());
    check(hex != nullptr, "the stand-in Hex Appeal loads");
    if (!hex) return 1;
    takeCalls = reinterpret_cast<TakeCalls>(GetProcAddress(hex, "FakeHex_TakeCalls"));
    setWitch = reinterpret_cast<SetWitch>(GetProcAddress(hex, "FakeHex_Set"));
    setWitch(0, 0, 1, "author/dress", 0);  // her underwear is hidden already
    auto& witch = someone(1002941);
    bare = {witch.id()};
    frames(1);
    check(calls(2) == "outfit hidden 0 1\nunderwear hidden 0 1\n", "Hex Appeal hides her outfit and underwear");
    check(witch.shows("Upperbody") && witch.shows("Underwear") && !witch.shows("Shield") && !witch.shows("Scarf"), "and F.A.P.S her weapons and the rest");
    check(journalText().find("hexhidden\toutfit\t0\t0") != std::string::npos && journalText().find("hexhidden\tunderwear\t0\t1") != std::string::npos, "each with how it was in the journal");
    bare.clear();
    frames(1);
    check(calls(2) == "outfit hidden 0 0\nunderwear hidden 0 1\n" && witch.look() == dressed, "off, both are as they were, her underwear still hidden");
    Sleep(50);
    check(journalLines() == 0, "and leave the journal");
    bare = {witch.id()};
    frames(1);
    calls(2);
    actions::run("hexappeal.hide_outfit", witch.id(), "0", "0", true);
    actions::run("hexappeal.hide_outfit", witch.id(), "1", "1", true);
    check(calls(1) == "outfit hidden 1 1\n" && calls(1, .2).empty(), "a pack's wish for her waits, and one for another witch does not");
    actions::undoAll();
    bare.clear();
    frames(1);
    const auto after = calls(3);
    check(after.find("outfit hidden 0 0") != std::string::npos && after.find("outfit hidden 1 0") != std::string::npos, "the scene over, each is as it was before it");
    Sleep(50);
    check(journalLines() == 0 && witch.look() == dressed, "with nothing left in the journal");
    // Shown again in the Outfit panel while the toggle is on: theirs from then on.
    bare = {witch.id()};
    frames(1);
    calls(2);
    actions::runNow("outfit.hide", witch.id(), "0", "");
    check(calls(1) == "outfit hidden 0 0\n", "shown in the Outfit panel, her outfit shows");
    bare.clear();
    frames(1);
    check(calls(2, .5) == "underwear hidden 0 1\n", "and the toggle going off leaves it as the panel has it");

    // Hidden by the pack, and then by the toggle over it: one thing to put back, and how she was before both. (Of two lines,
    // a crash had the second put back last: hidden.)
    setWitch(0, 0, 0, "author/dress", 0);
    actions::run("outfit.hide", witch.id(), "1", "", true);
    calls(1);
    bare = {witch.id()};
    frames(1);
    calls(2);
    const auto both = journalText();
    check(both.find("hexhidden\toutfit\t0\t0") != std::string::npos && both.find("hexhidden\toutfit\t0\t1") == std::string::npos, "hidden by a pack and then by the toggle, the journal has her as she was before both");
    bare.clear();
    frames(1);
    check(calls(2) == "outfit hidden 0 1\nunderwear hidden 0 0\n" && journalText().find("hexhidden\toutfit\t0\t0") != std::string::npos, "the toggle off, she is as the pack has her, and still written down");
    actions::undoAll();
    check(calls(1) == "outfit hidden 0 0\n", "and dressed with the scene over");
    Sleep(50);
    check(journalLines() == 0, "with nothing left written down");

    // Two in the cast who are the same witch to it: she is hidden once and shown once, as she was before either.
    auto &first = someone(1002940), &second = someone(1001374);
    lay();
    for (const bool turned : {false, true}) {
        bare = turned ? std::vector<std::uintptr_t>{second.id(), first.id()} : std::vector<std::uintptr_t>{first.id(), second.id()};
        frames(1);
        check(calls(2) == "outfit hidden 1 1\nunderwear hidden 1 1\n" && calls(1, .2).empty(), "two of the cast who are the same witch have her hidden once");
        if (turned) {
            bare = {first.id()};
            frames(1);
            check(calls(1, .2).empty(), "one of them let go of, she stays hidden for the other");
        }
        bare.clear();
        frames(1);
        check(calls(2) == "outfit hidden 1 0\nunderwear hidden 1 0\n" && calls(1, .2).empty(), "and is shown again when the last of them is");
    }
    bare = {first.id(), second.id()};
    frames(1);
    calls(2);
    actions::run("outfit.hide", first.id(), "1", "", true);
    bare = {second.id()};
    frames(1);
    bare.clear();
    frames(1);
    check(calls(2, .5) == "underwear hidden 1 0\n", "what a pack wants of her is there once the last of them is let go");
    actions::undoAll();
    check(calls(1).find("outfit hidden 1 0") != std::string::npos, "and is undone with the scene");
    Sleep(50);
    check(journalLines() == 0, "with nothing left in the journal");

    std::printf("A game that closes with it on\n");
    bare = {id};
    frames(1);
    const auto left = journalText();
    int back = 0, lines = 0;
    std::istringstream in(left);
    for (auto& row : kliff.rows) kliff.set(row.key, names[row.key] == "Body");  // started again, as the crash left them
    detours.clear();
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') continue;
        ++lines;
        std::vector<std::string> fields;
        std::istringstream split(line);
        for (std::string field; std::getline(split, field, '\t');) fields.push_back(field);
        back += actions::putBack(fields);
    }
    check(lines == 7 && back == 7 && kliff.look() == "Body Upperbody Helm Necklace_01 Underwear Shield Lantern Scarf", "has all that showed put back at its next start, and nothing that did not");

    DeleteFileW((folder / L"FAPS" / L"Put back.txt").c_str());
    actions::setViewerClockForTests(nullptr);
    std::printf(failures ? "%d checks FAILED\n" : "Full-gear checks passed\n", failures);
    return failures ? 1 : 0;
}
