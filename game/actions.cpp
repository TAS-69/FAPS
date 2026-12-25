#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "actions.h"
#include "director.h"
#include "journal.h"
#include "addresses.h"
#include "wardrobe.h"
#include "world.h"
#include "../core/lang.h"
#include "../overlay/core/log.h"
#include "../sdk/include/HexAppealWardrobe.h"

#include <algorithm>
#include <set>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>

namespace faps::actions {
namespace {

// ---- Hex Appeal, through its published wardrobe API --------------------------------------

const std::vector<std::string> witches{"Lyselia", "Bari", "Areciel", "Elowen", "Sylvia", "White Crow", TR_MARK("All of them")};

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
// A change that is to be put back goes on disk until it is (journal.h), so a game that closes or crashes mid-scene
// still has it put back the next time. The token names it there; empty when there is nothing to keep.
std::string remember(const std::string& undo) {
    if (undo.empty()) return {};
    static std::atomic<unsigned> serial{0};
    const auto token = "faps" + std::to_string(++serial);
    journal::keep(token, undo);
    return token;
}
std::string partUndo(std::uintptr_t actor, const std::string& part, bool was) {
    const auto key = characterKey(actor);
    return key ? "part\t" + std::to_string(key) + "\t" + part + "\t" + (was ? "1" : "0") : std::string();
}

struct Remembered {
    std::mutex lock;
    std::vector<std::function<void()>> steps;
    std::vector<std::string> tokens;  // the steps' lines in the put-back journal, for a change that is not to go back after all
    // What this scene has remembered already: a pack that goes round runs its actions again every round, and what there
    // was before the scene is what the first round found, not the scene's own change from the round before.
    std::set<std::string> seen;
    bool first(const std::string& what) {
        std::lock_guard guard(lock);
        return seen.insert(what).second;
    }
    std::atomic<bool> refused{false};  // Hex Appeal was not ready for it, and nothing was changed: to be asked again
    std::atomic<bool> told{false};     // and the log has it
};

// What a witch wears, once Hex Appeal can say. Until it has read its saved choices it answers a change as though every one
// were as it ships: told to put the default outfit back on her, it said that it had, and had done nothing.
bool hexWears(const HA_WardrobeAPI* a, int witch, std::string& outfit) {
    HA_Selection now{};
    now.size = sizeof now;
    if (a->GetSelection(witch, &now) != HA_OK) return false;
    now.outfit[sizeof now.outfit - 1] = 0;
    outfit = now.outfit;
    return true;
}
// The same of its outfits' options, which are read apart from that: asked before, each is said to be as it ships.
bool hexOptionsRead(const HA_WardrobeAPI* a, int witch) {
    std::string outfit;
    const auto* asks = underwear();
    if (!asks) return hexWears(a, witch, outfit);
    HA_BaseUnderwearState state{};
    state.size = sizeof state;
    return asks->GetState(witch, &state) == HA_OK;
}
void tellNotReady(Remembered& remembered) {
    if (!remembered.told.exchange(true)) LOG("Hex Appeal is not ready yet to say how its witches are dressed, and a scene does not change that before it is.");
}

// One thing of Hex Appeal's as it was before a scene, from its line in the put-back journal. On its thread; its answer.
int hexPut(const std::vector<std::string>& f) {
    const auto number = [&](std::size_t i) { return i < f.size() ? std::strtoul(f[i].c_str(), nullptr, 10) : 0ul; };
    if (f[0] == "hexhidden" && f.size() >= 4) {
        const int w = static_cast<int>(number(2));
        const auto old = static_cast<std::uint32_t>(number(3));
        if (f[1] == "underwear") {
            const auto* a = underwear();
            return a ? a->SetHidden(w, old) : HA_NOT_READY;
        }
        const auto* a = visibility();
        return a ? a->SetHidden(w, old) : HA_NOT_READY;
    }
    const auto* a = wardrobe();
    if (!a) return HA_NOT_READY;
    const int w = static_cast<int>(number(1));
    if (f[0] == "hexoutfit" && f.size() >= 3) {
        std::string wears;
        if (!hexWears(a, w, wears)) return HA_NOT_READY;
        if (const int answer = a->SelectOutfit(w, f[2].c_str()); answer != HA_OK) return answer;
        return hexWears(a, w, wears) && wears == f[2] ? HA_OK : HA_NOT_READY;
    }
    if (f[0] == "hexcontrol" && f.size() >= 5)
        return hexOptionsRead(a, w) ? a->SetControl(w, f[2].c_str(), f[3].c_str(), static_cast<std::uint32_t>(number(4))) : HA_NOT_READY;
    return HA_INVALID;
}
std::vector<std::string> fieldsOf(const std::string& line) {
    std::vector<std::string> fields(1);
    for (const char c : line)
        if (c == '\t') fields.emplace_back();
        else fields.back() += c;
    return fields;
}

// Notes how something of Hex Appeal's was before the scene changes it, and how to put it back: `what` with `was` behind it
// is its line in the journal. An earlier session's scene that never put it back is why it is as it is now: what that one
// noted is how it was. And with a line of this session's for it already - the pack hid her outfit, and the toggle hides it
// over that - that line stays the only one: of two, a crash could have the later one put back last, and leave her undressed.
// On its thread, with the change made right after.
void hexRemember(Remembered& remembered, const std::string& what, const std::string& was) {
    std::string token;
    std::vector<std::string> fields;
    {
        const journal::Together together;
        const auto before = journal::takeOver(what);
        const auto line = before.empty() ? what + was : before;
        if (!before.empty() || !journal::holds(what)) token = remember(line);
        fields = fieldsOf(line);
    }
    std::lock_guard lock(remembered.lock);
    if (!token.empty()) remembered.tokens.push_back(token);
    remembered.steps.push_back([fields, token] {
        const int answer = hexPut(fields);
        if (answer == HA_OK) return journal::drop(token);
        LOG("Hex Appeal did not put back %s of %s (%d); it is asked again.", fields[0].c_str(), fields[1].c_str(), answer);
        journal::again(token);
    });
}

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

// Another mod's way first. True when one took it. `into`: where to keep how to undo it, when not with the scene's.
bool byHandler(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore,
               std::vector<std::function<void()>>* into = nullptr);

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
// runNow (the Outfit panel): nothing is put back. A part hidden there is held hidden until shown there again (the game shows
// a character's weapons again within a second by itself); shown there, F.A.P.S lets go of it and the game has it.
bool once = false;
// Parts FAPS hid itself, by character. Showing an outfit skips what is not showing, so as not to show what the game
// keeps hidden on purpose (empty slots, what Item Hider hides), but what FAPS hid it shows again.
std::mutex ownHiddenLock;
std::set<std::pair<std::uintptr_t, std::string>> ownHidden;

// ---- Parts held twice over: by a scene or the panel, by the full-gear toggle, and for the first-person view -----------
// The wardrobe keeps one hold a part, and whoever lets go first would put the part back for both. So what a scene's
// actions and the Outfit panel hold a part as is noted here, and so is what lies over that: what the first-person view
// hides of its own viewer (viewerHead, below) and what the full-gear toggle hides (hideGear, below). A part either of
// those hides stays hidden whatever a scene asks of it meanwhile, a scene letting go leaves it to them, and the last of
// them to let go hands it back to the scene as the scene wants it. Game thread only, as everything that holds or lets
// go is.
std::map<std::pair<std::uintptr_t, std::string>, bool> heldAs;  // by a scene or the panel: shown, or hidden
std::set<std::pair<std::uintptr_t, std::string>> viewerHides, gearHides;
bool outOfPicture(const std::pair<std::uintptr_t, std::string>& part) { return viewerHides.count(part) || gearHides.count(part); }
void noteOwn(std::uintptr_t actor, const std::string& part, bool hidden, bool wasShowing);
// Shown again in the Outfit panel, a part the toggle hides is left showing, though the toggle is still on.
void gearLetsBe(std::uintptr_t actor, const std::string& part);

bool holdPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr) {
    if (!wardrobe::hold(actor, part, visible && !outOfPicture({actor, part}), was)) return false;
    heldAs[{actor, part}] = visible;
    return true;
}
void releasePart(std::uintptr_t actor, const std::string& part) {
    heldAs.erase({actor, part});
    if (outOfPicture({actor, part})) return;
    wardrobe::release(actor, part);
    // Not F.A.P.S's doing any longer, should the game hide it later.
    noteOwn(actor, part, false, false);
}

// The Outfit panel's change to one part: hidden is held hidden; shown is let go of and shown.
bool panelPart(std::uintptr_t actor, const std::string& part, bool visible, bool* was = nullptr) {
    if (!visible) return holdPart(actor, part, false, was);
    gearLetsBe(actor, part);
    heldAs.erase({actor, part});
    return wardrobe::show(actor, part, was);
}

// A part just hidden (or shown) by FAPS; `wasShowing`: whether it showed before. Hiding what already hid adds nothing.
void noteOwn(std::uintptr_t actor, const std::string& part, bool hidden, bool wasShowing) {
    std::lock_guard lock(ownHiddenLock);
    if (!hidden) ownHidden.erase({actor, part});
    else if (wasShowing) ownHidden.insert({actor, part});
}
bool hidByUs(std::uintptr_t actor, const std::string& part) {
    std::lock_guard lock(ownHiddenLock);
    return ownHidden.count({actor, part}) != 0;
}
std::mutex customLock;
std::vector<Custom> custom;

// Hex Appeal's own words for its last refusal, for the log.
std::string hexError(const HA_WardrobeAPI* api) {
    char text[256]{};
    if (!api->GetLastError) return {};
    const int got = api->GetLastError(text, sizeof text);  // HA_LIMIT: cut to fit
    if (got != HA_OK && got != HA_LIMIT) return {};
    text[sizeof text - 1] = 0;
    return text;
}

void hexOutfit(int witch, std::string outfit, bool restore) {
    const auto remembered = hexUndo;
    later([=] {
        const auto* api = wardrobe();
        if (!api) return;
        if (restore) {
            // Changed only where it can be put back: Hex Appeal keeps the choice from one session to the next.
            const int from = witch < 0 ? 0 : witch, to = witch < 0 ? 6 : witch + 1;
            std::string before[6];
            for (int w = from; w < to; ++w)
                if (!hexWears(api, w, before[w])) return tellNotReady(*remembered);
            for (int w = from; w < to; ++w)
                if (remembered->first("outfit\t" + std::to_string(w))) hexRemember(*remembered, "hexoutfit\t" + std::to_string(w) + "\t", before[w]);
        }
        const auto chosen = outfit.empty() ? std::string("hexappeal/default") : outfit;
        const int result = api->SelectOutfit(witch, chosen.c_str());
        if (result != HA_OK) LOG("Hex Appeal did not change the outfit to %s (%d): %s", chosen.c_str(), result, hexError(api).c_str());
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
        if (restore && !hexOptionsRead(api, witch < 0 ? 0 : witch)) return tellNotReady(*remembered);
        for (int w = witch < 0 ? 0 : witch; w < (witch < 0 ? 6 : witch + 1); ++w) {
            auto outfit = named;
            if (outfit.empty() && !hexWears(api, w, outfit)) {
                tellNotReady(*remembered);
                continue;
            }
            HA_ControlValue before{};
            before.size = sizeof before;
            int result = restore ? api->GetControl(w, outfit.c_str(), control.c_str(), &before) : HA_OK;
            if (restore && result == HA_OK) {
                // One that is the same for all of them is one thing to put back, whoever it is asked of: noted for each in
                // turn, the second was noted as the first had just been set.
                const auto what = std::to_string(before.scope == HA_GLOBAL ? 0 : w) + "\t" + outfit + "\t" + control;
                if (remembered->first("control\t" + what)) hexRemember(*remembered, "hexcontrol\t" + what + "\t", std::to_string(before.value));
            }
            if (result == HA_OK) result = api->SetControl(w, outfit.c_str(), control.c_str(), number);
            if (result != HA_OK)
                LOG("Hex Appeal did not set %s to %u on %s (%d): %s", control.c_str(), static_cast<unsigned>(number), outfit.c_str(), result, hexError(api).c_str());
        }
    });
}

// `into`: where to keep how to undo it, when not with the scene's.
template<class Api> void hexHide(const Api* (*api)(), const char* which, int witch, bool hidden, bool restore, std::shared_ptr<Remembered> into = nullptr) {
    const auto remembered = into ? into : hexUndo;
    later([=] {
        const auto* a = api();
        if (!a) return;
        const auto notReady = [&] {
            remembered->refused = true;
            tellNotReady(*remembered);
        };
        if (restore) {
            const int from = witch < 0 ? 0 : witch, to = witch < 0 ? 6 : witch + 1;
            std::uint32_t before[6]{};
            for (int w = from; w < to; ++w) {
                HA_BaseUnderwearState state{};
                state.size = sizeof state;
                if (a->GetState(w, &state) != HA_OK) return notReady();
                before[w] = state.hidden;
            }
            for (int w = from; w < to; ++w)
                if (remembered->first(std::string("hidden\t") + which + "\t" + std::to_string(w)))
                    hexRemember(*remembered, std::string("hexhidden\t") + which + "\t" + std::to_string(w) + "\t", std::to_string(before[w]));
        }
        if (const int answer = a->SetHidden(witch, hidden ? 1u : 0u); answer == HA_NOT_READY) notReady();
        else if (answer != HA_OK)
            LOG("Hex Appeal did not %s the %s of %s (%d).", hidden ? "hide" : "show", which, witches[witch < 0 ? 6 : witch].c_str(), answer);
    });
}

// By the action that asks for it.
void hexHidden(const std::string& action, int witch, bool hidden, bool restore, std::shared_ptr<Remembered> into = nullptr) {
    if (action == "outfit.hide") hexHide(&visibility, "outfit", witch, hidden, restore, std::move(into));
    else hexHide(&underwear, "underwear", witch, hidden, restore, std::move(into));
}

std::mutex& undoMutex();
std::vector<std::function<void()>>& undoSteps();

// The parts a scene's actions hold and put back when it ends, each once however often its action runs: a pack that goes
// round hides the same parts every round, and neither the put-back journal's file nor the list to undo grows by it. Game
// thread only.
struct KeptPart {
    std::string token, line;
    bool back = false;    // put back showing
    bool hidden = false;  // it was hidden, and has been since, when the scene had it shown
};
std::map<std::pair<std::uintptr_t, std::string>, KeptPart> keptParts;

// Its line in the put-back journal, for a game that ends in the middle of the scene. A part the game has put away for now
// - a weapon sheathed, a lantern docked - has none meanwhile: started again, the game has it where it belongs by itself,
// and a line to hide it would take that off. Only what the scene shows that was hidden all along goes back hidden so.
void keepLine(const std::pair<std::uintptr_t, std::string>& where, KeptPart& kept) {
    const auto held = heldAs.find(where);
    const bool shows = held != heldAs.end() && held->second;
    const auto line = kept.back || (shows && kept.hidden) ? partUndo(where.first, where.second, kept.back) : std::string();
    if (line == kept.line) return;
    kept.line = line;
    if (line.empty()) {
        journal::drop(kept.token);
        kept.token.clear();
    } else if (kept.token.empty()) kept.token = remember(line);
    else journal::keep(kept.token, line);
}

void keepPart(std::uintptr_t actor, const std::string& part, bool was) {
    // What the game last asked for it is what goes back, here as in the wardrobe. (Let go of in the Outfit panel meanwhile
    // and held anew, what it was then.)
    wardrobe::goesBackTo(actor, part, was);
    const auto [it, fresh] = keptParts.try_emplace({actor, part});
    auto& kept = it->second;
    kept.back = was;
    kept.hidden = !was && (fresh || kept.hidden);
    keepLine(it->first, kept);
    if (!fresh) return;
    std::lock_guard lock(undoMutex());
    undoSteps().push_back([actor, part] {
        releasePart(actor, part);
        const auto found = keptParts.find({actor, part});
        if (found == keptParts.end()) return;
        journal::drop(found->second.token);
        keptParts.erase(found);
    });
}

// An outfit action as a pack's timeline asked it.
struct Wish {
    std::string id, value, extra;
    bool restore = false;
};
// What another mod has last done of the scene's outfit actions, by character and action, for the full-gear toggle. Game
// thread only.
std::map<std::pair<std::uintptr_t, std::string>, Wish> doneByMods;
// What of the scene's a mod is to be asked to undo already, so that a pack going round has it asked once when the scene
// ends, not once for every round. Game thread only.
std::set<std::tuple<Handler, void*, std::uintptr_t, std::string, std::string, std::string>> handlerUndoes;

bool byHandler(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore,
               std::vector<std::function<void()>>* into) {
    std::vector<HandlerEntry> all;
    {
        std::lock_guard lock(handlerLock);
        for (const auto& h : handlers) if (h.action == id) all.push_back(h);
    }
    for (const auto& h : all) {
        if (!callHandler(h.handler, h.user, actor, id.c_str(), value.c_str(), extra.c_str(), 0)) continue;
        if (once) doneByMods.erase({actor, id});
        else if (!into) doneByMods[{actor, id}] = {id, value, extra, restore};
        if (restore) {
            auto step = [h, actor, id, value, extra] {
                callHandler(h.handler, h.user, actorAlive(actor) ? actor : 0, id.c_str(), value.c_str(), extra.c_str(), 1);
            };
            if (into) into->push_back(std::move(step));
            else if (handlerUndoes.insert({h.handler, h.user, actor, id, value, extra}).second) {
                std::lock_guard lock(undoMutex());
                undoSteps().push_back(std::move(step));
            }
        }
        return true;
    }
    return false;
}

void ownParts(std::uintptr_t actor, std::initializer_list<wardrobe::Group> groups, bool hidden, bool restore, bool keep) {
    int changed = 0;
    for (const auto& part : wardrobe::parts(actor)) {
        if (std::find(groups.begin(), groups.end(), part.group) == groups.end()) continue;
        // Showing an outfit shows what it is made of, not what the game keeps hidden on purpose (empty slots) - but
        // what FAPS hid, it shows again.
        if (!hidden && !part.visible && !hidByUs(actor, part.name)) continue;
        // Nor what the game has put away itself meanwhile, a weapon sheathed or a lantern docked. The panel lets go of
        // it, and the game has it as it wants it. A scene leaves alone what only the full-gear toggle or the first-person
        // view hides: neither being there it would not have shown it, and held as shown it would come out once they go.
        if (bool back = true; !hidden && !part.visible && wardrobe::goesBackTo(actor, part.name, back) && !back) {
            const std::pair<std::uintptr_t, std::string> key{actor, part.name};
            if (once) {
                ++changed;
                gearLetsBe(actor, part.name);
                if (outOfPicture(key)) heldAs.erase(key);
                else releasePart(actor, part.name);
                continue;
            }
            if (outOfPicture(key) && !heldAs.count(key)) continue;
        }
        if (once) {
            if (panelPart(actor, part.name, !hidden)) {
                ++changed;
                noteOwn(actor, part.name, hidden, part.visible);
            }
            continue;
        }
        if (!keep) {
            if (showPart(actor, part.name, !hidden)) {
                ++changed;
                noteOwn(actor, part.name, hidden, part.visible);
            }
            continue;
        }
        bool was = false;
        if (!holdPart(actor, part.name, !hidden, &was)) continue;
        ++changed;
        noteOwn(actor, part.name, hidden, part.visible);
        if (restore) keepPart(actor, part.name, was);
    }
    if (!changed) {
        // Once a character: a looping stage runs its actions again every turn.
        static std::set<std::pair<std::uintptr_t, bool>> told;
        if (told.insert({actor, hidden}).second) LOG("No parts of that kind were found to %s.", hidden ? "hide" : "show");
    }
}

void callCustom(Callback callback, void* user, std::uintptr_t actor, const char* value, const char* extra, int undoing) {
    __try {
        callback(user, reinterpret_cast<void*>(actor), value, extra, undoing);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// ---- The first-person view's own head (viewerHead) ---------------------------------------------------------------------

struct ViewerWish {
    std::uintptr_t actor = 0;
    bool headgear = false, head = false;
    unsigned long long at = 0;  // when it was last asked for
};
std::mutex viewerLock;
ViewerWish viewerWish;  // viewerLock: what the view last asked for, from any thread
unsigned long long (*viewerClock)() = nullptr;
unsigned long long viewerTime() { return viewerClock ? viewerClock() : GetTickCount64(); }
// How long a wish stands without being asked for again, and how often the viewer's parts are looked through: a part
// can come to show after the view began (the scene dresses them again, the game redraws them), milliseconds.
constexpr unsigned long long viewerLapse = 2000, viewerLook = 500;

// Game thread, as all below: what is in effect now, each part hidden for it with its entry in the put-back journal,
// and when the parts are next looked through.
struct ViewerPart {
    std::string name, token;
};
ViewerWish viewerNow;
std::vector<ViewerPart> viewerParts;
unsigned long long viewerLookAt = 0;

void viewerPutBack() {
    for (const auto& part : viewerParts) {
        const std::pair<std::uintptr_t, std::string> key{viewerNow.actor, part.name};
        viewerHides.erase(key);
        const auto held = heldAs.find(key);
        if (gearHides.count(key)) {
            // The full-gear toggle hides it too, and goes on doing so.
        } else if (held != heldAs.end()) {
            // A scene or the panel holds it too: theirs again, as they want it now.
            if (actorAlive(viewerNow.actor)) wardrobe::hold(viewerNow.actor, part.name, held->second);
            if (held->second) noteOwn(viewerNow.actor, part.name, false, true);
        } else {
            // Nobody else's: as it was before the view hid it.
            wardrobe::release(viewerNow.actor, part.name);
            noteOwn(viewerNow.actor, part.name, false, true);
        }
        journal::drop(part.token);
    }
    if (!viewerParts.empty()) LOG("First person: the viewer has %zu part%s back.", viewerParts.size(), viewerParts.size() == 1 ? "" : "s");
    viewerParts.clear();
}

void viewerTick() {
    const auto now = viewerTime();
    ViewerWish wish;
    {
        std::lock_guard held(viewerLock);
        // Nobody has asked for two seconds: the view has gone, however it went.
        if (viewerWish.actor && now - viewerWish.at > viewerLapse) viewerWish = {};
        wish = viewerWish;
    }
    if (!wish.headgear && !wish.head) wish.actor = 0;
    if (!wish.actor) wish.headgear = wish.head = false;
    if (wish.actor != viewerNow.actor || wish.headgear != viewerNow.headgear || wish.head != viewerNow.head) {
        // Another viewer, or other parts of this one: everything back first, then what is asked for now.
        viewerPutBack();
        viewerNow = wish;
        viewerLookAt = 0;
    }
    if (!viewerNow.actor || now < viewerLookAt) return;
    viewerLookAt = now + viewerLook;
    // Hex Appeal's witches wear its outfits, which are not the game's parts to hide one by one.
    if (!actorAlive(viewerNow.actor) || (witchOfActor(viewerNow.actor) >= 0 && hexAppeal())) return;
    std::string hidden;
    for (const auto& part : wardrobe::parts(viewerNow.actor)) {
        if (!part.visible) continue;
        const bool worn = part.group != wardrobe::Group::body && part.group != wardrobe::Group::underwear && part.group != wardrobe::Group::gear;
        const bool wanted = (viewerNow.headgear && worn && isHeadgear(part.name)) || (viewerNow.head && part.group == wardrobe::Group::body && isHeadPart(part.name));
        const std::pair<std::uintptr_t, std::string> key{viewerNow.actor, part.name};
        // One the view hid already and something has shown since (the Outfit panel) is left showing.
        if (!wanted || viewerHides.count(key)) continue;
        bool was = true;
        if (!wardrobe::hold(viewerNow.actor, part.name, false, &was)) continue;
        viewerHides.insert(key);
        // Hidden by F.A.P.S while it showed: a scene that shows the outfit again shows it too.
        noteOwn(viewerNow.actor, part.name, true, true);
        viewerParts.push_back({part.name, remember(partUndo(viewerNow.actor, part.name, was))});
        hidden += (hidden.empty() ? "" : ", ") + part.name;
    }
    if (!hidden.empty()) LOG("First person: hidden on the viewer while the view is theirs: %s.", hidden.c_str());
}

// ---- The full-gear toggle (hideGear) ----------------------------------------------------------------------------------
// Everything someone wears and carries, hidden for as long as the scene has it so. It runs the three outfit actions
// there have always been, each under its own name, so another mod's way of doing them and Hex Appeal's are used as ever;
// what neither takes, and the parts in no group of their own, F.A.P.S holds hidden itself. It lies over what the pack's
// timeline does to the same clothes: that is kept as the pack wants it, and seen once the toggle is off.

struct GearAction {
    const char* id;
    wardrobe::Group group;
};
constexpr GearAction gearActions[]{{"outfit.hide", wardrobe::Group::outfit}, {"outfit.underwear", wardrobe::Group::underwear}, {"outfit.gear", wardrobe::Group::gear}};

struct Gear {
    // An outfit action another mod or Hex Appeal did for the toggle, by its name, and how to undo it.
    struct Asked {
        std::vector<std::function<void()>> steps;  // the mod's
        std::shared_ptr<Remembered> hex;           // Hex Appeal's, learnt on its thread
        bool theirs = false;                       // asked anew in the Outfit panel since: no longer the toggle's to undo
    };
    struct Part {
        std::string token;   // its line in the put-back journal
        bool back = false;   // put back showing
    };
    std::map<std::string, Asked> asked;
    std::map<std::string, Wish> wishes;  // what the pack has asked of those since, for when the toggle goes off
    std::map<std::string, Part> parts;   // F.A.P.S's own
    std::set<std::string> letBe;         // shown again in the Outfit panel
    unsigned long long lookAt = 0;
};
std::map<std::uintptr_t, Gear> gears;  // game thread only

void gearLetsBe(std::uintptr_t actor, const std::string& part) {
    const auto found = gears.find(actor);
    if (found == gears.end()) return;
    auto& gear = found->second;
    gear.letBe.insert(part);
    gearHides.erase({actor, part});
    const auto kept = gear.parts.find(part);
    if (kept == gear.parts.end()) return;
    journal::drop(kept->second.token);
    gear.parts.erase(kept);
}

// An outfit action for someone whose gear the toggle has, which another mod or Hex Appeal did for it. True when that is
// all for now: the pack's wish, kept for when the toggle goes off.
bool gearKeeps(const std::string& action, std::uintptr_t actor, const Wish& wish, bool hexOnly = false) {
    const auto found = gears.find(actor);
    if (found == gears.end()) return false;
    const auto asked = found->second.asked.find(action);
    if (asked == found->second.asked.end() || asked->second.theirs || (hexOnly && !asked->second.hex)) return false;
    if (!once) {
        found->second.wishes[action] = wish;
        return true;
    }
    // The Outfit panel, or another mod outside the scene: from here on it is as they ask now.
    asked->second.theirs = true;
    asked->second.steps.clear();
    // (For both characters who are the same witch.)
    if (asked->second.hex)
        for (auto& [who, gear] : gears)
            if (const auto same = gear.asked.find(action); same != gear.asked.end() && same->second.hex == asked->second.hex) {
                same->second.theirs = true;
                gear.wishes.erase(action);
            }
    if (const auto hex = asked->second.hex)
        later([hex] {
            std::lock_guard lock(hex->lock);
            hex->steps.clear();
            for (const auto& token : hex->tokens) journal::drop(token);
            hex->tokens.clear();
        });
    found->second.wishes.erase(action);
    return false;
}

// Another character in the toggle who is the same witch: she is hidden once and put back once, when the last of them is
// let go. A memory each, and the second would remember the first one's hiding as how she was before.
Gear::Asked* sameWitch(const std::string& action, int witch, std::uintptr_t but) {
    for (auto& [actor, gear] : gears) {
        if (actor == but || witchOfActor(actor) != witch) continue;
        const auto asked = gear.asked.find(action);
        if (asked != gear.asked.end() && asked->second.hex) return &asked->second;
    }
    return nullptr;
}

// The three actions, asked of whoever else does them.
void gearAsks(std::uintptr_t actor, Gear& gear) {
    const int witch = witchOfActor(actor);
    const auto hexAsks = [&](const std::string& id, Gear::Asked& asked) {
        if (const auto* twin = sameWitch(id, witch, actor)) {
            asked.hex = twin->hex;
            asked.theirs = twin->theirs;
            return;
        }
        asked.hex = std::make_shared<Remembered>();
        hexHidden(id, witch, true, true, asked.hex);
    };
    for (const auto& action : gearActions) {
        const std::string id = action.id;
        Gear::Asked asked;
        const auto done = doneByMods.find({actor, id});
        // Hidden by a mod already, for the pack: asked again, it might take that for how things were before.
        if (done != doneByMods.end() && yes(done->second.value)) {
            gear.asked.emplace(id, std::move(asked));
            continue;
        }
        if (byHandler(id, actor, "1", {}, true, &asked.steps)) {
            if (done != doneByMods.end()) gear.wishes[id] = done->second;
        } else if (id == "outfit.hide" && witch >= 0 && visibility()) {
            hexAsks(id, asked);
        } else if (id == "outfit.underwear" && witch >= 0 && underwear()) {
            hexAsks(id, asked);
        } else continue;
        gear.asked.emplace(id, std::move(asked));
    }
}

// F.A.P.S's own parts, looked through as often as the viewer's: the game can dress them again, or draw something new.
// Those hidden already are held too, so a weapon the game goes to draw meanwhile stays out of the picture; letting go,
// each goes back to what the game last asked for it.
void gearLooks(std::uintptr_t actor, Gear& gear) {
    const auto now = viewerTime();
    if (now < gear.lookAt || !actorAlive(actor)) return;
    gear.lookAt = now + viewerLook;
    // Hex Appeal takes no change until half a minute after the world is up: a witch undressed before that is asked for
    // again until it does, or she would stay dressed for as long as the toggle is on.
    for (auto& [action, asked] : gear.asked)
        if (asked.hex && !asked.theirs && asked.hex->refused.exchange(false)) hexHidden(action, witchOfActor(actor), true, true, asked.hex);
    const auto own = [&](wardrobe::Group group) {
        if (group == wardrobe::Group::other) return true;
        for (const auto& action : gearActions)
            if (action.group == group) return gear.asked.count(action.id) == 0;
        return false;  // never the body
    };
    for (const auto& part : wardrobe::parts(actor)) {
        if (!own(part.group) || gear.letBe.count(part.name)) continue;
        const std::pair<std::uintptr_t, std::string> key{actor, part.name};
        const bool known = gearHides.count(key) != 0;
        bool back = false;
        const bool held = wardrobe::goesBackTo(actor, part.name, back);
        if (!known || !held) {
            if (!wardrobe::hold(actor, part.name, false)) continue;
            // Held anew, its first hold having gone with its character: hidden then by the toggle, it goes back to what
            // it went back to before.
            if (const auto kept = gear.parts.find(part.name); known && !held && kept != gear.parts.end()) wardrobe::givesBack(actor, part.name, kept->second.back);
            if (!held) wardrobe::goesBackTo(actor, part.name, back);
        }
        auto& kept = gear.parts[part.name];
        if (!known) {
            gearHides.insert(key);
            noteOwn(actor, part.name, true, part.visible);
        }
        kept.back = back;
        // In the journal while there is something to put back that a scene's own line does not already say.
        const bool line = kept.back && !heldAs.count(key);
        if (line && kept.token.empty()) kept.token = remember(partUndo(actor, part.name, true));
        else if (!line && !kept.token.empty()) {
            journal::drop(kept.token);
            kept.token.clear();
        }
    }
}

// Off again for one character. `over`: the scene is too, so what the pack wanted meanwhile goes with it.
void gearBack(std::uintptr_t actor, Gear& gear, bool over) {
    const bool here = actorAlive(actor);
    for (const auto& [name, kept] : gear.parts) {
        const std::pair<std::uintptr_t, std::string> key{actor, name};
        gearHides.erase(key);
        const auto held = heldAs.find(key);
        if (viewerHides.count(key)) {
            // The viewer's own, while the view is theirs.
        } else if (held != heldAs.end()) {
            // A scene or the panel holds it too: theirs again, as they want it now.
            if (here) wardrobe::hold(actor, name, held->second);
            if (held->second) noteOwn(actor, name, false, true);
        } else {
            wardrobe::release(actor, name);
            noteOwn(actor, name, false, true);
        }
        journal::drop(kept.token);
    }
    for (auto& [id, asked] : gear.asked) {
        const auto wish = gear.wishes.find(id);
        // Another in the toggle is the same witch: she stays hidden for them, and what the pack wants of her waits on.
        if (asked.hex && std::any_of(gears.begin(), gears.end(), [&, &name = id, &hex = asked.hex](auto& other) {
                const auto same = other.second.asked.find(name);
                if (same == other.second.asked.end() || same->second.hex != hex) return false;
                if (wish != gear.wishes.end()) other.second.wishes[name] = wish->second;
                return true;
            })) continue;
        const bool wanted = !over && wish != gear.wishes.end();
        if (wanted && wish->second.restore && yes(wish->second.value)) {
            // The pack wants it hidden as well by now: it stays so, and goes back with the scene's own changes.
            if (!asked.steps.empty()) {
                std::lock_guard lock(undoMutex());
                for (auto& step : asked.steps) undoSteps().push_back(std::move(step));
            }
            if (!asked.hex) doneByMods[{actor, id}] = wish->second;
            else
                later([from = asked.hex, to = hexUndo] {
                    std::scoped_lock both(from->lock, to->lock);
                    for (auto& step : from->steps) to->steps.push_back(std::move(step));
                    from->steps.clear();
                    to->seen.insert(from->seen.begin(), from->seen.end());
                });
            continue;
        }
        for (auto it = asked.steps.rbegin(); it != asked.steps.rend(); ++it) {
            try { (*it)(); } catch (...) { }
        }
        if (asked.hex)
            later([hex = asked.hex] {
                std::vector<std::function<void()>> steps;
                {
                    std::lock_guard lock(hex->lock);
                    steps.swap(hex->steps);
                }
                for (auto it = steps.rbegin(); it != steps.rend(); ++it) (*it)();
            });
        // (Someone who has left the world is nobody to hand to a mod.)
        if (wanted && here) run(wish->second.id, actor, wish->second.value, wish->second.extra, wish->second.restore);
    }
}

// Hex Appeal's own hide actions, by witch: for one whose gear the toggle has, the pack's wish waits.
void hexHides(const char* action, const std::string& id, int witch, const std::string& value, bool restore) {
    const auto hide = [&](int which) { hexHidden(action, which, yes(value), restore); };
    std::set<int> waiting;
    for (const auto& [actor, gear] : gears) {
        const int which = witchOfActor(actor);
        if (which >= 0 && (witch < 0 || which == witch) && gearKeeps(action, actor, {id, value, std::to_string(which), restore}, true)) waiting.insert(which);
    }
    if (waiting.empty()) return hide(witch);
    for (int which = 0; witch < 0 && which < 6; ++which)
        if (!waiting.count(which)) hide(which);
}

// ---- Kept true to the game ---------------------------------------------------------------------------------------------
// Twice a second. What F.A.P.S hid of someone who has left the world is forgotten, and so is what it hid of someone whose
// place in memory another has taken: "show the outfit" would show the newcomer what the game keeps hidden on purpose.
// And the journal's lines for the scene's own parts follow what the game last asked for them.
void keepTrue() {
    static unsigned long long lookAt = 0;
    const auto now = viewerTime();
    if (now < lookAt && lookAt - now <= viewerLook) return;
    lookAt = now + viewerLook;
    struct Seen {
        std::uint32_t key = 0;
        unsigned long long goneAt = 0;
    };
    static std::map<std::uintptr_t, Seen> seen;
    std::set<std::uintptr_t> actors;
    for (const auto& [part, visible] : heldAs) actors.insert(part.first);
    {
        std::lock_guard lock(ownHiddenLock);
        for (const auto& part : ownHidden) actors.insert(part.first);
    }
    for (auto it = seen.begin(); it != seen.end();) it = actors.count(it->first) ? std::next(it) : seen.erase(it);
    for (const auto actor : actors) {
        auto& who = seen[actor];
        const bool here = actorAlive(actor);
        const auto key = here ? characterKey(actor) : 0;
        if (here && (!key || !who.key || who.key == key)) {
            who = {key ? key : who.key, 0};
            continue;
        }
        if (!who.goneAt) who.goneAt = now;
        // The game can lose someone for a moment, as the scene allows for too.
        if (!here && now - who.goneAt < 3000) continue;
        for (auto it = heldAs.lower_bound({actor, {}}); it != heldAs.end() && it->first.first == actor;) it = heldAs.erase(it);
        std::lock_guard lock(ownHiddenLock);
        for (auto it = ownHidden.lower_bound({actor, {}}); it != ownHidden.end() && it->first == actor;) it = ownHidden.erase(it);
    }
    for (auto& [where, kept] : keptParts) {
        bool back = false;
        if (!wardrobe::goesBackTo(where.first, where.second, back) || back == kept.back) continue;
        kept.back = back;
        kept.hidden = kept.hidden && !back;
        keepLine(where, kept);
    }
}

}

std::vector<Info> list() {
    const auto* a = addresses();
    const bool parts = a && a->partSet;
    const std::string noParts = TR_MARK("Not available on this game version."), noHex = TR_MARK("Hex Appeal is not installed.");
    const bool names = parts && a->internTable;
    const std::string routed = TR_MARK("Done by another mod that offers it, by Hex Appeal for its witches, or by FAPS itself.");
    std::vector<Info> result{
        {"outfit.hide", TR_MARK("Hide the outfit"), TR_MARK("Outfit"), TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), "", "", {}, names, names ? routed : noParts},
        {"outfit.underwear", TR_MARK("Hide underwear"), TR_MARK("Outfit"), TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), "", "", {}, names, names ? routed : noParts},
        {"outfit.gear", TR_MARK("Hide weapons and gear"), TR_MARK("Outfit"), TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), "", "", {}, names, names ? "" : noParts},
        {"outfit.all", TR_MARK("Hide everything worn"), TR_MARK("Outfit"), TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), "", "", {}, names,
         names ? TR_MARK("The three above in turn, and whatever is in no group of its own. Never the body.") : noParts},
        {"outfit.wear", TR_MARK("Wear an outfit"), TR_MARK("Outfit"), TR_MARK("Outfit"), TR_MARK("The outfit's id, such as author/dress"), "", "", {}, true,
         TR_MARK("Needs a mod that offers outfits: Hex Appeal for its witches, or another through the FAPS SDK.")},
        {"part.hide", TR_MARK("Hide an outfit part"), TR_MARK("Outfit"), TR_MARK("Part"), TR_MARK("The game's part name, such as Cloak, Helm or Underwear"), "", "", {}, parts, parts ? "" : noParts},
        {"part.show", TR_MARK("Show an outfit part"), TR_MARK("Outfit"), TR_MARK("Part"), TR_MARK("The game's part name"), "", "", {}, parts, parts ? "" : noParts},
        // Translators: "Who" stands before a list of names: which of the witches it changes.
        {"hexappeal.outfit", TR_MARK("Change outfit"), "Hex Appeal", TR_MARK("Outfit"), TR_MARK("The outfit's id, such as author/dress; empty for the default"), TR_MARK("Who"), "", witches, wardrobe() != nullptr, wardrobe() ? "" : noHex},
        {"hexappeal.option", TR_MARK("Change an outfit option"), "Hex Appeal", TR_MARK("Option"), TR_MARK("option=number, or outfit|option=number"), TR_MARK("Who"), "", witches, wardrobe() != nullptr, wardrobe() ? "" : noHex},
        {"hexappeal.hide_outfit", TR_MARK("Hide the outfit"), "Hex Appeal", TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), TR_MARK("Who"), "", witches, visibility() != nullptr, visibility() ? "" : noHex},
        {"hexappeal.hide_underwear", TR_MARK("Hide underwear"), "Hex Appeal", TR_MARK("Hidden"), TR_MARK("1 to hide, 0 to show"), TR_MARK("Who"), "", witches, underwear() != nullptr, underwear() ? "" : noHex},
        {"camera.shot", TR_MARK("Cut to a camera shot"), TR_MARK("Camera"), TR_MARK("Shot"), TR_MARK("The shot's name, or its number from 1"), TR_MARK("Seconds"),
         TR_MARK("How long it shows; empty for the shot's own length"), {}, true, ""},
        {"camera.free", TR_MARK("Give the camera back"), TR_MARK("Camera"), "", "", "", "", {}, true, ""},
    };
    std::lock_guard lock(customLock);
    for (const auto& c : custom) result.push_back({c.id, c.label, c.group.empty() ? TR_MARK("Other mods") : c.group, c.valueLabel, "", TR_MARK("Extra"), "", {}, true, ""});
    return result;
}

void run(const std::string& id, std::uintptr_t actor, const std::string& value, const std::string& extra, bool restore) {
    if (id == "outfit.all") {
        // The three in turn, each under its own name, so whoever does them hears what they always have.
        for (const auto& action : gearActions) run(action.id, actor, value, {}, restore);
        return ownParts(actor, {wardrobe::Group::other}, yes(value), restore);
    }
    const bool generic = id.rfind("outfit.", 0) == 0 || id.rfind("part.", 0) == 0;
    if (generic && !gears.empty() && gearKeeps(id, actor, {id, value, extra, restore})) return;
    if (generic && byHandler(id, actor, value, extra, restore)) return;
    if (id == "part.hide" || id == "part.show") {
        const bool visible = id == "part.show";
        bool was = false;
        if (once) {
            if (!panelPart(actor, value, visible, &was))
                LOG("The outfit part %s could not be %s: %s.", value.c_str(), visible ? "shown" : "hidden", partTrouble(actor, value, visible).c_str());
            else noteOwn(actor, value, !visible, was);
            return;
        }
        if (!holdPart(actor, value, visible, &was)) {
            LOG("The outfit part %s could not be %s: %s.", value.c_str(), visible ? "shown" : "hidden", partTrouble(actor, value, visible).c_str());
            return;
        }
        noteOwn(actor, value, !visible, was);
        if (restore) return keepPart(actor, value, was);
        std::lock_guard lock(undoLock);
        undo.push_back([actor, value, visible] {
            // Kept as the scene left it.
            bool ignored = false;
            showPart(actor, value, visible, &ignored);
        });
        return;
    }
    if (generic) {
        const int witch = witchOfActor(actor);
        const bool hidden = yes(value);
        {
            // Once a character and action: who does the work, for anyone checking another mod's hand-over.
            static std::mutex saidLock;
            static std::set<std::pair<std::uintptr_t, std::string>> said;
            std::lock_guard lock(saidLock);
            if (said.insert({actor, id}).second)
                DEV_LOG("[outfit] %s for character %u: %s.", id.c_str(), static_cast<unsigned>(characterKey(actor)),
                    witch < 0 ? "FAPS's own parts (not one of Hex Appeal's witches)"
                    : hexAppeal() ? "Hex Appeal, for its witch" : "FAPS's own parts (Hex Appeal is not loaded)");
        }
        if (id == "outfit.hide") {
            if (witch >= 0 && visibility()) return hexHide(&visibility, "outfit", witch, hidden, restore);
            return ownParts(actor, {wardrobe::Group::outfit}, hidden, restore);
        }
        if (id == "outfit.underwear") {
            if (witch >= 0 && underwear()) return hexHide(&underwear, "underwear", witch, hidden, restore);
            return ownParts(actor, {wardrobe::Group::underwear}, hidden, restore);
        }
        if (id == "outfit.gear") return ownParts(actor, {wardrobe::Group::gear}, hidden, restore);
        if (id == "outfit.wear") {
            if (witch >= 0 && wardrobe()) return hexOutfit(witch, value, restore);
            LOG("No loaded mod changes outfits for this character, so \"%s\" was not worn.", value.c_str());
            return;
        }
    }
    // The camera: a cut to one of the pack's placed shots, or back to whatever the timeline and the user have.
    if (id == "camera.shot") {
        const float seconds = static_cast<float>(std::atof(extra.c_str()));
        if (!director::cut(value, seconds)) LOG("The pack has no camera shot \"%s\".", value.c_str());
        return;
    }
    if (id == "camera.free") return director::release(.6f);
    const int witch = witchOf(extra);
    if (id == "hexappeal.outfit") return hexOutfit(witch, value, restore);
    if (id == "hexappeal.option") return hexControl(witch, value, restore);
    if (id == "hexappeal.hide_outfit") return hexHides("outfit.hide", id, witch, value, restore);
    if (id == "hexappeal.hide_underwear") return hexHides("outfit.underwear", id, witch, value, restore);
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

void hideGear(const std::vector<std::uintptr_t>& actors) {
    if (gears.empty() && actors.empty()) return;
    const journal::Together together;
    bool back = false;
    for (auto it = gears.begin(); it != gears.end();) {
        if (std::find(actors.begin(), actors.end(), it->first) != actors.end()) {
            ++it;
            continue;
        }
        auto gone = gears.extract(it++);
        gearBack(gone.key(), gone.mapped(), false);
        back = true;
    }
    for (const auto actor : actors) {
        if (!actor || (!gears.count(actor) && !actorAlive(actor))) continue;
        const auto [it, fresh] = gears.try_emplace(actor);
        if (fresh) gearAsks(actor, it->second);
        gearLooks(actor, it->second);
    }
    // Whoever's eyes the view is through keeps their own headgear out of it without a frame of it between.
    if (back) {
        viewerLookAt = 0;
        viewerTick();
    }
}

void undoAll() {
    // The full-gear toggle belongs to the scene, and lies over the rest of what it changed: it goes first.
    if (!gears.empty()) {
        const journal::Together together;
        auto all = std::move(gears);
        gears.clear();
        for (auto& [actor, gear] : all) gearBack(actor, gear, true);
        viewerLookAt = 0;
    }
    doneByMods.clear();
    handlerUndoes.clear();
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

void tick() {
    wardrobe::tick();
    journal::tick();
    keepTrue();
    viewerTick();
}

void viewerHead(std::uintptr_t actor, bool headgear, bool head) {
    const auto now = viewerTime();
    std::lock_guard held(viewerLock);
    viewerWish = {actor, headgear, head, now};
}

void setViewerClockForTests(unsigned long long (*clock)()) { viewerClock = clock; }

namespace {
std::string lowered(std::string name) {
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}
}

bool isHeadgear(const std::string& part) {
    const auto name = lowered(part);
    for (const auto* start : {"headwear", "headgear", "headband", "headdress"})
        if (name.rfind(start, 0) == 0) return true;
    // Anywhere in the name, as the wardrobe sorts its groups: Helm, IronHelmet, Mask, Hood, Glasses.
    for (const auto* word : {"helm", "mask", "hood", "glass"})
        if (name.find(word) != std::string::npos) return true;
    // "hat" is in too many other words (what, chatelaine): only where a word starts with it, and never a hatchet.
    for (auto at = name.find("hat"); at != std::string::npos; at = name.find("hat", at + 1)) {
        const bool starts = at == 0 || !std::isalpha(static_cast<unsigned char>(part[at - 1])) ||
                            (std::isupper(static_cast<unsigned char>(part[at])) && std::islower(static_cast<unsigned char>(part[at - 1])));
        if (starts && name.compare(at, 5, "hatch") != 0) return true;
    }
    return false;
}

bool isHeadPart(const std::string& part) {
    const auto name = lowered(part);
    if (isHeadgear(part)) return false;
    for (const auto* start : {"head", "hair", "face", "eye", "brow", "lash", "beard", "tooth", "teeth", "tongue", "mouth"})
        if (name.rfind(start, 0) == 0) return true;
    return false;
}

bool putBack(const std::vector<std::string>& f, bool late) {
    if (f.empty()) return true;
    const auto number = [&](std::size_t i) { return i < f.size() ? std::strtoul(f[i].c_str(), nullptr, 10) : 0ul; };
    if (f[0] == "part" && f.size() >= 4) {
        const auto actor = actorWithKey(static_cast<std::uint32_t>(number(1)));
        return actor && showPart(actor, f[2], f[3] == "1");
    }
    // Whether Hex Appeal has done it, only Hex Appeal can say. It takes no change until its wardrobe is ready, half a minute
    // after the world is up: asked before that and taken for done, a witch stayed undressed for good, as it keeps her
    // hidden from one session to the next. Without it nothing can be done, and nothing shows either: the line waits.
    if ((f[0] == "hexoutfit" && f.size() >= 3) || (f[0] == "hexcontrol" && f.size() >= 5) || (f[0] == "hexhidden" && f.size() >= 4)) {
        if (!hexAppeal()) return false;
        std::string line = f[0];
        for (std::size_t i = 1; i < f.size(); ++i) line += "\t" + f[i];
        static std::mutex askedLock;
        static std::set<std::string> asked;  // not answered yet
        {
            std::lock_guard lock(askedLock);
            if (!asked.insert(line).second) return false;
        }
        later([f, line, late] {
            // A scene may have changed the same thing meanwhile and have its line now (hexRemember): it is not to be put
            // back in the middle of that.
            if (journal::owes(line)) {
                const int answer = hexPut(f);
                // Her clothes are never given up on.
                const bool clothes = f[0] == "hexhidden" && f[3] == "0" && answer != HA_INVALID && answer != HA_NOT_FOUND;
                const bool never = late && answer != HA_OK && answer != HA_NOT_READY && !clothes;
                if (answer == HA_OK) LOG("Put back what a scene had changed with Hex Appeal: %s.", line.c_str());
                else if (never) LOG("Hex Appeal cannot put back what a scene had changed (%d): %s. It stays as it is.", answer, line.c_str());
                if (answer == HA_OK || never) journal::settled(line);
            }
            std::lock_guard lock(askedLock);
            asked.erase(line);
        });
        return false;
    }
    return true;  // Nothing this version knows how to put back.
}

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
