#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Bethesda's archives (.bsa) as Skyrim keeps its data in them: version 103 (Oblivion), 104 (Skyrim LE, Fallout 3 and
// New Vegas) and 105 (Skyrim Special Edition). F.A.P.S's own reader, written from the format's public description and
// checked on real archives. It only reads: archives come from other people's mods, so no size, offset or name in one is
// trusted, and what it can't vouch for is refused with a reason.
namespace faps::skyrim {

// The largest file F.A.P.S takes from Skyrim's data, archived or loose.
constexpr std::size_t maxDataFile = 256u << 20;

// A path as Skyrim compares them: lower case (ASCII), backslashes, no leading, trailing or doubled ones, no ".\" in
// front. "Sound/FX//SexLab/X.WAV" -> "sound\fx\sexlab\x.wav".
std::string dataPath(std::string_view path);
// Whether a path (as dataPath() makes them) stays inside the folder it is relative to: not empty, no ".." part, no
// drive or stream colon.
bool safeDataPath(std::string_view path);
// Skyrim's archives and plugins spell names in Windows-1252; F.A.P.S keeps text in UTF-8.
std::string fromWindows1252(std::string_view text);
// As motion.h's longPath, here so the Skyrim data readers stand alone: a path Windows opens even when it is 260
// characters or longer.
std::filesystem::path longFilePath(const std::filesystem::path& path);

class Bsa {
public:
    // Reads the header, the folder and file records and the name tables; the files themselves stay on disk until read.
    // False with a reason when it isn't an archive this reader can vouch for.
    bool open(const std::filesystem::path& file, std::string& error);

    const std::filesystem::path& file() const { return file_; }
    unsigned version() const { return version_; }
    std::size_t size() const { return entries_.size(); }

    // Whether a file is in it (any case, either slash).
    bool contains(std::string_view path) const;
    // Whether any file lies under `folder` (any case, either slash; "" for the whole archive).
    bool hasFolder(std::string_view folder) const;
    // Every file under `folder`, recursively ("" for all of them): paths as dataPath() makes them, sorted.
    std::vector<std::string> list(std::string_view folder) const;
    // A file's bytes, decompressed. False with a reason when it isn't there, lies outside the archive, is larger than
    // maxDataFile, doesn't decompress to the size the archive gives, or the archive changed on disk since it was opened.
    // Safe to call from several threads at once: each read opens the archive on its own.
    bool read(std::string_view path, std::vector<unsigned char>& out, std::string& error) const;

private:
    struct Entry {
        std::string path;
        std::uint32_t offset = 0, size = 0;
        bool compressed = false;
    };
    const Entry* find(std::string_view path) const;

    std::filesystem::path file_;
    std::uintmax_t bytes_ = 0;                 // the archive's size and time written when opened
    std::filesystem::file_time_type written_{};
    unsigned version_ = 0;
    std::uint32_t flags_ = 0;
    std::vector<Entry> entries_;  // sorted by path
};

// Skyrim's two compressions, for archives (zlib up to v104, LZ4 frames in v105) and plugins (zlib). Each gives exactly
// `expected` bytes or fails, and never reads outside its input or writes more than `expected`.
bool inflateZlib(const unsigned char* data, std::size_t size, std::size_t expected, std::vector<unsigned char>& out);
bool decodeLz4Frame(const unsigned char* data, std::size_t size, std::size_t expected, std::vector<unsigned char>& out,
                    std::string& error);
// xxHash32, the checksum LZ4 frames carry.
std::uint32_t xxHash32(const unsigned char* data, std::size_t size, std::uint32_t seed = 0);

}  // namespace faps::skyrim
