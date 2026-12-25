#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "cast.h"
#include "children.h"
#include "json.h"
#include "lang.h"
#include "tags.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <functional>
#include <memory>

namespace faps::cast {
namespace {

using Verdict = Answer::Verdict;
using Reason = Answer::Reason;

bool sameText(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }

const Body* bodyNamed(const std::string& id) {
    for (const auto& body : bodies())
        if (id == body.id) return &body;
    return nullptr;
}

std::string sexOf(const Person& person) {
    return !person.sex.empty() ? person.sex : skeletonSex(person.body);
}

// Whether someone is the character a rule or a saved cast names, and how surely: 0 not, 1 by the key alone, 2 by the
// game's own name for them, 3 by both. A key is a number in the game's tables, and an update or another mod can give it to
// someone else, so where both have names that differ it is not them.
int same(const RoleRule::Person& named, const Person& person) {
    const bool key = named.key && named.key == person.key;
    const bool id = !named.id.empty() && sameText(named.id, person.id);
    if (id) return key ? 3 : 2;
    return key && (named.id.empty() || person.id.empty()) ? 1 : 0;
}

struct Judged {
    Verdict verdict;
    Reason reason;
};
constexpr Judged fine{Verdict::yes, Reason::none};

Judged judgeAtAll(const Person& person) {
    // The player by who they play, and never by the face they gave them.
    if (person.player) return playedChild(person.id) || (person.id.empty() && childId(person.name)) ? Judged{Verdict::no, Reason::child} : fine;
    // The name too: it is made from the id, and may be all that whoever asks has.
    if (childId(person.id) || childId(person.name)) return {Verdict::no, Reason::child};
    if (!personId(person.id)) return {Verdict::no, Reason::notPerson};
    if (person.grown == Person::Grown::no) return {Verdict::no, Reason::child};
    // Nothing says who they are: only their size can, once they are drawn.
    if (person.id.empty() && person.grown != Person::Grown::yes) return {Verdict::notYet, Reason::unknown};
    return fine;
}

// The rule alone, for someone who may be cast at all.
Judged judgeRule(const RoleRule& rule, const Person& person) {
    if (rule.who == RoleRule::Who::player && !person.player) return {Verdict::no, Reason::playerOnly};
    if (rule.who == RoleRule::Who::notPlayer && person.player) return {Verdict::no, Reason::notPlayer};
    if (rule.who == RoleRule::Who::named && !rule.people.empty() &&
        std::none_of(rule.people.begin(), rule.people.end(), [&](const RoleRule::Person& p) { return same(p, person) != 0; }))
        return {Verdict::no, Reason::named};
    // What is known first: a plain no needs no more looking.
    const auto sex = rule.sex.empty() ? std::string() : sexOf(person);
    if (!sex.empty() && sex != rule.sex) return {Verdict::no, Reason::sex};
    const bool seen = !person.body.empty();
    if (seen && !rule.bodies.empty() && std::find(rule.bodies.begin(), rule.bodies.end(), person.body) == rule.bodies.end()) return {Verdict::no, Reason::body};
    if (!seen && (!rule.bodies.empty() || (!rule.sex.empty() && sex.empty()))) return {Verdict::notYet, Reason::bodyUnknown};
    // Looking longer would not tell: the body is known, and is one whose name does not say (a new people's).
    if (!rule.sex.empty() && sex.empty()) return {Verdict::notYet, Reason::sexUnknown};
    return fine;
}

Judged judge(const Part& part, const Person& person) {
    const auto atAll = judgeAtAll(person);
    return atAll.verdict == Verdict::yes ? judgeRule(part.rule, person) : atAll;
}

// How well a part suits someone who may take it. Being let in by its rule makes a part theirs only where the rule leaves
// no choice between a man and a woman. Where it does, the part's preference goes on choosing, as it does without a rule;
// or "no giants" on her part and on his would have each of them in the other's.
int suitsOf(const Part& part, const Person& person) {
    const auto& rule = part.rule;
    const bool named = rule.who == RoleRule::Who::named && !rule.people.empty();
    if (rule.who == RoleRule::Who::player || (named && rule.people.size() == 1)) return 3;
    const auto sex = sexOf(person);
    const int made = !ruleSex(rule).empty() ? 2 : sex.empty() || part.sex.empty() ? 1 : sex == part.sex ? 2 : 0;
    return named && made ? 3 : made;
}

// What is said here is kept in English and drawn with lang::shown (core/lang.h).

// "a", "a or b", "a, b or c", "a, b, c or 2 others".
std::string either(const std::vector<std::string>& items) {
    constexpr std::size_t shown = 3;
    const auto item = [&](const char* name, std::size_t at) { return lang::inner(name, items[at]); };
    // Translators: people's names, or builds ("a man's build").
    if (items.size() == 2) return TR_SAY("{a} or {b}", item("a", 0), item("b", 1));
    // Translators: people's names, or builds ("a man's build").
    if (items.size() == 3) return TR_SAY("{a}, {b} or {c}", item("a", 0), item("b", 1), item("c", 2));
    if (items.size() < 2) return items.empty() ? std::string() : items[0];
    const auto more = items.size() - shown;
    // Translators: people's names, or builds ("a man's build"), and how many more there are.
    return TRN_SAY(static_cast<long long>(more), "{a}, {b}, {c} or {n} other", "{a}, {b}, {c} or {n} others", item("a", 0), item("b", 1), item("c", 2), {"n", more});
}

std::string nameOf(const RoleRule::Person& person) {
    // Translators: stands where somebody's name would, for one with no name.
    return !person.name.empty() ? person.name : !person.id.empty() ? person.id : TR_MARK("one character");
}

std::string peopleOf(const RoleRule& rule) {
    std::vector<std::string> names;
    for (const auto& p : rule.people) names.push_back(nameOf(p));
    return either(names);
}
std::string bodiesOf(const RoleRule& rule) {
    std::vector<std::string> builds;
    for (const auto& id : rule.bodies) {
        const auto label = buildOf(id);
        if (std::find(builds.begin(), builds.end(), label) == builds.end()) builds.push_back(label);
    }
    return either(builds);
}

// Whom a rule's sex and bodies leave: a man, a woman, someone with one of some builds, or both where the bodies are not
// all of one sex and so do not say it themselves; any when it asks for neither.
enum Kind { any, man, woman, build, manBuild, womanBuild, kinds };
Kind kindOf(const RoleRule& rule) {
    const bool male = rule.sex == "male";
    if (rule.bodies.empty()) return rule.sex.empty() ? any : male ? man : woman;
    auto bodies = rule;
    bodies.sex.clear();
    return rule.sex.empty() || !ruleSex(bodies).empty() ? build : male ? manBuild : womanBuild;
}

// A character named by nothing the game knows them by, only by what they are called: whoever wrote the pack by hand may
// think that enough. It matches nobody, since many share a name.
bool nameless(const RoleRule::Person& p) { return !p.key && p.id.empty(); }
const RoleRule::Person* calledLike(const RoleRule& rule, const Person& person) {
    if (rule.who != RoleRule::Who::named || person.name.empty()) return nullptr;
    for (const auto& p : rule.people)
        if (sameText(p.name, person.name)) return &p;
    return nullptr;
}

std::string sentence(const RoleRule& rule, Reason reason, const Person& person) {
    switch (reason) {
    case Reason::none: return {};
    case Reason::child: return childId(person.id) || childId(person.name) ? TR_MARK("Children are never cast.") : TR_MARK("F.A.P.S can't tell that they are an adult, so they are never cast.");
    case Reason::notPerson: return TR_MARK("Only people can be cast.");
    case Reason::unknown: return TR_MARK("Who they are is not known yet.");
    case Reason::playerOnly: return TR_MARK("This part is for the player only.");
    case Reason::notPlayer: return TR_MARK("This part is never the player's.");
    case Reason::named:
        // Nobody is told that it is only for somebody called what they are.
        if (const auto* p = calledLike(rule, person))
            return nameless(*p) ? TR_SAY("This part names {name}, but not in a way the game can match.", {"name", p->name}) : TR_SAY("This part is for another character called {name}.", {"name", p->name});
        // Translators: {people} is a name or several: "Lyselia", "Lyselia or Marius".
        return TR_SAY("This part is for {people} only.", lang::inner("people", peopleOf(rule)));
    case Reason::sex: return rule.sex == "male" ? TR_MARK("This part is for a man only.") : TR_MARK("This part is for a woman only.");
    // Translators: {builds} is "a man's build", "a man's build or a giant's build".
    case Reason::body: return TR_SAY("This part is only for someone with {builds}.", lang::inner("builds", bodiesOf(rule)));
    case Reason::bodyUnknown: return TR_MARK("Their body has not been seen yet.");
    case Reason::sexUnknown:
        // Translators: "Plays" and "Body" are the setting and the button of those names in the Play window.
        return TR_SAY("F.A.P.S can't tell whether {name} is a man or a woman. Choose them from the list, then set Plays in their Body panel.", lang::inner("name", nameOf({person.key, person.id, person.name})));
    }
    return {};
}

std::string quoted(const std::string& text) {
    json::Writer w;
    w.value(std::string_view(text));
    return w.text();
}

int whole(const json::Value& object, const char* key, int fallback) {
    const auto* v = object.find(key);
    return v && v->isNumber() && v->number >= 0. && v->number < 1e6 ? static_cast<int>(v->number) : fallback;
}
std::string textOf(const json::Value& object, const char* key) {
    const auto* v = object.find(key);
    return v && v->isString() ? v->string : std::string();
}

// Where parts kept by number and name are in a pack that may have changed since: by their name where only one has it,
// else at the same place if nothing kept is there already; -1 when the pack has none for it any more. `of`: how many parts
// the pack had when each was kept, 0 where that is not known. With another number now, what is at the same place may well
// be another part, so nothing is taken for the one it was on its place alone.
std::vector<int> places(const std::vector<std::pair<int, std::string>>& kept, const std::vector<std::string>& names, const std::vector<int>& of = {}) {
    std::vector<int> out(kept.size(), -1);
    std::vector<bool> taken(names.size(), false);
    const auto take = [&](std::size_t i, std::size_t at) {
        out[i] = static_cast<int>(at);
        taken[at] = true;
    };
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const auto at = static_cast<std::size_t>(kept[i].first);
        if (kept[i].first >= 0 && at < names.size() && names[at] == kept[i].second && !taken[at]) take(i, at);
    }
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (out[i] >= 0 || std::count(names.begin(), names.end(), kept[i].second) != 1) continue;
        const auto at = static_cast<std::size_t>(std::find(names.begin(), names.end(), kept[i].second) - names.begin());
        if (!taken[at]) take(i, at);
    }
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const auto at = static_cast<std::size_t>(kept[i].first);
        const bool same = i >= of.size() || !of[i] || static_cast<std::size_t>(of[i]) == names.size();
        if (same && out[i] < 0 && kept[i].first >= 0 && at < names.size() && !taken[at]) take(i, at);
    }
    return out;
}
template<class Named> std::vector<std::string> namesOf(const std::vector<Named>& parts) {
    std::vector<std::string> names;
    for (const auto& part : parts) names.push_back(part.name);
    return names;
}

const char* const rulesName = "cast.rules";
const char* const savedName = "cast.saved";
const char* const fromName = "pack.from";
constexpr std::size_t mostCasts = 64;

// Rules and saved casts are kept as rows of text, one each. A change takes out or puts in the one row it is about, and the
// rest go back as they were read: what a later version wrote among them, this one need not understand to keep.
using Rows = std::vector<std::string>;
void keep(shelf::Shelf& shelf, const std::string& key, const char* name, const Rows& rows) {
    if (rows.empty()) shelf::clear(shelf, key, name);
    else shelf::setList(shelf, key, name, rows);
}

struct OwnRule {
    std::size_t row = 0;  // where in the rows it is
    int role = 0;
    std::string part;
    RoleRule rule;
    bool known = false;   // whether this version can tell what it asks; if not, the author's stands meanwhile
    int of = 0;           // how many parts the pack had when it was kept; 0: not said
};
std::vector<OwnRule> ownRules(const Rows& rows) {
    std::vector<OwnRule> out;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        json::Value v;
        std::string error;
        if (!json::parse(rows[i], v, error) || !v.isObject()) continue;
        const auto* rule = v.find("rule");
        if (!rule || !rule->isObject()) continue;
        OwnRule own{i, whole(v, "role", 0), textOf(v, "part"), readRule(*rule), true};
        own.of = whole(v, "of", 0);
        if (const auto* who = rule->find("who"))
            own.known = who->isString() && (who->string == "anyone" || own.rule.who != RoleRule::Who::anyone);
        out.push_back(std::move(own));
    }
    return out;
}
std::string rowText(std::size_t role, const std::string& part, std::size_t of, const RoleRule& rule) {
    return "{\"role\": " + std::to_string(role) + ", \"part\": " + quoted(part) + ", \"of\": " + std::to_string(of) + ", \"rule\": " + ruleText(rule) + "}";
}
// Which of a pack's parts each is for.
std::vector<int> placesOfRules(const std::vector<OwnRule>& rules, const std::vector<std::string>& names) {
    std::vector<std::pair<int, std::string>> kept;
    std::vector<int> of;
    for (const auto& r : rules) {
        kept.emplace_back(r.role, r.part);
        of.push_back(r.of);
    }
    return places(kept, names, of);
}
// Takes the player's own rule for a role out of the rows, however often it is there; true when it was.
bool dropRule(Rows& rows, const Pack& pack, std::size_t role) {
    const auto rules = ownRules(rows);
    const auto at = placesOfRules(rules, namesOf(pack.roles));
    const auto found = std::find(at.begin(), at.end(), static_cast<int>(role));
    if (found == at.end()) return false;
    const auto& one = rules[static_cast<std::size_t>(found - at.begin())];
    for (auto r = rules.rbegin(); r != rules.rend(); ++r)
        if (r->role == one.role && r->part == one.part) rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(r->row));
    return true;
}

}

// ---- People and bodies -----------------------------------------------------------------------------------

bool childId(const std::string& id) { return childsId(id); }  // as game/world.cpp does

bool personId(const std::string& id) { return !notPersonsId(id); }

std::string idSex(const std::string& id) {
    const auto end = id.find('_');
    if (end == id.npos || end < 3) return {};
    // In small letters only the two words a mod's id may well begin with: "nam_" need be nobody's kind.
    if (_strnicmp(id.c_str(), "NHM_", 4) == 0) return "male";
    if (_strnicmp(id.c_str(), "NHW_", 4) == 0) return "female";
    if (id[0] != 'N' && id[0] != 'P') return {};
    if (!std::all_of(id.begin(), id.begin() + static_cast<std::ptrdiff_t>(end), [](char c) { return c >= 'A' && c <= 'Z'; })) return {};
    return id[end - 1] == 'M' ? "male" : id[end - 1] == 'W' ? "female" : "";
}

namespace {
const std::vector<Body>& namedBodies() {
    static const std::vector<Body> known{
        // Translators: the build a body has. These stand in sentences: "someone with a man's build".
        {"phm", TR_MARK("a man's build"), skeletonSex("phm")},
        {"phw", TR_MARK("a woman's build"), skeletonSex("phw")},
        {"ptm", TR_MARK("a giant's build"), skeletonSex("ptm")},
        {"harpy", TR_MARK("a harpy's build"), skeletonSex("harpy")},
    };
    return known;
}
// Those and the installed game's others, once its skeletons have been read; null until then.
std::atomic<const std::vector<Body>*> everyBody{nullptr};
}

const std::vector<Body>& bodies() {
    const auto* all = everyBody.load(std::memory_order_acquire);
    return all ? *all : namedBodies();
}

void alsoBodies(const std::vector<std::string>& names) {
    std::vector<std::string> others;
    for (const auto& name : names) others.push_back(bodyOf(name));
    std::sort(others.begin(), others.end());
    auto all = std::make_unique<std::vector<Body>>(namedBodies());
    for (const auto& id : others) {
        // "cd" is how the creatures' files begin, and nobody's body.
        if (id.empty() || id == "cd" || std::any_of(all->begin(), all->end(), [&](const Body& had) { return had.id == id; })) continue;
        all->push_back({id, nullptr, skeletonSex(id)});
    }
    // Changed as a whole, and the list before it left as it is: a window may be going through that.
    everyBody.store(all.release(), std::memory_order_release);
}

std::string buildOf(const std::string& id) {
    const auto* body = bodyNamed(id);
    if (!body) return TR_MARK("a build this version does not know");
    // Translators: stands where "a man's build" does, for a people there is no word for here. {name} is the game's own name for
    // their skeleton, such as "ppdm".
    return body->label ? body->label : TR_SAY("the build {name}", {"name", body->id});
}

std::vector<std::string> bodiesFor(const RoleRule& rule) {
    std::vector<std::string> out;
    for (const auto& body : bodies()) out.push_back(body.id);
    for (const auto& id : rule.bodies)
        if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    return out;
}

std::string bodyOf(const std::string& modelPath) {
    if (modelPath.find("cd_m0047_00_karanda") != std::string::npos) return "harpy";  // named after their queen
    const auto slash = modelPath.find_last_of("/\\");
    std::vector<std::string> words(1);
    for (std::size_t i = slash == std::string::npos ? 0 : slash + 1; i < modelPath.size() && modelPath[i] != '.'; ++i) {
        const auto c = static_cast<unsigned char>(modelPath[i]);
        if (std::isalnum(c)) words.back() += static_cast<char>(std::tolower(c));
        else words.emplace_back();
    }
    if (words[0] == "cd" && words.size() > 1) words.erase(words.begin());
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto out = words[0];
    // A creature's: "m0071", "00" and then its name, in one word or several.
    if (out.size() > 1 && !digit(out[0]) && std::all_of(out.begin() + 1, out.end(), digit)) {
        std::string name;
        for (const auto& word : words)
            if (std::none_of(word.begin(), word.end(), digit)) name += word;
        if (!name.empty()) out = name;
    }
    return out.substr(0, 16);  // no more of it is kept in a rule (tidyRule, core/pack.cpp)
}

// ---- May this person take this part? ---------------------------------------------------------------------

Answer mayBeCast(const Person& person) {
    const auto j = judgeAtAll(person);
    return {j.verdict, j.reason, sentence({}, j.reason, person), 1};
}

Answer mayTake(const Part& part, const Person& person) {
    const auto j = judge(part, person);
    return {j.verdict, j.reason, sentence(part.rule, j.reason, person), j.verdict == Verdict::yes ? suitsOf(part, person) : 0};
}

std::string describe(const RoleRule& rule) {
    // By who the rule is for (anyone, the player, anybody but the player, those it names) and by Kind.
    // Translators: whom a part is for, after "Who may take it:" and "Nobody near can take this part: it is for". {people} is a
    // name or several ("Lyselia or Marius"), {builds} is "a man's build", "a man's build or a giant's build".
    static constexpr const char* words[][kinds]{
        {"", TR_MARK("a man only"), TR_MARK("a woman only"), TR_MARK("only someone with {builds}"), TR_MARK("only a man with {builds}"), TR_MARK("only a woman with {builds}")},
        {TR_MARK("the player only"), TR_MARK("the player only, with a man's body"), TR_MARK("the player only, with a woman's body"),
         TR_MARK("the player only, with {builds}"), TR_MARK("the player only, as a man with {builds}"), TR_MARK("the player only, as a woman with {builds}")},
        {TR_MARK("never the player"), TR_MARK("a man, never the player"), TR_MARK("a woman, never the player"),
         TR_MARK("someone with {builds}, never the player"), TR_MARK("a man with {builds}, never the player"), TR_MARK("a woman with {builds}, never the player")},
        {TR_MARK("{people} only"), TR_MARK("{people} only, with a man's body"), TR_MARK("{people} only, with a woman's body"),
         TR_MARK("{people} only, with {builds}"), TR_MARK("{people} only, as a man with {builds}"), TR_MARK("{people} only, as a woman with {builds}")},
    };
    using Who = RoleRule::Who;
    const int who = rule.who == Who::player ? 1 : rule.who == Who::notPlayer ? 2 : rule.who == Who::named && !rule.people.empty() ? 3 : 0;
    return lang::message(words[who][kindOf(rule)], {lang::inner("people", peopleOf(rule)), lang::inner("builds", bodiesOf(rule))});
}

std::string trouble(const RoleRule& rule) {
    if (rule.who == RoleRule::Who::named)
        for (const auto& p : rule.people)
            if (childId(p.id) || childId(p.name)) return TR_SAY("Children are never cast, so {name} cannot be named for a part.", {"name", nameOf(p)});
    if (rule.who == RoleRule::Who::named)
        for (const auto& p : rule.people)
            if (!personId(p.id)) return TR_SAY("Only people can be cast, so {name} cannot be named for a part.", {"name", nameOf(p)});
    if (rule.who == RoleRule::Who::named)
        for (const auto& p : rule.people)
            if (nameless(p)) return TR_SAY("The rule names {name}, but not in a way the game can match. Many can share a name.", lang::inner("name", nameOf(p)));
    const bool agrees = rule.sex.empty() || rule.bodies.empty() || std::any_of(rule.bodies.begin(), rule.bodies.end(), [&](const std::string& id) {
        const auto* body = bodyNamed(id);
        return !body || !*body->sex || rule.sex == body->sex;
    });
    return agrees ? "" : rule.sex == "male" ? TR_MARK("Nobody with that body is a man.") : TR_MARK("Nobody with that body is a woman.");
}

RoleRule::Person named(const Person& person) {
    if (judgeAtAll(person).verdict != Verdict::yes) return {};
    return {person.key, person.id, person.name};
}

bool isThem(const RoleRule::Person& named, const Person& person) { return same(named, person) != 0; }

// ---- Casting ---------------------------------------------------------------------------------------------

void fill(const Pack& pack, const std::vector<Part>& parts, const std::vector<Person>& people, std::vector<int>& cast, std::vector<bool>& fixed) {
    const auto held = [&](std::size_t r) { return r < fixed.size() && fixed[r]; };
    static const Part open;
    const auto suits = [&](std::size_t r, std::size_t person) {
        const auto& part = r < parts.size() ? parts[r] : open;
        return judge(part, people[person]).verdict == Verdict::yes ? suitsOf(part, people[person]) : -1;
    };
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (cast[r] < 0) continue;
        // One put there by hand stays while the rule cannot be answered yet; a plain no takes anybody out, a child above all.
        const auto person = static_cast<std::size_t>(cast[r]);
        const auto verdict = person < people.size() ? judge(r < parts.size() ? parts[r] : open, people[person]).verdict : Verdict::no;
        if (verdict != Verdict::no && (verdict != Verdict::notYet || held(r))) continue;
        cast[r] = -1;
        if (r < fixed.size()) fixed[r] = false;
    }
    std::vector<Candidate> candidates;
    for (const auto& person : people) candidates.push_back({sexOf(person), person.offered});
    const PartSuits bySuits = [&](std::size_t r, std::size_t person, int) { return suits(r, person); };
    fillParts(pack, candidates, cast, fixed, bySuits);
    // Everyone went to the part that suits them best, which with rules can leave one open that only somebody already
    // placed may take. They move over to it when someone else can take theirs; whoever has a part keeps one.
    std::vector<bool> tried;
    const std::function<bool(std::size_t)> seat = [&](std::size_t r) {
        for (std::size_t person = 0; person < people.size(); ++person) {
            if (tried[person] || suits(r, person) < 0) continue;
            const auto at = std::find(cast.begin(), cast.end(), static_cast<int>(person));
            if (at == cast.end() ? !people[person].offered : held(static_cast<std::size_t>(at - cast.begin()))) continue;
            tried[person] = true;
            if (at != cast.end() && !seat(static_cast<std::size_t>(at - cast.begin()))) continue;
            cast[r] = static_cast<int>(person);
            return true;
        }
        return false;
    };
    bool moved = false;
    for (std::size_t r = 0; r < cast.size(); ++r) {
        if (cast[r] >= 0 || held(r)) continue;
        tried.assign(people.size(), false);
        moved |= seat(r);
    }
    if (moved) fillParts(pack, candidates, cast, fixed, bySuits);  // and swapped where that suits both better
}

bool fits(const std::vector<Part>& parts, const std::vector<Person>& people) {
    if (parts.empty() || parts.size() > people.size()) return false;
    std::vector<int> partOf(people.size(), -1);
    std::vector<bool> tried;
    // Each asked once, and only when it is come to: a filter asks this of a whole library each time somebody comes or goes.
    std::vector<signed char> able(people.size(), -1), found(parts.size() * people.size(), -1);
    const auto may = [&](std::size_t r, std::size_t person) {
        const auto& p = people[person];
        if (able[person] < 0) able[person] = judgeAtAll(p).verdict == Verdict::yes;
        if (!able[person]) return false;
        auto& is = found[r * people.size() + person];
        if (is < 0) is = judgeRule(parts[r].rule, p).verdict != Verdict::no && suitsOf(parts[r], p) != 0;
        return is > 0;
    };
    const std::function<bool(std::size_t)> seat = [&](std::size_t r) {
        for (std::size_t person = 0; person < people.size(); ++person) {
            if (tried[person] || !may(r, person)) continue;
            tried[person] = true;
            if (partOf[person] >= 0 && !seat(static_cast<std::size_t>(partOf[person]))) continue;
            partOf[person] = static_cast<int>(r);
            return true;
        }
        return false;
    };
    for (std::size_t r = 0; r < parts.size(); ++r) {
        tried.assign(people.size(), false);
        if (!seat(r)) return false;
    }
    return true;
}

std::string nobody(const Part& part, const std::vector<Person>& people) {
    if (std::any_of(people.begin(), people.end(), [&](const Person& p) { return judge(part, p).verdict != Verdict::no; })) return {};
    const auto& rule = part.rule;
    // Not "it is for Lyselia" while she stands there: the rule names her by nothing it could be matched by.
    if (rule.who == RoleRule::Who::named) {
        const RoleRule::Person* lost = nullptr;
        for (const auto& person : people)
            if (const auto* p = calledLike(rule, person); p && nameless(*p)) lost = p;
        if (!lost && !rule.people.empty() && std::all_of(rule.people.begin(), rule.people.end(), nameless)) lost = &rule.people.front();
        if (lost) return TR_SAY("Nobody can take this part: it names {name}, but not in a way the game can match.", lang::inner("name", nameOf(*lost)));
    }
    if (!rule.asks()) return TR_MARK("Nobody near can be cast.");
    const auto kind = kindOf(rule);
    if (rule.who == RoleRule::Who::notPlayer && kind == any) return TR_MARK("Nobody near can take this part: it is for anyone but the player.");
    const auto builds = lang::inner("builds", bodiesOf(rule));
    if (rule.who == RoleRule::Who::anyone || (rule.who == RoleRule::Who::named && rule.people.empty())) {
        // Translators: {builds} is "a man's build", "a man's build or a giant's build".
        if (kind == build) return TR_SAY("Nobody near can take this part: it is only for someone with {builds}.", builds);
        if (kind == manBuild) return TR_SAY("Nobody near can take this part: it is only for a man with {builds}.", builds);
        if (kind == womanBuild) return TR_SAY("Nobody near can take this part: it is only for a woman with {builds}.", builds);
    }
    // Translators: {whom} is as it stands after "Who may take it:", so "a woman only", "Lyselia only, with a woman's body". Where
    // that does not fit into a sentence, end this one after "this part" and go on with "Who may take it: {whom}."
    return TR_SAY("Nobody near can take this part: it is for {whom}.", lang::inner("whom", describe(rule)));
}

// ---- Whose pack it is, and the player's own rules --------------------------------------------------------

bool noted(const shelf::Shelf& shelf, const std::string& key, From& from) {
    std::string kept;
    if (!shelf::text(shelf, key, fromName, kept) || (kept != "player" && kept != "elsewhere")) return false;
    from = kept == "player" ? From::player : From::elsewhere;
    return true;
}

From fromOf(const std::string& author, const std::string& key, const shelf::Shelf& shelf, const std::vector<std::string>& signs) {
    From from{};
    if (noted(shelf, key, from)) return from;
    const auto signature = tags::orderOf(author);
    if (signature.empty()) return From::unknown;
    return std::any_of(signs.begin(), signs.end(), [&](const std::string& s) { return tags::orderOf(s) == signature; }) ? From::player : From::elsewhere;
}

bool noteFrom(shelf::Shelf& shelf, const std::string& key, From from) {
    From before{};
    if (from == From::unknown || (noted(shelf, key, before) && (before == from || before == From::player))) return false;
    return shelf::setText(shelf, key, fromName, from == From::player ? "player" : "elsewhere");
}

bool forgetFrom(shelf::Shelf& shelf, const std::string& key) { return shelf::clear(shelf, key, fromName); }

std::vector<Part> partsOf(const Pack& pack) {
    std::vector<Part> parts;
    for (std::size_t r = 0; r < pack.roles.size(); ++r) {
        Part part;
        part.name = pack.roles[r].name;
        part.sex = roleSex(pack, r);
        part.rule = pack.roles[r].rule;
        parts.push_back(std::move(part));
    }
    return parts;
}

std::vector<Part> partsFor(std::vector<Part> parts, const std::string& key, const shelf::Shelf& shelf, From from) {
    for (auto& part : parts) part.bound = from != From::player && part.rule.locked && part.rule.asks();
    Rows rows;
    tags::listOf(shelf, key, rulesName, rows);
    if (rows.empty()) return parts;
    const auto rules = ownRules(rows);
    const auto at = placesOfRules(rules, namesOf(parts));
    for (std::size_t i = 0; i < rules.size(); ++i) {
        if (at[i] < 0 || !rules[i].known) continue;
        auto& part = parts[static_cast<std::size_t>(at[i])];
        if (part.bound) continue;
        part.rule = rules[i].rule;
        part.rule.locked = false;
        part.changed = true;
        if (const auto sex = ruleSex(part.rule); !sex.empty()) part.sex = sex;
    }
    return parts;
}

Kept setRule(Pack& pack, const std::string& key, shelf::Shelf& shelf, From from, std::size_t role, const RoleRule& wanted, std::string& why) {
    if (role >= pack.roles.size()) {
        why = TR_MARK("The pack has no such part.");
        return Kept::refused;
    }
    auto& there = pack.roles[role];
    if (from != From::player && there.rule.locked && there.rule.asks()) {
        why = from == From::unknown ? TR_MARK("The pack's author has locked who may take this part. If the pack is your own, say so first.")
                                    : TR_MARK("The pack's author has locked who may take this part.");
        return Kept::refused;
    }
    if (why = trouble(wanted); !why.empty()) return Kept::refused;
    auto rule = wanted;
    if (rule.who == RoleRule::Who::named && rule.people.empty()) rule.who = RoleRule::Who::anyone;  // nobody named yet
    Rows rows;
    const bool readable = tags::listOf(shelf, key, rulesName, rows);
    if (from == From::player) {
        there.rule = rule;
        if (dropRule(rows, pack, role)) keep(shelf, key, rulesName, rows);
        return Kept::inPack;
    }
    if (!readable) {
        why = tags::leftAlone;
        return Kept::refused;
    }
    bool changed = dropRule(rows, pack, role);
    auto own = rule;
    own.locked = false;
    auto authors = there.rule;
    authors.locked = false;
    // Set to what the author has, it is no change of the player's.
    if (ruleText(own) != ruleText(authors)) {
        rows.push_back(rowText(role, there.name, pack.roles.size(), own));
        changed = true;
    }
    if (changed) keep(shelf, key, rulesName, rows);
    return Kept::onShelf;
}

bool resetRule(const Pack& pack, const std::string& key, shelf::Shelf& shelf, std::size_t role) {
    Rows rows;
    tags::listOf(shelf, key, rulesName, rows);
    if (!dropRule(rows, pack, role)) return false;
    keep(shelf, key, rulesName, rows);
    return true;
}

// ---- Saved casts -----------------------------------------------------------------------------------------

namespace {
// One cast from its row; false when this version cannot make one of it.
bool readCast(const std::string& row, Saved& saved) {
    saved = {};
    json::Value v;
    std::string error;
    if (!json::parse(row, v, error) || !v.isObject()) return false;
    saved.name = tags::tidy(textOf(v, "name"));
    const auto* seats = v.find("seats");
    if (saved.name.empty() || !seats || !seats->isArray()) return false;
    for (const auto& s : seats->array) {
        if (!s.isObject() || saved.seats.size() >= 8) continue;
        Seat seat;
        seat.role = whole(s, "role", 0);
        seat.part = textOf(s, "part");
        const auto who = textOf(s, "who");
        seat.who = who == "player" ? Seat::Who::player : who == "person" ? Seat::Who::person : Seat::Who::open;
        if (seat.who == Seat::Who::person) {
            if (const auto* k = s.find("key"); k && k->isNumber() && k->number >= 0. && k->number <= 4294967295.) seat.person.key = static_cast<std::uint32_t>(k->number);
            seat.person.id = textOf(s, "id");
            seat.person.name = textOf(s, "name");
        }
        saved.seats.push_back(std::move(seat));
    }
    return true;
}
std::string castText(const Saved& saved) {
    std::string row = "{\"name\": " + quoted(saved.name) + ", \"seats\": [";
    for (std::size_t i = 0; i < saved.seats.size(); ++i) {
        const auto& seat = saved.seats[i];
        row += (i ? ", {\"role\": " : "{\"role\": ") + std::to_string(seat.role) + ", \"part\": " + quoted(seat.part);
        if (seat.who == Seat::Who::player) row += ", \"who\": \"player\"";
        if (seat.who == Seat::Who::person)
            row += ", \"who\": \"person\", \"key\": " + std::to_string(seat.person.key) + ", \"id\": " + quoted(seat.person.id) + ", \"name\": " + quoted(seat.person.name);
        row += "}";
    }
    return row + "]}";
}
// The row with its cast's name changed and the rest as it is written: a later version may have put more in it than is read
// here.
std::string renamed(const std::string& row, const std::string& to) {
    int depth = 0;
    bool name = false;  // the next text is the name
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (row[i] == '{' || row[i] == '[') ++depth;
        if (row[i] == '}' || row[i] == ']') --depth;
        if (row[i] != '"') continue;
        auto end = i + 1;
        while (end < row.size() && row[end] != '"') end += row[end] == '\\' ? 2 : 1;
        if (name) return row.substr(0, i) + quoted(to) + row.substr((std::min)(end + 1, row.size()));
        const auto next = row.find_first_not_of(" \t\r\n", end + 1);
        name = depth == 1 && next != row.npos && row[next] == ':' && row.compare(i, end + 1 - i, "\"name\"") == 0;
        i = end;
    }
    return row;
}
// The row of the cast of that name, `rows.size()` for none, and how many casts there are in all.
std::size_t rowOf(const Rows& rows, const std::string& name, std::size_t& casts) {
    const auto wanted = tags::fold(tags::tidy(name));
    std::size_t at = rows.size();
    casts = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        Saved saved;
        if (!readCast(rows[i], saved)) continue;
        ++casts;
        if (at == rows.size() && tags::fold(saved.name) == wanted) at = i;
    }
    return at;
}
}

std::vector<Saved> savedOf(const shelf::Shelf& shelf, const std::string& key) {
    std::vector<Saved> out;
    Rows rows;
    tags::listOf(shelf, key, savedName, rows);
    for (const auto& row : rows)
        if (Saved saved; readCast(row, saved)) out.push_back(std::move(saved));
    return out;
}

Saved savedFrom(const std::string& name, const std::vector<Part>& parts, const std::vector<Person>& people, const std::vector<int>& cast) {
    Saved saved;
    saved.name = tags::tidy(name);
    for (std::size_t r = 0; r < parts.size(); ++r) {
        Seat seat;
        seat.role = static_cast<int>(r);
        seat.part = parts[r].name;
        if (r < cast.size() && cast[r] >= 0 && static_cast<std::size_t>(cast[r]) < people.size()) {
            const auto& person = people[static_cast<std::size_t>(cast[r])];
            if (person.player) seat.who = Seat::Who::player;
            else if (auto who = named(person); who.key || !who.id.empty()) {
                seat.who = Seat::Who::person;
                seat.person = std::move(who);
            }
        }
        saved.seats.push_back(std::move(seat));
    }
    return saved;
}

bool save(shelf::Shelf& shelf, const std::string& key, const Saved& saved, std::string* why) {
    const auto no = [&](const std::string& reason) {
        if (why) *why = reason;
        return false;
    };
    auto kept = saved;
    kept.name = tags::tidy(saved.name);
    if (key.empty()) return no(TR_MARK("The pack cannot be told from others, so nothing is kept for it."));
    if (kept.name.empty()) return no(TR_MARK("A cast needs a name."));
    Rows rows;
    if (!tags::listOf(shelf, key, savedName, rows)) return no(tags::leftAlone);
    std::size_t casts = 0;
    const auto at = rowOf(rows, kept.name, casts);
    if (at < rows.size()) rows[at] = castText(kept);
    else if (casts >= mostCasts) return no(TRN_SAY(static_cast<long long>(mostCasts), "A pack has room for {n} saved cast.", "A pack has room for {n} saved casts.", {"n", mostCasts}));
    else rows.push_back(castText(kept));
    keep(shelf, key, savedName, rows);
    return true;
}

bool forget(shelf::Shelf& shelf, const std::string& key, const std::string& name) {
    Rows rows;
    tags::listOf(shelf, key, savedName, rows);
    std::size_t casts = 0;
    const auto at = rowOf(rows, name, casts);
    if (at == rows.size()) return false;
    rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(at));
    keep(shelf, key, savedName, rows);
    return true;
}

bool rename(shelf::Shelf& shelf, const std::string& key, const std::string& name, const std::string& to, std::string* why) {
    const auto no = [&](const std::string& reason) {
        if (why) *why = reason;
        return false;
    };
    const auto wanted = tags::tidy(to);
    if (wanted.empty()) return no(TR_MARK("A cast needs a name."));
    Rows rows;
    if (!tags::listOf(shelf, key, savedName, rows)) return no(tags::leftAlone);
    std::size_t casts = 0;
    const auto at = rowOf(rows, name, casts);
    if (at == rows.size()) return no(TR_SAY("There is no saved cast called \"{name}\" any more.", {"name", tags::tidy(name)}));
    if (const auto other = rowOf(rows, wanted, casts); other != rows.size() && other != at) return no(TR_SAY("There is a saved cast called \"{name}\" already.", {"name", wanted}));
    Saved saved;
    readCast(rows[at], saved);
    if (saved.name == wanted) return true;
    rows[at] = renamed(rows[at], wanted);
    keep(shelf, key, savedName, rows);
    return true;
}

Loaded load(const Saved& saved, const std::vector<Part>& parts, const std::vector<Person>& people) {
    using State = Loaded::Seat::State;
    Loaded out;
    out.cast.assign(parts.size(), -1);
    std::vector<std::string> names;
    for (std::size_t r = 0; r < parts.size(); ++r) {
        names.push_back(parts[r].name);
        out.seats.push_back({static_cast<int>(r), parts[r].name, {}, State::open, {}, {}});
    }
    std::vector<std::pair<int, std::string>> kept;
    for (const auto& seat : saved.seats) kept.emplace_back(seat.role, seat.part);
    const auto at = places(kept, names);
    std::vector<bool> used(people.size(), false);
    // The player's own part first, so a seat that names a character the player is now playing does not take it from them.
    for (const bool player : {true, false})
        for (std::size_t i = 0; i < saved.seats.size(); ++i) {
            const auto& seat = saved.seats[i];
            if (seat.who == Seat::Who::open || (seat.who == Seat::Who::player) != player) continue;
            // Translators: begins a sentence: "The player is not near."
            const auto who = player ? std::string(TR_MARK("The player")) : nameOf(seat.person);
            if (at[i] < 0) {
                out.seats.push_back({-1, seat.part, who, State::gone, TR_SAY("The pack has no part \"{part}\" any more.", {"part", seat.part}), seat.person});
                out.whole = false;
                continue;
            }
            auto& result = out.seats[static_cast<std::size_t>(at[i])];
            const auto& part = parts[static_cast<std::size_t>(at[i])];
            result.who = who;
            result.person = seat.person;
            // The surest first, then the nearest, as they come.
            std::vector<std::pair<int, std::size_t>> found;
            bool busy = false;
            for (std::size_t p = 0; p < people.size(); ++p) {
                const int sure = player ? (people[p].player ? 3 : 0) : same(seat.person, people[p]);
                if (!sure) continue;
                if (used[p]) busy = true;
                else found.emplace_back(sure, p);
            }
            std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            result.state = State::absent;
            // Translators: {who} is somebody's name, or "The player".
            result.why = busy ? TR_SAY("{who} has another part in this cast.", lang::inner("who", who)) : TR_SAY("{who} is not near.", lang::inner("who", who));
            for (const auto& [sure, p] : found) {
                const auto answer = mayTake(part, people[p]);
                if (answer.yes()) {
                    out.cast[static_cast<std::size_t>(at[i])] = static_cast<int>(p);
                    used[p] = true;
                    result.state = State::filled;
                    result.why.clear();
                    break;
                }
                // Several of one character near: one still to be drawn may yet do where the first may not.
                const auto state = answer.verdict == Verdict::notYet ? State::waiting : State::refused;
                if (result.state == State::absent || (result.state == State::refused && state == State::waiting)) {
                    result.state = state;
                    result.why = answer.why;
                }
            }
            out.whole = out.whole && result.state == State::filled;
        }
    return out;
}

}
