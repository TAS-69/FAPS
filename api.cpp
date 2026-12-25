#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "core/holds.h"
#include "core/pack.h"
#include "core/spots.h"
#include "game/actions.h"
#include "game/camera.h"
#include "game/compat.h"
#include "game/director.h"
#include "game/host.h"
#include "game/library.h"
#include "game/outsiders.h"
#include "game/stage.h"
#include "game/triggers.h"
#include "game/wardrobe.h"
#include "game/world.h"
#include "sdk/include/faps.h"
#include "ui/menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <functional>
#include <intrin.h>
#include <optional>

// The SDK: what faps.h offers, for other mods in the same process.
namespace {
using namespace faps;

std::string text(const char* value) { return value ? std::string(value, strnlen(value, 1 << 20)) : std::string(); }
std::filesystem::path pathOf(const char* utf8) { return std::filesystem::u8path(text(utf8)); }

template<std::size_t N> void put(char (&out)[N], const std::string& value) {
    auto length = (std::min)(value.size(), N - 1);
    while (length < value.size() && length && (static_cast<unsigned char>(value[length]) & 0xc0) == 0x80) --length;
    std::memcpy(out, value.data(), length);
    out[length] = 0;
}
int putId(char* out, std::uint32_t capacity, const std::string& id) {
    if (!out || !capacity) return 1;
    if (id.size() + 1 > capacity) return 0;
    std::memcpy(out, id.c_str(), id.size() + 1);
    return 1;
}

// A pack of the library by its id, or by its name when no id matches.
std::optional<library::Item> find(const char* wanted) {
    const auto key = text(wanted);
    if (key.empty()) return {};
    const auto items = library::scan();
    for (const auto& item : items) if (item.pack.id == key) return item;
    for (const auto& item : items) if (item.pack.name == key) return item;
    return {};
}

// After a change to the library from outside, the windows look again.
int done(const library::Result& result, char* idOut, std::uint32_t capacity) {
    if (result.folder.empty()) return 0;
    ui::libraryChanged(result.folder);
    Pack pack;
    std::string error;
    loadPack(result.folder, pack, error);
    return putId(idOut, capacity, pack.id);
}

// A file or clip another mod asked to add, refused: why, once, in FAPS.log.
int refused(const void* caller, const char* what, const std::string& subject, const std::string& reason) {
    outsiders::sdkRefused(caller, what, subject, reason);
    return 0;
}
// An add's outcome: the pack saved, or the reason it wasn't told.
int added(const void* caller, const char* what, const char* pack, const std::string& subject, const std::function<library::Result(const library::Item&)>& add) {
    try {
        const auto item = find(pack);
        if (!item) return refused(caller, what, subject, "there is no pack \"" + text(pack) + "\" in the library");
        const auto result = add(*item);
        if (result.folder.empty()) return refused(caller, what, subject, result.error);
        return done(result, nullptr, 0);
    } catch (const std::exception& problem) {
        return refused(caller, what, subject, problem.what());
    } catch (...) { return 0; }
}

std::vector<stage::Cast> castOf(const Pack& pack, void* const* actors, std::uint32_t count) {
    std::vector<stage::Cast> cast(pack.roles.size());
    for (std::size_t i = 0; i < cast.size() && i < count && actors; ++i) cast[i].actor = reinterpret_cast<std::uintptr_t>(actors[i]);
    return cast;
}

int FAPS_CALL registerAction(const char* id, const char* label, const char* group, const char* valueLabel, FapsAction callback, void* user) {
    outsiders::sdkCaller(_ReturnAddress(), 0);
    try { return actions::add(text(id), text(label), text(group), text(valueLabel), callback, user); } catch (...) { return 0; }
}
int FAPS_CALL unregisterAction(const char* id) {
    try { return actions::remove(text(id)); } catch (...) { return 0; }
}
int start(const char* name, void* const* actors, std::uint32_t count, bool playing, stage::PlayFlags flags = {}) {
    try {
        const auto item = find(name);
        if (!item) return 0;
        stage::open(std::make_shared<const Pack>(item->pack), std::make_shared<const std::filesystem::path>(item->folder), castOf(item->pack, actors, count),
                    flags);
        if (playing) stage::play();
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL playPack(const char* name, void* const* actors, std::uint32_t count) { return start(name, actors, count, true); }
int FAPS_CALL playPackEx(const char* name, void* const* actors, std::uint32_t count, const FapsPlayOptions* options) {
    stage::PlayFlags flags;
    if (options && options->size >= sizeof(FapsPlayOptions)) {
        flags.playerFree = (options->flags & FAPS_PLAY_PLAYER_FREE) != 0;
        flags.walkAlong = (options->flags & FAPS_PLAY_WALK_ALONG) != 0;
    }
    return start(name, actors, count, true, flags);
}
int FAPS_CALL setRate(double rate) { try { return stage::setRate(rate) ? 1 : 0; } catch (...) { return 0; } }
std::uint32_t FAPS_CALL holdCharacter(std::uint32_t role, const char* spot, void* actor, const char* actorSpot, float blendIn, float seconds,
                                      float strength, std::uint32_t flags) {
    try {
        return stage::holdFromOutside(static_cast<int>(role), text(spot), reinterpret_cast<std::uintptr_t>(actor), text(actorSpot),
                                      std::isfinite(blendIn) ? blendIn : 0.f, std::isfinite(seconds) ? seconds : 0.f,
                                      std::isfinite(strength) ? strength : 1.f, (flags & FAPS_HOLD_REACH) != 0);
    } catch (...) { return 0; }
}
int FAPS_CALL castable(void* actor) { try { return stage::castable(reinterpret_cast<std::uintptr_t>(actor)); } catch (...) { return 0; } }
int FAPS_CALL characterPlace(void* actor, float place[3], float* yaw) {
    try {
        Vec3 at{};
        float turned = 0.f;
        if (!place || !actor || !stage::characterPlace(reinterpret_cast<std::uintptr_t>(actor), at, turned)) return 0;
        for (int i = 0; i < 3; ++i) place[i] = at[static_cast<std::size_t>(i)];
        if (yaw) *yaw = turned;
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL stepCharacter(void* actor, const float place[3], float yaw) {
    try { return place && stage::stepCharacter(reinterpret_cast<std::uintptr_t>(actor), {place[0], place[1], place[2]}, yaw) ? 1 : 0; } catch (...) { return 0; }
}
int FAPS_CALL addFrameListener(FapsFrame callback, void* user) {
    try { return stage::addFrameListener(reinterpret_cast<stage::FrameListener>(callback), user) ? 1 : 0; } catch (...) { return 0; }
}
int FAPS_CALL removeFrameListener(FapsFrame callback, void* user) {
    try { return stage::removeFrameListener(reinterpret_cast<stage::FrameListener>(callback), user) ? 1 : 0; } catch (...) { return 0; }
}
int FAPS_CALL openPack(const char* name, void* const* actors, std::uint32_t count) { return start(name, actors, count, false); }
int FAPS_CALL triggerScene() { try { return stage::trigger(); } catch (...) { return 0; } }
int FAPS_CALL triggerNamed(const char* name) {
    try {
        const auto wanted = text(name);
        return !wanted.empty() && stage::trigger(wanted);
    } catch (...) { return 0; }
}
void FAPS_CALL stopScene() { try { stage::close(); } catch (...) { } }
void FAPS_CALL pauseScene() { try { stage::pause(); } catch (...) { } }
void FAPS_CALL resumeScene() { try { stage::play(); } catch (...) { } }
void FAPS_CALL seekScene(double seconds) { try { stage::seek(seconds); } catch (...) { } }
int FAPS_CALL setCast(std::uint32_t role, void* actor) {
    try {
        if (!stage::status().open) return 0;
        stage::Cast cast;
        cast.actor = reinterpret_cast<std::uintptr_t>(actor);
        stage::setCast(role, cast);
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL addListener(FapsListener callback, void* user) { try { return triggers::listen(callback, user); } catch (...) { return 0; } }
int FAPS_CALL removeListener(FapsListener callback, void* user) { try { return triggers::forget(callback, user); } catch (...) { return 0; } }
int FAPS_CALL showPrompt(const char* owner, int shown) {
    try {
        const auto name = text(owner);
        if (name.empty()) return 0;
        triggers::showPrompt(name, shown != 0);
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL getState(FapsState* state) {
    if (!state || state->size < sizeof(FapsState)) return 0;
    try {
        triggers::describe(stage::status(), *state);
        return 1;
    } catch (...) { return 0; }
}
void* FAPS_CALL player() { return reinterpret_cast<void*>(playerActor()); }

// ---- Library ----

std::uint32_t FAPS_CALL packCount() { try { return static_cast<std::uint32_t>(library::scan().size()); } catch (...) { return 0; } }
int FAPS_CALL packInfo(std::uint32_t index, FapsPackInfo* info) {
    if (!info || info->size < sizeof(FapsPackInfo)) return 0;
    try {
        const auto items = library::scan();
        if (index >= items.size()) return 0;
        const auto& p = items[index].pack;
        *info = {};
        info->size = sizeof(FapsPackInfo);
        put(info->id, p.id);
        put(info->name, p.name);
        put(info->author, p.author);
        info->roles = static_cast<std::uint32_t>(p.roles.size());
        info->clips = static_cast<std::uint32_t>(p.clips.size());
        info->sounds = static_cast<std::uint32_t>(p.sounds.size());
        info->sections = static_cast<std::uint32_t>(p.sections.size());
        info->locks = static_cast<std::uint32_t>(p.locks.size());
        info->duration = p.duration();
        return 1;
    } catch (...) { return 0; }
}
std::uint32_t FAPS_CALL getPackJson(const char* pack, char* buffer, std::uint32_t capacity) {
    try {
        const auto item = find(pack);
        if (!item) return 0;
        const auto json = packText(item->pack);
        const auto needed = static_cast<std::uint32_t>(json.size() + 1);
        if (buffer && capacity >= needed) std::memcpy(buffer, json.c_str(), needed);
        return needed;
    } catch (...) { return 0; }
}
int FAPS_CALL setPackJson(const char* pack, const char* json) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "set_pack_json");
    try {
        const auto item = find(pack);
        if (!item) return 0;
        Pack edited;
        std::string error;
        if (!readPackText(text(json), edited, error)) return 0;
        edited.id = item->pack.id;
        if (!savePack(item->folder, edited, error)) return 0;
        ui::libraryChanged(item->folder);
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL newPack(const char* name, char* idOut, std::uint32_t capacity) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "new_pack");
    try { return done(library::newPack(text(name).empty() ? "New pack" : text(name)), idOut, capacity); } catch (...) { return 0; }
}
int FAPS_CALL duplicatePack(const char* pack, char* idOut, std::uint32_t capacity) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "duplicate_pack");
    try {
        const auto item = find(pack);
        return item ? done(library::duplicatePack(*item), idOut, capacity) : 0;
    } catch (...) { return 0; }
}
int FAPS_CALL removePack(const char* pack) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "remove_pack");
    try {
        const auto item = find(pack);
        std::string error;
        if (!item || !library::removePack(item->folder, error)) return 0;
        ui::libraryChanged(item->folder);
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL importFiles(const char* const* paths, std::uint32_t count, int together, char* idOut, std::uint32_t capacity) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "import_files");
    try {
        std::vector<std::filesystem::path> files;
        for (std::uint32_t i = 0; paths && i < count; ++i) if (paths[i]) files.push_back(pathOf(paths[i]));
        return files.empty() ? 0 : done(library::importFiles(files, together != 0), idOut, capacity);
    } catch (...) { return 0; }
}
int FAPS_CALL installFile(const char* file, char* idOut, std::uint32_t capacity) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "install_file");
    try {
        library::Result result;
        result.folder = installPack(pathOf(file), library::packsFolder(), result.error);
        return done(result, idOut, capacity);
    } catch (...) { return 0; }
}
int FAPS_CALL exportFile(const char* pack, const char* file) {
    try {
        const auto item = find(pack);
        std::string error;
        return item && exportPack(item->folder, item->pack, pathOf(file), error);
    } catch (...) { return 0; }
}
int FAPS_CALL addAnimation(const char* pack, const char* path, std::int32_t role, float at) {
    const auto caller = _ReturnAddress();
    const outsiders::SdkCall sdk(caller, "add_animation");
    try {
        return added(caller, "add_animation", pack, text(path), [&](const library::Item& item) { return library::addAnimation(item, pathOf(path), role, at); });
    } catch (...) { return 0; }
}
int FAPS_CALL addGameClip(const char* pack, const char* archive, std::int32_t role, float at) {
    const auto caller = _ReturnAddress();
    const outsiders::SdkCall sdk(caller, "add_game_clip");
    try {
        return added(caller, "add_game_clip", pack, text(archive), [&](const library::Item& item) { return library::addGameClip(item, text(archive), role, at); });
    } catch (...) { return 0; }
}
int FAPS_CALL addSound(const char* pack, const char* path, float at) {
    const auto caller = _ReturnAddress();
    const outsiders::SdkCall sdk(caller, "add_sound");
    try {
        return added(caller, "add_sound", pack, text(path), [&](const library::Item& item) { return library::addSound(item, pathOf(path), at); });
    } catch (...) { return 0; }
}
int FAPS_CALL findHoldsIn(const char* pack) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "find_holds");
    try {
        auto item = find(pack);
        if (!item) return 0;
        stage::Motions motions;
        motions.folder(item->folder);
        auto found = findHolds(item->pack, [&](const std::string& name) { return motions.get(name); });
        int added = 0;
        for (auto& lock : found) {
            const bool known = std::any_of(item->pack.locks.begin(), item->pack.locks.end(), [&](const Lock& l) {
                return l.role == lock.role && l.part == lock.part && l.other == lock.other && l.otherPart == lock.otherPart &&
                       l.start < lock.start + lock.length && lock.start < l.start + l.length;
            });
            if (known) continue;
            item->pack.locks.push_back(std::move(lock));
            ++added;
        }
        std::string error;
        if (added && savePack(item->folder, item->pack, error)) ui::libraryChanged(item->folder);
        return added;
    } catch (...) { return 0; }
}

// ---- Windows, characters, bodies ----

int FAPS_CALL showWindow(std::uint32_t window, int shown) { return window < 4 ? (ui::requestWindow(static_cast<int>(window), shown != 0), 1) : 0; }
int FAPS_CALL windowShown(std::uint32_t window) { return window < 4 && ui::windowShown(static_cast<int>(window)); }
int FAPS_CALL choosePack(const char* pack) {
    try {
        const auto item = find(pack);
        if (!item) return 0;
        ui::requestChoose(item->folder);
        return 1;
    } catch (...) { return 0; }
}
std::uint32_t FAPS_CALL nearby(float metres, FapsCharacter* out, std::uint32_t capacity) {
    try {
        const auto people = nearbyCharacters(std::clamp(metres, 0.f, 200.f));
        for (std::uint32_t i = 0; out && i < capacity && i < people.size(); ++i) {
            const auto& c = people[i];
            out[i] = {};
            out[i].actor = reinterpret_cast<void*>(c.actor);
            out[i].key = c.key;
            put(out[i].name, c.name);
            put(out[i].id, c.id);
            out[i].distance = c.distance;
            out[i].player = c.player;
        }
        return static_cast<std::uint32_t>(people.size());
    } catch (...) { return 0; }
}
// SDK 1's FapsBody ends before calves: its size is still taken, and calves are then left alone.
constexpr std::uint32_t bodySizeV1 = offsetof(FapsBody, calves);
int FAPS_CALL getBody(const char* character, FapsBody* body) {
    if (!body || body->size < bodySizeV1) return 0;
    try {
        const auto g = library::girthOf(text(character));
        const bool calves = body->size >= sizeof(FapsBody);
        body->chest = g.chest;
        body->waist = g.waist;
        body->hips = g.hips;
        body->thighs = g.thighs;
        body->arms = g.arms;
        if (calves) body->calves = g.calves;
        body->size = calves ? sizeof(FapsBody) : bodySizeV1;
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL setBody(const char* character, const FapsBody* body) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "set_body");
    if (!body || body->size < bodySizeV1 || text(character).empty()) return 0;
    try {
        const auto clamp = [](float v) { return std::isfinite(v) ? std::clamp(v, .5f, 2.f) : 1.f; };
        const float calves = body->size >= sizeof(FapsBody) ? clamp(body->calves) : library::girthOf(text(character)).calves;
        library::saveGirth(text(character), {clamp(body->chest), clamp(body->waist), clamp(body->hips), clamp(body->thighs), clamp(body->arms), calves});
        return 1;
    } catch (...) { return 0; }
}

// ---- Outfits ----

std::uint32_t FAPS_CALL actionList(FapsActionInfo* out, std::uint32_t capacity) {
    try {
        const auto all = actions::list();
        for (std::uint32_t i = 0; out && i < capacity && i < all.size(); ++i) {
            out[i] = {};
            put(out[i].id, all[i].id);
            put(out[i].label, all[i].label);
            put(out[i].group, all[i].group);
            out[i].available = all[i].available;
        }
        return static_cast<std::uint32_t>(all.size());
    } catch (...) { return 0; }
}
int FAPS_CALL runAction(const char* action, void* actor, const char* value, const char* extra) {
    try {
        if (text(action).empty() || !actor) return 0;
        return stage::runNow(text(action), reinterpret_cast<std::uintptr_t>(actor), text(value), text(extra)) ? 1 : 0;
    } catch (...) { return 0; }
}
std::uint32_t FAPS_CALL partList(void* actor, FapsPart* out, std::uint32_t capacity) {
    try {
        const auto all = wardrobe::parts(reinterpret_cast<std::uintptr_t>(actor));
        for (std::uint32_t i = 0; out && i < capacity && i < all.size(); ++i) {
            out[i] = {};
            put(out[i].name, all[i].name);
            out[i].visible = all[i].visible;
            out[i].group = static_cast<std::int32_t>(all[i].group);
        }
        return static_cast<std::uint32_t>(all.size());
    } catch (...) { return 0; }
}
int FAPS_CALL registerHandler(const char* action, FapsHandler handler, void* user) {
    outsiders::sdkCaller(_ReturnAddress(), 0);
    try { return actions::addHandler(text(action), reinterpret_cast<actions::Handler>(handler), user); } catch (...) { return 0; }
}
int FAPS_CALL unregisterHandler(const char* action, FapsHandler handler, void* user) {
    try { return actions::removeHandler(text(action), reinterpret_cast<actions::Handler>(handler), user); } catch (...) { return 0; }
}
void FAPS_CALL setVolume(float value) { const outsiders::SdkCall sdk(_ReturnAddress(), "set_volume"); try { ui::setVolume(value); } catch (...) { } }
void FAPS_CALL setAudioOffset(float milliseconds) { const outsiders::SdkCall sdk(_ReturnAddress(), "set_audio_offset"); try { ui::setAudioOffset(milliseconds); } catch (...) { } }
void FAPS_CALL setPartnerContacts(int on) { const outsiders::SdkCall sdk(_ReturnAddress(), "set_partner_contacts"); try { ui::setPartnerContacts(on != 0); } catch (...) { } }


// ---- SDK 2 ----

// Every setting: the window's own ("Settings.<key>"), then the simulation's ("Simulation.<key>").
struct AnySetting {
    std::string key, label, group;
    bool flag;
    double low, high, fallback, value;
};
std::vector<AnySetting> allSettings() {
    std::vector<AnySetting> out;
    const struct { const char* key; const char* label; bool flag; double low, high, fallback; } window[]{
        {"InterfaceSize", "Interface size", false, 75., 200., 100.}, {"Volume", "Volume", false, 0., 100., 100.},
        {"AudioOffset", "Audio offset", false, -250., 250., 0.},    {"Partners", "Hands reach partners", true, 0., 1., 1.},
        {"CastReach", "List characters within (metres)", false, 10., 200., 60.},
        {"BlockGameInput", "Block game input while F.A.P.S is open", true, 0., 1., 1.},
        {"HoldPlayer", "Hold the player still while a scene plays", true, 0., 1., 1.},
        {"FreeCamera", "Free camera while a scene plays", true, 0., 1., 1.},
        {"HideGameHud", "Hide the game's HUD while you film", true, 0., 1., 1.},
        {"ShowCameraHint", "Show the camera keys at the top", true, 0., 1., 1.},
        {"FadeWhilePlaying", "Windows fade while a scene plays", true, 0., 1., 1.},
        {"FadeOpacity", "Faded windows show (%)", false, 5., 100., 20.},
        {"MmdCamera", "MMD cameras direct the free camera", true, 0., 1., 0.},
        {"GameFieldOfView", "Game's field of view (degrees)", false, 20., 120., 45.},
        {"PackShots", "Camera shots direct the free camera", true, 0., 1., 1.},
        {"CameraTakeBack", "Camera comes back after (seconds, 0 never)", false, 0., 30., 3.},
        {"ScreenEffects", "Screen effects", true, 0., 1., 1.},
    };
    for (const auto& w : window) {
        float now = 0.f;
        ui::uiSetting(w.key, now);
        out.push_back({std::string("Settings.") + w.key, w.label, "Settings", w.flag, w.low, w.high, w.fallback, now});
    }
    for (const auto& s : stage::simulationSettings())
        out.push_back({"Simulation." + s.key, s.label, s.group, s.flag, s.low, s.high, s.fallback, s.value});
    // Stages that move on by themselves, clean screen and the free camera's feel, the window's own as well. After every
    // setting 1.0.5 lists; before exact alignment and those below it, which are held to come right after one another.
    const struct { const char* key; const char* label; bool flag; double low, high, fallback; } eased[]{
        {"AutoNext", "Stages move on (0 with Next, 1 after laps, 2 after seconds)", false, 0., 2., 0.},
        {"AutoNextLaps", "Stages move on after (laps)", false, 1., 50., 3.},
        {"AutoNextSeconds", "Stages move on after (seconds)", false, 1., 600., 15.},
        {"HudHidesGame", "Hiding the HUD hides the game's HUD", true, 0., 1., 1.},
        {"HudHidesNext", "Hiding the HUD hides the Next button", true, 0., 1., 0.},
        {"HudHidesNotes", "Hiding the HUD hides F.A.P.S's notes", true, 0., 1., 0.},
        {"KeysPage", "F.A.P.S's keys in its first window", false, 0., 2., 0.},
        {"FreeCameraSpeed", "Free camera speed", false, .25, 4., 1.},
        {"FreeCameraSensitivity", "Free camera mouse sensitivity", false, .1, 5., 1.},
    };
    for (const auto& w : eased) {
        float now = 0.f;
        ui::uiSetting(w.key, now);
        out.push_back({std::string("Settings.") + w.key, w.label, "Settings", w.flag, w.low, w.high, w.fallback, now});
    }
    // Exact alignment and packs looping, also the window's own ("Settings.<key>"; a pack's own Loop, given in the Play
    // window, is in the player's Library.json). After every setting 1.0.5 lists, and before those below, which are held
    // to come right after one another.
    const struct { const char* key; const char* label; } playing[]{
        {"ExactAlignment", "Exact alignment"},
        {"LoopPacks", "Loop packs smoothly"},
    };
    for (const auto& w : playing) {
        float now = 0.f;
        ui::uiSetting(w.key, now);
        out.push_back({std::string("Settings.") + w.key, w.label, "Settings", true, 0., 1., 0., now});
    }
    // MMD cameras corrected, as every pack has it ("Settings.<key>"; a pack's own, given in the Play window, is in the
    // player's Library.json and not a setting). After every setting 1.0.5 lists, so each of those is still found by
    // its number; and before first person's, which no release has listed yet and which are held to be the last
    // (tests\sdk_pov_tests.c).
    const struct { const char* key; const char* label; bool flag; double low, high, fallback; } corrected[]{
        {"MmdCameraCorrect", "Correct MMD cameras", true, 0., 1., 0.},
        {"MmdCameraAuto", "Correct MMD cameras: Auto", true, 0., 1., 1.},
        {"MmdCameraOffset", "Correct MMD cameras: offset (cm)", false, -60., 60., 0.},
        {"MmdCameraLens", "MMD cameras use their own lens", true, 0., 1., 1.},
    };
    for (const auto& w : corrected) {
        float now = 0.f;
        ui::uiSetting(w.key, now);
        out.push_back({std::string("Settings.") + w.key, w.label, "Settings", w.flag, w.low, w.high, w.fallback, now});
    }
    // First person and the close-character switch, also the window's own ("Settings.<key>"). After everything that was
    // there before them, so each setting a mod finds by its number is still the one it was.
    const struct { const char* key; const char* label; bool flag; double low, high, fallback; } later[]{
        {"FirstPerson", "First person view", true, 0., 1., 0.},
        {"FirstPersonRole", "Whose eyes (0 your own role, or the role's number)", false, 0., 16., 0.},
        {"FirstPersonHeadTracking", "Head tracking (off: level horizon)", true, 0., 1., 1.},
        {"FirstPersonTurnWithHead", "Turn with the head (level horizon)", true, 0., 1., 1.},
        {"FirstPersonEyeUp", "Eye up (cm)", false, pov::eyeRange.low, pov::eyeRange.high, 0.},
        {"FirstPersonEyeForward", "Eye forward (cm)", false, pov::eyeRange.low, pov::eyeRange.high, 0.},
        {"FirstPersonEyeSide", "Eye side (cm)", false, pov::eyeRange.low, pov::eyeRange.high, 0.},
        {"FirstPersonSensitivity", "Mouse sensitivity", false, pov::sensitivityRange.low, pov::sensitivityRange.high, 1.},
        {"FirstPersonInvertY", "Invert Y", true, 0., 1., 0.},
        {"FirstPersonLookYaw", "Look left and right (degrees)", false, pov::yawLimitRange.low, pov::yawLimitRange.high, 90.},
        {"FirstPersonLookPitch", "Look up and down (degrees)", false, pov::pitchLimitRange.low, pov::pitchLimitRange.high, 60.},
        {"FirstPersonSmoothing", "Smoothing (seconds)", false, pov::smoothRange.low, pov::smoothRange.high, 0.},
        {"FirstPersonAboveFloor", "Keep above the floor", true, 0., 1., 1.},
        {"FirstPersonFloorMargin", "Floor margin (cm)", false, pov::floorMarginRange.low, pov::floorMarginRange.high, 5.},
        {"FirstPersonHideHeadgear", "Hide your own headgear", true, 0., 1., 1.},
        {"FirstPersonHideHead", "Hide your own head too (trial)", true, 0., 1., 0.},
        {"KeepCloseCharacters", "Keep characters drawn when the camera is close", true, 0., 1., 1.},
    };
    for (const auto& w : later) {
        float now = 0.f;
        ui::uiSetting(w.key, now);
        out.push_back({std::string("Settings.") + w.key, w.label, std::string(w.key).rfind("FirstPerson", 0) == 0 ? "First person" : "Settings", w.flag,
                       w.low, w.high, w.fallback, now});
    }
    return out;
}

std::uint32_t FAPS_CALL settingCount() { try { return static_cast<std::uint32_t>(allSettings().size()); } catch (...) { return 0; } }
int FAPS_CALL settingInfo(std::uint32_t index, FapsSettingInfo* info) {
    if (!info || info->size < sizeof(FapsSettingInfo)) return 0;
    try {
        const auto all = allSettings();
        if (index >= all.size()) return 0;
        const auto& s = all[index];
        *info = {};
        info->size = sizeof(FapsSettingInfo);
        put(info->key, s.key);
        put(info->label, s.label);
        put(info->group, s.group);
        info->kind = s.flag ? FAPS_SETTING_SWITCH : FAPS_SETTING_NUMBER;
        info->low = s.low;
        info->high = s.high;
        info->fallback = s.fallback;
        info->value = s.value;
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL getSetting(const char* key, double* value) {
    if (!value) return 0;
    try {
        const auto wanted = text(key);
        for (const auto& s : allSettings())
            if (_stricmp(s.key.c_str(), wanted.c_str()) == 0) {
                *value = s.value;
                return 1;
            }
        return 0;
    } catch (...) { return 0; }
}
int FAPS_CALL setSetting(const char* key, double value, int save) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "set_setting");
    try {
        const auto wanted = text(key);
        if (_strnicmp(wanted.c_str(), "Settings.", 9) == 0) return ui::setUiSetting(wanted.c_str() + 9, static_cast<float>(value));
        if (_strnicmp(wanted.c_str(), "Simulation.", 11) == 0) return stage::setSimulationSetting(wanted.substr(11), static_cast<float>(value), save != 0);
        return 0;
    } catch (...) { return 0; }
}
int FAPS_CALL resetSettings(const char* group, int save) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "reset_settings");
    try {
        stage::resetSimulation(text(group), save != 0);
        return 1;
    } catch (...) { return 0; }
}

int copyName(const std::string& name, char* out, std::uint32_t capacity) {
    if (!out || !capacity) return 0;
    const auto length = (std::min)(name.size(), static_cast<std::size_t>(capacity - 1));
    std::memcpy(out, name.data(), length);
    out[length] = 0;
    return 1;
}
std::uint32_t FAPS_CALL spotCount() { return spCount; }
int FAPS_CALL spotName(std::uint32_t index, char* out, std::uint32_t capacity) {
    return index < static_cast<std::uint32_t>(spCount) ? copyName(spotInfo(static_cast<int>(index)).id, out, capacity) : 0;
}
std::uint32_t FAPS_CALL faceCount() { try { return static_cast<std::uint32_t>(faceNames().size()); } catch (...) { return 0; } }
int FAPS_CALL faceName(std::uint32_t index, char* out, std::uint32_t capacity) {
    try {
        const auto& names = faceNames();
        return index < names.size() ? copyName(names[index], out, capacity) : 0;
    } catch (...) { return 0; }
}

std::uint32_t FAPS_CALL addHold(std::uint32_t holderRole, const char* holderSpot, std::uint32_t heldRole, const char* heldSpot, float blendIn,
                                float seconds, float strength) {
    try {
        return stage::addHold(static_cast<int>(holderRole), text(holderSpot), static_cast<int>(heldRole), text(heldSpot),
                              std::isfinite(blendIn) ? blendIn : 0.f, std::isfinite(seconds) ? seconds : 0.f, std::isfinite(strength) ? strength : 1.f);
    } catch (...) { return 0; }
}
int FAPS_CALL releaseHold(std::uint32_t id, float blendOut) { try { return stage::releaseHold(id, std::isfinite(blendOut) ? blendOut : 0.f); } catch (...) { return 0; } }
int FAPS_CALL releaseHolds(float blendOut) { try { return stage::releaseAddedHolds(std::isfinite(blendOut) ? blendOut : 0.f); } catch (...) { return 0; } }
std::uint32_t FAPS_CALL holdCount() { try { return static_cast<std::uint32_t>(stage::holds().size()); } catch (...) { return 0; } }
int FAPS_CALL holdInfo(std::uint32_t index, FapsHoldInfo* info) {
    if (!info || info->size < sizeof(FapsHoldInfo)) return 0;
    try {
        const auto all = stage::holds();
        if (index >= all.size()) return 0;
        const auto& h = all[index];
        *info = {};
        info->size = sizeof(FapsHoldInfo);
        info->id = h.id;
        info->added = h.live;
        info->holder_role = static_cast<std::uint32_t>(h.holderRole);
        info->held_role = static_cast<std::uint32_t>(h.heldRole);
        put(info->holder_spot, h.holderSpot);
        put(info->held_spot, h.heldSpot);
        put(info->label, h.label);
        info->share = h.share;
        info->gap = h.gap;
        return 1;
    } catch (...) { return 0; }
}

std::uint32_t FAPS_CALL addExpression(std::uint32_t role, const char* face, float strength, float fadeIn, float seconds, float fadeOut, int play) {
    try {
        const auto finite = [](float v, float fallback) { return std::isfinite(v) ? v : fallback; };
        return stage::addExpression(static_cast<int>(role), text(face), finite(strength, 1.f), finite(fadeIn, .4f), finite(seconds, 0.f),
                                    finite(fadeOut, .4f), play != 0);
    } catch (...) { return 0; }
}
int FAPS_CALL removeExpression(std::uint32_t id, float fadeOut) { try { return stage::removeExpression(id, std::isfinite(fadeOut) ? fadeOut : 0.f); } catch (...) { return 0; } }
int FAPS_CALL clearExpressions(std::int32_t role, float fadeOut) { try { return stage::clearExpressions(role, std::isfinite(fadeOut) ? fadeOut : 0.f); } catch (...) { return 0; } }

std::uint32_t FAPS_CALL sectionCount() { try { return static_cast<std::uint32_t>(stage::sections().size()); } catch (...) { return 0; } }
int FAPS_CALL sectionName(std::uint32_t index, char* out, std::uint32_t capacity) {
    try {
        const auto all = stage::sections();
        return index < all.size() ? copyName(all[index], out, capacity) : 0;
    } catch (...) { return 0; }
}
int FAPS_CALL goToSection(const char* name) { try { return stage::goToSection(text(name)); } catch (...) { return 0; } }

int FAPS_CALL bodyState(std::uint32_t role, FapsBodyState* state) {
    if (!state || state->size < sizeof(FapsBodyState)) return 0;
    try {
        stage::BodyInfo b;
        if (!stage::body(static_cast<int>(role), b)) return 0;
        *state = {};
        state->size = sizeof(FapsBodyState);
        state->simulated = b.simulated;
        state->leads = b.leads;
        state->held = b.held;
        state->support = b.support;
        state->drift = b.drift;
        state->hips_offset = b.hipsOff;
        return 1;
    } catch (...) { return 0; }
}

int FAPS_CALL addEventListener(FapsEventListener callback, void* user, std::uint32_t mask) { try { return triggers::listenEvents(callback, user, mask); } catch (...) { return 0; } }
int FAPS_CALL removeEventListener(FapsEventListener callback, void* user) { try { return triggers::forgetEvents(callback, user); } catch (...) { return 0; } }

std::uint32_t FAPS_CALL compatibility(char* out, std::uint32_t capacity) {
    try {
        std::string all;
        for (const auto& line : compat::describe()) all += line + "\n";
        const auto needed = static_cast<std::uint32_t>(all.size() + 1);
        if (out && capacity >= needed) std::memcpy(out, all.c_str(), needed);
        return needed;
    } catch (...) { return 0; }
}

// ---- SDK 3: the camera ----

int FAPS_CALL cameraState(FapsCameraState* state) {
    if (!state || state->size < sizeof(FapsCameraState)) return 0;
    try {
        const auto now = director::info();
        *state = {};
        state->size = sizeof(FapsCameraState);
        const bool live = now.live && stage::status().open && camera::active();
        state->live = live;
        state->who = live ? static_cast<int32_t>(now.who) : FAPS_CAMERA_GAME;
        state->shot = live && now.shot >= 0 ? now.shot + 1 : 0;
        state->waiting = live ? static_cast<int32_t>(now.waiting) : 0;
        state->take_back_in = live ? now.takeBackIn : 0.f;
        state->mmd_frame = live ? now.mmdFrame : 0.f;
        for (int i = 0; i < 3; ++i) {
            state->eye[i] = now.eye[i];
            state->forward[i] = now.forward[i];
            state->up[i] = now.up[i];
        }
        put(state->shot_name, live ? now.shotName : std::string());
        put(state->mmd_camera, live ? now.mmdName : std::string());
        return live ? 1 : 0;
    } catch (...) { return 0; }
}
stage::RigPoint rigPoint(const FapsCameraPoint& p) {
    stage::RigPoint out;
    out.actor = reinterpret_cast<std::uintptr_t>(p.actor);
    out.spot = text(p.spot).empty() ? "feet" : text(p.spot);
    if (out.spot != "feet" && spotIndex(out.spot) < 0) out.spot = "head";
    for (int i = 0; i < 3; ++i) out.offset[i] = std::isfinite(p.offset[i]) ? std::clamp(p.offset[i], -1e6f, 1e6f) : 0.f;
    return out;
}
int FAPS_CALL setCamera(const FapsCameraRig* rig) {
    if (!rig || rig->size < sizeof(FapsCameraRig)) return 0;
    try {
        director::Rig made;
        made.eye = rigPoint(rig->eye);
        made.target = rigPoint(rig->target);
        made.glide = rig->glide;
        made.lag = rig->lag;
        director::rig(made);
        return 1;
    } catch (...) { return 0; }
}
int FAPS_CALL releaseCamera(float glide) { try { director::release(glide); return 1; } catch (...) { return 0; } }
int FAPS_CALL cutToShot(const char* shot, float seconds) { try { return director::cut(text(shot), seconds) ? 1 : 0; } catch (...) { return 0; } }
int FAPS_CALL addShotHere(const char* name, float at, float length) {
    const outsiders::SdkCall sdk(_ReturnAddress(), "add_shot_here");
    try {
        const auto status = stage::status();
        std::array<float, 3> eye{}, forward{}, up{};
        Shot shot;
        if (!status.open || !camera::view(eye, forward, up) || !stage::shotFromView(eye, forward, shot)) return 0;
        const auto item = find(status.packId.c_str());
        if (!item) return 0;
        auto pack = item->pack;
        shot.name = text(name).empty() ? "Shot " + std::to_string(pack.shots.size() + 1) : text(name);
        shot.start = std::isfinite(at) ? std::clamp(at, 0.f, 7200.f) : 0.f;
        shot.length = std::isfinite(length) && length > .05f ? (std::min)(length, 7200.f) : 4.f;
        pack.shots.push_back(shot);
        pack.tidy();
        std::string error;
        if (!savePack(item->folder, pack, error)) return 0;
        ui::libraryChanged(item->folder);
        return static_cast<int>(pack.shots.size());
    } catch (...) { return 0; }
}

// ---- SDK 3: carried objects ----

std::uint32_t FAPS_CALL attachObject(std::uint32_t carrier, const char* object, std::uint32_t holder, const char* to, const float* move,
                                     const float* turn, float blendIn, float seconds) {
    try {
        Vec3 m{}, t{};
        for (int i = 0; i < 3; ++i) {
            if (move) m[static_cast<std::size_t>(i)] = move[i];
            if (turn) t[static_cast<std::size_t>(i)] = turn[i];
        }
        return stage::addAttachment(static_cast<int>(carrier), text(object), static_cast<int>(holder), text(to), m, t,
                                    std::isfinite(blendIn) ? blendIn : 0.f, std::isfinite(seconds) ? seconds : 0.f);
    } catch (...) { return 0; }
}
int FAPS_CALL releaseObject(std::uint32_t id, float blendOut) { try { return stage::releaseAttachment(id, blendOut) ? 1 : 0; } catch (...) { return 0; } }
int FAPS_CALL releaseObjects(float blendOut) { try { return stage::releaseAttachments(std::isfinite(blendOut) ? blendOut : 0.f); } catch (...) { return 0; } }
int FAPS_CALL moveObject(std::uint32_t id, const float* move, const float* turn, float size) {
    try {
        Vec3 m{}, t{};
        for (int i = 0; i < 3; ++i) {
            if (move) m[static_cast<std::size_t>(i)] = move[i];
            if (turn) t[static_cast<std::size_t>(i)] = turn[i];
        }
        return stage::moveAttachment(id, m, t, size) ? 1 : 0;
    } catch (...) { return 0; }
}
// ---- SDK 3: screen effects ----

std::uint32_t FAPS_CALL addScreenEffect(const FapsScreenEffect* effect, float seconds) {
    try {
        if (!effect || effect->size < sizeof(FapsScreenEffect)) return 0;
        Effect e;
        e.kind = text(effect->kind);
        e.amount = effect->amount;
        e.colour = {effect->colour[0], effect->colour[1], effect->colour[2]};
        e.role = static_cast<int>((std::min)(effect->role, 64u));
        e.spot = effect->spot ? text(effect->spot) : std::string("head");
        e.radius = effect->radius;
        e.fadeIn = effect->fade_in;
        e.fadeOut = effect->fade_out;
        return stage::addScreenEffect(e, seconds);
    } catch (...) { return 0; }
}
int FAPS_CALL removeScreenEffect(std::uint32_t id, float fadeOut) { try { return stage::removeScreenEffect(id, fadeOut) ? 1 : 0; } catch (...) { return 0; } }
int FAPS_CALL clearScreenEffects(float fadeOut) { try { return stage::clearScreenEffects(fadeOut); } catch (...) { return 0; } }
std::uint32_t FAPS_CALL screenEffectCount() { return static_cast<std::uint32_t>(faps::effectCount()); }
int FAPS_CALL screenEffectName(std::uint32_t index, char* out, std::uint32_t capacity) {
    return index < static_cast<std::uint32_t>(faps::effectCount()) ? copyName(effectInfo(static_cast<int>(index)).id, out, capacity) : 0;
}

std::uint32_t FAPS_CALL sdkCarryCount() { return static_cast<std::uint32_t>(faps::carryCount()); }
int FAPS_CALL sdkCarryName(std::uint32_t index, char* out, std::uint32_t capacity) {
    return index < static_cast<std::uint32_t>(faps::carryCount()) ? copyName(carryInfo(static_cast<int>(index)).id, out, capacity) : 0;
}

static_assert(FAPS_PART_BODY == static_cast<int>(wardrobe::Group::body) && FAPS_PART_OTHER == static_cast<int>(wardrobe::Group::other));

const FapsApi api{
    sizeof(FapsApi), FAPS_VERSION, registerAction, unregisterAction, playPack, triggerScene, triggerNamed, stopScene, getState, player,
    addListener, removeListener, showPrompt,
    packCount, packInfo, getPackJson, setPackJson, newPack, duplicatePack, removePack, importFiles, installFile, exportFile,
    addAnimation, addGameClip, addSound, findHoldsIn,
    openPack, pauseScene, resumeScene, seekScene, setCast,
    showWindow, windowShown, choosePack,
    nearby, getBody, setBody,
    actionList, runAction, partList, registerHandler, unregisterHandler,
    setVolume, setAudioOffset, setPartnerContacts,
    settingCount, settingInfo, getSetting, setSetting, resetSettings,
    spotCount, spotName, faceCount, faceName,
    addHold, releaseHold, releaseHolds, holdCount, holdInfo,
    addExpression, removeExpression, clearExpressions,
    sectionCount, sectionName, goToSection,
    bodyState,
    addEventListener, removeEventListener,
    compatibility,
    cameraState, setCamera, releaseCamera, cutToShot, addShotHere,
    attachObject, releaseObject, releaseObjects, sdkCarryCount, sdkCarryName, moveObject,
    addScreenEffect, removeScreenEffect, clearScreenEffects, screenEffectCount, screenEffectName,
    playPackEx, setRate, holdCharacter, castable, characterPlace, stepCharacter, addFrameListener, removeFrameListener,
};
}

// SDK 1 mods ask for version 1 and read only the first part of the same table.
// Each module using these is told once in FAPS.log, with the SDK version it asked for.
// Outside the game (its crash reporter loads every .asi too) the SDK answers no one: no table, nothing triggered. Only
// tests/sdk_tests.c, which drives the table from a test process, sets FAPS_SDK_OUTSIDE_GAME_FOR_TESTS=1 to be answered.
namespace {
bool sdkAnswers() {
    if (hostIsGame()) return true;
    static const bool forTests = [] {
        wchar_t value[4]{};
        return GetEnvironmentVariableW(L"FAPS_SDK_OUTSIDE_GAME_FOR_TESTS", value, 4) == 1 && value[0] == L'1';
    }();
    return forTests;
}
}
extern "C" __declspec(dllexport) const FapsApi* FAPS_CALL Faps_GetApi(std::uint32_t version) {
    if (!sdkAnswers()) return nullptr;
    outsiders::sdkCaller(_ReturnAddress(), version);
    return version >= 1 && version <= FAPS_VERSION ? &api : nullptr;
}
extern "C" __declspec(dllexport) int FAPS_CALL Faps_Trigger() {
    if (!sdkAnswers()) return 0;
    outsiders::sdkCaller(_ReturnAddress(), 0);
    return triggerScene();
}
extern "C" __declspec(dllexport) int FAPS_CALL Faps_TriggerNamed(const char* section_or_button) {
    if (!sdkAnswers()) return 0;
    outsiders::sdkCaller(_ReturnAddress(), 0);
    return triggerNamed(section_or_button);
}
extern "C" __declspec(dllexport) int FAPS_CALL Faps_IsWaiting() {
    if (!sdkAnswers()) return 0;
    outsiders::sdkCaller(_ReturnAddress(), 0);
    try { return stage::status().waiting; } catch (...) { return 0; }
}
