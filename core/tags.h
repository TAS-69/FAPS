#pragma once

#include "shelf.h"

#include <cstdint>
#include <string>
#include <vector>

// Tags: words a pack can be found by. They come from three places, kept apart: the pack's author (Pack::tags, in the pack
// and in its exports), the player (kept on their shelf, core/shelf.h, never in a pack), and F.A.P.S itself, which works
// some out from the pack each time so they cannot go stale. The packs people make and import spell one idea in many ways
// ("Doggy", "DoggyStyle", "doggystyle"): a small vocabulary gives each idea one spelling to show and search by. Only what
// is shown and compared goes through it. What a pack says, and what a player typed, stays as it was written.
namespace faps {
struct Pack;
}
namespace faps::tags {

// ---- Text as it is compared ------------------------------------------------------------------------------

// Lower case, accents off, wide forms narrow ("Été" and "ete", "ＭＭＤ" and "mmd" are the same). For comparing and searching,
// never for showing. Text found inside another before is still found inside it after.
std::string fold(const std::string& text);
// What to sort names by, compared byte by byte: folded, with its numbers in order of size ("Dance 2" before "Dance 10").
std::string orderOf(const std::string& text);

// ---- The vocabulary --------------------------------------------------------------------------------------

// The groups tags are shown in, in this order. `notes` are marks that packs carry for other mods and that tell a player
// little; a window can leave them for last or out.
enum class Group { cast, scene, act, position, mood, place, has, kind, source, notes, other };
const char* groupName(Group group);  // in English: drawn with lang::trc("tag group", ...)

// One idea: its key, which is compared and kept; the one spelling it is shown by; its group, and its place in it. Both
// lead back to the word (`word` below), so whatever a window has of a tag can be asked for, saved and put on another pack.
struct Word {
    std::string key, label;
    Group group = Group::other;
    int place = 0;
};
// The word a tag stands for. One the vocabulary does not know is a word of its own, in `other`, as it is spelt and as long
// as its author made it; an empty key when nothing is left of it.
Word word(const std::string& tag);
// Every word the vocabulary has, in the order they are shown.
const std::vector<Word>& vocabulary();
// A word as the windows show it: the vocabulary's in the player's language, any other as it is spelt. Its `label` stays
// what is kept, compared and put on a pack.
std::string shownAs(const Word& word);
// A tag typed in the player's language as it is kept: the vocabulary's word that is shown so. Any other as it was typed.
std::string meant(const std::string& tag);
// Whether `a` is shown before `b`: by group, by place in it, then by name.
bool before(const Word& a, const Word& b);
// Words that go on from what is being typed, for a list under the box: those of `inUse` (the library's own) and the
// vocabulary's, the ones that begin with it first, `most` at most. Another spelling finds its word ("bj" the Blowjob,
// "mmf" the 1 woman and 2 men). None that is longer than a player's own may be (tidy).
std::vector<Word> suggest(const std::string& typed, const std::vector<Word>& inUse, std::size_t most);

// ---- A pack's tags ---------------------------------------------------------------------------------------

enum From : unsigned { author = 1, own = 2, automatic = 4 };
struct Tag {
    Word word;
    unsigned from = 0;    // From, added up: an author's word that is also worked out has both
    bool hidden = false;  // the player does not want it on this pack
};
// The tags worked out from a pack as it is now: how many it is for and whose their parts are, what it was made from, and
// what it has in it.
std::vector<Word> worked(const Pack& pack);
// What a pack was made from, as the Play window's lists have it: Pack::source, or for a pack made before F.A.P.S kept
// that, "MMD" when it has an MMD camera and else "Earlier imports".
std::string kindOf(const Pack& pack);

// All of a pack's tags put together, each idea once, in the order they are shown; hidden ones are among them, marked.
std::vector<Tag> together(const std::vector<Word>& authors, const std::vector<Word>& worked, const std::vector<Word>& owns,
                          const std::vector<std::string>& hidden);
// The word each of these stands for, one for one.
std::vector<Word> words(const std::vector<std::string>& tags);

// ---- The player's own, on their shelf --------------------------------------------------------------------
// By the key a pack is filed by. Each says whether anything changed, so the shelf is written only then.

// A list the shelf keeps for a pack, empty when there is none. False when what is there is no list of texts, so nothing
// here can tell what it says: edited by hand, or a later version's. It counts as nothing then, and whoever changes the
// list must leave it alone, or everything else in it would be lost with what they could not read.
bool listOf(const shelf::Shelf& shelf, const std::string& pack, const std::string& name, std::vector<std::string>& list);
extern const char* const leftAlone;  // that, for a player to read (lang::shown)

// A tag as typed, tidied: one line, no commas, no spaces at either end, 48 characters at most.
std::string tidy(const std::string& typed);
std::vector<std::string> ownOf(const shelf::Shelf& shelf, const std::string& pack);
std::vector<std::string> hiddenOf(const shelf::Shelf& shelf, const std::string& pack);
// Puts a tag on a pack; several at once with commas between. A tag hidden there is shown again. `why`, when given, says
// what kept a tag from being added, where there is something to say.
bool add(shelf::Shelf& shelf, const std::string& pack, const std::string& typed, std::string* why = nullptr);
// Takes a tag off a pack for this player: their own goes, and one the author or F.A.P.S gave it is hidden.
bool takeOff(shelf::Shelf& shelf, const std::string& pack, const Tag& tag, std::string* why = nullptr);
// Shows a hidden tag again.
bool show(shelf::Shelf& shelf, const std::string& pack, const std::string& key);

}
