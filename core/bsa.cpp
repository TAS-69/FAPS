#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>  // MultiByteToWideChar: Windows-1252 names to UTF-8

#include "bsa.h"
#include "lang.h"

#include "../vendor/ufbx/ufbx.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>

namespace faps::skyrim {
namespace {

// More files than any real archive holds (Skyrim's largest have about 100,000); an index naming more is damaged.
constexpr std::uint32_t maxEntries = 1000000;
// The most a stored or compressed file may take in the archive: the file itself plus its embedded name, its size word
// and the frame overhead of incompressible data.
constexpr std::size_t maxRawFile = maxDataFile + (1u << 20);

std::uint32_t read32(const unsigned char* p) {
    std::uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
std::uint64_t read64(const unsigned char* p) {
    std::uint64_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// Decodes one LZ4 block into `out` at `pos`, never past `limit`. A match reaches back no further than `window`: the
// block's own start when blocks are independent, the frame's start when each block builds on the ones before it.
bool lz4Block(const unsigned char* in, std::size_t size, unsigned char* out, std::size_t window, std::size_t& pos,
              std::size_t limit) {
    std::size_t at = 0;
    const auto extend = [&](std::size_t value, std::size_t& length) {
        if (value == 15) {
            for (;;) {
                if (at == size) return false;
                const unsigned more = in[at++];
                value += more;
                if (value > limit) return false;
                if (more != 255) break;
            }
        }
        length = value;
        return true;
    };
    while (at < size) {
        const unsigned token = in[at++];
        std::size_t literals = 0;
        if (!extend(token >> 4, literals) || literals > size - at || literals > limit - pos) return false;
        if (literals) std::memcpy(out + pos, in + at, literals);
        pos += literals;
        at += literals;
        if (at == size) return true;  // the last sequence is literals alone
        if (size - at < 2) return false;
        const std::size_t distance = in[at] | (std::size_t(in[at + 1]) << 8);
        at += 2;
        std::size_t match = 0;
        if (!extend(token & 15, match)) return false;
        match += 4;
        if (!distance || distance > pos - window || match > limit - pos) return false;
        const unsigned char* from = out + pos - distance;
        if (distance >= match) {
            std::memcpy(out + pos, from, match);
        } else {
            for (std::size_t i = 0; i < match; ++i) out[pos + i] = from[i];  // overlapping: repeats the last bytes
        }
        pos += match;
    }
    return true;
}

}  // namespace

std::string dataPath(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '/') c = '\\';
        else if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c == '\\' && (out.empty() || out.back() == '\\')) continue;
        out += c;
    }
    while (out.size() >= 2 && out[0] == '.' && out[1] == '\\') out.erase(0, 2);
    if (out == ".") out.clear();
    if (!out.empty() && out.back() == '\\') out.pop_back();
    return out;
}

bool safeDataPath(std::string_view path) {
    if (path.empty() || path.front() == '\\') return false;
    for (const char c : path)
        if (static_cast<unsigned char>(c) < 32 || std::strchr(":*?\"<>|", c)) return false;
    // Windows drops trailing dots and spaces from a name, so ". ." or "..." can mean ".." too: no part may be all of them.
    std::size_t start = 0;
    for (;;) {
        const auto end = path.find('\\', start);
        const auto part = path.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part.empty() || part.find_first_not_of(". ") == std::string_view::npos) return false;
        if (end == std::string_view::npos) return true;
        start = end + 1;
    }
}

std::filesystem::path longFilePath(const std::filesystem::path& path) {
    const auto& text = path.native();
    if (text.size() < 240 || text.rfind(L"\\\\?\\", 0) == 0 || !path.is_absolute()) return path;
    return std::filesystem::path(L"\\\\?\\" + path.lexically_normal().make_preferred().native());
}

std::string fromWindows1252(std::string_view text) {
    if (std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
        return std::string(text);
    if (text.size() > (1u << 20)) return {};
    const int length = static_cast<int>(text.size());
    std::wstring wide(text.size(), L'\0');
    const int made = MultiByteToWideChar(1252, 0, text.data(), length, wide.data(), length);
    if (made <= 0) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), made, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), made, out.data(), bytes, nullptr, nullptr);
    return out;
}

std::uint32_t xxHash32(const unsigned char* data, std::size_t size, std::uint32_t seed) {
    constexpr std::uint32_t p1 = 2654435761u, p2 = 2246822519u, p3 = 3266489917u, p4 = 668265263u, p5 = 374761393u;
    const auto turn = [](std::uint32_t x, int r) { return (x << r) | (x >> (32 - r)); };
    const auto lane = [&](std::uint32_t acc, std::uint32_t value) { return turn(acc + value * p2, 13) * p1; };
    std::size_t at = 0;
    std::uint32_t hash = 0;
    if (size >= 16) {
        std::uint32_t v1 = seed + p1 + p2, v2 = seed + p2, v3 = seed, v4 = seed - p1;
        for (; size - at >= 16; at += 16) {
            v1 = lane(v1, read32(data + at));
            v2 = lane(v2, read32(data + at + 4));
            v3 = lane(v3, read32(data + at + 8));
            v4 = lane(v4, read32(data + at + 12));
        }
        hash = turn(v1, 1) + turn(v2, 7) + turn(v3, 12) + turn(v4, 18);
    } else {
        hash = seed + p5;
    }
    hash += static_cast<std::uint32_t>(size);
    for (; size - at >= 4; at += 4) hash = turn(hash + read32(data + at) * p3, 17) * p4;
    for (; at < size; ++at) hash = turn(hash + data[at] * p5, 11) * p1;
    hash ^= hash >> 15;
    hash *= p2;
    hash ^= hash >> 13;
    hash *= p3;
    hash ^= hash >> 16;
    return hash;
}

bool inflateZlib(const unsigned char* data, std::size_t size, std::size_t expected, std::vector<unsigned char>& out) {
    out.clear();
    // Deflate gives at most about 1032 bytes for each byte it reads: a size claiming more is a lie, so nothing is
    // allocated for it.
    if (!data || size < 2 || expected > maxDataFile || expected / 1032 > size) return false;
    try {
        out.resize(expected);
        ufbx_inflate_input input{};
        input.total_size = size;
        input.data = data;
        input.data_size = size;
        auto retain = std::make_unique<ufbx_inflate_retain>();  // about 8 KB, too much for the stack
        retain->initialized = false;
        unsigned char none = 0;
        const auto made = ufbx_inflate(expected ? out.data() : &none, expected, &input, retain.get());
        if (made == static_cast<std::ptrdiff_t>(expected)) return true;
    } catch (const std::exception&) {
    }
    out.clear();
    return false;
}

bool decodeLz4Frame(const unsigned char* data, std::size_t size, std::size_t expected, std::vector<unsigned char>& out,
                    std::string& error) {
    out.clear();
    const auto fail = [&](const char* why) {
        out.clear();
        error = why;
        return false;
    };
    if (expected > maxDataFile) return fail(TR_MARK("The file is larger than F.A.P.S takes from Skyrim's data."));
    if (!data || size < 7 || read32(data) != 0x184D2204u) return fail(TR_MARK("The file's LZ4 data has no frame header."));
    const unsigned flags = data[4], blockCode = data[5];
    if ((flags >> 6) != 1 || (flags & 0x02) || (blockCode & 0x8F) || ((blockCode >> 4) & 7) < 4)
        return fail(TR_MARK("The file's LZ4 frame is of a kind F.A.P.S doesn't know."));
    if (flags & 0x01) return fail(TR_MARK("The file's LZ4 frame needs a dictionary."));
    const bool independent = (flags & 0x20) != 0, blockSums = (flags & 0x10) != 0, contentSum = (flags & 0x04) != 0;
    const std::size_t blockMax = std::size_t(1) << (8 + 2 * ((blockCode >> 4) & 7));  // 64 KB, 256 KB, 1 MB, 4 MB
    std::size_t at = 6;
    if (flags & 0x08) {
        if (size - at < 9) return fail(TR_MARK("The file's LZ4 data ends early."));
        if (read64(data + at) != expected) return fail(TR_MARK("The file's LZ4 frame gives a different size than the archive."));
        at += 8;
    }
    if (size - at < 1) return fail(TR_MARK("The file's LZ4 data ends early."));
    if (data[at] != ((xxHash32(data + 4, at - 4) >> 8) & 0xFF)) return fail(TR_MARK("The file's LZ4 frame header is damaged."));
    ++at;
    // LZ4 gives at most 255 bytes for each byte it reads: a size claiming more is a lie, so nothing is allocated for it.
    if (expected / 255 > size) return fail(TR_MARK("The file's LZ4 data is too short for its size."));
    try {
        out.resize(expected);
    } catch (const std::exception&) {
        return fail(TR_MARK("There was not enough memory to decompress the file."));
    }
    std::size_t pos = 0;
    for (;;) {
        if (size - at < 4) return fail(TR_MARK("The file's LZ4 data ends early."));
        const auto word = read32(data + at);
        at += 4;
        if (!word) break;  // the end mark
        const bool stored = (word & 0x80000000u) != 0;
        const std::size_t length = word & 0x7FFFFFFFu;
        if (length > blockMax || length > size - at || (blockSums && size - at - length < 4))
            return fail(TR_MARK("The file's LZ4 data ends early."));
        if (blockSums && read32(data + at + length) != xxHash32(data + at, length))
            return fail(TR_MARK("The file's LZ4 block checksum doesn't match."));
        const auto limit = pos + std::min(blockMax, expected - pos);
        if (stored) {
            if (length > limit - pos) return fail(TR_MARK("The file's LZ4 data is larger than its size."));
            if (length) std::memcpy(out.data() + pos, data + at, length);
            pos += length;
        } else if (!lz4Block(data + at, length, out.data(), independent ? pos : 0, pos, limit)) {
            return fail(TR_MARK("The file's LZ4 data is damaged."));
        }
        at += length + (blockSums ? 4 : 0);
    }
    if (pos != expected) return fail(TR_MARK("The file's LZ4 data doesn't decompress to its size."));
    if (contentSum && (size - at < 4 || read32(data + at) != xxHash32(out.data(), out.size())))
        return fail(TR_MARK("The file's LZ4 checksum doesn't match."));
    return true;
}

bool Bsa::open(const std::filesystem::path& file, std::string& error) {
    *this = Bsa();
    file_ = file;
    const auto fail = [&](const char* why) {
        entries_ = std::vector<Entry>();  // its room too: a refused archive keeps nothing
        error = why;
        return false;
    };
    std::error_code failed;
    const auto where = longFilePath(file);
    const auto total = std::filesystem::file_size(where, failed);
    if (!failed) written_ = std::filesystem::last_write_time(where, failed);
    if (failed) return fail("The archive could not be opened.");
    bytes_ = total;
    std::ifstream in(where, std::ios::binary);
    unsigned char header[36];
    if (total < sizeof header || !in.read(reinterpret_cast<char*>(header), sizeof header) ||
        std::memcmp(header, "BSA\0", 4) != 0)
        return fail("The file is not a BSA archive.");
    version_ = read32(header + 4);
    flags_ = read32(header + 12);
    const auto headerSize = read32(header + 8), folders = read32(header + 16), files = read32(header + 20),
               fileNames = read32(header + 28);
    if (version_ != 103 && version_ != 104 && version_ != 105)
        return fail("The archive is of a version F.A.P.S doesn't read (Fallout 4's and Starfield's are BA2).");
    if (flags_ & 0x40) return fail("The archive is an Xbox 360 one.");
    if (!(flags_ & 0x1) || !(flags_ & 0x2)) return fail("The archive keeps no folder or file names.");
    if (folders > maxEntries || files > maxEntries || std::uint64_t(files) * 16 > total)
        return fail("The archive's index is damaged.");

    // Read the whole index at once: the folder records, each folder's name and file records, the file names. The
    // folders' blocks are at most 256 + 16 bytes a file each, so this covers them however their names run.
    const std::uint64_t record = version_ == 105 ? 24 : 16;
    const std::uint64_t recordsEnd = std::uint64_t(headerSize) + folders * record;
    const std::uint64_t most = recordsEnd + std::uint64_t(folders) * 256 + std::uint64_t(files) * 16 + fileNames;
    if (headerSize < sizeof header || recordsEnd > total || fileNames > total)
        return fail("The archive's index is damaged.");
    const auto indexSize = static_cast<std::size_t>(std::min<std::uint64_t>(most, total));
    if (indexSize > maxRawFile) return fail("The archive's index is larger than F.A.P.S reads.");
    std::vector<unsigned char> index(indexSize);
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(index.data()), static_cast<std::streamsize>(index.size())))
        return fail("The archive could not be read.");

    struct Folder {
        std::uint64_t block = 0;
        std::uint32_t count = 0;
    };
    std::vector<Folder> blocks(folders);
    std::uint64_t listed = 0;
    for (std::uint32_t i = 0; i < folders; ++i) {
        const auto* r = index.data() + headerSize + i * record;
        const auto count = read32(r + 8);
        const std::uint64_t offset = version_ == 105 ? read64(r + 16) : read32(r + 12);
        listed += count;
        // A folder's offset counts the file names as if they came before its block.
        if (listed > files || offset < fileNames || offset - fileNames < recordsEnd || offset - fileNames >= indexSize)
            return fail("The archive's folder records are damaged.");
        blocks[i] = {offset - fileNames, count};
    }
    if (listed != files) return fail("The archive's folder records are damaged.");

    // The file names follow the last block, in the order the blocks lie in the file.
    std::sort(blocks.begin(), blocks.end(), [](const Folder& a, const Folder& b) { return a.block < b.block; });
    std::vector<std::string> folderNames;
    std::vector<std::pair<std::size_t, std::size_t>> records;  // each file's folder, and where its record lies
    folderNames.reserve(folders);
    records.reserve(files);
    std::uint64_t end = recordsEnd;
    for (const auto& folder : blocks) {
        if (folder.block < end || folder.block >= indexSize) return fail("The archive's folder records are damaged.");
        const std::size_t length = index[static_cast<std::size_t>(folder.block)];
        const std::uint64_t first = folder.block + 1 + length;
        if (first + std::uint64_t(folder.count) * 16 > indexSize) return fail("The archive's file records are damaged.");
        std::string name(reinterpret_cast<const char*>(index.data() + folder.block + 1), length);
        if (const auto nul = name.find('\0'); nul != std::string::npos) name.resize(nul);
        folderNames.push_back(std::move(name));
        for (std::uint32_t k = 0; k < folder.count; ++k)
            records.emplace_back(folderNames.size() - 1, static_cast<std::size_t>(first + std::uint64_t(k) * 16));
        end = first + std::uint64_t(folder.count) * 16;
    }
    if (end + fileNames > indexSize) return fail("The archive's file names are damaged.");

    const bool compressedByDefault = (flags_ & 0x4) != 0;
    entries_.reserve(files);
    std::size_t at = static_cast<std::size_t>(end);
    const std::size_t namesEnd = at + fileNames;
    // Each entry keeps its whole path, so a long folder name shared by many files is kept once for each of them. Real
    // archives' paths come to at most about twice their index; one whose paths come to far more is refused before they
    // fill memory.
    const std::uint64_t pathLimit = std::max<std::uint64_t>(16u << 20, std::uint64_t(indexSize) * 4);
    std::uint64_t pathBytes = 0;
    for (const auto& [folderIndex, position] : records) {
        const auto* nameEnd = static_cast<const unsigned char*>(std::memchr(index.data() + at, 0, namesEnd - at));
        if (!nameEnd) return fail("The archive's file names are damaged.");
        const std::string name(reinterpret_cast<const char*>(index.data() + at), static_cast<std::size_t>(nameEnd - (index.data() + at)));
        at = static_cast<std::size_t>(nameEnd - index.data()) + 1;
        if (name.empty()) continue;
        const auto& folder = folderNames[folderIndex];
        const auto size = read32(index.data() + position + 8);
        Entry entry;
        entry.path = dataPath(fromWindows1252(folder.empty() || folder == "." ? name : folder + "\\" + name));
        pathBytes += entry.path.size();
        if (pathBytes > pathLimit) return fail("The archive's names are longer than F.A.P.S reads.");
        entry.size = size & 0x3FFFFFFFu;
        entry.offset = read32(index.data() + position + 12);
        entry.compressed = compressedByDefault != ((size & 0x40000000u) != 0);  // bit 30 turns the default over
        // A name climbing out of Data could be written out of a pack's folder later: such files aren't offered at all.
        if (safeDataPath(entry.path)) entries_.push_back(std::move(entry));
    }
    std::stable_sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    entries_.erase(std::unique(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.path == b.path; }),
                   entries_.end());
    return true;
}

const Bsa::Entry* Bsa::find(std::string_view path) const {
    const auto key = dataPath(path);
    const auto it = std::lower_bound(entries_.begin(), entries_.end(), key, [](const Entry& e, const std::string& k) { return e.path < k; });
    return it != entries_.end() && it->path == key ? &*it : nullptr;
}

bool Bsa::contains(std::string_view path) const { return find(path) != nullptr; }

bool Bsa::hasFolder(std::string_view folder) const {
    auto prefix = dataPath(folder);
    if (prefix.empty()) return !entries_.empty();
    prefix += '\\';
    const auto it = std::lower_bound(entries_.begin(), entries_.end(), prefix, [](const Entry& e, const std::string& k) { return e.path < k; });
    return it != entries_.end() && it->path.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> Bsa::list(std::string_view folder) const {
    auto prefix = dataPath(folder);
    if (!prefix.empty()) prefix += '\\';
    std::vector<std::string> out;
    auto it = std::lower_bound(entries_.begin(), entries_.end(), prefix, [](const Entry& e, const std::string& k) { return e.path < k; });
    for (; it != entries_.end() && it->path.compare(0, prefix.size(), prefix) == 0; ++it) out.push_back(it->path);
    return out;
}

bool Bsa::read(std::string_view path, std::vector<unsigned char>& out, std::string& error) const {
    out.clear();
    const auto* entry = find(path);
    if (!entry) {
        error = TR_SAY("The archive has no {file}.", {"file", dataPath(path)});
        return false;
    }
    if (entry->size > maxRawFile) {
        error = TR_MARK("The file is larger than F.A.P.S takes from Skyrim's data.");
        return false;
    }
    try {
        std::error_code failed;
        const auto where = longFilePath(file_);
        const auto total = std::filesystem::file_size(where, failed);
        const auto written = failed ? std::filesystem::file_time_type() : std::filesystem::last_write_time(where, failed);
        if (failed || total != bytes_ || written != written_) {
            error = TR_MARK("The archive changed on disk since it was opened.");
            return false;
        }
        if (entry->offset > total || entry->size > total - entry->offset) {
            error = TR_MARK("The file lies outside the archive (the archive is damaged).");
            return false;
        }
        std::vector<unsigned char> raw(entry->size);
        std::ifstream in(where, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(entry->offset));
        if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
            error = TR_MARK("The file could not be read from the archive.");
            return false;
        }
        std::size_t at = 0;
        if (version_ >= 104 && (flags_ & 0x100)) {  // each file starts with its own path (in v103 the flag means something else)
            if (raw.empty() || std::size_t(1) + raw[0] > raw.size()) {
                error = TR_MARK("The file's entry in the archive is damaged.");
                return false;
            }
            at = std::size_t(1) + raw[0];
        }
        if (!entry->compressed) {
            if (raw.size() - at > maxDataFile) {
                error = TR_MARK("The file is larger than F.A.P.S takes from Skyrim's data.");
                return false;
            }
            raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(at));
            out = std::move(raw);
            return true;
        }
        if (raw.size() - at < 4) {
            error = TR_MARK("The file's entry in the archive is damaged.");
            return false;
        }
        const std::size_t original = read32(raw.data() + at);
        at += 4;
        if (original > maxDataFile) {
            error = TR_MARK("The file is larger than F.A.P.S takes from Skyrim's data.");
            return false;
        }
        if (version_ == 105) return decodeLz4Frame(raw.data() + at, raw.size() - at, original, out, error);
        if (!inflateZlib(raw.data() + at, raw.size() - at, original, out)) {
            error = TR_MARK("The file's zlib data is damaged.");
            return false;
        }
        return true;
    } catch (const std::exception&) {
        out.clear();
        error = TR_MARK("There was not enough memory to read the file.");
        return false;
    }
}

}  // namespace faps::skyrim
