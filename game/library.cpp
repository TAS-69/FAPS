#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "library.h"

#include "sound.h"
#include "stage.h"
#include "../core/json.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>

namespace faps::library {
namespace {

std::filesystem::path homeFolder;
std::mutex girthLock;
std::map<std::string, Girth> girths;

std::string newId() {
    GUID id{};
    char text[40]{};
    if (SUCCEEDED(CoCreateGuid(&id)))
        std::snprintf(text, sizeof text, "%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", id.Data1, id.Data2, id.Data3, id.Data4[0], id.Data4[1],
            id.Data4[2], id.Data4[3], id.Data4[4], id.Data4[5], id.Data4[6], id.Data4[7]);
    return text;
}

std::filesystem::path freeFolder(const std::string& name) {
    const auto base = safeName(name);
    std::error_code ignored;
    for (int n = 1; n < 10000; ++n) {
        const auto folder = packsFolder() / std::filesystem::u8path(n == 1 ? base : base + " " + std::to_string(n));
        if (!std::filesystem::exists(folder, ignored)) return folder;
    }
    return packsFolder() / std::filesystem::u8path(base + " " + newId());
}

// A name not yet used in a folder, keeping the extension.
std::string freeFile(const std::filesystem::path& folder, const std::string& stem, const std::string& type) {
    auto base = safeName(stem);
    std::error_code ignored;
    for (int n = 1; n < 10000; ++n) {
        const auto name = (n == 1 ? base : base + " " + std::to_string(n)) + type;
        if (!std::filesystem::exists(folder / std::filesystem::u8path(name), ignored)) return name;
    }
    return newId() + type;
}

Clip clipFor(const Motion& motion, const std::string& file, int role, float at, bool shared) {
    Clip clip;
    clip.role = role;
    clip.motion = file;
    clip.name = motion.name;
    clip.start = at;
    // A single pose holds for a few seconds.
    clip.length = motion.duration() > .05f ? motion.duration() : 5.f;
    clip.shared = shared;
    return clip;
}

std::string storeMotion(const std::filesystem::path& folder, const Motion& motion, std::string& error) {
    std::error_code ignored;
    std::filesystem::create_directories(folder / L"motions", ignored);
    const auto name = freeFile(folder / L"motions", motion.name, ".motion");
    if (!writeMotion(folder / L"motions" / std::filesystem::u8path(name), motion)) {
        error = "The animation could not be saved. Check the disk has room.";
        return {};
    }
    return name;
}

// The number of characters a file animates at once: its motions share takes when they share a length.
std::size_t charactersIn(const MotionFile& file) {
    if (!file.shared) return 1;
    std::size_t count = 1;
    while (count < file.motions.size() && file.motions[count]->frames == file.motions[0]->frames) ++count;
    return count;
}

Result finish(const std::filesystem::path& folder, Pack pack) {
    Result result;
    pack.tidy();
    if (!savePack(folder, pack, result.error)) return result;
    result.folder = folder;
    result.pack = std::move(pack);
    return result;
}

}

void setHome(const std::filesystem::path& value) {
    homeFolder = value;
    std::error_code ignored;
    for (const auto& folder : {packsFolder(), exportsFolder(), dropFolder()}) std::filesystem::create_directories(folder, ignored);
    std::ifstream in(value / L"Bodies.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    json::Value root;
    std::string error;
    if (text.empty() || !json::parse(text, root, error) || !root.isObject()) return;
    std::lock_guard lock(girthLock);
    for (const auto& [name, entry] : root.object) {
        const auto read = [&](const char* key) {
            const auto* v = entry.find(key);
            return v && v->isNumber() ? std::clamp(static_cast<float>(v->number), .5f, 2.f) : 1.f;
        };
        girths[name] = {read("chest"), read("waist"), read("hips"), read("thighs"), read("arms"), read("calves")};
    }
}

const std::filesystem::path& home() { return homeFolder; }
std::filesystem::path packsFolder() { return homeFolder / L"Packs"; }
std::filesystem::path exportsFolder() { return homeFolder / L"Exports"; }
std::filesystem::path dropFolder() { return homeFolder / L"Drop animations here"; }

std::vector<Item> scan() {
    std::vector<Item> items;
    std::error_code error;
    for (std::filesystem::directory_iterator it(packsFolder(), error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (!it->is_directory(ignored)) continue;
        Item item{it->path(), {}};
        std::string why;
        if (loadPack(item.folder, item.pack, why)) items.push_back(std::move(item));
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return _stricmp(a.pack.name.c_str(), b.pack.name.c_str()) < 0;
    });
    return items;
}

Result newPack(const std::string& name) {
    Pack pack;
    pack.id = newId();
    pack.name = name.empty() ? "New pack" : name;
    pack.roles = {{"Character 1"}};
    return finish(freeFolder(pack.name), std::move(pack));
}

Result importFiles(const std::vector<std::filesystem::path>& files, bool together) {
    Result result;
    Pack pack;
    std::filesystem::path folder;
    std::size_t made = 0;
    std::string problems;
    const auto begin = [&](const std::string& name) {
        pack = {};
        pack.id = newId();
        pack.name = name;
        folder = freeFolder(name);
        made = 0;
    };
    if (together && !files.empty()) begin(files.front().stem().u8string());
    for (const auto& path : files) {
        const auto file = importMotion(path);
        if (file.motions.empty()) {
            problems += (problems.empty() ? "" : "\n") + path.filename().u8string() + ": " + file.error;
            continue;
        }
        if (!together) begin(path.stem().u8string());
        const auto people = charactersIn(file);
        const bool shared = people > 1 || (together && files.size() > 1);
        // Characters of one take play together; further takes follow one another.
        float at = 0.f;
        const auto firstRole = together ? made : 0;
        for (std::size_t i = 0; i < file.motions.size(); i += people) {
            float longest = 0.f;
            for (std::size_t k = 0; k < people && i + k < file.motions.size(); ++k) {
                const auto& motion = *file.motions[i + k];
                const auto role = firstRole + k;
                if (role >= 8) {
                    problems += "\nA pack holds at most eight characters.";
                    break;
                }
                while (pack.roles.size() <= role) pack.roles.push_back({"Character " + std::to_string(pack.roles.size() + 1)});
                const auto name = storeMotion(folder, motion, result.error);
                if (name.empty()) return result;
                auto clip = clipFor(motion, name, static_cast<int>(role), at, shared);
                longest = (std::max)(longest, clip.length);
                pack.clips.push_back(std::move(clip));
            }
            at += longest;
            // Files imported together belong to one moment: only their first take.
            if (together && files.size() > 1) break;
        }
        made += people;
        if (!together) {
            const auto one = finish(folder, pack);
            if (one.folder.empty()) return one;
            result = one;
        }
    }
    if (together && made) result = finish(folder, pack);
    if (!problems.empty()) (result.folder.empty() ? result.error : result.note) = problems;
    if (result.folder.empty() && result.error.empty()) result.error = "Nothing was imported.";
    return result;
}

Result addAnimation(Item item, const std::filesystem::path& path, int role, float at) {
    Result result;
    const auto file = importMotion(path);
    if (file.motions.empty()) {
        result.error = file.error;
        return result;
    }
    const auto people = charactersIn(file);
    for (std::size_t k = 0; k < people; ++k) {
        const auto target = static_cast<std::size_t>(role) + k;
        if (target >= 8) break;
        while (item.pack.roles.size() <= target) item.pack.roles.push_back({"Character " + std::to_string(item.pack.roles.size() + 1)});
        const auto name = storeMotion(item.folder, *file.motions[k], result.error);
        if (name.empty()) return result;
        item.pack.clips.push_back(clipFor(*file.motions[k], name, static_cast<int>(target), at, people > 1));
    }
    if (file.motions.size() > people) result.note = "The file has more takes; the first was added.";
    auto done = finish(item.folder, item.pack);
    done.note = result.note;
    return done;
}

Result addGameClip(Item item, const std::string& archivePath, int role, float at) {
    Result result;
    const auto motion = stage::loadGameClip(archivePath, result.error);
    if (!motion) return result;
    const auto name = storeMotion(item.folder, *motion, result.error);
    if (name.empty()) return result;
    item.pack.clips.push_back(clipFor(*motion, name, role, at, false));
    return finish(item.folder, item.pack);
}

Result addSound(Item item, const std::filesystem::path& path, float at) {
    Result result;
    std::error_code failed;
    std::filesystem::create_directories(item.folder / L"sounds", failed);
    auto type = path.extension().u8string();
    for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto name = freeFile(item.folder / L"sounds", path.stem().u8string(), type);
    const auto target = item.folder / L"sounds" / std::filesystem::u8path(name);
    if (!safeFile(name) || !std::filesystem::copy_file(path, target, failed) || failed) {
        result.error = "The sound could not be copied into the pack.";
        return result;
    }
    // Its length is known once it decodes.
    sound::prepare(target);
    for (int i = 0; i < 600 && sound::state(target) == sound::State::loading; ++i) Sleep(50);
    std::string why;
    if (sound::state(target, &why) == sound::State::failed) {
        std::filesystem::remove(target, failed);
        result.error = why;
        return result;
    }
    Sound sound;
    sound.file = name;
    sound.name = path.stem().u8string();
    sound.start = at;
    sound.length = static_cast<float>((std::max)(.05, sound::length(target)));
    // A long sound is most likely the music, and keeps the time.
    const bool led = std::any_of(item.pack.sounds.begin(), item.pack.sounds.end(), [](const Sound& s) { return s.clock; });
    sound.clock = !led && sound.length > 20.f;
    item.pack.sounds.push_back(std::move(sound));
    return finish(item.folder, item.pack);
}

std::vector<Result> importDropped() {
    std::vector<Result> results;
    std::error_code error;
    const auto record = homeFolder / L"Dropped.txt";
    std::set<std::string> taken;
    {
        std::ifstream in(record, std::ios::binary);
        for (std::string line; std::getline(in, line);) taken.insert(line);
    }
    std::vector<std::string> fresh;
    for (std::filesystem::recursive_directory_iterator it(dropFolder(), std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        std::error_code ignored;
        const bool pack = _wcsicmp(it->path().extension().c_str(), L".fapspack") == 0;
        if (!it->is_regular_file(ignored) || (!pack && !isMotionFile(it->path()))) continue;
        const auto size = it->file_size(ignored);
        const auto key = it->path().lexically_relative(dropFolder()).generic_u8string() + "|" + std::to_string(size);
        if (taken.count(key)) continue;
        fresh.push_back(key);
        if (pack) {
            Result result;
            result.folder = installPack(it->path(), packsFolder(), result.error);
            if (!result.folder.empty()) loadPack(result.folder, result.pack, result.error);
            results.push_back(std::move(result));
        } else results.push_back(importFiles({it->path()}, false));
    }
    if (!fresh.empty()) {
        std::ofstream out(record, std::ios::binary | std::ios::app);
        for (const auto& key : fresh) out << key << '\n';
    }
    return results;
}

bool removePack(const std::filesystem::path& folder, std::string& error) {
    // Only a folder directly inside the library.
    if (folder.parent_path() != packsFolder()) {
        error = "That pack is not in the library.";
        return false;
    }
    std::error_code failed;
    const auto removed = homeFolder / L"Removed";
    std::filesystem::create_directories(removed, failed);
    auto target = removed / folder.filename();
    for (int n = 2; std::filesystem::exists(target, failed); ++n) target = removed / (folder.filename().wstring() + L" " + std::to_wstring(n));
    std::filesystem::rename(folder, target, failed);
    if (failed) error = "The pack's files are in use.";
    return !failed;
}

Result duplicatePack(const Item& item) {
    Result result;
    auto pack = item.pack;
    pack.id = newId();
    pack.name += " copy";
    const auto folder = freeFolder(pack.name);
    std::error_code failed;
    std::filesystem::create_directories(folder, failed);
    std::filesystem::copy(item.folder, folder, std::filesystem::copy_options::recursive, failed);
    if (failed) {
        result.error = "The pack could not be copied.";
        return result;
    }
    return finish(folder, std::move(pack));
}

Girth girthOf(const std::string& character) {
    std::lock_guard lock(girthLock);
    const auto found = girths.find(character);
    return found == girths.end() ? Girth{} : found->second;
}

void saveGirth(const std::string& character, const Girth& girth) {
    if (character.empty()) return;
    std::lock_guard lock(girthLock);
    girths[character] = girth;
    std::string text = "{\n";
    bool first = true;
    for (const auto& [name, g] : girths) {
        if (name.find_first_of("\"\\") != name.npos) continue;
        char row[256];
        std::snprintf(row, sizeof row, "%s  \"%s\": {\"chest\": %.3f, \"waist\": %.3f, \"hips\": %.3f, \"thighs\": %.3f, \"arms\": %.3f, \"calves\": %.3f}",
            first ? "" : ",\n", name.c_str(), g.chest, g.waist, g.hips, g.thighs, g.arms, g.calves);
        text += row;
        first = false;
    }
    std::ofstream(homeFolder / L"Bodies.json", std::ios::binary | std::ios::trunc) << text << "\n}\n";
}

}
