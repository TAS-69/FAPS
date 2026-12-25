// Who is a child and who is grown, read from the installed game (core/census.h), and what becomes of people F.A.P.S's own
// lists have never heard of: the game's own tables, with their people renamed as an update or a DLC would bring new ones.
// Usage: census_tests [the game's folder]
#include "../core/census.h"
#include "../core/crypt.h"
#include "../core/fit.h"
#include "../core/rig.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <set>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

using Tables = std::vector<census::Table>;
using Looks = std::vector<census::Look>;

// Goes over everybody in a table: where in the index their id is, and where in the body their record.
void each(census::Table& table, const std::function<void(char* id, std::size_t length, unsigned char* record, std::size_t size)>& what) {
    auto& head = table.head;
    const auto word = [&](std::size_t at) {
        std::uint32_t v = 0;
        if (at + 4 <= head.size()) std::memcpy(&v, head.data() + at, 4);
        return v;
    };
    const std::size_t count = head.size() < 2 ? 0 : head[0] | head[1] << 8;
    std::size_t at = 2;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t length = word(at + 4), start = word(at + 8 + length), size = word(at + 12 + length);
        if (start + size > table.body.size()) return;
        what(reinterpret_cast<char*>(head.data()) + at + 8, length, table.body.data() + start, size);
        at += 16 + length;
    }
}
void replaceAll(unsigned char* bytes, std::size_t size, std::string_view from, std::string_view to) {  // of one length
    for (std::size_t i = 0; i + from.size() <= size; ++i)
        if (!std::memcmp(bytes + i, from.data(), from.size())) std::memcpy(bytes + i, to.data(), to.size());
}
void replaceAll(std::string& text, std::string_view from, std::string_view to) {
    for (auto at = text.find(from); at != text.npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
}

struct Taken {
    census::Report report;
    std::unique_ptr<Census> census;
};
std::map<std::string, archive::Entry> skeletons;  // the game's own creatures'
Taken take(const Tables& tables, const Looks& looks) {
    Taken t;
    census::Files files;
    files.tables = tables;
    files.looks = looks;
    files.skeletons = skeletons;
    t.census = std::make_unique<Census>(census::take(files, t.report));
    return t;
}

// People made up from nothing, as a DLC's table would have them: who, what their record says beside the rest, their look.
struct Made { std::string id, record, look; };
void add(Tables& tables, Looks& looks, const std::vector<Made>& people) {
    census::Table table;
    const auto number = [](std::vector<unsigned char>& to, std::uint32_t v, std::size_t bytes = 4) { for (std::size_t i = 0; i < bytes; ++i) to.push_back(static_cast<unsigned char>(v >> (8 * i))); };
    number(table.head, static_cast<std::uint32_t>(people.size()), 2);
    number(table.looksHead, static_cast<std::uint32_t>(people.size()));
    static std::uint32_t key = 0x7e000000;  // no two people have one
    for (const auto& one : people) {
        const auto path = "character/appearance/dlc/" + lowered(one.id.c_str()) + ".app_xml";
        looks.push_back({path, one.look});
        number(table.head, ++key);
        number(table.head, static_cast<std::uint32_t>(one.id.size()));
        table.head.insert(table.head.end(), one.id.begin(), one.id.end());
        number(table.head, static_cast<std::uint32_t>(table.body.size()));
        number(table.head, static_cast<std::uint32_t>(one.record.size() + 2));
        table.body.push_back(0);
        table.body.insert(table.body.end(), one.record.begin(), one.record.end());
        table.body.push_back(0);
        for (const auto v : {key, 0u, 0u, static_cast<std::uint32_t>(table.looksBody.size()), 8u}) number(table.looksHead, v);
        number(table.looksBody, key);
        number(table.looksBody, hexcrypt::fileSeed(path));
    }
    tables.push_back(std::move(table));
}
std::string body(const std::string& name, const char* scale = "") {
    return "<prefab name=\"" + name + "\"" + (*scale ? std::string(" characterscale=\"") + scale + "\"" : std::string()) + "/>";
}

// The same people under names nobody has heard of: one in three has another first letter.
std::string renamed(std::string id) {
    if (!id.empty() && idNumber(id) % 3 == 0) id[0] = 'Q';
    return id;
}
Tables withNewPeople(Tables tables, bool everyDwarf = false) {
    for (auto& table : tables)
        each(table, [&](char* id, std::size_t length, unsigned char*, std::size_t) {
            auto now = renamed(std::string(id, length));
            if (everyDwarf && (now.rfind("NDM_", 0) == 0 || now.rfind("NDW_", 0) == 0)) now[0] = 'Q';
            std::memcpy(id, now.data(), length);
        });
    return tables;
}

void withoutTheGame() {
    auto none = take({}, {});
    check(!none.report.words && !none.report.looks && none.census->people.empty(), "nothing to read says nothing of anybody");
    // Whatever a later version makes of these files, reading them comes to an end and takes nobody for anything.
    std::mt19937 random(7);
    for (int i = 0; i < 400; ++i) {
        census::Table table;
        for (auto* bytes : {&table.head, &table.body, &table.looksHead, &table.looksBody}) {
            bytes->resize(random() % 700);
            for (auto& b : *bytes) b = static_cast<unsigned char>(random() % (i % 2 ? 256 : 5));
        }
        std::string text = "<prefab name=\"cd_phm_00_nude_40";
        for (int k = 0; k < 60; ++k) text += static_cast<char>(random() % 256);
        const auto t = take({table}, {{"a.app_xml", text}, {"", "<prefab name=\""}, {"b", "<prefab name=\"\"/><prefab name=\"_\"/><prefab name=\"phm_00_nude_\"/>"}});
        check(!t.report.words && !t.report.looks, "files that say something else are not gone by");
        for (const auto& [id, person] : t.census->people) check(!person.child && !person.grown && !person.likely && !person.thing, "and nobody is anything by them");
    }
}

// What the guard comes to for somebody, before they are drawn and by their body.
enum class Verdict { child, grown, ask };
Verdict verdict(const std::string& id) { return childsId(id) ? Verdict::child : grownsId(id) ? Verdict::grown : Verdict::ask; }

void withTheGame(const char* folder) {
    using Clock = std::chrono::steady_clock;
    const auto began = Clock::now();
    const auto all = census::read(std::filesystem::u8path(folder));
    // As the game has them: what the mods on this computer add is looked at on its own, below.
    Tables tables(all.tables.begin(), all.tables.end());
    Looks looks(all.looks.begin(), all.looks.end());
    skeletons = all.skeletons;
    const auto unreadable = all.unreadable;
    const auto between = Clock::now();
    const auto now = take(tables, looks);
    const auto& r = now.report;
    const auto ms = [](auto a, auto b) { return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count()); };
    std::printf("the game: %zu tables, %zu looks, %zu creatures' skeletons, %zu files served by a mod manager, %u unreadable, read in %d ms and sorted in %d ms\n", tables.size(),
                looks.size(), skeletons.size(), all.served, unreadable, ms(began, between),
                ms(between, Clock::now()));
    const auto told = [](const char* what, const census::Report& report) {
        std::printf("%s: %zu characters, %zu children, %zu grown, %zu likely, %zu things, %zu unread; children by words %zu, looks %zu of %zu; grown by words %zu, looks %zu of %zu; "
                    "words %s, looks %s; %zu new, %zu cut\n", what, report.characters, report.children, report.grown, report.likely, report.things, report.unread, report.childrenByWords,
                    report.childrenByLooks, report.listedChildren, report.grownByWords, report.grownByLooks, report.listedGrown, report.words ? "yes" : "no", report.looks ? "yes" : "no", report.strangers, report.cut);
    };
    told("as it is", r);
    for (const auto& one : r.some) std::printf("  not in the lists: %s\n", one.c_str());
    for (const auto& [id, person] : now.census->people) if (person.likely) std::printf("  likely grown: %s\n", id.c_str());
    if (tables.empty()) {
        std::printf("(no game here to read)\n");
        return;
    }
    check(r.words && r.looks && !unreadable, "the installed game's files are read and gone by");

    // Those the lists have: the files say the same of them.
    std::set<std::string> childrenThere, grownThere;
    std::size_t otherwise = 0, thingsWrong = 0;
    for (const auto& [id, person] : now.census->people) {
        if (listedThing(id)) {
            if (!person.child && !person.grown && !person.likely) continue;
            ++thingsWrong;
            std::printf("  an animal or thing by the list, and by the files not: %s\n", id.c_str());
        }
        else if (listedGrown(id)) {
            grownThere.insert(id);
            if (person.child || person.thing || !(person.grown || person.likely)) {
                ++otherwise;
                std::printf("  listed as grown, and by the files not: %s\n", id.c_str());
            }
            const auto* build = grownsBuild(id);  // of the list
            const char is = !std::strcmp(build, "phm") ? 'm' : !std::strcmp(build, "phw") ? 'w' : !std::strcmp(build, "ptm") ? 't' : !std::strcmp(build, "harpy") ? 'h' : '.';
            if (is != '.' && person.build != is) {
                ++otherwise;
                std::printf("  another skeleton by the files: %s, %c for %c\n", id.c_str(), person.build, is);
            }
        }
    }
    for (const auto name : childrenByName) {
        const auto found = now.census->people.find(lowered(std::string(name)));
        if (found == now.census->people.end()) continue;
        childrenThere.insert(found->first);
        if (!found->second.child) {
            ++otherwise;
            std::printf("  listed as a child, and by the files not: %s\n", found->first.c_str());
        }
    }
    std::printf("listed children there: %zu, grown %zu\n", childrenThere.size(), grownThere.size());
    check(!otherwise && !thingsWrong && childrenThere.size() >= 80 && grownThere.size() > 5000, "everybody the lists have is the same by the files");

    // Whoever each is as the game has them today.
    std::unordered_map<std::string, Census::Person> truth;
    for (const auto& [id, person] : now.census->people) {
        auto was = person;
        was.child |= listedChild(id) && !person.thing;
        truth.emplace(lowered(renamed(id)), was);
    }
    // An update: a third of everybody under names no list has. Nobody is guessed at.
    const auto later = [&](const char* what, const Tables& t, const Looks& l, bool words, bool looksToo, const std::function<void()>& more = {}) {
        auto then = take(t, l);
        told(what, then.report);
        check(then.report.words == words && then.report.looks == looksToo, "of what can still be read, all is gone by, and no more");
        liveCensus = then.census.get();
        std::size_t children = 0, missed = 0, grown = 0, blocked = 0, asked = 0, small = 0;
        for (const auto& [id, person] : then.census->people) {
            const auto was = truth.find(id);
            if (id.empty() || id[0] != 'q' || was == truth.end() || was->second.thing) continue;
            const bool there = was->second.child;
            const auto says = verdict(id);
            if (there) {
                ++children;
                // Not known by the files, a child's body as it is drawn still says it (Fit::childs).
                if (says != Verdict::child && !mayBeChild(id, true, .5f)) {
                    ++missed;
                    std::printf("  a child let by: %s\n", id.c_str());
                }
                // Their body is not told by in every animation of theirs: then by their height, or by looking more than once.
                if (says == Verdict::grown || (says == Verdict::ask && !mayBeChild(id, false, .58f) && !seenOftenFirst(id, .58f))) {
                    ++missed;
                    std::printf("  a child let by at one look: %s\n", id.c_str());
                }
            } else if (was->second.grown || was->second.likely) {
                ++grown;
                blocked += says == Verdict::child;
                asked += says == Verdict::ask;
                // A dwarf, or anyone made small with sliders: no child for it.
                small += mayBeChild(id, false, .45f);
            }
        }
        for (const auto& one : then.report.some) if (then.report.strangers < 13) std::printf("  %s\n", one.c_str());
        std::printf("  new people: %zu children, %zu of them let by; %zu grown: %zu blocked, %zu looked at first, %zu blocked if they are small\n", children, missed, grown, blocked, asked, small);
        check(children > 20 && !missed, "no new child is let by");
        check(grown > 1500 && !blocked && small <= (words ? 0u : 1u),  // (one, today, has no look in the files)
              "and no new grown person is taken for one, of whatever height");
        if (words && looksToo) check(asked * 100 < grown, "nearly all of them are known at once");
        if (more) more();
        liveCensus = nullptr;
    };
    const auto fresh = withNewPeople(tables);
    later("new people", fresh, looks, true, true, [&] {
        check(std::string(grownsBuild("QDM_Citizen_5421")).empty() || std::string(grownsBuild("QDM_Citizen_5421")) == "phm", "a new dwarf is on a man's skeleton");
        // Seen with a child's body all the same, somebody whose own is known to be otherwise is one.
        std::size_t kept = 0, own = 0;
        for (const auto& [id, person] : liveCensus.load()->people)
            if (id[0] == 'q' && person.grown) (mayBeChild(id, true, 1.f) ? kept : own)++;
        check(kept > 1000 && own < 40, "a grown person drawn with a child's body is left out all the same");
        std::printf("  of the new grown people %zu have a body no listed one has\n", own);
    });
    // A new race: the dwarves' bodies under a name of their own, the goblins' children too, were there any.
    {
        auto theirs = looks;
        for (auto& look : theirs) {
            if (look.text.find("pdm_00_nude") == look.text.npos && look.text.find("pdw_00_nude") == look.text.npos) continue;
            replaceAll(look.text, "pdm_", "pzm_");
            replaceAll(look.text, "pdw_", "pzw_");
        }
        auto then = take(withNewPeople(tables, true), theirs);
        liveCensus = then.census.get();
        std::size_t race = 0, wrong = 0, own = 0;
        for (const auto& [id, person] : then.census->people)
            if (id.rfind("qdm_", 0) == 0 || id.rfind("qdw_", 0) == 0) {
                ++race;
                // Of whatever size and proportions their bodies are.
                own += person.ownBody;  // (the men's bodies some listed people have too)
                wrong += childsId(id) || !grownsId(id) || mayBeChild(id, false, .3f) || (person.ownBody && mayBeChild(id, true, .3f));
            }
        std::printf("a new race: %zu of its people, %zu taken for children or unknown\n", race, wrong);
        check(race >= 100 && own >= 40 && !wrong, "a new race of small people is cast like any other");
        liveCensus = nullptr;
        // And its children are children: any body or head in the forties.
        for (auto& look : theirs) replaceAll(look.text, "phm_00_nude_40", "pzm_00_nude_41"), replaceAll(look.text, "phw_00_nude_40", "pzw_00_nude_45"),
                                  replaceAll(look.text, "phm_00_head_40", "phm_00_head_00"), replaceAll(look.text, "phw_00_head_40", "phw_00_head_00");
        then = take(fresh, theirs);
        std::size_t children = 0, missed = 0;
        for (const auto& [id, person] : then.census->people)
            if (const auto was = truth.find(id); was != truth.end() && was->second.child && !listedThing(id)) ++children, missed += !person.child;
        std::printf("a new race's children: %zu, %zu of them not known\n", children, missed);
        check(children > 150 && missed <= 2, "and its children are not");
    }
    // An update that writes one or the other differently: what is left is gone by.
    {
        auto silent = fresh;
        for (auto& table : silent)
            each(table, [](char*, std::size_t, unsigned char* record, std::size_t size) {
                replaceAll(record, size, "_Adult_", "_Bdult_");
                replaceAll(record, size, "_Child_", "_Dhild_");
            });
        later("records that say it in other words", silent, looks, false, true);
        auto garbled = looks;
        for (auto& look : garbled) for (auto& c : look.text) c ^= 0x55;
        later("looks that can't be read", fresh, garbled, true, false);
        auto moved = looks;
        for (auto& look : moved) look.path = "new/" + look.path;
        later("looks by other names", fresh, moved, true, false);
        // The other way round: a record that calls every child an adult says nothing of anyone.
        auto lying = fresh;
        for (auto& table : lying)
            each(table, [](char*, std::size_t, unsigned char* record, std::size_t size) { replaceAll(record, size, "_Child_", "_Adult_"); });
        later("records that call everybody an adult", lying, looks, false, true);
        const auto neither = take(silent, garbled);
        check(!neither.report.words && !neither.report.looks, "and when neither is as it was, neither is");
        for (const auto& [id, person] : neither.census->people) if (person.child || person.grown || person.likely) { check(false, "nobody is anything by them then"); break; }
    }
    // People as a DLC may bring them, one by one.
    {
        auto theirTables = tables;
        auto theirLooks = looks;
        const std::string adult = "_Adult_";
        add(theirTables, theirLooks, {
            {"QHM_NewKind_1", adult, body("cd_phm_00_nude_50_0001", "0.9") + body("cd_phm_00_head_50_0001")},      // a body no one has yet
            {"QGM_NewKind_2", adult, body("cd_pgm_00_nude_50_0001", "0.7") + body("cd_pgm_00_head_50_0001")},
            {"QHM_NewKind_3", "", body("cd_phm_00_nude_50_0001", "0.9") + body("cd_phm_00_head_50_0001")},
            {"QHM_Small_4", "", body("cd_phm_00_nude_00_0001", "0.7") + body("cd_phm_00_head_00_0001")},           // a grown body, at a child's height
            {"QHM_Spelled_5", adult, "<prefab type=\"x\" name=\"cd_phm_00_nude_40_6001\" characterscale=\"0.7\"/>"},  // a child's, written another way
            {"QHM_Other_6", adult, body("cd_phm_00_kid_40_6001", "0.7")},                                         // nothing in it that is known
            {"QHM_Damaged_7", adult, ""},
            {"QHM_Damaged_8", "", ""},
            {"QHM_Short_9", adult, body("cd_phm_00_nude_00_0001", "0.75") + body("cd_phm_00_head_00_0001")},       // a grown man, and small
            {std::string("QHW_Double_10\0", 14), adult, body("cd_phw_00_nude_00_0001") + body("cd_phw_00_head_00_0001")},
            {"QHW Odd 11", adult, body("cd_phw_00_nude_00_0001")},
            {"QHW_After_12", adult, body("cd_phw_00_nude_00_0001") + body("cd_phw_00_head_00_0001")},
            {"Mon_Lamia_13", adult, body("cd_m0071_00_lamia_00_nude_0001")},                                       // a harpy by another name
            {"Mon_Lamia_14", "_Child_", body("cd_m0071_00_lamia_00_nude_0001")},
            {"Mon_Gryphon_15", adult, body("cd_m0072_00_gryphon_00_nude_0001")},                                   // a beast's body
            {"Mon_Mystery_16", adult, body("cd_m0073_00_mystery_00_nude_0001")},                                   // of which there is no skeleton
            {"Training_Body_1", adult, body("cd_phw_00_nude_00_0001") + body("cd_phw_00_head_00_0001")},           // a thing by the list, that has become a woman
            {"QHM_Hero_17", adult, body("cd_phm_00_nude_00_0001") + body("cd_phm_00_head_40_6008")},               // a child's face alone
        });
        const auto own = skeletons;
        const auto named = [&](const char* like, const std::string& path) {
            for (const auto& [was, entry] : own) if (was.find(like) != was.npos && was.find(".pab") != was.npos) { skeletons[path] = entry; return; }
        };
        named("m0047_00_karanda.pab", "character/model/2_mon/cd_m0071_00_lamia/cd_m0071_00_lamia.pab");
        named("bat", "character/model/2_mon/cd_m0072_00_gryphon/cd_m0072_00_gryphon.pab");
        const auto then = take(theirTables, theirLooks);
        liveCensus = then.census.get();
        check(then.report.words && then.report.looks && then.report.cut == 1, "a few new people take nothing from the others; one with no id to know them by is left");
        const auto by = [&](const char* id) { const auto f = then.census->people.find(lowered(id)); return f == then.census->people.end() ? Census::Person{} : f->second; };
        for (const auto* id : {"QHM_NewKind_1", "QGM_NewKind_2"}) check(!grownsId(id) && mayBeChild(id, true, .58f) && seenOftenFirst(id, .58f), "a body of a new number is looked at, and more than once");
        for (const auto* id : {"QHM_NewKind_3", "QHM_Small_4", "QHM_Other_6", "QHM_Damaged_7", "QHM_Damaged_8"})
            check(!grownsId(id) && mayBeChild(id, false, .58f) && !mayBeChild(id, false, .75f), "of whom nothing clear is said, their height is asked");
        check(childsId("QHM_Spelled_5") && childsId("Mon_Lamia_14"), "a child is one however it is written, and of whatever race");
        check(grownsId("QHM_Short_9") && !mayBeChild("QHM_Short_9", false, .5f) && mayBeChild("QHM_Short_9", true, .5f), "a grown man is one at any height, but not with a child's body");
        check(grownsId("QHW_Double_10") && grownsId("QHW_After_12"), "an odd id ends nothing");
        check(!notPersonsId("Mon_Lamia_13") && by("Mon_Lamia_13").likely && !mayBeChild("Mon_Lamia_13", false, .5f) && mayBeChild("Mon_Lamia_13", true, 1.f), "a new people that stands as people do is one");
        check(then.census->skeletons.size() == 1 && then.census->skeletons[0].first.find("m0071_00_lamia") != std::string::npos, "and its skeleton is told of");
        if (!then.census->skeletons.empty()) {
            const auto& [path, entry] = then.census->skeletons[0];
            std::string error;
            const auto binding = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
            check(binding && standsAsPerson(*binding), "with where to read it");
        }
        // Grown women whose id has "girl" in it stay out for that word, and are no reason to believe the files any less.
        for (const int count : {6, 60}) {
            auto barTables = theirTables;
            auto barLooks = theirLooks;
            std::vector<Made> girls;
            for (int i = 0; i < count; ++i) girls.push_back({"NHW_Bar_Girl_" + std::to_string(700 + i), adult, body("cd_phw_00_nude_00_0001") + body("cd_phw_00_head_00_0001")});
            add(barTables, barLooks, girls);
            const auto bar = take(barTables, barLooks);
            liveCensus = bar.census.get();
            check(bar.report.words && bar.report.looks && bar.report.listedChildren == then.report.listedChildren, "grown people with a young word in their id take nothing from the files");
            check(childsId("NHW_Bar_Girl_700") && childsId("QHM_Spelled_5") && grownsId("QHW_After_12"), "whoever they are of");
            liveCensus = then.census.get();
        }
        check(notPersonsId("Mon_Gryphon_15") && notPersonsId("Mon_Mystery_16"), "a beast is none");
        check(!notPersonsId("Training_Body_1") && grownsId("Training_Body_1"), "a thing that is given a person's body is a person");
        check(childsId("QHM_Hero_17") && by("QHM_Hero_17").face && !playedChild("QHM_Hero_17") && playedChild("QHM_Spelled_5") && playedChild("Mon_Lamia_14"),
              "a face makes nobody a child whom the player plays; a child's body does");
        for (const auto& [id, person] : now.census->people) {
            const auto still = by(id.c_str());
            if (id != "training_body_1" && (still.child != person.child || still.grown != person.grown || still.thing != person.thing || still.build != person.build)) check(false, "everybody else is as before");
        }
        liveCensus = nullptr;
        skeletons = own;
    }
    // Of a mod's new people the game's index of looks has no row: their own record says which they have.
    {
        auto without = tables;
        std::size_t taken = 0;
        for (auto& table : without)
            for (std::size_t at = 4; at + 20 <= table.looksHead.size(); at += 40, ++taken) std::memset(table.looksHead.data() + at, 0xff, 4);
        const auto then = take(without, looks);
        std::size_t other = 0;
        for (const auto& [id, person] : now.census->people) {
            const auto& still = then.census->people.at(id);
            other += still.child != person.child || still.grown != person.grown || still.thing != person.thing;
        }
        std::printf("%zu people taken out of the index of looks: %zu told otherwise by their records\n", taken, other);
        check(taken > 3000 && other <= taken / 200, "who is not in the index of looks is known all the same");
        std::size_t children = 0;
        for (const auto& [id, person] : now.census->people) children += person.child && !then.census->people.at(id).child;
        check(!children, "and no child is lost by it");
    }
    // What a mod manager serves: files on the disk, by its list. Two tables in one folder stay two.
    {
        const auto fake = std::filesystem::temp_directory_path() / "faps-census-served";
        std::filesystem::remove_all(fake);
        const auto dmm = fake / "bin64" / "dmm";
        std::filesystem::create_directories(dmm / "files");
        std::ofstream list(dmm / "manifest.tsv", std::ios::binary);
        list << "# a comment\ndmm-runtime\t1\nfile\tonly one\nfile\t\t\nfile\tcharacter/x.app_xml\tZ:\\no such file\n";
        const auto serve = [&](const std::string& path, const void* bytes, std::size_t size) {
            const auto file = dmm / "files" / path.substr(path.rfind('/') + 1);
            std::ofstream(file, std::ios::binary).write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size));
            list << "file\t" << path << "\t" << file.u8string() << "\r\n";
        };
        const std::string bin = "gamedata/binarystaticinfo__/bin/";
        for (std::size_t i = 0; i < 2; ++i) {
            const std::string dlc = i ? "dlc_01." : "";
            serve(bin + "characterinfo." + dlc + "staticinfobody", tables[i].body.data(), tables[i].body.size());
            serve(bin + "characterinfo." + dlc + "staticinfoheader", tables[i].head.data(), tables[i].head.size());
        }
        const std::string look = body("cd_phm_00_nude_40_6001"), broken = body("cd_phm_00_nude_40_6001") + std::string("\0\0\0", 3);
        serve("Character/Appearance/A.app_xml", look.data(), look.size());
        serve("character/appearance/b.app_xml", broken.data(), broken.size());
        list.close();
        const auto served = census::read(fake);
        check(served.tables.size() == 2 && served.served == 6 && served.unreadable == 2, "a mod manager's files are read by its list");
        check(served.looks.size() == 2 && served.looks[0].path == "character/appearance/a.app_xml" && served.looks[0].text == look && served.looks[1].text.empty(), "a damaged look has nothing to say");
        std::size_t same = 0;
        for (const auto& table : served.tables) for (std::size_t i = 0; i < 2; ++i) same += table.head == tables[i].head && table.body == tables[i].body;
        check(same == 2, "each table with its own index");
        std::filesystem::remove_all(fake);
    }
    // Animals, and people and monsters with an animal's name: by their bodies.
    {
        auto named = tables;
        std::string trainer, troll, beast, lamb;  // one of each, renamed in place
        const auto text = [&](const std::string& id) { const auto f = now.census->people.find(lowered(id)); return f == now.census->people.end() ? Census::Person{} : f->second; };
        for (auto& table : named)
            each(table, [&](char* id, std::size_t length, unsigned char*, std::size_t) {
                const std::string was(id, length);
                const auto call = [&](std::string& who, std::string_view as) {
                    if (length < as.size() + 4 || (!who.empty() && who != was)) return;
                    who = was;
                    std::memcpy(id, as.data(), as.size());
                };
                if (was.rfind("NHM_Citizen_54", 0) == 0 && text(was).grown) call(trainer, "Horse_Trai");
                else if (was.rfind("Boss_", 0) == 0 && text(was).grown && text(was).build == '.') call(troll, "Monster_");
                else if (was.rfind("Animal_Bear_", 0) == 0) call(beast, "Creature");
                else if (was.rfind("Animal_Baby_", 0) == 0) call(lamb, "Creature");
            });
        const auto then = take(named, looks);
        std::size_t people = 0, beasts = 0;
        for (const auto& [id, person] : then.census->people) {
            if (id.rfind("horse_trai", 0) == 0 || (id.rfind("monster_", 0) == 0 && !troll.empty())) {
                ++people;
                std::printf("  %s: %s\n", id.c_str(), person.thing ? "a thing" : person.grown ? "grown" : "asked about");
                check(!person.thing && !person.child, "a person is one by their body, whatever the word before it");
            }
            if (id.rfind("creature", 0) == 0) {
                ++beasts;
                check(person.thing && !person.child, "and an animal by its own");
            }
        }
        check(people >= 2 && beasts >= 2, "(there were some to ask about)");
    }
    // A mod's files: a look of its own for somebody is held beside the game's.
    {
        auto theirs = looks;
        const auto find = [&](const char* id) -> const Census::Person& { static const Census::Person nobody; const auto f = now.census->people.find(id); return f == now.census->people.end() ? nobody : f->second; };
        check(find("nhm_beggar_3239").child, "(a child by body and word)");
        std::size_t dressed = 0;
        for (const auto& look : looks)
            if (look.text.find("pdm_00_nude") != look.text.npos && dressed < 1) {
                auto childs = look;
                replaceAll(childs.text, "pdm_00_nude", "phm_00_nude_40_");
                theirs.push_back(childs);
                ++dressed;
            }
        const auto then = take(tables, theirs);
        std::size_t children = 0;
        for (const auto& [id, person] : then.census->people) children += person.child && !now.census->people.at(id).child;
        std::printf("a mod gives one look a child's body: %zu people are children for it\n", children);
        check(dressed == 1 && children >= 1, "whoever a mod gives a child's body is one, listed as grown or not");
    }
}
}

int main(int argc, char** argv) {
    // What nothing is known of goes by the body, once it is drawn.
    check(mayBeChild("Q_Somebody", true, .9f) && mayBeChild("Q_Somebody", false, .6f) && !mayBeChild("Q_Somebody", false, .72f), "a stranger is asked about by their body");
    check(!mayBeChild("NDM_Citizen_5421", false, .5f) && !mayBeChild("Kliff", false, .3f) && mayBeChild("Kliff", true, .9f), "a listed grown person only by a child's");
    withoutTheGame();
    if (argc > 1) withTheGame(argv[1]);
    else std::printf("(no game folder given: only what needs none)\n");
    std::printf(failures ? "%d FAILED\n" : "census tests passed\n", failures);
    return failures != 0;
}
