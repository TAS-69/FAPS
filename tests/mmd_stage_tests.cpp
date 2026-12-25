// MMD cameras on the stage: a dance and the camera made for it, played on the game's skeletons with other builds,
// standing anywhere and facing any way. The camera must frame the character as the MMD shot framed the dancer: close-ups
// on the face, full shots on the hips, a side shot from their side, and never under the ground. Then the library: a
// dance imported or dropped takes the camera and face files beside it, when there is no doubt which; and a Skyrim clip
// takes in its sounds, Skyrim's own .xwm and .fuz made into WAVs, its SoundPlay annotations found through a plugin's
// sound records, loose or archived, and a song beside a clip in a looping stage laid once over it; and a SexLab or OStim
// scene takes in its framework's own sounds on its beats, and an OStim scene its OSoundtracks song (where Skyrim Special
// Edition's skeleton is installed to read the clips on).
// And first person: the director's view from a role's own eyes against the head as the pretend game draws it, for an
// MMD dance, an ordinary glTF animation and (with Skyrim's skeleton) a Skyrim clip, on each build, place and facing;
// and directed cameras let nearer to heads while the game is kept from hiding close characters. Then first person
// again in the order the game has things: a joint is recorded only when its character is drawn, the view is put after,
// and the frame after that is the first drawn from it.
// mmd_stage_tests.exe <game folder>
#include "../game/pose.h"
// The pretend game answers for a drawn joint the instant it is asked, from the pose as it stands that moment. The game
// does not (game/pose.cpp): a joint asked for is recorded when its character is next drawn, and what is served is the
// last recording. So the pretend game's own answers are taken under other names here, and this file serves the calls
// the stage makes: as the pretend game has them, or with gameOrder on as the game does (below).
#define probeJoint probeJointAtOnce
#define clearProbes clearProbesAtOnce
#define drawnBone drawnBoneAtOnce
#define drawnFrame drawnFrameAtOnce
#include "pretend_game.h"
#undef probeJoint
#undef clearProbes
#undef drawnBone
#undef drawnFrame
#include "vmd_writer.h"
#include "../core/hkx.h"
#include "../core/mmd.h"
#include "../core/skyaudio.h"
#include "../core/skydata.h"
#include "../core/skysound.h"
#include "../game/director.h"
#include "../game/library.h"

#include <set>
#include <tuple>

namespace {
double fakeNow = 0.;
double fakeClock() { return fakeNow; }
}
// The drawn-joint probe, served here. As the pretend game has it, every ask is a recording of that very moment, with a
// frame number of its own. With gameOrder on it is as game/pose.cpp's: nothing until the character is next drawn
// (gameDraws), then the last recording and the frame it was made in, however old.
namespace faps {
bool gameOrder = false;
unsigned gameFrames = 0;      // the game's frames, counted as each begins
Vec3 gameMisreads{};          // added to every recording: a place read from the wrong part of the game's memory
struct RecordedJoint {
    Vec3 world{};
    Quat turn{0, 0, 0, 1};
    unsigned frame = 0;
    bool have = false;
};
std::map<std::pair<std::uintptr_t, int>, RecordedJoint> recordedJoints;
void probeJoint(std::uintptr_t actor, int rigBone) {
    if (gameOrder) recordedJoints.try_emplace({actor, rigBone});
}
void clearProbes() { recordedJoints.clear(); }
bool drawnBone(std::uintptr_t actor, int rigBone, Vec3& world, Quat& turn, unsigned& frame) {
    if (!gameOrder) {
        if (!drawnBoneAtOnce(actor, rigBone, world, turn, frame)) return false;
        frame = ++gameFrames;
        return true;
    }
    const auto found = recordedJoints.find({actor, rigBone});
    if (found == recordedJoints.end() || !found->second.have) return false;
    world = found->second.world;
    turn = found->second.turn;
    frame = found->second.frame;
    return true;
}
unsigned drawnFrame() { return gameFrames; }
// The game draws a frame: every joint asked for, of everyone it draws, is recorded from the pose they are drawn in.
void gameDraws() {
    for (auto& [key, joint] : recordedJoints) {
        Vec3 world;
        Quat turn;
        unsigned frame = 0;
        if (!people.count(key.first) || !people[key.first].drawn || !drawnBoneAtOnce(key.first, key.second, world, turn, frame)) continue;
        joint = {{world[0] + gameMisreads[0], world[1] + gameMisreads[1], world[2] + gameMisreads[2]}, turn, gameFrames, true};
    }
}
}
// The free camera, as the director drives it: where it was last aimed.
namespace faps::camera {
std::array<float, 3> aimedEye{}, aimedForward{}, aimedUp{};
bool aimed = false;
int flown = 0;
void fly(const Controls&, float) { ++flown; }
// The lens: what the last view was asked to be filmed through (0: the game's own), and the game's.
float aimedLens = 0.f, theGames = 0.f;
void setLens(float degrees) { aimedLens = degrees; }
float gameLens() { return theGames; }
void aim(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up, float lens) {
    aimedEye = eye;
    aimedForward = forward;
    aimedUp = up;
    aimedLens = lens;
    aimed = true;
}
bool view(std::array<float, 3>& eye, std::array<float, 3>& forward, std::array<float, 3>& up) {
    if (!aimed) return false;
    eye = aimedEye;
    forward = aimedForward;
    up = aimedUp;
    return true;
}
// A view riding a head (first person): put as aim puts one, and counted.
int ridden = 0;
void ride(const std::array<float, 3>& eye, const std::array<float, 3>& forward, const std::array<float, 3>& up) {
    aim(eye, forward, up, aimedLens);
    ++ridden;
}
}
// The first-person viewer's own head, as the director last asked for it to be kept out of the picture.
namespace faps::actions {
std::uintptr_t viewer = 0;
bool viewerGear = false, viewerHeadToo = false;
void viewerHead(std::uintptr_t actor, bool headgear, bool head) {
    viewer = actor;
    viewerGear = headgear;
    viewerHeadToo = head;
}
}
namespace {
std::vector<std::pair<std::uint32_t, std::uint32_t>> cameraEvents;
void FAPS_CALL heardCamera(void*, std::uint32_t event, std::uint32_t detail, const FapsState*) { cameraEvents.push_back({event, detail}); }
}
namespace faps::sound {
State state(const std::filesystem::path&, std::string*) { return State::ready; }
bool isSoundFile(const std::filesystem::path& path) {
    return _wcsicmp(path.extension().c_str(), L".wav") == 0 || _wcsicmp(path.extension().c_str(), L".mp3") == 0;
}
bool isPickableSound(const std::filesystem::path& path) {
    return isSoundFile(path) || _wcsicmp(path.extension().c_str(), L".xwm") == 0 || _wcsicmp(path.extension().c_str(), L".fuz") == 0;
}
}

// ---- Skyrim's files, made here as their formats say, for the sounds a Skyrim import takes in -----------------------
namespace skytest {

void add(Bytes& b, const void* p, std::size_t n) {
    const auto* from = static_cast<const unsigned char*>(p);
    b.insert(b.end(), from, from + n);
}
void add16(Bytes& b, std::uint32_t v) { add(b, &v, 2); }
void add32(Bytes& b, std::uint32_t v) { add(b, &v, 4); }
void add64(Bytes& b, std::uint64_t v) { add(b, &v, 8); }
void addText(Bytes& b, std::string_view s) { add(b, s.data(), s.size()); }
void append(Bytes& b, const Bytes& more) { b.insert(b.end(), more.begin(), more.end()); }

void chunk(Bytes& b, const char* id, const Bytes& body) {
    add(b, id, 4);
    add32(b, static_cast<std::uint32_t>(body.size()));
    append(b, body);
    if (body.size() & 1) b.push_back(0);
}
Bytes riff(const char* form, const Bytes& chunks) {
    Bytes b;
    add(b, "RIFF", 4);
    add32(b, static_cast<std::uint32_t>(chunks.size() + 4));
    add(b, form, 4);
    append(b, chunks);
    return b;
}
Bytes format(std::uint32_t tag, std::uint32_t channels, std::uint32_t rate, std::uint32_t perSecond, std::uint32_t align, std::uint32_t bits,
             bool cbSize) {
    Bytes f;
    add16(f, tag);
    add16(f, channels);
    add32(f, rate);
    add32(f, perSecond);
    add16(f, align);
    add16(f, bits);
    if (cbSize) add16(f, 0);
    return f;
}
Bytes pattern(std::size_t n, unsigned seed) {
    Bytes b(n);
    for (std::size_t i = 0; i < n; ++i) b[i] = static_cast<unsigned char>((i * 131 + seed * 17) >> 1);
    return b;
}
// Mono 16-bit PCM at 22 kHz.
Bytes pcmWave(std::uint32_t frames, unsigned seed) {
    Bytes chunks;
    chunk(chunks, "fmt ", format(1, 1, 22050, 44100, 2, 16, false));
    chunk(chunks, "data", pattern(std::size_t(frames) * 2, seed));
    return riff("WAVE", chunks);
}
// An xWMA as Skyrim keeps its music: fmt of 18 bytes, dpds, whole packets.
Bytes xwma(std::uint32_t packets, unsigned seed) {
    Bytes chunks, table;
    chunk(chunks, "fmt ", format(0x161, 1, 44100, 20000, 1487, 16, true));
    for (std::uint32_t i = 1; i <= packets; ++i) add32(table, i * 2048 * 2);
    chunk(chunks, "dpds", table);
    chunk(chunks, "data", pattern(std::size_t(1487) * packets, seed));
    return riff("XWMA", chunks);
}
// A voice file: lip data, then the sound.
Bytes fuz(const Bytes& inner) {
    Bytes b;
    add(b, "FUZE", 4);
    add32(b, 1);
    add32(b, 37);
    append(b, pattern(37, 9));
    append(b, inner);
    return b;
}

// A plugin's sound records: SOUN markers pointing at SNDR descriptors, which name files under Data\Sound.
Bytes field(const char* type, const Bytes& data) {
    Bytes out;
    add(out, type, 4);
    add16(out, static_cast<std::uint32_t>(data.size()));
    append(out, data);
    return out;
}
Bytes zstring(std::string_view s) {
    Bytes b(s.begin(), s.end());
    b.push_back(0);
    return b;
}
Bytes u32(std::uint32_t v) {
    Bytes b;
    add32(b, v);
    return b;
}
Bytes record(const char* type, std::uint32_t formId, const Bytes& fields) {
    Bytes out;
    add(out, type, 4);
    add32(out, static_cast<std::uint32_t>(fields.size()));
    add32(out, 0);
    add32(out, formId);
    add32(out, 0);
    add16(out, 44);
    add16(out, 0);
    append(out, fields);
    return out;
}
Bytes group(const char* label, const Bytes& content) {
    Bytes out;
    add(out, "GRUP", 4);
    add32(out, static_cast<std::uint32_t>(content.size() + 24));
    add(out, label, 4);
    add32(out, 0);
    add32(out, 0);
    add32(out, 44);
    append(out, content);
    return out;
}
Bytes descriptor(std::uint32_t formId, std::string_view editorId, const std::vector<std::string>& files) {
    Bytes fields = field("EDID", zstring(editorId));
    append(fields, field("CNAM", u32(0x1EEF540A)));
    for (const auto& file : files) append(fields, field("ANAM", zstring(file)));
    append(fields, field("LNAM", Bytes{0, 0, 0, 0}));
    append(fields, field("BNAM", Bytes{0, 5, 128, 2, 0x69, 0x02}));  // 6.17 dB quieter
    return record("SNDR", formId, fields);
}
Bytes marker(std::uint32_t formId, std::string_view editorId, std::uint32_t descriptorId) {
    Bytes fields = field("EDID", zstring(editorId));
    append(fields, field("OBND", Bytes(12, 0)));
    append(fields, field("SDSC", u32(descriptorId)));
    return record("SOUN", formId, fields);
}
Bytes plugin(const Bytes& markers, const Bytes& descriptors) {
    Bytes header = field("HEDR", Bytes{0xd7, 0xa3, 0xdb, 0x3f, 9, 0, 0, 0, 0x00, 0x08, 0, 0});
    append(header, field("CNAM", zstring("F.A.P.S tests")));
    Bytes out = record("TES4", 0, header);
    append(out, group("SOUN", markers));
    append(out, group("SNDR", descriptors));
    return out;
}

// A Skyrim Special Edition archive (version 105) of files kept uncompressed.
struct Archived {
    std::string folder, name;
    Bytes content;
};
Bytes soundArchive(const std::vector<Archived>& files) {
    std::vector<std::string> folders;
    for (const auto& file : files)
        if (std::find(folders.begin(), folders.end(), file.folder) == folders.end()) folders.push_back(file.folder);
    std::uint32_t folderNames = 0, fileNames = 0;
    for (const auto& folder : folders) folderNames += static_cast<std::uint32_t>(folder.size() + 1);
    for (const auto& file : files) fileNames += static_cast<std::uint32_t>(file.name.size() + 1);
    const std::size_t blocksStart = 36 + 24 * folders.size();
    std::size_t dataStart = blocksStart;
    for (const auto& folder : folders) {
        dataStart += 2 + folder.size();
        for (const auto& file : files) dataStart += file.folder == folder ? 16 : 0;
    }
    dataStart += fileNames;
    Bytes data, blocks, names;
    std::vector<std::size_t> blockAt;
    std::size_t offset = dataStart;
    for (const auto& folder : folders) {
        blockAt.push_back(blocksStart + blocks.size());
        blocks.push_back(static_cast<unsigned char>(folder.size() + 1));
        addText(blocks, folder);
        blocks.push_back(0);
        for (const auto& file : files) {
            if (file.folder != folder) continue;
            add64(blocks, 0x1234567890ull);  // the hash: F.A.P.S goes by names
            add32(blocks, static_cast<std::uint32_t>(file.content.size()));
            add32(blocks, static_cast<std::uint32_t>(offset));
            offset += file.content.size();
            append(data, file.content);
            addText(names, file.name);
            names.push_back(0);
        }
    }
    Bytes out;
    add(out, "BSA\0", 4);
    add32(out, 105);
    add32(out, 36);
    add32(out, 0x3);  // folder and file names, nothing compressed
    add32(out, static_cast<std::uint32_t>(folders.size()));
    add32(out, static_cast<std::uint32_t>(files.size()));
    add32(out, folderNames);
    add32(out, fileNames);
    add16(out, 0x18);
    add16(out, 0);
    for (std::size_t i = 0; i < folders.size(); ++i) {
        add64(out, 0xABCDEF00ull + i);
        std::uint32_t count = 0;
        for (const auto& file : files) count += file.folder == folders[i] ? 1 : 0;
        add32(out, count);
        add32(out, 0);
        add64(out, blockAt[i] + fileNames);
    }
    append(out, blocks);
    append(out, names);
    append(out, data);
    return out;
}

// A Skyrim clip (a Havok 2010 packfile, uncompressed): every bone of the skeleton held at its rest pose for `seconds`,
// with one annotation track of these keys (time, text).
Bytes clip(const hkx::Skeleton& skeleton, float seconds, const std::vector<std::pair<float, std::string>>& keys) {
    const auto tracks = static_cast<std::uint32_t>(skeleton.bones.size()), frames = 2u;
    std::uint32_t at = 80;  // the animation object first
    const std::uint32_t trackList = at;
    at += 24;
    const std::uint32_t keyList = at;
    at += 16 * static_cast<std::uint32_t>(keys.size());
    std::vector<std::uint32_t> texts;
    for (const auto& key : keys) {
        texts.push_back(at);
        at += static_cast<std::uint32_t>(key.second.size() + 1);
    }
    at = (at + 15) & ~15u;
    const std::uint32_t transforms = at;
    at += 48 * tracks * frames;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> links{{40, trackList}, {56, transforms}};
    if (!keys.empty()) links.push_back({trackList + 8, keyList});
    for (std::size_t i = 0; i < keys.size(); ++i) links.push_back({keyList + 16 * static_cast<std::uint32_t>(i) + 8, texts[i]});
    const std::uint32_t local = at, virtuals = local + 8 * static_cast<std::uint32_t>(links.size()), end = virtuals + 12;
    constexpr std::size_t names = 160, data = 224;
    Bytes bytes(data + end, 0);
    const auto put = [&](std::size_t where, const auto& value) { std::memcpy(bytes.data() + where, &value, sizeof value); };
    const auto str = [&](std::size_t where, const std::string& value) { std::memcpy(bytes.data() + where, value.data(), value.size()); };
    put(0, 0x57E0E057u);
    put(4, 0x10C0C010u);
    put(12, 8u);
    bytes[16] = 8;
    bytes[17] = 1;
    put(20, 2u);
    str(64, "__classnames__");
    put(84, unsigned(names));
    for (std::size_t where = 88; where <= 108; where += 4) put(where, unsigned(data - names));
    str(112, "__data__");
    put(132, unsigned(data));
    put(136, local);
    put(140, virtuals);
    put(144, virtuals);
    for (std::size_t where = 148; where <= 156; where += 4) put(where, end);
    str(names, "hkaInterleavedUncompressedAnimation");
    put(data + 20, seconds);
    put(data + 24, tracks);
    put(data + 48, 1u);
    put(data + 64, tracks * frames);
    put(data + trackList + 16, static_cast<std::uint32_t>(keys.size()));
    for (std::size_t i = 0; i < keys.size(); ++i) {
        put(data + keyList + 16 * i, keys[i].first);
        str(data + texts[i], keys[i].second);
    }
    for (std::uint32_t f = 0; f < frames; ++f)
        for (std::uint32_t t = 0; t < tracks; ++t) {
            const auto& rest = skeleton.rest[t];
            const float values[12]{rest.place[0], rest.place[1], rest.place[2], 0.f, rest.turn[0], rest.turn[1], rest.turn[2], rest.turn[3],
                                   1.f, 1.f, 1.f, 1.f};
            std::memcpy(bytes.data() + data + transforms + 48 * (std::size_t(f) * tracks + t), values, sizeof values);
        }
    for (std::size_t i = 0; i < links.size(); ++i) {
        put(data + local + 8 * i, links[i].first);
        put(data + local + 8 * i + 4, links[i].second);
    }
    return bytes;
}

Bytes readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), {});
}

}  // namespace skytest

// ---- Skyrim's sounds on import ----------------------------------------------------------------------------------------
// The pretend sound files decode to soundLength seconds (pretend_game.h).
void skyrimSounds(const vmdtest::Vmd& dance) {
    using namespace skytest;
    std::error_code ignored;
    const auto home = std::filesystem::temp_directory_path() / (L"faps-skyrim-sound-test-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(home, ignored);
    library::setHome(home);
    const auto files = home / L"Files";
    std::filesystem::create_directories(files, ignored);
    const auto voice = fuz(xwma(3, 4));
    vmdtest::write(files / L"motion.vmd", dance.bytes());
    vmdtest::write(files / L"song.xwm", xwma(6, 1));
    vmdtest::write(files / L"voice.fuz", voice);
    vmdtest::write(files / L"broken.xwm", Bytes{'R', 'I', 'F', 'F', 9, 0, 0, 0, 'X', 'W', 'M', 'A', 1});
    soundLength = 100;
    const auto soundsIn = [](const std::filesystem::path& pack) {
        std::size_t count = 0;
        std::error_code none;
        for (std::filesystem::directory_iterator it(pack / L"sounds", none), end; !none && it != end; it.increment(none)) ++count;
        return count;
    };
    const auto storedAs = [](const std::filesystem::path& pack, const Sound& sound, const Bytes& source) {
        skyrim::PlayableAudio audio;
        std::string why;
        return skyrim::makePlayable(source, audio, why) && readFile(pack / L"sounds" / std::filesystem::u8path(sound.file)) == audio.bytes;
    };
    const auto endsWith = [](const std::string& text, const char* end) {
        const auto n = std::strlen(end);
        return text.size() >= n && _stricmp(text.c_str() + text.size() - n, end) == 0;
    };

    // Picked by the player: Skyrim's music (.xwm) with a dance is its song; a voice file (.fuz) added in the Studio. Both
    // go in as the WAV inside them.
    {
        const auto made = library::importFiles({files / L"motion.vmd", files / L"song.xwm"}, true);
        check(made.error.empty() && made.pack.sounds.size() == 1 && made.pack.sounds[0].clock && endsWith(made.pack.sounds[0].file, ".wav") &&
              made.pack.sounds[0].name == "song", "an .xwm picked with a dance is its music, stored as a WAV");
        check(made.pack.sounds.size() == 1 && storedAs(made.folder, made.pack.sounds[0], xwma(6, 1)), "the WAV is the .xwm's sound, made playable");
        auto studio = library::newPack("Skyrim sound test");
        studio = library::addSound({studio.folder, studio.pack}, files / L"voice.fuz", 1.f);
        check(studio.error.empty() && studio.pack.sounds.size() == 1 && endsWith(studio.pack.sounds[0].file, ".wav") &&
              studio.pack.sounds[0].start == 1.f && storedAs(studio.folder, studio.pack.sounds[0], voice),
              "a .fuz added in the Studio is the sound inside it, stored as a WAV");
        // Several dances imported "Separately": the last is the one shown, and the others are told of too.
        std::filesystem::copy_file(files / L"motion.vmd", files / L"motion two.vmd", std::filesystem::copy_options::overwrite_existing, ignored);
        const auto apart = library::importFiles({files / L"motion.vmd", files / L"motion two.vmd"}, false);
        check(apart.error.empty() && apart.others.size() == 1 && !apart.others[0].folder.empty() && apart.others[0].folder != apart.folder &&
                  !apart.others[0].pack.id.empty() && apart.others[0].pack.id != apart.pack.id && std::filesystem::exists(apart.others[0].folder / L"pack.json"),
              "two dances imported separately: both packs are told of, each once");
        check(made.others.empty(), "one pack made: no others");
        std::filesystem::remove(files / L"motion two.vmd", ignored);
        const auto broken = library::addSound({studio.folder, studio.pack}, files / L"broken.xwm", 2.f);
        check(!broken.error.empty() && broken.folder.empty() && soundsIn(studio.folder) == 1, "a damaged .xwm is refused, saying why, and nothing is left behind");
        std::printf("a damaged .xwm: %s\n", broken.error.c_str());
    }

    // Skyrim clips, made here on Skyrim's own skeleton.
    const auto data = skyrim::skyrimData();
    const auto skeletonFile = data / L"meshes" / L"actors" / L"character" / L"character assets" / L"skeleton.hkx";
    std::vector<hkx::Skeleton> skeletons;
    try {
        if (!data.empty()) skeletons = hkx::readSkeletons(readFile(skeletonFile));
    } catch (const std::exception&) {
        skeletons.clear();
    }
    if (skeletons.empty()) {
        std::printf("Skyrim Special Edition's skeleton is not installed here: the Skyrim clip sound checks are skipped.\n");
        std::filesystem::remove_all(home, ignored);
        return;
    }
    // A pack's folder (its clips and the skeleton beside them), with a framework kept beside it: a plugin with sound
    // records, their files loose and in an archive.
    const auto tree = home / L"Skyrim";
    const auto pack = tree / L"Pack", framework = tree / L"Framework";
    const auto clips = pack / L"meshes" / L"actors" / L"character" / L"animations" / L"FAPSTest";
    std::filesystem::create_directories(clips, ignored);
    std::filesystem::create_directories(pack / L"meshes" / L"actors" / L"character" / L"character assets", ignored);
    std::filesystem::copy_file(skeletonFile, pack / L"meshes" / L"actors" / L"character" / L"character assets" / L"skeleton.hkx", ignored);
    const auto fx = framework / L"Sound" / L"fx" / L"fapstest";
    std::filesystem::create_directories(fx, ignored);
    const auto hit = pcmWave(800, 1), music = xwma(4, 2);
    vmdtest::write(fx / L"hit1.wav", hit);
    vmdtest::write(fx / L"voice.fuz", voice);                    // its record says voice.wav
    vmdtest::write(fx / L"broken.wav", Bytes{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'});
    vmdtest::write(framework / L"FAPSTest.bsa", soundArchive({{"sound\\fx\\fapstest", "music.xwm", music}}));  // its record says music.wav
    Bytes markers = marker(0x800, "FAPSTestHit", 0x801);
    Bytes descriptors = descriptor(0x801, "FAPSTestHitSD", {"fx\\fapstest\\hit1.wav", "fx\\fapstest\\voice.wav", "fx\\fapstest\\music.wav"});
    append(descriptors, descriptor(0x802, "FAPSTestWav", {"fx\\fapstest\\hit1.wav"}));
    append(descriptors, descriptor(0x803, "FAPSTestFuz", {"fx\\fapstest\\voice.wav"}));
    append(descriptors, descriptor(0x804, "FAPSTestBsa", {"fx\\fapstest\\music.wav"}));
    append(descriptors, descriptor(0x805, "FAPSTestLoose", {"fx\\fapstest\\hit1.wav"}));
    append(descriptors, descriptor(0x806, "FAPSTestGone", {"fx\\fapstest\\gone.wav"}));
    append(descriptors, descriptor(0x807, "FAPSTestBroken", {"fx\\fapstest\\broken.wav"}));
    vmdtest::write(framework / L"FAPSTest.esp", plugin(markers, descriptors));
    // A clip of 2 s with SoundPlay annotations, and one sound named like an id beside it.
    vmdtest::write(clips / L"ftclip.hkx", clip(skeletons.front(), 2.f, {{.25f, "SoundPlay.FAPSTestWav"}, {.5f, "SoundPlay.FAPSTestFuz"},
                                                                       {.75f, "SoundPlay.FAPSTestBsa"}, {1.f, "SoundPlay.FAPSTestHit"},
                                                                       {1.25f, "SoundPlay.FAPSTestHit"}, {1.5f, "SoundPlay.FAPSTestLoose"},
                                                                       {1.6f, "SoundPlay.FAPSTestNowhere"}, {1.7f, "SoundPlay.FAPSTestGone"},
                                                                       {1.75f, "SoundPlay.FAPSTestWav"}, {1.8f, "SoundPlay.FAPSTestBroken"},
                                                                       {.1f, "FootLeft"}}));
    vmdtest::write(clips / L"FAPSTestLoose.wav", pcmWave(400, 5));
    {
        const auto started = GetTickCount64();
        const auto made = library::importFiles({clips / L"ftclip.hkx"}, true);
        std::printf("a clip's SoundPlay sounds found in %.1f s:\n%s\n", double(GetTickCount64() - started) / 1000., made.note.c_str());
        const auto at = [&](float time) -> const Sound* {
            for (const auto& s : made.pack.sounds)
                if (std::abs(s.start - time) < 1e-3f) return &s;
            return nullptr;
        };
        check(made.error.empty() && made.pack.clips.size() == 1, "a clip made on Skyrim's skeleton imports");
        const auto* wav = at(.25f);
        const auto* fromFuz = at(.5f);
        const auto* fromArchive = at(.75f);
        const auto* loose = at(1.5f);
        check(wav && wav->name == "hit1" && endsWith(wav->file, ".wav") && storedAs(made.folder, *wav, hit) && std::abs(wav->length - 1.75f) < 1e-3f,
              "SoundPlay through a plugin's sound record: its loose WAV, to the end of the clip");
        check(wav && std::abs(wav->volume - .4914f) < .005f, "at the record's own loudness (6.17 dB quieter)");
        check(fromFuz && fromFuz->name == "voice" && endsWith(fromFuz->file, ".wav") && storedAs(made.folder, *fromFuz, voice),
              "a record naming a .wav that is a .fuz: the sound inside it, as a WAV");
        // Its bytes say how long it is (the pretend decoder would say 100 s): it is stored without being decoded.
        skyrim::PlayableAudio voiceAudio;
        std::string voiceWhy;
        const bool told = skyrim::makePlayable(voice, voiceAudio, voiceWhy) && voiceAudio.seconds() > .05;
        check(told && fromFuz && std::abs(fromFuz->length - float(voiceAudio.seconds())) < 1e-3f,
              "a record's file whose bytes give its length is stored without decoding it, its block as long as its sound");
        check(fromArchive && fromArchive->name == "music" && endsWith(fromArchive->file, ".wav") && storedAs(made.folder, *fromArchive, music),
              "a record whose file is in an archive, as an .xwm: read from the archive and made a WAV");
        check(loose && loose->name == "FAPSTestLoose" && std::abs(loose->volume - 1.f) < 1e-4f, "a sound named like the id beside the clip comes first");
        const auto* hitA = at(1.f);
        const auto* hitB = at(1.25f);
        const auto known = [&](const Sound* s) { return s && (s->name == "hit1" || s->name == "voice" || s->name == "music"); };
        check(known(hitA) && known(hitB), "a marker (SOUN) followed to its descriptor: one of its files at each annotation");
        const auto* again = at(1.75f);
        check(wav && again && again->file == wav->file, "the same file laid again is the same copy");
        check(soundsIn(made.folder) == 4, "each file is stored in the pack once");
        check(!at(1.6f) && !at(1.7f) && !at(1.8f) && !at(.1f), "nothing for ids that find no sound, a damaged file or other annotations");
        check(made.note.find("No loose sound matches SoundPlay.FAPSTestNowhere.") != std::string::npos,
              "an id no plugin names is warned of as before");
        check(made.note.find("SoundPlay.FAPSTestGone is FAPSTest.esp's, but its sound files are not in Skyrim's data here.") != std::string::npos,
              "a record whose files are missing says so");
        check(made.note.find("sound\\fx\\fapstest\\broken.wav - ") != std::string::npos, "a damaged file says which, and why");
        // The same clip imported again picks the same files.
        const auto twice = library::importFiles({clips / L"ftclip.hkx"}, true);
        bool same = twice.pack.sounds.size() == made.pack.sounds.size();
        for (std::size_t i = 0; same && i < made.pack.sounds.size(); ++i)
            same = twice.pack.sounds[i].name == made.pack.sounds[i].name && twice.pack.sounds[i].start == made.pack.sounds[i].start;
        check(same, "importing the clip again picks the same files");
        // Added in the Studio at 1 s, the clip brings the same sounds, a second later, as what it added.
        auto studio = library::newPack("Skyrim clip in the Studio");
        const auto added = library::addAnimation({studio.folder, studio.pack}, clips / L"ftclip.hkx", 0, 1.f);
        std::vector<std::pair<int, std::string>> want, got;
        for (const auto& s : made.pack.sounds) want.push_back({int(std::lround((s.start + 1.f) * 1000.f)), s.name});
        for (const auto& s : added.addedSounds) got.push_back({int(std::lround(s.start * 1000.f)), s.name});
        std::sort(want.begin(), want.end());
        std::sort(got.begin(), got.end());
        check(added.error.empty() && !got.empty() && got == want && soundsIn(added.folder) == 4,
              "a Skyrim clip added in the Studio brings the same sounds from its moment");
    }

    // A companion's sound cues may name Skyrim's own .fuz and .xwm beside the clip: they go in as WAVs. A name that is
    // not a file beside the clip is still refused.
    vmdtest::write(clips / L"ftcue.hkx", clip(skeletons.front(), 2.f, {}));
    vmdtest::write(clips / L"line.fuz", voice);
    vmdtest::write(clips / L"Line Music.XWM", music);
    std::ofstream(clips / L"ftcue.faps.json", std::ios::binary)
        << R"({"sounds": [{"file": "line.fuz", "start": 0.3}, {"file": "Line Music.XWM", "start": 0.6}, {"file": "sub\\line.fuz", "start": 0.9}]})";
    {
        const auto made = library::importFiles({clips / L"ftcue.hkx"}, true);
        const Sound* line = nullptr;
        const Sound* song = nullptr;
        for (const auto& s : made.pack.sounds) {
            if (std::abs(s.start - .3f) < 1e-3f) line = &s;
            if (std::abs(s.start - .6f) < 1e-3f) song = &s;
        }
        check(made.error.empty() && made.pack.sounds.size() == 2 && line && line->name == "line" && endsWith(line->file, ".wav") &&
                  storedAs(made.folder, *line, voice) && song && song->name == "Line Music" && endsWith(song->file, ".wav") &&
                  storedAs(made.folder, *song, music),
              "a companion's cues naming a .fuz and an .xwm beside the clip: their sounds, as WAVs");
        check(made.note.find("ftcue.hkx - A sound cue needs a filename beside the HKX.") != std::string::npos &&
                  made.note.find("Unsupported audio file") == std::string::npos,
              "a cue naming a .fuz in another folder is still refused");
    }

    // A song beside a clip: in a SexLab scene's looping stage, laid once from the stage's start and playing on over the
    // laps when it is longer than the clip, and on over the next stage when that plays the same clip; cut to the clip
    // otherwise, and for a clip on its own, where it keeps the time.
    vmdtest::write(clips / L"ftsong.hkx", clip(skeletons.front(), 2.f, {}));
    vmdtest::write(clips / L"ftsong.wav", pcmWave(100, 3));
    vmdtest::write(clips / L"ftother.hkx", clip(skeletons.front(), 2.f, {}));
    std::filesystem::create_directories(pack / L"SLAnims" / L"json", ignored);
    const auto list = pack / L"SLAnims" / L"json" / L"fapstest.json";
    const auto between = pack / L"SLAnims" / L"json" / L"fapstest2.json";
    {
        std::ofstream(list, std::ios::binary) << R"({"name": "FAPS test", "animations": [{"id": "ft1", "name": "FAPS song scene", "sound": "none",
            "actors": [{"type": "Female", "stages": [{"id": "ftsong"}, {"id": "ftsong"}]}]}]})";
        std::ofstream(between, std::ios::binary) << R"({"name": "FAPS test 2", "animations": [{"id": "ft2", "name": "FAPS song between",
            "sound": "none", "actors": [{"type": "Female", "stages": [{"id": "ftsong"}, {"id": "ftother"}, {"id": "ftsong"}]}]}]})";
    }
    // Only the song's blocks: SexLab's own sounds, were they found on this machine, would come along too.
    const auto songs = [](const Pack& made) {
        std::vector<Sound> out;
        for (const auto& s : made.sounds)
            if (s.name == "ftsong") out.push_back(s);
        return out;
    };
    {
        auto made = library::importFiles({list}, true);
        made.pack.sounds = songs(made.pack);
        const auto& sounds = made.pack.sounds;
        check(made.error.empty() && made.pack.sections.size() == 2 && sounds.size() == 1,
              "a song beside the scene's clip, in two stages after one another playing it: one block");
        check(sounds.size() == 1 && sounds[0].start == 0.f && sounds[0].through && sounds[0].every == 0 && std::abs(sounds[0].length - 4.f) < 1e-3f &&
                  !sounds[0].loop && !sounds[0].clock,
              "a song longer than the clip plays once from the first stage's start, on over the laps and over Next stage, its block "
              "as long as the two stages");
        auto apart = library::importFiles({between}, true);
        apart.pack.sounds = songs(apart.pack);
        bool each = apart.error.empty() && apart.pack.sections.size() == 3 && apart.pack.sounds.size() == 2;
        for (std::size_t i = 0; each && i < 2; ++i) {
            const auto& s = apart.pack.sounds[i];
            each = std::abs(s.start - 4.f * float(i)) < 1e-3f && s.through && s.every == 0 && std::abs(s.length - 2.f) < 1e-3f;
        }
        check(each, "a stage with another clip between: the song again in the later stage, each block as long as its stage");
        soundLength = 1.5;
        auto shorter = library::importFiles({list}, true);
        shorter.pack.sounds = songs(shorter.pack);
        bool cut = shorter.pack.sounds.size() == 2;
        for (std::size_t i = 0; cut && i < 2; ++i)
            cut = !shorter.pack.sounds[i].through && shorter.pack.sounds[i].every == 1 && std::abs(shorter.pack.sounds[i].length - 1.5f) < 1e-3f;
        check(cut, "a song no longer than the clip is laid as before");
        soundLength = 100;
        const auto alone = library::importFiles({clips / L"ftsong.hkx"}, true);
        check(alone.pack.sounds.size() == 1 && !alone.pack.sounds[0].through && alone.pack.sounds[0].every == 1 &&
              std::abs(alone.pack.sounds[0].length - 2.f) < 1e-3f, "a clip on its own (no looping stage) keeps its song cut to the clip");
        check(alone.pack.sounds.size() == 1 && alone.pack.sounds[0].clock, "and the song keeps the time, as a dance's music does");
        const auto picked = library::importFiles({clips / L"ftsong.hkx", files / L"song.xwm"}, true);
        check(picked.error.empty() && picked.pack.sounds.size() == 1 && picked.pack.sounds[0].name == "song" && picked.pack.sounds[0].clock &&
                  std::abs(picked.pack.sounds[0].length - 2.f) < 1e-3f,
              "a song picked with a clip on its own is its music, keeping the time (as in 1.0.5)");
    }
    std::filesystem::remove_all(home, ignored);
}

// ---- A Skyrim scene's own sounds ---------------------------------------------------------------------------------------
namespace skytest {

// A Skyrim clip (uncompressed, `frames` samples over `seconds`) holding every bone at its rest pose but one, `bone` (the
// pelvis unless named), which rises `rise(t)` Skyrim units straight up (Skyrim's up, whatever the skeleton's own axes
// for it are) as the clip plays, taking the bones below it along.
Bytes risingClip(const hkx::Skeleton& skeleton, float seconds, std::uint32_t frames, const std::function<float(float)>& rise,
                 const char* bone = "NPC Pelvis [Pelv]") {
    using namespace DirectX;
    std::size_t moving = skeleton.bones.size();
    for (std::size_t i = 0; i < skeleton.bones.size(); ++i)
        if (skeleton.bones[i] == bone) moving = i;
    // Up, in the axes of the moving bone's parent: its rest turn and all its parents' undone.
    auto turn = XMQuaternionIdentity();
    for (int i = moving < skeleton.bones.size() ? skeleton.parents[moving] : -1; i >= 0; i = skeleton.parents[std::size_t(i)]) {
        const auto& t = skeleton.rest[std::size_t(i)].turn;
        turn = XMQuaternionMultiply(turn, XMVectorSet(t[0], t[1], t[2], t[3]));
    }
    const auto up = XMVector3Rotate(XMVectorSet(0.f, 0.f, 1.f, 0.f), XMQuaternionConjugate(turn));
    const auto tracks = static_cast<std::uint32_t>(skeleton.bones.size());
    const std::uint32_t trackList = 80, transforms = (trackList + 24 + 15) & ~15u;  // the animation object, then its (empty) annotations
    const std::vector<std::pair<std::uint32_t, std::uint32_t>> links{{40, trackList}, {56, transforms}};
    const std::uint32_t local = transforms + 48 * tracks * frames, virtuals = local + 8 * static_cast<std::uint32_t>(links.size()), end = virtuals + 12;
    constexpr std::size_t names = 160, data = 224;
    Bytes bytes(data + end, 0);
    const auto put = [&](std::size_t where, const auto& value) { std::memcpy(bytes.data() + where, &value, sizeof value); };
    const auto str = [&](std::size_t where, const std::string& value) { std::memcpy(bytes.data() + where, value.data(), value.size()); };
    put(0, 0x57E0E057u);
    put(4, 0x10C0C010u);
    put(12, 8u);
    bytes[16] = 8;
    bytes[17] = 1;
    put(20, 2u);
    str(64, "__classnames__");
    put(84, unsigned(names));
    for (std::size_t where = 88; where <= 108; where += 4) put(where, unsigned(data - names));
    str(112, "__data__");
    put(132, unsigned(data));
    put(136, local);
    put(140, virtuals);
    put(144, virtuals);
    for (std::size_t where = 148; where <= 156; where += 4) put(where, end);
    str(names, "hkaInterleavedUncompressedAnimation");
    put(data + 20, seconds);
    put(data + 24, tracks);
    put(data + 48, 1u);
    put(data + 64, tracks * frames);
    for (std::uint32_t f = 0; f < frames; ++f) {
        const float lifted = rise(seconds * float(f) / float(frames - 1));
        for (std::uint32_t t = 0; t < tracks; ++t) {
            const auto& rest = skeleton.rest[t];
            float values[12]{rest.place[0], rest.place[1], rest.place[2], 0.f, rest.turn[0], rest.turn[1], rest.turn[2], rest.turn[3],
                             1.f, 1.f, 1.f, 1.f};
            if (t == moving)
                for (int k = 0; k < 3; ++k) values[k] += XMVectorGetByIndex(up, std::size_t(k)) * lifted;
            std::memcpy(bytes.data() + data + transforms + 48 * (std::size_t(f) * tracks + t), values, sizeof values);
        }
    }
    for (std::size_t i = 0; i < links.size(); ++i) {
        put(data + local + 8 * i, links[i].first);
        put(data + local + 8 * i + 4, links[i].second);
    }
    return bytes;
}

}  // namespace skytest

// A SexLab scene and an OStim scene, made here, whose second character's pelvis meets the first's twice a second: their
// framework's sounds - SexLab's beside the packs, OStim's data beside them - start on those beats, each character moans
// in a voice of its own, the climax plays once, and an OSoundtracks song plays once over the OStim scene's loop. Then
// moans at stage changes, a P+ stage that plays once, and an OStim footjob on the strokes of the toes.
void skyrimSceneSounds() {
    using namespace skytest;
    std::error_code ignored;
    const auto home = std::filesystem::temp_directory_path() / (L"faps-skyrim-scene-sound-test-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(home, ignored);
    library::setHome(home / L"library");
    const auto data = skyrim::skyrimData();
    const auto skeletonFile = data / L"meshes" / L"actors" / L"character" / L"character assets" / L"skeleton.hkx";
    std::vector<hkx::Skeleton> skeletons;
    try {
        if (!data.empty()) skeletons = hkx::readSkeletons(readFile(skeletonFile));
    } catch (const std::exception&) {
        skeletons.clear();
    }
    if (skeletons.empty()) {
        std::printf("Skyrim Special Edition's skeleton is not installed here: the Skyrim scene sound checks are skipped.\n");
        return;
    }
    const auto tree = home / L"Skyrim";
    const auto clipsIn = [&](const std::filesystem::path& pack, const wchar_t* name) {
        const auto assets = pack / L"meshes" / L"actors" / L"character" / L"character assets";
        std::filesystem::create_directories(assets, ignored);
        std::filesystem::copy_file(skeletonFile, assets / L"skeleton.hkx", ignored);
        const auto folder = pack / L"meshes" / L"actors" / L"character" / L"animations" / name;
        std::filesystem::create_directories(folder, ignored);
        return folder;
    };
    // The second character's pelvis rises 10 cm and comes back down every half second: the two meet at 0, 0.5, 1... s.
    constexpr float period = .5f;
    const auto still = risingClip(skeletons.front(), 4.f, 121, [](float) { return 0.f; });
    const auto thrusting = risingClip(skeletons.front(), 4.f, 121, [&](float t) { return 7.f * .5f * (1.f - std::cos(6.2831853f * t / period)); });
    const auto onBeat = [&](float at, float stageStart) { return std::abs(std::fmod(at - stageStart + period * .5f, period) - period * .5f) < .03f; };
    const auto startsWith = [](const std::string& text, const char* start) { return text.rfind(start, 0) == 0; };
    const auto storedFiles = [](const std::filesystem::path& pack) {
        std::set<std::string> files;
        std::error_code none;
        for (std::filesystem::directory_iterator it(pack / L"sounds", none), end; !none && it != end; it.increment(none))
            files.insert(it->path().filename().u8string());
        return files;
    };

    // A SexLab Animation Loader scene: squishing, the man quiet in the first stage, the second stage its climax.
    const auto slal = tree / L"SexLab pack";
    const auto slalClips = clipsIn(slal, L"FAPSScene");
    for (const wchar_t* stage : {L"1", L"2"}) {
        vmdtest::write(slalClips / (std::wstring(L"fts_a1_s") + stage + L".hkx"), still);
        vmdtest::write(slalClips / (std::wstring(L"fts_a2_s") + stage + L".hkx"), thrusting);
    }
    std::filesystem::create_directories(slal / L"SLAnims" / L"json", ignored);
    const auto list = slal / L"SLAnims" / L"json" / L"ftscene.json";
    std::ofstream(list, std::ios::binary) << R"({"name": "FAPS scene test", "animations": [{"id": "fts", "name": "FAPS sound scene",
        "sound": "Squishing", "actors": [{"type": "Female", "stages": [{"id": "fts_a1_s1"}, {"id": "fts_a1_s2"}]},
        {"type": "Male", "stages": [{"id": "fts_a2_s1", "silent": true}, {"id": "fts_a2_s2"}]}]}]})";
    // SexLab's sound folders, kept beside the packs.
    const auto sexLab = tree / L"SexLab Framework";
    const auto fx = sexLab / L"Sound" / L"fx" / L"SexLab";
    for (const auto* folder : {L"fxSex01", L"fxOrgasm01", L"vFemaleMoan01\\mild", L"vFemaleMoan01\\hot", L"vMaleMoan01\\mild", L"vMaleMoan01\\hot"})
        std::filesystem::create_directories(fx / folder, ignored);
    vmdtest::write(fx / L"fxSex01" / L"000.wav", pcmWave(8820, 1));
    vmdtest::write(fx / L"fxSex01" / L"001.wav", pcmWave(8820, 2));
    vmdtest::write(fx / L"fxSex01" / L"002.wav", pcmWave(8820, 3));  // SexLab never plays this one
    vmdtest::write(fx / L"fxOrgasm01" / L"01.wav", pcmWave(11025, 4));
    vmdtest::write(fx / L"vFemaleMoan01" / L"mild" / L"Mild_1.wav", pcmWave(22050, 5));
    vmdtest::write(fx / L"vFemaleMoan01" / L"hot" / L"Hot_1.wav", pcmWave(22050, 6));
    vmdtest::write(fx / L"vMaleMoan01" / L"mild" / L"Mild_1.wav", pcmWave(22050, 7));
    vmdtest::write(fx / L"vMaleMoan01" / L"hot" / L"Hot_1.wav", pcmWave(22050, 8));
    const auto laid = [](const Pack& pack) {
        std::vector<std::tuple<std::string, int, int, int>> out;
        for (const auto& s : pack.sounds) out.emplace_back(s.name, int(std::lround(s.start * 1000.f)), s.every, s.phase);
        return out;
    };
    {
        const auto made = library::importFiles({list}, true);
        std::printf("a SexLab scene's own sounds:\n%s\n", made.note.c_str());
        const auto& pack = made.pack;
        check(made.error.empty() && pack.sections.size() == 2, "a SexLab scene of two stages imports");
        check(made.note.find("Sounds: SexLab's from " + sexLab.u8string() + " (moans: Female 1 Classic, Male 1 Neutral).") != std::string::npos,
              "the note says whose sounds, from where, and each character's voice");
        if (pack.sections.size() == 2) {
            const auto& one = pack.sections[0];
            const auto& two = pack.sections[1];
            std::vector<float> effects, climaxes;
            bool through = true, laps = true, inside = true, maleQuiet = true, never002 = true, femaleMoans = false;
            for (const auto& s : pack.sounds) {
                const bool first = s.start < one.end;
                const auto& section = first ? one : two;
                through = through && s.through;
                laps = laps && s.every >= 0 && s.every <= 64 && s.phase >= 0 && (s.every < 2 ? s.phase == 0 : s.phase < s.every);
                inside = inside && s.start >= section.start - 1e-4f && s.start + s.length <= section.end + 1e-3f;
                if (first && startsWith(s.name, "fxSex01")) effects.push_back(s.start);
                if (first && startsWith(s.name, "Male 1:")) maleQuiet = false;
                if (first && startsWith(s.name, "Female 1: Classic Mild_1")) femaleMoans = true;
                if (!first && s.every == 0 && startsWith(s.name, "fxOrgasm01")) climaxes.push_back(s.start);
                never002 = never002 && s.name != "fxSex01 002";
            }
            check(through && laps && inside, "every block plays through the loop, on the laps its pattern names, inside its stage");
            check(effects.size() >= 2 && std::any_of(effects.begin(), effects.end(), [&](float at) { return std::abs(at - one.start) < .03f; }) &&
                      std::all_of(effects.begin(), effects.end(), [&](float at) { return onBeat(at, one.start); }),
                  "the squishing starts on the beats - where the pelvises meet - from the stage's first");
            check(femaleMoans && maleQuiet, "a character moans in its voice's mild set early on, and not in a stage that makes it silent");
            check(never002, "fxSex01's 002, which SexLab never plays, is left out");
            check(!climaxes.empty() && climaxes.front() < two.start + 1.f,
                  "the last stage is the climax: SexLab's orgasm effect as it starts, on its first lap only");
        }
        std::ifstream in(made.folder / L"pack.json", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        check(text.find("\"format\": 2") != std::string::npos, "a pack whose sounds have lap patterns is written as format 2");
        std::set<std::string> used;
        for (const auto& s : pack.sounds) used.insert(s.file);
        check(!used.empty() && used == storedFiles(made.folder), "every file stored in the pack is laid, and each is stored once");
        const auto again = library::importFiles({list}, true);
        check(laid(again.pack) == laid(pack), "importing the scene again lays the same sounds");
    }
    // SexLab's files put away: silent, and the note says where they go (unless this machine keeps SexLab elsewhere).
    std::filesystem::rename(sexLab / L"Sound", sexLab / L"Put away", ignored);
    {
        const auto made = library::importFiles({list}, true);
        const bool silent = made.note.find("SexLab's sounds were not found, so the scene is silent. Keep SexLab's files") != std::string::npos;
        check(made.error.empty() && made.note.find(sexLab.u8string()) == std::string::npos && (!silent || made.pack.sounds.empty()),
              "without SexLab's files the scene is silent, saying where they go");
        if (!silent) std::printf("SexLab's sounds were found elsewhere on this machine:\n%s\n", made.note.c_str());
    }

    // Moans longer than a stage, over stages of 4.3333 s: a character still moaning as the stage changes moans again only
    // once that moan is over, and every block, read back from pack.json, ends inside its stage.
    for (const auto* folder : {L"fxSex01", L"fxOrgasm01", L"vFemaleMoan01\\mild", L"vFemaleMoan01\\hot", L"vMaleMoan01\\mild", L"vMaleMoan01\\hot"})
        std::filesystem::create_directories(fx / folder, ignored);
    constexpr float moanSeconds = 6.f;
    const auto longMoan = [&](unsigned seed) { return pcmWave(std::uint32_t(22050 * moanSeconds), seed); };
    vmdtest::write(fx / L"fxSex01" / L"000.wav", pcmWave(8820, 1));
    vmdtest::write(fx / L"fxOrgasm01" / L"01.wav", pcmWave(11025, 4));
    vmdtest::write(fx / L"vFemaleMoan01" / L"mild" / L"Mild_1.wav", longMoan(5));
    vmdtest::write(fx / L"vFemaleMoan01" / L"hot" / L"Hot_1.wav", longMoan(6));
    vmdtest::write(fx / L"vMaleMoan01" / L"mild" / L"Mild_1.wav", longMoan(7));
    vmdtest::write(fx / L"vMaleMoan01" / L"hot" / L"Hot_1.wav", longMoan(8));
    const float third = 13.f / 3.f;
    for (const wchar_t* stage : {L"1", L"2", L"3"}) {
        vmdtest::write(slalClips / (std::wstring(L"ftc_a1_s") + stage + L".hkx"), risingClip(skeletons.front(), third, 131, [](float) { return 0.f; }));
        vmdtest::write(slalClips / (std::wstring(L"ftc_a2_s") + stage + L".hkx"),
                       risingClip(skeletons.front(), third, 131, [&](float t) { return 7.f * .5f * (1.f - std::cos(6.2831853f * t / period)); }));
    }
    const auto changes = slal / L"SLAnims" / L"json" / L"ftchange.json";
    std::ofstream(changes, std::ios::binary) << R"({"name": "FAPS stage change test", "animations": [{"id": "ftc", "name": "FAPS stage change",
        "sound": "Squishing", "actors": [{"type": "Female", "stages": [{"id": "ftc_a1_s1"}, {"id": "ftc_a1_s2"}, {"id": "ftc_a1_s3"}]},
        {"type": "Male", "stages": [{"id": "ftc_a2_s1"}, {"id": "ftc_a2_s2"}, {"id": "ftc_a2_s3"}]}]}]})";
    {
        const auto made = library::importFiles({changes}, true);
        Pack back;
        std::string why;
        const bool read = made.error.empty() && loadPack(made.folder, back, why) && back.sections.size() == 3;
        check(read && made.note.find("Sounds: SexLab's from " + sexLab.u8string()) != std::string::npos,
              "a SexLab scene of three stages with long moans imports");
        bool waits = read, moaned = false, satOut = false;
        for (std::size_t k = 0; read && k + 1 < back.sections.size(); ++k) {
            const auto& from = back.sections[k];
            const auto& to = back.sections[k + 1];
            const float lap = from.end - from.start, next = to.end - to.start;
            for (const char* who : {"Female 1:", "Male 1:"}) {
                // How long its voice runs on past the end of a lap of the stage before, whichever lap that stage ends on.
                float tail = 0.f;
                for (const auto& s : back.sounds)
                    if (s.start >= from.start - 1e-4f && s.start < from.end && startsWith(s.name, who))
                        tail = (std::max)(tail, s.start - from.start + moanSeconds - lap);
                // Its moans in the next stage, from the first lap each plays on (its pattern's, after the laps it sits
                // out), and a breath after that voice; its orgasm doesn't wait, as SexLab's doesn't.
                for (const auto& s : back.sounds)
                    if (s.start >= to.start - 1e-4f && s.start < to.end && s.every != 0 && startsWith(s.name, who)) {
                        int first = 0;
                        while (first < 256 && !s.playsOnLap(first)) ++first;
                        moaned = moaned || tail > 0.f;
                        satOut = satOut || s.after > 0;
                        waits = waits && float(first) * next + (s.start - to.start) >= tail + skyrim::voiceBreath - 1e-3f;
                    }
            }
        }
        check(waits && moaned && satOut,
              "a character still moaning as the stage changes moans again only once that moan is over: a moan due sooner sits out "
              "the next stage's first laps");
        bool inside = read, cut = false;
        float last = 0.f;
        for (const auto& s : back.sounds) {
            const auto stage = std::find_if(back.sections.begin(), back.sections.end(), [&](const Section& x) { return s.start < x.end; });
            if (stage == back.sections.end()) {
                inside = false;
                continue;
            }
            inside = inside && double(s.start) + double(s.length) <= double(stage->end);
            cut = cut || std::abs(s.start + s.length - stage->end) < 1e-3f;
            if (!s.loop) last = (std::max)(last, s.start + s.length);
        }
        check(inside && cut && read && last <= back.sections.back().end,
              "every block, read back as pack.json keeps it (four decimals), ends inside its stage: none plays into the next, nor "
              "past the scene's end");
    }

    // A SexLab P+ scene whose second stage plays once, for its fixed length: it is planned as its one time through, so
    // every sound on it plays then (none waits for a lap that never comes), and a character still moaning from the stage
    // before starts its first moan there once that moan is over, and a breath.
    const auto registry = slal / L"SKSE" / L"SexLab" / L"Registry" / L"Source";
    std::filesystem::create_directories(registry, ignored);
    const auto fixedScene = registry / L"ftfixed.slsb.json";
    std::ofstream(fixedScene, std::ios::binary) << R"({"pack_name": "FAPS fixed test", "scenes": {"ftf": {"id": "ftf", "name": "FAPS fixed stage",
        "root": "s1", "positions": [{"sex": {"female": true}, "race": "Human"}, {"sex": {"male": true}, "race": "Human"}],
        "stages": [{"id": "s1", "tags": ["vaginal"], "positions": [{"event": ["ftc_a1_s1"]}, {"event": ["ftc_a2_s1"]}]},
                   {"id": "s2", "tags": ["vaginal"], "positions": [{"event": ["ftc_a1_s2"]}, {"event": ["ftc_a2_s2"]}], "extra": {"fixed_len": 9}}],
        "graph": {"s1": {"dest": ["s2"]}, "s2": {"dest": []}}}}})";
    {
        const auto made = library::importFiles({fixedScene}, true);
        Pack back;
        std::string why;
        const bool read = made.error.empty() && loadPack(made.folder, back, why) && back.sections.size() == 2 &&
                          back.sections[0].mode == Section::Mode::loop && back.sections[1].mode == Section::Mode::once;
        check(read && made.note.find("Sounds: SexLab's from " + sexLab.u8string()) != std::string::npos,
              "a SexLab P+ scene whose last stage plays once, for its fixed length, imports with SexLab's sounds");
        bool once = read, waits = read, heldBack = false;
        int moans = 0, effects = 0;
        if (read) {
            const auto& from = back.sections[0];
            const auto& to = back.sections[1];
            for (const auto& s : back.sounds)
                if (s.start >= to.start - 1e-4f) {
                    once = once && s.playsOnLap(0);
                    if (startsWith(s.name, "fxSex01")) ++effects;
                }
            for (const char* who : {"Female 1:", "Male 1:"}) {
                float tail = 0.f;
                for (const auto& s : back.sounds)
                    if (s.start < from.end && startsWith(s.name, who)) tail = (std::max)(tail, s.start - from.start + moanSeconds - (from.end - from.start));
                for (const auto& s : back.sounds)
                    if (s.start >= to.start - 1e-4f && startsWith(s.name, who)) {
                        ++moans;
                        heldBack = heldBack || tail > 0.f;
                        waits = waits && (tail <= 0.f || s.start - to.start >= tail + skyrim::voiceBreath - 1e-3f);
                    }
            }
        }
        check(once && effects > 0 && moans > 0, "every sound in the stage that plays once plays on its one time through");
        check(waits && heldBack, "and its moans wait for the voice still sounding from the stage before, and a breath");
    }

    // An OStim scene: OStim's sounds for its action from OStim's data, kept beside the packs, and the scene's song.
    const auto ostimPack = tree / L"OStim pack";
    const auto ostimClips = clipsIn(ostimPack, L"FTOStim");
    vmdtest::write(ostimClips / L"ftoanim_0.hkx", thrusting);
    vmdtest::write(ostimClips / L"ftoanim_1.hkx", still);
    vmdtest::write(ostimClips / L"ftoanim_0.wav", pcmWave(22050, 9));  // an older copy of the song named like the clip
    const auto scenes = ostimPack / L"SKSE" / L"Plugins" / L"OStim" / L"scenes";
    std::filesystem::create_directories(scenes, ignored);
    const auto sceneFile = scenes / L"FTOScene-1.json";
    std::ofstream(sceneFile, std::ios::binary) << R"({"name": "FAPS OStim scene", "modpack": "FAPS test pack", "length": 4,
        "speeds": [{"animation": "ftoanim"}], "actors": [{"intendedSex": "male"}, {"intendedSex": "female"}],
        "actions": [{"type": "sex", "actor": 0, "target": 1}]})";
    std::ofstream(ostimPack / L"OSoundtracks_FAPS_Test.ini", std::ios::binary) << "; the test scene's song\r\nSoundKey = FTOScene|FT Song|\r\n";
    std::filesystem::create_directories(ostimPack / L"Sound" / L"OSoundtracks", ignored);
    vmdtest::write(ostimPack / L"Sound" / L"OSoundtracks" / L"FT Song.wav", pcmWave(220500, 10));  // 10 s
    const auto ostim = tree / L"OStim Standalone";
    const auto ostimData = ostim / L"SKSE" / L"Plugins" / L"OStim";
    const auto ostimSound = ostim / L"Sound" / L"fx" / L"OStim";
    for (const auto& folder : {ostimData / L"actions", ostimData / L"voice sets", ostimSound / L"thrust", ostimSound / L"moan"})
        std::filesystem::create_directories(folder, ignored);
    vmdtest::write(ostimSound / L"thrust" / L"thrust_0.wav", pcmWave(2205, 11));  // a tenth of a second
    vmdtest::write(ostimSound / L"thrust" / L"thrust_1.wav", pcmWave(2205, 12));
    vmdtest::write(ostimSound / L"moan" / L"female_0.wav", pcmWave(22050, 13));
    vmdtest::write(ostimSound / L"moan" / L"male_0.wav", pcmWave(22050, 14));
    Bytes descriptors = descriptor(0xE14, "OStimThrustSD", {"fx\\OStim\\thrust\\thrust_0.wav", "fx\\OStim\\thrust\\thrust_1.wav"});
    append(descriptors, descriptor(0xE08, "OStimFemaleMoanSD", {"fx\\OStim\\moan\\female_0.wav"}));
    append(descriptors, descriptor(0xE09, "OStimMaleMoanSD", {"fx\\OStim\\moan\\male_0.wav"}));
    vmdtest::write(ostim / L"OStim.esp", plugin({}, descriptors));
    std::ofstream(ostimData / L"actions" / L"vaginalsex.json", std::ios::binary) << R"({"aliases": ["sex"], "actor": {"moan": true},
        "target": {"moan": true}, "sounds": [{"type": "peak", "sound": {"mod": "OStim.esp", "formid": "0xE14"}}],
        "peak": {"type": "bonedistance", "actorBone": "NPC Genitals01 [Gen01]", "targetBone": "VaginaDeep1"},
        "tags": ["intercourse", "vaginalpenetration"]})";
    std::ofstream(ostimData / L"voice sets" / L"defaultfemale.json", std::ios::binary)
        << R"({"target": {"mod": "Skyrim.esm", "formid": "0x000001"}, "moan": {"sound": [{"sound": {"mod": "OStim.esp", "formid": "0xE08"}}]}})";
    std::ofstream(ostimData / L"voice sets" / L"defaultmale.json", std::ios::binary)
        << R"({"target": {"mod": "Skyrim.esm", "formid": "0x000000"}, "moan": {"sound": [{"sound": {"mod": "OStim.esp", "formid": "0xE09"}}]}})";
    {
        const auto made = library::importFiles({sceneFile}, true);
        std::printf("an OStim scene's own sounds:\n%s\n", made.note.c_str());
        const auto& pack = made.pack;
        check(made.error.empty() && pack.sections.size() == 1 && startsWith(pack.about, "From the OStim pack FAPS test pack."),
              "an OStim scene imports, its pack's name read from \"modpack\" in lower case too");
        check(made.note.find("Sounds: OStim's from " + ostim.u8string() + " (vaginalsex on the beats, moans: Male 1 OStim male, Female 1 OStim female).") !=
                  std::string::npos,
              "the note says OStim's sounds were used, from where, for which action, and the voices");
        check(made.note.find("Music: \"FT Song\" from OSoundtracks_FAPS_Test.ini, once from the start.") != std::string::npos,
              "the note names the scene's OSoundtracks song");
        const Sound* song = nullptr;
        std::vector<const Sound*> thrusts;
        bool sameName = false;
        for (const auto& s : pack.sounds) {
            if (s.name == "FT Song") song = &s;
            if (startsWith(s.name, "thrust_")) thrusts.push_back(&s);
            sameName = sameName || startsWith(s.name, "ftoanim");
        }
        check(song && song->start == 0.f && song->every == 0 && song->through && !song->loop && !song->clock && pack.sections.size() == 1 &&
                  std::abs(song->length - pack.sections[0].end) < 1e-3f,
              "the song plays once from the start, on over the loop, its block ending with the scene's last stage");
        check(!sameName, "the older copy named like the clip is left alone when the scene's song is found");
        check(thrusts.size() >= 2 && std::all_of(thrusts.begin(), thrusts.end(), [&](const Sound* s) { return onBeat(s->start, 0.f); }),
              "OStim's thrusts start on the beats");
        // OStim plays its peak sound on every peak: every beat of every lap of the pattern (eight a lap here) has one.
        int pattern = 1;
        for (const auto* s : thrusts) pattern = (std::max)(pattern, s->every);
        bool everyBeat = !thrusts.empty();
        for (int lap = 0; everyBeat && lap < pattern; ++lap) {
            std::set<int> beats;
            for (const auto* s : thrusts)
                if (s->playsOnLap(lap)) beats.insert(int(std::lround(s->start / period)));
            everyBeat = beats.size() == std::size_t(4.f / period);
        }
        check(everyBeat, "on every beat, as OStim plays them, not only where SexLab's 1.2 s between effects would allow");
        check(!thrusts.empty() && std::all_of(thrusts.begin(), thrusts.end(), [](const Sound* s) { return s->length > .05f && s->length < .1f; }),
              "a very short sound's block is long enough for no frame to step over it, and ends before the sound does");
    }

    // An OStim footjob: its sound comes on each stroke of the toes (the bones its peak names), here the first character's
    // right toes rising towards the second's pelvis twice a second while both pelvises keep still. They come closest at
    // the top of each stroke, a quarter of the way into each half second.
    vmdtest::write(ostimClips / L"ftofoot_0.hkx",
                   risingClip(skeletons.front(), 4.f, 121, [&](float t) { return 7.f * .5f * (1.f - std::cos(6.2831853f * t / period)); },
                              "NPC R Toe0 [RToe]"));
    vmdtest::write(ostimClips / L"ftofoot_1.hkx", still);
    const auto footScene = scenes / L"FTOFoot-1.json";
    std::ofstream(footScene, std::ios::binary) << R"({"name": "FAPS OStim footjob", "modpack": "FAPS test pack", "length": 4,
        "speeds": [{"animation": "ftofoot"}], "actors": [{"intendedSex": "female"}, {"intendedSex": "male"}],
        "actions": [{"type": "footjob", "actor": 0, "target": 1}]})";
    std::ofstream(ostimData / L"actions" / L"footjob.json", std::ios::binary) << R"({"target": {"moan": true},
        "sounds": [{"type": "peak", "sound": {"mod": "OStim.esp", "formid": "0xE14"}}],
        "peak": {"type": "bonedistance", "actorBone": "NPC R Toe0 [RToe]", "targetBone": "NPC Genitals01 [Gen01]"}})";
    {
        const auto made = library::importFiles({footScene}, true);
        std::vector<float> strokes;
        for (const auto& s : made.pack.sounds)
            if (startsWith(s.name, "thrust_") && s.playsOnLap(0)) strokes.push_back(s.start);
        bool onStrokes = strokes.size() == std::size_t(4.f / period);
        for (const float at : strokes) onStrokes = onStrokes && onBeat(at - period * .5f, 0.f);
        check(made.error.empty() && made.note.find("(footjob on the beats") != std::string::npos && onStrokes,
              "an OStim footjob's sound comes on each stroke of the toes, not the pelvises'");
    }
    std::filesystem::remove_all(home, ignored);
}

// ---- First person ---------------------------------------------------------------------------------------------------
// The director's view from a role's own eyes, against the head as the pretend game draws it. The game draws a body where
// the pose, the character's place, turn and size put it, and the view has to sit in that very head: the eye at the
// middle between the two eyeball joints as drawn (plus the settings' centimetres), looking the way the drawn head
// faces. For an MMD dance, an ordinary glTF animation and a Skyrim clip; for the lead and for a partner standing
// elsewhere, turned, lifted by their clip and drawn at nine tenths of their size.
namespace {
struct Sight {
    XMVECTOR eye, forward, up;
};
Sight shownSight() { return {v(camera::aimedEye), v(camera::aimedForward), v(camera::aimedUp)}; }
// Degrees between two directions, by sine and cosine both so that small angles keep their figures.
float degreesBetween(FXMVECTOR a, FXMVECTOR b) {
    const auto x = XMVector3Normalize(a), y = XMVector3Normalize(b);
    return XMConvertToDegrees(std::atan2(length(XMVector3Cross(x, y)), XMVectorGetX(XMVector3Dot(x, y))));
}
// A head's turn from its rest in the world, as drawn: its drawn turn against the turn the rig's head has at rest.
XMVECTOR drawnHeadTurn(const Person& who) {
    std::vector<XMVECTOR> turns;
    drawn(who, &turns);
    const auto& b = *who.binding;
    return XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionInverse(q(b.reference[static_cast<std::size_t>(b.at[sHead])])),
                                                      turns[static_cast<std::size_t>(b.bone[sHead])]));
}
// The view a head as drawn asks for, the look turned `yaw` to the right of straight ahead.
Sight headSight(const Person& who, const pov::Settings& set, float yaw = 0.f) {
    const auto places = drawn(who);
    const auto turn = drawnHeadTurn(who);
    const auto& rig = *who.binding->rig;
    const auto middle = (places[static_cast<std::size_t>(rig.find("B_Eyeball_L"))] + places[static_cast<std::size_t>(rig.find("B_Eyeball_R"))]) * .5f;
    const auto eye = middle + XMVector3Rotate(XMVectorSet(-set.eyeSide, set.eyeUp, -set.eyeForward, 0) * .01f, turn);
    // A model's axes: +X to its left, so a look to the right leans towards -X.
    return {eye, XMVector3Rotate(XMVectorSet(-std::sin(yaw), 0, -std::cos(yaw), 0), turn), XMVector3Rotate(XMVectorSet(0, 1, 0, 0), turn)};
}
// How far one whole view is turned from another, degrees: the turn that takes the one's forward and up to the other's.
float turnBetween(const Sight& a, const Sight& b) {
    const auto frame = [](const Sight& s) {
        const auto ahead = XMVector3Normalize(s.forward), above = XMVector3Normalize(s.up - ahead * XMVector3Dot(s.up, ahead));
        return XMQuaternionRotationMatrix(XMMATRIX(XMVector3Cross(above, XMVectorNegate(ahead)), above, XMVectorNegate(ahead), XMVectorSet(0, 0, 0, 1)));
    };
    const float same = std::abs(XMVectorGetX(XMVector4Dot(XMQuaternionNormalize(frame(a)), XMQuaternionNormalize(frame(b)))));
    return XMConvertToDegrees(2.f * std::acos((std::min)(1.f, same)));
}
}

void firstPerson(const std::shared_ptr<const Binding>& man, const std::shared_ptr<const Binding>& woman) {
    using namespace vmdtest;
    for (const auto& binding : {man, woman})
        check(binding->rig->find("B_Eyeball_L") >= 0 && binding->rig->find("B_Eyeball_R") >= 0, "the game's skeletons have both eyeball joints");
    if (man->rig->find("B_Eyeball_L") < 0 || man->rig->find("B_Eyeball_R") < 0 || woman->rig->find("B_Eyeball_L") < 0 || woman->rig->find("B_Eyeball_R") < 0) return;
    const auto folder = std::filesystem::temp_directory_path() / (L"faps-pov-stage-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);

    // The three kinds of animation. An MMD dance whose dancer slides, bows, and turns, nods and tilts their head.
    struct Kind {
        const char* name;
        std::string motion;
        float length;
    };
    std::vector<Kind> kinds;
    {
        const V3 zero{};
        const auto identity = std::array<float, 4>{0, 0, 0, 1};
        Vmd dance;
        for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
            dance.bones.push_back({bone, 0, zero, identity});
            dance.bones.push_back({bone, 90, {3, 0, 0}, identity});
        }
        dance.bones.push_back({L"上半身", 0, zero, identity});
        dance.bones.push_back({L"上半身", 45, zero, axisTurn(1, 0, 0, -25)});
        dance.bones.push_back({L"上半身", 90, zero, axisTurn(0, 0, 1, 12)});
        dance.bones.push_back({L"頭", 0, zero, identity});
        dance.bones.push_back({L"頭", 20, zero, axisTurn(0, 1, 0, 40)});
        dance.bones.push_back({L"頭", 45, zero, axisTurn(1, 0, 0, 30)});
        dance.bones.push_back({L"頭", 70, zero, axisTurn(0, 0, 1, -25)});
        dance.bones.push_back({L"頭", 90, zero, axisTurn(0, 1, 0, -35)});
        write(folder / L"povdance.vmd", dance.bytes());
        const auto file = importMotion(folder / L"povdance.vmd");
        check(file.motions.size() == 1, "first person: the MMD dance imports");
        if (file.motions.size() == 1 && writeMotion(folder / L"motions" / L"dance.motion", *file.motions[0])) kinds.push_back({"an MMD dance", "dance.motion", 3.f});
    }
    {
        const auto file = importMotion(L"tests\\samples\\walk.glb");
        check(!file.motions.empty(), "first person: the glTF walk imports");
        if (!file.motions.empty() && writeMotion(folder / L"motions" / L"walk.motion", *file.motions[0]))
            kinds.push_back({"a glTF animation", "walk.motion", std::clamp(file.motions[0]->duration(), .5f, 3.f)});
    }
    {
        // A Skyrim clip made here on Skyrim's own skeleton: the pelvis, and the body with it, rising 10 cm twice a second.
        const auto data = skyrim::skyrimData();
        const auto skeletonFile = data / L"meshes" / L"actors" / L"character" / L"character assets" / L"skeleton.hkx";
        std::vector<hkx::Skeleton> skeletons;
        try {
            if (!data.empty()) skeletons = hkx::readSkeletons(skytest::readFile(skeletonFile));
        } catch (const std::exception&) {
            skeletons.clear();
        }
        if (skeletons.empty()) std::printf("Skyrim Special Edition's skeleton is not installed here: first person is not checked on a Skyrim clip.\n");
        else {
            const auto character = folder / L"skyrim" / L"meshes" / L"actors" / L"character";
            std::filesystem::create_directories(character / L"character assets", ignored);
            std::filesystem::create_directories(character / L"animations" / L"FAPSPov", ignored);
            std::filesystem::copy_file(skeletonFile, character / L"character assets" / L"skeleton.hkx", ignored);
            const auto clip = character / L"animations" / L"FAPSPov" / L"bob.hkx";
            write(clip, skytest::risingClip(skeletons.front(), 2.f, 61, [](float t) { return 7.f * .5f * (1.f - std::cos(6.2831853f * t / .5f)); }));
            const auto file = importMotion(clip);
            check(!file.motions.empty(), "first person: the Skyrim clip imports");
            if (!file.motions.empty() && writeMotion(folder / L"motions" / L"bob.motion", *file.motions[0])) kinds.push_back({"a Skyrim clip", "bob.motion", 2.f});
        }
    }

    struct Case {
        std::shared_ptr<const Binding> binding, partner;
        float legs, arms, trunk;
        Vec3 at;
        float yaw;
    };
    const Case cases[]{{man, woman, 1, 1, 1, {0, 0, 0}, 0.f}, {woman, man, 1.15f, .9f, 1.1f, {30, 5, -20}, 2.f}, {man, woman, .85f, 1.1f, .9f, {-12, 0, 40}, -1.f}};
    constexpr float dt = 1.f / 60.f;
    triggers::listenEvents(heardCamera, nullptr, FAPS_EVENT_BIT(FAPS_EVENT_CAMERA));
    for (const auto& kind : kinds) {
        float worstEye = 0.f, worstTurn = 0.f, worstFit = 0.f, worstFitTurn = 0.f, viewStep = 0.f, headStep = 0.f;
        bool floorMattered = false;  // some build's head did have the eye under the margin
        for (const auto& c : cases) {
            // The lead where the case has them; a partner of the other build beside them, drawn at nine tenths of their size.
            people.clear();
            people[1] = {{{100 + c.at[0], 20 + c.at[1], -50 + c.at[2]}, {1, 1, 1}, yawed(c.yaw)}, c.binding, build(*c.binding->rig, c.legs, c.arms, c.trunk)};
            people[2] = {{{101 + c.at[0], 20 + c.at[1], -51 + c.at[2]}, {.9f, .9f, .9f}, yawed(c.yaw + 1.f)}, c.partner, build(*c.partner->rig, 1, 1, 1)};
            const float ground = 20.f + c.at[1];
            Pack pack;
            pack.id = "povstage";
            pack.name = "First person";
            pack.roles = {{"Lead"}, {"Partner", .9f, -.7f, 130.f}};
            Clip lead;
            lead.motion = kind.motion;
            lead.name = "Lead";
            lead.length = kind.length;
            lead.loop = true;
            lead.blendIn = lead.blendOut = 0.f;
            // The partner plays the same from a third of the way in, turned and moved by their clip and lifted 12 cm.
            Clip partner = lead;
            partner.role = 1;
            partner.name = "Partner";
            partner.in = kind.length / 3.f;
            partner.yaw = 20.f;
            partner.x = .1f;
            partner.lift = .12f;
            pack.clips = {lead, partner};
            // A placed shot that films the whole of it from in front of the lead, so there is always a director for
            // first person to go ahead of, and to hand the view to the user rather than back to.
            Shot front;
            front.name = "Front";
            front.eye = {-1, "head", 0.f, 1.6f, -3.f};
            front.target = {0, "head", 0.f, 0.f, 0.f};
            front.length = kind.length;
            front.lag = 0.f;
            pack.shots = {front};
            pack.ending = Pack::Ending::loop;  // it starts again at its end: the clock goes round at once
            pack.tidy();
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            for (int i = 0; i < 8; ++i) {
                fakeNow += dt;
                stage::tick();
            }
            check(people[1].pose != nullptr && people[2].pose != nullptr, "first person: both are posed");
            if (!people[1].pose || !people[2].pose) {
                stage::close();
                fakeNow += dt;
                stage::tick();
                continue;
            }
            {
                const auto roles = stage::roles();
                check(roles.size() == 2 && roles[0].name == "Lead" && roles[1].name == "Partner" && roles[0].cast && roles[1].cast && roles[0].player &&
                          !roles[1].player,
                      "first person: the scene's roles are told by name, with who is cast and which is the player's");
            }
            director::reset();
            cameraEvents.clear();
            director::Options options;
            options.mmd = false;
            options.shots = true;
            options.takeBack = 3.f;
            options.scene = stage::status().serial;
            options.povSettings.turnWithHead = true;
            camera::Controls controls;
            bool touched = false;
            const auto frame = [&] {
                fakeNow += dt;
                stage::tick();
                director::update(dt, controls, touched, options);
            };
            const auto& roleSettings = options.povSettings;
            // Every frame of a stretch: the view against the head as drawn. How far off the worst is.
            const auto exact = [&](const Person& who, int frames, const char* what, float yaw = 0.f) {
                float eyeOff = 0.f, turnOff = 0.f;
                for (int i = 0; i < frames; ++i) {
                    const auto before = shownSight(), headBefore = headSight(who, roleSettings, yaw);
                    frame();
                    const auto seen = shownSight(), wanted = headSight(who, roleSettings, yaw);
                    eyeOff = (std::max)(eyeOff, length(seen.eye - wanted.eye));
                    turnOff = (std::max)({turnOff, degreesBetween(seen.forward, wanted.forward), degreesBetween(seen.up, wanted.up)});
                    // How far the picture moves in a frame, beside how far the head itself does.
                    viewStep = (std::max)(viewStep, length(seen.eye - before.eye));
                    headStep = (std::max)(headStep, length(wanted.eye - headBefore.eye));
                }
                worstEye = (std::max)(worstEye, eyeOff);
                worstTurn = (std::max)(worstTurn, turnOff);
                if (eyeOff >= .001f || turnOff >= .1f) std::printf("  %s, %s: eye %.2f mm, direction %.3f degrees off the drawn head\n", kind.name, what, eyeOff * 1000.f, turnOff);
                check(eyeOff < .001f, "first person: the eye is within a millimetre of the drawn head's eye point");
                check(turnOff < .1f, "first person: the view faces as the drawn head does, within a tenth of a degree");
            };
            // A glide from the view on screen to a head: no frame of it may leap. The steepest a smooth glide gets is one
            // and a half times its even pace, on top of what the head itself moves; and it starts from rest.
            const auto glides = [&](const Person& who, float seconds, const char* what, float yaw = 0.f) {
                const auto from = shownSight();
                float away = length(headSight(who, roleSettings, yaw).eye - from.eye), toTurn = turnBetween(from, headSight(who, roleSettings, yaw));
                const int frames = static_cast<int>(std::lround(seconds * 60.f));
                float eyeMost = 0.f, turnMost = 0.f, firstEye = 0.f, firstTurn = 0.f, headMost = 0.f, headTurnMost = 0.f;
                for (int i = 0; i < frames + 3; ++i) {
                    const auto before = shownSight(), headBefore = headSight(who, roleSettings, yaw);
                    frame();
                    const auto seen = shownSight(), head = headSight(who, roleSettings, yaw);
                    const float moved = length(seen.eye - before.eye), turned = turnBetween(before, seen);
                    eyeMost = (std::max)(eyeMost, moved);
                    turnMost = (std::max)(turnMost, turned);
                    headMost = (std::max)(headMost, length(head.eye - headBefore.eye));
                    headTurnMost = (std::max)(headTurnMost, turnBetween(headBefore, head));
                    if (i == 0) firstEye = moved, firstTurn = turned;
                }
                // How far there was to go: to the head as it stood, or to where the view came to rest (a level horizon
                // ends level, not as the head is tilted), whichever is further.
                away = (std::max)(away, length(shownSight().eye - from.eye));
                toTurn = (std::max)(toTurn, turnBetween(from, shownSight()));
                const float eyeMay = 1.5f * away / frames * 1.25f + headMost + .002f, turnMay = 1.5f * toTurn / frames * 1.25f + headTurnMost + .2f;
                const bool smooth = eyeMost <= eyeMay && turnMost <= turnMay && firstEye <= .03f * away + headMost + .002f && firstTurn <= .03f * toTurn + headTurnMost + .2f;
                if (!smooth)
                    std::printf("  %s, %s: %.2f m and %.1f degrees to go in %d frames; a frame moved %.3f m (may %.3f) and turned %.2f degrees (may %.2f); "
                                "the first %.3f m, %.2f degrees\n",
                                kind.name, what, away, toTurn, frames, eyeMost, eyeMay, turnMost, turnMay, firstEye, firstTurn);
                check(smooth, what);
            };

            // A free camera three metres in front of the lead, looking back at them: the worst place to take their eyes
            // from, since the two views face opposite ways.
            {
                const auto head = joint(people[1], sHead);
                const auto ahead = XMVector3Normalize(XMVectorSetY(headSight(people[1], roleSettings).forward, 0.f));
                const auto eye = head + ahead * 3.f + XMVectorSet(0, .2f, 0, 0);
                camera::aim(store(eye), store(XMVector3Normalize(head - eye)), {0.f, 1.f, 0.f});
            }
            frame();
            check(director::info().who == director::Who::shot, "first person: not asked for, the pack's shot films as ever");
            const int flownBefore = camera::flown, riddenBefore = camera::ridden;
            options.pov = true;
            options.povRole = 0;
            glides(people[1], .5f, "first person: taking the view glides, no frame leaping");
            auto info = director::info();
            check(info.who == director::Who::pov && info.povRole == 0 && info.povDrawn && !info.povWaiting, "first person has the view, through the lead's eyes, by the drawn head");
            check(camera::ridden > riddenBefore && camera::flown == flownBefore, "it rides the head, and the free camera is not flown meanwhile");
            check(actions::viewer == 1 && actions::viewerGear && !actions::viewerHeadToo, "the lead's own headgear is asked out of the picture, their head not");
            check(std::any_of(cameraEvents.begin(), cameraEvents.end(), [](const auto& e) { return e.first == FAPS_EVENT_CAMERA && e.second == FAPS_CAMERA_POV; }),
                  "listeners hear first person take the view");
            // At rest, straight ahead is the way the character faces and up is up: nothing of a rig's own bone axes is in it.
            if (std::string(kind.motion) == "dance.motion") {
                stage::seek(0.);
                frame();
                const auto seen = shownSight();
                const auto left = XMVector3Normalize(XMVectorSetY(joint(people[1], sLThigh) - joint(people[1], sRThigh), 0));
                const float off = degreesBetween(seen.forward, XMVector3Cross(XMVectorSet(0, 1, 0, 0), left));
                if (&c == &cases[0]) std::printf("first person at rest: %.2f degrees from the way the character faces, up %.2f degrees from the world's\n", off,
                                                 degreesBetween(seen.up, XMVectorSet(0, 1, 0, 0)));
                check(off < 3.f && degreesBetween(seen.up, XMVectorSet(0, 1, 0, 0)) < 3.f, "first person: at rest the view faces the way the character does, upright");
            }
            // Through the clip and round its end: the same every frame, the clock going round included.
            exact(people[1], static_cast<int>(kind.length * 60.f) + 40, "the lead");
            // The eye moved in the head: up, forward and to the side, in the head's own axes.
            options.povSettings.eyeUp = 3.f;
            options.povSettings.eyeForward = 5.f;
            options.povSettings.eyeSide = -2.f;
            frame();  // a slider moved moves the eye at once: that frame's step is the slider's, not the head's
            exact(people[1], 40, "the lead, the eye moved");
            options.povSettings.eyeUp = options.povSettings.eyeForward = options.povSettings.eyeSide = 0.f;
            frame();

            // Looking round: the mouse turns the look on the head, and is not the user taking the camera; the keys that fly
            // move nothing.
            controls.lookRight = 200.f;
            controls.forward = 1.f;
            touched = true;
            frame();
            controls = {};
            touched = false;
            const float looked = 200.f * pov::radiansPerPixel;
            check(director::info().who == director::Who::pov && camera::flown == flownBefore, "first person: looking and the flying keys leave it the view, ahead of the pack's shot");
            exact(people[1], 20, "the lead, looking to the right", looked);
            // A scrub is a cut: the head is wherever that moment has it at once, and the look is kept. With the head's
            // turns eased, an eased view would trail the jump for as long as the easing takes.
            options.povSettings.smooth = .3f;
            for (int i = 0; i < 30; ++i) frame();
            stage::seek(kind.length * .15);
            frame();
            {
                const auto seen = shownSight(), wanted = headSight(people[1], roleSettings, looked);
                check(length(seen.eye - wanted.eye) < .001f && degreesBetween(seen.forward, wanted.forward) < .1f && degreesBetween(seen.up, wanted.up) < .1f,
                      "first person: a scrub is a cut that keeps the look, even with the head's turns eased");
            }
            // And so is the clock going round at the pack's end.
            stage::seek(pack.duration() - 3.5f * dt);
            bool wrapped = false, cutAtWrap = false;
            for (int i = 0; i < 8 && !wrapped; ++i) {
                const double before = stage::status().time;
                frame();
                if (stage::status().time < before) {
                    wrapped = true;
                    const auto seen = shownSight(), wanted = headSight(people[1], roleSettings, looked);
                    cutAtWrap = length(seen.eye - wanted.eye) < .001f && degreesBetween(seen.forward, wanted.forward) < .1f && degreesBetween(seen.up, wanted.up) < .1f;
                }
            }
            check(wrapped && cutAtWrap, "first person: the pack starting again is a cut that keeps the look");
            options.povSettings.smooth = 0.f;
            director::recentre();
            frame();
            exact(people[1], 5, "the lead, recentred");

            // Another role's eyes: the partner's, standing elsewhere, turned, lifted and smaller.
            options.povRole = 1;
            glides(people[2], .5f, "first person: changing whose eyes glides, no frame leaping");
            info = director::info();
            check(info.who == director::Who::pov && info.povRole == 1 && actions::viewer == 2, "first person is through the partner's eyes, and it is their headgear now");
            exact(people[2], static_cast<int>(kind.length * 60.f) + 20, "the partner");

            // A level horizon: the eye still rides the head, the horizon is level, and changing to it and back glides.
            options.povSettings.headTracking = false;
            glides(people[2], .35f, "first person: changing to a level horizon glides, no frame leaping");
            {
                float eyeOff = 0.f, tilt = 0.f;
                for (int i = 0; i < 60; ++i) {
                    frame();
                    const auto seen = shownSight();
                    eyeOff = (std::max)(eyeOff, length(seen.eye - headSight(people[2], roleSettings).eye));
                    tilt = (std::max)(tilt, std::abs(XMVectorGetY(XMVector3Cross(seen.up, seen.forward))));
                    check(XMVectorGetY(seen.up) > 0.f, "first person: a level view is the right way up");
                }
                check(eyeOff < .001f, "first person: with a level horizon the eye still rides the head exactly");
                check(tilt < 1e-3f, "first person: and the horizon is level");
            }
            // Back again, the view keeps facing the way the level one did: the look takes up what lay between that and
            // the head's own straight ahead, until it is recentred.
            options.povSettings.headTracking = true;
            glides(people[2], .35f, "first person: changing back to head tracking glides, no frame leaping");
            director::recentre();
            frame();
            exact(people[2], 20, "the partner, head tracking again");

            // Never under the floor: an eye asked a metre down in the head, with a metre's margin, sits on the margin.
            options.povRole = 0;
            for (int i = 0; i < 40; ++i) frame();
            options.povSettings.eyeUp = -100.f;
            options.povSettings.floorMargin = 100.f;
            {
                float under = 0.f, off = 0.f, across = 0.f;
                for (int i = 0; i < 40; ++i) {
                    frame();
                    const auto seen = shownSight(), wanted = headSight(people[1], roleSettings);
                    // Where the head has the eye, or on the margin when that is lower.
                    const float height = (std::max)(XMVectorGetY(wanted.eye), ground + 1.f);
                    under = (std::max)(under, ground + 1.f - XMVectorGetY(seen.eye));
                    off = (std::max)(off, std::abs(XMVectorGetY(seen.eye) - height));
                    across = (std::max)(across, flat(seen.eye - wanted.eye));
                    floorMattered = floorMattered || XMVectorGetY(wanted.eye) < ground + .99f;
                }
                check(under < 1e-4f && off < .001f && across < .001f, "first person: the eye never goes under the floor's margin, and stays over its place in the head");
            }
            options.povSettings.eyeUp = 0.f;
            options.povSettings.floorMargin = 5.f;
            for (int i = 0; i < 3; ++i) frame();

            // The head not drawn (the game has stopped drawing them): the scene's own pose of it stands in, and the
            // change from one to the other is eased, not a jump. Paused, so the two are the same moment's - and the
            // pretend game draws them half a hundredth larger from that same frame on, which the scene cannot know
            // while it cannot read them: so the two heads are some 8 mm apart, as in the game they are whenever the
            // scene's pose is not all of what is drawn. Drawn again (at the size the scene knows), the drawn head is
            // gone back to only once it has come steadily for half a second, and that is no jump either.
            stage::pause();
            for (const int who : {0, 1}) {
                auto& person = people[static_cast<std::uintptr_t>(who + 1)];
                options.povRole = who;
                for (int i = 0; i < 45; ++i) frame();
                check(director::info().povDrawn, "first person: drawn, it rides the drawn head");
                const auto before = shownSight();
                const auto size = person.place.scale;
                person.place.scale = {size[0] + .005f, size[1] + .005f, size[2] + .005f};
                person.alive = false;
                const float apart = length(headSight(person, roleSettings).eye - before.eye);
                frame();
                const auto first = shownSight();
                check(!director::info().povDrawn && director::info().who == director::Who::pov, "first person: not drawn, the scene's own pose of the head stands in");
                check(apart > .005f && length(first.eye - before.eye) < .002f && turnBetween(before, first) < .2f, "first person: and the view does not jump to it");
                for (int i = 0; i < 25; ++i) frame();
                const auto seen = shownSight(), wanted = headSight(person, roleSettings);
                worstFit = (std::max)(worstFit, length(seen.eye - wanted.eye));
                worstFitTurn = (std::max)({worstFitTurn, degreesBetween(seen.forward, wanted.forward), degreesBetween(seen.up, wanted.up)});
                check(length(seen.eye - wanted.eye) < .02f && degreesBetween(seen.forward, wanted.forward) < 2.f && degreesBetween(seen.up, wanted.up) < 2.f,
                      "first person: the scene's own pose puts the eye within 2 cm and 2 degrees of the drawn head");
                check(length(seen.eye - wanted.eye) > .004f, "(first person: and it is the scene's own pose, not the drawn head, that it rides)");
                person.place.scale = size;
                person.alive = true;
                float back = 0.f;
                int after = 0;
                for (int i = 1; i <= 60; ++i) {
                    const auto was = shownSight();
                    frame();
                    back = (std::max)(back, length(shownSight().eye - was.eye));
                    if (!after && director::info().povDrawn) after = i;
                }
                check(after > 25 && after < 40, "first person: drawn again, the drawn head is gone back to after half a second of it, not at its first frame");
                check(back < .002f, "first person: nor does it jump back");
                check(director::info().povDrawn && length(shownSight().eye - headSight(person, roleSettings).eye) < .001f, "first person: drawn again, it is on the drawn head again");
            }
            stage::play();
            options.povRole = 1;
            for (int i = 0; i < 40; ++i) frame();
            exact(people[2], 10, "the partner, drawn again");

            // The viewed role loses its character: the view stays where it is for the user, and first person waits; cast
            // again, it takes the view again.
            {
                // The dance's partner has their head tilted over 20 degrees at 2.3 s of their own clip, a second ahead of the lead's.
                const bool dance = std::string(kind.motion) == "dance.motion";
                if (dance) {
                    stage::seek(1.3);
                    for (int i = 0; i < 3; ++i) frame();
                }
                const auto before = shownSight();
                const float tilt = XMConvertToDegrees(std::asin(std::clamp(std::abs(XMVectorGetY(XMVector3Normalize(XMVector3Cross(before.up, before.forward)))), 0.f, 1.f)));
                if (dance) check(tilt > 10.f, "(first person: the view is tilted with the head when the role empties)");
                const int flown = camera::flown;
                stage::setCast(1, {});
                frame();
                check(stage::roles().size() == 2 && !stage::roles()[1].cast && stage::roles()[0].cast, "first person: a role with nobody in it is told as not cast");
                info = director::info();
                check(info.who == director::Who::user && info.waiting == director::Who::shot && info.povWaiting,
                      "first person: with nobody in the role, the user has the camera, not the shot, and first person waits");
                check(length(shownSight().eye - before.eye) < 1e-4f && turnBetween(before, shownSight()) < .2f, "first person: the view stays where it was");
                check(actions::viewer == 0, "and nobody's headgear is asked for any more");
                float most = 0.f;
                for (int i = 0; i < 40; ++i) {
                    const auto was = shownSight();
                    frame();
                    most = (std::max)(most, turnBetween(was, shownSight()));
                }
                // Level within half a degree (a tilt smaller than that is left to the first frame of flying), the eye where
                // it was, and no frame of the easing turning more than a smooth one would.
                const auto after = shownSight();
                check(camera::flown > flown && most <= 1.5f * tilt / 21.f * 1.25f + .3f && std::abs(XMVectorGetY(XMVector3Cross(after.up, after.forward))) < .011f &&
                          length(after.eye - before.eye) < 1e-4f && degreesBetween(after.forward, before.forward) < .1f,
                      "first person: its tilt eases level where it stands, and then the user flies");
                stage::Cast again;
                again.actor = 2;
                stage::setCast(1, again);
                for (int i = 0; i < 90 && director::info().who != director::Who::pov; ++i) frame();
                check(director::info().who == director::Who::pov, "first person: cast again, it takes the view again");
                for (int i = 0; i < 40; ++i) frame();
                exact(people[2], 10, "the partner, cast again");
            }

            // Switched off: the pack's shot has the view back at once, gliding from the head; and nobody's headgear is held.
            {
                const auto before = shownSight();
                options.pov = false;
                frame();
                info = director::info();
                check(info.who == director::Who::shot && !info.povWaiting && length(shownSight().eye - before.eye) < .01f && turnBetween(before, shownSight()) < .5f,
                      "first person: switched off, the pack's shot has the view back, starting where the head had it");
                check(actions::viewer == 0, "first person: and the viewer has their headgear back");
                float most = 0.f;
                const float far_ = [&] {
                    for (int i = 0; i < 90; ++i) {
                        const auto was = shownSight();
                        frame();
                        most = (std::max)(most, length(shownSight().eye - was.eye));
                    }
                    return length(shownSight().eye - before.eye);
                }();
                check(director::info().who == director::Who::shot && far_ > .05f && most < far_ * .2f, "first person: it glides to the shot, with no jump on the way");
            }
            // With no shot and no MMD camera, back to the view the user had before it, though the hand is still on the mouse.
            {
                const auto had = options;
                options.shots = options.mmd = options.pov = false;
                for (int i = 0; i < 30; ++i) frame();
                const auto mine = shownSight();
                options.pov = true;
                for (int i = 0; i < 60; ++i) frame();
                const auto head = shownSight();
                check(director::info().who == director::Who::pov && length(head.eye - mine.eye) > .05f, "(first person: from the user's own view into the head)");
                options.pov = false;
                frame();
                check(director::info().who == director::Who::user && length(shownSight().eye - head.eye) < .01f && turnBetween(head, shownSight()) < .5f,
                      "first person: switched off with nothing filming, the view starts back from the head");
                for (int i = 0; i < 90; ++i) frame();
                check(length(shownSight().eye - mine.eye) < 1e-3f && degreesBetween(shownSight().forward, mine.forward) < .2f,
                      "first person: and is the user's own again, where they had it");
                options = had;
            }
            options.pov = true;
            for (int i = 0; i < 40; ++i) frame();
            check(actions::viewer == 2, "(first person on again)");
            director::reset();
            check(actions::viewer == 0 && director::info().who == director::Who::game, "first person: the scene letting go gives the viewer their headgear back at once");
            stage::close();
            fakeNow += dt;
            stage::tick();
        }
        std::printf("first person, %s: eye %.3f mm and direction %.4f degrees off the drawn head at worst; a frame moves the eye %.1f mm at most, the head's own %.1f mm; "
                    "from the scene's own pose %.1f mm, %.2f degrees\n",
                    kind.name, worstEye * 1000.f, worstTurn, viewStep * 1000.f, headStep * 1000.f, worstFit * 1000.f, worstFitTurn);
        check(viewStep <= headStep + .002f, "first person: riding a head, the picture never moves further in a frame than the head does");
        check(floorMattered, "(first person: the floor's margin was put to the test)");
    }
    triggers::forgetEvents(heardCamera, nullptr);
    // Never through a child's eyes: a body too small to be an adult's is left out of the scene however it was chosen,
    // and so it is nobody to look through - not offered, and not ridden when asked for all the same.
    if (!kinds.empty()) {
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{101, 20, -51}, {1, 1, 1}, yawed(0.f)}, woman, build(*woman->rig, .55f, .55f, .55f)};
        Pack pack;
        pack.id = "povchild";
        pack.name = "First person";
        pack.roles = {{"Lead"}, {"Small"}};
        Clip lead;
        lead.motion = kinds.front().motion;
        lead.length = kinds.front().length;
        lead.loop = true;
        lead.blendIn = lead.blendOut = 0.f;
        Clip beside = lead;
        beside.role = 1;
        pack.clips = {lead, beside};
        pack.tidy();
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        fakeNow = 10.;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        director::reset();
        director::Options options;
        options.scene = stage::status().serial;
        options.pov = true;
        options.povRole = 1;
        camera::aim({100.f, 21.6f, -47.f}, {0.f, 0.f, -1.f}, {0.f, 1.f, 0.f});
        const int ridden = camera::ridden;
        for (int i = 0; i < 60; ++i) {
            fakeNow += dt;
            stage::tick();
            director::update(dt, {}, false, options);
        }
        const auto roles = stage::roles();
        check(people[1].pose != nullptr && !people[2].pose, "(a child-sized body beside an adult: the adult plays, the child is never posed)");
        check(roles.size() == 2 && roles[0].cast && !roles[1].cast, "first person: a child is nobody to look through, so their role is not offered");
        check(director::info().who != director::Who::pov && director::info().povWaiting && camera::ridden == ridden && actions::viewer == 0,
              "first person: asked for through a child's eyes all the same, it never takes the view");
        director::reset();
        stage::close();
        fakeNow += dt;
        stage::tick();
    }
    std::filesystem::remove_all(folder, ignored);
}

// ---- First person, in the game's order ------------------------------------------------------------------------------
// The checks above run a frame as: the scene poses everyone, and the director then puts the view from a head "drawn"
// that very instant. The game does not go so. One of its frames poses everyone (stage::tick), then draws them, and only
// in drawing them is a joint that was asked for recorded (game/pose.cpp); the director puts the view at a Present, from
// the newest recording there is; and the frame after is the first drawn from that view. So the first ask of a head
// has nothing drawn to go by, a scrub from the Play window is seen by the director a frame or two before the head it
// moved, and a head the game stops drawing stays as last recorded. Here the same stage, director and core run in that
// order - the Present after a frame is drawn, and also between its posing and its drawing, as the game's two threads
// may have it.
namespace {
struct AsGame {
    director::Options options;
    camera::Controls controls;
    float dt = 1.f / 60.f;
    bool presentBeforeDrawing = false;
    // What the player sees in a frame: the view as it stood when the frame began, with everyone as the frame draws them.
    Sight seen;
    void frame() {
        const auto put = shownSight();
        ++gameFrames;
        fakeNow += dt;
        stage::tick();
        if (presentBeforeDrawing) director::update(dt, controls, false, options);
        gameDraws();
        seen = put;
        if (!presentBeforeDrawing) director::update(dt, controls, false, options);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) frame();
    }
};
// The way a view or a head faces round the world's up, degrees.
float headingOf(FXMVECTOR forward) { return XMConvertToDegrees(std::atan2(-XMVectorGetX(forward), -XMVectorGetZ(forward))); }
float headingBetween(FXMVECTOR a, FXMVECTOR b) {
    const float by = std::fmod(headingOf(a) - headingOf(b) + 540.f, 360.f) - 180.f;
    return std::abs(by);
}
}

void firstPersonAsGame(const std::shared_ptr<const Binding>& man) {
    using namespace vmdtest;
    const auto folder = std::filesystem::temp_directory_path() / (L"faps-pov-game-order-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);
    const V3 zero{};
    const auto identity = std::array<float, 4>{0, 0, 0, 1};
    // The dance of the checks above, and two that stand still with the head turned 40 degrees one way and 35 the other:
    // the two stages of a pack.
    const auto motion = [&](const wchar_t* file, const char* name, const Vmd& dance) {
        write(folder / file, dance.bytes());
        const auto made = importMotion(folder / file);
        return made.motions.size() == 1 && writeMotion(folder / L"motions" / name, *made.motions[0]);
    };
    const auto still = [&](float yaw) {
        Vmd dance;
        for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
            dance.bones.push_back({bone, 0, zero, identity});
            dance.bones.push_back({bone, 90, zero, identity});
        }
        dance.bones.push_back({L"頭", 0, zero, axisTurn(0, 1, 0, yaw)});
        dance.bones.push_back({L"頭", 90, zero, axisTurn(0, 1, 0, yaw)});
        return dance;
    };
    Vmd dance;
    for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
        dance.bones.push_back({bone, 0, zero, identity});
        dance.bones.push_back({bone, 90, {3, 0, 0}, identity});
    }
    dance.bones.push_back({L"上半身", 0, zero, identity});
    dance.bones.push_back({L"上半身", 45, zero, axisTurn(1, 0, 0, -25)});
    dance.bones.push_back({L"上半身", 90, zero, axisTurn(0, 0, 1, 12)});
    dance.bones.push_back({L"頭", 0, zero, identity});
    dance.bones.push_back({L"頭", 20, zero, axisTurn(0, 1, 0, 40)});
    dance.bones.push_back({L"頭", 45, zero, axisTurn(1, 0, 0, 30)});
    dance.bones.push_back({L"頭", 70, zero, axisTurn(0, 0, 1, -25)});
    dance.bones.push_back({L"頭", 90, zero, axisTurn(0, 1, 0, -35)});
    const bool made = motion(L"dance.vmd", "dance.motion", dance) && motion(L"a.vmd", "a.motion", still(40.f)) && motion(L"b.vmd", "b.motion", still(-35.f));
    check(made, "first person in the game's order: its dances import");
    if (!made) return;
    float walkLength = 0.f;
    {
        const auto file = importMotion(L"tests\\samples\\walk.glb");
        if (!file.motions.empty() && writeMotion(folder / L"motions" / L"walk.motion", *file.motions[0])) walkLength = std::clamp(file.motions[0]->duration(), .5f, 3.f);
        check(walkLength > 0.f, "first person in the game's order: the glTF walk imports");
    }

    const auto open = [&](const Pack& pack) {
        people.clear();
        clearProbes();
        gameMisreads = {};
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        fakeNow = 10.;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        for (int i = 0; i < 8; ++i) {
            ++gameFrames;
            fakeNow += 1. / 60.;
            stage::tick();
            gameDraws();
        }
        director::reset();
        camera::aim({100.f, 21.6f, -47.f}, {0.f, 0.f, -1.f}, {0.f, 1.f, 0.f});
    };
    const auto shut = [&] {
        director::reset();
        stage::close();
        fakeNow += 1. / 60.;
        stage::tick();
    };
    const auto one = [&](const char* name, float length) {
        Pack pack;
        pack.id = "povgame";
        pack.name = "First person, the game's order";
        pack.roles = {{"Lead"}};
        Clip lead;
        lead.motion = name;
        lead.name = "Lead";
        lead.length = length;
        lead.loop = true;
        lead.blendIn = lead.blendOut = 0.f;
        pack.clips = {lead};
        pack.ending = Pack::Ending::loop;
        pack.tidy();
        return pack;
    };
    const auto begin = [&](AsGame& g, bool presentBeforeDrawing) {
        g.presentBeforeDrawing = presentBeforeDrawing;
        g.options.scene = stage::status().serial;
        g.options.povSettings.turnWithHead = true;
    };
    gameOrder = true;

    // Riding a moving head. The view is put from the newest drawn head and seen a frame later, so in the picture the eye
    // is where the head was drawn a frame before - two, with the Present before the frame's own drawing - and trails
    // the head by what it has moved since: exactly that, and not at all once the head stands still.
    for (const auto& [name, file, clipLength] : {std::tuple<const char*, const char*, float>{"an MMD dance", "dance.motion", 3.f}, {"a glTF animation", "walk.motion", walkLength}}) {
        if (clipLength <= 0.f) continue;
        for (const bool early : {false, true}) {
            open(one(file, clipLength));
            AsGame g;
            begin(g, early);
            g.options.pov = true;
            g.frames(60);
            check(director::info().who == director::Who::pov && director::info().povDrawn, "first person in the game's order: it rides the drawn head");
            float trails = 0.f, behind = 0.f, headMost = 0.f;
            const std::size_t frames = early ? 2 : 1;
            std::vector<XMVECTOR> heads{headSight(people[1], g.options.povSettings).eye};  // the eye point as drawn, frame by frame
            const int count = static_cast<int>(clipLength * 60.f) - 75;  // short of the clip's end, where the pack starts again
            for (int i = 0; i < count; ++i) {
                g.frame();
                heads.push_back(headSight(people[1], g.options.povSettings).eye);
                headMost = (std::max)(headMost, length(heads.back() - heads[heads.size() - 2]));
                if (heads.size() <= frames) continue;
                trails = (std::max)(trails, length(g.seen.eye - heads.back()));
                behind = (std::max)(behind, length(g.seen.eye - heads[heads.size() - 1 - frames]));
            }
            std::printf("first person in the game's order, %s, the view put %s: in the picture the eye trails the head by %.1f mm at worst; the head moves %.1f mm a frame at most\n",
                        name, early ? "between a frame's posing and its drawing" : "after a frame is drawn", trails * 1000.f, headMost * 1000.f);
            check(behind < .001f, early ? "first person in the game's order: put before a frame's drawing, the eye is in the head as drawn two frames before, to the millimetre"
                                        : "first person in the game's order: put after a frame's drawing, the eye is in the head as drawn the frame before, to the millimetre");
            // Paused, the head stands still, and the eye is in it to the millimetre.
            stage::pause();
            g.frames(6);
            const auto head = headSight(people[1], g.options.povSettings);
            const bool exact = length(g.seen.eye - head.eye) < .001f && degreesBetween(g.seen.forward, head.forward) < .1f && degreesBetween(g.seen.up, head.up) < .1f;
            if (!exact) std::printf("  %s, paused: eye %.2f mm, direction %.3f degrees off the drawn head\n", name, length(g.seen.eye - head.eye) * 1000.f,
                                    (std::max)(degreesBetween(g.seen.forward, head.forward), degreesBetween(g.seen.up, head.up)));
            check(exact, "first person in the game's order: on a head that stands still the view is exact");
            shut();
        }
    }

    // Taking the view while the scene's own pose of the head is not what is drawn: a tenth of a second after Next
    // stage, in the blend from one stage's pose to the next. The first ask has nothing drawn to go by, so the first view
    // is from the scene's own pose, 75 degrees from the head on screen at that moment; the drawn head comes a frame
    // later. The view must end looking the way the head does, in both modes, not turned away by what lay between.
    for (const bool tracking : {true, false}) {
        for (const bool early : {false, true}) {
            Pack stages;
            stages.id = "povstages";
            stages.name = "Stages";
            stages.roles = {{"Lead"}};
            Clip front;
            front.motion = "a.motion";
            front.length = 2;
            front.loop = true;
            front.blendIn = front.blendOut = 0.f;
            Clip behind = front;
            behind.motion = "b.motion";
            behind.start = 2;
            stages.clips = {front, behind};
            Section first;
            first.name = "One";
            first.start = 0;
            first.end = 2;
            first.mode = Section::Mode::loop;
            first.finish = false;
            Section second = first;
            second.name = "Two";
            second.start = 2;
            second.end = 4;
            stages.sections = {first, second};
            stages.tidy();
            open(stages);
            AsGame g;
            begin(g, early);
            g.options.povSettings.headTracking = tracking;
            g.frames(30);
            const auto stageOne = headSight(people[1], g.options.povSettings);
            stage::trigger();
            g.frames(6);
            const auto midBlend = headSight(people[1], g.options.povSettings);
            g.options.pov = true;  // the Camera key
            g.frame();
            check(director::info().who == director::Who::pov && !director::info().povDrawn, "(first person in the game's order: the first ask of a head has nothing drawn to go by)");
            g.frames(119);
            const auto head = headSight(people[1], g.options.povSettings);
            const float turned = turnBetween(stageOne, head), blending = turnBetween(midBlend, head);
            const float off = tracking ? (std::max)(degreesBetween(g.seen.forward, head.forward), degreesBetween(g.seen.up, head.up)) : headingBetween(g.seen.forward, head.forward);
            if (off >= .5f) std::printf("  taking the view mid-blend (%s, the view put %s): %.1f degrees from the way the head faces\n", tracking ? "head tracking" : "level horizon",
                                        early ? "before drawing" : "after drawing", off);
            check(turned > 60.f && blending > 20.f, "(first person in the game's order: the head was mid-blend, far from the pose it was going to)");
            check(director::info().who == director::Who::pov && director::info().povDrawn && off < .5f,
                  "first person in the game's order: taken mid-blend with nothing drawn yet, the view ends looking the way the head does");
            shut();
        }
    }

    // A scrub from the Play window, with the head's turns eased: the window seeks and the director runs in one and the
    // same Present, a frame or two before the head that moved is drawn. It is a cut all the same: the view is on the
    // new head as soon as that is drawn, not easing after it; and a level look is kept where it was, not carried round.
    for (const bool tracking : {true, false}) {
        for (const bool early : {false, true}) {
            open(one("dance.motion", 3.f));
            AsGame g;
            begin(g, early);
            g.options.pov = true;
            g.options.povSettings.headTracking = tracking;
            g.options.povSettings.smooth = .3f;
            stage::seek(20. / 30.);
            stage::pause();
            g.frames(120);
            const auto before = headSight(people[1], g.options.povSettings);
            const auto lookBefore = g.seen;
            check(tracking ? turnBetween(g.seen, before) < .1f : headingBetween(g.seen.forward, before.forward) < .1f, "(first person in the game's order: on the head before the scrub)");
            // In the Present of the frame just shown: the slider's seek, then the director.
            stage::seek(88. / 30.);
            director::update(g.dt, g.controls, false, g.options);
            float worst = 0.f, jump = 0.f;
            for (int i = 1; i <= 40; ++i) {
                g.frame();
                const auto head = headSight(people[1], g.options.povSettings);
                if (i == 1) jump = turnBetween(before, head);
                // The first picture after the scrub was put before the head moved, and with the Present before the drawing
                // so was the second: from then on the view is the new head's.
                if (i < (early ? 3 : 2)) continue;
                worst = (std::max)(worst, tracking ? turnBetween(g.seen, head) : headingBetween(g.seen.forward, lookBefore.forward));
            }
            if (worst >= .1f) std::printf("  a scrub (%s, the view put %s): the head turned %.1f degrees, the view was %.1f degrees off after\n", tracking ? "head tracking" : "level horizon",
                                          early ? "before drawing" : "after drawing", jump, worst);
            check(jump > 60.f, "(first person in the game's order: the scrub turned the head far)");
            check(worst < .1f, tracking ? "first person in the game's order: a scrub from the Play window is a cut, not a turn eased after"
                                        : "first person in the game's order: a scrub from the Play window keeps a level look where it was");
            shut();
        }
    }

    // The game stops drawing the viewer while the scene plays on: the head last recorded is let go of within a few
    // frames, the scene's own pose stands in, and the view goes on with the scene. Drawn again, the drawn head is not
    // gone back to at the first frame of it - a head drawn only now and then would have the view going to and fro -
    // but once it has come steadily for half a second.
    if (walkLength > 0.f) {
        open(one("walk.motion", walkLength));
        AsGame g;
        begin(g, false);
        g.options.pov = true;
        g.frames(60);
        check(director::info().povDrawn, "(first person in the game's order: on the drawn head before the game stops drawing them)");
        // How far the picture moves in a frame, beside how far the head itself does: going from one source to the
        // other glides, and the two are a frame of the head's motion apart here, as the drawn head trails the pose.
        float leapt = 0.f, headMost = 0.f;
        auto shownBefore = g.seen;
        auto headBefore = headSight(people[1], g.options.povSettings).eye;
        const auto step = [&] {
            g.frame();
            const auto head = headSight(people[1], g.options.povSettings).eye;
            headMost = (std::max)(headMost, length(head - headBefore));
            leapt = (std::max)(leapt, length(g.seen.eye - shownBefore.eye));
            shownBefore = g.seen;
            headBefore = head;
        };
        people[1].drawn = false;
        int let = 0;
        for (int i = 1; i <= 30 && !let; ++i) {
            step();
            if (!director::info().povDrawn) let = i;
        }
        std::printf("first person in the game's order: a head no longer drawn is let go of after %d frames\n", let);
        check(let >= 3 && let <= 9, "first person in the game's order: a head the game stops drawing is let go of within a few frames, and not at the first one missed");
        for (int i = 0; i < 30; ++i) step();
        {
            const auto head = headSight(people[1], g.options.povSettings);
            check(director::info().who == director::Who::pov && !director::info().povDrawn && length(g.seen.eye - head.eye) < .04f,
                  "first person in the game's order: the scene's own pose stands in, and the view goes on with the scene");
        }
        people[1].drawn = true;
        for (int i = 0; i < 12; ++i) step();
        check(!director::info().povDrawn, "first person in the game's order: drawn again, the drawn head is not gone back to at once");
        for (int i = 0; i < 48; ++i) step();
        check(director::info().povDrawn, "first person in the game's order: drawn steadily for half a second, it is ridden again");
        // Drawn one frame in eight from here: it never comes steadily, so the view stays with the scene's own pose
        // rather than going to and fro between the two.
        int changes = 0;
        bool was = director::info().povDrawn;
        for (int i = 0; i < 240; ++i) {
            people[1].drawn = i % 8 == 0;
            step();
            if (director::info().povDrawn != was) ++changes;
            was = director::info().povDrawn;
        }
        check(changes == 1 && !was, "first person in the game's order: a head drawn only now and then is left for the scene's own pose, once");
        if (leapt > 2.f * headMost + .002f) std::printf("  between the drawn head and the scene's own pose a frame moved the picture %.1f mm; the head's own most %.1f mm\n", leapt * 1000.f, headMost * 1000.f);
        check(leapt <= 2.f * headMost + .002f, "first person in the game's order: going between the drawn head and the scene's own pose, no frame leaps");
        // Not looked through for a second, and not drawn meanwhile, then looked through again: what was recorded of
        // their head is from a second ago, wherever it was then, and is not ridden for even a frame.
        people[1].drawn = false;
        g.options.pov = false;
        g.frames(60);
        g.options.pov = true;
        bool rode = false;
        for (int i = 0; i < 30; ++i) {
            g.frame();
            rode = rode || director::info().povDrawn;
        }
        check(director::info().who == director::Who::pov && !rode, "first person in the game's order: looked through again after a while, an old recording of the head is not ridden");
        people[1].drawn = true;
        shut();
    }

    // A drawn head that reads far from where the scene has that head (the game's memory read wrongly) is never ridden:
    // the camera would be wherever it says.
    {
        open(one("dance.motion", 3.f));
        AsGame g;
        begin(g, false);
        g.options.pov = true;
        g.frames(60);
        check(director::info().povDrawn, "(first person in the game's order: on the drawn head before it reads wrongly)");
        gameMisreads = {40.f, 0.f, 25.f};
        float furthest = 0.f;
        for (int i = 0; i < 60; ++i) {
            g.frame();
            furthest = (std::max)(furthest, length(g.seen.eye - headSight(people[1], g.options.povSettings).eye));
        }
        check(director::info().who == director::Who::pov && !director::info().povDrawn && furthest < .25f,
              "first person in the game's order: a drawn head that reads far from the scene's own is not ridden");
        gameMisreads = {};
        shut();
    }
    gameOrder = false;
    clearProbes();
    std::filesystem::remove_all(folder, ignored);
}

// ---- The MMD camera with the player's correction off: bit for bit what it filmed before there was one ----------------
namespace {
// Every view the MMD camera gives in wmain's first scenes with the correction off - each of the three builds, then the
// dancer whose dance ends before the camera does - as the code gave it on 2026-12-23, before the correction was
// written: whether there was a view, and the eye, the direction and up as the bits of their floats, in the order the
// scenes ask for them. They are that code's with this compiler and this machine's maths library. FAPS_TAKE_PINS=1
// prints the table afresh instead of checking it: for when something the views are built on (the importer, the
// fitting) is changed on purpose, and never for a change to how the camera is laid. Done once so far, the same day, for
// scene 1's: the woman's standing legs no longer bend at the knee (core/fit.cpp, toe_), so she and the camera over her
// stand 13 mm lower. No other view moved, and with that one line put back these are the first ones to the bit.
struct PinnedView {
    int scene, call;
    bool have;
    std::uint32_t bits[9];
};
const PinnedView pinnedViews[]{
    {0, 0, true, {0x42C80000, 0x41AD44E4, 0xC24CFDB9, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 1, true, {0x42C8274E, 0x41AD44E4, 0xC24CFDB9, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 2, true, {0x42C84E9C, 0x41AD44E4, 0xC24CFDB9, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 3, true, {0x42C880EB, 0x41AD0F34, 0xC24D8C62, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 4, true, {0x42C89D38, 0x41ACA6FF, 0xC24DFB34, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 5, true, {0x42C8502E, 0x41A7D475, 0xC258AE2E, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 6, true, {0x42CE19CC, 0x41A7D477, 0xC254230D, 0xBF300D12, 0x00000000, 0x3F39DAD7, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 7, true, {0x42D0C838, 0x41A7D478, 0xC2481946, 0xBF800000, 0x00000000, 0x33A22169, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 8, true, {0x42C87F59, 0x41A06666, 0xC24C95BA, 0x00000000, 0x3F76ABC0, 0x3E88F59D, 0x00000000, 0x3E88F59D, 0xBF76ABC0}},
    {0, 9, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {0, 10, true, {0x42C84E9C, 0x41AD44E4, 0xC24CFDB9, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 11, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {0, 12, true, {0x42C846BF, 0x41AD44E4, 0xC24CFDB9, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 13, true, {0x42C89236, 0x41ACCE17, 0xC24DCFA5, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
    {0, 14, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {1, 0, true, {0x4300B124, 0x41D6EC41, 0xC28ACD7F, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 1, true, {0x4300A7B8, 0x41D6EC41, 0xC28AF6AE, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 2, true, {0x43009E4B, 0x41D6EC41, 0xC28B1FDD, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 3, true, {0x43006E44, 0x41D6B489, 0xC28B33A8, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 4, true, {0x43004B2F, 0x41D6442C, 0xC28B3768, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 5, true, {0x42FB0E57, 0x41D0F3E4, 0xC2884DBA, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 6, true, {0x42FAA938, 0x41D0F3E6, 0xC28F7502, 0x3F7242AC, 0x00000000, 0x3EA57AD0, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 7, true, {0x42FFAE93, 0x41D0F3E8, 0xC295271E, 0x3ED51137, 0x00000000, 0x3F68C7B7, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 8, true, {0x4300A7A0, 0x41C86666, 0xC28B662B, 0x3E7912E0, 0x3F76ABC0, 0xBDE3FB20, 0xBF604C17, 0x3E88F59D, 0x3ECD4D79}},
    {1, 9, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {1, 10, true, {0x43009E4B, 0x41D6EC41, 0xC28B1FDD, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 11, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {1, 12, true, {0x4300A02E, 0x41D6EC41, 0xC28B17A0, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 13, true, {0x430058F6, 0x41D66E5B, 0xC28B3612, 0x3F68C7B7, 0x00000000, 0xBED51133, 0x00000000, 0x3F800000, 0x00000000}},
    {1, 14, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {2, 0, true, {0x42B1E7D2, 0x41ABC374, 0xC129C9CF, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 1, true, {0x42B1F9DF, 0x41ABC374, 0xC128E8E8, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 2, true, {0x42B20BEC, 0x41ABC374, 0xC1280801, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 3, true, {0x42B25A4F, 0x41AB8FF6, 0xC128041B, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 4, true, {0x42B291E1, 0x41AB2E37, 0xC1283CDE, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 5, true, {0x42B616C1, 0x41A6B53A, 0xC13CBEF5, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 6, true, {0x42B71F3A, 0x41A6B53B, 0xC1134866, 0xBF7B8323, 0x00000000, 0xBE3EE571, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 7, true, {0x42B40C59, 0x41A6B53C, 0xC0DBA6CB, 0xBF0A5142, 0x00000000, 0xBF576AA4, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 8, true, {0x42B1DD7B, 0x41A06666, 0xC1258F97, 0xBE667EAA, 0x3F76ABC0, 0x3E13FFBE, 0x3F4F9100, 0x3E88F59D, 0xBF0546E0}},
    {2, 9, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {2, 10, true, {0x42B20BEC, 0x41ABC374, 0xC1280801, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 11, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {2, 12, true, {0x42B20850, 0x41ABC374, 0xC12834FC, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 13, true, {0x42B27C1B, 0x41AB52D4, 0xC12825F4, 0xBF576AA5, 0x00000000, 0x3F0A5140, 0x00000000, 0x3F800000, 0x00000000}},
    {2, 14, false, {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000}},
    {3, 0, true, {0x42CC4081, 0x41A7D476, 0xC256BFB2, 0xBEEFD33A, 0x00000000, 0x3F622DD9, 0x00000000, 0x3F800000, 0x00000000}},
    {3, 1, true, {0x42C87760, 0x41AD0A1B, 0xC24D3935, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x3F800000, 0x00000000}},
};
int pinScene = -1, pinCall = 0, pinsChecked = 0;
const bool takePins = std::getenv("FAPS_TAKE_PINS") != nullptr;
std::array<std::uint32_t, 9> viewBits(const stage::CameraView& view) {
    std::array<std::uint32_t, 9> bits{};
    std::memcpy(bits.data(), view.eye.data(), 12);
    std::memcpy(bits.data() + 3, view.forward.data(), 12);
    std::memcpy(bits.data() + 6, view.up.data(), 12);
    return bits;
}
bool sameBits(const stage::CameraView& a, const stage::CameraView& b) { return viewBits(a) == viewBits(b); }
void pinBegin(int scene) {
    pinScene = scene;
    pinCall = 0;
}
void pinView(bool have, const stage::CameraView& view) {
    const auto bits = viewBits(view);
    const int call = pinCall++;
    if (takePins) {
        std::printf("    {%d, %d, %s, {", pinScene, call, have ? "true" : "false");
        for (std::size_t i = 0; i < bits.size(); ++i) std::printf("%s0x%08X", i ? ", " : "", bits[i]);
        std::printf("}},\n");
        return;
    }
    for (const auto& pin : pinnedViews) {
        if (pin.scene != pinScene || pin.call != call) continue;
        ++pinsChecked;
        const bool same = pin.have == have && std::equal(bits.begin(), bits.end(), pin.bits);
        if (!same) {
            // How far off, in steps of the float: one or two say the maths library rounds otherwise here; more, the camera.
            long long furthest = 0;
            for (std::size_t i = 0; i < bits.size(); ++i)
                furthest = (std::max)(furthest, std::llabs(static_cast<long long>(bits[i]) - static_cast<long long>(pin.bits[i])));
            std::printf("scene %d, view %d: %s; furthest float %lld steps from its pin\n", pinScene, call,
                        pin.have == have ? "a view as pinned" : have ? "a view where none was pinned" : "no view where one was pinned", furthest);
        }
        check(same, "with the correction off the MMD camera films bit for bit as it did before there was one");
        return;
    }
    check(false, "an MMD camera view of these scenes has no pin");
}
}

int wmain(int argc, wchar_t** argv) {
    using namespace vmdtest;
    if (argc < 2) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) {
        return path == "character/model/1_pc/2_phw/phw_01.pab" || path == "character/model/1_pc/1_phm/phm_01.pab";
    });
    std::map<std::string, std::shared_ptr<const Binding>> bindings;
    for (const auto& [path, entry] : index) {
        std::string error;
        bindings[path] = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
    }
    const auto woman = bindings["character/model/1_pc/2_phw/phw_01.pab"], man = bindings["character/model/1_pc/1_phm/phm_01.pab"];
    check(woman && man, "the game's skeletons read");
    if (!woman || !man) return 1;
    stage::setClockForTests(&fakeClock);
    // An MMD camera's automatic correction is worked out in the game's frames, a little in each. Here a frame may take
    // all of it at once, so a check knows which tick it was done in; the checks of its pace, further down, say otherwise.

    // The dance: a slide to the dancer's left over four seconds, the feet going with it, bowing from the second second.
    const V3 zero{};
    const auto identity = std::array<float, 4>{0, 0, 0, 1};
    Vmd dance;
    for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
        dance.bones.push_back({bone, 0, zero, identity});
        dance.bones.push_back({bone, 120, {4, 0, 0}, identity});
    }
    dance.bones.push_back({L"上半身", 0, zero, identity});
    dance.bones.push_back({L"上半身", 60, zero, identity});
    dance.bones.push_back({L"上半身", 100, zero, axisTurn(1, 0, 0, -25)});
    dance.bones.push_back({L"上半身", 120, zero, axisTurn(1, 0, 0, -25)});

    // Where the dancer's head and hips are in MMD's space, frame by frame, as a camera author aims at them.
    const auto source = readMmd(dance.bytes(), false);
    const auto sourceRest = mmdRest(source);
    const auto sourceAt = [&](float frame, bool head) {
        MmdPose pose;
        poseMmd(source, sourceRest, frame, pose);
        if (head) return pose.place[static_cast<std::size_t>(MmdJoint::head)];
        const auto& l = pose.place[static_cast<std::size_t>(MmdJoint::leftHip)];
        const auto& r = pose.place[static_cast<std::size_t>(MmdJoint::rightHip)];
        return V3{(l[0] + r[0]) * .5f, (l[1] + r[1]) * .5f, (l[2] + r[2]) * .5f};
    };
    constexpr float halfTurn = 1.5707963f;
    Vmd camera;
    camera.shots = {{0, -12, sourceAt(0, true), zero, 30},         // close-up, from in front
                    {50, -12, sourceAt(50, true), zero, 30},
                    {51, -45, sourceAt(51, false), zero, 30},      // cut: the whole body
                    {80, -45, sourceAt(80, false), {0, halfTurn, 0}, 30},  // swung round to their left
                    {81, -45, sourceAt(81, false), {1.3f, 0, 0}, 30},      // cut: from far below the ground
                    {82, -12, sourceAt(82, true), zero, 30},       // cut: close on the bowing face
                    {100, -12, sourceAt(100, true), zero, 30}};

    const auto folder = std::filesystem::temp_directory_path() / (L"faps-mmd-stage-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);
    std::filesystem::create_directories(folder / L"cameras", ignored);
    write(folder / L"dance.vmd", dance.bytes());
    write(folder / L"cameras" / L"cam.vmd", camera.bytes());
    const auto file = importMotion(folder / L"dance.vmd");
    check(file.motions.size() == 1, "the dance imports");
    if (file.motions.empty()) return 1;
    writeMotion(folder / L"motions" / L"dance.motion", *file.motions[0]);

    Pack pack;
    pack.id = "mmdstage";
    pack.name = "MMD camera";
    pack.roles = {{"Dancer"}};
    Clip clip;
    clip.motion = "dance.motion";
    clip.name = "Dance";
    clip.length = 4.f;
    clip.blendIn = clip.blendOut = 0.f;
    pack.clips.push_back(clip);
    pack.cameras.push_back({"cam.vmd", "Camera", 0, 0.f, 3.5f, 0.f, 1.f});
    // Placed shots: one fixed in front of the dancer, one that follows their face from two metres, one far too close.
    {
        Shot front;
        front.name = "Front";
        front.eye = {-1, "head", 0.f, 1.6f, -3.f};
        front.target = {0, "head", 0.f, 0.f, 0.f};
        front.length = 4.f;
        front.lag = 0.f;
        Shot follow = front;
        follow.name = "Follow";
        follow.cue = true;
        follow.eye = {0, "head", 0.f, .2f, -2.f};
        Shot close = follow;
        close.name = "Too close";
        close.eye = {0, "head", 0.f, 0.f, -.3f};
        pack.shots = {front, follow, close};
    }
    // The sword on the back drawn to the right hand, for the dance's first three seconds.
    {
        Attachment drawn;
        drawn.object = "back_r";
        drawn.to = "r_grip";
        drawn.start = 0.f;
        drawn.length = 3.f;
        drawn.blendIn = drawn.blendOut = 0.f;
        drawn.physics = false;  // fixed: the game's item hanging there is drawn exactly where the socket goes
        // Then drawn again, and a second block of it moving it 10 cm along the grip, coming in over 0.4 s: half way in,
        // it is 5 cm along, carried on from the first rather than from the back.
        Attachment again = drawn;
        again.physics = true;
        again.start = 3.2f;
        again.length = 1.5f;
        Attachment along = again;
        along.start = 3.4f;
        along.length = 1.f;
        along.blendIn = .4f;
        along.z = .1f;
        pack.attachments = {drawn, along, again};
        // A fade to black from half a second, and the focus on the first character's head throughout.
        Effect fade;
        fade.start = .5f;
        fade.length = 2.f;
        Effect focus;
        focus.kind = "focus";
        focus.amount = 2.f;
        focus.length = 5.f;
        focus.fadeIn = focus.fadeOut = 0.f;
        pack.effects = {fade, focus};
    }
    pack.tidy();
    check(pack.cameras.size() == 1, "the pack keeps its camera");

    struct Case { std::shared_ptr<const Binding> binding; float legs, arms, trunk; Vec3 at; float yaw; };
    const Case cases[]{{man, 1, 1, 1, {0, 0, 0}, 0.f}, {woman, 1.15f, .9f, 1.1f, {30, 5, -20}, 2.f}, {man, .85f, 1.1f, .9f, {-12, 0, 40}, -1.f}};
    float worstFace = 0.f, worstHips = 0.f, worstDistance = 0.f;
    // With the player's correction on (below, in each case): views given an offset, and how many of them moved straight
    // up by it; and the furthest Auto moved an eye of this dance, which has nothing to correct.
    int offsetViews = 0, offsetStraight = 0;
    float autoMoved = 0.f, autoFace = 0.f, autoHips = 0.f;
    for (const auto& c : cases) {
        people.clear();
        people[1] = {{{100 + c.at[0], 20 + c.at[1], -50 + c.at[2]}, {1, 1, 1}, yawed(c.yaw)}, c.binding,
                     build(*c.binding->rig, c.legs, c.arms, c.trunk)};
        // A pretend item hanging 12 cm off the back socket and turned 40 degrees against it, as the game would draw a
        // sword there: wherever the socket is drawn.
        const int backSocket = c.binding->rig->find("Bip_Weapon_R_Attach_In");
        objects::pretendItems.clear();
        objects::pretendHangs.clear();
        objects::pretendPins.clear();
        const auto itemOff = XMVectorSet(.05f, -.1f, .04f, 0.f);
        const auto itemTurn = XMQuaternionRotationRollPitchYaw(.7f, .2f, -.3f);
        if (backSocket >= 0) {
            objects::PretendHang hang;
            hang.sync = 0x77;
            hang.actor = 1;
            hang.bone = backSocket;
            XMStoreFloat3(&hang.place, itemOff);
            XMStoreFloat4(&hang.turn, itemTurn);
            objects::pretendHangs.push_back(hang);
        }
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        fakeNow = 10.;
        stage::correctCamera({});
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        pinBegin(static_cast<int>(&c - cases));
        stage::play();
        for (int i = 0; i < 6; ++i) {
            fakeNow += 1. / 60.;
            stage::tick();
        }
        stage::pause();
        check(people[1].pose != nullptr, "the dancer is posed");
        if (!people[1].pose) break;
        const float ground = 20.f + c.at[1];
        const auto& me = people[1];
        // The same moment with the player's correction on, three ways, then off again. Nothing is ticked between the
        // views of one moment, so the scene is as it was for each of them and the view with it off can be asked for
        // again at the end. `withAuto`: the automatic view of each frame, for the framing checks below.
        std::map<float, stage::CameraView> withAuto;
        const auto corrected = [&](float frame, bool have, const stage::CameraView& off) {
            stage::CameraCorrection correction;
            correction.on = true;
            correction.automatic = false;
            stage::correctCamera(correction);
            stage::CameraView plain;
            const bool havePlain = stage::cameraView(30.f, plain);
            check(havePlain == have && (!have || sameBits(plain, off)), "on, with Auto unticked and no offset, the camera films to the bit as with it off");
            // Off, with an offset still kept and Auto still ticked - which is what the windows tell the stage whenever
            // the switch is unticked with an offset set: the camera films to the bit as with nothing kept.
            {
                stage::CameraCorrection offKept;
                offKept.offset = .3f;
                stage::correctCamera(offKept);
                stage::CameraView kept;
                const bool haveKept = stage::cameraView(30.f, kept);
                check(haveKept == have && (!have || sameBits(kept, off)), "switched off with an offset still kept, the camera films to the bit as with none");
                offKept.automatic = false;
                offKept.offset = -.6f;
                stage::correctCamera(offKept);
                check(stage::cameraView(30.f, kept) == have && (!have || sameBits(kept, off)), "and so it does with Auto unticked and the offset at its lowest");
                stage::correctCamera(correction);
            }
            // The player's offset alone, 10 cm up: by height only.
            correction.offset = .1f;
            stage::correctCamera(correction);
            stage::CameraView raised;
            const bool haveRaised = stage::cameraView(30.f, raised);
            check(haveRaised == have, "an offset neither gives nor takes away a view");
            if (have && haveRaised) {
                check(raised.forward == off.forward && raised.up == off.up, "the offset turns nothing: direction and up are the same to the bit");
                check(raised.target[0] == off.target[0] && raised.target[2] == off.target[2] && std::abs(raised.target[1] - off.target[1] - .1f) < 2e-5f,
                      "what the camera looks at goes straight up by the offset");
                const bool straight = raised.eye[0] == off.eye[0] && raised.eye[2] == off.eye[2] && std::abs(raised.eye[1] - off.eye[1] - .1f) < 2e-5f;
                ++offsetViews;
                offsetStraight += straight;
                // Where the eye was already being backed away from a head, or stopped at the ground, it still is: it
                // then stands elsewhere along the same view, or at the ground.
                const auto away = v(raised.eye) - (v(off.eye) + XMVectorSet(0, .1f, 0, 0));
                const bool alongView = length(XMVector3Cross(away, XMVector3Normalize(v(off.forward)))) < 1e-4f;
                const bool atGround = std::abs(raised.eye[1] - (ground + .05f)) < 1e-4f;
                check(straight || alongView || atGround, "the eye goes straight up by the offset, unless kept clear of a head along its own view or stopped at the ground");
                check(length(v(raised.eye) - joint(me, sHead)) > stage::nearestToSubject() - 1e-3f && raised.eye[1] >= ground + .05f - 1e-3f,
                      "with an offset the eye still keeps clear of the head and above the ground");
                // A full shot stands metres from anyone and well above the ground: it moves by exactly the offset.
                if (frame == 51.f || frame == 65.f || frame == 80.f) check(straight, "a full shot's eye moves by exactly the offset and nothing else");
            }
            // The offset at its lowest, 60 cm down: the height goes on before the eye is kept clear, so the eye is still
            // never under the ground the scene stands on (the shot from below is stopped there already) and no nearer
            // the head than a directed camera may come.
            correction.offset = -.6f;
            stage::correctCamera(correction);
            stage::CameraView lowered;
            const bool haveLowered = stage::cameraView(30.f, lowered);
            check(haveLowered == have, "the offset at its lowest neither gives nor takes away a view");
            if (have && haveLowered) {
                check(lowered.forward == off.forward && lowered.up == off.up, "the offset at its lowest turns nothing");
                check(lowered.eye[1] >= ground + .05f - 1e-3f, "60 cm down, the eye is still stopped at the ground");
                check(length(v(lowered.eye) - joint(me, sHead)) > stage::nearestToSubject() - 1e-3f, "60 cm down, the eye is still kept clear of the head");
                if (frame == 81.f) check(std::abs(lowered.eye[1] - (ground + .05f)) < 1e-4f, "the shot from below the ground, 60 cm down: its eye stays at the ground");
            }
            // Automatic: this dance stands on MMD's ground and its camera is aimed at the joints themselves, so there is
            // no floor to put right.
            correction.offset = 0.f;
            correction.automatic = true;
            stage::correctCamera(correction);
            stage::CameraView fitted;
            const bool haveFitted = stage::cameraView(30.f, fitted);
            check(haveFitted == have, "the automatic correction neither gives nor takes away a view");
            stage::CameraAuto found;
            check(stage::cameraAuto(found) && found.known && std::abs(found.floor) < .002f, "a dance on MMD's ground: Auto finds no floor to put right");
            if (have && haveFitted) {
                withAuto[frame] = fitted;
                check(fitted.forward == off.forward && fitted.up == off.up, "Auto turns nothing either");
                autoMoved = (std::max)(autoMoved, length(v(fitted.eye) - v(off.eye)));
            }
            stage::correctCamera({});
            // Through its own lens: MMD's, frame by frame, the same way round, whatever lens the game has; and through the
            // game's again it is as it was, to the bit.
            stage::filmThroughOwnLens(true);
            stage::CameraView own, wide;
            const bool haveOwn = stage::cameraView(30.f, own), haveWide = stage::cameraView(75.f, wide);
            stage::filmThroughOwnLens(false);
            check(haveOwn == have && haveWide == have, "its own lens neither gives nor takes away a view");
            check(!have || off.fieldOfView == 0.f, "through the game's lens a view asks for none");
            if (have && haveOwn && haveWide) {
                check(own.fieldOfView >= mmdLensLeast && sameBits(own, wide) && own.fieldOfView == wide.fieldOfView,
                      "through its own lens a view has one, and is the same whatever lens the game has");
                check(own.forward == off.forward && own.up == off.up, "and looks the same way, the same way up");
            }
            stage::CameraView again;
            const bool haveAgain = stage::cameraView(30.f, again);
            check(haveAgain == have && (!have || sameBits(again, off)), "switched off again, the camera films to the bit as before");
        };
        const auto at = [&](float frame) {
            stage::seek(frame / 30.);
            fakeNow += 1. / 60.;
            stage::tick();
            stage::CameraView view;
            const bool have = stage::cameraView(30.f, view);
            pinView(have, view);
            corrected(frame, have, view);
            return std::make_pair(have, view);
        };
        const auto offLine = [](const stage::CameraView& view, FXMVECTOR point) {
            const auto eye = v(view.eye), forward = XMVector3Normalize(v(view.forward));
            const auto relative = point - eye;
            return length(relative - forward * XMVectorGetX(XMVector3Dot(relative, forward)));
        };
        const auto leftOf = [&] { return XMVector3Normalize(XMVectorSetY(joint(me, sLThigh) - joint(me, sRThigh), 0)); };
        const auto aheadOf = [&] { return XMVector3Cross(XMVectorSet(0, 1, 0, 0), leftOf()); };
        // Their size against the MMD dancer's: legs, and the trunk for shots of the face.
        const float leg = length(joint(me, sLThigh) - joint(me, sLCalf)) + length(joint(me, sLCalf) - joint(me, sLFoot));
        const float size = leg / file.motions[0]->leg;

        for (const float frame : {0.f, 25.f, 50.f, 82.f, 100.f}) {
            const auto [have, view] = at(frame);
            check(have, "a close-up plays");
            if (!have) continue;
            const auto head = joint(me, sHead);
            const float off = offLine(view, head), away = length(head - v(view.eye));
            worstFace = (std::max)(worstFace, off);
            const auto toEye = XMVector3Normalize(v(view.eye) - head);
            if (off > .03f) std::printf("frame %.0f: the head is %.1f cm off the view line\n", frame, off * 100.f);
            check(off < .03f, "a close-up stays on the face");
            check(XMVectorGetX(XMVector3Dot(toEye, aheadOf())) > .7f, "a close-up from in front is in front of them");
            check(view.up[1] > .9f, "a level shot keeps the view upright");
            // Twelve MMD units at their size, give or take how their trunk differs from their legs.
            const float meant = 12.f * .08f * size;
            worstDistance = (std::max)(worstDistance, std::abs(away / meant - 1.f));
            check(std::abs(away / meant - 1.f) < .2f, "a close-up stands as far off as their size asks");
            check(away > mmdNearestShot - .01f, "a close-up keeps out of the zone where the game fades a character out");
            // And with the automatic correction: on the face still, and no nearer.
            if (const auto fitted = withAuto.find(frame); fitted != withAuto.end()) {
                autoFace = (std::max)(autoFace, offLine(fitted->second, head));
                check(offLine(fitted->second, head) < .03f, "with Auto a close-up on the head joint stays on the face");
                check(length(head - v(fitted->second.eye)) > mmdNearestShot - .01f, "with Auto a close-up keeps out of the fade zone");
            } else check(false, "the automatic correction gives a view of a close-up");
        }
        for (const float frame : {51.f, 65.f, 80.f}) {
            const auto [have, view] = at(frame);
            check(have, "a full shot plays");
            if (!have) continue;
            const auto hips = joint(me, sPelvis);
            const float off = offLine(view, hips);
            worstHips = (std::max)(worstHips, off);
            if (off > .04f) std::printf("frame %.0f: the hips are %.1f cm off the view line\n", frame, off * 100.f);
            check(off < .04f, "a full shot stays on the hips");
            if (const auto fitted = withAuto.find(frame); fitted != withAuto.end()) {
                autoHips = (std::max)(autoHips, offLine(fitted->second, hips));
                check(offLine(fitted->second, hips) < .04f, "with Auto a full shot stays on the hips");
            } else check(false, "the automatic correction gives a view of a full shot");
            if (frame == 80.f) {
                const auto toEye = XMVector3Normalize(XMVectorSetY(v(view.eye) - hips, 0));
                check(XMVectorGetX(XMVector3Dot(toEye, leftOf())) > .95f, "a quarter turn of heading films them from their left");
            }
        }
        {
            const auto [have, view] = at(81.f);
            check(have && view.eye[1] >= ground + .05f - 1e-3f, "a shot from below stops at the ground");
        }
        {
            const auto [have, view] = at(3.8f * 30.f);
            check(!have, "after its block the camera lets go");
        }
        // ---- Placed shots ----
        {
            const auto [had, mmd] = at(50.f);
            (void)had;
            (void)mmd;
            check(stage::shotNow() == 0, "the timeline is on the fixed shot");
            check(stage::findShot("follow") == 1 && stage::findShot("2") == 1 && stage::findShot("nothing") == -1 && stage::findShot("4") == -1,
                  "shots are found by name and number");
            stage::CameraView front, follow, close;
            const bool haveFront = stage::shotView(0, front), haveFollow = stage::shotView(1, follow), haveClose = stage::shotView(2, close);
            check(haveFront && haveFollow && haveClose, "each shot gives a view");
            const auto head = joint(me, sHead);
            if (haveClose) check(length(v(close.eye) - head) > mmdNearestShot - .01f, "a shot too near a face backs out of the fade zone");
            // With the game kept from hiding close characters (the camera says so; here the test does), a shot need only
            // stay out of the head itself, so this one stands where it was placed, 0.3 m in front of the face. Told
            // otherwise again, the metre is back exactly.
            check(stage::nearestToSubject() == mmdNearestShot && stage::nearestToOthers() == mmdClearOthers, "as made, directed cameras keep the game's distances");
            stage::keepCloseCharacters(true);
            check(stage::nearestToSubject() < .31f && stage::nearestToOthers() < .31f, "with close characters kept drawn they need only keep out of a head");
            stage::CameraView nearer;
            if (stage::shotView(2, nearer)) {
                const float away = length(v(nearer.eye) - head);
                std::printf("close characters kept: the shot placed 0.3 m from the face stands %.3f m from the head joint (%.3f m as made)\n", away,
                            haveClose ? length(v(close.eye) - head) : 0.f);
                check(away > .3f - .01f && away < .6f, "then a shot placed close stays close");
            } else check(false, "the close shot still gives a view");
            stage::keepCloseCharacters(false);
            stage::CameraView again;
            check(stage::shotView(2, again) && length(v(again.eye) - head) > mmdNearestShot - .01f, "and left to the game again, it backs out as before");
            if (haveFront) {
                // The head spot is the middle of the head, a little above the head's joint.
                const auto aim = v(front.target);
                const auto toEye = XMVector3Normalize(XMVectorSetY(v(front.eye) - head, 0));
                check(length(aim - head) < .15f && XMVectorGetY(aim - head) > 0.f && offLine(front, aim) < .01f, "a shot looks at the head it is set on");
                check(XMVectorGetX(XMVector3Dot(toEye, aheadOf())) > .9f, "a shot placed in front stands in front of them");
                const float away = length(v(front.eye) - aim);
                check(away > 2.6f && away < 3.6f, "it stands where it was placed");
                check(front.up[1] > .99f, "a placed shot is upright");
                Shot made;
                check(stage::shotFromView(front.eye, front.forward, made) && made.target.role == 0 && made.eye.role < 0 &&
                          std::abs(made.eye.x) < .01f && std::abs(made.eye.y - 1.6f) < .01f && std::abs(made.eye.z + 3.f) < .01f,
                      "a shot made from that view stands there and looks at the dancer");
            }
            // Another mod's rig on the cast dancer: behind them, looking at the head.
            stage::RigPoint eye, target;
            eye.actor = 1;
            eye.spot = "feet";
            eye.offset = {0.f, 1.5f, 3.f};
            target.actor = 1;
            target.spot = "head";
            stage::CameraView rig;
            check(stage::rigView(eye, target, rig) && XMVectorGetX(XMVector3Dot(XMVector3Normalize(XMVectorSetY(v(rig.eye) - head, 0)), aheadOf())) < -.9f &&
                      offLine(rig, v(rig.target)) < .01f && length(v(rig.target) - head) < .15f,
                  "a rig behind the dancer stands behind them, looking at their head");
            if (haveFollow) {
                const auto aim = v(follow.target);
                const float away = length(v(follow.eye) - aim);
                std::printf("shots: the head spot %.1f cm above the head joint; follow %.3f m from it; too close kept %.3f m from the head\n",
                            XMVectorGetY(aim - head) * 100.f, away, haveClose ? length(v(close.eye) - head) : 0.f);
                check(std::abs(away - 2.01f) < .02f && offLine(follow, aim) < .01f, "a follow shot keeps its distance from the face");
                // Later in the dance they have moved: the follow shot moves with them.
                const auto [had2, mmd2] = at(110.f);
                (void)had2;
                (void)mmd2;
                stage::CameraView later;
                check(stage::shotView(1, later) && std::abs(length(v(later.eye) - v(later.target)) - away) < .02f &&
                          length(v(later.target) - aim) > .1f,
                      "and goes with them as they move");
            }
        }
        // ---- A carried object ----
        {
            const auto& rig = *me.binding->rig;
            const int socket = rig.find("Bip_Weapon_R_Attach_In"), grip = rig.find("Bip_Weapon_R");
            check(socket >= 0 && grip >= 0, "the skeleton has the right hand's back socket and grip");
            if (socket >= 0 && grip >= 0) {
                const auto [had, mmd] = at(45.f);
                (void)had;
                (void)mmd;
                auto world = drawn(me);
                // At 1.5 s the fade to black is all the way on, and the focus sits on the first character's head.
                const auto look = stage::screenLook();
                const float off = look.focusPlaced ? length(v(look.focusPlace) - joint(me, sHead)) : 99.f;
                std::printf("screen: fade %.2f, focus %.0f cm from the head joint\n", look.fade, off * 100.f);
                check(look.fade > .99f && look.fadeColour[0] == 0.f, "the fade to black is on");
                check(look.focusPlaced && off < .25f && look.focusRole == 0, "the focus is on the first character's head");
                const float apart = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                // The block has its physics off: the item found on the socket is pinned to it as it hung there, so it
                // goes where the game would draw it on the socket in the hand - but with no sway.
                const auto pinned = objects::pretendPins.find(0x77);
                check(pinned != objects::pretendPins.end(), "a fixed object's item is pinned");
                if (pinned != objects::pretendPins.end()) {
                    const auto at = XMVectorSet(static_cast<float>(pinned->second[0]), static_cast<float>(pinned->second[1]),
                                                static_cast<float>(pinned->second[2]), 0.f);
                    const auto turned = XMVectorSet(static_cast<float>(pinned->second[3]), static_cast<float>(pinned->second[4]),
                                                    static_cast<float>(pinned->second[5]), static_cast<float>(pinned->second[6]));
                    const auto hanging = objects::itemsNear(pinned->second.data(), 1.f);
                    const auto hung = std::find_if(hanging.begin(), hanging.end(), [](const objects::Seen& s) { return s.sync == 0x77; });
                    check(hung != hanging.end(), "the pretend game hangs the item on the socket in the hand");
                    if (hung != hanging.end()) {
                        const auto there = XMVectorSet(static_cast<float>(hung->place[0]), static_cast<float>(hung->place[1]),
                                                       static_cast<float>(hung->place[2]), 0.f);
                        const auto thereTurn = XMVectorSet(hung->turn[0], hung->turn[1], hung->turn[2], hung->turn[3]);
                        const float off = length(at - there), turnedBy = 2.f * std::acos((std::min)(1.f, std::abs(XMVectorGetX(XMVector4Dot(turned, thereTurn)))));
                        std::printf("fixed: the item pinned %.2f cm and %.2f degrees from where it hangs on the socket in the hand\n", off * 100.f,
                                    XMConvertToDegrees(turnedBy));
                        check(off < .005f && turnedBy < XMConvertToRadians(.5f), "and follows the socket to the hand, held as it hung");
                    }
                }
                // And when the block is over, the socket is back on the back.
                const auto [had2, mmd2] = at(93.f);
                (void)had2;
                (void)mmd2;
                world = drawn(me);
                const float home = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                std::printf("carried: the back socket %.2f cm from the grip while drawn, %.0f cm after\n", apart * 100.f, home * 100.f);
                check(apart < .005f, "the object on the back goes to the hand's grip");
                check(home > .2f, "and goes back afterwards");
                check(!objects::pretendPins.count(0x77), "a fixed object's item is let go when its block ends");
                // The screen effects of that moment (at 3.1 s): the fade is over, the focus on the head stays.
                const auto after = stage::screenLook();
                check(after.fade == 0.f && after.focusBlur > .019f, "the fade has gone and the focus stays");
                const auto [had3, mmd3] = at(108.f);
                (void)had3;
                (void)mmd3;
                world = drawn(me);
                const float along = length(world[static_cast<std::size_t>(socket)] - world[static_cast<std::size_t>(grip)]);
                std::printf("carried: half way into a second block, %.2f cm along the grip\n", along * 100.f);
                check(std::abs(along - .05f) < .004f, "a second block of the same object carries on from where the first put it");
            }
        }
        // ---- The director ----
        if (&c == &cases[0]) {
            triggers::listenEvents(heardCamera, nullptr, FAPS_EVENT_BIT(FAPS_EVENT_CAMERA) | FAPS_EVENT_BIT(FAPS_EVENT_SHOT));
            cameraEvents.clear();
            stage::seek(1.);
            stage::play();
            const auto status = stage::status();
            director::Options options;
            options.mmd = false;
            options.shots = true;
            options.takeBack = 3.f;
            options.scene = status.serial;
            const auto frame = [&](bool touched) {
                fakeNow += 1. / 60.;
                stage::tick();
                director::update(1.f / 60.f, {}, touched, options);
            };
            frame(false);
            stage::CameraView front;
            stage::shotView(0, front);
            auto now = director::info();
            check(now.who == director::Who::shot && now.shot == 0 && length(v(camera::aimedEye) - v(front.eye)) < .01f, "the timeline's shot has the view");
            frame(true);
            const int flownBefore = camera::flown;
            frame(false);
            now = director::info();
            check(now.who == director::Who::user && now.waiting == director::Who::shot && camera::flown > flownBefore, "moving takes the camera");
            check(now.takeBackIn > 2.5f && now.takeBackIn <= 3.f, "and the shot waits to take it back");
            stage::pause();
            for (int i = 0; i < 200; ++i) frame(false);
            now = director::info();
            check(now.who == director::Who::shot, "left still, the camera goes back to the shot");
            check(director::cut("Follow", 2.f), "a cue is cut to");
            frame(false);
            now = director::info();
            check(now.who == director::Who::shot && now.shot == 1 && now.shotName == "Follow", "the cut shows it");
            director::release(0.f);
            frame(false);
            check(director::info().shot == 0, "released, the timeline's shot comes back");
            director::Rig rig;
            rig.eye.actor = 1;
            rig.eye.spot = "feet";
            rig.eye.offset = {0.f, 1.5f, 3.f};
            rig.target.actor = 1;
            rig.lag = 0.f;
            director::rig(rig);
            frame(false);
            check(director::info().who == director::Who::mod, "a mod's rig goes ahead of the pack's shots");
            director::release(0.f);
            frame(false);
            fakeNow += 1. / 60.;
            stage::tick();
            const bool toldCamera = std::any_of(cameraEvents.begin(), cameraEvents.end(), [](const auto& e) { return e.first == FAPS_EVENT_CAMERA && e.second == FAPS_CAMERA_MOD; });
            const bool toldShot = std::any_of(cameraEvents.begin(), cameraEvents.end(), [](const auto& e) { return e.first == FAPS_EVENT_SHOT && e.second == 2; });
            check(toldCamera && toldShot, "listeners hear the view change hands and a shot begin");
            triggers::forgetEvents(heardCamera, nullptr);
            director::reset();

            // An MMD camera's lens goes with its view; the game's own is back whenever anyone else has it.
            options.mmd = true;
            options.shots = false;
            camera::theGames = 50.f;
            stage::filmThroughOwnLens(true);
            stage::seek(1.);
            frame(false);
            stage::CameraView filmed;
            check(stage::cameraView(30.f, filmed) && director::info().who == director::Who::mmd && std::abs(camera::aimedLens - filmed.fieldOfView) < 1e-4f && filmed.fieldOfView > 0.f,
                  "the MMD camera's view is filmed through its own lens");
            // The player takes the camera: the lens goes over to the game's in about half a second, without a jump, and is
            // then the game's (0), not one of ours that happens to be the same.
            float before = camera::aimedLens, biggest = 0.f;
            bool between = true;
            frame(true);
            for (int i = 0; i < 60; ++i) {
                const float now = camera::aimedLens > 0.f ? camera::aimedLens : camera::theGames;
                biggest = (std::max)(biggest, std::abs(now - before));
                between = between && now >= (std::min)(filmed.fieldOfView, camera::theGames) - .01f && now <= (std::max)(filmed.fieldOfView, camera::theGames) + .01f;
                before = now;
                frame(false);
            }
            check(director::info().who == director::Who::user && camera::aimedLens == 0.f, "taken by the player, the camera has the game's own lens again");
            check(between && biggest < 2.f, "and it got there smoothly");
            // Given back, it glides to the camera's own again.
            for (int i = 0; i < 200; ++i) frame(false);
            check(director::info().who == director::Who::mmd && stage::cameraView(30.f, filmed) && std::abs(camera::aimedLens - filmed.fieldOfView) < 1e-4f,
                  "back with the MMD camera it is that one's again");
            // The free camera let go: at once.
            director::reset();
            check(camera::aimedLens == 0.f, "when the free camera lets go the game's own lens is back at once");
            // Where the game's lens can't be set, no view asks for one.
            stage::filmThroughOwnLens(false);
            frame(false);
            check(director::info().who == director::Who::mmd && camera::aimedLens == 0.f, "through the game's lens no other is asked for");
            camera::theGames = 0.f;
            director::reset();
        }
        std::printf("build %.2f/%.2f/%.2f at (%.0f, %.0f, %.0f) facing %.1f: size %.2f\n", c.legs, c.arms, c.trunk, c.at[0], c.at[1],
                    c.at[2], c.yaw, size);
        stage::close();
        fakeNow += 1. / 60.;
        stage::tick();
    }
    std::printf("worst: face %.1f cm off the view line, hips %.1f cm, close-up distance %.0f%% off\n", worstFace * 100.f,
                worstHips * 100.f, worstDistance * 100.f);
    std::printf("with the correction on: an offset of 10 cm moved the eye straight up by it in %d of %d views (kept clear of a head or stopped at the "
                "ground in the rest); Auto on this dance: face %.1f cm off the view line at worst, hips %.1f cm, an eye moved %.1f cm at most\n",
                offsetStraight, offsetViews, autoFace * 100.f, autoHips * 100.f, autoMoved * 100.f);
    check(offsetViews >= 30 && offsetStraight >= 9, "an offset was tried on every view, and moved the full shots' eyes straight up");
    check(autoMoved < .05f, "Auto leaves a dance that needs no correcting where it was, within a few centimetres");

    // A duet whose two dances end apart: the camera films the first dancer, whose dance ends a second before the camera
    // does. It goes on filming them, laid over their dance's last moment, rather than stopping where it was.
    {
        Pack shorter = pack;
        shorter.shots.clear();
        shorter.attachments.clear();
        shorter.effects.clear();
        shorter.clips[0].length = 2.5f;
        people.clear();
        people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        fakeNow = 10.;
        stage::open(std::make_shared<const Pack>(shorter), std::make_shared<const std::filesystem::path>(folder), cast);
        pinBegin(3);
        stage::play();
        for (int i = 0; i < 6; ++i) {
            fakeNow += 1. / 60.;
            stage::tick();
        }
        stage::pause();
        const auto at = [&](float seconds) {
            stage::seek(seconds);
            fakeNow += 1. / 60.;
            stage::tick();
            stage::CameraView view;
            const bool have = stage::cameraView(30.f, view);
            pinView(have, view);
            return std::make_pair(have, view);
        };
        const auto [during, a] = at(2.f);
        const auto [after, b] = at(3.f);
        std::printf("a camera past its dancer's dance: %s at 2 s, %s at 3 s\n", during ? "films" : "stops", after ? "films" : "stops");
        check(during && after, "the camera goes on filming a dancer whose dance has ended");
        if (after) {
            const auto head = v(people[1].place.position) + XMVectorSet(0, 1.5f, 0, 0);
            check(length(v(b.eye) - head) < 8.f, "and still films where they stand");
        }
        stage::close();
        fakeNow += 1. / 60.;
        stage::tick();
    }

    check(takePins || pinsChecked == 47, "every pinned view of the MMD camera was asked for and checked");

    // ---- The player's correction of MMD cameras -----------------------------------------------------------
    // What it is for. A dance whose floor the importer moved - its toes dip under MMD's ground for a second, so its
    // heights are counted from 10 cm lower than the one floor every dance was taken to have - filmed by a camera whose
    // line passes 7 cm under the dancer's head joint, between their chest and head, where the chest landmark (the
    // armpits on an MMD body, the middle of the chest on the game's) stretched everything downwards. Off, the camera
    // films far too low, as it always did. With Auto it films where it was made to, and says what it found; the player's
    // offset moves it by height alone; off again it is as it was, to the bit. Then how near a close-up may come, and
    // the automatic part worked out again when the cast or the pack changes.
    {
        Vmd tipped;
        for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
            tipped.bones.push_back({bone, 0, zero, identity});
            tipped.bones.push_back({bone, 120, {4, 0, 0}, identity});
        }
        tipped.bones.push_back({L"上半身", 0, zero, identity});
        for (const wchar_t* bone : {L"左足ＩＫ", L"右足ＩＫ"}) {
            tipped.bones.push_back({bone, 10, {.33f, 0, 0}, axisTurn(1, 0, 0, -40)});
            tipped.bones.push_back({bone, 40, {1.33f, 0, 0}, axisTurn(1, 0, 0, -40)});
            tipped.bones.push_back({bone, 50, {1.67f, 0, 0}, identity});
        }
        const auto tippedSource = readMmd(tipped.bytes(), false);
        const auto tippedRest = mmdRest(tippedSource);
        // The dancer's head joint, and the middle of their hips, in MMD's space at a frame: where the camera's author saw them.
        const auto tippedAt = [&](float frame, bool head) {
            MmdPose pose;
            poseMmd(tippedSource, tippedRest, frame, pose);
            if (head) return pose.place[static_cast<std::size_t>(MmdJoint::head)];
            const auto& l = pose.place[static_cast<std::size_t>(MmdJoint::leftHip)];
            const auto& r = pose.place[static_cast<std::size_t>(MmdJoint::rightHip)];
            return V3{(l[0] + r[0]) * .5f, (l[1] + r[1]) * .5f, (l[2] + r[2]) * .5f};
        };
        constexpr float under = .07f;  // metres under the head joint the camera's line passes, at 8 cm a unit
        const auto underHead = [&](float frame) {
            auto point = tippedAt(frame, true);
            point[1] -= under / .08f;
            return point;
        };
        // Following the dancer from in front for most of the dance; then a cut to a detail of the face through a 6
        // degree lens, which through the game's wider one would stand 20 cm off.
        Vmd between;
        between.shots = {{0, -12, underHead(0), zero, 30}, {110, -12, underHead(110), zero, 30},
                         {111, -8.8f, tippedAt(111, true), zero, 6}, {119, -8.8f, tippedAt(119, true), zero, 6}};
        write(folder / L"tipped.vmd", tipped.bytes());
        write(folder / L"cameras" / L"between.vmd", between.bytes());
        const auto tippedFile = importMotion(folder / L"tipped.vmd");
        check(tippedFile.motions.size() == 1, "the dance with its toes tipped imports");
        if (tippedFile.motions.size() == 1) {
            writeMotion(folder / L"motions" / L"tipped.motion", *tippedFile.motions[0]);
            const auto& tippedMotion = *tippedFile.motions[0];
            // How far the one floor every dance was taken to have is from this dance's own.
            const float moved = mmdGroundOffset(tippedMotion) - (tippedAt(0, true)[1] * .08f - tippedMotion.places[sHead][1]);
            std::printf("the dance with its toes tipped: the importer put its floor %.1f cm from the one every dance was taken to have; found from its ankles, %.1f cm\n",
                        moved * 100.f, (mmdGroundOffset(tippedMotion) - mmdGroundOf(tippedMotion)) * 100.f);
            check(moved > .05f, "the importer moved this dance's floor by more than 5 cm");
            Pack fixed;
            fixed.id = "mmdcorrect";
            fixed.name = "MMD camera, corrected";
            fixed.roles = {{"Dancer"}};
            Clip tippedClip;
            tippedClip.motion = "tipped.motion";
            tippedClip.name = "Tipped";
            tippedClip.length = 4.f;
            tippedClip.blendIn = tippedClip.blendOut = 0.f;
            fixed.clips.push_back(tippedClip);
            fixed.cameras.push_back({"between.vmd", "Between", 0, 0.f, 4.f, 0.f, 1.f});
            fixed.tidy();
            const float ground = 20.f;
            people.clear();
            people[1] = {{{100, ground, -50}, {1, 1, 1}, yawed(.7f)}, man, build(*man->rig, 1, 1, 1)};
            people[2] = {{{104, ground, -50}, {1, 1, 1}, yawed(.7f)}, woman, build(*woman->rig, 1.15f, 1.f, 1.1f)};
            std::vector<stage::Cast> cast(1);
            cast[0].actor = 1;
            const auto step = [&] {
                fakeNow += 1. / 60.;
                stage::tick();
            };
            stage::CameraCorrection automatic;
            automatic.on = true;
            stage::correctCamera(automatic);
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(fixed), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            for (int i = 0; i < 6; ++i) step();
            stage::pause();
            stage::correctCamera({});
            check(people[1].pose != nullptr, "the dancer of the tipped dance is posed");
            const auto film = [&](const stage::CameraCorrection& correction) {
                stage::correctCamera(correction);
                stage::CameraView view;
                const bool have = stage::cameraView(30.f, view);
                return std::make_pair(have, view);
            };
            // How far above (+) or below (-) the view passes the dancer from where the shot was made to pass them: its
            // height where it passes their head, against 7 cm under the head joint kept in proportion to their trunk
            // (hips to head on them against hips to head on the MMD dancer).
            const auto missOf = [&](const stage::CameraView& view, std::uintptr_t actor, float frame) {
                const auto head = joint(people[actor], sHead), hips = joint(people[actor], sPelvis);
                const auto eye = v(view.eye), forward = XMVector3Normalize(v(view.forward));
                const float passes = XMVectorGetY(eye + forward * XMVectorGetX(XMVector3Dot(head - eye, forward)));
                const float trunk = XMVectorGetY(head - hips) / ((tippedAt(frame, true)[1] - tippedAt(frame, false)[1]) * .08f);
                return passes - (XMVectorGetY(head) - under * trunk);
            };
            float worstOff = 0.f, bestOff = 1e9f, worstAuto = 0.f;
            stage::CameraAuto found;
            for (const float frame : {0.f, 20.f, 45.f, 75.f, 105.f}) {
                stage::correctCamera({});
                stage::seek(frame / 30.);
                step();
                const auto [haveOff, off] = film({});
                const auto [haveAuto, fitted] = film(automatic);
                check(haveOff && haveAuto, "the camera between chest and head plays, off and corrected");
                if (!haveOff || !haveAuto) continue;
                const float missOff = missOf(off, 1, frame), missAuto = missOf(fitted, 1, frame);
                worstOff = (std::max)(worstOff, std::abs(missOff));
                bestOff = (std::min)(bestOff, std::abs(missOff));
                worstAuto = (std::max)(worstAuto, std::abs(missAuto));
                check(missOff < -.2f, "off, a shot between chest and head of a dance on a moved floor passes far too low: as it always did");
                check(std::abs(missAuto) < .03f, "with Auto it passes where it was made to, within 3 cm");
                check(fitted.forward == off.forward && fitted.up == off.up, "Auto lays the shot elsewhere and turns nothing");
                check(stage::cameraAuto(found) && found.known, "Auto says what it found");
                // The player's offset on top of Auto: by height alone, and exactly its value.
                auto higher = automatic;
                higher.offset = .12f;
                const auto [haveHigher, raised] = film(higher);
                check(haveHigher && raised.forward == fitted.forward && raised.up == fitted.up && raised.eye[0] == fitted.eye[0] && raised.eye[2] == fitted.eye[2] &&
                          raised.target[0] == fitted.target[0] && raised.target[2] == fitted.target[2] && std::abs(raised.eye[1] - fitted.eye[1] - .12f) < 2e-5f &&
                          std::abs(raised.target[1] - fitted.target[1] - .12f) < 2e-5f,
                      "on top of Auto the offset moves the eye and what it looks at up by exactly its value, and nothing else");
                if (haveHigher) check(std::abs(missOf(raised, 1, frame) - missAuto - .12f) < 1e-3f, "and the view passes the dancer that much higher");
                // Further than its range asks for no more than the range: 60 cm.
                auto lowest = automatic;
                lowest.offset = -5.f;
                const auto [haveLowest, lowered] = film(lowest);
                check(haveLowest && std::abs(lowered.target[1] - fitted.target[1] + .6f) < 2e-5f, "an offset beyond 60 cm is 60 cm");
                // Auto unticked, the offset is laid on the camera as it always filmed.
                stage::CameraCorrection byHand;
                byHand.on = true;
                byHand.automatic = false;
                byHand.offset = .12f;
                const auto [haveByHand, handRaised] = film(byHand);
                check(haveByHand && handRaised.forward == off.forward && handRaised.eye[0] == off.eye[0] && handRaised.eye[2] == off.eye[2] &&
                          std::abs(handRaised.eye[1] - off.eye[1] - .12f) < 2e-5f && std::abs(handRaised.target[1] - off.target[1] - .12f) < 2e-5f,
                      "with Auto unticked the offset moves the view as it was always filmed, by exactly its value");
                stage::CameraAuto none;
                check(!stage::cameraAuto(none) && !none.known, "with Auto unticked there is nothing automatic to tell of");
                // Off with the offset still kept, as the windows tell it when the switch is unticked: nothing of it shows.
                stage::CameraCorrection offKept;
                offKept.offset = .3f;
                const auto [haveKept, kept] = film(offKept);
                check(haveKept && sameBits(kept, off), "switched off with an offset still kept, the camera on the moved floor films to the bit as with none");
                const auto [haveAgain, again] = film({});
                check(haveAgain && sameBits(again, off), "switched off, the corrected camera films to the bit as it did before it was switched on");
            }
            const float size = (length(joint(people[1], sLThigh) - joint(people[1], sLCalf)) + length(joint(people[1], sLCalf) - joint(people[1], sLFoot))) / tippedMotion.leg;
            std::printf("a shot 7 cm under the head joint on the tipped dance: off it passes %.1f to %.1f cm too low; with Auto within %.1f cm (floor %+.1f cm)\n",
                        bestOff * 100.f, worstOff * 100.f, worstAuto * 100.f, found.floor * 100.f);
            // The floor it tells of is the dance's own against the one every dance was taken to have, at the dancer's size.
            check(std::abs(found.floor - moved * size) < .015f, "Auto tells how far the dance's own floor is from the constant, at the dancer's size");

            // How near a close-up may come. The detail through its 6 degree lens. Through the game's wider one the camera has
            // to go nearer than it was made to, so it keeps the metre the game needs to draw whoever it films, also where
            // the game is kept from hiding close characters.
            stage::seek(115. / 30.);
            step();
            const auto head = joint(people[1], sHead);
            const auto [haveDetail, detail] = film({});
            const auto [haveDetailAuto, detailAuto] = film(automatic);
            check(haveDetail && haveDetailAuto && length(v(detail.eye) - head) > mmdNearestShot - .01f && length(v(detailAuto.eye) - head) > mmdNearestShot - .01f,
                  "through the game's lens an MMD close-up keeps its metre from the head, corrected or not");
            stage::keepCloseCharacters(true);
            const auto [haveNear, nearer] = film({});
            const auto [haveNearAuto, nearerAuto] = film(automatic);
            check(haveNear && haveNearAuto && haveDetail && haveDetailAuto && sameBits(nearer, detail) && sameBits(nearerAuto, detailAuto),
                  "with close characters kept drawn too, to the bit");
            // Through its own it stands where MMD has it: 8.8 units off at their size, with those 6 degrees.
            stage::filmThroughOwnLens(true);
            const auto [haveOwn, own] = film(automatic);
            const float away = length(v(own.eye) - head), meant = 8.8f * .08f * size;
            std::printf("a detail of the face through 6 degrees: MMD has the camera %.2f m off at their size; through its own lens it stands %.2f m off, "
                        "through the game's %.2f m\n", meant, away, length(v(detailAuto.eye) - head));
            check(haveOwn && std::abs(own.fieldOfView - 6.f) < .01f && std::abs(away / meant - 1.f) < .2f && away < mmdNearestShot,
                  "through its own lens the close-up is as near as it was made to be: there is no least distance");
            // Unless the game would hide them there.
            stage::keepCloseCharacters(false);
            const auto [haveKept, kept] = film(automatic);
            check(haveKept && kept.fieldOfView == own.fieldOfView && length(v(kept.eye) - head) > mmdNearestShot - .01f,
                  "but not while the game hides whoever the camera comes close to");
            stage::filmThroughOwnLens(false);

            // Told whether or not the camera is asked for a view (the windows tell of it); and of whoever is cast: a taller
            // dancer's floor is further off, by her legs. Until she has been measured nothing is told.
            stage::correctCamera(automatic);
            stage::seek(1.);
            step();
            stage::CameraAuto first;
            check(stage::cameraAuto(first) && first.known && first.floor == found.floor, "the automatic correction is the same while the cast stays");
            cast[0].actor = 2;
            stage::setCast(0, cast[0]);
            stage::CameraAuto standing;
            check(stage::cameraAuto(standing) && !standing.known && standing.measuring && standing.floor == 0.f,
                  "someone else just cast: the former dancer's figures are not told as theirs");
            for (int i = 0; i < 8; ++i) step();
            stage::CameraAuto recast;
            const bool haveRecast = stage::cameraAuto(recast);
            const float taller = people[2].pose ? (length(joint(people[2], sLThigh) - joint(people[2], sLCalf)) + length(joint(people[2], sLCalf) - joint(people[2], sLFoot))) / tippedMotion.leg : 0.f;
            std::printf("recast: floor %+.1f cm for a dancer %.2f the MMD dancer's size, %+.1f cm for one %.2f\n", first.floor * 100.f, size, recast.floor * 100.f, taller);
            check(haveRecast && recast.known && std::abs(recast.floor - moved * taller) < .015f && recast.floor > first.floor + .005f,
                  "someone else cast: the automatic correction is theirs, with no view asked for");
            {
                stage::seek(45. / 30.);
                step();
                stage::CameraView view;
                check(stage::cameraView(30.f, view) && std::abs(missOf(view, 2, 45.f)) < .03f, "and the camera passes the new dancer where it was made to");
            }
            // And when the pack is edited: the same dancer given the first dance, which stands on MMD's ground.
            Pack edited = fixed;
            edited.clips[0].motion = "dance.motion";
            stage::edit(std::make_shared<const Pack>(edited));
            for (int i = 0; i < 3; ++i) step();
            stage::CameraAuto afterEdit;
            check(stage::cameraAuto(afterEdit) && afterEdit.known && std::abs(afterEdit.floor) < .002f, "the pack edited: the automatic correction is for its dance now");
            std::printf("pack edited to a dance on MMD's ground: floor %+.1f cm\n", afterEdit.floor * 100.f);
            stage::correctCamera({});
            stage::CameraAuto off;
            check(!stage::cameraAuto(off) && !off.known, "with the correction off there is nothing automatic to tell of");
            stage::close();
            step();
        }
    }

    // A camera whose shots are of another dancer than its role's. Two dancers side by side, the second a good deal taller.
    // Laid over the first, as every shot once was, a portrait of the second passed under her face by what she is taller,
    // and stood as far off as the first one's place and size said. Each shot is laid over whoever it films, so the
    // picture is MMD's: her head where MMD has it, tilt, roll and lens and all, with nobody's size but her own in it.
    // Dancers imported one at a time are not where the camera's author saw them: then it is laid over its role alone.
    {
        const auto correctFolder = std::filesystem::temp_directory_path() / (L"faps-mmd-correct-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(correctFolder, ignored);
        std::filesystem::create_directories(correctFolder / L"motions", ignored);
        std::filesystem::create_directories(correctFolder / L"cameras", ignored);
        const auto standing = [&](float x) {
            Vmd d;
            for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) {
                d.bones.push_back({bone, 0, {x, 0, 0}, identity});
                d.bones.push_back({bone, 90, {x, 0, 0}, identity});
            }
            d.bones.push_back({L"左腕", 0, zero, axisTurn(0, 0, 1, -40)});
            d.bones.push_back({L"右腕", 0, zero, axisTurn(0, 0, 1, 40)});
            return d;
        };
        bool made = true;
        V3 herHead{};
        for (const int role : {0, 1}) {
            const auto stood = standing(role ? 3.f : -3.f);
            const auto name = std::wstring(role ? L"second" : L"first");
            write(correctFolder / (name + L".vmd"), stood.bytes());
            const auto read = importMotion(correctFolder / (name + L".vmd"));
            made = made && read.motions.size() == 1 && writeMotion(correctFolder / L"motions" / (name + L".motion"), *read.motions[0]);
            if (role) {
                const auto hers = readMmd(stood.bytes(), false);
                MmdPose pose;
                poseMmd(hers, mmdRest(hers), 0.f, pose);
                herHead = pose.place[static_cast<std::size_t>(MmdJoint::head)];
            }
        }
        check(made, "the two standing dancers import");
        Vmd onHer;
        onHer.shots = {{0, -12, herHead, zero, 30}, {89, -12, herHead, zero, 30}};
        write(correctFolder / L"cameras" / L"hers.vmd", onHer.bytes());
        const auto pairPack = [&](bool together) {
            Pack d;
            d.id = together ? "mmdcorrect-pair" : "mmdcorrect-apart";
            d.name = "Close-ups on the second dancer";
            d.roles = {{"Character 1"}, {"Character 2", together ? 0.f : .5f}};
            for (int role = 0; role < 2; ++role) {
                Clip c;
                c.role = role;
                c.motion = role ? "second.motion" : "first.motion";
                c.name = role ? "Second" : "First";
                c.length = 3.f;
                c.shared = together;
                d.clips.push_back(c);
            }
            d.cameras.push_back({"hers.vmd", "Hers", 0, 0.f, 3.f, 0.f, 1.f});
            d.tidy();
            return d;
        };
        if (made) {
            const float ground = 20.f;
            people.clear();
            people[1] = {{{100, ground, -50}, {1, 1, 1}, yawed(.3f)}, woman, build(*woman->rig, .85f, 1.f, .9f)};
            people[2] = {{{101, ground, -50}, {1, 1, 1}, yawed(.3f)}, man, build(*man->rig, 1.15f, 1.f, 1.1f)};
            people[3] = {{{102, ground, -50}, {1, 1, 1}, yawed(.3f)}, woman, build(*woman->rig, .85f, 1.f, .9f)};
            people[4] = {{{103, ground, -50}, {1, 1, 1}, yawed(.3f)}, man, build(*man->rig, 1.6f, 1.f, 1.6f)};
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            const auto step = [&] {
                fakeNow += 1. / 60.;
                stage::tick();
            };
            stage::CameraCorrection automatic;
            automatic.on = true;
            stage::correctCamera(automatic);
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(pairPack(true)), std::make_shared<const std::filesystem::path>(correctFolder), cast);
            stage::play();
            for (int i = 0; i < 8; ++i) step();
            stage::pause();
            stage::seek(1.);
            step();
            check(people[1].pose != nullptr && people[2].pose != nullptr, "the two standing dancers are posed");
            // How far above (+) or below (-) her head joint the view passes her.
            const auto passes = [&](const stage::CameraView& view, std::uintptr_t actor) {
                const auto head = joint(people[actor], sHead);
                const auto eye = v(view.eye), forward = XMVector3Normalize(v(view.forward));
                return XMVectorGetY(eye + forward * XMVectorGetX(XMVector3Dot(head - eye, forward))) - XMVectorGetY(head);
            };
            const auto film = [&](const stage::CameraCorrection& correction) {
                stage::correctCamera(correction);
                stage::CameraView view;
                const bool have = stage::cameraView(30.f, view);
                return std::make_pair(have, view);
            };
            const float taller = XMVectorGetY(joint(people[2], sHead) - joint(people[1], sHead));
            const auto [haveOff, off] = film({});
            const auto [haveAuto, fitted] = film(automatic);
            check(haveOff && haveAuto, "the camera on the second dancer plays, off and corrected");
            if (haveOff && haveAuto) {
                std::printf("close-ups on a second dancer %.1f cm taller than the camera's role: they pass %+.1f cm from her head joint, with Auto %+.1f cm\n",
                            taller * 100.f, passes(off, 2) * 100.f, passes(fitted, 2) * 100.f);
                check(taller > .15f && std::abs(passes(off, 2)) < .04f && std::abs(passes(fitted, 2)) < .04f, "a close-up on the taller second dancer passes her head, corrected or not");
                check(fitted.forward == off.forward && fitted.up == off.up, "Auto turns nothing");
            }

            // ---- The picture is MMD's ----
            // Cameras of every kind: from the front, the side, above and behind, rolled, through 8 to 70 degrees, near and
            // far, on the first dancer, the second, and between them. What is in MMD's picture is in the same place here.
            {
                struct Seen { float across, up, high, depth; };
                const auto seen = [](FXMVECTOR point, FXMVECTOR eye, FXMVECTOR ahead, GXMVECTOR above, float degrees) {
                    const auto forward = XMVector3Normalize(ahead), over = XMVector3Normalize(above), right = XMVector3Cross(over, forward);
                    const float half = std::tan(degrees * XM_PI / 360.f), depth = XMVectorGetX(XMVector3Dot(point - eye, forward));
                    return Seen{XMVectorGetX(XMVector3Dot(point - eye, right)) / (depth * half), XMVectorGetX(XMVector3Dot(point - eye, over)) / (depth * half),
                                depth * half, depth};
                };
                V3 heads[2]{};
                for (const int role : {0, 1}) {
                    const auto dance = readMmd(standing(role ? 3.f : -3.f).bytes(), false);
                    MmdPose pose;
                    poseMmd(dance, mmdRest(dance), 0.f, pose);
                    heads[role] = pose.place[static_cast<std::size_t>(MmdJoint::head)];
                }
                struct Shot { int of; float dx, dy, distance; V3 turn; std::uint32_t degrees; };
                const Shot shots[]{{1, 0, 0, -12, {0, 0, 0}, 30},      {1, .5f, -.4f, -20, {.15f, .5f, .2f}, 14}, {0, -.4f, .3f, -16, {-.2f, -.7f, -.35f}, 20},
                                   {1, 0, -1, -30, {-.5f, 2.6f, 0}, 8}, {0, .3f, -2, -9, {.1f, 1.2f, .1f}, 45},     {1, 0, .2f, -5.5f, {0, .1f, -.5f}, 70}};
                float worstPlace = 0.f, worstLens = 0.f;
                int looked = 0;
                stage::keepCloseCharacters(true);
                stage::filmThroughOwnLens(true);
                for (const auto& shot : shots) {
                    auto at = heads[shot.of];
                    at[0] += shot.dx;
                    at[1] += shot.dy;
                    Vmd one;
                    one.shots = {{0, shot.distance, at, shot.turn, shot.degrees}, {89, shot.distance, at, shot.turn, shot.degrees}};
                    write(correctFolder / L"cameras" / L"one.vmd", one.bytes());
                    const auto key = sampleMmdCamera(readMmd(one.bytes(), false).camera, 30.f);
                    const auto made = mmdCameraView(key);
                    Pack of = pairPack(true);
                    of.id = "mmdcorrect-one";
                    of.cameras.clear();
                    of.cameras.push_back({"one.vmd", "One", 0, 0.f, 3.f, 0.f, 1.f});
                    of.tidy();
                    fakeNow = 10.;
                    stage::open(std::make_shared<const Pack>(of), std::make_shared<const std::filesystem::path>(correctFolder), cast);
                    stage::play();
                    for (int i = 0; i < 8; ++i) step();
                    stage::pause();
                    stage::seek(1.);
                    step();
                    const auto [have, view] = film(automatic);
                    check(have, "a shot of a pair plays through its own lens");
                    if (!have) continue;
                    ++looked;
                    const auto mmd = seen(v(heads[shot.of]), v(made.eye), v(made.forward), v(made.up), key.fieldOfView);
                    const auto here = seen(joint(people[shot.of + 1], sHead), v(view.eye), v(view.forward), v(view.up), view.fieldOfView);
                    std::printf("  a shot of dancer %d, %.0f degrees, %.1f units off: head at %+.2f %+.2f in MMD, %+.2f %+.2f here; %.2f m off\n", shot.of + 1,
                                key.fieldOfView, -shot.distance, mmd.across, mmd.up, here.across, here.up, here.depth);
                    worstPlace = (std::max)(worstPlace, std::hypot(mmd.across - here.across, mmd.up - here.up));
                    worstLens = (std::max)(worstLens, std::abs(view.fieldOfView - key.fieldOfView));
                }
                stage::filmThroughOwnLens(false);
                stage::keepCloseCharacters(false);
                std::printf("%d shots of a pair through their own lenses: the head they are of is at most %.3f of half the picture's height from where MMD has it, "
                            "the lens %.3f degrees\n", looked, worstPlace, worstLens);
                // (A few centimetres remain, on a body of other proportions beside one 36 cm shorter: through 8 degrees that is
                // a tenth of the picture. Laid over the first dancer the second's head was a whole picture away.)
                check(looked == 6 && worstPlace < .17f && worstLens < .01f, "what a shot is of is where MMD's picture has it, through MMD's lens");
            }

            // ---- Never inside a head ----
            // A camera MMD has inside a dancer's head (a model without its head there, say): outside it here, looking the same way.
            {
                Vmd inside;
                inside.shots = {{0, -1.f, herHead, {0, .4f, 0}, 40}, {89, -1.f, herHead, {0, .4f, 0}, 40}};
                write(correctFolder / L"cameras" / L"inside.vmd", inside.bytes());
                Pack in = pairPack(true);
                in.id = "mmdcorrect-inside";
                in.cameras.clear();
                in.cameras.push_back({"inside.vmd", "Inside", 0, 0.f, 3.f, 0.f, 1.f});
                in.tidy();
                fakeNow = 10.;
                stage::open(std::make_shared<const Pack>(in), std::make_shared<const std::filesystem::path>(correctFolder), cast);
                stage::play();
                for (int i = 0; i < 8; ++i) step();
                stage::keepCloseCharacters(true);
                stage::filmThroughOwnLens(true);
                const auto [have, view] = film(automatic);
                const float away = have ? length(v(view.eye) - joint(people[2], sHead)) : 0.f;
                std::printf("a camera MMD has 8 cm from the head joint: %.2f m from it here\n", away);
                check(have && away > mmdOutsideHead - 1e-3f && away < mmdOutsideHead + .1f, "a camera is never put inside a head, nor further off than that takes");
                // One MMD has just in front of her face, looking on the way she does: it goes on that way, not back through her.
                // (With nobody in the picture a shot is laid over the body by its hips, lower here than hers.)
                auto level = herHead;
                level[1] += 4.f;
                inside.shots = {{0, 1.f, level, {0, .4f, 0}, 40}, {89, 1.f, level, {0, .4f, 0}, 40}};
                write(correctFolder / L"cameras" / L"before.vmd", inside.bytes());
                in.id = "mmdcorrect-before";
                in.cameras.front().file = "before.vmd";
                fakeNow = 20.;
                stage::open(std::make_shared<const Pack>(in), std::make_shared<const std::filesystem::path>(correctFolder), cast);
                stage::play();
                for (int i = 0; i < 8; ++i) step();
                const auto [had, onward] = film(automatic);
                const auto off = had ? v(onward.eye) - joint(people[2], sHead) : XMVectorZero();
                std::printf("one MMD has just before a face, looking away from it: %.2f m from the head joint here, %.2f m of it the way it looks\n", length(off),
                            had ? XMVectorGetX(XMVector3Dot(off, v(onward.forward))) : 0.f);
                check(had && length(off) > mmdOutsideHead - 1e-3f && length(off) < mmdOutsideHead + .1f && XMVectorGetX(XMVector3Dot(off, v(onward.forward))) > .15f,
                      "one just before a face that looks away from it stays before it");
                stage::filmThroughOwnLens(false);
                stage::keepCloseCharacters(false);
            }

            // ---- Imported one at a time ----
            // The camera is its role's alone: who dances beside them, and how tall, changes nothing of the view.
            {
                std::array<stage::CameraView, 2> views;
                bool have = true;
                for (const int which : {0, 1}) {
                    cast[1].actor = which ? 3 : 2;
                    fakeNow = 10.;
                    stage::open(std::make_shared<const Pack>(pairPack(false)), std::make_shared<const std::filesystem::path>(correctFolder), cast);
                    stage::play();
                    for (int i = 0; i < 8; ++i) step();
                    stage::pause();
                    stage::seek(1.);
                    step();
                    const auto [had, view] = film(automatic);
                    have = have && had;
                    views[static_cast<std::size_t>(which)] = view;
                }
                check(have && sameBits(views[0], views[1]), "a camera over dancers imported one at a time is laid over its role alone");
            }

            // ---- A shot from above, and the offset at its lowest ----
            // The camera stands a little over a metre above the first dancer's head, looking down at it. 60 cm lower it
            // would stand half a metre from the head, inside the zone where the game hides a character: the height
            // goes on before the eye is kept clear, so it backs away along its own view instead. Where the game is
            // kept from hiding close characters it may stand there, and goes straight down.
            {
                const auto firstDance = readMmd(standing(-3.f).bytes(), false);
                MmdPose rest;
                poseMmd(firstDance, mmdRest(firstDance), 0.f, rest);
                Vmd above;
                above.shots = {{0, -14, rest.place[static_cast<std::size_t>(MmdJoint::head)], {-1.3f, 0, 0}, 30},
                               {89, -14, rest.place[static_cast<std::size_t>(MmdJoint::head)], {-1.3f, 0, 0}, 30}};
                write(correctFolder / L"cameras" / L"above.vmd", above.bytes());
                Pack over = pairPack(true);
                over.id = "mmdcorrect-above";
                over.cameras.clear();
                over.cameras.push_back({"above.vmd", "Above", 0, 0.f, 3.f, 0.f, 1.f});
                over.tidy();
                cast[1].actor = 3;  // of the first dancer's own build: nobody's head but the filmed one's is near
                stage::correctCamera({});
                fakeNow = 10.;
                stage::open(std::make_shared<const Pack>(over), std::make_shared<const std::filesystem::path>(correctFolder), cast);
                stage::play();
                for (int i = 0; i < 8; ++i) step();
                stage::pause();
                stage::seek(1.);
                step();
                const auto head = joint(people[1], sHead);
                const auto away = [&](const stage::CameraView& view) { return length(v(view.eye) - head); };
                stage::CameraCorrection lowest;
                lowest.on = true;
                lowest.automatic = false;
                lowest.offset = -.6f;
                const auto [haveFromAbove, fromAbove] = film({});
                const auto [haveLow, low] = film(lowest);
                check(haveFromAbove && haveLow, "the shot from above plays, off and with the offset at its lowest");
                if (haveFromAbove && haveLow) {
                    const auto straight = v(fromAbove.eye) + XMVectorSet(0, -.6f, 0, 0);
                    std::printf("a shot from above: the eye %.2f m over the head joint and %.3f m from it; 60 cm lower it would stand %.3f m from it, and stands %.3f m\n",
                                fromAbove.eye[1] - XMVectorGetY(head), away(fromAbove), length(straight - head), away(low));
                    check(fromAbove.eye[1] - XMVectorGetY(head) > .8f && length(straight - head) < mmdNearestShot - .2f,
                          "the shot stands above the head, and 60 cm lower would stand well inside the zone the game hides a character in");
                    check(low.forward == fromAbove.forward && low.up == fromAbove.up, "the offset turns nothing");
                    check(away(low) > mmdClearOthers - 1e-3f, "60 cm lower the eye is still kept clear of the head it films");
                    check(length(XMVector3Cross(v(low.eye) - straight, XMVector3Normalize(v(fromAbove.forward)))) < 1e-4f && length(v(low.eye) - straight) > .1f,
                          "by backing away along its own view");
                    check(std::abs(low.target[1] - fromAbove.target[1] + .6f) < 2e-5f && low.target[0] == fromAbove.target[0] && low.target[2] == fromAbove.target[2],
                          "what it looks at goes straight down by the offset all the same");
                    stage::keepCloseCharacters(true);
                    const auto [haveNear, nearOff] = film({});
                    const auto [haveNearLow, nearLow] = film(lowest);
                    check(haveNear && haveNearLow && sameBits(nearOff, fromAbove) && sameBits(nearLow, low),
                          "with close characters kept drawn it is filmed to the bit the same, at the offset too");
                    stage::keepCloseCharacters(false);
                }
                stage::correctCamera({});
                stage::close();
                step();
            }
        }
        std::filesystem::remove_all(correctFolder, ignored);
    }

    // ---- Dancers who come close ---------------------------------------------------------------------------
    // MMD duets, each dancer's motion a file of its own, side by side about a metre apart with their hands at their hips.
    // A hand reaches a partner only where it touches them in the file and stays: one that only comes near them, or
    // passes them in an instant, is left to its dance, and so are hands inside a partner set through them. (Every hand
    // within 14 cm once reached, and pulled the dancers together: in a duet imported one dance at a time, limbs grabbed
    // at each other as the dancers came close.) Hands held in the file are still brought together.
    {
        // The two near hands touch for half a second (touch), come within 4 to 8 cm and stay there (nearby), touch for an
        // instant as the dancers dart in and out (dart); or, holding hands, the dancers stand still with their arms out
        // as MMD's rest has them and the near hands meet between them (hold).
        enum class Kind { touch, nearby, dart, hold };
        const auto dancer = [&](float side, Kind kind) {
            Vmd d;
            const auto key = [&](std::uint32_t frame, float x) {
                for (const wchar_t* bone : {L"センター", L"左足ＩＫ", L"右足ＩＫ"}) d.bones.push_back({bone, frame, {x * side, 0, 0}, identity});
            };
            key(0, 6.f);
            if (kind == Kind::touch) { key(30, 2.6f); key(36, 2.6f); key(66, 6.f); }
            if (kind == Kind::nearby) { key(30, 3.1f); key(60, 3.1f); key(90, 6.f); }
            if (kind == Kind::dart) { key(30, 6.f); key(34, 2.6f); key(38, 6.f); }
            key(120, 6.f);
            const float down = kind == Kind::hold ? 0.f : -40.f;
            d.bones.push_back({L"左腕", 0, zero, axisTurn(0, 0, 1, down)});
            d.bones.push_back({L"右腕", 0, zero, axisTurn(0, 0, 1, -down)});
            return d;
        };
        const auto duetFolder = std::filesystem::temp_directory_path() / (L"faps-mmd-duet-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(duetFolder, ignored);
        std::filesystem::create_directories(duetFolder / L"motions", ignored);
        const std::pair<Kind, const wchar_t*> kinds[]{{Kind::touch, L"touch"}, {Kind::nearby, L"near"}, {Kind::dart, L"dart"}, {Kind::hold, L"hold"}};
        bool imported = true;
        for (const auto& [kind, name] : kinds)
            for (const int role : {0, 1}) {
                const auto file = std::wstring(name) + (role ? L"2" : L"1");
                write(duetFolder / (file + L".vmd"), dancer(role ? 1.f : -1.f, kind).bytes());
                const auto read = importMotion(duetFolder / (file + L".vmd"));
                imported = imported && read.motions.size() == 1;
                if (read.motions.size() == 1) writeMotion(duetFolder / L"motions" / (file + L".motion"), *read.motions[0]);
            }
        check(imported, "the duets' dances import");
        // Together: in the space their files share, as "Together, in sync" imports them. Apart: each imported on its own
        // onto its character, the second "Left" as far as a player set it.
        const auto duetPack = [&](const wchar_t* name, bool together, float left) {
            Pack d;
            d.id = together ? "duet" : "duet-apart";
            d.name = "Duet";
            d.roles = {{"Character 1"}, {"Character 2", together ? 0.f : left}};
            for (int role = 0; role < 2; ++role) {
                Clip c;
                c.role = role;
                c.motion = std::filesystem::path(std::wstring(name) + (role ? L"2" : L"1") + L".motion").u8string();
                c.name = role ? "E2" : "E1";
                c.length = 4.f;
                c.shared = together;
                d.clips.push_back(c);
            }
            d.tidy();
            return d;
        };
        struct Frame { std::array<XMVECTOR, 4> hands; std::array<XMVECTOR, 2> hips; };
        const auto run = [&](const Pack& d, bool contacts) {
            stage::setPartnerContacts(contacts);
            people.clear();
            people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(.3f)}, woman, build(*woman->rig, 1.05f, 1.f, 1.05f)};
            people[2] = {{{101, 20, -50}, {1, 1, 1}, yawed(.3f)}, man, build(*man->rig, 1.f, 1.f, 1.f)};
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(d), std::make_shared<const std::filesystem::path>(duetFolder), cast);
            stage::play();
            std::vector<Frame> frames;
            bool finite = true;
            for (int i = 0; i < 230; ++i) {
                fakeNow += 1. / 60.;
                stage::tick();
                if (!people[1].pose || !people[2].pose) continue;
                for (const auto* p : {&people[1], &people[2]}) {
                    for (const auto& j : p->pose->fit.joints)
                        finite = finite && std::isfinite(j.local[0]) && std::isfinite(j.local[1]) && std::isfinite(j.local[2]) && std::isfinite(j.local[3]);
                    finite = finite && std::isfinite(p->pose->fit.rootPlace[0]) && std::isfinite(p->pose->fit.rootPlace[2]);
                }
                frames.push_back({{joint(people[1], sLHand), joint(people[1], sRHand), joint(people[2], sLHand), joint(people[2], sRHand)},
                                  {joint(people[1], sPelvis), joint(people[2], sPelvis)}});
            }
            stage::close();
            fakeNow += 1. / 60.;
            stage::tick();
            stage::setPartnerContacts(true);
            check(finite, "dancers who come close are posed with finite turns and places");
            return frames;
        };
        // How far partner reach takes a hand, and a dancer, from where the dance alone has them.
        // `through`: a hand's, on the frames their hips are within 20 cm of each other (bodies set through each other).
        struct Moved { float hand = 0.f, dancer = 0.f, closest = 1e9f, through = 0.f; };
        const auto moved = [&](const Pack& d) {
            const auto with = run(d, true), without = run(d, false);
            Moved m;
            for (std::size_t i = 0; i < (std::min)(with.size(), without.size()); ++i) {
                const float apart = flat(without[i].hips[0] - without[i].hips[1]);
                for (std::size_t k = 0; k < 4; ++k) {
                    m.hand = (std::max)(m.hand, length(with[i].hands[k] - without[i].hands[k]));
                    // Against their own hips: the arm reaching, not the dancer moved.
                    const auto& hips = k < 2 ? with[i].hips[0] : with[i].hips[1];
                    const auto& alone = k < 2 ? without[i].hips[0] : without[i].hips[1];
                    if (apart < .2f) m.through = (std::max)(m.through, length((with[i].hands[k] - hips) - (without[i].hands[k] - alone)));
                }
                for (std::size_t k = 0; k < 2; ++k) m.dancer = (std::max)(m.dancer, flat(with[i].hips[k] - without[i].hips[k]));
                m.closest = (std::min)(m.closest, apart);
            }
            return m;
        };
        const auto say = [](const char* what, const Moved& m) {
            std::printf("dancers who %s: hips %.2f m apart at the closest; partner reach moves a hand %.1f cm (%.1f through each other) and a "
                        "dancer %.1f cm\n", what, m.closest, m.hand * 100.f, m.through * 100.f, m.dancer * 100.f);
        };
        if (imported) {
            const auto nearby = moved(duetPack(L"near", true, 0.f)), dart = moved(duetPack(L"dart", true, 0.f)),
                       touch = moved(duetPack(L"touch", true, 0.f));
            const auto through = moved(duetPack(L"touch", false, .08f)), wide = moved(duetPack(L"touch", false, .88f));
            say("come near and stay, hands not touching", nearby);
            say("dart in, hands touching for an instant", dart);
            say("come in, hands touching for half a second", touch);
            say("come in, imported one at a time, Left 0.08", through);
            say("come in, imported one at a time, Left 0.88", wide);
            check(nearby.hand < .01f && nearby.dancer < .01f, "hands that only come near a partner are left to the dance");
            check(dart.hand < .02f && dart.dancer < .01f, "and so are hands that touch them for an instant");
            check(through.through < .01f, "dancers set through each other do not reach for each other there");
            // Holding hands: the near hands meet, whatever their arms.
            const auto with = run(duetPack(L"hold", true, 0.f), true), without = run(duetPack(L"hold", true, 0.f), false);
            const auto nearest = [](const Frame& f) {
                float best = 1e9f;
                for (std::size_t a = 0; a < 2; ++a)
                    for (std::size_t b = 2; b < 4; ++b) best = (std::min)(best, length(f.hands[a] - f.hands[b]));
                return best;
            };
            const float held = with.empty() ? 1e9f : nearest(with.back()), loose = without.empty() ? 1e9f : nearest(without.back());
            std::printf("dancers holding hands: wrists %.1f cm apart with partner reach, %.1f cm without\n", held * 100.f, loose * 100.f);
            check(held < loose - .03f, "hands held in the file are brought together");
        }
    }

    // ---- Faces on the game's own faces -------------------------------------------------------------------
    // An MMD morph moves one part of the face, and so does its block on the game's face: a smirk the smug face's mouth,
    // the rest of the face left as the game has it. Damiane wears her own expressions, as the game makes them for her,
    // rather than the ones every other woman shares (those move about twice as far, and swelled her face).
    {
        const auto& her = *woman->rig;
        const auto areaOf = [&](const char* name) { return faceAreaOf(her, her.find(name)); };
        check(areaOf("B_Eyeside_10_L") == FaceArea::eyes && areaOf("B_Eyeball_R") == FaceArea::eyes && areaOf("B_Lip_03_L") == FaceArea::mouth &&
              areaOf("B_Forehead_13_C") == FaceArea::mouth && areaOf("B_Chin1_05_L") == FaceArea::mouth &&
              areaOf("B_Forehead2_01_L") == FaceArea::brows && areaOf("B_Forehead1_00_R") == FaceArea::brows &&
              areaOf("B_Chin_00_L") == FaceArea::other && areaOf("B_Chin_03_L") == FaceArea::other && areaOf("B_Ear_00_L") == FaceArea::other,
              "the face's bones fall into brows, eyes, mouth, and the cheeks and nose between");
        const auto emotions = archive::scan(argv[1], {".paa"}, [](std::string_view path) { return path.find("/99_facial/99_emotion/") != path.npos; });
        const auto clipOf = [&](const Rig& rig, const std::string& path) -> std::shared_ptr<const FaceClip> {
            const auto found = emotions.find(path);
            std::string error;
            return found == emotions.end() ? nullptr : importFaceClip(path, archive::read(found->second), rig, error);
        };
        const std::string women = "character/motion/1_pc/2_phw/99_facial/99_emotion/f_cd_phw_emo_";
        const std::string men = "character/motion/1_pc/1_phm/99_facial/99_emotion/f_cd_phm_emo_";
        const auto has = [](const FaceClip& clip, const Rig& rig, const char* name) {
            return std::find(clip.bones.begin(), clip.bones.end(), rig.find(name)) != clip.bones.end();
        };
        const auto blink = clipOf(*man->rig, men + "blink_00_0001.paa");
        const auto herHappy = clipOf(her, women + "happy_00_0001_damian.paa");
        check(blink && !has(*blink, *man->rig, "B_Ear_00_L") && has(*blink, *man->rig, "B_Eyeside_02_L"),
              "a face clip's broken track is left out (the men's blink throws the ears 1.7 m)");
        check(herHappy && !has(*herHappy, her, "B_NeckCenter_C") && has(*herHappy, her, "B_Lip_03_L"),
              "and so is Damiane's happy face's, which moves the front of her neck 16 cm");
        const auto herSmug = clipOf(her, women + "smug_00_0001_damian.paa"), sharedSmug = clipOf(her, women + "smug_00_0001.paa");
        check(herSmug && sharedSmug, "the game's smug faces read");

        // The size a face is drawn at: the game draws Damiane's about 9% off her skeleton's, every face bone that much
        // nearer its root, and an expression has to go on at that size (at the skeleton's, her face grew wherever one
        // went on). Read from a drawn face wearing one of the game's expressions, which moves a few bones far.
        {
            const int faceRoot = her.find("B_face_com");
            const auto drawnWith = [&](const FaceClip& c, unsigned frame, const Vec3& size, std::vector<Vec3>& rests) {
                std::vector<Vec3> drawn;
                rests.clear();
                for (std::size_t b = 0; b < her.bones.size(); ++b) {
                    if (her.bones[b].parent != faceRoot) continue;
                    Vec3 place = her.bones[b].rest;
                    const auto at = std::find(c.bones.begin(), c.bones.end(), static_cast<int>(b));
                    if (at != c.bones.end())
                        for (int i = 0; i < 3; ++i) place[i] += c.shifts[frame * c.bones.size() + static_cast<std::size_t>(at - c.bones.begin())][i];
                    for (int i = 0; i < 3; ++i) place[i] *= size[i];
                    rests.push_back(her.bones[b].rest);
                    drawn.push_back(place);
                }
                return drawn;
            };
            const auto fear = clipOf(her, women + "fear_00_0001.paa");
            const auto read = [&](const FaceClip* c, unsigned frame, const Vec3& size) {
                if (!c) return Vec3{};
                std::vector<Vec3> rests;
                const auto drawn = drawnWith(*c, frame, size, rests);
                return faceSizeOf(rests, drawn);
            };
            const auto smaller = faceSizeOf({}, {});
            const auto hers = read(herSmug.get(), 357, {.91f, .91f, .91f});
            const auto askew = read(fear.get(), 0, {.95f, .9f, 1.f});
            const auto own = read(fear.get(), 0, {1.f, 1.f, 1.f});
            std::printf("face sizes read: 0.91 under her smug %.3f %.3f %.3f; 0.95/0.90/1 under fear %.3f %.3f %.3f; 1 under fear %.3f %.3f %.3f\n",
                        hers[0], hers[1], hers[2], askew[0], askew[1], askew[2], own[0], own[1], own[2]);
            const auto within = [](const Vec3& a, const Vec3& b, float by) {
                return std::abs(a[0] - b[0]) < by && std::abs(a[1] - b[1]) < by && std::abs(a[2] - b[2]) < by;
            };
            check(smaller[0] == 1.f && smaller[1] == 1.f && smaller[2] == 1.f, "with no face to read, a face is its skeleton's size");
            check(within(hers, {.91f, .91f, .91f}, .01f), "a face drawn 9% small is read so through an expression");
            check(within(askew, {.95f, .9f, 1.f}, .01f), "and each axis on its own");
            check(own[0] == 1.f && own[1] == 1.f && own[2] == 1.f, "a face drawn at its skeleton's size reads as exactly that, even wearing fear");
        }

        // The head a face wears: the game draws Damiane's face bones where her head's skeleton variation puts them (up to
        // 13 mm from the shared skeleton's), and her expressions move her face from there. Her head is told from the
        // women's heads by her drawn face, even with an expression on it.
        {
            const std::string folder = "character/binary/skeletonvariation/1_pc/2_phw/head/head/";
            const auto variations = archive::scan(argv[1], {".pabc"}, [&](std::string_view p) { return p.substr(0, folder.size()) == folder; });
            std::vector<FaceHead> heads;
            for (const auto& [path, entry] : variations) {
                auto head = readFaceHead(path.substr(folder.size()), archive::read(entry), her);
                if (std::count(head.known.begin(), head.known.end(), true) >= 50) heads.push_back(std::move(head));
            }
            const auto hersAt = std::find_if(heads.begin(), heads.end(), [](const FaceHead& h) { return h.name == "phw_00_head_00_0111.pabc"; });
            std::printf("women's heads read: %zu\n", heads.size());
            check(heads.size() > 100 && hersAt != heads.end(), "the women's heads are read, Damiane's among them");
            if (hersAt != heads.end() && herSmug) {
                const auto& mine = *hersAt;
                const auto known = std::count(mine.known.begin(), mine.known.end(), true);
                // Her drawn face as the game drew it in the game (B_Chin_03_L 13.1 mm off the shared rest, B_Forehead_17_C
                // 12.8 mm...), from her head and with her smug face on it.
                std::vector<Vec3> drawn(her.bones.size(), Vec3{NAN, NAN, NAN});
                const auto n = herSmug->bones.size();
                for (std::size_t b = 0; b < her.bones.size(); ++b) {
                    if (her.bones[b].parent != her.find("B_face_com")) continue;
                    drawn[b] = mine.place[b];
                    const auto at = std::find(herSmug->bones.begin(), herSmug->bones.end(), static_cast<int>(b));
                    if (at != herSmug->bones.end())
                        for (int i = 0; i < 3; ++i) drawn[b][i] += herSmug->shifts[357 * n + static_cast<std::size_t>(at - herSmug->bones.begin())][i];
                }
                const auto chin = her.find("B_Chin_03_L");
                const float chinOff = 1000.f * std::sqrt((mine.place[chin][0] - her.bones[chin].rest[0]) * (mine.place[chin][0] - her.bones[chin].rest[0]) +
                                                         (mine.place[chin][1] - her.bones[chin].rest[1]) * (mine.place[chin][1] - her.bones[chin].rest[1]) +
                                                         (mine.place[chin][2] - her.bones[chin].rest[2]) * (mine.place[chin][2] - her.bones[chin].rest[2]));
                float apart = 0.f;
                const int worn = matchFaceHead(heads, her, drawn, &apart);
                std::printf("Damiane's head: %lld face bones placed, B_Chin_03_L %.1f mm off the shared rest; her drawn face (smug on) taken for %s, %.2f mm "
                            "apart in the middle\n", static_cast<long long>(known), chinOff, worn >= 0 ? heads[static_cast<std::size_t>(worn)].name.c_str() : "the shared rest",
                            1000.f * apart);
                check(known > 150 && chinOff > 12.f && chinOff < 15.f, "her head places her face bones as the game draws them");
                check(worn >= 0 && heads[static_cast<std::size_t>(worn)].name == mine.name, "her face is told to be her head's, smug and all");
                const int tongue = her.find("B_Tongue_00");
                check(tongue >= 0 && her.bones[static_cast<std::size_t>(tongue)].second != her.bones[static_cast<std::size_t>(tongue)].parent &&
                      !mine.known[static_cast<std::size_t>(tongue)], "the tongue, kept against another bone, keeps the skeleton's rest");
            }
        }
        // An ogre's head reshapes its face by up to six centimetres from its skeleton's: all of it is read (cut off at
        // three, its own head kept 77 of its face bones and a wrong head was taken for it), and it is told from the rest.
        {
            const std::string skeleton = "character/model/1_pc/14_ptm/ptm_01.pab", folder = "character/binary/skeletonvariation/1_pc/14_ptm/head/head/";
            const auto files = archive::scan(argv[1], {".pab", ".pabc"}, [&](std::string_view p) { return p == skeleton || p.substr(0, folder.size()) == folder; });
            if (files.count(skeleton)) {
                const auto ogre = readRig(skeleton, archive::read(files.at(skeleton)));
                std::vector<FaceHead> heads;
                for (const auto& [path, entry] : files)
                    if (path != skeleton) heads.push_back(readFaceHead(path.substr(folder.size()), archive::read(entry), ogre));
                const auto own = std::find_if(heads.begin(), heads.end(), [](const FaceHead& h) { return h.name == "cd_ptm_00_head_00_0001.pabc"; });
                const auto known = own == heads.end() ? 0 : std::count(own->known.begin(), own->known.end(), true);
                float apart = 0.f;
                int worn = -1;
                if (own != heads.end()) {
                    std::vector<Vec3> drawn(ogre.bones.size(), Vec3{NAN, NAN, NAN});
                    for (std::size_t b = 0; b < ogre.bones.size(); ++b)
                        if (ogre.bones[b].parent == ogre.find("B_face_com")) drawn[b] = own->place[b];
                    worn = matchFaceHead(heads, ogre, drawn, &apart);
                }
                std::printf("ogre: %zu heads, cd_ptm_00_head_00_0001 places %lld face bones; its face taken for %s\n", heads.size(),
                            static_cast<long long>(known), worn >= 0 ? heads[static_cast<std::size_t>(worn)].name.c_str() : "the skeleton's rest");
                check(known > 150, "an ogre's head is read whole");
                check(worn >= 0 && heads[static_cast<std::size_t>(worn)].name == "cd_ptm_00_head_00_0001.pabc", "and its face is told to be that head's");
            }
        }

        check(stage::readFacesForTests(argv[1]) > 40, "the game's face clips are read for the stage");
        Pack faced;
        faced.id = "faces";
        faced.name = "Faces";
        faced.roles = {{"Dancer"}};
        faced.clips.push_back(clip);
        Expression smirk;
        smirk.face = "smug";
        smirk.part = "mouth";
        smirk.length = 4.f;
        smirk.fadeIn = smirk.fadeOut = 0.f;
        faced.expressions = {smirk};
        faced.tidy();
        // The face the scene puts on a woman of the game's key `key` a second in.
        const auto facesOn = [&](const Pack& p, std::uint32_t key) {
            people.clear();
            people[1] = {{{100, 20, -50}, {1, 1, 1}, yawed(0.f)}, woman, build(her, 1, 1, 1)};
            people[1].key = key;
            std::vector<stage::Cast> cast(1);
            cast[0].actor = 1;
            fakeNow = 10.;
            stage::open(std::make_shared<const Pack>(p), std::make_shared<const std::filesystem::path>(folder), cast);
            stage::play();
            for (int i = 0; i < 6; ++i) {
                fakeNow += 1. / 60.;
                stage::tick();
            }
            stage::pause();
            stage::seek(1.);
            fakeNow += 1. / 60.;
            stage::tick();
            std::vector<BodyPose::FaceMove> moves;
            if (people[1].pose) moves = people[1].pose->face;
            stage::close();
            fakeNow += 1. / 60.;
            stage::tick();
            return moves;
        };
        // How far the moves are from a clip at its nearest frame (metres): 0 when they are that clip's shape. A bone the
        // clip does not move stays at rest in it.
        const auto offFrom = [](const std::vector<BodyPose::FaceMove>& moves, const FaceClip& c) {
            float nearest = 1e9f;
            for (unsigned frame = 0; frame < c.frames; ++frame) {
                float worst = 0.f;
                for (const auto& m : moves) {
                    const auto at = std::find(c.bones.begin(), c.bones.end(), m.bone);
                    const Vec3 s = at == c.bones.end() ? Vec3{} : c.shifts[frame * c.bones.size() + static_cast<std::size_t>(at - c.bones.begin())];
                    const float dx = s[0] - m.shift[0], dy = s[1] - m.shift[1], dz = s[2] - m.shift[2];
                    worst = (std::max)(worst, std::sqrt(dx * dx + dy * dy + dz * dz));
                }
                nearest = (std::min)(nearest, worst);
            }
            return nearest;
        };
        const auto areas = [&](const std::vector<BodyPose::FaceMove>& moves) {
            std::array<int, 4> count{};
            for (const auto& m : moves) ++count[static_cast<std::size_t>(faceAreaOf(her, m.bone))];
            return count;
        };
        const auto damiane = facesOn(faced, 4), npc = facesOn(faced, 0);
        Pack whole = faced;
        whole.expressions[0].part.clear();
        const auto wholeFace = facesOn(whole, 4);
        const auto mouthOnly = areas(damiane), all = areas(wholeFace);
        std::printf("a smirk on Damiane: %zu face bones (%d mouth, %d brows, %d eyes, %d between), %.2f mm from her own smug face, %.2f mm "
                    "from the shared one; the whole face moves %zu (%d brows, %d eyes)\n", damiane.size(), mouthOnly[3], mouthOnly[1], mouthOnly[2],
                    mouthOnly[0], 1000.f * offFrom(damiane, *herSmug), 1000.f * offFrom(damiane, *sharedSmug), wholeFace.size(), all[1], all[2]);
        const auto whollyMoved = [&](const std::vector<BodyPose::FaceMove>& moves, FaceArea area) {
            return std::all_of(moves.begin(), moves.end(), [&](const BodyPose::FaceMove& m) { return faceAreaOf(her, m.bone) != area || m.weight > .99f; });
        };
        const auto cheekShare = [&](const std::vector<BodyPose::FaceMove>& moves, const char* name) {
            for (const auto& m : moves)
                if (m.bone == her.find(name)) return m.weight;
            return 0.f;
        };
        check(!damiane.empty() && mouthOnly[1] == 0 && mouthOnly[2] == 0 && mouthOnly[3] > 0 && whollyMoved(damiane, FaceArea::mouth),
              "a smirk moves the mouth, and no brow or eye");
        check(cheekShare(damiane, "B_Chin_03_L") > .4f && cheekShare(damiane, "B_Chin_03_L") < .95f && cheekShare(damiane, "B_Chin_00_L") < .05f,
              "and a share of the cheeks, less the nearer the eyes");
        check(all[1] > 0 && all[2] > 0 && wholeFace.size() > damiane.size(), "the whole smug face moves the brows and eyes as well");
        check(offFrom(damiane, *herSmug) < 1e-4f && offFrom(damiane, *sharedSmug) > 1e-3f, "Damiane's smirk is her own smug face's");
        check(!npc.empty() && offFrom(npc, *sharedSmug) < 1e-4f, "another woman's is the smug face the game's women share");

        // The seam a part leaves where it meets the still face, beyond the clip's own: the largest change of stretch
        // between face bones 4 to 20 mm apart (the difference of their moves over their distance), at the clip's frame
        // the face holds. Cut off at its edge, Damiane's smirk left 0.28 between her mouth and ear (a lump there in the
        // game) and her angry brows 0.52 above the eye.
        const auto seamOf = [&](const std::vector<BodyPose::FaceMove>& moves, const FaceClip& c) {
            const auto count = c.bones.size();
            const auto distance = [](const Vec3& a, const Vec3& b) {
                return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
            };
            unsigned held = 0;
            float nearest = 1e9f;
            for (unsigned frame = 0; frame < c.frames; ++frame) {
                float worst = 0.f;
                for (const auto& m : moves) {
                    const auto at = std::find(c.bones.begin(), c.bones.end(), m.bone);
                    if (at != c.bones.end()) worst = (std::max)(worst, distance(c.shifts[frame * count + static_cast<std::size_t>(at - c.bones.begin())], m.shift));
                }
                if (worst < nearest) nearest = worst, held = frame;
            }
            std::vector<Vec3> part(count), whole(count);
            for (std::size_t b = 0; b < count; ++b) {
                whole[b] = c.shifts[held * count + b];
                for (const auto& m : moves)
                    if (m.bone == c.bones[b]) part[b] = {m.shift[0] * m.weight, m.shift[1] * m.weight, m.shift[2] * m.weight};
            }
            float worst = 0.f;
            for (std::size_t i = 0; i < count; ++i)
                for (std::size_t j = i + 1; j < count; ++j) {
                    const float apart = distance(her.bones[static_cast<std::size_t>(c.bones[i])].rest, her.bones[static_cast<std::size_t>(c.bones[j])].rest);
                    if (apart < .004f || apart > .02f) continue;
                    worst = (std::max)(worst, (distance(part[i], part[j]) - distance(whole[i], whole[j])) / apart);
                }
            return worst;
        };
        Pack angry = faced;
        angry.expressions[0].face = "anger";
        angry.expressions[0].part = "brows";
        const auto angerBrows = facesOn(angry, 4);
        const auto herAnger = clipOf(her, women + "anger_00_0001_damian.paa");
        const float smirkSeam = seamOf(damiane, *herSmug), browSeam = herAnger ? seamOf(angerBrows, *herAnger) : 1e9f;
        std::printf("seams on Damiane: smirk %.2f, angry brows %.2f\n", smirkSeam, browSeam);
        check(smirkSeam < .15f, "a smirk meets her still cheeks without a lump");
        check(browSeam < .2f, "angry brows meet her still eyes without a crease");
        const auto lids = std::none_of(angerBrows.begin(), angerBrows.end(), [&](const BodyPose::FaceMove& m) {
            for (const char* lid : {"B_Eyeside_00_L", "B_Eyeside_01_L", "B_Eyeside_02_L", "B_Eyeside_03_L", "B_Eyeside_04_L"})
                if (m.bone == her.find(lid)) return true;
            return false;
        });
        const auto angerAreas = areas(angerBrows);
        check(!angerBrows.empty() && lids && angerAreas[3] == 0 && angerAreas[0] == 0, "and leave the lids, cheeks and mouth alone");

        // A smirk with the mouth open over it (a song's lip sync): the cheeks give way to the open mouth as the mouth's own
        // bones do, instead of rising with the smirk against the open lower face. The step across the mouth's line: the
        // largest difference between a mouth bone's move and a cheek bone's 4 to 20 mm away, over their distance.
        Pack talking = faced;
        Expression open;
        open.face = "mouth open";
        open.length = 4.f;
        open.fadeIn = open.fadeOut = 0.f;
        talking.expressions.push_back(open);
        talking.tidy();
        const auto smirkTalking = facesOn(talking, 4);
        const auto stepAcrossMouth = [&](const std::vector<BodyPose::FaceMove>& moves) {
            const auto moved = [&](int bone) {
                for (const auto& m : moves)
                    if (m.bone == bone) return Vec3{m.shift[0] * m.weight, m.shift[1] * m.weight, m.shift[2] * m.weight};
                return Vec3{};
            };
            float worst = 0.f;
            for (const int a : herSmug->bones)
                for (const int c : herSmug->bones) {
                    if (faceAreaOf(her, a) != FaceArea::mouth || faceAreaOf(her, c) != FaceArea::other) continue;
                    const auto& ra = her.bones[static_cast<std::size_t>(a)].rest;
                    const auto& rc = her.bones[static_cast<std::size_t>(c)].rest;
                    const float apart = std::sqrt((ra[0] - rc[0]) * (ra[0] - rc[0]) + (ra[1] - rc[1]) * (ra[1] - rc[1]) + (ra[2] - rc[2]) * (ra[2] - rc[2]));
                    if (apart < .004f || apart > .02f) continue;
                    const auto ma = moved(a), mc = moved(c);
                    worst = (std::max)(worst, std::sqrt((ma[0] - mc[0]) * (ma[0] - mc[0]) + (ma[1] - mc[1]) * (ma[1] - mc[1]) + (ma[2] - mc[2]) * (ma[2] - mc[2])) / apart);
                }
            return worst;
        };
        // A blink held shut (MMD's まばたき at full): her eyes-closed clip keys her nose, cheeks and lips at rest beside her
        // lids, and taking those to the skeleton's rest pinched her nose and squashed her cheeks in the game. Only the
        // bones a clip moves are its expression's; the lids close and the rest of her face stays as the game draws it.
        Pack blinking = faced;
        blinking.expressions[0].face = "eyes closed";
        blinking.expressions[0].part.clear();
        const auto shut = facesOn(blinking, 4);
        const auto shutAreas = areas(shut);
        std::printf("a blink on Damiane: %zu face bones (%d eyes, %d mouth, %d brows, %d between)\n", shut.size(), shutAreas[2], shutAreas[3],
                    shutAreas[1], shutAreas[0]);
        check(!shut.empty() && shutAreas[2] == static_cast<int>(shut.size()), "a blink closes her lids and moves nothing else of her face");
        const float talkingStep = stepAcrossMouth(smirkTalking), smirkStep = stepAcrossMouth(damiane);
        std::printf("step across the mouth's line on Damiane: smirk %.2f, smirk with the mouth open %.2f\n", smirkStep, talkingStep);
        check(!smirkTalking.empty() && talkingStep < .3f, "a smirk with the mouth open over it leaves no step at the mouth's line");
    }
    std::filesystem::remove_all(folder, ignored);

    // ---- Importing a dance with its camera and faces -------------------------------------------------
    {
        const auto home = std::filesystem::temp_directory_path() / (L"faps-mmd-library-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(home, ignored);
        library::setHome(home);
        Vmd faces;
        faces.morphs = {{L"あ", 0, 0}, {L"あ", 10, 1}, {L"あ", 20, 0}};
        // A mouth saved from a full model: every bone keyed at rest beside the lip sync. It moves no one.
        Vmd mouth = faces;
        for (const wchar_t* bone : {L"センター", L"上半身", L"首", L"頭", L"左腕", L"右腕", L"左足", L"右足"}) mouth.bones.push_back({bone, 0, zero, identity});
        Vmd prop;
        prop.bones = {{L"センター", 0, zero, identity}, {L"センター", 30, {1, 0, 0}, identity}};
        const auto lay = [&](const std::filesystem::path& where, std::initializer_list<std::pair<const wchar_t*, const Vmd*>> files) {
            std::filesystem::create_directories(where, ignored);
            for (const auto& [name, vmd] : files) write(where / name, vmd->bytes());
        };
        const auto a = home / L"Downloads" / L"Dance A", b = home / L"Downloads" / L"Dance B", c = home / L"Downloads" / L"Dance C";
        lay(a, {{L"motion.vmd", &dance}, {L"Facials.vmd", &faces}, {L"camera.vmd", &camera}, {L"stage.vmd", &prop}});
        lay(b, {{L"motion.vmd", &dance}, {L"camera.vmd", &camera}, {L"camera (smaller models).vmd", &camera}});
        lay(c, {{L"motion.vmd", &dance}, {L"Mouth.vmd", &mouth}});
        // Music: one song beside dance A, two beside dance B (a song and its instrumental).
        const auto song = [&](const std::filesystem::path& where) { write(where, std::vector<unsigned char>(64, 0)); };
        song(a / L"song.wav");
        song(b / L"song.wav");
        song(b / L"song (off vocal).wav");

        auto made = library::importFiles({a / L"motion.vmd"}, false);
        check(made.error.empty() && made.pack.clips.size() == 1 && made.pack.cameras.size() == 1 && !made.pack.expressions.empty(),
              "a dance chosen alone takes the camera and faces beside it");
        check(made.pack.sounds.size() == 1 && made.pack.sounds[0].start == 0.f && made.pack.sounds[0].in == 0.f && made.pack.sounds[0].clock,
              "and its music, from the dance's first frame, keeping the time");
        // The pretend song is 100 s long; the dance and its camera end at 4 s, and the song with them, as in MMD.
        check(!made.pack.sounds.empty() && std::abs(made.pack.sounds[0].length - made.pack.duration()) < 1e-3f && made.pack.duration() < 10.f,
              "a song longer than the dance ends with it");
        check(made.note.find("Facials.vmd") != std::string::npos && made.note.find("camera.vmd") != std::string::npos &&
              made.note.find("song.wav") != std::string::npos, "it says which files came with it");
        std::printf("%s\n", made.note.c_str());
        made = library::importFiles({a / L"motion.vmd", a / L"camera.vmd"}, true);
        check(made.pack.cameras.size() == 1 && made.pack.roles.size() == 1, "a camera chosen with its dance comes once");
        made = library::importFiles({a / L"motion.vmd", a / L"song.wav"}, true);
        check(made.pack.sounds.size() == 1 && made.pack.roles.size() == 1 && made.pack.sounds[0].clock, "music chosen with its dance comes once");
        made = library::importFiles({b / L"motion.vmd"}, false);
        check(made.error.empty() && made.pack.cameras.empty(), "of two cameras beside a dance, neither is guessed");
        check(made.pack.sounds.empty(), "of two songs beside a dance, neither is guessed");
        made = library::importFiles({b / L"motion.vmd", b / L"song (off vocal).wav"}, true);
        check(made.pack.sounds.size() == 1 && made.pack.sounds[0].name == "song (off vocal)", "the song chosen with it is the one");
        // Two dancers from one folder, imported together, are named after it.
        made = library::importFiles({a / L"motion.vmd", a / L"Facials.vmd", b / L"motion.vmd"}, true);
        check(made.pack.name == "motion", "dancers from two folders are named after the first");
        std::filesystem::copy_file(a / L"motion.vmd", a / L"motion 2.vmd", ignored);
        made = library::importFiles({a / L"motion.vmd", a / L"motion 2.vmd"}, true);
        check(made.pack.name == "Dance A" && made.pack.roles.size() == 2, "dancers from one folder are named after it");
        std::filesystem::remove(a / L"motion 2.vmd", ignored);
        made = library::importFiles({b / L"song.wav"}, true);
        check(made.folder.empty() && made.error.find("goes with a dance") != std::string::npos, "music alone is no dance");
        made = library::importFiles({c / L"motion.vmd"}, false);
        check(made.pack.roles.size() == 1 && !made.pack.expressions.empty(), "a mouth saved from a full model is the dance's faces");
        made = library::importFiles({c / L"Mouth.vmd"}, false);
        check(made.folder.empty() && !made.error.empty(), "a mouth alone is no one to play");
        // Added in the Studio to the pack being edited, a face file's faces and a camera file's camera come back as what
        // was added, for the Studio's own copy of the pack to take in: 1.0.2 merged only characters, clips and sounds,
        // and saving the Studio's copy dropped the faces and camera again.
        const auto plain = library::importFiles({b / L"motion.vmd"}, false);
        check(!plain.folder.empty() && plain.pack.expressions.empty() && plain.pack.cameras.empty(), "a dance alone has no faces or camera");
        const auto withFaces = library::addAnimation({plain.folder, plain.pack}, a / L"Facials.vmd", 0, 1.f);
        check(withFaces.error.empty() && !withFaces.addedExpressions.empty() &&
              withFaces.addedExpressions.size() == withFaces.pack.expressions.size() && withFaces.addedExpressions[0].start >= 1.f,
              "a face file added to a pack says which faces it added, at the playhead");
        const auto withCamera = library::addAnimation({withFaces.folder, withFaces.pack}, a / L"camera.vmd", 0, 0.f);
        check(withCamera.error.empty() && withCamera.addedCameras.size() == 1 && withCamera.pack.cameras.size() == 1 &&
              withCamera.addedExpressions.empty() && withCamera.pack.expressions.size() == withFaces.pack.expressions.size(),
              "and a camera file its camera, keeping the faces");

        // The drop folder: a dance's folder dropped whole.
        std::filesystem::copy(a, library::dropFolder() / L"Dance A", std::filesystem::copy_options::recursive, ignored);
        const auto dropped = library::importDropped();
        const auto packs = std::count_if(dropped.begin(), dropped.end(), [](const library::Result& r) { return !r.folder.empty(); });
        const bool together = std::any_of(dropped.begin(), dropped.end(), [](const library::Result& r) {
            return !r.folder.empty() && r.pack.cameras.size() == 1 && !r.pack.expressions.empty();
        });
        check(packs == 1 && together, "a dance dropped with its camera and faces makes one pack with all three");
        check(library::importDropped().empty(), "dropped files are taken once");

        // A pack made in the Studio, exported and installed back: one pack, the one made, as it was. F.A.P.S 1.0.3 and
        // before put every new Studio pack in a folder named "Pack" (the pack was moved into the call that made its
        // folder before its name was read), so installing its export, which looks for a folder named after the pack,
        // put a second copy beside it, both with the same id; the Studio then took one copy's clips and sounds into the
        // other, everything twice.
        {
            auto studio = library::newPack("Studio test pack");
            check(studio.folder.filename() == L"Studio test pack", "a new pack's folder is named after it");
            studio = library::addAnimation({studio.folder, studio.pack}, a / L"motion.vmd", 0, 0.f);
            studio = library::addSound({studio.folder, studio.pack}, a / L"song.wav", 0.f);
            auto made = studio.pack;
            const bool built = !studio.folder.empty() && made.clips.size() == 1 && made.sounds.size() == 1;
            check(built, "the Studio pack has its clip and its sound");
            if (built) {
                made.clips[0].loop = true;
                made.clips[0].length = 8.f;
                made.sounds[0].loop = false;
                std::string why;
                savePack(studio.folder, made, why);
                const auto file = library::exportsFolder() / L"Studio test pack.fapspack";
                check(exportPack(studio.folder, made, file, why), "the Studio pack exports");
                const auto sameId = [&] {
                    std::vector<library::Item> found;
                    for (auto& item : library::scan())
                        if (item.pack.id == made.id) found.push_back(std::move(item));
                    return found;
                };
                const auto installed = installPack(file, library::packsFolder(), why);
                auto copies = sameId();
                check(installed == studio.folder && copies.size() == 1, "installing its export replaces it, not a second copy beside it");
                check(copies.size() == 1 && packText(copies[0].pack) == packText(made), "and it comes back as it was exported");
                // A pack a 1.0.3 Studio made sits in a "Pack" folder: installing its export replaces that one too.
                const auto older = library::packsFolder() / L"Pack 7";
                std::error_code moved;
                std::filesystem::rename(studio.folder, older, moved);
                const auto again = installPack(file, library::packsFolder(), why);
                copies = sameId();
                check(!moved && again == older && copies.size() == 1, "a pack in an older Studio's \"Pack\" folder is replaced by its own export");
                check(copies.size() == 1 && copies[0].pack.clips.size() == 1 && copies[0].pack.sounds.size() == 1 && copies[0].pack.clips[0].loop &&
                      !copies[0].pack.sounds[0].loop && std::abs(copies[0].pack.duration() - made.duration()) < 1e-3f,
                      "one clip and one sound, the clip looped and the sound not, as long as it was");
                // A player's export came back with every sound's Loop ticked. Every switch of a sound (Loop, Plays through
                // loops, Keeps the time) and a clip's Loop, each way round, comes back as it was exported and installed,
                // read again from disk as at the next start, and the pack as long as it was.
                int lost = 0;
                for (int flags = 0; flags < 16; ++flags) {
                    auto varied = made;
                    varied.sounds[0].loop = (flags & 1) != 0;
                    varied.sounds[0].through = (flags & 2) != 0;
                    varied.sounds[0].clock = (flags & 4) != 0;
                    varied.clips[0].loop = (flags & 8) != 0;
                    savePack(older, varied, why);
                    const auto out = library::exportsFolder() / L"Studio flags.fapspack";
                    const bool exported = exportPack(older, varied, out, why);
                    const auto into = exported ? installPack(out, library::packsFolder(), why) : std::filesystem::path();
                    const auto back = sameId();
                    const bool same = into == older && back.size() == 1 && packText(back[0].pack) == packText(varied) &&
                                      back[0].pack.sounds[0].loop == varied.sounds[0].loop && back[0].pack.sounds[0].through == varied.sounds[0].through &&
                                      back[0].pack.sounds[0].clock == varied.sounds[0].clock && back[0].pack.clips[0].loop == varied.clips[0].loop &&
                                      std::abs(back[0].pack.clips[0].length - varied.clips[0].length) < 1e-4f &&
                                      std::abs(back[0].pack.duration() - varied.duration()) < 1e-3f;
                    if (!same) {
                        ++lost;
                        std::printf("  sound loop %d through %d clock %d, clip loop %d: came back otherwise\n", flags & 1, (flags >> 1) & 1, (flags >> 2) & 1, (flags >> 3) & 1);
                    }
                }
                check(lost == 0, "every switch of a sound and a clip comes back from export, install and a fresh start as it was");
            }
        }
        std::filesystem::remove_all(home, ignored);
    }
    skyrimSounds(dance);
    skyrimSceneSounds();
    firstPerson(man, woman);
    firstPersonAsGame(man);
    // ---- Overlays: a hand pose laid over a dance ----------------------------------------------------
    {
        const auto home = std::filesystem::temp_directory_path() / (L"faps-mmd-overlay-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(home, ignored);
        std::filesystem::create_directories(home / L"Dance", ignored);
        library::setHome(home / L"library");
        // The dance raises the left arm 70 degrees; the pose curls the left index finger 60 degrees at each joint.
        Vmd raised = dance;
        raised.bones.push_back({L"左腕", 0, zero, axisTurn(0, 0, 1, 70)});
        raised.bones.push_back({L"左腕", 120, zero, axisTurn(0, 0, 1, 70)});
        Vmd fist;
        for (const wchar_t* bone : {L"左人指１", L"左人指２", L"左人指３"}) fist.bones.push_back({bone, 0, zero, axisTurn(0, 0, 1, -60)});
        write(home / L"Dance" / L"motion.vmd", raised.bytes());
        write(home / L"Dance" / L"fist.vmd", fist.bytes());
        const auto danceFile = importMotion(home / L"Dance" / L"motion.vmd");
        const auto fistFile = importMotion(home / L"Dance" / L"fist.vmd");
        check(danceFile.motions.size() == 1 && !danceFile.motions[0]->overlays(), "a dance is a whole body");
        check(fistFile.motions.size() == 1 && fistFile.motions[0]->overlays(), "a finger pose is an overlay");
        if (fistFile.motions.size() == 1) {
            const auto& o = fistFile.motions[0]->overlay;
            check(o[static_cast<std::size_t>(finger(0, 1, 0))] && o[static_cast<std::size_t>(finger(0, 1, 2))] && !o[sLHand] &&
                  !o[static_cast<std::size_t>(finger(1, 1, 0))] && !o[sLUpperArm], "it lays over the keyed finger alone");
        }
        if (danceFile.motions.size() == 1 && fistFile.motions.size() == 1) {
            std::map<std::string, const Motion*> motions{{"dance", danceFile.motions[0].get()}, {"fist", fistFile.motions[0].get()}};
            const auto lookup = [&](const std::string& name) -> const Motion* {
                const auto it = motions.find(name);
                return it == motions.end() ? nullptr : it->second;
            };
            Pack pack;
            pack.roles = {{"Dancer"}};
            Clip under;
            under.motion = "dance";
            under.length = 4.f;
            under.blendIn = under.blendOut = 0.f;
            Clip over = under;
            over.motion = "fist";
            over.start = 1.f;
            over.length = 2.f;
            pack.clips = {under, over};
            const auto layers = roleAt(pack, 0, 2.0, lookup);
            check(layers.size() == 2 && !layers[0].overlay && layers[1].overlay && layers[0].weight == 1.f && layers[1].weight == 1.f,
                  "the dance plays in full under the pose");
            RoleSample both, alone;
            Pack plain = pack;
            plain.clips.pop_back();
            const bool sampled = sampleRole(pack, 0, layers, 1.f, lookup, both) && sampleRole(plain, 0, roleAt(plain, 0, 2.0, lookup), 1.f, lookup, alone);
            check(sampled, "both sample");
            const auto q = [](const Quat& v) { return XMVectorSet(v[0], v[1], v[2], v[3]); };
            const auto angle = [&](FXMVECTOR a, FXMVECTOR b) {
                return 2.f * std::acos(std::clamp(std::abs(XMVectorGetX(XMVector4Dot(a, b))), 0.f, 1.f)) * 57.29578f;
            };
            const auto bend = [&](const MotionSample& s, int slot, int parent) { return XMQuaternionMultiply(q(s.turn[slot]), XMQuaternionInverse(q(s.turn[parent]))); };
            MotionSample pose;
            sampleMotion(*fistFile.motions[0], 0.f, pose);
            const int first = finger(0, 1, 0), second = finger(0, 1, 1);
            const float armKept = angle(q(both.sample.turn[sLUpperArm]), q(alone.sample.turn[sLUpperArm]));
            const float handKept = angle(q(both.sample.turn[sLHand]), q(alone.sample.turn[sLHand]));
            const float knuckle = angle(bend(both.sample, first, sLHand), bend(pose, first, sLHand));
            const float middle = angle(bend(both.sample, second, first), bend(pose, second, first));
            const float otherHand = angle(q(both.sample.turn[finger(1, 1, 0)]), q(alone.sample.turn[finger(1, 1, 0)]));
            std::printf("overlay: arm %.2f deg, hand %.2f deg from the dance; knuckle %.2f, middle joint %.2f deg from the pose; other hand %.2f deg\n",
                        armKept, handKept, knuckle, middle, otherHand);
            check(armKept < .01f && handKept < .01f, "the raised arm and the hand stay the dance's");
            check(knuckle < .1f && middle < .1f, "the finger bends as the pose bends it, on the dance's hand");
            check(otherHand < .01f, "the other hand is left alone");
            const auto before = roleAt(pack, 0, .5, lookup);
            check(before.size() == 1 && !before[0].overlay, "before the pose only the dance plays");
            // Alone, the pose is a whole body.
            Pack single;
            single.roles = {{"Dancer"}};
            single.clips = {over};
            single.clips[0].start = 0.f;
            const auto lone = roleAt(single, 0, 1.0, lookup);
            check(lone.size() == 1 && !lone[0].overlay, "a pose alone plays as a whole body");
        }
        // Picked with its dance, the pose lies over the dance's character.
        const auto made = library::importFiles({home / L"Dance" / L"fist.vmd", home / L"Dance" / L"motion.vmd"}, true);
        check(made.error.empty() && made.pack.roles.size() == 1 && made.pack.clips.size() == 2 &&
              made.pack.clips[0].role == 0 && made.pack.clips[1].role == 0, "picked with its dance, the pose joins the dancer");
        check(made.note.find("lies over") != std::string::npos, "and the window says so");
        std::printf("%s\n", made.note.c_str());
        std::filesystem::remove_all(home, ignored);
    }
    if (failures) std::printf("%d checks failed\n", failures);
    else std::printf("MMD stage checks passed\n");
    return failures ? 1 : 0;
}
