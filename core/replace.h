#pragma once

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <thread>

namespace faps {

// Puts a file that is written in another's place. Windows refuses that while anything has the old one open: a virus
// scanner, the search index or a read of F.A.P.S's own does now and then, for some thousandths of a second. A pack's
// update given up at that was left half done, its old pack.json with some of the new files. So it is tried again for as
// long as `patience`: little on the thread that draws, plenty on one that does nothing else.
inline void putInPlace(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& failed,
                       std::chrono::milliseconds patience) {
    const auto until = std::chrono::steady_clock::now() + patience;
    for (auto wait = std::chrono::milliseconds(2);; wait = (std::min)(wait * 2, std::chrono::milliseconds(50))) {
        failed.clear();
        std::filesystem::rename(from, to, failed);
        // ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION and ERROR_LOCK_VIOLATION: somebody has it. Anything else stays so.
        const auto why = failed ? failed.value() : 0;
        if ((why != 5 && why != 32 && why != 33) || std::chrono::steady_clock::now() + wait > until) return;
        std::this_thread::sleep_for(wait);
    }
}

}
