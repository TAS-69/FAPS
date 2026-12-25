// The Play window's library and cast panels (ui\library_panel.h, ui\cast_panel.h) without the game and without the rest of
// the window: this file stands in for both, and a mouse and keyboard are moved over what the panels draw. Run twice by its
// runner: the second time ("again") is the game started another day.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../core/rig.h"
#include "../game/config.h"
#include "../game/pose.h"
#include "../ui/cast_panel.h"
#include "../ui/library_panel.h"
#include "../ui/skin.h"
#include "../ui/studio.h"
#include "../vendor/ufbx/ufbx.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <set>

using namespace faps;
namespace fs = std::filesystem;

namespace {
int failures = 0;
std::string (*lookedAt)() = nullptr;
void check(bool ok, const char* what) {
    if (!ok && lookedAt) std::printf("       the window: %s\n", lookedAt().c_str());
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
void part(const char* what) { std::printf("\n%s\n", what); }

fs::path base;  // stands in for bin64\FAPS

// ---- The game --------------------------------------------------------------------------------------------

std::map<std::uintptr_t, std::string> models;  // whose body the game draws somebody with
std::map<std::uintptr_t, int> grown;           // stage::castable's answer; 1 for those not here
std::set<std::uintptr_t> gone;                 // out of the world
std::uintptr_t playing = 1;                    // whom the player controls, for whom castable says no as the game's does
std::map<std::uintptr_t, int> askedOf;         // how often the game was asked whether somebody is grown
std::vector<std::uintptr_t> onStage;           // whom the scene was last told of, per part
std::map<std::string, std::string> playsAs;    // Plays in the Body panel, by id
const char* const man = "character/model/1_pc/1_phm/phm_01.pab";
const char* const woman = "character/model/1_pc/2_phw/phw_01.pab";
}

namespace ml::Log { void Write(const char*, const char*, ...) {} }
namespace faps {
const char* playableName(std::uint32_t key) { return key == 1 ? "Kliff" : nullptr; }
void askBody(std::uintptr_t) {}
std::string bodyOf(std::uintptr_t actor) { return models.count(actor) ? models[actor] : std::string(); }
bool actorAlive(std::uintptr_t actor) { return !gone.count(actor); }
int drawnLately(std::uintptr_t) { return 1; }
std::uintptr_t playerActor() { return playing; }
bool characterId(std::uintptr_t actor, std::string& id) {
    id = "NHM_Somebody";
    return !gone.count(actor);
}
namespace library { std::string playsAs(const std::string& id) { return ::playsAs.count(id) ? ::playsAs[id] : std::string(); } }
namespace stage {
int castable(std::uintptr_t actor) {
    ++askedOf[actor];
    if (actor == playing) return 0;
    return grown.count(actor) ? grown[actor] : 1;
}
void setCast(std::size_t role, const Cast& cast) {
    if (onStage.size() <= role) onStage.resize(role + 1);
    onStage[role] = cast.actor;
}
}
}

// ---- The rest of the window ------------------------------------------------------------------------------

// The window's pictures are not looked at here: none is unpacked.
extern "C" ptrdiff_t ufbx_inflate(void*, size_t, const ufbx_inflate_input*, ufbx_inflate_retain*) { return -1; }

namespace {
shelf::Shelf kept;
shelf::Keeper& keptFile() {
    static shelf::Keeper file(base / L"Library.json", [](const std::string& text) { shelf::read(text, kept); }, [] { return shelf::write(kept); }, [](const std::string&) {});
    return file;
}
shelf::Shelf& keptShelf() { return kept; }
folders::Library filed;
shelf::Keeper& filedFile() {
    static shelf::Keeper file(base / L"Folders.json", [](const std::string& text) { filed = folders::read(text); }, [] { return folders::write(filed); }, [](const std::string&) {});
    return file;
}
int plays = 0;
}

namespace faps::ui {
void panelBounds(std::size_t) {}
Studio& studio() {
    static Studio s;
    return s;
}
std::set<std::string> lettersFor;  // the texts whose letters the fonts were asked for
void noteText(const std::string& text) { lettersFor.insert(text); }
void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("%s", text);
}
bool inputText(const char* label, std::string& value, const char* hint) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, "%s", value.c_str());
    const bool edited = ImGui::InputTextWithHint(label, hint ? hint : "", buffer, sizeof buffer);
    if (edited) value = buffer;
    return edited;
}
folders::Library& packFolders() { return filed; }
void savePackFolders() { filedFile().save(); }
std::string packKey(const library::Item& item) { return item.pack.id.empty() ? "folder:" + item.folder.filename().u8string() : item.pack.id; }
void Studio::refresh() {
    items.clear();
    std::error_code none;
    for (const auto& entry : fs::directory_iterator(base / L"Packs", none)) {
        library::Item item{entry.path(), {}};
        std::string why;
        if (loadPack(item.folder, item.pack, why)) items.push_back(std::move(item));
    }
    libraryRead();
}
void Studio::choose(const fs::path& folder) {
    save();
    if (folder == chosen && !folder.empty()) return;
    chosen = folder;
    draft = {};
    for (const auto& item : items) if (item.folder == folder) draft = item.pack;
    cast.clear();
    picked.clear();
    castAs.clear();
    castKey.clear();
    castLostAt.clear();
    fillCast();
}
void Studio::remember() { undo.push_back(draft); }
void Studio::changed() { dirty = true; }
bool Studio::save() {
    if (!dirty || chosen.empty()) return true;
    std::string error;
    if (!savePack(chosen, draft, error)) return false;
    dirty = false;
    for (auto& item : items) if (item.folder == chosen) item.pack = draft;
    librarySaved(chosen);
    return true;
}
void Studio::play(double from) {
    if (castReady(from)) ++plays;
}
stage::Cast Studio::castOf(std::size_t role) const {
    stage::Cast out;
    if (role < cast.size()) out.actor = cast[role];
    return out;
}
// As menu.cpp has it, without following somebody to a new actor (windows_tests.cpp has the real one).
void Studio::fillCast() {
    const auto count = draft.roles.size();
    cast.resize(count);
    picked.resize(count, false);
    castAs.resize(count);
    castKey.resize(count, 0);
    castLostAt.resize(count, 0);
    for (std::size_t r = 0; r < count; ++r)
        for (const auto& c : nearby) if (cast[r] && c.actor == cast[r] && castKey[r] && c.key != castKey[r]) cast[r] = 0;
    const auto people = castPeople([](const Character& c) { return c.player || c.distance < 12.f; });
    std::vector<int> seats(count, -1);
    std::vector<bool> fixed(count, false);
    for (std::size_t r = 0; r < count; ++r) {
        if (!cast[r] && picked[r] && castKey[r])
            for (const auto& c : nearby)
                if (castFollows(r, castKey[r], c) && std::find(cast.begin(), cast.end(), c.actor) == cast.end()) {
                    cast[r] = c.actor;
                    break;
                }
        for (std::size_t i = 0; i < nearby.size(); ++i) if (cast[r] && nearby[i].actor == cast[r]) seats[r] = static_cast<int>(i);
        if (cast[r] && seats[r] < 0 && !scene.open) cast[r] = 0;
        fixed[r] = (cast[r] && (picked[r] || scene.open)) || (!cast[r] && picked[r] && castKey[r]);
    }
    castFill(seats, fixed, people);
    for (std::size_t r = 0; r < count; ++r) {
        if (fixed[r]) continue;
        cast[r] = seats[r] >= 0 ? nearby[static_cast<std::size_t>(seats[r])].actor : 0;
    }
    for (std::size_t r = 0; r < count; ++r)
        for (const auto& c : nearby) if (cast[r] && c.actor == cast[r]) castKey[r] = c.key;
}
}

namespace {
using namespace faps::ui;

// ---- A mouse and a keyboard ------------------------------------------------------------------------------

float heading = 0.f, oneLine = 0.f;  // how much stands above the cast for the chosen pack, and what one line of text takes

// The window's own, in the order menu.cpp has it.
void chosenPack() {
    auto& s = studio();
    if (s.chosen.empty()) return;
    const float from = ImGui::GetCursorPosY();
    packTitle();
    packDetails();
    heading = ImGui::GetCursorPosY() - from;
    oneLine = ImGui::GetTextLineHeightWithSpacing();
    for (std::size_t role = 0; role < s.draft.roles.size(); ++role) {
        ImGui::PushID(static_cast<int>(role));
        castPart(role);
        castNote(role);
        ImGui::PopID();
    }
    castTools();
    packHistory();
}
void frame() {
    ImGui::NewFrame();
    libraryFrame();
    ImGui::SetNextWindowPos({20.f, 20.f});
    ImGui::SetNextWindowSize({456.f, 0.f});
    if (ImGui::Begin("###play", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings)) {
        libraryPanel();
        chosenPack();
    }
    ImGui::End();
    ImGui::Render();
}
void frames(int count) { for (int i = 0; i < count; ++i) frame(); }
// Every word the window draws, as one text with single spaces. Up to the end of a popup, when one is open. Without `under`,
// only down to the end of the list.
std::string words(bool under = true) {
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    frames(2);
    ImGui::NewFrame();
    libraryFrame();
    ImGui::Begin("###play", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);
    ImGui::LogToBuffer(12);
    libraryPanel();
    if (under) chosenPack();
    std::string raw = GImGui->LogBuffer.c_str(), out;
    ImGui::LogFinish();
    ImGui::End();
    ImGui::Render();
    for (const char c : raw) {
        const char now = static_cast<unsigned char>(c) <= ' ' ? ' ' : c;
        if (now != ' ' || (!out.empty() && out.back() != ' ')) out += now;
    }
    return out;
}
bool says(const std::string& what) {
    const auto all = words();
    const bool has = all.find(what) != std::string::npos;
    if (!has) std::printf("       looked for \"%s\" in: %s\n", what.c_str(), all.c_str());
    return has;
}
bool silent(const std::string& what) { return words().find(what) == std::string::npos; }

ImGuiWindow* window(const char* name) {
    for (auto* w : GImGui->Windows) if (w->Active && !w->Hidden && std::strstr(w->Name, name)) return w;
    return nullptr;
}
ImGuiWindow* play() { return window("###play"); }
ImGuiWindow* list() { return window("/library_"); }
ImGuiWindow* popup() { return GImGui->OpenPopupStack.Size ? GImGui->OpenPopupStack.back().Window : nullptr; }
ImGuiID in(ImGuiID seed, const char* label) { return ImHashStr(label, 0, seed); }
ImGuiID in(ImGuiID seed, int number) { return ImHashData(&number, sizeof number, seed); }
// A pack's row; in the one folder there is here, under its title.
ImGuiID row(const char* pack) {
    auto seed = list()->ID;
    const auto count = std::count_if(filed.packs.begin(), filed.packs.end(), [](const auto& p) { return p.second == "Evening"; });
    if (filed.packs.count(std::string("id-") + pack)) seed = in(seed, ("Evening (" + std::to_string(count) + ")##folder:Evening").c_str());
    return in(in(seed, (base / L"Packs" / fs::u8path(pack)).u8string().c_str()), "##pack");
}

// Moves the mouse until it is over the item, as a player would have to: one that cannot be reached is not found.
bool over(ImGuiWindow* w, ImGuiID id, float dx = 12.f, float dy = 7.f) {
    if (!w) return false;
    const auto r = w->Rect();
    for (float y = r.Min.y + 4.f; y < r.Max.y; y += dy)
        for (float x = r.Min.x + 5.f; x < r.Max.x; x += dx) {
            ImGui::GetIO().AddMousePosEvent(x, y);
            frames(2);
            if (GImGui->HoveredId == id) return true;
        }
    return false;
}
void press(int button = 0) {
    auto& io = ImGui::GetIO();
    io.AddMouseButtonEvent(button, true);
    frames(2);
    io.AddMouseButtonEvent(button, false);
    frames(2);
}
void rest() {  // so that the next click is not the second of a double one
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    frames(30);
}
bool click(ImGuiWindow* w, ImGuiID id, int button = 0) {
    const bool found = over(w, id);
    if (found) press(button);
    rest();
    return found;
}
bool click(ImGuiWindow* w, const char* label, int button = 0) { return w && click(w, in(w->ID, label), button); }
bool click(const char* pack, int button = 0) { return click(list(), row(pack), button); }
bool menu(const char* pack, const char* item) { return click(pack, 1) && click(popup(), item); }
void shut() {
    for (int i = 0; i < 5 && popup(); ++i) {
        ImGui::GetIO().AddMousePosEvent(1500.f, 1000.f);
        frames(2);
        press();
    }
    rest();
}
void key(ImGuiKey k) {
    ImGui::GetIO().AddKeyEvent(k, true);
    frames(2);
    ImGui::GetIO().AddKeyEvent(k, false);
    frames(2);
}
void type(const char* text) {
    ImGui::GetIO().AddInputCharactersUTF8(text);
    frames(3);
}
void unsearch() {
    click(play(), "##search");
    key(ImGuiKey_End);
    for (int i = 0; i < 12; ++i) key(ImGuiKey_Backspace);
    rest();
}
// A list to choose from: opened, and one of its lines clicked. `number`: its place in a list whose lines are numbered.
bool choose(ImGuiWindow* w, ImGuiID combo, const char* line, int number = -1) {
    if (!click(w, combo)) return false;
    auto* lines = popup();
    return lines && lines != w && click(lines, in(number < 0 ? lines->ID : in(lines->ID, number), line));
}

// ---- Packs -----------------------------------------------------------------------------------------------

struct Made { const char* folder; const char* name; float seconds; std::vector<std::string> tags; std::vector<Role> roles; const char* author = "Someone"; const char* source = "FBX"; };
Role role(const char* name, const char* sex = "", RoleRule rule = {}) {
    Role r;
    r.name = name;
    r.sex = sex;
    r.rule = std::move(rule);
    return r;
}
RoleRule rule(const char* sex, bool locked = false) {
    RoleRule r;
    r.sex = sex;
    r.locked = locked;
    return r;
}
void make(const Made& m) {
    Pack pack;
    pack.id = std::string("id-") + m.folder;
    pack.name = m.name;
    pack.author = m.author;
    pack.source = m.source;
    pack.tags = m.tags;
    pack.roles = m.roles;
    for (int r = 0; r < static_cast<int>(m.roles.size()); ++r) {
        Clip clip;
        clip.role = r;
        clip.motion = "m.motion";
        clip.length = m.seconds;
        pack.clips.push_back(clip);
    }
    const auto folder = base / L"Packs" / fs::u8path(m.folder);
    fs::create_directories(folder);
    std::string why;
    if (!savePack(folder, pack, why)) std::printf("  FAIL a pack could not be made: %s\n", why.c_str());
}
std::string readFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void writeFile(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
// Every file of every pack, to tell whether any was touched.
std::map<std::string, std::string> packFiles() {
    std::map<std::string, std::string> out;
    for (const auto& entry : fs::recursive_directory_iterator(base / L"Packs"))
        if (entry.is_regular_file()) out[entry.path().u8string()] = readFile(entry.path());
    return out;
}
// The names in the list, from the top, as they are drawn.
std::vector<std::string> listed(const std::vector<std::string>& names) {
    const auto all = words(false);
    std::vector<std::pair<std::size_t, std::string>> at;
    for (const auto& name : names)
        if (const auto found = all.find(name); found != std::string::npos) at.push_back({found, name});
    std::sort(at.begin(), at.end());
    std::vector<std::string> out;
    for (auto& [where, name] : at) out.push_back(name);
    return out;
}

const std::vector<std::string> everyName{"Amber", "beacon", "Copper", "Dawn", "ember"};
void makeLibrary() {
    make({"a", "Amber", 30.f, {"dance"}, {role("Lead"), role("Partner")}, "Me"});
    make({"b", "beacon", 10.f, {"dance", "tavern"}, {role("Solo part")}});
    make({"c", "Copper", 20.f, {"tavern"}, {role("Lead", "male"), role("Partner", "female", rule("female"))}, "Another"});
    make({"d", "Dawn", 5.f, {}, {role("One"), role("Two"), role("Three")}});
    make({"e", "ember", 60.f, {"rare"}, {role("Lead", "", rule("male", true)), role("Partner")}, "Another"});
}
void people() {
    auto& s = studio();
    s.nearby = {{1, 1, "Player", "Kliff", 0.f, true}, {2, 22, "Baker", "NHW_Baker", 2.f, false}, {3, 33, "Smith", "NHM_Smith", 4.f, false},
                {4, 44, "Weaver", "NHW_Weaver", 6.f, false}, {5, 55, "Little one", "NHM_Small", 7.f, false}, {6, 66, "Far guard", "NHM_Guard", 30.f, false}};
    models = {{1, man}, {2, woman}, {3, man}, {4, woman}, {5, man}, {6, man}};
    grown = {{5, 0}};
}
fs::path at(const char* folder) { return base / L"Packs" / fs::u8path(folder); }
std::string keyOf(const char* folder) { return std::string("id-") + folder; }
catalogue::Entry entry(const char* folder) {
    for (const auto& e : libraryCatalogue().entries()) if (e.key == keyOf(folder)) return e;
    return {};
}
bool castIs(std::vector<std::uintptr_t> who) { return studio().cast == who; }

void start() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1920.f, 1080.f};
    io.DeltaTime = 1.f / 60.f;
    auto& s = studio();
    s.body = s.title = s.strong = io.Fonts->AddFontDefault();
    s.playOpen = true;
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    setPanelFiles({keptShelf, keptFile, filedFile});
}

// ---- The first day ---------------------------------------------------------------------------------------

void theList() {
    part("The list");
    auto& s = studio();
    s.refresh();
    frames(4);
    // Longest first, as Settings.ini had it from before there were more ways to sort.
    check(listed(everyName) == std::vector<std::string>{"ember", "Amber", "Copper", "beacon", "Dawn"}, "a sort chosen before still holds");
    check(config::text(L"Play", L"Sort").empty() && config::text(L"Play", L"Order") == L"length descending", "and is kept as the new kind of order");
    check(!fs::exists(base / L"Library.json"), "reading the library writes nothing");
    check(click(play(), "Filters##browse") && choose(popup(), in(popup()->ID, "##sort"), "Name"), "sorted by name again");
    shut();
    check(listed(everyName) == everyName, "by name, capitals or not");
    check(config::text(L"Play", L"Order").empty(), "the plain order leaves no line in Settings.ini");
    check(silent("of 5 packs"), "with no filter there is no line about filters");

    check(click(play(), "##search"), "the search box");
    type("tavern");
    check(listed(everyName) == std::vector<std::string>{"beacon", "Copper"}, "searching finds by tag");
    s.choose(at("d"));
    showInLibrary(at("d"));
    frames(2);
    check(listed({"Amber", "Dawn"}).size() == 2, "a pack just made is shown, whatever is still being searched for");
    rest();
    check(silent("{ tavern }"), "and the search box is empty");
    check(click("c") && s.chosen == at("c") && plays == 0, "a click chooses a pack");
    check(over(list(), row("b")), "over another");
    press();
    press();
    rest();
    check(s.chosen == at("b") && plays == 1, "two clicks play it");
}

void filters() {
    part("Filters");
    auto& s = studio();
    const auto files = packFiles();
    check(click(play(), "Filters##browse"), "the filters open");
    auto* tags = window("/tags_");
    check(tags != nullptr, "with a list of tags");
    // Find the line of a tag by typing its name: it is then the second one, under its heading.
    const auto tagLine = [&](const char* name) {
        const bool found = click(popup(), "##findTag");
        key(ImGuiKey_End);
        for (int i = 0; i < 12; ++i) key(ImGuiKey_Backspace);
        type(name);
        auto* w = window("/tags_");
        return found && w && click(w, in(in(w->ID, 1), "##tag"));
    };
    check(tagLine("tavern"), "a tag clicked");
    check(tagLine("dance") && tagLine("dance"), "another clicked twice");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Copper"}, "with the one, without the other");
    check(says("1 of 5 packs") && says("Not: Dance"), "and the window says what is asked and what is left");
    check(config::text(L"Play", L"Filter").find(L"tag:tavern") != std::wstring::npos, "remembered");
    // The cross at the end of the second one.
    check(click(play(), in(in(in(play()->ID, 1), "chip"), "cross")), "one taken out by its cross");
    check(listed(everyName) == std::vector<std::string>{"beacon", "Copper"} && says("2 of 5 packs"), "leaves the other");

    // The last packs with a tag go.
    std::error_code none;
    fs::rename(at("b"), base / L"b away", none);
    fs::rename(at("c"), base / L"c away", none);
    s.refresh();
    check(listed({"Amber", "Dawn", "ember"}).size() == 3, "a tag no pack has any more does not empty the list");
    fs::rename(base / L"b away", at("b"), none);
    fs::rename(base / L"c away", at("c"), none);
    s.refresh();
    check(listed(everyName) == std::vector<std::string>{"beacon", "Copper"}, "and counts again when one has it");
    check(click(play(), "Clear##chips") && listed(everyName) == everyName, "one button shows every pack again");
    check(config::text(L"Play", L"Filter").empty(), "and forgets the filter");

    // Who is near, though no pack is chosen: two grown people and the player, so not the pack for three men... but one that
    // asks for a man and somebody else.
    s.choose({});
    people();
    askedOf.clear();
    check(click(play(), "Filters##browse") && click(popup(), "Fits who is near"), "only what fits who is near");
    shut();
    check(listed(everyName) == everyName, "four near fit every pack");
    check(askedOf[2] > 0 && askedOf[6] == 0, "the game is asked who is grown, but not of somebody far off");
    s.nearby = {s.nearby[0], s.nearby[4]};  // the player, and somebody the game says is too small
    check(listed(everyName) == std::vector<std::string>{"beacon"}, "somebody the game says is not grown fits nothing");
    s.nearby.clear();
    check(listed(everyName) == everyName, "with nobody near the filter waits, and hides nothing");
    people();
    check(click(play(), "Clear##chips"), "cleared");
    check(packFiles() == files, "no pack was written to");
}

void moreFilters() {
    part("Filters by people, length and any of several tags");
    auto& s = studio();
    s.choose({});
    s.nearby.clear();
    // The button says how many things are asked for.
    const auto open = [] {
        for (int asked = 0; asked < 4; ++asked)
            if (click(play(), asked ? ("Filters (" + std::to_string(asked) + ")##browse").c_str() : "Filters##browse")) return popup() != nullptr;
        return false;
    };
    check(open() && choose(popup(), in(popup()->ID, "##people"), "2 people"), "for two");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Amber", "Copper", "ember"} && says("2 people"), "exactly two");
    check(open() && choose(popup(), in(popup()->ID, "##peopleto"), "or more"), "or more");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Amber", "Copper", "Dawn", "ember"} && says("2 people or more"), "three as well");
    check(open() && choose(popup(), in(popup()->ID, "##longer"), "20 seconds or longer") && choose(popup(), in(popup()->ID, "##shorter"), "30 seconds or shorter"), "and a length");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Amber", "Copper"} && says("20 seconds to 30 seconds"), "both ends counted in");
    check(click(play(), "Clear##chips"), "cleared");
    // Two tags, of which every pack must have both, or any one.
    const auto tick = [&](const char* name) {
        click(popup(), "##findTag");
        key(ImGuiKey_End);
        for (int i = 0; i < 12; ++i) key(ImGuiKey_Backspace);
        type(name);
        auto* w = window("/tags_");
        return w && click(w, in(in(w->ID, 1), "##tag"));
    };
    check(open() && tick("dance") && tick("tavern"), "two tags ticked");
    shut();
    check(listed(everyName) == std::vector<std::string>{"beacon"}, "a pack must have both");
    check(open() && click(popup(), "Any one of them"), "or any one of them");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Amber", "beacon", "Copper"} && says("Any of:"), "is enough");
    // The label itself: the first of the two, turned round.
    check(click(play(), in(in(in(play()->ID, 0), "chip"), "label")) && popup() && click(popup(), "Packs must not have this"), "a label clicked, and what it asks turned round");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Copper"}, "leaves those without it");
    check(click(play(), "Clear##chips") && listed(everyName) == everyName, "cleared");
    // Marks with Shift, over the rows between.
    auto& io = ImGui::GetIO();
    click("b");
    io.AddKeyEvent(ImGuiMod_Shift, true);
    check(click("d"), "Shift and a click further down");
    io.AddKeyEvent(ImGuiMod_Shift, false);
    frames(2);
    check(says("3 packs marked"), "marks all from one to the other");
    check(click("a") && silent("packs marked") && s.chosen == at("a"), "a plain click lets go of them");
    s.choose({});
}

void keeping() {
    part("Kept for a pack");
    auto& s = studio();
    const auto files = packFiles();
    check(menu("c", "Favourite") && kept.packs.count(keyOf("c")), "made a favourite in its menu");
    check(click(play(), "Filters##browse") && click(popup(), "Favourites first"), "favourites first");
    shut();
    check(listed(everyName) == std::vector<std::string>{"Copper", "Amber", "beacon", "Dawn", "ember"}, "it leads the list");
    s.choose(at("a"));
    frames(2);
    check(click(play(), "tags"), "the tags of the chosen pack");
    type("by the fire, slow");
    check(click(popup(), "Add"), "two added at once");
    // Its chips: the author's one last or first; the cross of the author's hides it.
    check(says("By the fire") || says("by the fire"), "they show at once");
    shut();
    auto tagsOf = [&](const char* folder) {
        std::string out;
        for (const auto& e : libraryCatalogue().entries())
            if (e.key == keyOf(folder))
                for (const auto& t : e.words)
                    if (t.from & (tags::own | tags::author)) out += (t.hidden ? "-" : "") + t.word.label + ";";
        return out;
    };
    check(tagsOf("a").find("fire") != std::string::npos && tagsOf("a").find("Slow") != std::string::npos, "and are the pack's for this player");
    // Hide the author's: find its chip by trying each cross in turn on a copy of what is kept.
    const auto before = kept;
    bool hidden = false;
    for (int i = 0; i < 8 && !hidden; ++i) {
        kept = before;
        shelfChanged(keyOf("a"));
        if (!click(play(), "tags") || !popup()) break;
        click(popup(), in(in(in(popup()->ID, i), "tag"), "cross"));
        shut();
        hidden = tagsOf("a").find("-Dance") != std::string::npos;
    }
    check(hidden, "the author's tag hidden for this player");
    check(silent("Tags: Dance") && says("fire"), "is not shown under its name");
    check(click(play(), "tags") && says("Hidden by you"), "but is there to show again");
    for (int i = 0; i < 12 && tagsOf("a").find("-Dance") != std::string::npos; ++i) click(popup(), in(in(in(popup()->ID, i), "hidden"), "label"));
    shut();
    check(tagsOf("a").find("-Dance") == std::string::npos && tagsOf("a").find("Dance") != std::string::npos, "and shown again");

    // Several at once. The chosen pack is taken along only when it is in the list.
    s.choose(at("a"));
    auto& io = ImGui::GetIO();
    check(click(play(), "##search"), "searched");
    type("tavern");
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    check(click("b") && click("c"), "two marked");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(2);
    check(says("2 packs marked"), "two, not the chosen one the search has taken out of the list");
    check(menu("b", "Tags...") && popup() != nullptr, "tags for both");
    type("by the lake");
    check(click(popup(), "Add"), "added");
    shut();
    check(tagsOf("b").find("by the lake") != tagsOf("b").npos && tagsOf("c").find("by the lake") != tagsOf("c").npos && tagsOf("a").find("by the lake") == tagsOf("a").npos, "to those two and no other");
    unsearch();
    check(listed(everyName).size() == 5 && says("2 packs marked"), "still marked in the whole list");
    click(play(), "##search");
    type("ember");
    check(silent("packs marked"), "marks are let go of when the list no longer shows them");
    unsearch();
    check(silent("packs marked"), "for good");
    check(packFiles() == files, "no pack was written to");
    keptFile().frame();
    check(fs::exists(base / L"Library.json"), "it is all in Library.json");
}

void titleLine() {
    part("The line with the chosen pack's name");
    auto& s = studio();
    const auto files = packFiles();
    s.choose(at("d"));  // with no tags but those F.A.P.S works out
    frames(3);
    check(heading == oneLine, "one line, whatever is on it: the Play button stands no lower for it");
    check(says("Dawn") && silent("Tags:"), "with the name on it");
    check(click(play(), "favourite") && entry("d").favourite, "the star makes the pack a favourite");
    check(click(play(), "favourite") && !entry("d").favourite, "and takes it back");
    s.draft.name = "A very long name for a pack, longer than the window is wide, of a dance by the lake at night";
    check(says("A very long name for a pack") && silent("of a dance by the lake at night") && over(play(), in(play()->ID, "tags")), "a long name leaves room for them");
    check(heading == oneLine, "on its one line still");
    s.draft.name = "Dawn";
    rest();
    check(packFiles() == files, "no pack was written to");
}

// "N of M packs" is of the tab that is open; a folder counts what is in the folders inside it too.
void counts() {
    part("What is counted");
    auto& s = studio();
    make({"m", "Moon", 8.f, {"dance"}, {role("Solo part")}, "Someone", "MMD"});
    s.refresh();
    s.choose({});
    filed.folders.push_back("Evening/Late");
    filed.packs[keyOf("m")] = "Evening/Late";
    frames(3);
    check(says("Evening (3)") && says("Late (1)"), "a folder counts the packs in the folders inside it");
    check(click(play(), "Filters##browse") && click(popup(), "##findTag"), "a tag looked for");
    type("dance");
    auto* w = window("/tags_");
    check(w && click(w, in(in(w->ID, 1), "##tag")), "and asked for");
    shut();
    check(says("3 of 6 packs"), "all the packs there are, under All");
    check(click(play(), in(in(play()->ID, "##kinds"), "###MMD")) && says("1 of 1 pack in MMD"), "and one kind's, under its tab");
    check(click(play(), in(in(play()->ID, "##kinds"), "###All")) && click(play(), "Clear##chips"), "back to all of them");
    filed.packs.erase(keyOf("m"));
    folders::remove(filed, "Evening/Late");
    filedFile().save();
    fs::remove_all(at("m"));
    s.refresh();
    frames(3);
}

void folderWork() {
    part("Folders");
    auto& s = studio();
    const auto files = packFiles();
    check(click(play(), in(in(play()->ID, "##kinds"), "+##newfolder")), "the + after the tabs");
    type("Evening");
    check(popup() && click(popup(), "Make it") && filed.folders == std::vector<std::string>{"Evening"}, "makes a folder");
    // Two marked packs dragged into it together.
    auto& io = ImGui::GetIO();
    s.choose({});
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    check(click("b") && click("d"), "two marked");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(2);
    check(over(list(), row("d")), "one of them taken hold of");
    io.AddMouseButtonEvent(0, true);
    frames(2);
    const auto title = std::string("Evening (0)##folder:Evening");
    bool there = false;
    const auto r = list()->InnerRect;
    for (float y = r.Min.y + 4.f; y < r.Max.y && !there; y += 6.f) {
        io.AddMousePosEvent(r.Min.x + 80.f, y);
        frames(2);
        there = GImGui->DragDropTargetId == in(list()->ID, title.c_str());
    }
    check(there, "and carried over the folder");
    io.AddMouseButtonEvent(0, false);
    frames(4);
    rest();
    check(filed.packs[keyOf("b")] == "Evening" && filed.packs[keyOf("d")] == "Evening" && filed.packs.size() == 2, "both go into it");
    check(says("Evening (2)"), "which counts them");
    check(click(play(), "Unmark") && silent("packs marked"), "and the marks are taken off");
    check(click(play(), "##search"), "searched");
    type("ember");
    check(silent("Evening ("), "a folder with nothing found in it is not shown");
    unsearch();
    // The question answered from the keyboard.
    check(click(play(), in(in(play()->ID, "##kinds"), "+##newfolder")), "another");
    type("Later");
    key(ImGuiKey_Enter);
    rest();
    check(filed.folders == std::vector<std::string>{"Evening", "Later"} && !popup(), "Enter makes it");
    folders::remove(filed, "Later");
    filedFile().save();
    check(packFiles() == files, "no pack was written to");
}

void casting() {
    part("The cast");
    auto& s = studio();
    people();
    const auto files = packFiles();
    s.choose({});
    s.choose(at("c"));
    check(castIs({1, 2}), "the player and a woman, as the pack asks");
    check(says("Who may take it: a woman only."), "the rule in words");
    const auto who = in(in(play()->ID, 1), "##who");
    check(click(play(), who) && says("This part is for a woman only."), "the list says why some may not");
    check(silent("Little one"), "somebody the game says is not grown is not in it at all");
    const auto choose = [&](const char* text, std::uintptr_t actor) { return popup() && says(text) && click(popup(), ("###" + std::to_string(actor)).c_str()); };
    choose("Smith (4 m)", 3);
    check(castIs({1, 2}), "a man cannot be chosen");
    shut();
    check(click(play(), who) && choose("Weaver (6 m)", 4) && castIs({1, 4}) && s.picked[1] && onStage == std::vector<std::uintptr_t>{1, 4}, "another woman can");

    // Of somebody far off the game is asked only now that they may be chosen, and has its answer at once.
    check(over(play(), who), "the list pointed at");
    s.fillCast();
    press();
    check(says("Far guard (30 m)") && silent("not seen yet"), "and opened: nobody in it waits to be looked at");
    shut();

    // Somebody taken out of one part for another, as the list lets a player do: never in two at once.
    s.choose({});
    s.choose(at("a"));
    check(castIs({1, 2}) && click(play(), who) && choose("Player (Kliff)", 1), "the player chosen for the second part");
    check(castIs({0, 1}) && !s.picked[0], "leaves the first");
    s.fillCast();
    check(castIs({2, 1}), "and somebody else has it");

    // The open list stays as it is while people walk about.
    check(click(play(), who), "a list opened");
    const auto placeOf = [&](const char* name) { return words().find(name); };
    check(placeOf("Baker (2 m)") < placeOf("Smith (4 m)"), "who is nearer comes first");
    const auto standing = s.nearby;
    std::swap(s.nearby[1], s.nearby[2]);
    s.nearby[2].distance = 9.f;
    s.fillCast();
    check(placeOf("Baker (9 m)") != std::string::npos && placeOf("Baker (9 m)") < placeOf("Smith (4 m)"), "and keeps their place under the pointer when somebody passes them");
    // The game drops somebody from its lists for a moment: nobody else's row moves up under the pointer, and the row left is no choice.
    const auto whole = s.nearby;
    const auto smith = placeOf("Smith (4 m)"), weaver = placeOf("Weaver (6 m)");
    const auto casted = s.cast;
    s.nearby.erase(std::remove_if(s.nearby.begin(), s.nearby.end(), [](const Character& c) { return c.actor == 3; }), s.nearby.end());
    s.fillCast();
    frames(2);
    check(smith != std::string::npos && placeOf("Smith (4 m)") == smith && placeOf("Weaver (6 m)") == weaver, "somebody gone for a moment keeps their row, and so does everyone under them");
    click(popup(), "###3");
    check(popup() && s.cast == casted, "which cannot be clicked meanwhile");
    s.nearby = whole;
    s.fillCast();
    frames(2);
    check(placeOf("Smith (4 m)") == smith && placeOf("Weaver (6 m)") == weaver, "and has it still when they are back");
    shut();
    s.nearby = standing;

    // Chosen, and gone before the window has looked round again.
    s.choose({});
    s.choose(at("a"));
    check(click(play(), who) && choose("Smith (4 m)", 3) && s.castKey[1] == 33, "the smith chosen");
    s.nearby.erase(s.nearby.begin() + 2);
    s.fillCast();
    check(s.cast[1] == 0 && says("Waiting for Smith"), "it is him the part waits for, not whoever had it before");
    people();
    s.choose({});
    s.choose(at("c"));
    check(click(play(), who) && choose("Weaver (6 m)", 4) && castIs({1, 4}), "the weaver again");

    // Fill in: nobody within a few metres for a part, so it is asked of those farther off, once, by the player.
    s.nearby.erase(s.nearby.begin() + 1, s.nearby.begin() + 4);
    s.choose({});
    s.choose(at("a"));
    check(castIs({1, 0}), "nobody close by for the second part");
    check(click(play(), "Fill in") && castIs({1, 6}) && s.picked[1] && s.castKey[1] == 66 && onStage == std::vector<std::uintptr_t>{1, 6}, "Fill in finds somebody 30 m away");
    s.fillCast();
    check(castIs({1, 6}), "who keeps the part");
    s.choose({});
    s.choose(at("c"));
    check(castIs({1, 0}) && silent("Nobody else near") && click(play(), "Fill in") && castIs({1, 0}) && says("Nobody near can take this part: it is for a woman only."), "a woman's part stays open with no woman near, and that is said");
    s.nearby.pop_back();
    s.choose({});
    s.choose(at("a"));
    check(castIs({1, 0}) && silent("Nobody else near") && click(play(), "Fill in") && castIs({1, 0}) && says("Nobody else near can take this part."), "with only a child about, nobody has it, and that is said too");
    people();
    s.choose({});
    s.choose(at("c"));
    check(click(play(), who) && choose("Weaver (6 m)", 4) && castIs({1, 4}), "the weaver once more");
    // Fill in with nobody for the part of somebody who has gone: it goes on waiting for them, by their name.
    s.nearby.erase(s.nearby.begin() + 1, s.nearby.end());
    s.fillCast();
    check(castIs({1, 0}) && says("Waiting for Weaver") && click(play(), "Fill in") && castIs({1, 0}) && says("Waiting for Weaver"), "a part that waits for somebody still does after Fill in");
    people();
    s.fillCast();
    check(castIs({1, 4}), "and is theirs when they are back");
    // What was done is said for a while; what went wrong until something else is.
    const auto shownFor = [&](double seconds) { for (double t = 0.; t < seconds; t += .05) s.ageMessage(.05); };
    s.say("Copied 1 block.");
    s.ageMessage(900.);
    check(!s.message.empty(), "a note made while the windows were away is there to read");
    shownFor(14.);
    const bool still = !s.message.empty();
    shownFor(4.);
    check(still && s.message.empty(), "a note goes once it has been read");
    s.say("That did not work.", true);
    shownFor(90.);
    check(!s.message.empty(), "one of something wrong stays");
    s.say("Imported. Left out: 2 clips.");
    s.messageKept = true;
    shownFor(90.);
    const bool kept = !s.message.empty();
    s.say("Copied 1 block.");
    shownFor(20.);
    check(kept && s.message.empty(), "and what an import has to say, until something else is said");
    s.message.clear();

    // The player's own rule, on somebody else's pack.
    check(click(play(), "Who may take part") && popup(), "who may take part");
    const auto rules = [&](int part, const char* what) { return in(in(popup()->ID, part), what); };
    check(::choose(popup(), rules(1, "##sex"), "Men only", 1), "the second part for men only");
    check(s.cast[1] == 3 && !s.picked[1], "the woman chosen by hand gives it up to a man near");
    check(s.message.find("Weaver no longer has the part \"Partner\".") != std::string::npos, "and the player is told");
    check(click(popup(), rules(1, "Back to the author's")) && s.cast[1] == 2, "back to the author's rule, and a woman has it again");
    shut();
    check(packFiles() == files, "the pack was not written to");

    // Somebody by name.
    people();
    s.choose({});
    s.choose(at("a"));
    check(click(play(), "Who may take part") && ::choose(popup(), rules(1, "##whom"), "People I choose", 3), "people I choose");
    check(castIs({1, 2}), "nobody is kept out before anybody is chosen");
    auto* names = window("/people_");
    check(names && click(names, in(in(names->ID, 3), "###one")) && s.cast[1] == 4, "the weaver ticked, and she has the part");
    check(::choose(popup(), rules(1, "##whom"), "The player only", 1), "the player only");
    check(castIs({2, 1}), "gives it to the player, and the part they leave to who is nearest");
    check(click(popup(), rules(1, "Back to the author's")) && castIs({2, 1}), "back to the author's rule, by which they may all stay");
    shut();
    check(packFiles() == files, "still nothing written");

    s.choose(at("e"));
    check(click(play(), "Who may take part") && says("The pack's author has locked this."), "a part its author locked");
    check(!over(popup(), rules(0, "##sex")) && over(popup(), rules(1, "##sex")), "cannot be changed, and the one beside it can");
    shut();
    check(packFiles() == files, "still nothing written");

    // Mid-scene nobody is taken out of a part, whatever its rule becomes.
    s.choose(at("a"));
    const auto held = s.cast;
    s.scene.open = true;
    check(click(play(), "Who may take part") && ::choose(popup(), rules(1, "##sex"), "Men only", 1), "a rule set while a scene is open");
    s.fillCast();
    check(s.cast == held, "changes nobody in it");
    // Moved to their mark, somebody can be out of the game's lists for a moment: their name stays in the box.
    const auto everyone = s.nearby;
    s.nearby.erase(std::remove_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == held[1]; }), s.nearby.end());
    s.fillCast();
    check(s.cast == held && says("Partner { Baker }"), "nor does one lose their name while the game moves them");
    s.nearby = everyone;
    s.scene.open = false;
    s.fillCast();
    check(s.cast[1] == 3, "until it has ended");
    check(click(popup(), rules(1, "Back to the author's")), "taken back");
    shut();
    check(packFiles() == files, "still nothing written");
}

// Two who are called the same are told apart wherever one of them is named.
void sameNames() {
    part("Two of one name");
    auto& s = studio();
    const auto files = packFiles();
    people();
    s.nearby.insert(s.nearby.begin() + 2, {{8, 88, "Guard", "NHM_Guard_A", 3.f, false}, {9, 99, "guard", "NHM_Guard_B", 5.f, false}});
    lettersFor.clear();
    s.choose({});
    s.choose(at("a"));
    check(std::all_of(s.nearby.begin(), s.nearby.end(), [](const Character& c) { return lettersFor.count(c.name) != 0; }), "the fonts are asked for the letters of every name near");
    const auto rules = [&](int part, const char* what) { return in(in(popup()->ID, part), what); };
    check(click(play(), "Who may take part") && ::choose(popup(), rules(1, "##whom"), "People I choose", 3), "people I choose");
    check(says("Guard (3 m, NHM_Guard_A)") && says("guard (5 m, NHM_Guard_B)"), "how far off they are, and the game's own name for each");
    check(says("Baker (2 m)") && silent("NHW_Baker"), "which somebody with a name of their own does without");
    auto* names = window("/people_");
    check(names && click(names, in(in(names->ID, 3), "###one")) && s.cast[1] == 9, "one of them ticked, and he has the part");
    shut();
    check(says("Who may take it: guard (NHM_Guard_B) only."), "the rule says which");
    const auto parts = cast::partsFor(cast::partsOf(s.draft), keyOf("a"), kept, cast::From::unknown);
    check(parts[1].rule.people.size() == 1 && parts[1].rule.people[0].name == "guard" && parts[1].rule.people[0].id == "NHM_Guard_B", "and what is kept is his name, as it was");
    check(click(play(), "Who may take part") && click(popup(), rules(1, "Back to the author's")), "taken back");
    shut();
    check(packFiles() == files, "no pack was written to");
    people();
}

// Somebody the game has not drawn yet is not measured, and their id does not always say that they are a child.
void notMeasured() {
    part("Nobody has a part before the game has said that they are grown");
    auto& s = studio();
    const auto player = s.nearby[0], baker = s.nearby[1];
    const auto stranger = [](std::uintptr_t actor) { return Character{actor, static_cast<std::uint32_t>(actor * 10), "Stranger", "NHM_Stranger", 1.f, false}; };
    const auto stand = [&](std::vector<Character> all) {
        s.nearby = std::move(all);
        s.choose({});
        s.choose(at("a"));
    };
    const auto who = in(in(play()->ID, 1), "##who");
    grown[18] = grown[28] = grown[38] = grown[48] = grown[58] = -1;
    stand({player, stranger(18), baker});
    check(castIs({1, 0}), "the part they would have is kept for them while they are being measured");
    check(silent("not been in view"), "without a word: it takes a frame or two");
    grown[18] = 1;
    Sleep(60);
    frames(2);
    check(castIs({1, 18}), "and theirs as soon as they have been");
    stand({player, stranger(28), baker});
    Sleep(60);
    frames(2);
    check(castIs({1, 0}), "somebody else, whom the game does not draw");
    Sleep(1600);
    frames(3);
    check(castIs({1, 2}), "is passed over in a while for whoever comes next");
    check(click(play(), who) && says("Stranger (1 m, not seen yet)"), "in the list it says why");
    click(popup(), "###28");
    check(castIs({1, 2}) && !s.picked[1], "and they cannot be chosen");
    shut();
    s.nearby = {player, stranger(28)};
    s.fillCast();
    s.castKey[1] = 0;
    s.fillCast();
    check(castIs({1, 0}) && says("has not been in view yet. Turn the camera to them."), "with nobody else near the part says what it wants");
    grown[28] = 0;
    Sleep(60);
    frames(3);
    check(castIs({1, 0}) && silent("in view yet"), "seen, and too small to be an adult: never cast");
    check(click(play(), who) && silent("Stranger"), "nor listed any more");
    shut();
    // Switched to and back, before the list of who is near has caught up: a companion is no child for having been played.
    playing = 68;
    stand({player, stranger(68)});
    Sleep(60);
    frames(3);
    check(askedOf[68] > 0 && castIs({1, 0}), "whoever is played by now is not given another part");
    playing = 1;
    Sleep(60);
    frames(3);
    check(castIs({1, 68}), "and played no longer, they can be cast at once");
    // The scene key, with every window closed: the first time anybody near is looked at.
    s.playOpen = false;
    stand({player, stranger(38)});
    int before = plays;
    s.play();
    check(plays == before && castIs({1, 0}), "a play waits for them");
    grown[38] = 1;
    Sleep(60);
    frames(2);
    check(plays == before + 1 && castIs({1, 38}), "and starts with them in their part, once");
    frames(5);
    check(plays == before + 1, "and not again");
    stand({player, stranger(48)});
    before = plays;
    s.play();
    Sleep(320);
    frames(2);
    check(plays == before + 1 && castIs({1, 0}), "it does not wait long, and starts without them");
    stand({player, stranger(58)});
    before = plays;
    s.play();
    s.choose(at("b"));
    Sleep(320);
    frames(3);
    check(plays == before, "nor starts another pack chosen meanwhile");
    s.playOpen = true;
    people();
}

// People of a later update, on skeletons of their own.
void newPeople() {
    part("Peoples nobody has heard of");
    auto& s = studio();
    const auto player = s.nearby[0];
    const auto who = in(in(play()->ID, 1), "##who");
    const auto stand = [&](const char* name, const char* id, const char* model) {
        s.nearby = {player, {70, 700, name, id, 3.f, false}};
        models[70] = model;
        s.choose({});
        s.choose(at("c"));  // its second part is a woman's only
    };
    stand("Brenna", "NPDW_Citizen_1", "character/model/1_pc/20_ppdw/ppdw_01.pab");
    check(castIs({1, 70}), "a woman on a skeleton of her own has a woman's part");
    stand("Brenna", "NPDW_Citizen_1", "");
    check(castIs({1, 70}), "by her id, before she has been seen");
    stand("Brenn", "NPDM_Citizen_1", "character/model/1_pc/19_ppdm/ppdm_01.pab");
    check(castIs({1, 0}) && click(play(), who) && says("This part is for a woman only."), "and a man has not");
    shut();
    // One whose skeleton and id both keep it to themselves.
    stand("Nysa", "Mon_Lamia_1", "character/model/2_mon/cd_m0071_00_lamia/cd_m0071_00_lamia.pab");
    check(castIs({1, 0}) && says("F.A.P.S can't tell whether Nysa is a man or a woman. Choose them from the list, then set Plays in their Body panel."), "of somebody of whom nothing says it, the part says what to do");
    check(silent("has not been in view yet"), "and not that they are to be looked at");
    check(click(play(), who) && says("Nysa (3 m)") && click(popup(), "###70") && castIs({1, 70}) && s.picked[1], "they can be chosen by hand");
    shut();
    s.fillCast();
    check(castIs({1, 70}), "and keep the part");
    playsAs["Mon_Lamia_1"] = "female";
    s.choose({});
    s.choose(at("c"));
    check(castIs({1, 70}), "with Plays set they have it by themselves");
    playsAs["Mon_Lamia_1"] = "male";
    s.fillCast();
    check(castIs({1, 0}), "or have it no more");
    playsAs.clear();

    // The list of builds has those the game has, and one a rule names though the game has it not.
    s.choose({});
    s.choose(at("a"));
    cast::alsoBodies({"ppdm"});
    auto rule = RoleRule{};
    rule.bodies = {"zzz"};
    std::string why;
    check(cast::setRule(s.draft, keyOf("a"), kept, cast::From::elsewhere, 1, rule, why) == cast::Kept::onShelf, "a rule for a build this game has not");
    s.choose({});
    s.choose(at("a"));
    check(says("Who may take it: only someone with a build this version does not know."), "is told as one");
    check(click(play(), "Who may take part") && says("A build this version does not know"), "and stands in its list, not Any build");
    const auto* rules = popup();
    check(rules && click(popup(), in(in(rules->ID, 1), "##builds")) && says("The build ppdm") && says("A harpy's build"), "the list has the game's others after those with a name");
    check(click(popup(), "###ppdm") && click(popup(), "###zzz"), "each to be ticked, and the strange one to be taken off");
    shut();
    const auto now = cast::partsFor(cast::partsOf(s.draft), keyOf("a"), kept, cast::From::elsewhere);
    check(now[1].rule.bodies == std::vector<std::string>{"ppdm"}, "and that is the rule then");
    cast::resetRule(s.draft, keyOf("a"), kept, 1);
    cast::alsoBodies({});
    people();
}

void children() {
    part("Children are never cast");
    auto& s = studio();
    people();
    s.choose({});
    s.choose(at("d"));
    check(castIs({1, 2, 3}), "three grown people have the three parts");
    s.nearby = {s.nearby[0], s.nearby[4], {7, 77, "Stable boy", "NHM_Child_Stable", 3.f, false}, s.nearby[1]};
    grown[7] = 1;  // whatever the measuring says
    s.choose({});
    s.choose(at("d"));
    check(castIs({1, 2, 0}), "with two children and one other, a part stays open");
    check(click(play(), in(in(play()->ID, 2), "##who")) && silent("Little one") && silent("Stable boy"), "neither is in its list");
    shut();
    s.cast[2] = 7;  // even were one put there
    s.picked[2] = true;
    s.fillCast();
    check(s.cast[2] == 0 && !s.picked[2], "one put there is taken out again");
    check(cast::savedOf(kept, keyOf("d")).empty(), "and nothing of it is kept");
    people();
}

void savedCasts() {
    part("Saved casts");
    auto& s = studio();
    const auto files = packFiles();
    s.choose({});
    s.choose(at("a"));
    check(click(play(), in(in(play()->ID, 1), "##who")) && click(popup(), "###3") && castIs({1, 3}), "the smith chosen");
    check(click(play(), "Saved casts") && click(popup(), "##castname"), "a name for them");
    type("At the forge");
    check(click(popup(), "Save") && cast::savedOf(kept, keyOf("a")).size() == 1, "saved");
    shut();
    s.choose({});
    s.choose(at("a"));
    check(castIs({1, 2}), "another day it is filled as always");
    const auto line = [&](const char* name, int at = 0) {
        auto* w = window("/casts_");
        return w && click(w, in(in(w->ID, at), name));
    };
    check(click(play(), "Saved casts") && line("##cast") && castIs({1, 3}) && s.picked[1], "a click puts the smith back");
    shut();
    // He is not near.
    const auto all = s.nearby;
    s.nearby.erase(s.nearby.begin() + 2);
    s.choose({});
    s.choose(at("a"));
    check(click(play(), "Saved casts") && line("##cast"), "with the smith away");
    shut();
    check(s.cast[1] == 0 && s.picked[1] && says("Waiting for Smith"), "the part waits for him");
    s.nearby = all;
    s.fillCast();
    check(s.cast[1] == 3, "and he takes it when he comes");

    // Somebody else has his number now, as after an update of the game.
    const Character player = all[0], bandit{13, 33, "Bandit", "NHM_Bandit", 3.f, false};
    s.nearby = {player, bandit};
    s.choose({});
    s.choose(at("a"));
    check(click(play(), "Saved casts") && line("##cast"), "loaded with a stranger near who has the smith's old number");
    shut();
    s.fillCast();
    check(castIs({1, 0}) && says("Waiting for Smith") && says("Smith is not near."), "who does not get the part");
    s.nearby = {player, bandit, {14, 34, "Smith", "NHM_Smith", 4.f, false}};
    s.fillCast();
    check(castIs({1, 14}), "the smith does when he comes, whatever his number is now");
    // Near, and not measured yet.
    grown[15] = -1;
    s.nearby = {player, {15, 33, "Smith", "NHM_Smith", 4.f, false}};
    s.choose({});
    s.choose(at("a"));
    check(click(play(), "Saved casts") && line("##cast") && castIs({1, 0}), "loaded with the smith near, but out of view");
    shut();
    check(says("Smith is near, but has not been in view yet."), "the part says so");
    check(click(play(), "Saved casts") && click(popup(), "##castname"), "saved again as it stands");
    type("Forge too");
    check(click(popup(), "Save") && cast::savedOf(kept, keyOf("a")).size() == 2 && cast::savedOf(kept, keyOf("a"))[1].seats[1].person.id == "NHM_Smith", "whoever is waited for is in it");
    shut();
    grown[15] = 1;
    Sleep(60);
    frames(2);
    check(castIs({1, 15}), "and he has his part once he is seen");
    grown.erase(15);

    // What cannot be saved, and names of every sort. On a screen where the popup only just fits as it is opened.
    check(click(play(), "Saved casts"), "the saved casts again");
    ImGui::GetIO().DisplaySize.y = popup()->Rect().Max.y + 4.f;
    shut();
    check(click(play(), "Saved casts") && click(popup(), "Save") && says("A cast needs a name.") && silent("is saved"), "a cast without a name is not said to be saved");
    const auto save = [&](const char* name) {
        const bool did = click(popup(), "##castname");
        type(name);
        return did && click(popup(), "Save");
    };
    check(save("\xd0\x9d\xd0\xbe\xd1\x87\xd1\x8c") && silent("in place of") && save("\xd0\x9d\xd0\x9e\xd0\xa7\xd0\xac") && says("in place of the one before") && cast::savedOf(kept, keyOf("a")).size() == 3,
          "a name that differs in capitals alone is the same one, in any alphabet, and it is said");
    check(popup()->Rect().Max.y <= ImGui::GetIO().DisplaySize.y, "however much is in it, it is on the screen");
    check(save("One ##2 100%s") && says("One ##2 100%s Save who"), "a name is shown whole, whatever is in it");
    shut();
    ImGui::GetIO().DisplaySize.y = 1080.f;
    for (const auto& one : cast::savedOf(kept, keyOf("a"))) if (one.name != "At the forge") cast::forget(kept, keyOf("a"), one.name);
    shelfChanged(keyOf("a"));

    // Two of one name, in parts that are called the same.
    make({"g", "Guards", 8.f, {}, {role("Dancer"), role("Dancer"), role("Dancer")}});
    s.refresh();
    const Character one{8, 88, "Guard", "NHM_Guard_A", 3.f, false}, other{9, 99, "Guard", "NHM_Guard_B", 5.f, false};
    s.nearby = {player, one, other};
    s.choose({});
    s.choose(at("g"));
    check(castIs({1, 8, 9}) && click(play(), "Saved casts") && click(popup(), "##castname"), "two guards");
    type("Two guards");
    check(click(popup(), "Save"), "saved");
    shut();
    s.nearby = {player};
    s.choose({});
    s.choose(at("g"));
    check(click(play(), "Saved casts") && line("##cast"), "loaded with both away");
    shut();
    check(s.castKey == std::vector<std::uint32_t>{1, 88, 99}, "each part waits for its own");
    s.nearby = {player, other, one};
    s.fillCast();
    check(castIs({1, 8, 9}), "and each is in his own when they are back");
    cast::forget(kept, keyOf("g"), "Two guards");
    // And in a pack whose parts have changed places since.
    cast::Saved moved{"Moved", {{0, "Partner", cast::Seat::Who::person, {99, "NHM_Guard_B", "Guard"}}, {1, "Lead", cast::Seat::Who::person, {88, "NHM_Guard_A", "Guard"}}}};
    check(cast::save(kept, keyOf("a"), moved), "a cast from before a pack's parts were moved about");
    s.nearby = {player};
    s.choose({});
    s.choose(at("a"));
    check(click(play(), "Saved casts") && line("##cast", 1) && s.castKey == std::vector<std::uint32_t>{88, 99}, "goes by the parts' names");
    shut();
    cast::forget(kept, keyOf("a"), "Moved");
    shelfChanged(keyOf("a"));
    fs::remove_all(at("g"));
    s.choose({});
    s.refresh();
    s.nearby = all;
    s.choose(at("a"));
    check(packFiles() == files, "no pack was written to");

    check(click(play(), "Saved casts") && line("Rename"), "renamed");
    auto* w = window("/casts_");
    check(w && click(w, in(in(w->ID, 0), "##rename")), "in place");
    key(ImGuiKey_End);
    for (int i = 0; i < 14; ++i) key(ImGuiKey_Backspace);
    type("Forge");
    key(ImGuiKey_Enter);
    check(cast::savedOf(kept, keyOf("a")).size() == 1 && cast::savedOf(kept, keyOf("a"))[0].name == "Forge", "to the name typed");
    rest();
    check(line("Remove") && cast::savedOf(kept, keyOf("a")).empty(), "and removed");
    shut();
    check(packFiles() == files, "no pack was written to");
}

void mine() {
    part("This pack is mine");
    auto& s = studio();
    auto files = packFiles();
    s.choose(at("a"));
    const auto rules = [&](int part, const char* what) { return in(in(popup()->ID, part), what); };
    check(click(play(), "Who may take part") && choose(popup(), rules(1, "##sex"), "Women only", 2), "a rule on a pack nobody has said is theirs");
    shut();
    check(packFiles() == files, "stays out of the pack");
    check(click(play(), "Who may take part") && click(popup(), "This pack is mine") && packFrom(at("a")) != cast::From::player, "saying it is theirs beside the rules asks first");
    rest();
    check(popup() && click(popup(), "Cancel") && packFrom(at("a")) != cast::From::player && packFiles() == files, "and a no is a no");
    shut();
    check(menu("a", "This pack is mine") && popup() && click(popup(), "It is mine"), "said to be theirs");
    const auto after = packFiles();
    std::vector<std::string> changed;
    for (const auto& [file, text] : after) if (files[file] != text) changed.push_back(file);
    check(after.size() == files.size() && changed == std::vector<std::string>{(at("a") / L"pack.json").u8string()}, "the rule goes into that pack, and nothing into any other");
    Pack was, is;
    std::string why;
    fs::create_directories(base / L"was");
    writeFile(base / L"was" / L"pack.json", files[(at("a") / L"pack.json").u8string()]);
    check(loadPack(base / L"was", was, why) && loadPack(at("a"), is, why) && is.roles[1].rule.sex == "female", "as the author's rule");
    is.roles[1].rule = {};
    check(packText(is) == packText(was), "and nothing else in it is changed");
    check(!shelf::has(kept, keyOf("a"), "cast.rules"), "off the shelf, now that it is in the pack");
    files = after;
    check(click(play(), "Who may take part") && click(popup(), rules(1, "Locked for whoever installs it")), "locked for those it is given to");
    shut();
    check(loadPack(at("a"), is, why) && is.roles[1].rule.locked, "in the pack");
    // Two at once.
    files = packFiles();
    auto& io = ImGui::GetIO();
    s.choose({});
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    check(click("c") && click("e"), "two marked");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frames(2);
    check(menu("c", "These packs are mine") && popup() && click(popup(), "They are mine"), "said to be theirs together");
    // A name signed on a pack that is theirs speaks for the others signed with it (core/cast.h); not for these two's.
    check(packFrom(at("c")) == cast::From::player && packFrom(at("e")) == cast::From::player && packFrom(at("d")) != cast::From::player, "those two are");
    check(packFiles() == files, "with no rules of the player's, nothing is written into them");
    click(list(), row("e"));
    check(menu("e", "This pack is mine") && packFrom(at("e")) != cast::From::player, "and one is not after all");
}

void marks() {
    part("When it came and when it was played");
    auto& s = studio();
    const auto now = static_cast<std::int64_t>(time(nullptr));
    s.choose(at("b"));
    s.scene.open = true;
    s.scene.serial = 7;
    s.scene.packId = keyOf("b");
    frames(3);
    check(entry("b").plays == 0, "a scene opened to look through is not played");
    s.scene.playing = true;
    s.scene.flags.byPlayer = false;
    frames(3);
    check(entry("b").plays == 0, "nor is one another mod plays");
    s.scene.serial = 8;
    s.scene.flags.byPlayer = true;
    frames(30);
    s.scene.playing = false;
    frames(3);
    s.scene.playing = true;
    frames(3);
    check(entry("b").plays == 1 && entry("b").played >= now, "the player's own is, once, however often it is paused");
    s.scene = {};
    s.scene.open = false;
    const auto come = [&](const char* folder, Arrival how) {
        make({folder, folder, 8.f, {}, {role("One")}, ""});  // as an import leaves it: signed by nobody
        library::Result result;
        result.folder = at(folder);
        std::string why;
        loadPack(result.folder, result.pack, why);
        libraryArrived(result, how);
        s.refresh();
        frames(2);
    };
    come("new one", Arrival::made);
    check(packFrom(at("new one")) == cast::From::player && entry("new one").added >= now, "an import is the player's, and came now");
    come("got one", Arrival::installed);
    check(packFrom(at("got one")) == cast::From::elsewhere && entry("got one").added >= now, "an installed one is somebody else's");
    come("some one", Arrival::unsure);
    check(packFrom(at("some one")) == cast::From::unknown && entry("some one").added >= now, "one that nobody can say of is left open");
    make({"found one", "found one", 8.f, {}, {role("One")}, ""});
    s.refresh();
    frames(2);
    check(packFrom(at("found one")) == cast::From::unknown && entry("found one").added >= now, "so is one put into the folder by hand");
    for (const auto* folder : {"new one", "got one", "some one", "found one"}) fs::remove_all(at(folder));
    s.refresh();
    frames(2);
}

void blocked() {
    part("Library.json held by another program");
    auto& s = studio();
    keptFile().frame();
    const auto before = readFile(base / L"Library.json");
    const auto shelfBefore = shelf::write(kept);
    const HANDLE held = CreateFileW((base / L"Library.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    check(held != INVALID_HANDLE_VALUE, "held");
    check(menu("d", "Favourite"), "a favourite made meanwhile");
    check(shelf::write(kept) != shelfBefore, "holds in the window");
    s.choose(at("d"));
    check(says("Not saved yet: Library.json cannot be written."), "which says that it is not in the file yet");
    people();
    s.fillCast();
    check(click(play(), "Saved casts") && click(popup(), "##castname"), "a cast saved meanwhile");
    type("Meanwhile");
    check(click(popup(), "Save") && says("\"Meanwhile\" is saved. It holds until you close the game: Library.json cannot be written just now."), "is not said to be saved without that");
    shut();
    check(readFile(base / L"Library.json").empty() || readFile(base / L"Library.json") == before, "and is not in the file");
    CloseHandle(held);
    for (int i = 0; i < 400 && keptFile().unsaved(); ++i) {
        Sleep(20);
        keptFile().frame();
        frame();
    }
    check(!keptFile().unsaved() && readFile(base / L"Library.json") != before && readFile(base / L"Library.json") == shelf::write(kept), "and is written once the file is free");
    check(silent("Not saved yet"), "and no longer spoken of");
    s.choose({});
    s.message.clear();
}

// With nothing asked of any part, the cast is what fillParts gives, whoever is near and whoever was put where.
void likeBefore() {
    part("With no rules, as before");
    auto& s = studio();
    std::mt19937 random(42);
    const auto roll = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    s.choose({});
    const auto items = s.items;
    bool alike = true;
    int casts = 0;
    for (int i = 0; i < 20000 && alike; ++i) {
        library::Item item;
        item.folder = base / L"none";
        item.pack.id = "random";
        for (int r = 1 + roll(6); r; --r) item.pack.roles.push_back(role("Part", roll(3) == 0 ? "male" : roll(2) ? "female" : ""));
        s.items = {item};
        s.chosen = item.folder;
        s.draft = item.pack;
        s.nearby = {{1, 1, "Player", "Kliff", 0.f, true}};
        models = {{1, man}};
        grown.clear();
        for (int n = roll(8); n; --n) {
            const auto actor = static_cast<std::uintptr_t>(10 + n);
            s.nearby.push_back({actor, static_cast<std::uint32_t>(100 + n), "Somebody", roll(2) ? "NHM_Guard" : "NHW_Baker", static_cast<float>(roll(20)), false});
            if (roll(3)) models[actor] = roll(2) ? man : woman;
        }
        std::vector<int> seats(item.pack.roles.size(), -1);
        std::vector<bool> fixed(seats.size(), false);
        for (std::size_t r = 0; r < seats.size(); ++r) {
            const int who = roll(static_cast<int>(s.nearby.size()) * 2);
            if (who < static_cast<int>(s.nearby.size()) && std::find(seats.begin(), seats.end(), who) == seats.end()) {
                seats[r] = who;
                fixed[r] = roll(2) != 0;
            } else fixed[r] = roll(8) == 0;  // waiting for somebody
        }
        s.cast.assign(seats.size(), 0);
        for (std::size_t r = 0; r < seats.size(); ++r) if (seats[r] >= 0) s.cast[r] = s.nearby[static_cast<std::size_t>(seats[r])].actor;
        const auto offered = [](const Character& c) { return c.player || c.distance < 12.f; };
        const auto near_ = castPeople(offered);
        s.picked = fixed;
        s.castKey.assign(seats.size(), 0);
        s.castLostAt.assign(seats.size(), 0);
        auto today = seats;
        std::vector<Candidate> candidates;
        for (const auto& p : near_) candidates.push_back({p.sex, p.offered});
        fillParts(item.pack, candidates, today, fixed);
        auto stay = fixed;
        castFill(seats, stay, near_);
        alike = seats == today && stay == fixed;
        ++casts;
    }
    check(alike && casts == 20000, "20,000 random casts, the same as fillParts gives");
    s.items = items;
    s.chosen.clear();
    s.draft = {};
    s.cast.clear();
    s.picked.clear();
    libraryRead();
    people();
}

// The order without any filter against the comparison the list had before the panels, over names of every sort.
void orderLikeBefore() {
    part("The order, as before");
    auto& s = studio();
    const auto items = s.items;
    std::mt19937 random(7);
    static const char* const names[]{"Dance", "dance", "DANCE", "Dance 2", "_dance", "\xc3\x89lan", "\xc3\xa9lan", "\xe5\xa4\x9c", "zebra", "Zebra", "[x]", "a", "B"};
    s.items.clear();
    for (int i = 0; i < 400; ++i) {
        library::Item item;
        item.folder = base / L"Packs" / (std::wstring(random() % 2 ? L"p" : L"P") + std::to_wstring(random() % 1000) + (random() % 3 ? L"" : L"\x00e9") + std::to_wstring(i));
        item.pack.id = "o" + std::to_string(i);
        item.pack.name = names[random() % std::size(names)];
        s.items.push_back(item);
    }
    libraryRead();
    const auto rows = catalogue::arrange(libraryCatalogue().entries(), {}, {});
    std::vector<std::size_t> before(s.items.size());
    for (std::size_t i = 0; i < before.size(); ++i) before[i] = i;
    std::sort(before.begin(), before.end(), [&](std::size_t a, std::size_t b) {
        const int order = _stricmp(s.items[a].pack.name.c_str(), s.items[b].pack.name.c_str());
        return order ? order < 0 : s.items[a].folder.native() < s.items[b].folder.native();
    });
    check(rows == before, "400 packs with names alike but for capitals, accents and folders");
    s.items = items;
    libraryRead();
}

// ---- Another day -----------------------------------------------------------------------------------------

// The game started while another program has Library.json open: what comes and what is played meanwhile is not lost.
void heldAtStart() {
    part("Library.json held as the game starts");
    auto& s = studio();
    const HANDLE held = CreateFileW((base / L"Library.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    check(held != INVALID_HANDLE_VALUE, "held");
    s.refresh();
    s.choose(at("b"));
    frames(4);
    check(says("Your favourites and tags cannot be read just now"), "the window says that favourites and tags cannot be read");
    click(play(), "favourite");
    click(play(), "tags");
    check(!popup() && kept.packs.empty(), "and none can be changed");
    s.scene.open = s.scene.playing = true;
    s.scene.serial = 3;
    s.scene.packId = keyOf("b");
    s.scene.flags.byPlayer = true;
    frames(3);
    s.scene = {};
    make({"n", "Newcomer", 8.f, {}, {role("One")}, ""});
    library::Result result;
    result.folder = at("n");
    std::string why;
    loadPack(result.folder, result.pack, why);
    libraryArrived(result, Arrival::made);
    s.refresh();
    frames(3);
    check(kept.packs.empty(), "nothing is known yet");
    CloseHandle(held);
    for (int i = 0; i < 2000 && !shelfReady(); ++i) {
        keptFile().frame();
        frame();
    }
    frames(3);
    check(entry("b").plays == 2 && entry("d").favourite, "read at last: the scene played meanwhile is counted with the one before");
    check(entry("n").added > 0 && packFrom(at("n")) == cast::From::player, "and the pack that came is the player's, and came then");
    fs::remove_all(at("n"));
    s.choose({});
    s.refresh();
    s.message.clear();
    frames(3);
}

void again() {
    part("Another day");
    auto& s = studio();
    const auto files = packFiles();
    const auto shelfFile = readFile(base / L"Library.json");
    s.refresh();
    people();
    frames(4);
    check(listed(everyName) == std::vector<std::string>{"beacon", "Copper"} && says("2 of 5 packs"), "the filter is as it was left");
    check(click(play(), "Clear##chips") && listed(everyName) == std::vector<std::string>{"Dawn", "beacon", "Copper", "Amber", "ember"},
          "and so is the order, favourites first, with the one made while the file was held");
    check(says("Evening (2)"), "the folder and what is in it");
    check(packFrom(at("a")) == cast::From::player, "whose pack it is");
    s.choose(at("b"));
    check(says("Last played"), "when it was last played");
    check(readFile(base / L"Library.json") == shelfFile && packFiles() == files, "nothing is written by looking");
}
}

int wmain(int argc, wchar_t** argv) {
    base = config::folder() / L"FAPS";
    const bool second = argc > 1 && std::wcscmp(argv[1], L"again") == 0;
    if (!second) {
        std::error_code none;
        fs::remove_all(base, none);
        fs::create_directories(base / L"Packs");
        makeLibrary();
        config::write(L"Play", L"Sort", L"3");
    }
    start();
    lookedAt = [] { return words(); };
    if (second) {
        heldAtStart();
        again();
    }
    else {
        theList();
        filters();
        moreFilters();
        keeping();
        titleLine();
        folderWork();
        counts();
        casting();
        sameNames();
        notMeasured();
        newPeople();
        children();
        savedCasts();
        mine();
        marks();
        blocked();
        likeBefore();
        orderLikeBefore();
        // A filter left on for the next day.
        click(play(), "Filters##browse");
        click(popup(), "##findTag");
        type("tavern");
        if (auto* w = window("/tags_")) click(w, in(in(w->ID, 1), "##tag"));
        shut();
        for (int i = 0; i < 100 && (keptFile().unsaved() || filedFile().unsaved()); ++i) {
            Sleep(10);
            keptFile().frame();
            filedFile().frame();
        }
    }
    std::printf(failures ? "\n%d checks failed\n" : "\nall panel checks passed\n", failures);
    return failures ? 1 : 0;
}
