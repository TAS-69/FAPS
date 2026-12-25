#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <ShObjIdl.h>
#include <shellapi.h>
#include <wrl/client.h>

#include "cast_panel.h"
#include "flags.h"
#include "library_panel.h"
#include "menu.h"
#include "news.h"
#include "skin.h"
#include "studio.h"
#include "words.h"

#include "../core/lang.h"
#include "../core/mmd.h"
#include "../core/pov.h"
#include "../core/shelf.h"
#include "../core/skyrim.h"
#include "../game/addresses.h"
#include "../game/camera.h"
#include "../game/compat.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/hud.h"
#include "../game/keys.h"
#include "../game/language.h"
#include "../game/pose.h"
#include "../game/sound.h"
#include "../game/triggers.h"
#include "../game/objects.h"
#include "../game/outsiders.h"
#include "../game/wardrobe.h"
#include "../game/watch.h"
#include "../overlay/core/log.h"
#include "../overlay/core/state.h"
#include "../overlay/gui/menu.h"
#include "../overlay/hooks/input.h"
#include "../version.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#pragma comment(lib, "shell32.lib")

namespace faps::ui {
void applyRequests();
namespace {
std::filesystem::path binFolder;
constexpr int numpadEnter = keys::numpadEnter;
// F.A.P.S's keys, as keys::actions lists them; set in Settings, they change at once.
keys::Set keySet = keys::made();
int &menuKey = keySet[0], &playKey = keySet[1], &studioKey = keySet[2], &nextKey = keySet[3], &sceneKey = keySet[4], &cameraKey = keySet[5], &exactKey = keySet[6],
    &gearKey = keySet[7], &hudKey = keySet[8];
// One more key that opens F.A.P.S, for a keyboard without Menu's, until the player has keys of their own (keys.h).
keys::Emergency emergency;
bool hudShown = false;
bool keptPlay = true, keptStudio = false, keptSettings = false;  // open when everything was last put away
float displayScale = 1.f, userScale = 1.f, pendingScale = 0.f;
// While F.A.P.S is open the game gets no keys, mouse or controller (as made); off, the mouse turns its camera away from
// the windows.
bool blockInput = true;
// How far, in metres, the cast lists look for characters.
float castReach = 60.f;
bool holdPlayer = true, freeCamera = true;
// The picture cleared while filming, by one switch (Settings, the Play window's tick and the HUD key are the same), and
// what it takes away, chosen in Settings: the game's HUD, F.A.P.S's line of camera keys (all but showCameraHint), the
// Next button, and what F.A.P.S says over the picture.
bool hideGameHud = true, showCameraHint = true, hudHidesGame = true, hudHidesNext = false, hudHidesNotes = false;
bool cleared(bool part) { return hideGameHud && part; }
// While a scene plays the windows fade to see-through, all but the play and pause buttons, to this share of themselves.
bool fadeWhilePlaying = true;
float fadeOpacity = .2f;
// A pack's MMD camera directs the free camera (off unless chosen); the game's vertical field of view, for its lens.
bool mmdCamera = false;
float gameFieldOfView = 45.f;  // only until the game's own has been read (fieldOfViewNow)
bool mmdLens = true;           // MMD cameras film through their own field of view
// MMD cameras corrected (game/stage.h, CameraCorrection), as every pack has it unless given its own in the Play window
// (kept in Library.json, below): off as made, Auto ticked for when it is on, and the player's own offset, centimetres.
bool mmdCorrect = false, mmdCorrectAuto = true;
float mmdCorrectOffset = 0.f;
// A pack's placed shots direct the free camera; the seconds a director waits once the user leaves the camera still.
bool packShots = true;
float cameraTakeBack = 3.f;
// First person: the view from a role's own eyes while a scene plays with the free camera (game/director.h). Whose
// eyes: 0 the role the player is cast in (the first role cast when they are not in the scene), N the scene's role N.
// The rest is how that view feels (core/pov.h); here a level horizon turns round with the head unless switched off.
bool firstPerson = false;
int firstPersonRole = 0;
pov::Settings povSettings = [] {
    pov::Settings made;
    made.turnWithHead = true;
    return made;
}();
// While first person has the view, the viewer's own headgear is hidden, and (a trial) their head, hair and face.
bool povHideHeadgear = true, povHideHead = false;
// The game is asked not to hide characters the free camera comes close to (camera::keepCloseCharacters). First person
// asks for it by itself while it has the view.
bool keepClose = true;
// A pack's screen effects (and other mods') change the game's picture.
bool screenEffects = true;
// Everyone moves exactly as the animation has them, nothing bent for touch (stage::setExactAlignment). The Play window
// and the Exact key switch it.
bool exactAlignment = false;
// Packs played from here go round with no break at the seam (stage::setLooping), as every pack has it unless given its
// own in the Play window (kept in Library.json, below).
bool loopPacks = false;
// Stages waiting for their button move on by themselves (stage::setMovesOn): 0 never, 1 after so many times round, 2
// after so many seconds. And the pace packs are played at from here (stage::setPace), which is for this sitting alone: a
// scene found at half speed a week later would look broken.
int autoNext = 0, autoNextLaps = 3;
float autoNextSeconds = 15.f;
float playPace = 1.f;
constexpr float slowest = .1f, fastest = 2.f;
// The free camera: how fast it flies and how far the mouse turns it, as multiples. First person has its own.
float cameraPace = 1.f, cameraSensitivity = 1.f;
constexpr float slowestFlight = .25f, fastestFlight = 4.f;
ULONGLONG cameraPaceKept = 0;  // when a speed set with the wheel is written into Settings.ini; 0: nothing to write
// The keys' page of the first window (drawKeys), by the player's choice: 0 none, so it shows only when the emergency key
// opened F.A.P.S; 1 shown; 2 hidden, whichever key opened it.
int keysPage = 0;
// The welcome, at the top of the first window, from F.A.P.S's first start until it is put away (Welcome under [Settings]
// in Settings.ini, there only meanwhile).
bool welcome = false;
bool performing = false;  // a scene is open: the player is held and the camera may fly
float audioOffset = 0.f, volume = 1.f;
bool partners = true;
bool panelHovered = false;
bool opened = false;  // a window is open after none was, and not drawn since
std::vector<std::filesystem::path> waitingFiles;  // Several files picked: together or apart?
std::future<std::vector<library::Result>> drops;

using skin::bad;
using skin::gold;
using skin::good;
using skin::quiet;

// Characters beyond Segoe UI's Latin, Greek and Cyrillic that names use, for the fonts to take from Windows' own.
std::mutex glyphLock;
std::vector<ImWchar> extraGlyphs;  // sorted
std::vector<ImWchar> wordGlyphs;   // sorted: those of F.A.P.S's own words in the language chosen, however many names there are
std::vector<ImWchar> tongueGlyphs; // the same without the names of other languages (noteWords): what tells whether there is a font for it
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
                                                         {L"ScreenEffects", 1},    {L"HideGameHud", 1},
                                                         {L"ShowCameraHint", 1}};
    for (const auto& [name, value] : made)
        if (std::wcscmp(name, key) == 0) return value;
    return 0;
}
// Read from FAPS\Settings.ini, then FAPS.ini; saved to Settings.ini, which DMM updates leave alone (config.h).
void saveSetting(const wchar_t* key, int value) { config::save(L"Settings", key, value, settingMade(key)); }
int setting(const wchar_t* key) { return config::number(L"Settings", key, settingMade(key)); }

// First person's settings, the close-character switch and those added since, a row each: the [Settings] key (FAPS.ini's, and the SDK's
// after "Settings."), where the value lives, and what it may be and is as made. A switch is 0 or 1, the role a whole
// number, the rest numbers with a fraction, kept in the files as they are shown (centimetres, degrees, seconds).
struct Extra {
    const wchar_t* key;
    const char* name;
    bool* flag;
    int* whole;
    float* number;
    float low, high, made;
};
const Extra extras[]{
    {L"FirstPerson", "FirstPerson", &firstPerson, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"FirstPersonRole", "FirstPersonRole", nullptr, &firstPersonRole, nullptr, 0.f, 16.f, 0.f},
    {L"FirstPersonHeadTracking", "FirstPersonHeadTracking", &povSettings.headTracking, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"FirstPersonTurnWithHead", "FirstPersonTurnWithHead", &povSettings.turnWithHead, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"FirstPersonEyeUp", "FirstPersonEyeUp", nullptr, nullptr, &povSettings.eyeUp, pov::eyeRange.low, pov::eyeRange.high, 0.f},
    {L"FirstPersonEyeForward", "FirstPersonEyeForward", nullptr, nullptr, &povSettings.eyeForward, pov::eyeRange.low, pov::eyeRange.high, 0.f},
    {L"FirstPersonEyeSide", "FirstPersonEyeSide", nullptr, nullptr, &povSettings.eyeSide, pov::eyeRange.low, pov::eyeRange.high, 0.f},
    {L"FirstPersonSensitivity", "FirstPersonSensitivity", nullptr, nullptr, &povSettings.sensitivity, pov::sensitivityRange.low,
     pov::sensitivityRange.high, 1.f},
    {L"FirstPersonInvertY", "FirstPersonInvertY", &povSettings.invertY, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"FirstPersonLookYaw", "FirstPersonLookYaw", nullptr, nullptr, &povSettings.yawLimit, pov::yawLimitRange.low, pov::yawLimitRange.high, 90.f},
    {L"FirstPersonLookPitch", "FirstPersonLookPitch", nullptr, nullptr, &povSettings.pitchLimit, pov::pitchLimitRange.low, pov::pitchLimitRange.high,
     60.f},
    {L"FirstPersonSmoothing", "FirstPersonSmoothing", nullptr, nullptr, &povSettings.smooth, pov::smoothRange.low, pov::smoothRange.high, 0.f},
    {L"FirstPersonAboveFloor", "FirstPersonAboveFloor", &povSettings.aboveFloor, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"FirstPersonFloorMargin", "FirstPersonFloorMargin", nullptr, nullptr, &povSettings.floorMargin, pov::floorMarginRange.low,
     pov::floorMarginRange.high, 5.f},
    {L"FirstPersonHideHeadgear", "FirstPersonHideHeadgear", &povHideHeadgear, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"FirstPersonHideHead", "FirstPersonHideHead", &povHideHead, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"KeepCloseCharacters", "KeepCloseCharacters", &keepClose, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"MmdCameraCorrect", "MmdCameraCorrect", &mmdCorrect, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"MmdCameraAuto", "MmdCameraAuto", &mmdCorrectAuto, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"MmdCameraOffset", "MmdCameraOffset", nullptr, nullptr, &mmdCorrectOffset, -60.f, 60.f, 0.f},
    {L"MmdCameraLens", "MmdCameraLens", &mmdLens, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"ExactAlignment", "ExactAlignment", &exactAlignment, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"LoopPacks", "LoopPacks", &loopPacks, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"AutoNext", "AutoNext", nullptr, &autoNext, nullptr, 0.f, 2.f, 0.f},
    {L"AutoNextLaps", "AutoNextLaps", nullptr, &autoNextLaps, nullptr, 1.f, 50.f, 3.f},
    {L"AutoNextSeconds", "AutoNextSeconds", nullptr, nullptr, &autoNextSeconds, 1.f, 600.f, 15.f},
    {L"HudHidesGame", "HudHidesGame", &hudHidesGame, nullptr, nullptr, 0.f, 1.f, 1.f},
    {L"HudHidesNext", "HudHidesNext", &hudHidesNext, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"HudHidesNotes", "HudHidesNotes", &hudHidesNotes, nullptr, nullptr, 0.f, 1.f, 0.f},
    {L"KeysPage", "KeysPage", nullptr, &keysPage, nullptr, 0.f, 2.f, 0.f},
    {L"FreeCameraSpeed", "FreeCameraSpeed", nullptr, nullptr, &cameraPace, slowestFlight, fastestFlight, 1.f},
    {L"FreeCameraSensitivity", "FreeCameraSensitivity", nullptr, nullptr, &cameraSensitivity, .1f, 5.f, 1.f},
};
// The game's own vertical field of view: as read from the game, else as the player has it in Settings.
float fieldOfViewNow() { return camera::gameLens() > 0.f ? camera::gameLens() : gameFieldOfView; }
float extraValue(const Extra& e) { return e.flag ? (*e.flag ? 1.f : 0.f) : e.whole ? static_cast<float>(*e.whole) : *e.number; }
// Takes a value: within its range, and what is not a number as made.
void setExtra(const Extra& e, float value) {
    value = std::isfinite(value) ? std::clamp(value, e.low, e.high) : e.made;
    if (e.flag) *e.flag = value >= .5f;
    else if (e.whole) *e.whole = static_cast<int>(std::lround(value));
    else *e.number = value;
}
void saveExtra(const Extra& e) {
    if (e.number) config::save(L"Settings", e.key, *e.number, e.made);
    else config::save(L"Settings", e.key, static_cast<int>(std::lround(extraValue(e))), static_cast<int>(e.made));
}
// The row a value lives in, to save it by where it is rather than by its key spelt again.
void saveExtra(const void* value) {
    for (const auto& e : extras)
        if (value == e.flag || value == e.whole || value == e.number) return saveExtra(e);
}
void readExtras() {
    for (const auto& e : extras) {
        const auto text = config::text(L"Settings", e.key);
        setExtra(e, text.empty() ? e.made : static_cast<float>(_wtof(text.c_str())));
    }
}

// A key as the windows show it; keys::name has it in English, for FAPS.log and what is kept.
std::string keyName(int key) { return lang::shown(keys::name(key)); }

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

// Files picked to import that are animations or scene files: not music (Skyrim's .xwm and .fuz included) or a clip's
// companion JSON.
bool animationChoice(const std::filesystem::path& file) { return !sound::isPickableSound(file) && !skyrim::isClipMediaPath(file); }

std::size_t animationsIn(const std::vector<std::filesystem::path>& files) {
    return static_cast<std::size_t>(std::count_if(files.begin(), files.end(), animationChoice));
}

// The player's own folders for their packs, as Folders.json has them. The file is kept as Library.json is (shelf::Keeper,
// core/shelf.h): only once it has been read, whole, is it written, and until then no folder is made or changed. Taken
// for no file while another program had it open, as it once was, the next folder made was written over all of them.
folders::Library keptFolders;
shelf::Keeper& packFoldersFile() {
    static shelf::Keeper keeper(config::folder() / L"FAPS" / L"Folders.json",
                                [](const std::string& text) { keptFolders = folders::read(text); }, [] { return folders::write(keptFolders); },
                                [](const std::string& line) { LOG("%s", line.c_str()); });
    return keeper;
}

void libraryList() {
    auto& s = studio();
    if (skin::button(TRL("Import animation"), {0, 0}, skin::Candy::coral)) {
        pickFiles(TRW("Import animations").c_str(), TRW("Animations, Skyrim scene lists and companion audio (FBX, GLB, glTF, VMD, VPD, HKX, JSON, WAV, MP3...)").c_str(),
                  (std::wstring(L"*.fbx;*.glb;*.gltf;*.vmd;*.vpd;*.hkx;*.json;") + sound::pickFilter).c_str(), true, [](auto files) {
            if (files.empty()) return;
            // Music picked with a dance goes with it: only several animations raise the question.
            const auto first = std::find_if(files.begin(), files.end(), animationChoice);
            if (animationsIn(files) <= 1) {
                const auto& named = first != files.end() ? *first : files[0];
                studio().start(TR_SAY("Importing {file}", {"file", mmdName(named, true)}), [files] { return library::importFiles(files, true); });
            } else waitingFiles = std::move(files);
        });
    }
    tip(TR("Import FBX, GLB, glTF, MMD, Skyrim HKX or Skyrim scene lists. MMD takes the camera, faces and music beside it. "
           "Skyrim HKX finds matching sounds and its .faps.json face and sound cues beside the clip."));
    ImGui::SameLine();
    if (skin::button(TRL("Install pack"))) {
        pickFiles(TRW("Install a pack").c_str(), TRW("FAPS packs").c_str(), L"*.fapspack", false, [](auto files) {
            if (files.empty()) return;
            studio().start(TR_SAY("Installing {file}", {"file", files[0].filename().u8string()}), [file = files[0]] {
                library::Result result;
                result.folder = installPack(file, library::packsFolder(), result.error, &result.pack);
                result.whole = true;
                return result;
            });
        });
    }
    if (!s.chosen.empty()) {
        ImGui::SameLine();
        static std::filesystem::path asked;  // the pack the question is about
        if (skin::button(TRL("Remove"))) {
            ImGui::OpenPopup("remove");
            asked = s.chosen;
        }
        // Another pack on show meanwhile, as when an import is done: it is not the one that was to go.
        if (asked != s.chosen && ImGui::BeginPopup("remove")) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        } else if (ImGui::BeginPopup("remove")) {
            ImGui::Text(TR("Remove \"%s\" from the library?"), s.draft.name.c_str());
            ImGui::TextColored(quiet, TR("Its files move to bin64\\FAPS\\Removed."));
            if (skin::button(TRL("Remove it"), {0, 0}, skin::Candy::coral)) {
                stage::close();
                std::string error;
                if (!library::removePack(s.chosen, error)) s.say(error, true);
                else {
                    s.dirty = false;
                    s.choose({});
                    s.refresh();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (skin::button(TRL("Keep it"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (!waitingFiles.empty()) {
        const auto several = animationsIn(waitingFiles);
        ImGui::TextWrapped(TRN(static_cast<long long>(several), "%zu animations: do they play together, one for each character?", "%zu animations: do they play together, one for each character?"), several);
        const auto take = [&](bool together) {
            const auto files = waitingFiles;
            waitingFiles.clear();
            const auto count = static_cast<long long>(animationsIn(files));
            s.start(TRN_SAY(count, "Importing {n} animation", "Importing {n} animations", {"n", count}), [files, together] { return library::importFiles(files, together); });
        };
        if (skin::button(TRL("Together, in sync"), {0, 0}, skin::Candy::coral)) take(true);
        ImGui::SameLine();
        if (skin::button(TRL("Separately"))) take(false);
        ImGui::SameLine();
        if (skin::button(TRL("Cancel"))) waitingFiles.clear();
    }
    libraryPanel();
}


// What a character wears and carries, part by part. Hex Appeal's witches go through Hex Appeal; everyone else's parts are
// hidden by FAPS itself, and other mods that offer it are asked first.
void outfitPopup(std::uintptr_t actor) {
    if (!actor) {
        ImGui::TextUnformatted(TR("Choose a character first."));
        return;
    }
    // Everything at once: for someone in the scene, the scene's to give back (stage::hideGear); for anyone else, as the
    // buttons below.
    if (skin::button(TRL("Hide everything"), {0, 0}, skin::Candy::coral) && !stage::hideGear(actor, true)) stage::runNow("outfit.all", actor, "1");
    tip(TR("Outfit, underwear, weapons and all else they wear or carry, never their body. In a scene it all comes back when the scene ends; "
           "otherwise it stays off until you show it again."));
    ImGui::SameLine();
    if (skin::button(TRL("Show everything")) && !(stage::gearHidden(actor) && stage::hideGear(actor, false))) stage::runNow("outfit.all", actor, "0");
    tip(TR("Everything F.A.P.S hid comes back. What the game itself keeps hidden, such as a sheathed weapon, stays hidden."));
    if (skin::button(TRL("Hide outfit"), {0, 0}, skin::Candy::coral)) stage::runNow("outfit.hide", actor, "1");
    ImGui::SameLine();
    if (skin::button(TRL("Show outfit"))) stage::runNow("outfit.hide", actor, "0");
    ImGui::SameLine();
    if (skin::button(TRL("Hide underwear"))) stage::runNow("outfit.underwear", actor, "1");
    ImGui::SameLine();
    if (skin::button(TRL("Show underwear"))) stage::runNow("outfit.underwear", actor, "0");
    ImGui::SameLine();
    if (skin::button(TRL("Hide weapons"))) stage::runNow("outfit.gear", actor, "1");
    ImGui::SameLine();
    if (skin::button(TRL("Show weapons"))) stage::runNow("outfit.gear", actor, "0");
    const auto parts = wardrobe::parts(actor);
    if (parts.empty()) {
        ImGui::TextColored(quiet, TR("Their parts cannot be read on this game version."));
        return;
    }
    ImGui::TextColored(quiet, TR("Ticked parts show. What you hide here stays hidden until you show it here again; what you show, the game has as before."));
    if (ImGui::BeginChild("parts", {520.f * studio().scale, 300.f * studio().scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        for (const auto group : {wardrobe::Group::outfit, wardrobe::Group::underwear, wardrobe::Group::gear, wardrobe::Group::other, wardrobe::Group::body}) {
            if (std::none_of(parts.begin(), parts.end(), [&](const auto& p) { return p.group == group; })) continue;
            ImGui::SeparatorText(lang::tr(wardrobe::groupName(group)));
            int column = 0;
            for (const auto& part : parts) {
                if (part.group != group) continue;
                if (column++ % 2) beside(260.f);
                bool on = part.visible;
                if (ImGui::Checkbox((part.name + "##" + std::to_string(part.key)).c_str(), &on))
                    stage::runNow(on ? "part.show" : "part.hide", actor, part.name);
            }
        }
    }
    ImGui::EndChild();
}

void castRows() {
    auto& s = studio();
    for (std::size_t role = 0; role < s.draft.roles.size(); ++role) {
        ImGui::PushID(static_cast<int>(role));
        const auto actor = role < s.cast.size() ? s.cast[role] : 0;
        const auto found = std::find_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == actor && actor; });
        castPart(role);
        // A popup stays with the character it was opened for: a Plays change hands the parts out again while it is
        // open, and the boxes and sliders under the pointer must not turn into someone else's.
        static std::vector<decltype(Character::actor)> outfitFor, bodyFor;
        if (outfitFor.size() <= role) outfitFor.resize(role + 1, 0);
        if (bodyFor.size() <= role) bodyFor.resize(role + 1, 0);
        ImGui::SameLine();
        if (skin::button(TRL("Outfit"))) {
            outfitFor[role] = found == s.nearby.end() ? 0 : found->actor;
            ImGui::OpenPopup("outfit");
        }
        tip(TR("Hide or show what this character wears and carries."));
        if (ImGui::BeginPopup("outfit")) {
            const auto who = outfitFor[role];
            outfitPopup(std::any_of(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who && who; }) ? who : 0);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (skin::button(TRL("Body"))) {
            bodyFor[role] = found == s.nearby.end() ? 0 : found->actor;
            ImGui::OpenPopup("body");
        }
        tip(TR("How full this character is, for bodies and meshes that change shape without changing the skeleton."));
        if (ImGui::BeginPopup("body")) {
            const auto who = bodyFor[role];
            const auto mine = std::find_if(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who && who; });
            if (mine == s.nearby.end()) ImGui::TextUnformatted(TR("Choose a character first."));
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
                    static const char* const kinds[]{TR_MARK("Their body decides"), TR_MARK("Men's parts"), TR_MARK("Women's parts")};
                    const auto chosen = library::playsAs(mine->id);
                    int kind = chosen == "male" ? 1 : chosen == "female" ? 2 : 0;
                    ImGui::SetNextItemWidth(180.f * s.scale);
                    // Translators: the parts this character plays: men's, women's, or as their body decides.
                    if (combo(TRL("Plays"), &kind, kinds)) {
                        library::setPlaysAs(mine->id, kind == 1 ? "male" : kind == 2 ? "female" : "");
                        s.fillCast();
                    }
                    const auto model = bodyOf(mine->actor);
                    const auto body = bodySex(model);
                    tip(model.empty() ? TR("Which parts this character is given first when a pack says whose each part is. Their body has not been seen yet.")
                        : body.empty() ? TR("Which parts this character is given first when a pack says whose each part is. F.A.P.S can't tell by their body, so choose here.")
                        : body == "male" ? TR("Which parts this character is given first when a pack says whose each part is. Their body is drawn as a man's.")
                        : TR("Which parts this character is given first when a pack says whose each part is. Their body is drawn as a woman's."));
                }
                row(TRLC("body part", "Chest"), girth.chest);
                row(TRLC("body part", "Waist"), girth.waist);
                row(TRLC("body part", "Hips"), girth.hips);
                row(TRLC("body part", "Thighs"), girth.thighs);
                row(TRLC("body part", "Arms"), girth.arms);
                row(TRLC("body part", "Calves"), girth.calves);
                if (skin::button(TRLC("button", "Reset"))) {
                    girth = {};
                    moved = true;
                }
                ImGui::SameLine();
                if (skin::button(TRL("Fuller body"))) {
                    girth = {1.3f, 1.f, 1.2f, 1.18f, 1.f, 1.1f};
                    moved = true;
                }
                tip(TR("A starting point for curvier replacement bodies, such as Venus."));
                if (moved) {
                    library::saveGirth(mine->id, girth);
                    for (std::size_t r = 0; r < s.cast.size(); ++r)
                        if (s.cast[r] == mine->actor) stage::setCast(r, s.castOf(r));
                }
            }
            ImGui::EndPopup();
        }
        castNote(role);
        ImGui::PopID();
    }
}

bool canPlay() {
    const auto& s = studio();
    return !s.chosen.empty() && !(s.draft.clips.empty() && s.draft.sounds.empty()) &&
        std::any_of(s.cast.begin(), s.cast.end(), [](auto a) { return a != 0; });
}

// Whether a pack goes round by the player's own choice (below, with the player's other choices for single packs), and
// whether the pointer rests on an item, greyed or not.
bool loopOf(const std::string& key);
std::string chosenPackKey();
std::string playingPackKey();
bool greyedHovered();

// What happens when the pack ends; kept with the pack.
void endingChoice() {
    auto& s = studio();
    static const char* const endings[]{TR_MARK("Go back to the start"), TR_MARK("Stay where it ends"), TR_MARK("Loop")};
    int now = static_cast<int>(s.draft.ending);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("At the end"));
    beside(130.f);
    ImGui::SetNextItemWidth(-1);
    if (combo("##ending", &now, endings)) {
        s.remember();
        s.draft.ending = static_cast<Pack::Ending>(now);
        s.changed();
        s.save();
    }
    if (loopOf(chosenPackKey())) {
        if (greyedHovered()) showTip(TR("Loop smoothly is on, so this pack goes round until you stop it. What the pack does at its end is kept for when it is off."));
        return;
    }
    tip(TR("Stay: everyone FAPS can move stands where the animation leaves them. The player goes back to where they stood. "
           "Go back: everyone returns to where they started. Loop: it plays again until you stop it."));
}

// What the button to the next stage says, with its key: the pack's own words for it, or where it has none (core/pack.h) the
// player's language's.
std::string nextButton() {
    const auto& own = studio().scene.button;
    return (own == "Next stage" ? std::string(TRC("button", "Next stage")) : own) + "  (" + keyName(nextKey) + ")###next";
}

// Play, stop and the trigger, as every window that has them shows them.
void transportButtons(bool nextLine) {
    auto& s = studio();
    const auto& scene = s.scene;
    // Their own IDs: the main window's Play row is called "Play" too, and with the same ID a click on this Play went to it.
    ImGui::PushID("transport");
    ImGui::BeginDisabled(!scene.open && !canPlay());
    if (scene.playing) {
        if (skin::playButton(TRLC("button", "Pause"), {96.f * s.scale, 0})) stage::pause();
    } else if (skin::playButton(TRLC("button", "Play"), {96.f * s.scale, 0})) s.play();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!scene.open);
    if (skin::button(TRLC("button", "Stop"))) stage::close();
    ImGui::EndDisabled();
    if (scene.waiting || scene.pending) {
        if (!nextLine) ImGui::SameLine();
        ImGui::BeginDisabled(scene.pending);
        if (skin::button(nextButton().c_str(), {nextLine ? -1.f : 0.f, 0}, skin::Candy::gold)) stage::trigger();
        ImGui::EndDisabled();
    }
    ImGui::PopID();
    // Which stage plays, and which comes when the button is pressed.
    if (scene.open && !scene.sectionName.empty())
        ImGui::TextColored(quiet, "%s", (scene.nextSectionName.empty() ? TRF("Now: {stage}", {"stage", scene.sectionName})
                                                                       : TRF("Now: {stage}    Next: {next}", {"stage", scene.sectionName}, {"next", scene.nextSectionName})).c_str());
}

// ---- Stages, speed and what is switched on ---------------------------------------------------------

// Everyone's gear out of the picture, or back (stage::hideGear): the Play window's button and the Gear key.
bool everyonesGearHidden() { return studio().scene.cast > 0 && studio().scene.gearHidden >= studio().scene.cast; }
bool switchGear() {
    const bool hide = !everyonesGearHidden();
    return studio().scene.cast > 0 && stage::hideGear(hide);
}

// The stages of the pack a button here acts on: the scene's while one is open, else the chosen pack's.
std::vector<std::string> stageNames() {
    auto names = studio().scene.open ? stage::sections() : std::vector<std::string>();
    if (!studio().scene.open)
        for (const auto& section : studio().draft.sections) names.push_back(section.name);
    for (std::size_t i = 0; i < names.size(); ++i) names[i] = std::to_string(i + 1) + ". " + (names[i].empty() ? TR("Stage") : names[i].c_str());
    return names;
}
void goToStage(std::size_t which) {
    auto& s = studio();
    if (s.scene.open && !s.scene.finished) stage::goTo(which);
    else if (which < s.draft.sections.size()) s.play(s.draft.sections[which].start);
}

// Which stage plays, chosen from the list, and one back.
void stagePicker(const std::vector<std::string>& names) {
    auto& s = studio();
    const int now = s.scene.open ? s.scene.section : -1;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("Stage"));
    beside(130.f);
    ImGui::BeginDisabled(!s.scene.open && !canPlay());
    ImGui::BeginDisabled(now <= 0);
    if (skin::button(TRLC("button", "Back##stage"))) goToStage(static_cast<std::size_t>(now - 1));
    ImGui::EndDisabled();
    tip(TR("The stage before this one, from its start."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##stage", now >= 0 && now < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(now)].c_str() : TR("Choose a stage"))) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(names[i].c_str(), static_cast<int>(i) == now)) goToStage(i);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    tip(TR("Goes straight to a stage, from its start."));
    ImGui::EndDisabled();
}

// That, where there are stages to choose from; and stages that move on by themselves, for a pack of a single stage that
// waits for its button too.
void stageRows() {
    auto& s = studio();
    const auto names = stageNames();
    const bool waits = (s.scene.open && (s.scene.waiting || s.scene.pending)) ||
                       std::any_of(s.draft.sections.begin(), s.draft.sections.end(), [](const Section& section) { return section.mode != Section::Mode::once; });
    if (names.size() > 1) stagePicker(names);
    else if (names.empty() || !waits) return;
    static const char* const when[]{TR_MARK("When you press Next"), TR_MARK("After so many times round"), TR_MARK("After so many seconds")};
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("Moves on"));
    beside(130.f);
    ImGui::SetNextItemWidth(autoNext ? 200.f * s.scale : -1.f);
    int chosen = std::clamp(autoNext, 0, 2);
    if (combo("##movesOn", &chosen, when)) {
        autoNext = chosen;
        saveExtra(&autoNext);
    }
    tip(TR("Stages that wait for a button can move on by themselves, in every pack you play from here. The last one then ends the scene, or starts "
           "it again if the pack loops. The button still works. Nothing is written into a pack."));
    if (!autoNext) return;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (autoNext == 1) {
        ImGui::SliderInt("##movesOnLaps", &autoNextLaps, 1, 50, TRN(autoNextLaps, "%d time", "%d times"), ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&autoNextLaps);
        tip(TR("How often a stage goes round before the next. One that holds its last moment moves on once it gets there. Ctrl and a click to type it."));
    } else {
        ImGui::SliderFloat("##movesOnSeconds", &autoNextSeconds, 1.f, 600.f, "%.0f s", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
        autoNextSeconds = std::round(autoNextSeconds);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&autoNextSeconds);
        tip(TR("How long a stage lasts before the next. A stage that plays its round out does that first. Ctrl and a click to type it."));
    }
}

// How fast the scene plays, and a picture on or back.
void speedRow() {
    auto& s = studio();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("Speed"));
    beside(130.f);
    const float steps = skin::buttonWidth("-1") + skin::buttonWidth("+1") + 2.f * ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth((std::max)(60.f * s.scale, ImGui::GetContentRegionAvail().x - steps));
    ImGui::SliderFloat("##speed", &playPace, slowest, fastest, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) playPace = 1.f;
    tip(TR("How fast the scene plays; sounds keep their pitch. Right-click for as made. It goes back to as made when you close the game."));
    ImGui::BeginDisabled(!s.scene.open || s.scene.finished);
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    ImGui::SameLine();
    if (skin::button("-1###frameBack")) stage::step(-1);
    tip(TR("Pauses, and goes one frame back. Hold it down to go on."));
    ImGui::SameLine();
    if (skin::button("+1###frameOn")) stage::step(1);
    tip(TR("Pauses, and goes one frame on. Hold it down to go on."));
    ImGui::PopItemFlag();
    ImGui::EndDisabled();
}

void gearRow() {
    auto& s = studio();
    const bool hidden = everyonesGearHidden(), can = s.scene.open && !s.scene.finished && s.scene.cast > 0;
    ImGui::BeginDisabled(!can);
    if (skin::button(hidden ? TRL("Show everyone's gear###gear") : TRL("Hide everyone's gear###gear"), {-1.f, 0.f})) switchGear();
    ImGui::EndDisabled();
    std::string text = TR("Everything the cast wear and carry - outfits, underwear, weapons and the rest, never their bodies. It all comes back "
                          "when you press this again, and when the scene ends. One character's is in their Outfit window.");
    text += " " + (gearKey != keys::none ? TRF("{key} does the same.", {"key", keyName(gearKey)}) : std::string(TR("You can give it a key with the Controls button in the first window.")));
    if (can) tip(text.c_str());
    else if (greyedHovered()) showTip(TR("Play the pack first."));
}

// The player's choice of faces, in the Play window and Settings alike.
// In Settings with their names on the right, as every row there has it.
void faceRows(bool settings) {
    auto& s = studio();
    // Translators: how strongly faces show what they feel.
    static const char* const choices[]{TR_MARK("As the scene says"), TR_MARK("Softer"), TR_MARK("Gentle")};
    auto sim = stage::simulation();
    int choice = std::clamp(static_cast<int>(std::lround(sim.faceChoice)), 0, 2);
    bool changed = false, done = false;
    if (!settings) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(quiet, TR("Faces"));
        beside(130.f);
    }
    ImGui::BeginDisabled(!sim.faces);
    ImGui::SetNextItemWidth(settings ? 180.f * s.scale : choice ? 150.f * s.scale : -1.f);
    if (combo(settings ? TRL("Faces###faces") : "##faces", &choice, choices)) {
        sim.faceChoice = static_cast<float>(choice);
        changed = done = true;
    }
    if (!sim.faces) {
        if (greyedHovered()) showTip(TR("Expressions are off (Settings, Advanced, Faces): everyone keeps the game's own face."));
    } else
        tip(TR("Softer: the scene's expressions, less strong. Gentle: that, and a mild face for whoever the scene gives none. Singing, shut eyes and "
               "blinks stay as they are. Nothing is written into a pack."));
    if (choice) {
        if (!settings) ImGui::SameLine();
        ImGui::SetNextItemWidth(settings ? 180.f * s.scale : -1.f);
        float strength = sim.faceGentle * 100.f;
        if (ImGui::SliderFloat(settings ? TRL("How strong###faceStrength") : "##faceStrength", &strength, 10.f, 100.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
            sim.faceGentle = std::round(strength) / 100.f;
            changed = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) done = true;
        tip(TR("How strong the scene's faces are: 100% is as the scene has them. Right-click for 50%."));
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            sim.faceGentle = SimSettings{}.faceGentle;
            changed = done = true;
        }
    }
    ImGui::EndDisabled();
    if (changed || done) stage::setSimulation(sim, done);
}

void switchHud(bool on) {
    hideGameHud = on;
    saveSetting(L"HideGameHud", on);
}
// The one switch, the same in the Play window and in Settings.
void hudRow(bool settings) {
    bool on = hideGameHud;
    if (ImGui::Checkbox(TRL("Hide the game's HUD while you film"), &on)) switchHud(on);
    std::string text = TR("While the free camera has the view, the game's minimap, quest trackers, prompts and markers step out of the "
                          "shot, the way they do at the barber. They're back the moment the scene stops. Off, the game keeps its HUD up.");
    text += " ";
    text += settings ? TR("Below: what else it takes out of the picture.") : TR("What else it takes out of the picture is chosen in Settings.");
    if (hudKey != keys::none) text += " " + TRF("{key} switches this.", {"key", keyName(hudKey)});
    tip(text.c_str());
}
// What it hides, in Settings alone: a tick is a thing out of the picture.
void hudParts() {
    ImGui::BeginDisabled(!hideGameHud);
    ImGui::Indent();
    if (ImGui::Checkbox(TRL("The game's HUD"), &hudHidesGame)) saveExtra(&hudHidesGame);
    tip(TR("The minimap, quest trackers, prompts and markers, while the free camera has the view."));
    beside(210.f);
    bool line = !showCameraHint;
    if (ImGui::Checkbox(TRL("Camera keys"), &line)) saveSetting(L"ShowCameraHint", showCameraHint = !line);
    tip(TR("F.A.P.S's line at the top of the screen while you film: who has the camera, and the keys that fly it."));
    if (ImGui::Checkbox(TRL("The Next button"), &hudHidesNext)) saveExtra(&hudHidesNext);
    tip(TRF("The button that shows with every window closed when a stage waits for it. {next} works without it.", {"next", keyName(nextKey)}).c_str());
    beside(210.f);
    if (ImGui::Checkbox(TRL("F.A.P.S's notes"), &hudHidesNotes)) saveExtra(&hudHidesNotes);
    tip(TR("What F.A.P.S says over the picture while a scene plays: the view you changed to, the camera's speed, and so on."));
    ImGui::Unindent();
    ImGui::EndDisabled();
}

// Everything hidden, muted or played other than as it is made just now, in a line; empty when there is nothing. Each is a
// part of "Right now: ... ." below.
std::string overridden() {
    auto& s = studio();
    std::string line;
    const auto add = [&](const std::string& what) { line += (line.empty() ? "" : ", ") + what; };
    if (s.scene.open && s.scene.gearHidden > 0)
        add(s.scene.gearHidden >= s.scene.cast ? std::string(TR("everyone's gear hidden")) : TRF("gear hidden on {n} of {all}", {"n", s.scene.gearHidden}, {"all", s.scene.cast}));
    if (s.scene.open && povHideHeadgear && director::info().who == director::Who::pov) add(TR("the viewer's headgear hidden"));
    if (volume <= 0.f) add(TR("sound muted"));
    if (!screenEffects) add(TR("screen effects off"));
    const auto sim = stage::simulation();
    const int faces = static_cast<int>(std::lround(sim.faceChoice));
    if (!sim.faces) add(TR("faces off"));
    else if (faces > 0) add(faces == 1 ? TR("softer faces") : TR("gentle faces"));
    // Speed, looping and stages moving on are for scenes played from here: another mod's plays as it asked.
    const bool players = !s.scene.open || s.scene.flags.byPlayer;
    char speed[24];
    if (players && std::fabs(playPace - 1.f) > .004f) {
        std::snprintf(speed, sizeof speed, "%.2f", playPace);
        add(TRF("speed {times}x", {"times", speed}));
    }
    if (s.scene.open && s.scene.rate != 1.) {
        std::snprintf(speed, sizeof speed, "%.2f", s.scene.rate);
        // Translators: another mod plays the scene at so many times its speed.
        add(TRF("{times}x set by another mod", {"times", speed}));
    }
    if (exactAlignment) add(TR("exact alignment"));
    else if (!partners) add(TR("hands not reaching"));
    if (players && loopOf(playingPackKey())) add(TR("looping"));
    if (players && autoNext) add(TR("stages move on by themselves"));
    if (cleared(hudHidesNext)) add(TR("the Next button hidden"));
    return line;
}
void overriddenLine() {
    const auto line = overridden();
    if (line.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, gold);
    ImGui::TextWrapped(TR("Right now: %s."), line.c_str());
    ImGui::PopStyleColor();
}

// ---- First person: whose eyes ----------------------------------------------------------------------

// The roles a first-person view may be through: the scene's own while one is open (another mod may be playing a pack
// this window is not on), else the chosen pack's with its cast. Which of them a choice means, what is kept for one and
// what the Camera key goes to next are told apart from the windows (game/keys.h).
using keys::ViewRole;
using keys::viewedRole;
std::vector<ViewRole> viewRoles() {
    auto& s = studio();
    std::vector<ViewRole> out;
    if (s.scene.open) {
        for (auto& role : stage::roles()) out.push_back({std::move(role.name), role.cast, role.player});
        return out;
    }
    const auto player = playerActor();
    for (std::size_t i = 0; i < s.draft.roles.size(); ++i) {
        const auto actor = i < s.cast.size() ? s.cast[i] : 0;
        out.push_back({s.draft.roles[i].name, actor != 0, actor != 0 && actor == player});
    }
    return out;
}
std::string roleLabel(const std::vector<ViewRole>& roles, int role) {
    if (role < 0 || role >= static_cast<int>(roles.size())) return TR("nobody");
    const auto& r = roles[static_cast<std::size_t>(role)];
    const auto name = r.name.empty() ? TRF("Role {n}", {"n", role + 1}) : r.name;
    return r.player ? TRF("{name} (you)", {"name", name}) : name;
}
// Whose eyes, as a sentence has it: "your own eyes", "Dancer's eyes". In the player's language: FAPS.log asks for it in English.
std::string eyesOf(const std::vector<ViewRole>& roles, int role) {
    if (role < 0 || role >= static_cast<int>(roles.size())) return TR("nobody's eyes");
    const auto& r = roles[static_cast<std::size_t>(role)];
    if (r.player) return TR("your own eyes");
    return r.name.empty() ? TRF("role {n}'s eyes", {"n", role + 1}) : TRF("{name}'s eyes", {"name", r.name});
}
// First person through `role`, or with -1 the free camera: at once, and kept. The player's own role is kept as that,
// not by its number, so the next pack's view is the player's own again.
void chooseView(const std::vector<ViewRole>& roles, int role) {
    firstPerson = role >= 0 && role < static_cast<int>(roles.size());
    if (firstPerson) firstPersonRole = keys::chosenFor(roles, role);
    saveExtra(&firstPerson);
    saveExtra(&firstPersonRole);
}
// The Camera key: the free camera, then each role's eyes in turn - the player's own first, then the others with
// someone in them as the pack lists them - then the free camera again (keys::nextView).
void cycleView() {
    const auto roles = viewRoles();
    chooseView(roles, keys::nextView(roles, firstPerson, firstPersonRole));
    LOG("Camera: %s.", firstPerson ? ("first person, through " + lang::inEnglish([&] { return eyesOf(roles, viewedRole(roles, firstPersonRole)); })).c_str() : "the free camera");
}

// The same choice by mouse, for the Play window and Settings: the free camera, or first person through a role.
void viewChoice(float width) {
    const auto roles = viewRoles();
    const int viewed = firstPerson ? viewedRole(roles, firstPersonRole) : -1;
    const auto shown = viewed < 0 ? std::string(TR("Free camera")) : TRF("First person: {who}", {"who", roleLabel(roles, viewed)});
    // Where the free camera can never have the view there is no first person to choose, only to switch off.
    const auto never = camera::unavailableWhy();
    ImGui::BeginDisabled(!freeCamera);
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##view", shown.c_str())) {
        if (ImGui::Selectable(TRL("Free camera"), viewed < 0)) chooseView(roles, -1);
        for (std::size_t i = 0; i < roles.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::BeginDisabled(!roles[i].cast || !never.empty());
            const auto who = roleLabel(roles, static_cast<int>(i));
            if (ImGui::Selectable((roles[i].cast ? TRLF("First person: {who}", {"who", who}) : TRLF("First person: {who} (nobody cast)", {"who", who})).c_str(),
                                  viewed == static_cast<int>(i)))
                chooseView(roles, static_cast<int>(i));
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    tip(!freeCamera ? TR("Needs the free camera (Settings).")
        : !never.empty() ? TRF("First person needs the free camera, which is unavailable here: {why}.", {"why", lang::shown(never)}).c_str()
                         : TRF("Free camera: you fly it, or the pack's own cameras film. First person: the scene through that character's own eyes. "
                               "{key} steps through them while a scene plays.", {"key", keyName(cameraKey)}).c_str());
}
// Head tracking or a level horizon, and looking straight ahead again.
void viewFeel() {
    int mode = povSettings.headTracking ? 0 : 1;
    const int before = mode;
    ImGui::RadioButton(TRL("Head tracking"), &mode, 0);
    tip(TR("The view turns, nods and tilts exactly as the head does, and the mouse looks round from there."));
    ImGui::SameLine();
    ImGui::RadioButton(TRL("Level horizon"), &mode, 1);
    tip(TR("The eye still rides the head, but the horizon stays level and the look is your own."));
    if (mode != before) {
        povSettings.headTracking = mode == 0;
        saveExtra(&povSettings.headTracking);
    }
    ImGui::SameLine();
    // Translators: in first person: looks straight ahead again.
    if (skin::button(TRL("Recentre"))) director::recentre();
    tip(TR("Look straight ahead again, the way the head faces. With every window closed, a middle click does the same."));
}

// Where the main, Play and Settings windows first open, side by side at this interface size (pixels at 100%). When the
// size changes, a window nobody dragged goes to its place at the new size, so the wider windows don't overlap; one
// dragged by hand stays where it was put. Where they do not all fit side by side (200% on a 1080-line screen), a window
// opens over the one before it rather than past the screen's edge.
struct FirstPlace {
    float scale = 0.f;    // the size it was last put in its place at
    float x = 0.f;        // how far along: a window before it can be wider in another language
    float width = 0.f;    // and how wide: so can it be itself, and then reach past the screen's edge from the same place
    ImVec2 put{}, now{};  // where it was put then, and where it stands
};
std::map<std::string, FirstPlace> firstPlaces;
void placeFirst(const char* window, float x, float y, float width) {
    const float scale = studio().scale;
    auto& place = firstPlaces[window];
    const ImVec2 want{(std::max)(0.f, (std::min)(x * scale, ImGui::GetIO().DisplaySize.x - (width + 10.f) * scale)), y * scale};
    if (place.scale <= 0.f) {
        ImGui::SetNextWindowPos(want, ImGuiCond_FirstUseEver);
        place = {scale, x, width, want, want};
        return;
    }
    if (std::fabs(place.scale - scale) < 1e-4f && std::fabs(place.x - x) < .5f && std::fabs(place.width - width) < .5f) return;
    const bool untouched = std::fabs(place.now.x - place.put.x) < 2.f && std::fabs(place.now.y - place.put.y) < 2.f;
    place.scale = scale;
    place.x = x;
    place.width = width;
    if (!untouched) return;
    ImGui::SetNextWindowPos(want, ImGuiCond_Always);
    place.put = place.now = want;
}
// Where the second and the third begin, 14 on from the one before.
float playPlace() { return 24.f + widthOf("###faps", 448.f) + 14.f; }
float settingsPlace() { return playPlace() + widthOf("###faps-play", 460.f) + 14.f; }
// Inside the window, each frame it shows: where it stands now.
void notePlace(const char* window) { firstPlaces[window].now = ImGui::GetWindowPos(); }

// ---- MMD cameras corrected (game/stage.h, CameraCorrection) ----------------------------------------

// The player's own say on their packs (core/shelf.h), kept in bin64\FAPS\Library.json beside Folders.json and never in
// a pack. The file holds every pack's values - and is meant to hold the player's tags and favourites too - so it is
// kept as shelf::Keeper keeps such a file: until it has been read nothing is kept for one pack alone and nothing is
// written, and both a read and a write that did not go through are tried again.
shelf::Shelf keptShelf;
shelf::Keeper& packShelfFile() {
    static shelf::Keeper keeper(config::folder() / L"FAPS" / L"Library.json", [](const std::string& text) { shelf::read(text, keptShelf); },
                                [] { return shelf::write(keptShelf); }, [](const std::string& line) { LOG("%s", line.c_str()); });
    return keeper;
}
shelf::Shelf& packShelf() {
    packShelfFile().ask();
    return keptShelf;
}
// Whether a pack's own say can be kept now: its file has been read.
bool packShelfRead() { return packShelfFile().ask(); }

// The key the chosen pack's own say is kept under, as packKey has it (its id, or its folder's name for a pack without
// one); and the key of the pack playing, which is the chosen one unless another mod opened a scene of its own.
std::string chosenPackKey() {
    const auto& s = studio();
    if (s.chosen.empty()) return {};
    return s.draft.id.empty() ? "folder:" + s.chosen.filename().u8string() : s.draft.id;
}
std::string playingPackKey() {
    const auto& s = studio();
    if (!s.scene.open) return chosenPackKey();
    if (!s.scene.packId.empty()) return s.scene.packId;
    // A scene of a pack without an id: the chosen one's, unless that has an id and so is another.
    return s.draft.id.empty() ? chosenPackKey() : std::string();
}

// A pack's correction: its own where the player gave it one (`own`), else the one every pack shares. Centimetres.
struct Correction {
    bool on = false, automatic = true;
    float offset = 0.f;
    bool own = false;
};
constexpr const char* correctionOn = "mmdCamera.correct";
constexpr const char* correctionAuto = "mmdCamera.auto";
constexpr const char* correctionOffset = "mmdCamera.offset";
Correction correctionOf(const std::string& key) {
    Correction c{mmdCorrect, mmdCorrectAuto, mmdCorrectOffset, false};
    bool on = false;
    if (key.empty() || !shelf::flag(packShelf(), key, correctionOn, on)) return c;
    // Its own: what a hand-edited file leaves out is as made, not as the other packs have it.
    c = {on, true, 0.f, true};
    shelf::flag(packShelf(), key, correctionAuto, c.automatic);
    double offset = 0.;
    if (shelf::number(packShelf(), key, correctionOffset, offset)) c.offset = static_cast<float>(std::clamp(offset, -60., 60.));
    return c;
}
// Keeps a correction where it belongs: with the pack, or as every pack's. At once; in its file when `save`.
void keepCorrection(const std::string& key, const Correction& c, bool save) {
    if (c.own && !key.empty()) {
        if (!packShelfRead()) return;
        auto& kept = packShelf();
        shelf::setFlag(kept, key, correctionOn, c.on);
        shelf::setFlag(kept, key, correctionAuto, c.automatic);
        shelf::setNumber(kept, key, correctionOffset, c.offset);
        if (save) packShelfFile().save();
        return;
    }
    mmdCorrect = c.on;
    mmdCorrectAuto = c.automatic;
    mmdCorrectOffset = c.offset;
    if (!save) return;
    saveExtra(&mmdCorrect);
    saveExtra(&mmdCorrectAuto);
    saveExtra(&mmdCorrectOffset);
}
// As the stage takes it: metres.
stage::CameraCorrection stageCorrection(const std::string& key) {
    const auto c = correctionOf(key);
    stage::CameraCorrection told;
    told.on = c.on;
    told.automatic = c.automatic;
    told.offset = c.offset / 100.f;
    return told;
}

// Why a choice for one pack alone can't be made just now, on an item greyed for it (tip() never shows on those).
const char* const shelfUnread =
    TR_MARK("Your Library.json (bin64\\FAPS) cannot be read just now: another program may have it open, or it is read-only or blocked. Until it can, every pack follows Settings.");
bool greyedHovered() {
    return ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride | ImGuiHoveredFlags_AllowWhenDisabled);
}
// A line while what was chosen for single packs is not in its file yet.
void shelfUnsaved() {
    if (!packShelfFile().unsaved()) return;
    ImGui::TextColored(quiet, TR("Not saved yet: Library.json cannot be written."));
    tip(TR("What you chose for single packs is kept in bin64\\FAPS\\Library.json. Another program may have the file open, or it is read-only. "
           "Your choices hold until you close the game, and saving is tried again until it works."));
}

const char* const correctionAutoTip =
    TR_MARK("Works the correction out from the dance and whoever is cast: the floor the dance really stands on, and shots between "
            "chest and head carried to the same place on the character. If a pack looks worse with it, untick it and use the "
            "offset alone.");
const char* const correctionOffsetTip =
    TR_MARK("Moves the camera, and what it looks at, straight up or down: on top of Auto, or without it. For a dance made on a "
            "taller or shorter model than usual, which no file tells. Right-click for none.");

// What Auto found for the cast, in a line: "Auto: chest matched, floor +4 cm". `playing`: the pack
// the line is shown for is the one playing; the stage tells of no other, so for another it says only when.
std::string correctionFound(bool playing) {
    stage::CameraAuto found;
    if (!playing || !stage::cameraAuto(found)) return TR("Auto: worked out when this pack plays");
    if (found.nobody) return TR("Auto: nobody to film in this camera's role");
    if (!found.known) return TR("Auto: measuring the cast");
    const auto centimetres = [](float metres) {
        char text[24];
        std::snprintf(text, sizeof text, "%+.0f", metres * 100.f);
        return std::string(text);
    };
    if (std::fabs(found.floor) >= .005f) return TRF("Auto: chest matched, floor {floor} cm", {"floor", centimetres(found.floor)});
    return TR("Auto: chest matched, nothing else to correct");
}

// The Play window's rows for the chosen pack's MMD camera: the switch, whose the choice is - this pack's alone or every
// pack's - and with the switch on, Auto, the offset and what Auto found. Every change shows at once, in a scene playing
// too, and is kept when let go.
void cameraCorrectionRows() {
    auto& s = studio();
    const auto key = chosenPackKey();
    auto c = correctionOf(key);
    bool changed = false, done = false;
    if (ImGui::Checkbox(TRL("Correct MMD camera"), &c.on)) changed = done = true;
    tip(TR("For a dance whose camera films too low or too high. Off, nothing is corrected. Nothing is "
           "written into the pack."));
    // Whose the choice is. This pack's own starts as what every pack has; given up, it is forgotten. Not while the
    // file a pack's own is kept in is still to be read (packShelf): what it holds for this pack is not known yet.
    const bool canKeep = packShelfRead();
    // What either choice's tip says: why it is greyed, while it is (an ordinary tip never shows on a greyed item).
    const auto tellChoice = [&](const char* text) {
        if (canKeep) tip(text);
        else if (greyedHovered()) showTip(lang::tr(shelfUnread));
    };
    int whose = c.own ? 0 : 1;
    ImGui::SameLine();
    ImGui::BeginDisabled(!canKeep);
    if (ImGui::RadioButton(TRL("This pack##mmdcorrect"), &whose, 0) && !c.own) {
        c.own = true;
        changed = done = true;
    }
    ImGui::EndDisabled();
    tellChoice(TR("The switch, Auto and the offset are kept for this pack alone, with your own files (bin64\\FAPS\\Library.json), never in the pack."));
    ImGui::SameLine();
    ImGui::BeginDisabled(!canKeep);
    if (ImGui::RadioButton(TRL("All packs##mmdcorrect"), &whose, 1) && c.own) {
        shelf::clearAll(packShelf(), key, "mmdCamera.");
        packShelfFile().save();
        c = correctionOf(key);
    }
    ImGui::EndDisabled();
    tellChoice(TR("This pack follows what every pack shares, the same three as in Settings. What was kept for it alone is forgotten."));
    shelfUnsaved();
    if (c.on) {
        ImGui::Indent();
        if (ImGui::Checkbox(TRL("Auto##mmdcorrect"), &c.automatic)) changed = done = true;
        tip(lang::tr(correctionAutoTip));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150.f * s.scale);
        if (ImGui::SliderFloat(TRL("Offset##mmdcorrect"), &c.offset, -60.f, 60.f, "%+.0f cm", ImGuiSliderFlags_AlwaysClamp)) {
            c.offset = std::round(c.offset);
            changed = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) done = true;
        tip(lang::tr(correctionOffsetTip));
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            c.offset = 0.f;
            changed = done = true;
        }
        if (c.automatic) {
            ImGui::TextColored(quiet, "%s", correctionFound(s.scene.open && playingPackKey() == key).c_str());
            tip(TR("What Auto did for this cast. Chest matched: a shot between the dancer's chest and head lands at the same place on "
                   "the character. Floor: the dance's own floor against the one every dance was taken to have. Close-ups: what they "
                   "still asked for on top, by height alone."));
        }
        ImGui::Unindent();
    }
    if (changed || done) keepCorrection(key, c, done);
}

// ---- Looping by the player's own choice ----------------------------------------------------------------

// Whether a pack goes round with no break at the seam: its own where the player gave it one, else as every pack has it.
// Never in the pack, whose own ending ("At the end") stays what it is.
constexpr const char* loopOwn = "play.loop";
bool loopOf(const std::string& key) {
    bool on = loopPacks;
    if (!key.empty()) shelf::flag(packShelf(), key, loopOwn, on);
    return on;
}
// Kept for this pack; one that is as every pack has it follows Settings again, with nothing kept for it.
void keepLoop(const std::string& key, bool on) {
    if (key.empty() || !packShelfRead()) return;
    if (on == loopPacks) shelf::clear(packShelf(), key, loopOwn);
    else shelf::setFlag(packShelf(), key, loopOwn, on);
    packShelfFile().save();
}
void loopRow() {
    const auto key = chosenPackKey();
    const bool canKeep = packShelfRead();
    bool on = loopOf(key);
    ImGui::BeginDisabled(!canKeep || key.empty());
    if (ImGui::Checkbox(TRL("Loop smoothly"), &on)) keepLoop(key, on);
    ImGui::EndDisabled();
    if (canKeep)
        tip(TR("The animation goes round and round until you stop it, its end running straight on into its start: no pause, no dip, and holds "
               "and faces stay on. Someone who has walked off starts each round back where they began, and someone whose part ends more than three "
               "seconds early still goes back to the game until the next round. Kept for this pack with your own files, never in the pack; Settings "
               "has the same for every pack."));
    else if (greyedHovered()) showTip(lang::tr(shelfUnread));
}

void switchExact(bool on) {
    exactAlignment = on;
    saveExtra(&exactAlignment);
}
void exactRow() {
    bool on = exactAlignment;
    if (ImGui::Checkbox(TRL("Exact alignment"), &on)) switchExact(on);
    std::string text = TR("Everyone stands and moves exactly as the animation has them. Holds let go, hands don't reach for a partner, nobody is "
                          "moved closer, and arms and legs aren't kept out of the body. Your settings for all of that stay as they are and "
                          "count again once this is off. A pack that relies on holds goes back to its bare animation.");
    text += " " + (exactKey != keys::none ? TRF("{key} switches it too.", {"key", keyName(exactKey)}) : std::string(TR("You can give it a key with the Controls button in the first window.")));
    tip(text.c_str());
}

// Who films: the pack's own cameras, the free camera or a role's eyes, and what is left on the screen meanwhile.
void cameraRows() {
    auto& s = studio();
    // The pack films itself: its MMD camera can take the view.
    if (!s.draft.cameras.empty()) {
        ImGui::BeginDisabled(!freeCamera);
        if (ImGui::Checkbox(TRL("MMD camera directs the view"), &mmdCamera)) saveSetting(L"MmdCamera", mmdCamera);
        ImGui::EndDisabled();
        tip(!freeCamera ? TR("Needs the free camera (Settings).")
            : firstPerson ? TR("On, the pack's MMD camera films the scene; off, you fly the free camera yourself. Not while first person has the view (View, below).")
                          : TR("On, the pack's MMD camera films the scene; off, you fly the free camera yourself."));
        cameraCorrectionRows();
    }
    if (!s.draft.shots.empty()) {
        ImGui::BeginDisabled(!freeCamera);
        if (ImGui::Checkbox(TRL("Camera shots direct the view"), &packShots)) saveSetting(L"PackShots", packShots);
        ImGui::EndDisabled();
        tip(!freeCamera ? TR("Needs the free camera (Settings).")
            : firstPerson ? TR("On, the pack's placed shots film the scene; off, you fly the free camera yourself. Not while first person has the view (View, below).")
                          : TR("On, the pack's placed shots film the scene; off, you fly the free camera yourself."));
    }
    // Whose eyes: the free camera, or first person through one of the roles.
    ImGui::AlignTextToFramePadding();
    // Translators: what is looked through: the free camera, or somebody's own eyes.
    ImGui::TextColored(quiet, TR("View"));
    beside(130.f);
    viewChoice(-1.f);
    if (firstPerson && freeCamera) viewFeel();
    hudRow(false);
}

// A window's rows, in a part of their own under its heading that scrolls when they are taller than the screen, so they are
// cut off inside the window's frame and not drawn over it. How tall they and what stands below them were when last
// drawn: the rows get what that leaves, and no more than they need. Where everything fits there is nothing to scroll and
// no bar; a bar that shows stands on a dark track of its own, apart from the frame.
struct Rows {
    float tall = 0.f, below = 0.f;
    bool seen = false, bar = false;
};
// What the bar takes of a window's width while there is one: the window is that much wider meanwhile, or the bar would
// cover the last button of a row that fills it.
float roomForBar(const Rows& r) { return r.bar ? ImGui::GetStyle().ScrollbarSize + 2.f * studio().scale : 0.f; }
void beginRows(Rows& r, float tallest) {
    const float room = (std::max)(110.f * studio().scale, tallest - ImGui::GetCursorPosY() - ImGui::GetStyle().WindowPadding.y - r.below);
    const bool fits = r.tall > 0.f && r.tall <= room;
    r.bar = r.tall > room;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.f, 0.f, 0.f, 0.f});
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, skin::well);
    r.seen = ImGui::BeginChild("rows", {0.f, fits ? r.tall + 1.f : room}, ImGuiChildFlags_NavFlattened, fits ? ImGuiWindowFlags_NoScrollbar : 0);
    ImGui::PopStyleColor(2);
}
void endRows(Rows& r, const char* window) {
    // Room below the last of them: the highlight of a line to choose reaches past it by half the space between two.
    const float below = std::ceil(ImGui::GetStyle().ItemSpacing.y * .5f);
    ImGui::GetCurrentWindow()->DC.CursorMaxPos.y += below;
    // Out of sight (the whole window scrolled, on a screen too small for it) nothing is laid out to measure.
    if (r.seen) r.tall = ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + below;
    noteWidth(window);
    ImGui::EndChild();
}

void drawPlay() {
    auto& s = studio();
    const auto display = ImGui::GetIO().DisplaySize;
    const float wide = widthOf("###faps-play", 460.f);
    placeFirst("###faps-play", playPlace(), 24.f, wide);
    const float tallest = (std::max)(200.f, display.y - (std::max)(40.f, 30.f * s.scale));
    static Rows rows;
    const float across = wide * s.scale + roomForBar(rows);
    ImGui::SetNextWindowSizeConstraints({across, 0}, {across, tallest});
    if (skin::begin("###faps-play", TR("Play"), &s.playOpen, 1, ImGuiWindowFlags_AlwaysAutoResize)) {
        notePlace("###faps-play");
        beginRows(rows, tallest);
        // Shown in the first window too, which is open more often than not.
        if (!s.mainOpen) {
            unsavedPacks();
            damagedFiles();
        }
        libraryList();
        if (!s.chosen.empty()) {
            packTitle();
            if (!s.draft.author.empty()) ImGui::TextColored(quiet, TR("by %s"), s.draft.author.c_str());
            if (!s.draft.about.empty()) ImGui::TextWrapped("%s", s.draft.about.c_str());
            packDetails();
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
            if (!scene.message.empty()) ImGui::TextColored(quiet, "%s", lang::shown(scene.message).c_str());
            if (!s.mainOpen) overriddenLine();  // the first window has it too
            stageRows();
            speedRow();
            gearRow();
            castTools();
            packHistory();
            // The rest in two groups that fold away, both open to begin with.
            if (ImGui::CollapsingHeader(steady(TRL("How it plays")), ImGuiTreeNodeFlags_DefaultOpen)) {
                exactRow();
                beside(220.f);
                loopRow();
                if (s.draft.cameras.empty()) shelfUnsaved();  // else the MMD camera's rows have it
                ImGui::BeginDisabled(loopOf(chosenPackKey()));
                endingChoice();
                ImGui::EndDisabled();
                faceRows(false);
            }
            if (ImGui::CollapsingHeader(steady(TRL("Camera")), ImGuiTreeNodeFlags_DefaultOpen)) cameraRows();
        }
        endRows(rows, "###faps-play");
    }
    skin::end();
}

// ---- Settings --------------------------------------------------------------------------------

// Holds and bodies: every setting of the simulated skeletons, changed at once for a scene playing and saved to
// FAPS.ini [Simulation] when let go.
void drawSimulation() {
    auto& s = studio();
    ImGui::Separator();
    if (!ImGui::CollapsingHeader(steady(TRL("Holds and bodies")))) return;
    if (exactAlignment) ImGui::TextColored(quiet, TR("Exact alignment is on (Play window): the pack's holds let go."));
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
    check(TRL("Simulated skeletons"), sim.on,
          TR("Holds are solved on FAPS's own skeletons - joints within their ranges, weight, the holder leading - and the "
             "characters are put in their pose exactly. Off, holds are solved on the animated pose as before."));
    ImGui::BeginDisabled(!sim.on);
    slide(TRL("Response speed"), sim.speed, .25f, 4.f, "%.2fx",
          TR("How fast a body moves under its holds and its weight: swinging, falling, following the hand, going back to its "
             "animation. 1 is as first made; 2 twice as fast."));
    check(TRL("Gravity"), sim.gravity, TR("What a hold lifts off the floor is pulled down, and hangs from the hold."));
    ImGui::BeginDisabled(!sim.gravity);
    slide(TRL("Gravity strength"), sim.gravityScale, 0.f, 3.f, "%.2fx", TR("How strongly what is off the floor is pulled down."));
    ImGui::EndDisabled();
    check(TRL("Joint limits"), sim.limits, TR("Movement a hold causes never takes a joint past its range. The animation's own movement is never limited."));
    ImGui::BeginDisabled(!sim.limits);
    slide(TRL("Stiff near the end of range"), sim.endStiffness, 0.f, 4.f, "%.2fx",
          TR("Joints resist more and more toward the ends of their ranges, so a falling limb slows before its limit."));
    ImGui::EndDisabled();
    check(TRL("Damping"), sim.damping, TR("A living body, not a rag doll: movement away from the animation is slowed."));
    ImGui::BeginDisabled(!sim.damping);
    // Translators: under the heading Damping: of the limbs.
    slide(TRL("Limbs"), sim.jointDamping, 0.f, 4.f, "%.2fx", TR("How much limbs resist turning away from their animation."));
    // Translators: under the heading Damping: of a body that hangs or is held.
    slide(TRL("Swinging"), sim.swingDamping, 0.f, 4.f, "%.2fx", TR("How much a body off the floor resists swinging as a whole."));
    slide(TRL("Back to the animation"), sim.returnDamping, 0.f, 4.f, "%.2fx",
          TR("How gently a body standing on its animation, pulled from it and let go, goes back to it."));
    ImGui::EndDisabled();
    check(TRL("Floor cushion"), sim.cushion, TR("What comes down onto the floor slows as it nears it and does not skate along it."));
    check(TRL("Bodies keep apart"), sim.apart, TR("Bodies held together do not pass through each other."));
    check(TRL("Holds close exactly"), sim.exact, TR("The last step of every frame puts each held part exactly in the hand, and keeps its turn there."));
    slide(TRL("Grip keeps the part's turn"), sim.gripTurn, 0.f, 3.f, "%.2fx", TR("How firmly a closed hand keeps the turn of what it holds."));
    float wrist = 1.f - sim.holderWrist;
    slide(TRL("Holder's wrist gives"), wrist, 0.f, 1.f, "%.2f",
          TR("How far the holder's wrist turns, before the held body does, when what it holds cannot turn as far as the hand. "
             "0: never."));
    sim.holderWrist = 1.f - wrist;
    float body = 1.f - sim.heldPlace;
    slide(TRL("Held body follows the hold"), body, 0.f, 1.f, "%.2f",
          TR("How much the held body's place and turn are the hold's rather than its animation's."));
    sim.heldPlace = 1.f - body;
    float limb = 1.f - sim.heldLimb;
    slide(TRL("Held limb follows the hold"), limb, 0.f, 1.f, "%.2f",
          TR("How much a held limb, from its hip or shoulder to the hold, is the hold's rather than its animation's."));
    sim.heldLimb = 1.f - limb;
    slide(TRL("Let go: simulated for"), sim.letGoTime, 0.f, 10.f, "%.1f s",
          TR("A body let go falls, if lifted, then goes back to its animation; this long at most."));
    ImGui::EndDisabled();
    check(TRL("Log every frame"), sim.log, TR("Every frame of a scene to FAPS.log: holds, limbs and the simulated bodies."));
    if (ImGui::Button(TRL("Defaults##simulation"))) {
        // The Play window's faces are a choice of their own, and stay as chosen.
        const float choice = sim.faceChoice, gentle = sim.faceGentle;
        sim = SimSettings{};
        sim.faceChoice = choice;
        sim.faceGentle = gentle;
        changed = done = true;
    }
    tip(TR("Every setting here back to as made."));
    if (changed || done) stage::setSimulation(sim, done);
}

// For whoever puts F.A.P.S into another language: the strings as a file, and theirs read again as it stands.
void drawTranslating() {
    if (!ImGui::TreeNode("translating", "%s", TR("Translating F.A.P.S"))) return;
    static std::string note;
    static bool failed = false;
    ImGui::PushStyleColor(ImGuiCol_Text, quiet);
    ImGui::TextWrapped("%s", TR("Write the strings to a file, translate it with a text editor or Poedit, and put it into bin64\\FAPS\\Languages under the language's code (es.po, pt-BR.po). "
                                "It then stands in the list of languages. What it leaves out shows in English."));
    ImGui::PopStyleColor();
    if (skin::button(TRL("Write the strings to a file"))) {
        const auto path = language::writeOut(note);
        failed = path.empty();
        if (!failed) note = TR_SAY("Written to {file}.", {"file", path.u8string()});
        noteText(note);
    }
    ImGui::SameLine();
    if (skin::button(TRL("Read the files again"))) {
        language::readAgain();
        failed = false;
        note = TR_SAY("Read. FAPS.log has how each of them went.");
    }
    if (!note.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, failed ? bad : quiet);
        ImGui::TextWrapped("%s", lang::shown(note).c_str());
        ImGui::PopStyleColor();
    }
    // A slip in a file costs its own string alone, and is told here.
    for (const auto& one : lang::languages()) {
        if (!one.player) continue;
        ImGui::BulletText("%s", TRNF(static_cast<long long>(one.used), "{language}: 1 string", "{language}: {n} strings", {"language", one.name}, {"n", one.used}).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, bad);
        for (std::size_t i = 0; i < one.problems.size() && i < 5; ++i) ImGui::TextWrapped("%s", one.problems[i].c_str());
        ImGui::PopStyleColor();
    }
    ImGui::TreePop();
}

// Advanced: everything FAPS does beyond playing an animation as it is - how far holds may move each joint, the solve,
// its buffers and thresholds, how blends ease, fitting to each body, faces - one slider or switch each, from the same
// table FAPS.ini and the SDK use. Changed at once for a scene playing; saved when let go.
void drawAdvanced() {
    auto& s = studio();
    ImGui::Separator();
    if (!ImGui::CollapsingHeader(steady(TRL("Advanced")))) return;
#ifndef FAPS_RELEASE
    const float reach = ImGui::GetCurrentWindow()->DC.CursorMaxPos.x;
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
        // A short move also writes the scene node the game draws from and the control's own record; off, it moves only
        // the body (transform sync and physics), as a far move does.
        bool firm = config::number(L"Debug", L"FirmMoves", 1) != 0;
        if (ImGui::Checkbox("Short moves write the scene node and control", &firm)) config::write(L"Debug", L"FirmMoves", firm ? L"1" : L"0");
        // The short moves as they were before 0.6.75 (anyone 5 cm off moved, up to eight times), to try their writes again.
        // Every write into the game's uploads (faces, holds, hair and clothing following the body, and putting back what
        // was written); off, bodies are posed by the helper step alone.
        bool uploads = config::number(L"Debug", L"UploadWrites", 1) != 0;
        if (ImGui::Checkbox("Write poses into the game's uploads (faces, hair, clothing)", &uploads))
            config::write(L"Debug", L"UploadWrites", uploads ? L"1" : L"0");
        // Who is posed (into the game's locals and uploads), and whether NPCs are held by the AI hold event.
        int poseWho = std::clamp(config::number(L"Debug", L"PoseWho", 2), 0, 2);
        const char* poseWhoNames[]{"nobody", "the player only", "everyone"};
        if (ImGui::Combo("Pose", &poseWho, poseWhoNames, 3)) config::write(L"Debug", L"PoseWho", std::to_wstring(poseWho));
        // Posing before the helper bones: only for characters the game drew that lately, and only into the local pose
        // buffer they had when drawn.
        int injectMs = std::clamp(config::number(L"Debug", L"InjectDrawnMs", 1000), 20, 5000);
        if (ImGui::SliderInt("Pose only if drawn within (ms)", &injectMs, 20, 5000)) config::write(L"Debug", L"InjectDrawnMs", std::to_wstring(injectMs));
        bool sameBuffer = config::number(L"Debug", L"InjectSameBuffer", 0) != 0;
        if (ImGui::Checkbox("Pose only into the buffer last drawn with", &sameBuffer))
            config::write(L"Debug", L"InjectSameBuffer", sameBuffer ? L"1" : L"0");
        bool holdNpcs = config::number(L"Debug", L"HoldNpcs", 1) != 0;
        if (ImGui::Checkbox("Hold NPCs (AI hold event)", &holdNpcs)) config::write(L"Debug", L"HoldNpcs", holdNpcs ? L"1" : L"0");
        // The directed camera: its cuts glided instead of jumping, and how far the free camera may go from where it began.
        int cutGlideMs = config::number(L"Debug", L"CameraCutGlideMs", 0);
        if (ImGui::SliderInt("MMD camera cuts glide over (ms, 0 cut)", &cutGlideMs, 0, 3000))
            config::write(L"Debug", L"CameraCutGlideMs", std::to_wstring(cutGlideMs));
        int keepAwayCm = config::number(L"Debug", L"CameraKeepAwayCm", 0);
        if (ImGui::SliderInt("Directed camera keeps from heads (cm, 0 as made)", &keepAwayCm, 0, 3000))
            config::write(L"Debug", L"CameraKeepAwayCm", std::to_wstring(keepAwayCm));
        int cameraReach = config::number(L"Debug", L"CameraReach", 60);
        if (ImGui::SliderInt("Free camera reach (m)", &cameraReach, 2, 60)) config::write(L"Debug", L"CameraReach", std::to_wstring(cameraReach));
        bool oldShort = config::number(L"Debug", L"OldShortMoves", 0) != 0;
        if (ImGui::Checkbox("Short moves as before 0.6.75 (5 cm, up to 8 times)", &oldShort))
            config::write(L"Debug", L"OldShortMoves", oldShort ? L"1" : L"0");
        // The item and scene node routes (carried objects with their physics off); read when the game starts.
        bool routes = config::number(L"Debug", L"ObjectRoutes", 1) != 0;
        if (ImGui::Checkbox("Route the item and scene node updates (restart to apply)", &routes))
            config::write(L"Debug", L"ObjectRoutes", routes ? L"1" : L"0");
        ImGui::TreePop();
    }
    // Dev builds only: the [Debug] keys of the close-character experiment (game/camera.cpp reads them once a second), so
    // trying it in game needs no file edited by hand; and first person's own two (game/stage.cpp, povHead).
    if (ImGui::TreeNode("Developer: close characters and first person")) {
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped("Close characters: %s", camera::keepCloseStatus().c_str());
        ImGui::PopStyleColor();
        // Nobody is undressed for a test with a child about: the lists never say that one is.
        static std::vector<Character> children;
        static double counted = -10.;
        if (ImGui::GetTime() - counted > .5) {
            children = childrenNear(100.f);
            counted = ImGui::GetTime();
        }
        ImGui::TextColored(children.empty() ? good : bad, "Children within 100 m: %d", static_cast<int>(children.size()));
        for (std::size_t i = 0; i < children.size() && i < 4; ++i) ImGui::TextColored(quiet, "  %s (%.0f m)", children[i].id.c_str(), children[i].distance);
        static const char* keeps[]{"0: off (Settings' switch alone)", "1: on, for the camera F.A.P.S films through", "2: on, for every camera the lens step fills"};
        int keep = std::clamp(config::number(L"Debug", L"KeepCloseCharacters", 0), 0, 2);
        ImGui::SetNextItemWidth(320.f * studio().scale);
        if (ImGui::Combo("KeepCloseCharacters", &keep, keeps, 3)) config::write(L"Debug", L"KeepCloseCharacters", std::to_wstring(keep));
        bool logLens = config::number(L"Debug", L"LogLens", 0) != 0;
        if (ImGui::Checkbox("LogLens: [lens] lines in FAPS.log", &logLens)) config::write(L"Debug", L"LogLens", logLens ? L"1" : L"0");
        int splitCm = std::clamp(config::number(L"Debug", L"SplitViewCm", 0), 0, 300);
        ImGui::SetNextItemWidth(320.f * studio().scale);
        if (ImGui::SliderInt("SplitViewCm (0 no split)", &splitCm, 0, 300)) config::write(L"Debug", L"SplitViewCm", std::to_wstring(splitCm));
        static const char* sides[]{"pose", "position", "eye", "scene"};
        const auto side = config::text(L"Debug", L"SplitViewWhich", L"pose");
        int which = 0;
        for (int i = 0; i < 4; ++i)
            if (_wcsicmp(side.c_str(), std::wstring(sides[i], sides[i] + std::strlen(sides[i])).c_str()) == 0) which = i;
        ImGui::SetNextItemWidth(320.f * studio().scale);
        if (ImGui::Combo("SplitViewWhich", &which, sides, 4))
            config::write(L"Debug", L"SplitViewWhich", std::wstring(sides[which], sides[which] + std::strlen(sides[which])));
        bool logHide = config::number(L"Debug", L"LogCharacterHide", 0) != 0;
        if (ImGui::Checkbox("LogCharacterHide: [hide] lines, once per kind of character nearby", &logHide))
            config::write(L"Debug", L"LogCharacterHide", logHide ? L"1" : L"0");
        ImGui::Separator();
        bool fitHead = _wcsicmp(config::text(L"Debug", L"PovHead", L"drawn").c_str(), L"fit") == 0;
        if (ImGui::Checkbox("PovHead=fit: first person rides the scene's own pose of the head, not the drawn bone", &fitHead))
            config::write(L"Debug", L"PovHead", fitHead ? L"fit" : L"drawn");
        bool logPov = config::number(L"Debug", L"LogPov", 0) != 0;
        if (ImGui::Checkbox("LogPov: [pov] lines, once a second while first person has the view", &logPov))
            config::write(L"Debug", L"LogPov", logPov ? L"1" : L"0");
        ImGui::TextWrapped("Each takes hold within about a second, for a scene playing too.");
        ImGui::TreePop();
    }
    // These run past the window's edge as they are, which is no sign that another language needs more room (noteWidth).
    ImGui::GetCurrentWindow()->DC.CursorMaxPos.x = reach;
#endif
    static const struct { const char* group; const char* title; const char* about; } groups[]{
        {"Advanced: rotation limits", TR_MARK("Rotation limits"), TR_MARK("How far holds may move each region's joints, as a multiple of a body's own range. The animation's own movement is never limited.")},
        {"Advanced: solver", TR_MARK("Solver"), TR_MARK("How hard the simulated skeleton works each frame. More rounds: holds close tighter, at a little more time.")},
        {"Advanced: buffers and thresholds", TR_MARK("Buffers and thresholds"), TR_MARK("When a pose counts as a cut, when a body leaves the floor, when a hold is stuck, how far bodies keep apart.")},
        {"Advanced: easing and blending", TR_MARK("Easing and blending"), TR_MARK("The curves and times FAPS blends along: holds coming in and letting go, and after a jump in the timeline.")},
        {"Advanced: fitting", TR_MARK("Fitting"), TR_MARK("Fitting each animation to each body. Each switch can only turn off what a pack turned on.")},
        {"Advanced: faces", TR_MARK("Faces"), TR_MARK("Face expressions from packs and other mods.")},
    };
    // Translators: how one pose blends into the next: how the blend starts and ends.
    static const char* const eases[]{TR_MARK("Linear"), TR_MARK("Smooth"), TR_MARK("Ease in"), TR_MARK("Ease out"), TR_MARK("Sharp")};
    // Translators: how strongly faces show what they feel.
    static const char* const faceChoices[]{TR_MARK("As the scene says"), TR_MARK("Softer"), TR_MARK("Gentle")};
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
        if (!ImGui::TreeNode(g.group, "%s", lang::tr(g.title))) continue;
        // Wrapped to the window, which keeps its width.
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped("%s", lang::tr(g.about));
        ImGui::PopStyleColor();
        for (const auto& setting : all) {
            if (setting.group != g.group) continue;
            const auto id = lang::label(setting.label + "##adv-" + setting.key);
            if (setting.flag) {
                bool on = setting.value >= .5f;
                if (ImGui::Checkbox(id.c_str(), &on)) stage::setSimulationSetting(setting.key, on ? 1.f : 0.f, true);
                continue;
            }
            ImGui::SetNextItemWidth(180.f * s.scale);
            if (setting.key == "HoldEase" || setting.key == "JumpEase") {
                int which = std::clamp(static_cast<int>(std::lround(setting.value)), 0, 4);
                if (combo(id.c_str(), &which, eases)) stage::setSimulationSetting(setting.key, static_cast<float>(which), true);
                continue;
            }
            if (setting.key == "FaceChoice") {
                int which = std::clamp(static_cast<int>(std::lround(setting.value)), 0, 2);
                if (combo(id.c_str(), &which, faceChoices)) stage::setSimulationSetting(setting.key, static_cast<float>(which), true);
                continue;
            }
            float value = setting.value;
            if (ImGui::SliderFloat(id.c_str(), &value, setting.low, setting.high, format(setting.key), ImGuiSliderFlags_AlwaysClamp))
                stage::setSimulationSetting(setting.key, value, false);
            if (ImGui::IsItemDeactivatedAfterEdit()) stage::setSimulationSetting(setting.key, value, true);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                char made[32];
                std::snprintf(made, sizeof made, "%g", setting.fallback);
                showTip(TRF("As made: {value}. Right-click to put it back.", {"value", made}).c_str());
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) stage::setSimulationSetting(setting.key, setting.fallback, true);
        }
        if (ImGui::SmallButton(TRLF("Defaults##{group}", {"group", g.group}).c_str())) stage::resetSimulation(g.group, true);
        ImGui::TreePop();
    }
    // How each kind of animation plays (core/tuning.h): one group each for game and imported clips, Skyrim, MMD. Saved
    // in [Anim], [Skyrim] and [Mmd]; a scene playing takes a change on when it is let go.
    if (ImGui::TreeNode(steady(TRL("Animation")))) {
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped(TR("How each kind of animation plays, on top of what its pack says. As made, every pack plays exactly as "
                              "it always has. Packs themselves never change: these are yours."));
        ImGui::PopStyleColor();
        for (std::size_t g = 0; g < tuning::groupCount; ++g) {
            const auto group = static_cast<tuning::Group>(g);
            if (!ImGui::TreeNode(tuning::section(group), "%s", lang::tr(tuning::title(group)))) continue;
            const auto values = tuning::current(group);
            for (const auto& f : tuning::fields()) {
                if (!tuning::inGroup(f, group)) continue;
                const auto id = lang::label(std::string(f.label) + "##tune-" + tuning::section(group) + "-" + f.name);
                std::string fallbackText = f.fallback >= .5f ? TRC("a switch", "on") : TRC("a switch", "off");
                if (*f.format) {
                    char made[96];
                    std::snprintf(made, sizeof made, lang::tr(f.format), f.fallback);
                    fallbackText = made;
                }
                const auto hover = std::string(lang::tr(f.tip)) + "\n\n" +
                                   (*f.format ? TRF("As made: {value}. Right-click to put it back.", {"value", fallbackText}) : TRF("As made: {value}.", {"value", fallbackText}));
                if (!*f.format) {
                    bool on = values.on(f.key);
                    if (ImGui::Checkbox(id.c_str(), &on)) stage::setTuning(group, f.key, on ? 1.f : 0.f, true);
                    tip(hover.c_str());
                    continue;
                }
                float value = values[f.key];
                ImGui::SetNextItemWidth(180.f * s.scale);
                if (ImGui::SliderFloat(id.c_str(), &value, f.low, f.high, lang::tr(f.format), ImGuiSliderFlags_AlwaysClamp))
                    stage::setTuning(group, f.key, value, false);
                if (ImGui::IsItemDeactivatedAfterEdit()) stage::setTuning(group, f.key, value, true);
                tip(hover.c_str());
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) stage::setTuning(group, f.key, f.fallback, true);
            }
            if (ImGui::SmallButton(TRLF("Reset this group##tune-{group}", {"group", tuning::section(group)}).c_str())) stage::resetTuning(group);
            tip(TR("Every setting in this group back to as made (or to FAPS.ini's, where it sets one)."));
            ImGui::TreePop();
        }
        ImGui::TreePop();
    }
    // Other mods FAPS goes with, none needed.
    if (ImGui::TreeNode(steady(TRL("Other mods")))) {
        for (const auto& line : compat::describe()) ImGui::TextWrapped("%s", lang::shown(line).c_str());
        ImGui::TreePop();
    }
    // Who has touched F.A.P.S this session: its files, its code, its hooks, its SDK (game/outsiders.h). FAPS.log has each
    // one as it happened, with what changed.
    if (ImGui::TreeNode(steady(TRL("Other mods touching F.A.P.S")))) {
        const auto lines = outsiders::summary();
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextWrapped("%s", lines.empty() ? TR("None this session: nothing else has changed F.A.P.S's packs, settings or code, hooked "
                                                    "a call after it, or used its SDK.")
                                               : TR("This session, as FAPS.log tells it in full (lines starting [outside]):"));
        ImGui::PopStyleColor();
        for (const auto& line : lines) ImGui::BulletText("%s", line.c_str());
        bool watchMods = config::number(L"Settings", L"WatchOtherMods", 1) != 0;
        if (ImGui::Checkbox(TRL("Watch other mods' file writes (restart to apply)"), &watchMods))
            config::save(L"Settings", L"WatchOtherMods", watchMods ? 1 : 0, 1);
        tip(TR("F.A.P.S notes which mod in the game writes into its folder, so the log can say who changed a pack. Off, a change "
               "is still noticed and told, without the name. Its own code and hooks are checked either way."));
        ImGui::TreePop();
    }
    drawTranslating();
}

// First person: whose eyes, how the view follows the head, where the eye sits and how looking round feels. Every one
// changes at once, for a scene playing too, and is kept when let go.
void drawFirstPerson() {
    auto& s = studio();
    ImGui::Separator();
    if (!ImGui::CollapsingHeader(steady(TRL("First person")))) return;
    const auto check = [&](const char* name, bool& value, const char* what) {
        if (ImGui::Checkbox(name, &value)) saveExtra(&value);
        tip(what);
    };
    const auto slide = [&](const char* name, float& value, pov::Range range, const char* format, const char* what, ImGuiSliderFlags flags = 0) {
        ImGui::SetNextItemWidth(180.f * s.scale);
        ImGui::SliderFloat(name, &value, range.low, range.high, format, ImGuiSliderFlags_AlwaysClamp | flags);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&value);
        tip(what);
    };
    // The eye's place, dragged a millimetre a pixel: what is wanted is a few centimetres either way, which on a slider
    // over the whole metre each way would be a handful of pixels, a centimetre and more a step.
    const auto place = [&](const char* name, float& value, const char* what) {
        ImGui::SetNextItemWidth(180.f * s.scale);
        ImGui::DragFloat(name, &value, .1f, pov::eyeRange.low, pov::eyeRange.high, "%.1f cm", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&value);
        tip(what);
    };
    // Where the free camera can never have the view, first person can only be switched off.
    const auto never = camera::unavailableWhy();
    ImGui::BeginDisabled(!freeCamera || (!firstPerson && !never.empty()));
    const auto key = keyName(cameraKey);
    check(TRL("First person view"), firstPerson,
          TRF("See the scene through a character's own eyes: the camera sits in their head and goes wherever it goes. Needs the "
              "free camera. {key} steps from the free camera through each role's eyes and back.", {"key", key}).c_str());
    ImGui::EndDisabled();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("Whose eyes"));
    beside(130.f);
    viewChoice(-1.f);
    viewFeel();
    ImGui::BeginDisabled(povSettings.headTracking);
    check(TRL("Turn with the head"), povSettings.turnWithHead,
          TR("With a level horizon: the view turns round when the character does, and stays level. Off, it keeps facing where "
             "you left it until the head turns away past the look limits."));
    ImGui::EndDisabled();
    place(TRL("Eye up"), povSettings.eyeUp, TR("Moves the eye up in the head, or down, from where the character's own eyes are. Drag it: a millimetre a step."));
    place(TRL("Eye forward"), povSettings.eyeForward,
          TR("Out through the face, or back. A little forward keeps your own face and hair out of the picture. Drag it: a millimetre a step."));
    place(TRL("Eye side"), povSettings.eyeSide, TR("To the character's right, or below zero to their left. Drag it: a millimetre a step."));
    slide(TRL("Mouse sensitivity"), povSettings.sensitivity, pov::sensitivityRange, "%.2fx",
          TR("How far the mouse turns the look. At 1 it turns as the free camera does along the horizon."), ImGuiSliderFlags_Logarithmic);
    check(TRL("Invert Y"), povSettings.invertY, TR("Pulling the mouse back looks up."));
    slide(TRL("Look left and right"), povSettings.yawLimit, pov::yawLimitRange, "%.0f deg",
          TR("How far the look may turn from the head's own straight ahead, either way. 180 is all the way round."));
    slide(TRL("Look up and down"), povSettings.pitchLimit, pov::pitchLimitRange, "%.0f deg", TR("The same, up and down."));
    slide(TRL("Smoothing"), povSettings.smooth, pov::smoothRange, povSettings.smooth < .005f ? TRC("a switch", "off") : "%.2f s",
          TR("Eases the head's turns over about this long, for a calmer picture on fast animations. Off, the view follows the "
             "head exactly. The eye itself always stays in the head."));
    check(TRL("Keep above the floor"), povSettings.aboveFloor, TR("The eye never goes under the floor the scene stands on, even when the head does."));
    ImGui::BeginDisabled(!povSettings.aboveFloor);
    slide(TRL("Floor margin"), povSettings.floorMargin, pov::floorMarginRange, "%.0f cm", TR("The least height the eye keeps above that floor."));
    ImGui::EndDisabled();
    check(TRL("Hide your own headgear"), povHideHeadgear,
          TR("While you look through someone's eyes, their helmet, hat, mask, hood or glasses are hidden so they don't fill the "
             "picture, and put back when you leave. Only ever that character's."));
    check(TRL("Hide your own head too (trial)"), povHideHead,
          TR("Also hides that character's head, hair and face while you look through their eyes. A trial: on some characters it "
             "may hide more than it should, or less."));
    if (ImGui::Button(TRL("Defaults##firstperson"))) {
        // How the view feels back as made; whether it is on, and whose eyes, stay as chosen.
        for (const auto& e : extras)
            if (std::strncmp(e.name, "FirstPerson", 11) == 0 && e.flag != &firstPerson && e.whole != &firstPersonRole) {
                setExtra(e, e.made);
                saveExtra(e);
            }
    }
    tip(TR("Every setting here back to as made. Whether first person is on, and whose eyes, stay as they are."));
    // How it stands, as the camera's own line does above.
    const auto now = director::info();
    const auto roles = viewRoles();
    std::string stands = TR("First person: off");
    if (now.who == director::Who::pov) {
        stands = TRF("First person: through {eyes}", {"eyes", eyesOf(roles, now.povRole)});
#ifndef FAPS_RELEASE
        // Dev builds: which of its two sources the view rides (game/stage.h, povHead).
        stands += std::string(", by the head as ") + (now.povDrawn ? "the game draws it" : "the scene poses it");
#endif
    } else if (firstPerson && !freeCamera) stands = TR("First person: needs the free camera");
    else if (firstPerson && !never.empty()) stands = TRF("First person: unavailable: the free camera is unavailable ({why})", {"why", lang::shown(never)});
    else if (firstPerson && now.live && now.povWaiting)
        stands = TRF("First person: waiting for someone to look through ({who})", {"who", roleLabel(roles, viewedRole(roles, firstPersonRole))});
    else if (firstPerson) stands = TR("First person: on: starts with the next scene filmed with the free camera");
    ImGui::PushStyleColor(ImGuiCol_Text, quiet);
    ImGui::TextWrapped("%s", stands.c_str());
    ImGui::PopStyleColor();
}

// ---- Keys --------------------------------------------------------------------------------------

bool keyDownNow(int key) { return (ml::input::AsyncKeyRaw(key) & 0x8000) != 0; }

// Numpad Enter has the main Enter's key code, so its presses are counted from the game window's messages instead
// (overlay/hooks/input.cpp). Read once a frame, so whichever action has it, or Settings waiting for a key, sees each
// press; held, for the Scene key, until Enter is let go.
bool numpadEnterPressed = false, numpadEnterHeld = false;

void readNumpadEnter() {
    static unsigned seen = ml::input::NumpadEnters();
    const auto count = ml::input::NumpadEnters();
    numpadEnterPressed = count != seen && ml::State::ForegroundIsOurs();
    seen = count;
    numpadEnterHeld = numpadEnterPressed || (numpadEnterHeld && keyDownNow(VK_RETURN));
}

// Setting a key in Settings: the action waiting for its key (-1: none); the key that ended the wait, which fires nothing
// until it is let go and a moment after, as the windows hear of a key a little later than F.A.P.S reads it; and what the
// last key set or refused said.
struct KeyWait {
    int action = -1;
    keys::Wait wait;
    int ending = 0;
    ULONGLONG endedAt = 0;
    std::string note;  // in English, as FAPS.log has it: drawn with lang::shown
    bool noteBad = false;
};
KeyWait keyWait;
// One more sentence behind it: those of keys.h begin with the blank between the two.
void addKeyNote(const std::string& more) {
    if (!more.empty()) keyWait.note = lang::joined(keyWait.note, more.substr(1));
}
// Keys the player has in Settings.ini that F.A.P.S cannot take (keys::Reading::refused): said in the first window the first
// time it is open, till it is closed; then they are taken out of the file, which did nothing with them, and the next
// start has nothing to say. An action given another key meanwhile is no longer among them.
std::vector<std::pair<std::size_t, int>> keysRefused;
bool refusedSeen = false;
bool settingKey = false;  // F.A.P.S's own keys wait for it (PollToggle)

// The windows as the emergency key opened them: the first window comes to the front at its keys and says what to do
// (keys::Emergency::advice), until every window is put away.
struct Rescue {
    bool opened = false;
    int front = 0;   // frames left in which the first window takes the front
    int scroll = 0;  // frames left in which it scrolls down to its keys
};
Rescue rescue;

// What is new, in the place of the first window's keys, until its button is clicked again (or the keys' own, or the
// emergency key opens F.A.P.S). For this sitting alone: the game always starts with it away.
bool newsShown = false;
// The languages, there as well: until one is chosen, or their button or another is clicked.
bool languagesShown = false;
int languagesScroll = 0;  // frames left in which the window scrolls down to them, as Rescue::scroll is for the keys

// Where a click made other things lie under the pointer: a language chosen takes the list away from over the keys' buttons,
// and what stands above a page of the first window slides along with it where that window scrolls. The second click of a
// double click is not meant for any of them (dropSecondClick).
struct Shifted {
    double when = -1.;
    ImVec2 at;
} shifted;
void noteShift() { shifted = {ImGui::GetTime(), ImGui::GetIO().MousePos}; }
// Before anything is drawn: with the mouse hardly moved, a press within half a second is nobody's till it is let go.
void dropSecondClick() {
    if (ImGui::GetTime() - shifted.when > .5 || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
    const auto to = ImGui::GetIO().MousePos;
    const float near_ = 20.f * studio().scale;
    if (std::fabs(to.x - shifted.at.x) <= near_ && std::fabs(to.y - shifted.at.y) <= near_) ImGui::SetKeyOwner(ImGuiKey_MouseLeft, ImGuiKeyOwner_Any, ImGuiInputFlags_LockUntilRelease);
}
// Whether the first window shows its keys: as the player chose, else only while the emergency key has it open.
bool keysShown() { return !newsShown && !languagesShown && (keysPage ? keysPage == 1 : rescue.opened); }
void showKeys(bool show) {
    keysPage = show ? 1 : 2;
    saveExtra(&keysPage);
    newsShown = languagesShown = false;
    if (show) rescue.scroll = 6;
    noteShift();
}

// The emergency key retired, or came back on: its mark goes into Settings.ini, which updates leave alone, and FAPS.log
// says how it stands now.
void emergencyChanged() {
    emergency.keep(config::own());
    LOG("Keys: %s", emergency.told(keySet).c_str());
}

keys::Wait::Down keysDown() {
    keys::Wait::Down down{};
    for (int key = 1; key < 256; ++key) down[static_cast<std::size_t>(key)] = keyDownNow(key);
    return down;
}

void waitForKey(int action) {
    keyWait.wait.begin(keysDown());
    keyWait.action = action;
    keyWait.note.clear();
    // Meanwhile the keyboard doesn't move through or press anything in the windows (Render keeps it so).
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
}

// Settings changed the keys from `was`. `pressedFor`: the action given the key the player pressed for it just now, or
// -1 when no key was pressed (F.A.P.S's own by a right-click, Default keys). Menu given a key the player pressed
// shows they have it: the emergency key retires. Another action's key doesn't retire it, as Menu may still be on a key
// their keyboard lacks. And Menu moved without a press brings a retired emergency key back, as the key they had for
// Menu opens nothing now: what Settings says of the change says so. FAPS.log hears of it whenever how the emergency
// key stands reads differently, which covers an action taking that very key, or giving it up.
void tellEmergency(const keys::Set& was, int pressedFor) {
    const auto toldBefore = emergency.told(was);
    const auto change = emergency.keysChanged(was, keySet, pressedFor);
    if (change != keys::Emergency::Change::none || emergency.told(keySet) != toldBefore) emergencyChanged();
    if (change == keys::Emergency::Change::back) addKeyNote(emergency.backNote(keySet));
}

// Gives an action its key at once and keeps it in Settings.ini; an action that had that key takes this one's old key.
// Every key the files wouldn't give as Settings shows it is saved, not only those that changed (keys::keep).
// `pressed`: the player pressed that key for it just now; not so for F.A.P.S's own, put back by a right-click.
void setKey(std::size_t action, int key, bool pressed) {
    const auto was = keySet;
    const int other = keys::choose(keySet, action, key);
    keysRefused.erase(std::remove_if(keysRefused.begin(), keysRefused.end(), [&](const auto& one) { return one.first == action; }), keysRefused.end());
    keys::keep(config::own(), config::shipped(), keySet);
    auto& note = keyWait.note;
    // Translators: {action} and {other} are the names of F.A.P.S's keys: Menu, Play, Studio, Next ...
    const auto who = lang::inner("action", keys::actions[action].name), its = lang::inner("key", keys::name(key));
    if (key == keys::none) note = keySet == was ? TR_SAY("{action} has no key.", who) : TR_SAY("{action} has no key now.", who);
    else if (other >= 0)
        note = TR_SAY("{action} is {key} now, and {other}, which had it, takes {old}.", who, its,
                      lang::inner("other", keys::actions[static_cast<std::size_t>(other)].name), lang::inner("old", keys::name(was[action])));
    else note = keySet == was ? TR_SAY("{action} is {key} already.", who, its) : TR_SAY("{action} is {key} now.", who, its);
    keyWait.noteBad = false;
    if (keySet != was) LOG("Keys: %s", note.c_str());
    tellEmergency(was, pressed ? static_cast<int>(action) : -1);
}

void defaultKeys() {
    const auto was = keySet;
    keysRefused.clear();
    keySet = keys::made();
    keys::keep(config::own(), config::shipped(), keySet);
    keyWait.note = TR_MARK("F.A.P.S's own keys are back.");
    keyWait.noteBad = false;
    LOG("Keys: F.A.P.S's own keys are back.");
    tellEmergency(was, -1);
}

// Num Lock's state, as what the numpad's digits send depends on it (keys::numpadWithoutNumLock). F.A.P.S's own call
// isn't blanked by the overlay's GetKeyState hook.
bool numLockOff() { return (::GetKeyState(VK_NUMLOCK) & 1) == 0; }

// The next key pressed while an action waits (keys::Wait): taken; refused, with why, and the wait goes on; or Escape,
// which gives up.
void takeKey(ULONGLONG now) {
    auto& w = keyWait;
    const auto step = w.wait.step(keysDown(), numpadEnterPressed, now);
    using Outcome = keys::Wait::Outcome;
    if (step.outcome == Outcome::none) return;
    if (step.outcome == Outcome::refused) {
        w.note = keys::refusedNote(step.key, numLockOff());
        w.noteBad = true;
        return;
    }
    const auto action = static_cast<std::size_t>(w.action);
    // An action without a key has none to give in return for another's that must have one.
    if (step.outcome == Outcome::taken)
        if (const int has = keys::keptBy(keySet, action, step.key); has >= 0) {
            w.note = TR_SAY("{key} is {action}'s key. Press another, or give {action} a different key first.", lang::inner("key", keys::name(step.key)),
                            lang::inner("action", keys::actions[static_cast<std::size_t>(has)].name));
            w.noteBad = true;
            return;
        }
    w.action = -1;
    w.ending = step.key == numpadEnter ? VK_RETURN : step.key;
    if (step.outcome == Outcome::taken) {
        setKey(action, step.key, true);
        addKeyNote(keys::numLockNote(step.key, numLockOff()));
    } else {
        const auto who = lang::inner("action", keys::actions[action].name);
        w.note = keySet[action] == keys::none ? TR_SAY("{action} still has no key.", who) : TR_SAY("{action} keeps {key}.", who, lang::inner("key", keys::name(keySet[action])));
        w.noteBad = false;
    }
}

// Once a frame: true while F.A.P.S's own keys must wait - while an action waits for its key, and until the key that
// ended it is let go. The keys put away gives up waiting. Keys pressed while another program is in front are never
// taken, nor one still held from there when the game is back in front.
bool pollKeyWait(ULONGLONG now) {
    auto& w = keyWait;
    if (w.ending && !keyDownNow(w.ending)) {
        w.ending = 0;
        w.endedAt = now;
    }
    if (!studio().mainOpen || !keysShown()) {
        w.action = -1;
        w.note.clear();
    }
    if (!studio().mainOpen) {
        if (refusedSeen) {
            for (const auto& [action, key] : keysRefused) config::removeFrom(config::own(), L"Keys", keys::actions[action].key);
            keysRefused.clear();
        }
    }
    if (w.action >= 0) {
        if (ml::State::ForegroundIsOurs()) takeKey(now);
        else w.wait.away();
    }
    return w.action >= 0 || w.ending || now - w.endedAt < 300;
}

// Which of the player's keys F.A.P.S could not take, and what those actions have instead.
void refusedKeys() {
    for (const auto& [action, key] : keysRefused) {
        ImGui::PushStyleColor(ImGuiCol_Text, bad);
        ImGui::TextWrapped("%s", lang::shown(keys::leftOutNote(action, key, keySet[action])).c_str());
        ImGui::PopStyleColor();
        refusedSeen = true;
    }
}

// The keys, a page at the bottom of the first window: a button each shows its key; clicked, it waits for the next key
// pressed, which becomes that action's. `tight`: there is little height for them (a large interface size), so the actions
// that may be without a key share a line.
void drawKeys(bool tight) {
    auto& s = studio();
    auto& w = keyWait;
    const float top = ImGui::GetCursorPosY();
    // Opened with the emergency key: what to do, above the keys it is about. Once another action has been given that
    // very key, a warning instead, as closing the windows now could leave no key that opens them.
    if (rescue.opened) {
        bool urgent = false;
        const auto advice = emergency.advice(keySet, urgent);
        if (!advice.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, urgent ? bad : gold);
            ImGui::TextWrapped("%s", lang::shown(advice).c_str());
            ImGui::PopStyleColor();
        }
    }
    bool overKey = false;
    for (std::size_t i = 0; i < keys::actions.size(); ++i) {
        const auto& action = keys::actions[i];
        const bool waiting = w.action == static_cast<int>(i);
        const bool shares = tight && keys::mayHaveNone(i), first = !i || !keys::mayHaveNone(i - 1);
        const auto label = (waiting ? std::string(TR("Press a key...")) : (shares ? std::string(lang::tr(action.name)) + ": " : std::string()) + keyName(keySet[i])) + "###key" + std::to_string(i);
        if (shares && !first) ImGui::SameLine();
        if (skin::button(label.c_str(), {(shares ? 114.f : 130.f) * s.scale, 0}, waiting ? skin::Candy::gold : skin::Candy::cloud)) {
            if (waiting) w.action = -1;
            else waitForKey(static_cast<int>(i));
        }
        overKey = overKey || ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            w.action = -1;
            setKey(i, action.made, false);
        }
        auto help = action.made == keys::none
                              ? std::string(TR("Click, then press the key you want for this; Esc leaves it as it is. Right-click for no key. A key the game uses as well does both."))
                              : TRF("Click, then press the key you want for this; Esc keeps the one it has. Right-click for F.A.P.S's own, {key}. "
                                    "A key the game uses as well does both.", {"key", keyName(action.made)});
        if (shares) help = std::string(lang::tr(action.what)) + ". " + help;
        tip(help.c_str());
        if (shares) continue;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(waiting ? gold : quiet, "%s", waiting ? TR("Esc cancels") : lang::tr(action.what));
        ImGui::PopTextWrapPos();
    }
    // A click anywhere else gives up waiting.
    if (w.action >= 0 && !overKey &&
        (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle)))
        w.action = -1;
    if (!w.note.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, w.noteBad ? bad : good);
        ImGui::TextWrapped("%s", lang::shown(w.note).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::BeginDisabled(keySet == keys::made());
    if (skin::button(TRL("Default keys"))) {
        w.action = -1;
        defaultKeys();
    }
    ImGui::EndDisabled();
    tip(TR("Every key back to F.A.P.S's own: Num Enter, Num *, Num -, Num +, Num / and Num ., and none for Exact, Gear and HUD."));
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, quiet);
    ImGui::TextWrapped(tight ? TR("Click a key, then press the one you want.") : TR("Click a key, then press the one you want. Kept in bin64\\FAPS\\Settings.ini, which updates leave alone."));
    ImGui::PopStyleColor();
    // The emergency key: how it stands, and the way back to it for a keyboard that has lost Menu's key.
    {
        using State = keys::Emergency::State;
        const auto state = emergency.state(keySet);
        const int holder = emergency.holder(keySet);
        const auto key = keyName(emergency.key()), menu = keyName(menuKey);
        const std::string whose = holder >= 0 ? lang::tr(keys::actions[static_cast<std::size_t>(holder)].name) : "";
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(quiet, "%s", lang::shown(emergency.status(keySet)).c_str());
        std::string about;
        if (state == State::off) about = TRF("Emergency under [Keys] in that file is empty or 0, so only {menu} opens F.A.P.S.", {"menu", menu});
        else if (holder >= 0) about = TRF("{key} is {action}'s key, so it can't be the emergency key as well. Give {action} another key first.", {"key", key}, {"action", whose});
        else if (state == State::on)
            about = TRF("{key} opens F.A.P.S as well, for a keyboard without {menu}. It stops once you give Menu a key here or open F.A.P.S with {menu}, "
                        "so another mod can have {key}.", {"key", key}, {"menu", menu});
        else about = TRF("F.A.P.S doesn't read {key} any more, so another mod can have it. Turn it on again if {menu} can no longer open F.A.P.S.", {"key", key}, {"menu", menu});
        tip(about.c_str());
        if (state == State::retired) {
            ImGui::SameLine();
            ImGui::BeginDisabled(holder >= 0);
            if (skin::button(TRL("Turn on again###emergency")) && emergency.turnOn(keySet)) emergencyChanged();
            ImGui::EndDisabled();
            tip(TRF("{key} opens F.A.P.S again, until you give Menu a key here or open F.A.P.S with {menu}.", {"key", key}, {"menu", menu}).c_str());
        }
    }
    // Opened with the emergency key, or by its button, the window scrolls down to its keys: over the frames it takes to find its size, and
    // again whenever what is said here grows or shrinks, so the last line is never left under the window's edge.
    static float tallBefore = 0.f;
    const float tall = ImGui::GetCursorPosY() - top;
    if (rescue.opened && tall != tallBefore) rescue.scroll = (std::max)(rescue.scroll, 3);
    tallBefore = tall;
    if (rescue.scroll > 0) {
        --rescue.scroll;
        ImGui::SetScrollHereY(1.f);
    }
}

// The keys at start. Keys set by hand in FAPS.ini, from before they could be set here, are copied into Settings.ini
// first, so the next update - which puts FAPS.ini back as shipped - doesn't lose them. What reading settled (two
// actions given one key, or a Settings.ini value left out) is kept there after, so later starts read what Settings shows.
void readKeys() {
    const auto own = config::own(), shipped = config::shipped();
    const auto list = [](const std::vector<std::size_t>& which) {
        std::string text;
        for (const auto i : which) text += (text.empty() ? "" : ", ") + std::string(keys::actions[i].name) + " " + keys::name(keySet[i]);
        return text;
    };
    const auto kept = keys::migrate(own, shipped);
    const auto reading = keys::read(own, shipped);
    for (const auto& note : reading.notes) LOG("Keys: %s", note.c_str());
    keySet = reading.keys;
    keysRefused = reading.refused;
    refusedSeen = false;
    if (!kept.empty())
        LOG("Keys: %s, set in FAPS.ini, %s kept in FAPS\\Settings.ini from now on, as every update puts FAPS.ini back as shipped.",
            list(kept).c_str(), kept.size() == 1 ? "is" : "are");
    const auto settled = keys::keep(own, shipped, keySet);
    if (!settled.empty())
        LOG("Keys: %s %s kept in FAPS\\Settings.ini from now on, so a later start or update doesn't move %s.", list(settled).c_str(),
            settled.size() == 1 ? "is" : "are", settled.size() == 1 ? "it" : "them");
    // The emergency key last: whether it is on depends on the keys as the files now have them. Where the player set a
    // key before, it is retired here, and marked so in Settings.ini. FAPS.log says how it stands, every start.
    std::vector<std::string> notes;
    emergency = keys::Emergency::read(own, shipped, &notes);
    for (const auto& note : notes) LOG("Keys: %s", note.c_str());
    rescue = {};
    emergencyChanged();
}

// How something stands, under its switch: wrapped, as Settings is narrow. `line`: "Camera: %s", in the player's language.
void statusLine(const char* line, const std::string& how) {
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(quiet, line, lang::shown(how).c_str());
    ImGui::PopTextWrapPos();
}

// Whether the interface's font has every letter of a text.
bool drawable(const std::string& text) {
    auto* font = studio().body;
    for (const char *at = text.c_str(), *const end = at + text.size(); font && at < end;) {
        unsigned c = 0;
        at += ImTextCharFromUtf8(&c, at, end);
        if (c > ' ' && !font->FindGlyphNoFallback(static_cast<ImWchar>(c))) return false;
    }
    return true;
}

// A language's own name for itself; its code when its file is gone, or there are no letters for it here.
std::string languageName(const std::vector<lang::Language>& all, const std::string& code) {
    for (const auto& one : all)
        if (one.code == code && drawable(one.name)) return one.name;
    return code;
}
// Translators: the first line of a list of languages, with the language it comes to.
std::string automaticName(const std::vector<lang::Language>& all) { return TRF("Automatic ({language})", {"language", languageName(all, language::automatic())}); }

// F.A.P.S's language: what the game is in, or one of those there are, each by its own name for itself.
void languageRow() {
    auto& s = studio();
    const auto all = lang::languages();
    const auto nameOf = [&](const std::string& code) { return languageName(all, code); };
    const auto automatic = automaticName(all);
    const bool alone = language::setting() == "auto";
    ImGui::SetNextItemWidth(180.f * s.scale);
    // In English beside the player's own word: it is what somebody looks for who finds F.A.P.S in a language not theirs.
    const std::string here = TR("Language");
    const bool open = ImGui::BeginCombo(((here == "Language" ? here : here + " / Language") + "###language").c_str(), alone ? automatic.c_str() : nameOf(language::setting()).c_str(), ImGuiComboFlags_HeightLargest);
    // Their names are drawn whatever the language is, from the moment somebody means to look at them.
    const bool looking = open || ImGui::IsItemHovered() || ImGui::IsItemFocused();
    if (!open) tip(TR("Automatic follows the language of the game's text, then Steam's for the game, then Windows'. More languages can be put into bin64\\FAPS\\Languages."));
    if (looking)
        for (const auto& one : all) noteWords(one.name);
    if (!open) return;
    const auto row = [](const std::string& label, const std::string& code) {
        if (!ImGui::Selectable((label + "###" + code).c_str(), language::setting() == code)) return;
        language::choose(code);
        noteShift();  // the sliders under it
    };
    row(automatic, "auto");
    for (const auto& one : all) row(nameOf(one.code), one.code);
    ImGui::EndCombo();
}

void drawSettings() {
    auto& s = studio();
    const float wide = widthOf("###faps-settings", 400.f);
    placeFirst("###faps-settings", settingsPlace(), 24.f, wide);
    // Never taller than the screen below its first place: with first person's rows it would be, on a 1080-line screen, even
    // with nothing unfolded.
    const float tallest = (std::max)(200.f, ImGui::GetIO().DisplaySize.y - 30.f * s.scale);
    ImGui::SetNextWindowSizeConstraints({wide * s.scale, 0}, {wide * s.scale, tallest});
    if (skin::begin("###faps-settings", TR("Settings"), &s.settingsOpen, 3, ImGuiWindowFlags_AlwaysAutoResize)) {
        notePlace("###faps-settings");
        static Rows rows;
        beginRows(rows, tallest);
        languageRow();
        ImGui::SetNextItemWidth(180.f * s.scale);
        // Put to use once it is let go, or the slider would run away from under the mouse; kept till then, since Dear ImGui
        // sets nothing any more in the frame the button comes up.
        static float percent = 100.f;
        static bool sizing = false;
        if (!sizing) percent = userScale * 100.f;
        ImGui::SliderFloat(TRL("Interface size"), &percent, 75.f, 200.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp);
        sizing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            userScale = std::round(percent) / 100.f;
            pendingScale = displayScale * userScale;
            saveSetting(L"InterfaceSize", static_cast<int>(std::lround(percent)));
        }
        ImGui::SetNextItemWidth(180.f * s.scale);
        float loud = volume * 100.f;
        if (ImGui::SliderFloat(TRL("Volume"), &loud, 0.f, 100.f, "%.0f%%")) sound::setMaster(volume = loud / 100.f);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"Volume", static_cast<int>(loud));
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat(TRL("Audio offset"), &audioOffset, -250.f, 250.f, "%.0f ms")) stage::setAudioOffset(audioOffset);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"AudioOffset", static_cast<int>(audioOffset) + 1000);
        tip(TR("Raise it if sound comes late through your speakers or headset."));
        if (ImGui::Checkbox(TRL("Hands reach partners"), &partners)) {
            stage::setPartnerContacts(partners);
            saveSetting(L"Partners", partners);
        }
        tip(TR("Hands that touch another character in the animation touch them here, whatever their size."));
        if (exactAlignment) {
            ImGui::TextColored(quiet, TR("Not while Exact alignment is on (Play window)."));
            tip(TR("Exact alignment leaves out hands reaching for partners, the pack's holds and keeping limbs out of the body. Your settings for them count again once it is off."));
        }
        faceRows(true);
        if (ImGui::Checkbox(TRL("Loop packs smoothly"), &loopPacks)) saveExtra(&loopPacks);
        tip(TR("Every pack you play from here goes round and round until you stop it, its end running straight on into its start. The Play "
               "window has the same for a single pack, and that wins over this. Nothing is written into a pack, and packs that other mods "
               "play end as they always have."));
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat(TRL("List characters within"), &castReach, 10.f, 200.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp)) castReach = std::round(castReach);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"CastReach", static_cast<int>(castReach));
        tip(TR("How far the Play window and the Studio look for characters to cast, in metres from you. A camp or a town square can reach further than you think; very far off, the game may not be drawing someone until they are brought in."));
        if (ImGui::Checkbox(TRL("Block game input while F.A.P.S is open"), &blockInput)) saveSetting(L"BlockGameInput", blockInput);
        tip(TR("The game gets no keys, mouse or controller from you while F.A.P.S is open, so reaching for a window never turns "
               "the camera. Close F.A.P.S with its key to play. Off, the mouse turns the game's camera away from the windows."));
        if (ImGui::Checkbox(TRL("Hold the player still while a scene plays"), &holdPlayer)) saveSetting(L"HoldPlayer", holdPlayer);
        tip(TR("The game gets no keys or mouse from you until the scene stops, so nobody walks or swings mid-dance."));
        if (ImGui::Checkbox(TRL("Free camera while a scene plays"), &freeCamera)) saveSetting(L"FreeCamera", freeCamera);
        tip(TR("Fly the view anywhere around the scene: mouse to look, WASD to move, Space and Ctrl for up and down, Shift faster, Alt slower, "
               "the wheel for how fast. With a window open, hold the right mouse button to look."));
        statusLine(TR("Camera: %s"), camera::status());
        ImGui::BeginDisabled(!freeCamera);
        const auto multiple = [&](const char* name, float& value, float low, float high, const char* what) {
            ImGui::SetNextItemWidth(180.f * s.scale);
            ImGui::SliderFloat(name, &value, low, high, "%.2fx", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
            if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&value);
            tip(what);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                value = 1.f;
                saveExtra(&value);
            }
        };
        multiple(TRL("Free camera speed"), cameraPace, slowestFlight, fastestFlight,
                 TR("How fast the free camera flies. The mouse wheel sets it too, while you fly. Shift and Alt still make it faster and slower. Right-click for as made."));
        multiple(TRL("Mouse sensitivity##camera"), cameraSensitivity, .1f, 5.f,
                 TR("How far the mouse turns the free camera. First person has its own, below. Right-click for as made."));
        if (ImGui::Checkbox(TRL("Keep characters drawn when the camera is close"), &keepClose)) saveExtra(&keepClose);
        tip(TR("The game hides a character once the camera comes within about 0.8 m of their head. On, F.A.P.S asks the game not "
               "to while its own camera has the view, so you can film as close as you like. The line below says how it stands. "
               "First person asks for this by itself."));
        statusLine(TR("Close characters: %s"), camera::keepCloseStatus(true));
        // Not greyed with the free camera off: what is F.A.P.S's own is out of the picture then as well.
        ImGui::EndDisabled();
        hudRow(true);
        hudParts();
        ImGui::BeginDisabled(!freeCamera);
        statusLine(TR("Game HUD: %s"), hud::status());
        if (ImGui::Checkbox(TRL("MMD cameras direct the free camera"), &mmdCamera)) saveSetting(L"MmdCamera", mmdCamera);
        tip(TR("A pack with an MMD camera on its Camera lane films the scene itself: the free camera follows it, framing the "
               "character it is set to follow. Off, you fly the camera yourself. The Play window has the same switch."));
        if (ImGui::Checkbox(TRL("MMD cameras use their own lens"), &mmdLens)) saveExtra(&mmdLens);
        tip(TR("An MMD camera zooms: its field of view is set shot by shot. On, the game films through it too, so each shot looks as "
               "it does in MMD. The game's own field of view is back as soon as the camera lets go. Off, the game's stays, and the "
               "camera moves nearer or further instead."));
        if (const auto why = mmdLens ? camera::lensWhyNot() : std::string(); !why.empty())
            statusLine(TR("MMD lens: %s"), TRF("unavailable: {why}", lang::inner("why", why)));
        // MMD cameras corrected, as every pack has it; the Play window gives a pack its own.
        if (ImGui::Checkbox(TRL("Correct MMD cameras"), &mmdCorrect)) saveExtra(&mmdCorrect);
        tip(TR("For MMD cameras that film too low or too high. Off, nothing is corrected. This is what every "
               "pack shares: a pack given its own in the Play window keeps that. Nothing is written into a pack."));
        ImGui::BeginDisabled(!mmdCorrect);
        ImGui::Indent();
        if (ImGui::Checkbox(TRL("Auto##mmdcorrect"), &mmdCorrectAuto)) saveExtra(&mmdCorrectAuto);
        tip(lang::tr(correctionAutoTip));
        ImGui::SetNextItemWidth(180.f * s.scale);
        if (ImGui::SliderFloat(TRL("Offset##mmdcorrect"), &mmdCorrectOffset, -60.f, 60.f, "%+.0f cm", ImGuiSliderFlags_AlwaysClamp))
            mmdCorrectOffset = std::round(mmdCorrectOffset);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveExtra(&mmdCorrectOffset);
        tip(lang::tr(correctionOffsetTip));
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            mmdCorrectOffset = 0.f;
            saveExtra(&mmdCorrectOffset);
        }
        ImGui::Unindent();
        ImGui::EndDisabled();
        // Read from the game once its lens can be: then there is nothing to set.
        ImGui::BeginDisabled(camera::gameLens() > 0.f);
        ImGui::SetNextItemWidth(180.f * s.scale);
        float gamesOwn = fieldOfViewNow();
        if (ImGui::SliderFloat(TRL("Game's field of view"), &gamesOwn, 20.f, 120.f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp))
            gameFieldOfView = std::round(gamesOwn);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"GameFieldOfView", static_cast<int>(gameFieldOfView));
        ImGui::EndDisabled();
        tip(TR("The game's own vertical field of view. F.A.P.S reads it from the game, so there is normally nothing to set. Only where "
               "it can't, after a game update say, is this used: to frame MMD cameras through the game's lens, and for a focus "
               "effect. Raise it if MMD shots look too close."));
        if (ImGui::Checkbox(TRL("Camera shots direct the free camera"), &packShots)) saveSetting(L"PackShots", packShots);
        tip(TR("A pack's placed shots (on its Camera lane) film the scene: cameras that stand still, and cameras that follow "
               "someone and keep them in view. The Play window has the same switch."));
        ImGui::SetNextItemWidth(180.f * s.scale);
        float back = cameraTakeBack;
        if (ImGui::SliderFloat(TRL("Camera comes back after"), &back, 0.f, 30.f, back < .5f ? TR("never") : "%.0f s", ImGuiSliderFlags_AlwaysClamp))
            cameraTakeBack = std::round(back);
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"CameraTakeBack", static_cast<int>(cameraTakeBack));
        tip(TR("Moving or looking takes the camera from a shot or an MMD camera. It goes back to them, gliding, once you leave it "
               "still this long; at \"never\" it stays yours until the scene ends."));
        ImGui::EndDisabled();
        if (ImGui::Checkbox(TRL("Screen effects"), &screenEffects)) {
            saveSetting(L"ScreenEffects", screenEffects);
            stage::setScreenEffects(screenEffects);
        }
        tip(TR("A pack's fades, flashes, colour, blur and focus over the game's picture (its Effects row), and other mods'. "
               "Off, the picture stays as the game draws it."));
        if (ImGui::Checkbox(TRL("Windows fade while a scene plays"), &fadeWhilePlaying)) saveSetting(L"FadeWhilePlaying", fadeWhilePlaying);
        tip(TR("Every window but its play and pause button turns see-through while a scene plays, so the scene shows. They come back "
               "while the mouse moves over them, and when the scene is paused."));
        ImGui::BeginDisabled(!fadeWhilePlaying);
        ImGui::SetNextItemWidth(180.f * s.scale);
        float shown = fadeOpacity * 100.f;
        if (ImGui::SliderFloat(TRL("Faded windows show"), &shown, 5.f, 100.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) fadeOpacity = shown / 100.f;
        if (ImGui::IsItemDeactivatedAfterEdit()) saveSetting(L"FadeOpacity", static_cast<int>(std::lround(shown)));
        tip(TR("How much of a faded window still shows: 5% barely, 100% not faded at all."));
        ImGui::EndDisabled();
        drawFirstPerson();
        drawSimulation();
        drawAdvanced();
        endRows(rows, "###faps-settings");
        const float below = ImGui::GetCursorPosY();
        ImGui::Separator();
        // The keys used to be here: the way to them, for whoever looks for them where they were.
        if (skin::button(TRL("Controls..."))) {
            s.mainOpen = true;
            showKeys(true);
            rescue.front = 6;
        }
        tip(TR("F.A.P.S's keys, in its first window: click one, then press the key you want for it."));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(quiet, TR("In F.A.P.S's first window."));
        rows.below = ImGui::GetCursorPosY() - below;
        noteWidth("###faps-settings");
    }
    skin::end();
}

// ---- F.A.P.S -----------------------------------------------------------------------------------

// On the first start: what the keys do, as they are set now, until the player puts it away.
void welcomePanel() {
    auto& s = studio();
    ImGui::PushFont(s.title);
    ImGui::TextUnformatted(TR("Welcome to F.A.P.S"));
    ImGui::PopFont();
    ImGui::TextWrapped(TR("F.A.P.S plays animations on the game's characters. It brings none of its own: import one in the Play window, choose who plays each part, "
                          "and press Play."));
    const auto row = [&](const std::string& key, const char* what) {
        ImGui::TextColored(gold, "%s", key.c_str());
        beside(130.f);
        ImGui::TextUnformatted(what);
    };
    row(keyName(menuKey), TR("opens and closes F.A.P.S"));
    row(keyName(playKey), TR("the Play window"));
    row(keyName(studioKey), TR("the Studio, for making packs"));
    row(keyName(sceneKey), TR("plays and pauses; held, it stops"));
    row(keyName(nextKey), TR("the scene's next stage"));
    row(keyName(cameraKey), TR("free camera, or a role's own eyes"));
    if (skin::button(TRL("Got it"), {0, 0}, skin::Candy::coral)) {
        welcome = false;
        config::save(L"Settings", L"Welcome", 0, 0);
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, TR("Change any key with the Controls button below."));
    ImGui::Separator();
}

// How large a flag is beside a line of text, and the blanks that leave room for one before it.
ImVec2 flagSize() {
    const float tall = std::round(ImGui::GetTextLineHeight() * .72f);
    return {std::round(tall * 1.5f), tall};
}
std::string roomForFlag() {
    const float wide = flagSize().x + 7.f * studio().scale, blank = (std::max)(1.f, ImGui::CalcTextSize(" ").x);
    return std::string(static_cast<std::size_t>(std::ceil(wide / blank)), ' ');
}
// Over the last item, `left` in from its edge.
void drawFlag(const std::string& code, float left) {
    const auto from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax(), size = flagSize();
    const ImVec2 at{std::round(from.x + left), std::round((from.y + to.y - size.y) * .5f)};
    flags::draw(ImGui::GetWindowDrawList(), at, {at.x + size.x, at.y + size.y}, code);
}

// The language F.A.P.S is in, by its flag and its code's first letters, which anybody finds who can't read the rest: a
// click shows the others below.
void languageButton() {
    const auto& code = lang::inUse();
    std::string letters = code.substr(0, code.find('-'));
    for (auto& c : letters) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (skin::button((roomForFlag() + letters + "###languages").c_str(), {0, 0}, languagesShown ? skin::Candy::coral : skin::Candy::cloud)) {
        languagesShown = !languagesShown;
        newsShown = false;
        if (languagesShown) languagesScroll = 6;
        noteShift();
    }
    drawFlag(code, ImGui::GetStyle().FramePadding.x);
    tip(languagesShown ? TR("Puts the list away.") : TR("Shows the languages F.A.P.S's windows can be in, to choose one."));
}

// The languages, below their button. One click chooses one, and the list is gone.
void drawLanguages() {
    const auto all = lang::languages();
    // Their names are drawn whatever the language is.
    for (const auto& one : all) noteWords(one.name);
    const auto room = roomForFlag();
    const float tall = ImGui::GetTextLineHeight() + 8.f * studio().scale;
    const auto row = [&](const std::string& name, const std::string& id, const std::string& flag, const std::string& chosen) {
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.f, .5f));
        const bool clicked = ImGui::Selectable((room + name + "###language-" + id).c_str(), language::setting() == chosen, 0, {0.f, tall});
        ImGui::PopStyleVar();
        drawFlag(flag, ImGui::GetStyle().ItemSpacing.x * .5f);
        if (!clicked) return;
        language::choose(chosen);
        languagesShown = false;
        noteShift();
    };
    row(automaticName(all), "auto", language::automatic(), "auto");
    tip(TR("Automatic follows the language of the game's text, then Steam's for the game, then Windows'. More languages can be put into bin64\\FAPS\\Languages."));
    for (const auto& one : all) row(languageName(all, one.code), one.code, one.code, one.code);
    // Just opened they are brought into view, over the frames the window takes to find its size: at a large interface size
    // they begin below its edge, and the click would seem to do nothing.
    if (languagesScroll > 0) {
        --languagesScroll;
        ImGui::SetScrollHereY(1.f);
    }
}

// The version, what is new in it, and where the guides are. Nothing is looked up: the button hands the address to
// Windows, which opens it in the player's own browser.
void versionRow() {
    const float gap = 5.f * studio().scale;  // close together: the five of them fill the window
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, "%s", FAPS_VERSION_TEXT);
    ImGui::SameLine(0.f, gap);
    if (skin::button(TRL("What's new"), {0, 0}, newsShown ? skin::Candy::coral : skin::Candy::cloud)) {
        newsShown = !newsShown;
        languagesShown = false;
        noteShift();
    }
    tip(newsShown ? TR("Puts the list away.") : TR("Shows what is new in this version, below."));
    ImGui::SameLine(0.f, gap);
    // On a thread of its own: Windows can take a while to find the browser, and the game would stand still for it.
    if (skin::button(TRL("Wiki / guides")))
        std::thread([] {
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
            ShellExecuteW(nullptr, L"open", news::wiki, nullptr, nullptr, SW_SHOWNORMAL);
            if (com) CoUninitialize();
        }).detach();
    tip(TR("Opens F.A.P.S's wiki in your browser: how everything works, step by step. F.A.P.S itself never goes online."));
    ImGui::SameLine(0.f, gap);
    // Gold while it holds the way out for whoever had to use the emergency key, and keeps the page put away.
    const bool shown = keysShown();
    if (skin::button(TRL("Controls"), {0, 0}, shown ? skin::Candy::coral : rescue.opened ? skin::Candy::gold : skin::Candy::cloud)) showKeys(!shown);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        keysPage = 0;
        saveExtra(&keysPage);
    }
    tip(shown ? TR("Puts F.A.P.S's keys away. They stay away until you click here again. Right-click: only shown when the emergency key opens F.A.P.S.")
              : TR("Shows F.A.P.S's keys below, to change them. They stay until you click here again."));
    ImGui::SameLine(0.f, gap);
    languageButton();
}

// What is new in this version, below its button: new things, changed ones and mended ones, each under its title. What
// there is none of this time has no title.
void drawNews() {
    bool first = true;
    for (const auto& group : news::groups) {
        if (!group.lines.size()) continue;
        if (!first) ImGui::Spacing();
        first = false;
        ImGui::PushStyleColor(ImGuiCol_Text, gold);
        ImGui::SeparatorText(lang::tr(group.title));
        ImGui::PopStyleColor();
        for (const auto* line : group.lines) {
            ImGui::Bullet();
            ImGui::SameLine();
            ImGui::TextWrapped("%s", lang::tr(line));
        }
    }
}

void drawMain() {
    auto& s = studio();
    const float wide = widthOf("###faps", 448.f);
    placeFirst("###faps", 24.f, 24.f, wide);
    const float tallest = (std::max)(200.f, ImGui::GetIO().DisplaySize.y - 30.f * s.scale);
    static Rows rows;
    const float across = wide * s.scale + roomForBar(rows);
    ImGui::SetNextWindowSizeConstraints({across, 0}, {across, tallest});
    // Opened with the emergency key, this window is what the player came for: in front of the others.
    if (rescue.front > 0) {
        --rescue.front;
        ImGui::SetNextWindowFocus();
    }
    if (skin::begin("###faps", nullptr, &s.mainOpen, 0, ImGuiWindowFlags_AlwaysAutoResize)) {
        notePlace("###faps");
        beginRows(rows, tallest);
        std::string status;
        if (!stage::rigsReady(status)) ImGui::TextColored(quiet, "%s", lang::shown(status).c_str());
        std::string routes;
        if (!ensurePoseRoutes(routes) && !routes.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, bad);
            ImGui::TextWrapped("%s", lang::shown(routes).c_str());
            ImGui::PopStyleColor();
        }
        if (welcome) welcomePanel();
        if (skin::panelButton(TRL("Play"), keyName(playKey).c_str(), s.playOpen)) s.playOpen = !s.playOpen;
        if (skin::panelButton(TRL("Studio"), keyName(studioKey).c_str(), s.studioOpen)) s.studioOpen = !s.studioOpen;
        if (skin::panelButton(TRL("Settings"), nullptr, s.settingsOpen)) s.settingsOpen = !s.settingsOpen;
        if (s.scene.open) {
            ImGui::Separator();
            ImGui::PushFont(s.title);
            ImGui::TextUnformatted(s.scene.packName.empty() ? s.draft.name.c_str() : s.scene.packName.c_str());
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextColored(quiet, "%s / %s", clock(s.scene.time).c_str(), clock(s.scene.duration).c_str());
            transportButtons(true);
        }
        overriddenLine();
        if (s.busy()) ImGui::TextColored(gold, "%s...", lang::shown(s.jobName).c_str());
        else if (s.ageMessage(ImGui::GetIO().DeltaTime); !s.message.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.messageBad ? bad : quiet);
            ImGui::TextWrapped("%s", lang::shown(s.message).c_str());
            ImGui::PopStyleColor();
        }
        unsavedPacks();
        damagedFiles();
        refusedKeys();
        versionRow();
        if (newsShown) {
            ImGui::Separator();
            drawNews();
        } else if (languagesShown) {
            ImGui::Separator();
            drawLanguages();
        } else if (keysShown()) {
            ImGui::Separator();
            drawKeys(tallest < 800.f * s.scale);
        }
        endRows(rows, "###faps");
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
        const auto label = nextButton();
        ImGui::BeginDisabled(s.scene.pending);
        if (skin::button(label.c_str(), {(std::max)(220.f * s.scale, skin::buttonWidth(label.c_str()) + 30.f * s.scale), 40.f * s.scale}, skin::Candy::coral)) stage::trigger();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (skin::button(TRLC("button", "Stop"), {0, 40.f * s.scale})) stage::close();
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
        ImGui::PushTextWrapPos(display.x - 40.f * s.scale);
        const auto now = director::info();
        // Who films, as two of the lines below have it: "Filming: the MMD camera.", "the MMD camera takes it back".
        const auto named = [&](director::Who who) -> std::string {
            // Translators: a camera shot of the scene's director; "Shot" stands for the name of one without.
            if (who == director::Who::shot) return TRF("the shot \"{name}\"", {"name", now.shotName.empty() ? std::string(TR("Shot")) : now.shotName});
            if (who == director::Who::mmd) return TR("the MMD camera");
            if (who == director::Who::mod) return TR("another mod's camera");
            return {};
        };
        const auto scene = keyName(sceneKey), menu = keyName(menuKey);
        if (now.who == director::Who::pov)
            // Translators: here and below, {scene} and {menu} are keys: "Num /", "Num Enter".
            ImGui::TextColored(quiet, "%s", TRF("First person: {eyes}. Mouse looks, middle click recentres, {view} changes the view.  Esc or {scene} held stops the scene, {menu} opens F.A.P.S",
                                                {"eyes", eyesOf(viewRoles(), now.povRole)}, {"view", keyName(cameraKey)}, {"scene", scene}, {"menu", menu}).c_str());
        else if (now.who == director::Who::shot || now.who == director::Who::mmd || now.who == director::Who::mod)
            ImGui::TextColored(quiet, "%s", TRF("Filming: {camera}. Move or look to take the camera.  Esc or {scene} held stops the scene, {menu} opens F.A.P.S",
                                                {"camera", named(now.who)}, {"scene", scene}, {"menu", menu}).c_str());
        else if (now.waiting != director::Who::game && now.takeBackIn > 0.f)
            // Translators: once the player has left the camera still for so many seconds.
            ImGui::TextColored(quiet, "%s", TRF("You have the camera: {camera} takes it back after {seconds} s still.  Mouse looks, WASD moves, Space and Ctrl rise and sink, Shift faster, wheel for speed",
                                                {"camera", named(now.waiting)}, {"seconds", static_cast<int>(std::ceil(now.takeBackIn))}).c_str());
        else
            ImGui::TextColored(quiet, "%s", TRF("Free camera: mouse looks, WASD moves, Space and Ctrl rise and sink, Shift faster, wheel for speed.  Esc or {scene} held stops the scene, {menu} opens F.A.P.S",
                                                {"scene", scene}, {"menu", menu}).c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

// The line at the top of the screen at start, while the emergency key is on (drawKeyHint): which key opens F.A.P.S, and
// which does on a keyboard without it. It shows once the world is up, for ten seconds of the game in front, and is over
// for this start once that time is up, once a window of F.A.P.S's has opened (the player found the way in), or once
// the emergency key is anything but on.
struct KeyHint {
    bool shown = false, over = false;
    bool logged = false;                      // FAPS.log has been told it shows (once a start)
    ULONGLONG look = 0, from = 0, last = 0;  // when to look for the world next; when to start; the last frame it showed
    int left = 10000;                         // milliseconds of showing left
};
KeyHint keyHint;

// Whether the game has registered for raw mouse input. The overlay sets its input up the first time it draws anything,
// and registers for raw mouse input itself when the game hasn't yet (overlay/hooks/input.cpp), taking the mouse's
// messages from then on. A window the player opens is worth that; a hint nobody asked for is not, so it waits for the
// game's own.
bool gameReadsMouse() {
    UINT count = 0;
    GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE));
    if (!count) return false;
    std::vector<RAWINPUTDEVICE> devices(count);
    if (GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1)) return false;
    return std::any_of(devices.begin(), devices.end(), [](const RAWINPUTDEVICE& device) { return device.usUsagePage == 1 && device.usUsage == 2; });
}

// Once a frame, after the scene's own state: whether the hint shows this frame.
void pollKeyHint(ULONGLONG now) {
    auto& h = keyHint;
    h.shown = false;
    if (h.over) return;
    if (emergency.state(keySet) != keys::Emergency::State::on || studio().anyOpen()) {
        h.over = true;
        return;
    }
    if (!h.from) {
        // The world is up once it has a player: looked for once a second, and the line waits two seconds more, so it
        // doesn't come up over the last of a loading screen.
        if (now < h.look) return;
        h.look = now + 1000;
        if (playerActor() && gameReadsMouse()) h.from = now + 2000;
        return;
    }
    // Its time counts only while it can be read: the game in front, and no scene's line or button in its place.
    if (now < h.from || performing || hudShown || !ml::State::ForegroundIsOurs()) {
        h.last = 0;
        return;
    }
    if (h.last) h.left -= static_cast<int>((std::min)(now - h.last, ULONGLONG{100}));
    h.last = now;
    h.over = h.left <= 0;
    h.shown = !h.over;
    // With no window opened yet, this line is what starts the overlay's renderer and input hooks. FAPS.log says so
    // just before the overlay's own lines, so a start that went wrong there can be told from one a key press began.
    if (h.shown && !h.logged) {
        h.logged = true;
        LOG("Keys: The hint at start shows now, for ten seconds; it starts F.A.P.S's overlay if nothing has yet. It reads: %s",
            emergency.hint(keySet).c_str());
    }
}

// Nothing in it can be clicked, and it takes no keys or mouse from the game.
void drawKeyHint() {
    auto& s = studio();
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({display.x * .5f, 18.f * s.scale}, ImGuiCond_Always, {.5f, 0.f});
    ImGui::SetNextWindowBgAlpha(.55f);
    if (ImGui::Begin("##keyhint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav |
                                               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs))
        ImGui::TextUnformatted(lang::shown(emergency.hint(keySet)).c_str());
    ImGui::End();
}

// What a key just switched, at the top of the screen for a moment while every window is put away: a choice that shows
// little by itself. Nothing in it can be clicked either.
struct Notice {
    std::string text;  // in English: drawn with lang::shown
    ULONGLONG until = 0;
    bool overWindows = false;  // shown with F.A.P.S's windows open too
    bool shown() const { return !text.empty() && GetTickCount64() < until; }
};
Notice notice;
void drawNotice() {
    auto& s = studio();
    ImGui::SetNextWindowPos({ImGui::GetIO().DisplaySize.x * .5f, 60.f * s.scale}, ImGuiCond_Always, {.5f, 0.f});
    ImGui::SetNextWindowBgAlpha(.55f);
    if (ImGui::Begin("##notice", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav |
                                              ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs))
        ImGui::TextUnformatted(lang::shown(notice.text).c_str());
    ImGui::End();
}

// While that hint or that notice is all F.A.P.S draws, nothing of F.A.P.S's takes the mouse, so Dear ImGui leaves the
// game's pointer as the game has it. With a window, a prompt or a scene's camera, it sets the pointer as it always has.
void leavePointer(ImGuiIO& io) {
    if (keyHint.shown || (notice.shown() && !studio().anyOpen() && !hudShown && !performing)) io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    else io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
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

// A key, or numpad Enter, which shares the main Enter's code (readNumpadEnter).
bool keyPressed(int key, bool& before) {
    if (key != numpadEnter) return pressed(key, before);
    before = numpadEnterHeld;
    return numpadEnterPressed;
}
// Whether a key is down now: numpad Enter from its press until Enter is let go.
bool keyDown(int key) { return key == numpadEnter ? numpadEnterHeld : ml::State::ForegroundIsOurs() && keyDownNow(key); }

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
    for (auto& item : items)
        if (const auto left = unsaved.find(item.folder); left != unsaved.end()) item.pack = left->second;
    for (const auto& item : items) notePack(item.pack);
    libraryRead();
}

namespace {
// The characters of a text that the interface's own fonts do not have, put into a sorted list of at most so many. Whether
// there was a new one.
bool gather(const std::string& text, std::vector<ImWchar>& into, std::size_t most) {
    if (std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) return false;
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return false;
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    bool added = false;
    for (const auto c : wide) {
        // Characters past the first 65536 (emoji) are beyond ImGui's 16-bit characters.
        if (ownGlyph(c) || (c >= 0xd800 && c < 0xe000) || into.size() >= most) continue;
        const auto at = std::lower_bound(into.begin(), into.end(), static_cast<ImWchar>(c));
        if (at != into.end() && *at == c) continue;
        into.insert(at, static_cast<ImWchar>(c));
        added = true;
    }
    return added;
}

// Another language, and the fonts are made with its characters: all of its words at once, and as the headings have them,
// in capitals. The shapes of Chinese characters come from the Chinese font first then, for names as well.
bool chineseFirst = false;
void followLanguage() {
    static unsigned followed = 0;
    const auto now = lang::generation();
    if (now == followed) return;
    followed = now;
    std::vector<ImWchar> wanted;
    constexpr std::size_t all = 60000;
    const auto take = [&](const std::string& text) {
        gather(text, wanted, all);
        gather(skin::capitals(text.c_str()), wanted, all);
    };
    if (!lang::each(take)) take(lang::tr("abcdefghijklmnopqrstuvwxyz"));  // the made-up one: its letters are always the same
    for (const auto& one : lang::languages())
        if (one.code == lang::inUse()) take(one.name);
    std::lock_guard lock(glyphLock);
    tongueGlyphs = wanted;
    if (wanted == wordGlyphs && chineseFirst == lang::chinese()) return;
    wordGlyphs = std::move(wanted);
    chineseFirst = lang::chinese();
    glyphsAdded = true;
}
}

void noteText(const std::string& text) {
    std::lock_guard lock(glyphLock);
    if (gather(text, extraGlyphs, 6000)) glyphsAdded = true;
}

void noteWords(const std::string& text) {
    std::lock_guard lock(glyphLock);
    if (gather(text, wordGlyphs, 60000)) glyphsAdded = true;
}

void notePack(const Pack& pack) {
    for (const auto* text : {&pack.name, &pack.author, &pack.about, &pack.button}) noteText(*text);
    for (const auto& tag : pack.tags) noteText(tag);
    for (const auto& x : pack.roles) {
        noteText(x.name);
        for (const auto& person : x.rule.people) noteText(person.name);
    }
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
    const bool written = save();
    if (folder == chosen && !folder.empty()) return;
    // Its file would not take what was edited: that is kept, and tried again (saveFrame). It is never the next pack's.
    if (!written) {
        unsaved[chosen] = draft;
        for (auto& item : items) if (item.folder == chosen) item.pack = draft;
    }
    dirty = stuck = false;
    stage::close();
    chosen = folder;
    ++reads;
    draft = {};
    undo.clear();
    redo.clear();
    for (const auto& item : items) if (item.folder == folder) draft = item.pack;
    if (const auto left = unsaved.find(folder); left != unsaved.end()) {
        draft = std::move(left->second);
        unsaved.erase(left);
        dirty = stuck = true;
    }
    // The sounds decoded for the packs shown before are let go (unless still playing out): only this one's are drawn now.
    std::vector<std::filesystem::path> shown;
    for (const auto& x : draft.sounds) shown.push_back(folder / L"sounds" / std::filesystem::u8path(x.file));
    sound::forget(shown);
    cast.clear();
    picked.clear();
    castAs.clear();
    castKey.clear();
    castLostAt.clear();
    fillCast();
}

void Studio::fillCast() {
    cast.resize(draft.roles.size());
    picked.resize(draft.roles.size(), false);
    castKey.resize(draft.roles.size(), 0);
    castLostAt.resize(draft.roles.size(), 0);
    const auto now = GetTickCount64();
    const auto before = cast;
    // The game gives the address of a character it has let go to another. Whoever is there now has no part for it: the part
    // waits for the one who had it, as when they are gone from the lists.
    for (std::size_t r = 0; r < cast.size(); ++r)
        if (cast[r] && castKey[r] && std::any_of(nearby.begin(), nearby.end(), [&](const Character& c) { return c.actor == cast[r] && c.key && c.key != castKey[r]; })) {
            DEV_LOG("Somebody else is at the address of a character cast; their part waits for them a moment.");
            cast[r] = 0;
            castLostAt[r] = now;
        }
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
                if (person.actor == cast[r] || !castFollows(r, key, person) || std::find(cast.begin(), cast.end(), person.actor) != cast.end()) continue;
                askBody(person.actor);
                const int drawn = drawnLately(person.actor);
                if (drawn < 0 || (follow && drawn == 0)) continue;
                follow = &person;
                if (drawn > 0) break;
            }
            if (follow) {
                LOG("A part follows %s to the actor the game now draws for them.", follow->name.c_str());
                sameCharacter(cast[r], follow->actor);
                cast[r] = follow->actor;
                castLostAt[r] = 0;
            }
        }
    // Who was chosen stays; gaps fill with the player first, then whoever is nearest, each in a part made for them
    // when the pack says whose each part is. Parts filled here are put the right way round as bodies become known,
    // until the scene starts.
    // Offered unasked: the player, and anyone close by - out of sight is fine, a scene brings them into it - but not an
    // actor the game has left behind. Farther off, the Fill in button asks.
    const auto people = castPeople([&](const Character& person) { return person.player || (person.distance < 12.f && !leftBehind(person)); });
    std::vector<int> parts(cast.size(), -1);
    std::vector<bool> fixed(cast.size(), false);
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (!cast[r]) {
            // Waiting for the character cast to come back: chosen by hand, until someone else is chosen; filled in, a
            // few seconds (the game drops a character from its lists for a moment as it brings them back), then the
            // part goes to whoever suits it. A scene that is open has nobody else for it meanwhile.
            fixed[r] = castKey[r] && (picked[r] || scene.open || (castLostAt[r] && now - castLostAt[r] < 5000));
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
    castFill(parts, fixed, people);
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (fixed[r]) continue;
        cast[r] = parts[r] >= 0 ? nearby[static_cast<std::size_t>(parts[r])].actor : 0;
        castAs[r] = parts[r] >= 0 ? people[static_cast<std::size_t>(parts[r])].sex : std::string();
    }
    for (std::size_t r = 0; r < cast.size(); ++r)
        for (const auto& person : nearby)
            if (person.actor == cast[r] && cast[r] && (person.key || cast[r] != before[r])) castKey[r] = person.key;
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
    stage::PlayFlags flags;
    flags.byPlayer = true;
    stage::open(std::make_shared<const Pack>(draft), std::make_shared<const std::filesystem::path>(chosen), std::move(people), flags);
    scene = stage::status();
}

void Studio::play(double from) {
    if (!castReady(from)) return;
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
    ++changes;
    savedAt = ImGui::GetTime();
    cast.resize(draft.roles.size());
    stage::edit(std::make_shared<const Pack>(draft));
}

namespace {
// A pack's edits into its file. Not for a pack that is gone from the library: writing it would bring an empty husk back.
// `patience`: for a file something else has open. None for one that would not go before: this is tried again anyway, and
// it is the game's own frame that waits.
bool written(const std::filesystem::path& folder, const Pack& pack, std::chrono::milliseconds patience) {
    std::error_code unread;
    if (!std::filesystem::exists(folder, unread) && !unread) return true;
    std::string error;
    if (!savePack(folder, pack, error, patience)) return false;
    for (auto& item : studio().items) if (item.folder == folder) item.pack = pack;
    librarySaved(folder);
    return true;
}
}

bool Studio::save() {
    if (!dirty || chosen.empty()) return true;
    const bool done = written(chosen, draft, std::chrono::milliseconds(stuck ? 0 : 200));
    if (done && stuck) LOG("\"%s\" has been saved now.", draft.name.c_str());
    if (!done && !stuck) LOG("\"%s\" could not be saved: another program may have its pack.json open, or it is read-only. That is tried again.", draft.name.c_str());
    dirty = stuck = !done;
    return done;
}

void Studio::saveFrame() {
    if (dirty && !stuck && ImGui::GetTime() - savedAt > .8) save();  // whatever another pack still waits for
    const auto now = GetTickCount64();
    if (now < tryAt) return;
    bool all = !stuck || save();
    for (auto left = unsaved.begin(); left != unsaved.end();)
        if (written(left->first, left->second, std::chrono::milliseconds(0))) {
            LOG("\"%s\" has been saved now.", left->second.name.c_str());
            left = unsaved.erase(left);
        } else {
            all = false;
            ++left;
        }
    // A second to begin with, then twice as long each time, up to half a minute.
    tryWait = all ? 0 : std::clamp(tryWait * 2, 1000ull, 30000ull);
    tryAt = now + tryWait;
}

void unsavedPacks() {
    const auto& s = studio();
    if (!s.stuck && s.unsaved.empty()) return;
    std::string names = s.stuck ? "\"" + s.draft.name + "\"" : std::string();
    for (const auto& [folder, pack] : s.unsaved) names += (names.empty() ? "\"" : ", \"") + pack.name + "\"";
    ImGui::PushStyleColor(ImGuiCol_Text, gold);
    const auto count = static_cast<long long>(s.unsaved.size() + s.stuck);
    // Translators: {names} are packs, {n} how many of them.
    ImGui::TextWrapped("%s", TRNF(count, "Not saved yet: {names}. Its file cannot be written.", "Not saved yet: {names}. Their files cannot be written.",
                                  {"names", names}, {"n", count}).c_str());
    ImGui::PopStyleColor();
    tip(TR("What you change in a pack is kept in its pack.json, in its folder under bin64\\FAPS\\Packs. Another program may have the file open, or it is read-only. "
           "Your changes hold until you close the game, and saving is tried again until it works."));
}

// What the player had put in a file found damaged is gone from the lists, and the file as it was is still beside the new one.
void damagedFiles() {
    static bool seen[2]{};
    const auto tell = [](bool& done, const shelf::Keeper& file, const char* name, const char* what) {
        if (done || file.setAside().empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text, bad);
        ImGui::TextWrapped("%s", lang::format(what, {{"file", name}, {"old", file.setAside().filename().u8string()}}).c_str());
        ImGui::PopStyleColor();
        done = skin::button(TRLF("Got it###{file}", {"file", name}).c_str());
    };
    tell(seen[0], packFoldersFile(), "Folders.json", TR("{file} (bin64\\FAPS) was damaged, so your folders start afresh. The old file is kept beside it as {old}."));
    tell(seen[1], packShelfFile(), "Library.json", TR("{file} (bin64\\FAPS) was damaged, so your favourites, tags, saved casts and each pack's own settings start afresh. "
                                                      "The old file is kept beside it as {old}."));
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
        say(TR_SAY("Still busy: {work}.", lang::inner("work", jobName)), true);
        return;
    }
    jobName = std::move(name);
    jobPack = draft;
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
    } catch (...) { say(TR_MARK("That could not be started."), true); }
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

folders::Library& packFolders() {
    packFoldersFile().ask();
    return keptFolders;
}

void savePackFolders() { packFoldersFile().save(); }

std::string packKey(const library::Item& item) {
    return item.pack.id.empty() ? "folder:" + item.folder.filename().u8string() : item.pack.id;
}

void tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride)) showTip(text);
}

void configure(const std::filesystem::path& bin) {
    binFolder = bin;
    language::start();  // before anything that may speak
    setPanelFiles({packShelf, packShelfFile, packFoldersFile});
    // The very first start has neither settings of the player's nor a library yet. The welcome is kept as still to be
    // read until it has been, as F.A.P.S may not be opened before the game is started again.
    {
        std::error_code unread;
        if (!std::filesystem::exists(config::own(), unread) && !unread && !std::filesystem::exists(bin / L"FAPS" / L"Packs", unread) && !unread &&
            !std::filesystem::exists(bin / L"FAPS Studio", unread) && !unread)
            config::save(L"Settings", L"Welcome", 1, 0);
        welcome = config::number(L"Settings", L"Welcome", 0) != 0;
    }
    readKeys();
    userScale = std::clamp(setting(L"InterfaceSize"), 75, 200) / 100.f;
    volume = std::clamp(setting(L"Volume"), 0, 100) / 100.f;
    audioOffset = static_cast<float>(std::clamp(setting(L"AudioOffset") - 1000, -250, 250));
    partners = setting(L"Partners") != 0;
    blockInput = setting(L"BlockGameInput") != 0;
    castReach = static_cast<float>(std::clamp(setting(L"CastReach"), 10, 200));
    holdPlayer = setting(L"HoldPlayer") != 0;
    freeCamera = setting(L"FreeCamera") != 0;
    hideGameHud = setting(L"HideGameHud") != 0;
    showCameraHint = setting(L"ShowCameraHint") != 0;
    fadeWhilePlaying = setting(L"FadeWhilePlaying") != 0;
    fadeOpacity = std::clamp(setting(L"FadeOpacity"), 5, 100) / 100.f;
    mmdCamera = setting(L"MmdCamera") != 0;
    gameFieldOfView = static_cast<float>(std::clamp(setting(L"GameFieldOfView"), 20, 120));
    packShots = setting(L"PackShots") != 0;
    cameraTakeBack = static_cast<float>(std::clamp(setting(L"CameraTakeBack"), 0, 30));
    screenEffects = setting(L"ScreenEffects") != 0;
    readExtras();
    // Up to 1.0.5 the line of camera keys had a switch of its own, whatever became of the game's HUD. Whoever had both off
    // goes on having the HUD and not the line. Once: later, both off means both are to be seen.
    if (!config::number(L"Settings", L"HudOneSwitch", 0)) {
        if (!hideGameHud && !showCameraHint) {
            hudHidesGame = false;
            saveExtra(&hudHidesGame);
            switchHud(true);
        }
        config::save(L"Settings", L"HudOneSwitch", 1, 0);
    }
    stage::setScreenEffects(screenEffects);
    sound::setMaster(volume);
    stage::setAudioOffset(audioOffset);
    stage::setPartnerContacts(partners);
    stage::loadTuning();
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

std::string& fontFolder() {
    static std::string folder = [] {
        char windows[MAX_PATH]{};
        GetWindowsDirectoryA(windows, MAX_PATH);
        return std::string(windows) + "\\Fonts\\";
    }();
    return folder;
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
    // The overlay's first frame can be the hint at start: the game's pointer is left alone from that frame on.
    leavePointer(io);
    // The pointer is drawn by ImGui itself (MouseDrawCursor), in every shape: so windows that can be sized can be from
    // their edges too, and show it.
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    io.ConfigWindowsResizeFromEdges = true;
    io.Fonts->Clear();
    s.body = s.title = s.strong = nullptr;
    const auto fonts = fontFolder();
    static const ImWchar glyphs[]{0x20, 0xff, 0x100, 0x17f, 0x370, 0x3ff, 0x400, 0x4ff, 0x2000, 0x206f, 0};
    // Characters names use beyond those (an MMD file's Japanese) are merged into each font from Windows' fonts for
    // them: the Japanese first, then Korean, and Chinese for characters the Japanese lacks. Only those characters, so
    // the atlas stays small.
    static ImVector<ImWchar> extra, latin;
    extra.clear();
    latin.clear();
    bool hangul = false, chinese = false;
    std::size_t words = 0;
    followLanguage();
    {
        std::lock_guard lock(glyphLock);
        std::vector<ImWchar> every;
        std::set_union(extraGlyphs.begin(), extraGlyphs.end(), wordGlyphs.begin(), wordGlyphs.end(), std::back_inserter(every));
        for (const auto c : every) {
            extra.push_back(c);
            extra.push_back(c);
            hangul = hangul || (c >= 0x1100 && c < 0x1200) || (c >= 0x3130 && c < 0x3190) || (c >= 0xac00 && c < 0xd7b0);
        }
        // A language in an alphabet has the rest of its letters (Vietnamese) in the font the others are in.
        for (const auto c : wordGlyphs)
            if (c < 0x2e80) {
                latin.push_back(c);
                latin.push_back(c);
            }
        chinese = chineseFirst;
        if (wordGlyphs.size() > 200) words = every.size();
        glyphsAdded = false;
    }
    extra.push_back(0);
    latin.push_back(0);
    const auto merge = [&](float size, bool bold = false) {
        if (extra.Size <= 1) return;
        std::vector<std::string> files;
        if (latin.Size > 1) files.push_back(bold ? "segoeuib.ttf" : "segoeui.ttf");
        if (chinese) {
            if (lang::traditional()) files.push_back(bold ? "msjhbd.ttc" : "msjh.ttc");
            if (std::filesystem::exists(fonts + "msyh.ttc")) files.push_back(bold && std::filesystem::exists(fonts + "msyhbd.ttc") ? "msyhbd.ttc" : "msyh.ttc");
            else files.push_back("simsun.ttc");
        }
        files.push_back(std::filesystem::exists(fonts + "YuGothM.ttc") ? "YuGothM.ttc" : "msgothic.ttc");
        if (hangul) files.push_back("malgun.ttf");
        if (hanFallback && !chinese) files.push_back("msyh.ttc");
        for (const auto& file : files) {
            const auto* data = fontData(fonts + file);
            if (!data) continue;
            ImFontConfig config;
            config.MergeMode = true;
            config.FontDataOwnedByAtlas = false;
            config.OversampleH = config.OversampleV = 1;
            io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(data->data()), static_cast<int>(data->size()), size, &config, file.compare(0, 5, "segoe") == 0 ? latin.Data : extra.Data);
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
        merge(20 * s.scale, true);
        s.strong = io.Fonts->AddFontFromFileTTF((fonts + "segoeuib.ttf").c_str(), 16 * s.scale, nullptr, glyphs);
        merge(16 * s.scale, true);
    }
    if (!s.title) s.title = s.body;
    if (!s.strong) s.strong = s.body;
    io.FontDefault = s.body;
    skin::art(s.scale, words);
    // Chinese characters the Japanese font has no drawing for: once, with the Chinese font as well.
    if (!hanFallback && !chinese && s.body && std::filesystem::exists(fonts + "msyh.ttc")) {
        for (int i = 0; i + 1 < extra.Size && !hanFallback; i += 2)
            hanFallback = extra[i] >= 0x3400 && extra[i] < 0xa000 && !s.body->FindGlyphNoFallback(extra[i]);
        if (hanFallback) InitStyle(value);
    }
    // A language there are no letters for here would be a window full of question marks. The names in the list of languages
    // say nothing of it: one there is no font for has its code there instead (languageName).
    if (!lang::english() && s.body) {
        std::size_t missing = 0, all = 0;
        {
            std::lock_guard lock(glyphLock);
            all = tongueGlyphs.size();
            for (const auto c : tongueGlyphs) missing += !s.body->FindGlyphNoFallback(c);
        }
        if (missing * 4 > all) {
            s.say(TR_SAY("There is no font on this computer for the language chosen ({code}), so F.A.P.S's windows are in English.", {"code", lang::inUse()}), true);
            language::cannotBeDrawn();
        }
    }
}

void SetDisplayHeight(float height) {
    displayScale = std::clamp(height / 1080.f, .75f, 2.f);
    const auto next = displayScale * userScale;
    pendingScale = std::fabs(next - studio().scale) > .025f ? next : 0.f;
}
bool FontsNeedRebuild() {
    followLanguage();
    std::lock_guard lock(glyphLock);
    return pendingScale > 0 || glyphsAdded;
}
void RebuildFonts() {
    const auto value = pendingScale > 0 ? pendingScale : studio().scale;
    pendingScale = 0;
    InitStyle(value);
}
bool WantsDraw() { return studio().anyOpen() || hudShown || performing || keyHint.shown || notice.shown(); }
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
    // The focus: the part's place seen through the free camera, with the lens it films through; the circle kept sharp is
    // the focus's radius at that distance. Out of view, or with the game's own camera, the middle of the screen.
    const float focusBlur = std::clamp(finite(look.focusBlur, 0.f), 0.f, .08f);
    if (focusBlur > 0.f) {
        pass.focusBlur = focusBlur;
        pass.focusRadius = .12f;
        pass.focusFeather = .1f;
        std::array<float, 3> eye{}, forward{}, up{}, right{};
        if (look.focusPlaced && camera::view(eye, forward, up, right)) {
            const float filmed = camera::filmedLens();
            const float tanHalf = std::tan(std::clamp(filmed > 0.f ? filmed : gameFieldOfView, 1.f, 150.f) * 3.14159265f / 360.f);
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

// A pack installed over one of the library's replaces it whole: edits of that one go with it, and if it is on show it is
// to be read again (nothing is chosen then until it is). What was edited while the rest of the pack was still going in may
// have been written over what had just been installed: that is put right.
void asInstalled(const library::Result& result) {
    if (!result.whole || result.folder.empty()) return;
    auto& s = studio();
    s.unsaved.erase(result.folder);
    if (result.folder == s.chosen) {
        s.dirty = false;
        s.chosen.clear();
    }
    Pack there;
    std::string error;
    if (!loadPack(result.folder, there, error) || packText(there) != packText(result.pack)) savePack(result.folder, result.pack, error);
}

void PollToggle() {
    static bool begun = false, menuBefore = false, playBefore = false, studioBefore = false, nextBefore = false, emergencyBefore = false,
                cameraBefore = false, exactBefore = true, gearBefore = true, hudBefore = true;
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
        // Whoever near is not in the game's own lists (another mod's, a later update's) is looked at in passing, with
        // every window closed too: by the time somebody is to be chosen, it is known whether they may be.
        if (addresses() && !s.scene.open) {
            if (s.anyOpen()) {
                for (const auto& c : s.nearby) if (!c.player) stage::getToKnow(c.actor);
            } else
                for (const auto& c : nearbyCharacters(castReach)) if (!c.player) stage::getToKnow(c.actor);
        }
        if (!playerActor() && s.anyOpen() && s.nearby.size()) s.nearby.clear();
    }
    // Keys wait while something is typed, a file is picked or a key is being set in Settings.
    readNumpadEnter();
    settingKey = pollKeyWait(now);
    const bool typing = settingKey || picking() || (ImGui::GetCurrentContext() && s.anyOpen() && ImGui::GetIO().WantTextInput);
    const bool menu = keyPressed(menuKey, menuBefore), playing = keyPressed(playKey, playBefore), timeline = keyPressed(studioKey, studioBefore),
               next = keyPressed(nextKey, nextBefore), view = keyPressed(cameraKey, cameraBefore);
    // An action without a key is read as one held down, so a key given to it counts from its next press.
    const auto mayPress = [](int key, bool& before) {
        if (key != keys::none) return keyPressed(key, before);
        before = true;
        return false;
    };
    const bool exact = mayPress(exactKey, exactBefore), gear = mayPress(gearKey, gearBefore), hudSwitch = mayPress(hudKey, hudBefore);
    // The emergency key is read only while it is on. Retired, switched off or an action's own, F.A.P.S doesn't look at
    // it at all, so another mod's menu on that key has every press of it. Unread, it counts as held, so that turning
    // it on again with the key down opens nothing.
    bool rescued = false;
    if (const int key = emergency.watched(keySet)) rescued = keyPressed(key, emergencyBefore);
    else emergencyBefore = true;
    if (!typing) {
        // Menu's key and the emergency key both open the windows and put them away. Opened with Menu's key, the
        // emergency key retires; opened with the emergency key, the first window shows its keys and says what to do,
        // unless the player has put them away: then their button stands out instead (versionRow).
        const auto press = emergency.press(menu, rescued, s.mainOpen, keySet);
        if (press.toggle) toggleAll();
        if (press.byEmergency) {
            rescue = {true, 6, 6};
            newsShown = languagesShown = false;
            LOG("Keys: F.A.P.S opened with the emergency key, %s.", keys::name(emergency.key()).c_str());
        }
        if (press.retired) emergencyChanged();
        if (playing) s.playOpen = !s.playOpen;
        if (timeline) s.studioOpen = !s.studioOpen;
        if (next) stage::trigger();
        // Only while a scene is filmed with the free camera and that camera has the view: there is no view to change
        // otherwise, and nothing is switched on for a scene that would never be filmed.
        if (view && keys::cameraKeyActs(performing, freeCamera, camera::active())) cycleView();
        if (exact) {
            switchExact(!exactAlignment);
            notice = {exactAlignment ? TR_MARK("Exact alignment on") : TR_MARK("Exact alignment off"), GetTickCount64() + 2500};
        }
        // Only with a scene there is a cast to undress.
        if (gear) {
            const bool hidden = everyonesGearHidden();
            if (switchGear()) notice = {hidden ? TR_MARK("Everyone's gear is back") : TR_MARK("Everyone's gear is hidden"), GetTickCount64() + 2500};
        }
        if (hudSwitch) {
            switchHud(!hideGameHud);
            notice = {hideGameHud ? TR_MARK("The HUD is hidden while you film") : TR_MARK("The HUD stays while you film"), GetTickCount64() + 2500};
        }
    }
    // With every window put away, F.A.P.S has said what it had to say about the emergency key.
    if (!s.anyOpen()) rescue.opened = false;
    // Play or pause on release; held, it stops.
    static ULONGLONG sceneSince = 0;
    static bool sceneHeld = false;
    const bool sceneDown = !typing && keyDown(sceneKey);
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
    // A scene that leaves the player to the game (SDK play_pack_ex) never shows its prompt: its trigger key still works.
    // Nor does one where the player has the button hidden.
    hudShown = !s.anyOpen() && s.scene.open && !s.scene.flags.playerFree && (s.scene.waiting || s.scene.pending) && !triggers::promptHidden() && !cleared(hudHidesNext);
    // A scene holds the player and, when wanted, hands the camera over to fly; Stop gives both back.
    // Only while the scene plays: a finished scene, or a game asked to close, gives keys, mouse and camera back.
    if (State::Get().closeRequested.exchange(false) && s.scene.open) {
        LOG("The game is closing: the scene stops and gives the keys back.");
        hud::hide(false);
        stage::close();
        s.scene.open = false;
    }
    // Nor does it hold the player or take the camera, whatever HoldPlayer and FreeCamera say.
    const bool perform = s.scene.open && !s.scene.finished && !s.scene.flags.playerFree && (holdPlayer || freeCamera) && playerActor();
    if (perform != performing) {
        performing = perform;
        if (performing && freeCamera) camera::start();
        if (!performing) {
            camera::stop();
            // Whoever directed lets go with the scene, at once: with every window closed nothing is drawn from here
            // on, and a first-person view would otherwise keep its viewer's headgear hidden until it lapsed.
            director::reset();
        }
    }
    if (performing && !freeCamera && camera::active()) camera::stop();
    if (performing && freeCamera && !camera::active()) camera::start();
    // The game's HUD steps aside only while the free camera has the view: stopped, handed back or closing, it is back
    // from the next frame. First person is one of the free camera's views, so it counts as flying or a shot does.
    hud::hide(camera::hidesHud(cleared(hudHidesGame), performing, freeCamera, camera::active()));
    // Close characters stay drawn when Settings asks, and whenever first person has the view, whatever Settings says: an
    // eye in a head is always inside the distance the game hides at. The stage hears whether it is seen to work, and
    // only then lets directed cameras nearer to heads.
    camera::keepCloseCharacters(camera::asksKeepClose(keepClose, performing, freeCamera, director::info().who == director::Who::pov));
    stage::keepCloseCharacters(camera::keepingClose());
    // An MMD camera films through its own lens where the game's can be set to it, and stands where MMD has it.
    camera::letLens(mmdLens);
    stage::filmThroughOwnLens(mmdLens && camera::lensSettable());
    // A speed set with the wheel is kept once the wheel has rested, not at every notch.
    if (cameraPaceKept && GetTickCount64() >= cameraPaceKept) {
        cameraPaceKept = 0;
        saveExtra(&cameraPace);
    }
    // MMD cameras corrected as the player has it for the pack playing: its own say where it has one, else every pack's.
    // (The two files they and the player's folders are kept in are tried again where one could not be read or written.)
    packShelfFile().frame();
    packFoldersFile().frame();
    libraryFrame();
    stage::correctCamera(stageCorrection(playingPackKey()));
    stage::setLooping(loopOf(playingPackKey()));
    stage::setExactAlignment(exactAlignment);
    stage::setPace(playPace);
    stage::setMovesOn(autoNext == 1 ? autoNextLaps : 0, autoNext == 2 ? autoNextSeconds : 0.f);
    // The hint at start, while the emergency key is on. It is drawn with nothing open, so the game keeps its keys and
    // mouse (the overlay holds them only while menuOpen, below, is set), and its pointer.
    pollKeyHint(now);
    if (ImGui::GetCurrentContext()) leavePointer(ImGui::GetIO());
    if (s.anyOpen() && drops.valid() && drops.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto results = drops.get();
            const auto shown = s.chosen;
            std::size_t made = 0;
            std::string problem, notes;
            for (const auto& result : results) {
                asInstalled(result);
                libraryArrived(result, result.whole ? Arrival::installed : Arrival::made);
                if (!result.folder.empty()) ++made;
                else problem = result.error;
                if (result.note.empty() || result.whole) continue;
                LOG("%s", result.note.c_str());
                notes = lang::joined(notes, result.note, "\n");
            }
            if (made) {
                s.say(lang::joined(TRN_SAY(made, "Imported {n} from the drop folder.", "Imported {n} from the drop folder.", {"n", made}), notes, "\n"));
                s.messageKept = !notes.empty();  // as below: what was left out, or not found, is said here alone
            }
            if (!problem.empty()) s.say(lang::joined(problem, notes, "\n"), true);
            if (!results.empty()) s.refresh();
            // One installed over the pack on show is read again, as when it is installed from the window.
            if (s.chosen != shown) s.choose(shown);
        } catch (...) { }
    }
    if (s.job.valid() && s.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto result = s.job.get();
            for (const auto& other : result.others) libraryArrived({other.folder, other.pack}, Arrival::made);
            if (result.folder.empty()) {
                s.say(result.error.empty() ? TR_MARK("That did not work.") : result.error, true);
                if (!result.others.empty()) s.refresh();
            } else if (std::error_code unread; result.only) {
                s.say(result.note);  // whatever pack is on show by now stays, and what was changed in it
            } else if (!std::filesystem::exists(result.folder, unread) && !unread) {
                s.say(TR_SAY("\"{pack}\" was removed meanwhile, so nothing was added to it.", {"pack", result.pack.name}), true);
            } else {
                s.say(result.note);
                s.messageKept = !result.whole;  // what was left out, or not found, is said here alone
                if (!result.note.empty()) LOG("%s", result.note.c_str());
                asInstalled(result);
                libraryArrived(result, result.whole ? Arrival::installed : Arrival::made);
                const bool same = result.folder == s.chosen;
                if (same) {
                    // The pack being edited gained something; anything edited meanwhile stays. Gained is what it did not
                    // have as the job began: what is not here because it was deleted since is not put back.
                    s.remember();
                    const auto had = [](const auto& list, const auto& alike) { return std::any_of(list.begin(), list.end(), alike); };
                    for (std::size_t i = (std::max)(s.jobPack.roles.size(), s.draft.roles.size()); i < result.pack.roles.size(); ++i) s.draft.roles.push_back(result.pack.roles[i]);
                    for (const auto& clip : result.pack.clips) {
                        const auto alike = [&](const Clip& c) { return c.motion == clip.motion; };
                        if (!had(s.jobPack.clips, alike) && !had(s.draft.clips, alike)) s.draft.clips.push_back(clip);
                    }
                    if (!result.addedSounds.empty())
                        s.draft.sounds.insert(s.draft.sounds.end(), result.addedSounds.begin(), result.addedSounds.end());
                    else for (const auto& item : result.pack.sounds) {
                        const auto alike = [&](const Sound& c) { return c.file == item.file; };
                        if (!had(s.jobPack.sounds, alike) && !had(s.draft.sounds, alike)) s.draft.sounds.push_back(item);
                    }
                    s.draft.expressions.insert(s.draft.expressions.end(), result.addedExpressions.begin(), result.addedExpressions.end());
                    s.draft.cameras.insert(s.draft.cameras.end(), result.addedCameras.begin(), result.addedCameras.end());
                    s.changed();
                }
                s.refresh();
                if (same) s.save();
                else {
                    s.choose(result.folder);
                    showInLibrary(result.folder);
                }
            }
        } catch (...) { s.say(TR_MARK("That did not work."), true); }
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
    if (!openBefore && s.anyOpen()) opened = true;
    openBefore = s.anyOpen();
    static bool studioWas = false;
    if (studioWas && !s.studioOpen) s.save();
    studioWas = s.studioOpen;
    // With the windows away nothing is drawn (Render), and what could not be written is still to be.
    if (!s.anyOpen() && (s.dirty || !s.unsaved.empty()) && ImGui::GetCurrentContext()) s.saveFrame();
}

void Render() {
    if (!WantsDraw()) return;
    auto& state = State::Get();
    auto& io = ImGui::GetIO();
    state.lastDrawAt = GetTickCount();
    auto& s = studio();
    io.MouseDrawCursor = s.anyOpen();
    // While Settings waits for a key, the keyboard doesn't move through or press anything in the windows.
    if (keyWait.action >= 0) io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    else io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    panelHovered = false;
    for (auto& panel : state.panels) panel.left = panel.top = panel.right = panel.bottom = 0;
    if (s.anyOpen()) {
        // A list left open as every window was put away is not open when they come back: nothing was drawn meanwhile, so it
        // would show what it held then, as people of a place the player has left.
        if (std::exchange(opened, false) && ImGui::GetCurrentContext()->OpenPopupStack.Size) ImGui::ClosePopupToLevel(0, false);
        dropSecondClick();
        if (s.mainOpen) drawMain();
        if (s.playOpen) drawPlay();
        if (s.studioOpen) drawStudio();
        if (s.settingsOpen) drawSettings();
        // Escape puts every window away - but not the Escape that gives up setting a key.
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
            !settingKey && keyWait.action < 0) {
            s.mainOpen = true;  // so that toggling puts everything away
            toggleAll();
        }
    } else if (hudShown) drawHud();
    // At start, while the emergency key is on: which key opens F.A.P.S, and which does on a keyboard without it.
    if (keyHint.shown && !s.anyOpen()) drawKeyHint();
    const bool unsaid = cleared(hudHidesNotes) && s.scene.open && !s.scene.finished;
    if (notice.shown() && (!s.anyOpen() || notice.overWindows) && !unsaid) drawNotice();
    // Escape with every window closed stops the scene, so the game's own menus are always one key away.
    if (performing && !s.anyOpen() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) stage::close();
    if (performing && freeCamera && !cleared(!showCameraHint) && !s.anyOpen()) drawCameraHint();
    // While a scene plays, the windows fade to see-through - all but their play and pause buttons - so the scene shows.
    // They come back while the mouse moves over them or anything in them is in use, and when the scene pauses or ends.
    {
        static float shown = 1.f;
        static double movedAt = -10.;
        if (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f || io.MouseWheel != 0.f || io.MouseWheelH != 0.f || ImGui::IsAnyMouseDown()) movedAt = ImGui::GetTime();
        const bool inUse = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || io.WantTextInput;
        const bool looking = panelHovered && ImGui::GetTime() - movedAt < 4.;  // long enough to read a tip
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
            // With the left button held too it is no look: that is the right-click that puts back what is being dragged.
            const bool look = !s.anyOpen() || (ml::input::RightButtonDown() && !ImGui::IsMouseDown(0));
            const auto held = [](int key) { return (ml::input::AsyncKeyRaw(key) & 0x8000) != 0; };
            const bool keys = State::ForegroundIsOurs() && !io.WantTextInput && !settingKey &&
                              !faps::keys::ctrlIsForStudio(s.studioOpen, held(VK_CONTROL), ml::input::RightButtonDown());
            const auto down = [&](int key) { return keys && held(key); };
            camera::Controls c;
            c.forward = (down('W') ? 1.f : 0.f) - (down('S') ? 1.f : 0.f);
            c.right = (down('D') ? 1.f : 0.f) - (down('A') ? 1.f : 0.f);
            c.up = (down(VK_SPACE) ? 1.f : 0.f) - (down(VK_CONTROL) ? 1.f : 0.f);
            c.fast = down(VK_SHIFT);
            c.slow = down(VK_MENU);
            // The wheel sets how fast the player's own camera flies: four notches for twice as fast, stopping at 1x on the
            // way past. Over a window the wheel is that window's; shots, MMD cameras and first person don't fly.
            const bool paced = io.MouseWheel != 0.f && State::ForegroundIsOurs() && (!s.anyOpen() || !io.WantCaptureMouse) &&
                               director::info().who == director::Who::user;
            if (paced) {
                const float before = cameraPace;
                cameraPace = std::clamp(before * std::exp2(io.MouseWheel / 4.f), slowestFlight, fastestFlight);
                if ((before < .999f && cameraPace > 1.f) || (before > 1.001f && cameraPace < 1.f) || std::fabs(cameraPace - 1.f) < .01f) cameraPace = 1.f;
                cameraPaceKept = GetTickCount64() + 700;
                char pace[16];
                std::snprintf(pace, sizeof pace, "%.2f", cameraPace);
                notice = {TR_SAY("Free camera speed: {speed}x", {"speed", pace}), GetTickCount64() + 1500, true};
            }
            c.pace = cameraPace;
            if (look) {
                c.turnRight = dx * pov::radiansPerPixel * cameraSensitivity;
                c.turnUp = -dy * pov::radiansPerPixel * cameraSensitivity;
                c.lookRight = dx;
                c.lookDown = dy;
            }
            // A nudge of the mouse is not a look: a few pixels' drift leaves a shot alone.
            const bool touched = c.forward != 0.f || c.right != 0.f || c.up != 0.f || paced || (look && std::abs(dx) + std::abs(dy) > 3.f);
            director::Options options;
            options.mmd = mmdCamera;
            options.shots = packShots;
            options.fieldOfView = fieldOfViewNow();
            options.takeBack = cameraTakeBack;
            options.scene = s.scene.serial;
            if (firstPerson) {
                const int role = viewedRole(viewRoles(), firstPersonRole);
                options.pov = role >= 0;
                options.povRole = (std::max)(role, 0);
                options.povSettings = povSettings;
                options.povHideHeadgear = povHideHeadgear;
                options.povHideHead = povHideHead;
                // The middle button is nobody's with every window closed (the Studio drags its timeline with it): there
                // it looks straight ahead again, as Recentre does.
                static bool middleBefore = false;
                if (pressed(VK_MBUTTON, middleBefore) && faps::keys::middleClickRecentres(s.anyOpen(), director::info().who == director::Who::pov))
                    director::recentre();
            }
            director::update(io.DeltaTime, c, touched, options);
            directing = true;
        } else if (directing) {
            director::reset();
            directing = false;
        }
    }
    s.saveFrame();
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
    else if (k == "HideGameHud") value = hideGameHud ? 1.f : 0.f;
    else if (k == "ShowCameraHint") value = showCameraHint ? 1.f : 0.f;
    else if (k == "FadeWhilePlaying") value = fadeWhilePlaying ? 1.f : 0.f;
    else if (k == "FadeOpacity") value = fadeOpacity * 100.f;
    else if (k == "MmdCamera") value = mmdCamera ? 1.f : 0.f;
    else if (k == "GameFieldOfView") value = gameFieldOfView;
    else if (k == "PackShots") value = packShots ? 1.f : 0.f;
    else if (k == "CameraTakeBack") value = cameraTakeBack;
    else if (k == "ScreenEffects") value = screenEffects ? 1.f : 0.f;
    else {
        // First person's, the close-character switch and those added since.
        for (const auto& e : extras)
            if (k == e.name) {
                value = extraValue(e);
                return true;
            }
        return false;
    }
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
    } else if (k == "HideGameHud") {
        hideGameHud = value >= .5f;
        saveSetting(L"HideGameHud", hideGameHud);
    } else if (k == "ShowCameraHint") {
        showCameraHint = value >= .5f;
        saveSetting(L"ShowCameraHint", showCameraHint);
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
    } else {
        // First person's, the close-character switch and those added since: within their ranges, at once, and kept.
        for (const auto& e : extras)
            if (k == e.name) {
                setExtra(e, value);
                saveExtra(e);
                return true;
            }
        return false;
    }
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
