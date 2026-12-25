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
    std::uint8_t cipher = 0;  // not 0: enciphered after it was packed (the game's own .app_xml are)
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

// Where archives are: the game's folder, and that of each DLC installed (dlc\\dlc_01), in order.
std::vector<std::filesystem::path> roots(const std::filesystem::path& game);
// Every record of every index, in the order of the folders, with its folder ("0009"). Unlike scan, a path that more than one
// folder holds is there once for each: a mod's file beside the game's own.
struct Listed {
    std::string folder, path;
    Entry entry;
};
std::vector<Listed> scanList(const std::filesystem::path& gameRoot, const std::vector<std::string>& extensions,
                             const std::function<bool(std::string_view path)>& keep, unsigned* unreadable = nullptr);
// The bytes as stored, and the decoder on its own: for files the game enciphers after it packs them.
std::vector<unsigned char> readStored(const Entry& entry);
std::vector<unsigned char> decodeLz4(const std::vector<unsigned char>& bytes, std::size_t expected);

}  // namespace faps::archive
