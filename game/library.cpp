#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "library.h"

#include "sound.h"
#include "stage.h"
#include "../core/json.h"
#include "../core/mmd.h"
#include "../core/skyrim.h"
#include "../overlay/core/log.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>

namespace faps::library {
namespace {

std::filesystem::path homeFolder;
std::mutex girthLock;
std::map<std::string, Girth> girths;
std::map<std::string, std::string> playing;  // girthLock: "male" or "female", chosen in the Body panel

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

// An MMD motion's faces, as blocks on a character's face lane from `at`.
void addFaces(Pack& pack, const std::vector<FaceCue>& cues, int role, float at) {
    for (const auto& cue : cues) {
        Expression e;
        e.role = role;
        e.face = cue.face;
        e.part = cue.part;
        e.start = at + cue.start;
        e.length = cue.length;
        e.strength = cue.strength;
        e.fadeIn = cue.fadeIn;
        e.fadeOut = cue.fadeOut;
        // In straight lines, so overlapping blocks add up to the morph's own curve.
        e.easeIn = e.easeOut = Expression::Ease::linear;
        pack.expressions.push_back(std::move(e));
    }
}

// Keeps an MMD camera whole under cameras/ and puts it on the timeline at `at`, framing `role`.
bool addCameraFile(const std::filesystem::path& folder, Pack& pack, const std::filesystem::path& source, int role, float at,
                   std::string& error) {
    std::ifstream in(source, std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
    MmdMotion read;
    try {
        read = readMmd(bytes, false);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    if (read.camera.empty()) return false;
    std::error_code failed;
    std::filesystem::create_directories(folder / L"cameras", failed);
    const auto name = freeFile(folder / L"cameras", mmdName(source), ".vmd");
    std::filesystem::copy_file(source, folder / L"cameras" / std::filesystem::u8path(name), std::filesystem::copy_options::overwrite_existing, failed);
    if (failed) {
        error = "The camera could not be copied into the pack.";
        return false;
    }
    Camera camera;
    camera.file = name;
    camera.name = mmdName(source);
    camera.role = role;
    camera.start = at;
    camera.length = (std::max)(.05f, read.camera.back().frame / 30.f);
    pack.cameras.push_back(std::move(camera));
    return true;
}

// Copies a sound into the pack and puts it on the timeline at `at`. Music keeps the time, unless a sound already does;
// otherwise a long sound is most likely the music, and keeps it.
bool addSoundFile(const std::filesystem::path& folder, Pack& pack, const std::filesystem::path& path, float at, bool music,
                  std::string& error) {
    std::error_code failed;
    std::filesystem::create_directories(folder / L"sounds", failed);
    auto type = path.extension().u8string();
    for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto name = freeFile(folder / L"sounds", mmdName(path), type);
    const auto target = folder / L"sounds" / std::filesystem::u8path(name);
    if (!safeFile(name) || !std::filesystem::copy_file(path, target, failed) || failed) {
        error = "The sound could not be copied into the pack.";
        return false;
    }
    // Its length is known once it decodes.
    sound::prepare(target);
    for (int i = 0; i < 600 && sound::state(target) == sound::State::loading; ++i) Sleep(50);
    if (sound::state(target, &error) == sound::State::failed) {
        std::filesystem::remove(target, failed);
        return false;
    }
    Sound sound;
    sound.file = name;
    sound.name = mmdName(path);
    sound.start = at;
    sound.length = static_cast<float>((std::max)(.05, sound::length(target)));
    const bool led = std::any_of(pack.sounds.begin(), pack.sounds.end(), [](const Sound& s) { return s.clock; });
    sound.clock = !led && (music || sound.length > 20.f);
    pack.sounds.push_back(std::move(sound));
    return true;
}

// The number of characters a file animates at once: its motions share takes when they share a length.
std::size_t charactersIn(const MotionFile& file) {
    if (!file.shared) return 1;
    std::size_t count = 1;
    while (count < file.motions.size() && file.motions[count]->frames == file.motions[0]->frames) ++count;
    return count;
}

// MMD stops playing at a dance's last frame, music and all: a song longer than the dance, its faces and its camera
// ends with them. Its block can still be drawn out in the Studio.
void endMusicWithDance(Pack& pack) {
    float end = 0.f;
    for (const auto& x : pack.clips) end = (std::max)(end, x.start + x.length);
    for (const auto& x : pack.cameras) end = (std::max)(end, x.start + x.length);
    for (const auto& x : pack.expressions) end = (std::max)(end, x.start + x.length);
    if (end <= 0.f) return;
    for (auto& x : pack.sounds)
        if (x.start < end) x.length = (std::min)(x.length, end - x.start);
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
        if (const auto* sex = entry.find("sex"); sex && sex->isString() && (sex->string == "male" || sex->string == "female")) playing[name] = sex->string;
    }
}

const std::filesystem::path& home() { return homeFolder; }
namespace {
// The library's folder, bin64\FAPS, once F.A.P.S has started. Before that - or in a process that isn't the game - nothing
// is read or written: a path taken from an empty home lands wherever that process stands, and a mod calling the SDK in
// the game's crash reporter made bin64\Packs and bin64\Removed that way.
const std::filesystem::path& base() {
    if (homeFolder.empty()) throw std::runtime_error("F.A.P.S hasn't started yet.");
    return homeFolder;
}
}
std::filesystem::path packsFolder() { return base() / L"Packs"; }
std::filesystem::path exportsFolder() { return base() / L"Exports"; }
std::filesystem::path dropFolder() { return base() / L"Drop animations here"; }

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
    pack.source = "Studio";
    // Its folder first: in one call, the pack could be moved into finish before its name was read for the folder, and
    // every new pack was put in "Pack", "Pack 2"...
    const auto folder = freeFolder(pack.name);
    return finish(folder, std::move(pack));
}

namespace {

// Paths compared as Windows compares them: whole and normalised, whatever their case.
std::wstring samePath(const std::filesystem::path& path) {
    auto text = path.lexically_normal().wstring();
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

// The camera, face and music files beside an MMD dance chosen without them: the one camera VMD in its folder, the one
// VMD there with faces and nothing else, and the one sound file. With several of any, which belongs to the dance cannot
// be told, so none of that kind.
struct Companions {
    std::filesystem::path camera, faces, music;
};
Companions companionsOf(const std::filesystem::path& dance, const std::set<std::wstring>& chosen) {
    std::vector<std::filesystem::path> cameras, faces, music;
    std::error_code error;
    unsigned looked = 0;
    for (std::filesystem::directory_iterator it(dance.parent_path(), error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        const auto& path = it->path();
        if (!it->is_regular_file(ignored) || chosen.count(samePath(path))) continue;
        if (sound::isSoundFile(path)) {
            music.push_back(path);
            continue;
        }
        if (_wcsicmp(path.extension().c_str(), L".vmd") != 0) continue;
        // A folder holding a whole library of motions is no one dance's.
        if (++looked > 48) return {};
        if (it->file_size(ignored) > (std::uintmax_t{64} << 20)) continue;
        std::ifstream in(path, std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
        MmdMotion motion;
        try {
            motion = readMmd(bytes, false);
        } catch (const std::exception&) {
            continue;
        }
        if (mmdHasBody(motion)) continue;
        if (!motion.camera.empty()) cameras.push_back(path);
        else if (!mmdFaces(motion).empty()) faces.push_back(path);
    }
    Companions found;
    if (cameras.size() == 1) found.camera = cameras[0];
    if (faces.size() == 1) found.faces = faces[0];
    if (music.size() == 1) found.music = music[0];
    return found;
}

// Every pack made from the files, the last one carrying what was added along the way and what was left out. Music
// chosen with them goes with the dance from its folder (or the first dance), from the dance's first frame.
// The kind of file a pack is made from, as the Play window lists it.
std::string sourceOf(const std::filesystem::path& file) {
    const auto type = file.extension().wstring();
    const auto is = [&](const wchar_t* t) { return _wcsicmp(type.c_str(), t) == 0; };
    if (is(L".fbx")) return "FBX";
    if (is(L".glb")) return "GLB";
    if (is(L".gltf")) return "glTF";
    if (is(L".vmd") || is(L".vpd")) return "MMD";
    if (is(L".hkx")) return "Skyrim HKX";
    return "Other";
}

std::vector<Result> importMotionFiles(const std::vector<std::filesystem::path>& chosenFiles, bool together) {
    std::vector<std::filesystem::path> files, songs;
    for (const auto& path : chosenFiles) (sound::isSoundFile(path) ? songs : files).push_back(path);
    std::vector<Result> results;
    Pack pack;
    std::filesystem::path folder;
    std::size_t made = 0;
    std::string problems, notes;
    const auto add = [](std::string& to, const std::string& line) { to += (to.empty() ? "" : "\n") + line; };
    const auto begin = [&](const std::string& name) {
        pack = {};
        pack.id = newId();
        pack.name = name;
        folder = freeFolder(name);
        made = 0;
    };
    const auto failed = [&](const std::string& why) {
        Result result;
        result.error = why;
        results.push_back(std::move(result));
        return results;
    };
    // Everything is read first: an MMD dance often comes with its faces and its camera in files of their own, and
    // those join the dance from their folder (or the first dance, when none shares it).
    std::vector<MotionFile> read;
    for (const auto& path : files) read.push_back(importMotion(path));
    std::vector<std::vector<std::size_t>> extras(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (!read[i].motions.empty()) continue;
        const bool useful = !read[i].faces.empty() || read[i].camera;
        std::size_t to = files.size();
        for (std::size_t j = 0; useful && j < files.size(); ++j) {
            if (read[j].motions.empty()) continue;
            if (to == files.size()) to = j;
            if (files[j].parent_path() == files[i].parent_path()) {
                to = j;
                break;
            }
        }
        if (to < files.size()) extras[to].push_back(i);
        else add(problems, mmdName(files[i], true) + ": " + read[i].error);
    }
    // Music chosen with the dances: each with the first dance from its folder, or else the first dance.
    std::vector<std::vector<std::filesystem::path>> music(files.size());
    for (const auto& song : songs) {
        std::size_t to = files.size();
        for (std::size_t j = 0; j < files.size(); ++j) {
            if (read[j].motions.empty()) continue;
            if (to == files.size()) to = j;
            if (samePath(files[j].parent_path()) == samePath(song.parent_path())) {
                to = j;
                break;
            }
        }
        if (to < files.size()) music[to].push_back(song);
        else add(problems, mmdName(song, true) + ": music goes with a dance. Choose them together.");
    }
    // A dance chosen without its camera or its faces takes the ones beside it, when there is no doubt which: the first
    // dance chosen from each folder, for whatever nothing chosen from that folder already brings.
    std::set<std::wstring> chosen, searched;
    for (const auto& path : chosenFiles) chosen.insert(samePath(path));
    std::vector<Companions> companions(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (read[i].motions.empty() || _wcsicmp(files[i].extension().c_str(), L".vmd") != 0) continue;
        const auto where = samePath(files[i].parent_path());
        if (!searched.insert(where).second) continue;
        bool camera = false, faces = false, song = false;
        for (std::size_t j = 0; j < files.size(); ++j) {
            if (samePath(files[j].parent_path()) != where) continue;
            camera = camera || read[j].camera;
            faces = faces || !read[j].faces.empty();
        }
        for (const auto& path : songs) song = song || samePath(path.parent_path()) == where;
        if (camera && faces && song) continue;
        auto found = companionsOf(files[i], chosen);
        if (camera) found.camera.clear();
        if (faces) found.faces.clear();
        if (song) found.music.clear();
        companions[i] = std::move(found);
    }
    const auto firstBody = std::find_if(read.begin(), read.end(), [](const MotionFile& f) { return !f.motions.empty(); });
    if (together && firstBody != read.end()) {
        // Dancers of one folder (an MMD duet's E1 and E2) are named after it; otherwise after the first.
        const auto& first = files[static_cast<std::size_t>(firstBody - read.begin())];
        std::size_t bodies = 0;
        bool oneFolder = true;
        for (std::size_t i = 0; i < files.size(); ++i) {
            if (read[i].motions.empty() || read[i].motions[0]->overlays()) continue;
            ++bodies;
            oneFolder = oneFolder && samePath(files[i].parent_path()) == samePath(first.parent_path());
        }
        const auto folderName = mmdName(first.parent_path(), true);
        begin(bodies > 1 && oneFolder && !folderName.empty() ? folderName : mmdName(first));
        pack.source = sourceOf(first);
    }
    // Whole bodies first: an MMD hand pose or head motion picked with a dance (one model's motion split over files)
    // lies over the dance from its folder, or the first dance, rather than being a character of its own.
    std::vector<std::size_t> order;
    for (const bool overlays : {false, true})
        for (std::size_t i = 0; i < files.size(); ++i)
            if (!read[i].motions.empty() && read[i].motions[0]->overlays() == overlays) order.push_back(i);
    std::map<std::wstring, std::size_t> danceRole;  // folder -> the role of its first whole-body dance
    std::optional<std::size_t> firstDance;
    for (const auto index : order) {
        const auto& path = files[index];
        const auto& file = read[index];
        if (!together) {
            begin(mmdName(path));
            pack.source = sourceOf(path);
        }
        const auto people = charactersIn(file);
        const bool shared = people > 1 || (together && files.size() > 1);
        const auto folderKey = samePath(path.parent_path());
        std::optional<std::size_t> joins;
        if (together && file.motions[0]->overlays() && !danceRole.empty())
            joins = danceRole.count(folderKey) ? danceRole[folderKey] : *firstDance;
        // Characters of one take play together; further takes follow one another.
        float at = 0.f;
        const auto firstRole = joins ? *joins : together ? made : 0;
        if (together && !joins && !file.motions[0]->overlays()) {
            if (!danceRole.count(folderKey)) danceRole[folderKey] = firstRole;
            if (!firstDance) firstDance = firstRole;
        }
        for (std::size_t i = 0; i < file.motions.size(); i += people) {
            float longest = 0.f;
            for (std::size_t k = 0; k < people && i + k < file.motions.size(); ++k) {
                const auto& motion = *file.motions[i + k];
                const auto role = firstRole + k;
                if (role >= 8) {
                    add(problems, "A pack holds at most eight characters.");
                    break;
                }
                while (pack.roles.size() <= role) pack.roles.push_back({"Character " + std::to_string(pack.roles.size() + 1)});
                std::string error;
                const auto name = storeMotion(folder, motion, error);
                if (name.empty()) return failed(error);
                auto clip = clipFor(motion, name, static_cast<int>(role), at, shared);
                longest = (std::max)(longest, clip.length);
                pack.clips.push_back(std::move(clip));
            }
            at += longest;
            // Files imported together belong to one moment: only their first take; an overlay only its first motion.
            if ((together && files.size() > 1) || joins) break;
        }
        // The file's own faces and camera, then those of the files that joined it, on its first character.
        const auto role = static_cast<int>((std::min)(firstRole, std::size_t{7}));
        addFaces(pack, file.faces, role, 0.f);
        std::string cameraError;
        if (file.camera) addCameraFile(folder, pack, path, role, 0.f, cameraError);
        for (const auto extra : extras[index]) {
            addFaces(pack, read[extra].faces, role, 0.f);
            if (read[extra].camera && !addCameraFile(folder, pack, files[extra], role, 0.f, cameraError))
                add(problems, mmdName(files[extra], true) + ": " + cameraError);
        }
        // Its music, from frame 0 (where MMD starts a dance's music) and keeping the time, so every frame of the dance,
        // its faces and its camera stays with the song.
        std::string soundError;
        for (const auto& song : music[index])
            if (!addSoundFile(folder, pack, song, 0.f, true, soundError)) add(problems, mmdName(song, true) + ": " + soundError);
        // Then those found beside it.
        std::vector<std::string> came;
        const auto& beside = companions[index];
        if (!beside.faces.empty()) {
            const auto faces = importMotion(beside.faces);
            addFaces(pack, faces.faces, role, 0.f);
            if (!faces.faces.empty()) came.push_back(mmdName(beside.faces, true));
        }
        if (!beside.camera.empty() && addCameraFile(folder, pack, beside.camera, role, 0.f, cameraError))
            came.push_back(mmdName(beside.camera, true));
        if (!beside.music.empty()) {
            if (addSoundFile(folder, pack, beside.music, 0.f, true, soundError)) came.push_back(mmdName(beside.music, true));
            else add(problems, mmdName(beside.music, true) + ": " + soundError);
        }
        if (!came.empty()) {
            std::string list;
            for (std::size_t k = 0; k < came.size(); ++k) list += (k == 0 ? "" : k + 1 == came.size() ? " and " : ", ") + came[k];
            add(notes, mmdName(path, true) + " took " + list + " from its folder.");
        }
        if (!joins) made += people;
        else add(notes, mmdName(path, true) + " lies over " + pack.roles[*joins].name + "'s dance: it moves only the parts it keys.");
        if (!together) {
            if (!music[index].empty() || !beside.music.empty()) endMusicWithDance(pack);
            auto one = finish(folder, pack);
            if (one.folder.empty()) {
                results.push_back(std::move(one));
                return results;
            }
            results.push_back(std::move(one));
        }
    }
    if (together && made) {
        if (!pack.sounds.empty()) endMusicWithDance(pack);
        results.push_back(finish(folder, pack));
    }
    if (results.empty()) results.emplace_back();
    auto& last = results.back();
    if (last.folder.empty()) {
        if (last.error.empty()) last.error = problems.empty() ? "Nothing was imported." : problems;
    } else {
        add(notes, problems);
        last.note = notes;
    }
    return results;
}


// Stage changes in a Skyrim scene blend over a time that grows with how far the bodies have to go: a shift of a few
// centimetres in a quarter of a second, sitting down or lying down in up to a second. Skyrim's own stages switch at
// once and leave the change to its behaviours' blending; here it is the blend between the two clips. Measured on each
// body's pelvis, head, hands and feet where the scene puts them - each clip's offset and turn on its motion - from the
// last moment of a stage to the first of the next, the furthest of any character; both characters change together.
void easeStageChanges(const std::filesystem::path& folder, Pack& pack) {
    using namespace DirectX;
    std::map<std::string, std::shared_ptr<const Motion>> motions;
    const auto motionOf = [&](const std::string& name) -> const Motion* {
        auto& found = motions[name];
        if (!found) found = readMotion(longPath(folder / L"motions" / std::filesystem::u8path(name)));
        return found.get();
    };
    // A joint where the clip's placement puts it, metres: the motion turned by the clip's and its own yaw, then moved.
    const auto placed = [](const Clip& clip, const Motion& motion, unsigned frame, int slot) {
        const auto& p = motion.places[std::size_t(frame) * sFingers + std::size_t(slot)];
        const auto turned = XMVector3Transform(XMVectorSet(p[0], 0.f, p[2], 0.f),
                                               XMMatrixRotationY(XMConvertToRadians(clip.yaw) + (clip.shared ? motion.yaw : 0.f)));
        return XMVectorSet(XMVectorGetX(turned) + clip.x, p[1] + clip.lift, XMVectorGetZ(turned) + clip.z, 0.f);
    };
    const auto end = [](const Clip& clip) { return clip.start + clip.length; };
    std::map<int, float> blends;  // a stage's start (ms) -> its blend
    for (const auto& clip : pack.clips) {
        const Clip* before = nullptr;
        for (const auto& other : pack.clips)
            if (&other != &clip && other.role == clip.role && other.start < clip.start && std::abs(end(other) - clip.start) < .02f) before = &other;
        const auto* from = before ? motionOf(before->motion) : nullptr;
        const auto* to = motionOf(clip.motion);
        if (!from || !to || from->frames < 1 || to->frames < 1) continue;
        // The stage before ends on the frame its clip has reached by then (a shorter clip loops).
        const float played = std::fmod(before->in + before->length * before->speed, (std::max)(from->duration(), 1e-3f));
        const auto last = static_cast<unsigned>(std::lround(std::clamp(before->loop ? played : before->length * before->speed, 0.f, from->duration()) * from->fps));
        const auto first = static_cast<unsigned>(std::lround(std::clamp(clip.in, 0.f, to->duration()) * to->fps));
        float furthest = 0.f;
        for (const int slot : {sPelvis, sHead, sLHand, sRHand, sLFoot, sRFoot}) {
            if (!from->has[slot] || !to->has[slot]) continue;
            const auto gap = placed(*before, *from, (std::min)(last, from->frames - 1), slot) - placed(clip, *to, (std::min)(first, to->frames - 1), slot);
            furthest = (std::max)(furthest, XMVectorGetX(XMVector3Length(gap)));
        }
        auto& blend = blends[static_cast<int>(std::lround(clip.start * 1000.f))];
        blend = (std::max)(blend, std::clamp(.25f + .75f * furthest, .25f, 1.f));
    }
    for (auto& clip : pack.clips)
        if (const auto found = blends.find(static_cast<int>(std::lround(clip.start * 1000.f))); found != blends.end())
            clip.blendIn = (std::min)(found->second, (std::max)(.25f, clip.length * .8f));
}

// A list of what was left out (a line each), cut to its first few lines, each cut short, so the window's message stays
// readable when a whole pack is left out.
std::string brief(const std::string& lines, std::size_t most = 6, std::size_t width = 200) {
    std::string out;
    std::size_t shown = 0, total = 0;
    for (std::size_t at = 0; at < lines.size();) {
        auto end = lines.find('\n', at);
        if (end == lines.npos) end = lines.size();
        if (end > at && total++ < most) {
            auto line = lines.substr(at, end - at);
            if (line.size() > width) {
                auto cut = width;
                while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) --cut;  // not inside a UTF-8 letter
                line.resize(cut);
                line += "...";
            }
            out += (shown++ ? "\n" : "") + line;
        }
        at = end + 1;
    }
    if (total > shown) out += "\n...and " + std::to_string(total - shown) + " more.";
    return out;
}

// ---- Skyrim: SexLab Animation Loader scene lists ---------------------------------------------

// A scene list (SLAnims\json\*.json) as packs, one for each scene: its actors are the characters, sharing the space
// their clips were made in; its stages are sections that loop until Next stage; each actor's stage offsets (forward,
// side, up, rotate) move their clip, and an open mouth is the mouth-open face. What F.A.P.S cannot carry over yet -
// creatures, props, strap-ons, the schlong's bend, SexLab's sound sets - is named in the note.
std::vector<Result> importSexLab(const std::filesystem::path& list) {
    std::vector<Result> results;
    const auto failed = [&](const std::string& why) {
        Result result;
        result.error = why;
        results.push_back(std::move(result));
        return results;
    };
    std::string source;
    {
        std::ifstream in(longPath(list), std::ios::binary);
        source.assign(std::istreambuf_iterator<char>(in), {});
    }
    skyrim::Category category;
    std::string error;
    if (source.empty() || !skyrim::readSlal(source, category, error))
        return failed(list.filename().u8string() + ": " + (source.empty() ? std::string("the file could not be read.") : error));
    const auto clips = skyrim::findClips(list);
    if (clips.folder.empty())
        return failed("The SexLab scene list's clips were not found. Keep it in its pack's SLAnims\\json folder, with the pack's "
                      "meshes folder beside SLAnims.");
    std::set<std::string> missingKinds;
    std::string skipped;
    int made = 0;
    for (const auto& scene : category.scenes) {
        const auto skip = [&](const std::string& why) { skipped += (skipped.empty() ? "" : "\n") + scene.name + ": " + why; };
        if (!scene.error.empty()) {
            skip("the pack marks it broken (" + scene.error + ")");
            continue;
        }
        if (scene.actors.empty()) {
            skip("no actors");
            continue;
        }
        if (std::any_of(scene.actors.begin(), scene.actors.end(), [](const skyrim::Actor& a) { return a.creature(); })) {
            skip("creatures are not supported");
            continue;
        }
        Pack pack;
        pack.id = newId();
        pack.name = scene.name;
        pack.source = "SexLab";
        pack.about = "From the SexLab pack " + (category.name.empty() ? list.stem().u8string() : category.name) +
                     (scene.tags.empty() ? std::string() : ". Tags: " + scene.tags);
        const auto folder = freeFolder(scene.name);
        int males = 0, females = 0;
        for (const auto& actor : scene.actors) {
            Role role;
            role.name = actor.female() ? "Female " + std::to_string(++females) : "Male " + std::to_string(++males);
            role.sex = actor.female() ? "female" : "male";
            pack.roles.push_back(role);
        }
        float at = 0.f;
        std::string problems;
        for (std::size_t stage = 0; stage < scene.stageCount(); ++stage) {
            std::vector<Clip> here;
            std::vector<std::size_t> mouths;
            float length = 0.f;
            for (std::size_t i = 0; i < scene.actors.size(); ++i) {
                const auto& actor = scene.actors[i];
                if (stage >= actor.stages.size()) continue;
                const auto& step = actor.stages[stage];
                const auto key = skyrim::lower(step.event);
                const auto found = clips.byEvent.find(key);
                if (found == clips.byEvent.end()) {
                    problems += (problems.empty() ? "" : "; ") + step.event + " has no clip";
                    continue;
                }
                const auto file = importMotion(found->second);
                if (file.motions.empty()) {
                    problems += (problems.empty() ? "" : "; ") + step.event + ": " + file.error;
                    continue;
                }
                const auto& motion = *file.motions.front();
                const auto stored = storeMotion(folder, motion, error);
                if (stored.empty()) return failed(error);
                auto clip = clipFor(motion, stored, int(i), at, true);
                clip.name = step.event;
                // SexLab's offsets are from the scene's centre: forward and to the side, up, turned. Here x is to the
                // left and z behind.
                clip.x = -step.side * skyrim::unit;
                clip.z = -step.forward * skyrim::unit;
                clip.lift = step.up * skyrim::unit;
                clip.yaw = step.rotate;
                length = (std::max)(length, clip.length);
                if (step.openMouth) mouths.push_back(i);
                if (step.hasSos && step.sos) missingKinds.insert("the schlong's bend (SOS)");
                if (step.strapOn) missingKinds.insert("strap-ons");
                if (clips.objects.count(key)) missingKinds.insert("props (animated objects)");
                here.push_back(std::move(clip));
            }
            if (here.empty()) continue;
            for (auto& clip : here) {
                clip.loop = clip.length < length - .01f;
                clip.length = length;
                pack.clips.push_back(std::move(clip));
            }
            for (const auto role : mouths) {
                Expression e;
                e.role = int(role);
                e.face = "mouth open";
                e.start = at;
                e.length = length;
                e.fadeIn = e.fadeOut = .3f;
                pack.expressions.push_back(std::move(e));
            }
            Section section;
            section.name = "Stage " + std::to_string(stage + 1);
            section.start = at;
            section.end = at + length;
            section.mode = Section::Mode::loop;
            pack.sections.push_back(std::move(section));
            at += length;
        }
        if (!scene.sound.empty() && scene.sound != "none") missingKinds.insert("SexLab's sound sets");
        if (pack.clips.empty()) {
            skip(problems.empty() ? "no clip could be read" : problems);
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
            continue;
        }
        easeStageChanges(folder, pack);
        auto result = finish(folder, std::move(pack));
        if (result.folder.empty()) return failed(result.error);
        if (!problems.empty()) result.note = brief("Some stages are missing a clip: " + problems);
        results.push_back(std::move(result));
        ++made;
    }
    if (results.empty()) return failed("No scene could be imported from " + list.filename().u8string() + ".\n" + brief(skipped));
    auto& last = results.back();
    std::string note = std::to_string(made) + (made == 1 ? " scene" : " scenes") + " from the SexLab pack " +
                       (category.name.empty() ? list.stem().u8string() : category.name) + ".";
    if (!skipped.empty()) note += "\nLeft out:\n" + brief(skipped);
    if (!missingKinds.empty()) {
        note += "\nNot carried over yet:";
        for (const auto& kind : missingKinds) note += " " + kind + ",";
        note.pop_back();
        note += ".";
    }
    if (!last.note.empty()) note += "\n" + last.note;
    last.note = note;
    return results;
}

// One actor's clip for a stage of a Skyrim pack, from its event: found, read, kept in the pack's folder and put on the
// timeline at `at`, in the space the pack's actors share. False with the reason added to `problems` (or, when the clip
// could not be saved, in `error`).
// prefix: a P+ pack's prefix_hash, which its own FNIS lists put before the event; the SexLab pack's lists have none.
bool skyrimClip(const skyrim::Clips& clips, const std::string& event, const std::filesystem::path& folder, int role, float at,
                Clip& clip, std::string& problems, std::string& error, const std::string& prefix = {}) {
    auto found = prefix.empty() ? clips.byEvent.end() : clips.byEvent.find(skyrim::lower(prefix + event));
    if (found == clips.byEvent.end()) found = clips.byEvent.find(skyrim::lower(event));
    if (found == clips.byEvent.end()) {
        problems += (problems.empty() ? "" : "; ") + event + " has no clip";
        return false;
    }
    const auto file = importMotion(found->second);
    if (file.motions.empty()) {
        problems += (problems.empty() ? "" : "; ") + event + ": " + file.error;
        return false;
    }
    const auto& motion = *file.motions.front();
    const auto stored = storeMotion(folder, motion, error);
    if (stored.empty()) return false;
    clip = clipFor(motion, stored, role, at, true);
    clip.name = event;
    return true;
}

// Notes for a pack made from a Skyrim scene: what was left out, and the kinds of thing not carried over yet.
std::string sceneNote(int made, const std::string& what, const std::string& skipped, const std::set<std::string>& missingKinds) {
    std::string note = std::to_string(made) + (made == 1 ? " scene" : " scenes") + " from " + what + ".";
    if (!skipped.empty()) note += "\nLeft out:\n" + brief(skipped);
    if (!missingKinds.empty()) {
        note += "\nNot carried over yet:";
        for (const auto& kind : missingKinds) note += " " + kind + ",";
        note.pop_back();
        note += ".";
    }
    return note;
}

std::string readScene(const std::filesystem::path& file) {
    std::ifstream in(longPath(file), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// ---- Skyrim: OStim NG scenes --------------------------------------------------------------

// An OStim scene file as a pack: its actors are the characters, sharing their clips' space; each of its speeds is a
// stage that loops until Next stage (a transition plays once). Feet off the ground or furniture lifts a body clear of
// the floor rather than pulling it down.
std::vector<Result> importOStim(const std::filesystem::path& file) {
    std::vector<Result> results;
    const auto failed = [&](const std::string& why) {
        Result result;
        result.error = why;
        results.push_back(std::move(result));
        return results;
    };
    skyrim::OStimScene scene;
    std::string error;
    const auto source = readScene(file);
    if (source.empty() || !skyrim::readOStimScene(source, scene, error))
        return failed(file.filename().u8string() + ": " + (source.empty() ? std::string("the file could not be read.") : error));
    const auto clips = skyrim::findClips(file);
    if (clips.folder.empty())
        return failed("The OStim scene's clips were not found. Import it from inside its pack (SKSE\\Plugins\\OStim\\scenes), with the "
                      "pack's meshes folder beside SKSE.");
    Pack pack;
    pack.id = newId();
    pack.name = scene.name;
    pack.source = "OStim";
    pack.about = "From the OStim pack " + (scene.modPack.empty() ? std::string("(unnamed)") : scene.modPack) + ".";
    if (!scene.tags.empty()) {
        pack.about += " Tags:";
        for (const auto& tag : scene.tags) pack.about += " " + tag;
        pack.about += ".";
    }
    if (scene.transition()) pack.about += " A transition into " + scene.destination + ".";
    const auto folder = freeFolder(scene.name);
    int males = 0, females = 0, others = 0;
    for (const auto& actor : scene.actors) {
        Role role;
        role.name = actor.sex == "male" ? "Male " + std::to_string(++males)
                  : actor.sex == "female" ? "Female " + std::to_string(++females)
                  : "Actor " + std::to_string(++others);
        if (actor.sex == "male" || actor.sex == "female") role.sex = actor.sex;
        pack.roles.push_back(role);
    }
    std::set<std::string> missingKinds;
    if (!scene.furniture.empty()) missingKinds.insert("furniture (" + scene.furniture + ")");
    std::string problems;
    float at = 0.f;
    for (std::size_t s = 0; s < scene.speeds.size(); ++s) {
        const auto& speed = scene.speeds[s];
        std::vector<Clip> here;
        float length = 0.f;
        for (std::size_t i = 0; i < scene.actors.size(); ++i) {
            Clip clip;
            if (!skyrimClip(clips, speed.animation + "_" + std::to_string(i), folder, int(i), at, clip, problems, error)) {
                if (!error.empty()) return failed(error);
                continue;
            }
            if (speed.playbackSpeed > .05f && speed.playbackSpeed < 20.f && std::abs(speed.playbackSpeed - 1.f) > 1e-3f) {
                clip.speed = speed.playbackSpeed;
                clip.length /= speed.playbackSpeed;
            }
            // Sitting on a bench, lying on a table, feet off the ground: the floor does not hold this body up.
            clip.floor = scene.actors[i].feetOnGround && scene.furniture.empty();
            if (scene.actors[i].hasSosBend && scene.actors[i].sosBend) missingKinds.insert("the schlong's bend (SOS)");
            length = (std::max)(length, clip.length);
            here.push_back(std::move(clip));
        }
        if (here.empty()) continue;
        for (auto& clip : here) {
            clip.loop = clip.length < length - .01f;
            clip.length = length;
            pack.clips.push_back(std::move(clip));
        }
        Section section;
        section.name = scene.transition() ? "Transition" : scene.speeds.size() > 1 ? "Speed " + std::to_string(s + 1) : "Loop";
        section.start = at;
        section.end = at + length;
        section.mode = scene.transition() ? Section::Mode::once : Section::Mode::loop;
        pack.sections.push_back(std::move(section));
        at += length;
    }
    if (!scene.actions.empty()) {
        std::set<std::string> kinds;
        for (const auto& a : scene.actions) kinds.insert(a.type);
        std::string list;
        for (const auto& k : kinds) list += (list.empty() ? "" : ", ") + k;
        missingKinds.insert("OStim's actions (" + list + ")");
    }
    if (pack.clips.empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        return failed(scene.name + ": " + (problems.empty() ? std::string("no clip could be read") : problems));
    }
    easeStageChanges(folder, pack);
    auto result = finish(folder, std::move(pack));
    if (result.folder.empty()) return failed(result.error);
    result.note = sceneNote(1, "the OStim pack " + scene.modPack, problems.empty() ? "" : "Some speeds are missing a clip: " + problems, missingKinds);
    results.push_back(std::move(result));
    return results;
}

// ---- Skyrim: SexLab P+ scenes ------------------------------------------------------------------

// A P+ scene file (.slsb.json) as packs, one for each scene: its positions are the characters; its stages, from the
// first along each stage's first way on, loop until Next stage (or play their fixed length); each position's offset
// moves its clip.
std::vector<Result> importSlsb(const std::filesystem::path& file) {
    std::vector<Result> results;
    const auto failed = [&](const std::string& why) {
        Result result;
        result.error = why;
        results.push_back(std::move(result));
        return results;
    };
    skyrim::SlsbPack scenes;
    std::string error;
    const auto source = readScene(file);
    if (source.empty() || !skyrim::readSlsb(source, scenes, error))
        return failed(file.filename().u8string() + ": " + (source.empty() ? std::string("the file could not be read.") : error));
    const auto clips = skyrim::findClips(file);
    if (clips.folder.empty())
        return failed("The P+ scene file's clips were not found. Import it from Skyrim's Data folder, or from a folder where the "
                      "pack's meshes lie beside SKSE.");
    std::set<std::string> missingKinds;
    std::string skipped;
    int made = 0;
    for (const auto& scene : scenes.scenes) {
        const auto skip = [&](const std::string& why) { skipped += (skipped.empty() ? "" : "\n") + scene.name + ": " + why; };
        if (std::any_of(scene.positions.begin(), scene.positions.end(), [](const skyrim::SlsbPosition& p) { return !p.human(); })) {
            skip("creatures are not supported");
            continue;
        }
        Pack pack;
        pack.id = newId();
        pack.name = scene.name;
        pack.source = "SexLab P+";
        pack.about = "From the SexLab P+ pack " + (scenes.name.empty() ? file.stem().u8string() : scenes.name) +
                     (scenes.author.empty() ? std::string() : " by " + scenes.author) + ".";
        const auto folder = freeFolder(scene.name);
        int males = 0, females = 0, others = 0;
        for (const auto& position : scene.positions) {
            Role role;
            role.name = position.male && !position.female ? "Male " + std::to_string(++males)
                      : position.female && !position.male ? "Female " + std::to_string(++females)
                      : "Actor " + std::to_string(++others);
            if (position.male != position.female) role.sex = position.male ? "male" : "female";
            pack.roles.push_back(role);
        }
        if (scene.branches()) missingKinds.insert("branching stages (the first way through is kept)");
        for (const auto& f : scene.furniture)
            if (!f.empty() && f != "None") missingKinds.insert("furniture");
        std::string problems;
        float at = 0.f;
        int number = 0;
        for (const auto* stage : scene.path()) {
            ++number;
            std::vector<Clip> here;
            float length = 0.f;
            for (std::size_t i = 0; i < stage->positions.size() && i < pack.roles.size(); ++i) {
                const auto& position = stage->positions[i];
                if (position.events.empty()) continue;
                Clip clip;
                if (!skyrimClip(clips, position.events.front(), folder, int(i), at, clip, problems, error, scenes.prefix)) {
                    if (!error.empty()) return failed(error);
                    continue;
                }
                // Skyrim's axes, x to the right and y forward; here x is to the left and z behind.
                clip.x = -position.offset.x * skyrim::unit;
                clip.z = -position.offset.y * skyrim::unit;
                clip.lift = position.offset.z * skyrim::unit;
                clip.yaw = position.offset.r;
                if (!position.objects.empty()) missingKinds.insert("props (animated objects)");
                if (position.climax) missingKinds.insert("climaxes");
                length = (std::max)(length, clip.length);
                here.push_back(std::move(clip));
            }
            if (here.empty()) continue;
            const bool fixed = stage->fixedLength > .05f;
            if (fixed) length = stage->fixedLength;
            for (auto& clip : here) {
                clip.loop = clip.length < length - .01f;
                clip.length = length;
                pack.clips.push_back(std::move(clip));
            }
            Section section;
            section.name = stage->name.empty() ? "Stage " + std::to_string(number) : stage->name;
            section.start = at;
            section.end = at + length;
            section.mode = fixed ? Section::Mode::once : Section::Mode::loop;
            pack.sections.push_back(std::move(section));
            at += length;
        }
        if (pack.clips.empty()) {
            skip(problems.empty() ? "no clip could be read" : problems);
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
            continue;
        }
        easeStageChanges(folder, pack);
        auto result = finish(folder, std::move(pack));
        if (result.folder.empty()) return failed(result.error);
        if (!problems.empty()) result.note = brief("Some stages are missing a clip: " + problems);
        results.push_back(std::move(result));
        ++made;
    }
    if (results.empty()) {
        // A P+ patch holds only the scenes; their clips are the SexLab pack's, beside them once both are installed.
        const bool noClips = skipped.find("has no clip") != skipped.npos;
        return failed("No scene could be imported from " + file.filename().u8string() + "." +
                      (noClips ? " Its clips are not beside it: a P+ patch holds only the scenes. Import it from Skyrim's Data folder, "
                                 "with the SexLab pack it patches installed (SKSE\\SexLab\\Registry\\Source).\n"
                               : "\n") + brief(skipped));
    }
    auto& last = results.back();
    auto note = sceneNote(made, "the SexLab P+ pack " + (scenes.name.empty() ? file.stem().u8string() : scenes.name), skipped, missingKinds);
    if (!last.note.empty()) note += "\n" + last.note;
    last.note = note;
    return results;
}

// Animation files and Skyrim's scene files (SexLab, SexLab P+, OStim) alike.
std::vector<Result> importAll(const std::vector<std::filesystem::path>& chosenFiles, bool together) {
    std::vector<std::filesystem::path> files;
    std::vector<Result> results;
    for (const auto& path : chosenFiles) {
        if (_wcsicmp(path.extension().c_str(), L".json") != 0) {
            files.push_back(path);
            continue;
        }
        std::vector<Result> made;
        switch (skyrim::sceneFileKind(path)) {
        case skyrim::SceneFile::slal: made = importSexLab(path); break;
        case skyrim::SceneFile::ostim: made = importOStim(path); break;
        case skyrim::SceneFile::slsb: made = importSlsb(path); break;
        default: {
            Result result;
            result.error = path.filename().u8string() + " is not a SexLab, SexLab P+ or OStim scene file.";
            made.push_back(std::move(result));
        }
        }
        results.insert(results.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
    }
    if (files.empty()) {
        if (results.empty()) results.emplace_back();
        return results;
    }
    auto rest = importMotionFiles(files, together);
    if (!results.empty() && !rest.empty() && !results.back().note.empty())
        rest.back().note = results.back().note + (rest.back().note.empty() ? "" : "\n" + rest.back().note);
    results.insert(results.end(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
    return results;
}

}

Result importFiles(const std::vector<std::filesystem::path>& files, bool together) { return importAll(files, together).back(); }

Result addAnimation(Item item, const std::filesystem::path& path, int role, float at) {
    Result result;
    const auto file = importMotion(path);
    // An MMD file of faces or a camera alone still adds those to the character.
    if (file.motions.empty() && file.faces.empty() && !file.camera) {
        result.error = file.error;
        return result;
    }
    const auto people = file.motions.empty() ? 0 : charactersIn(file);
    for (std::size_t k = 0; k < people; ++k) {
        const auto target = static_cast<std::size_t>(role) + k;
        if (target >= 8) break;
        while (item.pack.roles.size() <= target) item.pack.roles.push_back({"Character " + std::to_string(item.pack.roles.size() + 1)});
        const auto name = storeMotion(item.folder, *file.motions[k], result.error);
        if (name.empty()) return result;
        item.pack.clips.push_back(clipFor(*file.motions[k], name, static_cast<int>(target), at, people > 1));
    }
    const auto facesBefore = item.pack.expressions.size(), camerasBefore = item.pack.cameras.size();
    addFaces(item.pack, file.faces, role, at);
    if (file.camera && !addCameraFile(item.folder, item.pack, path, role, at, result.error)) return result;
    if (file.motions.size() > people && people) result.note = "The file has more takes; the first was added.";
    else if (!people) result.note = file.camera ? "The camera was added on the Camera lane." : "The faces were added to the character's face lane.";
    std::vector<Expression> addedExpressions(item.pack.expressions.begin() + static_cast<std::ptrdiff_t>(facesBefore), item.pack.expressions.end());
    std::vector<Camera> addedCameras(item.pack.cameras.begin() + static_cast<std::ptrdiff_t>(camerasBefore), item.pack.cameras.end());
    auto done = finish(item.folder, item.pack);
    done.note = result.note;
    if (!done.folder.empty()) {
        done.addedExpressions = std::move(addedExpressions);
        done.addedCameras = std::move(addedCameras);
    }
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
    if (!addSoundFile(item.folder, item.pack, path, at, false, result.error)) return result;
    return finish(item.folder, item.pack);
}

std::vector<Result> importDropped() {
    std::vector<Result> results;
    std::error_code error;
    const auto record = base() / L"Dropped.txt";
    std::set<std::string> taken;
    {
        std::ifstream in(record, std::ios::binary);
        for (std::string line; std::getline(in, line);) taken.insert(line);
    }
    std::vector<std::string> fresh;
    std::map<std::wstring, std::vector<std::filesystem::path>> byFolder;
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
        } else byFolder[samePath(it->path().parent_path())].push_back(it->path());
    }
    // A folder's files are read together, so an MMD dance's camera and face files join it; each dance still makes a
    // pack of its own.
    for (const auto& [where, files] : byFolder) {
        auto made = importAll(files, false);
        results.insert(results.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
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
    const auto removed = base() / L"Removed";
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

namespace {
// With girthLock held. Before F.A.P.S has started (or outside the game) the sizes are kept for now and not saved.
void saveBodies() {
    if (homeFolder.empty()) return;
    std::string text = "{\n";
    bool first = true;
    std::set<std::string> names;
    for (const auto& [name, g] : girths) names.insert(name);
    for (const auto& [name, sex] : playing) names.insert(name);
    for (const auto& name : names) {
        if (name.find_first_of("\"\\") != name.npos) continue;
        const auto found = girths.find(name);
        const Girth g = found == girths.end() ? Girth{} : found->second;
        const auto sex = playing.find(name);
        char row[320];
        std::snprintf(row, sizeof row, "%s  \"%s\": {\"chest\": %.3f, \"waist\": %.3f, \"hips\": %.3f, \"thighs\": %.3f, \"arms\": %.3f, \"calves\": %.3f%s%s%s}",
            first ? "" : ",\n", name.c_str(), g.chest, g.waist, g.hips, g.thighs, g.arms, g.calves, sex == playing.end() ? "" : ", \"sex\": \"",
            sex == playing.end() ? "" : sex->second.c_str(), sex == playing.end() ? "" : "\"");
        text += row;
        first = false;
    }
    std::ofstream(base() / L"Bodies.json", std::ios::binary | std::ios::trunc) << text << "\n}\n";
}
}

void saveGirth(const std::string& character, const Girth& girth) {
    if (character.empty()) return;
    std::lock_guard lock(girthLock);
    girths[character] = girth;
    saveBodies();
}

std::string playsAs(const std::string& character) {
    std::lock_guard lock(girthLock);
    const auto found = playing.find(character);
    return found == playing.end() ? std::string() : found->second;
}

void setPlaysAs(const std::string& character, const std::string& sex) {
    if (character.empty()) return;
    std::lock_guard lock(girthLock);
    if (sex == "male" || sex == "female") playing[character] = sex;
    else playing.erase(character);
    saveBodies();
}

}
