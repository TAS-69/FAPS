#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "cast_panel.h"

#include "library_panel.h"
#include "skin.h"
#include "studio.h"
#include "words.h"

#include "../core/children.h"
#include "../core/pack.h"
#include "../core/rig.h"
#include "../core/tags.h"
#include "../game/pose.h"
#include "../game/stage.h"
#include "../overlay/core/log.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

namespace faps::ui {
namespace {

using cast::Person;
using skin::bad;
using skin::gold;
using skin::good;
using skin::quiet;
using Verdict = cast::Answer::Verdict;

using Clock = unsigned long long;  // milliseconds, GetTickCount64

struct Panel {
    // The people near, as last looked at, and when.
    std::vector<Person> people;
    std::vector<std::uintptr_t> actors;
    std::map<std::uintptr_t, bool> offered;
    Clock lookedAt = 0;
    std::uint64_t stamp = 0;
    bool asked = false, askedAll = false;  // of those who may be cast, whether they are grown; and of everyone
    // The game's answers about who is grown, and when each was first asked.
    struct Grown { std::string id; Person::Grown answer = Person::Grown::unknown; Clock at = 0, since = 0; };
    std::map<std::uintptr_t, Grown> grown;
    // A part is kept open for somebody who is being measured just now (castFill), and a play that waits for it (castReady).
    bool looking = false;
    Clock triedAt = 0;
    struct Play { bool waits = false, now = false; double from = -1.; std::filesystem::path pack; Clock until = 0; };
    Play play;

    // The chosen pack's parts as they stand for the player.
    std::vector<cast::Part> parts;
    std::filesystem::path partsOf;
    Clock partsAt = 0;

    // Who has each part, or whom it waits for while they are away: Studio::castKey has only their number. And whether the
    // game has said that they are grown, which it has not of somebody from a saved cast who has not come yet.
    struct Held { RoleRule::Person who; bool grown = false; };
    std::vector<Held> held;
    // What happened to a part that the player should know: somebody let go of, somebody missing from a saved cast. In
    // English, as the rest of what is told here and kept: drawn with lang::shown.
    struct Word { std::string text; Clock until = 0; };
    std::vector<Word> words;

    // A part's list while it is open: the order it opened in, and who could not be chosen then.
    std::vector<std::uintptr_t> order, refused, unseen;
    struct Row { std::string text, name, id, called; Clock goneAt = 0; };
    std::map<std::uintptr_t, Row> rows;  // as it last had each of them, and since when they are gone
    Clock openedAt = 0;
    // Those near who share a name, in the order they were met: the game has several people of one kind, and names them alike.
    std::map<std::string, std::vector<std::uintptr_t>> alike;

    std::filesystem::path about;  // the pack Who may take part or Saved casts was opened for
    // Who may take part.
    std::vector<bool> naming;
    std::string ruleWhy;
    // Saved casts.
    std::string castName, castWhy, renaming, renamed;
    bool castWhyBad = false;
};
Panel& panel() {
    static Panel p;
    return p;
}

// What the player calls whoever they are playing: "Player (Damiane)".
std::string playerLabel(const Character& c) {
    const char* who = playableName(c.key);
    return who ? TRF("Player ({name})", {"name", who}) : std::string(TR("Player"));
}

// Whose parts a character takes: as chosen in their Body panel, else by the body the game draws them with (a mod that
// gives a man a woman's body gives them a woman's parts), else by the game's own id for them (NHW_ a woman, NPDM_ a
// man: cast::idSex). Empty when nothing says: any part suits them.
std::string playedSex(const Character& c, const std::string& model) {
    if (auto chosen = library::playsAs(c.id); !chosen.empty()) return chosen;
    if (auto body = bodySex(model); !body.empty()) return body;
    if (const std::string sex = skeletonSex(grownsBuild(c.id)); !sex.empty()) return sex;
    return cast::idSex(c.id);
}

// Whether the game says someone is grown. Asking has them watched until they are drawn and measured, so it is asked only
// about those who may be cast, and an answer is kept a while: watched no more, they cost nothing.
Person::Grown grownOf(const Character& c, bool ask) {
    constexpr Clock kept = 30000;
    using Grown = Person::Grown;
    auto& all = panel().grown;
    const auto now = GetTickCount64();
    const auto had = all.find(c.actor);
    const bool same = had != all.end() && had->second.id == c.id;
    if (same && had->second.answer != Grown::unknown && now - had->second.at < kept) return had->second.answer;
    // Known by who they are, they need no look, so there is nothing to spare the game by not asking.
    if (!ask && !*grownsBuild(c.id)) return same ? had->second.answer : Grown::unknown;
    const int answer = stage::castable(c.actor);
    auto grown = answer > 0 ? Grown::yes : answer < 0 ? Grown::unknown : Grown::no;
    // It says no as well of somebody who has just left the world, and of whoever is played by now (switched to since the list
    // was made): no word on whether they are grown.
    if (std::string id; grown == Grown::no && (!actorAlive(c.actor) || c.actor == playerActor() || !characterId(c.actor, id))) grown = Grown::unknown;
    // Measured once, they are known: the game's own answer is forgotten when nobody has asked for a few minutes.
    if (grown == Grown::unknown && same) grown = had->second.answer;
    const auto since = same ? had->second.since : now;
    if (all.size() > 512)
        for (auto it = all.begin(); it != all.end();) it = now - it->second.at > kept ? all.erase(it) : std::next(it);
    all[c.actor] = {c.id, grown, now, since};
    return grown;
}

// Whether somebody may have a part at all as far as their size goes: the game has said that they are grown. Until it has
// they get none, by themselves or by hand. A child's id does not always say so, and a scene would bring them to its place
// before it could measure them.
bool known(const Person& person) { return person.player || person.grown == Person::Grown::yes; }

// Whether somebody not measured yet may be at any moment. Drawn, they are measured within a frame or two of being asked
// about; after this long the game is not drawing them, and nobody can say how long that will be.
bool stillLooking(std::uintptr_t actor) {
    constexpr Clock patience = 1500;
    const auto& all = panel().grown;
    const auto found = all.find(actor);
    return found != all.end() && found->second.answer == Person::Grown::unknown && GetTickCount64() - found->second.since < patience;
}

Person personOf(const Character& c, bool offered, bool ask) {
    Person person;
    const char* played = c.player ? playableName(c.key) : nullptr;
    person.name = played ? played : c.name;
    person.id = c.id;
    person.key = c.key;
    person.player = c.player;
    askBody(c.actor);
    const auto model = bodyOf(c.actor);
    person.sex = playedSex(c, model);
    person.body = model.empty() ? grownsBuild(c.id) : cast::bodyOf(model);
    person.offered = offered;
    if (!c.player) person.grown = grownOf(c, ask);
    return person;
}

std::uint64_t stampOf(const std::vector<Person>& people, const std::vector<std::uintptr_t>& actors) {
    // Added up, so that people passing each other in the list, who is nearer now, change nothing.
    std::uint64_t sum = people.size();
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto& p = people[i];
        std::uint64_t one = 1469598103934665603ull;
        const auto mix = [&](std::uint64_t v) { one = (one ^ v) * 1099511628211ull; };
        mix(actors[i]);
        mix(p.key);
        mix(p.player);
        mix(static_cast<std::uint64_t>(p.grown));
        for (const char c : p.sex) mix(static_cast<unsigned char>(c));
        mix('/');
        for (const char c : p.body) mix(static_cast<unsigned char>(c));
        sum += one ^ (one >> 29);
    }
    return sum;
}

// Numbers those near who share a name. A number stays with its person while they are near or have a part; whoever comes
// after they have gone gets it, as the game brings one person back as another actor. (A part that follows somebody to
// another actor takes their number along: sameCharacter.)
void tellApart() {
    auto& s = studio();
    auto& alike = panel().alike;
    const auto here = [&](std::uintptr_t who) {
        return std::any_of(s.nearby.begin(), s.nearby.end(), [&](const Character& c) { return c.actor == who; }) || std::find(s.cast.begin(), s.cast.end(), who) != s.cast.end();
    };
    for (const auto& c : s.nearby) {
        if (c.player) continue;
        auto& of = alike[c.name];
        if (std::find(of.begin(), of.end(), c.actor) != of.end()) continue;
        const auto free = std::find_if(of.begin(), of.end(), [&](std::uintptr_t who) { return !here(who); });
        if (free == of.end()) of.push_back(c.actor);
        else *free = c.actor;
    }
    for (auto at = alike.begin(); at != alike.end();) at = std::none_of(at->second.begin(), at->second.end(), here) ? alike.erase(at) : std::next(at);
}

// What somebody is called in a part's box and in its list: the second beggar near is "Beggar (2)".
std::string called(std::uintptr_t actor, const std::string& name) {
    const auto of = panel().alike.find(name);
    if (of == panel().alike.end()) return name;
    const auto at = std::find(of->second.begin(), of->second.end(), actor);
    return at == of->second.end() || at == of->second.begin() ? name : name + " (" + std::to_string(at - of->second.begin() + 1) + ")";
}

// Looks at everyone near. Who is grown is asked only about those it matters for: whoever is cast, those who may be while
// there is a part to cast or `ask` says so, and with `all`, while a list is open where any of them may be chosen, everyone.
void look(const std::function<bool(const Character&)>& offered, bool all, bool ask) {
    auto& s = studio();
    auto& p = panel();
    std::vector<Person> people;
    std::vector<std::uintptr_t> actors;
    std::map<std::uintptr_t, bool> may;
    for (const auto& c : s.nearby) {
        noteText(c.name);
        const bool is = offered(c);
        const bool cast = std::find(s.cast.begin(), s.cast.end(), c.actor) != s.cast.end();
        people.push_back(personOf(c, is, all || cast || (is && ask)));
        // Out of sight, where they cannot be measured, nobody is cast unasked. Somebody being measured is, as far as the
        // others are concerned: who gets which part must not turn on who was drawn a frame sooner (castFill).
        if (!cast && !known(people.back()) && !stillLooking(c.actor)) people.back().offered = false;
        actors.push_back(c.actor);
        may[c.actor] = is;
    }
    p.people = std::move(people);
    p.actors = std::move(actors);
    p.offered = std::move(may);
    tellApart();
    p.lookedAt = GetTickCount64();
    p.asked = all || ask;
    p.askedAll = all;
    p.stamp = stampOf(p.people, p.actors);
}

const std::vector<Person>& peopleNow(bool all, bool ask = false) {
    auto& s = studio();
    auto& p = panel();
    ask |= !s.draft.roles.empty();
    const bool same = p.actors.size() == s.nearby.size() && std::equal(p.actors.begin(), p.actors.end(), s.nearby.begin(), [](std::uintptr_t a, const Character& c) { return a == c.actor; });
    if (!same || (ask && !p.asked) || (all && !p.askedAll) || GetTickCount64() - p.lookedAt >= (all ? 250u : 1000u)) {
        // Who is offered is for the window to say (castPeople): as it last did, and for somebody new by how near they are.
        const auto before = p.offered;
        look([&](const Character& c) {
            const auto had = before.find(c.actor);
            return c.player || (had != before.end() ? had->second : c.distance < 12.f);
        }, all, ask);
    }
    return p.people;
}

std::string chosenKey() {
    const auto& s = studio();
    return s.chosen.empty() ? std::string() : packKey({s.chosen, s.draft});
}

// The parts as they stand for this player. The Studio may be changing the draft: looked at anew a few times a second for
// what is drawn, and each time for casting.
const std::vector<cast::Part>& partsNow(bool fresh = false) {
    auto& s = studio();
    auto& p = panel();
    const auto now = GetTickCount64();
    if (fresh || p.partsOf != s.chosen || p.parts.size() != s.draft.roles.size() || now - p.partsAt > 200) {
        if (p.partsOf != s.chosen) {
            p.words.clear();
            p.held.clear();
            p.looking = false;
            p.naming.clear();
            p.ruleWhy.clear();
            p.castWhy.clear();
            p.renaming.clear();
        }
        static const shelf::Shelf none;
        p.parts = cast::partsFor(cast::partsOf(s.draft), chosenKey(), panelShelf() ? *panelShelf() : none, packFrom(s.chosen));
        p.partsOf = s.chosen;
        p.partsAt = now;
        p.words.resize(p.parts.size());
        p.held.resize(p.parts.size());
        p.naming.resize(p.parts.size(), false);
    }
    return p.parts;
}

// Tells of a part, for as long as it takes to read.
void tellOf(std::size_t role, std::string text, Clock forMs = 12000) {
    auto& words = panel().words;
    if (words.size() <= role) words.resize(role + 1);
    noteText(text);
    words[role] = {std::move(text), GetTickCount64() + forMs};
}

const Character* nearby(std::uintptr_t actor) {
    const auto& all = studio().nearby;
    const auto found = std::find_if(all.begin(), all.end(), [&](const Character& c) { return c.actor == actor && actor; });
    return found == all.end() ? nullptr : &*found;
}

// Who has a part or is waited for, when that is known; null when it is not, or not of whoever Studio::castKey is about now.
const RoleRule::Person* heldBy(std::size_t role) {
    const auto& s = studio();
    const auto& held = panel().held;
    return role < held.size() && role < s.castKey.size() && held[role].who.key && held[role].who.key == s.castKey[role] ? &held[role].who : nullptr;
}

// The name of whoever a part waits for: chosen by hand, and gone from the lists.
std::string waitingFor(std::size_t role) {
    const auto& s = studio();
    if (role >= s.cast.size() || role >= s.picked.size() || role >= s.castKey.size() || s.cast[role] || !s.picked[role] || !s.castKey[role]) return {};
    const auto* who = heldBy(role);
    // Translators: stands where somebody's name would: "Waiting for somebody".
    return !who || who->name.empty() ? std::string(TR("somebody")) : who->name;
}

void tellStage() {
    auto& s = studio();
    for (std::size_t i = 0; i < s.cast.size(); ++i) stage::setCast(i, s.castOf(i));
}

void choosePerson(std::size_t role, std::uintptr_t actor) {
    auto& s = studio();
    s.cast.resize(s.draft.roles.size());
    s.picked.resize(s.draft.roles.size(), false);
    for (std::size_t other = 0; other < s.cast.size(); ++other)
        if (s.cast[other] == actor) {  // Nobody plays two parts.
            s.cast[other] = 0;
            s.picked[other] = false;
        }
    s.cast[role] = actor;
    s.picked[role] = true;
    // At once, not at the next look round: walking off before that, they are who the part waits for, not whoever had it.
    auto& p = panel();
    if (role < s.castKey.size()) s.castKey[role] = 0;
    for (std::size_t i = 0; i < p.actors.size(); ++i)
        if (p.actors[i] == actor && role < s.castKey.size() && role < p.held.size()) {
            s.castKey[role] = p.people[i].key;
            p.held[role] = {cast::named(p.people[i]), known(p.people[i])};
        }
    if (role < p.words.size()) p.words[role] = {};
    tellStage();
}

// Sets a part's rule, where the pack's owner says: into the pack when it is the player's own, else on their shelf.
void setRule(std::size_t role, const RoleRule& rule) {
    auto& s = studio();
    auto& p = panel();
    p.ruleWhy.clear();
    if (!shelfReady() || !panelShelf()) return;
    const auto key = chosenKey();
    const bool had = shelf::has(*panelShelf(), key, "cast.rules");
    auto pack = s.draft;
    switch (cast::setRule(pack, key, *panelShelf(), packFrom(s.chosen), role, rule, p.ruleWhy)) {
    case cast::Kept::refused: return;
    case cast::Kept::inPack:
        s.remember();
        s.draft = std::move(pack);
        s.changed();
        s.save();
        if (had) shelfChanged(key);
        break;
    case cast::Kept::onShelf: shelfChanged(key); break;
    }
    partsNow(true);
    // Whoever may not have the part now gives it up, and somebody who may takes it. A scene keeps those it has.
    if (!s.scene.open) s.fillCast();
}

bool sameOne(const RoleRule::Person& a, const RoleRule::Person& b) { return a.key == b.key && _stricmp(a.id.c_str(), b.id.c_str()) == 0; }
bool sameName(const std::string& a, const std::string& b) { return tags::fold(a) == tags::fold(b); }

// A rule as it is shown. Somebody it names who shares that name with another it names, or with another near, has the game's
// own name for them beside it: "Guard only" says nothing where two guards stand. Only for showing, never to be kept.
RoleRule shown(RoleRule rule) {
    if (rule.who != RoleRule::Who::named) return rule;
    const auto named = rule.people;
    for (std::size_t i = 0; i < named.size(); ++i) {
        const auto& who = named[i];
        if (who.id.empty() || who.name.empty()) continue;
        const bool twice = std::any_of(named.begin(), named.end(), [&](const RoleRule::Person& o) { return !sameOne(o, who) && sameName(o.name, who.name); }) ||
                           std::any_of(panel().people.begin(), panel().people.end(), [&](const Person& o) { return !cast::isThem(who, o) && sameName(o.name, who.name); });
        if (twice) rule.people[i].name = who.name + " (" + who.id + ")";
    }
    return rule;
}
cast::Part shown(cast::Part part) {
    part.rule = shown(std::move(part.rule));
    return part;
}

std::string metresOf(float distance) {
    char metres[16];
    std::snprintf(metres, sizeof metres, "%.0f", distance);
    return metres;
}

std::string capital(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] -= 'a' - 'A';
    return text;
}

// ---- Who may take part -----------------------------------------------------------------------------------

void namedPeople(std::size_t role, const cast::Part& part) {
    auto& s = studio();
    auto& p = panel();
    auto rule = part.rule;
    if (rule.who != RoleRule::Who::named) {
        rule.who = RoleRule::Who::named;
        rule.people.clear();
    }
    // Those named already first, near or not; then everyone near who may be cast at all. How far off they are tells one
    // guard from another, as in the cast's own list.
    struct One { RoleRule::Person who; bool on; const Character* here; };
    std::vector<One> list;
    for (const auto& who : rule.people) list.push_back({who, true, nullptr});
    const auto& people = peopleNow(true);
    bool unseen = false;
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto who = cast::named(people[i]);
        const auto* here = nearby(p.actors[i]);
        if ((!who.key && who.id.empty()) || !here) continue;
        if (!known(people[i])) {
            unseen |= !stillLooking(p.actors[i]);
            continue;
        }
        const auto had = std::find_if(list.begin(), list.end(), [&](const One& one) { return sameOne(one.who, who); });
        if (had == list.end()) list.push_back({who, false, here});
        else if (!had->here) had->here = here;
    }
    const auto label = [&](const One& one) {
        const auto& name = one.who.name.empty() ? one.who.id : one.who.name;
        const bool twice = !one.who.id.empty() && std::count_if(list.begin(), list.end(), [&](const One& o) { return sameName(o.who.name, one.who.name); }) > 1;
        // Translators: {id} is the game's own name for somebody, beside a name that others have too.
        if (!one.here) return twice ? TRF("{name}  (not near, {id})", {"name", name}, {"id", one.who.id}) : TRF("{name}  (not near)", {"name", name});
        if (one.here->player) return playerLabel(*one.here);
        const auto metres = metresOf(one.here->distance);
        return twice ? TRF("{name}  ({metres} m, {id})", {"name", name}, {"metres", metres}, {"id", one.who.id}) : TRF("{name}  ({metres} m)", {"name", name}, {"metres", metres});
    };
    ImGui::TextColored(quiet, TR("Tick everyone who may have it."));
    const float line = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("people", {0, (std::min)(static_cast<float>((std::max)(list.size(), std::size_t{1})) * line + ImGui::GetStyle().WindowPadding.y * 2.f, 170.f * s.scale)}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        if (list.empty()) ImGui::TextColored(quiet, TR("Nobody is near."));
        for (std::size_t i = 0; i < list.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            bool on = list[i].on;
            if (ImGui::Checkbox((label(list[i]) + "###one").c_str(), &on)) {
                if (on) rule.people.push_back(list[i].who);
                else rule.people.erase(std::remove_if(rule.people.begin(), rule.people.end(), [&](const RoleRule::Person& o) { return sameOne(o, list[i].who); }), rule.people.end());
                p.naming[role] = true;
                setRule(role, rule);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    if (unseen) ImGui::TextColored(quiet, TR("Somebody near is not listed: turn the camera to them first."));
}

void ruleRow(std::size_t role) {
    auto& s = studio();
    auto& p = panel();
    const auto part = p.parts[role];  // a copy: setting a rule looks at them again
    const auto from = packFrom(s.chosen);
    ImGui::PushID(static_cast<int>(role));
    // The whole name: ImGui's own heading would leave out what comes after two # in it.
    const auto name = part.name.empty() ? TRF("Part {n}", {"n", role + 1}) : part.name;
    ImGui::SeparatorTextEx(0, name.c_str(), name.c_str() + name.size(), 0.f);
    if (part.bound) {
        // Translators: {rule} is whom a part is for: "the player only", "a woman only", "Lyselia or Marius only".
        ImGui::TextWrapped("%s", TRF("Who may take it: {rule}.", {"rule", lang::shown(cast::describe(shown(part.rule)))}).c_str());
        ImGui::TextColored(quiet, TR("The pack's author has locked this."));
        ImGui::PopID();
        return;
    }
    static const char* const whos[]{TR_MARK("Anyone"), TR_MARK("The player only"), TR_MARK("Anyone but the player"), TR_MARK("People I choose")};
    int who = static_cast<int>(part.rule.who);
    if (part.rule.who == RoleRule::Who::named && part.rule.people.empty()) who = 0;
    if (p.naming[role]) who = 3;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (combo("##whom", &who, whos)) {
        p.naming[role] = who == 3;
        auto rule = part.rule;
        rule.who = static_cast<RoleRule::Who>(who);
        if (who != 3) {
            rule.people.clear();
            setRule(role, rule);
        } else if (part.rule.who != RoleRule::Who::anyone && part.rule.who != RoleRule::Who::named) {
            rule.who = RoleRule::Who::anyone;  // nobody is chosen yet, and the last choice no longer stands
            setRule(role, rule);
        }
    }
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .5f;
    static const char* const sexes[]{TR_MARK("Men and women"), TR_MARK("Men only"), TR_MARK("Women only")};
    int sex = part.rule.sex == "male" ? 1 : part.rule.sex == "female" ? 2 : 0;
    ImGui::SetNextItemWidth(half);
    if (combo("##sex", &sex, sexes)) {
        auto rule = part.rule;
        rule.sex = sex == 1 ? "male" : sex == 2 ? "female" : "";
        setRule(role, rule);
    }
    tip(TR("By the body the game draws them with, or Plays in their Body panel."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(half);
    std::string builds = TR("Any build");
    if (part.rule.bodies.size() == 1) builds = capital(lang::shown(cast::buildOf(part.rule.bodies[0])));
    else if (part.rule.bodies.size() > 1) builds = TRNF(static_cast<long long>(part.rule.bodies.size()), "{n} build", "{n} builds", {"n", part.rule.bodies.size()});
    if (ImGui::BeginCombo("##builds", builds.c_str())) {
        for (const auto& body : cast::bodiesFor(part.rule)) {
            auto rule = part.rule;
            const auto at = std::find(rule.bodies.begin(), rule.bodies.end(), body);
            bool on = at != rule.bodies.end();
            if (ImGui::Checkbox((capital(lang::shown(cast::buildOf(body))) + "###" + body).c_str(), &on)) {
                if (on) rule.bodies.push_back(body);
                else rule.bodies.erase(at);
                setRule(role, rule);
            }
        }
        ImGui::EndCombo();
    }
    tip(TR("Goblins, dwarves and orcs have a man's or a woman's build; trolls and ogres a giant's."));
    if (who == 3) namedPeople(role, part);
    if (from == cast::From::player) {
        bool locked = part.rule.locked;
        ImGui::BeginDisabled(!part.rule.asks());
        if (ImGui::Checkbox(TRL("Locked for whoever installs it"), &locked)) {
            auto rule = part.rule;
            rule.locked = locked;
            setRule(role, rule);
        }
        ImGui::EndDisabled();
        if (part.rule.asks()) tip(TR("Those you share the pack with cannot change who may take this part. Not locked, they can."));
    } else if (part.changed) {
        const auto theirs = cast::describe(shown(s.draft.roles[role].rule));
        ImGui::PushTextWrapPos(0.f);
        // Translators: {rule} is whom a part is for: "the player only", "a woman only", "Lyselia or Marius only".
        ImGui::TextColored(quiet, "%s", theirs.empty() ? TR("This is your own rule. The pack's author lets anyone have the part.")
                                                       : TRF("This is your own rule. The pack's author has: {rule}.", {"rule", lang::shown(theirs)}).c_str());
        ImGui::PopTextWrapPos();
        if (skin::button(TRL("Back to the author's")) && shelfReady() && panelShelf()) {
            p.naming[role] = false;
            if (const auto key = chosenKey(); cast::resetRule(s.draft, key, *panelShelf(), role)) shelfChanged(key);
            partsNow(true);
            if (!s.scene.open) s.fillCast();
        }
    }
    ImGui::PopID();
}

// The two popups below are about the pack they were opened for. Another one can come on show under them - an import that is
// done - and what was meant for the first must not go to it.
bool stillAbout() {
    if (panel().about == studio().chosen) return true;
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return false;
}

void rulesPopup() {
    auto& s = studio();
    auto& p = panel();
    const auto screen = ImGui::GetIO().DisplaySize;
    const float wide = widthOf("cast rules", 380.f) * s.scale;
    ImGui::SetNextWindowSizeConstraints({wide, 0}, {wide, (std::max)(200.f, screen.y - 16.f)});
    if (!ImGui::BeginPopup("cast rules") || !stillAbout()) return;
    keepOnScreen();
    if (ImGui::IsWindowAppearing()) {
        p.naming.assign(p.parts.size(), false);
        p.ruleWhy.clear();
    }
    const auto from = packFrom(s.chosen);
    ImGui::PushTextWrapPos(0.f);
    if (from == cast::From::player) ImGui::TextColored(quiet, TR("This pack is yours: what you set here is written into it, and goes with it when you share it."));
    else ImGui::TextColored(quiet, TR("What you set here stays with you, in bin64\\FAPS\\Library.json. The pack is not changed."));
    if (!p.ruleWhy.empty()) ImGui::TextColored(bad, "%s", lang::shown(p.ruleWhy).c_str());
    ImGui::PopTextWrapPos();
    for (std::size_t role = 0; role < p.parts.size(); ++role) ruleRow(role);
    if (from != cast::From::player) {
        ImGui::Separator();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(quiet, TR("Did you make or import this pack yourself? Say so, and your rules are written into it."));
        ImGui::PopTextWrapPos();
        if (skin::button(TRL("This pack is mine"))) {
            // The question takes this one's place: it is asked over the list, as it is from there.
            askMine({s.chosen});
            ImGui::CloseCurrentPopup();
        }
    }
    shelfLine();
    noteWidth("cast rules");
    ImGui::EndPopup();
}

// ---- Saved casts -----------------------------------------------------------------------------------------

std::string seatsWord(const cast::Saved& saved) {
    std::string out;
    for (const auto& seat : saved.seats) {
        if (seat.who == cast::Seat::Who::open) continue;
        const auto who = seat.who == cast::Seat::Who::player ? std::string(TR("the player")) : seat.person.name.empty() ? seat.person.id : seat.person.name;
        out += (out.empty() ? "" : "\n") + seat.part + ": " + who;
    }
    return out;
}

// The cast as it stands, to be kept. Somebody a part waits for is in it too: they are who was chosen.
cast::Saved castNow(const std::string& name) {
    auto& s = studio();
    auto& p = panel();
    const auto& people = peopleNow(false);
    std::vector<int> seats(p.parts.size(), -1);
    for (std::size_t r = 0; r < seats.size() && r < s.cast.size(); ++r)
        for (std::size_t i = 0; i < p.actors.size(); ++i)
            if (s.cast[r] && p.actors[i] == s.cast[r]) seats[r] = static_cast<int>(i);
    auto saved = cast::savedFrom(name, p.parts, people, seats);
    for (std::size_t r = 0; r < saved.seats.size(); ++r)
        if (const auto* who = heldBy(r); who && saved.seats[r].who == cast::Seat::Who::open && !waitingFor(r).empty()) {
            saved.seats[r].who = cast::Seat::Who::person;
            saved.seats[r].person = *who;
        }
    return saved;
}

void loadCast(const cast::Saved& saved) {
    using State = cast::Loaded::Seat::State;
    auto& s = studio();
    auto& p = panel();
    const auto parts = partsNow(true);
    const auto& people = peopleNow(true);
    const auto loaded = cast::load(saved, parts, people);
    s.cast.assign(parts.size(), 0);
    s.picked.assign(parts.size(), false);
    s.castAs.assign(parts.size(), {});
    s.castKey.assign(parts.size(), 0);
    s.castLostAt.assign(parts.size(), 0);
    p.words.assign(parts.size(), {});
    p.held.assign(parts.size(), {});
    std::string gone;
    std::vector<std::size_t> wanted;  // the parts the saved cast has somebody for
    for (const auto& seat : loaded.seats) {
        if (seat.role < 0) {
            gone = lang::joined(gone, seat.why);
            continue;
        }
        if (seat.state == State::open) continue;
        const auto role = static_cast<std::size_t>(seat.role);
        wanted.push_back(role);
        const int at = loaded.cast[role];
        const auto person = at >= 0 ? cast::named(people[static_cast<std::size_t>(at)]) : seat.person;
        if (at >= 0 && known(people[static_cast<std::size_t>(at)])) {
            s.cast[role] = p.actors[static_cast<std::size_t>(at)];
            s.castKey[role] = person.key;
            s.picked[role] = true;
            p.held[role] = {person, true};
            continue;
        }
        // Not near, or not measured yet: the part waits for them, as it does for somebody who walked off, until they come
        // or the player chooses somebody else. For them alone (castFollows): their number may be somebody else's by now.
        // Somebody who may not take it, or whom nothing tells apart, is only told of.
        if (seat.state != State::refused && person.key) {
            s.castKey[role] = person.key;
            s.picked[role] = true;
            p.held[role] = {person, false};
            noteText(person.name);
        } else tellOf(role, seat.state == State::refused ? TR_SAY("{who} was left out. {why}", lang::inner("who", seat.who), lang::inner("why", seat.why)) : seat.why, 30000);
    }
    s.fillCast();
    const bool whole = gone.empty() && std::all_of(wanted.begin(), wanted.end(), [&](std::size_t role) {
        return s.picked[role] && s.cast[role];
    });
    p.castWhyBad = !whole;
    p.castWhy = lang::joined(whole ? TR_SAY("Everyone in \"{cast}\" has their part.", {"cast", saved.name}) : TR_SAY("\"{cast}\" is not whole: see the parts it is missing.", {"cast", saved.name}), gone);
    noteText(p.castWhy);
    tellStage();
}

void savedPopup() {
    auto& s = studio();
    auto& p = panel();
    const auto screen = ImGui::GetIO().DisplaySize;
    const float across = widthOf("saved casts", 440.f) * s.scale;
    ImGui::SetNextWindowSizeConstraints({across, 0}, {across, (std::max)(200.f, screen.y - 16.f)});
    if (!ImGui::BeginPopup("saved casts") || !stillAbout()) return;
    keepOnScreen();
    if (ImGui::IsWindowAppearing()) {
        p.castName.clear();
        p.castWhy.clear();
        p.renaming.clear();
    }
    const auto key = chosenKey();
    if (!panelShelf()) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(quiet, TR("Your saved casts cannot be read just now: another program may have Library.json (bin64\\FAPS) open. It is tried again until it works."));
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
        return;
    }
    const auto casts = cast::savedOf(*panelShelf(), key);
    const auto done = [&](bool changed, const std::string& why, const std::string& what) {
        if (changed) shelfChanged(key);
        p.castWhyBad = !changed || shelfUnwritten();
        p.castWhy = changed ? what : why;
        // Not in the file: "saved" by itself would be believed.
        if (changed && shelfUnwritten()) p.castWhy = lang::joined(p.castWhy, TR_MARK("It holds until you close the game: Library.json cannot be written just now. That is tried again until it works."));
        noteText(p.castWhy);
    };
    if (casts.empty()) ImGui::TextColored(quiet, TR("No cast is saved for this pack yet."));
    else {
        ImGui::TextColored(quiet, TR("Click a cast to put everyone in their parts."));
        const float line = ImGui::GetFrameHeightWithSpacing(), width = skin::buttonWidth(TRL("Rename")) + skin::buttonWidth(TRL("Remove")) + ImGui::GetStyle().ItemSpacing.x * 2.f;
        if (ImGui::BeginChild("casts", {0, (std::min)(static_cast<float>(casts.size()) * line + ImGui::GetStyle().WindowPadding.y * 2.f, 230.f * s.scale)}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened))
            for (std::size_t i = 0; i < casts.size(); ++i) {
                const auto& one = casts[i];
                noteText(one.name);
                ImGui::PushID(static_cast<int>(i));
                if (p.renaming == one.name) {
                    ImGui::SetNextItemWidth((std::max)(40.f, ImGui::GetContentRegionAvail().x - width));
                    inputText("##rename", p.renamed, TR("Name"));
                    const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
                    ImGui::SameLine();
                    if (skin::button(TRL("Rename"), {0, 0}, skin::Candy::coral) || entered) {
                        std::string why;
                        const bool did = shelfReady() && cast::rename(*panelShelf(), key, one.name, p.renamed, &why);
                        done(did, why, TR_MARK("Renamed."));
                        if (did) p.renaming.clear();
                    }
                    ImGui::SameLine();
                    if (skin::button(TRL("Keep it"))) p.renaming.clear();
                } else {
                    // The name is drawn over a row that has no text of its own, so all of it is there whatever is in it.
                    const float wide = (std::max)(40.f, ImGui::GetContentRegionAvail().x - width);
                    ImGui::AlignTextToFramePadding();
                    const ImVec2 from{ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + ImGui::GetStyle().FramePadding.y};
                    if (ImGui::Selectable("##cast", false, ImGuiSelectableFlags_NoAutoClosePopups, {wide, 0})) loadCast(one);
                    const auto name = cutToFit(one.name, wide - ImGui::GetStyle().ItemSpacing.x);
                    const auto seats = seatsWord(one);
                    if (const auto about = name == one.name ? seats : seats.empty() ? one.name : one.name + "\n" + seats; !about.empty()) tip(about.c_str());
                    ImGui::RenderText(from, name.c_str(), name.c_str() + name.size(), false);
                    ImGui::SameLine();
                    if (skin::button(TRL("Rename"))) {
                        p.renaming = p.renamed = one.name;
                        p.castWhy.clear();
                    }
                    ImGui::SameLine();
                    if (skin::button(TRL("Remove"))) done(shelfReady() && cast::forget(*panelShelf(), key, one.name), {}, TR_SAY("\"{cast}\" is removed.", {"cast", one.name}));
                }
                ImGui::PopID();
            }
        ImGui::EndChild();
    }
    ImGui::Spacing();
    const bool anyone = std::any_of(s.cast.begin(), s.cast.end(), [](std::uintptr_t a) { return a != 0; }) || [&] {
        for (std::size_t r = 0; r < s.cast.size(); ++r)
            if (!waitingFor(r).empty()) return true;
        return false;
    }();
    ImGui::BeginDisabled(!anyone);
    ImGui::TextUnformatted(TR("Save who is cast now as"));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - skin::buttonWidth(TRL("Save")) - ImGui::GetStyle().ItemSpacing.x);
    inputText("##castname", p.castName, TR("Name"));
    const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    ImGui::SameLine();
    if ((skin::button(TRL("Save"), {0, 0}, skin::Candy::coral) || entered) && shelfReady()) {
        std::string why;
        const auto cast = castNow(p.castName);
        const bool replaced = std::any_of(casts.begin(), casts.end(), [&](const cast::Saved& c) { return sameName(c.name, cast.name); });
        const bool did = cast::save(*panelShelf(), key, cast, &why);
        done(did, why, replaced ? TR_SAY("\"{cast}\" is saved, in place of the one before.", {"cast", cast.name}) : TR_SAY("\"{cast}\" is saved.", {"cast", cast.name}));
        if (did) p.castName.clear();
    }
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0.f);
    if (!anyone) ImGui::TextColored(quiet, TR("Cast somebody first."));
    if (!p.castWhy.empty()) ImGui::TextColored(p.castWhyBad ? bad : good, "%s", lang::shown(p.castWhy).c_str());
    ImGui::PopTextWrapPos();
    if (p.castWhy.empty()) shelfLine();
    noteWidth("saved casts");
    ImGui::EndPopup();
}

// Why a part with a rule has nobody in it, in English (lang::shown); empty when there is nothing to say.
std::string whyOpen(std::size_t role) {
    auto& p = panel();
    const auto& people = peopleNow(false);
    if (people.empty()) return {};
    const auto part = shown(p.parts[role]);
    const bool asks = part.rule.asks();
    if (asks)
        if (auto why = cast::nobody(part, people); !why.empty()) return why;
    bool further = false, unseen = false, looking = false;
    std::string unsaid;  // of somebody whose body has been seen, and does not say whether they are a man or a woman
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto answer = cast::mayTake(part, people[i]);
        const auto verdict = answer.verdict;
        if (verdict == Verdict::no || std::find(studio().cast.begin(), studio().cast.end(), p.actors[i]) != studio().cast.end()) continue;
        if (!p.offered[p.actors[i]]) further |= verdict == Verdict::yes;
        else if (known(people[i]) && answer.reason == cast::Answer::Reason::sexUnknown) {
            if (unsaid.empty()) unsaid = answer.why;
        } else if (known(people[i])) unseen |= asks;  // their body is not known yet, and the rule asks for one
        else (stillLooking(p.actors[i]) ? looking : unseen) = true;
    }
    if (looking) return {};  // known in a frame or two
    if (unseen) return TR_MARK("Somebody near may take this part, but has not been in view yet. Turn the camera to them.");
    if (!asks) return {};
    if (!unsaid.empty()) return unsaid;
    if (further) return TR_MARK("Somebody further off may take this part. Choose them from the list.");
    return TR_MARK("Everyone near who may take this part has another one.");
}

}

// ---- What the Play window calls --------------------------------------------------------------------------

void sameCharacter(std::uintptr_t before, std::uintptr_t now) {
    for (auto& [name, of] : panel().alike) {
        const auto was = std::find(of.begin(), of.end(), before), is = std::find(of.begin(), of.end(), now);
        if (was == of.end()) continue;
        // Near before the old one counted as left behind, the new one has a number already: they change places.
        if (is != of.end()) std::iter_swap(was, is);
        else *was = now;
    }
}

bool leftBehind(const Character& person) {
    const auto& all = studio().nearby;
    if (!person.key || drawnLately(person.actor) >= 0) return false;
    return std::any_of(all.begin(), all.end(), [&](const Character& other) {
        return other.actor != person.actor && other.key == person.key && drawnLately(other.actor) > 0;
    });
}

std::vector<Person> castPeople(const std::function<bool(const Character&)>& offered) {
    look(offered, false, !studio().draft.roles.empty());
    return panel().people;
}
const std::vector<Person>& castPeople(bool ask) { return peopleNow(false, ask); }
std::uint64_t castPeopleStamp() { return panel().stamp; }

bool castFollows(std::size_t role, std::uint32_t key, const Character& person) {
    const auto& held = panel().held;
    bool grown = false;
    if (role < held.size() && held[role].who.key && held[role].who.key == key) {
        Person who;
        who.id = person.id;
        who.key = person.key;
        if (!cast::isThem(held[role].who, who)) return false;
        grown = held[role].grown;
    } else if (person.key != key) return false;
    // Somebody who had the part already has been measured, whichever actor the game draws for them now.
    return grown || person.player || grownOf(person, true) == Person::Grown::yes;
}

void castWithout(std::size_t role) {
    const auto without = [&](auto& list) {
        if (role < list.size()) list.erase(list.begin() + static_cast<std::ptrdiff_t>(role));
    };
    auto& s = studio();
    without(s.cast);
    without(s.picked);
    without(s.castAs);
    without(s.castKey);
    without(s.castLostAt);
    without(panel().held);
    without(panel().words);
}

bool castReady(double from) {
    auto& p = panel();
    // Drawn, somebody is measured within a frame or two; a play that is asked for can be this long about it, not longer.
    constexpr Clock patience = 300;
    if (p.play.now || !p.looking || studio().scene.open) return true;
    p.play = {true, false, from, studio().chosen, GetTickCount64() + patience};
    return false;
}

void castFrame() {
    auto& s = studio();
    auto& p = panel();
    if (!s.anyOpen() && !p.play.waits) return;
    const auto now = GetTickCount64();
    // Those not measured yet are asked about again, so that a part goes to them as soon as they are in view and not when
    // the window next looks round. Never mid-scene: a scene has its own hold of its cast.
    if (!s.scene.open && !s.draft.roles.empty() && now - p.triedAt >= 50) {
        p.triedAt = now;
        bool learnt = false, looking = false;
        for (const auto& c : s.nearby) {
            const auto had = p.grown.find(c.actor);
            if (c.player || had == p.grown.end() || had->second.id != c.id || had->second.answer != Person::Grown::unknown) continue;
            learnt |= grownOf(c, true) != Person::Grown::unknown;
            looking |= stillLooking(c.actor);
        }
        if (learnt || (p.looking && !looking)) s.fillCast();
    }
    if (!p.play.waits) return;
    if (s.scene.open || p.play.pack != s.chosen) p.play.waits = false;
    if (!p.play.waits || (p.looking && now < p.play.until)) return;
    p.play.waits = false;
    p.play.now = true;
    s.play(p.play.from);
    p.play.now = false;
}

void castFill(std::vector<int>& seats, std::vector<bool>& fixed, const std::vector<Person>& people) {
    auto& s = studio();
    auto& p = panel();
    auto parts = partsNow(true);
    // A scene keeps those it has, whatever is changed about a part meanwhile. Only a child leaves it.
    if (s.scene.open)
        for (std::size_t r = 0; r < parts.size() && r < fixed.size(); ++r)
            if (fixed[r]) parts[r].rule = {};
    const auto chosen = fixed;
    const auto had = seats;
    cast::fill(s.draft, parts, people, seats, fixed);
    for (std::size_t r = 0; r < seats.size(); ++r) {
        if (!chosen[r] || fixed[r]) continue;
        // Put there by hand, or by a scene, and they may not have it: the player's choice goes with them.
        const auto& who = people[static_cast<std::size_t>(had[r])];
        const auto answer = cast::mayTake(parts[r], who);
        auto told = TR_SAY("{who} no longer has the part \"{part}\". {why}", {"who", who.name}, {"part", s.draft.roles[r].name}, lang::inner("why", answer.why));
        s.picked[r] = false;
        s.castKey[r] = 0;
        s.castLostAt[r] = 0;
        if (s.scene.open) stage::setCast(r, {});
        tellOf(r, told);
        s.say(std::move(told));
    }
    // Nobody is given a part while the game is still measuring them: in view that takes a frame or two, and somebody who
    // turns out too small to be an adult has never had it. The others are cast as if they had, so everyone's part is the
    // one it would have been.
    p.looking = false;
    for (std::size_t r = 0; r < seats.size(); ++r) {
        if (fixed[r] || seats[r] < 0 || known(people[static_cast<std::size_t>(seats[r])])) continue;
        const auto actor = s.nearby[static_cast<std::size_t>(seats[r])].actor;
        // Whoever has a part already has been measured: the game has made a new actor of them. Them, and not just whoever
        // is at the address of somebody cast: the game gives that to another.
        bool theirs = false;
        for (std::size_t q = 0; q < s.cast.size() && q < p.held.size(); ++q)
            theirs = theirs || (s.cast[q] == actor && p.held[q].grown && cast::isThem(p.held[q].who, people[static_cast<std::size_t>(seats[r])]));
        if (theirs) continue;
        seats[r] = -1;
        p.looking = true;
    }
    p.held.resize(seats.size());
    for (std::size_t r = 0; r < seats.size(); ++r) {
        if (seats[r] >= 0) {
            const auto& person = people[static_cast<std::size_t>(seats[r])];
            p.held[r] = {cast::named(person), known(person) || (p.held[r].grown && cast::isThem(p.held[r].who, person))};
        } else if (!fixed[r]) p.held[r] = {};
    }
}

void castPart(std::size_t role) {
    auto& s = studio();
    auto& p = panel();
    const auto& parts = partsNow();
    if (role >= parts.size()) return;
    const auto actor = role < s.cast.size() ? s.cast[role] : 0;
    const auto* found = nearby(actor);
    const auto waits = waitingFor(role);
    // Somebody the game drops from its lists for a moment, as when a scene moves them, still has the part.
    const auto* had = actor && !found ? heldBy(role) : nullptr;
    const auto label = found ? (found->player ? playerLabel(*found) : called(actor, found->name)) : had && !had->name.empty() ? called(actor, had->name) : !waits.empty() ? TRF("Waiting for {who}", {"who", waits}) : std::string(TR("Choose someone nearby"));
    ImGui::AlignTextToFramePadding();
    const auto& whole = s.draft.roles[role].name;
    const auto name = cutToFit(whole, 130.f * s.scale - ImGui::GetCursorPosX() - ImGui::GetStyle().ItemSpacing.x);
    ImGui::TextColored(s.scene.open && role < s.scene.shown.size() && s.scene.shown[role] ? good : quiet, "%s", name.c_str());
    if (name != whole) tip(whole.c_str());
    beside(130.f);
    ImGui::SetNextItemWidth(-(skin::buttonWidth(TRL("Body")) + skin::buttonWidth(TRL("Outfit")) + ImGui::GetStyle().ItemSpacing.x * 2.f));
    if (!ImGui::BeginCombo("##who", label.c_str())) {
        // The box can be too narrow to tell two of the same kind apart: the number they are told apart by comes last.
        if (ImGui::CalcTextSize(label.c_str()).x > ImGui::GetItemRectSize().x - ImGui::GetFrameHeight() - ImGui::GetStyle().FramePadding.x * 2.f) tip(label.c_str());
        return;
    }
    const auto people = peopleNow(true);
    const auto part = shown(parts[role]);
    std::map<std::uintptr_t, cast::Answer> answers;
    std::vector<std::uintptr_t> unseen;  // not measured yet
    for (std::size_t i = 0; i < people.size(); ++i) {
        answers[p.actors[i]] = cast::mayTake(part, people[i]);
        if (!known(people[i])) unseen.push_back(p.actors[i]);
    }
    // The list keeps the order it opened in: someone walking nearer must not move another name under the pointer.
    // Distances still update; anyone new comes last. Anyone gone keeps their row a few seconds, greyed: the game drops
    // people from its lists for a moment, and as one came back to their row the names below it moved down, the wrong one
    // under the pointer. After a second it says that they are gone, and then it goes, once the pointer is off the list.
    // Whoever is back before that, as another actor of the game's too, has their row again.
    // Those who may not take the part come after those who may, under the reason why; somebody of whom that is learnt while
    // the list is open is greyed where they are.
    // So do those the game has not drawn yet, under what to do about it: only people its own files do not know, another mod's
    // or a later version's. (In view, they are measured in the first frames the list is open, and join the others.)
    if (ImGui::IsWindowAppearing()) {
        p.openedAt = GetTickCount64();
        p.order.clear();
        p.refused.clear();
        p.unseen.clear();
        p.rows.clear();
        for (const auto& c : s.nearby) {
            if (answers[c.actor].verdict == Verdict::no) p.refused.push_back(c.actor);
            else if (std::find(unseen.begin(), unseen.end(), c.actor) != unseen.end()) p.unseen.push_back(c.actor);
        }
    } else if (GetTickCount64() - p.openedAt < 400)
        p.unseen.erase(std::remove_if(p.unseen.begin(), p.unseen.end(), [&](std::uintptr_t who) { return std::find(unseen.begin(), unseen.end(), who) == unseen.end(); }),
                       p.unseen.end());
    for (const auto& c : s.nearby) {
        if (std::find(p.order.begin(), p.order.end(), c.actor) != p.order.end()) continue;
        const auto theirs = std::find_if(p.order.begin(), p.order.end(), [&](std::uintptr_t who) {
            const auto was = p.rows.find(who);
            return was != p.rows.end() && !nearby(who) && was->second.id == c.id && was->second.name == c.name;
        });
        if (theirs == p.order.end()) {
            p.order.push_back(c.actor);
            continue;
        }
        const auto before = *theirs;
        p.rows.erase(before);
        for (auto* list : {&p.order, &p.refused, &p.unseen}) std::replace(list->begin(), list->end(), before, c.actor);
    }
    const auto row = [&](const Character& c) {
        const auto& answer = answers[c.actor];
        const bool unknown = std::find(unseen.begin(), unseen.end(), c.actor) != unseen.end();
        const auto name = called(c.actor, c.name);
        const auto text = (c.player ? playerLabel(c) : unknown && !stillLooking(c.actor) ? TRF("{name}  ({metres} m, not seen yet)", {"name", name}, {"metres", metresOf(c.distance)})
                                                      : TRF("{name}  ({metres} m)", {"name", name}, {"metres", metresOf(c.distance)})) + "###" + std::to_string(c.actor);
        const bool may = answer.verdict != Verdict::no && !unknown;
        p.rows[c.actor] = {text, c.name, c.id, name};
        if (ImGui::Selectable(text.c_str(), c.actor == actor, may ? 0 : ImGuiSelectableFlags_Disabled)) choosePerson(role, c.actor);
        const auto why = !answer.why.empty() ? answer.why : unknown ? std::string(TR_MARK("The game has not drawn them yet, so F.A.P.S cannot tell that they are an adult. Turn the camera to them.")) : std::string();
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride | ImGuiHoveredFlags_AllowWhenDisabled)) showTip(lang::shown(why).c_str());
    };
    const auto isRefused = [&](std::uintptr_t who) { return std::find(p.refused.begin(), p.refused.end(), who) != p.refused.end(); };
    // Never a child, not even greyed.
    const auto child = [&](std::uintptr_t who) { return answers[who].reason == cast::Answer::Reason::child; };
    std::vector<std::pair<std::string, std::vector<const Character*>>> reasons;
    std::vector<const Character*> later;
    std::vector<std::uintptr_t> left;
    for (const auto who : p.order) {
        const auto* c = nearby(who);
        if (!c) {
            const auto was = p.rows.find(who);
            if (was == p.rows.end() || isRefused(who) || std::find(p.unseen.begin(), p.unseen.end(), who) != p.unseen.end()) continue;
            auto& gone = was->second;
            const auto now = GetTickCount64();
            if (!gone.goneAt) gone.goneAt = now;
            // (Pointed at anywhere in the list: opened upwards, or scrolled to its end, the names above move as well. And
            // with the button down too, or a click that began on one name would end on another.)
            const bool pointed = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            if (now - gone.goneAt > 3500 && !pointed) {
                left.push_back(who);
                continue;
            }
            const auto text = now - gone.goneAt < 1000 ? gone.text : TRF("{name}  (gone)", {"name", gone.called}) + "###" + std::to_string(who);
            ImGui::Selectable(text.c_str(), false, ImGuiSelectableFlags_Disabled);
            continue;
        }
        if (child(who)) {
            p.rows.erase(who);
            // Once each, for whoever wonders in the log why somebody is missing from the list.
            static std::set<std::string> told;
            if (told.size() < 100 && told.insert(c->id).second) LOG("In no list, being a child or too like one to tell: %s (%s, %.0f m away).", c->name.c_str(), c->id.c_str(), c->distance);
            continue;
        }
        if (!isRefused(who) || answers[who].verdict != Verdict::no) {
            if (std::find(p.unseen.begin(), p.unseen.end(), who) != p.unseen.end()) later.push_back(c);
            else row(*c);
            continue;
        }
        const auto& why = answers[who].why;
        auto at = std::find_if(reasons.begin(), reasons.end(), [&](const auto& r) { return r.first == why; });
        if (at == reasons.end()) at = reasons.insert(reasons.end(), {why, {}});
        at->second.push_back(c);
    }
    for (const auto who : left) {
        p.order.erase(std::remove(p.order.begin(), p.order.end(), who), p.order.end());
        p.rows.erase(who);
    }
    if (!later.empty()) {
        ImGui::Separator();
        ImGui::TextColored(quiet, "%s", TR("Not in view. Turn the camera to someone to cast them:"));
        for (const auto* c : later) row(*c);
    }
    for (const auto& [why, all] : reasons) {
        ImGui::Separator();
        ImGui::TextColored(quiet, "%s", lang::shown(why).c_str());
        for (const auto* c : all) row(*c);
    }
    ImGui::EndCombo();
}

void castNote(std::size_t role) {
    auto& s = studio();
    auto& p = panel();
    if (role >= p.parts.size()) return;
    const auto& part = p.parts[role];
    const auto line = [&](const ImVec4& tone, const std::string& text) {
        ImGui::SetCursorPosX(130.f * s.scale);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(tone, "%s", text.c_str());
        ImGui::PopTextWrapPos();
    };
    if (part.rule.asks()) {
        line(quiet, TRF("Who may take it: {rule}.", {"rule", lang::shown(cast::describe(shown(part.rule)))}));
        tip(part.bound ? TR("The pack's author set this, and has locked it.") : part.changed ? TR("Your own rule for this part. Change it under Who may take part, below.")
                                                                                       : TR("The pack has this. Change it for yourself under Who may take part, below."));
    }
    const bool open = role >= s.cast.size() || !s.cast[role];
    auto& word = p.words[role];
    if (!word.text.empty() && GetTickCount64() < word.until) line(gold, lang::shown(word.text));
    else if (const auto who = waitingFor(role); !who.empty()) {
        const auto* them = heldBy(role);
        const bool here = them && std::any_of(p.people.begin(), p.people.end(), [&](const Person& person) { return cast::isThem(*them, person); });
        line(gold, here ? TRF("{who} is near, but has not been in view yet. Turn the camera to them, or choose somebody else.", {"who", who})
                        : TRF("{who} is not near. The part waits for them, or for you to choose somebody else.", {"who", who}));
    }
    else if (open)
        if (const auto why = whyOpen(role); !why.empty()) line(gold, lang::shown(why));
}

namespace {

// Whether a part has nobody in it: open, or waiting for somebody who has gone.
bool open(std::size_t role) { return role >= studio().cast.size() || !studio().cast[role]; }

// Everybody in the list for the parts nobody has, by themselves only those within a few metres are (Studio::fillCast). They
// are chosen as by hand, so they keep the part wherever they walk; those who have a part already keep theirs.
void fillIn() {
    auto& s = studio();
    auto& p = panel();
    constexpr float reach = 75.f;  // a scene brings nobody from farther off than 80 m
    const auto count = s.draft.roles.size();
    if (s.scene.open || s.cast.size() != count || s.picked.size() != count || s.castKey.size() != count || s.castLostAt.size() != count) return;
    const auto people = castPeople([&](const Character& c) { return c.player || (c.distance < reach && !leftBehind(c)); });
    std::vector<int> seats(count, -1);
    std::vector<bool> fixed(count, false), was(count, false);
    for (std::size_t r = 0; r < count; ++r) {
        for (std::size_t i = 0; i < p.actors.size(); ++i)
            if (s.cast[r] && p.actors[i] == s.cast[r]) seats[r] = static_cast<int>(i);
        fixed[r] = was[r] = seats[r] >= 0;
    }
    const auto held = p.held;
    castFill(seats, fixed, people);
    // A part nobody was found for goes on waiting for whoever it waits for, by their name.
    for (std::size_t r = 0; r < count && r < held.size(); ++r)
        if (seats[r] < 0 && s.castKey[r]) p.held[r] = held[r];
    for (std::size_t r = 0; r < count; ++r) {
        if (was[r]) continue;
        if (seats[r] >= 0) choosePerson(r, p.actors[static_cast<std::size_t>(seats[r])]);
    }
    s.fillCast();
    // Where the part's rule does not already say why (castNote).
    for (std::size_t r = 0; r < count; ++r) {
        if (!open(r) || !whyOpen(r).empty()) continue;
        // Somebody farther off than a part is filled from by itself, whom F.A.P.S has not seen drawn yet: they may well do.
        bool unseen = false;
        for (std::size_t i = 0; i < people.size() && i < s.nearby.size(); ++i)
            unseen |= !known(people[i]) && people[i].grown != Person::Grown::no && s.nearby[i].distance < reach && !leftBehind(s.nearby[i]) &&
                      std::find(s.cast.begin(), s.cast.end(), s.nearby[i].actor) == s.cast.end() && cast::mayTake(shown(p.parts[r]), people[i]).verdict != Verdict::no;
        tellOf(r, unseen ? TR_MARK("Somebody near may take this part, but has not been in view yet. Turn the camera to them.") : TR_MARK("Nobody else near can take this part."));
    }
}

}

void castTools() {
    auto& s = studio();
    if (s.draft.roles.empty()) return;
    partsNow();
    if (skin::button(TRL("Saved casts"))) {
        ImGui::OpenPopup("saved casts");
        panel().about = s.chosen;
    }
    tip(TR("Keep who is cast now by a name, and put them back another day."));
    savedPopup();
    ImGui::SameLine();
    if (skin::button(TRL("Who may take part"))) {
        ImGui::OpenPopup("cast rules");
        panel().about = s.chosen;
    }
    tip(TR("Keep a part for the player, a man, a woman or somebody by name."));
    rulesPopup();
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < skin::buttonWidth(TRL("Fill in"))) ImGui::NewLine();
    bool any = false;
    for (std::size_t r = 0; r < s.draft.roles.size(); ++r) any |= open(r);
    ImGui::BeginDisabled(!any || s.scene.open);
    // Translators: a button: casts the parts that nobody has yet with whoever is near.
    if (skin::button(TRL("Fill in"))) fillIn();
    ImGui::EndDisabled();
    if (any && !s.scene.open) tip(TR("Gives each part that nobody has to the nearest person who may take it, up to 75 m away."));
    else if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride | ImGuiHoveredFlags_AllowWhenDisabled))
        showTip(any ? TR("Stop the scene first.") : TR("Every part has somebody."));
}

}
