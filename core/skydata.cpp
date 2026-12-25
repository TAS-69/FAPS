#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>  // RegGetValueW, GetEnvironmentVariableW: where Skyrim and Mod Organizer keep their files
#pragma comment(lib, "advapi32.lib")

#include "skydata.h"
#include "lang.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

namespace faps::skyrim {
namespace {

constexpr std::size_t maxNearby = 48;          // roots near a scene, leaving room for Skyrim's own and MO2's
constexpr int walkUp = 8;                      // folders walked up from a scene
constexpr std::size_t maxListed = 200000;      // files listed or looked at under one folder
constexpr std::size_t maxLookedAt = 4096;      // entries looked at to tell whether a folder looks like Data
constexpr std::size_t maxChildren = 2048;      // folders looked at inside one folder
constexpr std::size_t maxInstances = 64;       // Mod Organizer instances
constexpr std::size_t maxMods = 8192;          // mods in one instance
constexpr std::size_t maxCached = 1024;        // archives or plugins kept before unused ones are let go
constexpr std::uintmax_t maxSettings = 4u << 20;  // an ini, vdf or modlist read whole

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

bool sameText(std::string_view a, std::string_view b) { return a.size() == b.size() && lowerAscii(a) == lowerAscii(b); }

bool endsWith(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string nameOf(const std::filesystem::path& path) { return path.filename().u8string(); }

// A folder's key for telling roots apart: absolute, tidy, any case.
std::wstring folderKey(const std::filesystem::path& folder) {
    std::error_code ignored;
    auto full = std::filesystem::absolute(folder, ignored);
    if (ignored) full = folder;
    auto text = full.lexically_normal().make_preferred().native();
    while (text.size() > 3 && text.back() == L'\\') text.pop_back();
    for (auto& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

// `*` and `?` as wildcards, any case.
bool matches(std::string_view name, std::string_view pattern) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    std::size_t n = 0, p = 0, star = std::string_view::npos, resume = 0;
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resume = n;
        } else if (p < pattern.size() && (pattern[p] == '?' || low(pattern[p]) == low(name[n]))) {
            ++n;
            ++p;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            n = ++resume;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::string readSettings(const std::filesystem::path& file) {
    std::error_code failed;
    const auto where = longFilePath(file);
    const auto size = std::filesystem::file_size(where, failed);
    if (failed || size > maxSettings) return {};
    std::ifstream in(where, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(in.gcount()));
    return text;
}

// The folders directly in `folder`, by name.
std::vector<std::filesystem::path> foldersIn(const std::filesystem::path& folder, std::size_t limit) {
    std::vector<std::filesystem::path> out;
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::directory_iterator(longFilePath(folder), failed);
         !failed && it != std::filesystem::directory_iterator() && seen < maxListed; it.increment(failed), ++seen) {
        std::error_code ignored;
        if (it->is_directory(ignored)) out.push_back(folder / it->path().filename());
        if (out.size() >= limit) break;
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return lowerAscii(nameOf(a)) < lowerAscii(nameOf(b)); });
    return out;
}

// The files directly in `folder` with one of `extensions` (lower case, with the dot), by name; past `limit` they are
// counted in `over` and left out.
std::vector<std::filesystem::path> filesIn(const std::filesystem::path& folder, std::initializer_list<std::string_view> extensions,
                                           std::size_t limit, std::size_t& over) {
    std::vector<std::filesystem::path> out;
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::directory_iterator(longFilePath(folder), failed);
         !failed && it != std::filesystem::directory_iterator() && seen < maxListed; it.increment(failed), ++seen) {
        std::error_code ignored;
        if (!it->is_regular_file(ignored)) continue;
        const auto name = lowerAscii(nameOf(it->path()));
        if (std::any_of(extensions.begin(), extensions.end(), [&](std::string_view type) { return endsWith(name, type); }))
            out.push_back(folder / it->path().filename());
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return lowerAscii(nameOf(a)) < lowerAscii(nameOf(b)); });
    over = out.size() > limit ? out.size() - limit : 0;
    if (over) out.resize(limit);
    return out;
}

// What a folder holds directly, for telling whether it looks like Data (and whether it may have sounds).
struct Look {
    bool data = false, sounds = false;
};
Look lookAt(const std::filesystem::path& folder) {
    Look look;
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::directory_iterator(longFilePath(folder), failed);
         !failed && it != std::filesystem::directory_iterator() && seen < maxLookedAt; it.increment(failed), ++seen) {
        std::error_code ignored;
        const auto name = lowerAscii(nameOf(it->path()));
        if (it->is_directory(ignored)) {
            if (name == "sound") look.data = look.sounds = true;
            else if (name == "skse" || name == "meshes") look.data = true;
        } else if (endsWith(name, ".bsa") || (name.rfind("osoundtracks_", 0) == 0 && endsWith(name, ".ini"))) {
            look.data = look.sounds = true;
        } else if (endsWith(name, ".esm") || endsWith(name, ".esp") || endsWith(name, ".esl")) {
            look.data = true;
        }
        if (look.sounds) break;
    }
    return look;
}

// Whether a folder (or any folder in it) holds a file.
bool anyFileUnder(const std::filesystem::path& folder) {
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(longFilePath(folder), std::filesystem::directory_options::skip_permission_denied, failed);
         !failed && it != std::filesystem::recursive_directory_iterator() && seen < maxListed; it.increment(failed), ++seen) {
        std::error_code ignored;
        if (it->is_regular_file(ignored)) return true;
    }
    return false;
}

// Archives and plugins opened this session, by path, size and time written (a file changed on disk is opened again),
// with the reason for those that couldn't be.
template <typename T>
struct Opened {
    std::shared_ptr<const T> item;
    std::string error;
};
struct Cache {
    std::mutex lock;
    std::map<std::wstring, Opened<Bsa>> archives;
    std::map<std::wstring, Opened<Plugin>> plugins;
};
Cache& cache() {
    static Cache shared;
    return shared;
}

template <typename T>
std::shared_ptr<const T> openShared(std::map<std::wstring, Opened<T>>& opened, const std::filesystem::path& file, std::string& error) {
    std::error_code failed;
    const auto where = longFilePath(file);
    const auto size = std::filesystem::file_size(where, failed);
    const auto time = failed ? std::filesystem::file_time_type() : std::filesystem::last_write_time(where, failed);
    if (failed) {
        error = "It could not be opened.";
        return nullptr;
    }
    const auto key = folderKey(file) + L"|" + std::to_wstring(size) + L"|" + std::to_wstring(time.time_since_epoch().count());
    auto& shared = cache();
    {
        std::lock_guard<std::mutex> hold(shared.lock);
        if (const auto it = opened.find(key); it != opened.end()) {
            error = it->second.error;
            return it->second.item;
        }
    }
    // Opened outside the lock, so one slow archive doesn't hold up every other root; should two threads open the same
    // file at once, the first one kept wins.
    Opened<T> made;
    try {
        auto item = std::make_shared<T>();
        if (item->open(file, made.error)) made.item = std::move(item);
    } catch (const std::exception&) {
        made.error = "There was not enough memory to open it.";
    }
    std::lock_guard<std::mutex> hold(shared.lock);
    if (opened.size() >= maxCached)
        for (auto it = opened.begin(); it != opened.end();)
            it = !it->second.item || it->second.item.use_count() == 1 ? opened.erase(it) : std::next(it);
    const auto& kept = opened.emplace(key, std::move(made)).first->second;
    error = kept.error;
    return kept.item;
}

ResolvedSound resolved(const SoundDescriptor& descriptor, const Plugin& plugin, std::size_t root) {
    ResolvedSound out;
    out.editorId = descriptor.editorId;
    out.plugin = plugin.name();
    out.root = root;
    out.files = descriptor.files;
    out.looping = descriptor.looping;
    out.attenuation = descriptor.attenuation;
    return out;
}

std::filesystem::path registryFolder(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t folder[1024]{};
    DWORD size = sizeof folder;
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, folder, &size) != ERROR_SUCCESS) return {};
    return std::filesystem::path(folder);
}

// Steam's own folder and the libraries its libraryfolders.vdf lists ("path"  "D:\\SteamLibrary").
std::vector<std::filesystem::path> steamLibraries() {
    std::vector<std::filesystem::path> steams;
    for (const auto& folder : {registryFolder(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"),
                               registryFolder(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"),
                               std::filesystem::path(L"C:/Program Files (x86)/Steam")})
        if (!folder.empty()) steams.push_back(folder);
    std::vector<std::filesystem::path> libraries;
    for (const auto& steam : steams) {
        libraries.push_back(steam);
        const auto text = readSettings(steam / L"steamapps" / L"libraryfolders.vdf");
        for (auto at = text.find("\"path\""); at != std::string::npos; at = text.find("\"path\"", at + 1)) {
            const auto open = text.find_first_not_of(" \t", at + 6);
            if (open == std::string::npos || text[open] != '"') continue;
            std::string value;
            for (auto i = open + 1; i < text.size() && text[i] != '"' && text[i] != '\n'; ++i) {
                if (text[i] == '\\' && i + 1 < text.size()) ++i;
                value += text[i];
            }
            if (!value.empty()) libraries.push_back(std::filesystem::u8path(value));
        }
    }
    return libraries;
}

void appendUtf8(std::string& out, unsigned code) {
    if (code < 0x80) {
        out += char(code);
    } else if (code < 0x800) {
        out += char(0xC0 | (code >> 6));
        out += char(0x80 | (code & 0x3F));
    } else if (code < 0xD800 || code > 0xDFFF) {
        out += char(0xE0 | (code >> 12));
        out += char(0x80 | ((code >> 6) & 0x3F));
        out += char(0x80 | (code & 0x3F));
    }
}

// A value as Qt's settings write it (Mod Organizer's ini): maybe @ByteArray(...) or in quotes, with \\, \" and \xHHHH
// escapes. A lone backslash before anything else stays, as in a path typed by hand.
std::string qtValue(std::string_view value) {
    if (value.size() >= 12 && value.substr(0, 11) == "@ByteArray(" && value.back() == ')') value = value.substr(11, value.size() - 12);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    const auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size() && (value[i + 1] == '\\' || value[i + 1] == '"')) {
            out += value[++i];
            continue;
        }
        if (value[i] == '\\' && i + 1 < value.size() && value[i + 1] == 'x') {
            unsigned code = 0;
            std::size_t digits = 0;
            while (digits < 4 && i + 2 + digits < value.size() && hex(value[i + 2 + digits]) >= 0)
                code = code * 16 + static_cast<unsigned>(hex(value[i + 2 + digits++]));
            if (digits) {
                appendUtf8(out, code);
                i += 1 + digits;
                continue;
            }
        }
        out += value[i];
    }
    return out;
}

std::string iniValue(std::string_view text, std::string_view section, std::string_view key) {
    std::string_view current;
    for (std::size_t at = 0; at < text.size();) {
        auto end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        const auto line = trim(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            current = trim(line.substr(1, line.size() - 2));
            continue;
        }
        const auto equals = line.find('=');
        if (equals != std::string_view::npos && sameText(current, section) && sameText(trim(line.substr(0, equals)), key))
            return qtValue(trim(line.substr(equals + 1)));
    }
    return {};
}

// A name from a settings file used as one folder's name: nothing that climbs out or into another folder.
bool plainName(std::string_view name) {
    return !name.empty() && name.find_first_of("\\/:") == std::string_view::npos && name.find_first_not_of(". ") != std::string_view::npos;
}

}  // namespace

bool looksLikeData(const std::filesystem::path& folder) { return lookAt(folder).data; }

// ---- Root ---------------------------------------------------------------------------------------------------------

struct Root::State {
    std::mutex lock;
    bool archivesOpened = false, pluginsOpened = false;
    std::vector<std::shared_ptr<const Bsa>> archives;
    std::vector<std::shared_ptr<const Plugin>> plugins;
    std::vector<std::string> problems;
};

Root::Root(std::filesystem::path folder) : folder_(std::move(folder)), state_(std::make_shared<State>()) {}

std::vector<std::shared_ptr<const Bsa>> Root::archives() const {
    std::lock_guard<std::mutex> hold(state_->lock);
    if (!state_->archivesOpened && !folder_.empty()) {
        std::size_t over = 0;
        for (const auto& file : filesIn(folder_, {".bsa"}, maxArchives, over)) {
            std::string why;
            if (auto archive = openShared(cache().archives, file, why)) state_->archives.push_back(std::move(archive));
            else state_->problems.push_back(nameOf(file) + ": " + why);
        }
        if (over) state_->problems.push_back(std::to_string(over) + " archives past the first " + std::to_string(maxArchives) + " were left out.");
    }
    state_->archivesOpened = true;
    return state_->archives;
}

std::vector<std::shared_ptr<const Plugin>> Root::plugins() const {
    std::lock_guard<std::mutex> hold(state_->lock);
    if (!state_->pluginsOpened && !folder_.empty()) {
        std::size_t over = 0;
        for (const auto& file : filesIn(folder_, {".esm", ".esp", ".esl"}, maxPlugins, over)) {
            std::string why;
            if (auto plugin = openShared(cache().plugins, file, why)) state_->plugins.push_back(std::move(plugin));
            else state_->problems.push_back(nameOf(file) + ": " + why);
        }
        if (over) state_->problems.push_back(std::to_string(over) + " plugins past the first " + std::to_string(maxPlugins) + " were left out.");
        std::stable_partition(state_->plugins.begin(), state_->plugins.end(), [](const auto& plugin) { return plugin->master(); });
    }
    state_->pluginsOpened = true;
    return state_->plugins;
}

std::vector<std::string> Root::problems() const {
    std::lock_guard<std::mutex> hold(state_->lock);
    return state_->problems;
}

bool Root::has(std::string_view folder) const {
    const auto key = dataPath(folder);
    if (folder_.empty() || (!key.empty() && !safeDataPath(key))) return false;
    if (anyFileUnder(key.empty() ? folder_ : folder_ / std::filesystem::u8path(key))) return true;
    const auto all = archives();
    return std::any_of(all.begin(), all.end(), [&](const auto& archive) { return archive->hasFolder(key); });
}

bool Root::contains(std::string_view path) const {
    const auto key = dataPath(path);
    if (folder_.empty() || !safeDataPath(key)) return false;
    std::error_code ignored;
    if (std::filesystem::is_regular_file(longFilePath(folder_ / std::filesystem::u8path(key)), ignored)) return true;
    const auto all = archives();
    return std::any_of(all.begin(), all.end(), [&](const auto& archive) { return archive->contains(key); });
}

std::vector<std::string> Root::list(std::string_view folder) const {
    const auto key = dataPath(folder);
    if (folder_.empty() || (!key.empty() && !safeDataPath(key))) return {};
    std::vector<std::string> out;
    const auto base = longFilePath(key.empty() ? folder_ : folder_ / std::filesystem::u8path(key));
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(base, std::filesystem::directory_options::skip_permission_denied, failed);
         !failed && it != std::filesystem::recursive_directory_iterator() && seen < maxListed; it.increment(failed), ++seen) {
        std::error_code ignored;
        if (!it->is_regular_file(ignored)) continue;
        const auto relative = it->path().lexically_relative(base).u8string();
        if (!relative.empty()) out.push_back(dataPath(key.empty() ? relative : key + "\\" + relative));
    }
    for (const auto& archive : archives()) {
        auto listed = archive->list(key);
        if (listed.size() > maxListed - std::min(maxListed, out.size())) break;
        out.insert(out.end(), std::make_move_iterator(listed.begin()), std::make_move_iterator(listed.end()));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool Root::read(std::string_view path, std::vector<unsigned char>& out, std::string& error) const {
    out.clear();
    const auto key = dataPath(path);
    if (!safeDataPath(key)) {
        error = TR_SAY("\"{file}\" isn't a path inside Skyrim's Data folder.", {"file", path});
        return false;
    }
    if (folder_.empty()) {
        error = TR_SAY("{file} is not there.", {"file", key});
        return false;
    }
    std::error_code failed;
    const auto loose = longFilePath(folder_ / std::filesystem::u8path(key));
    if (std::filesystem::is_regular_file(loose, failed)) {
        const auto size = std::filesystem::file_size(loose, failed);
        if (failed) {
            error = TR_SAY("{file} could not be opened.", {"file", key});
            return false;
        }
        if (size > maxDataFile) {
            error = TR_SAY("{file} is larger than F.A.P.S takes from Skyrim's data.", {"file", key});
            return false;
        }
        try {
            out.resize(static_cast<std::size_t>(size));
            std::ifstream in(loose, std::ios::binary);
            if (in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()))) return true;
        } catch (const std::exception&) {
        }
        out.clear();
        error = TR_SAY("{file} could not be read.", {"file", key});
        return false;
    }
    std::string first;
    for (const auto& archive : archives()) {
        if (!archive->contains(key)) continue;
        std::string why;
        if (archive->read(key, out, why)) return true;
        // Translators: a file inside one of Skyrim's archives (.bsa), and what is wrong with it.
        if (first.empty()) first = TR_SAY("{file} in {archive}: {why}", {"file", key}, {"archive", nameOf(archive->file())}, lang::inner("why", why));
    }
    error = first.empty() ? TR_SAY("{file} is not in {folder}.", {"file", key}, {"folder", folder_.u8string()}) : first;
    return false;
}

std::filesystem::path Root::origin(std::string_view path) const {
    const auto key = dataPath(path);
    if (folder_.empty() || !safeDataPath(key)) return {};
    std::error_code ignored;
    const auto loose = folder_ / std::filesystem::u8path(key);
    if (std::filesystem::is_regular_file(longFilePath(loose), ignored)) return loose;
    for (const auto& archive : archives())
        if (archive->contains(key)) return archive->file();
    return {};
}

std::string Root::soundFile(std::string_view path) const {
    const auto key = dataPath(path);
    if (contains(key)) return key;
    const auto dot = key.rfind('.');
    if (dot == std::string::npos || key.find('\\', dot) != std::string::npos) return {};
    const auto type = key.substr(dot);
    if (type != ".wav" && type != ".xwm" && type != ".fuz") return {};
    for (const char* other : {".xwm", ".fuz", ".wav"}) {
        if (type == other) continue;
        auto candidate = key.substr(0, dot) + other;
        if (contains(candidate)) return candidate;
    }
    return {};
}

std::vector<std::string> Root::top(std::string_view pattern) const {
    std::vector<std::string> out;
    if (folder_.empty()) return out;
    std::error_code failed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::directory_iterator(longFilePath(folder_), failed);
         !failed && it != std::filesystem::directory_iterator() && seen < maxListed; it.increment(failed), ++seen) {
        std::error_code ignored;
        if (!it->is_regular_file(ignored)) continue;
        auto name = nameOf(it->path());
        if (matches(name, pattern)) out.push_back(std::move(name));
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return lowerAscii(a) < lowerAscii(b); });
    return out;
}

// ---- Data ---------------------------------------------------------------------------------------------------------

Data::Data(const std::vector<std::filesystem::path>& folders) {
    std::set<std::wstring> seen;
    for (const auto& folder : folders) {
        if (roots_.size() >= maxRoots) break;
        std::error_code ignored;
        if (folder.empty() || !std::filesystem::is_directory(longFilePath(folder), ignored)) continue;
        if (seen.insert(folderKey(folder)).second) roots_.emplace_back(folder);
    }
}

Data Data::around(const std::filesystem::path& packData, const std::filesystem::path& sceneFile) {
    auto folders = nearbyRoots(packData, sceneFile);
    if (auto skyrim = skyrimData(); !skyrim.empty()) folders.push_back(std::move(skyrim));
    for (auto& mod : modOrganizerMods()) folders.push_back(std::move(mod));
    return Data(folders);
}

const Root* Data::first(std::string_view folder) const {
    for (const auto& root : roots_)
        if (root.has(folder)) return &root;
    return nullptr;
}

const Root* Data::holding(std::string_view path, std::string* found, const Root* prefer) const {
    const auto look = [&](const Root& root) {
        auto file = root.soundFile(path);
        if (file.empty()) return false;
        if (found) *found = std::move(file);
        return true;
    };
    if (prefer && look(*prefer)) return prefer;
    for (const auto& root : roots_)
        if (&root != prefer && look(root)) return &root;
    return nullptr;
}

std::optional<ResolvedSound> Data::follow(const SoundMarker& marker, const Plugin& plugin, std::size_t root) const {
    if (marker.descriptor) {
        const auto& owner = plugin.owner(marker.descriptor);
        // The marker's own root first, then the rest in order; in each, the plugin that loads last wins.
        for (std::size_t pass = 0; pass <= roots_.size(); ++pass) {
            const auto at = pass == 0 ? root : pass - 1;
            if ((pass > 0 && at == root) || at >= roots_.size()) continue;
            const auto plugins = roots_[at].plugins();
            for (auto it = plugins.rbegin(); it != plugins.rend(); ++it)
                if (const auto* found = (*it)->descriptor(owner, marker.descriptor)) return resolved(*found, **it, at);
        }
    }
    if (marker.file.empty()) return std::nullopt;
    ResolvedSound out;
    out.editorId = marker.editorId;
    out.plugin = plugin.name();
    out.root = root;
    out.files.push_back(marker.file);
    return out;
}

std::optional<ResolvedSound> Data::sound(std::string_view editorId) const {
    for (std::size_t at = 0; at < roots_.size(); ++at) {
        const auto plugins = roots_[at].plugins();
        for (auto it = plugins.rbegin(); it != plugins.rend(); ++it) {
            if (const auto* descriptor = (*it)->descriptor(editorId)) return resolved(*descriptor, **it, at);
            if (const auto* marker = (*it)->marker(editorId))
                if (auto found = follow(*marker, **it, at)) return found;
        }
    }
    return std::nullopt;
}

std::optional<ResolvedSound> Data::sound(std::string_view plugin, std::uint32_t formId) const {
    for (std::size_t at = 0; at < roots_.size(); ++at) {
        const auto plugins = roots_[at].plugins();
        for (auto it = plugins.rbegin(); it != plugins.rend(); ++it) {
            if (const auto* descriptor = (*it)->descriptor(plugin, formId)) return resolved(*descriptor, **it, at);
            if (const auto* marker = (*it)->marker(plugin, formId))
                if (auto found = follow(*marker, **it, at)) return found;
        }
    }
    return std::nullopt;
}

// ---- finding the roots --------------------------------------------------------------------------------------------

std::vector<std::filesystem::path> nearbyRoots(const std::filesystem::path& packData, const std::filesystem::path& sceneFile) {
    std::vector<std::filesystem::path> out;
    std::set<std::wstring> seen;
    const auto add = [&](const std::filesystem::path& folder) {
        if (out.size() < maxNearby && seen.insert(folderKey(folder)).second) out.push_back(folder);
    };
    std::error_code ignored;
    if (!packData.empty()) {
        auto data = std::filesystem::absolute(packData, ignored).lexically_normal();
        if (data.filename().empty()) data = data.parent_path();
        // skyrim::Clips::folder is the animations folder itself: the Data folder holding it is four up.
        auto up = data;
        bool animations = true;
        for (const char* part : {"animations", "character", "actors", "meshes"}) {
            if (lowerAscii(nameOf(up)) != part) {
                animations = false;
                break;
            }
            up = up.parent_path();
        }
        if (animations) data = up;
        if (std::filesystem::is_directory(longFilePath(data), ignored)) add(data);
    }
    if (!sceneFile.empty()) {
        auto folder = std::filesystem::absolute(sceneFile, ignored).lexically_normal();
        if (folder.filename().empty()) folder = folder.parent_path();
        if (!std::filesystem::is_directory(longFilePath(folder), ignored)) folder = folder.parent_path();
        for (int level = 0; level < walkUp && out.size() < maxNearby; ++level) {
            if (folder.empty() || !folder.has_relative_path()) break;  // the drive's top isn't searched
            if (looksLikeData(folder)) add(folder);
            for (const auto& child : foldersIn(folder, maxChildren))
                if (looksLikeData(child)) add(child);
            const auto parent = folder.parent_path();
            if (parent == folder) break;
            folder = parent;
        }
    }
    return out;
}

std::filesystem::path skyrimData() {
    std::error_code ignored;
    for (const auto* key : {L"SOFTWARE\\WOW6432Node\\Bethesda Softworks\\Skyrim Special Edition",
                            L"SOFTWARE\\Bethesda Softworks\\Skyrim Special Edition"}) {
        const auto folder = registryFolder(HKEY_LOCAL_MACHINE, key, L"installed path");
        if (!folder.empty() && std::filesystem::is_directory(folder / L"Data", ignored)) return folder / L"Data";
    }
    for (const auto& library : steamLibraries()) {
        const auto data = library / L"steamapps" / L"common" / L"Skyrim Special Edition" / L"Data";
        if (std::filesystem::is_directory(data, ignored)) return data;
    }
    return {};
}

std::vector<std::filesystem::path> modOrganizerMods(const std::filesystem::path& instances) {
    auto where = instances;
    if (where.empty()) {
        wchar_t local[1024]{};
        const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 1024);
        if (!length || length >= 1024) return {};
        where = std::filesystem::path(local) / L"ModOrganizer";
    }
    std::vector<std::filesystem::path> out;
    std::error_code ignored;
    for (const auto& instance : foldersIn(where, maxInstances)) {
        const auto ini = readSettings(instance / L"ModOrganizer.ini");
        if (ini.empty()) continue;
        const auto game = lowerAscii(iniValue(ini, "General", "gameName"));
        if (!game.empty() && game.find("skyrim") == std::string::npos) continue;  // another game's mods
        auto base = instance;
        if (const auto value = iniValue(ini, "Settings", "base_directory"); !value.empty()) {
            const auto folder = std::filesystem::u8path(value);
            base = (folder.is_absolute() ? folder : instance / folder).lexically_normal();
        }
        const auto setting = [&](const char* key, const wchar_t* fallback) {
            auto value = iniValue(ini, "Settings", key);
            if (value.empty()) return base / fallback;
            if (const auto at = lowerAscii(value).find("%base_dir%"); at != std::string::npos)
                value = value.substr(0, at) + base.u8string() + value.substr(at + 10);
            const auto folder = std::filesystem::u8path(value);
            return (folder.is_absolute() ? folder : base / folder).lexically_normal();  // MO2 writes "/"
        };
        const auto mods = setting("mod_directory", L"mods"), profiles = setting("profiles_directory", L"profiles"),
                   overwrite = setting("overwrite_directory", L"overwrite");
        auto profile = iniValue(ini, "General", "selected_profile");
        if (!plainName(profile)) profile = "Default";

        std::vector<std::filesystem::path> found;
        if (looksLikeData(overwrite)) found.push_back(overwrite);
        const auto list = readSettings(profiles / std::filesystem::u8path(profile) / L"modlist.txt");
        if (!list.empty()) {
            // Enabled mods are "+Name", highest priority first; "-" is a disabled one, "*" one MO2 doesn't manage.
            std::size_t mod = 0;
            for (std::size_t at = 0; at < list.size() && mod < maxMods;) {
                auto end = list.find('\n', at);
                if (end == std::string::npos) end = list.size();
                const auto line = trim(std::string_view(list).substr(at, end - at));
                at = end + 1;
                if (line.size() < 2 || line.front() != '+' || !plainName(trim(line.substr(1)))) continue;
                ++mod;
                const auto folder = mods / std::filesystem::u8path(std::string(trim(line.substr(1))));
                if (std::filesystem::is_directory(longFilePath(folder), ignored) && looksLikeData(folder)) found.push_back(folder);
            }
        } else {
            for (const auto& folder : foldersIn(mods, maxMods))
                if (looksLikeData(folder)) found.push_back(folder);
        }
        std::stable_partition(found.begin(), found.end(), [](const auto& folder) { return lookAt(folder).sounds; });
        out.insert(out.end(), found.begin(), found.end());
    }
    return out;
}

}  // namespace faps::skyrim
