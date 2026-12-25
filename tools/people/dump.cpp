// Copies what the game's own files say about its people out for people.py to read: the character tables, which looks each
// character has, and the looks themselves (stored enciphered); the game's and each DLC's. Built with F.A.P.S's own
// archive reader and core\crypt.h. Only reads the game. dump.exe <game folder> <out folder>
// Anything missing, unreadable or there twice is an error: a list made from half the files would look like a whole one.
#include "../../core/archive.h"
#include "../../core/crypt.h"
#include <cstdio>
#include <fstream>
#include <map>
#include <set>

using namespace faps;

namespace {
bool ends(std::string_view path, std::string_view end) { return path.size() >= end.size() && path.substr(path.size() - end.size()) == end; }

// The tables and looks of one set of archives. `prefix` goes before the tables' names.
bool take(const std::filesystem::path& root, const std::filesystem::path& out, const std::string& prefix, std::ofstream& file, std::size_t& looks) {
    unsigned unreadable = 0;
    const auto rows = archive::scanList(root, {".staticinfoheader", ".staticinfobody", ".app_xml"}, [&](std::string_view path) {
        if (ends(path, ".app_xml")) return true;
        const auto name = path.substr(path.rfind('/') + 1);
        return name.rfind("characterinfo.", 0) == 0 || name.rfind("characterappearanceindexinfo.", 0) == 0;
    }, &unreadable);
    if (unreadable) {
        std::printf("ERROR: %u indexes of %s could not be read\n", unreadable, root.string().c_str());
        return false;
    }
    std::map<std::string, const archive::Entry*> each;
    std::set<std::string> tables;
    for (const auto& row : rows) {
        if (ends(row.path, ".app_xml")) {
            each[row.path] = &row.entry;
            continue;
        }
        const auto name = row.path.substr(row.path.rfind('/') + 1);
        std::printf("%s%s from folder %s\n", prefix.c_str(), name.c_str(), row.folder.c_str());
        if (!tables.insert(name).second) {
            std::printf("ERROR: %s is there twice: a mod is mounted that changes it. Take it out first.\n", name.c_str());
            return false;
        }
        const auto bytes = archive::read(row.entry);
        std::ofstream(out / (prefix + name), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    if (tables.size() != 4) {
        std::printf("ERROR: %zu of the 4 tables of %s found\n", tables.size(), root.string().c_str());
        return false;
    }
    for (const auto& [path, entry] : each) {
        const auto stored = archive::readStored(*entry);
        std::string text(stored.begin(), stored.end());
        hexcrypt::decrypt(text, path.substr(path.rfind('/') + 1));
        std::vector<unsigned char> bytes(text.begin(), text.end());
        if (entry->stored != entry->decoded) bytes = archive::decodeLz4(bytes, entry->decoded);
        file << path << '\t' << bytes.size() << '\n';
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    looks += each.size();
    return true;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 1;
    try {
        const std::filesystem::path game = argv[1], out = argv[2];
        std::filesystem::create_directories(out);
        std::ofstream file(out / "looks.txt", std::ios::binary);
        std::size_t looks = 0;
        if (!take(game, out, "game.", file, looks)) return 1;
        if (std::filesystem::is_directory(game / "dlc"))
            for (const auto& dlc : std::filesystem::directory_iterator(game / "dlc"))
                if (dlc.is_directory() && !take(dlc.path(), out, dlc.path().filename().string() + ".", file, looks)) return 1;
        if (looks < 1000) {
            std::printf("ERROR: only %zu looks\n", looks);
            return 1;
        }
        std::printf("%zu looks\n", looks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("ERROR: %s\n", e.what());
        return 1;
    }
}
