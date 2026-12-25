// The windows' languages: core/lang.h (the .po reader, what is refused and why, labels and their IDs, numbers, messages kept
// in English and drawn translated) and game/language.h (what the game, Steam and Windows say, the player's files over the
// built-in ones, the setting). The tables that ship are looked over too: no entry of theirs may be one F.A.P.S leaves out.
#include "../core/lang.h"
#include "../game/config.h"
#include "../game/language.h"

#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
void same(const std::string& got, const std::string& wanted, const char* what) {
    check(got == wanted, what);
    if (got != wanted) std::printf("       \"%s\", not \"%s\"\n", got.c_str(), wanted.c_str());
}
std::string logged;

const char head[] = "msgid \"\"\nmsgstr \"\"\n\"Language: de\\n\"\n\"X-Language-Name: Deutsch\\n\"\n\"Plural-Forms: nplurals=2; plural=(n != 1);\\n\"\n\n";
std::string entry(const char* english, const char* text) { return std::string("msgid \"") + english + "\"\nmsgstr \"" + text + "\"\n\n"; }

lang::Entry one(const char* english, const char* text) {
    lang::Entry e;
    e.id = english;
    e.texts = {text};
    return e;
}
bool taken(const char* english, const char* text) { return lang::refused(one(english, text), {}).empty(); }

void reader() {
    std::puts("The .po reader");
    const auto file = lang::read(std::string("\xEF\xBB\xBF") + "# A note.\r\nmsgid \"\"\r\nmsgstr \"\"\r\n\"Language: de\\n\"\r\n\"X-Language-Name:  Deutsch \\n\"\r\n\r\n"
                                 "#. For whoever translates.\r\n#: ui/menu.cpp\r\n#, c-format\r\nmsgid \"One \\\"quoted\\\"\\n\"\r\n\"two\\\\three\"\r\nmsgstr \"\"\r\n\"Eins \"\r\n\"\\tzwei\"\r\n"
                                 "\r\nmsgctxt \"the body\"\r\nmsgid \"Back\"\r\nmsgstr \"R\xC3\xBC" "cken\"\r\nmsgid \"Back\"\r\nmsgstr \"Zur\xC3\xBC" "ck\"\r\n"
                                 "\r\n#, fuzzy\r\nmsgid \"A guess\"\r\nmsgstr \"Vielleicht\"\r\n\r\nmsgid \"1 pack\"\r\nmsgid_plural \"%d packs\"\r\nmsgstr[0] \"1 Paket\"\r\nmsgstr[1] \"%d Pakete\"\r\n"
                                 "\r\n#~ msgid \"Gone\"\r\n#~ msgstr \"Weg\"\r\n");
    same(file.of("Language"), "de", "a header behind a byte order mark, with Windows' line ends");
    same(file.of("X-Language-Name"), "Deutsch", "the language's own name");
    check(file.notes.size() == 1 && file.problems.empty() && file.entries.size() == 5, "five entries, the old one left out, and nothing to complain of");
    if (file.entries.size() == 5) {
        same(file.entries[0].id, "One \"quoted\"\ntwo\\three", "escapes and a text over several lines");
        same(file.entries[0].texts[0], "Eins \tzwei", "and in the translation");
        check(file.entries[0].notes.size() == 3 && file.entries[0].line == 10, "its comments and its line");
        same(file.entries[1].context + "/" + file.entries[1].texts[0], "the body/R\xC3\xBC" "cken", "a context");
        check(file.entries[2].context.empty() && file.entries[2].id == "Back", "the next entry without an empty line between");
        check(file.entries[3].fuzzy && !file.entries[2].fuzzy, "a guess is known for one");
        check(file.entries[4].many == "%d packs" && file.entries[4].texts.size() == 2, "forms for numbers");
    }
    const auto again = lang::read(lang::write(file));
    check(again.entries.size() == file.entries.size() && again.entries[0].id == file.entries[0].id && again.entries[4].texts == file.entries[4].texts && again.head == file.head && again.notes == file.notes,
          "written out and read again, it is the same");
    const auto broken = lang::read("msgid \"A\nmsgstr \"B\"\n\nmsgid \"C\"\nmsgstr \"D\"\n\nnonsense\n\nmsgid \"E\"\nmsgstr[99] \"F\"\n\nmsgid \"G\"\nmsgstr \"H\" x\n\"");
    check(broken.entries.size() == 1 && broken.entries[0].id == "C" && broken.problems.size() >= 4, "broken lines cost their own entry alone, and are told");
    check(lang::read("").entries.empty() && lang::read("\n\n\"loose\"\n").entries.empty(), "nothing at all, and a text that belongs to nothing");
}

void refusals() {
    std::puts("What is refused");
    std::string takes;
    check(lang::conversions("%.2f of %d%% and %-5s", takes) && takes == "f d s", "a format's conversions");
    check(!lang::conversions("100% of it", takes) && takes.empty(), "a % that is only a sign");
    check(taken("%d keys", "%d Tasten") && taken("%.2f s", "%.1f s") && taken("Play", "Abspielen"), "the same values, told more or less finely");
    check(!taken("%d keys", "Tasten") && !taken("%d keys", "%s Tasten") && !taken("%d keys", "%d %d") && !taken("%s of %d", "%d von %s"), "a value missing, of another kind, too many, in another order");
    check(!taken("%d keys", "%lld Tasten") && !taken("%d keys", "%*d Tasten") && !taken("Play", "%s") && !taken("Play", "%n"), "a wider one, one that takes two, one out of nowhere");
    check(taken("%d keys", "%3d Tasten") && !taken("%d keys", "%99999999d Tasten") && !taken("%.2f s", "%.5000f s") && !taken("%.2f s", "%9999.1f s"), "a width that would write for minutes");
    check(!taken("Play", std::string(5000, 'x').c_str()) && taken("OK", std::string(90, 'x').c_str()), "one out of all measure, though a short word may take a long one");
    check(!taken("%d %% done", "%d % done") && !taken("%d keys", "100 % sicher %d") && taken("%d%% done", "zu %d %% fertig"), "a bare % in a format is a value by accident");
    check(!taken("All of it", "100 % davon") && !taken("All of it", "100%% davon"), "and where the English has none at all");
    check(taken("Shows at 20% of itself", "Zu 20 % sichtbar"), "but where the English has a bare one itself, it is only a sign");
    check(taken("{name} is in {where}", "In {where} ist {name}") && !taken("{name} is in", "{nam} ist in") && !taken("{name} is in", "ist in") && !taken("Play", "{name}"), "names in any order, and no others");
    check(!taken("Play", "Ab##spielen") && !taken("Play", "Ab###spielen"), "an ID in it");
    check(!taken("Settings", "Einstellungen f\xFCr"), "text that is not UTF-8");
    lang::Entry packs;
    packs.id = "1 pack";
    packs.many = "%d packs";
    const auto german = lang::pluralOf("nplurals=2; plural=(n != 1);", "de"), french = lang::pluralOf("nplurals=2; plural=(n > 1);", "fr");
    packs.texts = {"1 Paket", "%d Pakete"};
    check(lang::refused(packs, german).empty(), "a form for 1 alone may do without the number");
    check(!lang::refused(packs, french).empty(), "one for 0 and 1 may not");
    packs.texts = {"%d paquet", "%d paquets"};
    check(lang::refused(packs, french).empty() && lang::refused(packs, german).empty(), "and is good with it");
    packs.texts = {"%d Pakete"};
    check(!lang::refused(packs, german).empty() && lang::refused(packs, lang::pluralOf("", "zh-Hans")).empty(), "as many forms as the language has");
}

void numbers() {
    std::puts("Rules for numbers");
    const auto forms = [](const lang::Plural& p, std::vector<int> wanted) {
        const long long at[]{0, 1, 2, 5, 11, 21, 22, 101, 112};
        for (std::size_t i = 0; i < std::size(at); ++i)
            if (p.of(at[i]) != wanted[i]) return false;
        return true;
    };
    check(forms(lang::pluralOf("nplurals=2; plural=(n != 1);", "xx"), {1, 0, 1, 1, 1, 1, 1, 1, 1}), "German");
    check(forms(lang::pluralOf("nplurals=2; plural=(n > 1);", "xx"), {0, 0, 1, 1, 1, 1, 1, 1, 1}), "French");
    check(forms(lang::pluralOf("nplurals=1; plural=0;", "xx"), {0, 0, 0, 0, 0, 0, 0, 0, 0}), "Chinese");
    const char russian[] = "nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);";
    check(forms(lang::pluralOf(russian, "xx"), {2, 0, 1, 2, 2, 0, 1, 0, 2}), "Russian, a choice in a choice");
    check(forms(lang::pluralOf("", "fr"), {0, 0, 1, 1, 1, 1, 1, 1, 1}) && lang::pluralOf("", "zh-Hans").forms == 1 && lang::pluralOf("", "ru").forms == 3 && lang::pluralOf("", "xx").forms == 2,
          "without a rule, the one the language is known to have");
    for (const char* bad : {"nplurals=2; plural=n!=;", "nplurals=2; plural=n/0;", "nplurals=2; plural=n;", "nplurals=99; plural=0;", "nplurals=2; plural=((((n!=1);", "nplurals=2; plural=system(1);", "junk"})
        check(lang::pluralOf(bad, "de").rule == "n != 1", (std::string("a rule that is none: ") + bad).c_str());
    check(lang::pluralOf("nplurals=2; plural=" + std::string(100000, '(') + "n;", "de").rule == "n != 1", "and one that never ends");
}

void asking() {
    std::puts("Asking");
    const char* const english = "Play";
    lang::setSources({});
    check(lang::english() && lang::tr(english) == english && lang::label("Play##open") == std::string("Play##open"), "in English a string is itself, at the same place");
    check(lang::trn(1, "1 pack", "%d packs") == std::string("1 pack") && lang::trn(0, "1 pack", "%d packs") == std::string("%d packs"), "and a number has English's two forms");
    const auto before = lang::generation();
    const std::string table = std::string(head) + entry("Play", "Abspielen") + entry("Stop", "Halt") + entry("Halt", "Halt") + entry("%d keys", "%s Tasten") + entry("Later", "") +
                              "msgctxt \"the body\"\n" + entry("Back", "R\xC3\xBC" "cken") + entry("Back", "Zur\xC3\xBC" "ck") + "#, fuzzy\n" + entry("Guess", "Rate") +
                              "msgid \"1 pack\"\nmsgid_plural \"%d packs\"\nmsgstr[0] \"1 Paket\"\nmsgstr[1] \"%d Pakete\"\n\n" +
                              "msgid \"1 key\"\nmsgid_plural \"%d keys here\"\nmsgstr[0] \"%d Taste\"\nmsgstr[1] \"%d Tasten\"\n\n" + entry("{name} is not near.", "{name} ist nicht in der N\xC3\xA4he.") +
                              entry("The clip is broken.", "Der Clip ist kaputt.") + entry("{who} by {name}", "von {name}: {who}") + entry("{file} was not read: {why}", "{file} nicht gelesen. {why}") +
                              "msgid \"{n} file was read.\"\nmsgid_plural \"{n} files were read.\"\nmsgstr[0] \"{n} Datei gelesen.\"\nmsgstr[1] \"{n} Dateien gelesen.\"\n";
    lang::setSources({{"de", table}});
    check(lang::english() && lang::generation() == before, "a table is not used until it is chosen");
    check(lang::use("DE") && !lang::english() && lang::inUse() == "de" && lang::generation() == before + 1, "chosen, by its code in any case");
    same(TR("Play"), "Abspielen", "a string");
    check(lang::tr("Not there") == std::string("Not there") && lang::tr(english) != english, "one that is not there stays English");
    check(lang::tr("") == std::string() && lang::tr(static_cast<const char*>(nullptr)) == nullptr, "nothing stays nothing, and is not the header");
    same(TR("%d keys"), "%d keys", "one with other values than its English is left out");
    same(std::string(TR("Later")) + TR("Guess"), "LaterGuess", "so are an empty one and a guess");
    same(std::string(TRC("the body", "Back")) + "/" + TR("Back") + "/" + TRC("elsewhere", "Back"), "R\xC3\xBC" "cken/Zur\xC3\xBC" "ck/Back", "one word, twice, by its context");
    same(TRL("Play##open"), "Abspielen###Play##open", "a label keeps the whole English one as its ID");
    same(TRL("Play###row 3"), "Abspielen###row 3", "and an ID of its own where it has one");
    check(std::string(TRL("Stop")) != TRL("Halt") && TRL("##none") == std::string("##none") && TRL("Not there##x") == std::string("Not there##x"), "two that translate alike are two, and one without words is as it was");
    check(TRL("Play##open") == TRL("Play##open"), "a label is made once");
    same(lang::label(std::string("Play") + "##" + std::to_string(7)), "Abspielen###Play##7", "one put together as it is drawn");
    same(TRLF("{who} by {name}##{n}", {"who", "Ann"}, {"name", "Bo"}, {"n", 3}), "von Bo: Ann###Ann by Bo##3", "one with values: its ID is the whole of it in English");
    same(TRLF("{who} by {name}###{n}", {"who", "Ann"}, {"name", "Bo"}, {"n", 3}), "von Bo: Ann###3", "and its own ID where it has one");
    same(TRLF("Not there {n}##x", {"n", 3}), "Not there 3##x", "and without words as it was");
    same(TRLC("the body", "Back##b"), "R\xC3\xBC" "cken###Back##b", "a label with a context");
    same(std::string(TRN(1, "1 pack", "%d packs")) + "/" + TRN(0, "1 pack", "%d packs"), "1 Paket/%d Pakete", "numbers");
    same(TRN(3, "1 pack", "%s packs"), "%s packs", "one looked over with another English is not taken for it");
    same(std::string(TR("1 pack")) + "/" + TR("1 key"), "1 Paket/1 key", "a form for 1 by itself, but not where it wants the number");
    same(TRF("{name} is not near.", {"name", "{name}"}), "{name} ist nicht in der N\xC3\xA4he.", "a value is not read for names");
    same(lang::format("{a} {b} {c} {", {{"a", 1}, {"b", "x"}}), "1 x {c} {", "a name without a value stays");
    check(TRW("Back") == std::wstring(L"Zur\u00FCck") && lang::wide("\xF0\x9F\x98\x80") == std::wstring(L"\xD83D\xDE00"), "as Windows wants it");

    std::puts("Messages");
    const auto why = std::string(TR_MARK("The clip is broken."));
    const auto said = TR_SAY("{file} was not read: {why}", {"file", "a.fbx"}, lang::inner("why", why));
    same(said, "a.fbx was not read: The clip is broken.", "made in English");
    same(lang::shown(said), "a.fbx nicht gelesen. Der Clip ist kaputt.", "and drawn translated, what is in it too");
    const auto count = TRN_SAY(2, "{n} file was read.", "{n} files were read.", {"n", 2});
    same(count + "/" + lang::shown(count), "2 files were read./2 Dateien gelesen.", "with a number");
    same(lang::shown(lang::joined(count, said)), "2 Dateien gelesen. a.fbx nicht gelesen. Der Clip ist kaputt.", "two, one after the other");
    same(lang::shown(why) + "/" + lang::shown("Nobody said this.") + "/" + lang::shown(""), "Der Clip ist kaputt./Nobody said this./", "one without values, one of nobody's, and none");
    same(lang::shown(lang::message("{name} is not near.", {{"name", "The clip is broken."}})), "The clip is broken. ist nicht in der N\xC3\xA4he.", "a name that reads like a sentence of F.A.P.S's stays");
    same(lang::shown(count + "\nNobody said this.\n" + why), "2 Dateien gelesen.\nNobody said this.\nDer Clip ist kaputt.", "of several lines, each by itself");
    same(lang::cut(said, 20) + "/" + lang::shown(lang::cut(said, 20)), "a.fbx was not read: .../a.fbx nicht gelesen....", "one cut short, and its translation cut as short");
    same(lang::cut(why, 200), why, "one short enough stays whole");
    for (int i = 0; i < 5000; ++i) lang::message("{name} is not near.", {{"name", std::to_string(i)}});
    same(lang::shown("4999 is not near."), "4999 ist nicht in der N\xC3\xA4he.", "of very many, the last are known");
    {
        lang::InEnglish now;
        same(std::string(TR("Play")) + "/" + lang::shown(said), "Play/a.fbx was not read: The clip is broken.", "for the log, all of it is English");
        std::string elsewhere;
        std::thread([&] { elsewhere = TR("Play"); }).join();
        same(elsewhere, "Abspielen", "on this thread alone");
    }
    same(lang::inEnglish([] { return std::string(TR("Play")); }) + TR("Play"), "PlayAbspielen", "and only while it lasts");

    std::puts("Changing it");
    const char* const kept = TR("Play");
    const char* const label = TRL("Play##open");
    check(!lang::use("xx") && lang::english() && lang::inUse() == "en", "one there is no table for is English");
    same(lang::shown(said), said, "a message goes along");
    lang::setSources({{"de", std::string(head) + entry("Play", "Los")}});
    lang::use("de");
    same(TR("Play"), "Los", "another table");
    same(std::string(kept) + label, "AbspielenAbspielen###Play##open", "what was given out before is still good");
    std::thread asker([] {
        for (int i = 0; i < 20000; ++i)
            if (const std::string now = TR("Play"); now != "Los" && now != "Play") std::abort();
    });
    for (int i = 0; i < 200; ++i) lang::use(i % 2 ? "de" : "en");
    asker.join();
    check(true, "asked from another thread while it changes");

    std::puts("The made-up language");
    lang::use("pseudo");
    const std::string pseudo = TR("%d of {name}, 50%% on");
    std::string takes;
    check(pseudo.front() == '[' && pseudo.back() == ']' && lang::conversions(pseudo.c_str(), takes) && takes == "d" && lang::namesIn(pseudo.c_str()) == "{name}" && pseudo.find("%%") != std::string::npos,
          "keeps the values, the names and the signs");
    check(pseudo.size() > std::strlen("%d of {name}, 50%% on") * 5 / 4 && !lang::each([](const std::string&) {}), "is longer, and has no end");
    lang::use("en");
}

void files() {
    std::puts("The player's files over the built-in ones");
    const std::string built = std::string(head) + entry("Play", "Abspielen") + entry("Stop", "Stopp") + entry("Next", "") + "msgid \"1 pack\"\nmsgid_plural \"%d packs\"\nmsgstr[0] \"\"\nmsgstr[1] \"\"\n";
    lang::setSources({{"de", built}, {"DE", "msgid \"Play\"\nmsgstr \"Los\"\n\nmsgid \"Next\"\nmsgstr \"Weiter\"\n\nmsgid \"Stop\"\nmsgstr \"%s\"\n", true}, {"es", "msgid \"Play\"\nmsgstr \"Reproducir\"\n", true}, {"en", entry("Play", "x"), true}});
    const auto all = lang::languages();
    check(all.size() == 3 && all[0].code == "en" && all[1].code == "de" && all[1].name == "Deutsch" && all[1].player && all[1].used == 3 && all[2].name == "es", "English, German with their file, and a language of theirs");
    check(all.size() == 3 && all[1].problems.size() == 1 && all[1].problems[0].find("FAPS\\Languages\\DE.po, line 7: \"Stop\" is not used") == 0, "what is wrong with a file is told, by its line");
    lang::use("de");
    same(std::string(TR("Play")) + "/" + TR("Next") + "/" + TR("Stop"), "Los/Weiter/Stopp", "theirs wins, a bad one of theirs does not");
    const auto out = lang::read(lang::toTranslate("de"));
    check(out.entries.size() == 4 && out.of("X-Language-Name") == "Deutsch" && out.entries[0].texts[0] == "Los" && out.entries[2].id == "Next" && out.entries[2].texts[0] == "Weiter" && out.entries[3].texts.size() == 2,
          "the language as a file to work on has every string, with what there is");
    const auto fresh = lang::read(lang::toTranslate("new"));
    check(fresh.entries.size() == 4 && fresh.entries[0].texts[0].empty() && !fresh.notes.empty() && fresh.of("Language") == "new", "and a new one has them all to do");
    lang::setSources({{"de", built}, {"de", "msgid \"\"\nmsgstr \"Plural-Forms: nplurals=1; plural=0;\\n\"\n\nmsgid \"1 pack\"\nmsgid_plural \"%d packs\"\nmsgstr[0] \"%d\"\n", true}});
    check(lang::languages()[1].problems.size() == 1, "forms by another rule than the built-in ones are not mixed with them");
    lang::setSources({{"de", built}, {"de", "msgid \"\"\nmsgstr \"Plural-Forms: nplurals=2; plural=n!=1;\\n\"\n\nmsgid \"1 pack\"\nmsgid_plural \"%d packs\"\nmsgstr[0] \"1 P\"\nmsgstr[1] \"%d P\"\n", true}});
    lang::use("de");
    same(TRN(2, "1 pack", "%d packs"), "%d P", "the same rule written another way is the same");
    lang::setSources({{"de", built}, {"de", "msgid \"\"\nmsgstr \"X-Language-Name: " + std::string(61, 'D') + "\\n\"\n", true}});
    same(lang::languages()[1].name, "Deutsch", "a name that would not fit the list of languages is none");
    std::string wrong;
    for (int i = 0; i < 5000; ++i) wrong += entry(("Not there " + std::to_string(i)).c_str(), "%s") + "nonsense\n";
    lang::setSources({{"de", built}, {"de", wrong, true}});
    const auto most = lang::languages()[1];
    check(most.problems.size() == 100 && most.more == 4901, "of five thousand things wrong a hundred are kept, and the rest counted");
    lang::setSources({});
    check(lang::english() && lang::inUse() == "en", "with its tables gone, a language is English");
}

// The tables that ship, each time with other damage: bytes changed, lines swapped, taken out and put in twice, the end torn
// off. Whatever is left of them, what is handed out can be used.
void damaged() {
    std::puts("Damaged tables");
    language::start();
    std::vector<lang::Entry> all;
    for (auto& e : lang::read(lang::toTranslate("new")).entries) all.push_back(std::move(e));
    std::vector<std::string> whole;
    for (const char* code : {"de", "fr", "zh-Hans"}) whole.push_back(lang::toTranslate(code));
    unsigned seed = 12345;
    const auto any = [&](std::size_t below) { seed = seed * 1664525 + 1013904223; return below ? (seed >> 8) % below : 0; };
    const char* const nasty[]{"%", "%s", "%n", "\"", "\\", "\n", "##", "{", "}", "msgid \"", "msgstr[", "msgid_plural \"%d\"\n", "\xFF", "\xC3", "Plural-Forms: nplurals=6; plural=n%7;", "#~ ", "msgctxt \"x\"\n"};
    std::size_t looked = 0, bad = 0, translated = 0;
    for (int round = 0; round < 150; ++round) {
        auto text = whole[static_cast<std::size_t>(round) % whole.size()];
        for (std::size_t n = 1 + any(400); n; --n) {
            const auto at = any(text.size());
            switch (any(5)) {
            case 0: text[at] = static_cast<char>(any(256)); break;
            case 1: text.insert(at, nasty[any(std::size(nasty))]); break;
            case 2: text.erase(at, any(200)); break;
            case 3: text.insert(any(text.size()), text.substr(at, any(300))); break;
            default: text[at] = '\0'; break;
            }
        }
        if (round % 5 == 0) text.resize(any(text.size()));
        lang::setSources({{"de", round % 2 ? whole[0] : std::string()}, {"de", text, true}});
        lang::use("de");
        for (const auto& e : all) {
            const auto look = [&](const std::string& english, const std::string& got) {
                ++looked;
                translated += got != english;
                if (got == english) return;
                std::string wanted, has;
                const bool format = lang::conversions(english.c_str(), wanted), still = lang::conversions(got.c_str(), has);
                // A form for 1 may leave its number out: a value more than is asked for is never read. And an English with a bare
                // % ("5% barely") is no format: it is never drawn as one.
                if ((format && (!still || (has != wanted && !(has.empty() && !e.many.empty())))) || got.find("##") != std::string::npos) ++bad, std::printf("       \"%s\" for \"%s\"\n", got.c_str(), english.c_str());
            };
            if (e.many.empty()) look(e.id, e.context.empty() ? lang::tr(e.id.c_str()) : lang::trc(e.context.c_str(), e.id.c_str()));
            else for (const int n : {0, 1, 2, 7}) look(n == 1 ? e.id : e.many, lang::trn(n, e.id.c_str(), e.many.c_str()));
        }
    }
    check(looked > 200000 && translated > looked / 4 && !bad, (std::to_string(looked) + " texts asked for, " + std::to_string(translated) + " of them translated, " + std::to_string(bad) + " with other values").c_str());
    lang::setSources({});
}

void computer() {
    std::puts("What the computer says");
    const auto options = [](const char* line) { return language::fromGameOptions(std::string("<?xml version=\"1.0\"?>\n<EngineOptionLanguage Name=\"_languageOption\">\n <OptionStringVector Name=\"_voiceLanguage\" _value=\"ENG\"/>\n") + line + "\n</EngineOptionLanguage>"); };
    same(options("<OptionStringVector Name=\"_textLanguage\" _value=\"GER\"/>"), "de", "the game's text");
    same(options("<OptionStringVector _value=\"zho-cn\" Name=\"_textLanguage\"></OptionStringVector>"), "zh-Hans", "either way round, in any case");
    same(options("") + options("<OptionStringVector Name=\"_textLanguage\" _value=\"KLI\"/>") + options("<OptionStringVector Name=\"_textLanguage\"/>") + language::fromGameOptions("") + language::fromGameOptions("\"_textLanguage\""), "",
         "nothing where it says nothing, something unknown, or is cut short; and never the voices");
    const char* const words[][2]{{"KOR", "ko"}, {"ENG", "en"}, {"JPN", "ja"}, {"RUS", "ru"}, {"TUR", "tr"}, {"SPA-ES", "es"}, {"SPA-MX", "es-419"}, {"FRE", "fr"}, {"ITA", "it"}, {"POL", "pl"}, {"POR-BR", "pt-BR"}, {"ZHO-TW", "zh-Hant"}, {"ARA", "ar"}};
    bool every = true;
    for (const auto& w : words) every = every && options((std::string("<OptionStringVector Name=\"_textLanguage\" _value=\"") + w[0] + "\">").c_str()) == w[1];
    check(every, "each of the game's languages");
    const char acf[] = "\"AppState\"\n{\n\t\"appid\"\t\t\"3321460\"\n\t\"name\"\t\t\"Crimson Desert\"\n\t\"installdir\"\t\t\"Crimson Desert\"\n\t\"InstalledDepots\"\n\t{\n\t\t\"1\"\n\t\t{\n\t\t\t\"language\"\t\"french\"\n\t\t}\n\t}\n"
                       "\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\t\"schinese\"\n\t}\n\t\"MountedConfig\"\n\t{\n\t\t\"language\"\t\t\"english\"\n\t}\n}\n";
    const auto game = language::fromManifest(acf);
    same(game.folder + "/" + game.language, "Crimson Desert/zh-Hans", "Steam's language for the game, from the one place that has it");
    check(language::fromManifest("").language.empty() && language::fromManifest("\"AppState\" { \"installdir\" \"x\" } } \"").folder == "x" && language::fromManifest("{{{\"a\" \"").language.empty(), "a record cut short or empty");
    same(language::fromManifest("\"AppState\"{\"installdir\" \"a\\\\b\" \"UserConfig\"{\"language\" \"german\"}}").folder, "a\\b", "escapes in it");
    same(language::fromWindows(0x0407) + language::fromWindows(0x0C07).substr(0, 2) + language::fromWindows(0x040C).substr(0, 2) + language::fromWindows(0x0409).substr(0, 2), "de-DEdefren", "Windows' languages");
    same(language::fromWindows(0x0804) + "/" + language::fromWindows(0x1004) + "/" + language::fromWindows(0x0404) + "/" + language::fromWindows(0x0C04) + "/" + language::fromWindows(0), "zh-Hans/zh-Hans/zh-Hant/zh-Hant/",
         "its Chinese ones, by their script");
    lang::setSources({{"de", head}, {"fr", head}, {"zh-Hans", head}, {"pt-BR", head, true}});
    same(language::tableFor("de") + language::tableFor("de-AT") + language::tableFor("FR-ca") + language::tableFor("pt") + language::tableFor("en"), "dedefrpt-BRen", "the table for a language, or for its nearest");
    same(language::tableFor("zh-Hant") + "/" + language::tableFor("ko") + language::tableFor("") + "/" + language::tableFor("es-419"), "zh-Hans//", "traditional Chinese has the simplified one, and Korean none");
    lang::setSources({{"zh-Hans", head}, {"zh-Hant", head, true}});
    same(language::tableFor("zh-Hant"), "zh-Hant", "unless there is one for it");
    check(language::goodCode("es") && language::goodCode("pt-BR") && language::goodCode("zh-Hant") && !language::goodCode("en") && !language::goodCode("auto") && !language::goodCode("my file") && !language::goodCode("x") &&
              !language::goodCode("..") && !language::goodCode("pseudo"),
          "what a file may be called");
    same(language::inForm("ES") + "/" + language::inForm("pt_br") + "/" + language::inForm("ZH_hans") + "/" + language::inForm("zh-hans-cn") + "/" + language::inForm("es_419") + "/" + language::inForm("ca-VALENCIA"),
         "es/pt-BR/zh-Hans/zh-Hans-CN/es-419/ca-valencia", "a code in one form, however it is spelled");
    same(language::inForm("de") + language::inForm("en-GB") + language::inForm("zh-Hans") + language::inForm("Auto") + language::inForm("pseudo") + language::inForm("fr_") + "/" + language::inForm("") + language::inForm("-"),
         "deen-GBzh-Hansautopseudofr/", "one that has it stays as it is, and nothing is nothing");
}

void setting() {
    std::puts("The setting, and the tables that ship");
    namespace fs = std::filesystem;
    fs::remove_all(config::folder() / L"FAPS");
    fs::remove(config::folder() / L"FAPS.ini");
    language::start();
    check(language::setting() == "auto" && language::automatic() == "en" && lang::english(), "as made it is automatic, and outside the game English");
    const auto began = std::chrono::steady_clock::now();
    language::start();
    const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    check(took < 1000., ("the tables are read in " + std::to_string(static_cast<int>(took + .5)) + " ms").c_str());
    const auto shipped = lang::languages();
    check(shipped.size() == 4 && shipped[1].name == "Deutsch" && shipped[2].name == "Fran\xC3\xA7" "ais" && shipped[3].name == "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87", "English, Deutsch, Fran\xC3\xA7" "ais and \xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87 are built in");
    for (const auto& one : shipped) {
        check(one.problems.empty(), (one.name + ": every entry can be used, " + std::to_string(one.used) + " so far").c_str());
        for (const auto& p : one.problems) std::printf("       %s\n", p.c_str());
    }
    language::choose("fr");
    std::wstring kept;
    check(lang::inUse() == "fr" && config::textIn(config::own(), L"Settings", L"Language", kept) && kept == L"fr", "one chosen is used and kept");
    language::start();
    check(lang::inUse() == "fr" && language::setting() == "fr", "at the next start too");
    language::choose("auto");
    check(lang::english() && !config::textIn(config::own(), L"Settings", L"Language", kept), "back to automatic, nothing is kept");
    {
        std::ofstream(config::folder() / L"FAPS.ini") << "[Settings]\nLanguage=de\n";
        language::start();
        check(lang::inUse() == "de", "FAPS.ini has one");
        language::choose("auto");
        check(lang::english() && config::textIn(config::own(), L"Settings", L"Language", kept) && kept == L"auto", "and automatic is then what is kept");
        fs::remove(config::folder() / L"FAPS.ini");
        config::remove(L"Settings", L"Language");
    }
    fs::create_directories(language::folder());
    std::ofstream(language::folder() / L"nl.po", std::ios::binary) << "msgid \"\"\nmsgstr \"X-Language-Name: Nederlands\\n\"\n\n" << entry("Play", "Spelen") << entry("%d keys", "toetsen");
    std::ofstream(language::folder() / L"my own.po", std::ios::binary) << entry("Play", "x");
    std::ofstream(language::folder() / L"note.txt", std::ios::binary) << "x";
    logged.clear();
    language::readAgain();
    check(lang::has("nl") && lang::languages().size() == 5 && lang::languages().back().name == "Nederlands", "a file put in the folder is a language once it is read again");
    check(logged.find("my own.po is not used") != std::string::npos && logged.find("nl.po, line 7: \"%d keys\" is not used") != std::string::npos, "and FAPS.log has what was wrong");
    language::choose("nl");
    same(TR("Play"), "Spelen", "chosen");
    for (const bool little : {true, false}) {
        const auto text = lang::wide("msgid \"Play\"\nmsgstr \"\xE6\x92\xAD\xE6\x94\xBE\"\n");
        std::string bytes = little ? "\xFF\xFE" : "\xFE\xFF";
        for (const auto c : text) {
            const char low = static_cast<char>(c & 0xff), high = static_cast<char>(c >> 8);
            bytes += little ? low : high;
            bytes += little ? high : low;
        }
        std::ofstream(language::folder() / L"ja.po", std::ios::binary | std::ios::trunc) << bytes;
        language::readAgain();
        language::choose("ja");
        same(TR("Play"), "\xE6\x92\xAD\xE6\x94\xBE", little ? "a file saved as Unicode by Notepad" : "and the other way round");
    }
    language::cannotBeDrawn();
    check(lang::english() && language::setting() == "ja" && logged.find("no font here for ja") != std::string::npos, "with no letters for it, it is English, and the setting is kept");
    fs::remove(language::folder() / L"ja.po");
    language::choose("nl");
    fs::remove(language::folder() / L"nl.po");
    language::readAgain();
    check(lang::english() && language::setting() == "nl" && logged.find("nl is set, and there is no table for it") != std::string::npos, "with its file gone it is English, and the setting is kept for when it is back");
    // Files, and a setting, with their codes spelled another way.
    const auto named = [](const wchar_t* file, const char* name, const char* play) {
        std::ofstream(language::folder() / file, std::ios::binary) << "msgid \"\"\nmsgstr \"X-Language-Name: " << name << "\\n\"\n\n" << entry("Play", play) << entry("%d keys", "x");
    };
    named(L"ES.po", "Espa\xC3\xB1ol", "Reproducir");
    named(L"pt_BR.po", "Portugu\xC3\xAAs", "Tocar");
    named(L"ZH_hans.po", "\xE4\xB8\xAD\xE6\x96\x87", "\xE6\x92\xAD\xE6\x94\xBE");
    std::ofstream(language::folder() / L"My_own file.po", std::ios::binary) << entry("Play", "x");
    logged.clear();
    language::readAgain();
    std::string codes;
    for (const auto& one : lang::languages()) codes += one.code + " ";
    same(codes, "en de fr zh-Hans es pt-BR ", "ES.po, pt_BR.po and ZH_hans.po are es, pt-BR and the zh-Hans there is");
    check(logged.find("My_own file.po is not used") != std::string::npos && logged.find("pt_BR.po, line 7: \"%d keys\" is not used") != std::string::npos, "and FAPS.log has their names as they are in the folder");
    same(language::tableFor("pt-BR") + language::tableFor("pt") + language::tableFor("es-419") + language::tableFor("zh-Hant"), "pt-BRpt-BReszh-Hans", "Automatic finds them");
    for (const auto& [set, code, play] : {std::array<const char*, 3>{"es", "es", "Reproducir"}, {"ES", "es", "Reproducir"}, {"pt_BR", "pt-BR", "Tocar"}, {"PT-br", "pt-BR", "Tocar"}, {"zh_HANS", "zh-Hans", "\xE6\x92\xAD\xE6\x94\xBE"},
                                          {"DE", "de", nullptr}, {"EN", "en", nullptr}, {"AUTO", "auto", nullptr}}) {
        config::write(L"Settings", L"Language", lang::wide(set));
        language::start();
        const bool inUse = lang::inUse() == (std::strcmp(code, "auto") == 0 ? "en" : code);
        check(language::setting() == code && inUse && (!play || std::strcmp(TR("Play"), play) == 0), (std::string("Language=") + set + " in Settings.ini is " + code).c_str());
    }
    for (const auto* file : {L"ES.po", L"pt_BR.po", L"ZH_hans.po", L"My_own file.po"}) fs::remove(language::folder() / file);
    language::choose("auto");
    language::readAgain();
    std::string why;
    const auto path = language::writeOut(why);
    check(!path.empty() && why.empty() && path.filename() == L"new.po" && fs::file_size(path) > 200, "a file to translate is written");
    language::readAgain();
    check(!lang::has("new"), "and is not read as one of theirs");
    language::choose("auto");
    fs::remove_all(config::folder() / L"FAPS");
}
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    char text[2048]{};
    va_list args;
    va_start(args, format);
    vsnprintf_s(text, sizeof text, _TRUNCATE, format, args);
    va_end(args);
    logged += text;
    logged += '\n';
}
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    reader();
    refusals();
    numbers();
    asking();
    files();
    computer();
    setting();
    damaged();
    std::printf(failures ? "%d FAILED\n" : "All language checks passed.\n", failures);
    return failures ? 1 : 0;
}
