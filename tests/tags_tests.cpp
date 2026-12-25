// Tags (core/tags.h): text as it is compared and names as they are sorted; the vocabulary, one spelling for each idea
// however a pack writes it; the tags worked out from a pack; and the author's, the player's and those put together, each
// idea once, with what the player added or hid kept on their shelf and never in the pack.
#include "../core/lang.h"
#include "../core/pack.h"
#include "../core/shelf.h"
#include "../core/tags.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace faps;
using namespace faps::tags;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
bool sorted(std::vector<std::string> names) {
    for (std::size_t i = 1; i < names.size(); ++i)
        if (!(orderOf(names[i - 1]) < orderOf(names[i]))) {
            std::printf("       \"%s\" is not before \"%s\"\n", names[i - 1].c_str(), names[i].c_str());
            return false;
        }
    return true;
}
// Every one of these is that word.
bool all(const char* label, const std::vector<std::string>& spellings) {
    bool good = true;
    for (const auto& s : spellings)
        if (word(s).label != label) {
            std::printf("       \"%s\" is \"%s\", not \"%s\"\n", s.c_str(), word(s).label.c_str(), label);
            good = false;
        }
    return good;
}
std::string labels(const std::vector<Word>& words) {
    std::string out;
    for (const auto& w : words) out += (out.empty() ? "" : ", ") + w.label;
    return out;
}
std::string shown(const std::vector<Tag>& tags) {
    std::string out;
    for (const auto& t : tags)
        if (!t.hidden) out += (out.empty() ? "" : ", ") + t.word.label;
    return out;
}
Role role(const char* name, const char* sex = "") {
    Role r;
    r.name = name;
    r.sex = sex;
    return r;
}
std::vector<Tag> of(const Pack& pack, const shelf::Shelf& shelf) {
    return together(words(pack.tags), worked(pack), words(ownOf(shelf, pack.id)), hiddenOf(shelf, pack.id));
}
const Tag* tag(const std::vector<Tag>& tags, const char* label) {
    for (const auto& t : tags)
        if (t.word.label == label) return &t;
    return nullptr;
}
}

int main() {
    std::puts("Text as it is compared");
    check(fold("Slow Dance") == "slow dance", "capitals make no difference");
    check(fold("Été à Paris") == "ete a paris", "accents make none");
    check(fold("E\xCC\x81te\xCC\x81") == "ete", "nor whether an accent is a letter's own or beside it");
    check(fold("ＭＭＤ　４２") == "mmd 42", "wide letters and figures are the plain ones");
    check(fold("Straße Æther Łódź Øre") == "strasse aether lodz ore", "letters people type without their marks");
    check(fold("ЁЛКА") == fold("елка") && fold("Йод") != fold("Иод"), "the Russian yo is e, and the short i stays its own letter");
    check(fold("ガンダム") != fold("カンタム"), "a Japanese voiced sound stays its own letter");
    check(fold("ドナーソング") == "ドナーソング" || !fold("ドナーソング").empty(), "Japanese comes through");
    check(fold("ドナーソング").find(fold("ナーソ")) != std::string::npos, "and a part of it is found inside it");
    check(fold("").empty() && fold(std::string("a\0b", 3)).size() == 3 && !fold("\xff\xfe").empty(), "nothing, a nought inside and broken text do no harm");

    std::puts("Names as they are sorted");
    check(sorted({"Dance 2", "Dance 10", "Dance 100"}), "2 before 10 before 100");
    check(sorted({"Dance", "Dance 1", "Dance 1 - her", "Dance 2", "Dancer"}), "a name before the same with more after it");
    check(sorted({"1 kiss", "2 kisses", "10 kisses", "A kiss"}), "numbers before letters, by size, at the start too");
    check(sorted({"apple", "Banana", "cherry", "Éclair", "egg", "zebra"}), "capitals and accents left out of it");
    check(orderOf("Dance 007") == orderOf("dance 7") && orderOf("  Dance") == orderOf("dance"), "leading noughts and spaces count for nothing");
    check(sorted({"v1.9", "v1.10", "v2.0"}), "version numbers part by part");
    check(sorted({"Walk 9", "Walk 99999999999999999999999999", "Walk 100000000000000000000000000"}), "numbers longer than a computer's");
    check(sorted({"a0", "a1", "ab"}) && orderOf("a 0") != orderOf("a "), "nought is a number");

    std::puts("The vocabulary");
    {
        std::set<std::string> keys, names;
        bool good = true;
        for (const auto& w : vocabulary()) {
            good &= keys.insert(w.key).second && names.insert(fold(w.label)).second;
            if (word(w.label).key != w.key || word(w.key).key != w.key) {
                std::printf("       \"%s\" is not its own word\n", w.label.c_str());
                good = false;
            }
        }
        check(good, "each idea is there once, and its own spelling and key are it");
        check(vocabulary().size() <= 160, "and it is small enough to look through");
        check(std::is_sorted(vocabulary().begin(), vocabulary().end(), before), "in the order it is shown");
    }
    check(all("Doggystyle", {"Doggy", "doggystyle", "DoggyStyle", "Doggy Style", "doggy_style", "doggy-style", "DOGGY"}), "Doggy, DoggyStyle, doggy_style: one word");
    check(all("Reverse cowgirl", {"ReverseCowgirl", "Reverse Cowgirl", "reverse_cowgirl", "RCowgirl"}) && word("Cowgirl").label == "Cowgirl", "and reverse cowgirl is not cowgirl");
    check(all("Blowjob", {"Blowjob", "BlowJob", "BJ", "Fellatio"}) && all("Handjob", {"HandJob", "HJ"}) && all("Boobjob", {"Boobjob", "Titfuck"}), "short forms");
    check(all("Vaginal", {"Vaginal", "vaginalsex", "aVaginal", "pVaginal"}), "SexLab P+ marks who does it before the word: still the word");
    check(all("Lying", {"laying", "Lying", "lyingback"}) && all("On their side", {"lyingside"}) && all("Prone", {"lyingfront"}), "OStim's words for how someone lies");
    check(all("Forced", {"Rape", "NonConsensual", "forced"}) && all("Death", {"Necro", "death"}) && all("Defeated", {"Defeat"}), "what a player may want to leave out has one word each");
    check(all("Men and women", {"MF", "FM", "mf"}) && all("Women only", {"FF", "F", "Lesbian"}) && all("Men only", {"MM", "M", "gay"}), "who it is for, as scene lists write it");
    check(word("MMF").label == "1 woman and 2 men" && word("fmm").key == word("MFM").key && word("FFFF").label == "4 women" && word("mmm").label == "3 men", "and the longer ones, in any order");
    check(word("mmmmmmmmm").group == Group::other, "but not one longer than a cast can be");
    check(word("2 men and 1 woman").key == "fmm" && word("1 woman, 2 men").key == "fmm" && word("2men_1woman").key == "fmm" && word("3 Women").key == "fff", "or in words, in any order");
    check(word("1 woman").group == Group::other && word("1 woman and 1 man").group == Group::other && word("5 women and 4 men").group == Group::other && word("2 women and").group == Group::other &&
              word("2 women and 2 women").group == Group::other && word("0 women and 3 men").group == Group::other && word("3 mental").group == Group::other, "and nothing that only looks like it");
    check(word("Slow Dance").key == "slowdance" && word("Slow Dance").group == Group::other && word("Slow Dance").label == "Slow Dance", "a word it does not know is one of its own, as spelt");
    check(word("ダンス").label == "ダンス" && word("ＭＭＤ").label == "MMD", "in any script");
    check(word("").key.empty() && word("  , ").key.empty(), "nothing is no word");
    check(!word("-").key.empty() && !word("...").key.empty(), "but marks alone are");
    check(std::string(groupName(Group::cast)) == "Cast" && std::string(groupName(Group::other)) == "Other", "groups have names");
    {
        // Whatever a window shows of a tag, or keeps of it, is that tag again: by its label, by its key, or put on a pack.
        std::vector<Word> all = vocabulary();
        for (int people = 3; people <= 8; ++people)
            for (int women = 0; women <= people; ++women) all.push_back(word(std::string(static_cast<std::size_t>(people - women), 'M') + std::string(static_cast<std::size_t>(women), 'F')));
        check(all.size() == vocabulary().size() + 39 && std::none_of(all.end() - 39, all.end(), [](const Word& w) { return w.group != Group::cast; }), "39 ways three to eight people can be men and women");
        for (const auto* odd : {"-", "- , -", "...", "Slow dancing by the campfire with somebody you love very much", "a, b", " two\tlines\nof it ", "R&B", "\"quoted\"", "back\\slash", "Ёлка", "ドナーソング", "Straße", "ＭＭＦ"}) all.push_back(word(odd));
        std::mt19937 random(5);
        const std::vector<std::string> letters{"a", "F", "m", "1", "2", " ", ",", "-", "_", "'", "é", "ß", "Æ", "ự", "ダ", "゜", "\xCC\x81", "\xCC\xBE", "，", "　", "Ｍ", "\x7f", "men", "Woman", "and"};
        for (int i = 0; i < 100000; ++i) {
            std::string text;
            for (int n = 1 + random() % 6; n > 0; --n) text += letters[random() % letters.size()];
            if (auto w = word(text); !w.key.empty()) all.push_back(std::move(w));
        }
        bool labelled = true, keyed = true, put = true;
        for (const auto& w : all) {
            const auto wrong = [&](bool& good, const char* what) {
                if (good) std::printf("       \"%s\" (%s) is not its own %s\n", w.label.c_str(), w.key.c_str(), what);
                good = false;
            };
            if (word(w.label).key != w.key || word(w.label).label != w.label) wrong(labelled, "label");
            if (word(w.key).key != w.key) wrong(keyed, "key");
            if (tidy(w.label) != w.label) continue;  // longer than a player's own may be
            shelf::Shelf shelf;
            if (add(shelf, "p", w.label); ownOf(shelf, "p") != std::vector<std::string>{w.label}) wrong(put, "tag when typed");
        }
        check(labelled, "what a tag is shown by leads back to it, however long or odd it is");
        check(keyed, "and so does its key");
        check(put, "and typed as it is shown it is that one tag, not two");
    }

    std::puts("While typing");
    {
        const std::vector<Word> library{word("Doghouse"), word("Slow Dance"), word("Kissing")};
        auto found = suggest("dog", library, 10);
        check(found.size() == 2 && found[0].label == "Doggystyle" && found[1].label == "Doghouse", "the vocabulary's and the library's own that begin with it");
        found = suggest("bj", library, 10);
        check(!found.empty() && found[0].label == "Blowjob", "another spelling finds its word");
        found = suggest("dance", library, 10);
        check(found.size() >= 2 && found[0].label == "Dance" && std::any_of(found.begin(), found.end(), [](const Word& w) { return w.label == "Slow Dance"; }), "the word itself first, then those with it inside");
        check(suggest("s", library, 3).size() == 3 && suggest("", library, 10).empty() && suggest("zzzz", library, 10).empty(), "no more than asked, and none for nothing");
        check(labels(suggest("c", library, 100)) == labels(suggest("C", library, 100)), "the same each time");
        found = suggest("mmf", library, 10);
        check(!found.empty() && found[0].label == "1 woman and 2 men", "who it is for, as scene lists write it");
        check(suggest("slow dancing", {word("Slow dancing by the campfire with somebody you love very much")}, 10).empty(), "none that a player's own tag has no room for");
    }

    std::puts("Worked out from a pack");
    {
        Pack p;
        p.id = "one";
        p.source = "FBX";
        p.roles = {role("Role 1")};
        check(labels(worked(p)) == "Solo, Parts for anyone, FBX", "one person, for anyone, from an FBX");
        p.roles = {role("Man"), role("Woman")};
        check(labels(worked(p)) == "Two people, Men and women, FBX", "a man and a woman, by their parts' names");
        p.roles = {role("1", "female"), role("2", "female"), role("3", "male")};
        check(labels(worked(p)) == "Three people, Men and women, 2 women and 1 man, FBX", "three, and who they are");
        p.roles.push_back(role("4"));
        check(labels(worked(p)) == "Four people, Group, Men and women, FBX", "four are a group; who they are is not told when one part says nothing");
        p.roles = {role("1", "female"), role("2", "female")};
        check(labels(worked(p)) == "Two people, Women only, FBX", "women only");
        p.roles = {role("1", "male")};
        check(labels(worked(p)) == "Solo, Men only, FBX", "a man alone");
        p.roles[0].rule.who = RoleRule::Who::player;
        p.sounds.push_back({});
        p.cameras.push_back({});
        p.expressions.push_back({});
        p.attachments.push_back({});
        p.effects.push_back({});
        Event outfit;
        outfit.action = "outfit.remove";
        p.events.push_back(outfit);
        p.sections.resize(2);
        p.sections[1].mode = Section::Mode::loop;
        p.source.clear();
        check(labels(worked(p)) == "Solo, Men only, Reserved parts, Sound, Camera, Faces, Held objects, Outfit changes, Screen effects, Several stages, Loops, MMD",
              "what it has in it; a pack with an MMD camera and no kind is MMD");
        p.cameras.clear();
        Shot cue;
        cue.cue = true;
        p.shots.push_back(cue);
        check(labels(worked(p)).find("Camera") == std::string::npos, "a place for the camera that another mod picks is not a camera of its own");
        p.source = "Some New Tool";
        const auto words = worked(p);
        check(words.back().label == "Some New Tool" && words.back().group == Group::kind, "a kind it has no word for is still a kind");
        check(worked(Pack{}).size() == 1, "a pack with nobody in it does no harm");
    }

    std::puts("All together");
    {
        Pack p;
        p.id = "pack one";
        p.source = "SexLab";
        p.roles = {role("1", "female"), role("2", "male")};
        p.tags = {"MF", "Doggy", "Billyy", "DoggyStyle", "My Own Word"};
        const auto before = packText(p);
        shelf::Shelf shelf;
        auto tags = of(p, shelf);
        check(shown(tags) == "Two people, Men and women, Doggystyle, SexLab, Billyy, My Own Word", "each idea once, by its group");
        check(tag(tags, "Men and women")->from == (author | automatic) && tag(tags, "Doggystyle")->from == author && tag(tags, "SexLab")->from == automatic, "and where each came from is known");
        check(add(shelf, p.id, "Slow Dance,  favourite of mine ,doggy,,") && ownOf(shelf, p.id) == std::vector<std::string>{"Slow Dance", "favourite of mine", "doggy"}, "a player adds several, as they typed them");
        tags = of(p, shelf);
        check(tag(tags, "Doggystyle")->from == (author | own) && tag(tags, "Slow Dance")->from == own, "theirs are told apart from the author's");
        check(!add(shelf, p.id, "slow_dance, Doggy Style") && !add(shelf, p.id, " , "), "the same idea twice adds nothing");
        check(takeOff(shelf, p.id, *tag(tags, "Slow Dance")) && hiddenOf(shelf, p.id).empty(), "their own is taken off again");
        check(takeOff(shelf, p.id, *tag(tags, "SexLab")) && takeOff(shelf, p.id, *tag(tags, "Doggystyle")), "one the pack has, or that was worked out, is hidden");
        tags = of(p, shelf);
        check(shown(tags) == "Two people, Men and women, Billyy, favourite of mine, My Own Word" && tag(tags, "SexLab")->hidden, "and marked, not lost");
        check(!takeOff(shelf, p.id, *tag(tags, "SexLab")), "hiding it again changes nothing");
        Pack other = p;
        other.id = "pack two";
        check(shown(of(other, shelf)) == "Two people, Men and women, Doggystyle, SexLab, Billyy, My Own Word", "on that pack alone");
        check(show(shelf, p.id, "sexlab") && !show(shelf, p.id, "sexlab") && !tag(of(p, shelf), "SexLab")->hidden, "shown again when asked");
        check(add(shelf, p.id, "DOGGY") && !tag(of(p, shelf), "Doggystyle")->hidden, "and when the player puts it on themselves");
        shelf::Shelf back;
        check(shelf::read(shelf::write(shelf), back) && shown(of(p, back)) == shown(of(p, shelf)), "kept in Library.json");
        check(packText(p) == before, "and the pack is as it was");
        for (const auto* name : {"favourite of mine", "doggy"}) {
            const auto now = of(p, shelf);
            for (const auto& t : now)
                if (t.word.key == word(name).key) takeOff(shelf, p.id, t);
        }
        for (const auto& key : hiddenOf(shelf, p.id)) show(shelf, p.id, key);
        check(shelf.packs.empty(), "with all of it undone nothing is left on the shelf");
        check(!add(shelf, "", "Dance"), "a pack without a key keeps nothing");
    }
    {
        shelf::Shelf shelf;
        std::string many;
        for (int i = 0; i < 200; ++i) many += "tag" + std::to_string(i) + ",";
        check(add(shelf, "p", many) && ownOf(shelf, "p").size() == 64, "a pack has room for 64 of the player's own");
        check(tidy(std::string(100, 'x')).size() == 48 && tidy("  a \n b\t,c  ") == "a b c", "a tag is one short line without commas");
        std::string japanese;
        for (int i = 0; i < 60; ++i) japanese += "あ";
        check(tidy(japanese).size() == 48 * 3, "as many letters in any script, never cut inside one");
        shelf::setText(shelf, "q", "tags.own", "not a list");
        shelf::setList(shelf, "q", "tags.hidden", {"", "Doggy"});
        check(ownOf(shelf, "q").empty() && hiddenOf(shelf, "q").back() == "doggystyle", "a shelf edited by hand is read as far as it makes sense");
        std::string why;
        check(!add(shelf, "p", "one more", &why) && why == "A pack has room for 64 tags of your own.", "one too many is told");
        why.clear();
        check(!add(shelf, "p", "tag7", &why) && why.empty(), "one that is there already is not");
    }
    {
        // Something no list of texts is, where a list belongs: a later version's, or a slip. All of it stays as it is.
        const std::string kept = "{\"format\":1,\"packs\":{\"p\":{\"tags.own\":[\"Evening\",\"Slow Dance\",7],\"tags.hidden\":[\"sound\",null]},\"q\":{\"tags.own\":{\"later\":true}}}}";
        shelf::Shelf shelf;
        check(shelf::read(kept, shelf), "a shelf with a value of another kind in its lists opens");
        const auto before = shelf::write(shelf);
        std::string why;
        check(!add(shelf, "p", "New", &why) && why == leftAlone, "a tag is not added to a list that cannot be read, and why is told");
        Tag loops;
        loops.word = word("Loops");
        loops.from = automatic;
        why.clear();
        check(!takeOff(shelf, "p", loops, &why) && why == leftAlone, "nor one hidden");
        check(!add(shelf, "q", "New") && !show(shelf, "p", "sound"), "whatever else it is that is there");
        check(shelf::write(shelf) == before, "and what the player had is still there, every bit");
        shelf::setList(shelf, "r", "tags.hidden", {"BJ", "a word of later"});
        takeOff(shelf, "r", loops);
        std::vector<std::string> raw;
        check(shelf::list(shelf, "r", "tags.hidden", raw) && raw == std::vector<std::string>{"BJ", "a word of later", "loops"}, "and in a list that can be, what was there stays as it was written");
        check(show(shelf, "r", "Blowjob") && hiddenOf(shelf, "r").size() == 2, "though it is found by the word it is");
    }

    std::puts("In the player's language");
    {
        const std::vector<std::string> mixes{"ffm", "mmff", "3 men", "1 woman and 2 men", "8 women"};
        const auto same = [&] {
            bool all = std::all_of(vocabulary().begin(), vocabulary().end(), [](const Word& w) { return shownAs(w) == w.label; });
            for (const auto& mix : mixes) all &= shownAs(word(mix)) == word(mix).label;
            return all && shownAs(word("My  Own")) == "My Own";
        };
        check(same() && meant("Kissing") == "Kissing", "in English a word is shown as it is kept");
        lang::setSources({{"de", "msgid \"\"\nmsgstr \"Language: de\\n\"\n\nmsgctxt \"tag\"\nmsgid \"Kissing\"\nmsgstr \"K\xC3\xBC" "ssen\"\n\nmsgid \"{n} woman\"\nmsgid_plural \"{n} women\"\n"
                                 "msgstr[0] \"{n} Frau\"\nmsgstr[1] \"{n} Frauen\"\n\nmsgid \"{n} man\"\nmsgid_plural \"{n} men\"\nmsgstr[0] \"{n} Mann\"\nmsgstr[1] \"{n} M\xC3\xA4nner\"\n\n"
                                 "msgid \"{women} and {men}\"\nmsgstr \"{women} und {men}\"\n"}});
        check(lang::use("de") && shownAs(word("bkissing")) == "K\xC3\xBC" "ssen" && word("bkissing").label == "Kissing", "in another it is shown in that, and kept in English");
        check(shownAs(word("mmf")) == "1 Frau und 2 M\xC3\xA4nner" && shownAs(word("3 men")) == "3 M\xC3\xA4nner" && shownAs(word("Solo")) == "Solo" && shownAs(word("my own")) == "my own", "so many women and men, one without a translation, and one of the player's own");
        shelf::Shelf shelf;
        check(add(shelf, "p", "k\xC3\xBC" "ssen, Kerzen, Dance") && ownOf(shelf, "p") == std::vector<std::string>{"Kissing", "Kerzen", "Dance"}, "typed as it is shown, it is the same tag");
        const auto offered = suggest("k\xC3\xBC" "s", {}, 5);
        check(!offered.empty() && offered[0].label == "Kissing" && !suggest("kiss", {}, 5).empty(), "and offered by either word");
        lang::use("en");
        lang::setSources({});
        check(same(), "and in English again");
    }

    std::printf(failures ? "%d FAILED\n" : "all tags checks passed\n", failures);
    return failures;
}
