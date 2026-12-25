#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "people.h"

#include "../core/census.h"
#include "../overlay/core/log.h"

#include <windows.h>

#include <memory>
#include <mutex>
#include <thread>

namespace faps::people {
namespace {

void readPeople(const std::filesystem::path& gameFolder) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const auto began = GetTickCount64();
    const auto files = census::read(gameFolder);
    census::Report r;
    auto taken = std::make_unique<Census>(census::take(files, r));
    LOG("The game's own people: %zu characters in %zu tables and %zu looks (%zu of these files from mods), read in %llu ms: %zu children, %zu grown, %zu likely grown, %zu animals and things.",
        r.characters, files.tables.size(), files.looks.size(), files.served, GetTickCount64() - began, r.children, r.grown, r.likely, r.things);
    if (files.unreadable || r.cut) LOG("%u of those files and %zu characters could not be read.", files.unreadable, r.cut);
    LOG("Their records are right about %zu of %zu children and %zu of %zu grown people F.A.P.S knows, and are %s; their looks about %zu and %zu, and are %s.",
        r.childrenByWords, r.listedChildren, r.grownByWords, r.listedGrown, r.words ? "gone by" : "not gone by", r.childrenByLooks, r.grownByLooks,
        r.looks ? "gone by" : "not gone by");
    if (!r.words && !r.looks) {
        LOG("Who is a child and who is grown is taken from F.A.P.S's own lists, and anyone else is looked at once they are drawn.");
        return;
    }
    if (r.strangers) {
        std::string some;
        for (const auto& one : r.some) some += (some.empty() ? "" : ", ") + one;
        LOG("%zu people are new since F.A.P.S's own lists were made: %s%s.", r.strangers, some.c_str(), r.strangers > r.some.size() ? " and more" : "");
    }
    for (const auto& one : taken->skeletons) LOG("New people stand on a skeleton of their own: %s.", one.first.c_str());
    liveCensus.store(taken.release(), std::memory_order_release);  // for as long as the game runs
}

}

void start(const std::filesystem::path& gameFolder) {
    static std::once_flag once;
    std::call_once(once, [&] {
        try {
            censusUnderWay = true;
            std::thread([gameFolder] {
                try {
                    readPeople(gameFolder);
                } catch (const std::exception& e) {
                    LOG("The game's own people could not be read (%s): F.A.P.S's own lists are gone by.", e.what());
                } catch (...) {
                    LOG("The game's own people could not be read: F.A.P.S's own lists are gone by.");
                }
                censusUnderWay = false;
            }).detach();
        } catch (...) {
            censusUnderWay = false;
        }
    });
}

}
