#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "library.h"

#include "sound.h"
#include "stage.h"
#include "../core/json.h"
#include "../core/lang.h"
#include "../core/mmd.h"
#include "../core/replace.h"
#include "../core/skyaudio.h"
#include "../core/skydata.h"
#include "../core/skyrim.h"
#include "../core/skysound.h"
#include "../overlay/core/log.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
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

// What an import tells is told in lines, and the window puts each into the player's language by itself (lang::shown): so
// each line is a message of its own. A reason may itself have several: the first stands in the sentence `say` makes of
// it, and the others follow.
template<class Say>
std::string withReason(const std::string& why, Say&& say) {
    const auto end = (std::min)(why.find('\n'), why.size());
    return say(lang::inner("why", why.substr(0, end))) + why.substr(end);
}

// What is told about a file or a scene.
std::string about(const std::string& name, const std::string& why) {
    return withReason(why, [&](const lang::Value& reason) {
        // Translators: a file's or a scene's name, then what is told about it. Only the sign between them is yours.
        return TR_SAY("{name}: {why}", {"name", name}, reason);
    });
}

// The same for what is wrong with one.
std::string because(const std::string& name, const std::string& why) {
    // Translators: a file's or a clip's name, then what is wrong with it. Only the sign between them is yours.
    return TR_SAY("{name} - {why}", {"name", name}, lang::inner("why", why));
}

std::string storeMotion(const std::filesystem::path& folder, const Motion& motion, std::string& error) {
    std::error_code ignored;
    std::filesystem::create_directories(folder / L"motions", ignored);
    const auto name = freeFile(folder / L"motions", motion.name, ".motion");
    if (!writeMotion(folder / L"motions" / std::filesystem::u8path(name), motion)) {
        error = TR_MARK("The animation could not be saved. Check the disk has room.");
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
        error = TR_MARK("The camera could not be copied into the pack.");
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

// How long a sound file plays, decoding it for that (at most 30 s): 0 when it doesn't decode, with why. The game may let
// a decoded sound go at any moment (sound::forget, as a scene ends or a pack is picked), even between it decoding and
// its length being read: so the length is read first, and counts only while the file is decoded (sound::length gives
// 0 otherwise); one let go is asked for again.
double decodedLength(const std::filesystem::path& target, std::string& error) {
    sound::prepare(target);
    for (int i = 0; i < 600; ++i) {
        if (const double seconds = sound::length(target); seconds > 0.) return seconds;
        const auto state = sound::state(target, &error);
        if (state == sound::State::failed) return 0.;
        if (state == sound::State::unknown) sound::prepare(target);
        Sleep(50);
    }
    error = TR_MARK("The sound took too long to decode.");
    return 0.;
}

// A sound just put in the pack's sounds folder as `file`: its length is known once it decodes, and one that doesn't
// decode is taken out again.
std::optional<Sound> decodeStored(const std::filesystem::path& target, const std::string& file, const std::string& name,
                                  std::string& error) {
    const double seconds = decodedLength(target, error);
    if (!(seconds > 0.)) {
        std::error_code failed;
        std::filesystem::remove(target, failed);
        return std::nullopt;
    }
    Sound sound;
    sound.file = file;
    sound.name = name;
    sound.length = static_cast<float>((std::max)(.05, seconds));
    return sound;
}

// ---- Sounds shared between packs ----
// SexLab's and OStim's sounds go into every scene an import makes: a whole SexLab pack would keep hundreds of copies of
// the same few files. So a sound already in another pack, byte for byte, goes in as a hard link to that file: one file
// on the disk, and still a whole file in each pack, so packs can be removed, moved or shared one by one. F.A.P.S never
// writes into a stored sound (a changed one goes in under a new name). Where a link can't be made (a drive without
// them, a file linked 1023 times already) the sound is written as before.
struct SharedSound {
    std::filesystem::path path;
    std::filesystem::file_time_type written{};
    std::uint64_t hash = 0;
    bool hashed = false;
    bool full = false;  // can't be linked to (again)
};
std::mutex sharedLock;
bool sharedSeeded = false;
std::multimap<std::uintmax_t, SharedSound> sharedSounds;  // by size

std::uint64_t soundHash(const unsigned char* data, std::size_t size) {
    return static_cast<std::uint64_t>(skyrim::xxHash32(data, size, 0x9E3779B9u)) << 32 | skyrim::xxHash32(data, size, 0x85EBCA6Bu);
}

// The packs' stored sounds, once a run (under sharedLock): only names and sizes, each read when a sound of its size
// comes along.
void seedSharedSounds() {
    if (sharedSeeded) return;
    sharedSeeded = true;
    std::error_code error;
    const auto options = std::filesystem::directory_options::skip_permission_denied;
    for (std::filesystem::recursive_directory_iterator it(longPath(packsFolder()), options, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        if (!it->is_regular_file(ignored) || _wcsicmp(it->path().parent_path().filename().c_str(), L"sounds") != 0) continue;
        const auto size = it->file_size(ignored);
        if (ignored || size == 0) continue;
        SharedSound known;
        known.path = it->path();
        known.written = it->last_write_time(ignored);
        if (!ignored) sharedSounds.emplace(size, std::move(known));
    }
}

// Makes `target` a hard link to a stored sound holding exactly `bytes`, if there is one.
bool linkSharedSound(const std::filesystem::path& target, const std::vector<unsigned char>& bytes) {
    std::lock_guard lock(sharedLock);
    seedSharedSounds();
    const auto hash = soundHash(bytes.data(), bytes.size());
    const auto [first, last] = sharedSounds.equal_range(bytes.size());
    for (auto it = first; it != last;) {
        auto& known = it->second;
        if (known.full) {
            ++it;
            continue;
        }
        std::error_code error;
        const auto size = std::filesystem::file_size(longPath(known.path), error);
        const auto time = error ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(longPath(known.path), error);
        if (error || size != bytes.size()) {  // gone, or no longer the same file
            it = sharedSounds.erase(it);
            continue;
        }
        if (!known.hashed || time != known.written) {
            std::ifstream in(longPath(known.path), std::ios::binary);
            std::vector<unsigned char> held(bytes.size());
            if (!in.read(reinterpret_cast<char*>(held.data()), static_cast<std::streamsize>(held.size()))) {
                it = sharedSounds.erase(it);
                continue;
            }
            known.hash = soundHash(held.data(), held.size());
            known.hashed = true;
            known.written = time;
        }
        if (known.hash == hash) {
            if (CreateHardLinkW(longPath(target).c_str(), longPath(known.path).c_str(), nullptr)) {
                // The link is as good a source as the file: it stays when the pack first holding it goes.
                SharedSound linked = known;
                linked.path = target;
                sharedSounds.emplace(bytes.size(), std::move(linked));
                return true;
            }
            // Linked 1023 times already, or on a drive without links: not tried again this run.
            known.full = true;
        }
        ++it;
    }
    return false;
}

// A sound just written into a pack: one later packs can share.
void rememberSharedSound(const std::filesystem::path& target, const std::vector<unsigned char>& bytes) {
    std::lock_guard lock(sharedLock);
    seedSharedSounds();
    std::error_code error;
    SharedSound known;
    known.path = target;
    known.written = std::filesystem::last_write_time(longPath(target), error);
    known.hash = soundHash(bytes.data(), bytes.size());
    known.hashed = true;
    if (!error) sharedSounds.emplace(bytes.size(), std::move(known));
}

// A sound made playable from Skyrim's files (core/skyaudio.h: a .fuz unwrapped, an .xwm rewritten as a WAV), written
// into the pack's sounds folder as <name><extension>: the file's name there.
std::optional<std::string> writeSoundBytes(const std::filesystem::path& folder, const skyrim::PlayableAudio& audio, const std::string& name,
                                           std::string& error) {
    std::error_code failed;
    std::filesystem::create_directories(folder / L"sounds", failed);
    auto type = std::filesystem::path(audio.extension).u8string();
    for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto file = freeFile(folder / L"sounds", name, type);
    const auto target = folder / L"sounds" / std::filesystem::u8path(file);
    bool written = false;
    if (safeFile(file) && !audio.bytes.empty()) {
        written = linkSharedSound(target, audio.bytes);
        if (!written) {
            std::ofstream out(longPath(target), std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(audio.bytes.data()), static_cast<std::streamsize>(audio.bytes.size()));
            out.close();
            written = !out.fail();
            if (written) rememberSharedSound(target, audio.bytes);
        }
    }
    if (!written) {
        std::filesystem::remove(target, failed);
        error = TR_MARK("The sound could not be copied into the pack.");
        return std::nullopt;
    }
    return file;
}

// The same, decoded once for its length, as a copied file is.
std::optional<Sound> storeSoundBytes(const std::filesystem::path& folder, const skyrim::PlayableAudio& audio, const std::string& name,
                                     std::string& error) {
    const auto file = writeSoundBytes(folder, audio, name, error);
    if (!file) return std::nullopt;
    return decodeStored(folder / L"sounds" / std::filesystem::u8path(*file), *file, name, error);
}

std::optional<Sound> storeSound(const std::filesystem::path& folder, const std::filesystem::path& path, std::string& error) {
    // Skyrim's .xwm and .fuz don't play as they are: they go in as the WAV inside them.
    if (sound::isPickableSound(path) && !sound::isSoundFile(path)) {
        skyrim::PlayableAudio audio;
        if (!skyrim::readPlayable(path, audio, error)) return std::nullopt;
        return storeSoundBytes(folder, audio, mmdName(path), error);
    }
    std::error_code failed;
    std::filesystem::create_directories(folder / L"sounds", failed);
    auto type = path.extension().u8string();
    for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto name = freeFile(folder / L"sounds", mmdName(path), type);
    const auto target = folder / L"sounds" / std::filesystem::u8path(name);
    if (!safeFile(name) || !std::filesystem::copy_file(longPath(path), target, failed) || failed) {
        error = TR_MARK("The sound could not be copied into the pack.");
        return std::nullopt;
    }
    return decodeStored(target, name, mmdName(path), error);
}

// Copies a sound into the pack and puts it on the timeline at `at`. Music keeps the time, unless a sound already does;
// otherwise a long sound is most likely the music, and keeps it.
bool addSoundFile(const std::filesystem::path& folder, Pack& pack, const std::filesystem::path& path, float at, bool music,
                  std::string& error) {
    auto sound = storeSound(folder, path, error);
    if (!sound) return false;
    sound->start = at;
    const bool led = std::any_of(pack.sounds.begin(), pack.sounds.end(), [](const Sound& s) { return s.clock; });
    sound->clock = !led && (music || sound->length > 20.f);
    pack.sounds.push_back(std::move(*sound));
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
    if (homeFolder.empty()) throw std::runtime_error(TR_MARK("F.A.P.S hasn't started yet."));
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
        if (sound::isPickableSound(path)) {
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

bool isSkyrimClip(const std::filesystem::path& file) { return _wcsicmp(file.extension().c_str(), L".hkx") == 0; }

// Skyrim's data around one import job (core/skydata.h): the pack's own Data folder, the folders near the scene file
// (SexLab Framework kept beside the packs), Skyrim's own Data folder and Mod Organizer's mods. Looked for the first time
// a sound needs it, then kept for every pack the job makes, so the folders are walked and the plugins read once.
class SkyrimSources {
public:
    // `packData`: skyrim::Clips::folder for a scene (or empty); `sceneFile`: the scene file, or a bare clip.
    SkyrimSources(std::filesystem::path packData, std::filesystem::path sceneFile)
        : packData_(std::move(packData)), sceneFile_(std::move(sceneFile)) {}
    const skyrim::Data& data() {
        if (!data_) {
            // A folder that can't be read is only a place without sounds; it never stops an import.
            try { data_ = skyrim::Data::around(packData_, sceneFile_); }
            catch (const std::exception&) { data_ = skyrim::Data(); }
        }
        return *data_;
    }
    // SexLab's sound sets, OStim's (its actions and voice sets) and the OSoundtracks songs in that data, each looked for
    // once for the whole job.
    const skyrim::SexLabSounds& sexLab() {
        if (!sexLab_) {
            try { sexLab_ = skyrim::sexLabSounds(data()); }
            catch (const std::exception&) { sexLab_ = skyrim::SexLabSounds(); }
        }
        return *sexLab_;
    }
    const skyrim::OStimSounds& ostim() {
        if (!ostim_) {
            try { ostim_ = skyrim::ostimSounds(data()); }
            catch (const std::exception&) { ostim_ = skyrim::OStimSounds(); }
        }
        return *ostim_;
    }
    const std::vector<skyrim::Soundtrack>& soundtracks() {
        if (!soundtracks_) {
            try { soundtracks_ = skyrim::soundtracks(data()); }
            catch (const std::exception&) { soundtracks_.emplace(); }
        }
        return *soundtracks_;
    }
    // Sound files' lengths as their bytes say them (soundSeconds), by dataSoundKey.
    std::map<std::wstring, float> lengths;

private:
    std::filesystem::path packData_, sceneFile_;
    std::optional<skyrim::Data> data_;
    std::optional<skyrim::SexLabSounds> sexLab_;
    std::optional<skyrim::OStimSounds> ostim_;
    std::optional<std::vector<skyrim::Soundtrack>> soundtracks_;
};

// What a pack being made has taken in from Skyrim's files so far.
struct SkyrimMediaImport {
    // Each source's copy in the pack, made once however often it is laid: a loose file by its path (samePath), a file
    // from Skyrim's data by its root and its path there (dataSoundKey). An empty file: it couldn't be stored.
    std::map<std::wstring, Sound> files;
    std::set<std::pair<std::wstring, float>> placed;
    std::set<std::string> warnings;
    // Where sounds not beside the clip are looked for (SoundPlay ids in plugins); none: only beside the clip.
    SkyrimSources* sources = nullptr;
    // The sound named like the clip, beside it, is its song. A scene whose own music was found elsewhere (an OStim
    // scene's OSoundtracks song) turns this off, so the same song isn't laid twice.
    bool sameNameSound = true;
    // A song laid once over a looping stage (addSkyrimMedia's song), by its path: its block in the pack, and the end of
    // the last stage it covers, so a stage after it playing the same clip draws that block on rather than laying a copy.
    struct Song {
        std::size_t block = 0;
        float until = 0.f;
    };
    std::map<std::wstring, Song> songs;
};

// The sound files a player may keep beside a clip: what F.A.P.S plays, and Skyrim's .xwm and .fuz.
std::filesystem::path nearbySound(const std::filesystem::path& folder, const std::filesystem::path& stem, bool& ambiguous) {
    std::filesystem::path found;
    std::error_code ignored;
    std::vector<const wchar_t*> types(std::begin(sound::fileExtensions), std::end(sound::fileExtensions));
    types.insert(types.end(), {L".xwm", L".fuz"});
    for (const auto* type : types) {
        auto path = folder / stem;
        path += type;
        if (!std::filesystem::is_regular_file(longPath(path), ignored)) continue;
        if (!found.empty()) {
            ambiguous = true;
            return {};
        }
        found = std::move(path);
    }
    return found;
}

// A source's copy in the pack under `key`, stored by `store` the first time it is asked for. Null when it couldn't be
// stored (said once, in the warnings).
template<class Store>
const Sound* storedOnce(SkyrimMediaImport& media, const std::wstring& key, const std::string& label, Store&& store) {
    const auto [found, fresh] = media.files.try_emplace(key);
    if (fresh) {
        std::string error;
        if (auto sound = store(error)) found->second = std::move(*sound);
        else media.warnings.insert(because(label, error));
    }
    return found->second.file.empty() ? nullptr : &found->second;
}

const Sound* looseSound(const std::filesystem::path& folder, SkyrimMediaImport& media, const std::filesystem::path& path) {
    return storedOnce(media, samePath(path), path.filename().u8string(), [&](std::string& error) { return storeSound(folder, path, error); });
}

// A file in Skyrim's data, the same file wherever it is asked for from: its root's folder and its path there (as
// skyrim::dataPath writes it, byte for byte).
std::wstring dataSoundKey(const skyrim::Root& root, std::string_view path) {
    const auto inside = skyrim::dataPath(path);
    std::wstring key = samePath(root.folder()) + L"|";
    for (const char c : inside) key += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return key;
}

// A name for a sound from Skyrim's data (paths in it are UTF-8 already), for its block and its file: its own name, after
// its folder's when that alone says nothing (SexLab's "000", "001"... in fxsex01).
std::string dataSoundName(std::string_view path) {
    const auto inside = skyrim::dataPath(path);
    const auto slash = inside.rfind('\\');
    auto name = slash == std::string::npos ? inside : inside.substr(slash + 1);
    if (const auto dot = name.rfind('.'); dot != std::string::npos && dot > 0) name.resize(dot);
    const bool plain = std::none_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
    if (plain && slash != std::string::npos && slash > 0) {
        const auto before = inside.rfind('\\', slash - 1);
        const auto from = before == std::string::npos ? 0 : before + 1;
        name = inside.substr(from, slash - from) + " " + name;
    }
    return name;
}

// A file's or folder's name as the disk writes it: paths in Skyrim's data are kept in lower case.
std::filesystem::path writtenName(const std::filesystem::path& path) {
    WIN32_FIND_DATAW found{};
    const auto handle = FindFirstFileW(longPath(path).c_str(), &found);
    if (handle == INVALID_HANDLE_VALUE) return path.filename();
    FindClose(handle);
    return found.cFileName;
}

// The same name, as a loose file's own name writes it ("Flat_L01" rather than "flat_l01"); an archived file's names are
// lower case anyway.
std::string dataSoundName(const skyrim::Root& root, std::string_view path) {
    const auto plainName = dataSoundName(path);
    const auto loose = root.origin(path);
    if (loose.empty() || _wcsicmp(loose.extension().c_str(), L".bsa") == 0) return plainName;
    auto name = writtenName(loose).stem().u8string();
    const bool plain = std::none_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
    if (plain && loose.has_parent_path()) name = writtenName(loose.parent_path()).u8string() + " " + name;
    return skyrim::lower(name) == skyrim::lower(plainName) ? name : plainName;
}

// A file in Skyrim's data: its length in seconds as its bytes say it (a WAV, or an .xwm or .fuz made one), worked out
// once a job; 0 when they don't say (an MP3), -1 when it can't be read or made playable.
float soundSeconds(SkyrimSources& sources, const skyrim::Root& root, const std::string& path) {
    const auto [found, fresh] = sources.lengths.try_emplace(dataSoundKey(root, path), -1.f);
    if (fresh) {
        std::vector<unsigned char> bytes;
        skyrim::PlayableAudio audio;
        std::string error;
        if (root.read(path, bytes, error) && skyrim::makePlayable(bytes, audio, error)) {
            const double seconds = audio.seconds();
            found->second = std::isfinite(seconds) && seconds > 0. ? static_cast<float>((std::min)(seconds, 7200.)) : 0.f;
        }
    }
    return found->second;
}

// A file from Skyrim's data - loose in a root or in one of its archives - made playable and stored in the pack once as
// `name`: a scene's own sounds, its song, a clip's SoundPlay sounds. One whose bytes say its length (a WAV, an .xwm, a
// .fuz) is written as it is made playable and not decoded here: a scene lays dozens, and every one decoded during the
// import would stay in the game's memory. Others (an MP3) are decoded for it, and their decoded sound let go again once
// its length is known.
const Sound* cueSound(const std::filesystem::path& folder, SkyrimMediaImport& media, const skyrim::Root& root, const std::string& path,
                      const std::string& name) {
    return storedOnce(media, dataSoundKey(root, path), skyrim::dataPath(path), [&](std::string& error) -> std::optional<Sound> {
        skyrim::PlayableAudio audio;
        {
            std::vector<unsigned char> bytes;
            if (!root.read(path, bytes, error) || !skyrim::makePlayable(bytes, audio, error)) return std::nullopt;
        }
        const double seconds = audio.seconds();
        if (!std::isfinite(seconds) || seconds < .05) {
            auto sound = storeSoundBytes(folder, audio, name, error);
            if (sound) sound::forget(folder / L"sounds" / std::filesystem::u8path(sound->file));
            return sound;
        }
        const auto file = writeSoundBytes(folder, audio, name, error);
        if (!file) return std::nullopt;
        Sound sound;
        sound.file = *file;
        sound.name = name;
        sound.length = static_cast<float>((std::min)(seconds, 7200.));
        return sound;
    });
}

// A block that must end by `end` (its stage's end, mostly), its start and length as pack.json keeps them: to four
// decimals each (core/pack.cpp). Rounded apart, the two could add up to a tenth of a millisecond past the stage, where
// the block would play into the next stage's first moment and make the pack longer than its stages; so the length is cut
// to what, read back, still ends in time.
void endBy(Sound& block, float end) {
    const auto written = [](long long tenThousandths) { return static_cast<float>(double(tenThousandths) / 1e4); };
    const auto start = std::llround(double(block.start) * 1e4), last = std::llround(double(end) * 1e4);
    const double limit = (std::min)(double(end), double(written(last)));
    auto length = (std::min)(std::llround(double(block.length) * 1e4), last - start);
    block.start = written(start);
    while (length > 0 && double(block.start) + double(written(length)) > limit) --length;
    block.length = written((std::max)(length, 0ll));
}

// A stored sound's block on the Sound lane at `at`, at most `available` long: once for each source and moment.
void placeSound(Pack& pack, SkyrimMediaImport& media, const std::wstring& key, const Sound& stored, float at, float available, float volume) {
    if (available < .02f || pack.sounds.size() >= 2048 || !media.placed.emplace(key, at).second) return;
    auto sound = stored;
    sound.start = at;
    sound.length = (std::min)(sound.length, available);
    sound.volume = volume;
    endBy(sound, at + available);
    pack.sounds.push_back(std::move(sound));
}

void addSkyrimSound(const std::filesystem::path& folder, Pack& pack, SkyrimMediaImport& media,
                    const std::filesystem::path& path, float at, float available, float volume) {
    if (available < .02f || pack.sounds.size() >= 2048) return;
    if (const auto* stored = looseSound(folder, media, path)) placeSound(pack, media, samePath(path), *stored, at, available, volume);
}

void addDataSound(const std::filesystem::path& folder, Pack& pack, SkyrimMediaImport& media, const skyrim::Root& root,
                  const std::string& path, float at, float available, float volume) {
    if (available < .02f || pack.sounds.size() >= 2048) return;
    if (const auto* stored = cueSound(folder, media, root, path, dataSoundName(path)))
        placeSound(pack, media, dataSoundKey(root, path), *stored, at, available, volume);
}

// A pick among a sound record's files that comes out the same at every import of the clip: FNV-1a of the clip's name
// and the moment, in milliseconds.
std::uint32_t soundPick(const std::string& clip, float at) {
    std::uint32_t hash = 2166136261u;
    const auto mix = [&](char c) { hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u; };
    for (const char c : skyrim::lower(clip)) mix(c);
    mix('|');
    for (const char c : std::to_string(std::lround(static_cast<double>(at) * 1000.))) mix(c);
    return hash;
}

// A Skyrim clip's faces and sounds: its companion .faps.json, the songs picked with it or the sound named like it beside
// it, and its SoundPlay annotations - a sound of that name beside it, else the plugins' sound record of that name in
// Skyrim's data. `period` is the clip's own length on the timeline; `looping`: its stage loops until Next stage.
void addSkyrimMedia(const std::filesystem::path& folder, Pack& pack, SkyrimMediaImport& media,
                    const std::filesystem::path& source, const std::vector<hkx::SoundEvent>& events,
                    const Clip& clip, float period, bool looping, const std::vector<std::filesystem::path>& picked = {}) {
    skyrim::ClipMedia cues;
    std::string error;
    if (!skyrim::readClipMedia(source, cues, error)) media.warnings.insert(error);
    const auto beside = source.parent_path();
    const auto name = source.filename().u8string();
    const auto show = [&](float when, const auto& apply) {
        const float within = when / clip.speed;
        if (within >= period) return;
        for (unsigned cycle = 0; cycle < (clip.loop ? 256u : 1u); ++cycle) {
            const float offset = period * float(cycle) + within;
            const float available = (std::min)(clip.length - offset, period - within);
            if (available < .02f) break;
            apply(clip.start + offset, available);
        }
    };
    for (const auto& cue : cues.faces) {
        if (std::find(faceNames().begin(), faceNames().end(), cue.face) == faceNames().end() ||
            std::find(faceParts().begin(), faceParts().end(), cue.part) == faceParts().end()) {
            media.warnings.insert(because(name, TR_SAY("Unknown face or face part in its companion ({face}).", {"face", cue.face})));
            continue;
        }
        show(cue.start, [&](float at, float available) {
            if (pack.expressions.size() >= 2048) return;
            const auto length = (std::min)(cue.length / clip.speed, available);
            if (length < .02f) return;
            Expression face;
            face.role = clip.role;
            face.face = cue.face;
            face.part = cue.part;
            face.start = at;
            face.length = length;
            face.strength = cue.strength;
            face.fadeIn = (std::min)(cue.fadeIn / clip.speed, length);
            face.fadeOut = (std::min)(cue.fadeOut / clip.speed, length);
            pack.expressions.push_back(std::move(face));
        });
    }
    const auto audio = [&](const std::filesystem::path& path, float start, float length, float volume) {
        show(start, [&](float at, float available) {
            addSkyrimSound(folder, pack, media, path, at, length > 0.f ? (std::min)(length / clip.speed, available) : available, volume);
        });
    };
    std::set<std::wstring> explicitFiles;
    if (cues.sounds) for (const auto& cue : *cues.sounds) {
        // Skyrim's .xwm and .fuz go into the pack as WAVs, so their names follow the pack's rules for a WAV.
        auto asStored = cue.file;
        if (const auto dot = asStored.rfind('.'); dot != std::string::npos) {
            const auto type = skyrim::lower(asStored.substr(dot));
            if (type == ".xwm" || type == ".fuz") asStored.replace(dot, std::string::npos, ".wav");
        }
        if (!safeFile(asStored)) {
            media.warnings.insert(because(name, TR_MARK("A sound cue needs a filename beside the HKX.")));
            continue;
        }
        std::filesystem::path path;
        try { path = beside / std::filesystem::u8path(cue.file); }
        catch (const std::filesystem::filesystem_error&) {
            media.warnings.insert(because(name, TR_MARK("A companion sound filename could not be read.")));
            continue;
        }
        if (!sound::isPickableSound(path)) {
            media.warnings.insert(because(name, TR_SAY("Unsupported audio file {file}.", {"file", cue.file})));
            continue;
        }
        explicitFiles.insert(samePath(path));
        audio(path, cue.start, cue.length, cue.volume);
    }
    // A song longer than the clip, in a stage that loops (Ballroom Dancing's dances): once from the clip's start, playing
    // on over the laps - only the first lap starts it, and it plays through - rather than cut at the clip's end and
    // started again every lap. Its block ends with the stage, so the pack is no longer than its stages; a stage straight
    // after it with the same clip draws the same block on, so the song carries on over Next stage instead of a second
    // copy starting over it. Otherwise a song is laid as any sound is, and with a clip on its own (no looping stage) it
    // keeps the time, as music does, unless a sound already does.
    const auto song = [&](const std::filesystem::path& path) {
        const auto* stored = looping ? looseSound(folder, media, path) : nullptr;
        if (!stored || stored->length <= period + .01f) {
            const auto before = pack.sounds.size();
            const bool led = std::any_of(pack.sounds.begin(), pack.sounds.end(), [](const Sound& s) { return s.clock; });
            audio(path, 0.f, 0.f, 1.f);
            if (!looping && !led && pack.sounds.size() > before) pack.sounds[before].clock = true;
            return;
        }
        const auto key = samePath(path);
        const float end = clip.start + clip.length;
        if (const auto laid = media.songs.find(key);
            laid != media.songs.end() && laid->second.block < pack.sounds.size() && std::abs(laid->second.until - clip.start) < 1e-3f) {
            auto& block = pack.sounds[laid->second.block];
            block.length = (std::max)(.02f, (std::min)(stored->length - skyrim::throughMargin, end - block.start));
            endBy(block, end);
            laid->second.until = end;
            return;
        }
        if (pack.sounds.size() >= 2048 || !media.placed.emplace(key, clip.start).second) return;
        auto block = *stored;
        block.start = clip.start;
        block.length = (std::max)(.02f, (std::min)(stored->length - skyrim::throughMargin, clip.length));
        endBy(block, end);
        block.through = true;
        block.every = 0;
        media.songs[key] = {pack.sounds.size(), end};
        pack.sounds.push_back(std::move(block));
    };
    for (const auto& path : picked)
        if (!explicitFiles.count(samePath(path))) song(path);
    if (!cues.sounds && picked.empty() && media.sameNameSound) {
        bool ambiguous = false;
        const auto match = nearbySound(beside, source.stem(), ambiguous);
        if (!match.empty()) song(match);
        else if (ambiguous) media.warnings.insert(because(name, TR_MARK("Multiple sounds match the clip name.")));
    }
    // SoundPlay.<id> as Skyrim plays it: the sound record of that name in the plugins, one of its files (the same one
    // at every import of this clip), loose or archived, at the record's own loudness. False when no plugin names it.
    const auto playRecord = [&](const hkx::SoundEvent& event) {
        if (!media.sources) return false;
        const auto& data = media.sources->data();
        const auto record = data.sound(event.id);
        if (!record || record->files.empty()) return false;
        const auto* own = record->root < data.roots().size() ? &data.roots()[record->root] : nullptr;
        const auto count = record->files.size();
        const auto first = count == 1 ? std::size_t{0} : std::size_t{soundPick(source.stem().u8string(), event.start) % count};
        const float volume = std::clamp(std::pow(10.f, -std::abs(record->attenuation) / 20.f), .05f, 1.f);
        for (std::size_t k = 0; k < count; ++k) {
            std::string found;
            const auto* root = data.holding(record->files[(first + k) % count], &found, own);
            if (!root) continue;
            show(event.start, [&](float at, float available) { addDataSound(folder, pack, media, *root, found, at, available, volume); });
            return true;
        }
        // Translators: SoundPlay.<id> is how a Skyrim animation asks for a sound. {plugin} is a file, such as SexLab.esm.
        media.warnings.insert(because(name, TR_SAY("SoundPlay.{id} is {plugin}'s, but its sound files are not in Skyrim's data here.",
                                                   {"id", event.id}, {"plugin", record->plugin})));
        return true;
    };
    for (const auto& event : events) {
        const auto validId = [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        };
        if (event.id.size() > 150 || !std::all_of(event.id.begin(), event.id.end(), validId)) continue;
        bool ambiguous = false;
        const auto match = nearbySound(beside, std::filesystem::u8path(event.id), ambiguous);
        if (!match.empty()) audio(match, event.start, 0.f, 1.f);
        else if (ambiguous || !playRecord(event))
            media.warnings.insert(because(name, ambiguous ? TR_SAY("Multiple sounds match SoundPlay.{id}.", {"id", event.id})
                                                          : TR_SAY("No loose sound matches SoundPlay.{id}.", {"id", event.id})));
    }
}

std::string skyrimMediaWarnings(const std::set<std::string>& warnings) {
    std::string result;
    for (const auto& warning : warnings) {
        if (!result.empty()) result += '\n';
        result += warning;
    }
    return result;
}

std::vector<Result> importMotionFiles(const std::vector<std::filesystem::path>& chosenFiles, bool together) {
    std::vector<std::filesystem::path> files, songs;
    for (const auto& path : chosenFiles) (sound::isPickableSound(path) ? songs : files).push_back(path);
    std::vector<Result> results;
    Pack pack;
    std::filesystem::path folder;
    SkyrimMediaImport skyrimMedia;
    std::map<std::wstring, SkyrimSources> skyrimSources;  // a bare clip's: the data around its folder
    std::size_t made = 0;
    std::string problems, notes;
    const auto add = [](std::string& to, const std::string& line) { to += (to.empty() ? "" : "\n") + line; };
    const auto begin = [&](const std::string& name) {
        pack = {};
        pack.id = newId();
        pack.name = name;
        folder = freeFolder(name);
        made = 0;
        skyrimMedia = {};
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
        else add(problems, about(mmdName(files[i], true), read[i].error));
    }
    // Music chosen with the dances: each with the first dance from its folder, or else the first dance.
    std::vector<std::vector<std::filesystem::path>> music(files.size());
    for (const auto& song : songs) {
        std::size_t to = files.size();
        const auto songFolder = samePath(song.parent_path());
        for (std::size_t j = 0; j < files.size(); ++j)
            if (!read[j].motions.empty() && isSkyrimClip(files[j]) && samePath(files[j].parent_path()) == songFolder &&
                samePath(files[j].stem()) == samePath(song.stem())) {
                to = j;
                break;
            }
        if (to < files.size()) {
            music[to].push_back(song);
            continue;
        }
        for (std::size_t j = 0; j < files.size(); ++j) {
            if (read[j].motions.empty()) continue;
            if (to == files.size()) to = j;
            if (samePath(files[j].parent_path()) == songFolder) {
                to = j;
                break;
            }
        }
        if (to < files.size()) music[to].push_back(song);
        else add(problems, TR_SAY("{file}: music goes with a dance. Choose them together.", {"file", mmdName(song, true)}));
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
        for (const auto& note : file.notes) add(notes, about(mmdName(path, true), note));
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
        const auto clipBefore = pack.clips.size();
        for (std::size_t i = 0; i < file.motions.size(); i += people) {
            float longest = 0.f;
            for (std::size_t k = 0; k < people && i + k < file.motions.size(); ++k) {
                const auto& motion = *file.motions[i + k];
                const auto role = firstRole + k;
                if (role >= 8) {
                    add(problems, TR_MARK("A pack holds at most eight characters."));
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
                add(problems, about(mmdName(files[extra], true), cameraError));
        }
        // Its music, from frame 0 (where MMD starts a dance's music) and keeping the time, so every frame of the dance,
        // its faces and its camera stays with the song.
        std::string soundError;
        if (isSkyrimClip(path)) {
            if (pack.clips.size() > clipBefore) {
                const auto& clip = pack.clips[clipBefore];
                const auto facesBefore = pack.expressions.size(), soundsBefore = pack.sounds.size();
                skyrimMedia.sources = &skyrimSources.try_emplace(samePath(path.parent_path()), std::filesystem::path(), path).first->second;
                addSkyrimMedia(folder, pack, skyrimMedia, path, file.skyrimSounds, clip, clip.length, false, music[index]);
                if (pack.expressions.size() > facesBefore || pack.sounds.size() > soundsBefore)
                    // Translators: what came with an animation: {faces} is how many moments a face is made, {sounds} how many a sound
                    // is played. Either may be 0 or 1.
                    add(notes, TR_SAY("{file} added {faces} face and {sounds} sound cues.", {"file", mmdName(path, true)},
                                      {"faces", pack.expressions.size() - facesBefore}, {"sounds", pack.sounds.size() - soundsBefore}));
                const auto warnings = skyrimMediaWarnings(skyrimMedia.warnings);
                if (!warnings.empty()) add(problems, warnings);
                skyrimMedia.warnings.clear();
            }
        } else for (const auto& song : music[index])
            if (!addSoundFile(folder, pack, song, 0.f, true, soundError)) add(problems, about(mmdName(song, true), soundError));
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
            else add(problems, about(mmdName(beside.music, true), soundError));
        }
        if (!came.empty()) {
            auto list = came[0];
            for (std::size_t k = 1; k < came.size(); ++k)
                // Translators: the end of a list of files: "a.vmd, b.vmd and c.wav".
                list = k + 1 < came.size() ? list + ", " + came[k] : TR_SAY("{list} and {last}", {"list", list}, {"last", came[k]});
            // Translators: a dance found its camera, faces or music beside it. {list} is their files.
            add(notes, TR_SAY("{file} took {list} from its folder.", {"file", mmdName(path, true)}, lang::inner("list", list)));
        }
        if (!joins) made += people;
        // Translators: an animation of the hands or the head alone, played on top of another one.
        else add(notes, TR_SAY("{file} lies over {who}'s dance: it moves only the parts it keys.", {"file", mmdName(path, true)},
                               {"who", pack.roles[*joins].name}));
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
        if (last.error.empty()) last.error = problems.empty() ? TR_MARK("Nothing was imported.") : problems;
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
        if (end > at && total++ < most) out += (shown++ ? "\n" : "") + lang::cut(lines.substr(at, end - at), width);
        at = end + 1;
    }
    // Translators: the last line of a list that is cut short: what else was left out.
    if (const auto more = total - shown) out += "\n" + TRN_SAY(more, "...and {n} more.", "...and {n} more.", {"n", more});
    return out;
}

struct SkyrimStageClip {
    Clip clip;
    std::filesystem::path source;
    std::vector<hkx::SoundEvent> sounds;
};

// One actor's clip for a Skyrim stage. P+ FNIS lists can prefix the event name with their pack ID.
bool skyrimClip(const skyrim::Clips& clips, const std::string& event, const std::filesystem::path& folder, int role, float at,
                SkyrimStageClip& pending, std::string& problems, std::string& error, const std::string& prefix = {}) {
    auto found = prefix.empty() ? clips.byEvent.end() : clips.byEvent.find(skyrim::lower(prefix + event));
    if (found == clips.byEvent.end()) found = clips.byEvent.find(skyrim::lower(event));
    if (found == clips.byEvent.end()) {
        // Translators: {name} is an animation as a Skyrim scene names it; a clip is the file it plays.
        problems += (problems.empty() ? "" : "\n") + TR_SAY("{name} has no clip", {"name", event});
        return false;
    }
    auto file = importMotion(found->second);
    if (file.motions.empty()) {
        problems += (problems.empty() ? "" : "\n") + because(event, file.error);
        return false;
    }
    const auto& motion = *file.motions.front();
    const auto stored = storeMotion(folder, motion, error);
    if (stored.empty()) return false;
    pending.clip = clipFor(motion, stored, role, at, true);
    pending.clip.name = event;
    pending.source = found->second;
    pending.sounds = std::move(file.skyrimSounds);
    return true;
}

// A stage's clips, each as long as the stage (a shorter clip loops inside it), with their faces and sounds. `looping`:
// the stage loops until Next stage.
void addSkyrimStage(const std::filesystem::path& folder, Pack& pack, SkyrimMediaImport& media,
                    std::vector<SkyrimStageClip>& clips, float length, bool looping) {
    for (auto& entry : clips) {
        auto& clip = entry.clip;
        const auto period = clip.length;
        clip.loop = period < length - .01f;
        clip.length = length;
        addSkyrimMedia(folder, pack, media, entry.source, entry.sounds, clip, period, looping);
        pack.clips.push_back(std::move(clip));
    }
}

// ---- Skyrim: a scene's own sounds ----------------------------------------------------------------

// What one stage of a Skyrim scene says about its sounds, gathered as its clips go in. They are laid once the scene's
// clips are all in the pack (addSceneSounds).
struct SkyrimStageSounds {
    std::size_t section = 0;                       // the stage's section in the pack
    skyrim::Effect effect = skyrim::Effect::none;  // SexLab's effect for it
    bool climax = false;                           // a climax stage: the orgasms as it starts
    int index = 0;   // its place in the scene, 0 the first
    int stages = 1;  // how many of the scene's stages aren't climaxes
    std::vector<skyrim::PlanRole> roles;  // by character; the voices are picked for the whole scene
};

struct SkyrimSceneSounds {
    std::vector<SkyrimStageSounds> stages;
    // An OStim scene: its actions say who moans and what sounds - OStim's own sounds when its data is there, else
    // SexLab's standing in.
    bool ostim = false;
    std::vector<skyrim::SceneAction> actions;
};

// What a scene's sounds came to, for the notes.
struct SkyrimSoundsLaid {
    enum class From { nothing, sexLab, ostim } from = From::nothing;
    std::size_t blocks = 0, left = 0;  // blocks laid, and left out (a pack holds at most 2048)
    std::string voices;                // who moans, in which voice: "Female 1 Classic, Male 1 Calm"
    std::string effect;                // an OStim scene's: the action whose sound plays on the beats
};

// Each character's pelvis, head, hands and feet over one lap of a stage, 60 times a second, where the stage puts them:
// each clip's offset and turn on its motion, as easeStageChanges measures them, a clip shorter than the stage going
// round by its own length and speed as it plays. The beats are found from these (core/skysound.h). A foot is taken at
// its toes, which a footjob rubs with and OStim's footjob names, or at the ankle where the clip has no toes.
std::vector<skyrim::RoleMotion> stageMotions(const std::filesystem::path& folder, const Pack& pack, const Section& section,
                                             std::map<std::string, std::shared_ptr<const Motion>>& motions) {
    using namespace DirectX;
    std::vector<skyrim::RoleMotion> out(pack.roles.size());
    const float lap = section.end - section.start;
    if (!std::isfinite(lap) || lap < .05f) return out;
    const auto count = static_cast<std::size_t>(std::clamp(lap * 60.f, 3.f, 16384.f));
    for (const auto& clip : pack.clips) {
        if (clip.role < 0 || std::size_t(clip.role) >= out.size() || std::abs(clip.start - section.start) > .01f) continue;
        auto& loaded = motions[clip.motion];
        if (!loaded) loaded = readMotion(longPath(folder / L"motions" / std::filesystem::u8path(clip.motion)));
        const auto* motion = loaded.get();
        if (!motion || motion->frames < 1 || motion->places.size() < std::size_t(motion->frames) * sFingers) continue;
        const auto turn = XMMatrixRotationY(XMConvertToRadians(clip.yaw) + (clip.shared ? motion->yaw : 0.f));
        const float duration = motion->duration(), last = float(motion->frames - 1);
        auto& role = out[std::size_t(clip.role)];
        const int leftFoot = motion->has[std::size_t(sLToe)] ? sLToe : sLFoot, rightFoot = motion->has[std::size_t(sRToe)] ? sRToe : sRFoot;
        const std::pair<int, std::vector<skyrim::Point>*> parts[] = {
            {sPelvis, &role.pelvis}, {sHead, &role.head}, {sLHand, &role.leftHand}, {sRHand, &role.rightHand},
            {leftFoot, &role.leftFoot}, {rightFoot, &role.rightFoot}};
        for (const auto& [slot, part] : parts) {
            part->clear();
            if (!motion->has[std::size_t(slot)]) continue;
            part->reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                float time = (std::max)(0.f, clip.in + lap * float(i) / float(count) * clip.speed);
                time = clip.loop && duration > 1e-3f ? std::fmod(time, duration) : (std::min)(time, duration);
                // Between the motion's two nearest frames.
                const float frame = std::clamp(time * motion->fps, 0.f, last);
                const auto first = static_cast<unsigned>(frame);
                const auto next = (std::min)(first + 1, motion->frames - 1);
                const float along = frame - float(first);
                const auto& a = motion->places[std::size_t(first) * sFingers + std::size_t(slot)];
                const auto& b = motion->places[std::size_t(next) * sFingers + std::size_t(slot)];
                const float x = a[0] + (b[0] - a[0]) * along, y = a[1] + (b[1] - a[1]) * along, z = a[2] + (b[2] - a[2]) * along;
                const auto turned = XMVector3Transform(XMVectorSet(x, 0.f, z, 0.f), turn);
                part->push_back({XMVectorGetX(turned) + clip.x, y + clip.lift, XMVectorGetZ(turned) + clip.z});
            }
        }
    }
    return out;
}

// A voice's file is stored under the voice's name ("Classic hot_moans_01"), unless its own name starts with it
// ("Seductive_L03"), so the pack's sounds folder says whose each one is.
std::string voiceFileName(const skyrim::Voice& voice, const skyrim::Root& root, std::string_view path) {
    const auto own = dataSoundName(root, path);
    if (voice.name.empty() || skyrim::lower(own).rfind(skyrim::lower(voice.name), 0) == 0) return own;
    return voice.name + " " + own;
}

// A Skyrim scene's own sounds, as its framework plays them: SexLab's effects and moans, or for an OStim scene OStim's
// sounds when its data is there (SexLab's standing in when only those are). For each stage: the beats, from where the
// bodies meet; then where each effect and moan goes on the stage's loop (core/skysound.h); each file read from where
// the framework keeps it, made playable and stored in the pack once, and laid as a block that plays through the loop on
// the laps the plan says. A pack holds at most 2048 sounds: past that, the latest of each stage's pattern are left out.
SkyrimSoundsLaid addSceneSounds(const std::filesystem::path& folder, Pack& pack, SkyrimMediaImport& media, SkyrimSources& sources,
                                const SkyrimSceneSounds& scene) {
    SkyrimSoundsLaid laid;
    if (scene.stages.empty() || pack.roles.empty()) return laid;
    const auto& data = sources.data();
    const auto& sexLab = sources.sexLab();
    const skyrim::OStimSounds* ostim = scene.ostim && sources.ostim().found ? &sources.ostim() : nullptr;
    if (!ostim && !sexLab.found) return laid;
    laid.from = ostim ? SkyrimSoundsLaid::From::ostim : SkyrimSoundsLaid::From::sexLab;
    const auto roles = pack.roles.size();
    // Where a file is read from: SexLab's from its own root, the whole set from one place; OStim's wherever its sound
    // records found them, its own root first.
    const auto where = [&](const std::string& file, std::string& path) -> const skyrim::Root* {
        if (ostim) return ostim->root < data.roots().size() ? data.holding(file, &path, &data.roots()[ostim->root]) : nullptr;
        path = file;
        return sexLab.root < data.roots().size() ? &data.roots()[sexLab.root] : nullptr;
    };

    // A voice for each character, the same at every import of the scene. OStim gives everyone its default voice set
    // unless a set is made for that character, which F.A.P.S can't tell.
    std::vector<skyrim::Sex> sexes;
    for (const auto& role : pack.roles) sexes.push_back(role.sex == "male" ? skyrim::Sex::male : skyrim::Sex::female);
    const auto& offered = ostim ? ostim->voices : sexLab.voices;
    const auto picked = skyrim::pickVoices(offered, sexes, pack.name);
    std::vector<const skyrim::Voice*> voices(roles, nullptr);
    for (std::size_t r = 0; r < roles; ++r) {
        int index = r < picked.size() ? picked[r] : -1;
        if (ostim) {
            const int standard = sexes[r] == skyrim::Sex::male ? ostim->defaultMale : ostim->defaultFemale;
            if (standard >= 0) index = standard;
        }
        if (index >= 0 && std::size_t(index) < offered.size()) voices[r] = &offered[std::size_t(index)];
    }

    // An OStim scene's actions: who moans (muffled or not), and the sound on its beats. Without OStim's table, F.A.P.S
    // goes by the actions' names and plays SexLab's effect for them.
    const skyrim::OStimSounds unknown;
    std::vector<skyrim::OStimRole> acting;
    std::optional<skyrim::OStimEffect> ostimEffect;
    auto standIn = skyrim::Effect::none;
    if (scene.ostim) {
        acting = skyrim::ostimRoles(ostim ? *ostim : unknown, scene.actions, static_cast<int>(roles));
        if (ostim) ostimEffect = skyrim::ostimEffect(*ostim, scene.actions, static_cast<int>(roles));
        else standIn = skyrim::ostimEffectKind(unknown, scene.actions);
    }
    if (ostimEffect) laid.effect = ostimEffect->action;

    // A file's length, from its bytes; one that doesn't say (an MP3) is stored and decoded for it.
    const auto lengthOf = [&](const std::string& file) -> float {
        std::string path;
        const auto* root = where(file, path);
        if (!root) return 0.f;
        const float seconds = soundSeconds(sources, *root, path);
        if (seconds != 0.f) return (std::max)(seconds, 0.f);
        const auto* stored = cueSound(folder, media, *root, path, dataSoundName(*root, path));
        return stored ? stored->length : 0.f;
    };

    std::map<std::string, std::shared_ptr<const Motion>> motions;
    struct Cue {
        skyrim::SoundCue cue;
        float from = 0.f, to = 0.f;  // its stage's start and end
        bool loops = true;           // the stage loops
    };
    std::vector<Cue> cues;
    // How long each character's voice from the stage planned last plays on into the next (skyrim::voiceTails), and that
    // stage's section: a character still moaning as the stage changes moans again only once that moan is over (the plan
    // has its moans that would start too early sit out the laps they would, SoundCue::after).
    std::vector<float> tails(roles, 0.f);
    auto previous = pack.sections.size();
    for (const auto& stage : scene.stages) {
        if (stage.section >= pack.sections.size()) continue;
        const auto& section = pack.sections[stage.section];
        skyrim::StageSounds plan;
        plan.lap = section.end - section.start;
        // A stage that plays once (a P+ fixed length, an OStim transition) never comes round again: it is planned as its
        // one time through, every sound on it, none waiting for a later lap.
        const bool loops = section.mode == Section::Mode::loop;
        plan.once = !loops;
        plan.stage = stage.index;
        plan.stages = stage.stages;
        plan.climax = stage.climax;
        const auto bodies = stageMotions(folder, pack, section, motions);
        if (ostimEffect) {
            // OStim's sound on every peak it plays it on: no gap of SexLab's between them.
            plan.effects = skyrim::effectTrack(*ostimEffect);
            plan.beats = ostimEffect->timing == skyrim::OStimEffect::Timing::beats
                ? skyrim::findBeats(bodies, plan.lap, ostimEffect->signal, ostimEffect->actor, ostimEffect->target, ostimEffect->inverse)
                : skyrim::findBeats(bodies, plan.lap, skyrim::Signal::pelvis);
        } else {
            // With no effect, the pelvises' beats still give the moans their moments.
            const auto effect = scene.ostim ? standIn : stage.effect;
            plan.beats = skyrim::effectBeats(bodies, plan.lap, effect);
            if (!ostim) plan.effects.files = sexLab.effect(effect);
        }
        if (plan.climax && !ostim) plan.climaxEffects = sexLab.squirt;
        plan.roles = stage.roles;
        plan.roles.resize(roles);
        for (std::size_t r = 0; r < roles; ++r) {
            auto& role = plan.roles[r];
            role.sex = sexes[r];
            role.voice = voices[r];
            if (r < acting.size()) {
                role.silent = role.silent || !(acting[r].moan || acting[r].muffled);
                role.mouthBusy = role.mouthBusy || acting[r].muffled;
                role.kissOnly = acting[r].muffled && !acting[r].oral;
            }
            role.busyUntil = previous + 1 == stage.section ? tails[r] : 0.f;
        }
        plan.seed = skyrim::soundSeed(pack.name, stage.index);
        plan.length = lengthOf;
        auto made = skyrim::planStage(plan);
        tails = skyrim::voiceTails(made, plan.lap, roles);
        previous = stage.section;
        for (auto& cue : made.cues) cues.push_back({std::move(cue), section.start, section.end, loops});
    }

    // The pack's last 2048 places go to what each stage's pattern plays first.
    const std::size_t room = pack.sounds.size() < 2048 ? 2048 - pack.sounds.size() : 0;
    if (cues.size() > room) {
        std::stable_sort(cues.begin(), cues.end(), [](const Cue& a, const Cue& b) { return a.cue.at < b.cue.at; });
        laid.left = cues.size() - room;
        cues.resize(room);
    }
    std::vector<bool> heard(roles, false);
    for (auto& [cue, from, to, loops] : cues) {
        std::string path;
        const auto* root = where(cue.file, path);
        if (!root) continue;
        const bool own = cue.role >= 0 && std::size_t(cue.role) < roles && voices[std::size_t(cue.role)];
        const auto name = own ? voiceFileName(*voices[std::size_t(cue.role)], *root, path) : dataSoundName(*root, path);
        const auto* stored = cueSound(folder, media, *root, path, name);
        if (!stored) continue;
        auto block = *stored;
        if (own) block.name = pack.roles[std::size_t(cue.role)].name + ": " + stored->name;
        // In a lap's last moment a block is too short for every frame rate to land in. The plan keeps its cues out of it
        // (core/skysound.h); one that still lands there starts the next lap of its pattern instead, a moment later, or
        // where that would come round to the pattern's start (or the stage plays once), a moment earlier. Moved on a
        // lap, a moan that sits out laps sits out one more, or it would start just after the lap it was kept out of.
        if (to - from - cue.start < .1f) {
            if (loops && cue.every > 1 && cue.phase + 1 < cue.every && cue.after < skyrim::maxAfter) {
                cue.start = 0.f;
                ++cue.phase;
                if (cue.after > 0) ++cue.after;
            } else {
                cue.start = (std::max)(0.f, to - from - .1f);
            }
        }
        block.start = from + cue.start;
        // As the plan has it (kept a little shorter than its sound, so the sound never starts again from inside it, and
        // never past its stage), but long enough that no frame steps over it: a tenth of a second, or most of a very
        // short sound.
        block.length = (std::min)((std::max)({cue.fileLength - skyrim::throughMargin, (std::min)(.1f, cue.fileLength * .75f), .02f}),
                                  (std::max)(.02f, to - block.start));
        endBy(block, to);
        block.volume = cue.volume;
        block.through = true;
        block.every = cue.every;
        block.phase = cue.phase;
        // A moan that would start under its character's voice from the stage before sits out the laps the plan says.
        block.after = cue.after;
        pack.sounds.push_back(std::move(block));
        ++laid.blocks;
        if (own) heard[std::size_t(cue.role)] = true;
    }
    std::vector<std::string> names;
    std::vector<const skyrim::Voice*> spoken(roles, nullptr);
    for (std::size_t r = 0; r < roles; ++r) {
        names.push_back(pack.roles[r].name);
        if (heard[r]) spoken[r] = voices[r];
    }
    laid.voices = skyrim::voiceSummary(names, spoken);

    // Files stored only to learn their length, never laid, go again.
    std::set<std::string> used;
    for (const auto& sound : pack.sounds) used.insert(sound.file);
    for (auto it = media.files.begin(); it != media.files.end();) {
        if (it->second.file.empty() || used.count(it->second.file)) {
            ++it;
            continue;
        }
        std::error_code ignored;
        std::filesystem::remove(longPath(folder / L"sounds" / std::filesystem::u8path(it->second.file)), ignored);
        it = media.files.erase(it);
    }
    if (laid.left)
        media.warnings.insert(because(pack.name, TRN_SAY(laid.left, "A pack holds at most 2048 sounds, so the last {n} of its stages' sound patterns were left out.",
                                                         "A pack holds at most 2048 sounds, so the last {n} of its stages' sound patterns were left out.", {"n", laid.left})));
    return laid;
}

// The note on a SexLab scene file's sounds: whose, from where and in which voices, or why the scenes are silent and
// where SexLab's files go.
std::string sexLabSoundNote(SkyrimSources& sources, int scenes, const std::string& voices) {
    const auto& found = sources.sexLab();
    if (!found.found)
        return TRN_SAY(scenes, "SexLab's sounds were not found, so the scene is silent. Keep SexLab's files (its Sound folder) in Skyrim's Data folder or in a folder beside your packs.",
                       "SexLab's sounds were not found, so the scenes are silent. Keep SexLab's files (its Sound folder) in Skyrim's Data folder or in a folder beside your packs.",
                       {"n", scenes});
    const lang::Value folder("folder", found.folder.u8string());
    if (scenes != 1) return TR_SAY("Sounds: SexLab's from {folder}, with a voice for each character.", folder);
    // Translators: {voices} is who moans in which voice, by the voices' own names: "Female 1 Classic, Male 1 Calm".
    if (!voices.empty()) return TR_SAY("Sounds: SexLab's from {folder} (moans: {voices}).", folder, {"voices", voices});
    return TR_SAY("Sounds: SexLab's from {folder}.", folder);
}

// The same for an OStim scene. Nothing to say for a scene whose actions make no sound.
std::string ostimSoundNote(SkyrimSources& sources, const SkyrimSoundsLaid& laid, bool actions) {
    const auto where = TR_MARK("Keep OStim Standalone's files (OStim.esp and its Sound and SKSE folders) in Skyrim's Data folder or in a "
                               "folder beside your packs.");
    if (!actions) return {};
    const lang::Value effect("effect", laid.effect), voices("voices", laid.voices);
    if (laid.from == SkyrimSoundsLaid::From::ostim) {
        const lang::Value folder("folder", sources.ostim().folder.u8string());
        if (!laid.blocks) return TR_SAY("OStim's sounds are in {folder}, but none of them play in this scene.", folder);
        if (!laid.effect.empty() && !laid.voices.empty())
            // Translators: {effect} is the OStim action whose sound plays each time the bodies meet, by its own name; {voices} is
            // who moans in which voice, by the voices' own names.
            return TR_SAY("Sounds: OStim's from {folder} ({effect} on the beats, moans: {voices}).", folder, effect, voices);
        if (!laid.effect.empty()) return TR_SAY("Sounds: OStim's from {folder} ({effect} on the beats).", folder, effect);
        if (!laid.voices.empty()) return TR_SAY("Sounds: OStim's from {folder} (moans: {voices}).", folder, voices);
        return TR_SAY("Sounds: OStim's from {folder}.", folder);
    }
    if (laid.from == SkyrimSoundsLaid::From::sexLab && laid.blocks) {
        const lang::Value folder("folder", sources.sexLab().folder.u8string());
        return lang::joined(laid.voices.empty() ? TR_SAY("OStim's own sounds were not found, so SexLab's from {folder} stand in.", folder)
                                                : TR_SAY("OStim's own sounds were not found, so SexLab's from {folder} stand in (moans: {voices}).", folder, voices),
                            where);
    }
    return lang::joined(TR_MARK("OStim's sounds were not found, so the scene is silent."), where);
}

// Notes for packs made from a pack of Skyrim scenes: what was left out, and the kinds of thing not carried over yet.
std::string sceneNote(int made, const char* framework, const std::string& pack, const std::string& skipped, const std::set<std::string>& missingKinds) {
    // Translators: {framework} is SexLab, SexLab P+ or OStim, and {name} the name of the pack of animations made for it.
    auto note = TRN_SAY(made, "{n} scene from the {framework} pack {name}.", "{n} scenes from the {framework} pack {name}.", {"n", made},
                        {"framework", framework}, pack.empty() ? lang::inner("name", TR_MARK("(unnamed)")) : lang::Value("name", pack));
    if (!skipped.empty()) note += "\n" TR_MARK("Left out:") "\n" + brief(skipped);
    if (!missingKinds.empty()) {
        std::string kinds;
        for (const auto& kind : missingKinds) kinds = lang::joined(kinds, kind, ", ");
        // Translators: {kinds} is a list of what F.A.P.S cannot take from Skyrim's scenes: "furniture, strap-ons".
        note += "\n" + TR_SAY("Not carried over yet: {kinds}.", lang::inner("kinds", kinds));
    }
    return note;
}

// ---- Skyrim: SexLab Animation Loader scene lists ---------------------------------------------

// A scene list (SLAnims\json\*.json) as packs, one for each scene: its actors are the characters, sharing the space
// their clips were made in; its stages are sections that loop until Next stage; each actor's stage offsets (forward,
// side, up, rotate) move their clip, and an open mouth is the mouth-open face. SexLab's sounds come along when its files
// are found: each stage's effect (its own or the scene's), the actors' moans (quiet where a stage says so, none with an
// open mouth, as SexLab's classic voices have no muffled ones) and, in the last of two or more stages, the climax.
// What F.A.P.S cannot carry over yet - creatures, props, strap-ons, the schlong's bend - is named in the note.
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
        // Translators: after the file's name and a colon.
        return failed(about(list.filename().u8string(), source.empty() ? std::string(TR_MARK("the file could not be read.")) : error));
    const auto clips = skyrim::findClips(list);
    if (clips.folder.empty())
        return failed(TR_MARK("The SexLab scene list's clips were not found. Keep it in its pack's SLAnims\\json folder, with the pack's "
                              "meshes folder beside SLAnims."));
    SkyrimSources sources(clips.folder, list);
    std::set<std::string> missingKinds, mediaWarnings;
    std::string skipped, voices;
    int made = 0;
    for (const auto& scene : category.scenes) {
        const auto skip = [&](const std::string& why) { skipped += (skipped.empty() ? "" : "\n") + about(scene.name, why); };
        if (!scene.error.empty()) {
            // Translators: why a scene was left out, after its name and a colon. {why} is its author's own words.
            skip(TR_SAY("the pack marks it broken ({why})", {"why", scene.error}));
            continue;
        }
        if (scene.actors.empty()) {
            // Translators: why a scene was left out, after its name and a colon.
            skip(TR_MARK("no actors"));
            continue;
        }
        if (std::any_of(scene.actors.begin(), scene.actors.end(), [](const skyrim::Actor& a) { return a.creature(); })) {
            // Translators: why a scene was left out, after its name and a colon.
            skip(TR_MARK("creatures are not supported"));
            continue;
        }
        Pack pack;
        pack.id = newId();
        pack.name = scene.name;
        pack.source = "SexLab";
        pack.about = "From the SexLab pack " + (category.name.empty() ? list.stem().u8string() : category.name) + ".";
        pack.tags = parsePackTags(scene.tags);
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
        SkyrimMediaImport skyrimMedia;
        skyrimMedia.sources = &sources;
        SkyrimSceneSounds sounds;
        // SexLab's older climax, which every Billyy P+ scene keeps too: everyone, as the last of two or more stages starts.
        const auto stageCount = scene.stageCount();
        const bool climaxes = stageCount >= 2;
        for (std::size_t stage = 0; stage < stageCount; ++stage) {
            std::vector<SkyrimStageClip> here;
            std::vector<std::size_t> mouths;
            SkyrimStageSounds heard;
            heard.roles.resize(scene.actors.size());
            for (auto& role : heard.roles) role.silent = true;  // until its clip is in
            float length = 0.f;
            for (std::size_t i = 0; i < scene.actors.size(); ++i) {
                const auto& actor = scene.actors[i];
                if (stage >= actor.stages.size()) continue;
                const auto& step = actor.stages[stage];
                const auto key = skyrim::lower(step.event);
                SkyrimStageClip pending;
                if (!skyrimClip(clips, step.event, folder, int(i), at, pending, problems, error)) {
                    if (!error.empty()) return failed(error);
                    continue;
                }
                auto& clip = pending.clip;
                // SexLab's offsets are from the scene's centre: forward and to the side, up, turned. Here x is to the
                // left and z behind.
                clip.x = -step.side * skyrim::unit;
                clip.z = -step.forward * skyrim::unit;
                clip.lift = step.up * skyrim::unit;
                clip.yaw = step.rotate;
                length = (std::max)(length, clip.length);
                if (step.openMouth) mouths.push_back(i);
                heard.roles[i].silent = step.silent;
                heard.roles[i].mouthBusy = step.openMouth;
                // Translators: one of a list of what is left out, after "Not carried over yet:". SOS is the mod Schlongs of Skyrim.
                if (step.hasSos && step.sos) missingKinds.insert(TR_MARK("the schlong's bend (SOS)"));
                // Translators: one of a list of what is left out, after "Not carried over yet:".
                if (step.strapOn) missingKinds.insert(TR_MARK("strap-ons"));
                // Translators: one of a list of what is left out, after "Not carried over yet:". Things held or lying about.
                if (clips.objects.count(key)) missingKinds.insert(TR_MARK("props (animated objects)"));
                here.push_back(std::move(pending));
            }
            if (here.empty()) continue;
            addSkyrimStage(folder, pack, skyrimMedia, here, length, true);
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
            // The stage's effect: its own sound set, else the scene's.
            const auto stageInfo = std::find_if(scene.stages.begin(), scene.stages.end(), [stage](const skyrim::StageInfo& info) {
                return info.number == static_cast<int>(stage) + 1;
            });
            heard.section = pack.sections.size() - 1;
            heard.effect = skyrim::stageEffect(stageInfo != scene.stages.end() ? stageInfo->sound : std::string(), scene.sound, {}, {});
            heard.climax = climaxes && stage + 1 == stageCount;
            heard.index = static_cast<int>(stage);
            heard.stages = static_cast<int>(climaxes ? stageCount - 1 : stageCount);
            sounds.stages.push_back(std::move(heard));
        }
        if (pack.clips.empty()) {
            // Translators: why a scene was left out, after its name and a colon. A clip is one animation of it.
            skip(problems.empty() ? TR_MARK("no clip could be read") : problems);
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
            continue;
        }
        easeStageChanges(folder, pack);
        const auto laid = addSceneSounds(folder, pack, skyrimMedia, sources, sounds);
        if (!laid.voices.empty()) pack.about += " Voices: " + laid.voices + ".";
        auto result = finish(folder, std::move(pack));
        if (result.folder.empty()) return failed(result.error);
        if (!problems.empty()) result.note = brief(withReason(problems, [](const lang::Value& why) { return TR_SAY("Some stages are missing a clip: {why}", why); }));
        mediaWarnings.merge(skyrimMedia.warnings);
        results.push_back(std::move(result));
        voices = laid.voices;
        ++made;
    }
    if (results.empty()) return failed(TR_SAY("No scene could be imported from {file}.", {"file", list.filename().u8string()}) + "\n" + brief(skipped));
    auto& last = results.back();
    auto note = sceneNote(made, "SexLab", category.name.empty() ? list.stem().u8string() : category.name, skipped, missingKinds);
    note += "\n" + sexLabSoundNote(sources, made, voices);
    if (!mediaWarnings.empty()) note += "\n" + brief(skyrimMediaWarnings(mediaWarnings));
    if (!last.note.empty()) note += "\n" + last.note;
    last.note = note;
    return results;
}

std::string readScene(const std::filesystem::path& file) {
    std::ifstream in(longPath(file), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// ---- Skyrim: OStim NG scenes --------------------------------------------------------------

// An OStim scene file as a pack: its actors are the characters, sharing their clips' space; each of its speeds is a
// stage that loops until Next stage (a transition plays once). Feet off the ground or furniture lifts a body clear of
// the floor rather than pulling it down. Its actions' sounds come along - OStim's own when its data is found, else
// SexLab's standing in - and an OSoundtracks song made for the scene (Ballroom Dancing's) plays once from the start.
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
        return failed(about(file.filename().u8string(), source.empty() ? std::string(TR_MARK("the file could not be read.")) : error));
    const auto clips = skyrim::findClips(file);
    if (clips.folder.empty())
        return failed(TR_MARK("The OStim scene's clips were not found. Import it from inside its pack (SKSE\\Plugins\\OStim\\scenes), with the "
                              "pack's meshes folder beside SKSE."));
    Pack pack;
    pack.id = newId();
    pack.name = scene.name;
    pack.source = "OStim";
    pack.about = "From the OStim pack " + (scene.modPack.empty() ? std::string("(unnamed)") : scene.modPack) + ".";
    for (const auto& tag : scene.tags) addPackTag(pack.tags, tag);
    for (const auto& actor : scene.actors)
        for (const auto& tag : actor.tags) addPackTag(pack.tags, tag);
    for (const auto& action : scene.actions) addPackTag(pack.tags, action.type);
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
    // Translators: one of a list of what is left out, after "Not carried over yet:". {what} is its name in Skyrim.
    if (!scene.furniture.empty()) missingKinds.insert(TR_SAY("furniture ({what})", {"what", scene.furniture}));
    std::string problems;
    SkyrimSources sources(clips.folder, file);
    SkyrimMediaImport skyrimMedia;
    skyrimMedia.sources = &sources;
    // An OSoundtracks song for the scene: found, it is the scene's music, and the older copies some packs keep beside
    // the clips under the clips' names are left alone.
    std::vector<std::string> animations;
    for (const auto& speed : scene.speeds) animations.push_back(speed.animation);
    const auto* song = skyrim::soundtrackFor(sources.soundtracks(), file.stem().u8string(), animations);
    if (song && !song->file.empty()) skyrimMedia.sameNameSound = false;
    SkyrimSceneSounds sounds;
    sounds.ostim = true;
    for (const auto& action : scene.actions) sounds.actions.push_back({action.type, action.actor, action.target, action.performer, action.muted});
    float at = 0.f;
    for (std::size_t s = 0; s < scene.speeds.size(); ++s) {
        const auto& speed = scene.speeds[s];
        std::vector<SkyrimStageClip> here;
        SkyrimStageSounds heard;
        heard.roles.resize(scene.actors.size());
        for (auto& role : heard.roles) role.silent = true;  // until its clip is in
        float length = 0.f;
        for (std::size_t i = 0; i < scene.actors.size(); ++i) {
            SkyrimStageClip pending;
            if (!skyrimClip(clips, speed.animation + "_" + std::to_string(i), folder, int(i), at, pending, problems, error)) {
                if (!error.empty()) return failed(error);
                continue;
            }
            heard.roles[i].silent = false;
            auto& clip = pending.clip;
            if (speed.playbackSpeed > .05f && speed.playbackSpeed < 20.f && std::abs(speed.playbackSpeed - 1.f) > 1e-3f) {
                clip.speed = speed.playbackSpeed;
                clip.length /= speed.playbackSpeed;
            }
            // Sitting on a bench, lying on a table, feet off the ground: the floor does not hold this body up.
            clip.floor = scene.actors[i].feetOnGround && scene.furniture.empty();
            if (scene.actors[i].hasSosBend && scene.actors[i].sosBend) missingKinds.insert(TR_MARK("the schlong's bend (SOS)"));
            length = (std::max)(length, clip.length);
            here.push_back(std::move(pending));
        }
        if (here.empty()) continue;
        addSkyrimStage(folder, pack, skyrimMedia, here, length, !scene.transition());
        Section section;
        section.name = scene.transition() ? "Transition" : scene.speeds.size() > 1 ? "Speed " + std::to_string(s + 1) : "Loop";
        section.start = at;
        section.end = at + length;
        section.mode = scene.transition() ? Section::Mode::once : Section::Mode::loop;
        pack.sections.push_back(std::move(section));
        at += length;
        // Its speeds go from slow to fast, as a SexLab scene's stages build up.
        heard.section = pack.sections.size() - 1;
        heard.index = static_cast<int>(s);
        heard.stages = static_cast<int>(scene.speeds.size());
        sounds.stages.push_back(std::move(heard));
    }
    if (!scene.actions.empty()) {
        std::set<std::string> kinds;
        for (const auto& a : scene.actions) kinds.insert(a.type);
        std::string list;
        for (const auto& k : kinds) list += (list.empty() ? "" : ", ") + k;
        // Translators: one of a list of what is left out, after "Not carried over yet:". {list} is their names in OStim.
        missingKinds.insert(TR_SAY("OStim's actions ({list})", {"list", list}));
    }
    if (pack.clips.empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        return failed(about(scene.name, problems.empty() ? std::string(TR_MARK("no clip could be read")) : problems));
    }
    easeStageChanges(folder, pack);
    // The song from the scene's start, once: it plays on over the dance's loops to its own end (or the scene's), and
    // its block ends with the last stage so the pack ends there too.
    std::string music;
    if (song && song->file.empty()) {
        music = song->problem;
    } else if (song && song->root < sources.data().roots().size()) {
        const auto& root = sources.data().roots()[song->root];
        if (const auto* stored = cueSound(folder, skyrimMedia, root, song->file, dataSoundName(root, song->file));
            stored && !pack.sections.empty() && pack.sounds.size() < 2048) {
            const float seconds = soundSeconds(sources, root, song->file);
            auto block = *stored;
            block.start = pack.sections.front().start;
            block.length = (std::max)(.02f, (std::min)((seconds > 0.f ? seconds : stored->length) - skyrim::throughMargin,
                                                       pack.sections.back().end - block.start));
            endBy(block, pack.sections.back().end);
            block.through = true;
            block.every = 0;
            // Playback "loop" repeats it for as long as the scene plays, as OSoundtracks does (not over a transition,
            // which ends by itself).
            block.loop = song->loop && !scene.transition();
            // Translators: a song OSoundtracks (a Skyrim mod) has for the scene; {file} is where it says so.
            music = block.loop ? TR_SAY("Music: \"{song}\" from {file}, on repeat.", {"song", stored->name}, {"file", song->ini})
                               : TR_SAY("Music: \"{song}\" from {file}, once from the start.", {"song", stored->name}, {"file", song->ini});
            pack.sounds.push_back(std::move(block));
        }
    }
    const auto laid = addSceneSounds(folder, pack, skyrimMedia, sources, sounds);
    if (!laid.voices.empty()) pack.about += " Voices: " + laid.voices + ".";
    auto result = finish(folder, std::move(pack));
    if (result.folder.empty()) return failed(result.error);
    if (!problems.empty())
        problems = withReason(problems, [](const lang::Value& why) { return TR_SAY("Some speeds are missing a clip: {why}", why); });
    result.note = sceneNote(1, "OStim", scene.modPack, problems, missingKinds);
    if (const auto heardNote = ostimSoundNote(sources, laid, !scene.actions.empty()); !heardNote.empty()) result.note += "\n" + heardNote;
    if (!music.empty()) result.note += "\n" + music;
    if (!skyrimMedia.warnings.empty()) result.note += "\n" + brief(skyrimMediaWarnings(skyrimMedia.warnings));
    results.push_back(std::move(result));
    return results;
}

// ---- Skyrim: SexLab P+ scenes ------------------------------------------------------------------

// A P+ scene file (.slsb.json) as packs, one for each scene: its positions are the characters; its stages, from the
// first along each stage's first way on, loop until Next stage (or play their fixed length); each position's offset
// moves its clip. SexLab's sounds come along when its files are found, each stage's effect and moans going by what its
// positions do (their tags), with the climax where a position climaxes.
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
        return failed(about(file.filename().u8string(), source.empty() ? std::string(TR_MARK("the file could not be read.")) : error));
    const auto clips = skyrim::findClips(file);
    if (clips.folder.empty())
        return failed(TR_MARK("The P+ scene file's clips were not found. Import it from Skyrim's Data folder, or from a folder where the "
                              "pack's meshes lie beside SKSE."));
    SkyrimSources sources(clips.folder, file);
    std::set<std::string> missingKinds, mediaWarnings;
    std::string skipped, voices;
    int made = 0;
    for (const auto& scene : scenes.scenes) {
        const auto skip = [&](const std::string& why) { skipped += (skipped.empty() ? "" : "\n") + about(scene.name, why); };
        if (std::any_of(scene.positions.begin(), scene.positions.end(), [](const skyrim::SlsbPosition& p) { return !p.human(); })) {
            skip(TR_MARK("creatures are not supported"));
            continue;
        }
        Pack pack;
        pack.id = newId();
        pack.name = scene.name;
        pack.source = "SexLab P+";
        pack.about = "From the SexLab P+ pack " + (scenes.name.empty() ? file.stem().u8string() : scenes.name) +
                     (scenes.author.empty() ? std::string() : " by " + scenes.author) + ".";
        for (const auto& tag : scene.tags) addPackTag(pack.tags, tag);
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
        // Translators: one of a list of what is left out, after "Not carried over yet:". Stages that go on one way or another.
        if (scene.branches()) missingKinds.insert(TR_MARK("branching stages (the first way through is kept)"));
        for (const auto& f : scene.furniture)
            // Translators: one of a list of what is left out, after "Not carried over yet:".
            if (!f.empty() && f != "None") missingKinds.insert(TR_MARK("furniture"));
        std::string problems;
        SkyrimMediaImport skyrimMedia;
        skyrimMedia.sources = &sources;
        SkyrimSceneSounds sounds;
        const auto path = scene.path();
        const auto climaxing = [](const skyrim::SlsbStage& stage) {
            return std::any_of(stage.positions.begin(), stage.positions.end(), [](const skyrim::SlsbStagePosition& p) { return p.climax; });
        };
        const auto building = std::count_if(path.begin(), path.end(), [&](const skyrim::SlsbStage* s) { return !climaxing(*s); });
        float at = 0.f;
        int number = 0;
        for (const auto* stage : path) {
            ++number;
            std::vector<SkyrimStageClip> here;
            SkyrimStageSounds heard;
            heard.roles.resize(pack.roles.size());
            for (auto& role : heard.roles) role.silent = true;  // until its clip is in
            float length = 0.f;
            for (std::size_t i = 0; i < stage->positions.size() && i < pack.roles.size(); ++i) {
                const auto& position = stage->positions[i];
                if (position.events.empty()) continue;
                SkyrimStageClip pending;
                if (!skyrimClip(clips, position.events.front(), folder, int(i), at, pending, problems, error, scenes.prefix)) {
                    if (!error.empty()) return failed(error);
                    continue;
                }
                // What it does this stage is how it sounds: a busy mouth moans muffled (or not at all), a submissive
                // character with a classic voice no milder than medium, and SexLab P+'s pace tags make it hotter or milder.
                auto& role = heard.roles[i];
                role.silent = false;
                role.mouthBusy = skyrim::mouthBusy(position.tags);
                role.submissive = i < scene.positions.size() && scene.positions[i].submissive;
                role.climax = position.climax;
                role.fast = skyrim::hasTag(stage->tags, "posfast");
                role.slow = skyrim::hasTag(stage->tags, "posslow");
                auto& clip = pending.clip;
                // Skyrim's axes, x to the right and y forward; here x is to the left and z behind.
                clip.x = -position.offset.x * skyrim::unit;
                clip.z = -position.offset.y * skyrim::unit;
                clip.lift = position.offset.z * skyrim::unit;
                clip.yaw = position.offset.r;
                if (!position.objects.empty()) missingKinds.insert(TR_MARK("props (animated objects)"));
                // Translators: one of a list of what is left out, after "Not carried over yet:".
                if (position.climax) missingKinds.insert(TR_MARK("the climax's visual effects"));
                length = (std::max)(length, clip.length);
                here.push_back(std::move(pending));
            }
            if (here.empty()) continue;
            const bool fixed = stage->fixedLength > .05f;
            for (const auto& tag : stage->tags) addPackTag(pack.tags, tag);
            if (fixed) length = stage->fixedLength;
            addSkyrimStage(folder, pack, skyrimMedia, here, length, !fixed);
            Section section;
            section.name = stage->name.empty() ? "Stage " + std::to_string(number) : stage->name;
            section.start = at;
            section.end = at + length;
            section.mode = fixed ? Section::Mode::once : Section::Mode::loop;
            pack.sections.push_back(std::move(section));
            at += length;
            std::vector<std::vector<std::string>> doing;
            for (const auto& position : stage->positions) doing.push_back(position.tags);
            heard.section = pack.sections.size() - 1;
            heard.effect = skyrim::stageEffect({}, {}, doing, stage->tags);
            heard.climax = climaxing(*stage);
            heard.index = number - 1;
            heard.stages = static_cast<int>((std::max)(building, std::ptrdiff_t(1)));
            sounds.stages.push_back(std::move(heard));
        }
        if (pack.clips.empty()) {
            skip(problems.empty() ? TR_MARK("no clip could be read") : problems);
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
            continue;
        }
        easeStageChanges(folder, pack);
        const auto laid = addSceneSounds(folder, pack, skyrimMedia, sources, sounds);
        if (!laid.voices.empty()) pack.about += " Voices: " + laid.voices + ".";
        auto result = finish(folder, std::move(pack));
        if (result.folder.empty()) return failed(result.error);
        if (!problems.empty()) result.note = brief(withReason(problems, [](const lang::Value& why) { return TR_SAY("Some stages are missing a clip: {why}", why); }));
        mediaWarnings.merge(skyrimMedia.warnings);
        results.push_back(std::move(result));
        voices = laid.voices;
        ++made;
    }
    if (results.empty()) {
        // A P+ patch holds only the scenes; their clips are the SexLab pack's, beside them once both are installed.
        const bool noClips = skipped.find("has no clip") != skipped.npos;
        auto why = TR_SAY("No scene could be imported from {file}.", {"file", file.filename().u8string()});
        if (noClips) why = lang::joined(why, TR_MARK("Its clips are not beside it: a P+ patch holds only the scenes. Import it from Skyrim's Data folder, "
                                                     "with the SexLab pack it patches installed (SKSE\\SexLab\\Registry\\Source)."));
        return failed(why + "\n" + brief(skipped));
    }
    auto& last = results.back();
    auto note = sceneNote(made, "SexLab P+", scenes.name.empty() ? file.stem().u8string() : scenes.name, skipped, missingKinds);
    note += "\n" + sexLabSoundNote(sources, made, voices);
    if (!mediaWarnings.empty()) note += "\n" + brief(skyrimMediaWarnings(mediaWarnings));
    if (!last.note.empty()) note += "\n" + last.note;
    last.note = note;
    return results;
}

// Animation files and Skyrim's scene files (SexLab, SexLab P+, OStim) alike.
std::vector<Result> importAll(const std::vector<std::filesystem::path>& chosenFiles, bool together) {
    std::vector<std::filesystem::path> files;
    std::vector<Result> results;
    bool companions = false;
    for (const auto& path : chosenFiles) {
        if (skyrim::isClipMediaPath(path)) {
            companions = true;
            continue;
        }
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
            result.error = TR_SAY("{file} is not a SexLab, SexLab P+ or OStim scene file.", {"file", path.filename().u8string()});
            made.push_back(std::move(result));
        }
        }
        results.insert(results.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
    }
    if (files.empty()) {
        if (results.empty()) {
            results.emplace_back();
            if (companions) results.back().error = TR_MARK("Choose the Skyrim HKX file. F.A.P.S finds its companion JSON beside it.");
        }
        return results;
    }
    auto rest = importMotionFiles(files, together);
    if (!results.empty() && !rest.empty() && !results.back().note.empty())
        rest.back().note = results.back().note + (rest.back().note.empty() ? "" : "\n" + rest.back().note);
    results.insert(results.end(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
    return results;
}

}

Result importFiles(const std::vector<std::filesystem::path>& files, bool together) {
    auto made = importAll(files, together);
    auto last = std::move(made.back());
    made.pop_back();
    for (auto& one : made)
        if (!one.folder.empty()) last.others.push_back({std::move(one.folder), std::move(one.pack)});
    return last;
}

Result addAnimation(Item item, const std::filesystem::path& path, int role, float at) {
    Result result;
    const auto file = importMotion(path);
    // An MMD file of faces or a camera alone still adds those to the character.
    if (file.motions.empty() && file.faces.empty() && !file.camera) {
        result.error = file.error;
        return result;
    }
    const auto people = file.motions.empty() ? 0 : charactersIn(file);
    const auto clipsBefore = item.pack.clips.size();
    for (std::size_t k = 0; k < people; ++k) {
        const auto target = static_cast<std::size_t>(role) + k;
        if (target >= 8) break;
        while (item.pack.roles.size() <= target) item.pack.roles.push_back({"Character " + std::to_string(item.pack.roles.size() + 1)});
        const auto name = storeMotion(item.folder, *file.motions[k], result.error);
        if (name.empty()) return result;
        item.pack.clips.push_back(clipFor(*file.motions[k], name, static_cast<int>(target), at, people > 1));
    }
    const auto facesBefore = item.pack.expressions.size(), camerasBefore = item.pack.cameras.size();
    const auto soundsBefore = item.pack.sounds.size();
    addFaces(item.pack, file.faces, role, at);
    if (file.camera && !addCameraFile(item.folder, item.pack, path, role, at, result.error)) return result;
    if (file.motions.size() > people && people) result.note = TR_MARK("The file has more takes; the first was added.");
    else if (!people) result.note = file.camera ? TR_MARK("The camera was added on the Camera lane.") : TR_MARK("The faces were added to the character's face lane.");
    for (const auto& note : file.notes) result.note += (result.note.empty() ? "" : "\n") + note;
    if (isSkyrimClip(path) && item.pack.clips.size() > clipsBefore) {
        SkyrimSources sources({}, path);
        SkyrimMediaImport media;
        media.sources = &sources;
        const auto& clip = item.pack.clips[clipsBefore];
        addSkyrimMedia(item.folder, item.pack, media, path, file.skyrimSounds, clip, clip.length, false);
        if (item.pack.expressions.size() > facesBefore || item.pack.sounds.size() > soundsBefore)
            result.note = TR_MARK("Added a Skyrim clip and its companion cues to the timeline.");
        if (!media.warnings.empty()) result.note += (result.note.empty() ? "" : "\n") + brief(skyrimMediaWarnings(media.warnings));
    }
    std::vector<Expression> addedExpressions(item.pack.expressions.begin() + static_cast<std::ptrdiff_t>(facesBefore), item.pack.expressions.end());
    std::vector<Camera> addedCameras(item.pack.cameras.begin() + static_cast<std::ptrdiff_t>(camerasBefore), item.pack.cameras.end());
    std::vector<Sound> addedSounds(item.pack.sounds.begin() + static_cast<std::ptrdiff_t>(soundsBefore), item.pack.sounds.end());
    auto done = finish(item.folder, item.pack);
    done.note = result.note;
    if (!done.folder.empty()) {
        done.addedExpressions = std::move(addedExpressions);
        done.addedCameras = std::move(addedCameras);
        done.addedSounds = std::move(addedSounds);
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
        if (!it->is_regular_file(ignored) || skyrim::isClipMediaPath(it->path()) || (!pack && !isMotionFile(it->path()))) continue;
        const auto size = it->file_size(ignored);
        const auto key = it->path().lexically_relative(dropFolder()).generic_u8string() + "|" + std::to_string(size);
        if (taken.count(key)) continue;
        fresh.push_back(key);
        if (pack) {
            Result result;
            result.folder = installPack(it->path(), packsFolder(), result.error, &result.pack);
            result.whole = true;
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
        error = TR_MARK("That pack is not in the library.");
        return false;
    }
    std::error_code failed;
    const auto removed = base() / L"Removed";
    std::filesystem::create_directories(removed, failed);
    auto target = removed / folder.filename();
    for (int n = 2; std::filesystem::exists(target, failed); ++n) target = removed / (folder.filename().wstring() + L" " + std::to_wstring(n));
    putInPlace(folder, target, failed, std::chrono::milliseconds(300));
    if (failed) error = TR_MARK("The pack's files are in use.");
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
        result.error = TR_MARK("The pack could not be copied.");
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
