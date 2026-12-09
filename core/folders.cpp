#include "folders.h"

#include "json.h"

#include <algorithm>
#include <cctype>

namespace faps::folders {

std::string tidyName(const std::string& name) {
    std::string out;
    for (const char c : name)
        if (c != '/' && c != '\\' && static_cast<unsigned char>(c) >= 0x20) out += c;
    const auto first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    out = out.substr(first, out.find_last_not_of(' ') - first + 1);
    if (out.size() > 48) {
        out.resize(48);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();  // not mid-character
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
        while (!out.empty() && out.back() == ' ') out.pop_back();
    }
    return out;
}

std::string nameOf(const std::string& path) {
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string parentOf(const std::string& path) {
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}
bool exists(const Library& library, const std::string& path) {
    return std::find(library.folders.begin(), library.folders.end(), path) != library.folders.end();
}
bool within(const std::string& path, const std::string& folder) {
    return path == folder || (path.size() > folder.size() && path.compare(0, folder.size(), folder) == 0 && path[folder.size()] == '/');
}

namespace {
std::string join(const std::string& parent, const std::string& name) { return parent.empty() ? name : parent + "/" + name; }
// Parents before their folders, each parent's folders by name.
void order(Library& library) {
    std::sort(library.folders.begin(), library.folders.end());
    library.folders.erase(std::unique(library.folders.begin(), library.folders.end()), library.folders.end());
}
}

bool add(Library& library, const std::string& parent, const std::string& name, std::string& made) {
    const auto tidy = tidyName(name);
    if (tidy.empty() || (!parent.empty() && !exists(library, parent))) return false;
    made = join(parent, tidy);
    for (int n = 2; exists(library, made); ++n) made = join(parent, tidy + " " + std::to_string(n));
    library.folders.push_back(made);
    order(library);
    return true;
}

bool rename(Library& library, const std::string& path, const std::string& name, std::string& renamed) {
    const auto tidy = tidyName(name);
    if (tidy.empty() || !exists(library, path)) return false;
    renamed = join(parentOf(path), tidy);
    if (renamed == path) return true;
    if (exists(library, renamed)) return false;
    const auto moved = [&](const std::string& p) { return renamed + p.substr(path.size()); };
    for (auto& folder : library.folders)
        if (within(folder, path)) folder = moved(folder);
    for (auto& [pack, folder] : library.packs)
        if (within(folder, path)) folder = moved(folder);
    order(library);
    return true;
}

bool remove(Library& library, const std::string& path) {
    if (!exists(library, path)) return false;
    library.folders.erase(std::remove_if(library.folders.begin(), library.folders.end(), [&](const std::string& f) { return within(f, path); }),
                          library.folders.end());
    for (auto it = library.packs.begin(); it != library.packs.end();) it = within(it->second, path) ? library.packs.erase(it) : std::next(it);
    return true;
}

bool move(Library& library, const std::string& pack, const std::string& path) {
    if (pack.empty()) return false;
    if (path.empty()) {
        library.packs.erase(pack);
        return true;
    }
    if (!exists(library, path)) return false;
    library.packs[pack] = path;
    return true;
}

std::string folderOf(const Library& library, const std::string& pack) {
    const auto found = library.packs.find(pack);
    return found == library.packs.end() ? std::string() : found->second;
}

std::vector<std::string> children(const Library& library, const std::string& parent) {
    std::vector<std::string> out;
    for (const auto& folder : library.folders)
        if (parentOf(folder) == parent) out.push_back(folder);
    return out;
}

std::string write(const Library& library) {
    json::Writer w;
    w.beginObject();
    w.key("format");
    w.value(std::int64_t{1});
    w.key("folders");
    w.beginArray();
    for (const auto& folder : library.folders) w.value(folder);
    w.endArray();
    w.key("packs");
    w.beginObject();
    for (const auto& [pack, folder] : library.packs) {
        w.key(pack);
        w.value(folder);
    }
    w.endObject();
    w.endObject();
    return w.text() + "\n";
}

Library read(const std::string& text) {
    Library library;
    json::Value root;
    std::string error;
    if (!json::parse(text, root, error) || !root.isObject()) return library;
    if (const auto* folders = root.find("folders"); folders && folders->isArray())
        for (const auto& f : folders->array) {
            if (!f.isString()) continue;
            // Each name along the path tidied; parents a file left out are put in.
            std::string path, rest = f.string;
            bool good = true;
            while (good && !rest.empty()) {
                const auto slash = rest.find('/');
                const auto name = tidyName(rest.substr(0, slash));
                good = !name.empty();
                path = path.empty() ? name : path + "/" + name;
                if (good) library.folders.push_back(path);
                rest = slash == std::string::npos ? std::string() : rest.substr(slash + 1);
            }
        }
    order(library);
    if (const auto* packs = root.find("packs"); packs && packs->isObject())
        for (const auto& [pack, folder] : packs->object)
            if (folder.isString() && !pack.empty() && exists(library, folder.string)) library.packs[pack] = folder.string;
    return library;
}

}
