#include "plugin.h"

#include "bsa.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <fstream>

namespace faps::skyrim {
namespace {

constexpr std::uint32_t headerLimit = 16u << 20;   // the TES4 header record's data, decompressed or not
constexpr std::size_t groupLimit = 128u << 20;     // a SOUN or SNDR group, read whole (Skyrim.esm's are a few MB)
// Compressed sound records: real sound records are 2 KB at most, so a record claiming more than 64 KB is a small file
// meant to unpack to a thousand times its size. What they cost in all is held to 64 MB and to 16 times the plugin's own
// size: 64 MB alone would let a 40 KB plugin keep 70 MB, and a folder of such plugins gigabytes. 16 is well above real
// plugins, which compress no sound records (SexLab.esm's or OStim.esp's, every one compressed in a plugin holding
// nothing else, would cost under 10 times the file), and near what plain records keep (about 5 times the file).
constexpr std::size_t recordLimit = 64u << 10;     // one compressed SOUN or SNDR record's data, unpacked
constexpr std::size_t packedLimit = 64u << 20;     // all of them: the bytes they unpack to and what is kept from them
constexpr std::uint64_t packedRatio = 16;          // and no more than this many times the plugin's size
constexpr std::size_t maxText = 1024;              // an editor id or a path (real ones are under 100 bytes)
constexpr std::size_t maxRecords = 1000000;        // SOUN and SNDR records kept
constexpr std::size_t maxFiles = 4096;             // files in one descriptor
constexpr std::size_t maxGroups = 1000000;         // top-level groups and stray records walked
constexpr int maxDepth = 8;                        // groups inside groups

std::uint16_t read16(const unsigned char* p) {
    std::uint16_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
std::uint32_t read32(const unsigned char* p) {
    std::uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

bool sameName(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const char x = a[i] >= 'A' && a[i] <= 'Z' ? char(a[i] - 'A' + 'a') : a[i];
        const char y = b[i] >= 'A' && b[i] <= 'Z' ? char(b[i] - 'A' + 'a') : b[i];
        if (x != y) return false;
    }
    return true;
}

// A subrecord's text, up to its first NUL. Empty when it runs past maxText: no real name or path is that long, and
// passing it over keeps a plugin from making F.A.P.S hold megabytes for every name.
std::string_view text(const unsigned char* data, std::size_t size) {
    const auto look = std::min(size, maxText + 1);
    const auto* end = static_cast<const unsigned char*>(std::memchr(data, 0, look));
    const auto length = end ? static_cast<std::size_t>(end - data) : look;
    if (length > maxText) return {};
    return {reinterpret_cast<const char*>(data), length};
}

// A descriptor's file as the Data folder holds it. Plugins write them relative to Data\Sound, some with "Data\Sound\"
// in front (WindhelmSSE); SexLab's vfx descriptors end in a stray quote. Empty when the path would leave Data.
std::string soundFile(std::string_view written) {
    auto path = dataPath(fromWindows1252(written));
    while (!path.empty() && (path.back() == '"' || path.back() == ' ')) path.pop_back();
    while (!path.empty() && (path.front() == '"' || path.front() == ' ')) path.erase(0, 1);
    path = dataPath(path);
    if (path.rfind("data\\", 0) == 0) path.erase(0, 5);
    if (path.empty()) return {};
    if (path.rfind("sound\\", 0) != 0) path = "sound\\" + path;
    return safeDataPath(path) ? path : std::string();
}

// Walks a record's fields, calling each(type, data, size) for each. An XXXX field gives the size of the one after it,
// for fields of 64 KB and more (USSEP's header has one). False when a field runs past the record.
template <typename Each>
bool eachField(const unsigned char* data, std::size_t size, Each&& each) {
    std::size_t next = 0;
    bool sized = false;
    for (std::size_t at = 0; at < size;) {
        if (size - at < 6) return false;
        const unsigned char* type = data + at;
        std::size_t length = read16(data + at + 4);
        at += 6;
        if (sized) length = next;
        sized = false;
        if (length > size - at) return false;
        if (std::memcmp(type, "XXXX", 4) == 0) {
            if (length < 4) return false;
            next = read32(data + at);
            sized = true;
        } else {
            each(type, data + at, length);
        }
        at += length;
    }
    return true;
}

bool extensionIs(const std::filesystem::path& file, const wchar_t* extension) {
    return _wcsicmp(file.extension().c_str(), extension) == 0;
}

// About what a sound record keeps in memory: its entries, its editor id (twice: as written and as the lower-case key
// to it) and its paths, each string with the 64 or so bytes of its own and of the heap block behind it.
std::size_t keptBytes(const SoundDescriptor& sndr, const SoundMarker& soun) {
    constexpr std::size_t perString = 64;
    std::size_t bytes = sizeof sndr + sizeof soun + 2 * (perString + sndr.editorId.size() + soun.editorId.size());
    bytes += perString + soun.file.size();
    for (const auto& file : sndr.files) bytes += perString + file.size();
    return bytes;
}

}  // namespace

bool Plugin::open(const std::filesystem::path& file, std::string& error) {
    *this = Plugin();
    name_ = file.filename().u8string();
    const auto fail = [&](const char* why) {
        const auto name = name_;
        *this = Plugin();
        name_ = name;
        error = why;
        return false;
    };
    std::error_code failed;
    const auto where = longFilePath(file);
    const auto total = std::filesystem::file_size(where, failed);
    if (failed) return fail("The plugin could not be opened.");
    if (total > maxPluginSize) return fail("The plugin is larger than F.A.P.S reads.");
    packedBudget_ = static_cast<std::size_t>(std::min<std::uint64_t>(packedLimit, total * packedRatio));
    std::ifstream in(where, std::ios::binary);
    unsigned char header[24];
    if (total < sizeof header || !in.read(reinterpret_cast<char*>(header), sizeof header) || std::memcmp(header, "TES4", 4) != 0)
        return fail("The file is not a Skyrim plugin.");
    // Oblivion's records have 20-byte headers, so its header's first field starts where Skyrim's header ends.
    if (std::memcmp(header + 20, "HEDR", 4) == 0) return fail("The plugin is an Oblivion one; F.A.P.S reads Skyrim's.");
    const auto headerSize = read32(header + 4), headerFlags = read32(header + 8);
    if (headerSize > headerLimit || headerSize > total - sizeof header) return fail("The plugin's header is damaged.");
    master_ = (headerFlags & 0x1) != 0 || extensionIs(file, L".esm") || extensionIs(file, L".esl");

    std::vector<unsigned char> body(headerSize), unpacked;
    if (!in.read(reinterpret_cast<char*>(body.data()), static_cast<std::streamsize>(body.size())))
        return fail("The plugin could not be read.");
    const unsigned char* data = body.data();
    std::size_t size = body.size();
    if (headerFlags & 0x00040000) {
        if (size < 4 || read32(data) > headerLimit || !inflateZlib(data + 4, size - 4, read32(data), unpacked))
            return fail("The plugin's header is damaged.");
        data = unpacked.data();
        size = unpacked.size();
    }
    std::vector<std::string> masters;
    const bool whole = eachField(data, size, [&](const unsigned char* type, const unsigned char* field, std::size_t length) {
        if (std::memcmp(type, "MAST", 4) == 0 && masters.size() < 256) masters.push_back(fromWindows1252(text(field, length)));
    });
    if (!whole) return fail("The plugin's header is damaged.");
    if (masters.size() > 255) return fail("The plugin names more masters than Skyrim loads.");
    masters_ = std::move(masters);

    // Sound records live in their own top-level groups; every other group is passed over by its size alone.
    std::uint64_t at = sizeof header + std::uint64_t(headerSize);
    std::size_t walked = 0;
    while (at < total) {
        if (total - at < sizeof header) return fail("The plugin ends in the middle of a record.");
        if (++walked > maxGroups) return fail("The plugin has more groups than F.A.P.S reads.");
        in.seekg(static_cast<std::streamoff>(at));
        if (!in.read(reinterpret_cast<char*>(header), sizeof header)) return fail("The plugin could not be read.");
        const std::uint64_t length = read32(header + 4);
        if (std::memcmp(header, "GRUP", 4) != 0) {  // a record outside any group: passed over too
            if (length > total - at - sizeof header) return fail("The plugin's records are damaged.");
            at += sizeof header + length;
            continue;
        }
        if (length < sizeof header || length > total - at) return fail("The plugin's groups are damaged.");
        const bool sounds = read32(header + 12) == 0 && (std::memcmp(header + 8, "SOUN", 4) == 0 || std::memcmp(header + 8, "SNDR", 4) == 0);
        if (sounds) {
            if (length - sizeof header > groupLimit) return fail("The plugin's sound records are more than F.A.P.S reads.");
            body.assign(static_cast<std::size_t>(length - sizeof header), 0);
            if (!in.read(reinterpret_cast<char*>(body.data()), static_cast<std::streamsize>(body.size())))
                return fail("The plugin could not be read.");
            std::string why;
            if (!readGroup(body.data(), body.size(), 1, why)) return fail(why.c_str());
        }
        at += length;
    }
    return true;
}

bool Plugin::readGroup(const unsigned char* data, std::size_t size, int depth, std::string& error) {
    for (std::size_t at = 0; at < size;) {
        if (size - at < 24) {
            error = "The plugin's sound records are damaged.";
            return false;
        }
        const unsigned char* header = data + at;
        const std::size_t length = read32(header + 4);
        if (std::memcmp(header, "GRUP", 4) == 0) {
            if (length < 24 || length > size - at || depth >= maxDepth) {
                error = "The plugin's sound records are damaged.";
                return false;
            }
            if (!readGroup(header + 24, length - 24, depth + 1, error)) return false;
            at += length;
            continue;
        }
        if (length > size - at - 24) {
            error = "The plugin's sound records are damaged.";
            return false;
        }
        if (!readRecord(header, header + 24, length, error)) return false;
        at += 24 + length;
    }
    return true;
}

bool Plugin::readRecord(const unsigned char* header, const unsigned char* data, std::size_t size, std::string& error) {
    const bool descriptor = std::memcmp(header, "SNDR", 4) == 0;
    if (!descriptor && std::memcmp(header, "SOUN", 4) != 0) return true;
    const auto flags = read32(header + 8), formId = read32(header + 12);
    if (flags & 0x20) return true;  // deleted
    if (++records_ > maxRecords) {
        error = "The plugin has more sound records than F.A.P.S reads.";
        return false;
    }
    std::vector<unsigned char> unpacked;
    if (flags & 0x00040000) {  // compressed: its size unpacked, then zlib
        if (!unpack(data, size, unpacked, error)) return false;
        data = unpacked.data();
        size = unpacked.size();
    }
    SoundDescriptor sndr;
    SoundMarker soun;
    sndr.formId = soun.formId = formId;
    const bool whole = eachField(data, size, [&](const unsigned char* type, const unsigned char* field, std::size_t length) {
        if (std::memcmp(type, "EDID", 4) == 0) {
            (descriptor ? sndr.editorId : soun.editorId) = fromWindows1252(text(field, length));
        } else if (descriptor && std::memcmp(type, "ANAM", 4) == 0) {
            auto file = soundFile(text(field, length));
            if (!file.empty() && sndr.files.size() < maxFiles) sndr.files.push_back(std::move(file));
        } else if (descriptor && std::memcmp(type, "LNAM", 4) == 0 && length >= 2) {
            sndr.looping = (field[1] & 0x38) != 0;  // 0x08 loop, 0x10 and 0x20 loops with an envelope
        } else if (descriptor && std::memcmp(type, "BNAM", 4) == 0 && length >= 6) {
            sndr.attenuation = read16(field + 4) / 100.f;
        } else if (!descriptor && std::memcmp(type, "SDSC", 4) == 0 && length >= 4) {
            soun.descriptor = read32(field);
        } else if (!descriptor && std::memcmp(type, "FNAM", 4) == 0) {
            soun.file = soundFile(text(field, length));
        }
    });
    if (!whole) {
        error = "A sound record in the plugin is damaged.";
        return false;
    }
    // What a compressed record keeps counts too: thousands of short paths keep several times the bytes they came from.
    if ((flags & 0x00040000) && !charge(keptBytes(sndr, soun), error)) return false;
    if (descriptor) {
        descriptorIds_.emplace(identity(formId), descriptors_.size());
        if (!sndr.editorId.empty()) descriptorNames_.emplace(lowerAscii(sndr.editorId), descriptors_.size());
        descriptors_.push_back(std::move(sndr));
    } else {
        markerIds_.emplace(identity(formId), markers_.size());
        if (!soun.editorId.empty()) markerNames_.emplace(lowerAscii(soun.editorId), markers_.size());
        markers_.push_back(std::move(soun));
    }
    return true;
}

bool Plugin::unpack(const unsigned char* data, std::size_t size, std::vector<unsigned char>& out, std::string& error) {
    if (size < 4) {
        error = "A compressed sound record in the plugin is damaged.";
        return false;
    }
    // Counted before inflating, so a plugin of records that each claim too much is refused without the work.
    const std::size_t claimed = read32(data);
    if (claimed > recordLimit) {
        error = "A compressed sound record in the plugin is larger than F.A.P.S reads.";
        return false;
    }
    if (!charge(claimed, error)) return false;
    if (!inflateZlib(data + 4, size - 4, claimed, out)) {
        error = "A compressed sound record in the plugin is damaged.";
        return false;
    }
    return true;
}

bool Plugin::charge(std::size_t bytes, std::string& error) {
    if (bytes > packedBudget_ - packedCost_) {
        error = "The plugin's compressed sound records come to more than F.A.P.S reads from a plugin of its size.";
        return false;
    }
    packedCost_ += bytes;
    return true;
}

std::uint32_t Plugin::identity(std::uint32_t formId) const {
    const std::uint32_t own = static_cast<std::uint32_t>(masters_.size());
    const std::uint32_t top = formId >> 24;
    return ((top < own ? top : own) << 24) | (formId & 0xFFFFFFu);
}

const std::string& Plugin::owner(std::uint32_t formId) const {
    const std::size_t top = formId >> 24;
    return top < masters_.size() ? masters_[top] : name_;
}

const SoundDescriptor* Plugin::descriptor(std::string_view editorId) const {
    const auto key = lowerAscii(editorId);
    if (const auto it = descriptorNames_.find(key); it != descriptorNames_.end()) return &descriptors_[it->second];
    const auto it = markerNames_.find(key);
    if (it == markerNames_.end() || !markers_[it->second].descriptor) return nullptr;
    const auto found = descriptorIds_.find(identity(markers_[it->second].descriptor));
    return found != descriptorIds_.end() ? &descriptors_[found->second] : nullptr;
}

bool Plugin::identity(std::string_view plugin, std::uint32_t id, std::uint32_t& out) const {
    std::size_t place = masters_.size();
    if (!sameName(plugin, name_)) {
        place = 0;
        while (place < masters_.size() && !sameName(plugin, masters_[place])) ++place;
        if (place == masters_.size()) return false;  // neither this plugin nor one it builds on
    }
    out = static_cast<std::uint32_t>(place << 24) | (id & 0xFFFFFFu);
    return true;
}

const SoundDescriptor* Plugin::descriptor(std::string_view plugin, std::uint32_t id) const {
    std::uint32_t key = 0;
    if (!identity(plugin, id, key)) return nullptr;
    const auto it = descriptorIds_.find(key);
    return it != descriptorIds_.end() ? &descriptors_[it->second] : nullptr;
}

const SoundMarker* Plugin::marker(std::string_view editorId) const {
    const auto it = markerNames_.find(lowerAscii(editorId));
    return it != markerNames_.end() ? &markers_[it->second] : nullptr;
}

const SoundMarker* Plugin::marker(std::string_view plugin, std::uint32_t id) const {
    std::uint32_t key = 0;
    if (!identity(plugin, id, key)) return nullptr;
    const auto it = markerIds_.find(key);
    return it != markerIds_.end() ? &markers_[it->second] : nullptr;
}

}  // namespace faps::skyrim
