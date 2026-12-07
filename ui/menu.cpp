#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <ShObjIdl.h>
#include <wrl/client.h>

#include "menu.h"
#include "skin.h"
#include "studio.h"

#include "../core/mmd.h"
#include "../game/addresses.h"
#include "../game/camera.h"
#include "../game/compat.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/triggers.h"
#include "../game/objects.h"
#include "../game/wardrobe.h"
#include "../game/watch.h"
#include "../overlay/core/log.h"
#include "../overlay/core/state.h"
#include "../overlay/gui/menu.h"
#include "../overlay/hooks/input.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>

namespace faps::ui {
void applyRequests();
namespace {
std::filesystem::path binFolder;
constexpr int numpadEnter = 0x100 + VK_RETURN;
int menuKey = numpadEnter, playKey = VK_MULTIPLY, studioKey = VK_SUBTRACT, nextKey = VK_ADD, sceneKey = VK_DIVIDE;
bool hudShown = false;
bool keptPlay = true, keptStudio = false, keptSettings = false;  // open when everything was last put away
float displayScale = 1.f, userScale = 1.f, pendingScale = 0.f;
// While F.A.P.S is open the game gets no keys, mouse or controller (as made); off, the mouse turns its camera away from
// the windows.
bool blockInput = true;
// How far, in metres, the cast lists look for characters.
float castReach = 60.f;
bool holdPlayer = true, freeCamera = true;
// While a scene plays the windows fade to see-through, all but the play and pause buttons, to this share of themselves.
bool fadeWhilePlaying = true;
float fadeOpacity = .2f;
// A pack's MMD camera directs the free camera (off unless chosen); the game's vertical field of view, for its lens.
bool mmdCamera = false;
float gameFieldOfView = 45.f;
// A pack's placed shots direct the free camera; the seconds a director waits once the user leaves the camera still.
bool packShots = true;
float cameraTakeBack = 3.f;
// A pack's screen effects (and other mods') change the game's picture.
bool screenEffects = true;
bool performing = false;  // a scene is open: the player is held and the camera may fly
float audioOffset = 0.f, volume = 1.f;
bool partners = true;
bool panelHovered = false;
std::string search;
std::vector<std::filesystem::path> waitingFiles;  // Several files picked: together or apart?
std::future<std::vector<library::Result>> drops;

using skin::bad;
using skin::gold;
using skin::good;
using skin::quiet;

// Characters beyond Segoe UI's Latin, Greek and Cyrillic that names use, for the fonts to take from Windows' own.
std::mutex glyphLock;
std::vector<ImWchar> extraGlyphs;  // sorted
bool glyphsAdded = false;          // since the fonts were last built
bool hanFallback = false;          // Chinese characters the Japanese font lacks come from the Chinese one

bool ownGlyph(unsigned c) { return c < 0x180 || (c >= 0x370 && c < 0x500) || (c >= 0x2000 && c < 0x2070); }

// A font file read once and kept: it is merged into three fonts each time they are built.
const std::vector<char>* fontData(const std::string& path) {
    static std::map<std::string, std::vector<char>> loaded;
    auto it = loaded.find(path);
    if (it == loaded.end()) {
        std::ifstream in(path, std::ios::binary);
        it = loaded.emplace(path, std::vector<char>((std::istreambuf_iterator<char>(in)), {})).first;
    }
    return it->second.empty() ? nullptr : &it->second;
}

// [Settings], FAPS's own values: what a setting is when neither settings file has it.
int settingMade(const wchar_t* key) {
    static const std::pair<const wchar_t*, int> made[] = {{L"InterfaceSize", 100}, {L"Volume", 100}, {L"AudioOffset", 1000},
                                                         {L"Partners", 1},         {L"BlockGameInput", 1}, {L"CastReach", 60}, {L"HoldPlayer", 1}, {L"FreeCamera", 1},
                                                         {L"FadeWhilePlaying", 1}, {L"FadeOpacity", 20},
                                                         {L"MmdCamera", 0},        {L"GameFieldOfView", 45},
                                                         {L"PackShots", 1},        {L"CameraTakeBack", 3},
                                                         {L"ScreenEffects", 1}};
    for (const auto& [name, value] : made)
        if (std::wcscmp(name, key) == 0) return value;
    return 0;
}
// Read from FAPS\Settings.ini, then FAPS.ini; saved to Settings.ini, which DMM updates leave alone (config.h).
void saveSetting(const wchar_t* key, int value) { config::save(L"Settings", key, value, settingMade(key)); }
int setting(const wchar_t* key) { return config::number(L"Settings", key, settingMade(key)); }

std::string keyName(int key) {
    switch (key) {
    case numpadEnter: return "Num Enter";
    case VK_ADD: return "Num +";
    case VK_SUBTRACT: return "Num -";
    case VK_MULTIPLY: return "Num *";
    case VK_DIVIDE: return "Num /";
    }
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return "Num " + std::to_string(key - VK_NUMPAD0);
    if (key >= VK_F1 && key <= VK_F24) return "F" + std::to_string(key - VK_F1 + 1);
    char text[32]{};
    const auto code = MapVirtualKeyA(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
    return GetKeyNameTextA(static_cast<LONG>(code << 16), text, sizeof text) ? text : "key " + std::to_string(key);
}

std::string clock(double seconds) {
    char text[32];
    std::snprintf(text, sizeof text, "%d:%04.1f", static_cast<int>(seconds) / 60, std::fmod(seconds, 60.));
    return text;
}

void bounds(std::size_t index) {
    auto& panel = ml::State::Get().panels[index];
    const auto at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    panel.left = at.x;
    panel.top = at.y;
    panel.right = at.x + size.x;
    panel.bottom = at.y + size.y;
    panelHovered |= ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem | ImGuiHoveredFlags_ChildWindows);
}

// ---- Play ----------------------------------------------------------------------------------

// Files picked to import that are animations, not music.
std::size_t animationsIn(const std::vector<std::filesystem::path>& files) {
    return static_cast<std::size_t>(std::count_if(files.begin(), files.end(), [](const auto& f) { return !sound::isSoundFile(f); }));
}

void libraryList() {
    auto& s = studio();
    if (skin::button("Import animation", {0, 0}, skin::Candy::coral)) {
        pickFiles(L"Import animations", L"Animations, SexLab scene lists, and an MMD dance's music (FBX, GLB, glTF, VMD, VPD, Skyrim HKX, SLAL JSON, WAV, MP3...)",
                  L"*.fbx;*.glb;*.gltf;*.vmd;*.vpd;*.hkx;*.json;*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac", true, [](auto files) {
            if (files.empty()) return;
            // Music picked with a dance goes with it: only several animations raise the question.
            const auto first = std::find_if(files.begin(), files.end(), [](const auto& f) { return !sound::isSoundFile(f); });
            if (animationsIn(files) <= 1) {
                const auto& named = first != files.end() ? *first : files[0];
                studio().start("Importing " + mmdName(named, true), [files] { return library::importFiles(files, true); });
            } else waitingFiles = std::move(files);
        });
    }
    tip("FBX, GLB or glTF, or MikuMikuDance's VMD and VPD. It is kept in your library from then on. An MMD dance takes "
        "the camera VMD, face VMD and music beside it, when there is only one of each; or pick the ones you want with it. "
        "Its music plays from the dance's first frame and keeps the time.");
    ImGui::SameLine();
    if (skin::button("Install pack")) {
        pickFiles(L"Install a pack", L"FAPS packs", L"*.fapspack", false, [](auto files) {
            if (files.empty()) return;
            studio().start("Installing " + files[0].filename().u8string(), [file = files[0]] {
                library::Result result;
                result.folder = installPack(file, library::packsFolder(), result.error);
                if (!result.folder.empty()) loadPack(result.folder, result.pack, result.error);
                return result;
            });
        });
    }
    if (!s.chosen.empty()) {
        ImGui::SameLine();
        if (skin::button("Remove")) ImGui::OpenPopup("remove");
        if (ImGui::BeginPopup("remove")) {
            ImGui::Text("Remove \"%s\" from the library?", s.draft.name.c_str());
            ImGui::TextColored(quiet, "Its files move to bin64\\FAPS\\Removed.");
            if (skin::button("Remove it", {0, 0}, skin::Candy::coral)) {
                stage::close();
                s.dirty = false;
                std::string error;
                if (!library::removePack(s.chosen, error)) s.say(error, true);
                else {
                    s.choose({});
                    s.refresh();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (skin::button("Keep it")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (!waitingFiles.empty()) {
        ImGui::TextWrapped("%zu animations: do they play together, one for each character?", animationsIn(waitingFiles));
        const auto take = [&](bool together) {
            const auto files = waitingFiles;
            waitingFiles.clear();
            s.start("Importing " + std::to_string(animationsIn(files)) + " animations", [files, together] { return library::importFiles(files, together); });
        };
        if (skin::button("Together, in sync", {0, 0}, skin::Candy::coral)) take(true);
        ImGui::SameLine();
        if (skin::button("Separately")) take(false);
        ImGui::SameLine();
        if (skin::button("Cancel")) waitingFiles.clear();
    }
    ImGui::SetNextItemWidth(-1);
    inputText("##search", search, "Search");
    auto wanted = search;
    for (auto& c : wanted) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (ImGui::BeginChild("library", {0, 184.f * s.scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        skin::backdrop(ImGui::GetWindowDrawList(), 0, ImGui::GetWindowDrawList()->VtxBuffer.Size);
        // One list for each kind of file the packs were made from, each folding away; a search opens every list with
        // something found.
        static const char* const kinds[]{"FBX", "GLB", "glTF", "MMD", "Skyrim HKX", "SexLab", "SexLab P+", "OStim", "Studio"};
        std::vector<std::string> groups(std::begin(kinds), std::end(kinds));
        // Packs made before F.A.P.S kept their source: an MMD camera tells of an MMD dance; the rest are earlier imports.
        const auto groupOf = [](const auto& item) {
            if (!item.pack.source.empty()) return item.pack.source;
            return std::string(item.pack.cameras.empty() ? "Earlier imports" : "MMD");
        };
        for (const auto& item : s.items)
            if (std::find(groups.begin(), groups.end(), groupOf(item)) == groups.end()) groups.push_back(groupOf(item));
        const auto matches = [&](const auto& item) {
            if (wanted.empty()) return true;
            auto name = item.pack.name;
            for (auto& c : name) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            return name.find(wanted) != name.npos;
        };
        for (const auto& group : groups) {
            int count = 0;
            for (const auto& item : s.items) count += groupOf(item) == group && matches(item);
            if (!count) continue;
            if (!wanted.empty()) ImGui::SetNextItemOpen(true);
            const auto title = group + " (" + std::to_string(count) + ")##" + group;
            if (!ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) continue;
            for (const auto& item : s.items) {
                if (groupOf(item) != group || !matches(item)) continue;
                ImGui::PushID(item.folder.u8string().c_str());
                if (ImGui::Selectable(item.pack.name.c_str(), item.folder == s.chosen, ImGuiSelectableFlags_AllowDoubleClick)) {
                    s.choose(item.folder);
                    if (ImGui::IsMouseDoubleClicked(0)) s.play(0.);
                }
                const auto people = item.pack.roles.size();
                char detail[64];
                std::snprintf(detail, sizeof detail, "%s%s", clock(item.pack.duration()).c_str(),
                    people > 1 ? ("  x" + std::to_string(people)).c_str() : "");
                const auto width = ImGui::CalcTextSize(detail).x;
                ImGui::SameLine(ImGui::GetContentRegionMax().x - width - 4.f * s.scale);
                ImGui::TextColored(quiet, "%s", detail);
                ImGui::PopID();
            }
        }
        if (s.items.empty()) ImGui::TextWrapped("Import an animation to begin. You can also put files in bin64\\FAPS\\Drop animations here.");
    }
    ImGui::EndChild();
}

// What a character wears and carries, part by part. Hex Appeal's witches go through Hex Appeal; everyone else's parts are
// hidden by FAPS itself, and other mods that offer it are asked first.
void outfitPopup(std::uintptr_t actor) {
    if (!actor) {
        ImGui::TextUnformatted("Choose a character first.");
        return;
    }
    if (skin::button("Hide outfit", {0, 0}, skin::Candy::coral)) stage::runNow("outfit.hide", actor, "1");
    ImGui::SameLine();
    if (skin::button("Show outfit")) stage::runNow("outfit.hide", actor, "0");
    ImGui::SameLine();
    if (skin::button("Hide underwear")) stage::runNow("outfit.underwear", actor, "1");
    ImGui::SameLine();
    if (skin::button("Show underwear")) stage::runNow("outfit.underwear", actor, "0");
    ImGui::SameLine();
    if (skin::button("Hide weapons")) stage::runNow("outfit.gear", actor, "1");
    const auto parts = wardrobe::parts(actor);
    if (parts.empty()) {
        ImGui::TextColored(quiet, "Their parts cannot be read on this game version.");
        return;
    }
    ImGui::TextColored(quiet, "Ticked parts show. Scenes keep their changes while they play; here a change lasts until the game changes it.");
    if (ImGui::BeginChild("parts", {520.f * studio().scale, 300.f * studio().scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        for (const auto group : {wardrobe::Group::outfit, wardrobe::Group::underwear, wardrobe::Group::gear, wardrobe::Group::other, wardrobe::Group::body}) {
            if (std::none_of(parts.begin(), parts.end(), [&](const auto& p) { return p.group == group; })) continue;
            ImGui::SeparatorText(wardrobe::groupName(group));
            int column = 0;
            for (const auto& part : parts) {
                if (part.group != group) continue;
                if (column++ % 2) ImGui::SameLine(260.f * studio().scale);
                bool on = part.visible;
                if (ImGui::Checkbox((part.name + "##" + std::to_string(part.key)).c_str(), &on))
                    stage::runNow(on ? "part.show" : "part.hide", actor, part.name);
            }
        }
    }
    ImGui::EndChild();
}

// The player in the cast list, with whom they are playing as: "Player (Damiane)".
std::string playerLabel(const Character& c) {
    const char* who = playableName(c.key);
    return who ? std::string("Player (") + who + ")" : std::string("Player");
}

void castRows() {
    auto& s = studio();
    for (std::size_t role = 0; role < s.draft.roles.size(); ++role) {
        ImGui::PushID(static_cast<int>(role));
        const auto actor = role < s.cast.size() ? s.cast[role] : 0;
        const auto found = std::find_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == actor && actor; });
        const auto label = found == s.nearby.end() ? std::string("Choose someone nearby") : found->player ? playerLabel(*found) : found->name;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(s.scene.open && role < s.scene.shown.size() && s.scene.shown[role] ? good : quiet, "%s", s.draft.roles[role].name.c_str());
        ImGui::SameLine(130.f * s.scale);
        ImGui::SetNextItemWidth(-(skin::buttonWidth("Body") + skin::buttonWidth("Outfit") + ImGui::GetStyle().ItemSpacing.x * 2.f));
        if (ImGui::BeginCombo("##who", label.c_str())) {
            // The list keeps the order it opened in: someone walking nearer must not move another name under the
            // pointer. Distances still update; anyone new comes last, anyone gone drops out.
            static std::vector<decltype(Character::actor)> order;
            if (ImGui::IsWindowAppearing()) order.clear();
            for (const auto& person : s.nearby)
                if (std::find(order.begin(), order.end(), person.actor) == order.end()) order.push_back(person.actor);
            for (const auto who : order) {
                const auto at = std::find_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who; });
                if (at == s.nearby.end()) continue;
                const auto& person = *at;
                char text[160];
                if (person.player) std::snprintf(text, sizeof text, "%s", playerLabel(person).c_str());
                else std::snprintf(text, sizeof text, "%s  (%.0f m)##%llx", person.name.c_str(), person.distance, static_cast<unsigned long long>(person.actor));
                if (ImGui::Selectable(text, person.actor == actor)) {
                    s.cast.resize(s.draft.roles.size());
                    s.picked.resize(s.draft.roles.size(), false);
                    for (std::size_t other = 0; other < s.cast.size(); ++other)
                        if (s.cast[other] == person.actor) {  // Nobody plays two parts.
                            s.cast[other] = 0;
                            s.picked[other] = false;
                        }
                    s.cast[role] = person.actor;
                    s.picked[role] = true;
                    for (std::size_t i = 0; i < s.cast.size(); ++i) stage::setCast(i, s.castOf(i));
                }
            }
            ImGui::EndCombo();
        }
        // A popup stays with the character it was opened for: a Plays change hands the parts out again while it is
        // open, and the boxes and sliders under the pointer must not turn into someone else's.
        static std::vector<decltype(Character::actor)> outfitFor, bodyFor;
        if (outfitFor.size() <= role) outfitFor.resize(role + 1, 0);
        if (bodyFor.size() <= role) bodyFor.resize(role + 1, 0);
        ImGui::SameLine();
        if (skin::button("Outfit")) {
            outfitFor[role] = found == s.nearby.end() ? 0 : found->actor;
            ImGui::OpenPopup("outfit");
        }
        tip("Hide or show what this character wears and carries.");
        if (ImGui::BeginPopup("outfit")) {
            const auto who = outfitFor[role];
            outfitPopup(std::any_of(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who && who; }) ? who : 0);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (skin::button("Body")) {
            bodyFor[role] = found == s.nearby.end() ? 0 : found->actor;
            ImGui::OpenPopup("body");
        }
        tip("How full this character is, for bodies and meshes that change shape without changing the skeleton.");
        if (ImGui::BeginPopup("body")) {
            const auto who = bodyFor[role];
            const auto mine = std::find_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who && who; });
            if (mine == s.nearby.end()) ImGui::TextUnformatted("Choose a character first.");
            else {
                auto girth = library::girthOf(mine->id);
                bool moved = false;
                const auto row = [&](const char* name, float& value) {
                    float percent = value * 100.f;
                    ImGui::SetNextItemWidth(180.f * s.scale);
                    if (ImGui::SliderFloat(name, &percent, 60.f, 180.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
                        value = percent / 100.f;
                        moved = true;
                    }
                };
                ImGui::TextUnformatted(mine->name.c_str());
                {
                    // Whose parts they take when parts are handed out.
                    static const char* const kinds[]{"Their body decides", "Men's parts", "Women's parts"};
                    const auto chosen = library::playsAs(mine->id);
                    int kind = chosen == "male" ? 1 : chosen == "female" ? 2 : 0;
                    ImGui::SetNextItemWidth(180.f * s.scale);
                    if (ImGui::Combo("Plays", &kind, kinds, 3)) {
                        library::setPlaysAs(mine->id, kind == 1 ? "male" : kind == 2 ? "female" : "");
                        s.fillCast();
                    }
                    const auto body = bodySex(bodyOf(mine->actor));
                    tip(body.empty() ? "Which parts this character is given first when a pack says whose each part is. Their body has not been seen yet."
                        : body == "male" ? "Which parts this character is given first when a pack says whose each part is. Their body is drawn as a man's."
                        : "Which parts this character is given first when a pack says whose each part is. Their body is drawn as a woman's.");
                }
                row("Chest", girth.chest);
                row("Waist", girth.waist);
                row("Hips", girth.hips);
                row("Thighs", girth.thighs);
                row("Arms", girth.arms);
                row("Calves", girth.calves);
                if (skin::button("Reset")) {
                    girth = {};
                    moved = true;
                }
                ImGui::SameLine();
                if (skin::button("Fuller body")) {
                    girth = {1.3f, 1.f, 1.2f, 1.18f, 1.f, 1.1f};
                    moved = true;
                }
                tip("A starting point for curvier replacement bodies, such as Venus.");
                if (moved) {
                    library::saveGirth(mine->id, girth);
                    for (std::size_t r = 0; r < s.cast.size(); ++r)
                        if (s.cast[r] == mine->actor) stage::setCast(r, s.castOf(r));
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
}

bool canPlay() {
    const auto& s = studio();
    return !s.chosen.empty() && !(s.draft.clips.empty() && s.draft.sounds.empty()) &&
        std::any_of(s.cast.begin(), s.cast.end(), [](auto a) { return a != 0; });
}

// What happens when the pack ends; kept with the pack.
void endingChoice() {
    auto& s = studio();
    static const char* const endings[]{"Go back to the start", "Stay where it ends", "Loop"};
    int now = static_cast<int>(s.draft.ending);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, "At the end");
    ImGui::SameLine(130.f * s.scale);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##ending", &now, endings, 3)) {
        s.remember();
        s.draft.ending = static_cast<Pack::Ending>(now);
        s.changed();
        s.save();
    }
    tip("Stay: everyone FAPS can move stands where the animation leaves them. The player goes back to where they stood. "
        "Go back: everyone returns to where they started. Loop: it plays again until you stop it.");
}

// Play, stop and the trigger, as every window that has them shows them.
void transportButtons(bool nextLine) {
    auto& s = studio();
    const auto& scene = s.scene;
    // Their own IDs: the main window's Play row is called "Play" too, and with the same ID a click on this Play went to it.
    ImGui::PushID("transport");
    ImGui::BeginDisabled(!scene.open && !canPlay());
    if (scene.playing) {
        if (skin::playButton("Pause", {96.f * s.scale, 0})) stage::pause();
    } else if (skin::playButton("Play", {96.f * s.scale, 0})) s.play();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!scene.open);
    if (skin::button("Stop")) stage::close();
    ImGui::EndDisabled();
    if (scene.waiting || scene.pending) {
        if (!nextLine) ImGui::SameLine();
        ImGui::BeginDisabled(scene.pending);
        if (skin::button((scene.button + "  (" + keyName(nextKey) + ")###next").c_str(), {nextLine ? -1.f : 0.f, 0}, skin::Candy::gold)) stage::trigger();
        ImGui::EndDisabled();
    }
    ImGui::PopID();
    // Which stage plays, and which comes when the button is pressed.
    if (scene.open && !scene.sectionName.empty())
        ImGui::TextColored(quiet, "Now: %s%s%s", scene.sectionName.c_str(), scene.nextSectionName.empty() ? "" : "    Next: ", scene.nextSectionName.c_str());
}

void drawPlay() {
    auto& s = studio();
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({(24.f + 448.f + 14.f) * s.scale, 24.f * s.scale}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({460.f * s.scale, 0}, {460.f * s.scale, (std::max)(200.f, display.y - 40.f)});
    if (skin::begin("###faps-play", "Play", &s.playOpen, 1, ImGuiWindowFlags_AlwaysAutoResize)) {
        libraryList();
        if (!s.chosen.empty()) {
            ImGui::PushFont(s.title);
            ImGui::TextUnformatted(s.draft.name.c_str());
            ImGui::PopFont();
            if (!s.draft.author.empty()) ImGui::TextColored(quiet, "by %s", s.draft.author.c_str());
            if (!s.draft.about.empty()) ImGui::TextWrapped("%s", s.draft.about.c_str());
            castRows();
            transportButtons(false);
            const auto& scene = s.scene;
            const float duration = static_cast<float>(scene.open ? scene.duration : s.draft.duration());
            float at = static_cast<float>(scene.open ? scene.time : 0.);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderFloat("##time", &at, 0.f, (std::max)(.1f, duration), (clock(at) + " / " + clock(duration)).c_str())) {
                s.openScene();
                stage::seek(at);
            }
            if (!scene.message.empty()) ImGui::TextColored(quiet, "%s", scene.message.c_str());
            endingChoice();
            // The pack films itself: its MMD camera can take the view.
            if (!s.draft.cameras.empty()) {
                ImGui::BeginDisabled(!freeCamera);
                if (ImGui::Checkbox("MMD camera directs the view", &mmdCamera)) saveSetting(L"MmdCamera", mmdCamera);
                ImGui::EndDisabled();
                tip(freeCamera ? "On, the pack's MMD camera films the scene; off, you fly the free camera yourself."
                               : "Needs the free camera (Settings).");
            }
            if (!s.draft.shots.empty()) {
                ImGui::BeginDisabled(!freeCamera);
                if (ImGui::Checkbox("Camera shots direct the view", &packShots)) saveSetting(L"PackShots", packShots);
                ImGui::EndDisabled();
                tip(freeCamera ? "On, the pack's placed shots film the scene; off, you fly the free camera yourself."
                               : "Needs the free camera (Settings).");
            }
        }
    }
    skin::end();
}

// ---- Settings --------------------------------------------------------------------------------

// Holds and bodies: every setting of the simulated skeletons, changed at once for a scene playing and saved to
// FAPS.ini [Simulation] when let go.
void drawSimulation() {
    auto& s = studio();
    ImGui::Separator();
    if (!ImGui::CollapsingHeader("Holds and bodies")) return;
    auto sim = stage::simulation();
    bool changed = false, done = false;
    const auto check = [&](const char* name, bool& value, const char* what) {
        if (ImGui::Checkbox(name, &value)) changed = done = true;
        tip(what);
    };
    const auto slide = [&](const char* name, float& value, float low, float high, const char* format, const char* what) {
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat(name, &value, low, high, format, ImGuiSliderFlags_AlwaysClamp)) changed = true;
        if (ImGui::IsItemDeactivatedAfterEdit()) done = true;
        tip(what);
    };
    check("Simulated skeletons", sim.on,
          "Holds are solved on FAPS's own skeletons - joints within their ranges, weight, the holder leading - and the "
          "characters are put in their pose exactly. Off, holds are solved on the animated pose as before.");
    ImGui::BeginDisabled(!sim.on);
    slide("Response speed", sim.speed, .25f, 4.f, "%.2fx",
          "How fast a body moves under its holds and its weight: swinging, falling, following the hand, going back to its "
          "animation. 1 is as first made; 2 twice as fast.");
    check("Gravity", sim.gravity, "What a hold lifts off the floor is pulled down, and hangs from the hold.");
    ImGui::BeginDisabled(!sim.gravity);
    slide("Gravity strength", sim.gravityScale, 0.f, 3.f, "%.2fx", "How strongly what is off the floor is pulled down.");
    ImGui::EndDisabled();
    check("Joint limits", sim.limits, "Movement a hold causes never takes a joint past its range. The animation's own movement is never limited.");
    ImGui::BeginDisabled(!sim.limits);
    slide("Stiff near the end of range", sim.endStiffness, 0.f, 4.f, "%.2fx",
          "Joints resist more and more toward the ends of their ranges, so a falling limb slows before its limit.");
    ImGui::EndDisabled();
    check("Damping", sim.damping, "A living body, not a rag doll: movement away from the animation is slowed.");
    ImGui::BeginDisabled(!sim.damping);
    slide("Limbs", sim.jointDamping, 0.f, 4.f, "%.2fx", "How much limbs resist turning away from their animation.");
    slide("Swinging", sim.swingDamping, 0.f, 4.f, "%.2fx", "How much a body off the floor resists swinging as a whole.");
    slide("Back to the animation", sim.returnDamping, 0.f, 4.f, "%.2fx",
          "How gently a body standing on its animation, pulled from it and let go, goes back to it.");
    ImGui::EndDisabled();
    check("Floor cushion", sim.cushion, "What comes down onto the floor slows as it nears it and does not skate along it.");
    check("Bodies keep apart", sim.apart, "Bodies held together do not pass through each other.");
    check("Holds close exactly", sim.exact, "The last step of every frame puts each held part exactly in the hand, and keeps its turn there.");
    slide("Grip keeps the part's turn", sim.gripTurn, 0.f, 3.f, "%.2fx", "How firmly a closed hand keeps the turn of what it holds.");
    float wrist = 1.f - sim.holderWrist;
    slide("Holder's wrist gives", wrist, 0.f, 1.f, "%.2f",
          "How far the holder's wrist turns, before the held body does, when what it holds cannot turn as far as the hand. "
          "0: never.");
    sim.holderWrist = 1.f - wrist;
    float body = 1.f - sim.heldPlace;
    slide("Held body follows the hold", body, 0.f, 1.f, "%.2f",
          "How much the held body's place and turn are the hold's rather than its animation's.");
    sim.heldPlace = 1.f - body;
    float limb = 1.f - sim.heldLimb;
    slide("Held limb follows the hold", limb, 0.f, 1.f, "%.2f",
          "How much a held limb, from its hip or shoulder to the hold, is the hold's rather than its animation's.");
    sim.heldLimb = 1.f - limb;
    slide("Let go: simulated for", sim.letGoTime, 0.f, 10.f, "%.1f s",
          "A body let go falls, if lifted, then goes back to its animation; this long at most.");
    ImGui::EndDisabled();
    check("Log every frame", sim.log, "Every frame of a scene to FAPS.log: holds, limbs and the simulated bodies.");
    if (ImGui::Button("Defaults##simulation")) {
        sim = SimSettings{};
        changed = done = true;
    }
    tip("Every setting here back to as made.");
    if (changed || done) stage::setSimulation(sim, done);
}

// Advanced: everything FAPS does beyond playing an animation as it is - how far holds may move each joint, the solve,
// its buffers and thresholds, how blends ease, fitting to each body, faces - one slider or switch each, from the same
// table FAPS.ini and the SDK use. Changed at once for a scene playing; saved when let go.
void drawAdvanced() {
    auto& s = studio();
    ImGui::Separator();
    if (!ImGui::CollapsingHeader("Advanced")) return;
#ifndef FAPS_RELEASE
    // Dev builds only: which of the game's code writes the transforms of what the player carries (game/watch.h).
    if (ImGui::TreeNode("Developer: object watch")) {
        ImGui::TextWrapped("%s", watch::status().c_str());
        if (skin::button("Watch what moves carried items")) watch::start();
        ImGui::SameLine();
        if (skin::button("Watch the hip item's drawn copies")) watch::startDrawn();
        static char addressText[160] = "";
        ImGui::SetNextItemWidth(320.f * studio().scale);
        ImGui::InputText("##watchaddresses", addressText, sizeof addressText);
        ImGui::SameLine();
        if (skin::button("Watch these addresses")) {
            std::vector<std::uintptr_t> list;
            for (const char* at = addressText; *at;) {
                char* end = nullptr;
                const auto value = std::strtoull(at, &end, 16);
                if (end == at) {
                    ++at;
                    continue;
                }
                if (value) list.push_back(static_cast<std::uintptr_t>(value));
                at = end;
            }
            if (!list.empty()) watch::startAt(list);
        }
        ImGui::TextWrapped("%s", objects::status().c_str());
        if (skin::button("Log the hip item's next updates")) objects::logUpdates(watch::hipItemSync(), 6);
        ImGui::SameLine();
        if (skin::button("Lift every carried item 50 cm for 10 s")) objects::liftForAWhile(watch::itemSyncs(), .5f);
        ImGui::TreePop();
    }
    // Dev builds only: which AI events hold an NPC in a scene, beside the Interact menu's wait, for finding what keeps a
    // camp NPC's job from walking them under the pose. FAPS.log's [hold] lines say how far each one drifts.
    if (ImGui::TreeNode("Developer: AI hold")) {
        static const char* modes[]{"wait", "focus", "dialog", "attract", "sequencer", "navpause", "talktree", "all"};
        static const char* labels[]{"Wait only (as shipped)", "+ focus start/end", "+ dialog start/end", "+ attract dialog start/end",
                                    "+ sequencer control / AI end wait", "+ navigation pause / pause exit", "+ talk tree / dialog cancel", "All of them"};
        const auto current = config::text(L"Debug", L"HoldWith", L"wait");
        int chosen = 0;
        for (int i = 0; i < 8; ++i)
            if (current == std::wstring(modes[i], modes[i] + std::strlen(modes[i]))) chosen = i;
        ImGui::SetNextItemWidth(320.f * studio().scale);
        if (ImGui::Combo("Hold with", &chosen, labels, 8)) {
            const std::string mode = modes[chosen];
            config::write(L"Debug", L"HoldWith", std::wstring(mode.begin(), mode.end()));
        }
        int renew = config::number(L"Debug", L"HoldRenewMs", 0);
        ImGui::SetNextItemWidth(320.f * studio().scale);
        if (ImGui::SliderInt("Send the hold again every (ms, 0 never)", &renew, 0, 5000))
            config::write(L"Debug", L"HoldRenewMs", std::to_wstring(renew));
        ImGui::TextWrapped("Takes effect at the next hold; a scene playing now gets it when sent again.");
        // For bisecting the allocator crash: with this off nobody is written anywhere; each body is still drawn on its
        // mark, from wherever the game keeps them.
        bool moves = config::number(L"Debug", L"MoveNpcs", 1) != 0;
        if (ImGui::Checkbox("Move NPCs to their marks", &moves)) config::write(L"Debug", L"MoveNpcs", moves ? L"1" : L"0");
        ImGui::TreePop();
    }
#endif
    static const struct { const char* group; const char* title; const char* about; } groups[]{
        {"Advanced: rotation limits", "Rotation limits", "How far holds may move each region's joints, as a multiple of a body's own range. The animation's own movement is never limited."},
        {"Advanced: solver", "Solver", "How hard the simulated skeleton works each frame. More rounds: holds close tighter, at a little more time."},
        {"Advanced: buffers and thresholds", "Buffers and thresholds", "When a pose counts as a cut, when a body leaves the floor, when a hold is stuck, how far bodies keep apart."},
        {"Advanced: easing and blending", "Easing and blending", "The curves and times FAPS blends along: holds coming in and letting go, and after a jump in the timeline."},
        {"Advanced: fitting", "Fitting", "Fitting each animation to each body. Each switch can only turn off what a pack turned on."},
        {"Advanced: faces", "Faces", "Face expressions from packs and other mods."},
    };
    static const char* const eases[]{"Linear", "Smooth", "Ease in", "Ease out", "Sharp"};
    const auto format = [](const std::string& key) -> const char* {
        if (key == "CutDistance" || key == "LiftStart" || key == "LiftFull" || key == "StuckGap" || key == "SettleDrift" || key == "CushionZone") return "%.3f m";
        if (key == "StuckTurn") return "%.0f deg";
        if (key == "StuckFrames" || key == "Rounds") return "%.0f";
        if (key == "JumpBlend" || key == "LetGoBlend") return "%.2f s";
        if (key == "SoftFrom" || key == "KeepSpeed") return "%.2f";
        if (key == "StepLimit") return "%.2f rad";
        return "%.2fx";
    };
    auto all = stage::simulationSettings();
    for (const auto& g : groups) {
        if (!ImGui::TreeNode(g.group, "%s", g.title)) continue;
        // Wrapped to the window, which keeps its width.
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped("%s", g.about);
        ImGui::PopStyleColor();
        for (const auto& setting : all) {
            if (setting.group != g.group) continue;
            const auto id = setting.label + "##adv-" + setting.key;
            if (setting.flag) {
                bool on = setting.value >= .5f;
                if (ImGui::Checkbox(id.c_str(), &on)) stage::setSimulationSetting(setting.key, on ? 1.f : 0.f, true);
                continue;
            }
            ImGui::SetNextItemWidth(180.f * s.scale);
            if (setting.key == "HoldEase" || setting.key == "JumpEase") {
                int which = std::clamp(static_cast<int>(std::lround(setting.value)), 0, 4);
                if (ImGui::Combo(id.c_str(), &which, eases, 5)) stage::setSimulationSetting(setting.key, static_cast<float>(which), true);
                continue;
            }
            float value = setting.value;
            if (ImGui::SliderFloat(id.c_str(), &value, setting.low, setting.high, format(setting.key), ImGuiSliderFlags_AlwaysClamp))
                stage::setSimulationSetting(setting.key, value, false);
            if (ImGui::IsItemDeactivatedAfterEdit()) stage::setSimulationSetting(setting.key, value, true);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("As made: %g. Right-click to put it back.", setting.fallback);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) stage::setSimulationSetting(setting.key, setting.fallback, true);
        }
        if (ImGui::SmallButton((std::string("Defaults##") + g.group).c_str())) stage::resetSimulation(g.group, true);
        ImGui::TreePop();
    }
    // Other mods FAPS goes with, none needed.
    if (ImGui::TreeNode("Other mods")) {
        for (const auto& line : compat::describe()) ImGui::TextWrapped("%s", line.c_str());
        ImGui::TreePop();
    }
}

void drawSettings() {
    auto& s = studio();
    ImGui::SetNextWindowPos({(24.f + 448.f + 14.f + 460.f + 14.f) * s.scale, 24.f * s.scale}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({400.f * s.scale, 0}, {400.f * s.scale, 2000.f});
    if (skin::begin("###faps-settings", "Settings", &s.settingsOpen, 3, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(180.f * s.scale);
        float percent = userScale * 100.f;
        ImGui::SliderFloat("Interface size", &percent, 75.f, 200.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            userScale = percent / 100.f;
            pendingScale = displayScale * userScale;
            saveSetting(L"InterfaceSize", static_cast<int>(percent));
        }
        ImGui::SetNextItemWidth(180.f * s.scale);
        float loud = volume * 100.f;
        if (ImGui::SliderFloat("Volume", &loud, 0.f, 100.f, "%.0f%%")) sound::setMaster(volume = loud / 100.f);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"Volume", static_cast<int>(loud));
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat("Audio offset", &audioOffset, -250.f, 250.f, "%.0f ms")) stage::setAudioOffset(audioOffset);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"AudioOffset", static_cast<int>(audioOffset) + 1000);
        tip("Raise it if sound comes late through your speakers or headset.");
        if (ImGui::Checkbox("Hands reach partners", &partners)) {
            stage::setPartnerContacts(partners);
            saveSetting(L"Partners", partners);
        }
        tip("Hands that touch another character in the animation touch them here, whatever their size.");
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat("List characters within", &castReach, 10.f, 200.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp)) castReach = std::round(castReach);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"CastReach", static_cast<int>(castReach));
        tip("How far the Play window and the Studio look for characters to cast, in metres from you. A camp or a town square can reach further than you think; very far off, the game may not be drawing someone until they are brought in.");
        if (ImGui::Checkbox("Block game input while F.A.P.S is open", &blockInput)) saveSetting(L"BlockGameInput", blockInput);
        tip("The game gets no keys, mouse or controller from you while F.A.P.S is open, so reaching for a window never turns "
            "the camera. Close F.A.P.S with its key to play. Off, the mouse turns the game's camera away from the windows.");
        if (ImGui::Checkbox("Hold the player still while a scene plays", &holdPlayer)) saveSetting(L"HoldPlayer", holdPlayer);
        tip("The game gets no keys or mouse from you until the scene stops, so nobody walks or swings mid-dance.");
        if (ImGui::Checkbox("Free camera while a scene plays", &freeCamera)) saveSetting(L"FreeCamera", freeCamera);
        tip("Fly the view anywhere around the scene: mouse to look, WASD to move, Space and Ctrl for up and down, Shift faster, Alt slower. "
            "With a window open, hold the right mouse button to look.");
        ImGui::TextColored(quiet, "Camera: %s", camera::status().c_str());
        ImGui::BeginDisabled(!freeCamera);
        if (ImGui::Checkbox("MMD cameras direct the free camera", &mmdCamera)) saveSetting(L"MmdCamera", mmdCamera);
        tip("A pack with an MMD camera on its Camera lane films the scene itself: the free camera follows it, framing the "
            "character it is set to follow. Off, you fly the camera yourself. The Play window has the same switch.");
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat("Game's field of view", &gameFieldOfView, 20.f, 120.f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp))
            gameFieldOfView = std::round(gameFieldOfView);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"GameFieldOfView", static_cast<int>(gameFieldOfView));
        tip("The game's own vertical field of view. MMD cameras zoom; the game's lens stays as it is, so the camera moves "
            "nearer or further instead, keeping each shot's framing. A focus effect finds its part with it too. Raise it if "
            "MMD shots look too close.");
        if (ImGui::Checkbox("Camera shots direct the free camera", &packShots)) saveSetting(L"PackShots", packShots);
        tip("A pack's placed shots (on its Camera lane) film the scene: cameras that stand still, and cameras that follow "
            "someone and keep them in view. The Play window has the same switch.");
        ImGui::SetNextItemWidth(180.f * s.scale);
        float back = cameraTakeBack;
        if (ImGui::SliderFloat("Camera comes back after", &back, 0.f, 30.f, back < .5f ? "never" : "%.0f s", ImGuiSliderFlags_AlwaysClamp))
            cameraTakeBack = std::round(back);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"CameraTakeBack", static_cast<int>(cameraTakeBack));
        tip("Moving or looking takes the camera from a shot or an MMD camera. It goes back to them, gliding, once you leave it "
            "still this long; at \"never\" it stays yours until the scene ends.");
        ImGui::EndDisabled();
        if (ImGui::Checkbox("Screen effects", &screenEffects)) {
            saveSetting(L"ScreenEffects", screenEffects);
            stage::setScreenEffects(screenEffects);
        }
        tip("A pack's fades, flashes, colour, blur and focus over the game's picture (its Effects row), and other mods'. "
            "Off, the picture stays as the game draws it.");
        if (ImGui::Checkbox("Windows fade while a scene plays", &fadeWhilePlaying)) saveSetting(L"FadeWhilePlaying", fadeWhilePlaying);
        tip("Every window but its play and pause button turns see-through while a scene plays, so the scene shows. They come back "
            "while the mouse moves over them, and when the scene is paused.");
        ImGui::BeginDisabled(!fadeWhilePlaying);
        ImGui::SetNextItemWidth(180.f * s.scale);
        float shown = fadeOpacity * 100.f;
        if (ImGui::SliderFloat("Faded windows show", &shown, 5.f, 100.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) fadeOpacity = shown / 100.f;
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"FadeOpacity", static_cast<int>(std::lround(shown)));
        tip("How much of a faded window still shows: 5% barely, 100% not faded at all.");
        ImGui::EndDisabled();
        drawSimulation();
        drawAdvanced();
        ImGui::Separator();
        const auto row = [&](int key, const char* what) {
            ImGui::TextUnformatted(keyName(key).c_str());
            ImGui::SameLine(110.f * s.scale);
            ImGui::TextColored(quiet, "%s", what);
        };
        row(menuKey, "Open or close F.A.P.S");
        row(playKey, "Play");
        row(studioKey, "Studio and its timeline");
        row(nextKey, "Next: the scene's trigger");
        row(sceneKey, "Play or pause; hold to stop");
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped("To change them, put a [Keys] section in bin64\\FAPS\\Settings.ini (FAPS.ini shows how). "
                           "Everything changed here is kept there too, so updates leave it alone.");
        ImGui::PopStyleColor();
    }
    skin::end();
}

// ---- F.A.P.S -----------------------------------------------------------------------------------

void drawMain() {
    auto& s = studio();
    ImGui::SetNextWindowPos({24.f * s.scale, 24.f * s.scale}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({448.f * s.scale, 0}, {448.f * s.scale, 2000.f});
    if (skin::begin("###faps", nullptr, &s.mainOpen, 0, ImGuiWindowFlags_AlwaysAutoResize)) {
        std::string status;
        if (!stage::rigsReady(status)) ImGui::TextColored(quiet, "%s", status.c_str());
        std::string routes;
        if (!ensurePoseRoutes(routes) && !routes.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, bad);
            ImGui::TextWrapped("%s", routes.c_str());
            ImGui::PopStyleColor();
        }
        if (skin::panelButton("Play", keyName(playKey).c_str(), s.playOpen)) s.playOpen = !s.playOpen;
        if (skin::panelButton("Studio", keyName(studioKey).c_str(), s.studioOpen)) s.studioOpen = !s.studioOpen;
        if (skin::panelButton("Settings", nullptr, s.settingsOpen)) s.settingsOpen = !s.settingsOpen;
        if (s.scene.open) {
            ImGui::Separator();
            ImGui::PushFont(s.title);
            ImGui::TextUnformatted(s.scene.packName.empty() ? s.draft.name.c_str() : s.scene.packName.c_str());
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextColored(quiet, "%s / %s", clock(s.scene.time).c_str(), clock(s.scene.duration).c_str());
            transportButtons(true);
        }
        if (s.busy()) ImGui::TextColored(gold, "%s...", s.jobName.c_str());
        else if (!s.message.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.messageBad ? bad : quiet);
            ImGui::TextWrapped("%s", s.message.c_str());
            ImGui::PopStyleColor();
        }
    }
    skin::end();
}

// The on-screen trigger, for when no panel is open.
void drawHud() {
    auto& s = studio();
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({display.x * .5f, display.y - 84.f * s.scale}, ImGuiCond_Always, {.5f, 1.f});
    if (ImGui::Begin("##hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground)) {
        bounds(4);
        const auto label = s.scene.button + "  (" + keyName(nextKey) + ")###next";
        ImGui::BeginDisabled(s.scene.pending);
        if (skin::button(label.c_str(), {(std::max)(220.f * s.scale, skin::buttonWidth(label.c_str()) + 30.f * s.scale), 40.f * s.scale}, skin::Candy::coral)) stage::trigger();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (skin::button("Stop", {0, 40.f * s.scale})) stage::close();
    }
    ImGui::End();
}

// While the camera flies with every window closed: how to fly it.
void drawCameraHint() {
    auto& s = studio();
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({display.x * .5f, 18.f * s.scale}, ImGuiCond_Always, {.5f, 0.f});
    ImGui::SetNextWindowBgAlpha(.55f);
    if (ImGui::Begin("##camerahint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav |
                                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs)) {
        const auto now = director::info();
        const auto named = [&](director::Who who) -> std::string {
            if (who == director::Who::shot) return "the shot \"" + (now.shotName.empty() ? std::string("Shot") : now.shotName) + "\"";
            if (who == director::Who::mmd) return "the MMD camera";
            if (who == director::Who::mod) return "another mod's camera";
            return {};
        };
        if (now.who == director::Who::shot || now.who == director::Who::mmd || now.who == director::Who::mod)
            ImGui::TextColored(quiet, "Filming: %s. Move or look to take the camera.  Esc or %s stops the scene, %s opens F.A.P.S",
                               named(now.who).c_str(), (keyName(sceneKey) + " held").c_str(), keyName(menuKey).c_str());
        else if (now.waiting != director::Who::game && now.takeBackIn > 0.f)
            ImGui::TextColored(quiet, "You have the camera: %s takes it back after %.0f s still.  Mouse looks, WASD moves, Space and Ctrl rise and sink, Shift faster",
                               named(now.waiting).c_str(), std::ceil(now.takeBackIn));
        else
            ImGui::TextColored(quiet, "Free camera: mouse looks, WASD moves, Space and Ctrl rise and sink, Shift faster.  Esc or %s stops the scene, %s opens F.A.P.S",
                               (keyName(sceneKey) + " held").c_str(), keyName(menuKey).c_str());
    }
    ImGui::End();
}

// Everything away, or back as it was.
void toggleAll() {
    auto& s = studio();
    if (s.mainOpen) {
        keptPlay = s.playOpen;
        keptStudio = s.studioOpen;
        keptSettings = s.settingsOpen;
        s.mainOpen = s.playOpen = s.studioOpen = s.settingsOpen = false;
        return;
    }
    if (!s.anyOpen()) {
        s.playOpen = keptPlay;
        s.studioOpen = keptStudio;
        s.settingsOpen = keptSettings;
    }
    s.mainOpen = true;
}

bool pressed(int key, bool& before) {
    const bool down = ml::State::ForegroundIsOurs() && (ml::input::AsyncKeyRaw(key) & 0x8000);
    const bool edge = down && !before;
    before = down;
    return edge;
}

// A key, or numpad Enter, which shares the main Enter's code.
bool keyPressed(int key, bool& before) {
    if (key != numpadEnter) return pressed(key, before);
    static unsigned seen = ml::input::NumpadEnters();
    const auto now = ml::input::NumpadEnters();
    const bool edge = now != seen && ml::State::ForegroundIsOurs();
    seen = now;
    return edge;
}

// ---- File picking ----------------------------------------------------------------------------

struct Picker {
    std::future<std::vector<std::filesystem::path>> files;
    std::function<void(std::vector<std::filesystem::path>)> done;
};
std::unique_ptr<Picker> picker;

std::vector<std::filesystem::path> showPicker(HWND owner, std::wstring title, std::wstring label, std::wstring patterns, bool several) {
    using Microsoft::WRL::ComPtr;
    std::vector<std::filesystem::path> result;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return result;
    {
        ComPtr<IFileOpenDialog> dialog;
        const COMDLG_FILTERSPEC filter{label.c_str(), patterns.c_str()};
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) &&
            SUCCEEDED(dialog->SetOptions(FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (several ? FOS_ALLOWMULTISELECT : 0))) &&
            SUCCEEDED(dialog->SetFileTypes(1, &filter)) && SUCCEEDED(dialog->SetTitle(title.c_str())) && SUCCEEDED(dialog->Show(owner))) {
            ComPtr<IShellItemArray> items;
            DWORD count = 0;
            if (SUCCEEDED(dialog->GetResults(&items)) && SUCCEEDED(items->GetCount(&count)))
                for (DWORD i = 0; i < count; ++i) {
                    ComPtr<IShellItem> item;
                    PWSTR path = nullptr;
                    if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) continue;
                    result.emplace_back(path);
                    CoTaskMemFree(path);
                }
        }
    }
    CoUninitialize();
    return result;
}

}

// ---- Shared state ----------------------------------------------------------------------------

Studio& studio() {
    static Studio s;
    return s;
}

void Studio::refresh() {
    items = library::scan();
    for (const auto& item : items) notePack(item.pack);
}

void noteText(const std::string& text) {
    if (std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) return;
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return;
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    std::lock_guard lock(glyphLock);
    for (const auto c : wide) {
        // Characters past the first 65536 (emoji) are beyond ImGui's 16-bit characters.
        if (ownGlyph(c) || (c >= 0xd800 && c < 0xe000) || extraGlyphs.size() >= 6000) continue;
        const auto at = std::lower_bound(extraGlyphs.begin(), extraGlyphs.end(), static_cast<ImWchar>(c));
        if (at != extraGlyphs.end() && *at == c) continue;
        extraGlyphs.insert(at, static_cast<ImWchar>(c));
        glyphsAdded = true;
    }
}

void notePack(const Pack& pack) {
    for (const auto* text : {&pack.name, &pack.author, &pack.about, &pack.button}) noteText(*text);
    for (const auto& x : pack.roles) noteText(x.name);
    for (const auto& x : pack.clips) noteText(x.name);
    for (const auto& x : pack.sounds) noteText(x.name);
    for (const auto& x : pack.cameras) noteText(x.name);
    for (const auto& x : pack.events) noteText(x.label);
    for (const auto& x : pack.locks) noteText(x.label);
    for (const auto& x : pack.expressions) noteText(x.label);
    for (const auto& x : pack.sections) {
        noteText(x.name);
        noteText(x.button);
    }
}

void Studio::choose(const std::filesystem::path& folder) {
    save();
    if (folder == chosen && !folder.empty()) return;
    stage::close();
    chosen = folder;
    draft = {};
    undo.clear();
    redo.clear();
    for (const auto& item : items) if (item.folder == folder) draft = item.pack;
    cast.clear();
    picked.clear();
    castAs.clear();
    castKey.clear();
    castLostAt.clear();
    fillCast();
}

// Whose parts a character takes: as chosen in their Body panel, else by the body the game draws them with (a mod that
// gives a man a woman's body gives them a woman's parts), else by the game's own id for them (NHW_ a woman, NHM_ a
// man). Empty when nothing says: any part suits them.
std::string sexOf(const Character& c) {
    if (auto chosen = library::playsAs(c.id); !chosen.empty()) return chosen;
    askBody(c.actor);
    if (auto body = bodySex(bodyOf(c.actor)); !body.empty()) return body;
    const auto starts = [&](const char* prefix) { return _strnicmp(c.id.c_str(), prefix, std::strlen(prefix)) == 0; };
    return starts("NHM_") ? "male" : starts("NHW_") ? "female" : std::string();
}

void Studio::fillCast() {
    cast.resize(draft.roles.size());
    picked.resize(draft.roles.size(), false);
    castKey.resize(draft.roles.size(), 0);
    castLostAt.resize(draft.roles.size(), 0);
    const auto now = GetTickCount64();
    // The game can bring a character back as a new actor (after a scene lets them go, or as the world streams), leaving
    // the old one in its lists undrawn: a part follows the character - the game's key for them - to the actor it draws,
    // whether it was chosen by hand or filled in. Never mid-scene: the scene has its own hold of them.
    if (!scene.open)
        for (std::size_t r = 0; r < cast.size(); ++r) {
            if (!cast[r] && !castKey[r]) continue;
            const auto at = std::find_if(nearby.begin(), nearby.end(), [&](const Character& c) { return c.actor == cast[r] && cast[r]; });
            if (at != nearby.end()) {
                if (at->player) continue;
                askBody(cast[r]);
                if (drawnLately(cast[r]) >= 0) continue;
            }
            const auto key = at != nearby.end() ? at->key : castKey[r];
            if (!key) continue;
            // The same character elsewhere in the lists: one seen drawn first, else one not seen yet (a new actor takes
            // a frame or two), never one known to be left undrawn.
            const Character* follow = nullptr;
            for (const auto& person : nearby) {
                if (person.actor == cast[r] || person.key != key || std::find(cast.begin(), cast.end(), person.actor) != cast.end()) continue;
                askBody(person.actor);
                const int drawn = drawnLately(person.actor);
                if (drawn < 0 || (follow && drawn == 0)) continue;
                follow = &person;
                if (drawn > 0) break;
            }
            if (follow) {
                LOG("A part follows %s to the actor the game now draws for them.", follow->name.c_str());
                cast[r] = follow->actor;
                castLostAt[r] = 0;
            }
        }
    // Who was chosen stays; gaps fill with the player first, then whoever is nearest, each in a part made for them
    // when the pack says whose each part is. Parts filled here are put the right way round as bodies become known,
    // until the scene starts.
    // Offered unasked: the player, and anyone close by - out of sight is fine, a scene brings them into it - but not an
    // actor the game has left behind undrawn while it draws the same character as another.
    const auto leftBehind = [&](const Character& person) {
        if (!person.key || drawnLately(person.actor) >= 0) return false;
        return std::any_of(nearby.begin(), nearby.end(), [&](const Character& other) {
            return other.actor != person.actor && other.key == person.key && drawnLately(other.actor) > 0;
        });
    };
    std::vector<Candidate> people;
    for (const auto& person : nearby)
        people.push_back({sexOf(person), person.player || (person.distance < 12.f && !leftBehind(person))});
    std::vector<int> parts(cast.size(), -1);
    std::vector<bool> fixed(cast.size(), false);
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (!cast[r]) {
            // Waiting for the character cast to come back: chosen by hand, until someone else is chosen; filled in, a
            // few seconds (the game drops a character from its lists for a moment as it brings them back), then the
            // part goes to whoever suits it.
            fixed[r] = castKey[r] && (picked[r] || (castLostAt[r] && now - castLostAt[r] < 5000));
            if (!fixed[r] && !picked[r]) castKey[r] = castLostAt[r] = 0;
            continue;
        }
        const auto at = std::find_if(nearby.begin(), nearby.end(), [&](const Character& c) { return c.actor == cast[r]; });
        if (at != nearby.end()) {
            parts[r] = static_cast<int>(at - nearby.begin());
            castLostAt[r] = 0;
        } else if (!scene.open) {
            // Gone from the lists: the part waits for that character to come back (the game recreates actors as it
            // streams) rather than go straight to whoever is nearest.
            const auto why = whyNotNearby(cast[r], castReach);
            DEV_LOG("A character cast dropped out of the list (%s); their part waits for them a moment.", why.empty() ? "back already" : why.c_str());
            cast[r] = 0;
            castLostAt[r] = now;
        }
        fixed[r] = (cast[r] && (picked[r] || scene.open || at == nearby.end())) || (!cast[r] && castKey[r]);
    }
    // Someone's body became known since the parts were filled (it takes a frame or two to see), or their Body panel
    // now says otherwise: the parts filled here are handed out again, so who comes first and whose part is whose decide
    // it, not who was seen first. Never for a body that is simply not known any more - that would hand a part to
    // whoever happens to be nearest at the time.
    castAs.resize(cast.size());
    bool rethink = false;
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (fixed[r] || parts[r] < 0) continue;
        const auto& now = people[static_cast<std::size_t>(parts[r])].sex;
        if (!now.empty() && now != castAs[r]) rethink = true;
    }
    if (rethink)
        for (std::size_t r = 0; r < cast.size(); ++r)
            if (!fixed[r]) parts[r] = -1;
    fillParts(draft, people, parts, fixed);
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (fixed[r]) continue;
        cast[r] = parts[r] >= 0 ? nearby[static_cast<std::size_t>(parts[r])].actor : 0;
        castAs[r] = parts[r] >= 0 ? people[static_cast<std::size_t>(parts[r])].sex : std::string();
    }
    for (std::size_t r = 0; r < cast.size(); ++r)
        for (const auto& person : nearby)
            if (person.actor == cast[r] && cast[r]) castKey[r] = person.key;
}

stage::Cast Studio::castOf(std::size_t role) const {
    stage::Cast result;
    if (role >= cast.size()) return result;
    result.actor = cast[role];
    for (const auto& person : nearby)
        if (person.actor == result.actor && result.actor) {
            result.id = person.id;
            result.girth = library::girthOf(person.id);
        }
    return result;
}

void Studio::openScene() {
    if (chosen.empty() || scene.open) return;
    std::vector<stage::Cast> people;
    for (std::size_t i = 0; i < draft.roles.size(); ++i) people.push_back(castOf(i));
    stage::open(std::make_shared<const Pack>(draft), std::make_shared<const std::filesystem::path>(chosen), std::move(people));
    scene = stage::status();
}

void Studio::play(double from) {
    openScene();
    if (from >= 0.) stage::seek(from);
    stage::play();
    scene = stage::status();
}

void Studio::remember() {
    undo.push_back(draft);
    if (undo.size() > 100) undo.erase(undo.begin());
    redo.clear();
}

void Studio::changed() {
    draft.tidy();
    dirty = true;
    savedAt = ImGui::GetTime();
    cast.resize(draft.roles.size());
    stage::edit(std::make_shared<const Pack>(draft));
}

void Studio::save() {
    if (!dirty || chosen.empty()) return;
    dirty = false;
    std::string error;
    if (!savePack(chosen, draft, error)) {
        say(error, true);
        dirty = true;
        return;
    }
    for (auto& item : items) if (item.folder == chosen) item.pack = draft;
}

void Studio::back(bool forward) {
    auto& from = forward ? redo : undo;
    auto& to = forward ? undo : redo;
    // Clicks that changed nothing are passed over.
    const auto now = packText(draft);
    while (!from.empty() && packText(from.back()) == now) from.pop_back();
    if (from.empty()) return;
    to.push_back(draft);
    draft = std::move(from.back());
    from.pop_back();
    changed();
}

void Studio::start(std::string name, std::function<library::Result()> work) {
    if (busy()) {
        say("Still busy: " + jobName + ".", true);
        return;
    }
    jobName = std::move(name);
    message.clear();
    try {
        job = std::async(std::launch::async, [work = std::move(work)] {
            try { return work(); }
            catch (const std::exception& error) {
                library::Result failed;
                failed.error = error.what();
                return failed;
            }
        });
    } catch (...) { say("That could not be started.", true); }
}

void pickFiles(const wchar_t* title, const wchar_t* label, const wchar_t* patterns, bool several,
               std::function<void(std::vector<std::filesystem::path>)> done) {
    if (picker) return;
    const auto owner = GetForegroundWindow();
    auto made = std::make_unique<Picker>();
    made->done = std::move(done);
    try {
        made->files = std::async(std::launch::async, showPicker, owner, std::wstring(title), std::wstring(label), std::wstring(patterns), several);
        picker = std::move(made);
    } catch (...) { }
}

void pollPickers() {
    if (!picker || picker->files.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const auto finished = std::move(picker);
    try { finished->done(finished->files.get()); } catch (...) { }
}

bool picking() { return picker != nullptr; }

bool inputText(const char* label, std::string& value, const char* hint) {
    char buffer[512];
    const auto length = (std::min)(value.size(), sizeof buffer - 1);
    std::memcpy(buffer, value.data(), length);
    buffer[length] = 0;
    const bool edited = hint ? ImGui::InputTextWithHint(label, hint, buffer, sizeof buffer) : ImGui::InputText(label, buffer, sizeof buffer);
    if (edited) {
        value = buffer;
        noteText(value);
    }
    return edited;
}

void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("%s", text);
}

void configure(const std::filesystem::path& bin) {
    binFolder = bin;
    const auto key = [&](const wchar_t* name, int fallback) {
        const int value = config::number(L"Keys", name, fallback);
        return (value > 0 && value < 256) || value == numpadEnter ? value : fallback;
    };
    menuKey = key(L"Menu", numpadEnter);
    playKey = key(L"Play", VK_MULTIPLY);
    studioKey = key(L"Studio", VK_SUBTRACT);
    nextKey = key(L"Next", VK_ADD);
    sceneKey = key(L"Scene", VK_DIVIDE);
    userScale = std::clamp(setting(L"InterfaceSize"), 75, 200) / 100.f;
    volume = std::clamp(setting(L"Volume"), 0, 100) / 100.f;
    audioOffset = static_cast<float>(std::clamp(setting(L"AudioOffset") - 1000, -250, 250));
    partners = setting(L"Partners") != 0;
    blockInput = setting(L"BlockGameInput") != 0;
    castReach = static_cast<float>(std::clamp(setting(L"CastReach"), 10, 200));
    holdPlayer = setting(L"HoldPlayer") != 0;
    freeCamera = setting(L"FreeCamera") != 0;
    fadeWhilePlaying = setting(L"FadeWhilePlaying") != 0;
    fadeOpacity = std::clamp(setting(L"FadeOpacity"), 5, 100) / 100.f;
    mmdCamera = setting(L"MmdCamera") != 0;
    gameFieldOfView = static_cast<float>(std::clamp(setting(L"GameFieldOfView"), 20, 120));
    packShots = setting(L"PackShots") != 0;
    cameraTakeBack = static_cast<float>(std::clamp(setting(L"CameraTakeBack"), 0, 30));
    screenEffects = setting(L"ScreenEffects") != 0;
    stage::setScreenEffects(screenEffects);
    sound::setMaster(volume);
    stage::setAudioOffset(audioOffset);
    stage::setPartnerContacts(partners);
    // The library of FAPS Studio 0.1 moves to its new name, piece by piece, over nothing that is there.
    const auto old = bin / L"FAPS Studio", home = bin / L"FAPS";
    std::error_code ignored;
    std::filesystem::create_directories(home, ignored);
    for (const auto* name : {L"Packs", L"Exports", L"Removed", L"Drop animations here", L"Bodies.json", L"Dropped.txt"})
        if (std::filesystem::exists(old / name, ignored) && !std::filesystem::exists(home / name, ignored))
            std::filesystem::rename(old / name, home / name, ignored);
    std::filesystem::remove(old, ignored);  // only when nothing is left in it
    library::setHome(home);
}

}

// ---- Overlay -------------------------------------------------------------------------------------

namespace ml::gui {
using namespace faps;
using namespace faps::ui;

void InitStyle(float value) {
    auto& s = studio();
    s.scale = std::clamp(value, .55f, 3.f);
    skin::style(s.scale);
    auto& io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.ConfigFlags = (io.ConfigFlags & ~ImGuiConfigFlags_NavEnableGamepad) | ImGuiConfigFlags_NavEnableKeyboard;
    // The pointer is drawn by ImGui itself (MouseDrawCursor), in every shape: so windows that can be sized can be from
    // their edges too, and show it.
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    io.ConfigWindowsResizeFromEdges = true;
    io.Fonts->Clear();
    s.body = s.title = s.strong = nullptr;
    char windows[MAX_PATH]{};
    GetWindowsDirectoryA(windows, MAX_PATH);
    const auto fonts = std::string(windows) + "\\Fonts\\";
    static const ImWchar glyphs[]{0x20, 0xff, 0x100, 0x17f, 0x370, 0x3ff, 0x400, 0x4ff, 0x2000, 0x206f, 0};
    // Characters names use beyond those (an MMD file's Japanese) are merged into each font from Windows' fonts for
    // them: the Japanese first, then Korean, and Chinese for characters the Japanese lacks. Only those characters, so
    // the atlas stays small.
    static ImVector<ImWchar> extra;
    extra.clear();
    bool hangul = false;
    {
        std::lock_guard lock(glyphLock);
        for (const auto c : extraGlyphs) {
            extra.push_back(c);
            extra.push_back(c);
            hangul = hangul || (c >= 0x1100 && c < 0x1200) || (c >= 0x3130 && c < 0x3190) || (c >= 0xac00 && c < 0xd7b0);
        }
        glyphsAdded = false;
    }
    extra.push_back(0);
    const auto merge = [&](float size) {
        if (extra.Size <= 1) return;
        std::vector<std::string> files{std::filesystem::exists(fonts + "YuGothM.ttc") ? "YuGothM.ttc" : "msgothic.ttc"};
        if (hangul) files.push_back("malgun.ttf");
        if (hanFallback) files.push_back("msyh.ttc");
        for (const auto& file : files) {
            const auto* data = fontData(fonts + file);
            if (!data) continue;
            ImFontConfig config;
            config.MergeMode = true;
            config.FontDataOwnedByAtlas = false;
            config.OversampleH = config.OversampleV = 1;
            io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(data->data()), static_cast<int>(data->size()), size, &config, extra.Data);
        }
    };
    if (std::filesystem::exists(fonts + "segoeui.ttf")) s.body = io.Fonts->AddFontFromFileTTF((fonts + "segoeui.ttf").c_str(), 16 * s.scale, nullptr, glyphs);
    if (!s.body) {
        ImFontConfig config;
        config.SizePixels = 16 * s.scale;
        s.body = io.Fonts->AddFontDefault(&config);
    }
    merge(16 * s.scale);
    if (std::filesystem::exists(fonts + "segoeuib.ttf")) {
        s.title = io.Fonts->AddFontFromFileTTF((fonts + "segoeuib.ttf").c_str(), 20 * s.scale, nullptr, glyphs);
        merge(20 * s.scale);
        s.strong = io.Fonts->AddFontFromFileTTF((fonts + "segoeuib.ttf").c_str(), 16 * s.scale, nullptr, glyphs);
        merge(16 * s.scale);
    }
    if (!s.title) s.title = s.body;
    if (!s.strong) s.strong = s.body;
    io.FontDefault = s.body;
    skin::art(s.scale);
    // Chinese characters the Japanese font has no drawing for: once, with the Chinese font as well.
    if (!hanFallback && s.body && std::filesystem::exists(fonts + "msyh.ttc")) {
        for (int i = 0; i + 1 < extra.Size && !hanFallback; i += 2)
            hanFallback = extra[i] >= 0x3400 && extra[i] < 0xa000 && !s.body->FindGlyphNoFallback(extra[i]);
        if (hanFallback) InitStyle(value);
    }
}

void SetDisplayHeight(float height) {
    displayScale = std::clamp(height / 1080.f, .75f, 2.f);
    const auto next = displayScale * userScale;
    pendingScale = std::fabs(next - studio().scale) > .025f ? next : 0.f;
}
bool FontsNeedRebuild() {
    std::lock_guard lock(glyphLock);
    return pendingScale > 0 || glyphsAdded;
}
void RebuildFonts() {
    const auto value = pendingScale > 0 ? pendingScale : studio().scale;
    pendingScale = 0;
    InitStyle(value);
}
bool WantsDraw() { return studio().anyOpen() || hudShown || performing; }
void FeedInput() { input::FeedInput(ImGui::GetIO()); }
ScreenPass CurrentScreen(float aspect) {
    ScreenPass pass;
    if (!screenEffects) return pass;
    const auto look = stage::screenLook();
    if (!look.any()) return pass;
    const auto finite = [](float v, float fallback) { return std::isfinite(v) ? v : fallback; };
    pass.on = true;
    pass.aberration = std::clamp(finite(look.aberration, 0.f), 0.f, 1.f);
    pass.saturation = std::clamp(finite(look.saturation, 1.f), 0.f, 4.f);
    pass.exposure = std::exp2(std::clamp(finite(look.exposure, 0.f), -8.f, 8.f));
    const float warm = std::clamp(finite(look.warmth, 0.f), -1.f, 1.f);
    pass.gain[0] = 1.f + .12f * warm;
    pass.gain[1] = 1.f + .02f * warm;
    pass.gain[2] = 1.f - .2f * warm;
    pass.contrast = std::clamp(finite(look.contrast, 1.f), .1f, 4.f);
    pass.hue = finite(look.hue, 0.f) * 3.14159265f / 180.f;
    pass.vignette = std::clamp(finite(look.vignette, 0.f), 0.f, 1.f);
    pass.bars = std::clamp(finite(look.bars, 0.f), 0.f, .45f);
    for (int i = 0; i < 3; ++i) {
        pass.fade[i] = std::clamp(finite(look.fadeColour[static_cast<std::size_t>(i)], 0.f), 0.f, 1.f);
        pass.tint[i] = std::clamp(finite(look.tintColour[static_cast<std::size_t>(i)], 1.f), 0.f, 1.f);
    }
    pass.fade[3] = std::clamp(finite(look.fade, 0.f), 0.f, 1.f);
    pass.tint[3] = std::clamp(finite(look.tint, 0.f), 0.f, 1.f);
    pass.blur = std::clamp(finite(look.blur, 0.f), 0.f, .08f);
    pass.grading = std::abs(pass.saturation - 1.f) > 1e-4f || std::abs(pass.exposure - 1.f) > 1e-4f || warm != 0.f ||
                   std::abs(pass.contrast - 1.f) > 1e-4f || pass.hue != 0.f || pass.vignette > 0.f || pass.bars > 0.f ||
                   pass.fade[3] > 0.f || pass.tint[3] > 0.f;
    // The focus: the part's place seen through the free camera, with the game's field of view; the circle kept sharp is
    // the focus's radius at that distance. Out of view, or with the game's own camera, the middle of the screen.
    const float focusBlur = std::clamp(finite(look.focusBlur, 0.f), 0.f, .08f);
    if (focusBlur > 0.f) {
        pass.focusBlur = focusBlur;
        pass.focusRadius = .12f;
        pass.focusFeather = .1f;
        std::array<float, 3> eye{}, forward{}, up{}, right{};
        if (look.focusPlaced && camera::view(eye, forward, up, right)) {
            const float tanHalf = std::tan(std::clamp(gameFieldOfView, 20.f, 120.f) * 3.14159265f / 360.f);
            float away[3], depth = 0.f, across = 0.f, high = 0.f;
            for (std::size_t i = 0; i < 3; ++i) away[i] = look.focusPlace[i] - eye[i];
            for (std::size_t i = 0; i < 3; ++i) {
                depth += away[i] * forward[i];
                across += away[i] * right[i];
                high += away[i] * up[i];
            }
            if (depth > .1f) {
                pass.focus[0] = .5f + .5f * across / (depth * tanHalf * aspect);
                pass.focus[1] = .5f - .5f * high / (depth * tanHalf);
                pass.focusRadius = std::clamp(look.focusRadius / (2.f * depth * tanHalf), .005f, .8f);
                pass.focusFeather = (std::max)(pass.focusRadius * 1.5f, .04f);
            }
        }
    }
    return pass;
}

void PollToggle() {
    static bool begun = false, menuBefore = false, playBefore = false, studioBefore = false, nextBefore = false;
    static ULONGLONG nextLook = 0;
    const auto now = GetTickCount64();
    auto& s = studio();
    if (!begun) {
        begun = true;
        setFrameTick(&stage::tick);
        stage::prepareRigs(binFolder.parent_path());
        s.refresh();
    }
    s.scene = stage::status();
    applyRequests();
    // The pose steps are routed as soon as the game is ready, whichever window is open, or none.
    if (addresses()) {
        std::string ignored;
        ensurePoseRoutes(ignored);
        camera::prepare();
        objects::prepare();
    }
    if (now >= nextLook) {
        nextLook = now + (s.anyOpen() ? 1000 : 3000);
        if (s.anyOpen() && addresses()) {
            s.nearby = nearbyCharacters(castReach);
            s.fillCast();
        }
        if (!playerActor() && s.anyOpen() && s.nearby.size()) s.nearby.clear();
    }
    // Keys wait while something is typed or a file is picked.
    const bool typing = picking() || (ImGui::GetCurrentContext() && s.anyOpen() && ImGui::GetIO().WantTextInput);
    const bool menu = keyPressed(menuKey, menuBefore), playing = keyPressed(playKey, playBefore), timeline = keyPressed(studioKey, studioBefore),
               next = keyPressed(nextKey, nextBefore);
    if (!typing) {
        if (menu) toggleAll();
        if (playing) s.playOpen = !s.playOpen;
        if (timeline) s.studioOpen = !s.studioOpen;
        if (next) stage::trigger();
    }
    // Play or pause on release; held, it stops.
    static ULONGLONG sceneSince = 0;
    static bool sceneHeld = false;
    const bool sceneDown = !typing && sceneKey != numpadEnter && State::ForegroundIsOurs() && (input::AsyncKeyRaw(sceneKey) & 0x8000);
    if (sceneDown && !sceneSince) {
        sceneSince = now;
        sceneHeld = false;
    }
    if (sceneDown && !sceneHeld && now - sceneSince > 600) {
        sceneHeld = true;
        stage::close();
    }
    if (!sceneDown && sceneSince) {
        sceneSince = 0;
        if (!sceneHeld && !typing) {
            if (s.scene.playing) stage::pause();
            else {
                if (!s.scene.open && addresses()) {
                    s.nearby = nearbyCharacters(castReach);
                    s.fillCast();
                }
                if (s.scene.open || canPlay()) s.play();
            }
        }
    }
    hudShown = !s.anyOpen() && s.scene.open && (s.scene.waiting || s.scene.pending) && !triggers::promptHidden();
    // A scene holds the player and, when wanted, hands the camera over to fly; Stop gives both back.
    // Only while the scene plays: a finished scene, or a game asked to close, gives keys, mouse and camera back.
    if (State::Get().closeRequested.exchange(false) && s.scene.open) {
        LOG("The game is closing: the scene stops and gives the keys back.");
        stage::close();
        s.scene.open = false;
    }
    const bool perform = s.scene.open && !s.scene.finished && (holdPlayer || freeCamera) && playerActor();
    if (perform != performing) {
        performing = perform;
        if (performing && freeCamera) camera::start();
        if (!performing) camera::stop();
    }
    if (performing && !freeCamera && camera::active()) camera::stop();
    if (performing && freeCamera && !camera::active()) camera::start();
    if (s.anyOpen() && drops.valid() && drops.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto results = drops.get();
            std::size_t made = 0;
            std::string problem;
            for (const auto& result : results) {
                if (!result.folder.empty()) ++made;
                else problem = result.error;
            }
            if (made) s.say("Imported " + std::to_string(made) + " from the drop folder.");
            if (!problem.empty()) s.say(problem, true);
            if (!results.empty()) s.refresh();
        } catch (...) { }
    }
    if (s.job.valid() && s.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto result = s.job.get();
            if (result.folder.empty()) s.say(result.error.empty() ? "That did not work." : result.error, true);
            else {
                s.say(result.note);
                const bool same = result.folder == s.chosen;
                if (same) {
                    // The pack being edited gained something; anything edited meanwhile stays.
                    s.remember();
                    for (std::size_t i = s.draft.roles.size(); i < result.pack.roles.size(); ++i) s.draft.roles.push_back(result.pack.roles[i]);
                    for (const auto& clip : result.pack.clips)
                        if (std::none_of(s.draft.clips.begin(), s.draft.clips.end(), [&](const Clip& c) { return c.motion == clip.motion; })) s.draft.clips.push_back(clip);
                    for (const auto& item : result.pack.sounds)
                        if (std::none_of(s.draft.sounds.begin(), s.draft.sounds.end(), [&](const Sound& c) { return c.file == item.file; })) s.draft.sounds.push_back(item);
                    // An MMD file's faces and camera too: left out, saving the pack below dropped them again.
                    s.draft.expressions.insert(s.draft.expressions.end(), result.addedExpressions.begin(), result.addedExpressions.end());
                    s.draft.cameras.insert(s.draft.cameras.end(), result.addedCameras.begin(), result.addedCameras.end());
                    s.changed();
                }
                s.refresh();
                if (same) s.save();
                else {
                    s.choose(result.folder);
                    // A search that would hide what was just made is cleared, so the new pack shows in the list, chosen.
                    auto name = result.pack.name, wanted = search;
                    for (auto* text : {&name, &wanted})
                        for (auto& c : *text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                    if (!wanted.empty() && name.find(wanted) == name.npos) search.clear();
                }
            }
        } catch (...) { s.say("That did not work.", true); }
    }
    pollPickers();
    auto& state = State::Get();
    // A scene that holds the player keeps the game from their keys and mouse even with every window closed.
    const bool wants = s.anyOpen() || hudShown || performing;
    if (state.menuOpen.exchange(wants) != wants) {
        if (wants) input::MenuOpened();
        else {
            s.save();
            input::MenuClosed();
        }
    }
    static bool openBefore = false;
    if (s.anyOpen() && !openBefore && !drops.valid()) {
        try { drops = std::async(std::launch::async, [] { return library::importDropped(); }); } catch (...) { }
    }
    openBefore = s.anyOpen();
    static bool studioWas = false;
    if (studioWas && !s.studioOpen) s.save();
    studioWas = s.studioOpen;
}

void Render() {
    if (!WantsDraw()) return;
    auto& state = State::Get();
    auto& io = ImGui::GetIO();
    state.lastDrawAt = GetTickCount();
    auto& s = studio();
    io.MouseDrawCursor = s.anyOpen();
    panelHovered = false;
    for (auto& panel : state.panels) panel.left = panel.top = panel.right = panel.bottom = 0;
    if (s.anyOpen()) {
        if (s.mainOpen) drawMain();
        if (s.playOpen) drawPlay();
        if (s.studioOpen) drawStudio();
        if (s.settingsOpen) drawSettings();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
            s.mainOpen = true;  // so that toggling puts everything away
            toggleAll();
        }
    } else if (hudShown) drawHud();
    // Escape with every window closed stops the scene, so the game's own menus are always one key away.
    if (performing && !s.anyOpen() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) stage::close();
    if (performing && freeCamera && !s.anyOpen()) drawCameraHint();
    // While a scene plays, the windows fade to see-through - all but their play and pause buttons - so the scene shows.
    // They come back while the mouse moves over them or anything in them is in use, and when the scene pauses or ends.
    {
        static float shown = 1.f;
        static double movedAt = -10.;
        if (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f || ImGui::IsAnyMouseDown()) movedAt = ImGui::GetTime();
        const bool inUse = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || io.WantTextInput;
        const bool looking = panelHovered && ImGui::GetTime() - movedAt < 1.5;
        const float target = s.scene.playing && fadeWhilePlaying && !inUse && !looking ? fadeOpacity : 1.f;
        shown += (target - shown) * (1.f - std::exp(-io.DeltaTime * (target < shown ? 5.f : 14.f)));
        if (std::fabs(shown - target) < .004f) shown = target;
        skin::fade(shown, fadeOpacity);
    }
    // The camera while a scene plays: mouse looks (with a window open, while the right button is held), WASD moves.
    // The director decides who has the view - the user, another mod's rig, a placed shot, the MMD camera - and the
    // user's moving or looking always takes it, for as long as they keep at it and a while after.
    {
        static bool directing = false;
        if (performing && camera::active()) {
            float dx = 0.f, dy = 0.f;
            ml::input::TakeMouseDelta(dx, dy);
            const bool look = !s.anyOpen() || ml::input::RightButtonDown();
            const bool keys = State::ForegroundIsOurs() && !io.WantTextInput;
            const auto down = [&](int key) { return keys && (ml::input::AsyncKeyRaw(key) & 0x8000) != 0; };
            camera::Controls c;
            c.forward = (down('W') ? 1.f : 0.f) - (down('S') ? 1.f : 0.f);
            c.right = (down('D') ? 1.f : 0.f) - (down('A') ? 1.f : 0.f);
            c.up = (down(VK_SPACE) ? 1.f : 0.f) - (down(VK_CONTROL) ? 1.f : 0.f);
            c.fast = down(VK_SHIFT);
            c.slow = down(VK_MENU);
            if (look) {
                c.turnRight = dx * .0022f;
                c.turnUp = -dy * .0022f;
            }
            // A nudge of the mouse is not a look: a few pixels' drift leaves a shot alone.
            const bool touched = c.forward != 0.f || c.right != 0.f || c.up != 0.f || (look && std::abs(dx) + std::abs(dy) > 3.f);
            director::Options options;
            options.mmd = mmdCamera;
            options.shots = packShots;
            options.fieldOfView = gameFieldOfView;
            options.takeBack = cameraTakeBack;
            options.scene = s.scene.serial;
            director::update(io.DeltaTime, c, touched, options);
            directing = true;
        } else if (directing) {
            director::reset();
            directing = false;
        }
    }
    if (s.dirty && ImGui::GetTime() - s.savedAt > .8) s.save();
    // Blocked (as made), the game gets no keys, mouse or controller while F.A.P.S is open, so reaching for a window never
    // turns its camera; keys held as the block starts are let go for the game. Otherwise the mouse turns the game's camera
    // away from the panels, and the player's keys wait while they perform.
    if (state.blockGameInput.exchange(blockInput) != blockInput && blockInput) input::InputModeChanged();
    // While a scene holds the player, the game gets neither keys nor mouse.
    state.mouseActive = panelHovered || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || (performing && holdPlayer) ||
                        (performing && camera::active());
    // The open panel has the keyboard: arrows and Tab move through it, Enter chooses.
    state.textEditing = s.anyOpen() || (performing && (holdPlayer || camera::active()));
}

}

namespace faps::ui {
namespace {
std::mutex requestLock;
std::array<int, 4> windowWanted{-1, -1, -1, -1};
std::array<std::atomic<bool>, 4> windowNow{};
std::filesystem::path chooseWanted;
bool libraryDirty = false;
std::filesystem::path changedFolder;
}

void requestWindow(int window, bool shown) {
    std::lock_guard guard(requestLock);
    if (window >= 0 && window < 4) windowWanted[static_cast<std::size_t>(window)] = shown;
}
bool windowShown(int window) { return window >= 0 && window < 4 && windowNow[static_cast<std::size_t>(window)].load(); }
void requestChoose(const std::filesystem::path& folder) {
    std::lock_guard guard(requestLock);
    chooseWanted = folder;
}
void libraryChanged(const std::filesystem::path& folder) {
    std::lock_guard guard(requestLock);
    libraryDirty = true;
    changedFolder = folder;
}
void setVolume(float value) {
    volume = std::isfinite(value) ? std::clamp(value, 0.f, 1.f) : 1.f;
    sound::setMaster(volume);
    saveSetting(L"Volume", static_cast<int>(volume * 100.f));
}
void setAudioOffset(float milliseconds) {
    audioOffset = std::isfinite(milliseconds) ? std::clamp(milliseconds, -250.f, 250.f) : 0.f;
    stage::setAudioOffset(audioOffset);
    saveSetting(L"AudioOffset", static_cast<int>(audioOffset) + 1000);
}
void setPartnerContacts(bool on) {
    partners = on;
    stage::setPartnerContacts(on);
    saveSetting(L"Partners", on);
}

bool uiSetting(const char* key, float& value) {
    const std::string k = key ? key : "";
    if (k == "InterfaceSize") value = userScale * 100.f;
    else if (k == "Volume") value = volume * 100.f;
    else if (k == "AudioOffset") value = audioOffset;
    else if (k == "Partners") value = partners ? 1.f : 0.f;
    else if (k == "BlockGameInput") value = blockInput ? 1.f : 0.f;
    else if (k == "CastReach") value = castReach;
    else if (k == "HoldPlayer") value = holdPlayer ? 1.f : 0.f;
    else if (k == "FreeCamera") value = freeCamera ? 1.f : 0.f;
    else if (k == "FadeWhilePlaying") value = fadeWhilePlaying ? 1.f : 0.f;
    else if (k == "FadeOpacity") value = fadeOpacity * 100.f;
    else if (k == "MmdCamera") value = mmdCamera ? 1.f : 0.f;
    else if (k == "GameFieldOfView") value = gameFieldOfView;
    else if (k == "PackShots") value = packShots ? 1.f : 0.f;
    else if (k == "CameraTakeBack") value = cameraTakeBack;
    else if (k == "ScreenEffects") value = screenEffects ? 1.f : 0.f;
    else return false;
    return true;
}

bool setUiSetting(const char* key, float value) {
    const std::string k = key ? key : "";
    if (!std::isfinite(value)) return false;
    if (k == "InterfaceSize") {
        userScale = std::clamp(value, 75.f, 200.f) / 100.f;
        pendingScale = displayScale * userScale;
        saveSetting(L"InterfaceSize", static_cast<int>(userScale * 100.f));
    } else if (k == "Volume") setVolume(value / 100.f);
    else if (k == "AudioOffset") setAudioOffset(value);
    else if (k == "Partners") setPartnerContacts(value >= .5f);
    else if (k == "CastReach") {
        castReach = std::round(std::clamp(value, 10.f, 200.f));
        saveSetting(L"CastReach", static_cast<int>(castReach));
    } else if (k == "BlockGameInput") {
        blockInput = value >= .5f;
        saveSetting(L"BlockGameInput", blockInput);
    } else if (k == "HoldPlayer") {
        holdPlayer = value >= .5f;
        saveSetting(L"HoldPlayer", holdPlayer);
    } else if (k == "FreeCamera") {
        freeCamera = value >= .5f;
        saveSetting(L"FreeCamera", freeCamera);
    } else if (k == "FadeWhilePlaying") {
        fadeWhilePlaying = value >= .5f;
        saveSetting(L"FadeWhilePlaying", fadeWhilePlaying);
    } else if (k == "FadeOpacity") {
        fadeOpacity = std::clamp(value, 5.f, 100.f) / 100.f;
        saveSetting(L"FadeOpacity", static_cast<int>(std::lround(fadeOpacity * 100.f)));
    } else if (k == "MmdCamera") {
        mmdCamera = value >= .5f;
        saveSetting(L"MmdCamera", mmdCamera);
    } else if (k == "GameFieldOfView") {
        gameFieldOfView = std::round(std::clamp(value, 20.f, 120.f));
        saveSetting(L"GameFieldOfView", static_cast<int>(gameFieldOfView));
    } else if (k == "PackShots") {
        packShots = value >= .5f;
        saveSetting(L"PackShots", packShots);
    } else if (k == "CameraTakeBack") {
        cameraTakeBack = std::round(std::clamp(value, 0.f, 30.f));
        saveSetting(L"CameraTakeBack", static_cast<int>(cameraTakeBack));
    } else if (k == "ScreenEffects") {
        screenEffects = value >= .5f;
        saveSetting(L"ScreenEffects", screenEffects);
        stage::setScreenEffects(screenEffects);
    } else return false;
    return true;
}

// The Studio's place under [Studio] in FAPS\Settings.ini, in ten-thousandths of the screen.
bool studioPlace(float& x, float& y, float& width, float& height) {
    const auto read = [](const wchar_t* key) { return config::number(L"Studio", key, -1); };
    const int px = read(L"X"), py = read(L"Y"), pw = read(L"Width"), ph = read(L"Height");
    if (px < 0 || py < 0 || pw <= 0 || ph <= 0) return false;
    x = std::clamp(px / 10000.f, 0.f, .95f);
    y = std::clamp(py / 10000.f, 0.f, .95f);
    width = std::clamp(pw / 10000.f, .1f, 1.f);
    height = std::clamp(ph / 10000.f, .1f, 1.f);
    return true;
}

void saveStudioPlace(float x, float y, float width, float height) {
    const auto write = [](const wchar_t* key, float share) {
        config::write(L"Studio", key, std::to_wstring(std::lround(std::clamp(share, 0.f, 1.f) * 10000.f)));
    };
    write(L"X", x);
    write(L"Y", y);
    write(L"Width", width);
    write(L"Height", height);
}

// What other mods asked for since the last frame.
void applyRequests() {
    auto& s = studio();
    std::array<int, 4> wanted;
    std::filesystem::path choose, changed;
    bool dirty = false;
    {
        std::lock_guard guard(requestLock);
        wanted = windowWanted;
        windowWanted = {-1, -1, -1, -1};
        choose.swap(chooseWanted);
        dirty = libraryDirty;
        libraryDirty = false;
        changed.swap(changedFolder);
    }
    bool* open[]{&s.mainOpen, &s.playOpen, &s.studioOpen, &s.settingsOpen};
    for (std::size_t i = 0; i < 4; ++i)
        if (wanted[i] >= 0) *open[i] = wanted[i] != 0;
    if (dirty) {
        s.refresh();
        // The pack on show is read again unless it has edits of its own waiting.
        if (!changed.empty() && changed == s.chosen && !s.dirty) {
            const auto keep = s.chosen;
            s.chosen.clear();
            s.choose(keep);
        } else if (!s.chosen.empty() && std::none_of(s.items.begin(), s.items.end(), [&](const auto& item) { return item.folder == s.chosen; })) {
            s.choose({});
        }
    }
    if (!choose.empty()) s.choose(choose);
    for (std::size_t i = 0; i < 4; ++i) windowNow[i] = *open[i];
}

void panelBounds(std::size_t index) { bounds(index); }
float upperWindowsBottom() {
    // Drawn before the Studio each frame, so this frame's.
    const auto& panels = ml::State::Get().panels;
    return (std::max)(panels[0].bottom, panels[1].bottom);
}
void showPanel(bool open) {
    if (studio().mainOpen != open) toggleAll();
}
}
