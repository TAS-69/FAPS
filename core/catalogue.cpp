#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "catalogue.h"
#include "lang.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace faps::catalogue {
namespace {

const char* const addedName = "library.added";
const char* const playedName = "library.played";
const char* const playsName = "library.plays";
const char* const favouriteName = "library.favourite";

// A day kept on the shelf, which may have been edited by hand: nothing before 1970 or past the year 5000.
std::int64_t timeOn(const shelf::Shelf& shelf, const std::string& key, const char* name) {
    double value = 0.;
    return shelf::number(shelf, key, name, value) && value > 0. && value < 1e11 ? static_cast<std::int64_t>(value) : 0;
}
int countOn(const shelf::Shelf& shelf, const std::string& key, const char* name) {
    double value = 0.;
    return shelf::number(shelf, key, name, value) && value > 0. ? static_cast<int>((std::min)(value, 1e9)) : 0;
}

// A name to sort by as _stricmp compares it: A to Z made small, every other byte as it is, and no further than a zero.
std::string plainOrder(const std::string& name) {
    std::string out(name.c_str());
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return out;
}

// What the pack alone says.
Entry facts(const std::string& key, const Pack& pack, const std::string& place) {
    Entry e;
    e.key = key;
    e.place = place;
    e.name = pack.name;
    e.author = pack.author;
    e.kind = tags::kindOf(pack);
    e.seconds = pack.duration();
    e.stages = (std::max)(1, static_cast<int>(pack.sections.size()));
    e.longestStage = pack.sections.empty() ? e.seconds : 0.f;
    for (const auto& s : pack.sections) e.longestStage = (std::max)(e.longestStage, s.end - s.start);
    e.authorParts = cast::partsOf(pack);
    e.people = static_cast<int>(e.authorParts.size());
    for (const auto& part : e.authorParts) {
        e.women += part.sex == "female";
        e.men += part.sex == "male";
    }
    e.anyone = e.people - e.women - e.men;
    e.sound = !pack.sounds.empty();
    e.camera = !pack.cameras.empty() || std::any_of(pack.shots.begin(), pack.shots.end(), [](const Shot& s) { return !s.cue; });
    e.props = !pack.attachments.empty();
    e.authorTags = pack.tags;
    e.authorWords = tags::words(pack.tags);
    e.worked = tags::worked(pack);
    e.nameOrder = place.empty() ? tags::orderOf(e.name) : plainOrder(e.name);
    e.authorOrder = tags::orderOf(e.author);
    e.kindOrder = tags::orderOf(e.kind);
    e.kindKey = tags::word(e.kind).key;
    // Each on a line of its own, so nothing is found across two of them.
    e.about = tags::fold(pack.name) + '\n' + tags::fold(pack.author) + '\n' + tags::fold(pack.source) + '\n' + tags::fold(pack.about) + '\n';
    return e;
}

// And what the player keeps for it.
void side(Entry& e, const shelf::Shelf& shelf, const std::vector<std::string>& signs) {
    e.ownTags = tags::ownOf(shelf, e.key);
    e.ownWords = tags::words(e.ownTags);
    const auto hidden = tags::hiddenOf(shelf, e.key);
    e.words = tags::together(e.authorWords, e.worked, e.ownWords, hidden);
    e.from = cast::fromOf(e.author, e.key, shelf, signs);
    e.parts = cast::partsFor(e.authorParts, e.key, shelf, e.from);
    e.added = timeOn(shelf, e.key, addedName);
    if (!e.added) e.added = e.found;
    e.played = timeOn(shelf, e.key, playedName);
    e.plays = countOn(shelf, e.key, playsName);
    e.favourite = false;
    shelf::flag(shelf, e.key, favouriteName, e.favourite);
    // Tags are searched as they are written and as they are shown. Not the ones worked out: with half the library having
    // sound, "so" would list it all. Those are found by typing them whole (matches).
    e.searched = e.about;
    const std::unordered_set<std::string> gone(hidden.begin(), hidden.end());
    const auto put = [&](const std::vector<std::string>& written, const std::vector<tags::Word>& words) {
        for (std::size_t i = 0; i < written.size(); ++i)
            if (!words[i].key.empty() && !gone.count(words[i].key)) {
                e.searched += tags::fold(written[i]) + '\n' + tags::fold(words[i].label) + '\n';
                if (!lang::english()) e.searched += tags::fold(tags::shownAs(words[i])) + '\n';
            }
    };
    put(e.authorTags, e.authorWords);
    put(e.ownTags, e.ownWords);
}

std::string clock(float seconds) {
    // As the window's own clock has it. In tenths first, so 59.96 is a minute and not "0:60.0".
    const auto tenths = static_cast<int>(seconds * 10.f + .5f);
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
    return text;
}

std::string ago(std::int64_t when, std::int64_t now) {
    const auto passed = now - when;
    // Translators: these stand alone in the list, and in "Added {added}. Last played {played}."
    if (passed < 60) return TR("just now");
    if (const auto n = passed / 60; passed < 3600) return TRNF(n, "{n} minute ago", "{n} minutes ago", {"n", n});
    if (const auto n = passed / 3600; passed < 86400) return TRNF(n, "{n} hour ago", "{n} hours ago", {"n", n});
    if (const auto n = passed / 86400; passed < 86400 * 60ll) return TRNF(n, "{n} day ago", "{n} days ago", {"n", n});
    if (const auto n = passed / (86400 * 30ll); passed < 86400 * 730ll) return TRNF(n, "{n} month ago", "{n} months ago", {"n", n});
    const auto n = passed / (86400 * 365ll);
    return TRNF(n, "{n} year ago", "{n} years ago", {"n", n});
}

}

bool Entry::tagged(const std::string& tag) const {
    return std::any_of(words.begin(), words.end(), [&](const tags::Tag& t) { return !t.hidden && t.word.key == tag; });
}

bool noteAdded(shelf::Shelf& shelf, const std::string& key, std::int64_t when) {
    if (when <= 0 || timeOn(shelf, key, addedName)) return false;
    return shelf::setNumber(shelf, key, addedName, static_cast<double>(when));
}

bool notePlayed(shelf::Shelf& shelf, const std::string& key, std::int64_t when) {
    if (!shelf::setNumber(shelf, key, playsName, static_cast<double>(countOn(shelf, key, playsName)) + 1.)) return false;
    if (when > 0) shelf::setNumber(shelf, key, playedName, static_cast<double>(when));
    return true;
}

bool setFavourite(shelf::Shelf& shelf, const std::string& key, bool favourite) {
    bool now = false;
    shelf::flag(shelf, key, favouriteName, now);
    if (now == favourite) return false;
    return favourite ? shelf::setFlag(shelf, key, favouriteName, true) : shelf::clear(shelf, key, favouriteName);
}

// ---- The catalogue ---------------------------------------------------------------------------------------

void Catalogue::refresh(const std::vector<Source>& library, const shelf::Shelf& shelf) {
    std::unordered_multimap<std::string, std::size_t> had;
    for (std::size_t i = 0; i < entries_.size(); ++i) had.emplace(entries_[i].key, i);
    std::vector<Entry> entries;
    std::vector<std::uint64_t> stamps;
    entries.reserve(library.size());
    stamps.reserve(library.size());
    for (const auto& source : library) {
        // Two packs can have one key (a copy made by hand): each keeps its own record by its stamp too, and takes it once.
        auto [at, last] = had.equal_range(source.key);
        while (at != last && !(source.stamp && stamps_[at->second] == source.stamp && entries_[at->second].place == source.place)) ++at;
        if (at != last) {
            entries.push_back(std::move(entries_[at->second]));
            had.erase(at);
        } else entries.push_back(source.pack ? facts(source.key, *source.pack, source.place) : facts(source.key, Pack{}, source.place));
        entries.back().found = source.found;
        stamps.push_back(source.stamp);
    }
    entries_ = std::move(entries);
    stamps_ = std::move(stamps);
    sides(shelf);
}

void Catalogue::changed(std::size_t at, const Source& source, const shelf::Shelf& shelf) {
    if (at >= entries_.size() || !source.pack) return;
    entries_[at] = facts(source.key, *source.pack, source.place);
    entries_[at].found = source.found;
    stamps_[at] = source.stamp;
    sides(shelf);  // all of them: the name it is signed with may tell whose others are
}

void Catalogue::shelved(const std::string& key, const shelf::Shelf& shelf) {
    for (auto& e : entries_)
        if (e.key == key) side(e, shelf, signs_);
    spell();
}
void Catalogue::shelved(const std::vector<std::string>& keys, const shelf::Shelf& shelf) {
    if (keys.empty()) return;
    const std::unordered_set<std::string> which(keys.begin(), keys.end());
    for (auto& e : entries_)
        if (which.count(e.key)) side(e, shelf, signs_);
    spell();
}

const Entry* Catalogue::find(const std::string& key) const {
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.key == key; });
    return found == entries_.end() ? nullptr : &*found;
}

void Catalogue::sides(const shelf::Shelf& shelf) {
    // The names the player signs with: those on packs known to be theirs.
    signs_.clear();
    for (const auto& e : entries_) {
        cast::From from{};
        if (!e.author.empty() && cast::noted(shelf, e.key, from) && from == cast::From::player &&
            std::find(signs_.begin(), signs_.end(), e.author) == signs_.end())
            signs_.push_back(e.author);
    }
    for (auto& e : entries_) side(e, shelf, signs_);
    spell();
}

// A word the vocabulary does not have is spelt as its packs do; where they differ, as most of them do, everywhere alike.
void Catalogue::spell() {
    std::unordered_map<std::string, std::vector<std::pair<std::string, int>>> spellings;
    const auto spelt = [&](const tags::Word& w) {
        if (w.group != tags::Group::other) return;
        auto& all = spellings[w.key];
        const auto at = std::find_if(all.begin(), all.end(), [&](const auto& s) { return s.first == w.label; });
        if (at == all.end()) all.emplace_back(w.label, 1);
        else ++at->second;
    };
    for (const auto& e : entries_) {
        for (const auto& w : e.authorWords) spelt(w);
        for (const auto& w : e.ownWords) spelt(w);
    }
    std::unordered_map<std::string, std::string> best;
    for (auto& [key, all] : spellings)
        best[key] = std::min_element(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; })->first;
    for (auto& e : entries_)
        for (auto& tag : e.words)
            if (tag.word.group == tags::Group::other)
                if (const auto found = best.find(tag.word.key); found != best.end()) tag.word.label = found->second;
    ++generation_;
}

// ---- Sorting ---------------------------------------------------------------------------------------------

namespace {
struct SortWords { const char* id; const char* label; const char* up; const char* down; };
constexpr SortWords sorts[sortCount]{
    {"name", TRC_MARK("sort by", "Name"), TR_MARK("A to Z"), TR_MARK("Z to A")},
    {"length", TRC_MARK("sort by", "Length"), TR_MARK("Shortest first"), TR_MARK("Longest first")},
    {"cast", TRC_MARK("sort by", "Number of people"), TR_MARK("Fewest first"), TR_MARK("Most first")},
    // Translators: what a pack was made from: FBX, MMD ...
    {"kind", TRC_MARK("sort by", "Kind"), TR_MARK("A to Z"), TR_MARK("Z to A")},
    {"author", TRC_MARK("sort by", "Author"), TR_MARK("A to Z"), TR_MARK("Z to A")},
    {"added", TRC_MARK("sort by", "Date added"), TR_MARK("Oldest first"), TR_MARK("Newest first")},
    {"played", TRC_MARK("sort by", "Last played"), TR_MARK("Longest ago first"), TR_MARK("Latest first")},
    {"plays", TRC_MARK("sort by", "Most played"), TR_MARK("Least played first"), TR_MARK("Most played first")},
};
const SortWords& wordsOf(SortBy by) {
    const auto at = static_cast<int>(by);
    return sorts[at >= 0 && at < sortCount ? at : 0];
}
template<class T> int compare(const T& a, const T& b) { return a < b ? -1 : b < a ? 1 : 0; }
}

const char* sortName(SortBy by) { return wordsOf(by).label; }
bool usuallyDescending(SortBy by) { return by == SortBy::added || by == SortBy::played || by == SortBy::plays; }
const char* directionName(SortBy by, bool descending) { return descending ? wordsOf(by).down : wordsOf(by).up; }

bool before(const Entry& a, const Entry& b, const Order& order) {
    if (order.favouritesFirst && a.favourite != b.favourite) return a.favourite;
    int by = 0;
    bool lacksA = false, lacksB = false;
    switch (order.by) {
    case SortBy::name: by = a.nameOrder.compare(b.nameOrder); break;
    case SortBy::length: by = compare(a.seconds, b.seconds); break;
    case SortBy::cast: by = compare(a.people, b.people); break;
    case SortBy::kind: by = a.kindOrder.compare(b.kindOrder); break;
    case SortBy::author:
        lacksA = a.authorOrder.empty();
        lacksB = b.authorOrder.empty();
        by = a.authorOrder.compare(b.authorOrder);
        break;
    case SortBy::added:
        lacksA = !a.added;
        lacksB = !b.added;
        by = compare(a.added, b.added);
        break;
    case SortBy::played:
        lacksA = !a.played;
        lacksB = !b.played;
        by = compare(a.played, b.played);
        break;
    case SortBy::plays: by = compare(a.plays, b.plays); break;
    }
    if (lacksA != lacksB) return lacksB;
    if (by) return order.descending ? by > 0 : by < 0;
    if (order.by != SortBy::name)
        if (const int name = a.nameOrder.compare(b.nameOrder)) return name < 0;
    if (const int where = a.place.compare(b.place)) return where < 0;
    if (const int spelt = a.name.compare(b.name)) return spelt < 0;
    return a.key < b.key;
}

std::string writeOrder(const Order& order) {
    return std::string(wordsOf(order.by).id) + (order.descending ? " descending" : "") + (order.favouritesFirst ? " favourites" : "");
}

Order readOrder(const std::string& text) {
    Order order;
    for (std::size_t at = 0; at < text.size();) {
        const auto end = (std::min)(text.find(' ', at), text.size());
        const auto word = tags::fold(text.substr(at, end - at));
        at = end + 1;
        for (int i = 0; i < sortCount; ++i)
            if (word == sorts[i].id) order.by = static_cast<SortBy>(i);
        if (word == "descending") order.descending = true;
        if (word == "favourites") order.favouritesFirst = true;
    }
    return order;
}

std::string figure(const Entry& e, SortBy by, std::int64_t now) {
    switch (by) {
    case SortBy::cast: return TRNF(e.people, "{n} person", "{n} people", {"n", e.people});
    case SortBy::kind: return lang::trc("tag", e.kind.c_str());
    case SortBy::author: return e.author;
    case SortBy::added: return e.added ? ago(e.added, now) : std::string();
    case SortBy::played: return e.played ? ago(e.played, now) : std::string(TR("never"));
    case SortBy::plays: return TRNF(e.plays, "{n} play", "{n} plays", {"n", e.plays});
    case SortBy::name:
    case SortBy::length: break;
    }
    return clock(e.seconds);
}

// ---- Filtering -------------------------------------------------------------------------------------------

namespace {

bool worded(Term::What what) { return what == Term::What::tag || what == Term::What::kind; }
bool ranged(Term::What what) { return what == Term::What::cast || what == Term::What::length; }

// The same thing asked, however its word is spelt.
bool sameTerm(const Term& a, const Term& b) {
    if (a.what != b.what) return false;
    if (worded(a.what)) return tags::word(a.text).key == tags::word(b.text).key;
    return !ranged(a.what) || (a.low == b.low && a.high == b.high);
}

// A filter made ready to be asked of many packs.
struct Ready {
    struct One {
        Term::What what;
        std::string key;
        float low, high;
    };
    std::string text, typed;
    std::vector<One> all, any, none;
    explicit Ready(const Filter& filter) : text(tags::fold(filter.text)), typed(tags::word(tags::meant(filter.text)).key) {
        // A letter alone is somebody starting to type, not the F and M scene lists use.
        if (typed.size() < 2) typed.clear();
        const auto take = [](const std::vector<Term>& from, std::vector<One>& to) {
            for (const auto& t : from) to.push_back({t.what, worded(t.what) ? tags::word(t.text).key : std::string(), t.low, t.high});
        };
        take(filter.all, all);
        take(filter.any, any);
        take(filter.none, none);
    }
    bool asksNear() const {
        const auto asks = [](const std::vector<One>& list) { return std::any_of(list.begin(), list.end(), [](const One& t) { return t.what == Term::What::nearby; }); };
        return asks(all) || asks(any) || asks(none);
    }
};

bool has(const Entry& e, const Ready::One& t, const Near* who) {
    const auto within = [&](float value) { return value >= t.low && (t.high <= 0.f || value <= t.high); };
    switch (t.what) {
    case Term::What::tag: return e.tagged(t.key);
    case Term::What::kind: return e.kindKey == t.key;
    case Term::What::cast: return within(static_cast<float>(e.people));
    case Term::What::length: return within(e.seconds);
    case Term::What::favourite: return e.favourite;
    case Term::What::nearby: return who->fits(e);
    }
    return false;
}

bool passes(const Entry& e, const Ready& filter, const Near* who) {
    if (who && !who->fits) who = nullptr;
    if (!filter.text.empty() && e.searched.find(filter.text) == std::string::npos && (filter.typed.empty() || !e.tagged(filter.typed))) return false;
    // A term nobody can answer is left out, as if it had not been asked.
    const auto asked = [&](const Ready::One& t) { return t.what != Term::What::nearby || who; };
    for (const auto& t : filter.all)
        if (asked(t) && !has(e, t, who)) return false;
    for (const auto& t : filter.none)
        if (asked(t) && has(e, t, who)) return false;
    bool choice = false;
    for (const auto& t : filter.any) {
        if (!asked(t)) continue;
        if (has(e, t, who)) return true;
        choice = true;
    }
    return !choice;
}

// A word of a filter's text: as it is when it is plain, else between quotes. Inside them a quote is doubled, and a letter
// outside ASCII is \uXXXX, as in JSON: Windows keeps Settings.ini in the machine's own code page, which has few of them.
std::string put(const std::string& text) {
    const bool simple = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c > ' ' && c < 0x7f && c != '"' && c != '\\'; });
    if (simple) return text;
    std::wstring wide(text.size(), L'\0');
    wide.resize(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()))));
    std::string out = "\"";
    for (const wchar_t c : wide) {
        char coded[8];
        if (c == L'"' || c == L'\\') out.append(2, static_cast<char>(c));
        else if (c < L' ') out += ' ';
        else if (c < 0x7f) out += static_cast<char>(c);
        else {
            std::snprintf(coded, sizeof coded, "\\u%04x", static_cast<unsigned>(c));
            out += coded;
        }
    }
    return out + '"';
}
// A \uXXXX at that place of the text, and past it; 0 when there is none.
wchar_t unitAt(const std::string& text, std::size_t& at) {
    unsigned value = 0;
    if (at + 6 > text.size() || text[at] != '\\' || text[at + 1] != 'u') return 0;
    const auto [end, error] = std::from_chars(text.data() + at + 2, text.data() + at + 6, value, 16);
    if (error != std::errc() || end != text.data() + at + 6) return 0;
    at += 6;
    return static_cast<wchar_t>(value);
}

std::string put(float value) {
    char text[64];
    const auto [end, error] = std::to_chars(text, text + sizeof text, value, std::chars_format::fixed);  // reads back the same
    return error == std::errc() ? std::string(text, end) : std::string("0");
}

std::string put(const Term& t) {
    const auto range = [&] { return t.low == t.high && t.high > 0.f ? put(t.low) : put(t.low) + "-" + (t.high > 0.f ? put(t.high) : std::string()); };
    switch (t.what) {
    case Term::What::tag: return "tag:" + put(t.text);
    case Term::What::kind: return "kind:" + put(t.text);
    case Term::What::cast: return "cast:" + range();
    case Term::What::length: return "length:" + range();
    case Term::What::favourite: return "favourite";
    case Term::What::nearby: return "near";
    }
    return {};
}

bool readNumber(const std::string& text, float& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
    return error == std::errc() && end == text.data() + text.size() && std::isfinite(value) && value >= 0.f && value < 1e7f;
}
bool readRange(const std::string& text, float& low, float& high) {
    const auto dash = text.find('-');
    if (!readNumber(text.substr(0, dash), low)) return false;
    high = low;
    if (dash != text.npos) {
        high = 0.f;
        if (dash + 1 == text.size()) return true;  // no upper end
        if (!readNumber(text.substr(dash + 1), high)) return false;
        if (high < low) std::swap(low, high);
    }
    // Nobody at all, or no time at all: no pack is that, and a 0 there would be taken for no upper end.
    return high > 0.f;
}

// From one to another, the right way round; what is no number, or below 0, is 0.
Term rangeTerm(Term::What what, float low, float high) {
    Term t;
    t.what = what;
    t.low = low > 0.f ? low : 0.f;
    t.high = high > 0.f ? high : 0.f;
    if (t.high > 0.f && t.high < t.low) std::swap(t.low, t.high);
    return t;
}

}

Term tagTerm(const std::string& tag) {
    Term t;
    t.text = tags::word(tag).label;
    return t;
}
Term kindTerm(const std::string& kind) {
    Term t;
    t.what = Term::What::kind;
    t.text = kind;
    return t;
}
Term castTerm(int low, int high) { return rangeTerm(Term::What::cast, static_cast<float>(low), static_cast<float>(high)); }
Term lengthTerm(float low, float high) { return rangeTerm(Term::What::length, low, high); }
Term favouriteTerm() {
    Term t;
    t.what = Term::What::favourite;
    return t;
}
Term nearTerm() {
    Term t;
    t.what = Term::What::nearby;
    return t;
}

Say sayOf(const Filter& filter, const Term& term) {
    const auto in = [&](const std::vector<Term>& list) { return std::any_of(list.begin(), list.end(), [&](const Term& t) { return sameTerm(t, term); }); };
    return in(filter.all) ? Say::all : in(filter.any) ? Say::any : in(filter.none) ? Say::none : Say::off;
}

void setSay(Filter& filter, const Term& term, Say say) {
    for (auto* list : {&filter.all, &filter.any, &filter.none})
        list->erase(std::remove_if(list->begin(), list->end(), [&](const Term& t) { return sameTerm(t, term); }), list->end());
    if (say == Say::all) filter.all.push_back(term);
    if (say == Say::any) filter.any.push_back(term);
    if (say == Say::none) filter.none.push_back(term);
}

void setRange(Filter& filter, Term::What what, float low, float high) {
    if (!ranged(what)) return;
    auto& all = filter.all;
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Term& t) { return t.what == what; }), all.end());
    if (auto t = rangeTerm(what, low, high); t.low > 0.f || t.high > 0.f) all.push_back(std::move(t));
}

bool rangeOf(const Filter& filter, Term::What what, float& low, float& high) {
    for (const auto& t : filter.all)
        if (ranged(what) && t.what == what) {
            low = t.low;
            high = t.high;
            return true;
        }
    return false;
}

bool matches(const Entry& entry, const Filter& filter, const Near* who) { return passes(entry, Ready(filter), who); }

std::string writeFilter(const Filter& filter) {
    std::string out;
    const auto add = [&](const std::string& piece) { out += (out.empty() ? "" : " ") + piece; };
    if (!filter.text.empty()) add("text:" + put(filter.text));
    for (const auto& t : filter.all) add(put(t));
    for (const auto& t : filter.any) add("~" + put(t));
    for (const auto& t : filter.none) add("-" + put(t));
    return out;
}

bool readFilter(const std::string& text, Filter& filter, std::vector<std::string>* unread) {
    filter = {};
    bool whole = true;
    const auto lost = [&](const std::string& piece) {
        whole = false;
        if (unread) unread->push_back(piece);
    };
    for (std::size_t at = 0; at < text.size();) {
        if (static_cast<unsigned char>(text[at]) <= ' ') {
            ++at;
            continue;
        }
        // One piece: up to the next space that is not between quotes. The part before the first quote says what it is.
        const auto start = at;
        std::string piece, plain;
        bool quoted = false, open = false;
        for (; at < text.size() && (open || static_cast<unsigned char>(text[at]) > ' '); ++at) {
            if (std::wstring coded; open && text[at] == '\\') {
                while (const auto unit = unitAt(text, at)) coded += unit;  // all that follow, since two can be one letter
                if (coded.empty()) {  // a \ by itself, or doubled
                    piece += '\\';
                    if (at + 1 < text.size() && text[at + 1] == '\\') ++at;
                    continue;
                }
                char letters[4 * 512];
                for (std::size_t from = 0; from < coded.size();) {
                    auto count = (std::min)(coded.size() - from, std::size_t{512});
                    if (count == 512 && coded[from + 511] >= 0xD800 && coded[from + 511] < 0xDC00) --count;
                    const int size = WideCharToMultiByte(CP_UTF8, 0, coded.data() + from, static_cast<int>(count), letters, static_cast<int>(sizeof letters), nullptr, nullptr);
                    piece.append(letters, static_cast<std::size_t>((std::max)(size, 0)));
                    from += count;
                }
                --at;
            } else if (text[at] != '"') piece += text[at];
            else if (open && at + 1 < text.size() && text[at + 1] == '"') piece += text[at++];
            else {
                if (!quoted) plain = piece;
                quoted = true;
                open = !open;
            }
        }
        const auto written = text.substr(start, at - start);
        if (open) {  // cut short
            lost(written);
            continue;
        }
        if (!quoted) plain = piece;
        const char sign = !plain.empty() && (plain[0] == '-' || plain[0] == '~') ? plain[0] : '\0';
        const auto colon = plain.find(':');
        const auto name = tags::fold(plain.substr(sign ? 1 : 0, colon == plain.npos ? plain.npos : colon - (sign ? 1 : 0)));
        const auto value = colon == plain.npos ? std::string() : piece.substr(colon + 1);
        Term t;
        bool good = true;
        if (colon == plain.npos && !quoted && (name == "favourite" || name == "favorite")) t.what = Term::What::favourite;
        else if (colon == plain.npos && !quoted && name == "near") t.what = Term::What::nearby;
        else if (colon == plain.npos || (name == "text" && !sign)) {
            // Words to search for, as they were typed.
            const auto words = colon == plain.npos ? piece : value;
            filter.text += (filter.text.empty() || words.empty() ? "" : " ") + words;
            continue;
        } else if (name == "tag" || name == "kind") {
            t.what = name == "tag" ? Term::What::tag : Term::What::kind;
            t.text = value;
            good = !tags::word(value).key.empty();
        } else if (name == "cast" || name == "length") {
            t.what = name == "cast" ? Term::What::cast : Term::What::length;
            good = readRange(value, t.low, t.high);
        } else good = false;
        if (!good) {
            lost(written);
            continue;
        }
        (sign == '-' ? filter.none : sign == '~' ? filter.any : filter.all).push_back(std::move(t));
    }
    return whole;
}

bool fitsSettings(const std::string& text) {
    return text.size() <= 511 && std::all_of(text.begin(), text.end(), [](char c) { return c >= ' ' && c < 0x7f; });
}

// ---- The list --------------------------------------------------------------------------------------------

std::vector<std::size_t> arrange(const std::vector<Entry>& entries, const Filter& filter, const Order& order, const Near* who) {
    const Ready ready(filter);
    std::vector<std::size_t> rows;
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (passes(entries[i], ready, who)) rows.push_back(i);
    std::sort(rows.begin(), rows.end(), [&](std::size_t a, std::size_t b) {
        if (before(entries[a], entries[b], order)) return true;
        if (before(entries[b], entries[a], order)) return false;
        return a < b;  // two copies of one pack: as the library has them
    });
    return rows;
}

const std::vector<std::size_t>& View::rows(const Catalogue& catalogue, const Filter& filter, const Order& order, const Near* who) {
    const auto nearNow = who && who->fits ? who->stamp + 1 : 0;  // 0 for nobody to ask
    if (seen_ == catalogue.generation() && order == order_ && filter == filter_ && (!nearAsked_ || near_ == nearNow)) return rows_;
    nearAsked_ = Ready(filter).asksNear();
    rows_ = arrange(catalogue.entries(), filter, order, who);
    filter_ = filter;
    order_ = order;
    seen_ = catalogue.generation();
    near_ = nearNow;
    ++generation_;
    return rows_;
}

void View::count(const Catalogue& catalogue) {
    if (counted_ == generation_) return;
    counted_ = generation_;
    tags_.clear();
    kinds_.clear();
    std::unordered_map<std::string, std::size_t> tagAt, kindAt;
    const auto& entries = catalogue.entries();
    const auto at = [](std::unordered_map<std::string, std::size_t>& where, std::vector<Count>& list, const std::string& key, const auto& made) -> Count& {
        const auto [found, fresh] = where.emplace(key, list.size());
        if (fresh) list.push_back({made(), 0});
        return list[found->second];
    };
    for (const auto& e : entries) {
        for (const auto& t : e.words)
            if (!t.hidden) at(tagAt, tags_, t.word.key, [&] { return t.word; });
        at(kindAt, kinds_, e.kindKey, [&] {
            auto w = tags::word(e.kind);
            w.label = e.kind;
            return w;
        });
    }
    for (const auto row : rows_) {
        for (const auto& t : entries[row].words)
            if (!t.hidden) ++tags_[tagAt.at(t.word.key)].packs;
        ++kinds_[kindAt.at(entries[row].kindKey)].packs;
    }
    const auto shown = [](const Count& a, const Count& b) { return tags::before(a.word, b.word); };
    std::sort(tags_.begin(), tags_.end(), shown);
    std::sort(kinds_.begin(), kinds_.end(), shown);
}

const std::vector<Count>& View::tagCounts(const Catalogue& catalogue) {
    count(catalogue);
    return tags_;
}
const std::vector<Count>& View::kindCounts(const Catalogue& catalogue) {
    count(catalogue);
    return kinds_;
}

}
