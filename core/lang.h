#pragma once

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// The window's languages. English is written in the source and is the key: what is drawn goes through tr(), which gives
// the chosen language's words for it, or the English itself where there are none. Only what is drawn is translated: what
// is stored, compared, written to a file or the log, or handed to another mod stays English.
//
// The tables are gettext .po files: lang\<code>.po in the source, built into FAPS.asi, and the player's own in
// bin64\FAPS\Languages, which win entry by entry and may add a language (game/language.h finds and reads them). Every
// entry is looked over as a table is made: one whose values are not its English's is left out, so a slip in a file shows
// as a sentence in English and never as a crash.
//
// Any thread may ask, at any time, and what tr() returns stays good for as long as the game runs.
namespace faps::lang {

// ---- Marking a string ------------------------------------------------------------------------------------
// tools\strings.py finds the strings by these, so what is marked is always a plain literal.

const char* tr(const char* english);
std::string tr(const std::string& english);
// The same words may need two translations ("Back" of a body, "Back" to the list): the context tells them apart.
const char* trc(const char* context, const char* english);
// By number: `one` is the sentence for 1, `many` for every other, as English has it. A language may have more forms.
const char* trn(long long n, const char* one, const char* many);
// A widget's label: the words translated, its ID made of the English label whatever the language. "Play##open" reads
// "Abspielen" in German and has "###Play##open" for an ID, so two that translate alike never clash. In English it is itself,
// which is another ID: where one is kept by, ui/words.h has steady().
const char* label(const char* english);
std::string label(const std::string& english);
const char* labelc(const char* context, const char* english);
// For Windows' own dialogs.
std::wstring wide(const char* text);

#define TR(text) ::faps::lang::tr(text "")
#define TRC(context, text) ::faps::lang::trc(context "", text "")
#define TRN(n, one, many) ::faps::lang::trn(n, one "", many "")
#define TRL(text) ::faps::lang::label(text "")
#define TRLC(context, text) ::faps::lang::labelc(context "", text "")
#define TRW(text) ::faps::lang::wide(::faps::lang::tr(text ""))
// For a table, a default or anything kept: the English itself, translated where it is drawn (lang::tr, lang::label).
#define TR_MARK(text) text ""
#define TRC_MARK(context, text) text ""

// ---- Sentences with values -------------------------------------------------------------------------------

struct Value {
    std::string name, text;
    bool message = false;  // one of F.A.P.S's own sentences (below), to be read in the player's language as well
    Value(const char* n, std::string t) : name(n), text(std::move(t)) {}
    Value(const char* n, const char* t) : name(n), text(t ? t : "") {}
    Value(const char* n, std::string_view t) : name(n), text(t) {}
    template <class Whole, class = std::enable_if_t<std::is_integral_v<Whole>>>
    Value(const char* n, Whole t) : name(n), text(std::to_string(t)) {}
};
using Values = std::initializer_list<Value>;

// Each {name} becomes its value. What a value says is never read for names, and a name without a value stays as it is.
std::string format(const char* text, Values values);

// A widget's label with values in it: read in the language, its ID the whole of it in English.
std::string label(const char* english, Values values);

#define TRF(text, ...) ::faps::lang::format(::faps::lang::tr(text ""), {__VA_ARGS__})
#define TRLF(text, ...) ::faps::lang::label(text "", {__VA_ARGS__})
#define TRNF(n, one, many, ...) ::faps::lang::format(::faps::lang::trn(n, one "", many ""), {__VA_ARGS__})

// ---- Messages: English kept, the player's language drawn --------------------------------------------------
// What goes to FAPS.log as well as the window, is compared, or is handed to another mod is made once, in English, and is
// passed on as any other string. How it was made is remembered, and shown() makes it again in the player's language.

std::string message(const char* english, Values values = {});
std::string messageN(long long n, const char* one, const char* many, Values values = {});
// One without values whose words may need two translations, as trc() has them.
std::string messageC(const char* context, const char* english);
// A value that is itself a message.
Value inner(const char* name, const std::string& text);
// One after the other.
std::string joined(const std::string& first, const std::string& second, const char* between = " ");
// A message longer than `width` bytes cut to that and "...", as is what shown() makes of it. A shorter one as it is.
std::string cut(const std::string& text, std::size_t width);
// Where it is drawn. A sentence without values needs no message(): marked with TR_MARK, it is found by its English. Nor
// do lines need joined(): of several, those that are messages are made again one by one, and the others stay.
std::string shown(const std::string& english);

#define TR_SAY(text, ...) ::faps::lang::message(text "", {__VA_ARGS__})
#define TRN_SAY(n, one, many, ...) ::faps::lang::messageN(n, one "", many "", {__VA_ARGS__})

// While one of these stands, its thread is answered in English: for a line of the log made by what also draws.
class InEnglish {
public:
    InEnglish();
    ~InEnglish();
    InEnglish(const InEnglish&) = delete;
    InEnglish& operator=(const InEnglish&) = delete;
};
template <class Make> auto inEnglish(Make&& make) {
    InEnglish now;
    return make();
}

// ---- The .po files ---------------------------------------------------------------------------------------

struct Entry {
    std::string context, id, many;   // `many` is empty for a string without a number
    std::vector<std::string> texts;  // one, or one for each of the language's forms
    std::vector<std::string> notes;  // its comment lines, as written
    bool fuzzy = false;              // marked as a guess to be looked at: not used
    int line = 0;
};
struct File {
    std::vector<std::string> notes;           // the comment lines at its top
    std::map<std::string, std::string> head;  // "Language", "Plural-Forms", "X-Language-Name" ...
    std::vector<Entry> entries;
    std::vector<std::string> problems;        // the first of them
    std::size_t more = 0;                     // and how many there were beyond those
    std::string of(const char* name) const;
};
File read(std::string_view text);
std::string write(const File& file);

// A language's rule for numbers, as the file's Plural-Forms gives it, or as the language is known to have it.
struct Plural {
    int forms = 2;
    std::string rule = "n != 1";
    int of(long long n) const;
};
Plural pluralOf(const std::string& header, const std::string& code);

// Why an entry's translation is not used; empty when it is good. The values must be its English's: the same printf
// conversions in the same order, the same {names}. A "##" would cut a label short and change its ID, and one many times as
// long as its English is a file gone wrong: a window would be made of nothing else.
std::string refused(const Entry& entry, const Plural& plural);
// The conversions of a printf format, "%.2f of %s" as "f s"; false when it is none ("100% of it").
bool conversions(const char* text, std::string& out);
std::string namesIn(const char* text);  // "{name}{other}", each once, sorted

// ---- The languages ---------------------------------------------------------------------------------------

struct Source {
    std::string code, text;
    bool player = false;  // their own file: wins over what is built in, entry by entry
    std::string file;     // its name as they spelled it ("pt_BR"), for what is said of it; empty: as the code
};
struct Language {
    std::string code, name;  // "de", "Deutsch": its own name for itself
    bool player = false;     // some of it, or all, from the player's files
    std::size_t used = 0;    // entries it has
    std::vector<std::string> problems;  // the first of them
    std::size_t more = 0;               // and how many there were beyond those
};

// Every file there is, the built-in ones first. The language in use is made anew from them.
void setSources(std::vector<Source> sources);
// Those that can be chosen: English first, then as the sources have them.
std::vector<Language> languages();
bool has(const std::string& code);
// Puts a language to use; English, and false, for one there is no table for. "pseudo" is no language: every string that
// comes through here with accents, in brackets and longer, to see what does not and what has no room (for the tests).
bool use(const std::string& code);
std::string inUse();
bool english();     // nothing is translated
bool chinese();     // drawn with Chinese letter shapes first
bool traditional();
// Goes up each time the words change, for what keeps text it has drawn.
unsigned generation();
// Every text of the language in use, for the fonts. False when there is no end to them ("pseudo").
bool each(const std::function<void(const std::string&)>& take);

// The language as a file to work on: every string there is, with what it has so far; `code` may be a new one.
std::string toTranslate(const std::string& code);

}
