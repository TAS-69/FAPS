#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "hud.h"

#include "addresses.h"
#include "outsiders.h"
#include "../core/lang.h"
#include "routes.h"
#include "../overlay/core/log.h"

#include <atomic>
#include <mutex>

extern "C" {
extern void* FapsHudNext;
extern volatile unsigned char FapsHideHud;
void FapsHudEntry();
}

namespace faps::hud {
namespace {

enum class State { untried, installed, unavailable };
std::atomic<State> state{State::untried};
std::mutex lock;
std::string why;            // lock: what made it unavailable
bool chained = false;       // lock: routed after another mod's route
int tries = 0;              // lock
std::uint64_t retryAt = 0;  // lock

void giveUp(std::string reason) {
    why = std::move(reason);
    state.store(State::unavailable);
    LOG("The game's HUD can't be hidden here (%s), so it stays on screen while the free camera has the view.", why.c_str());
}

// With the lock held.
void install() {
    const auto* a = addresses();
    if (!a) return;  // not known yet: asked again next time
    if (!a->renderHud || !a->hudSite) {
        // Translators: after "unavailable:". The HUD pass is the game's code that draws its HUD.
        giveUp(TR_MARK("this game version's HUD pass wasn't found"));
        return;
    }
    Route r{a->base + a->hudSite, reinterpret_cast<void*>(&FapsHudEntry), &FapsHudNext};
    std::string detail;
    bool again = false;
    if (installRoutes(&r, 1, detail, again)) {
        chained = reinterpret_cast<std::uintptr_t>(FapsHudNext) != a->base + a->renderHud;
        state.store(State::installed);
        LOG("The game's HUD hides while the free camera has the view%s.", chained ? " (routed after another mod's HUD route)" : "");
        outsiders::watchHook("the game's HUD call", reinterpret_cast<const void*>(a->base + a->hudSite), reinterpret_cast<const void*>(&FapsHudEntry));
        return;
    }
    if (!again || ++tries >= 5) giveUp(detail);
}

}

void hide(bool wanted) {
    if (wanted && state.load() == State::untried) {
        std::lock_guard held(lock);
        const auto now = GetTickCount64();
        if (state.load() == State::untried && now >= retryAt) {
            retryAt = now + 1000;
            install();
        }
    }
    FapsHideHud = wanted && state.load() == State::installed ? 1 : 0;
}

bool hidden() { return FapsHideHud != 0; }

std::string status() {
    std::lock_guard held(lock);
    switch (state.load()) {
    case State::installed:
        // Translators: how hiding the game's HUD stands, after "Game HUD:"; the HUD is hidden.
        if (FapsHideHud) return chained ? TR_MARK("hidden now, after another mod's HUD route") : TR_MARK("hidden now");
        // Translators: how hiding the game's HUD stands, after "Game HUD:"; it can be hidden.
        return chained ? TR_MARK("ready, after another mod's HUD route") : TR_MARK("ready");
    // Translators: how something stands, after "Game HUD:" or "Close characters:", and why.
    case State::unavailable: return TR_SAY("unavailable: {why}", lang::inner("why", why));
    // Translators: after "Game HUD:". Hiding it does.
    default: return TR_MARK("starts with the first scene you film");
    }
}

}
