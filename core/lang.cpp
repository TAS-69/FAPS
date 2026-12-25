#include "lang.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>

namespace faps::lang {
namespace {

constexpr char contextEnd = '\4';  // between a context and its string, as gettext has it

// One language, as it is asked. Never changed once it is in use, but for the labels made from it as they are drawn.
struct Table {
    std::string code;
    bool pseudo = false;
    Plural plural;
    std::deque<std::string> kept;  // what the views and pointers below are of
    std::unordered_map<std::string_view, const char*> texts;
    struct Forms {
        const char* many;  // the English it was looked over with: another one's values are not known to fit
        std::vector<const char*> texts;
    };
    std::unordered_map<std::string_view, Forms> forms;
    mutable std::mutex making;
    mutable std::unordered_map<std::string, std::string> labels, madeUp;

    const char* find(std::string_view key) const {
        const auto at = texts.find(key);
        return at == texts.end() ? nullptr : at->second;
    }
};

// What tr() reads, from any thread: null is English. A table that was in use is kept for good, since a pointer into it
// may still be on its way to being drawn.
std::atomic<const Table*> now{nullptr};
std::atomic<unsigned> changes{0};
thread_local int englishOnly = 0;

const Table* table() { return englishOnly ? nullptr : now.load(std::memory_order_acquire); }

// ---- Text ------------------------------------------------------------------------------------------------

bool nameLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

// The {name} at the start of the text, or 0: how long it is, braces included.
std::size_t nameAt(const char* text) {
    if (*text != '{') return 0;
    std::size_t at = 1;
    while (nameLetter(text[at])) ++at;
    return at > 1 && text[at] == '}' ? at + 1 : 0;
}

// A conversion at a '%': how long it is, and what it takes. 0 for what is none. A space among the flags is no conversion
// here but asked apart: no format of F.A.P.S's uses one, and "100 % sicher" has one by accident. Nor is one of a thousand
// digits or more: printf would write them all.
std::size_t conversionAt(const char* text, std::string& takes, bool spaces) {
    std::size_t at = 1;
    takes.clear();
    while (text[at] && (std::strchr("-+0#", text[at]) || (spaces && text[at] == ' '))) ++at;
    const auto number = [&] {
        if (text[at] == '*') {
            takes += '*';
            ++at;
            return true;
        }
        const auto from = at;
        while (text[at] >= '0' && text[at] <= '9') ++at;
        return at - from <= 3;
    };
    if (!number()) return 0;
    if (text[at] == '.') {
        ++at;
        if (!number()) return 0;
    }
    while (text[at] && std::strchr("hlLzjtqwI", text[at])) takes += text[at++];
    if (!text[at] || !std::strchr("diouxXeEfFgGaAcspn", text[at])) return 0;
    takes += text[at];
    return at + 1;
}

struct Percent {
    std::string takes;    // "f s"
    bool any = false;     // it has a '%' at all
    bool loose = false;   // one that is neither a conversion nor "%%"
};
Percent percentOf(const char* text, bool spaces) {
    Percent out;
    for (const char* c = text; *c; ++c) {
        if (*c != '%') continue;
        out.any = true;
        if (c[1] == '%') {
            ++c;
            continue;
        }
        std::string takes;
        const auto length = conversionAt(c, takes, spaces);
        if (!length) {
            out.loose = true;
            continue;
        }
        out.takes += (out.takes.empty() ? "" : " ") + takes;
        c += length - 1;
    }
    return out;
}

bool goodUtf8(const std::string& text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        const int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (more < 0 || i + static_cast<std::size_t>(more) >= text.size()) return false;
        for (int k = 1; k <= more; ++k)
            if ((static_cast<unsigned char>(text[i + static_cast<std::size_t>(k)]) & 0xC0) != 0x80) return false;
        i += static_cast<std::size_t>(more) + 1;
    }
    return true;
}

std::string trimmed(std::string_view text) {
    while (!text.empty() && std::strchr(" \t\r\n", text.front())) text.remove_prefix(1);
    while (!text.empty() && std::strchr(" \t\r\n", text.back())) text.remove_suffix(1);
    return std::string(text);
}

// "de_DE" and "DE" are "de" and so on: codes are told apart without case, and with '-'.
std::string codeKey(std::string code) {
    for (char& c : code) c = c == '_' ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return code;
}

// A made-up language: accents on the letters, brackets round the whole, and longer by the 40 % some sentences grow. The
// values and the {names} stay, so what is drawn with it is drawn as with a real one.
std::string pseudoOf(const char* text) {
    static constexpr const char* accents[26]{"å", "ƀ", "ç", "đ", "é", "ƒ", "ğ", "ĥ", "ï", "ĵ", "ķ", "ļ", "ɱ", "ñ", "ö", "ƥ", "ɋ", "ř", "š", "ţ", "ü", "ṽ", "ŵ", "ẋ", "ý", "ž"};
    const auto percent = percentOf(text, false);
    std::string out = "[";
    std::size_t letters = 0;
    for (const char* c = text; *c;) {
        std::size_t whole = nameAt(c);
        std::string takes;
        if (!whole && *c == '%' && !percent.loose) whole = c[1] == '%' ? 2 : conversionAt(c, takes, false);
        if (whole) {
            out.append(c, whole);
            c += whole;
            continue;
        }
        if (*c >= 'a' && *c <= 'z') out += accents[*c - 'a'];
        else out += *c;
        ++letters;
        ++c;
    }
    // In words, so a long sentence still has where to be broken.
    static constexpr const char* more[]{" öñé", " ţŵö", " ţĥřéé", " ƒöüř", " ƒïṽé"};
    static constexpr std::size_t length[]{4, 4, 6, 5, 5};
    std::size_t added = 0;
    for (std::size_t i = 0; added * 10 < letters * 4 && letters > 1; i = (i + 1) % 5) {
        out += more[i];
        added += length[i];
    }
    return out + "]";
}

const char* madeUp(const Table& t, const std::string& text) {
    std::lock_guard lock(t.making);
    auto& made = t.madeUp[text];
    if (made.empty()) made = pseudoOf(text.c_str());
    return made.c_str();
}

// The words for a string, or null. An empty one is never asked: in a .po it is the header.
const char* wordsFor(const Table& t, const char* context, const char* english) {
    if (!*english) return nullptr;
    if (t.pseudo) return madeUp(t, english);
    if (!context) return t.find(english);
    std::string key = context;
    key += contextEnd;
    key += english;
    return t.find(key);
}

// Of the problems of a file, so many are kept in words: a damaged one has as many as it has lines.
constexpr std::size_t mostProblems = 100;
template <class To> void tell(To& to, std::string problem) {
    if (to.problems.size() < mostProblems) to.problems.push_back(std::move(problem));
    else ++to.more;
}

// Why a text may not stand for that English; empty when it may.
std::string mismatch(const std::string& english, const std::string& text) {
    if (text.size() > english.size() * 8 + 200) return "it is far longer than the English";
    const auto theirs = percentOf(english.c_str(), false), ours = percentOf(text.c_str(), true);
    // English with a % of its own ("100% of it") is never used as a format: a % means nothing there. Any other may be.
    if (!theirs.loose) {
        if (!theirs.any && ours.any) return "the English has no %, and here one would be taken for a value";
        if (ours.loose) return "a % that is only a sign is written %% here";
        if (ours.takes != theirs.takes) return "its values must be the English's, in the same order: " + (theirs.takes.empty() ? std::string("none") : "%" + theirs.takes) + ", not " + (ours.takes.empty() ? std::string("none") : "%" + ours.takes);
    }
    if (const auto want = namesIn(english.c_str()), have = namesIn(text.c_str()); want != have)
        return "its {names} must be the English's: " + (want.empty() ? std::string("none") : want) + ", not " + (have.empty() ? std::string("none") : have);
    return {};
}

// ---- Numbers ---------------------------------------------------------------------------------------------

// The rule of a Plural-Forms line: C's own operators over n.
struct Rule {
    const char* at;
    unsigned long long n;
    bool bad = false;

    void space() { while (*at == ' ' || *at == '\t') ++at; }
    bool take(const char* what) {
        space();
        const auto length = std::strlen(what);
        if (std::strncmp(at, what, length) != 0) return false;
        // "=" and "<" are not the start of "==" and "<=": the longer ones are asked first.
        at += length;
        return true;
    }
    unsigned long long value() {
        if (take("!")) return !value();
        if (take("(")) {
            const auto v = choice();
            if (!take(")")) bad = true;
            return v;
        }
        space();
        if (*at == 'n') {
            ++at;
            return n;
        }
        if (*at < '0' || *at > '9') {
            bad = true;
            return 0;
        }
        unsigned long long v = 0;
        while (*at >= '0' && *at <= '9') v = v * 10 + static_cast<unsigned long long>(*at++ - '0');
        return v;
    }
    unsigned long long product() {
        auto v = value();
        for (;;) {
            if (take("*")) {
                v *= value();
                continue;
            }
            const bool rest = take("%");
            if (!rest && !take("/")) return v;
            const auto by = value();
            if (!by) {
                bad = true;
                return 0;
            }
            v = rest ? v % by : v / by;
        }
    }
    unsigned long long sum() {
        auto v = product();
        for (;;) {
            if (take("+")) v += product();
            else if (take("-")) v -= product();
            else return v;
        }
    }
    unsigned long long order() {
        auto v = sum();
        for (;;) {
            if (take("<=")) v = v <= sum();
            else if (take(">=")) v = v >= sum();
            else if (take("<")) v = v < sum();
            else if (take(">")) v = v > sum();
            else return v;
        }
    }
    unsigned long long same() {
        auto v = order();
        for (;;) {
            if (take("==")) v = v == order();
            else if (take("!=")) v = v != order();
            else return v;
        }
    }
    unsigned long long both() {
        auto v = same();
        while (take("&&")) {
            const auto w = same();
            v = v && w;
        }
        return v;
    }
    unsigned long long either() {
        auto v = both();
        while (take("||")) {
            const auto w = both();
            v = v || w;
        }
        return v;
    }
    int deep = 0;
    unsigned long long choice() {
        if (++deep > 32) {
            bad = true;
            return 0;
        }
        const auto v = either();
        unsigned long long out = v;
        if (take("?")) {
            const auto yes = choice();
            if (!take(":")) bad = true;
            const auto no = choice();
            out = v ? yes : no;
        }
        --deep;
        return out;
    }
};

long long ruled(const std::string& rule, long long n, bool& bad) {
    Rule r{rule.c_str(), static_cast<unsigned long long>(n < 0 ? -n : n)};
    const auto v = r.choice();
    r.space();
    bad = r.bad || *r.at;
    return bad ? 0 : static_cast<long long>(v);
}

// ---- What there is ---------------------------------------------------------------------------------------

struct Known {
    std::mutex lock;
    std::vector<Source> sources;
    std::vector<Language> languages;  // without English
    std::vector<std::unique_ptr<Table>> tables;  // all there ever were
    std::map<std::string, const Table*> made;    // of the sources as they are
    std::string code = "en";
};
Known& known() {
    static auto* const k = new Known;  // never put away: a thread may ask while the game closes
    return *k;
}

// What a language's files come to, theirs over the built-in ones.
struct Merged {
    Plural plural;
    std::string name, code;
    bool player = false;
    std::vector<Entry> entries;  // the last good one for each string, and those without a translation
    std::vector<std::string> problems;
    std::size_t more = 0;
};
std::string keyOf(const Entry& e) { return e.context.empty() ? e.id : e.context + contextEnd + e.id; }

// Two rules that count alike, however they are written.
bool alike(const Plural& a, const Plural& b) {
    bool same = a.forms == b.forms;
    for (long long n = 0; n < 220 && same; ++n) same = a.of(n) == b.of(n);
    return same;
}

// Which of a language's forms are for 1 alone. Of the numbers up to 219: a rule goes by the last two digits.
std::vector<bool> forOneAlone(const Plural& plural) {
    std::vector<bool> only(static_cast<std::size_t>((std::max)(plural.forms, 1)), true);
    for (long long n = 0; n < 220; ++n)
        if (n != 1) only[static_cast<std::size_t>(plural.of(n))] = false;
    return only;
}
std::string refusedBy(const Entry& e, const std::vector<bool>& oneAlone);

bool translated(const Entry& e) {
    return !e.fuzzy && !e.texts.empty() && std::all_of(e.texts.begin(), e.texts.end(), [](const std::string& t) { return !t.empty(); });
}

Merged merged(const std::vector<Source>& sources, const std::string& code) {
    Merged out;
    out.plural = pluralOf("", code);
    std::unordered_map<std::string, std::size_t> places;
    for (const auto& source : sources) {
        if (codeKey(source.code) != codeKey(code)) continue;
        const auto file = read(source.text);
        const std::string from = source.player ? "FAPS\\Languages\\" + (source.file.empty() ? source.code : source.file) + ".po" : source.code;
        if (out.code.empty()) out.code = source.code;
        out.player |= source.player;
        if (auto name = file.of("X-Language-Name"); !name.empty() && name.size() <= 60 && goodUtf8(name) && name.find("##") == std::string::npos) out.name = std::move(name);
        for (const auto& p : file.problems) tell(out, from + ", " + p);
        out.more += file.more;
        // Each file's forms are in the order of its own rule, and only those of the same rule go together.
        const auto header = file.of("Plural-Forms");
        const auto plural = pluralOf(header, code);
        const bool sameRule = places.empty() || alike(plural, out.plural);
        if (places.empty()) out.plural = plural;
        const auto oneAlone = forOneAlone(plural);
        for (const auto& e : file.entries) {
            const auto key = keyOf(e);
            const auto at = places.find(key);
            if (!translated(e)) {
                if (at == places.end()) {
                    places[key] = out.entries.size();
                    out.entries.push_back(e);
                    out.entries.back().texts.clear();
                }
                continue;
            }
            auto why = refusedBy(e, oneAlone);
            if (why.empty() && !e.many.empty() && !sameRule) why = "its Plural-Forms are not the ones F.A.P.S has for this language";
            if (!why.empty()) {
                tell(out, from + ", line " + std::to_string(e.line) + ": \"" + e.id.substr(0, 60) + "\" is not used: " + why + ".");
                continue;
            }
            if (at == places.end()) {
                places[key] = out.entries.size();
                out.entries.push_back(e);
            } else {
                auto& kept = out.entries[at->second];
                kept.texts = e.texts;
                kept.many = e.many;
            }
        }
    }
    if (out.name.empty()) out.name = out.code;
    return out;
}

std::unique_ptr<Table> tableOf(const Merged& m) {
    auto t = std::make_unique<Table>();
    t->code = m.code;
    t->plural = m.plural;
    const auto keep = [&](std::string text) -> const char* {
        t->kept.push_back(std::move(text));
        return t->kept.back().c_str();
    };
    for (const auto& e : m.entries) {
        if (!translated(e)) continue;
        const std::string_view key = keep(keyOf(e));
        if (e.many.empty()) {
            t->texts[key] = keep(e.texts.front());
            continue;
        }
        Table::Forms forms{keep(e.many), {}};
        for (const auto& text : e.texts) forms.texts.push_back(keep(text));
        // Its "1 pack" may be asked for by itself too, where the form for 1 takes no more than that does.
        if (mismatch(e.id, e.texts.front()).empty()) t->texts[key] = forms.texts.front();
        t->forms[key] = std::move(forms);
    }
    return t;
}

// With the lock held.
void publish(const Table* t) {
    if (now.exchange(t, std::memory_order_acq_rel) != t) changes.fetch_add(1);
}

// With the lock held.
const Table* tableFor(Known& k, const std::string& code) {
    const auto key = codeKey(code);
    if (const auto at = k.made.find(key); at != k.made.end()) return at->second;
    std::unique_ptr<Table> t;
    if (key == "pseudo") {
        t = std::make_unique<Table>();
        t->code = "pseudo";
        t->pseudo = true;
    } else {
        if (std::none_of(k.sources.begin(), k.sources.end(), [&](const Source& s) { return codeKey(s.code) == key; })) return nullptr;
        t = tableOf(merged(k.sources, code));
    }
    const auto* made = t.get();
    k.tables.push_back(std::move(t));
    k.made[key] = made;
    return made;
}

// ---- Messages --------------------------------------------------------------------------------------------

// How the messages of late were made, by the English they came to. Far more than are ever on show at once.
struct Said {
    std::string one, many, between, context;
    std::size_t width = 0;  // cut to this
    long long n = 1;
    std::vector<Value> values;
    std::uint64_t asked = 0;
};
struct Spoken {
    std::mutex lock;
    std::unordered_map<std::string, Said> all;
    std::uint64_t clock = 0;
};
Spoken& spoken() {
    static auto* const s = new Spoken;
    return *s;
}
constexpr std::size_t mostSaid = 2048;

void remember(const std::string& english, Said how) {
    auto& s = spoken();
    std::lock_guard lock(s.lock);
    how.asked = ++s.clock;
    if (s.all.size() >= mostSaid && !s.all.count(english)) {
        // The older half goes.
        std::vector<std::uint64_t> times;
        times.reserve(s.all.size());
        for (const auto& [text, said] : s.all) times.push_back(said.asked);
        std::nth_element(times.begin(), times.begin() + static_cast<std::ptrdiff_t>(times.size() / 2), times.end());
        const auto middle = times[times.size() / 2];
        for (auto at = s.all.begin(); at != s.all.end();) at = at->second.asked < middle ? s.all.erase(at) : std::next(at);
    }
    s.all[english] = std::move(how);
}

std::string filledIn(const char* text, const Value* values, std::size_t count) {
    std::string out;
    for (const char* c = text; *c;) {
        const auto length = nameAt(c);
        const Value* found = nullptr;
        for (std::size_t i = 0; length && i < count && !found; ++i)
            if (values[i].name.size() == length - 2 && values[i].name.compare(0, length - 2, c + 1, length - 2) == 0) found = &values[i];
        if (found) {
            out += found->text;
            c += length;
        } else out += *c++;
    }
    return out;
}

std::string shortened(std::string text, std::size_t width) {
    if (text.size() <= width) return text;
    while (width > 0 && (static_cast<unsigned char>(text[width]) & 0xC0) == 0x80) --width;  // not inside a UTF-8 letter
    text.resize(width);
    return text + "...";
}

std::string shownFrom(const std::string& english, int deep) {
    const auto* t = table();
    if (!t || english.empty()) return english;
    Said how;
    bool known = false;
    {
        auto& s = spoken();
        std::lock_guard lock(s.lock);
        if (const auto at = s.all.find(english); at != s.all.end()) {
            known = true;
            at->second.asked = ++s.clock;
            how = at->second;
        }
    }
    if (!known) {
        auto whole = tr(english);
        if (whole != english || english.find('\n') == english.npos) return whole;
        whole.clear();
        for (std::size_t at = 0;;) {
            const auto end = english.find('\n', at);
            whole += shownFrom(english.substr(at, end == english.npos ? end : end - at), deep);
            if (end == english.npos) return whole;
            whole += '\n';
            at = end + 1;
        }
    }
    if (deep > 8) return english;
    if (how.width) return shortened(shownFrom(how.values[0].text, deep + 1), how.width);
    if (how.one.empty()) return shownFrom(how.values[0].text, deep + 1) + how.between + shownFrom(how.values[1].text, deep + 1);
    for (auto& v : how.values)
        if (v.message) v.text = shownFrom(v.text, deep + 1);
    if (!how.context.empty()) return trc(how.context.c_str(), how.one.c_str());
    return filledIn(how.many.empty() ? tr(how.one.c_str()) : trn(how.n, how.one.c_str(), how.many.c_str()), how.values.data(), how.values.size());
}

}

// ---- Asking ----------------------------------------------------------------------------------------------

const char* tr(const char* english) {
    const auto* t = table();
    if (!t || !english) return english;
    const auto* words = wordsFor(*t, nullptr, english);
    return words ? words : english;
}

std::string tr(const std::string& english) {
    const auto* t = table();
    if (!t) return english;
    const auto* words = wordsFor(*t, nullptr, english.c_str());
    return words ? std::string(words) : english;
}

const char* trc(const char* context, const char* english) {
    const auto* t = table();
    if (!t || !english) return english;
    const auto* words = wordsFor(*t, context, english);
    return words ? words : english;
}

const char* trn(long long n, const char* one, const char* many) {
    const char* const english = n == 1 ? one : many;
    const auto* t = table();
    if (!t) return english;
    if (t->pseudo) return madeUp(*t, english);
    const auto at = t->forms.find(one);
    if (at == t->forms.end() || std::strcmp(at->second.many, many) != 0) return english;
    const auto form = static_cast<std::size_t>(t->plural.of(n));
    return form < at->second.texts.size() ? at->second.texts[form] : english;
}

namespace {
// The translated words, and the whole English label behind "###", which is all ImGui then makes the ID of.
bool labelled(const Table& t, const char* context, const std::string& english, std::string& out) {
    const auto cut = english.find("##");
    const auto seen = english.substr(0, cut);
    const auto* words = wordsFor(t, context, seen.c_str());
    if (!words) return false;
    const bool own = cut != std::string::npos && english.compare(cut, 3, "###") == 0;  // it has an ID of its own already
    out = std::string(words) + (own ? english.substr(cut) : "###" + english);
    return true;
}
const char* keptLabel(const char* context, const char* english) {
    const auto* t = table();
    if (!t || !english) return english;
    std::string key = context ? context : "";
    key += contextEnd;
    key += english;
    {
        std::lock_guard lock(t->making);
        if (const auto at = t->labels.find(key); at != t->labels.end()) return at->second.c_str();
    }
    std::string made;
    if (!labelled(*t, context, english, made)) return english;
    std::lock_guard lock(t->making);
    return t->labels.emplace(std::move(key), std::move(made)).first->second.c_str();
}
}

const char* label(const char* english) { return keptLabel(nullptr, english); }
const char* labelc(const char* context, const char* english) { return keptLabel(context, english); }

std::string label(const std::string& english) {
    const auto* t = table();
    std::string made;
    return t && labelled(*t, nullptr, english, made) ? made : english;
}

std::string label(const char* english, Values values) {
    auto whole = format(english, values);
    const auto* t = table();
    if (!t) return whole;
    const std::string text = english;
    const auto cut = text.find("##");
    const auto* words = wordsFor(*t, nullptr, text.substr(0, cut).c_str());
    if (!words) return whole;
    const bool own = cut != std::string::npos && text.compare(cut, 3, "###") == 0;
    return format(words, values) + (own ? format(text.c_str() + cut, values) : "###" + whole);
}

std::wstring wide(const char* text) {
    std::wstring out;
    for (const auto* c = reinterpret_cast<const unsigned char*>(text); *c;) {
        char32_t one = *c++;
        const int more = one < 0xC0 ? 0 : one < 0xE0 ? 1 : one < 0xF0 ? 2 : 3;
        if (more) one &= 0x3Fu >> more;
        for (int k = 0; k < more && (*c & 0xC0) == 0x80; ++k) one = one << 6 | (*c++ & 0x3Fu);
        if (one > 0xFFFF) {
            one -= 0x10000;
            out += static_cast<wchar_t>(0xD800 + (one >> 10));
            out += static_cast<wchar_t>(0xDC00 + (one & 0x3FF));
        } else out += static_cast<wchar_t>(one);
    }
    return out;
}

std::string format(const char* text, Values values) { return filledIn(text, values.begin(), values.size()); }

// ---- Messages --------------------------------------------------------------------------------------------

std::string message(const char* english, Values values) {
    auto out = format(english, values);
    Said how;
    how.one = english;
    how.values = values;
    if (values.size() && !how.one.empty()) remember(out, std::move(how));
    return out;
}

std::string messageN(long long n, const char* one, const char* many, Values values) {
    auto out = format(n == 1 ? one : many, values);
    Said how;
    how.one = one;
    how.many = many;
    how.n = n;
    how.values = values;
    remember(out, std::move(how));
    return out;
}

std::string messageC(const char* context, const char* english) {
    Said how;
    how.one = english;
    how.context = context;
    remember(english, std::move(how));
    return english;
}

Value inner(const char* name, const std::string& text) {
    Value v(name, text);
    v.message = true;
    return v;
}

std::string joined(const std::string& first, const std::string& second, const char* between) {
    if (first.empty() || second.empty()) return first + second;
    auto out = first + between + second;
    Said how;
    how.between = between;
    how.values = {inner("1", first), inner("2", second)};
    remember(out, std::move(how));
    return out;
}

std::string cut(const std::string& text, std::size_t width) {
    if (!width || text.size() <= width) return text;
    auto out = shortened(text, width);
    Said how;
    how.width = width;
    how.values = {inner("1", text)};
    remember(out, std::move(how));
    return out;
}

std::string shown(const std::string& english) { return shownFrom(english, 0); }

InEnglish::InEnglish() { ++englishOnly; }
InEnglish::~InEnglish() { --englishOnly; }

// ---- The .po files ---------------------------------------------------------------------------------------

std::string File::of(const char* name) const {
    const auto at = head.find(name);
    return at == head.end() ? std::string() : at->second;
}

namespace {
// What stands between the quotes of a line; false when the line is not one quoted text.
bool quoted(std::string_view line, std::string& out) {
    const auto text = trimmed(line);
    if (text.size() < 2 || text.front() != '"') return false;
    for (std::size_t i = 1; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '"') return i + 1 == text.size();
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= text.size()) return false;
        switch (text[i]) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': break;
        case '"':
        case '\\': out += text[i]; break;
        default: out += text[i];
        }
    }
    return false;
}

std::string quotedOf(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '"' || c == '\\') (out += '\\') += c;
        else out += c;
    }
    return out + "\"";
}
}

File read(std::string_view text) {
    File out;
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    Entry entry;
    std::string* filling = nullptr;  // what a line that is only quoted goes on with
    bool begun = false, idSeen = false, textSeen = false, bad = false;
    int number = 0;
    const auto done = [&] {
        if (begun && idSeen && textSeen && !bad) {
            if (entry.id.empty() && entry.context.empty()) {
                // The header: "Name: value" lines.
                out.notes = entry.notes;
                std::string_view lines = entry.texts.empty() ? std::string_view() : std::string_view(entry.texts.front());
                while (!lines.empty()) {
                    const auto end = lines.find('\n');
                    const auto line = lines.substr(0, end);
                    if (const auto colon = line.find(':'); colon != std::string_view::npos) out.head[trimmed(line.substr(0, colon))] = trimmed(line.substr(colon + 1));
                    lines = end == std::string_view::npos ? std::string_view() : lines.substr(end + 1);
                }
            } else out.entries.push_back(entry);
        }
        entry = {};
        filling = nullptr;
        begun = idSeen = textSeen = bad = false;
    };
    const auto problem = [&](const char* what) {
        if (!bad) tell(out, "line " + std::to_string(number) + ": " + what);
        bad = true;
        filling = nullptr;
    };
    while (!text.empty()) {
        const auto end = text.find('\n');
        const auto line = trimmed(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        ++number;
        if (line.empty()) {
            done();
            continue;
        }
        if (line[0] == '#') {
            // A comment belongs to what comes after it, so it also ends what came before. "#~" is an entry no longer asked for.
            if (idSeen) done();
            if (line.size() > 1 && line[1] == '~') continue;
            begun = true;
            entry.notes.push_back(line);
            if (line.size() > 1 && line[1] == ',' && line.find("fuzzy") != std::string::npos) entry.fuzzy = true;
            continue;
        }
        if (line[0] == '"') {
            if (bad) continue;
            if (!filling || !quoted(line, *filling)) problem("this is not a text in quotes that goes on with the one above it");
            continue;
        }
        const auto starts = [&](const char* word) { return line.compare(0, std::strlen(word), word) == 0; };
        std::string_view rest;
        const auto place = [&](const char* word, std::string& into) {
            rest = std::string_view(line).substr(std::strlen(word));
            filling = &into;
        };
        if (starts("msgctxt")) {
            if (idSeen) done();
            begun = true;
            place("msgctxt", entry.context);
        } else if (starts("msgid_plural")) place("msgid_plural", entry.many);
        else if (starts("msgid")) {
            if (idSeen) done();
            begun = idSeen = true;
            entry.line = number;
            place("msgid", entry.id);
        } else if (starts("msgstr[")) {
            const auto close = line.find(']');
            const int form = std::atoi(line.c_str() + 7);
            if (close == std::string::npos || form < 0 || form > 7) {
                problem("no form has this number");
                continue;
            }
            textSeen = true;
            if (entry.texts.size() <= static_cast<std::size_t>(form)) entry.texts.resize(static_cast<std::size_t>(form) + 1);
            rest = std::string_view(line).substr(close + 1);
            filling = &entry.texts[static_cast<std::size_t>(form)];
        } else if (starts("msgstr")) {
            textSeen = true;
            entry.texts.resize(1);
            place("msgstr", entry.texts.front());
        } else {
            problem("this is no line of a .po file");
            continue;
        }
        if (bad) continue;
        if (!quoted(rest, *filling)) problem("a text must be in quotes, with \\\" for a quote inside it");
    }
    done();
    return out;
}

std::string write(const File& file) {
    std::string out;
    for (const auto& note : file.notes) out += note + "\n";
    out += "msgid \"\"\nmsgstr \"\"\n";
    static constexpr const char* order[]{"Project-Id-Version", "Language", "X-Language-Name", "MIME-Version", "Content-Type", "Content-Transfer-Encoding", "Plural-Forms"};
    for (const char* name : order)
        if (const auto value = file.of(name); !value.empty()) out += quotedOf(std::string(name) + ": " + value + "\n") + "\n";
    for (const auto& [name, value] : file.head)
        if (std::none_of(std::begin(order), std::end(order), [&, &n = name](const char* o) { return n == o; })) out += quotedOf(name + ": " + value + "\n") + "\n";
    for (const auto& e : file.entries) {
        out += "\n";
        for (const auto& note : e.notes) out += note + "\n";
        if (!e.context.empty()) out += "msgctxt " + quotedOf(e.context) + "\n";
        out += "msgid " + quotedOf(e.id) + "\n";
        if (e.many.empty()) {
            out += "msgstr " + quotedOf(e.texts.empty() ? std::string() : e.texts.front()) + "\n";
            continue;
        }
        out += "msgid_plural " + quotedOf(e.many) + "\n";
        for (std::size_t i = 0; i < e.texts.size(); ++i) out += "msgstr[" + std::to_string(i) + "] " + quotedOf(e.texts[i]) + "\n";
    }
    return out;
}

int Plural::of(long long n) const {
    bool bad = false;
    const auto form = ruled(rule, n, bad);
    return bad || form < 0 || form >= forms ? 0 : static_cast<int>(form);
}

Plural pluralOf(const std::string& header, const std::string& code) {
    Plural out;
    const auto key = codeKey(code).substr(0, codeKey(code).find('-'));
    if (key == "zh" || key == "ja" || key == "ko" || key == "vi" || key == "th" || key == "id") out = {1, "0"};
    else if (key == "fr" || key == "pt") out = {2, "n > 1"};
    else if (key == "ru" || key == "uk") out = {3, "n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2"};
    else if (key == "pl") out = {3, "n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2"};
    // "nplurals=2; plural=(n != 1);"
    const auto count = header.find("nplurals="), rule = header.find("plural=", count == std::string::npos ? 0 : count + 9);
    if (count == std::string::npos || rule == std::string::npos) return out;
    Plural said;
    said.forms = std::atoi(header.c_str() + count + 9);
    said.rule = trimmed(std::string_view(header).substr(rule + 7, header.find(';', rule) - rule - 7));
    bool bad = said.forms < 1 || said.forms > 8 || said.rule.size() > 400;
    for (long long n = 0; n < 220 && !bad; ++n) {
        const auto form = ruled(said.rule, n, bad);
        bad |= form < 0 || form >= said.forms;
    }
    return bad ? out : said;
}

bool conversions(const char* text, std::string& out) {
    const auto found = percentOf(text, false);
    out = found.takes;
    return !found.loose;
}

std::string namesIn(const char* text) {
    std::set<std::string> names;
    for (const char* c = text; *c; ++c)
        if (const auto length = nameAt(c)) names.emplace(c, length);
    std::string out;
    for (const auto& name : names) out += name;
    return out;
}

std::string refused(const Entry& e, const Plural& plural) { return refusedBy(e, forOneAlone(plural)); }

namespace {
std::string refusedBy(const Entry& e, const std::vector<bool>& oneAlone) {
    if (!e.many.empty() && e.texts.size() != oneAlone.size())
        return "the language has " + std::to_string(oneAlone.size()) + " forms for numbers, and this has " + std::to_string(e.texts.size());
    for (std::size_t i = 0; i < e.texts.size(); ++i) {
        const auto& text = e.texts[i];
        if (!goodUtf8(text)) return "it is not UTF-8 text (save the file as UTF-8)";
        if (text.find("##") != std::string::npos) return "it has ## in it";
        if (e.many.empty()) {
            if (auto why = mismatch(e.id, text); !why.empty()) return why;
            continue;
        }
        // A form that is for 1 alone may do without the number, as the English may. One for more numbers has to say it.
        auto why = mismatch(e.many, text);
        if (!why.empty() && (!oneAlone[i] || !mismatch(e.id, text).empty())) return why;
    }
    return {};
}
}

// ---- The languages ---------------------------------------------------------------------------------------

void setSources(std::vector<Source> sources) {
    auto& k = known();
    std::lock_guard lock(k.lock);
    k.sources = std::move(sources);
    k.made.clear();
    k.languages.clear();
    for (const auto& s : k.sources) {
        const auto key = codeKey(s.code);
        if (key == "en" || key == "auto" || key == "pseudo") continue;
        if (std::any_of(k.languages.begin(), k.languages.end(), [&](const Language& l) { return codeKey(l.code) == key; })) continue;
        const auto m = merged(k.sources, s.code);
        Language l;
        l.code = m.code;
        l.name = m.name;
        l.player = m.player;
        l.problems = m.problems;
        l.more = m.more;
        l.used = static_cast<std::size_t>(std::count_if(m.entries.begin(), m.entries.end(), translated));
        k.languages.push_back(std::move(l));
    }
    const auto* t = codeKey(k.code) == "en" ? nullptr : tableFor(k, k.code);
    if (!t) k.code = "en";
    publish(t);
}

std::vector<Language> languages() {
    auto& k = known();
    std::lock_guard lock(k.lock);
    std::vector<Language> out;
    Language english;
    english.code = "en";
    english.name = "English";
    out.push_back(std::move(english));
    out.insert(out.end(), k.languages.begin(), k.languages.end());
    return out;
}

bool has(const std::string& code) {
    const auto key = codeKey(code);
    if (key == "en") return true;
    auto& k = known();
    std::lock_guard lock(k.lock);
    return std::any_of(k.languages.begin(), k.languages.end(), [&](const Language& l) { return codeKey(l.code) == key; });
}

bool use(const std::string& code) {
    auto& k = known();
    std::lock_guard lock(k.lock);
    const bool english = codeKey(code) == "en";
    const auto* t = english ? nullptr : tableFor(k, code);
    k.code = t ? t->code : "en";
    publish(t);
    return t || english;
}

std::string inUse() {
    auto& k = known();
    std::lock_guard lock(k.lock);
    return k.code;
}

bool english() { return !now.load(std::memory_order_acquire); }

bool chinese() {
    const auto* t = now.load(std::memory_order_acquire);
    return t && codeKey(t->code).compare(0, 2, "zh") == 0;
}
bool traditional() {
    const auto* t = now.load(std::memory_order_acquire);
    const auto key = t ? codeKey(t->code) : std::string();
    return key == "zh-hant" || key == "zh-tw" || key == "zh-hk";
}

unsigned generation() { return changes.load(); }

bool each(const std::function<void(const std::string&)>& take) {
    const auto* t = now.load(std::memory_order_acquire);
    if (!t) return true;
    if (t->pseudo) {
        std::lock_guard lock(t->making);
        for (const auto& [english, text] : t->madeUp) take(text);
        return false;
    }
    for (const auto& [key, text] : t->texts) take(text);
    for (const auto& [key, all] : t->forms)
        for (const auto* text : all.texts) take(text);
    return true;
}

std::string toTranslate(const std::string& code) {
    auto& k = known();
    std::lock_guard lock(k.lock);
    File out;
    out.notes = {"# F.A.P.S in another language. Write each translation between the quotes of its msgstr, and leave the msgid as it is:",
                 "# it is the English, and how F.A.P.S finds the string. One left empty shows in English.",
                 "# Keep what stands for a value - %d, %s, %.1f, {name} - as it is; {names} may change places, those with a % may not.",
                 "# Name the file by its language (es.po, pt-BR.po), save it as UTF-8 and put it into bin64\\FAPS\\Languages.",
                 "# X-Language-Name below is what the list of languages shows."};
    const bool there = std::any_of(k.sources.begin(), k.sources.end(), [&](const Source& s) { return codeKey(s.code) == codeKey(code); });
    const auto m = merged(k.sources, code);
    out.head["Language"] = there ? m.code : code;
    out.head["X-Language-Name"] = there ? m.name : "The language's own name for itself";
    out.head["MIME-Version"] = "1.0";
    out.head["Content-Type"] = "text/plain; charset=UTF-8";
    out.head["Content-Transfer-Encoding"] = "8bit";
    out.head["Plural-Forms"] = "nplurals=" + std::to_string(m.plural.forms) + "; plural=(" + m.plural.rule + ");";
    // Every string there is stands in each of the built-in files, translated or not.
    std::unordered_map<std::string, std::size_t> places;
    for (const auto& source : k.sources) {
        if (source.player) continue;
        for (auto e : read(source.text).entries) {
            if (places.count(keyOf(e))) continue;
            places[keyOf(e)] = out.entries.size();
            e.texts.assign(e.many.empty() ? 1 : static_cast<std::size_t>(m.plural.forms), {});
            e.notes.erase(std::remove_if(e.notes.begin(), e.notes.end(), [](const std::string& note) { return note.compare(0, 2, "#,") == 0 && note.find("fuzzy") != std::string::npos; }), e.notes.end());
            out.entries.push_back(std::move(e));
        }
    }
    for (const auto& e : m.entries) {
        if (!translated(e)) continue;
        const auto at = places.find(keyOf(e));
        if (at == places.end()) out.entries.push_back(e);
        else out.entries[at->second].texts = e.texts;
    }
    return write(out);
}

}
