// Skyrim animations (.hkx): the Havok reader refuses what is not a readable file, and thousands of damaged copies of a
// real one, without reading past its data; and, where Skyrim Special Edition is installed, its own clips import on its
// own skeleton as the bodies they show. Skyrim's files cannot ship with F.A.P.S, so on a computer without Skyrim the
// second half says so and passes. Pass more .hkx files or folders to import every one of them as well.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../core/hkx.h"
#include "../core/motion.h"
#include "../core/skyrim.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace faps;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

Bytes readAll(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), {});
}

std::filesystem::path skyrimData() {
    for (const auto* key : {L"SOFTWARE\\WOW6432Node\\Bethesda Softworks\\Skyrim Special Edition", L"SOFTWARE\\Bethesda Softworks\\Skyrim Special Edition"}) {
        wchar_t folder[1024]{};
        DWORD size = sizeof folder;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"installed path", RRF_RT_REG_SZ, nullptr, folder, &size) == ERROR_SUCCESS &&
            std::filesystem::exists(std::filesystem::path(folder) / L"Data"))
            return std::filesystem::path(folder) / L"Data";
    }
    const std::filesystem::path steam = L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Skyrim Special Edition\\Data";
    return std::filesystem::exists(steam) ? steam : std::filesystem::path();
}

template<class F> bool refuses(F&& read) {
    try {
        read();
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

// One two-frame uncompressed animation, with two annotation tracks and a repeated sound marker.
Bytes annotatedClip() {
    constexpr std::size_t names = 160, data = 224;
    constexpr unsigned local = 352, virtuals = local + 8 * 8, end = virtuals + 12;
    Bytes bytes(data + end, 0);
    const auto put = [&](std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); };
    const auto str = [&](std::size_t at, const char* value) { std::memcpy(bytes.data() + at, value, std::strlen(value)); };
    put(0, 0x57E0E057u);
    put(4, 0x10C0C010u);
    put(12, 8u);
    bytes[16] = 8;
    bytes[17] = 1;
    put(20, 2u);
    str(64, "__classnames__");
    put(84, unsigned(names));
    for (std::size_t at = 88; at <= 108; at += 4) put(at, unsigned(data - names));
    str(112, "__data__");
    put(132, unsigned(data));
    put(136, local);
    put(140, virtuals);
    put(144, virtuals);
    for (std::size_t at = 148; at <= 156; at += 4) put(at, end);
    str(names, "hkaInterleavedUncompressedAnimation");

    put(data + 20, 1.f);
    put(data + 24, 1u);
    put(data + 48, 2u);
    put(data + 64, 2u);
    put(data + 96, 3u);
    put(data + 120, 1u);
    put(data + 128, .25f);
    put(data + 144, 1.25f);
    put(data + 160, .5f);
    put(data + 176, .25f);
    str(data + 192, "SoUnDpLaY.Greeting");
    str(data + 224, "Footstep");
    put(data + 256 + 28, 1.f);
    put(data + 304 + 28, 1.f);
    const unsigned links[]{40, 80, 56, 256, 88, 128, 112, 176, 136, 192, 152, 192, 168, 224, 184, 192};
    put(data + local, links);
    return bytes;
}

// Where the pelvis and head stand, metres above the floor, at `share` of the way through.
float heightOf(const Motion& m, int slot, float share) {
    const auto frame = std::size_t(std::lround(share * float(m.frames - 1)));
    return m.places[frame * sFingers + std::size_t(slot)][1];
}

void importAll(const std::filesystem::path& where, int& read, int& refused) {
    std::error_code ignored;
    const auto one = [&](const std::filesystem::path& file) {
        const auto result = importMotion(file);
        if (result.motions.empty()) {
            ++refused;
            std::printf("  %s: %s\n", file.filename().u8string().c_str(), result.error.c_str());
        } else
            ++read;
    };
    if (std::filesystem::is_regular_file(where, ignored)) return one(where);
    for (const auto& entry : std::filesystem::recursive_directory_iterator(where, ignored))
        if (entry.is_regular_file(ignored) && _wcsicmp(entry.path().extension().c_str(), L".hkx") == 0) one(entry.path());
}

// Every scene file under a folder, by kind: how many scenes, how many of their actors' stage events have a clip, and a
// few that have none.
void checkScenes(const std::filesystem::path& where) {
    struct Tally { int files = 0, scenes = 0, events = 0, found = 0; std::vector<std::string> missing; };
    std::map<std::string, Tally> tallies;
    std::map<std::wstring, skyrim::Clips> cache;
    std::error_code ignored;
    for (auto it = std::filesystem::recursive_directory_iterator(longPath(where), ignored); it != std::filesystem::recursive_directory_iterator();
         it.increment(ignored)) {
        if (ignored || !it->is_regular_file(ignored) || _wcsicmp(it->path().extension().c_str(), L".json") != 0) continue;
        const auto& file = it->path();
        const auto kind = skyrim::sceneFileKind(file);
        if (kind == skyrim::SceneFile::none) continue;
        auto& clips = cache[file.parent_path().wstring()];
        if (clips.folder.empty()) clips = skyrim::findClips(file);
        std::ifstream in(file, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        std::string error;
        // prefix: a P+ pack's prefix_hash, which its own FNIS lists put before each event.
        const auto look = [&](Tally& t, const std::string& event, const std::string& prefix = {}) {
            ++t.events;
            if ((!prefix.empty() && clips.byEvent.count(skyrim::lower(prefix + event))) || clips.byEvent.count(skyrim::lower(event))) ++t.found;
            else if (t.missing.size() < 3) t.missing.push_back(event);
        };
        if (kind == skyrim::SceneFile::slal) {
            auto& t = tallies["SexLab (SLAL)"];
            ++t.files;
            skyrim::Category category;
            if (!skyrim::readSlal(text, category, error)) continue;
            for (const auto& scene : category.scenes) {
                if (std::any_of(scene.actors.begin(), scene.actors.end(), [](const skyrim::Actor& a) { return a.creature(); })) continue;
                ++t.scenes;
                for (const auto& actor : scene.actors)
                    for (const auto& stage : actor.stages) look(t, stage.event);
            }
        } else if (kind == skyrim::SceneFile::ostim) {
            auto& t = tallies["OStim"];
            ++t.files;
            skyrim::OStimScene scene;
            if (!skyrim::readOStimScene(text, scene, error)) continue;
            ++t.scenes;
            for (const auto& speed : scene.speeds)
                for (std::size_t i = 0; i < scene.actors.size(); ++i) look(t, speed.animation + "_" + std::to_string(i));
        } else {
            auto& t = tallies["SexLab P+"];
            ++t.files;
            skyrim::SlsbPack pack;
            if (!skyrim::readSlsb(text, pack, error)) continue;
            for (const auto& scene : pack.scenes) {
                if (std::any_of(scene.positions.begin(), scene.positions.end(), [](const skyrim::SlsbPosition& p) { return !p.human(); })) continue;
                ++t.scenes;
                for (const auto* stage : scene.path())
                    for (const auto& position : stage->positions)
                        if (!position.events.empty()) look(t, position.events.front(), pack.prefix);
            }
        }
    }
    for (const auto& [kind, t] : tallies) {
        std::printf("%s: %s, %d files, %d scenes for people, %d of %d actor stages have a clip", where.filename().u8string().c_str(),
                    kind.c_str(), t.files, t.scenes, t.found, t.events);
        for (const auto& m : t.missing) std::printf("; none for %s", m.c_str());
        std::printf("\n");
    }
}

}  // namespace

int main(int argc, char** argv) {
    // Nothing but noise, a header alone, a header cut short: each refused with a reason.
    check(refuses([] { hkx::readClip({}); }), "an empty file is refused");
    check(refuses([] { hkx::readClip(Bytes(4096, 0x5a)); }), "noise is refused");
    {
        Bytes header(64, 0);
        const unsigned magic[2]{0x57E0E057u, 0x10C0C010u};
        std::memcpy(header.data(), magic, 8);
        header[16] = 8;
        header[17] = 1;
        check(refuses([&] { hkx::readClip(header); }), "a header without sections is refused");
        header[16] = 4;
        check(refuses([&] { hkx::readSkeletons(header); }), "a 32-bit (Skyrim LE) file is refused");
    }

    {
        const auto marked = hkx::readClip(annotatedClip());
        check(marked.sampled && marked.sounds.size() == 1 && marked.sounds[0].id == "Greeting" && marked.sounds[0].start == .25f,
              "binary SoundPlay retains time, folds the event prefix and skips duplicates and out-of-range markers");
        skyrim::ClipMedia media;
        std::string error;
        check(skyrim::parseClipMedia(R"({"faces":[{"face":"HAPPY","length":1,"part":"eyes","start":0.2,"fadeIn":0.1}],
                                        "sounds":[{"file":"greeting.wav","start":0.3,"volume":0.6}]})", media, error) &&
              media.faces.size() == 1 && media.faces[0].face == "happy" && media.faces[0].part == "eyes" &&
              media.faces[0].start == .2f && media.faces[0].fadeIn == .1f && media.sounds && media.sounds->size() == 1 &&
              media.sounds->front().file == "greeting.wav" && media.sounds->front().start == .3f && media.sounds->front().volume == .6f,
              "companion faces and sounds retain source timing and lane values");
        check(skyrim::parseClipMedia(R"({"sounds":[]})", media, error) && media.sounds && media.sounds->empty(),
              "an explicit empty sound list disables same-name audio");
        check(!skyrim::parseClipMedia(R"({"faces":[{"face":"happy","length":-1}]})", media, error), "negative cue length is refused");
        check(!skyrim::parseClipMedia(R"({"sounds":[{"file":"greeting.wav","start":"tomorrow"}]})", media, error),
              "a nonnumeric time is refused");
        check(skyrim::isClipMediaPath(L"Greeting.FAPS.JSON") && !skyrim::isClipMediaPath(L"Scene.slsb.json"),
              "a companion can be distinguished from a Skyrim scene file");
    }

    // SexLab Animation Loader's scene lists and FNIS lists, as its generator writes them.
    {
        const char* list = R"({"name": "Test Pack", "animations": [
            {"id": "TP_Duo", "name": "Duo", "tags": "Vaginal,MF", "sound": "Squishing",
             "actors": [{"type": "Female", "add_cum": 1, "stages": [{"id": "TP_Duo_A1_S1", "open_mouth": true},
                                                                     {"id": "TP_Duo_A1_S2", "forward": 3.5, "sos": 2}]},
                        {"type": "Male", "stages": [{"id": "TP_Duo_A2_S1", "side": -4, "rotate": 180, "silent": true},
                                                    {"id": "TP_Duo_A2_S2", "up": 10, "strap_on": false}]}],
             "stages": [{"number": 2, "timer": 12.5}]},
            {"id": "TP_Wolf", "name": "Wolf", "creature_race": "Wolves",
             "actors": [{"type": "CreatureMale", "race": "Wolves", "stages": [{"id": "TP_Wolf_A1_S1"}]}]},
            {"id": "TP_Bad", "name": "Bad", "error": "missing stage"}]})";
        skyrim::Category category;
        std::string error;
        check(skyrim::readSlal(list, category, error), "a scene list is read");
        check(category.name == "Test Pack" && category.scenes.size() == 3, "its scenes are all listed");
        if (category.scenes.size() == 3) {
            const auto& duo = category.scenes[0];
            check(duo.actors.size() == 2 && duo.stageCount() == 2, "a duo has two actors over two stages");
            check(duo.actors[0].female() && !duo.actors[1].female() && duo.actors[0].cum == 1, "actors keep their sex and cum");
            check(duo.actors[0].stages[0].openMouth && duo.actors[1].stages[0].silent, "stage flags are read");
            check(duo.actors[1].stages[0].side == -4.f && duo.actors[1].stages[0].rotate == 180.f &&
                  duo.actors[0].stages[1].forward == 3.5f && duo.actors[1].stages[1].up == 10.f, "stage offsets are read");
            check(duo.actors[0].stages[1].hasSos && duo.actors[0].stages[1].sos == 2 && !duo.actors[0].stages[0].hasSos, "the schlong's bend is read");
            check(duo.timerOf(1) == 12.5f && duo.timerOf(0) == 0.f, "stage timers are read by number");
            check(category.scenes[1].actors[0].creature(), "a creature is known as one");
            check(!category.scenes[2].error.empty(), "a broken entry keeps its error");
        }
        check(!skyrim::readSlal(R"({"name": "x"})", category, error), "JSON without animations is refused");
        check(!skyrim::readSlal("{", category, error), "broken JSON is refused");
        const auto fnis = skyrim::readFnisList(
            "Version V1.0\r\n\r\n' TP_Duo\r\ns TP_Duo_A1_S1 TP_Duo_A1_S1.hkx\r\n+ TP_Duo_A1_S2 TP_Duo_A1_S2.HKX\r\n"
            "s -o TP_Pillow_A1_S1 pillow\\TP_Pillow_A1_S1.hkx AnimObjectPillow\r\nb -a,Tn Loop_Event loop.hkx\r\njunk\r\n");
        check(fnis.size() == 4, "every clip line of an FNIS list is read");
        check(fnis.count("tp_duo_a1_s2") && fnis.at("tp_duo_a1_s2").file == "TP_Duo_A1_S2.HKX", "events are found in any case");
        check(fnis.count("tp_pillow_a1_s1") && fnis.at("tp_pillow_a1_s1").objects.size() == 1, "animated objects are kept");
        check(fnis.count("loop_event") && fnis.at("loop_event").file == "loop.hkx", "options before the event are skipped");
    }

    // OStim NG scenes and SexLab P+ scene files, as their packs write them.
    {
        const char* ostim = R"({"name": "Sitting", "modPack": "Test", "length": 2, "defaultSpeed": 0, "tags": ["sitting"],
            "speeds": [{"animation": "_S-Sit_S1", "playbackSpeed": 1}, {"animation": "_S-Sit_S2", "playbackSpeed": 1.5}],
            "actors": [{"type": "npc", "intendedSex": "Male", "sosBend": 2, "scale": 1.03, "feetOnGround": false},
                       {"type": "npc", "intendedSex": "any"}],
            "actions": [{"type": "Kissing", "actor": 1, "target": 0}],
            "navigations": [{"destination": "Stand", "priority": 1}], "furniture": "bench"})";
        skyrim::OStimScene scene;
        std::string error;
        check(skyrim::readOStimScene(ostim, scene, error), "an OStim scene is read");
        check(scene.speeds.size() == 2 && scene.speeds[1].playbackSpeed == 1.5f, "its speeds are read");
        check(scene.actors.size() == 2 && scene.actors[0].sex == "male" && !scene.actors[0].feetOnGround && scene.actors[1].feetOnGround,
              "its actors keep their sex and footing");
        check(scene.actors[0].hasSosBend && scene.actors[0].sosBend == 2 && !scene.actors[1].hasSosBend, "the schlong's bend is read");
        check(scene.actions.size() == 1 && scene.actions[0].type == "kissing" && scene.actions[0].target == 0, "actions are read");
        check(scene.furniture == "bench" && scene.leadsTo.size() == 1 && !scene.transition(), "furniture and navigation are read");
        check(!skyrim::readOStimScene(R"({"name": "x"})", scene, error), "JSON without speeds is refused");

        const char* slsb = R"({"pack_name": "P", "pack_author": "A", "prefix_hash": "rfl8", "scenes": {"abc": {"id": "abc", "name": "Duo", "root": "s1",
            "furniture": {"furni_types": ["None"], "offset": {"x": 0, "y": 0, "z": 0, "r": 0}},
            "positions": [{"sex": {"male": false, "female": true}, "race": "Human"}, {"sex": {"male": true}, "race": "Human"}],
            "stages": [{"id": "s1", "positions": [{"event": ["E_A1_S1"], "offset": {"x": 1, "y": -45, "z": 2, "r": 90}},
                                                  {"event": ["E_A2_S1"], "climax": true}], "extra": {"fixed_len": 0}},
                       {"id": "s2", "positions": [{"event": ["E_A1_S2"]}, {"event": ["E_A2_S2"]}], "extra": {"fixed_len": 6.5}},
                       {"id": "s3", "positions": [{"event": ["E_A1_S3"]}, {"event": ["E_A2_S3"]}]}],
            "graph": {"s1": {"dest": ["s2", "s3"]}, "s2": {"dest": ["s1"]}, "s3": {"dest": []}}},
            "wolf": {"id": "wolf", "name": "Wolf", "root": "w1", "positions": [{"sex": {"male": true}, "race": "Wolves"}],
                     "stages": [{"id": "w1", "positions": [{"event": ["W_A1_S1"]}]}]}}})";
        skyrim::SlsbPack pack;
        check(skyrim::readSlsb(slsb, pack, error), "a P+ scene file is read");
        check(pack.name == "P" && pack.author == "A" && pack.scenes.size() == 2, "its scenes are all listed");
        check(pack.prefix == "rfl8", "the prefix its FNIS lists put before each event is read");
        if (pack.scenes.size() == 2) {
            const auto& duo = pack.scenes[0];
            check(duo.positions[0].female && !duo.positions[0].male && duo.positions[1].male && duo.positions[0].human(), "positions keep their sex");
            const auto path = duo.path();
            check(path.size() == 2 && path[0]->id == "s1" && path[1]->id == "s2", "the stages follow the first way on, each once");
            check(duo.branches(), "a stage with two ways on is a branch");
            check(path[0]->positions[0].offset.y == -45.f && path[0]->positions[0].offset.r == 90.f && path[0]->positions[1].climax,
                  "offsets and climaxes are read");
            check(path[1]->fixedLength == 6.5f, "a fixed length is read");
            check(!pack.scenes[1].positions[0].human(), "a creature position is known as one");
        }
    }

    // SexLab P+ installed over a SexLab pack: its FNIS lists put its prefix_hash before every event, and both the P+
    // file and the SexLab pack's own scene list (which names them plainly) still find their clips.
    {
        std::error_code ignored;
        const auto root = std::filesystem::temp_directory_path() / (L"faps_hkx_prefix_test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(root, ignored);
        const auto anims = root / L"meshes" / L"actors" / L"character" / L"animations" / L"Duo";
        const auto source = root / L"SKSE" / L"SexLab" / L"Registry" / L"Source";
        std::filesystem::create_directories(anims, ignored);
        std::filesystem::create_directories(source, ignored);
        std::filesystem::create_directories(root / L"SLAnims" / L"json", ignored);
        std::ofstream(anims / L"FNIS_Duo_List.txt") << "Version V1.0\r\nb -md rfl8E_A1_S1 E_A1_S1.hkx\r\nb -md rfl8E_A2_S1 E_A2_S1.hkx\r\n"
                                                       "b Plain_A1_S1 Plain.hkx\r\nb rfl8Plain_A1_S1 Other.hkx\r\nb Gone_A1_S1 Gone.hkx\r\n";
        for (const auto* clip : {L"E_A1_S1.hkx", L"E_A2_S1.hkx", L"Plain.hkx", L"Other.hkx"}) std::ofstream(anims / clip) << "x";
        std::ofstream(source / L"Duo.slsb.json") << R"({"version": 4, "pack_name": "Duo", "pack_author": "A", "prefix_hash": "rfl8", "scenes": {}})";
        const auto fromSlal = skyrim::findClips(root / L"SLAnims" / L"json" / L"Duo.json");
        const auto fromSlsb = skyrim::findClips(source / L"Duo.slsb.json");
        for (const auto* clips : {&fromSlal, &fromSlsb}) {
            check(clips->byEvent.count("e_a1_s1") && clips->byEvent.at("e_a1_s1").filename() == L"E_A1_S1.hkx",
                  "an event named without P+'s prefix finds its clip");
            check(clips->byEvent.count("rfl8e_a2_s1"), "the prefixed event is kept too");
            check(clips->byEvent.count("plain_a1_s1") && clips->byEvent.at("plain_a1_s1").filename() == L"Plain.hkx",
                  "an event the lists name plainly keeps its own clip");
            check(!clips->byEvent.count("gone_a1_s1"), "a listed clip that is not there is not found");
        }
        std::filesystem::remove_all(root, ignored);
    }

    // Blender's Rigify, as its exports lay it out: the trunk numbered DEF-spine (the hips) to DEF-spine.006 (the head),
    // the limbs' deform bones hung off helper bones (ORG-) beside it, and control bones named like body parts (hips,
    // chest, head). One body, of deform bones: the hips control's spin is not the body's.
    {
        struct Bone { const char* name; int parent; float x, y, z; };
        const Bone bones[] = {
            {"root", -1, 0, 0, 0},
            {"DEF-spine", 0, 0, 1, 0}, {"DEF-spine.001", 1, 0, .1f, 0}, {"DEF-spine.002", 2, 0, .15f, 0}, {"DEF-spine.003", 3, 0, .15f, 0},
            {"DEF-spine.004", 4, 0, .15f, 0}, {"DEF-spine.005", 5, 0, .05f, 0}, {"DEF-spine.006", 6, 0, .05f, 0},
            {"ORG-spine", 0, 0, 1, 0},
            {"DEF-thigh.L", 8, .1f, 0, 0}, {"DEF-shin.L", 9, 0, -.45f, 0}, {"DEF-foot.L", 10, 0, -.45f, 0}, {"DEF-toe.L", 11, 0, -.05f, .12f},
            {"DEF-thigh.R", 8, -.1f, 0, 0}, {"DEF-shin.R", 13, 0, -.45f, 0}, {"DEF-foot.R", 14, 0, -.45f, 0}, {"DEF-toe.R", 15, 0, -.05f, .12f},
            {"ORG-spine.003", 0, 0, 1.4f, 0},
            {"DEF-shoulder.L", 17, .05f, 0, 0}, {"DEF-upper_arm.L", 18, .12f, 0, 0}, {"DEF-forearm.L", 19, .28f, 0, 0}, {"DEF-hand.L", 20, .25f, 0, 0},
            {"DEF-shoulder.R", 17, -.05f, 0, 0}, {"DEF-upper_arm.R", 22, -.12f, 0, 0}, {"DEF-forearm.R", 23, -.28f, 0, 0}, {"DEF-hand.R", 24, -.25f, 0, 0},
            {"torso", 0, 0, 1, 0}, {"hips", 26, 0, 0, 0}, {"chest", 26, 0, .3f, 0}, {"head", 26, 0, .6f, 0},
        };
        constexpr int count = static_cast<int>(sizeof bones / sizeof bones[0]), hipsBone = 1, hipsControl = 27;
        // Times 0 and 1 s; the hips 20 cm down; the hips control a quarter turn.
        const float data[] = {0, 1, 0, 1, 0, 0, .8f, 0, 0, 0, 0, 1, .7071068f, 0, 0, .7071068f};
        std::string bytes(reinterpret_cast<const char*>(data), sizeof data), base64;
        const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (std::size_t i = 0; i < bytes.size(); i += 3) {
            const std::size_t n = (std::min)(std::size_t(3), bytes.size() - i);
            unsigned v = static_cast<unsigned>(static_cast<unsigned char>(bytes[i])) << 16;
            if (n > 1) v |= static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 1])) << 8;
            if (n > 2) v |= static_cast<unsigned char>(bytes[i + 2]);
            base64 += digits[(v >> 18) & 63];
            base64 += digits[(v >> 12) & 63];
            base64 += n > 1 ? digits[(v >> 6) & 63] : '=';
            base64 += n > 2 ? digits[v & 63] : '=';
        }
        std::string nodes;
        for (int i = 0; i < count; ++i) {
            std::string children;
            for (int j = 0; j < count; ++j)
                if (bones[j].parent == i) children += (children.empty() ? "" : ",") + std::to_string(j);
            char node[256];
            std::snprintf(node, sizeof node, R"(%s{"name":"%s","translation":[%g,%g,%g]%s%s%s})", i ? "," : "", bones[i].name, bones[i].x,
                          bones[i].y, bones[i].z, children.empty() ? "" : ",\"children\":[", children.c_str(), children.empty() ? "" : "]");
            nodes += node;
        }
        const std::string gltf = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[)" + nodes +
            R"(],"buffers":[{"byteLength":64,"uri":"data:application/octet-stream;base64,)" + base64 +
            R"("}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":24},)"
            R"({"buffer":0,"byteOffset":32,"byteLength":32}],"accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR",)"
            R"("min":[0],"max":[1]},{"bufferView":1,"componentType":5126,"count":2,"type":"VEC3"},{"bufferView":2,"componentType":5126,)"
            R"("count":2,"type":"VEC4"}],"animations":[{"name":"bend","samplers":[{"input":0,"output":1},{"input":0,"output":2}],)"
            R"("channels":[{"sampler":0,"target":{"node":)" + std::to_string(hipsBone) + R"(,"path":"translation"}},)"
            R"({"sampler":1,"target":{"node":)" + std::to_string(hipsControl) + R"(,"path":"rotation"}}]}]})";
        const auto file = std::filesystem::temp_directory_path() / (L"faps_rigify_test-" + std::to_wstring(GetCurrentProcessId()) + L".gltf");
        std::ofstream(file, std::ios::binary) << gltf;
        const auto made = importMotion(file);
        std::filesystem::remove(file);
        check(made.error.empty() && made.motions.size() == 1, "a Rigify export is one body");
        if (made.motions.size() == 1) {
            const auto& m = *made.motions.front();
            check(m.has[sPelvis] && m.has[sSpine] && m.has[sSpine2] && m.has[sNeck] && m.has[sHead], "its numbered trunk is read");
            check(m.has[sLThigh] && m.has[sRFoot] && m.has[sLHand] && m.has[sRUpperArm], "its limbs are found beside the hips");
            const auto last = (m.frames - 1) * sFingers;
            check(m.frames > 1 && std::abs((m.places[last + sPelvis][1] - m.places[sPelvis][1]) + .2f) < .01f, "its hips move as its deform bone does");
            const auto& q0 = m.turns[m.column[sPelvis]];
            const auto& q1 = m.turns[(m.frames - 1) * m.columns + m.column[sPelvis]];
            check(std::abs(q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3]) > .999f, "the hips control's turn is not the body's");
        } else {
            std::printf("  (%s)\n", made.error.c_str());
        }
    }

    const auto data = skyrimData();
    const auto character = data / L"meshes" / L"actors" / L"character";
    const auto skeleton = character / L"character assets" / L"skeleton.hkx";
    const auto pipe = character / L"animations" / L"PipeSmoking" / L"pipesmokingcrosslegged.hkx";
    if (data.empty() || !std::filesystem::exists(skeleton)) {
        std::printf("Skyrim Special Edition is not installed here: its clips were not imported.\n");
    } else {
        const auto skeletons = hkx::readSkeletons(readAll(skeleton));
        check(skeletons.front().name == "NPC Root [Root]" && skeletons.front().bones.size() >= 99, "Skyrim's body skeleton is read first");
        for (const auto& s : skeletons) check(s.bones.size() == s.parents.size() && s.bones.size() == s.rest.size(), "a skeleton's parts agree");

        if (std::filesystem::exists(pipe)) {
            // Damaged copies: refused or read, never read past.
            const auto good = readAll(pipe);
            std::mt19937 random(7);
            int refusedCopies = 0;
            for (int copy = 0; copy < 3000; ++copy) {
                auto bad = good;
                const int flips = 1 + int(random() % 12);
                for (int i = 0; i < flips; ++i) bad[random() % bad.size()] = static_cast<unsigned char>(random());
                if (copy % 7 == 0) bad.resize(random() % bad.size());
                try {
                    const auto clip = hkx::readClip(bad);
                    for (std::size_t t = 0; t < clip.tracks(); t += 17) clip.at(t, clip.duration * .5);
                } catch (const std::runtime_error&) {
                    ++refusedCopies;
                }
            }
            std::printf("3000 damaged copies of a clip: %d refused, the rest read within their data.\n", refusedCopies);

            const auto file = importMotion(pipe);
            check(file.error.empty() && file.motions.size() == 1, "the pipe-smoking clip imports as one body");
            if (!file.motions.empty()) {
                const auto& m = *file.motions.front();
                check(m.leg > .6f && m.leg < 1.3f, "a Skyrim body's legs are a person's length in metres");
                check(std::abs(m.duration() - 9.1667f) < .05f, "the clip keeps its length");
                std::string missing;
                for (int slot = 0; slot < sCount; ++slot)
                    if (!m.has[std::size_t(slot)]) missing += std::string(" ") + slotName(slot);
                if (!missing.empty()) std::printf("joints not found on Skyrim's skeleton:%s\n", missing.c_str());
                check(m.has[sLUpperArm] && m.has[sRHand] && m.has[sLToe] && m.has[sHead], "Skyrim's bones are recognised by name");
                check(m.has[finger(0, 0, 0)] && m.has[finger(1, 4, 2)], "Skyrim's two-digit fingers are recognised");
                const float hips = heightOf(m, sPelvis, .5f), head = heightOf(m, sHead, .5f);
                std::printf("pipe smoking, cross-legged: pelvis %.2f m and head %.2f m above the floor\n", hips, head);
                check(hips < .35f && head > hips + .45f, "sitting cross-legged: hips on the floor, head upright above them");
            }
        }
        const auto yoke = character / L"animations" / L"ZaZAnimationPack" / L"ZapYokeMissionary02_A1_S2.hkx";
        if (std::filesystem::exists(yoke)) {
            const auto file = importMotion(yoke);
            check(!file.motions.empty(), "a two-character scene's first actor imports");
            if (!file.motions.empty()) {
                const auto& m = *file.motions.front();
                const float hips = heightOf(m, sPelvis, .5f), head = heightOf(m, sHead, .5f);
                std::printf("on her back in a yoke: pelvis %.2f m and head %.2f m above the floor\n", hips, head);
                check(hips < .4f && head < .4f, "lying on her back: hips and head near the floor");
            }
        }
        int read = 0, refused = 0;
        importAll(character / L"animations", read, refused);
        std::printf("Skyrim's own folder: %d clips imported, %d refused (each with its reason above)\n", read, refused);
        check(read > 0, "Skyrim's clips import");
    }
    // Folders after --scenes: every SexLab, P+ and OStim scene file in them, its events looked up as an import would.
    bool scenesOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--scenes") {
            scenesOnly = true;
            continue;
        }
        if (scenesOnly) {
            checkScenes(std::filesystem::u8path(argv[i]));
            continue;
        }
        int read = 0, refused = 0;
        importAll(std::filesystem::u8path(argv[i]), read, refused);
        std::printf("%s: %d imported, %d refused\n", argv[i], read, refused);
    }
    if (failures) {
        std::printf("%d Skyrim check(s) failed\n", failures);
        return 1;
    }
    std::printf("Skyrim checks passed\n");
    return 0;
}
