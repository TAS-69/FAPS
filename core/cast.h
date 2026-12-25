#pragma once

#include "pack.h"
#include "shelf.h"

#include <cstdint>
#include <string>
#include <vector>

// Who may take which part: the rules a pack's author sets on its roles (RoleRule, core/pack.h), the player's own changes to
// them, and the casts a player keeps by name. Pure: whoever draws the list says who is near and what is known of them.
//
// Children are never cast. The game's own guards keep that (the id filter of nearbyCharacters in game/world.cpp and the
// measured legs in game/stage.cpp), and they stay the last word: nothing here casts anyone, it only says who may not be.
// It asks the same first, before any rule, so neither a rule that names a child, nor a saved cast, nor a change the player
// makes can answer yes for one, and no field can switch it off.
namespace faps::cast {

// ---- People and bodies -----------------------------------------------------------------------------------

// Whether the game's id for someone says they are a child, and whether it says they are a person at all. As the cast
// lists read ids, and a little stricter: a word run into the next ("MiddleChild") counts too.
bool childId(const std::string& id);
bool personId(const std::string& id);
// Whose parts the id says somebody takes: "male", "female", or empty when it does not say. The game's people have their kind
// in capitals before all else, ending in M or W: NHM_, NDW_, NPDM_, and a later people's as well.
std::string idSex(const std::string& id);

// The skeletons people are drawn with, for a list to choose from. Four have a name here: goblins, dwarves and orcs are drawn
// with the man's and the woman's, trolls and ogres with the giant's, harpies with their own. After them come the others the
// installed game has (alsoBodies). A rule may name one that is in neither (of a DLC the player has not got, or a slip): only
// somebody with that very body may take the part, so it lets nobody in rather than anybody. No list here says who is grown:
// a child is refused before any rule is asked.
struct Body {
    std::string id;     // "phw": the first word of the skeleton file's name
    const char* label;  // "a woman's build"; null for one without a name here (buildOf)
    const char* sex;    // "female"; empty when the skeleton's name does not say
};
// From any thread; what it gives stays good for as long as the game runs.
const std::vector<Body>& bodies();
// The skeletons of the game's people beside the four above, by the first word of their file ("ppdm"), as the installed game has them: a DLC's too.
void alsoBodies(const std::vector<std::string>& names);
// A body in words, as they stand in a rule's ("a woman's build", "the build ppdm"), in English (lang::shown).
std::string buildOf(const std::string& body);
// What a rule's list offers: every body above, then those the rule names that this game has not, to be taken off again.
std::vector<std::string> bodiesFor(const RoleRule& rule);
// Which skeleton a character is drawn with, by the file the game gives (game/pose.h, bodyOf); empty for none. The creatures'
// files all begin alike: one of those (cd_m0071_00_lamia.pab) is known by what comes after the numbers.
std::string bodyOf(const std::string& modelPath);

// Someone near, as far as they are known.
struct Person {
    std::string name;       // as the lists show them
    std::string id;         // the game's own name for them
    std::uint32_t key = 0;  // and its key
    bool player = false;
    std::string sex;        // whose parts they take: "male", "female", or empty while nothing says (the Play window's sexOf)
    std::string body;       // bodyOf; empty until they have been drawn
    // Whether their legs were measured as a grown person's (the SDK's castable, or the scene's own look). The player is
    // not asked: the game's guards leave them out too, and castable answers no for them.
    enum class Grown { unknown, yes, no } grown = Grown::unknown;
    bool offered = true;    // may be cast without being chosen: the player, or someone close by
};

// ---- May this person take this part? ---------------------------------------------------------------------

struct Answer {
    // notYet: something the rule asks about is not known until they are drawn; or, when their body has been seen and does not
    // say whether they are a man or a woman (sexUnknown), until the player does. Chosen by hand, they may have the part.
    enum class Verdict { yes, notYet, no };
    enum class Reason { none, child, notPerson, unknown, playerOnly, notPlayer, named, sex, body, bodyUnknown, sexUnknown };
    Verdict verdict = Verdict::yes;
    Reason reason = Reason::none;
    std::string why;  // for a player to read, a whole sentence; empty for a yes
    // For a yes, how well it suits: 0 made for the other sex (they still may), 1 nothing says, 2 made for them, 3 the
    // part names them. A rule that lets in men and women alike, by their bodies or by a list of names, does not say whose
    // part it is; the part's preference does then, so of several it names, one made for the other sex is still a 0.
    int suits = 1;
    bool yes() const { return verdict == Verdict::yes; }
};
// Whether someone may be cast at all, whatever the part: never a child, nor an animal.
Answer mayBeCast(const Person& person);

// A part as it stands for this player.
struct Part {
    std::string name;      // the role's
    std::string sex;       // whose part it is by preference (roleSex)
    RoleRule rule;         // the author's, or the player's in its place
    bool bound = false;    // the author locked it and the pack is someone else's: the player cannot change it
    bool changed = false;  // the player's own rule stands here instead of the author's
};
Answer mayTake(const Part& part, const Person& person);

// A rule in a few words, for beside a part's name ("the player only", "a woman, never the player", "Lyselia only"); empty
// for one that asks nothing.
std::string describe(const RoleRule& rule);
// What is wrong with a rule, for whoever sets it: it names a child, or something that is no person, or somebody by nothing
// the game knows them by, or bodies none of which is of the sex it asks for. Empty when nothing is. Of a body that is not
// known here nothing is said: somebody may well have it, in a game with more in it than this one.
std::string trouble(const RoleRule& rule);
// A character as a rule or a saved cast names them. Nobody (all empty) for one who may not be cast.
RoleRule::Person named(const Person& person);
// Whether someone is the character named so: by the game's own name for them, and by its key for them only while either has
// no name. A key is a number in the game's tables, which an update or another mod can give to somebody else.
bool isThem(const RoleRule::Person& named, const Person& person);

// ---- Casting ---------------------------------------------------------------------------------------------

// fillParts (core/pack.h) keeping the parts' rules: with none set it fills exactly as that does. Parts that few can take
// get someone who can, moving those it placed itself; parts nobody near may take stay open. Whoever stands in a part
// they may not take is taken out of it first, even when they were put there by hand, and the part filled like the others.
// Such a part is no longer `fixed` afterwards, so a caller that passes over the fixed ones takes the change over too, and
// can let go of having chosen them.
void fill(const Pack& pack, const std::vector<Part>& parts, const std::vector<Person>& people, std::vector<int>& cast, std::vector<bool>& fixed);
// Whether everyone near could fill every part at once, each with someone it is made for: what "fits who is near" asks.
// Somebody whose sex or body is not known yet counts as fitting; nobody who may be a child does.
bool fits(const std::vector<Part>& parts, const std::vector<Person>& people);
// Why a part stays open when nobody near may take it ("Nobody near can take this part: it is for Lyselia only."); empty
// when somebody may, or may once they are drawn.
std::string nobody(const Part& part, const std::vector<Person>& people);

// ---- Whose pack it is, and the player's own rules --------------------------------------------------------

// Whether the player made or imported a pack, or has it from someone else. A pack does not record that, and cannot: the
// file is the same on both sides. So it is noted on the player's shelf as it arrives (noteFrom). For the packs that were
// there before, only the author's name in it says anything: one signed with a name the player signs their own with
// (`signs`) is the player's, one signed with any other is not. One nobody signed may be either, since importing and New
// pack leave the name out and so do many who share theirs: `unknown`, until the player says it is their own (noteFrom).
enum class From { unknown, player, elsewhere };
From fromOf(const std::string& author, const std::string& key, const shelf::Shelf& shelf, const std::vector<std::string>& signs = {});
// What was noted, if anything was.
bool noted(const shelf::Shelf& shelf, const std::string& key, From& from);
// True when it changed. A pack that was the player's stays theirs when its own export is installed over it. `unknown` is
// nothing to note.
bool noteFrom(shelf::Shelf& shelf, const std::string& key, From from);
// Takes back what was noted, for a player who said a pack was theirs and did not mean to: whose it is goes by its author's
// name again. A rule already put into the pack stays there. True when something had been noted.
bool forgetFrom(shelf::Shelf& shelf, const std::string& key);

// A pack's parts as its author has them, and those as they stand for this player.
std::vector<Part> partsOf(const Pack& pack);
std::vector<Part> partsFor(std::vector<Part> authors, const std::string& key, const shelf::Shelf& shelf, From from);

// Sets a part's rule for the player. `inPack`: into `pack`, the player's own, which the caller then saves. `onShelf`:
// kept on their side, and the pack left as it is, because it is someone else's or may be. `refused`, with why, and nothing
// changed: the author locked the part, or the rule could never be met, or what the shelf has there cannot be read.
// A lock binds while nobody knows whose a pack is, too. Only somebody whose own pack it is can set one, and theirs is
// noted, so one that is not came from elsewhere. Once the player says a pack is their own, setting the rules they had for
// it again (partsFor) puts them into it, and takes them off the shelf.
enum class Kept { refused, inPack, onShelf };
Kept setRule(Pack& pack, const std::string& key, shelf::Shelf& shelf, From from, std::size_t role, const RoleRule& rule, std::string& why);
// Back to what the author set. True when the player had changed it.
bool resetRule(const Pack& pack, const std::string& key, shelf::Shelf& shelf, std::size_t role);

// ---- Saved casts -----------------------------------------------------------------------------------------

struct Seat {
    enum class Who { open, player, person };
    int role = 0;
    std::string part;          // the role's name, to find it again in a pack that has changed
    Who who = Who::open;       // open: filled as usual
    RoleRule::Person person;
};
struct Saved {
    std::string name;
    std::vector<Seat> seats;
};
// The casts the player keeps for a pack, in the order they were first saved.
std::vector<Saved> savedOf(const shelf::Shelf& shelf, const std::string& key);
// The cast as it stands, ready to keep. `cast` per part: an index into `people`, or -1. Nobody who may not be cast is in it.
Saved savedFrom(const std::string& name, const std::vector<Part>& parts, const std::vector<Person>& people, const std::vector<int>& cast);
// Keeps one, in place of the one of that name (however its case). False, with why when wanted, when it has no name, or the
// pack has 64 already, or what the shelf has there cannot be read. What is kept beside it is left as it is written, though
// this version may not understand it all.
bool save(shelf::Shelf& shelf, const std::string& key, const Saved& saved, std::string* why = nullptr);
bool forget(shelf::Shelf& shelf, const std::string& key, const std::string& name);
// Gives one another name, in its place among the others. False, with why when wanted, when there is none of that name, or
// the new one is empty or another cast's (however its case).
bool rename(shelf::Shelf& shelf, const std::string& key, const std::string& name, const std::string& to, std::string* why = nullptr);

struct Loaded {
    struct Seat {
        // open: not in the saved cast, for the window to fill as usual; absent: not near; waiting: near, and the part's
        // rule cannot be answered until they are drawn; refused: they may not take it; gone: the pack has no such part.
        enum class State { open, filled, absent, waiting, refused, gone };
        int role = -1;
        std::string part, who;  // the part's name, and whom the cast has for it
        State state = State::open;
        std::string why;        // for a player to read; empty for open and filled
        // And who that is to the game, for whoever waits for them: two in one cast can be called the same, so `who` does not
        // say it. Nobody for the player's part, and for one that is open.
        RoleRule::Person person;
    };
    std::vector<int> cast;    // per part: an index into `people`, or -1
    std::vector<Seat> seats;  // per part, in their order, then those that are gone
    bool whole = true;        // everyone in the saved cast has their part
};
// Finds a saved cast's people among those near, and only there; the nearest where several are the same character.
Loaded load(const Saved& saved, const std::vector<Part>& parts, const std::vector<Person>& people);

}
