#include "census.h"

#include "crypt.h"
#include "fit.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace faps::census {
namespace {

std::optional<std::uint32_t> word(const Bytes& bytes, std::size_t at) {
    std::uint32_t value = 0;
    if (at > bytes.size() || bytes.size() - at < sizeof value) return {};
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

struct Record {
    std::uint32_t key = 0;
    std::string id;
    std::size_t start = 0, size = 0;
};

// characterinfo's index: how many (two bytes), then each one's key, the length of their id, the id, and where their record is.
// `cut`: how many of them it says there are and could not be read. A mod's table has an id with the end of its string in it.
std::vector<Record> recordsOf(const Bytes& head, std::size_t& cut) {
    std::vector<Record> all;
    if (head.size() < 2) return all;
    const std::size_t count = head[0] | head[1] << 8;
    std::size_t at = 2, read = 0;
    for (; read < count; ++read) {
        const auto key = word(head, at), length = word(head, at + 4);
        if (!key || !length || !*length || *length > 1000 || *length > head.size() - at - 8) break;
        Record one;
        one.key = *key;
        one.id.assign(reinterpret_cast<const char*>(head.data()) + at + 8, *length);
        at += 8 + *length;
        const auto start = word(head, at), size = word(head, at + 4);
        if (!start || !size) break;
        one.start = *start;
        one.size = *size;
        at += 8;
        while (!one.id.empty() && !one.id.back()) one.id.pop_back();
        // (An id F.A.P.S would not read of a character in the game either, game/world.cpp: nobody is known by it.)
        if (!one.id.empty() && std::all_of(one.id.begin(), one.id.end(), [](char c) { return c > ' ' && c < 0x7f; })) all.push_back(std::move(one));
        else ++cut;
    }
    cut += count - read;
    return all;
}

// How old the game says somebody is: the one word of their record that stands alone between two underscores.
enum class Age { unsaid, child, grown };
Age ageOf(const Bytes& body, const Record& one) {
    if (one.start > body.size() || one.size > body.size() - one.start) return Age::unsaid;
    const auto letter = [](unsigned char c) { return std::isalpha(c) != 0; };
    const auto part = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
    const auto* const from = body.data() + one.start;
    bool grown = false, child = false;
    for (std::size_t i = 0; i + 2 < one.size; ++i) {
        if (from[i] != '_' || (i && part(from[i - 1])) || !letter(from[i + 1])) continue;
        auto end = i + 1;
        std::string said;
        while (end < one.size && letter(from[end]) && said.size() < 24) said += static_cast<char>(std::tolower(from[end++]));
        if (end >= one.size || from[end] != '_' || (end + 1 < one.size && part(from[end + 1]))) continue;
        grown |= said == "adult" || said == "oldman" || said == "oldwoman" || said == "old" || said == "elder" || said == "senior";
        for (const auto* young : {"child", "children", "kid", "baby", "infant", "toddler", "boy", "girl", "teen", "teenager", "young", "youth", "juvenile", "adolescent",
                                  "minor", "junior"})
            child |= said == young;
        i = end;
    }
    return child ? Age::child : grown ? Age::grown : Age::unsaid;
}

// Which look each character has: rows of their key, two numbers, and where their record is; in it, the look by the number
// the game makes of its name.
struct Wearing {
    std::uint32_t key = 0;
    std::size_t start = 0, size = 0;
};
std::vector<Wearing> wearingOf(const Bytes& head) {
    std::vector<Wearing> all;
    const auto count = word(head, 0);
    for (std::size_t i = 0; count && i < *count && head.size() >= 4 + 20 * (i + 1); ++i) {
        const auto at = 4 + 20 * i;
        all.push_back({*word(head, at), *word(head, at + 12), *word(head, at + 16)});
    }
    return all;
}

// What a look says of whoever has it, from the names of its parts: phm_00_nude_40_6001 is a man's race's (phm) bare body, a
// child's (40).
struct Made {
    std::set<std::string> numbers;  // of people's bodies and heads: "nude 00"
    std::set<std::string> bodies;   // "phm 00": whose, and the number
    std::set<std::string> races;    // of the bodies: "phm"
    std::set<char> builds;          // of the bodies: which skeleton each is on
    std::vector<std::string> parts;
    bool childsBody = false, childsHead = false, harpy = false;
    bool small = false;             // a human body drawn at a child's height
    std::string smallNumber;        // and that body
};
Made madeOf(const std::string& text) {
    Made made;
    constexpr std::string_view open = "<prefab ", named = " name=\"";
    for (auto at = text.find(open); at != text.npos; at = text.find(open, at + 1)) {
        const auto close = (std::min)(text.find('>', at), text.size());
        auto from = text.find(named, at);
        if (from == text.npos || from > close) continue;
        from += named.size();
        const auto to = text.find('"', from);
        if (to == text.npos || to > close || to - from > 200) continue;
        std::string part = text.substr(from, to - from);
        if (part.rfind("cd_", 0) == 0) part.erase(0, 3);
        made.parts.push_back(part);
        made.harpy |= part.rfind("m0047_00_karanda_", 0) == 0;
        std::array<std::string_view, 4> words;
        std::size_t n = 0;
        for (std::string_view rest = part; n < 4 && !rest.empty(); ++n) {
            const auto end = (std::min)(rest.find('_'), rest.size());
            words[n] = rest.substr(0, end);
            rest.remove_prefix((std::min)(end + 1, rest.size()));
        }
        const auto race = words[0], kind = words[2], number = words[3];
        const bool body = kind == "nude", head = kind == "head";
        if (n < 4 || race.size() < 3 || race.size() > 4 || race[0] != 'p' || !std::all_of(race.begin(), race.end(), [](char c) { return c >= 'a' && c <= 'z'; }) ||
            words[1].size() != 2 || number.size() != 2 || (!body && !head))
            continue;
        const auto name = std::string(kind) + ' ' + std::string(number);
        made.numbers.insert(name);
        (body ? made.childsBody : made.childsHead) |= number[0] == '4';
        if (!body) continue;
        made.bodies.insert(std::string(race) + ' ' + std::string(number));
        made.races.insert(std::string(race));
        // The game has four skeletons for people: a man's, a woman's, a giant's, and one F.A.P.S takes nobody for unseen.
        // Dwarves, goblins and orcs are on the first two.
        made.builds.insert(race == "phm" || race == "pdm" || race == "pgm" || race == "pom" ? 'm' : race == "phw" || race == "pdw" || race == "pgw" || race == "pow" ? 'w'
                           : race == "ptm"                                                                                                                           ? 't'
                                                                                                                                                                     : '.');
        constexpr std::string_view scale = "characterscale=\"";
        const auto sized = text.find(scale, at);
        if ((race == "phm" || race == "phw") && sized < close) {
            const float drawn = static_cast<float>(std::atof(text.c_str() + sized + scale.size()));
            if (drawn > 0.f && drawn < .85f) {
                made.small = true;
                made.smallNumber = name;
            }
        }
    }
    return made;
}

// A creature's part, "m0047_00_karanda_...": the letter and four numbers.
bool creatures(const std::string& part) {
    return part.size() > 5 && part[5] == '_' && std::string_view("mrt").find(part[0]) != std::string_view::npos &&
           std::all_of(part.begin() + 1, part.begin() + 5, [](char c) { return c >= '0' && c <= '9'; });
}
// The kind of body a part belongs to: "phm_00", and of a creature what it is, too ("m0002_00_siren": birds are m0002 as well).
std::string familyOf(const std::string& part) {
    std::size_t end = 0;
    for (int i = 0; i < (creatures(part) ? 3 : 2) && end < part.size(); ++i) end = (std::min)(part.find('_', end + (i ? 1 : 0)), part.size());
    return part.substr(0, end);
}
bool twofeet(const std::string& family) { return family.rfind("m0001_", 0) == 0; }

// The creatures' skeletons, by the kind of creature: read only when somebody new is of a kind the lists do not have.
class Creatures {
public:
    explicit Creatures(const std::map<std::string, archive::Entry>& files) {
        for (const auto& [path, entry] : files) {
            auto stem = path.substr(path.rfind('/') + 1);
            stem.erase((std::min)(stem.rfind('.'), stem.size()));
            if (stem.rfind("cd_", 0) == 0) stem.erase(0, 3);
            if (creatures(stem)) kinds_[stem] = {path, entry};
        }
    }
    // The skeleton a part is drawn on, when it stands as a person's does; empty when it does not, or has none of its own.
    const std::string& upright(const std::string& part) {
        static const std::string none;
        Kind* its = nullptr;  // the longest name the part's begins with
        for (auto& [stem, kind] : kinds_)
            if (part.rfind(stem, 0) == 0 && (part.size() == stem.size() || part[stem.size()] == '_')) its = &kind;  // (in order: the longer is later)
        if (!its) return none;
        if (its->stands < 0) {
            its->stands = 0;
            try {
                std::string error;
                const auto binding = bindRig(std::make_shared<const Rig>(readRig(its->path, archive::read(its->entry))), error);
                its->stands = binding && standsAsPerson(*binding);
            } catch (const std::exception&) {
                // Nothing to stand on, as far as can be told.
            }
        }
        return its->stands ? its->path : none;
    }

private:
    struct Kind { std::string path; archive::Entry entry; int stands = -1; };
    std::map<std::string, Kind> kinds_;
};

struct Someone {
    std::string id;
    bool child = false, grown = false;  // as their records say
    bool unread = false;                // a look of theirs is not among those read
    std::set<const Made*> made;
};

}

Census take(const Files& files, Report& report) {
    report = {};
    std::unordered_map<std::uint32_t, std::vector<Made>> made;  // by the look's number; a mod's own beside the game's
    for (const auto& look : files.looks) made[hexcrypt::fileSeed(look.path)].push_back(madeOf(look.text));

    std::unordered_map<std::string, Someone> people;
    std::unordered_map<std::uint32_t, std::set<std::string>> ids;
    std::vector<std::vector<Record>> records;
    for (const auto& table : files.tables) {
        records.push_back(recordsOf(table.head, report.cut));
        for (const auto& one : records.back()) {
            const auto id = lowered(one.id);
            auto& who = people[id];
            who.id = one.id;
            const auto age = ageOf(table.body, one);
            who.child |= age == Age::child;
            who.grown |= age == Age::grown;
            ids[one.key].insert(id);
        }
    }
    const auto wears = [&](Someone& who, std::uint32_t number) {
        const auto look = made.find(number);
        if (look == made.end()) who.unread = true;
        else for (const auto& one : look->second) {
            if (one.parts.empty()) who.unread = true;  // damaged, or written in another way
            else who.made.insert(&one);
        }
    };
    // Where in a record a look's number stands: the place that has one for more than half of those asked about.
    const auto placeOf = [](std::map<std::size_t, std::size_t>& found, std::size_t asked) -> std::optional<std::size_t> {
        const auto best = std::max_element(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        if (best == found.end() || best->second * 2 <= asked) return {};
        return best->first;
    };
    const auto within = [](const Bytes& body, std::size_t start, std::size_t size, std::size_t in) -> std::optional<std::uint32_t> {
        if (start > body.size() || size > body.size() - start || in + 4 > size) return {};
        return word(body, start + in);
    };
    std::unordered_map<std::string, std::uint32_t> numbers;  // the look each has by the game's index of them
    for (const auto& table : files.tables) {
        const auto rows = wearingOf(table.looksHead);
        std::map<std::size_t, std::size_t> found;  // (17 bytes in, on 2.07.03)
        std::size_t asked = 0;
        for (std::size_t i = 0; i < rows.size(); i += rows.size() / 500 + 1, ++asked)
            for (std::size_t in = 0; in < 96; ++in)
                if (const auto number = within(table.looksBody, rows[i].start, rows[i].size, in); number && made.count(*number)) ++found[in];
        const auto place = placeOf(found, asked);
        for (const auto& row : rows) {
            const auto whose = ids.find(row.key);
            if (whose == ids.end()) continue;
            const auto number = place ? within(table.looksBody, row.start, row.size, *place) : std::nullopt;
            for (const auto& id : whose->second) {
                if (number) wears(people[id], *number), numbers[id] = *number;
                else people[id].unread = true;
            }
        }
    }
    // A mod's new people are in its characters' table, and may not be in that index at all: their own record has the number
    // too (187 bytes in), told by where the others' have the one they are known to wear.
    for (std::size_t t = 0; t < files.tables.size(); ++t) {
        const auto& body = files.tables[t].body;
        std::map<std::size_t, std::size_t> found;
        std::size_t asked = 0;
        for (std::size_t i = 0; i < records[t].size(); i += records[t].size() / 500 + 1) {
            const auto& one = records[t][i];
            const auto its = numbers.find(lowered(one.id));
            if (its == numbers.end()) continue;
            ++asked;
            for (std::size_t in = 0; in < 512; ++in)
                if (within(body, one.start, one.size, in) == its->second) ++found[in];
        }
        const auto place = placeOf(found, asked);
        for (const auto& one : records[t]) {
            const auto id = lowered(one.id);
            if (numbers.count(id)) continue;
            if (const auto number = place ? within(body, one.start, one.size, *place) : std::nullopt) wears(people[id], *number);
        }
    }

    const auto none = [](const Someone& who, const auto& says) { return std::none_of(who.made.begin(), who.made.end(), says); };
    const auto persons = [](const Made* one) { return one->harpy || !one->numbers.empty(); };  // a body or head of the game's people
    // What the listed grown people are made of, and what the animals and things are: a stranger is told by it.
    std::set<std::string> grownNumbers, grownBodies, races, peoples, animals;
    for (const auto& [id, who] : people) {
        const bool listed = listedGrown(id), thing = !listed && (listedThing(id) || (animalsId(id) && std::none_of(who.made.begin(), who.made.end(), persons)));
        for (const auto* one : who.made) {
            if (listed) {
                grownNumbers.insert(one->numbers.begin(), one->numbers.end());
                grownBodies.insert(one->bodies.begin(), one->bodies.end());
            }
            if (listed || childByName(id)) races.insert(one->races.begin(), one->races.end());
            if (listed || thing)
                for (const auto& part : one->parts) (listed ? peoples : animals).insert(familyOf(part));
        }
    }
    // What the looks say of somebody; nothing at all of whoever has none, one that was not read, or one with no part in it
    // that is known for a person's body or head, or a creature's that the listed people have.
    enum class Looks { unsaid, child, face, grown, doubtful };
    const auto looksOf = [&](const Someone& who) {
        const auto any = [&](const auto& says) { return std::any_of(who.made.begin(), who.made.end(), says); };
        if (any([](const Made* one) { return one->childsBody; })) return Looks::child;
        if (any([](const Made* one) { return one->childsHead; })) return Looks::face;
        if (who.unread || none(who, [&](const Made* one) {
                return persons(one) || std::any_of(one->parts.begin(), one->parts.end(), [&](const std::string& part) {
                           const auto family = familyOf(part);
                           return creatures(part) && (twofeet(family) || peoples.count(family));
                       });
            }))
            return Looks::unsaid;
        // A human's body of a number no grown person has, drawn at a child's height, is nobody's to call grown.
        return any([&](const Made* one) { return one->small && !grownNumbers.count(one->smallNumber); }) ? Looks::doubtful : Looks::grown;
    };
    // How right either of them is about those the lists have. One that is wrong about them was read wrong, or the game
    // has changed how it says it: it is not asked about anyone then, and the other still is.
    for (const auto& [id, who] : people) {
        const auto looksSay = looksOf(who);
        if (listedThing(id)) continue;
        // (Those known by name, and by a word of their id whoever has a person's body: a later beast's young is no child. Nor
        // is a "Flower_Girl" both of them call grown: she stays out for that word, and says nothing against either.)
        const bool grownByBoth = who.grown && !who.child && looksSay == Looks::grown;
        if (childByName(id) || (childByWord(id) && !grownByBoth && std::any_of(who.made.begin(), who.made.end(), [](const Made* one) { return !one->numbers.empty(); }))) {
            ++report.listedChildren;
            report.childrenByLooks += looksSay == Looks::child || looksSay == Looks::face;
            report.childrenByWords += who.child;
        } else if (listedGrown(id)) {
            ++report.listedGrown;
            report.grownByLooks += looksSay == Looks::grown;
            report.grownByWords += who.grown && !who.child;
        }
    }
    const auto most = [](std::size_t part, std::size_t whole, int percent) { return part * 100 >= whole * static_cast<std::size_t>(percent); };
    const bool enough = report.listedChildren >= 50 && report.listedGrown >= 1000;
    // (The game has a child's body on nine of its children and calls them adults all the same.)
    report.looks = enough && most(report.childrenByLooks, report.listedChildren, 97) && most(report.grownByLooks, report.listedGrown, 95);
    report.words = enough && most(report.childrenByWords, report.listedChildren, 85) && most(report.grownByWords, report.listedGrown, 95);

    Census census;
    census.people.reserve(people.size());
    Creatures kinds(files.skeletons);
    for (const auto& [id, who] : people) {
        ++report.characters;
        report.unread += who.unread || who.made.empty();
        const bool listed = listedGrown(id);
        const auto looksSay = report.looks ? looksOf(who) : Looks::unsaid;
        Census::Person person;
        std::size_t parts = 0, strange = 0, upright = 0;
        std::set<char> builds;
        std::set<std::string> theirs, bodies;  // the races of their bodies, and those bodies
        std::string stands;                    // the skeleton of a creature that stands as a person, when theirs is one
        bool harpy = false, small = false;
        if (report.looks)
            for (const auto* one : who.made) {
                harpy |= one->harpy;
                small |= one->small;
                builds.insert(one->builds.begin(), one->builds.end());
                theirs.insert(one->races.begin(), one->races.end());
                bodies.insert(one->bodies.begin(), one->bodies.end());
                for (const auto& part : one->parts) {
                    const auto family = familyOf(part);
                    ++parts;
                    // m0001 is what the game calls "twofeet", trolls and knights among them; other bodies of its creatures,
                    // mounts and objects are nobody's a person could be, unless one of its people has them or they stand as one.
                    const bool named = animals.count(family) && !peoples.count(family);
                    upright += twofeet(family) && !named;
                    if (peoples.count(family) || !(named || (creatures(part) && !twofeet(family)))) continue;
                    ++strange;
                    if (!listed && !named && stands.empty()) stands = kinds.upright(part);
                }
            }
        person.build = harpy ? 'h' : builds.size() == 1 ? *builds.begin() : '.';
        const bool body = report.looks && !none(who, persons);
        const bool monsters = id.rfind("monster_", 0) == 0 && upright;  // an animal on two feet is one all the same
        person.thing = !listed && !body && (listedThing(id) || (parts && parts == strange && stands.empty()) || (animalsId(id) && !monsters));
        if (!person.thing) {
            // Listed as grown, somebody is a child only by a body or a word of the game's: a child's face alone is what a
            // player, or a mod for them, may have given a companion.
            const bool byWord = report.words && who.child;
            person.child = byWord || looksSay == Looks::child || (looksSay == Looks::face && !listed);
            person.face = person.child && !byWord && looksSay == Looks::face;
            // A race none of theirs is of is a new one. A body of a new number, of a race that is known, is anyone's yet.
            person.ownBody = !theirs.empty() && std::none_of(theirs.begin(), theirs.end(), [&](const auto& race) { return races.count(race); });
            const bool strangeBody = !person.ownBody && std::any_of(bodies.begin(), bodies.end(), [&](const auto& one) { return !grownBodies.count(one); });
            const bool said = report.words && who.grown;
            person.grown = !person.child && said && looksSay == Looks::grown && !strangeBody;
            // By one of the two alone: by the record where the looks as a whole say nothing, or this one is a creature's that
            // stands as a person; by the look where it has nothing in it that could be a child's.
            person.likely = !person.child && !person.grown &&
                            (said ? !report.looks || looksSay == Looks::grown || (looksSay == Looks::unsaid && !stands.empty())
                                  : looksSay == Looks::grown && !strangeBody && !small);
            if (!person.child && !stands.empty() && std::none_of(census.skeletons.begin(), census.skeletons.end(), [&](const auto& one) { return one.first == stands; }))
                census.skeletons.emplace_back(stands, files.skeletons.at(stands));
        }
        report.children += person.child;
        report.grown += person.grown;
        report.likely += person.likely;
        report.things += person.thing;
        if (!person.thing && !listed && !listedChild(id)) {
            ++report.strangers;
            if (report.some.size() < 12) report.some.push_back(who.id + (person.child ? " (a child)" : person.grown ? " (grown)" : person.likely ? " (likely grown)" : " (nothing said)"));
        }
        census.people.emplace(id, person);
    }
    return census;
}

namespace {
bool ends(std::string_view path, std::string_view end) { return path.size() >= end.size() && path.substr(path.size() - end.size()) == end; }
bool starts(std::string_view path, std::string_view start) { return path.substr(0, start.size()) == start; }
constexpr std::string_view creatureModels = "character/model/2_mon/";

// Which of a folder's tables a file is a part of: characterinfo.staticinfobody and characterinfo.dlc_01.staticinfobody can lie
// in one folder, and one's index says nothing of the other's records. Null when it is no part of any.
Bytes* partOf(std::map<std::string, Table>& tables, const std::string& folder, std::string_view name) {
    for (const std::string_view of : {"characterinfo.", "characterappearanceindexinfo."}) {
        if (!starts(name, of)) continue;
        const bool head = ends(name, ".staticinfoheader");
        const auto end = name.size() - std::string_view(head ? "staticinfoheader" : "staticinfobody").size();
        auto& table = tables[folder + '|' + std::string(name.substr(of.size(), end - of.size()))];
        return of == "characterinfo." ? head ? &table.head : &table.body : head ? &table.looksHead : &table.looksBody;
    }
    return nullptr;
}

// A look as it is taken: what is no text, or has no part in it, was not read.
Look lookOf(std::string path, std::string text, unsigned& unreadable) {
    text = lowered(std::move(text));
    if (text.find("<prefab") == text.npos || std::any_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < ' ' && c != '\t' && c != '\r' && c != '\n'; })) {
        ++unreadable;
        text.clear();
    }
    return {std::move(path), std::move(text)};
}

Bytes fileBytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto size = in.tellg();
    if (size < 0 || size > 256 * 1024 * 1024) throw std::runtime_error("no such file");
    Bytes bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!bytes.empty() && !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("not read");
    return bytes;
}

// What DMM serves: it leaves the archives as they are and has the game read a mod's files from the disk, as its list beside
// the game says ("file", the path in the game, the file). They are plain. They stand beside the game's own, and take nothing back.
void readServed(const std::filesystem::path& game, Files& files) {
    std::ifstream list(game / L"bin64" / L"dmm" / L"manifest.tsv", std::ios::binary);
    std::map<std::string, Table> each;
    for (std::string line; std::getline(list, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        const auto first = line.find('\t'), second = first == line.npos ? line.npos : line.find('\t', first + 1);
        if (second == line.npos || line.compare(0, first, "file") != 0) continue;
        auto path = lowered(line.substr(first + 1, second - first - 1));
        std::replace(path.begin(), path.end(), '\\', '/');
        const bool look = ends(path, ".app_xml"), skeleton = ends(path, ".pab") && starts(path, creatureModels);
        const auto name = std::string_view(path).substr(path.rfind('/') + 1);
        if (!look && !skeleton && !ends(name, ".staticinfobody") && !ends(name, ".staticinfoheader")) continue;
        try {
            const auto from = std::filesystem::u8path(line.substr(second + 1));
            if (skeleton) {
                const auto size = static_cast<std::uint32_t>(std::filesystem::file_size(from));
                files.skeletons[path] = {std::make_shared<const std::filesystem::path>(from), 0, size, size};
            } else if (look) {
                const auto bytes = fileBytes(from);
                files.looks.push_back(lookOf(path, {bytes.begin(), bytes.end()}, files.unreadable));
            } else if (auto* part = partOf(each, "", name)) {
                *part = fileBytes(from);
            } else {
                continue;
            }
            ++files.served;
        } catch (const std::exception&) {
            ++files.unreadable;
        }
    }
    for (auto& [name, table] : each) files.tables.push_back(std::move(table));
}
}

Files read(const std::filesystem::path& game) {
    Files files;
    for (const auto& root : archive::roots(game)) {
        unsigned failed = 0;
        auto rows = archive::scanList(root, {".staticinfoheader", ".staticinfobody", ".app_xml", ".pab"}, [&](std::string_view path) {
            if (ends(path, ".app_xml")) return true;
            if (ends(path, ".pab")) return starts(path, creatureModels);
            const auto name = path.substr(path.rfind('/') + 1);
            return starts(name, "characterinfo.") || starts(name, "characterappearanceindexinfo.");
        }, &failed);
        files.unreadable += failed;
        // In the order they lie on the disk.
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            const int file = a.entry.file && b.entry.file ? a.entry.file->compare(*b.entry.file) : 0;
            return file ? file < 0 : a.entry.offset < b.entry.offset;
        });
        std::map<std::string, Table> each;  // by archive folder: a mod's tables stand beside the game's
        for (const auto& row : rows) {
            const auto name = row.path.substr(row.path.rfind('/') + 1);
            if (ends(row.path, ".pab")) {
                files.skeletons[row.path] = row.entry;
                continue;
            }
            const bool look = ends(row.path, ".app_xml");
            try {
                if (auto* part = look ? nullptr : partOf(each, row.folder, name)) *part = archive::read(row.entry);
                if (!look) continue;
                auto stored = archive::readStored(row.entry);
                std::string text(stored.begin(), stored.end());
                if (row.entry.cipher) hexcrypt::decrypt(text, name);
                if (row.entry.stored != row.entry.decoded) {
                    const auto decoded = archive::decodeLz4({text.begin(), text.end()}, row.entry.decoded);
                    text.assign(decoded.begin(), decoded.end());
                }
                files.looks.push_back(lookOf(row.path, std::move(text), files.unreadable));
            } catch (const std::exception&) {
                ++files.unreadable;
                if (look) files.looks.push_back({row.path, {}});  // whoever wears it is known to have one that was not read
            }
        }
        for (auto& [folder, table] : each) files.tables.push_back(std::move(table));
    }
    readServed(game, files);
    return files;
}

}
