#include "skyrim.h"

#include "json.h"
#include "lang.h"
#include "motion.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace faps::skyrim {
namespace {

std::string text(const json::Value& object, std::string_view key) {
    const auto* v = object.find(key);
    return v && v->isString() ? v->string : std::string();
}
float number(const json::Value& object, std::string_view key, float fallback = 0.f) {
    const auto* v = object.find(key);
    if (!v) return fallback;
    if (v->isNumber() && std::isfinite(v->number)) return float(v->number);
    if (v->isBool()) return v->boolean ? 1.f : 0.f;
    return fallback;
}
bool flag(const json::Value& object, std::string_view key) {
    const auto* v = object.find(key);
    return v && ((v->isBool() && v->boolean) || (v->isNumber() && v->number != 0.));
}

// A text field whatever the case of its key: OStim's scenes README spells "modpack", some packs "modPack".
std::string textAnyCase(const json::Value& object, std::string_view key) {
    if (const auto exact = text(object, key); !exact.empty()) return exact;
    for (const auto& [name, value] : object.object)
        if (value.isString() && name.size() == key.size() &&
            std::equal(name.begin(), name.end(), key.begin(), [](char a, char b) {
                return (a >= 'A' && a <= 'Z' ? char(a - 'A' + 'a') : a) == (b >= 'A' && b <= 'Z' ? char(b - 'A' + 'a') : b);
            }))
            return value.string;
    return {};
}

std::string readText(const std::filesystem::path& file, std::size_t limit) {
    std::error_code ignored;
    const auto where = longPath(file);
    const auto size = std::filesystem::file_size(where, ignored);
    if (ignored || size > limit) return {};
    std::ifstream in(where, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

}  // namespace

std::string lower(std::string_view value) {
    std::string out(value);
    for (auto& c : out) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

bool parseClipMedia(std::string_view source, ClipMedia& out, std::string& error) {
    json::Value root;
    if (!json::parse(source, root, error)) return false;
    const auto* faces = root.isObject() ? root.find("faces") : nullptr;
    const auto* sounds = root.isObject() ? root.find("sounds") : nullptr;
    if (!faces && !sounds) {
        error = TR_MARK("An HKX companion needs a faces or sounds array.");
        return false;
    }
    if ((faces && (!faces->isArray() || faces->array.size() > 256)) ||
        (sounds && (!sounds->isArray() || sounds->array.size() > 256))) {
        error = TR_MARK("Keep faces and sounds in arrays of at most 256 cues each.");
        return false;
    }
    const auto scalar = [](const json::Value& row, std::string_view key, float& target, float low, float high, bool required = false) {
        const auto* value = row.find(key);
        if (!value) return !required;
        if (!value->isNumber() || !std::isfinite(value->number) || value->number < low || value->number > high) return false;
        target = static_cast<float>(value->number);
        return true;
    };
    ClipMedia made;
    if (faces) for (const auto& row : faces->array) {
        FaceCue cue;
        if (row.isObject()) {
            cue.face = lower(text(row, "face"));
            cue.part = lower(text(row, "part"));
        }
        const auto* part = row.isObject() ? row.find("part") : nullptr;
        if (cue.face.empty() || (part && !part->isString()) ||
            !scalar(row, "start", cue.start, 0.f, 7200.f) || !scalar(row, "length", cue.length, .02f, 7200.f, true) ||
            !scalar(row, "strength", cue.strength, 0.f, 1.f) || !scalar(row, "fadeIn", cue.fadeIn, 0.f, cue.length) ||
            !scalar(row, "fadeOut", cue.fadeOut, 0.f, cue.length)) {
            // Translators: a cue is one entry of the JSON file beside a Skyrim animation: a face made, or a sound played, at a time.
            error = TR_SAY("Face cue {n} needs a face name, a length in seconds and valid timings.", {"n", made.faces.size() + 1});
            return false;
        }
        made.faces.push_back(std::move(cue));
    }
    if (sounds) {
        made.sounds.emplace();
        for (const auto& row : sounds->array) {
            ClipSound cue;
            if (row.isObject()) cue.file = text(row, "file");
            if (cue.file.empty() || !scalar(row, "start", cue.start, 0.f, 7200.f) ||
                !scalar(row, "length", cue.length, 0.f, 7200.f) || !scalar(row, "volume", cue.volume, 0.f, 1.f)) {
                error = TR_SAY("Sound cue {n} needs a filename beside the HKX and valid timings.", {"n", made.sounds->size() + 1});
                return false;
            }
            made.sounds->push_back(std::move(cue));
        }
    }
    out = std::move(made);
    return true;
}

bool isClipMediaPath(const std::filesystem::path& path) {
    return lower(path.extension().u8string()) == ".json" && lower(path.stem().extension().u8string()) == ".faps";
}

bool readClipMedia(const std::filesystem::path& clip, ClipMedia& out, std::string& error) {
    out = {};
    auto sidecar = clip;
    sidecar.replace_extension(L".faps.json");
    std::error_code failed;
    if (!std::filesystem::exists(longPath(sidecar), failed) && !failed) return true;
    auto source = readText(sidecar, std::size_t{1} << 20);
    if (source.compare(0, 3, "\xef\xbb\xbf") == 0) source.erase(0, 3);
    if (source.empty()) {
        error = TR_SAY("{file} could not be read or is larger than 1 MB.", {"file", sidecar.filename().u8string()});
        return false;
    }
    if (parseClipMedia(source, out, error)) return true;
    // Translators: a file's name, then what is wrong with it. Only the sign between them is yours.
    error = TR_SAY("{file} - {why}", {"file", sidecar.filename().u8string()}, lang::inner("why", error));
    return false;
}

std::size_t Scene::stageCount() const {
    std::size_t most = 0;
    for (const auto& a : actors) most = (std::max)(most, a.stages.size());
    return most;
}

float Scene::timerOf(std::size_t stage) const {
    for (const auto& s : stages)
        if (s.number == int(stage) + 1) return s.timer;
    return 0.f;
}

bool readSlal(std::string_view source, Category& out, std::string& error) {
    json::Value root;
    if (!json::parse(source, root, error)) return false;
    const auto* animations = root.isObject() ? root.find("animations") : nullptr;
    if (!animations || !animations->isArray()) {
        error = TR_MARK("This JSON is not a SexLab Animation Loader scene list (it has no \"animations\").");
        return false;
    }
    out = {};
    out.name = text(root, "name");
    for (const auto& a : animations->array) {
        if (!a.isObject()) continue;
        Scene scene;
        scene.id = text(a, "id");
        scene.name = text(a, "name");
        scene.tags = text(a, "tags");
        scene.sound = text(a, "sound");
        scene.creatureRace = text(a, "creature_race");
        scene.error = text(a, "error");
        if (const auto* actors = a.find("actors"); actors && actors->isArray())
            for (const auto& entry : actors->array) {
                if (!entry.isObject()) continue;
                Actor actor;
                actor.type = text(entry, "type");
                actor.race = text(entry, "race");
                actor.cum = int(number(entry, "add_cum"));
                if (const auto* stages = entry.find("stages"); stages && stages->isArray())
                    for (const auto& s : stages->array) {
                        if (!s.isObject()) continue;
                        Stage stage;
                        stage.event = text(s, "id");
                        stage.forward = number(s, "forward");
                        stage.side = number(s, "side");
                        stage.up = number(s, "up");
                        stage.rotate = number(s, "rotate");
                        stage.silent = flag(s, "silent");
                        stage.openMouth = flag(s, "open_mouth");
                        stage.strapOn = flag(s, "strap_on");
                        stage.hasSos = s.find("sos") != nullptr;
                        stage.sos = int(number(s, "sos"));
                        actor.stages.push_back(std::move(stage));
                    }
                scene.actors.push_back(std::move(actor));
            }
        if (const auto* stages = a.find("stages"); stages && stages->isArray())
            for (const auto& s : stages->array) {
                if (!s.isObject()) continue;
                scene.stages.push_back({int(number(s, "number")), (std::max)(0.f, number(s, "timer")), text(s, "sound")});
            }
        if (scene.id.empty() && scene.name.empty()) continue;
        if (scene.name.empty()) scene.name = scene.id;
        out.scenes.push_back(std::move(scene));
    }
    if (out.scenes.empty()) {
        error = TR_MARK("The scene list has no scenes.");
        return false;
    }
    return true;
}

std::unordered_map<std::string, FnisEntry> readFnisList(std::string_view source) {
    std::unordered_map<std::string, FnisEntry> found;
    std::size_t at = 0;
    while (at < source.size()) {
        auto end = source.find('\n', at);
        if (end == source.npos) end = source.size();
        std::string_view line = source.substr(at, end - at);
        at = end + 1;
        std::vector<std::string> words;
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
            std::size_t j = i;
            while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r') ++j;
            if (j > i) words.emplace_back(line.substr(i, j - i));
            i = j;
        }
        // "<type> [-options] <event> <file>.hkx [objects]"; titles (') and the version line are skipped.
        if (words.size() < 3 || words[0][0] == '\'' || lower(words[0]) == "version") continue;
        std::size_t k = 1;
        while (k < words.size() && words[k][0] == '-') ++k;
        if (k + 1 >= words.size()) continue;
        const auto& file = words[k + 1];
        if (file.size() < 5 || lower(file.substr(file.size() - 4)) != ".hkx") continue;
        FnisEntry entry{file, {words.begin() + std::ptrdiff_t(k + 2), words.end()}};
        found[lower(words[k])] = std::move(entry);
    }
    return found;
}

Clips findClips(const std::filesystem::path& sceneList) {
    Clips clips;
    std::error_code ignored;
    // SLAnims\json\x.json in a pack's folder, or in Skyrim's Data: the clips are under meshes beside SLAnims.
    std::filesystem::path animations, data;
    for (auto folder = sceneList.parent_path(); !folder.empty(); folder = folder.parent_path()) {
        const auto candidate = folder / L"meshes" / L"actors" / L"character" / L"animations";
        if (std::filesystem::is_directory(candidate, ignored)) {
            animations = candidate;
            data = folder;
            break;
        }
        if (folder == folder.root_path()) break;
    }
    if (animations.empty()) return clips;
    // SexLab P+ installed over a SexLab pack replaces its FNIS lists with its own, which put the P+ file's prefix_hash
    // before every event; the SexLab pack's scene list still names them without it.
    std::vector<std::string> prefixes;
    const auto registry = longPath(data / L"SKSE" / L"SexLab" / L"Registry" / L"Source");
    for (auto it = std::filesystem::directory_iterator(registry, ignored); !ignored && it != std::filesystem::directory_iterator();
         it.increment(ignored)) {
        if (!it->is_regular_file(ignored) || lower(it->path().filename().u8string()).find(".slsb.json") == std::string::npos) continue;
        std::ifstream in(it->path(), std::ios::binary);
        std::string head(16384, '\0');
        in.read(head.data(), std::streamsize(head.size()));
        head.resize(std::size_t(in.gcount()));
        auto at = head.find("\"prefix_hash\"");
        if (at == head.npos || (at = head.find(':', at)) == head.npos || (at = head.find('"', at)) == head.npos) continue;
        const auto end = head.find('"', at + 1);
        if (end != head.npos && end > at + 1 && end - at - 1 <= 16) prefixes.push_back(lower(head.substr(at + 1, end - at - 1)));
    }
    clips.folder = animations;
    animations = longPath(animations);
    std::unordered_map<std::string, std::filesystem::path> byName;
    std::unordered_map<std::string, bool> present;  // every clip's path, as key() makes it
    const auto key = [](const std::filesystem::path& path) { return lower(path.lexically_normal().generic_u8string()); };
    struct Listed {
        std::string event;
        std::filesystem::path file;
        std::vector<std::string> objects;
    };
    std::vector<Listed> listed;
    std::size_t seen = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(animations, std::filesystem::directory_options::skip_permission_denied, ignored);
         it != std::filesystem::recursive_directory_iterator() && seen < 400000; it.increment(ignored), ++seen) {
        if (ignored || !it->is_regular_file(ignored)) continue;
        const auto& path = it->path();
        const auto name = lower(path.filename().u8string());
        if (name.size() > 4 && name.substr(name.size() - 4) == ".hkx") {
            byName.emplace(name.substr(0, name.size() - 4), path);
            present.emplace(key(path), true);
            continue;
        }
        if (name.rfind("fnis_", 0) == 0 && name.size() > 9 && name.substr(name.size() - 9) == "_list.txt") {
            // Normal paths: OStim's lists reach out of this folder (..\..\..\..\0SA\...).
            for (auto& [event, entry] : readFnisList(readText(path, 8u << 20)))
                listed.push_back({event, (path.parent_path() / std::filesystem::u8path(entry.file)).lexically_normal(), std::move(entry.objects)});
        }
    }
    // Only clips that are there: a SexLab P+ patch brings FNIS lists naming the SexLab pack's clips without the clips.
    for (auto& entry : listed) {
        if (!present.count(key(entry.file)) && !std::filesystem::is_regular_file(longPath(entry.file), ignored)) continue;
        clips.byEvent[entry.event] = entry.file;
        if (!entry.objects.empty()) clips.objects[entry.event] = std::move(entry.objects);
    }
    if (!prefixes.empty()) {
        std::vector<std::pair<std::string, std::string>> plain;  // event without the prefix, event with it
        for (const auto& [event, path] : clips.byEvent)
            for (const auto& prefix : prefixes)
                if (event.size() > prefix.size() && event.compare(0, prefix.size(), prefix) == 0)
                    plain.emplace_back(event.substr(prefix.size()), event);
        for (const auto& [name, event] : plain) {
            const auto path = clips.byEvent.at(event);
            if (!clips.byEvent.emplace(name, path).second) continue;  // a list naming it plainly wins
            if (const auto objects = clips.objects.find(event); objects != clips.objects.end()) clips.objects.emplace(name, objects->second);
        }
    }
    for (auto& [name, path] : byName) clips.byEvent.emplace(name, path);
    return clips;
}

namespace {
std::vector<std::string> texts(const json::Value& object, std::string_view key) {
    std::vector<std::string> out;
    const auto* v = object.find(key);
    if (v && v->isArray())
        for (const auto& item : v->array) if (item.isString()) out.push_back(item.string);
    return out;
}
Offset offsetOf(const json::Value* v) {
    Offset o;
    if (!v || !v->isObject()) return o;
    o.x = number(*v, "x");
    o.y = number(*v, "y");
    o.z = number(*v, "z");
    o.r = number(*v, "r");
    return o;
}
}  // namespace

bool readOStimScene(std::string_view source, OStimScene& out, std::string& error) {
    json::Value root;
    if (!json::parse(source, root, error)) return false;
    const auto* speeds = root.isObject() ? root.find("speeds") : nullptr;
    const auto* actors = root.isObject() ? root.find("actors") : nullptr;
    if (!speeds || !speeds->isArray() || !actors || !actors->isArray()) {
        error = TR_MARK("This JSON is not an OStim scene (it has no \"speeds\" and \"actors\").");
        return false;
    }
    out = {};
    out.name = text(root, "name");
    out.modPack = textAnyCase(root, "modPack");
    out.destination = text(root, "destination");
    out.furniture = text(root, "furniture");
    out.length = (std::max)(0.f, number(root, "length"));
    out.defaultSpeed = int(number(root, "defaultSpeed"));
    out.tags = texts(root, "tags");
    for (const auto& s : speeds->array)
        if (s.isObject() && !text(s, "animation").empty()) out.speeds.push_back({text(s, "animation"), number(s, "playbackSpeed", 1.f)});
    for (const auto& a : actors->array) {
        if (!a.isObject()) continue;
        OStimActor actor;
        actor.sex = lower(text(a, "intendedSex"));
        actor.hasSosBend = a.find("sosBend") != nullptr;
        actor.sosBend = int(number(a, "sosBend"));
        actor.scale = number(a, "scale", 1.f);
        actor.feetOnGround = a.find("feetOnGround") ? flag(a, "feetOnGround") : true;
        actor.tags = texts(a, "tags");
        out.actors.push_back(std::move(actor));
    }
    if (const auto* actions = root.find("actions"); actions && actions->isArray())
        for (const auto& a : actions->array) {
            if (!a.isObject()) continue;
            out.actions.push_back({lower(text(a, "type")), int(number(a, "actor")), a.find("target") ? int(number(a, "target")) : -1,
                                   a.find("performer") ? int(number(a, "performer")) : -1, flag(a, "muted")});
        }
    if (const auto* navigations = root.find("navigations"); navigations && navigations->isArray())
        for (const auto& n : navigations->array)
            if (n.isObject() && !text(n, "destination").empty()) out.leadsTo.push_back(text(n, "destination"));
    if (out.speeds.empty() || out.actors.empty()) {
        error = TR_MARK("The OStim scene has no animation or no actors.");
        return false;
    }
    if (out.name.empty()) out.name = out.speeds.front().animation;
    return true;
}

std::vector<const SlsbStage*> SlsbScene::path() const {
    std::vector<const SlsbStage*> out;
    const auto find = [&](const std::string& id) -> const SlsbStage* {
        for (const auto& s : stages) if (s.id == id) return &s;
        return nullptr;
    };
    for (const auto* stage = find(root.empty() && !stages.empty() ? stages.front().id : root); stage && out.size() < stages.size();) {
        if (std::find(out.begin(), out.end(), stage) != out.end()) break;
        out.push_back(stage);
        stage = stage->next.empty() ? nullptr : find(stage->next.front());
    }
    return out;
}

bool SlsbScene::branches() const {
    return std::any_of(stages.begin(), stages.end(), [](const SlsbStage& s) { return s.next.size() > 1; });
}

bool readSlsb(std::string_view source, SlsbPack& out, std::string& error) {
    json::Value root;
    if (!json::parse(source, root, error)) return false;
    const auto* scenes = root.isObject() ? root.find("scenes") : nullptr;
    if (!scenes || !scenes->isObject()) {
        error = TR_MARK("This JSON is not a SexLab P+ scene file (it has no \"scenes\").");
        return false;
    }
    out = {};
    out.name = text(root, "pack_name");
    out.author = text(root, "pack_author");
    out.prefix = text(root, "prefix_hash");
    for (const auto& [id, s] : scenes->object) {
        if (!s.isObject()) continue;
        SlsbScene scene;
        scene.id = text(s, "id").empty() ? id : text(s, "id");
        scene.name = text(s, "name");
        scene.root = text(s, "root");
        scene.tags = texts(s, "tags");
        if (const auto* furniture = s.find("furniture"); furniture && furniture->isObject()) {
            scene.furniture = texts(*furniture, "furni_types");
            scene.furnitureOffset = offsetOf(furniture->find("offset"));
        }
        if (const auto* positions = s.find("positions"); positions && positions->isArray())
            for (const auto& p : positions->array) {
                if (!p.isObject()) continue;
                SlsbPosition position;
                if (const auto* sex = p.find("sex"); sex && sex->isObject()) {
                    position.male = flag(*sex, "male");
                    position.female = flag(*sex, "female");
                    position.futa = flag(*sex, "futa");
                }
                position.race = text(p, "race");
                position.scale = number(p, "scale", 1.f);
                position.submissive = flag(p, "submissive");
                scene.positions.push_back(std::move(position));
            }
        if (const auto* stages = s.find("stages"); stages && stages->isArray())
            for (const auto& st : stages->array) {
                if (!st.isObject()) continue;
                SlsbStage stage;
                stage.id = text(st, "id");
                stage.name = text(st, "name");
                stage.tags = texts(st, "tags");
                if (const auto* extra = st.find("extra"); extra && extra->isObject()) stage.fixedLength = (std::max)(0.f, number(*extra, "fixed_len"));
                if (const auto* positions = st.find("positions"); positions && positions->isArray())
                    for (const auto& p : positions->array) {
                        if (!p.isObject()) continue;
                        SlsbStagePosition position;
                        position.events = texts(p, "event");
                        position.objects = text(p, "anim_obj");
                        position.offset = offsetOf(p.find("offset"));
                        position.climax = flag(p, "climax");
                        position.tags = texts(p, "tags");
                        if (const auto* strip = p.find("strip_data"); strip && strip->isObject()) {
                            position.stripEverything = flag(*strip, "everything");
                            position.stripNothing = flag(*strip, "nothing");
                        }
                        stage.positions.push_back(std::move(position));
                    }
                scene.stages.push_back(std::move(stage));
            }
        if (const auto* graph = s.find("graph"); graph && graph->isObject())
            for (const auto& [stageId, node] : graph->object)
                for (auto& stage : scene.stages)
                    if (stage.id == stageId && node.isObject()) stage.next = texts(node, "dest");
        if (scene.name.empty()) scene.name = scene.id;
        if (!scene.stages.empty()) out.scenes.push_back(std::move(scene));
    }
    if (out.scenes.empty()) {
        error = TR_MARK("The P+ file has no scenes.");
        return false;
    }
    return true;
}

SceneFile sceneFileKind(const std::filesystem::path& file) {
    const auto source = readText(file, 64u << 20);
    if (source.empty()) return SceneFile::none;
    json::Value root;
    std::string error;
    if (!json::parse(source, root, error) || !root.isObject()) return SceneFile::none;
    if (const auto* scenes = root.find("scenes"); scenes && scenes->isObject()) return SceneFile::slsb;
    if (const auto* speeds = root.find("speeds"); speeds && speeds->isArray() && root.find("actors")) return SceneFile::ostim;
    if (const auto* animations = root.find("animations"); animations && animations->isArray() && !animations->array.empty()) {
        const auto& first = animations->array.front();
        if (first.isObject() && (first.find("actors") || first.find("error"))) return SceneFile::slal;
    }
    return SceneFile::none;
}

bool looksLikeSlal(const std::filesystem::path& file) {
    const auto source = readText(file, 32u << 20);
    if (source.empty()) return false;
    json::Value root;
    std::string error;
    if (!json::parse(source, root, error) || !root.isObject()) return false;
    const auto* animations = root.find("animations");
    if (!animations || !animations->isArray() || animations->array.empty()) return false;
    const auto& first = animations->array.front();
    return first.isObject() && (first.find("actors") || first.find("error"));
}

}
