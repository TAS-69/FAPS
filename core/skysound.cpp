#include "skysound.h"

#include "json.h"
#include "lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <set>
#include <utility>

namespace faps::skyrim {
namespace {

constexpr std::size_t maxSoundFiles = 20000;     // files looked at under a framework's sound folder
constexpr std::size_t maxJsonFiles = 4096;       // OStim action or voice set files
constexpr std::uintmax_t maxJsonBytes = 1u << 20;  // one of them
constexpr std::uintmax_t maxIniBytes = 1u << 20;   // an OSoundtracks ini
constexpr std::size_t maxInis = 256;             // OSoundtracks inis in one root
constexpr std::size_t maxTracks = 4096;          // songs from every ini together
constexpr std::size_t maxItems = 256;            // aliases, tags, sounds or bones in one list
constexpr std::size_t maxText = 512;             // a name, key, tag or bone
constexpr std::size_t maxProblems = 64;
constexpr std::size_t maxSamples = 16384;        // samples a lap's signal is looked at with (more are thinned out)
constexpr std::size_t maxBeatRoles = 16;         // characters compared for beats
constexpr std::size_t maxActions = 256;          // a scene's actions looked at
constexpr std::size_t maxInputBeats = 100000;
constexpr std::size_t maxCues = 1024;            // cues in one stage's plan
constexpr double minLap = .25, maxLap = 7200.;   // stage laps a plan is made for, seconds
constexpr double minFile = .05, maxFile = 3600.;  // sound lengths a cue takes, seconds
constexpr double minBlock = .02;                 // the shortest block a pack keeps (core/pack.cpp tidy)
// The importer moves a block that starts in a lap's last 0.1 s (game/library.cpp addSceneSounds); a little over, for
// rounding, so the plan keeps clear of that itself.
constexpr double landing = .101;
constexpr double effectGap = 1.2;                // seconds between the starts of two effects on beats, at least
constexpr double effectShare = .9;               // an effect counts as finished when this much has played
constexpr double timerFirst = 3.5, timerGap = 3.5, timerSpread = 1.;  // SexLab P+'s effect timer (default delay 3 s)
constexpr double moanSnap = .6;                  // a moan waits this long for a beat
constexpr double eps = 1e-9;

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

bool sameText(std::string_view a, std::string_view b) { return a.size() == b.size() && lowerAscii(a) == lowerAscii(b); }

bool startsWithText(std::string_view text, std::string_view start) {
    return text.size() >= start.size() && sameText(text.substr(0, start.size()), start);
}

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// A path's extension in lower case with its dot, or "" when its name has none.
std::string extensionOf(std::string_view path) {
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos || path.find_first_of("\\/", dot) != std::string_view::npos) return {};
    return lowerAscii(path.substr(dot));
}

std::string nameOf(std::string_view path) {
    const auto slash = path.find_last_of("\\/");
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string stemOf(std::string_view path) {
    auto name = nameOf(path);
    const auto dot = name.rfind('.');
    if (dot != std::string::npos) name.resize(dot);
    return name;
}

std::string hex(std::uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    do {
        out.insert(out.begin(), digits[value & 15u]);
        value >>= 4;
    } while (value);
    return "0x" + out;
}

bool validUtf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        const std::size_t more = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 9;
        if (more == 9 || (more && i + more >= text.size())) return false;
        for (std::size_t k = 1; k <= more; ++k)
            if ((static_cast<unsigned char>(text[i + k]) >> 6) != 2) return false;
        i += more + 1;
    }
    return true;
}

std::size_t rootIndex(const Data& data, const Root* root) { return static_cast<std::size_t>(root - data.roots().data()); }

// A file the framework's root holds, read whole when it is no larger than `limit` (a loose file is measured first, so
// a huge one isn't read at all).
bool readSmall(const Root& root, std::string_view path, std::uintmax_t limit, std::string& out, std::string& error) {
    out.clear();
    const auto origin = root.origin(path);
    std::error_code failed;
    if (!origin.empty() && extensionOf(origin.u8string()) != ".bsa") {
        const auto size = std::filesystem::file_size(longFilePath(origin), failed);
        if (!failed && size > limit) {
            error = "It is too large.";
            return false;
        }
    }
    std::vector<unsigned char> bytes;
    if (!root.read(path, bytes, error)) return false;
    if (bytes.size() > limit) {
        error = "It is too large.";
        return false;
    }
    out.assign(bytes.begin(), bytes.end());
    return true;
}

// ---- SexLab -------------------------------------------------------------------------------------------------------

int soundRank(std::string_view path) {
    const auto type = extensionOf(path);
    return type == ".wav" ? 0 : type == ".xwm" ? 1 : type == ".fuz" ? 2 : -1;
}

// The sounds in each folder under `base`, one for each name: folder (relative to `base`) -> name without its extension
// -> file. A .wav is kept over an .xwm or .fuz of the same name (a loose copy beside an archived one).
using SoundFolders = std::map<std::string, std::map<std::string, std::string>>;
SoundFolders soundFolders(const Root& root, std::string_view base) {
    SoundFolders out;
    const auto prefix = dataPath(base) + "\\";
    const auto files = root.list(base);
    std::size_t seen = 0;
    for (const auto& file : files) {
        if (++seen > maxSoundFiles) break;
        if (file.size() <= prefix.size() || file.compare(0, prefix.size(), prefix) != 0 || soundRank(file) < 0) continue;
        const auto relative = std::string_view(file).substr(prefix.size());
        const auto slash = relative.rfind('\\');
        auto& kept = out[std::string(slash == std::string_view::npos ? std::string_view() : relative.substr(0, slash))][stemOf(relative)];
        if (kept.empty() || soundRank(file) < soundRank(kept)) kept = file;
    }
    return out;
}

std::vector<std::string> filesIn(const SoundFolders& folders, const std::string& folder) {
    std::vector<std::string> out;
    if (const auto found = folders.find(folder); found != folders.end())
        for (const auto& [stem, file] : found->second) out.push_back(file);
    return out;
}

std::string classicName(bool female, int number) {
    // SexLab P+'s names for them (its voice files and translations), but for the third, a light one; SexLab 1.6x used the
    // same voices.
    static const char* const females[] = {"Classic", "Breathy", "Light", "Stimulated", "Quiet", "Excitable", "Average", "Mature"};
    static const char* const males[] = {"Neutral", "Calm", "Rough", "Average"};
    if (female && number >= 1 && number <= 8) return females[number - 1];
    if (!female && number >= 1 && number <= 4) return males[number - 1];
    return "Voice " + std::to_string(number);
}

// P+'s female styles, in the order its menu lists them, with the names it shows. "Rebellious" is left out: it is the
// same recordings as Flat. "Warrior" too: its sounds point at Rebellious2's.
struct StyleName {
    const char* folder;
    const char* name;
};
constexpr StyleName styleNames[] = {{"flat", "Flat"},   {"rough", "Rough"},         {"seductive", "Seductive"},
                                    {"shy", "Shy"},     {"shy 2", "Shy (Alt)"},     {"rebellious2", "Rebellious (Alt)"}};

std::string styleName(const std::string& folder) {
    for (const auto& style : styleNames)
        if (folder == style.folder) return style.name;
    std::string out = folder;  // another voice pack's style: its folder's name, words capitalised
    for (std::size_t i = 0; i < out.size(); ++i)
        if (out[i] >= 'a' && out[i] <= 'z' && (i == 0 || out[i - 1] == ' ')) out[i] = char(out[i] - 'a' + 'A');
    return out;
}

// "vfemalemoan01" -> 1 (female), "vmalemoan03" -> 3 (male); 0 when it isn't a classic voice's folder.
int classicNumber(std::string_view folder, bool& female) {
    std::string_view digits;
    if (folder.rfind("vfemalemoan", 0) == 0) {
        female = true;
        digits = folder.substr(11);
    } else if (folder.rfind("vmalemoan", 0) == 0) {
        female = false;
        digits = folder.substr(9);
    }
    if (digits.empty() || digits.size() > 3 || digits.find_first_not_of("0123456789") != std::string_view::npos) return 0;
    return std::stoi(std::string(digits));
}

// ---- OStim's json -------------------------------------------------------------------------------------------------

// A key in any case: OStim's own reader is not fussy about it either.
const json::Value* field(const json::Value* object, std::string_view key) {
    if (!object || !object->isObject()) return nullptr;
    for (const auto& [name, value] : object->object)
        if (sameText(name, key)) return &value;
    return nullptr;
}

bool flag(const json::Value* object, std::string_view key) {
    const auto* value = field(object, key);
    return value && value->isBool() && value->boolean;
}

// A number of milliseconds as seconds; 0 when missing or out of reason.
float milliseconds(const json::Value* object, std::string_view key) {
    const auto* value = field(object, key);
    if (!value || !value->isNumber() || !std::isfinite(value->number) || value->number <= 0. || value->number > 3600000.) return 0.f;
    return static_cast<float>(value->number / 1000.);
}

std::string word(const json::Value* value) {
    if (!value || !value->isString() || value->string.size() > maxText) return {};
    return lowerAscii(trim(value->string));
}

// A string or a list of them, lower case, as OStim reads them.
std::vector<std::string> words(const json::Value* value) {
    std::vector<std::string> out;
    if (value && value->isString()) {
        if (auto one = word(value); !one.empty()) out.push_back(std::move(one));
    } else if (value && value->isArray()) {
        for (const auto& item : value->array) {
            if (out.size() >= maxItems) break;
            if (auto one = word(&item); !one.empty()) out.push_back(std::move(one));
        }
    }
    return out;
}

// {"mod": "OStim.esp", "formid": "0xE14"}: the form id in hexadecimal (with or without 0x), or a plain number.
std::optional<OStimForm> formOf(const json::Value* value) {
    const auto* mod = field(value, "mod");
    const auto* id = field(value, "formid");
    if (!mod || !id || !mod->isString()) return std::nullopt;
    OStimForm out;
    out.plugin = std::string(trim(mod->string));
    if (out.plugin.empty() || out.plugin.size() > 260 || out.plugin.find_first_of("\\/:*?\"<>|") != std::string::npos) return std::nullopt;
    if (id->isNumber()) {
        if (!std::isfinite(id->number) || id->number < 0. || id->number > 4294967295. || std::floor(id->number) != id->number) return std::nullopt;
        out.id = static_cast<std::uint32_t>(id->number);
        return out;
    }
    if (!id->isString()) return std::nullopt;
    auto digits = trim(id->string);
    if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) digits.remove_prefix(2);
    if (digits.empty() || digits.size() > 8 || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string_view::npos) return std::nullopt;
    out.id = static_cast<std::uint32_t>(std::stoul(std::string(digits), nullptr, 16));
    return out;
}

OStimRole roleOf(const json::Value* value) {
    OStimRole out;
    out.moan = flag(value, "moan");
    out.muffled = flag(value, "muffled");
    return out;
}

// A list of objects, or one object on its own.
std::vector<const json::Value*> objects(const json::Value* value) {
    std::vector<const json::Value*> out;
    if (value && value->isObject()) out.push_back(value);
    if (value && value->isArray())
        for (const auto& item : value->array) {
            if (out.size() >= maxItems) break;
            if (item.isObject()) out.push_back(&item);
        }
    return out;
}

// A reaction set's sounds: a list of sound sets ({"sound": form, "condition": ..., "moanIntervalOverride": ...}), or
// forms on their own.
void soundSets(const json::Value* value, std::vector<OStimVoiceSound>& out) {
    for (const auto* item : objects(value)) {
        OStimVoiceSound sound;
        if (auto form = formOf(item)) {
            sound.sound = std::move(*form);
        } else if (auto inside = formOf(field(item, "sound"))) {
            sound.sound = std::move(*inside);
            const auto* condition = field(item, "condition");
            sound.conditional = condition && !condition->isNull();
            if (const auto* interval = field(item, "moanIntervalOverride");
                interval && interval->isNumber() && std::isfinite(interval->number) && interval->number > 0. && interval->number <= 600.)
                sound.interval = static_cast<float>(interval->number);
        } else {
            continue;
        }
        out.push_back(std::move(sound));
    }
}

// A reaction set ({"sound": [...], "soundMuffled": [...]}), or a form in its place as OStim's own default male set
// writes it.
void reaction(const json::Value* value, std::vector<OStimVoiceSound>& sounds, std::vector<OStimVoiceSound>& muffled) {
    if (!value) return;
    if (auto form = formOf(value)) {
        OStimVoiceSound sound;
        sound.sound = std::move(*form);
        sounds.push_back(std::move(sound));
        return;
    }
    soundSets(field(value, "sound"), sounds);
    soundSets(field(value, "soundMuffled"), muffled);
}

// The json files directly in a folder of a root, by name.
std::vector<std::string> jsonFiles(const Root& root, std::string_view folder) {
    std::vector<std::string> out;
    const auto prefix = dataPath(folder) + "\\";
    for (const auto& file : root.list(folder)) {
        if (out.size() >= maxJsonFiles) break;
        if (file.compare(0, prefix.size(), prefix) == 0 && file.find('\\', prefix.size()) == std::string::npos && extensionOf(file) == ".json")
            out.push_back(file);
    }
    return out;
}

// What F.A.P.S makes of an OStim action without OStim's table: names from OStim's own actions and their aliases.
enum class Known { other, penetration, oral, kiss, sex };
Known knownAction(std::string_view type) {
    static const std::set<std::string> penetration = {"vaginalsex", "sex", "analsex", "anal", "vaginaltailsex", "analtailsex",
                                                      "vaginaltoying", "analtoying", "vaginalfisting", "analfisting", "tribbing"};
    static const std::set<std::string> oral = {"blowjob", "bj", "bjob", "blowj", "suckingdick", "suckingpenis", "suckdick", "suckpenis",
                                               "deepthroating", "deepthroat", "penilelicking", "lickingpenis", "testicularlicking",
                                               "vulvaleating", "cunnilingus", "clitoraleating", "vaginaleating", "vulvallicking",
                                               "lickingvagina", "anallicking", "rimjob", "suckingnipple", "suckingnipples", "lickingnipple"};
    static const std::set<std::string> kiss = {"kissing", "kiss", "frenchkissing"};
    static const std::set<std::string> sex = {"handjob", "hj", "handj", "footjob", "boobjob", "buttjob", "thighjob", "tailjob",
                                              "grindingpenis", "grindingthigh", "grindingfoot", "vaginalfingering", "analfingering",
                                              "femalemasturbation", "malemasturbation", "vulvalrubbing", "rubbingclitoris",
                                              "rubbingpenisagainstface"};
    const auto name = lowerAscii(trim(type));
    if (penetration.count(name)) return Known::penetration;
    if (oral.count(name)) return Known::oral;
    if (kiss.count(name)) return Known::kiss;
    if (sex.count(name)) return Known::sex;
    return Known::other;
}

bool penetrates(const std::vector<std::string>& tags) {
    return hasTag(tags, "vaginalpenetration") || hasTag(tags, "analpenetration") || hasTag(tags, "intercourse");
}

// The signal a bone-distance sound follows, from the bones it names on the action's actor.
Signal signalOf(const std::vector<std::string>& bones) {
    const auto any = [&](std::initializer_list<const char*> parts) {
        return std::any_of(bones.begin(), bones.end(), [&](const std::string& bone) {
            return std::any_of(parts.begin(), parts.end(), [&](const char* part) { return bone.find(part) != std::string::npos; });
        });
    };
    if (any({"finger", "hand"})) return Signal::hand;
    if (any({"head", "mouth", "tongue", "lip", "jaw"})) return Signal::mouth;
    if (any({"toe", "foot", "feet"})) return Signal::foot;  // OStim's footjob: "CME R Toe0 [RToe]"
    return Signal::pelvis;
}

// ---- OSoundtracks ---------------------------------------------------------------------------------------------------

void findSong(const Root& root, Soundtrack& track) {
    const auto missing = TR_SAY("The song \"{song}\" is not in {folder}.", {"song", track.name}, {"folder", (root.folder() / L"Sound" / L"OSoundtracks").u8string()});
    const auto ogg = TR_SAY("The song \"{song}\" is an OGG file, which F.A.P.S can't play. Save it as WAV or MP3 beside it.", {"song", track.name});
    const auto path = dataPath("sound\\osoundtracks\\" + track.name);
    if (!safeDataPath(path) || track.name.find(':') != std::string::npos) {
        track.problem = TR_SAY("\"{song}\" isn't a song's name.", {"song", track.name});
        return;
    }
    const auto type = extensionOf(path);
    if (type == ".wav" || type == ".mp3" || type == ".ogg") {
        if (!root.contains(path)) track.problem = missing;
        else if (type == ".ogg") track.problem = ogg;
        else track.file = path;
        return;
    }
    // No extension (or a dot inside the name): OSoundtracks tries WAV first.
    for (const char* other : {".wav", ".mp3"})
        if (root.contains(path + other)) {
            track.file = path + other;
            return;
        }
    track.problem = root.contains(path + ".ogg") ? ogg : missing;
}

// ---- Beats ----------------------------------------------------------------------------------------------------------

bool finitePoints(const std::vector<Point>& part) {
    return std::all_of(part.begin(), part.end(), [](const Point& p) { return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]); });
}

float apart(const Point& a, const Point& b) {
    const double x = double(a[0]) - b[0], y = double(a[1]) - b[1], z = double(a[2]) - b[2];
    return static_cast<float>(std::sqrt(x * x + y * y + z * z));
}

// The distance for a signal between two characters, sample by sample; empty when either lacks the parts.
std::vector<float> distanceOf(const RoleMotion& a, const RoleMotion& b, Signal signal) {
    const auto& to = b.pelvis;
    const auto count = to.size();
    if (count < 3 || !finitePoints(to)) return {};
    const auto usable = [&](const std::vector<Point>& part) { return part.size() == count && finitePoints(part); };
    std::vector<float> out(count);
    if (signal == Signal::hand || signal == Signal::foot) {  // whichever of the two is nearer
        const auto& lefts = signal == Signal::hand ? a.leftHand : a.leftFoot;
        const auto& rights = signal == Signal::hand ? a.rightHand : a.rightFoot;
        const bool left = usable(lefts), right = usable(rights);
        if (!left && !right) return {};
        for (std::size_t i = 0; i < count; ++i)
            out[i] = (std::min)(left ? apart(lefts[i], to[i]) : std::numeric_limits<float>::max(),
                                right ? apart(rights[i], to[i]) : std::numeric_limits<float>::max());
        return out;
    }
    const auto& from = signal == Signal::mouth ? a.head : a.pelvis;
    if (!usable(from)) return {};
    for (std::size_t i = 0; i < count; ++i) out[i] = apart(from[i], to[i]);
    return out;
}

// Whether `time` keeps minBeatGap from every time in `kept` (sorted), going round the lap.
bool clearOfBeats(const std::set<double>& kept, double time, double lap) {
    if (kept.empty()) return true;
    const auto next = kept.lower_bound(time);
    const double after = next != kept.end() ? *next : *kept.begin() + lap;
    const double before = next != kept.begin() ? *std::prev(next) : *kept.rbegin() - lap;
    return after - time >= minBeatGap - eps && time - before >= minBeatGap - eps;
}

// ---- Planning -------------------------------------------------------------------------------------------------------

// splitmix64: small, fast and the same on every machine, so imports come out the same.
struct Rng {
    std::uint64_t state = 0;
    std::uint64_t next() {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uniform() { return static_cast<double>(next() >> 11) * (1. / 9007199254740992.); }
    std::size_t below(std::size_t n) { return n ? static_cast<std::size_t>(next() % n) : 0; }
};

std::uint64_t mixSeed(std::uint64_t seed, std::uint64_t salt) {
    Rng rng{seed ^ (salt * 0xD6E8FEB86659FD93ull)};
    return rng.next();
}

// A list's items in a seeded shuffle, round and round, never the same twice in a row.
class Picker {
public:
    Picker(std::size_t count, std::uint64_t seed) : rng_{seed} {
        order_.resize(count);
        std::iota(order_.begin(), order_.end(), std::size_t(0));
        shuffle();
    }
    std::size_t peek() const { return order_[at_]; }
    void take() {
        last_ = order_[at_];
        if (++at_ == order_.size()) shuffle();
    }

private:
    void shuffle() {
        for (std::size_t i = order_.size(); i > 1; --i) std::swap(order_[i - 1], order_[rng_.below(i)]);
        if (order_.size() > 1 && order_.front() == last_) std::swap(order_.front(), order_[1 + rng_.below(order_.size() - 1)]);
        at_ = 0;
    }
    std::vector<std::size_t> order_;
    std::size_t at_ = 0, last_ = std::numeric_limits<std::size_t>::max();
    Rng rng_;
};

const std::vector<std::string>& noFiles() {
    static const std::vector<std::string> none;
    return none;
}

// The orgasm a character's voice makes: muffled when the mouth is busy (none where the voice has no muffled orgasm),
// else its orgasm set, or its hottest moans where it has none (SexLab's classic voices).
const std::vector<std::string>& orgasmOf(const Voice& voice, const PlanRole& role) {
    if (role.mouthBusy) return voice.muffledOrgasm;
    if (!voice.orgasm.empty()) return voice.orgasm;
    return voice.moans(Intensity::hot);
}

// Seconds as the caller gave them, kept to 0..600; `otherwise` when not a number.
double secondsOr(float value, double otherwise) {
    return std::isfinite(value) ? std::clamp(double(value), 0., 600.) : otherwise;
}

// A lap's beats in order, leaving out any that isn't a number or isn't in the lap.
std::vector<double> lapBeats(const std::vector<float>& times, double lap) {
    std::vector<double> out;
    for (std::size_t i = 0; i < times.size() && i < maxInputBeats; ++i)
        if (const double time = times[i]; std::isfinite(time) && time >= 0. && time < lap) out.push_back(time);
    std::sort(out.begin(), out.end());
    return out;
}

// The beats that come at least `least` and at most `most` (0: any) seconds after the beat before, going round the lap,
// as OStim times a bonedistance sound's strokes: from the last time the bones parted, whether that one played or not.
std::vector<double> strokesWithin(const std::vector<double>& beats, double lap, double least, double most) {
    std::vector<double> out;
    for (std::size_t i = 0; i < beats.size(); ++i) {
        const double stroke = i > 0 ? beats[i] - beats[i - 1] : beats[i] + lap - beats.back();
        if (stroke >= least - eps && (most <= 0. || stroke <= most + eps)) out.push_back(beats[i]);
    }
    return out;
}

// A lap's beats over the whole pattern, lap after lap.
std::vector<double> overPattern(const std::vector<double>& beats, double lap, int laps) {
    std::vector<double> out;
    out.reserve(beats.size() * std::size_t(laps));
    for (int k = 0; k < laps; ++k)
        for (const double time : beats) out.push_back(k * lap + time);
    return out;
}

}  // namespace

// ---- What plays ------------------------------------------------------------------------------------------------------

const char* effectName(Effect effect) {
    switch (effect) {
    case Effect::squish: return "squish";
    case Effect::suck: return "suck";
    case Effect::mix: return "mix";
    case Effect::squirt: return "squirt";
    default: return "none";
    }
}

const std::vector<std::string>& Voice::moans(Intensity intensity) const {
    using Set = const std::vector<std::string>*;
    std::array<Set, 3> order{&mild, &medium, &hot};
    if (intensity == Intensity::medium) order = {&medium, &mild, &hot};
    if (intensity == Intensity::hot) order = {&hot, &medium, &mild};
    for (const auto* set : order)
        if (!set->empty()) return *set;
    return mild;
}

// ---- SexLab ---------------------------------------------------------------------------------------------------------

std::vector<std::string> SexLabSounds::effect(Effect kind) const {
    switch (kind) {
    case Effect::squish: return squish;
    case Effect::suck: return suck;
    case Effect::squirt: return squirt;
    case Effect::mix: {
        auto out = squish;
        out.insert(out.end(), suck.begin(), suck.end());
        return out;
    }
    default: return {};
    }
}

SexLabSounds sexLabSounds(const Data& data) {
    SexLabSounds out;
    const std::string base = "sound\\fx\\sexlab";
    const auto* root = data.first(base);
    if (!root) return out;
    out.found = true;
    out.root = rootIndex(data, root);
    out.folder = root->folder();
    const auto folders = soundFolders(*root, base);

    for (auto& file : filesIn(folders, "fxsex01"))
        if (stemOf(file) != "002") out.squish.push_back(std::move(file));
    out.suck = filesIn(folders, "fxoral01");
    out.squirt = filesIn(folders, "fxorgasm01");

    // Classic voices, female first, by number.
    std::set<std::pair<bool, int>> classics;  // (male, number)
    for (const auto& entry : folders) {
        bool female = true;
        if (const int number = classicNumber(entry.first.substr(0, entry.first.find('\\')), female)) classics.insert({!female, number});
    }
    for (const auto& [male, number] : classics) {
        char folder[32];
        std::snprintf(folder, sizeof folder, male ? "vmalemoan%02d" : "vfemalemoan%02d", number);
        Voice voice;
        voice.name = classicName(!male, number);
        voice.folder = base + "\\" + folder;
        voice.female = !male;
        voice.classic = true;
        voice.mild = filesIn(folders, std::string(folder) + "\\mild");
        voice.medium = filesIn(folders, std::string(folder) + "\\medium");
        voice.hot = filesIn(folders, std::string(folder) + "\\hot");
        if (voice.hot.empty()) voice.hot = voice.medium;  // 05, 06 and 08 have no hot recordings: SexLab plays medium ones
        if (voice.mild.empty() && voice.medium.empty() && voice.hot.empty()) continue;
        out.voices.push_back(std::move(voice));
    }

    // P+'s styles: Low is mild and medium, High is hot, Muffled (with its own Orgasm inside) for a busy mouth.
    std::set<std::string> found;
    for (const auto& entry : folders)
        if (entry.first.rfind("vfx\\", 0) == 0) found.insert(entry.first.substr(4, entry.first.find('\\', 4) - 4));
    std::vector<std::string> styles;
    for (const auto& style : styleNames)
        if (found.count(style.folder)) styles.push_back(style.folder);
    for (const auto& style : found)
        if (!style.empty() && style[0] != '.' && style != "rebellious" && style != "warrior" &&
            std::none_of(std::begin(styleNames), std::end(styleNames), [&](const StyleName& known) { return style == known.folder; }))
            styles.push_back(style);
    for (const auto& style : styles) {
        const auto at = "vfx\\" + style;
        Voice voice;
        voice.name = styleName(style);
        voice.folder = base + "\\" + at;
        voice.mild = voice.medium = filesIn(folders, at + "\\low");
        voice.hot = filesIn(folders, at + "\\high");
        voice.muffled = filesIn(folders, at + "\\muffled");
        voice.orgasm = filesIn(folders, at + "\\orgasm");
        voice.muffledOrgasm = filesIn(folders, at + "\\muffled\\orgasm");
        if (voice.mild.empty() && voice.hot.empty()) continue;
        out.styles = true;
        out.voices.push_back(std::move(voice));
    }
    return out;
}

// ---- OStim ----------------------------------------------------------------------------------------------------------

bool readOStimAction(std::string_view text, std::string_view name, OStimActionType& out, std::string& error) {
    out = OStimActionType{};
    json::Value root;
    if (!json::parse(text, root, error)) return false;
    if (!root.isObject()) {
        error = "It isn't a JSON object.";
        return false;
    }
    out.name = lowerAscii(trim(name.substr(0, (std::min)(name.size(), maxText))));
    out.aliases = words(field(&root, "aliases"));
    out.tags = words(field(&root, "tags"));
    out.actor = roleOf(field(&root, "actor"));
    out.target = roleOf(field(&root, "target"));
    out.performer = roleOf(field(&root, "performer"));
    for (const auto* item : objects(field(&root, "sounds"))) {
        auto form = formOf(field(item, "sound"));
        if (!form) continue;  // nothing to play
        OStimSound sound;
        sound.type = word(field(item, "type"));
        sound.sound = std::move(*form);
        sound.actorBones = words(field(item, "actorBone"));
        sound.targetBones = words(field(item, "targetBone"));
        sound.inverse = flag(item, "inverse");
        sound.minInterval = milliseconds(item, "minInterval");
        sound.maxInterval = milliseconds(item, "maxInterval");
        sound.delay = milliseconds(item, "delay");
        sound.muteWithActor = flag(item, "muteWithActor");
        sound.muteWithTarget = flag(item, "muteWithTarget");
        sound.playerThreadOnly = flag(item, "playerThreadOnly");
        out.sounds.push_back(std::move(sound));
    }
    if (const auto* peak = field(&root, "peak"); peak && peak->isObject()) {
        out.peak = word(field(peak, "type"));
        out.peakActorBones = words(field(peak, "actorBone"));
        out.peakTargetBones = words(field(peak, "targetBone"));
        out.peakInverse = flag(peak, "inverse");
        out.peakInterval = milliseconds(peak, "interval");
    }
    return true;
}

bool readOStimVoiceSet(std::string_view text, std::string_view name, OStimVoiceSet& out, std::string& error) {
    out = OStimVoiceSet{};
    json::Value root;
    if (!json::parse(text, root, error)) return false;
    if (!root.isObject()) {
        error = "It isn't a JSON object.";
        return false;
    }
    const auto* own = field(&root, "name");
    // A name starting with $ is looked up in the game's translations, which F.A.P.S doesn't have: the file's name instead.
    out.name = own && own->isString() && !own->string.empty() && own->string[0] != '$' && own->string.size() <= maxText
                   ? std::string(trim(own->string))
                   : std::string(trim(name.substr(0, (std::min)(name.size(), maxText))));
    if (auto target = formOf(field(&root, "target"))) out.target = std::move(*target);
    reaction(field(&root, "moan"), out.moan, out.muffled);
    reaction(field(&root, "climax"), out.climax, out.muffledClimax);
    return true;
}

const OStimActionType* OStimSounds::action(std::string_view type) const {
    const auto name = lowerAscii(trim(type));
    if (const auto named = actions.find(name); named != actions.end()) return &named->second;
    if (const auto alias = aliases.find(name); alias != aliases.end())
        if (const auto named = actions.find(alias->second); named != actions.end()) return &named->second;
    return nullptr;
}

OStimSounds ostimSounds(const Data& data) {
    OStimSounds out;
    const std::string actionsFolder = "skse\\plugins\\ostim\\actions", voicesFolder = "skse\\plugins\\ostim\\voice sets";
    const auto* root = data.first(actionsFolder);
    if (!root) return out;
    out.found = true;
    out.root = rootIndex(data, root);
    out.folder = root->folder();
    const auto problem = [&](std::string text) {
        if (out.problems.size() < maxProblems) out.problems.push_back(std::move(text));
    };

    // Each descriptor once: its files, as the roots hold them (its plugin's root first).
    std::map<std::pair<std::string, std::uint32_t>, std::vector<std::string>> resolved;
    const auto filesOf = [&](const OStimForm& form) -> std::vector<std::string> {
        const auto key = std::make_pair(lowerAscii(form.plugin), form.id & 0xFFFFFFu);
        if (const auto known = resolved.find(key); known != resolved.end()) return known->second;
        std::vector<std::string> files;
        const auto sound = data.sound(form.plugin, form.id);
        if (sound) {
            const Root* prefer = sound->root < data.roots().size() ? &data.roots()[sound->root] : root;
            for (const auto& file : sound->files) {
                std::string found;
                if (data.holding(file, &found, prefer) && std::find(files.begin(), files.end(), found) == files.end()) files.push_back(found);
            }
        }
        if (!sound) problem(form.plugin + " " + hex(form.id) + ": no such sound in the plugins found.");
        else if (files.empty()) problem(form.plugin + " " + hex(form.id) + ": none of its sound files are there.");
        resolved.emplace(key, files);
        return files;
    };

    for (const auto& file : jsonFiles(*root, actionsFolder)) {
        std::string text, error;
        OStimActionType action;
        if (!readSmall(*root, file, maxJsonBytes, text, error) || !readOStimAction(text, stemOf(file), action, error)) {
            problem(nameOf(file) + ": " + error);
            continue;
        }
        for (auto& sound : action.sounds) sound.files = filesOf(sound.sound);
        auto name = action.name;
        out.actions.emplace(std::move(name), std::move(action));
    }
    for (const auto& [name, action] : out.actions)
        for (const auto& alias : action.aliases)
            if (!out.actions.count(alias)) out.aliases.emplace(alias, name);

    for (const auto& file : jsonFiles(*root, voicesFolder)) {
        std::string text, error;
        OStimVoiceSet set;
        if (!readSmall(*root, file, maxJsonBytes, text, error) || !readOStimVoiceSet(text, stemOf(file), set, error)) {
            problem(nameOf(file) + ": " + error);
            continue;
        }
        // Sounds behind a condition F.A.P.S can't test are used only when there's nothing else to play.
        const auto chosen = [](const std::vector<OStimVoiceSound>& sounds) {
            std::vector<const OStimVoiceSound*> plain, all;
            for (const auto& sound : sounds) {
                all.push_back(&sound);
                if (!sound.conditional) plain.push_back(&sound);
            }
            return plain.empty() ? all : plain;
        };
        const auto gather = [&](const std::vector<const OStimVoiceSound*>& sounds, float* interval) {
            std::vector<std::string> files;
            for (const auto* sound : sounds) {
                for (auto& found : filesOf(sound->sound))
                    if (std::find(files.begin(), files.end(), found) == files.end()) files.push_back(std::move(found));
                if (interval && *interval <= 0.f) *interval = sound->interval;
            }
            return files;
        };
        const bool everyone = !set.target.plugin.empty() && (set.target.id == 0 || set.target.id == 1);
        Voice voice;
        voice.name = everyone ? (set.target.id == 1 ? "OStim female" : "OStim male") : set.name;
        voice.folder = file;
        const auto lowered = lowerAscii(set.name);
        voice.female = everyone ? set.target.id == 1 : lowered.find("female") != std::string::npos || lowered.find("male") == std::string::npos;
        const auto moans = chosen(set.moan), muffled = chosen(set.muffled);
        voice.mild = gather(moans, &voice.delay);
        voice.medium = voice.hot = voice.mild;
        voice.muffled = gather(muffled, &voice.muffledDelay);
        voice.muffledOralOnly = !muffled.empty() && std::all_of(muffled.begin(), muffled.end(), [](const auto* sound) { return sound->conditional; });
        voice.orgasm = gather(chosen(set.climax), nullptr);
        voice.muffledOrgasm = gather(chosen(set.muffledClimax), nullptr);
        if (voice.mild.empty() && voice.muffled.empty() && voice.orgasm.empty() && voice.muffledOrgasm.empty()) continue;
        if (everyone && (set.target.id == 1 ? out.defaultFemale : out.defaultMale) < 0)
            (set.target.id == 1 ? out.defaultFemale : out.defaultMale) = static_cast<int>(out.voices.size());
        out.voices.push_back(std::move(voice));
    }
    return out;
}

std::vector<OStimRole> ostimRoles(const OStimSounds& sounds, const std::vector<SceneAction>& actions, int roles) {
    std::vector<OStimRole> out(static_cast<std::size_t>(std::clamp(roles, 0, 64)));
    const auto apply = [&](int who, bool moan, bool muffled, bool oral) {
        if (who < 0 || who >= static_cast<int>(out.size())) return;
        auto& role = out[static_cast<std::size_t>(who)];
        role.moan = role.moan || moan;
        role.muffled = role.muffled || muffled;
        role.oral = role.oral || (muffled && oral);
    };
    for (std::size_t i = 0; i < actions.size() && i < maxActions; ++i) {
        const auto& action = actions[i];
        const int actor = action.actor, target = action.target < 0 ? actor : action.target, performer = action.performer < 0 ? actor : action.performer;
        if (sounds.found) {
            const auto* type = sounds.action(action.type);
            if (!type) continue;  // OStim plays it as its empty default action
            const bool oral = hasTag(type->tags, "oral");
            apply(actor, type->actor.moan, type->actor.muffled, oral);
            apply(target, type->target.moan, type->target.muffled, oral);
            apply(performer, type->performer.moan, type->performer.muffled, oral);
            continue;
        }
        switch (knownAction(action.type)) {
        case Known::penetration:
        case Known::sex:
            apply(actor, true, false, false);
            apply(target, true, false, false);
            break;
        case Known::oral:
            apply(actor, true, true, true);
            apply(target, true, false, false);
            break;
        case Known::kiss:
            apply(actor, true, true, false);
            apply(target, true, true, false);
            break;
        default: break;
        }
    }
    return out;
}

// ---- Effect choice --------------------------------------------------------------------------------------------------

std::optional<Effect> slalEffect(std::string_view sound) {
    const auto name = lowerAscii(trim(sound));
    if (name == "squishing") return Effect::squish;
    if (name == "sucking") return Effect::suck;
    if (name == "sexmix") return Effect::mix;
    if (name == "squirting") return Effect::squirt;
    if (name == "none") return Effect::none;
    return std::nullopt;
}

bool hasTag(const std::vector<std::string>& tags, std::string_view tag) {
    return std::any_of(tags.begin(), tags.end(), [&](const std::string& item) { return sameText(trim(item), tag); });
}

Effect stageEffect(std::string_view stageSound, std::string_view sceneSound, const std::vector<std::vector<std::string>>& positionTags,
                   const std::vector<std::string>& stageTags) {
    if (const auto stage = slalEffect(stageSound)) return *stage;
    if (const auto scene = slalEffect(sceneSound)) return *scene;
    const auto decide = [](bool oral, bool penetration) {
        return oral && penetration ? Effect::mix : oral ? Effect::suck : penetration ? Effect::squish : Effect::none;
    };
    bool oral = false, penetration = false;
    for (const auto& tags : positionTags) {
        oral = oral || hasTag(tags, "pOral") || hasTag(tags, "aOral") || hasTag(tags, "pDeepthroat") || hasTag(tags, "aDeepthroat");
        penetration = penetration || hasTag(tags, "pVaginal") || hasTag(tags, "aVaginal") || hasTag(tags, "pAnal") || hasTag(tags, "aAnal");
    }
    if (oral || penetration) return decide(oral, penetration);
    oral = hasTag(stageTags, "oral") || hasTag(stageTags, "blowjob") || hasTag(stageTags, "cunnilingus") || hasTag(stageTags, "deepthroat");
    penetration = hasTag(stageTags, "vaginal") || hasTag(stageTags, "anal");
    return decide(oral, penetration);
}

bool mouthBusy(const std::vector<std::string>& positionTags) {
    return hasTag(positionTags, "aOral") || hasTag(positionTags, "aLickingShaft") || hasTag(positionTags, "aDeepthroat") ||
           hasTag(positionTags, "aSuckingToes");
}

Effect ostimEffectKind(const OStimSounds& sounds, const std::vector<SceneAction>& actions) {
    bool oral = false, penetration = false;
    for (std::size_t i = 0; i < actions.size() && i < maxActions; ++i) {
        if (actions[i].muted) continue;
        if (sounds.found) {
            if (const auto* type = sounds.action(actions[i].type)) {
                oral = oral || hasTag(type->tags, "oral");
                penetration = penetration || penetrates(type->tags);
            }
            continue;
        }
        const auto kind = knownAction(actions[i].type);
        oral = oral || kind == Known::oral;
        penetration = penetration || kind == Known::penetration;
    }
    return oral && penetration ? Effect::mix : oral ? Effect::suck : penetration ? Effect::squish : Effect::none;
}

std::optional<OStimEffect> ostimEffect(const OStimSounds& sounds, const std::vector<SceneAction>& actions, int roles) {
    if (!sounds.found) return std::nullopt;
    for (std::size_t i = 0; i < actions.size() && i < maxActions; ++i) {
        const auto& action = actions[i];
        const auto* type = action.muted ? nullptr : sounds.action(action.type);
        const int actor = action.actor, target = action.target < 0 ? actor : action.target;
        if (!type || actor < 0 || actor >= roles || target < 0 || target >= roles) continue;
        for (const auto& sound : type->sounds) {
            if (sound.files.empty()) continue;
            OStimEffect effect;
            effect.action = type->name;
            effect.files = sound.files;
            effect.actor = actor;
            effect.target = target;
            if (sound.type == "peak" && type->peak == "loop") {
                if (type->peakInterval <= 0.f) continue;
                effect.timing = OStimEffect::Timing::every;
                effect.seconds = type->peakInterval;
            } else if (sound.type == "peak") {
                effect.signal = signalOf(type->peakActorBones);
                effect.inverse = type->peakInverse;
            } else if (sound.type == "bonedistance") {
                effect.signal = signalOf(sound.actorBones);
                effect.inverse = sound.inverse;
                effect.strokeMin = sound.minInterval > 0.f ? sound.minInterval : .05f;  // OStim's own default
                effect.strokeMax = sound.maxInterval;
            } else if (sound.type == "loop") {
                effect.timing = OStimEffect::Timing::after;
                effect.seconds = sound.delay;
            } else {
                continue;
            }
            return effect;
        }
    }
    return std::nullopt;
}

EffectTrack effectTrack(const OStimEffect& effect) {
    EffectTrack track;
    track.files = effect.files;
    track.timing = effect.timing;
    track.seconds = effect.seconds;
    track.minGap = 0.f;  // OStim doesn't wait for its sound before to finish; the 90%-played rule still holds
    track.strokeMin = effect.strokeMin;
    track.strokeMax = effect.strokeMax;
    return track;
}

// ---- OSoundtracks ---------------------------------------------------------------------------------------------------

std::vector<Soundtrack> readSoundtracks(std::string_view text) {
    std::vector<Soundtrack> out;
    if (text.size() > maxIniBytes) text = text.substr(0, maxIniBytes);
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    std::string converted;
    if (!validUtf8(text)) {  // written in Windows' own code page
        converted = fromWindows1252(text);
        text = converted;
    }
    for (std::size_t at = 0; at < text.size() && out.size() < maxTracks;) {
        auto end = text.find_first_of("\r\n", at);
        if (end == std::string_view::npos) end = text.size();
        auto line = text.substr(at, end - at);
        at = end + 1;
        if (const auto comment = line.find(';'); comment != std::string_view::npos) line = line.substr(0, comment);
        const auto equals = line.find('=');
        if (equals == std::string_view::npos || !sameText(trim(line.substr(0, equals)), "SoundKey")) continue;
        std::string_view parts[3];
        auto value = line.substr(equals + 1);
        for (auto& part : parts) {
            const auto bar = value.find('|');
            part = trim(value.substr(0, bar));
            if (bar == std::string_view::npos) {
                value = {};
                break;
            }
            value = value.substr(bar + 1);
        }
        if (parts[0].empty() || parts[1].empty() || parts[0].size() > maxText || parts[1].size() > maxText) continue;
        Soundtrack track;
        track.key = std::string(parts[0]);
        track.name = std::string(parts[1]);
        track.loop = sameText(parts[2], "loop");
        out.push_back(std::move(track));
    }
    return out;
}

std::vector<Soundtrack> soundtracks(const Data& data) {
    std::vector<Soundtrack> out;
    for (std::size_t index = 0; index < data.roots().size(); ++index) {
        const auto& root = data.roots()[index];
        auto inis = root.top("OSoundtracks_*.ini");
        if (inis.size() > maxInis) inis.resize(maxInis);
        for (const auto& ini : inis) {
            std::string text, error;
            if (!readSmall(root, ini, maxIniBytes, text, error)) continue;
            for (auto& track : readSoundtracks(text)) {
                if (out.size() >= maxTracks) return out;
                track.root = index;
                track.ini = ini;
                findSong(root, track);
                out.push_back(std::move(track));
            }
        }
    }
    return out;
}

const Soundtrack* soundtrackFor(const std::vector<Soundtrack>& tracks, std::string_view scene, const std::vector<std::string>& animations) {
    const Soundtrack* best = nullptr;
    for (const auto& track : tracks) {
        if (track.key.empty()) continue;
        bool starts = startsWithText(scene, track.key);
        for (std::size_t i = 0; !starts && i < animations.size() && i < maxItems; ++i) starts = startsWithText(animations[i], track.key);
        if (!starts) continue;
        // The longest key wins (salsa10 over salsa1); of two the same, one whose song is there.
        if (!best || track.key.size() > best->key.size() || (track.key.size() == best->key.size() && best->file.empty() && !track.file.empty()))
            best = &track;
    }
    return best;
}

// ---- Beats ----------------------------------------------------------------------------------------------------------

Beats beatsOf(const std::vector<float>& distance, float lap, bool inverse) {
    Beats out;
    if (!(lap > 0.f) || !std::isfinite(lap) || distance.size() < 3) return out;
    if (!std::all_of(distance.begin(), distance.end(), [](float d) { return std::isfinite(d); })) return out;
    // A very long lap is thinned out, keeping the work bounded.
    const std::size_t step = (distance.size() + maxSamples - 1) / maxSamples;
    std::vector<double> w;
    w.reserve(distance.size() / step + 1);
    for (std::size_t i = 0; i < distance.size(); i += step) w.push_back(inverse ? -double(distance[i]) : double(distance[i]));
    const std::size_t n = w.size();
    if (n < 3) return out;
    const auto [low, high] = std::minmax_element(w.begin(), w.end());
    out.range = static_cast<float>(*high - *low);
    if (!(out.range >= minRhythm)) return out;
    const double threshold = (std::max)(double(minProminence), .25 * out.range);

    // Go round from the highest point, so every dip lies between two highs and none is cut by the lap's end.
    const std::size_t shift = static_cast<std::size_t>(high - w.begin());
    const std::size_t count = n + 1;
    std::vector<double> v(count);
    for (std::size_t i = 0; i < n; ++i) v[i] = w[(shift + i) % n];
    v[n] = v[0];

    // How far a dip rises before something as deep or deeper (left) or deeper (right): the highest point between,
    // from a table of maxima over runs of 2^k samples.
    std::vector<std::vector<double>> highest{v};
    for (std::size_t width = 2; width <= count; width *= 2) {
        const auto& below = highest.back();
        std::vector<double> level(count - width + 1);
        for (std::size_t i = 0; i < level.size(); ++i) level[i] = (std::max)(below[i], below[i + width / 2]);
        highest.push_back(std::move(level));
    }
    const auto highestIn = [&](std::size_t from, std::size_t to) {  // inclusive
        std::size_t k = 0;
        while ((std::size_t(2) << k) <= to - from + 1) ++k;
        return (std::max)(highest[k][from], highest[k][to + 1 - (std::size_t(1) << k)]);
    };
    std::vector<std::ptrdiff_t> left(count, -1), right(count, -1);
    std::vector<std::size_t> stack;
    for (std::size_t i = 0; i < count; ++i) {
        while (!stack.empty() && v[stack.back()] > v[i]) stack.pop_back();
        left[i] = stack.empty() ? -1 : static_cast<std::ptrdiff_t>(stack.back());
        stack.push_back(i);
    }
    stack.clear();
    for (std::size_t i = count; i-- > 0;) {
        while (!stack.empty() && v[stack.back()] >= v[i]) stack.pop_back();
        right[i] = stack.empty() ? -1 : static_cast<std::ptrdiff_t>(stack.back());
        stack.push_back(i);
    }

    struct Dip {
        double time, depth;
    };
    std::vector<Dip> dips;
    const double perSample = double(step) * lap / double(distance.size());
    for (std::size_t i = 1; i + 1 < count; ++i) {
        if (!(v[i] < v[i - 1])) continue;
        std::size_t j = i;  // a flat bottom counts once, at its middle
        while (j + 1 < count && v[j + 1] == v[i]) ++j;
        if (j + 1 >= count || !(v[j + 1] > v[i])) {
            i = j;
            continue;
        }
        const double rise = (std::min)(left[i] < 0 ? highestIn(0, i) : highestIn(std::size_t(left[i]) + 1, i),
                                       right[i] < 0 ? highestIn(i, count - 1) : highestIn(i, std::size_t(right[i]) - 1)) - v[i];
        if (rise >= threshold) {
            double at = (double(i) + double(j)) / 2.;
            if (i == j) {  // between samples, where a parabola through the three has its bottom
                const double curve = v[i - 1] - 2. * v[i] + v[i + 1];
                if (curve > 0.) at += std::clamp(.5 * (v[i - 1] - v[i + 1]) / curve, -.5, .5);
            }
            double time = std::fmod(at + double(shift), double(n)) * perSample;
            if (time < 0.) time += lap;
            if (time >= lap) time -= lap;
            dips.push_back({time, rise});
        }
        i = j;
    }
    // Deeper dips first; one too near a deeper one is left out.
    std::sort(dips.begin(), dips.end(), [](const Dip& a, const Dip& b) { return a.depth != b.depth ? a.depth > b.depth : a.time < b.time; });
    std::set<double> kept;
    for (const auto& dip : dips)
        if (clearOfBeats(kept, dip.time, lap)) kept.insert(dip.time);
    for (const double time : kept) {
        auto at = static_cast<float>(time);
        if (at >= lap) at = std::nextafter(lap, 0.f);
        out.times.push_back((std::max)(at, 0.f));
    }
    return out;
}

Beats findBeats(const std::vector<RoleMotion>& roles, float lap, Signal signal, int a, int b, bool inverse) {
    std::vector<float> best;
    int bestA = -1, bestB = -1;
    double bestRange = -1.;
    const int count = static_cast<int>((std::min)(roles.size(), maxBeatRoles));
    for (int i = 0; i < count; ++i)
        for (int j = 0; j < count; ++j) {
            // One character with itself only when asked for by name: a hand on its own pelvis.
            if ((i == j && !(a >= 0 && a == b)) || (a >= 0 && i != a) || (b >= 0 && j != b)) continue;
            if (signal == Signal::pelvis && a < 0 && b < 0 && j < i) continue;  // the same both ways
            auto distance = distanceOf(roles[std::size_t(i)], roles[std::size_t(j)], signal);
            if (distance.empty()) continue;
            const auto [low, high] = std::minmax_element(distance.begin(), distance.end());
            if (double(*high) - *low > bestRange) {
                bestRange = double(*high) - *low;
                best = std::move(distance);
                bestA = i;
                bestB = j;
            }
        }
    // Feet that weren't sampled (a clip without them, or an importer that doesn't): a footjob follows the two pelvises,
    // whose rhythm the strokes often show too, rather than fall back to the timer.
    if (signal == Signal::foot && bestA < 0) return findBeats(roles, lap, Signal::pelvis, a, b, inverse);
    Beats out;
    if (bestA >= 0) out = beatsOf(best, lap, inverse);
    out.signal = signal;
    out.a = bestA;
    out.b = bestB;
    return out;
}

Beats effectBeats(const std::vector<RoleMotion>& roles, float lap, Effect effect) {
    if (effect == Effect::suck) return findBeats(roles, lap, Signal::mouth);
    if (effect != Effect::mix) return findBeats(roles, lap, Signal::pelvis);
    auto squish = findBeats(roles, lap, Signal::pelvis), suck = findBeats(roles, lap, Signal::mouth);
    // The one moving most leads; the other's beats join it where they keep clear of its own.
    auto& lead = suck.range > squish.range ? suck : squish;
    const auto& other = &lead == &suck ? squish : suck;
    std::set<double> kept(lead.times.begin(), lead.times.end());
    for (const float time : other.times)
        if (clearOfBeats(kept, time, lap)) kept.insert(time);
    Beats out = lead;
    out.times.clear();
    for (const double time : kept) out.times.push_back(static_cast<float>(time));
    return out;
}

// ---- Planning -------------------------------------------------------------------------------------------------------

int patternLaps(float lap) {
    if (!(lap > 0.f) || !std::isfinite(lap)) return 1;
    return static_cast<int>(std::clamp(std::round(double(patternSeconds) / lap), 1., double(maxPatternLaps)));
}

float moanDelay(Sex sex, int stage) {
    const float start = sex == Sex::male ? 5.f : sex == Sex::creature ? 3.f : 4.f;
    return (std::max)(.8f, start - .2f * static_cast<float>(std::clamp(stage, 0, 1000)));
}

Intensity moanIntensity(int stage, int stages, bool climax, bool submissive, bool classic, bool fast, bool slow) {
    int level = 2;
    if (!climax) {
        const int count = (std::max)(stages, 1);
        const double place = (std::clamp(stage, 0, count - 1) + .5) / count;  // the stage's middle, 0 to 1 through the scene
        level = place < 1. / 3. ? 0 : place < 2. / 3. ? 1 : 2;
    }
    if (submissive && classic && level == 0) level = 1;
    level += (fast ? 1 : 0) - (slow ? 1 : 0);
    return static_cast<Intensity>(std::clamp(level, 0, 2));
}

SoundPlan planStage(const StageSounds& in) {
    SoundPlan plan;
    const double lap = in.lap;
    // The voice from the stage before plays on through this one's first lap. A stage too short to plan has no sounds of
    // its own but passes on what is left of that voice all the same, or the stage after it would moan over it. A lap
    // that isn't a positive number lasts no time.
    const double lasts = lap > 0. ? lap : 0.;
    for (std::size_t r = 0; r < in.roles.size() && r < 64; ++r)
        plan.carried.push_back(static_cast<float>((std::max)(secondsOr(in.roles[r].busyUntil, 0.) - lasts, 0.)));
    if (!(lap >= minLap) || !(lap <= maxLap)) return plan;
    // A stage that plays once is one lap, heard once: nothing in it comes round again, so its gaps end with it.
    const bool round = !in.once;
    const int laps = round ? patternLaps(in.lap) : 1;
    plan.laps = laps;
    const double span = lap * laps;

    // Each file's length, asked for once.
    std::map<std::string, double> lengths;
    const auto lengthOf = [&](const std::string& file) {
        if (const auto known = lengths.find(file); known != lengths.end()) return known->second;
        double seconds = in.length ? double(in.length(file)) : 0.;
        if (!std::isfinite(seconds) || seconds < minFile || seconds > maxFile) seconds = 0.;
        lengths.emplace(file, seconds);
        return seconds;
    };
    // A list's files that can be played, each once, in order.
    const auto usable = [&](const std::vector<std::string>& files) {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (std::size_t i = 0; i < files.size() && i < maxSoundFiles; ++i)
            if (seen.insert(files[i]).second && lengthOf(files[i]) > 0.) out.push_back(files[i]);
        return out;
    };

    // The beats over the whole pattern: the lap's own, lap after lap. Effects go on those whose strokes the track's
    // sound plays on (every one, unless it is OStim's with stroke limits).
    const auto inLap = lapBeats(in.beats.times, lap);
    const auto beats = overPattern(inLap, lap, laps);
    const double strokeMin = secondsOr(in.effects.strokeMin, 0.), strokeMax = secondsOr(in.effects.strokeMax, 0.);
    const bool limited = strokeMin > 0. || strokeMax > 0.;
    const auto within = limited ? overPattern(strokesWithin(inLap, lap, strokeMin, strokeMax), lap, laps) : std::vector<double>{};
    const auto& strokes = limited ? within : beats;
    const auto beatIn = [&](double from, double to) {  // the first beat in [from, to], or -1
        const auto found = std::lower_bound(beats.begin(), beats.end(), from - eps);
        return found != beats.end() && *found <= to + eps ? *found : -1.;
    };
    // No block starts in a lap's last moment, where the importer would move it to the next lap's start: the plan moves
    // it there itself, so its gaps are worked out where it plays. On the pattern's last lap, whose next start is the
    // pattern's own (and on the only lap of a stage that plays once, which has no next), it goes back to just before
    // that moment instead, unless that is before `earliest`: then there is no room left, and it gives span.
    const auto fit = [&](double time, double earliest) {
        const double lapsIn = std::floor(time / lap + eps);
        if (time - lapsIn * lap <= lap - landing) return time;
        if (lapsIn + 1. < laps) return (lapsIn + 1.) * lap;
        const double back = (lapsIn + 1.) * lap - landing;
        return back >= earliest - eps ? back : span;
    };
    // A cue's file, and its block's length: cut at the lap's end, and ended before the sound does so the block never
    // sets off its own tail again; the sound plays on through the loop (the importer marks it so).
    const auto setFile = [&](SoundCue& cue, const std::string& file) {
        const double seconds = lengthOf(file);
        cue.file = file;
        cue.fileLength = static_cast<float>(seconds);
        cue.length = static_cast<float>((std::max)((std::min)(seconds - throughMargin, lap - double(cue.start)), minBlock));
    };
    const auto add = [&](SoundCue::Kind kind, int role, const std::string& file, double time, float volume, bool firstLap) {
        if (plan.cues.size() >= maxCues) return;
        SoundCue cue;
        cue.kind = kind;
        cue.role = role;
        cue.volume = volume;
        cue.at = static_cast<float>(time);
        const int phase = std::clamp(static_cast<int>(std::floor(time / lap + eps)), 0, laps - 1);
        cue.start = static_cast<float>(std::clamp(time - phase * lap, 0., lap - minBlock));
        setFile(cue, file);
        if (firstLap) {
            cue.every = 0;
        } else if (laps > 1) {
            cue.every = laps;
            cue.phase = phase;
        }
        plan.cues.push_back(std::move(cue));
    };
    // A pattern's last cue and its first (from `from` on) are heard one after the other as it comes round (never in a
    // stage that plays once). Where the set has more than two files, a last cue in its first's file takes one unlike
    // both its neighbours: the longest no longer than its own, else the shortest that `keeps` the gap to the first (a
    // millisecond spare, as cues keep their times as floats), so every gap already kept still holds.
    const auto roundOff = [&](std::size_t from, const std::vector<std::string>& files, const auto& keeps) {
        const std::size_t to = plan.cues.size();
        if (!round || files.size() < 3 || to < from + 2 || plan.cues[to - 1].file != plan.cues[from].file) return;
        auto& last = plan.cues[to - 1];
        const std::string &first = plan.cues[from].file, &before = plan.cues[to - 2].file;
        const double own = lengthOf(last.file);
        const auto choose = [&](bool longer) {
            const std::string* out = nullptr;
            for (const auto& file : files) {
                const double length = lengthOf(file);
                if (file == first || file == before || (length > own) != longer || (longer && !keeps(double(last.at) + .001, length))) continue;
                if (!out || (longer ? length < lengthOf(*out) : length > lengthOf(*out))) out = &file;
            }
            return out;
        };
        const auto* swap = choose(false);
        if (!swap) swap = choose(true);
        if (swap) setFile(last, *swap);
    };

    // ---- the climax: as the stage starts, on its first lap only ----
    std::vector<double> voiceFree(in.roles.size(), -1.);   // a character's moans wait for its orgasm
    std::vector<std::string> orgasmFile(in.roles.size());  // and don't start in the file it played
    double effectsFrom = 0., lastEffect = -1e9, lastEffectLength = 0.;
    if (in.climax) {
        std::vector<std::size_t> who;
        for (std::size_t r = 0; r < in.roles.size() && r < 64; ++r)
            if (in.roles[r].climax) who.push_back(r);
        if (who.empty())  // nobody marked: everyone, as SexLab's older climax did
            for (std::size_t r = 0; r < in.roles.size() && r < 64; ++r) who.push_back(r);
        const auto orgasmEffects = usable(in.climaxEffects);
        Picker effectPick((std::max)(orgasmEffects.size(), std::size_t(1)), mixSeed(in.seed, 1));
        double effectFree = 0.;
        for (std::size_t k = 0; k < who.size(); ++k) {
            // A little apart, so they don't start as one, each on a beat when one comes soon after its moment. One that
            // would start in the lap's last moment comes just before it instead, as the importer used to move it; only
            // one whose own moment isn't in the lap (or is in its last 0.02 s) finds no room, as before.
            const double slot = .1 + .35 * double(k);
            if (slot > lap - minBlock) break;
            double time = slot;
            if (const double beat = beatIn(slot, slot + .5); beat >= 0. && beat < lap) time = beat;
            time = (std::min)(time, lap - landing);
            if (!orgasmEffects.empty()) {
                const double at = (std::max)(time, effectFree);
                if (at <= lap - landing) {
                    const auto& file = orgasmEffects[effectPick.peek()];
                    effectPick.take();
                    add(SoundCue::Kind::climax, -1, file, at, climaxVolume, true);
                    lastEffect = at;
                    lastEffectLength = lengthOf(file);
                    effectFree = at + (std::max)(effectGap, effectShare * lastEffectLength);
                    effectsFrom = effectFree;
                }
            }
            const auto& role = in.roles[who[k]];
            if (role.silent || !role.voice) continue;
            const auto orgasms = usable(orgasmOf(*role.voice, role));
            if (orgasms.empty()) continue;
            Picker pick(orgasms.size(), mixSeed(in.seed, 300 + who[k]));
            const auto& file = orgasms[pick.peek()];
            add(SoundCue::Kind::climax, static_cast<int>(who[k]), file, time, climaxVolume, true);
            voiceFree[who[k]] = time + lengthOf(file);
            orgasmFile[who[k]] = file;
        }
    }

    // ---- effects: one at a time, never over each other, and the same across the pattern's end ----
    if (const auto effects = usable(in.effects.files); !effects.empty()) {
        Picker pick(effects.size(), mixSeed(in.seed, 2));
        Rng timer{mixSeed(in.seed, 3)};
        const auto timing = in.effects.timing;
        const double seconds = secondsOr(in.effects.seconds, 0.), gap = secondsOr(in.effects.minGap, effectGap);
        // How long after one `length` long the next may start (the pattern's first too, as it comes round).
        const auto after = [&](double length) {
            if (timing == OStimEffect::Timing::after) return length + seconds;
            if (timing == OStimEffect::Timing::every) return (std::max)(seconds, effectShare * length);
            return (std::max)({beats.empty() ? timerGap : 0., gap, effectShare * length});
        };
        const std::size_t from = plan.cues.size();
        double first = -1., earliest = (std::max)(effectsFrom, lastEffect + after(lastEffectLength));
        // Whether one starting at `time` leaves `needed` seconds before the pattern's first comes round again (always,
        // in a stage that plays once).
        const auto fits = [&](double time, double needed) { return !round || time + needed <= (first < 0. ? time : first) + span + eps; };
        const auto place = [&](double time) {
            const auto& file = effects[pick.peek()];
            pick.take();
            add(SoundCue::Kind::effect, -1, file, time, effectVolume, false);
            if (first < 0.) first = time;
            earliest = time + after(lengthOf(file));
        };
        const auto next = [&] { return lengthOf(effects[pick.peek()]); };
        if (timing == OStimEffect::Timing::beats && !beats.empty()) {
            for (const double beat : strokes) {
                const double time = fit(beat, earliest);
                if (time >= span || plan.cues.size() >= maxCues) break;
                if (time < earliest - eps) continue;
                if (!fits(time, after(next()))) break;
                place(time);
            }
        } else if (timing == OStimEffect::Timing::beats) {
            // No rhythm: SexLab P+'s own timer.
            for (double time = (std::max)(effectsFrom + timerFirst, earliest);;) {
                time = fit(time, earliest);
                if (time >= span || plan.cues.size() >= maxCues || !fits(time, after(next()))) break;
                const double length = next();
                place(time);
                time += (std::max)(timerGap + timerSpread * timer.uniform(), after(length));
            }
        } else {
            for (double time = (std::max)(effectsFrom + .1, earliest);; time = earliest) {
                time = fit(time, earliest);
                if (time >= span || plan.cues.size() >= maxCues || !fits(time, after(next()))) break;
                place(time);
            }
        }
        roundOff(from, effects, [&](double time, double length) { return fits(time, after(length)); });
    }

    // ---- voices: each at its own pace, on a beat when one comes soon after it is due ----
    for (std::size_t r = 0; r < in.roles.size() && r < 64; ++r) {
        const auto& role = in.roles[r];
        if (role.silent || !role.voice) continue;
        const auto& voice = *role.voice;
        const std::vector<std::string>* set = &noFiles();
        if (role.mouthBusy) {
            if (!(voice.muffledOralOnly && role.kissOnly)) set = &voice.muffled;
        } else {
            set = &voice.moans(moanIntensity(in.stage, in.stages, in.climax, role.submissive, voice.classic, role.fast, role.slow));
        }
        const auto files = usable(*set);
        if (files.empty()) continue;
        const float own = role.mouthBusy ? voice.muffledDelay : voice.delay;
        const double delay = own > 0.f && std::isfinite(own) ? std::clamp(double(own), .1, 60.) : double(moanDelay(role.sex, in.stage));
        Rng rng{mixSeed(in.seed, 100 + r)};
        Picker pick(files.size(), mixSeed(in.seed, 200 + r));
        // Its first moan isn't the file its orgasm just played (a classic voice's orgasm is one of its hot moans).
        if (files.size() > 1 && files[pick.peek()] == orgasmFile[r]) pick.take();
        double due = voiceFree[r] >= 0. ? voiceFree[r] + delay : .2 + rng.uniform() * delay, first = -1.;
        // Nor does it moan over its own voice still playing from the stage before. A stage that plays once waits for it
        // to end, and a breath; a looping one is planned as it would be, so every later time round keeps its pace (see
        // below).
        const double busy = secondsOr(role.busyUntil, 0.), clear = busy + double(voiceBreath);
        if (!round && busy > 0.) due = (std::max)(due, clear);
        const std::size_t from = plan.cues.size();
        while (plan.cues.size() < maxCues) {
            double time = due;
            if (const double beat = beatIn(due, due + moanSnap); beat >= 0.) time = beat;
            time = fit(time, due);
            const double length = lengthOf(files[pick.peek()]);
            if (time >= span || (round && time + length + delay > (first < 0. ? time : first) + span + eps)) break;
            add(SoundCue::Kind::moan, static_cast<int>(r), files[pick.peek()], time, moanVolume, false);
            pick.take();
            if (first < 0.) first = time;
            due = time + length + delay;
        }
        roundOff(from, files, [&](double time, double length) { return time + length + delay <= first + span + eps; });
        // In a looping stage, a moan that would start before the voice from the stage before has ended, and a breath,
        // sits out the laps it would play on until it doesn't: only the stage's first time round is quieter. Delaying
        // the pattern instead would lengthen one pause in every time round for as long as the stage plays. One that
        // would have to sit out more laps than a pack keeps (a voice before far longer than any moan) is left out.
        if (round && busy > 0.) {
            for (std::size_t c = from; c < plan.cues.size(); ++c) {
                auto& cue = plan.cues[c];
                const int step = (std::max)(cue.every, 1);
                const double early = clear - (cue.phase * lap + double(cue.start));
                if (early <= eps) continue;
                const double rounds = std::ceil(early / (step * lap) - eps);  // times round it waits
                const double after = cue.phase + (rounds - 1.) * step + 1.;
                cue.after = after <= maxAfter ? static_cast<int>(after) : maxAfter + 1;
            }
            const auto moans = plan.cues.begin() + static_cast<std::ptrdiff_t>(from);
            plan.cues.erase(std::remove_if(moans, plan.cues.end(), [](const SoundCue& cue) { return cue.after > maxAfter; }), plan.cues.end());
        }
    }

    std::stable_sort(plan.cues.begin(), plan.cues.end(), [](const SoundCue& a, const SoundCue& b) { return a.at != b.at ? a.at < b.at : a.role < b.role; });
    return plan;
}

// Each cue taken as if its lap were the stage's last: one from an earlier lap ends no later past the stage's end. The
// voice carried from the stage before ends latest past this one's end when this one is left after its first lap. A lap
// that isn't a positive number has no cues to go by, but still passes that voice on.
std::vector<float> voiceTails(const SoundPlan& plan, float lap, std::size_t roles) {
    std::vector<float> out(roles, 0.f);
    if (lap > 0.f && std::isfinite(lap))
        for (const auto& cue : plan.cues) {
            if (cue.role < 0 || std::size_t(cue.role) >= roles) continue;
            const float tail = cue.start + cue.fileLength - lap;
            if (std::isfinite(tail)) out[std::size_t(cue.role)] = (std::max)(out[std::size_t(cue.role)], tail);
        }
    for (std::size_t r = 0; r < roles && r < plan.carried.size(); ++r)
        if (std::isfinite(plan.carried[r])) out[r] = (std::max)(out[r], plan.carried[r]);
    return out;
}

// ---- Voices for a scene ---------------------------------------------------------------------------------------------

std::uint64_t soundSeed(std::string_view pack, int stage, int role) {
    std::uint64_t hash = 0xCBF29CE484222325ull;  // FNV-1a
    for (const char c : pack) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 0x100000001B3ull;
    }
    return mixSeed(mixSeed(hash, static_cast<std::uint64_t>(std::int64_t(stage) + 0x10000)), static_cast<std::uint64_t>(std::int64_t(role) + 0x20000));
}

std::vector<int> pickVoices(const std::vector<Voice>& voices, const std::vector<Sex>& roles, std::string_view pack) {
    std::vector<int> out(roles.size(), -1);
    std::vector<bool> used(voices.size(), false);
    for (std::size_t r = 0; r < roles.size(); ++r) {
        if (roles[r] == Sex::creature) continue;
        const bool female = roles[r] == Sex::female;
        std::vector<int> fresh, all;
        for (std::size_t v = 0; v < voices.size(); ++v) {
            const auto& voice = voices[v];
            if (voice.female != female || (voice.mild.empty() && voice.medium.empty() && voice.hot.empty())) continue;
            all.push_back(static_cast<int>(v));
            if (!used[v]) fresh.push_back(static_cast<int>(v));
        }
        const auto& from = fresh.empty() ? all : fresh;
        if (from.empty()) continue;
        out[r] = from[static_cast<std::size_t>(soundSeed(pack, -1, static_cast<int>(r)) % from.size())];
        used[static_cast<std::size_t>(out[r])] = true;
    }
    return out;
}

std::string voiceSummary(const std::vector<std::string>& roleNames, const std::vector<const Voice*>& voices) {
    std::string out;
    for (std::size_t i = 0; i < voices.size(); ++i) {
        if (!voices[i]) continue;
        if (!out.empty()) out += ", ";
        if (i < roleNames.size() && !roleNames[i].empty()) out += roleNames[i] + " ";
        out += voices[i]->name;
    }
    return out;
}

}  // namespace faps::skyrim
