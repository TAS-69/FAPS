// The library as a list (core/catalogue.h): a record for each pack that says what the pack says, worked out again only
// when it changes; every way it can be sorted, with ties that always fall the same way; filters that combine, and one
// line of text for each that reads back the same; the search there has always been, finding all it found and more; and
// the whole of it for a thousand packs costing a frame nothing while nothing changes.
#include "../core/catalogue.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using namespace faps;
using namespace faps::catalogue;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}

Pack made(const std::string& id, const std::string& name, float seconds, int people = 2, const char* kind = "FBX", const char* author = "") {
    Pack p;
    p.id = id;
    p.name = name;
    p.source = kind;
    p.author = author;
    for (int i = 0; i < people; ++i) {
        Role r;
        r.name = "Role " + std::to_string(i + 1);
        p.roles.push_back(r);
    }
    Clip c;
    c.length = seconds;
    p.clips.push_back(c);
    return p;
}

// A library as the window has it: packs, their keys, and the shelf.
struct Library {
    std::vector<Pack> packs;
    shelf::Shelf shelf;
    Catalogue catalogue;
    std::vector<std::uint64_t> stamps;
    std::vector<Catalogue::Source> sources() const {
        std::vector<Catalogue::Source> out;
        for (std::size_t i = 0; i < packs.size(); ++i) out.push_back({packs[i].id, &packs[i], i < stamps.size() ? stamps[i] : 0});
        return out;
    }
    void refresh() { catalogue.refresh(sources(), shelf); }
    std::string names(const Filter& filter, const Order& order = {}, const Near* who = nullptr) const {
        std::string out;
        for (const auto row : arrange(catalogue.entries(), filter, order, who)) out += (out.empty() ? "" : ", ") + catalogue.entries()[row].name;
        return out;
    }
};
std::string names(const Library& library, const char* filter, const Near* who = nullptr) {
    Filter f;
    std::vector<std::string> unread;
    if (!readFilter(filter, f, &unread)) std::printf("       not read whole: %s\n", filter);
    return library.names(f, {}, who);
}
std::string by(const Library& library, SortBy sort, bool descending = false, bool favourites = false) { return library.names({}, {sort, descending, favourites}); }

void records() {
    std::puts("A record for each pack");
    auto p = made("a", "Slow Dance", 40.f, 3, "", "TASx69");
    p.roles[0].sex = "female";
    p.roles[1].sex = "female";
    p.roles[2].rule.sex = "male";
    p.about = "By the fire.";
    p.tags = {"Dance", "My word"};
    p.sections.resize(3);
    p.sections[0].end = 10.f;
    p.sections[1].start = 10.f;
    p.sections[1].end = 32.f;
    p.sections[2].start = 32.f;
    p.sections[2].end = 40.f;
    p.sounds.push_back({});
    p.attachments.push_back({});
    p.cameras.push_back({});
    Library l;
    l.packs = {p, made("b", "Wave", 5.f, 1)};
    l.refresh();
    const auto& e = l.catalogue.entries()[0];
    check(e.key == "a" && e.name == "Slow Dance" && e.author == "TASx69" && e.kind == "MMD", "its name, its author, what it was made from");
    check(e.seconds == p.duration() && e.seconds == 40.f && e.longestStage == 22.f && e.stages == 3, "how long it is, and its longest stage");
    check(e.people == 3 && e.women == 2 && e.men == 1 && e.anyone == 0, "who it is for");
    check(e.sound && e.camera && e.props, "what it has");
    check(e.tagged("sound") && e.tagged("dance") && e.tagged("ffm") && !e.tagged("solo"), "its tags, of every kind");
    const auto& w = l.catalogue.entries()[1];
    check(!w.sound && !w.camera && !w.props && w.stages == 1 && w.longestStage == 5.f && w.anyone == 1, "and one that has none of it");
    check(!w.added && !w.played && !w.plays && !w.favourite && l.shelf.packs.empty(), "nothing is known of the player's yet, and looking writes nothing");

    check(noteAdded(l.shelf, "b", 1000) && !noteAdded(l.shelf, "b", 2000) && !noteAdded(l.shelf, "a", 0), "the day it arrived is noted once");
    check(notePlayed(l.shelf, "b", 5000) && notePlayed(l.shelf, "b", 6000), "each time it is played");
    check(setFavourite(l.shelf, "b", true) && !setFavourite(l.shelf, "b", true), "and whether it is a favourite");
    const auto before = l.catalogue.generation();
    l.catalogue.shelved("b", l.shelf);
    check(l.catalogue.generation() != before && w.added == 1000 && w.played == 6000 && w.plays == 2 && w.favourite, "are in its record");
    shelf::Shelf back;
    shelf::read(shelf::write(l.shelf), back);
    Catalogue again;
    again.refresh(l.sources(), back);
    check(again.entries()[1].played == 6000 && again.entries()[1].plays == 2 && again.entries()[1].favourite, "and are kept in Library.json");
    check(setFavourite(l.shelf, "b", false) && !shelf::has(l.shelf, "b", "library.favourite"), "one taken back leaves nothing behind");
    // Several at once are what one after another would have been.
    setFavourite(l.shelf, "a", true);
    notePlayed(l.shelf, "b", 7000);
    const auto was = l.catalogue.generation();
    l.catalogue.shelved(std::vector<std::string>{}, l.shelf);
    check(l.catalogue.generation() == was && !e.favourite && w.plays == 2, "nothing changed is nothing to look at again");
    l.catalogue.shelved({"a", "b", "gone"}, l.shelf);
    check(l.catalogue.generation() != was && e.favourite && w.plays == 3 && w.played == 7000, "several changed at once are all in their records");
    setFavourite(l.shelf, "a", false);
    shelf::setNumber(l.shelf, "a", "library.added", -5.);
    shelf::setNumber(l.shelf, "a", "library.plays", 1e300);
    shelf::setText(l.shelf, "a", "library.played", "yesterday");
    l.catalogue.shelved("a", l.shelf);
    check(!e.added && e.plays > 0 && !e.played, "a shelf edited by hand does no harm");

    std::puts("Worked out once");
    l = {};
    for (int i = 0; i < 5; ++i) l.packs.push_back(made("p" + std::to_string(i), "Pack " + std::to_string(i), 10.f));
    l.stamps = {1, 2, 3, 4, 0};
    l.refresh();
    for (auto& pack : l.packs) pack.name += " renamed";
    l.stamps[1] = 20;
    l.refresh();
    const auto name = [&](std::size_t i) { return l.catalogue.entries()[i].name; };
    check(name(0) == "Pack 0" && name(1) == "Pack 1 renamed" && name(3) == "Pack 3", "only a pack that changed is looked at again");
    check(name(4) == "Pack 4 renamed", "or one nobody can tell of");
    std::swap(l.packs[0], l.packs[3]);
    std::swap(l.stamps[0], l.stamps[3]);
    l.packs.erase(l.packs.begin() + 2);
    l.stamps.erase(l.stamps.begin() + 2);
    l.refresh();
    check(l.catalogue.entries().size() == 4 && name(0) == "Pack 3" && name(2) == "Pack 0" && l.catalogue.find("p0") == &l.catalogue.entries()[2] && !l.catalogue.find("p2"), "and the list follows the library's order");
    l.packs[2].name = "Saved";
    l.catalogue.changed(2, {"p0", &l.packs[2], 77}, l.shelf);
    check(name(2) == "Saved" && name(0) == "Pack 3", "one saved from the Studio is put right by itself");
    l.packs = {made("same", "One", 1.f), made("same", "Two", 2.f), made("", "None", 3.f)};
    l.stamps = {5, 6, 7};
    l.refresh();
    l.refresh();
    check(name(0) == "One" && name(1) == "Two" && name(2) == "None", "two with one key, and one without, each keep their own");

    std::puts("Whose they are");
    l = {};
    l.packs = {made("mine", "Mine", 1.f, 1, "FBX", "TASx69"), made("mine too", "Mine too", 1.f, 1, "FBX", "tasx69"), made("theirs", "Theirs", 1.f, 1, "FBX", "Somebody"), made("unsigned", "Unsigned", 1.f)};
    l.packs[1].roles[0].rule.who = l.packs[2].roles[0].rule.who = RoleRule::Who::player;
    l.packs[1].roles[0].rule.locked = l.packs[2].roles[0].rule.locked = true;
    l.refresh();
    const auto from = [&](std::size_t i) { return l.catalogue.entries()[i].from; };
    check(from(0) == cast::From::elsewhere && from(2) == cast::From::elsewhere && from(3) == cast::From::unknown, "a name on a pack is somebody else's while nothing says it is the player's; one without may be anybody's");
    cast::noteFrom(l.shelf, "mine", cast::From::player);
    l.refresh();
    check(from(0) == cast::From::player && from(1) == cast::From::player && from(2) == cast::From::elsewhere, "and once one pack is known for theirs, so are the others signed alike");
    check(!l.catalogue.entries()[1].parts[0].bound && l.catalogue.entries()[2].parts[0].bound, "a lock binds only on somebody else's");
    std::string why;
    const auto text = packText(l.packs[3]);
    cast::setRule(l.packs[3], "unsigned", l.shelf, from(3), 0, l.packs[2].roles[0].rule, why);
    l.catalogue.shelved("unsigned", l.shelf);
    check(l.catalogue.entries()[3].parts[0].changed, "a rule the player set is in the record");
    check(packText(l.packs[3]) == text, "and not in a pack that may be somebody else's");

    std::puts("One spelling for all");
    l = {};
    for (int i = 0; i < 3; ++i) l.packs.push_back(made("s" + std::to_string(i), "S", 1.f));
    l.packs[0].tags = {"spaceship"};
    l.packs[1].tags = {"Space Ship"};
    l.packs[2].tags = {"Space Ship"};
    l.refresh();
    const auto spelt = [&](std::size_t i) {
        for (const auto& t : l.catalogue.entries()[i].words)
            if (t.word.key == "spaceship") return t.word.label;
        return std::string();
    };
    check(spelt(0) == "Space Ship" && spelt(1) == "Space Ship", "a word of the packs' own is shown as most of them have it");
    check(l.packs[0].tags[0] == "spaceship" && l.catalogue.entries()[0].authorTags[0] == "spaceship", "and stays as it is in each");
}

void sorting() {
    std::puts("Sorting");
    Library l;
    l.packs = {made("k1", "Dance 10", 30.f, 2, "MMD", "Zoe"), made("k2", "dance 2", 90.f, 1, "FBX", ""), made("k3", "Éclair", 5.f, 4, "SexLab", "anna"),
               made("k4", "Zebra", 30.f, 2, "FBX", "Anna"), made("k5", "apple", 200.f, 3, "MMD", "")};
    noteAdded(l.shelf, "k1", 300);
    noteAdded(l.shelf, "k2", 100);
    noteAdded(l.shelf, "k3", 200);
    notePlayed(l.shelf, "k2", 50);
    notePlayed(l.shelf, "k2", 60);
    notePlayed(l.shelf, "k4", 900);
    setFavourite(l.shelf, "k4", true);
    setFavourite(l.shelf, "k1", true);
    l.refresh();
    check(by(l, SortBy::name) == "apple, dance 2, Dance 10, Éclair, Zebra", "by name, 2 before 10, case and accents left out");
    check(by(l, SortBy::name, true) == "Zebra, Éclair, Dance 10, dance 2, apple", "and back");
    check(by(l, SortBy::length) == "Éclair, Dance 10, Zebra, dance 2, apple", "by length");
    check(by(l, SortBy::length, true) == "apple, dance 2, Dance 10, Zebra, Éclair", "longest first; two as long as each other still by name");
    check(by(l, SortBy::cast) == "dance 2, Dance 10, Zebra, apple, Éclair" && by(l, SortBy::cast, true) == "Éclair, apple, Dance 10, Zebra, dance 2", "by how many people");
    check(by(l, SortBy::kind) == "dance 2, Zebra, apple, Dance 10, Éclair" && by(l, SortBy::kind, true) == "Éclair, apple, Dance 10, dance 2, Zebra", "by kind");
    check(by(l, SortBy::author) == "Éclair, Zebra, Dance 10, apple, dance 2" && by(l, SortBy::author, true) == "Dance 10, Éclair, Zebra, apple, dance 2", "by author; those without one last, either way");
    check(by(l, SortBy::added, true) == "Dance 10, Éclair, dance 2, apple, Zebra" && by(l, SortBy::added) == "dance 2, Éclair, Dance 10, apple, Zebra", "by the day they came; those nobody knows it of last");
    check(by(l, SortBy::played, true) == "Zebra, dance 2, apple, Dance 10, Éclair" && by(l, SortBy::played) == "dance 2, Zebra, apple, Dance 10, Éclair", "by when they were last played; those never played last");
    check(by(l, SortBy::plays, true) == "dance 2, Zebra, apple, Dance 10, Éclair" && by(l, SortBy::plays) == "apple, Dance 10, Éclair, Zebra, dance 2", "by how often, where never is a number too");
    check(by(l, SortBy::name, false, true) == "Dance 10, Zebra, apple, dance 2, Éclair" && by(l, SortBy::length, true, true) == "Dance 10, Zebra, apple, dance 2, Éclair", "favourites first, and in order among themselves");

    // With where they are kept, names go as the window's list has always had them (its _stricmp, then the folder).
    {
        std::vector<Pack> packs{made("a", "Dance 10", 30.f), made("b", "dance 2", 30.f), made("c", "Éclair", 30.f), made("d", "Zebra", 30.f), made("e", "zebra", 30.f), made("f", "_x", 30.f), made("g", "Zebra", 30.f)};
        const char* const places[]{"7", "6", "5", "4", "3", "2", "1"};
        std::vector<Catalogue::Source> sources;
        for (std::size_t i = 0; i < packs.size(); ++i) sources.push_back({packs[i].id, &packs[i], 1, places[i]});
        Catalogue c;
        c.refresh(sources, {});
        const auto keys = [&](const Order& order) {
            std::string out;
            for (const auto row : arrange(c.entries(), {}, order)) out += c.entries()[row].key;
            return out;
        };
        bool same = true;
        for (std::size_t i = 0; i < packs.size(); ++i)
            for (std::size_t j = 0; j < packs.size(); ++j) {
                const int names = _stricmp(packs[i].name.c_str(), packs[j].name.c_str());
                const bool first = names ? names < 0 : std::string(places[i]) < places[j];
                same &= before(c.entries()[i], c.entries()[j], {}) == first && before(c.entries()[i], c.entries()[j], {SortBy::length, true}) == first;
            }
        check(same && keys({}) == "fabgedc", "told where each is kept, the list is in the order it always was");
        check(keys({SortBy::name, true}) == "cgedbaf", "and back, those of one name still by where they are");
        std::swap(sources[3].place, sources[6].place);
        c.refresh(sources, {});
        check(keys({}) == "fabdegc", "moved to another place, a pack is looked at again");
    }
    // The day its folder says stands in for one never noted.
    {
        const auto pack = made("a", "A", 30.f);
        shelf::Shelf shelf;
        Catalogue c;
        c.refresh({{"a", &pack, 1, {}, 500}}, shelf);
        const auto guess = c.entries()[0].added;
        noteAdded(shelf, "a", 900);
        c.shelved("a", shelf);
        check(guess == 500 && c.entries()[0].added == 900, "a pack's folder says when it came until that is noted");
        shelf = {};
        c.refresh({{"a", &pack, 1, {}, 700}}, shelf);
        check(c.entries()[0].added == 700 && shelf.packs.empty(), "and nothing is noted for having looked");
    }

    // An order is one: whatever the library's own order, the list is the same.
    std::mt19937 random(20261223);
    std::vector<Pack> packs;
    shelf::Shelf shelf;
    for (int i = 0; i < 200; ++i) {
        const auto id = "id" + std::to_string(i);
        packs.push_back(made(id, "Name " + std::to_string(random() % 20), static_cast<float>(random() % 5), 1 + random() % 4, random() % 2 ? "FBX" : "MMD", random() % 3 ? "A" : ""));
        if (random() % 2) noteAdded(shelf, id, 1 + random() % 5);
        if (random() % 2) notePlayed(shelf, id, 1 + random() % 5);
        if (random() % 5 == 0) setFavourite(shelf, id, true);
    }
    const auto keys = [&](const Order& order) {
        std::vector<Catalogue::Source> sources;
        for (const auto& p : packs) sources.push_back({p.id, &p, 0});
        Catalogue c;
        c.refresh(sources, shelf);
        std::string out;
        for (const auto row : arrange(c.entries(), {}, order)) out += c.entries()[row].key + " ";
        return out;
    };
    bool alike = true, strict = true;
    for (int s = 0; s < sortCount; ++s)
        for (const bool descending : {false, true})
            for (const bool favourites : {false, true}) {
                const Order order{static_cast<SortBy>(s), descending, favourites};
                const auto first = keys(order);
                for (int i = 0; i < 3; ++i) {
                    std::shuffle(packs.begin(), packs.end(), random);
                    alike &= keys(order) == first;
                }
                alike &= readOrder(writeOrder(order)) == order;
            }
    check(alike, "ties fall the same way however the packs lie, in all 32 orders");
    std::vector<Catalogue::Source> sources;
    for (const auto& p : packs) sources.push_back({p.id, &p, 0});
    Catalogue c;
    c.refresh(sources, shelf);
    for (int s = 0; s < sortCount; ++s)
        for (const auto& a : c.entries())
            for (const auto& b : c.entries()) {
                const Order order{static_cast<SortBy>(s), true, true};
                strict &= &a == &b ? !before(a, b, order) : before(a, b, order) != before(b, a, order);
            }
    check(strict, "of any two packs one comes first, and not the other as well");

    check(writeOrder(Order{SortBy::length, true, true}) == "length descending favourites" && writeOrder(Order{}) == "name", "an order in one line");
    check(readOrder("Descending PLAYS nonsense") == Order{SortBy::plays, true, false} && readOrder("") == Order{} && readOrder("  ") == Order{}, "read back, and by hand");
    check(std::string(sortName(SortBy::plays)) == "Most played" && std::string(directionName(SortBy::length, true)) == "Longest first" && usuallyDescending(SortBy::played) && !usuallyDescending(SortBy::name), "with words to choose by");

    Entry e;
    e.seconds = 92.46f;
    e.people = 1;
    e.kind = "MMD";
    e.author = "TASx69";
    e.plays = 1;
    check(figure(e, SortBy::length, 0) == "1:32.5" && figure(e, SortBy::name, 0) == "1:32.5" && figure(e, SortBy::cast, 0) == "1 person" && figure(e, SortBy::plays, 0) == "1 play", "what a row shows for it");
    e.seconds = 59.96f;
    check(figure(e, SortBy::length, 0) == "1:00.0", "a minute is never sixty seconds");
    check(figure(e, SortBy::played, 100).empty() == false && figure(e, SortBy::played, 100) == "never" && figure(e, SortBy::added, 100).empty(), "never played, and a day nobody knows");
    e.played = 1000000;
    const auto after = [&](std::int64_t seconds) { return figure(e, SortBy::played, e.played + seconds); };
    check(after(-50) == "just now" && after(10) == "just now" && after(60) == "1 minute ago" && after(7200) == "2 hours ago" && after(86400) == "1 day ago" && after(86400 * 59) == "59 days ago" && after(86400 * 90) == "3 months ago" && after(86400ll * 800) == "2 years ago", "how long ago");
}

void filters() {
    std::puts("Filters");
    Library l;
    l.packs = {made("a", "Ballroom waltz", 60.f, 2, "MMD", "Zoe"), made("b", "Campfire talk", 20.f, 3, "Studio"), made("c", "Doggy", 45.f, 2, "SexLab"), made("d", "Evening kiss", 120.f, 2, "OStim"), made("e", "Forced", 30.f, 1, "SexLab")};
    l.packs[0].tags = {"Dance"};
    l.packs[2].tags = {"DoggyStyle", "Rape"};
    l.packs[3].tags = {"kiss", "romantic"};
    l.packs[4].tags = {"forced"};
    l.packs[0].sounds.push_back({});
    l.packs[3].sounds.push_back({});
    tags::add(l.shelf, "b", "My evening");
    setFavourite(l.shelf, "d", true);
    l.refresh();
    check(names(l, "") == "Ballroom waltz, Campfire talk, Doggy, Evening kiss, Forced", "with nothing asked, everything");
    check(names(l, "tag:Sound") == "Ballroom waltz, Evening kiss" && names(l, "tag:Sound tag:Kissing") == "Evening kiss", "all of these");
    check(names(l, "~tag:Dance ~kind:Studio") == "Ballroom waltz, Campfire talk", "any of these");
    check(names(l, "-tag:Forced") == "Ballroom waltz, Campfire talk, Evening kiss" && names(l, "-tag:rape -tag:Dance") == "Campfire talk, Evening kiss", "none of these, however each pack spells it");
    check(names(l, "tag:Sound ~kind:MMD ~kind:Studio -tag:Kissing") == "Ballroom waltz", "and all three at once");
    check(names(l, "kind:SexLab") == "Doggy, Forced" && names(l, "kind:sexlab cast:1") == "Forced", "by kind");
    check(names(l, "cast:2") == "Ballroom waltz, Doggy, Evening kiss" && names(l, "cast:3-") == "Campfire talk" && names(l, "cast:1-2 -cast:1") == "Ballroom waltz, Doggy, Evening kiss", "by how many people, one number or from one to another");
    check(names(l, "length:30-60") == "Ballroom waltz, Doggy, Forced" && names(l, "length:60.5-") == "Evening kiss" && names(l, "length:0-20") == "Campfire talk", "by length, both ends counted in");
    check(names(l, "favourite") == "Evening kiss" && names(l, "-favourite kind:SexLab") == "Doggy, Forced", "favourites");
    Near who;
    who.fits = [](const Entry& e) { return e.people >= 3; };
    check(names(l, "near", &who) == "Campfire talk" && names(l, "-near cast:1-2", &who) == "Ballroom waltz, Doggy, Evening kiss, Forced", "and whoever knows who is near is asked");
    check(names(l, "near") == names(l, "") && names(l, "~near ~kind:MMD") == "Ballroom waltz" && names(l, "~near") == names(l, ""), "with nobody to ask, it asks nothing");
    Near real;
    const std::vector<cast::Person> people = [] {
        std::vector<cast::Person> out(2);
        out[0].player = true;
        out[1].id = "Lyselia";
        out[1].sex = "female";
        return out;
    }();
    real.fits = [&](const Entry& e) { return cast::fits(e.parts, people); };
    check(names(l, "near", &real) == "Ballroom waltz, Doggy, Evening kiss, Forced", "with the parts' own check for it");
    tags::takeOff(l.shelf, "d", [&] { tags::Tag t; t.word = tags::word("Kissing"); t.from = tags::author; return t; }());
    l.catalogue.shelved("d", l.shelf);
    check(names(l, "tag:Kissing").empty() && names(l, "-tag:Kissing").find("Evening") != std::string::npos, "a tag hidden on a pack is not on it");

    Filter f;
    setSay(f, tagTerm("doggy"), Say::all);
    check(f.all.size() == 1 && f.all[0].text == "Doggystyle" && sayOf(f, tagTerm("Doggy Style")) == Say::all, "a term is found again by any spelling");
    setSay(f, tagTerm("DoggyStyle"), Say::none);
    check(f.all.empty() && f.none.size() == 1 && sayOf(f, tagTerm("doggy")) == Say::none, "moved");
    setSay(f, tagTerm("doggy"), Say::off);
    check(f.empty(), "and taken out");
    setRange(f, Term::What::cast, 2, 3);
    setRange(f, Term::What::cast, 4, 2);
    float low = 0.f, high = 0.f;
    check(f.all.size() == 1 && rangeOf(f, Term::What::cast, low, high) && low == 2.f && high == 4.f && !rangeOf(f, Term::What::length, low, high), "a range is one, and the right way round");
    setRange(f, Term::What::cast, 0, 0);
    check(f.empty(), "until it is nothing");

    std::puts("The text of a filter");
    f = {};
    f.text = "slow \"dance\" ünd ダンス -x";
    f.all = {tagTerm("Kissing"), castTerm(2, 3), lengthTerm(30.5f, 0.f), favouriteTerm()};
    f.any = {kindTerm("SexLab P+"), kindTerm("MMD"), tagTerm("My \\own\\ \"word\""), tagTerm("ダンス😀")};
    f.none = {tagTerm("Forced"), castTerm(1, 1), nearTerm()};
    const auto text = writeFilter(f);
    std::printf("       %s\n", text.c_str());
    Filter back;
    check(readFilter(text, back) && back == f, "comes back the same");
    check(fitsSettings(text), "in letters any code page has, whatever is in it");
    check(writeFilter({}).empty() && readFilter("", back) && back.empty(), "nothing is nothing");
    std::vector<std::string> unread;
    f = {};
    f.all = {castTerm(3, 2), lengthTerm(60.f, 20.f)};
    check(f.all[0] == castTerm(2, 3) && f.all[1] == lengthTerm(20.f, 60.f) && names(l, "cast:3-2") == names(l, "cast:2-3") && l.names(f) == names(l, "cast:2-3 length:20-60"), "a range given the wrong way round is the same range, before it is saved and after");
    check(castTerm(-3, 2) == castTerm(0, 2) && lengthTerm(std::nanf(""), std::nanf("")) == lengthTerm(0.f, 0.f) && names(l, "cast:3-0") == names(l, "cast:0-3"), "and what is no number is none");
    f.all = {castTerm(0, 0), lengthTerm(0.f, 0.f), castTerm(4, 0)};
    check(writeFilter(f) == "cast:0- length:0- cast:4-" && readFilter(writeFilter(f), back) && back == f, "with no upper end it is written as that");
    back = {};
    check(!readFilter("cast:0 length:0 cast:0-0 length:0.0-0 kind:MMD", back) && back.all.size() == 1, "nobody at all, or no time at all, is no question: it would let everything through");
    check(!readFilter("tag:Dance size:4 cast:two tag: length:5-2 -text:x", back, &unread) && back.all.size() == 2 && back.all[1].low == 2.f && back.all[1].high == 5.f && unread.size() == 4 && unread[0] == "size:4" && unread[3] == "-text:x", "what it does not know is told, and the rest kept");
    check(readFilter("slow   dance tag:Kissing by fire", back) && back.text == "slow dance by fire" && back.all.size() == 1, "words by themselves are searched for");
    check(!readFilter("tag:Dance tag:\"half", back) && back.all.size() == 1, "one cut short loses only its end");
    check(readFilter("KIND:mmd TAG:\"Reverse  Cowgirl\" Favourite", back) && back.all.size() == 3 && back.all[2].what == Term::What::favourite, "written by hand in any case");
    std::mt19937 random(7);
    bool same = true, harmless = true;
    const std::string letters = "ab \"\\~-:.,uU09\t=;[]#'";
    for (int i = 0; i < 20000; ++i) {
        const auto some = [&] {
            std::string out;
            for (int n = random() % 8; n > 0; --n) {
                const auto k = random() % 24;
                out += k < letters.size() ? std::string(1, letters[k]) : std::string(k % 2 ? "é" : "ダ");
            }
            return out;
        };
        Filter one;
        one.text = some();
        std::replace(one.text.begin(), one.text.end(), '\t', ' ');
        for (int n = random() % 4; n > 0; --n) {
            Term t;
            switch (random() % 5) {
            case 0: t = tagTerm("x" + some()); break;
            case 1: t = kindTerm("k"); break;
            case 2: t = castTerm(1 + random() % 4, 4 + random() % 4); break;
            case 3: t = lengthTerm(static_cast<float>(random() % 100000) / 37.f, static_cast<float>(3000 + random() % 1000) / 1.1f); break;
            default: t = favouriteTerm();
            }
            (random() % 3 == 0 ? one.all : random() % 2 ? one.any : one.none).push_back(t);
        }
        if (!readFilter(writeFilter(one), back) || !(back == one)) {
            if (same) std::printf("       %s\n", writeFilter(one).c_str());
            same = false;
        }
        readFilter(some() + some() + some(), back);  // any text at all
        harmless &= back.all.size() < 100;
    }
    check(same && harmless, "20,000 at random come back the same, and any text can be read");
    check(!fitsSettings(std::string(512, 'a')) && fitsSettings(std::string(511, 'a')) && !fitsSettings("a\nb") && !fitsSettings("é"), "what a line of Settings.ini can hold is known");
}

// Every tag and every kind a window can list, asked for as it is listed.
void asked() {
    std::puts("Asked for as it is shown");
    Library l;
    std::vector<std::string> odd{"MMF", "ffm", "FFFF", "-", "- , -", "R&B", "say \"yes\"", "back\\slash", "tag:x", "Slow dancing by the campfire with somebody you love very much", "Straße", "ドナーソング", "ＭＭＦ", "Ёлка", "a\tb", "spaceship", "Space Ship", "1 woman, 2 men"};
    for (const auto& w : tags::vocabulary()) odd.push_back(w.label);
    std::mt19937 random(17);
    const char* const kinds[]{"FBX", "MMD", "SexLab P+", "Some New Tool", "", "\"Quoted\", tool"};
    for (int i = 0; i < 300; ++i) {
        l.packs.push_back(made("a" + std::to_string(i), "Pack " + std::to_string(i), 1.f + static_cast<float>(random() % 9), 1 + random() % 8, kinds[random() % 6]));
        for (auto& role : l.packs.back().roles) role.sex = random() % 9 == 0 ? "" : random() % 2 ? "female" : "male";
        for (int n = random() % 6; n > 0; --n) l.packs.back().tags.push_back(odd[random() % odd.size()]);
        if (random() % 3 == 0) tags::add(l.shelf, l.packs.back().id, odd[random() % odd.size()]);
    }
    l.refresh();
    for (std::size_t i = 0; i < l.packs.size(); i += 3)
        if (const auto& words = l.catalogue.entries()[i].words; !words.empty()) tags::takeOff(l.shelf, l.packs[i].id, words[random() % words.size()]);
    l.refresh();
    int tagsAsked = 0, mixes = 0;
    bool finds = true, leaves = true, saved = true, said = true, byKey = true;
    for (const auto& narrowed : {Filter{}, [] { Filter f; f.all = {castTerm(3, 5)}; return f; }()}) {
        View view;
        const auto listed = view.rows(l.catalogue, narrowed, {}).size();
        const auto ask = [&](const Term& term, int packs, const std::string& label) {
            for (const auto say : {Say::all, Say::any, Say::none}) {
                auto f = narrowed;
                setSay(f, term, say);
                const auto wanted = say == Say::none ? listed - static_cast<std::size_t>(packs) : static_cast<std::size_t>(packs);
                const auto found = arrange(l.catalogue.entries(), f, {}).size();
                if (found != wanted && finds && leaves) std::printf("       \"%s\" is on %d, and found on %zu\n", label.c_str(), packs, found);
                (say == Say::none ? leaves : finds) &= found == wanted;
                Filter back;
                saved &= readFilter(writeFilter(f), back) && arrange(l.catalogue.entries(), back, {}).size() == wanted;
                said &= sayOf(f, term) == say && sayOf(back, term) == say;
            }
        };
        for (const auto& c : view.tagCounts(l.catalogue)) {
            ++tagsAsked;
            mixes += c.word.place >= 1000;
            ask(tagTerm(c.word.label), c.packs, c.word.label);
            auto f = narrowed;
            setSay(f, tagTerm(c.word.key), Say::all);
            byKey &= arrange(l.catalogue.entries(), f, {}).size() == static_cast<std::size_t>(c.packs) && sayOf(f, tagTerm(c.word.label)) == Say::all;
        }
        for (const auto& c : view.kindCounts(l.catalogue)) ask(kindTerm(c.word.label), c.packs, c.word.label);
    }
    std::printf("       (%d tags, %d of them who a scene of three or more is for)\n", tagsAsked, mixes);
    check(tagsAsked > 300 && mixes > 40, "every tag and kind the library has");
    check(finds, "finds as many as it is counted on");
    check(leaves, "and leaves out as many when it must not be there");
    check(saved, "and does both once it was saved and read again");
    check(said, "and its button says so");
    check(byKey, "by its key as well as by its label");
}

// The search as it was (ui/menu.cpp before this): the text as typed, anywhere in one of these, capitals aside.
bool found(const Pack& p, const std::string& typed) {
    const auto lower = [](std::string s) {
        for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        return s;
    };
    const auto wanted = lower(typed);
    const auto in = [&](const std::string& text) { return lower(text).find(wanted) != std::string::npos; };
    return in(p.name) || in(p.author) || in(p.source) || in(p.about) || std::any_of(p.tags.begin(), p.tags.end(), in);
}

void searching(const std::filesystem::path& installed) {
    std::puts("Searching");
    Library l;
    l.packs = {made("a", "Été dansant", 60.f, 2, "MMD", "Zoë"), made("b", "Campfire", 20.f, 3, "Studio"), made("c", "Scene 12", 45.f, 2, "SexLab")};
    l.packs[1].about = "Three friends sit and talk.\nNobody dances.";
    l.packs[2].tags = {"RCowgirl"};
    l.packs[2].sounds.push_back({});
    tags::add(l.shelf, "b", "Rainy day");
    l.refresh();
    const auto search = [&](const char* text) {
        Filter f;
        f.text = text;
        return l.names(f);
    };
    check(search("camp") == "Campfire" && search("CAMP") == "Campfire" && search("friends sit") == "Campfire", "a part of the name or of what it says, in any case");
    check(search("ete") == "Été dansant" && search("ÉTÉ") == "Été dansant" && search("zoe") == "Été dansant", "accents make no difference now");
    check(search("sexlab") == "Scene 12" && search("studio") == "Campfire", "what it was made from");
    check(search("rcow") == "Scene 12" && search("reverse cow") == "Scene 12", "a tag as the pack has it, and as it is shown");
    check(search("rainy") == "Campfire", "the player's own");
    check(search("sound") == "Scene 12" && search("soun").empty() && search("three people") == "Campfire", "one that was worked out, once it is typed whole");
    check(search("dans z").empty() && search("zzz").empty(), "nothing across two of them");
    {
        tags::Tag t;
        t.word = tags::word("RCowgirl");
        t.from = tags::author;
        tags::takeOff(l.shelf, "c", t);
        l.catalogue.shelved("c", l.shelf);
        check(search("rcow").empty() && search("cowgirl").empty(), "a hidden tag is not found by");
    }

    {
        // However many tags a pack has, each of them counts; and the player's own, however many a shelf holds.
        Library many;
        many.packs = {made("m", "Many", 1.f)};
        for (int i = 0; i < 300; ++i) many.packs[0].tags.push_back("tag " + std::to_string(i));
        many.packs[0].tags.push_back("Kissing");
        std::vector<std::string> own;
        for (int i = 0; i < 300; ++i) own.push_back("own " + std::to_string(i));
        shelf::setList(many.shelf, "m", "tags.own", own);
        many.refresh();
        Filter f;
        f.text = "kissing";
        check(names(many, "tag:Kissing tag:\"own 299\" tag:\"tag 299\"") == "Many" && many.names(f) == "Many", "the last of three hundred tags is found like the first");
    }

    // Everything the old search found is still found, in the packs at hand.
    Library real;
    std::error_code ignored;
    if (!installed.empty())
        for (const auto& folder : std::filesystem::directory_iterator(installed, ignored)) {
            Pack p;
            std::string error;
            if (!loadPack(folder.path(), p, error)) continue;
            p.id = folder.path().filename().string();
            real.packs.push_back(std::move(p));
        }
    if (real.packs.empty()) {
        for (int i = 0; i < 40; ++i) real.packs.push_back(made("n" + std::to_string(i), "Müller's Walk " + std::to_string(i), 1.f, 2, i % 2 ? "MMD" : "OStim", "TASx69"));
        for (std::size_t i = 0; i < real.packs.size(); ++i) real.packs[i].tags = {i % 3 ? "Doggy" : "Slow Dance", "aggressive"};
    }
    real.refresh();
    std::mt19937 random(3);
    int asked = 0, more = 0;
    bool all = true;
    for (int i = 0; i < 3000; ++i) {
        // A piece of a real pack's own text, cut anywhere, in the middle of a letter too.
        const auto& p = real.packs[random() % real.packs.size()];
        const auto text = random() % 3 == 0 ? p.about : random() % 2 ? p.name : p.tags.empty() ? p.source : p.tags[random() % p.tags.size()];
        if (text.empty()) continue;
        std::size_t at = random() % text.size(), size = 1 + random() % 9;
        while (at && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) --at;
        while (at + size < text.size() && (static_cast<unsigned char>(text[at + size]) & 0xC0) == 0x80) ++size;
        Filter f;
        f.text = text.substr(at, size);
        ++asked;
        for (std::size_t n = 0; n < real.packs.size(); ++n) {
            const bool was = found(real.packs[n], f.text), now = matches(real.catalogue.entries()[n], f);
            if (was && !now) {
                if (all) std::printf("       \"%s\" in %s\n", f.text.c_str(), real.packs[n].name.c_str());
                all = false;
            }
            more += now && !was;
        }
    }
    std::printf("       (%d searches of %zu packs; %d finds that were none before)\n", asked, real.packs.size(), more);
    check(all, "all that the search before this found, this one finds");
}

void costs() {
    std::puts("A thousand packs");
    std::mt19937 random(11);
    for (const int size : {1000, 5000}) {
        Library l;
        const char* const kinds[]{"FBX", "MMD", "SexLab", "OStim", "Studio"};
        const char* const words[]{"Doggy", "Kissing", "Aggressive", "Dance", "MF", "Standing", "Billyy", "Oral", "Slow Dance", "Own word"};
        for (int i = 0; i < size; ++i) {
            l.packs.push_back(made("id-" + std::to_string(i), "Animation " + std::to_string(random() % 900), static_cast<float>(random() % 400), 1 + random() % 5, kinds[random() % 5], random() % 3 ? "Someone" : ""));
            for (int n = 0; n < 8; ++n) l.packs.back().tags.push_back(words[random() % 10]);
            l.packs.back().about = "Tags and words such as packs have, a line or two of them, to be searched through each time something is typed.";
            l.stamps.push_back(static_cast<std::uint64_t>(i) + 1);
            if (random() % 2) notePlayed(l.shelf, l.packs.back().id, 1000 + random() % 1000);
        }
        using Clock = std::chrono::steady_clock;
        const auto took = [](auto&& work, int times) {
            const auto start = Clock::now();
            for (int i = 0; i < times; ++i) work();
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count() / times;
        };
        const auto first = took([&] { l.refresh(); }, 1);
        const auto again = took([&] { l.refresh(); }, 3);
        const auto one = took([&] { l.catalogue.shelved("id-5", l.shelf); }, 5);
        Filter f;
        readFilter("text:anim tag:Kissing -tag:Forced ~kind:MMD ~kind:SexLab ~kind:FBX cast:1-4 length:10-", f);
        const Order order{SortBy::length, true, true};
        std::size_t rows = 0;
        const auto listed = took([&] { rows = arrange(l.catalogue.entries(), f, order).size(); }, 20);
        const auto whole = took([&] { rows += arrange(l.catalogue.entries(), {}, {}).size(); }, 20);
        View view;
        Near who;
        int asked = 0;
        who.fits = [&](const Entry&) { return ++asked, true; };
        readFilter("near tag:Kissing", f);
        view.rows(l.catalogue, f, order, &who);
        const int once = asked;
        const auto frame = took([&] {
            rows += view.rows(l.catalogue, f, order, &who).size();
            rows += view.tagCounts(l.catalogue).size() + view.kindCounts(l.catalogue).size();
        }, 100000);
        std::printf("       %d packs: worked out %.1f ms, brought level %.1f ms, one changed %.2f ms; filtered and sorted %.2f ms, sorted by name %.2f ms; a frame with nothing changed %.5f ms\n", size, first, again, one, listed, whole, frame);
        check(rows > 0 && asked == once, "while nothing changes nobody is asked again");
        check(frame < .01, "and a frame costs next to nothing");
        check(size > 1000 || (listed < 8. && whole < 8.), "and a change of filter less than a frame has");
    }
}

void lengths() {
    std::puts("A pack with more tags than anybody needs");
    const auto took = [](int size) {
        Library l;
        l.packs = {made("m", "Many", 1.f)};
        std::vector<std::string> list;
        for (int i = 0; i < size; ++i) list.push_back("tag number " + std::to_string(i));
        l.packs[0].tags = list;
        for (auto& tag : list) tag += " own";
        shelf::setList(l.shelf, "m", "tags.own", list);
        for (auto& tag : list) tag = tags::word(tag).key;
        shelf::setList(l.shelf, "m", "tags.hidden", list);
        double best = 1e9;
        for (int go = 0; go < 5; ++go) {
            const auto start = std::chrono::steady_clock::now();
            l.refresh();
            best = (std::min)(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
        return best;
    };
    const auto few = took(1000), many = took(16000);
    std::printf("       1,000 of the author's and as many of the player's, hidden too: %.1f ms; 16,000 of each: %.1f ms\n", few, many);
    check(many < few * 80., "takes as much longer as it has more, not that many times over");
}

void kept() {
    std::puts("The list, kept");
    Library l;
    for (int i = 0; i < 20; ++i) {
        l.packs.push_back(made("k" + std::to_string(i), "Pack " + std::to_string(i), static_cast<float>(i), 1 + i % 3, i % 2 ? "MMD" : "FBX"));
        if (i % 4 == 0) l.packs.back().tags = {"Kissing"};
    }
    l.refresh();
    View view;
    Filter f;
    Order order;
    Near who;
    who.stamp = 1;
    int most = 2;
    who.fits = [&](const Entry& e) { return e.people <= most; };
    const auto rows = [&] { return view.rows(l.catalogue, f, order, &who); };
    const auto right = [&] { return rows() == arrange(l.catalogue.entries(), f, order, &who); };
    check(rows().size() == 20 && right(), "the whole library");
    auto was = view.generation();
    rows();
    check(view.generation() == was, "the same while nothing changes");
    who.stamp = 2;
    rows();
    check(view.generation() == was, "whoever comes and goes near, unless that is asked about");
    f.all.push_back(nearTerm());
    check(rows().size() == 14 && right() && view.generation() != was, "a filter makes another");
    most = 1;
    check(rows().size() == 14, "who is near is asked again only when it has changed");
    who.stamp = 3;
    check(rows().size() == 7 && right(), "and then it is");
    check(view.rows(l.catalogue, f, order).size() == 20, "or when there is nobody to ask");
    f = {};
    order.descending = true;
    check(rows().front() == 19 && right(), "another order");
    setFavourite(l.shelf, "k3", true);
    l.catalogue.shelved("k3", l.shelf);
    order.favouritesFirst = true;
    check(rows().front() == 3 && right(), "a favourite");
    l.packs[7].name = "Zebra";
    l.catalogue.changed(7, {"k7", &l.packs[7], 0}, l.shelf);
    order.favouritesFirst = false;
    check(rows().front() == 7 && right(), "a pack saved");
    l.packs.pop_back();
    l.refresh();
    check(rows().size() == 19 && right(), "one gone");

    f.all = {kindTerm("FBX")};
    rows();
    const auto count = [&](const std::vector<Count>& counts, const char* label) {
        for (const auto& c : counts)
            if (c.word.label == label) return c.packs;
        return -1;
    };
    check(count(view.kindCounts(l.catalogue), "FBX") == 10 && count(view.kindCounts(l.catalogue), "MMD") == 0, "how many of those listed are of each kind, none among them");
    check(count(view.tagCounts(l.catalogue), "Kissing") == 5 && count(view.tagCounts(l.catalogue), "Solo") == 4 && count(view.tagCounts(l.catalogue), "Dance") == -1, "and have each tag, of those the library has");
    bool sorted = true;
    const auto& counts = view.tagCounts(l.catalogue);
    for (std::size_t i = 1; i < counts.size(); ++i) sorted &= tags::before(counts[i - 1].word, counts[i].word);
    check(sorted, "in the order tags are shown");
    Catalogue none;
    check(View().rows(none, {}, {}).empty() && View().tagCounts(none).empty(), "an empty library does no harm");
}
}

// Usage: catalogue_tests [a folder of packs to search in]
int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    records();
    sorting();
    filters();
    asked();
    searching(argc > 1 ? argv[1] : "");
    kept();
    lengths();
    costs();
    std::printf(failures ? "%d FAILED\n" : "all catalogue checks passed\n", failures);
    return failures;
}
