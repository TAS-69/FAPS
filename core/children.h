#pragma once

#include "archive.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// Children are never cast, by any route: who is a child by the game's id for them, for all of F.A.P.S to go by. And only
// children are kept out for being one: nobody is by their height, race, voice or face.
//   1. The installed game's own files say who is a child and who is grown (core/census.h), of everyone an update, a DLC or
//      a mod's files add, too. They are read at every start.
//   2. The lists here are of the game's 2.07.03. They hold until those files are read, and where they cannot be.
//   3. A stranger to both, or of whom the files say half, is looked at once the game draws them (mayBeChild).
namespace faps {

inline std::string lowered(std::string text) {
    for (auto& c : text) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return text;
}

struct Census {
    struct Person {
        bool child = false, thing = false;
        bool face = false;     // a child by their head alone: said of nobody the player plays
        bool grown = false;    // both the record and the look say so
        bool likely = false;   // one of them does, and nothing speaks against it: once they are seen not to have a child's body
        bool ownBody = false;  // a body of a race none of the listed people is of: a new one's, of whatever proportions
        char build = '.';      // as grownBuilds has them
    };
    std::unordered_map<std::string, Person> people;  // by id, in small letters: everybody in the files, person or not
    // The skeletons new people stand on that are among the creatures' ("character/model/2_mon/..."), as a harpy's is, and
    // where each is read from: the game's archives, or a mod's own file.
    std::vector<std::pair<std::string, archive::Entry>> skeletons;
};
// Set once, when they have been read, and never taken away again.
inline std::atomic<const Census*> liveCensus{nullptr};
inline std::atomic<bool> censusUnderWay{false};  // they are being read right now
inline const Census::Person* countedAs(const std::string& id) {
    const auto* census = liveCensus.load(std::memory_order_acquire);
    if (!census) return nullptr;
    const auto found = census->people.find(lowered(id));
    return found == census->people.end() ? nullptr : &found->second;
}

// A word of the id says so: NHM_Child_MiddleCitizen_6011, and one run into another word, "MiddleChild".
inline bool childByWord(const std::string& id) {
    static constexpr std::string_view young[]{"child", "children", "kid", "kids", "baby", "infant", "toddler", "boy", "girl"};
    std::string whole, part;  // the word so far, and what of it follows its last capital: "MiddleChild" has two words in it
    bool found = false;
    const auto says = [&](std::string& word) {
        for (const auto& w : young) found |= word == w;
        word.clear();
    };
    for (std::size_t i = 0; i < id.size(); ++i) {
        const auto c = static_cast<unsigned char>(id[i]);
        if (!std::isalpha(c)) {
            says(whole);
            says(part);
            continue;
        }
        const bool capital = std::isupper(c) != 0;
        const bool afterSmall = i && std::islower(static_cast<unsigned char>(id[i - 1]));
        const bool beforeSmall = i + 1 < id.size() && std::islower(static_cast<unsigned char>(id[i + 1]));
        if (capital && (afterSmall || beforeSmall)) says(part);
        whole += static_cast<char>(std::tolower(c));
        part += static_cast<char>(std::tolower(c));
    }
    says(whole);
    says(part);
    return found;
}

// The characters left out though no word of their id says why, by how the game's own files (2.07.03) make them. Every one of
// the 202 people it gives a child's body or face (its "40" meshes) is caught by the words above or stands here, whatever
// its table calls them: it tags nine of those as grown. A list of facts, kept by hand: after an update of the game,
// tools\people says who is missing from it, and an update needs no run of it: core/census.h.
// It is about who one of the game's own people is, and nothing of it is asked while the game runs. Nobody's face or voice is
// ever read: a player may give their own characters any face the game offers, and "girl" and "boy" in a voice's name are
// its pitch (grown people have them too).
inline constexpr std::string_view childrenByName[]{
    "Character_Narration", "NHM_Beggar_3239", "NHM_Beggar_3240", "NHM_Beggar_3241", "NHM_Beggar_3242",
    "NHM_Beggar_3243", "NHM_Buddhist_Shay_Monk_1", "NHM_Buddhist_Shay_Monk_2", "NHM_Buddhist_Shay_Monk_3",
    "NHM_Buddhist_Shay_Monk_4", "NHM_CatManager_200050004", "NHM_CatManager_9418", "NHM_CatnipManager_9419",
    "NHM_Choir_1", "NHM_Choir_10", "NHM_Choir_101023", "NHM_Choir_11", "NHM_Choir_12", "NHM_Choir_2", "NHM_Choir_3",
    "NHM_Choir_4", "NHM_Choir_5", "NHM_Choir_6", "NHM_Choir_7", "NHM_Choir_8", "NHM_Choir_9", "NHM_Citizen_9417",
    "NHM_Citizen_9421", "NHM_Citizen_9422", "NHM_Citizen_BackPack_9399", "NHM_Citizen_BackPack_9400", "NHM_Corpse_3569",
    "NHM_Criminal_PickPocket_8", "NHM_Drugged_Shay_9385", "NHM_Drugged_Shay_9393", "NHM_Noble_100076", "NHM_Noble_3004",
    "NHM_Noble_3046", "NHM_Noble_3102", "NHM_Noble_3103", "NHM_Noble_3264", "NHM_Noble_3368", "NHM_Noble_Zoo_8",
    "NHM_Pororin_Assistant", "NHM_Pororin_Citizen_30", "NHM_Skoghorn_Citizen_Rabbit_1", "NHM_Technician_9420",
    "NHM_Technician_9430", "NHM_Unique_Arken_497", "NHM_Unique_Buddhist_Shay_Chief_Monk",
    "NHM_Unique_Buddhist_Shay_DeputyChief_Monk", "NHM_Unique_Citizen_1910", "NHM_Unique_Daniel_Celeste_3017",
    "NHM_Unique_Dog_Pet_Store", "NHM_Unique_Florin_hider_0001", "NHM_Unique_Florin_hider_0002",
    "NHM_Unique_Florin_hider_0003", "NHM_Unique_Polan", "NHM_Unique_Pororin_Assistant", "NHM_Unique_treasurebox_Shay_1",
    "NHM_Unique_Willian_3632", "NHW_Beggar_3773", "NHW_Beggar_3774", "NHW_Beggar_3775", "NHW_Beggar_3776",
    "NHW_Beggar_3777", "NHW_CatManager_9423", "NHW_CatnipManage_9424", "NHW_Citizen_9422", "NHW_Citizen_9426",
    "NHW_CrowBrotherhood_DualDagger_53179", "NHW_CrowBrotherhood_OneHandSword_53178",
    "NHW_CrowBrotherhood_OneHandSword_53196", "NHW_Noble_102003", "NHW_Noble_102004", "NHW_Noble_3602",
    "NHW_Noble_3603", "NHW_Noble_3604", "NHW_Noble_3619", "NHW_Noble_3622", "NHW_Noble_3741", "NHW_Noble_Zoo_6",
    "NHW_Skoghorn_Citizen_Rabbit_1", "NHW_Technician_9425", "NHW_Unique_Arken_Brother_499", "NHW_Unique_Cat_Pet_Store",
    "NHW_Unique_Shay_Research", "NLM_Unique_mushroom_200200023", "NLM_Unique_Ponto_200200012",
    "NLW_Unique_Bilwise_200200003",
};

inline bool sameId(std::string_view name, const std::string& id) {
    if (name.size() != id.size()) return false;
    for (std::size_t i = 0; i < id.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(name[i])) != std::tolower(static_cast<unsigned char>(id[i]))) return false;
    return true;
}

inline bool childByName(const std::string& id) {
    for (const auto& name : childrenByName)
        if (sameId(name, id)) return true;
    return false;
}

inline bool listedChild(const std::string& id) { return childByWord(id) || childByName(id); }
inline bool childsId(const std::string& id) {
    if (listedChild(id)) return true;
    const auto* counted = countedAs(id);
    return counted && counted->child;
}
// The same of the character the player plays: a later update's may be a child as well. By who they are alone, never by the
// face they were given.
inline bool playedChild(const std::string& id) {
    if (listedChild(id)) return true;
    const auto* counted = countedAs(id);
    return counted && counted->child && !counted->face;
}

// Grown people are known by who they are too, so that nobody's height is held against them: a witch, a companion or anyone
// else a slider has made small is as grown as before. These are the ids of everyone the game's own files (2.07.03, its DLC
// too) call grown and give no sign of a child, each as the number below. Dwarves are among them: they are grown people of a
// child's height, with a body and faces of their own, never a child's. Whoever is in neither list (a later update's, a
// mod's) is known by the game's files as they are now.
inline constexpr std::uint32_t grownPeople[]{
#include "grown.inc"
};

constexpr std::uint32_t idNumber(std::string_view id) {  // FNV-1a of the id in small letters, as tools\people writes them
    std::uint32_t number = 0x811c9dc5u;
    for (const char c : id) number = (number ^ static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c)) * 0x01000193u;
    return number;
}
template <std::size_t N>
constexpr bool inOrder(const std::uint32_t (&numbers)[N]) {
    for (std::size_t i = 1; i < N; ++i)
        if (numbers[i - 1] >= numbers[i]) return false;
    return true;
}
static_assert(inOrder(grownPeople), "core\\grown.inc is sorted, to be searched");

// Whom the game's list of characters has that are no people: animals, mounts (a riding bear is a bear), machines, ships,
// wagons, plants, drones, objects. By their id's first word, for those of a later update too, and else by the bodies the
// game's own files give them. They are never listed and never cast: many have joints of the names a person's have.
inline constexpr std::uint32_t things[]{
#include "things.inc"
};
static_assert(inOrder(things), "core\\things.inc is sorted, to be searched");
inline bool animalsId(const std::string& id) {
    for (const std::string_view word : {"animal_", "monster_", "vehicle_", "horse", "gimmick", "riding_"})
        if (id.size() >= word.size() && sameId(word, id.substr(0, word.size()))) return true;
    return false;
}
inline bool listedThing(const std::string& id) { return std::binary_search(std::begin(things), std::end(things), idNumber(id)); }
inline bool listedGrown(const std::string& id) {
    return !listedChild(id) && std::binary_search(std::begin(grownPeople), std::end(grownPeople), idNumber(id));
}

inline bool notPersonsId(const std::string& id) {
    // By the list and a word only while the files say nothing: a "Horse_Trainer" they give a person's body is a person.
    const auto* counted = countedAs(id);
    return counted ? counted->thing : listedThing(id) || animalsId(id);
}

inline bool grownsId(const std::string& id) {
    if (childsId(id)) return false;
    if (listedGrown(id)) return true;
    const auto* counted = countedAs(id);
    return counted && counted->grown;
}

// Whether somebody drawn is to be taken for a child, by their body as it is: `childs`, it has the bones of the game's child
// body, at any size (Fit::childs); `leg`, their legs in metres. Being small makes nobody a child of whom anything at all is
// known, whatever their race. Legs are asked of two: a person who is in no list and no file, and one new to the lists of
// whom the files say one thing and its opposite (an adult by the record, with a body no grown person has, drawn at a child's
// height). A child's height and nothing clear to say otherwise is no one to take a chance with.
inline bool mayBeChild(const std::string& id, bool childs, float leg) {
    const auto* counted = countedAs(id);
    if (childs) return !(grownsId(id) && counted && counted->grown && counted->ownBody);
    return !grownsId(id) && !(counted && counted->likely) && leg < .70f;
}
// Whether one look at them is not enough to say yes: in some of their animations a child's joints are not where their body has
// them. So somebody small of whom only one of the files' two witnesses speaks is measured at several moments, some seconds
// apart, and one of them is enough for a no. So is a stranger as tall as a house, whose measure may have been misread.
inline bool seenOftenFirst(const std::string& id, float leg) {
    if (grownsId(id)) return false;
    const auto* counted = countedAs(id);
    return (counted && counted->likely && leg < .70f) || leg > 4.f;
}

// Which skeleton each of them is drawn on: m a man's, w a woman's, t a giant's, h a harpy's (grown, all of them); "." for
// whoever only a look at them can tell.
inline constexpr char grownBuilds[]{
#include "grown_builds.inc"
};
static_assert(std::size(grownBuilds) == std::size(grownPeople) + 1, "core\\grown_builds.inc goes with core\\grown.inc");

// The first word of that skeleton's file ("phw"; "harpy" for hers), for somebody the game's own files call grown; empty for anyone else. Those
// it names are known at once, wherever they are: nothing of them has to be drawn first.
inline const char* grownsBuild(const std::string& id) {
    if (!grownsId(id)) return "";
    const auto number = idNumber(id);
    const auto at = std::lower_bound(std::begin(grownPeople), std::end(grownPeople), number);
    const auto* counted = countedAs(id);
    switch (at != std::end(grownPeople) && *at == number ? grownBuilds[at - std::begin(grownPeople)] : counted ? counted->build : '.') {
    case 'm': return "phm";
    case 'w': return "phw";
    case 't': return "ptm";
    case 'h': return "harpy";
    default: return "";
    }
}

}
