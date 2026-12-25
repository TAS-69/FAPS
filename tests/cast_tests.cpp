// Who may take which part (core/cast.h): a part's rules in the pack, written only when set and passed over by a F.A.P.S
// that does not know them; what each rule answers, and why, in words; casting that keeps them, and is the casting there
// was where none is set; the author's lock, and the player's own changes, kept on their side; the casts a player saves.
// And that no child is ever cast: whatever a rule, a change or a saved cast says, the answer is no. A people on a skeleton
// nobody had heard of when this was written has parts like everybody else.
// Usage: cast_tests <game\world.cpp>, for the words the game's own filter knows children by.
#include "../core/cast.h"
#include "../core/children.h"
#include "../core/json.h"
#include "../core/lang.h"
#include "../core/rig.h"
#include "../core/tags.h"
#include "../core/whereabouts.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace faps;
using namespace faps::cast;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}

using Who = RoleRule::Who;
using Grown = Person::Grown;
using Verdict = Answer::Verdict;
using Reason = Answer::Reason;

Person person(const char* name, const char* id, std::uint32_t key, const char* sex = "", const char* body = "", Grown grown = Grown::yes) {
    Person p;
    p.name = name;
    p.id = id;
    p.key = key;
    p.sex = sex;
    p.body = body;
    p.grown = grown;
    return p;
}
Person kliff() {
    auto p = person("Kliff", "Kliff", 1, "male", "phm", Grown::unknown);
    p.player = true;
    return p;
}
Person woman(const char* name = "Lyselia", std::uint32_t key = 77) { return person(name, name, key, "female", "phw"); }
Person man(const char* name = "Marius", std::uint32_t key = 88) { return person(name, name, key, "male", "phm"); }
Person child() { return person("Child MiddleCitizen", "NHM_Child_MiddleCitizen_6011", 6011, "male", "phm"); }

RoleRule rule(Who who) {
    RoleRule r;
    r.who = who;
    return r;
}
RoleRule only(std::vector<RoleRule::Person> people) {
    auto r = rule(Who::named);
    r.people = std::move(people);
    return r;
}
RoleRule sexed(const char* sex) {
    RoleRule r;
    r.sex = sex;
    return r;
}
RoleRule bodied(std::vector<std::string> bodies) {
    RoleRule r;
    r.bodies = std::move(bodies);
    return r;
}
Part part(const RoleRule& r, const char* sex = "") {
    Part p;
    p.name = "Role 1";
    p.sex = sex;
    p.rule = r;
    return p;
}
Pack packOf(std::vector<RoleRule> rules) {
    Pack p;
    p.id = "a pack";
    p.name = "A pack";
    for (auto& r : rules) {
        Role role;
        role.name = "Role " + std::to_string(p.roles.size() + 1);
        role.rule = r;
        p.roles.push_back(role);
    }
    return p;
}
std::vector<Part> authors(const Pack& pack) { return partsOf(pack); }
// Parts made for a woman, a man or anyone, each with its rule.
Pack prefer(Pack pack, std::vector<const char*> sexes) {
    for (std::size_t r = 0; r < sexes.size(); ++r) pack.roles[r].sex = sexes[r];
    return pack;
}
RoleRule anyOf(const std::vector<Person>& people) {
    RoleRule r;
    r.who = RoleRule::Who::named;
    for (const auto& p : people) r.people.push_back({p.key, p.id, p.name});
    return r;
}
std::vector<Part> here(const Pack& pack, const shelf::Shelf& shelf, From from) { return partsFor(partsOf(pack), pack.id, shelf, from); }

void rulesInThePack() {
    std::puts("Rules in the pack");
    auto pack = packOf({{}, {}});
    check(packText(pack).find("rule") == std::string::npos, "a part for anyone writes nothing");
    pack.roles[0].rule.locked = true;
    check(packText(pack).find("rule") == std::string::npos, "nor does a lock on nothing");
    pack.roles[0].rule = rule(Who::named);
    check(packText(pack).find("rule") == std::string::npos, "nor a list of characters with nobody in it yet");

    auto all = only({{4294967295u, "NHW_Lyselia_Unique", "Lyselia"}, {16777217u, "He said \"no\"", "Ünal"}});
    all.sex = "female";
    all.bodies = {"phw", "ptm"};
    all.locked = true;
    pack = packOf({all, rule(Who::player), rule(Who::notPlayer), sexed("male"), {}});
    const auto text = packText(pack);
    Pack back;
    std::string error;
    check(readPackText(text, back, error) && back.roles.size() == 5, "a pack with rules opens");
    const auto& r = back.roles[0].rule;
    check(r.who == Who::named && r.people.size() == 2 && r.people[0].key == 4294967295u && r.people[1].key == 16777217u, "a character's key comes back whole");
    check(r.people[0].id == "NHW_Lyselia_Unique" && r.people[1].id == "He said \"no\"" && r.people[1].name == "Ünal", "and their names, however they are written");
    check(r.sex == "female" && r.bodies == std::vector<std::string>{"phw", "ptm"} && r.locked, "and everything else a rule can hold");
    check(back.roles[1].rule.who == Who::player && back.roles[2].rule.who == Who::notPlayer && back.roles[3].rule.sex == "male" && !back.roles[4].rule.asks() && !back.roles[1].rule.locked, "each part its own");
    check(packText(back) == text, "and it is written the same again");
    check(text.find("\"format\": 1") != std::string::npos, "the format's number is as it was, so an older F.A.P.S opens it");
    for (auto& role : back.roles) role.rule = {};
    auto plain = pack;
    for (auto& role : plain.roles) role.rule = {};
    check(packText(back) == packText(plain), "with the rules taken off, nothing of them stays");

    const auto read = [](const char* json) {
        json::Value v;
        std::string e;
        json::parse(json, v, e);
        return readRule(v);
    };
    check(!read("{\"who\": \"everyone\", \"sex\": \"other\", \"bodies\": \"phw\", \"people\": 3, \"locked\": \"yes\"}").asks(), "what makes no sense is left out");
    check(read("{\"bodies\": [\"PHW\", \"p h/w\", \"\", 7, \"a_body_of_far_too_many_letters\"]}").bodies == std::vector<std::string>{"phw", "abodyoffartooman"}, "bodies are tidied, each once");
    check(read("{\"who\": \"named\", \"people\": [{}, 4, {\"key\": -1, \"id\": \"Lyselia\"}, {\"key\": 1e12}]}").people.size() == 1, "people with nothing to know them by are left out");
    std::string many = "{\"who\": \"named\", \"people\": [";
    for (int i = 0; i < 300; ++i) many += (i ? ", " : "") + std::string("{\"key\": ") + std::to_string(i + 1) + "}";
    check(read((many + "]}").c_str()).people.size() == 64, "and no more than 64");
    std::string longName;
    for (int i = 0; i < 100; ++i) longName += "あ";
    const auto cut = read(("{\"who\": \"named\", \"people\": [{\"id\": \"" + longName + "\"}]}").c_str()).people[0].id;
    check(cut.size() == 126, "a name past all sense is cut, but not inside a letter");
    check(read(ruleText({}).c_str()).who == Who::anyone && ruleText({}) == "{}", "a rule that asks nothing is an empty one");

    std::puts("Whose part it is, under a rule and without it");
    check(ruleSex({}).empty() && ruleSex(sexed("male")) == "male" && ruleSex(bodied({"phw"})) == "female" && ruleSex(bodied({"phm", "ptm"})) == "male" && ruleSex(bodied({"phw", "xyz"})) == "female", "a rule says it by a sex, or by bodies of one");
    check(ruleSex(bodied({"phm", "phw"})).empty() && ruleSex(bodied({"xyz"})).empty() && ruleSex(rule(Who::player)).empty(), "and says nothing where it lets in both");
    check(std::all_of(bodies().begin(), bodies().end(), [](const Body& b) { return *b.sex && std::string(b.sex) == skeletonSex(b.id) && b.sex == bodySex(std::string(b.id) == "harpy" ? "cd_m0047_00_karanda.pab" : std::string(b.id) + "_01.pab"); }), "every body here is known for one or the other, as the game's file has it");
    for (const char* own : {"", "male", "female"}) {
        pack = prefer(packOf({{}, {}}), {own, "male"});
        const auto unruled = packText(pack);
        pack.roles[0].rule = sexed("female");
        const auto ruled = packText(pack);
        const auto older = [&](const char* sex) { return ruled.find("\"name\": \"Role 1\", \"x\": 0, \"z\": 0, \"yaw\": 0, \"sex\": \"" + std::string(sex) + "\"") != std::string::npos; };
        check(roleSex(pack, 0) == "female" && older("female"), "with a woman-only rule an older F.A.P.S reads a woman's part, whoever it was made for");
        check(readPackText(ruled, back, error) && packText(back) == ruled && back.roles[0].sex == own && back.roles[1].sex == "male", "the pack comes back the same, and the part's own preference with it");
        back.roles[0].rule = {};
        check(packText(back) == unruled, "so with the rule taken off, saved or not, nothing of it stays");
    }
    pack = prefer(packOf({bodied({"phm", "phw"})}), {"female"});
    check(packText(pack).find("\"sex\": \"female\"") != std::string::npos && packText(pack).find("sexWithoutRule") == std::string::npos, "a rule that leaves it open leaves the preference as it is");
}

void answers() {
    std::puts("May they take it?");
    const auto player = kliff(), her = woman(), him = man();
    const auto may = [](const RoleRule& r, const Person& p) { return mayTake(part(r), p); };
    check(may({}, player).yes() && may({}, her).yes() && may({}, him).yes() && may({}, her).why.empty(), "anyone, where no rule is set");
    check(may(rule(Who::player), player).yes(), "the player only: the player");
    auto a = may(rule(Who::player), her);
    check(a.verdict == Verdict::no && a.reason == Reason::playerOnly && a.why == "This part is for the player only.", "and nobody else, with why");
    a = may(rule(Who::notPlayer), player);
    check(a.reason == Reason::notPlayer && a.why == "This part is never the player's." && may(rule(Who::notPlayer), her).yes(), "never the player: anybody else");
    a = may(sexed("female"), him);
    check(a.reason == Reason::sex && a.why == "This part is for a woman only." && may(sexed("female"), her).yes() && may(sexed("male"), player).yes(), "a woman, a man");
    a = may(only({{77, "Lyselia", "Lyselia"}}), him);
    check(a.reason == Reason::named && a.why == "This part is for Lyselia only." && may(only({{77, "Lyselia", "Lyselia"}}), her).yes(), "one character by name");
    const auto either = only({{77, "Lyselia", "Lyselia"}, {88, "Marius", "Marius"}});
    check(may(either, her).yes() && may(either, him).yes() && may(either, player).why == "This part is for Lyselia or Marius only.", "or any of several");
    check(may(only({{1, "Kliff", "Kliff"}}), player).yes(), "the player's own character by name");
    a = may(bodied({"phw", "ptm"}), him);
    check(a.reason == Reason::body && a.why == "This part is only for someone with a woman's build or a giant's build." && may(bodied({"phw", "ptm"}), her).yes(), "one body or another");
    auto both = only({{77, "Lyselia", "Lyselia"}});
    both.sex = "male";
    check(may(both, her).reason == Reason::sex, "everything a rule asks is asked");

    std::puts("Who is who");
    check(may(only({{77, "", ""}}), her).yes() && may(only({{0, "LYSELIA", ""}}), her).yes(), "by key alone, or by the game's name for them in any case");
    check(may(only({{77, "Somebody_Else", ""}}), her).verdict == Verdict::no, "a key an update gave to someone else does not let them in");
    check(may(only({{999, "Lyselia", ""}}), her).yes(), "nor does another key keep out the one it was");
    check(may(only({{0, "", "Lyselia"}}), her).verdict == Verdict::no, "what they are called is not enough: many share a name");

    std::puts("Not known yet");
    auto unseen = person("Somebody", "NHM_Somebody", 5, "", "", Grown::unknown);
    a = may(sexed("male"), unseen);
    check(a.verdict == Verdict::notYet && a.reason == Reason::bodyUnknown && a.why == "Their body has not been seen yet.", "a body not seen yet is no yes, and no no");
    check(may(bodied({"phm"}), unseen).verdict == Verdict::notYet && may({}, unseen).yes(), "and only matters where a rule asks about it");
    unseen.body = "phw";
    check(may(sexed("female"), unseen).yes() && may(sexed("male"), unseen).verdict == Verdict::no, "the body tells whose parts they take, when nothing else does");
    unseen.sex = "male";
    check(may(sexed("male"), unseen).yes(), "and what the lists say of them comes first");
    check(may(bodied({"xyz"}), her).verdict == Verdict::no && may(bodied({"xyz", "phw"}), her).yes(), "a body this version does not know lets in nobody who has another");
    auto strange = woman();
    strange.body = "xyz";
    check(may(bodied({"xyz"}), strange).yes() && may(bodied({"phw"}), strange).verdict == Verdict::no, "only somebody drawn with it");
    strange.body.clear();
    check(may(bodied({"xyz"}), strange).verdict == Verdict::notYet, "of whom that is not known before they have been seen");
    check(may({}, person("A horse", "Horse_Royal", 9)).reason == Reason::notPerson && may({}, person("Wolf", "Monster_Wolf", 9)).why == "Only people can be cast.", "animals and monsters are no cast");

    std::puts("In words");
    check(describe({}).empty() && describe(rule(Who::player)) == "the player only" && describe(rule(Who::notPlayer)) == "never the player", "a rule in a few words");
    auto r = rule(Who::notPlayer);
    r.sex = "female";
    check(describe(r) == "a woman, never the player" && describe(sexed("male")) == "a man only", "with who it is for");
    check(describe(bodied({"phw"})) == "only someone with a woman's build", "or the bodies it asks for");
    r = only({{1, "a", "Ann"}, {2, "b", "Bea"}, {3, "c", "Cat"}, {4, "d", "Dee"}, {5, "e", ""}});
    check(describe(r) == "Ann, Bea, Cat or 2 others only", "a long list is cut short");
    r.bodies = {"phw"};
    check(describe(r) == "Ann, Bea, Cat or 2 others only, with a woman's build", "and the body with it");
    check(trouble({}).empty() && trouble(either).empty() && trouble(bodied({"phw"})).empty(), "nothing wrong with a rule somebody can meet");
    r = bodied({"phw"});
    r.sex = "male";
    check(trouble(r) == "Nobody with that body is a man.", "one that says two things is told as it is set");
    r.bodies = {"xyz"};
    check(trouble(r).empty() && trouble(bodied({"xyz"})).empty(), "of a body not known here nothing is claimed");
    r = bodied({"phw", "ptm"});
    r.sex = "female";
    const auto giant = person("Big", "NHM_Big", 9, "male", "ptm");
    check(describe(r) == "only a woman with a woman's build or a giant's build" && may(r, giant).why == "This part is for a woman only." &&
              nobody(part(r), {giant}) == "Nobody near can take this part: it is only for a woman with a woman's build or a giant's build.", "both a sex and bodies are told, where the bodies do not say it");
    r.who = Who::player;
    check(describe(r) == "the player only, as a woman with a woman's build or a giant's build", "beside who it is for as well");
    r = bodied({"phw"});
    r.sex = "female";
    check(describe(r) == "only someone with a woman's build", "and only once, where they do");
    check(nobody(part(bodied({"xyz"})), {her}) == "Nobody near can take this part: it is only for someone with a build this version does not know.", "a body nobody here knows, in a whole sentence");

    // Named by hand, by nothing but what they are called.
    r = only({{0, "", "Lyselia"}});
    check(trouble(r) == "The rule names Lyselia, but not in a way the game can match. Many can share a name.", "a character with a shown name alone is told of as the rule is set");
    check(may(r, her).verdict == Verdict::no && may(r, her).why == "This part names Lyselia, but not in a way the game can match.", "and nobody called that is told the part is for them only");
    check(nobody(part(r), {her}) == "Nobody can take this part: it names Lyselia, but not in a way the game can match." && nobody(part(r), {}) == nobody(part(r), {her}), "nor that nobody near may, as if another could");
    check(may(r, him).why == "This part is for Lyselia only.", "somebody else is told as always");
    r.people.push_back({88, "Marius", "Marius"});
    check(!trouble(r).empty() && may(r, him).yes() && nobody(part(r), {person("Other", "Other", 5)}) == "Nobody near can take this part: it is for Lyselia or Marius only." && nobody(part(r), {her}).find("not in a way") != std::string::npos, "one of several too");
    check(may(only({{5, "NHM_Guard_1", "Guard"}}), person("Guard", "NHM_Guard_2", 6)).why == "This part is for another character called Guard.", "two who are called the same are told apart");
    check(bodyOf("character/model/1_pc/2_phw/phw_01.pab") == "phw" && bodyOf("character\\model\\1_pc\\14_ptm\\PTM_01.pab") == "ptm" && bodyOf("").empty(), "a body is known by the file it is drawn with");
}

// A later update's people, or a DLC's: a skeleton of their own, a name that may not say whose it is, ids like nobody else's.
void newPeople() {
    std::puts("Bodies nobody has heard of");
    const auto may = [](const RoleRule& r, const Person& p) { return mayTake(part(r), p); };
    const auto known = [](const char* id) { return std::count_if(bodies().begin(), bodies().end(), [&](const Body& b) { return b.id == id; }); };
    const auto& before = bodies();
    check(before.size() == 4 && !known("ppdm"), "until the game's skeletons have been read there are four");
    alsoBodies({"ppdm", "phm", "character/model/1_pc/21_pfw/pfw_01.pab", "PPDM_02.pab", "cd_m0047_00_karanda.pab", "cd", "", "phw", "cd_m0071_00_lamia.pab"});
    check(before.size() == 4 && before[0].id == "phm" && before[3].id == "harpy", "a list being gone through as they come in stays as it is");
    check(bodies().size() == 7 && bodies()[0].id == "phm" && bodies()[3].id == "harpy" && bodies()[4].id == "lamia" && bodies()[5].id == "pfw" && bodies()[6].id == "ppdm",
          "then the game's others come after those, each once, in an order that stays");
    const auto sexOf = [](const char* id) { return std::string(std::find_if(bodies().begin(), bodies().end(), [&](const Body& b) { return b.id == id; })->sex); };
    check(sexOf("ppdm") == "male" && sexOf("pfw") == "female" && sexOf("lamia").empty(), "a man's or a woman's where the name says it");
    bool agree = true;
    for (const std::string id : {"phm", "phw", "ptm", "ppdm", "ppdw", "pfw", "pxym", "p", "pm", "pabcm", "phx", "abcm", "lamia", "cd"}) agree &= bodySex(id + "_01.pab") == skeletonSex(id);
    check(agree, "as the skeleton's file has it");
    check(bodyOf("character/model/1_pc/19_ppdm/ppdm_01.pab") == "ppdm" && bodyOf("character/model/2_mon/cd_m0071_00_lamia/cd_m0071_00_lamia.pab") == "lamia" &&
              bodyOf("cd_m0001_00_Golem_Imp_Boss.pab") == "golemimpboss" && bodyOf("m0011_00_dog.pab") == "dog" && bodyOf("cd_m0006_00_landspider_queen_00_0002.pab") == "landspiderqueen" &&
              bodyOf("cd_m0071_00.pab") == "m0071" && bodyOf("cd_m0001_00_circusmachine_boss.pab").size() == 16,
          "the creatures' files, which all begin alike, by their names");

    const auto dverick = person("Dverick", "NPDM_Unique_Dverick", 9426, "", "ppdm");
    check(may(sexed("male"), dverick).yes() && may(sexed("female"), dverick).reason == Reason::sex && may(bodied({"ppdm"}), dverick).yes() && may(bodied({"phm", "ppdm"}), dverick).yes(), "a man on a skeleton of his own takes a man's part, and one for that build");
    auto a = may(bodied({"phm"}), dverick);
    check(a.reason == Reason::body && a.why == "This part is only for someone with a man's build." && may(bodied({"ppdm"}), man()).why == "This part is only for someone with the build ppdm.", "and one for another build is not his, nor his another's");
    check(describe(bodied({"ppdm", "phw"})) == "only someone with the build ppdm or a woman's build" && trouble(bodied({"ppdm"})).empty(), "in words");
    auto two = bodied({"ppdm"});
    two.sex = "female";
    check(trouble(two) == "Nobody with that body is a woman.", "what cannot be is told of it too");
    two = bodied({"lamia"});
    two.sex = "male";
    check(trouble(two).empty(), "but not where its name says nothing");

    // Nothing says whether they are a man or a woman, however long they are looked at. The player may.
    auto lamia = person("Nysa", "Mon_Lamia_70001", 70001, "", "lamia");
    a = may(sexed("female"), lamia);
    check(a.verdict == Verdict::notYet && a.reason == Reason::sexUnknown && a.why == "F.A.P.S can't tell whether Nysa is a man or a woman. Choose them from the list, then set Plays in their Body panel.", "a body that does not say whose it is has a sentence of its own");
    check(may({}, lamia).yes() && may(bodied({"lamia"}), lamia).yes() && fits(authors(packOf({sexed("female")})), {lamia}) && nobody(part(sexed("female")), {lamia}).empty(), "and only a rule that asks for a man or a woman minds");
    two.bodies = {"phm"};
    check(may(two, lamia).reason == Reason::body, "a build that is not theirs is a plain no");
    auto pack = packOf({sexed("female")});
    std::vector<int> cast{-1};
    std::vector<bool> fixed{false};
    fill(pack, authors(pack), {lamia}, cast, fixed);
    check(cast[0] == -1, "nobody is put there on a guess");
    cast = {0}, fixed = {true};
    fill(pack, authors(pack), {lamia}, cast, fixed);
    check(cast[0] == 0 && fixed[0], "chosen by hand they keep the part");
    lamia.sex = "female";
    check(may(sexed("female"), lamia).yes() && may(sexed("male"), lamia).verdict == Verdict::no, "once the player has said it, it is known");

    // Not the bodies' list but who they are keeps children out, on whatever skeleton.
    auto small = person("Small one", "NPDM_Child_1", 9, "male", "ppdm");
    auto measured = person("Small one", "NPDM_Citizen_1", 9, "male", "ppdm", Grown::no);
    check(may(bodied({"ppdm"}), small).reason == Reason::child && may(bodied({"ppdm"}), measured).reason == Reason::child && may(bodied({"xyz"}), small).reason == Reason::child, "a child on one of them is refused as any other");

    // A pack or a rule of the player's that names a body this game has not: kept to the letter, and in the list to be taken off.
    auto dlc = bodied({"zzz", "ppdm"});
    dlc.sex = "male";
    pack = packOf({dlc, bodied({"zzz"})});
    const auto text = packText(pack);
    Pack back;
    std::string error, why;
    check(text.find("\"zzz\", \"ppdm\"") != std::string::npos && readPackText(text, back, error) && packText(back) == text, "a body this game has not stays in the pack as it is written");
    check(bodiesFor(pack.roles[1].rule).size() == 8 && bodiesFor(pack.roles[1].rule).back() == "zzz" && bodiesFor({}).size() == 7 && buildOf("zzz") == "a build this version does not know", "the list has it for that rule alone");
    auto wider = pack.roles[1].rule;
    wider.bodies.push_back("phw");
    shelf::Shelf shelf;
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, wider, why) == Kept::onShelf && why.empty() && here(pack, shelf, From::elsewhere)[1].rule.bodies == std::vector<std::string>{"zzz", "phw"} && packText(pack) == text, "another beside it, on the player's side");
    check(setRule(pack, pack.id, shelf, From::player, 1, wider, why) == Kept::inPack && pack.roles[1].rule.bodies == std::vector<std::string>{"zzz", "phw"}, "or in the pack");
    check(may(bodied({"zzz"}), dverick).why == "This part is only for someone with a build this version does not know." && may(bodied({"zzz"}), person("Somebody", "Somebody", 5, "", "zzz")).yes(), "nobody has the part but somebody with that very body");

    // The character the player plays, when a later update brings one: never by the face they were given.
    {
        static Census census;
        census.people = {};
        auto& faced = census.people["nhw_freya"];
        faced.child = faced.face = true;
        census.people["nhw_lily"].child = true;
        liveCensus = &census;
        auto hero = person("Freya", "NHW_Freya", 7, "female", "phw", Grown::unknown);
        check(may({}, hero).reason == Reason::child, "somebody with a child's head is a child");
        hero.player = true;
        check(may({}, hero).yes(), "but not whom the player plays, whatever their face");
        hero.id = "NHW_Lily";
        check(may({}, hero).reason == Reason::child, "a child they play is one");
        hero.id = "NHM_Child_1";
        check(may({}, hero).reason == Reason::child, "by the id too");
        liveCensus = nullptr;
    }

    // Whose parts an id says.
    bool men = true, women = true, neither = true;
    for (const char* id : {"NHM_Smith", "NDM_Citizen_5421", "NDEM_1", "NGM_Treasure_Keeper_Fist_1", "NOM_1", "NTM_1", "NIM_1", "NLM_1", "NPDM_Citizen_9427", "PHM_1", "NXYZM_1"}) men &= idSex(id) == "male";
    for (const char* id : {"NHW_Baker", "NDW_Citizen_5521", "NGW_1", "NOW_1", "NLW_1", "PPDW_1"}) women &= idSex(id) == "female";
    for (const char* id : {"", "Kliff", "NHM", "New_Woman", "Now_1", "NM_1", "NPC_1", "Mon_Harpy_58201", "MOM_1", "_NHM_1", "N7M_1", "Nairah"}) neither &= idSex(id).empty();
    check(men && women && neither, "an id says it in its first word, whichever people's");

    // Read on one thread while windows are drawn on another.
    std::atomic<bool> on{true};
    bool whole = true;
    std::thread reading([&] {
        for (int i = 0; i < 2000; ++i) alsoBodies(i % 2 ? std::vector<std::string>{"ppdm", "pfw"} : std::vector<std::string>{"ppdm"});
        on = false;
    });
    while (on) {
        const auto& now = bodies();
        whole &= (now.size() == 5 || now.size() == 6 || now.size() == 7) && now[0].id == "phm" && std::string(now[3].label) == "a harpy's build" && buildOf("ppdm") == "the build ppdm";
    }
    reading.join();
    check(whole, "the list is whole at every moment, whoever changes it");
    alsoBodies({});
    check(bodies().size() == 4, "and it is what the game has, not what it ever had");
}

void casting() {
    std::puts("Casting");
    // With no rule set it is the casting there was: many casts at random, of every size.
    std::mt19937 random(20261223);
    const auto pick = [&](int below) { return static_cast<int>(random() % static_cast<unsigned>(below)); };
    int cases = 0, same = 0;
    for (; cases < 20000; ++cases) {
        auto pack = packOf({});
        const int roles = 1 + pick(8), near_ = pick(12);
        const char* const sexes[]{"", "male", "female"};
        for (int r = 0; r < roles; ++r) {
            Role role;
            role.name = "Role " + std::to_string(r + 1);
            role.sex = sexes[pick(3)];
            pack.roles.push_back(role);
        }
        std::vector<Person> people;
        std::vector<Candidate> candidates;
        for (int i = 0; i < near_; ++i) {
            auto p = person("x", ("P" + std::to_string(i)).c_str(), static_cast<std::uint32_t>(i + 2), sexes[pick(3)]);
            p.player = i == 0;
            p.offered = i == 0 || pick(5) != 0;
            people.push_back(p);
            candidates.push_back({p.sex, p.offered});
        }
        std::vector<int> cast(static_cast<std::size_t>(roles), -1);
        std::vector<bool> fixed(static_cast<std::size_t>(roles), false);
        for (int i = 0; i < near_; ++i)
            if (const auto r = static_cast<std::size_t>(pick(roles)); pick(4) == 0 && cast[r] < 0) {
                cast[r] = i;
                fixed[r] = pick(2) == 0;
            }
        auto now = cast;
        fillParts(pack, candidates, cast, fixed);
        fill(pack, authors(pack), people, now, fixed);
        same += now == cast;
    }
    check(same == cases, "with no rules, 20,000 casts at random are filled just as before");

    std::vector<bool> stillFixed;
    const auto cast = [&](const Pack& pack, const std::vector<Person>& people, std::vector<int> start = {}, std::vector<bool> fixed = {}) {
        start.resize(pack.roles.size(), -1);
        fixed.resize(pack.roles.size(), false);
        fill(pack, authors(pack), people, start, fixed);
        stillFixed = fixed;
        return start;
    };
    using Cast = std::vector<int>;
    const std::vector<Person> three{kliff(), woman(), man()};
    check(cast(packOf({rule(Who::notPlayer), {}}), three) == Cast{1, 0} || cast(packOf({rule(Who::notPlayer), {}}), three) == Cast{2, 0}, "never the player: they take the other part");
    check(cast(packOf({{}, rule(Who::player)}), three)[1] == 0, "the player only: they do");
    check(cast(packOf({only({{88, "Marius", ""}}), {}, {}}), three)[0] == 2, "a named character gets their part");
    check(cast(packOf({sexed("female"), sexed("female")}), three) == Cast{1, -1}, "a part nobody near may take stays open");
    check(cast(packOf({{}, sexed("male")}), {kliff(), woman()}) == Cast{1, 0}, "someone moves over so both parts are filled");
    check(cast(packOf({sexed("male"), only({{1, "Kliff", ""}}), {}}), three) == Cast{2, 0, 1}, "and so do several");
    auto far = man("Far", 99);
    far.offered = false;
    check(cast(packOf({{}, sexed("male")}), {woman(), far}) == Cast{0, -1}, "nobody is cast from further off unasked");
    check(cast(packOf({sexed("female"), {}}), three, {2, -1})[0] == 1, "someone in a part they may not take is taken out of it");
    check(cast(packOf({sexed("female"), {}}), three, {2, -1}, {true, false})[0] == 1 && !stillFixed[0], "even put there by hand, and then the caller is told they were not kept");
    check(cast(packOf({{}, sexed("female")}), three, {2, 0}, {true, true}) == Cast{2, 1} && stillFixed[0] && !stillFixed[1], "and only they");
    auto unseen = person("Somebody", "NHM_Somebody", 5, "", "", Grown::unknown);
    check(cast(packOf({sexed("female")}), {unseen}) == Cast{-1} && cast(packOf({sexed("female")}), {unseen}, {0}, {true}) == Cast{0}, "while nothing can be said they are not put in, and one put in by hand stays");
    check(cast(packOf({{}, {}}), three, {9, -1}).size() == 2, "a place that is nobody's does no harm");

    // Every rule kept, nobody twice, whatever is asked: many at random.
    bool kept = true, once = true, full = true;
    for (int i = 0; i < 20000; ++i) {
        std::vector<RoleRule> rules;
        for (int n = 1 + pick(5); n > 0; --n) {
            RoleRule r;
            switch (pick(7)) {
            case 0: r = rule(Who::player); break;
            case 1: r = rule(Who::notPlayer); break;
            case 2: r = sexed(pick(2) ? "male" : "female"); break;
            case 3: r = only({{static_cast<std::uint32_t>(2 + pick(6)), "", ""}}); break;
            case 4: r = bodied({pick(2) ? "phm" : "phw"}); break;
            }
            rules.push_back(r);
        }
        auto pack = packOf(rules);
        const char* const sexes[]{"", "male", "female"};
        for (auto& role : pack.roles) role.sex = sexes[pick(3)];
        std::vector<Person> people{pick(2) ? kliff() : person("Damiane", "Damiane", 4, "female", "phw", Grown::unknown)};
        people[0].player = true;
        for (int n = pick(6); n > 0; --n) {
            const auto key = static_cast<std::uint32_t>(people.size() + 1);
            const auto id = "P" + std::to_string(key);
            auto p = pick(2) ? man(id.c_str(), key) : woman(id.c_str(), key);
            if (pick(6) == 0) p.id = "NHM_Child_" + std::to_string(key);
            if (pick(6) == 0) p.grown = Grown::no;
            people.push_back(p);
        }
        const auto result = cast(pack, people);
        const auto parts = authors(pack);
        std::set<int> seen;
        std::size_t filled = 0;
        for (std::size_t r = 0; r < result.size(); ++r) {
            if (result[r] < 0) continue;
            ++filled;
            once &= seen.insert(result[r]).second;
            kept &= mayTake(parts[r], people[static_cast<std::size_t>(result[r])]).yes();
        }
        // No other cast would fill more parts: tried one by one.
        std::size_t best = 0;
        std::vector<bool> used(people.size(), false);
        const std::function<void(std::size_t, std::size_t)> tryAll = [&](std::size_t r, std::size_t have) {
            best = (std::max)(best, have);
            if (r == parts.size() || have + parts.size() - r <= best) return;
            for (std::size_t p = 0; p < people.size(); ++p)
                if (!used[p] && mayTake(parts[r], people[p]).yes()) {
                    used[p] = true;
                    tryAll(r + 1, have + 1);
                    used[p] = false;
                }
            tryAll(r + 1, have);
        };
        tryAll(0, 0);
        full &= filled == best;
    }
    check(kept, "20,000 casts under rules at random: every rule kept");
    check(once, "nobody in two parts");
    check(full, "and no other cast would fill more of them");

    auto damiane = person("Damiane", "Damiane", 4, "female", "phw", Grown::unknown);
    damiane.player = true;
    check(cast(prefer(packOf({rule(Who::notPlayer), {}}), {"female", "male"}), {damiane, man()}) == Cast{1, 0}, "two do not change places for their parts' sake when one may not take the other's");

    // A rule that lets in men and women alike leaves it to the parts whose they are.
    const std::vector<Person> pair{kliff(), woman()};
    const auto anyBuild = bodied({"phm", "phw"}), both = anyOf(pair);
    const auto hers = [&](const RoleRule& a, const RoleRule& b) { return prefer(packOf({a, b}), {"female", "male"}); };
    check(cast(hers({}, {}), pair) == Cast{1, 0} && cast(hers(anyBuild, anyBuild), pair) == Cast{1, 0}, "a rule on bodies for both parts leaves her hers and him his");
    check(cast(hers(both, both), pair) == Cast{1, 0} && cast(hers(anyBuild, both), pair) == Cast{1, 0}, "and so does a list with both of them on it");
    check(!fits(authors(hers(anyBuild, anyBuild)), {kliff(), man()}) && !fits(authors(hers(anyOf(three), anyOf(three))), {kliff(), man()}) && fits(authors(hers(anyBuild, both)), pair), "two men near do not fit a man's and a woman's part for it");
    check(cast(prefer(packOf({anyOf(three), {}}), {"female", "male"}), {kliff(), man(), woman()}) == Cast{2, 0}, "of several named, the nearest gives way to the one it was made for");
    check(mayTake(part(both, "female"), kliff()).suits == 0 && mayTake(part(both, "female"), woman()).suits == 3 && mayTake(part(both), kliff()).suits == 3, "how well it suits each of them says so");
    check(mayTake(part(only({{1, "Kliff", ""}}), "female"), kliff()).suits == 3 && fits(authors(prefer(packOf({only({{1, "Kliff", ""}})}), {"female"})), pair), "the only one named is who it was made for, whatever it says besides");
    check(mayTake(part(bodied({"phm", "ptm"}), "female"), kliff()).suits == 2 && mayTake(part(sexed("male"), "female"), kliff()).suits == 2, "and so is whoever a rule leaves that only lets in men");
    bool alike = true;
    for (int i = 0; i < 20000; ++i) {
        // Bodies everybody near has: the cast, and whether they fit, are what they are with no rule at all.
        const char* const sexes[]{"", "male", "female"};
        auto plain = packOf(std::vector<RoleRule>(static_cast<std::size_t>(1 + pick(5))));
        for (auto& role : plain.roles) role.sex = sexes[pick(3)];
        auto ruled = plain;
        for (auto& role : ruled.roles)
            if (pick(2)) role.rule = bodied({"phm", "phw", "ptm"});
        std::vector<Person> people{kliff()};
        for (int n = pick(6); n > 0; --n) {
            const auto key = static_cast<std::uint32_t>(people.size() + 1);
            const auto id = "P" + std::to_string(key);
            people.push_back(pick(2) ? man(id.c_str(), key) : woman(id.c_str(), key));
            people.back().offered = pick(5) != 0;
        }
        alike &= cast(ruled, people) == cast(plain, people) && fits(authors(ruled), people) == fits(authors(plain), people);
    }
    check(alike, "20,000 at random: a rule everybody near meets changes nobody's part");

    std::puts("Who is near");
    check(fits(authors(packOf({sexed("female"), {}})), three) && !fits(authors(packOf({sexed("female"), sexed("female")})), three), "whether everybody near could fill every part at once");
    check(!fits(authors(packOf({{}, {}, {}, {}})), three) && !fits({}, three), "not with too few");
    auto pack = packOf({{}, {}});
    pack.roles[0].sex = pack.roles[1].sex = "female";
    check(!fits(authors(pack), three), "nor where someone would play a part made for the other sex");
    check(fits(authors(packOf({sexed("female")})), {unseen}), "someone not seen yet may still do");
    check(nobody(part(only({{5, "Vell", "Vell"}})), three) == "Nobody near can take this part: it is for Vell only.", "why a part stays open");
    check(nobody(part(rule(Who::notPlayer)), {kliff()}) == "Nobody near can take this part: it is for anyone but the player.", "in words for each rule");
    check(nobody(part(sexed("female")), three).empty() && nobody(part({}), {}) == "Nobody near can be cast.", "and nothing where somebody may");
}

void whose() {
    std::puts("Whose pack it is");
    shelf::Shelf shelf;
    const auto from = [&](const char* author, std::vector<std::string> signs = {}) { return fromOf(author, "p", shelf, signs); };
    check(from("") == From::unknown && from("  ") == From::unknown, "one nobody signed may be anybody's: importing and New pack leave the name out, and so do many who share theirs");
    check(from("", {"TASx69"}) == From::unknown && !noteFrom(shelf, "p", From::unknown) && shelf.packs.empty(), "and that is nothing to note");
    check(from("Somebody") == From::elsewhere, "one signed by another is theirs");
    check(from("tasx69", {"TASx69"}) == From::player, "one signed as the player signs their own is the player's");
    check(noteFrom(shelf, "p", From::elsewhere) && from("") == From::elsewhere && !noteFrom(shelf, "p", From::elsewhere), "what was noted as it arrived comes before all that");
    check(noteFrom(shelf, "p", From::player) && from("Somebody") == From::player, "and can be put right");
    check(!noteFrom(shelf, "p", From::elsewhere) && from("Somebody") == From::player, "the player's own stays theirs when its export is installed over it");
    check(forgetFrom(shelf, "p") && from("Somebody") == From::elsewhere && from("") == From::unknown && !forgetFrom(shelf, "p"), "one said to be theirs by mistake can be given back");
    noteFrom(shelf, "p", From::player);
    From was{};
    check(noted(shelf, "p", was) && was == From::player && !noted(shelf, "q", was), "whether anything was noted is known");

    std::puts("The player's own rules");
    std::string why;
    auto locked = only({{77, "Lyselia", "Lyselia"}});
    locked.locked = true;
    auto pack = packOf({locked, sexed("male"), {}});
    const auto before = packText(pack);
    shelf = {};
    check(setRule(pack, pack.id, shelf, From::elsewhere, 0, {}, why) == Kept::refused && why == "The pack's author has locked who may take this part.", "a part its author locked is theirs to say");
    check(shelf.packs.empty() && here(pack, shelf, From::elsewhere)[0].bound, "nothing is kept of the try, and the part says it is locked");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, rule(Who::notPlayer), why) == Kept::onShelf && why.empty(), "one they did not lock can be changed");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 2, sexed("female"), why) == Kept::onShelf, "and one they set nothing on");
    check(packText(pack) == before, "but the pack is left as it is");
    auto parts = here(pack, shelf, From::elsewhere);
    check(parts[1].rule.who == Who::notPlayer && parts[1].rule.sex.empty() && parts[1].changed && !parts[0].changed && parts[2].rule.sex == "female" && parts[2].sex == "female", "and the player's own stand in place of the author's");
    shelf::Shelf back;
    shelf::read(shelf::write(shelf), back);
    check(here(pack, back, From::elsewhere)[1].rule.who == Who::notPlayer, "kept in Library.json");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, {}, why) == Kept::onShelf && !here(pack, shelf, From::elsewhere)[1].rule.asks() && here(pack, shelf, From::elsewhere)[1].changed, "a rule can be taken off for oneself too");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, sexed("male"), why) == Kept::onShelf && !here(pack, shelf, From::elsewhere)[1].changed, "set back to the author's by hand, it is no change");
    check(resetRule(pack, pack.id, shelf, 2) && !resetRule(pack, pack.id, shelf, 2) && shelf.packs.empty(), "or by asking for it");
    setRule(pack, pack.id, shelf, From::elsewhere, 1, rule(Who::player), why);
    auto later = pack;
    later.roles.insert(later.roles.begin(), Role{});
    later.roles[0].name = "New";
    check(here(later, shelf, From::elsewhere)[2].rule.who == Who::player && !here(later, shelf, From::elsewhere)[1].changed, "it stays with its part when the pack's next version moves it");
    later = pack;
    later.roles[1].rule.locked = true;
    check(here(later, shelf, From::elsewhere)[1].rule.sex == "male" && here(later, shelf, From::elsewhere)[1].bound, "and gives way when that version locks it");
    later.roles.resize(1);
    check(here(later, shelf, From::elsewhere).size() == 1 && !here(later, shelf, From::elsewhere)[0].changed, "or has it no more");
    {
        // The rule is on the second of three parts. That part gone, the third has its place, and not its rule.
        later = pack;
        later.roles.erase(later.roles.begin() + 1);
        const auto fewer = here(later, shelf, From::elsewhere);
        check(fewer.size() == 2 && !fewer[0].changed && !fewer[1].changed, "nor does it pass to the part that comes in its place");
        later = pack;
        later.roles[1].name = "Called something else";
        check(here(later, shelf, From::elsewhere)[1].rule.who == Who::player, "a part only given another name keeps it");
        later.roles.push_back(Role{});
        check(!here(later, shelf, From::elsewhere)[1].changed, "but not when parts have come or gone as well: it may be any of them");
        // A rule kept without how many parts there were (nothing says so) goes by its place, as it did.
        auto old = shelf;
        shelf::setList(old, pack.id, "cast.rules", {"{\"role\": 1, \"part\": \"Long gone\", \"rule\": {\"who\": \"player\"}}"});
        check(here(later, old, From::elsewhere)[1].rule.who == Who::player, "and one that does not say how many there were goes by its place");
    }

    shelf = {};
    check(setRule(pack, pack.id, shelf, From::player, 0, sexed("female"), why) == Kept::inPack && pack.roles[0].rule.sex == "female" && shelf.packs.empty(), "in the player's own pack a rule goes into the pack, locked before or not");
    check(roleSex(pack, 0) == "female" && here(pack, shelf, From::player)[0].sex == "female", "and says whose part it is");
    check(setRule(pack, pack.id, shelf, From::player, 2, bodied({"phm", "ptm"}), why) == Kept::inPack && roleSex(pack, 2) == "male", "which bodies do as well");
    check(!here(pack, shelf, From::player)[0].bound, "and their own lock does not bind them");
    check(setRule(pack, pack.id, shelf, From::player, 0, rule(Who::named), why) == Kept::inPack && !pack.roles[0].rule.asks(), "a list with nobody in it is no rule");
    check(setRule(pack, pack.id, shelf, From::player, 1, rule(Who::notPlayer), why) == Kept::inPack && pack.roles[1].sex.empty() && here(pack, shelf, From::player)[1].sex.empty(), "a rule that says nothing of it leaves whose part it is alone");
    check(setRule(pack, pack.id, shelf, From::player, 9, {}, why) == Kept::refused && why == "The pack has no such part.", "a part it has not is refused");
    auto never = bodied({"phw"});
    never.sex = "male";
    check(setRule(pack, pack.id, shelf, From::player, 0, never, why) == Kept::refused && !pack.roles[0].rule.asks(), "and so is a rule nobody can meet");
    for (const char* own : {"", "male", "female"}) {
        pack = prefer(packOf({{}, rule(Who::notPlayer)}), {own, "female"});
        const auto text = packText(pack);
        bool same = true;
        for (const auto& tried : {sexed("female"), sexed("male"), bodied({"phw"}), bodied({"phm", "phw"}), only({{77, "Lyselia", "Lyselia"}}), rule(Who::player)}) {
            setRule(pack, pack.id, shelf, From::player, 0, tried, why);
            same &= packText(pack) != text;
            setRule(pack, pack.id, shelf, From::player, 0, {}, why);
            same &= packText(pack) == text;
        }
        check(same, "a rule tried and taken off again leaves the pack as it was");
    }

    std::puts("A pack that may be anybody's");
    pack = packOf({sexed("male"), {}, locked});
    const auto theirs = packText(pack);
    shelf = {};
    check(setRule(pack, pack.id, shelf, From::unknown, 0, rule(Who::notPlayer), why) == Kept::onShelf && setRule(pack, pack.id, shelf, From::unknown, 1, sexed("female"), why) == Kept::onShelf, "its rules can be changed");
    check(packText(pack) == theirs, "but nothing is written into it");
    parts = here(pack, shelf, From::unknown);
    check(parts[0].rule.who == Who::notPlayer && parts[1].rule.sex == "female" && parts[1].changed, "and the change holds for the player all the same");
    why.clear();
    check(parts[2].bound && setRule(pack, pack.id, shelf, From::unknown, 2, {}, why) == Kept::refused && why == "The pack's author has locked who may take this part. If the pack is your own, say so first.", "a lock binds, and how to be free of it is told");
    noteFrom(shelf, pack.id, From::player);
    const auto mine = fromOf("", pack.id, shelf);
    parts = here(pack, shelf, mine);
    for (std::size_t r = 0; r < parts.size(); ++r)
        if (parts[r].changed) setRule(pack, pack.id, shelf, mine, r, parts[r].rule, why);
    check(mine == From::player && !parts[2].bound && pack.roles[0].rule.who == Who::notPlayer && pack.roles[1].rule.sex == "female" && !shelf::has(shelf, pack.id, "cast.rules"), "once it is said to be the player's, the rules can go into it");

    std::puts("What this version cannot read");
    pack = packOf({{}, {}, {}});
    shelf = {};
    const std::vector<std::string> rows{"{\"role\":0,\"part\":\"Role 1\",\"rule\":{\"who\":\"partnerOf\",\"of\":1}}", "a line of a later version", "{\"role\":1,\"part\":\"Role 2\",\"rule\":{\"sex\":\"male\"},\"since\":5}"};
    shelf::setList(shelf, pack.id, "cast.rules", rows);
    const auto kept = [&] {
        std::vector<std::string> list;
        shelf::list(shelf, pack.id, "cast.rules", list);
        return list;
    };
    check(!here(pack, shelf, From::elsewhere)[0].changed && here(pack, shelf, From::elsewhere)[1].rule.sex == "male", "a rule of a later version leaves the author's standing, and does not open the part to anybody");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 2, sexed("female"), why) == Kept::onShelf && kept().size() == 4 && std::equal(rows.begin(), rows.end(), kept().begin()), "another part's rule leaves every other line as it was written");
    check(resetRule(pack, pack.id, shelf, 2) && kept() == rows, "and taking it back too");
    check(setRule(pack, pack.id, shelf, From::elsewhere, 0, sexed("female"), why) == Kept::onShelf && kept().size() == 3 && kept()[0] == rows[1] && here(pack, shelf, From::elsewhere)[0].rule.sex == "female", "only the player's own change of that part takes its place");
    shelf::setList(shelf, pack.id, "cast.rules", {"{\"role\":1,\"part\":\"Role 2\",\"rule\":{\"sex\":\"male\",\"locked\":true}}"});
    check(here(pack, shelf, From::elsewhere)[1].changed && !here(pack, shelf, From::elsewhere)[1].bound && !here(pack, shelf, From::elsewhere)[1].rule.locked, "a lock on the player's own side is none");
    shelf::setList(shelf, pack.id, "cast.rules", {rows[2], rows[2]});
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, sexed("female"), why) == Kept::onShelf && here(pack, shelf, From::elsewhere)[1].rule.sex == "female", "one that is there twice does not outlive the change");
    const std::string odd = "{\"format\":1,\"packs\":{\"a pack\":{\"cast.rules\":[\"{\\\"role\\\":0,\\\"part\\\":\\\"Role 1\\\",\\\"rule\\\":{\\\"sex\\\":\\\"female\\\"}}\",{\"v\":2}]}}}";
    shelf::read(odd, shelf);
    const auto asItWas = shelf::write(shelf);
    why.clear();
    check(setRule(pack, pack.id, shelf, From::elsewhere, 1, sexed("male"), why) == Kept::refused && why == tags::leftAlone && !resetRule(pack, pack.id, shelf, 0) && shelf::write(shelf) == asItWas, "a list that is none is not written over, and why is told");
    check(setRule(pack, pack.id, shelf, From::player, 1, sexed("male"), why) == Kept::inPack && shelf::write(shelf) == asItWas, "which does not keep a rule out of the player's own pack");
}

void saved() {
    std::puts("Saved casts");
    using State = Loaded::Seat::State;
    shelf::Shelf shelf;
    const std::vector<Person> people{kliff(), woman(), man()};
    auto pack = packOf({{}, {}, {}});
    auto parts = authors(pack);
    check(save(shelf, "p", savedFrom("  Movie night ", parts, people, {2, -1, 0})) && save(shelf, "p", savedFrom("Another", parts, people, {0, 1, 2})), "a cast is kept by a name");
    shelf::Shelf back;
    shelf::read(shelf::write(shelf), back);
    auto casts = savedOf(back, "p");
    check(casts.size() == 2 && casts[0].name == "Movie night" && casts[1].name == "Another", "kept in Library.json, in the order they were made");
    auto got = load(casts[0], parts, people);
    check(got.cast == std::vector<int>{2, -1, 0} && got.whole && got.seats[0].state == State::filled && got.seats[0].who == "Marius" && got.seats[1].state == State::open, "and everyone is in their part again");
    check(save(shelf, "p", savedFrom("MOVIE NIGHT", parts, people, {1, -1, -1})) && savedOf(shelf, "p").size() == 2 && savedOf(shelf, "p")[0].seats[0].person.id == "Lyselia", "the same name again takes its place");
    check(forget(shelf, "p", "another") && !forget(shelf, "p", "another") && savedOf(shelf, "p").size() == 1, "and one can be let go");
    check(!save(shelf, "p", savedFrom("  ", parts, people, {0, 1, 2})) && !save(shelf, "", savedFrom("x", parts, people, {0, 1, 2})), "one without a name is not kept");
    check(savedOf(shelf, "q").empty(), "nor is it another pack's");

    const auto cast = savedFrom("x", parts, people, {2, 1, 0});
    got = load(cast, parts, {kliff(), man()});
    check(got.cast == std::vector<int>{1, -1, 0} && !got.whole && got.seats[1].state == State::absent && got.seats[1].why == "Lyselia is not near.", "someone who is not near is told, and their part left open");
    got = load(cast, parts, {man(), woman("Someone", 5), kliff(), woman()});
    check(got.cast == std::vector<int>{0, 3, 2}, "people are found by who they are, wherever they are in the list");
    auto guards = std::vector<Person>{person("Guard", "NHM_Guard", 50, "male", "phm"), person("Guard", "NHM_Guard", 50, "male", "phm")};
    const auto twice = savedFrom("x", parts, guards, {0, 1, -1});
    check(load(twice, parts, guards).cast == std::vector<int>{0, 1, -1}, "two of one character are two people, the nearest first");
    got = load(twice, parts, {guards[0]});
    check(got.cast == std::vector<int>{0, -1, -1} && got.seats[1].why == "Guard has another part in this cast.", "and one of them cannot take both parts");
    // Two who are called the same, in parts that are called the same: whom each part is for is not to be had from their names.
    const std::vector<Person> pair{person("Guard", "NHM_Guard_A", 30, "male", "phm"), person("Guard", "NHM_Guard_B", 40, "male", "phm")};
    auto dancers = authors(pack);
    for (auto& part : dancers) part.name = "Dancer";
    got = load(savedFrom("x", dancers, pair, {-1, 0, 1}), dancers, {});
    check(got.seats[0].person.key == 0 && got.seats[1].person.key == 30 && got.seats[2].person.key == 40 && got.seats[2].person.id == "NHM_Guard_B" && got.seats[1].who == got.seats[2].who,
          "whoever is not near is told apart from another of their name");
    got = load(cast, parts, {kliff(), man()});
    check(got.seats[1].person.id == woman().id && got.seats[1].person.key == woman().key && !got.seats[2].person.key, "and only somebody who is a person of their own, not whoever is played");
    const auto lyselia = named(woman());
    auto stranger = person("Bandit", "NHM_Bandit", lyselia.key, "male", "phm");
    auto renumbered = woman();
    renumbered.key += 1000;
    check(isThem(lyselia, woman()) && isThem(lyselia, renumbered) && !isThem(lyselia, stranger), "somebody else with a character's old number is not them; they are, with a new one");
    stranger.id.clear();
    check(isThem(lyselia, stranger) && !isThem({}, stranger), "the number is all there is to go by where the game has no name for them");
    parts[1].rule = sexed("male");
    got = load(cast, parts, people);
    check(got.cast[1] == -1 && got.seats[1].state == State::refused && got.seats[1].why == "This part is for a man only.", "a rule set since is kept, and told");
    auto unseen = people;
    unseen[1].sex = unseen[1].body = "";
    got = load(cast, parts, unseen);
    check(got.seats[1].state == State::waiting && got.seats[1].why == "Their body has not been seen yet.", "one that cannot be answered yet says so");
    parts = authors(pack);
    std::swap(parts[0], parts[2]);
    check(load(cast, parts, people).cast == std::vector<int>{0, 1, 2}, "parts are found by their names when a pack's next version moves them");
    parts = authors(pack);
    parts[2].name = "Watcher";
    check(load(cast, parts, people).cast == std::vector<int>{2, 1, 0}, "or by their place when it renames one");
    parts.resize(2);
    got = load(cast, parts, people);
    check(got.cast == std::vector<int>{2, 1} && got.seats.size() == 3 && got.seats[2].state == State::gone && got.seats[2].why == "The pack has no part \"Role 3\" any more.", "and a part it has no more is told");
    auto playing = person("Lyselia", "Lyselia", 77, "female", "phw");
    playing.player = true;
    parts = authors(pack);
    got = load(cast, parts, {playing, man()});
    check(got.cast == std::vector<int>{1, -1, 0} && got.seats[1].why == "Lyselia has another part in this cast.", "the player keeps the player's part, whoever they are playing now");

    shelf::setList(shelf, "odd", "cast.saved", {"not json", "{}", "{\"name\": \"a\"}", "{\"name\": \"b\", \"seats\": [3, {\"role\": -4, \"who\": \"person\"}, {\"role\": 1e9, \"who\": \"player\"}]}"});
    casts = savedOf(shelf, "odd");
    check(casts.size() == 1 && load(casts[0], authors(pack), people).cast.size() == 3, "one edited by hand is read as far as it makes sense");
    for (int i = 0; i < 80; ++i) save(shelf, "many", savedFrom("Cast " + std::to_string(i), authors(pack), people, {0, 1, 2}));
    check(savedOf(shelf, "many").size() == 64, "64 for a pack at most");
    std::string why;
    check(!save(shelf, "many", savedFrom("One more", authors(pack), people, {0, 1, 2}), &why) && why == "A pack has room for 64 saved casts." && save(shelf, "many", savedFrom("Cast 3", authors(pack), people, {2, 1, 0})), "one too many is told, not taken for kept; one of them can still be changed");
    check(!save(shelf, "many", savedFrom(" ", authors(pack), people, {}), &why) && why == "A cast needs a name.", "and so is one without a name");

    std::vector<std::string> rows{"a line of a later version", "{\"name\":\"Later\",\"seats\":{\"v\":2}}"};
    for (int i = 0; i < 70; ++i) rows.push_back("{\"name\":\"Cast " + std::to_string(i) + "\",\"seats\":[],\"since\":5}");
    shelf::setList(shelf, "more", "cast.saved", rows);
    shelf::setList(shelf, "room", "cast.saved", {rows.begin(), rows.begin() + 65});
    check(save(shelf, "room", savedFrom("The 64th", authors(pack), people, {0, 1, 2})) && !save(shelf, "room", savedFrom("The 65th", authors(pack), people, {0, 1, 2})), "what cannot be read takes no room");
    check(savedOf(shelf, "more").size() == 70 && save(shelf, "more", savedFrom("Cast 3", authors(pack), people, {0, 1, 2})), "more than that, kept by another version, are all there");
    std::vector<std::string> after;
    shelf::list(shelf, "more", "cast.saved", after);
    int changed = 0;
    for (std::size_t i = 0; i < rows.size() && i < after.size(); ++i) changed += rows[i] != after[i];
    check(after.size() == 72 && changed == 1 && after[5] != rows[5], "and saving one of them changes its line alone");
    check(forget(shelf, "more", "cast 3") && shelf::list(shelf, "more", "cast.saved", after) && after.size() == 71 && after[0] == rows[0] && after[1] == rows[1], "as letting go of one does");
    shelf::read("{\"format\":1,\"packs\":{\"p\":{\"cast.saved\":[{\"name\":\"later\"},\"{\\\"name\\\":\\\"Movie\\\",\\\"seats\\\":[]}\"]}}}", shelf);
    const auto asItWas = shelf::write(shelf);
    check(!save(shelf, "p", savedFrom("Mine", authors(pack), people, {0, 1, 2}), &why) && why == tags::leftAlone && !forget(shelf, "p", "Movie") && shelf::write(shelf) == asItWas, "a list that is none is not written over");

    // Another name for one of them.
    shelf = {};
    for (const auto* name : {"One", "Two", "Three"}) save(shelf, "p", savedFrom(name, authors(pack), people, {0, 1, 2}));
    const auto names = [&](const std::string& key) {
        std::string out;
        for (const auto& c : savedOf(shelf, key)) out += (out.empty() ? "" : ", ") + c.name;
        return out;
    };
    check(rename(shelf, "p", "two", "  Second \"best\" ", &why) && names("p") == "One, Second \"best\", Three" && savedOf(shelf, "p")[1].seats[1].person.id == "Lyselia", "another name for one, in its place and with everyone in it");
    check(rename(shelf, "p", "One", "ONE") && names("p") == "ONE, Second \"best\", Three" && rename(shelf, "p", "ONE", "ONE"), "or the same one with other capitals");
    check(!rename(shelf, "p", "ONE", "three", &why) && why == "There is a saved cast called \"three\" already.", "not one that another has");
    check(!rename(shelf, "p", "ONE", " , ", &why) && why == "A cast needs a name." && !rename(shelf, "p", "Nine", "Ten", &why) && why == "There is no saved cast called \"Nine\" any more." && names("p") == "ONE, Second \"best\", Three", "nor none, nor one that is not there");
    shelf::setList(shelf, "later", "cast.saved", {"{\"about\": {\"name\": \"not this\"}, \"seats\": [{\"role\": 0, \"who\": \"person\", \"key\": 7, \"name\": \"nor this\"}], \"name\" : \"Old\", \"since\": 5.5}", "a line of a later version"});
    check(rename(shelf, "later", "old", "New") && shelf::list(shelf, "later", "cast.saved", after) && after.size() == 2 && after[1] == "a line of a later version" &&
              after[0] == "{\"about\": {\"name\": \"not this\"}, \"seats\": [{\"role\": 0, \"who\": \"person\", \"key\": 7, \"name\": \"nor this\"}], \"name\" : \"New\", \"since\": 5.5}",
          "and nothing else a later version wrote in it changes");
    shelf::read("{\"format\":1,\"packs\":{\"p\":{\"cast.saved\":[{\"name\":\"later\"},\"{\\\"name\\\":\\\"Movie\\\",\\\"seats\\\":[]}\"]}}}", shelf);
    check(!rename(shelf, "p", "Movie", "Film", &why) && why == tags::leftAlone, "nor is a list that is none touched");

    // Two who could be meant: the surest, however far down the list.
    const auto byKey = person("Lyselia", "", 77, "female", "phw"), byBoth = woman();
    got = load(savedFrom("x", authors(pack), {woman()}, {0, -1, -1}), authors(pack), {byKey, byBoth});
    check(got.cast[0] == 1, "of two who could be meant, the one who surely is");
}

void children(const char* world) {
    std::puts("Children are never cast");
    const auto kid = child();
    const auto no = [](const Answer& a) { return a.verdict == Verdict::no && a.reason == Reason::child && !a.why.empty(); };
    // Every rule there is, and every lock, put to every kind of child.
    std::vector<Person> kids{kid};
    kids.push_back(person("Someone", "NHM_Someone", 12, "male", "phm", Grown::no));  // an id that says nothing, and short legs
    kids.push_back(person("Someone", "NHW_Kid_Beggar_1", 13, "female", "phw"));
    kids.push_back(person("Someone", "NHW_LittleGirl", 14, "female", "phw"));
    kids.push_back(person("Someone", "nhm_boy", 15, "male", "phm"));
    kids.push_back(person("A child", "", 16, "male", "phm"));  // only what they are called
    auto acting = kid;
    acting.player = true;  // whoever says a child is the player
    kids.push_back(acting);
    bool refused = true, told = true;
    int asked = 0;
    for (const auto& k : kids) {
        std::vector<RoleRule> rules{{}, rule(Who::player), rule(Who::notPlayer), sexed("male"), sexed("female"), bodied({"phm"}), bodied({"phw"}), bodied({"phm", "phw", "ptm", "ppdm", "child"}),
                                    only({{k.key, k.id, k.name}}), only({{k.key, "", ""}}), only({{0, k.id, ""}}), only({{77, "Lyselia", ""}, {k.key, k.id, k.name}})};
        auto everything = only({{k.key, k.id, k.name}});
        everything.sex = k.sex;
        everything.bodies = {k.body};
        rules.push_back(everything);
        for (auto r : rules)
            for (const bool locked : {false, true}) {
                r.locked = locked;
                auto p = part(r, k.sex.c_str());
                p.bound = locked;
                p.changed = !locked;
                ++asked;
                refused &= no(mayTake(p, k));
                told &= mayTake(p, k).why == (k.grown == Grown::no ? "F.A.P.S can't tell that they are an adult, so they are never cast." : "Children are never cast.");
            }
        refused &= no(mayBeCast(k)) && !named(k).key && named(k).id.empty();
    }
    std::printf("       (%d questions)\n", asked);
    check(refused, "no rule, lock or change answers yes for one, by name, by key, by body or as the player");
    check(told, "and why is said plainly");

    // Whatever the parts prefer and whoever else is named, and in a pack nobody knows the owner of.
    bool out = true;
    for (const auto& k : kids)
        for (const char* sex : {"", "male", "female"})
            for (const auto& r : {anyOf({k, woman()}), bodied({"phm", "phw"}), sexed(k.sex.c_str())}) {
                auto pack = prefer(packOf({r, r}), {sex, sex});
                std::vector<int> cast{0, 0};
                std::vector<bool> fixed{true, true};
                fill(pack, authors(pack), {k}, cast, fixed);
                out &= cast == std::vector<int>{-1, -1} && !fixed[0] && !fixed[1] && !fits(authors(packOf({r})), {k}) && !fits(authors(prefer(packOf({r}), {sex})), {k});
                shelf::Shelf shelf;
                std::string why;
                if (childId(k.id) || childId(k.name)) out &= setRule(pack, pack.id, shelf, From::unknown, 0, anyOf({k}), why) == Kept::refused && shelf.packs.empty();
            }
    check(out, "nor does any preference beside it, for one put there by hand or not");

    auto r = only({{kid.key, kid.id, kid.name}});
    check(trouble(r) == "Children are never cast, so Child MiddleCitizen cannot be named for a part.", "a rule that names one is refused as it is set");
    r.people.push_back({77, "Lyselia", "Lyselia"});
    check(!trouble(r).empty(), "with a grown person beside them too");
    std::string why;
    shelf::Shelf shelf;
    auto pack = packOf({{}, {}});
    check(setRule(pack, pack.id, shelf, From::player, 0, r, why) == Kept::refused && setRule(pack, pack.id, shelf, From::elsewhere, 0, r, why) == Kept::refused && shelf.packs.empty() && !pack.roles[0].rule.asks(), "in a pack and on the shelf");

    // A pack made elsewhere, a shelf edited by hand: the rule is there all the same, and still answers no.
    pack = packOf({r, only({{kid.key, "", ""}}), {}});
    const std::vector<Person> people{kid, kids[1], kliff()};
    std::vector<int> cast(3, -1);
    std::vector<bool> fixed(3, false);
    fill(pack, authors(pack), people, cast, fixed);
    check(cast == std::vector<int>{-1, -1, 2}, "casting leaves a part that names one open, though one is the only one near");
    cast = {0, 1, 2};
    fixed = {true, true, true};
    fill(pack, authors(pack), people, cast, fixed);
    check(cast == std::vector<int>{-1, -1, 2} && fixed == std::vector<bool>{false, false, true}, "and takes one out who was put there by hand, and says so");
    check(!fits(authors(pack), people) && !fits(authors(packOf({{}})), {kid}) && !fits(authors(packOf({{}})), {kids[1]}), "nor do they count as somebody near");
    check(nobody(part({}), {kid}) == "Nobody near can be cast.", "however many there are");
    shelf::setList(shelf, pack.id, "cast.rules", {"{\"role\": 2, \"part\": \"Role 3\", \"rule\": " + ruleText(only({{kid.key, kid.id, kid.name}})) + "}"});
    const auto parts = here(pack, shelf, From::player);
    check(parts[2].changed && no(mayTake(parts[2], kid)), "a change written into the shelf by hand lets nobody in either");
    shelf::setList(shelf, pack.id, "cast.saved", {"{\"name\": \"x\", \"seats\": [{\"role\": 0, \"part\": \"Role 1\", \"who\": \"person\", \"key\": 6011, \"id\": \"NHM_Child_MiddleCitizen_6011\", \"name\": \"x\"}, "
                                                  "{\"role\": 1, \"part\": \"Role 2\", \"who\": \"person\", \"key\": 12, \"id\": \"NHM_Someone\", \"name\": \"y\"}, {\"role\": 2, \"part\": \"Role 3\", \"who\": \"player\"}]}"});
    auto unknown = kids[1];
    const auto got = load(savedOf(shelf, pack.id).at(0), authors(packOf({{}, {}, {}})), {kid, unknown, acting});
    check(got.cast == std::vector<int>{-1, -1, -1} && got.seats[0].state == Loaded::Seat::State::refused && got.seats[0].why == "Children are never cast." && got.seats[2].state == Loaded::Seat::State::refused, "a saved cast with one in it leaves the part open and says why");
    const auto kept = savedFrom("x", authors(pack), people, {0, 1, 2});
    check(kept.seats[0].who == Seat::Who::open && kept.seats[1].who == Seat::Who::open && kept.seats[2].who == Seat::Who::player, "and none is ever kept in one");

    // Nobody knows who they are: held until their legs are measured, never let in on a guess.
    auto nameless = person("", "", 0, "male", "phm", Grown::unknown);
    check(mayTake(part({}), nameless).verdict == Verdict::notYet && mayTake(part({}), nameless).why == "Who they are is not known yet.", "someone the game gives no name for waits until they are measured");
    nameless.grown = Grown::no;
    check(no(mayTake(part({}), nameless)), "and is refused when they are small");
    nameless.grown = Grown::yes;
    check(mayTake(part({}), nameless).yes(), "or let in when they are grown");

    // The game's side of the filter goes by the same function, read from its source: one with rules of its own is found out.
    std::ifstream file(world, std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(file), {}};
    check(source.find("bool child(const std::string& id) { return childsId(id); }") != source.npos, "game\\world.cpp knows children by the same rules");
    const std::vector<std::string> words{"child", "children", "kid", "kids", "baby", "infant", "toddler", "boy", "girl"};
    bool every = true, alike = true;
    for (const auto& w : words) {
        auto capital = w;
        capital[0] = static_cast<char>(capital[0] - 'a' + 'A');
        for (const auto& id : {w, capital, "NHM_" + capital + "_Middle_6011", "x." + w + "2", capital + "s_of"})
            alike &= childId(id) == (id != capital + "s_of" || std::find(words.begin(), words.end(), w + "s") != words.end());
        every &= childId("NHM_" + capital + "_1") && childId("Little" + capital) && childId("NHM_Little" + capital + "Beggar_1");
    }
    check(every && alike, "each of them says so here too, and run into another word besides");
    check(!childId("NHM_Kidnapper_1") && !childId("NHM_Boyd_1") && !childId("Girlish") && !childId("NHM_Childers") && !childId("Kliff") && !childId(""), "a word that only begins like one is a grown person's name");
    check(childId("NHMChild_1") && childId("NHM_CHILD") && childId("NPCBoy"), "however the capitals fall");
    // Those the game's own table says are children, whose ids do not say so.
    check(std::size(childrenByName) >= 90 && std::all_of(std::begin(childrenByName), std::end(childrenByName), [](std::string_view id) { return childId(std::string(id)); }) &&
              childId("NLM_Unique_Ponto_200200012") && childId("NLM_Unique_mushroom_200200023") && childId("nlw_unique_bilwise_200200003") && childId("Character_Narration") &&
              childId("NHM_Noble_3004"),
          "the game's children who are not named so are known by name");
    check(!childId("NHM_Noble_3005") && !childId("NHM_Noble_30044") && !childId("NHM_Noble_300") && !childId("NLM_Unique_Ponto") && !childId("NHM_Choir_13"), "and nobody else is taken for one of them");
    check(!childId("NHW_Citizen_3818") && !childId("NHW_Citizen_Basket_I_3819") && !childId("NHM_MiddleCitizen_6013"), "a high voice makes nobody a child");
    // The characters people play, whatever face they were given: never on the list, as the player or as somebody's partner.
    for (const std::string own : {"Kliff", "Damian", "Oongka"}) {
        check(!childId(own) && std::none_of(std::begin(childrenByName), std::end(childrenByName), [&](std::string_view id) { return id.substr(0, own.size()) == own; }),
              (own + " is nobody's child").c_str());
    }
    check(grownsId("NDM_Citizen_5421") && grownsId("ndw_citizen_5521") && grownsId("NHM_Unique_Grimtok_4950") && grownsId("NHM_Unique_Robot_Worker_1"),
          "dwarves are known as the grown people they are");
    check(!grownsId("NDM_Child_1") && !grownsId("NDM_Of_A_Later_Update_1") && !grownsId("NDW_") &&
              std::none_of(std::begin(childrenByName), std::end(childrenByName), [](std::string_view id) { return grownsId(std::string(id)); }),
          "a child is never one of them, nor one nobody has looked at");
    // Known by who they are, so nobody's height is held against them: the played, Hex Appeal's witches and the characters its
    // packs add.
    bool known = true;
    for (const std::string id : {"Kliff", "Damian", "Oongka", "NHW_Unique_Modesty_Witch_Store", "NHW_Unique_Goodness_Witch_Store", "NHW_Unique_Goodness_Witch_1",
                                 "NHW_Unique_WitchBari_102045", "NHW_Unique_power_Witch_Store", "NHW_Unique_Wisdom_Witch_Store", "NHW_Unique_power_Witch_1",
                                 "NHW_WhiteCrow_Witch_6622", "NHW_Unique_Alida_415", "Nairah", "NHW_Unique_Nairah_DualSword_412", "NHW_Unique_Nairah_DualSword_444",
                                 "NHW_Unique_Nornen_418", "NHW_Unique_Lucia_429", "NHW_Unique_Lucia_Catchfire_Forest", "NHW_Unique_Salvia_OneHandDagger_419",
                                 "NHW_Unique_Woosa_3453", "NHW_Unique_Maegu_3452", "NHW_Citizen_3818", "nhw_unique_maegu_3452",
                                 "NHM_Unique_GreyMane_Cook", "NHW_Noble_Damianstory_0001", "Boss_Caliburn", "NGM_Treasure_Keeper_Fist_1"})
        known &= grownsId(id) && !childId(id);
    check(known, "the witches, the companions, the characters add-ons and the DLC bring and people in a monster's body are known to be grown");
    check(!grownsId("") && !grownsId("NHW_Tenant") && !grownsId("NHW_Unique_Maegu_34520") && !grownsId("NHW_Unique_Woosa") && !grownsId("NHM_Of_A_Later_Update_1"),
          "whom the game's files don't have is not");
    check(std::size(grownPeople) > 5000 && idNumber("Kliff") == idNumber("KLIFF") && idNumber("") == 0x811c9dc5u && idNumber("a") == 0xe40c292cu, "by the numbers tools\\people writes");
    // Which of them need no look at all, and on whose skeleton they are.
    const auto built = [](const char* id) { return std::string(grownsBuild(id)); };
    check(built("NHM_Unique_GreyMane_Cook") == "phm" && built("nhw_unique_maegu_3452") == "phw" && built("NDM_Citizen_5421") == "phm" && built("NDW_Citizen_5521") == "phw",
          "men, women and dwarves are known with their build, by who they are alone");
    check(built("Mon_Harpy_58201") == "harpy" && built("Mon_EasternWitch_Pursuer_Harpy_1") == "harpy" && built("Boss_Karanda_60009") == "harpy" && personId("Mon_Harpy_58201") &&
              bodyOf("character/model/2_mon/cd_m0047_00_karanda/cd_m0047_00_karanda.pab") == "harpy" && std::string(skeletonSex("harpy")) == "female",
          "so are the harpies and their queen, grown women every one");
    check(grownsId("Mon_Harpy_2") && built("Mon_Harpy_2").empty() && personId("Mon_Harpy_2"), "the one with a siren's body is grown too, and looked at first");
    check(built("").empty() && built("NHW_Tenant").empty() && built("NHM_Child_Citizen_1").empty() && built("NHM_Noble_3004").empty() && built("NPDM_Unique_Dverick").empty(),
          "nobody unknown, no child and nobody of a kind not met yet has one");
    check(std::none_of(std::begin(childrenByName), std::end(childrenByName), [&](std::string_view id) { return *grownsBuild(std::string(id)); }), "none of the children known by name either");
    // A mount is an animal, and what is no body at all is nobody: many have joints of a person's names, so a look would not tell.
    bool nobody = true;
    for (const std::string id : {"Riding_Bear_1", "Riding_Bear_1000", "Riding_Horse_Lumiph_2000", "Riding_Wolf_2083", "Riding_Dragon_1", "Riding_Of_A_Later_Update_1", "Factory_Small_Droid_1", "Wall_Droid_4",
                                 "Marni_Mother_AirShip_I", "Boss_Dragon_60003", "Object_MarniDrone_1", "Mon_BismuthSpider_1", "Animal_Bear_Wild_30048", "Horse_01"})
        nobody &= notPersonsId(id) && !personId(id) && !grownsId(id) && !*grownsBuild(id);
    check(nobody, "bears, horses, wolves, dragons, droids, ships and spiders are no people, and never cast");
    check(!notPersonsId("Kliff") && !notPersonsId("Marionette_Clown_1") && !notPersonsId("NHM_Of_A_Later_Update_1") && !notPersonsId("") && !notPersonsId("NHM_Child_Citizen_1"),
          "whoever is somebody, or may be, is not among them");
    check(std::none_of(std::begin(things), std::end(things), [](std::uint32_t one) { return std::binary_search(std::begin(grownPeople), std::end(grownPeople), one); }), "and nobody is on both lists");
}
}

// What is said of a part is kept in English and drawn in the player's language, the rule in it as well; names are as they are.
void inAnotherLanguage() {
    std::puts("In the player's language");
    const auto one = [](const char* english, const char* german) { return std::string("msgid \"") + english + "\"\nmsgstr \"" + german + "\"\n\n"; };
    lang::setSources({{"de", "msgid \"\"\nmsgstr \"Language: de\\n\"\n\n" + one("a man's build", "der Statur eines Mannes") + one("a giant's build", "der Statur eines Riesen") + one("{a} or {b}", "{a} oder {b}") +
                                 one("{people} only, with {builds}", "nur {people}, mit {builds}") + one("Nobody near can take this part: it is for {whom}.", "Niemand hier kann diese Rolle nehmen. Für wen sie ist: {whom}.") +
                                 one("This part is for a man only.", "Diese Rolle ist nur für einen Mann.") + one("the build {name}", "Statur {name}") + one("only someone with {builds}", "nur jemand mit {builds}")}});
    lang::use("de");
    auto r = only({{77, "Lyselia", "Lyselia"}, {88, "Marius", "Marius"}});
    r.bodies = {"phm", "ptm"};
    const auto why = nobody(part(r), {});
    check(why == "Nobody near can take this part: it is for Lyselia or Marius only, with a man's build or a giant's build.", "in another language what is said is kept in English");
    check(lang::shown(why) == "Niemand hier kann diese Rolle nehmen. Für wen sie ist: nur Lyselia oder Marius, mit der Statur eines Mannes oder der Statur eines Riesen.", "and drawn in that, with the rule in it");
    check(lang::shown(mayTake(part(sexed("male")), woman()).why) == "Diese Rolle ist nur für einen Mann." && lang::shown(describe(rule(Who::player))) == "the player only", "a sentence of its own, and one without a translation");
    alsoBodies({"ppdm"});
    check(lang::shown(describe(bodied({"ppdm", "ptm"}))) == "nur jemand mit Statur ppdm oder der Statur eines Riesen" && lang::shown(buildOf("ppdm")) == "Statur ppdm", "a build known by the game's name for it too");
    alsoBodies({});
    lang::use("en");
    lang::setSources({});
}

// Who is near is told by where the game's records put them (core/whereabouts.h). The numbers are the game's own, read on
// 2026-12-25 beside the Witch's House: Elowen had stood in her hut since the player came by fast travel, 9 m away, and
// was missing from every list because her control's record was still empty.
void standing(const char* world) {
    using namespace faps::whereabouts;
    std::puts("Where somebody stands");
    const Place node{-11483.494f, 643.121f, -4601.155f}, body{-11483.5f, 643.1f, -4601.2f}, none{0.f, 0.f, 0.f};
    check(borneOut(node, none, body, 15.f) && borneOut(node, none, body, 1.f), "somebody who has not moved since the game loaded them is where their body and scene node are");
    check(!borneOut(node, none, nullptr, 15.f), "with no body to bear it out, nobody is anywhere");
    const Place left{-11479.f, 643.1f, -4601.2f};
    check(!borneOut(node, none, left, 15.f), "a body 4 m from the node does not do, however far apart the records of somebody on the move may be");
    check(!borneOut(none, none, none, 15.f), "all of them nowhere is nowhere");
    const Place moved{-11483.f, 643.5f, -4601.f}, walking{-11476.f, 643.f, -4598.f}, gone{-10475.2f, 550.2f, -4158.8f};
    check(borneOut(node, moved, nullptr, 1.f), "once they have moved, the control's record alone is asked");
    check(borneOut(node, walking, nullptr, 15.f) && !borneOut(node, walking, nullptr, 1.f), "on the move, the two may be metres apart for who is near, and not for a scene");
    check(!borneOut(node, gone, node, 15.f), "a record a kilometre off is not outvoted by the body");
    const Place broken{std::nanf(""), 643.f, -4601.f};
    check(!borneOut(broken, none, body, 15.f) && !borneOut(node, none, broken, 15.f) && !borneOut(node, broken, body, 15.f), "a place that is no number is no place");
    std::ifstream in(world, std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(in), {}};
    check(source.find("whereabouts::borneOut(world, kept, bodyRead ? body : nullptr, within)") != source.npos, "game\\world.cpp goes by the same rule");
    check(source.find("playable(key) && readMovedPlacement(actor, place)") != source.npos && source.find("listedStands = readMovedPlacement(listed, place)") != source.npos,
          "who is played is still told only by somebody who has moved");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::puts("usage: cast_tests <game\\world.cpp>");
        return 1;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    rulesInThePack();
    answers();
    newPeople();
    casting();
    whose();
    saved();
    children(argv[1]);
    standing(argv[1]);
    inAnotherLanguage();
    std::printf(failures ? "%d FAILED\n" : "all cast checks passed\n", failures);
    return failures;
}
