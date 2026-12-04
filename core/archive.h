#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Reads files from the game's own archives on disk: the numbered folders
// beside bin64, each with a .pamt index and .paz data files. Read-only, and
// independent of the running game. The index format follows FAPS
// (startup.cpp, by TAS-69).
namespace faps::archive {

struct Entry {
    std::shared_ptr<const std::filesystem::path> file;  // the .paz holding it
    std::uint32_t offset = 0, stored = 0, decoded = 0;
    std::uint8_t codec = 0;  // 0 stored, 2 LZ4 block
};

// Archive paths (lowercase, forward slashes, as the index spells them) to
// their entries, for every file with one of `extensions` (such as ".paa")
// whose path `keep` accepts. Indexes that cannot be read are skipped and
// counted in `unreadable`.
using Index = std::unordered_map<std::string, Entry>;
Index scan(const std::filesystem::path& gameRoot, const std::vector<std::string>& extensions,
           const std::function<bool(std::string_view path)>& keep, unsigned* unreadable = nullptr);

// The file's bytes, decompressed. Throws std::runtime_error when the entry
// cannot be read or decoded.
std::vector<unsigned char> read(const Entry& entry);

}  // namespace faps::archive
