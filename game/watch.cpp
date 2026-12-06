#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include "watch.h"

#include "mem.h"
#include "objects.h"
#include "world.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace faps::watch {
namespace {

constexpr int maxHits = 4096;
constexpr int stackDepth = 12;
struct Hit {
    std::uint64_t rip = 0, rsp = 0;
    std::uint64_t stack[stackDepth]{};  // values on the stack that point into the game's code: return addresses, mostly
    std::uint32_t slots = 0, thread = 0;
};
Hit hits[maxHits];
std::atomic<int> hitCount{0};
std::atomic<bool> recording{false}, running{false};
std::atomic<bool> handlerAdded{false};
std::uintptr_t moduleBase = 0, moduleEnd = 0;
std::uintptr_t watched[4]{};
const char* watchedWhat[4]{};

std::mutex statusLock;
std::string statusText = "Not run yet.";
void setStatus(std::string text) {
    std::lock_guard guard(statusLock);
    statusText = std::move(text);
}

// A watched address was written: the instruction after the write, and the game's code on the stack above it. Runs on
// the writing thread, in the middle of whatever the game was doing: nothing here allocates, locks or logs.
LONG CALLBACK onException(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    auto* c = e->ContextRecord;
    const auto slots = static_cast<std::uint32_t>(c->Dr6 & 0xf);
    if (!slots) return EXCEPTION_CONTINUE_SEARCH;
    if (recording.load(std::memory_order_relaxed)) {
        const int index = hitCount.fetch_add(1, std::memory_order_relaxed);
        if (index < maxHits) {
            auto& h = hits[index];
            h.rip = c->Rip;
            h.rsp = c->Rsp;
            h.slots = slots;
            h.thread = GetCurrentThreadId();
            const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
            const auto top = reinterpret_cast<std::uint64_t>(tib->StackBase);
            int n = 0;
            for (std::uint64_t at = c->Rsp; at + 8 <= top && at < c->Rsp + 0x2000 && n < stackDepth; at += 8) {
                const auto value = *reinterpret_cast<const std::uint64_t*>(at);
                if (value >= moduleBase && value < moduleEnd) h.stack[n++] = value;
            }
            for (; n < stackDepth; ++n) h.stack[n] = 0;
        }
    } else {
        // A thread the watch could not take its registers back from: they go now.
        c->Dr0 = c->Dr1 = c->Dr2 = c->Dr3 = 0;
        c->Dr7 = 0;
    }
    c->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Puts the watched addresses in every other thread's debug registers, or takes them out: written to, 4 bytes each. A
// thread is stopped only while its registers are read and written, and nothing is allocated meanwhile - a stopped
// thread may be holding the heap.
int arm(bool on) {
    DWORD64 control = 0;
    for (int i = 0; i < 4; ++i)
        if (on && watched[i]) control |= (1ull << (i * 2)) | (1ull << (16 + i * 4)) | (3ull << (18 + i * 4));
    const DWORD self = GetCurrentThreadId(), process = GetCurrentProcessId();
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    int done = 0;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != process || entry.th32ThreadID == self) continue;
        const HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
            CONTEXT context{};
            context.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(thread, &context)) {
                context.Dr0 = on ? watched[0] : 0;
                context.Dr1 = on ? watched[1] : 0;
                context.Dr2 = on ? watched[2] : 0;
                context.Dr3 = on ? watched[3] : 0;
                context.Dr6 = 0;
                context.Dr7 = control;
                if (SetThreadContext(thread, &context)) ++done;
            }
            ResumeThread(thread);
        }
        CloseHandle(thread);
        entry.dwSize = sizeof entry;
    }
    CloseHandle(snapshot);
    return done;
}

// "game+5b23cd8", or the module it is in.
std::string where(std::uint64_t address) {
    char text[300];
    if (address >= moduleBase && address < moduleEnd) {
        std::snprintf(text, sizeof text, "game+%llx", static_cast<unsigned long long>(address - moduleBase));
        return text;
    }
    HMODULE module = nullptr;
    char path[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(address), &module) &&
        GetModuleFileNameA(module, path, sizeof path)) {
        const char* name = std::strrchr(path, '\\');
        std::snprintf(text, sizeof text, "%s+%llx", name ? name + 1 : path,
                      static_cast<unsigned long long>(address - reinterpret_cast<std::uint64_t>(module)));
        return text;
    }
    std::snprintf(text, sizeof text, "%llx", static_cast<unsigned long long>(address));
    return text;
}

bool readPlace(std::uintptr_t at, float place[3]) { return mem::copy(place, at, 3 * sizeof(float)); }

// What to watch: items carried near the player, the one nearest hip height first (a sheathed sword hangs there).
bool pickItems() {
    const auto owner = playerActor();
    const auto items = itemsOf(owner);
    struct Item { std::uintptr_t actor, sync, gimmick, scene; float place[3]; };
    std::vector<Item> found;
    for (const auto actor : items) {
        Item item{actor, transformSyncOf(actor), gimmickOf(actor), 0, {}};
        item.scene = item.gimmick ? mem::pointer(item.gimmick + 0x18) : 0;
        if (!item.sync || !readPlace(item.sync + 0xb4, item.place)) continue;
        found.push_back(item);
        LOG("[watch] item %llx carried near the player: transform sync %llx, gimmick %llx, scene object %llx, at (%.3f, %.3f, %.3f) against its carrier",
            static_cast<unsigned long long>(actor), static_cast<unsigned long long>(item.sync), static_cast<unsigned long long>(item.gimmick),
            static_cast<unsigned long long>(item.scene), item.place[0], item.place[1], item.place[2]);
    }
    if (found.empty()) {
        setStatus("No carried items found near the player.");
        LOG("[watch] no carried items found near the player (actor %llx).", static_cast<unsigned long long>(owner));
        return false;
    }
    std::sort(found.begin(), found.end(), [](const Item& a, const Item& b) { return std::abs(a.place[1] - .95f) < std::abs(b.place[1] - .95f); });
    const auto& a = found[0];
    watched[0] = a.sync + 0xb4;
    watchedWhat[0] = "item A transform sync, local place";
    // Its sync's other copies (docs/world-objects-research.md): the second local one, and the first in world metres.
    watched[1] = a.sync + 0x12c;
    watchedWhat[1] = "item A transform sync, second local place";
    watched[2] = a.sync + 0x324;
    watchedWhat[2] = "item A transform sync, world place";
    watched[3] = found.size() > 1 ? found[1].sync + 0xb4 : 0;
    watchedWhat[3] = "item B transform sync, local place";
    float second[3]{}, world[3]{};
    readPlace(a.sync + 0x12c, second);
    readPlace(a.sync + 0x324, world);
    LOG("[watch] item A %llx (at %.3f, %.3f, %.3f against its carrier; second copy %.3f, %.3f, %.3f; world %.2f, %.2f, %.2f), item B %llx.",
        static_cast<unsigned long long>(a.actor), a.place[0], a.place[1], a.place[2], second[0], second[1], second[2], world[0], world[1], world[2],
        static_cast<unsigned long long>(found.size() > 1 ? found[1].actor : 0));

    return true;
}

// What to watch: the hip item's drawn copies, reached from the scene node it hangs from (docs/world-objects-research.md).
bool pickDrawn() {
    const auto sync = hipItemSync();
    const auto node = sync ? objects::nodeOf(sync) : 0;
    if (!node) {
        setStatus(sync ? "The hip item's scene node was not seen (is the item update routed?)." : "No carried items found near the player.");
        return false;
    }
    const auto kept = mem::pointer(node + 0x100), proxy = mem::pointer(mem::pointer(node + 0x270) + 0x28),
               volume = mem::pointer(mem::pointer(node + 0x200) + 0x30), from = mem::pointer(mem::pointer(node + 0x80) + 8);
    watched[0] = kept ? kept + 0x78 : 0;
    watchedWhat[0] = "the node's world transform as the broadcast keeps it, place x";
    watched[1] = proxy ? proxy + 0x26c : 0;
    watchedWhat[1] = "[node + 0x270] + 0x28 record, world place x";
    watched[2] = volume ? volume + 0x1a8 : 0;
    watchedWhat[2] = "a trigger volume's world place x";
    watched[3] = from ? from + 0x78 : 0;
    watchedWhat[3] = "what the node hangs from, world place x";
    LOG("[watch] the hip item (sync %llx) hangs from node %llx: watching %llx, %llx, %llx, %llx.", static_cast<unsigned long long>(sync),
        static_cast<unsigned long long>(node), static_cast<unsigned long long>(watched[0]), static_cast<unsigned long long>(watched[1]),
        static_cast<unsigned long long>(watched[2]), static_cast<unsigned long long>(watched[3]));
    return watched[0] || watched[1] || watched[2] || watched[3];
}

void watchAndReport() {
    if (!handlerAdded.exchange(true) && !AddVectoredExceptionHandler(1, onException)) {
        handlerAdded.store(false);
        setStatus("Could not add the exception handler.");
        running.store(false);
        return;
    }
    hitCount.store(0);
    recording.store(true);
    setStatus("Watching for 3 seconds...");
    const int threads = arm(true);
    Sleep(3000);
    recording.store(false);
    const int back = arm(false);
    Sleep(200);
    // The handler stays: a thread missed taking the registers back is cleaned up the next time it writes.

    const int total = (std::min)(hitCount.load(), maxHits);
    LOG("[watch] %d writes in 3 s, %d threads watched, %d given back.", hitCount.load(), threads, back);
    for (int slot = 0; slot < 4; ++slot) {
        if (!watched[slot]) continue;
        std::map<std::uint64_t, std::pair<int, int>> byRip;  // count, first hit
        std::map<std::uint64_t, std::vector<std::uint32_t>> threadsOf;
        int writes = 0;
        for (int i = 0; i < total; ++i) {
            if (!(hits[i].slots & (1u << slot))) continue;
            ++writes;
            auto& entry = byRip[hits[i].rip];
            if (!entry.first) entry.second = i;
            ++entry.first;
            auto& list = threadsOf[hits[i].rip];
            if (std::find(list.begin(), list.end(), hits[i].thread) == list.end()) list.push_back(hits[i].thread);
        }
        LOG("[watch] slot %d, %s (%llx): %d writes.", slot, watchedWhat[slot], static_cast<unsigned long long>(watched[slot]), writes);
        std::vector<std::pair<int, std::uint64_t>> order;
        for (const auto& [rip, entry] : byRip) order.push_back({entry.first, rip});
        std::sort(order.rbegin(), order.rend());
        for (std::size_t k = 0; k < order.size() && k < 6; ++k) {
            const auto rip = order[k].second;
            const auto& h = hits[byRip[rip].second];
            std::string calls;
            for (const auto value : h.stack)
                if (value) calls += " " + where(value);
            LOG("[watch]   %d x after %s (threads %zu), from:%s", order[k].first, where(rip).c_str(), threadsOf[rip].size(), calls.c_str());
        }
    }
    char text[160];
    std::snprintf(text, sizeof text, "Done: %d writes in 3 s, %d threads. The [watch] lines in FAPS.log say what wrote them.", hitCount.load(), threads);
    setStatus(text);
    running.store(false);
}

// What to watch: addresses given by hand (Settings > Advanced > Developer), any of them zero.
std::uintptr_t given[4]{};
bool pickGiven() {
    for (int i = 0; i < 4; ++i) {
        watched[i] = given[i] & ~std::uintptr_t(3);
        watchedWhat[i] = "an address given by hand";
    }
    LOG("[watch] watching %llx, %llx, %llx, %llx.", static_cast<unsigned long long>(watched[0]), static_cast<unsigned long long>(watched[1]),
        static_cast<unsigned long long>(watched[2]), static_cast<unsigned long long>(watched[3]));
    return watched[0] || watched[1] || watched[2] || watched[3];
}

void run(bool drawn) {
    const auto self = GetModuleHandleW(nullptr);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(self);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(self) + dos->e_lfanew);
    moduleBase = reinterpret_cast<std::uintptr_t>(self);
    moduleEnd = moduleBase + nt->OptionalHeader.SizeOfImage;
    for (auto& w : watched) w = 0;
    if (!(given[0] || given[1] || given[2] || given[3] ? pickGiven() : drawn ? pickDrawn() : pickItems())) {
        running.store(false);
        return;
    }
    watchAndReport();
}

}

std::uintptr_t hipItemSync() {
    std::uintptr_t best = 0;
    float nearest = 1e9f;
    for (const auto actor : itemsOf(playerActor())) {
        const auto sync = transformSyncOf(actor);
        float place[3]{};
        if (!sync || !readPlace(sync + 0xb4, place)) continue;
        if (std::abs(place[1] - .95f) < nearest) {
            nearest = std::abs(place[1] - .95f);
            best = sync;
        }
    }
    return best;
}

std::vector<std::uintptr_t> itemSyncs() {
    std::vector<std::uintptr_t> syncs;
    for (const auto actor : itemsOf(playerActor()))
        if (const auto sync = transformSyncOf(actor)) syncs.push_back(sync);
    return syncs;
}

void start() {
    if (running.exchange(true)) return;
    for (auto& g : given) g = 0;
    setStatus("Starting...");
    try {
        std::thread(run, false).detach();
    } catch (...) {
        running.store(false);
        setStatus("Could not start.");
    }
}

void startAt(const std::vector<std::uintptr_t>& addresses) {
    if (running.exchange(true)) return;
    for (int i = 0; i < 4; ++i) given[i] = i < static_cast<int>(addresses.size()) ? addresses[static_cast<std::size_t>(i)] : 0;
    setStatus("Starting...");
    try {
        std::thread(run, false).detach();
    } catch (...) {
        running.store(false);
        setStatus("Could not start.");
    }
}

void startDrawn() {
    if (running.exchange(true)) return;
    for (auto& g : given) g = 0;
    setStatus("Starting...");
    try {
        std::thread(run, true).detach();
    } catch (...) {
        running.store(false);
        setStatus("Could not start.");
    }
}

std::string status() {
    std::lock_guard guard(statusLock);
    return statusText;
}

}
