#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "triggers.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

namespace faps::triggers {
namespace {
struct Listener {
    FapsListener callback;
    void* user;
};
struct EventListener {
    FapsEventListener callback;
    void* user;
    std::uint32_t mask;
};
std::mutex lock;
std::vector<Listener> listeners;
std::vector<EventListener> eventListeners;
std::set<std::string> hiders;
stage::Status before;  // game thread only

template<std::size_t N> void name(char (&out)[N], const std::string& text) {
    auto length = (std::min)(text.size(), N - 1);
    // Never half a UTF-8 character.
    while (length < text.size() && length && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) --length;
    std::memcpy(out, text.data(), length);
    out[length] = 0;
}

void call(const Listener& listener, std::uint32_t event, const FapsState& state) noexcept {
    __try { listener.callback(listener.user, event, &state); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}

void callEvent(const EventListener& listener, std::uint32_t event, std::uint32_t detail, const FapsState& state) noexcept {
    __try { listener.callback(listener.user, event, detail, &state); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}

// The scene's own six go to every listener; the rest only to those that chose them.
void tell(std::uint32_t event, const stage::Status& status, std::uint32_t detail = 0) {
    FapsState state{};
    describe(status, state);
    std::vector<Listener> all;
    std::vector<EventListener> choosing;
    {
        std::lock_guard guard(lock);
        if (event <= FAPS_EVENT_CLOSED) all = listeners;
        choosing = eventListeners;
    }
    for (const auto& listener : all) call(listener, event, state);
    for (const auto& listener : choosing)
        if (event < 32 && (listener.mask & (1u << event))) callEvent(listener, event, detail, state);
}
}

bool listen(FapsListener callback, void* user) {
    if (!callback) return false;
    std::lock_guard guard(lock);
    if (listeners.size() >= 64 || std::any_of(listeners.begin(), listeners.end(), [&](const auto& l) { return l.callback == callback && l.user == user; })) return false;
    listeners.push_back({callback, user});
    return true;
}

bool listenEvents(FapsEventListener callback, void* user, std::uint32_t mask) {
    if (!callback || !mask) return false;
    std::lock_guard guard(lock);
    for (auto& l : eventListeners)
        if (l.callback == callback && l.user == user) {
            l.mask = mask;  // the same listener, its choice changed
            return true;
        }
    if (eventListeners.size() >= 64) return false;
    eventListeners.push_back({callback, user, mask});
    return true;
}

bool forgetEvents(FapsEventListener callback, void* user) {
    std::lock_guard guard(lock);
    const auto found = std::find_if(eventListeners.begin(), eventListeners.end(), [&](const auto& l) { return l.callback == callback && l.user == user; });
    if (found == eventListeners.end()) return false;
    eventListeners.erase(found);
    return true;
}

bool forget(FapsListener callback, void* user) {
    std::lock_guard guard(lock);
    const auto found = std::find_if(listeners.begin(), listeners.end(), [&](const auto& l) { return l.callback == callback && l.user == user; });
    if (found == listeners.end()) return false;
    listeners.erase(found);
    return true;
}

void showPrompt(const std::string& owner, bool shown) {
    std::lock_guard guard(lock);
    if (shown) hiders.erase(owner);
    else if (!owner.empty() && hiders.size() < 64) hiders.insert(owner);
}

bool promptHidden() {
    std::lock_guard guard(lock);
    return !hiders.empty();
}

void describe(const stage::Status& status, FapsState& state) {
    state = {};
    state.size = sizeof(FapsState);
    state.open = status.open;
    state.playing = status.playing;
    state.finished = status.finished;
    state.waiting = status.waiting;
    state.pending = status.pending;
    state.section = status.section;
    state.time = status.time;
    state.duration = status.duration;
    name(state.pack_id, status.packId);
    name(state.pack_name, status.packName);
    name(state.section_name, status.sectionName);
    name(state.button, status.button);
}

void update(const stage::Status& now, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& happened,
            const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ended) {
    const auto old = std::move(before);
    before = now;
    const bool same = old.open && now.open && old.serial == now.serial;
    if (old.open && !same) {
        // Its last moments first - a trigger pressed, holds letting go - as it last was, then that it closed.
        for (const auto& [event, detail] : ended) tell(event, old, detail);
        auto gone = old;
        gone.open = gone.playing = gone.waiting = gone.pending = false;
        tell(FAPS_EVENT_CLOSED, gone);
    }
    if (!now.open) return;
    if (!same) tell(FAPS_EVENT_OPENED, now);
    // A trigger pressed (by anyone: the key, a button, another mod), holds, cuts - before the section they led to.
    for (const auto& [event, detail] : happened) tell(event, now, detail);
    if (now.section >= 0 && (!same || now.section != old.section)) tell(FAPS_EVENT_SECTION, now);
    if (now.waiting && (!same || !old.waiting || now.section != old.section)) tell(FAPS_EVENT_WAITING, now);
    if (now.finished && !(same && old.finished)) tell(FAPS_EVENT_FINISHED, now);
}

}
