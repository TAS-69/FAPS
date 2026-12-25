#include "archive.h"
#include "lang.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

// Ported from FAPS (startup.cpp and motion_clip.cpp, Zero-Clause BSD, by
// TAS-69): the .pamt index reader and the LZ4 block decoder.
namespace faps::archive {
namespace {

constexpr std::size_t maxFileSize = 256u * 1024 * 1024;

bool archiveFolder(const std::filesystem::path& path) {
    const auto name = path.filename().wstring();
    return name.size() == 4 && std::all_of(name.begin(), name.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

class IndexFile {
public:
    explicit IndexFile(const std::filesystem::path& path) : folder_(path.parent_path()) {
        const auto stem = path.stem().wstring();
        if (stem.empty() || stem.size() > 8 ||
            !std::all_of(stem.begin(), stem.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
            throw std::runtime_error("Invalid PAMT archive number");
        first_ = static_cast<unsigned>(std::stoul(stem));
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        if (size < 0 || size > 128 * 1024 * 1024) throw std::runtime_error("Invalid PAMT size");
        bytes_.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(bytes_.data(), static_cast<std::streamsize>(bytes_.size())))
            throw std::runtime_error("Unreadable PAMT index");
    }

    void collect(const std::vector<std::string>& extensions, const std::function<bool(std::string_view)>& keep,
                 Index& output) {
        skip(4);
        const auto chunks = word();
        if (chunks > 4096) throw std::runtime_error("Invalid PAMT chunk count");
        skip(8);
        skip(chunks ? chunks * 12 - 4 : 0);

        const auto folderBytes = word();
        const auto folderStart = position_;
        skip(folderBytes);
        const auto nodeBytes = word();
        const auto nodeStart = position_;
        skip(nodeBytes);
        const auto folders = word();
        if (folders > remaining() / 16) throw std::runtime_error("Invalid PAMT folders");
        const auto folderRecords = position_;
        skip(static_cast<std::size_t>(folders) * 16);

        if (!chunks && !folderBytes && !nodeBytes && !folders && remaining() == 5 && bytes_[position_] == 1 &&
            bytes_[position_ + 1] == 0 && bytes_[position_ + 2] == 0 && bytes_[position_ + 3] == 0 &&
            bytes_[position_ + 4] == 0)
            return;
        if ((folderBytes && bytes_[folderStart] != 0) || (!folderBytes && (!nodeBytes || bytes_[nodeStart] != 0)))
            throw std::runtime_error("Unsupported PAMT layout");

        const auto records = word();
        const auto start = position_;
        if (records > remaining() / 20) throw std::runtime_error("Invalid PAMT record count");
        skip(static_cast<std::size_t>(records) * 20);
        const auto size = word();
        if (!size || size != remaining() || bytes_.back() != '\0') throw std::runtime_error("Invalid PAMT extensions");

        std::array<std::string_view, 256> wanted{};
        std::size_t count = 0;
        while (remaining()) {
            if (count == wanted.size()) throw std::runtime_error("Invalid PAMT extension count");
            const auto first = position_;
            while (bytes_[position_] != '\0') ++position_;
            const std::string_view type(bytes_.data() + first, position_ - first);
            if (std::find(extensions.begin(), extensions.end(), type) != extensions.end()) wanted[count] = type;
            ++count;
            ++position_;
        }
        if (std::none_of(wanted.begin(), wanted.end(), [](auto type) { return !type.empty(); })) return;

        const auto folderTree = nameTree(folderStart, folderBytes);
        const auto nodeTree = nameTree(nodeStart, nodeBytes);
        std::vector<std::string> folderNames{std::string()};
        std::vector<std::size_t> fileFolders(records, 0);
        position_ = folderRecords;
        for (std::uint32_t row = 0; row < folders; ++row) {
            skip(4);
            const auto ref = word();
            const auto first = word();
            const auto length = word();
            if (first > records || length > records - first) throw std::runtime_error("Invalid PAMT folder range");
            folderNames.push_back(pathFor(folderTree, ref));
            std::fill_n(fileFolders.begin() + first, length, folderNames.size() - 1);
        }

        position_ = start;
        std::unordered_map<unsigned, std::shared_ptr<const std::filesystem::path>> archives;
        for (std::uint32_t index = 0; index < records; ++index) {
            const auto ref = word();
            const auto offset = word(), stored = word(), decoded = word(), flags = word();
            const auto type = flags >> 24;
            if (type >= count) throw std::runtime_error("Invalid PAMT extension reference");
            if (wanted[type].empty()) continue;
            auto path = folderNames[fileFolders[index]];
            if (!path.empty() && path.back() != '/') path += '/';
            path += pathFor(nodeTree, ref);
            path += wanted[type];
            while (!path.empty() && path.front() == '/') path.erase(0, 1);
            if (!keep(path)) continue;
            const auto chunk = flags & 0xffff;
            auto& file = archives[chunk];
            if (!file)
                file = std::make_shared<const std::filesystem::path>(folder_ /
                                                                     (std::to_string(first_ + chunk) + ".paz"));
            output[std::move(path)] = {file, offset, stored, decoded, static_cast<std::uint8_t>((flags >> 16) & 15), static_cast<std::uint8_t>((flags >> 20) & 15)};
        }
    }

private:
    struct Name {
        std::size_t parent;
        std::string_view text;
    };
    using NameTree = std::unordered_map<std::size_t, Name>;
    static constexpr auto noParent = (std::numeric_limits<std::size_t>::max)();

    NameTree nameTree(std::size_t start, std::size_t size) const {
        NameTree tree;
        auto cursor = start;
        const auto end = start + size;
        while (cursor < end) {
            const auto offset = cursor - start;
            std::uint64_t distance = 0;
            bool done = false;
            for (unsigned shift = 0; shift < 35 && cursor < end; shift += 7) {
                const auto value = static_cast<unsigned char>(bytes_[cursor++]);
                distance |= static_cast<std::uint64_t>(value & 0x7f) << shift;
                if (!(value & 0x80)) {
                    done = true;
                    break;
                }
            }
            if (!done || cursor == end || distance > offset) throw std::runtime_error("Invalid PAMT parent");
            const auto length = static_cast<unsigned char>(bytes_[cursor++]);
            if (length > end - cursor) throw std::runtime_error("Invalid PAMT name");
            const auto parent = distance ? offset - static_cast<std::size_t>(distance) : noParent;
            tree.emplace(offset, Name{parent, {bytes_.data() + cursor, length}});
            cursor += length;
        }
        return tree;
    }

    static std::string pathFor(const NameTree& tree, std::size_t ref) {
        if (tree.empty() || ref == 0xffffffff) return {};  // no name (one 2.06 index has these)
        std::array<std::string_view, 64> parts{};
        std::size_t depth = 0;
        while (ref != noParent && depth < parts.size()) {
            const auto node = tree.find(ref);
            if (node == tree.end()) throw std::runtime_error("Invalid PAMT name reference");
            parts[depth++] = node->second.text;
            ref = node->second.parent;
        }
        if (ref != noParent) throw std::runtime_error("PAMT name nesting too deep");
        std::string result;
        while (depth) result += parts[--depth];
        return result;
    }

    std::size_t remaining() const { return bytes_.size() - position_; }
    void skip(std::size_t amount) {
        if (amount > remaining()) throw std::runtime_error("Truncated PAMT index");
        position_ += amount;
    }
    std::uint32_t word() {
        const auto start = position_;
        skip(sizeof(std::uint32_t));
        std::uint32_t value = 0;
        std::memcpy(&value, bytes_.data() + start, sizeof(value));
        return value;
    }

    std::vector<char> bytes_;
    std::filesystem::path folder_;
    unsigned first_ = 0;
    std::size_t position_ = 0;
};

std::vector<unsigned char> decompressBlock(const std::vector<unsigned char>& bytes, std::size_t expected) {
    std::vector<unsigned char> output;
    output.reserve(expected);
    std::size_t from = 0;
    const auto extend = [&](std::size_t length) {
        if (length == 15) {
            unsigned char more = 0;
            do {
                if (from == bytes.size()) throw std::runtime_error(TR_MARK("Truncated LZ4 length"));
                more = bytes[from++];
                length += more;
                if (length > expected) throw std::runtime_error(TR_MARK("Invalid LZ4 length"));
            } while (more == 255);
        }
        return length;
    };
    while (from < bytes.size()) {
        const auto token = bytes[from++];
        const auto literals = extend(token >> 4);
        if (literals > bytes.size() - from || literals > expected - output.size())
            throw std::runtime_error(TR_MARK("Invalid LZ4 literal run"));
        output.insert(output.end(), bytes.begin() + from, bytes.begin() + from + literals);
        from += literals;
        if (from == bytes.size()) break;
        if (bytes.size() - from < 2) throw std::runtime_error(TR_MARK("Truncated LZ4 match"));
        const auto distance = static_cast<std::size_t>(bytes[from] | (bytes[from + 1] << 8));
        from += 2;
        const auto length = extend(token & 15) + 4;
        if (!distance || distance > output.size() || length > expected - output.size())
            throw std::runtime_error(TR_MARK("Invalid LZ4 match"));
        for (std::size_t i = 0; i < length; ++i) output.push_back(output[output.size() - distance]);
    }
    if (output.size() != expected) throw std::runtime_error(TR_MARK("The archive entry did not decode to its indexed size"));
    return output;
}

}  // namespace

Index scan(const std::filesystem::path& gameRoot, const std::vector<std::string>& extensions,
           const std::function<bool(std::string_view path)>& keep, unsigned* unreadable) {
    Index output;
    unsigned failed = 0;
    std::error_code error;
    for (const auto& folder : std::filesystem::directory_iterator(gameRoot, error)) {
        if (!folder.is_directory(error) || !archiveFolder(folder.path())) continue;
        for (const auto& file : std::filesystem::directory_iterator(folder.path(), error)) {
            if (!file.is_regular_file(error) || file.path().extension() != L".pamt") continue;
            try {
                IndexFile(file.path()).collect(extensions, keep, output);
            } catch (const std::exception&) {
                ++failed;
            }
        }
    }
    if (unreadable) *unreadable = failed;
    return output;
}

std::vector<std::filesystem::path> roots(const std::filesystem::path& game) {
    std::vector<std::filesystem::path> all;
    std::error_code error;
    for (std::filesystem::directory_iterator dlc(game / L"dlc", error), end; !error && dlc != end; dlc.increment(error))
        if (std::error_code none; dlc->is_directory(none)) all.push_back(dlc->path());
    std::sort(all.begin(), all.end());
    all.insert(all.begin(), game);
    return all;
}

std::vector<Listed> scanList(const std::filesystem::path& gameRoot, const std::vector<std::string>& extensions,
                             const std::function<bool(std::string_view path)>& keep, unsigned* unreadable) {
    std::vector<Listed> output;
    std::vector<std::filesystem::path> folders;
    unsigned failed = 0;
    std::error_code error;
    for (const auto& folder : std::filesystem::directory_iterator(gameRoot, error))
        if (folder.is_directory(error) && archiveFolder(folder.path())) folders.push_back(folder.path());
    std::sort(folders.begin(), folders.end());
    for (const auto& folder : folders)
        for (const auto& file : std::filesystem::directory_iterator(folder, error)) {
            if (!file.is_regular_file(error) || file.path().extension() != L".pamt") continue;
            try {
                Index one;
                IndexFile(file.path()).collect(extensions, keep, one);
                for (auto& [path, entry] : one) output.push_back({folder.filename().string(), path, std::move(entry)});
            } catch (const std::exception&) {
                ++failed;
            }
        }
    if (unreadable) *unreadable = failed;
    return output;
}

std::vector<unsigned char> decodeLz4(const std::vector<unsigned char>& bytes, std::size_t expected) {
    if (expected > maxFileSize) throw std::runtime_error(TR_MARK("The archive entry has invalid bounds"));
    return decompressBlock(bytes, expected);
}

std::vector<unsigned char> readStored(const Entry& entry) {
    if (!entry.file) throw std::runtime_error(TR_MARK("The archive entry has no file"));
    std::ifstream stream(*entry.file, std::ios::binary | std::ios::ate);
    const auto size = stream.tellg();
    if (size < 0) throw std::runtime_error(TR_MARK("The archive could not be opened"));
    if (!entry.stored || entry.stored > maxFileSize || !entry.decoded || entry.decoded > maxFileSize ||
        entry.offset > static_cast<std::uint64_t>(size) ||
        entry.stored > static_cast<std::uint64_t>(size) - entry.offset)
        throw std::runtime_error(TR_MARK("The archive entry has invalid bounds"));
    std::vector<unsigned char> bytes(entry.stored);
    stream.seekg(static_cast<std::streamoff>(entry.offset));
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error(TR_MARK("The archive entry could not be read"));
    return bytes;
}

std::vector<unsigned char> read(const Entry& entry) {
    auto bytes = readStored(entry);
    if (entry.stored == entry.decoded) return bytes;
    if (entry.codec != 2) throw std::runtime_error(TR_MARK("The archive entry uses an unsupported compression"));
    return decompressBlock(bytes, entry.decoded);
}

}  // namespace faps::archive
