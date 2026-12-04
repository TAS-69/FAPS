#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "actions.h"
#include "addresses.h"
#include "wardrobe.h"
#include "world.h"
#include "../overlay/core/log.h"
#include "../sdk/include/HexAppealWardrobe.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace faps::actions {
namespace {

// ---- Hex Appeal, through its published wardrobe API --------------------------------------

const std::vector<std::string> witches{"Lyselia", "Bari", "Areciel", "Elowen", "Sylvia", "White Crow", "All of them"};

int witchOf(const std::string& extra) {
    const int index = extra.empty() ? -1 : std::atoi(extra.c_str());
    return index >= 0 && index < 6 ? index : -1;
}

HMODULE hexAppeal() { return GetModuleHandleW(L"HexAppeal.asi"); }
template<class F> F exported(const char* name) {
    const auto module = hexAppeal();
    return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
}
const HA_WardrobeAPI* wardrobe() {
    const auto get = exported<HA_GetWardrobeAPI>("HexAppeal_GetWardrobeAPI");
    const auto* api = get ? get(1) : nullptr;
    return api && api->size >= sizeof(HA_WardrobeAPI) ? api : nullptr;
}
const HA_BaseUnderwearAPI* underwear() {
    const auto get = exported<HA_GetBaseUnderwearAPI>("HexAppeal_GetBaseUnderwearAPI");
    const auto* api = get ? get(1) : nullptr;
    return api && api->size >= sizeof(HA_BaseUnderwearAPI) ? api : nullptr;
}
const HA_OutfitVisibilityAPI* visibility() {
    const auto get = exported<HA_GetOutfitVisibilityAPI>("HexAppeal_GetOutfitVisibilityAPI");
    const auto* api = get ? get(1) : nullptr;
    return api && api->size >= sizeof(HA_OutfitVisibilityAPI) ? api : nullptr;
}

// Hex Appeal saves each choice to disk, so its calls run on a thread of their own, in order.
std::mutex workLock;
std::condition_variable workReady;
std::deque<std::function<void()>> work;
bool working = false;

void later(std::function<void()> job) {
    std::lock_guard lock(workLock);
    work.push_back(std::move(job));
    if (!working) {
        working = true;
        try {
            std::thread([] {
                for (;;) {
                    std::function<void()> next;
                    {
                        std::unique_lock guard(workLock);
                        workReady.wait(guard, [] { return !work.empty(); });
                        next = std::move(work.front());
                        work.pop_front();
                    }
                    try { next(); } catch (...) { }
                }
            }).detach();
        } catch (...) { working = false; }
    }
    workReady.notify_one();
}

// The undo for a Hex Appeal change is learnt on that thread just before the change is made.
struct Remembered {
    std::mutex lock;
    std::vector<std::function<void()>> steps;
};

// ---- Undo --------------------------------------------------------------------------------

std::mutex undoLock;
std::vector<std::function<void()>> undo;      // game thread actions
std::mutex& undoMutex() { return undoLock; }
std::vector<std::function<void()>>& undoSteps() { return undo; }
auto hexUndo = std::make_shared<Remembered>();  // Hex Appeal actions, on its thread

struct Custom { std::string id, label, group, valueLabel; Callback callback; void* user; };
struct HandlerEntry { std::string action; Handler handler; void* user; };
std::mutex handlerLock;
std::vector<HandlerEntry> handlers;

int callHandler(Handler handler, void* user, std::uintptr_t actor, const char* action, const char* value, const char* extra, int undoing) {
    __try {
        return handler(user, reinterpret_cast<void*>(actor), action, value, extra, undoing);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Another mod's way first. True when one took it.
bool byHandler(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore);

// Hex Appeal's witches, by the game's character keys.
int witchOfActor(std::uintptr_t actor) {
    switch (characterKey(actor)) {
    case 1002941: return 0;
    case 1002940: case 1001374: case 1001091: return 1;
    case 1002938: return 2;
    case 1002939: return 3;
    case 1001369: return 4;
    case 6622: return 5;
    default: return -1;
    }
}

// FAPS's own: hides or shows every part of some groups, and keeps them so while the scene plays.
void ownParts(std::uintptr_t actor, std::initializer_list<wardrobe::Group> groups, bool hidden, bool restore, bool keep = true);
bool once = false;  // runNow: nothing held, nothing put back
std::mutex customLock;
std::vector<Custom> custom;

void hexOutfit(int witch, std::string outfit, bool restore) {
    const auto remembered = hexUndo;
    later([=] {
        const auto* api = wardrobe();
        if (!api) return;
        if (restore)
            for (int w = witch < 0 ? 0 : witch; w < (witch < 0 ? 6 : witch + 1); ++w) {
                HA_Selection before{};
                before.size = sizeof before;
                if (api->GetSelection(w, &before) != HA_OK) continue;
                before.outfit[sizeof before.outfit - 1] = 0;
                const std::string old = before.outfit;
                std::lock_guard lock(remembered->lock);
                remembered->steps.push_back([w, old] { if (const auto* a = wardrobe()) a->SelectOutfit(w, old.c_str()); });
            }
        const auto chosen = outfit.empty() ? std::string("hexappeal/default") : outfit;
        const int result = api->SelectOutfit(witch, chosen.c_str());
        if (result != HA_OK) LOG("Hex Appeal did not change the outfit to %s (%d).", chosen.c_str(), result);
    });
}

void hexControl(int witch, const std::string& value, bool restore) {
    // "outfit|control=number", or "control=number" for the outfit being worn.
    const auto equals = value.find_last_of('='), bar = value.find('|');
    if (equals == value.npos) return;
    const auto control = value.substr(bar == value.npos ? 0 : bar + 1, equals - (bar == value.npos ? 0 : bar + 1));
    const auto named = bar == value.npos ? std::string() : value.substr(0, bar);
    const auto number = static_cast<std::uint32_t>(std::strtoul(value.c_str() + equals + 1, nullptr, 10));
    const auto remembered = hexUndo;
    later([=] {
        const auto* api = wardrobe();
        if (!api) return;
        for (int w = witch < 0 ? 0 : witch; w < (witch < 0 ? 6 : witch + 1); ++w) {
            auto outfit = named;
            if (outfit.empty()) {
                HA_Selection worn{};
                worn.size = sizeof worn;
                if (api->GetSelection(w, &worn) != HA_OK) continue;
                worn.outfit[sizeof worn.outfit - 1] = 0;
                outfit = worn.outfit;
            }
            HA_ControlValue before{};
            before.size = sizeof before;
            if (restore && api->GetControl(w, outfit.c_str(), control.c_str(), &before) == HA_OK) {
                const auto old = before.value;
                std::lock_guard lock(remembered->lock);
                remembered->steps.push_back([=] { if (const auto* a = wardrobe()) a->SetControl(w, outfit.c_str(), control.c_str(), old); });
            }
            api->SetControl(w, outfit.c_str(), control.c_str(), number);
        }
    });
}

template<class Api> void hexHide(const Api* (*api)(), int witch, bool hidden, bool restore) {
    const auto remembered = hexUndo;
    later([=] {
        const auto* a = api();
        if (!a) return;
        if (restore)
            for (int w = witch < 0 ? 0 : witch; w < (witch < 0 ? 6 : witch + 1); ++w) {
                HA_BaseUnderwearState before{};
                before.size = sizeof before;
                if (a->GetState(w, &before) != HA_OK) continue;
                const auto old = before.hidden;
                std::lock_guard lock(remembered->lock);
                remembered->steps.push_back([=] { if (const auto* now = api()) now->SetHidden(w, old); });
            }
        a->SetHidden(witch, hidden ? 1u : 0u);
    });
}

bool yes(const std::string& value) { return !(value == "0" || value == "off" || value == "no" || value == "show"); }

std::mutex& undoMutex();
std::vector<std::function<void()>>& undoSteps();

bool byHandler(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore) {
    std::vector<HandlerEntry> all;
    {
        std::lock_guard lock(handlerLock);
        for (const auto& h : handlers) if (h.action == id) all.push_back(h);
    }
    for (const auto& h : all) {
        if (!callHandler(h.handler, h.user, actor, id.c_str(), value.c_str(), extra.c_str(), 0)) continue;
        if (restore) {
            std::lock_guard lock(undoMutex());
            undoSteps().push_back([h, actor, id, value, extra] {
                callHandler(h.handler, h.user, actorAlive(actor) ? actor : 0, id.c_str(), value.c_str(), extra.c_str(), 1);
            });
        }
        return true;
    }
    return false;
}

void ownParts(std::uintptr_t actor, std::initializer_list<wardrobe::Group> groups, bool hidden, bool restore, bool keep) {
    keep = keep && !once;
    int changed = 0;
    for (const auto& part : wardrobe::parts(actor)) {
        if (std::find(groups.begin(), groups.end(), part.group) == groups.end()) continue;
        // Showing an outfit shows what it is made of, not what the game keeps hidden on purpose (empty slots).
        if (!hidden && !part.visible) continue;
        if (!keep) {
            if (showPart(actor, part.name, !hidden)) ++changed;
            continue;
        }
        if (!wardrobe::hold(actor, part.name, !hidden)) continue;
        ++changed;
        std::lock_guard lock(undoMutex());
        if (restore) undoSteps().push_back([actor, name = part.name] { wardrobe::release(actor, name); });
    }
    if (!changed) LOG("No parts of that kind were found to %s.", hidden ? "hide" : "show");
}

void callCustom(Callback callback, void* user, std::uintptr_t actor, const char* value, const char* extra, int undoing) {
    __try {
        callback(user, reinterpret_cast<void*>(actor), value, extra, undoing);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

}

std::vector<Info> list() {
    const auto* a = addresses();
    const bool parts = a && a->partSet;
    const std::string noParts = "Not available on this game version.", noHex = "Hex Appeal is not installed.";
    const bool names = parts && a->internTable;
    const std::string routed = "Done by another mod that offers it, by Hex Appeal for its witches, or by FAPS itself.";
    std::vector<Info> result{
        {"outfit.hide", "Hide the outfit", "Outfit", "Hidden", "1 to hide, 0 to show", "", "", {}, names, names ? routed : noParts},
        {"outfit.underwear", "Hide underwear", "Outfit", "Hidden", "1 to hide, 0 to show", "", "", {}, names, names ? routed : noParts},
        {"outfit.gear", "Hide weapons and gear", "Outfit", "Hidden", "1 to hide, 0 to show", "", "", {}, names, names ? "" : noParts},
        {"outfit.wear", "Wear an outfit", "Outfit", "Outfit", "The outfit's id, such as author/dress", "", "", {}, true,
         "Needs a mod that offers outfits: Hex Appeal for its witches, or another through the FAPS SDK."},
        {"part.hide", "Hide an outfit part", "Outfit", "Part", "The game's part name, such as Cloak, Helm or Underwear", "", "", {}, parts, parts ? "" : noParts},
        {"part.show", "Show an outfit part", "Outfit", "Part", "The game's part name", "", "", {}, parts, parts ? "" : noParts},
        {"hexappeal.outfit", "Change outfit", "Hex Appeal", "Outfit", "The outfit's id, such as author/dress; empty for the default", "Who", "", witches, wardrobe() != nullptr, wardrobe() ? "" : noHex},
        {"hexappeal.option", "Change an outfit option", "Hex Appeal", "Option", "option=number, or outfit|option=number", "Who", "", witches, wardrobe() != nullptr, wardrobe() ? "" : noHex},
        {"hexappeal.hide_outfit", "Hide the outfit", "Hex Appeal", "Hidden", "1 to hide, 0 to show", "Who", "", witches, visibility() != nullptr, visibility() ? "" : noHex},
        {"hexappeal.hide_underwear", "Hide underwear", "Hex Appeal", "Hidden", "1 to hide, 0 to show", "Who", "", witches, underwear() != nullptr, underwear() ? "" : noHex},
    };
    std::lock_guard lock(customLock);
    for (const auto& c : custom) result.push_back({c.id, c.label, c.group.empty() ? "Other mods" : c.group, c.valueLabel, "", "Extra", "", {}, true, ""});
    return result;
}

void run(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore) {
    const bool generic = id.rfind("outfit.", 0) == 0 || id.rfind("part.", 0) == 0;
    if (generic && byHandler(id, actor, value, extra, restore)) return;
    if (id == "part.hide" || id == "part.show") {
        const bool visible = id == "part.show";
        bool was = false;
        if (once) {
            if (!showPart(actor, value, visible)) LOG("The outfit part %s could not be %s.", value.c_str(), visible ? "shown" : "hidden");
            return;
        }
        if (!wardrobe::hold(actor, value, visible, &was)) {
            LOG("The outfit part %s could not be %s.", value.c_str(), visible ? "shown" : "hidden");
            return;
        }
        std::lock_guard lock(undoLock);
        undo.push_back([actor, value, restore, visible] {
            // Kept as the scene left it unless it is put back.
            if (restore) wardrobe::release(actor, value);
            else {
                bool ignored = false;
                showPart(actor, value, visible, &ignored);
            }
        });
        return;
    }
    if (generic) {
        const int witch = witchOfActor(actor);
        const bool hidden = yes(value);
        if (id == "outfit.hide") {
            if (witch >= 0 && visibility()) return hexHide(&visibility, witch, hidden, restore);
            return ownParts(actor, {wardrobe::Group::outfit}, hidden, restore);
        }
        if (id == "outfit.underwear") {
            if (witch >= 0 && underwear()) return hexHide(&underwear, witch, hidden, restore);
            return ownParts(actor, {wardrobe::Group::underwear}, hidden, restore);
        }
        if (id == "outfit.gear") return ownParts(actor, {wardrobe::Group::gear}, hidden, restore);
        if (id == "outfit.wear") {
            if (witch >= 0 && wardrobe()) return hexOutfit(witch, value, restore);
            LOG("No loaded mod changes outfits for this character, so \"%s\" was not worn.", value.c_str());
            return;
        }
    }
    const int witch = witchOf(extra);
    if (id == "hexappeal.outfit") return hexOutfit(witch, value, restore);
    if (id == "hexappeal.option") return hexControl(witch, value, restore);
    if (id == "hexappeal.hide_outfit") return hexHide(&visibility, witch, yes(value), restore);
    if (id == "hexappeal.hide_underwear") return hexHide(&underwear, witch, yes(value), restore);
    Custom found{};
    {
        std::lock_guard lock(customLock);
        const auto it = std::find_if(custom.begin(), custom.end(), [&](const Custom& c) { return c.id == id; });
        if (it == custom.end()) {
            LOG("An animation asked for \"%s\", which no loaded mod provides.", id.c_str());
            return;
        }
        found = *it;
    }
    callCustom(found.callback, found.user, actor, value.c_str(), extra.c_str(), 0);
    if (restore) {
        std::lock_guard lock(undoLock);
        undo.push_back([=] {
            // Only while the mod that registered it still does.
            std::unique_lock guard(customLock);
            const bool there = std::any_of(custom.begin(), custom.end(), [&](const Custom& c) { return c.id == id && c.callback == found.callback; });
            guard.unlock();
            if (there) callCustom(found.callback, found.user, actorAlive(actor) ? actor : 0, value.c_str(), extra.c_str(), 1);
        });
    }
}

void undoAll() {
    std::vector<std::function<void()>> steps;
    {
        std::lock_guard lock(undoLock);
        steps.swap(undo);
    }
    for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
        try { (*it)(); } catch (...) { }
    }
    const auto remembered = hexUndo;
    hexUndo = std::make_shared<Remembered>();
    later([remembered] {
        std::vector<std::function<void()>> old;
        {
            std::lock_guard lock(remembered->lock);
            old.swap(remembered->steps);
        }
        for (auto it = old.rbegin(); it != old.rend(); ++it) (*it)();
    });
}

void tick() { wardrobe::tick(); }

void runNow(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra) {
    once = true;
    try { run(id, actor, value, extra, false); } catch (...) { }
    once = false;
}

bool addHandler(const std::string& action, Handler handler, void* user) {
    if (action.empty() || action.size() > 64 || !handler) return false;
    std::lock_guard lock(handlerLock);
    if (std::any_of(handlers.begin(), handlers.end(), [&](const auto& h) { return h.action == action && h.handler == handler && h.user == user; })) return false;
    handlers.push_back({action, handler, user});
    return true;
}

bool removeHandler(const std::string& action, Handler handler, void* user) {
    std::lock_guard lock(handlerLock);
    const auto found = std::find_if(handlers.begin(), handlers.end(), [&](const auto& h) { return h.action == action && h.handler == handler && h.user == user; });
    if (found == handlers.end()) return false;
    handlers.erase(found);
    return true;
}

bool anythingToUndo() {
    std::lock_guard lock(undoLock);
    return !undo.empty();
}

bool add(const std::string& id, const std::string& label, const std::string& group, const std::string& valueLabel, Callback callback, void* user) {
    if (id.empty() || id.size() > 64 || label.empty() || !callback || id.rfind("part.", 0) == 0 || id.rfind("hexappeal.", 0) == 0) return false;
    std::lock_guard lock(customLock);
    if (std::any_of(custom.begin(), custom.end(), [&](const Custom& c) { return c.id == id; })) return false;
    custom.push_back({id, label, group, valueLabel, callback, user});
    return true;
}

bool remove(const std::string& id) {
    std::lock_guard lock(customLock);
    const auto it = std::find_if(custom.begin(), custom.end(), [&](const Custom& c) { return c.id == id; });
    if (it == custom.end()) return false;
    custom.erase(it);
    return true;
}

}
