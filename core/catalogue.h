#pragma once

#include "cast.h"
#include "pack.h"
#include "shelf.h"
#include "tags.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// The library as a list to look through: one small record for each pack, what it is sorted, filtered and searched by, and
// the order they come in. Pure, with nothing drawn here. A record is worked out once and kept until its pack changes, and
// the order until something it depends on does, so a window asks for the list every frame and pays for it only then.
namespace faps::catalogue {

// ---- One pack --------------------------------------------------------------------------------------------

struct Entry {
    std::string key;                 // what the pack is filed by: its id, or its folder's name (ui/studio.h, packKey)
    std::string name, author, kind;  // kind: what it was made from (tags::kindOf)
    // Seconds on the timeline, all of it and its longest stage, as Pack::duration has it: a stage that loops counts once.
    float seconds = 0.f, longestStage = 0.f;
    int stages = 1;                  // one when the pack is not divided
    int people = 0, women = 0, men = 0, anyone = 0;  // parts, and whose they are
    bool sound = false, camera = false, props = false;
    std::vector<std::string> authorTags;  // as the pack has them
    std::vector<tags::Word> authorWords;  // and the word each stands for
    std::vector<tags::Word> worked;       // the tags worked out from it
    std::vector<cast::Part> authorParts;  // the parts, with the rules the pack has for them
    // The player's side.
    std::vector<std::string> ownTags;     // as they typed them
    std::vector<tags::Word> ownWords;     // and the word each stands for
    std::vector<tags::Tag> words;    // the tags put together, each idea once, in the order shown; the hidden ones marked
    cast::From from = cast::From::unknown;
    std::vector<cast::Part> parts;   // the parts as they stand for this player, for "fits who is near" and their labels
    std::int64_t added = 0, played = 0;  // seconds since 1970; 0 for not known, never
    int plays = 0;
    bool favourite = false;
    // Whether a tag, by its key, is on it and not hidden.
    bool tagged(const std::string& tag) const;

    // For sorting and searching, made once. `about` is the pack's own text, `searched` that with the tags.
    std::string nameOrder, authorOrder, kindOrder, kindKey, about, searched;
    std::string place;       // as its Source has it
    std::int64_t found = 0;
};

// The player's own marks on a pack, on their shelf. Each says whether anything changed, so the shelf is written only then.
// The day it arrived is kept from the first time only: for a pack already there before F.A.P.S kept this, whoever calls
// gives the best guess there is (its folder's own date).
bool noteAdded(shelf::Shelf& shelf, const std::string& key, std::int64_t when);
// Once for each scene started, not each lap or each look at the timeline.
bool notePlayed(shelf::Shelf& shelf, const std::string& key, std::int64_t when);
bool setFavourite(shelf::Shelf& shelf, const std::string& key, bool favourite);

class Catalogue {
public:
    struct Source {
        std::string key;
        const Pack* pack = nullptr;
        // Anything that changes when the pack does (its file's time and size); 0 when nobody can say, and the pack is
        // looked at again each time.
        std::uint64_t stamp = 0;
        // Where the pack is kept, compared byte by byte between two of one name. Given, names go as the Play window's list
        // has always had them: by their letters, case aside, and nothing cleverer, so a list nobody has touched is in the
        // order it always was. Not given, as tags::orderOf has them.
        std::string place;
        // The day its folder says it came, for a pack whose day was never noted; 0 when nobody can say. It is only shown and
        // sorted by: reading a library writes nothing on the shelf.
        std::int64_t found = 0;
    };
    // Brings the list level with the library: entries()[i] is library[i]. Only packs that are new or have changed are
    // worked out again; the player's side is taken from the shelf for all. For when the library was read, not every frame.
    void refresh(const std::vector<Source>& library, const shelf::Shelf& shelf);
    // The pack at that place in the library changed (saved from the Studio).
    void changed(std::size_t at, const Source& pack, const shelf::Shelf& shelf);
    // What the player keeps for one pack changed: a tag, a favourite, a play, a rule. Or for several at once, which costs
    // hardly more than one: the whole library is gone over once however many there are.
    void shelved(const std::string& key, const shelf::Shelf& shelf);
    void shelved(const std::vector<std::string>& keys, const shelf::Shelf& shelf);

    const std::vector<Entry>& entries() const { return entries_; }
    const Entry* find(const std::string& key) const;
    // Another number after each of those above, for whoever keeps something worked out from the list.
    std::uint64_t generation() const { return generation_; }

private:
    std::vector<Entry> entries_;
    std::vector<std::uint64_t> stamps_;
    std::vector<std::string> signs_;  // the names the player signs their own packs with
    std::uint64_t generation_ = 1;
    void sides(const shelf::Shelf& shelf);
    void spell();
};

// ---- Sorting ---------------------------------------------------------------------------------------------

enum class SortBy { name, length, cast, kind, author, added, played, plays };
constexpr int sortCount = 8;
const char* sortName(SortBy by);          // "Name", "Length"..., for the list to choose from: lang::trc("sort by", ...) draws it
bool usuallyDescending(SortBy by);        // the way round to start with: newest, latest and most first, the rest smallest first
const char* directionName(SortBy by, bool descending);  // "A to Z", "Longest first"...: lang::tr draws it

struct Order {
    SortBy by = SortBy::name;
    bool descending = false;
    bool favouritesFirst = false;
    bool operator==(const Order& other) const { return by == other.by && descending == other.descending && favouritesFirst == other.favouritesFirst; }
};
// Whether `a` comes before `b`. Where the choice says nothing between two they go by name, A to Z whichever way round the
// list is, then by where they are kept and by key, so a tie always falls the same way. A pack without what is sorted by (no author, no known day,
// never played) comes after those that have it, whichever way round. For Most played, never is a number like any other.
bool before(const Entry& a, const Entry& b, const Order& order);
// To and from one line of text, for the settings ("length descending favourites"). Anything unknown in it is passed over.
std::string writeOrder(const Order& order);
Order readOrder(const std::string& text);

// What a row shows for what the list is sorted by: "1:32.5", "2 people", "12 plays", "3 days ago". `now` in seconds
// since 1970. In the player's language, for drawing alone.
std::string figure(const Entry& entry, SortBy by, std::int64_t now);

// ---- Filtering -------------------------------------------------------------------------------------------

// One thing asked of a pack.
struct Term {
    enum class What { tag, kind, cast, length, favourite, nearby };  // nearby: fits who is near
    What what = What::tag;
    std::string text;            // a tag's or a kind's word as shown; what it is compared by is worked out from it
    float low = 0.f, high = 0.f; // for cast, how many; for length, seconds. No upper end when `high` is 0
    bool operator==(const Term& other) const { return what == other.what && text == other.text && low == other.low && high == other.high; }
};
Term tagTerm(const std::string& tag);
Term kindTerm(const std::string& kind);
// Either way round, and nothing below 0. castTerm(2, 2) for exactly two.
Term castTerm(int low, int high);
Term lengthTerm(float low, float high);
Term favouriteTerm();
Term nearTerm();                           // fits who is near, as the caller tells it

// A pack is shown when it has every one of `all`, at least one of `any` (if there are some) and none of `none`, and the
// text typed is somewhere in it.
struct Filter {
    std::string text;
    std::vector<Term> all, any, none;
    bool empty() const { return text.empty() && !count(); }
    std::size_t count() const { return all.size() + any.size() + none.size(); }
    bool operator==(const Filter& other) const { return text == other.text && all == other.all && any == other.any && none == other.none; }
};
// Where a term is in a filter, and moving it: for a button that goes from off to must have, to must not, to off.
enum class Say { off, all, any, none };
Say sayOf(const Filter& filter, const Term& term);
void setSay(Filter& filter, const Term& term, Say say);
// How many people, or how long, as one range that must be met: for a pair of sliders. Both 0 takes it out again.
void setRange(Filter& filter, Term::What what, float low, float high);
bool rangeOf(const Filter& filter, Term::What what, float& low, float& high);

// Whether a pack fits who is near, as whoever has that list says (cast::fits over Entry::parts). `stamp` changes when the
// answer may: the people near, their bodies becoming known.
struct Near {
    std::uint64_t stamp = 0;
    std::function<bool(const Entry&)> fits;
};
// Without a Near, a term asking for it says nothing either way.
bool matches(const Entry& entry, const Filter& filter, const Near* who = nullptr);

// To and from one line of text, for the settings:
//   text:"slow dance" tag:Kissing -tag:Forced ~kind:MMD ~kind:Studio cast:2-3 length:30- favourite near
// A term by itself must be had; - before it, must not; ~, one of those is enough. Words on their own are text to search
// for. Letters outside ASCII are written as JSON has them, so the line is the same whatever it is kept in. Reading keeps
// what it understands and answers false when there was more; that is given in `unread`, when wanted.
std::string writeFilter(const Filter& filter);
bool readFilter(const std::string& text, Filter& filter, std::vector<std::string>* unread = nullptr);
// Whether one line of text comes back whole from Settings.ini: game/config.h reads 511 characters of a value.
bool fitsSettings(const std::string& text);

// ---- The list --------------------------------------------------------------------------------------------

// The packs a filter lets through, in order: their places in `entries`.
std::vector<std::size_t> arrange(const std::vector<Entry>& entries, const Filter& filter, const Order& order, const Near* who = nullptr);

// A word and how many packs have it.
struct Count {
    tags::Word word;
    int packs = 0;
};

// The list as it stands, kept. Ask for it every frame: it is worked out again only when the catalogue, the filter, the
// order or who is near has changed.
class View {
public:
    const std::vector<std::size_t>& rows(const Catalogue& catalogue, const Filter& filter, const Order& order, const Near* who = nullptr);
    // Another number whenever rows() gave another list, for what a window builds from it (its folders).
    std::uint64_t generation() const { return generation_; }
    // Every tag and every kind in the library, in the order they are shown, each with how many of the packs now listed
    // have it - so a filter's buttons say what they would leave, and those with none can be greyed. After rows().
    const std::vector<Count>& tagCounts(const Catalogue& catalogue);
    const std::vector<Count>& kindCounts(const Catalogue& catalogue);

private:
    void count(const Catalogue& catalogue);
    std::vector<std::size_t> rows_;
    Filter filter_;
    Order order_;
    std::uint64_t seen_ = 0, near_ = 0, generation_ = 0, counted_ = 0;
    bool nearAsked_ = false;
    std::vector<Count> tags_, kinds_;
};

}
