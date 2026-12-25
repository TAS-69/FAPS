#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "tags.h"
#include "lang.h"
#include "pack.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace faps::tags {
namespace {

bool plain(const std::string& text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

std::wstring wide(const std::string& text) {
    std::wstring out;
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return out;
    out.resize(static_cast<std::size_t>(size));
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string narrow(const std::wstring& text) {
    std::string out;
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return out;
    out.resize(static_cast<std::size_t>(size));
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

// One line without commas, and no spaces at either end.
std::string line(const std::string& text) {
    std::string out;
    for (const char c : text) {
        const bool gap = static_cast<unsigned char>(c) <= ' ' || c == ',' || c == 0x7f;
        if (!gap) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// A word's key: folded, with what people put between a word's parts or leave out taken away, so "Reverse Cowgirl",
// "reverse_cowgirl" and "ReverseCowgirl" are one. A tag of nothing but such marks keeps them.
std::string keyOf(const std::string& tag) {
    const auto folded = fold(tag);
    std::string key;
    for (const char c : folded)
        if (static_cast<unsigned char>(c) > ' ' && c != '_' && c != '-' && c != '.' && c != '\'' && c != ',') key += c;
    // Marks that a space kept apart may stand in another order without it, so the key of a key is that key.
    if (!key.empty()) return plain(key) ? key : fold(key);
    return line(folded);
}

// The vocabulary. Chosen from the tags of the packs F.A.P.S's players import (SexLab's, OStim's with its actors' and
// actions', SexLab P+'s registry with its a, p and b forms) and those in use in the library, by how often they come up;
// the other spellings are ones those packs really use. A label's own key is a spelling of it already.
struct Entry {
    const char* label;   // in English, as it is kept; shownAs has it in the player's language
    Group group;
    const char* others;  // other spellings, as keys, with | between
};
constexpr Entry entries[]{
    {TRC_MARK("tag", "Solo"), Group::cast, "1person|1p|alone|single"},
    {TRC_MARK("tag", "Two people"), Group::cast, "2people|2p|duo|duet|couple|pair"},
    {TRC_MARK("tag", "Three people"), Group::cast, "3people|3p|threesome|threeway|3some|trio"},
    {TRC_MARK("tag", "Four people"), Group::cast, "4people|4p|foursome|fourway|quartet"},
    {TRC_MARK("tag", "Five people"), Group::cast, "5people|5p|fivesome|fiveway"},
    {TRC_MARK("tag", "Six people"), Group::cast, "6people|6p"},
    {TRC_MARK("tag", "Seven people"), Group::cast, "7people|7p"},
    {TRC_MARK("tag", "Eight people"), Group::cast, "8people|8p"},
    // Translators: a group of people
    {TRC_MARK("tag", "Group"), Group::cast, "groupsex|orgy"},
    {TRC_MARK("tag", "Men and women"), Group::cast, "mf|fm|mixed"},
    {TRC_MARK("tag", "Women only"), Group::cast, "f|ff|lesbian|lesbians"},
    {TRC_MARK("tag", "Men only"), Group::cast, "m|mm|gay"},
    // Translators: nothing says whether a part is a woman's or a man's
    {TRC_MARK("tag", "Parts for anyone"), Group::cast, "anyone"},
    // Translators: parts kept for somebody: the player, a woman, a man
    {TRC_MARK("tag", "Reserved parts"), Group::cast, ""},
    // Translators: men with women
    {TRC_MARK("tag", "Straight"), Group::cast, "hetero|heterosexual"},
    {TRC_MARK("tag", "Futa"), Group::cast, "futanari|futaall"},

    {TRC_MARK("tag", "Sex"), Group::scene, "intercourse|sexual"},
    {TRC_MARK("tag", "Dance"), Group::scene, "dancing|dances"},
    {TRC_MARK("tag", "Ballroom"), Group::scene, "ballroomdance|ballroomdancing"},
    {TRC_MARK("tag", "Slow waltz"), Group::scene, ""},
    {TRC_MARK("tag", "Viennese waltz"), Group::scene, "viennese|vienese|vienesewaltz"},
    {TRC_MARK("tag", "Slow foxtrot"), Group::scene, "slowfox"},
    {TRC_MARK("tag", "Kissing"), Group::scene, "kiss|kisses|bkissing|makingout"},
    {TRC_MARK("tag", "Cuddling"), Group::scene, "cuddle|cuddles|snuggling"},
    {TRC_MARK("tag", "Hugging"), Group::scene, "hug|hugs|embrace|embracing"},
    {TRC_MARK("tag", "Holding hands"), Group::scene, "holdinghand|holdhands|handholding"},
    {TRC_MARK("tag", "Headpats"), Group::scene, "headpat|pattinghead|strokinghead"},
    {TRC_MARK("tag", "Romance"), Group::scene, "romantic|loving|love"},
    {TRC_MARK("tag", "Foreplay"), Group::scene, ""},
    {TRC_MARK("tag", "Masturbation"), Group::scene, "masurbation|malemasturbation|femalemasturbation"},
    {TRC_MARK("tag", "Undressing"), Group::scene, "undress|stripping|undressfulltarget|undressheaditemtarget|undressfootitemtarget"},
    {TRC_MARK("tag", "Walking"), Group::scene, "walk"},
    // Translators: standing about, doing nothing much
    {TRC_MARK("tag", "Idle"), Group::scene, "idles"},
    {TRC_MARK("tag", "Pose"), Group::scene, "poses|posing"},
    {TRC_MARK("tag", "Sleeping"), Group::scene, "sleep|asleep"},
    // Translators: a short animation from one to another
    {TRC_MARK("tag", "Transition"), Group::scene, "transitions"},
    {TRC_MARK("tag", "Vampire"), Group::scene, "vampires|vampirebite"},

    {TRC_MARK("tag", "Vaginal"), Group::act, "vaginalsex|vaginalpenetration|avaginal|pvaginal"},
    {TRC_MARK("tag", "Anal"), Group::act, "analsex|analpenetration|aanal|panal"},
    {TRC_MARK("tag", "Oral"), Group::act, "oralsex|aoral|poral"},
    {TRC_MARK("tag", "Blowjob"), Group::act, "bj|fellatio|lickingpenis|alickingshaft|plickingshaft"},
    {TRC_MARK("tag", "Deepthroat"), Group::act, "adeepthroat|pdeepthroat"},
    {TRC_MARK("tag", "Cunnilingus"), Group::act, "cunullingus|cunilingus|lickingvagina"},
    {TRC_MARK("tag", "Handjob"), Group::act, "hj|ahandjob|phandjob"},
    {TRC_MARK("tag", "Boobjob"), Group::act, "titfuck|titjob|aboobjob|pboobjob"},
    {TRC_MARK("tag", "Footjob"), Group::act, "afootjob|pfootjob"},
    {TRC_MARK("tag", "Thighjob"), Group::act, ""},
    {TRC_MARK("tag", "Buttjob"), Group::act, "assjob"},
    {TRC_MARK("tag", "Fingering"), Group::act, "vaginalfingering|analfingering|rubbingclitoris"},
    {TRC_MARK("tag", "Fisting"), Group::act, ""},
    {TRC_MARK("tag", "Grinding"), Group::act, "grindingpenis"},
    {TRC_MARK("tag", "Groping"), Group::act, "gropingbreast|gropingbutt|fondling"},
    {TRC_MARK("tag", "Sucking nipples"), Group::act, "nipplesucking"},
    {TRC_MARK("tag", "Facesitting"), Group::act, "facesit"},
    {"69", Group::act, "sixtynine"},
    {TRC_MARK("tag", "Rimjob"), Group::act, "rimming"},
    {TRC_MARK("tag", "Tribbing"), Group::act, "scissors|scissoring"},
    {TRC_MARK("tag", "Spanking"), Group::act, "spank"},
    // Translators: sex toys
    {TRC_MARK("tag", "Toys"), Group::act, "toy|sextoy|sextoys|dildo|magicdildo|doubledildo"},
    {TRC_MARK("tag", "Spitroast"), Group::act, ""},
    {TRC_MARK("tag", "Double penetration"), Group::act, "dp|doublepen"},
    {TRC_MARK("tag", "Triple penetration"), Group::act, "triplepen"},
    {TRC_MARK("tag", "Gangbang"), Group::act, ""},
    {TRC_MARK("tag", "Bukkake"), Group::act, ""},
    {TRC_MARK("tag", "Creampie"), Group::act, "vaginalcum|vaginacum"},
    {TRC_MARK("tag", "Anal creampie"), Group::act, "analcum"},
    {TRC_MARK("tag", "Cum in mouth"), Group::act, "oralcreampie"},
    // Translators: on the face
    {TRC_MARK("tag", "Facial"), Group::act, "cumonface"},
    {TRC_MARK("tag", "Cum on body"), Group::act, "bodycum|chestcum|cumonchest|bellycum|backcum|buttcum|asscum|feetcum|handcum"},
    {TRC_MARK("tag", "Cumshot"), Group::act, "aircum|wastedcum"},
    {TRC_MARK("tag", "Climax"), Group::act, "climaxing|orgasm"},
    {TRC_MARK("tag", "Foot fetish"), Group::act, "feetfetish"},

    {TRC_MARK("tag", "Missionary"), Group::position, "missonary"},
    {TRC_MARK("tag", "Doggystyle"), Group::position, "doggy|doggie"},
    {TRC_MARK("tag", "Cowgirl"), Group::position, ""},
    {TRC_MARK("tag", "Reverse cowgirl"), Group::position, "rcowgirl"},
    {TRC_MARK("tag", "From behind"), Group::position, "behind"},
    {TRC_MARK("tag", "Face to face"), Group::position, "facing"},
    {TRC_MARK("tag", "Facing away"), Group::position, ""},
    {TRC_MARK("tag", "Standing"), Group::position, "stand"},
    {TRC_MARK("tag", "Sitting"), Group::position, "sit|seated"},
    {TRC_MARK("tag", "Kneeling"), Group::position, "kneel|knees"},
    {TRC_MARK("tag", "Squatting"), Group::position, "squat"},
    {TRC_MARK("tag", "Lying"), Group::position, "laying|lyingdown|lyingback"},
    {TRC_MARK("tag", "On their side"), Group::position, "lyingside|side|sideways"},
    {TRC_MARK("tag", "Prone"), Group::position, "lyingfront"},
    {TRC_MARK("tag", "On all fours"), Group::position, "allfours"},
    {TRC_MARK("tag", "Bent over"), Group::position, "bendover"},
    {TRC_MARK("tag", "Spooning"), Group::position, "spoon"},
    {TRC_MARK("tag", "Lotus"), Group::position, ""},
    {TRC_MARK("tag", "Mating press"), Group::position, "mating"},
    {TRC_MARK("tag", "Full nelson"), Group::position, "nelson"},
    {TRC_MARK("tag", "Piledriver"), Group::position, ""},
    {TRC_MARK("tag", "Legs up"), Group::position, "legup"},
    // Translators: held or hung in the air
    {TRC_MARK("tag", "Suspended"), Group::position, "lifted"},

    // Translators: speed
    {TRC_MARK("tag", "Slow"), Group::mood, "posslow"},
    // Translators: speed
    {TRC_MARK("tag", "Fast"), Group::mood, "posfast"},
    {TRC_MARK("tag", "Rough"), Group::mood, ""},
    {TRC_MARK("tag", "Aggressive"), Group::mood, "aggressivedefault|agressive"},
    {TRC_MARK("tag", "Dirty"), Group::mood, ""},
    {TRC_MARK("tag", "Femdom"), Group::mood, "lesdom"},
    {TRC_MARK("tag", "Dom and sub"), Group::mood, "domsub"},
    {"BDSM", Group::mood, ""},
    // Translators: tied up
    {TRC_MARK("tag", "Bound"), Group::mood, "bondage|binding|fbbound|tied|tiedup|restraints|restrained"},
    {TRC_MARK("tag", "Forced"), Group::mood, "rape|fbrape|noncon|nonconsensual"},
    // Translators: beaten in a fight
    {TRC_MARK("tag", "Defeated"), Group::mood, "defeat"},
    {TRC_MARK("tag", "Death"), Group::mood, "necro|snuff"},
    {TRC_MARK("tag", "Gore"), Group::mood, "guro"},

    {TRC_MARK("tag", "Furniture"), Group::place, "invisfurn"},
    {TRC_MARK("tag", "Bed"), Group::place, "doublebed"},
    {TRC_MARK("tag", "Chair"), Group::place, ""},
    {TRC_MARK("tag", "Throne"), Group::place, ""},
    // Translators: the furniture
    {TRC_MARK("tag", "Table"), Group::place, "lowtable"},
    // Translators: against one
    {TRC_MARK("tag", "Wall"), Group::place, "walllean"},
    {TRC_MARK("tag", "Pillory"), Group::place, "stockade|stocks"},
    // Translators: things held or used
    {TRC_MARK("tag", "Props"), Group::place, "prop|object|animobject"},
    {"Devious Devices", Group::place, "deviousdevice|dd"},

    // Translators: the pack has some
    {TRC_MARK("tag", "Sound"), Group::has, "sounds|audio"},
    // Translators: the pack has a camera of its own
    {TRC_MARK("tag", "Camera"), Group::has, "cameras"},
    // Translators: the pack has expressions for them
    {TRC_MARK("tag", "Faces"), Group::has, "expressions"},
    {TRC_MARK("tag", "Held objects"), Group::has, "helditems"},
    {TRC_MARK("tag", "Outfit changes"), Group::has, ""},
    {TRC_MARK("tag", "Screen effects"), Group::has, ""},
    {TRC_MARK("tag", "Several stages"), Group::has, "stages|multistage"},
    // Translators: it goes round and round
    {TRC_MARK("tag", "Loops"), Group::has, "loop|looping"},

    {"FBX", Group::kind, ""},
    {"GLB", Group::kind, ""},
    {"glTF", Group::kind, ""},
    {"MMD", Group::kind, "mikumikudance"},
    {"Skyrim HKX", Group::kind, "hkx"},
    {"SexLab", Group::kind, ""},
    {"SexLab P+", Group::kind, "sexlabpplus|slpp"},
    {"OStim", Group::kind, ""},
    // Translators: made in F.A.P.S's Studio
    {TRC_MARK("tag", "Studio"), Group::kind, ""},
    // Translators: packs from before F.A.P.S kept what they were made from
    {TRC_MARK("tag", "Earlier imports"), Group::kind, ""},

    {"BakaFactory", Group::source, "babo|baka"},
    {"Billyy", Group::source, "billy"},
    {"FunnyBizness", Group::source, ""},
    {"john95ac", Group::source, ""},
    {"Leito", Group::source, ""},
    {"Open Animations", Group::source, "oare|openanimationsromanceanderotica"},

    {"ABC", Group::notes, ""},
    // Translators: a mark other mods read
    {TRC_MARK("tag", "Action"), Group::notes, ""},
    {TRC_MARK("tag", "Audible breathing"), Group::notes, ""},
    {"BBP", Group::notes, ""},
    {TRC_MARK("tag", "No strip"), Group::notes, ""},
    {TRC_MARK("tag", "Sleeping sound"), Group::notes, ""},
    {"UC", Group::notes, ""},
};

struct Table {
    std::vector<Word> words;
    std::unordered_map<std::string, std::size_t> byKey;  // every spelling's key -> its word
};
const Table& table() {
    static const Table made = [] {
        Table t;
        for (const auto& entry : entries) {
            Word w{keyOf(entry.label), entry.label, entry.group, static_cast<int>(t.words.size())};
            t.byKey.emplace(w.key, t.words.size());
            for (std::string_view others = entry.others; !others.empty();) {
                const auto bar = others.find('|');
                t.byKey.emplace(std::string(others.substr(0, bar)), t.words.size());
                if (bar == others.npos) break;
                others.remove_prefix(bar + 1);
            }
            t.words.push_back(std::move(w));
        }
        return t;
    }();
    return made;
}

const Word& known(const char* label) { return table().words[table().byKey.at(keyOf(label))]; }

// How many women and men, as scene lists write it: "MMF", "ffm", "FFFF". Three people or more: fewer are words above.
// Shown without a comma, which parts one tag from the next wherever tags are typed.
Word mixWord(int women, int men) {
    const auto some = [](int n, const char* one, const char* more) { return n ? std::to_string(n) + " " + (n == 1 ? one : more) : std::string(); };
    const auto w = some(women, "woman", "women"), m = some(men, "man", "men");
    return {std::string(static_cast<std::size_t>(women), 'f') + std::string(static_cast<std::size_t>(men), 'm'),
            w + (w.empty() || m.empty() ? "" : " and ") + m, Group::cast, 1000 + (women + men) * 10 + men};
}
// And back from it, as a list writes it or as it is shown, in either order: "mmf", "1womanand2men", "2men1woman".
bool mixIn(std::string_view key, int& women, int& men) {
    women = men = 0;
    if (key.find_first_not_of("fm") == key.npos) {
        women = static_cast<int>(std::count(key.begin(), key.end(), 'f'));
        men = static_cast<int>(key.size()) - women;
    } else
        for (bool more = true; more;) {
            if (key.empty() || key[0] < '1' || key[0] > '8') return false;
            const int count = key[0] - '0';
            key.remove_prefix(1);
            const auto says = [&](std::string_view word) {
                const bool so = key.substr(0, word.size()) == word;
                if (so) key.remove_prefix(word.size());
                return so;
            };
            const bool female = says("women") || says("woman");
            if (!female && !says("men") && !says("man")) return false;
            int& of = female ? women : men;
            if (of) return false;
            of = count;
            more = !key.empty();
            says("and");
        }
    return women + men >= 3 && women + men <= 8;
}

constexpr std::size_t longestTag = 48, mostOwn = 64, mostHidden = 128;
const char* const ownName = "tags.own";
const char* const hiddenName = "tags.hidden";

bool keep(shelf::Shelf& shelf, const std::string& pack, const char* name, const std::vector<std::string>& list) {
    return list.empty() ? shelf::clear(shelf, pack, name) : shelf::setList(shelf, pack, name, list);
}

}

const char* const leftAlone = TR_MARK("Library.json has something here that this version cannot read. It is left as it is, so nothing was changed.");

std::string fold(const std::string& text) {
    if (plain(text)) {
        std::string out = text;
        for (auto& c : out)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return out;
    }
    auto w = wide(text);
    // Wide and joined forms to plain ones, and letters apart from their accents.
    if (const int size = FoldStringW(MAP_FOLDCZONE | MAP_COMPOSITE, w.data(), static_cast<int>(w.size()), nullptr, 0); size > 0) {
        std::wstring apart(static_cast<std::size_t>(size), L'\0');
        if (FoldStringW(MAP_FOLDCZONE | MAP_COMPOSITE, w.data(), static_cast<int>(w.size()), apart.data(), size) == size) w = std::move(apart);
    }
    if (const int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr, 0); size > 0) {
        std::wstring lower(static_cast<std::size_t>(size), L'\0');
        if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), static_cast<int>(w.size()), lower.data(), size, nullptr, nullptr, 0) == size)
            w = std::move(lower);
    }
    std::wstring out;
    for (const wchar_t c : w) {
        // An accent goes with a Latin or Greek letter, and leaves the Cyrillic e; the Cyrillic short i, like a Japanese
        // voiced sound, is a letter of its own.
        if (c >= 0x300 && c <= 0x36f && (out.empty() || out.back() < 0x400 || out.back() == 0x435)) continue;
        switch (c) {  // letters that are not a plain one with a mark on it, as people type them without
        case 0xdf: out += L"ss"; break;
        case 0xe6: out += L"ae"; break;
        case 0x153: out += L"oe"; break;
        case 0xf8: out += L'o'; break;
        case 0x142: out += L'l'; break;
        case 0x111: out += L'd'; break;
        case 0x131: out += L'i'; break;
        case 0x2019: out += L'\''; break;
        default: out += c;
        }
    }
    return narrow(out);
}

std::string orderOf(const std::string& text) {
    const auto folded = fold(text);
    std::string out;
    std::size_t at = folded.find_first_not_of(" \t");
    while (at < folded.size()) {
        if (folded[at] < '0' || folded[at] > '9') {
            out += folded[at++];
            continue;
        }
        // A number: where digits go among the letters, then how many digits it has without its leading noughts, then those.
        while (at + 1 < folded.size() && folded[at] == '0' && folded[at + 1] >= '0' && folded[at + 1] <= '9') ++at;
        std::size_t end = at;
        while (end < folded.size() && folded[end] >= '0' && folded[end] <= '9' && end - at < 200) ++end;
        out += '0';
        out += static_cast<char>(end - at);
        out.append(folded, at, end - at);
        at = end;
    }
    return out;
}

const char* groupName(Group group) {
    switch (group) {
    case Group::cast: return TRC_MARK("tag group", "Cast");
    case Group::scene: return TRC_MARK("tag group", "Kind of scene");
    case Group::act: return TRC_MARK("tag group", "What happens");
    case Group::position: return TRC_MARK("tag group", "Position");
    case Group::mood: return TRC_MARK("tag group", "Mood and theme");
    case Group::place: return TRC_MARK("tag group", "Furniture and props");
    case Group::has: return TRC_MARK("tag group", "What it has");
    case Group::kind: return TRC_MARK("tag group", "Made from");
    case Group::source: return TRC_MARK("tag group", "Comes from");
    case Group::notes: return TRC_MARK("tag group", "Notes for other mods");
    case Group::other: break;
    }
    return TRC_MARK("tag group", "Other");
}

Word word(const std::string& tag) {
    // From the text it is shown by, whole: what is shown must lead back here, or a filter made from it finds nothing.
    auto shown = line(tag);
    auto key = keyOf(shown);
    if (key.empty()) return {};
    if (const auto found = table().byKey.find(key); found != table().byKey.end()) return table().words[found->second];
    if (int women = 0, men = 0; mixIn(key, women, men)) return mixWord(women, men);
    return {std::move(key), std::move(shown), Group::other, 0};
}

const std::vector<Word>& vocabulary() { return table().words; }

std::string shownAs(const Word& word) {
    if (word.group == Group::other) return word.label;
    if (word.place < 1000) return lang::trc("tag", word.label.c_str());
    // So many women and men (mixWord): its key has a letter for each.
    const auto women = std::count(word.key.begin(), word.key.end(), 'f'), men = std::count(word.key.begin(), word.key.end(), 'm');
    const auto w = TRNF(women, "{n} woman", "{n} women", {"n", women}), m = TRNF(men, "{n} man", "{n} men", {"n", men});
    // Translators: "1 woman and 2 men", as the two above have them. Without a comma, which parts one tag from the next.
    return !men ? w : !women ? m : TRF("{women} and {men}", {"women", w}, {"men", m});
}

std::string meant(const std::string& tag) {
    if (lang::english() || word(tag).group != Group::other) return tag;
    const auto key = keyOf(line(tag));
    for (const auto& w : vocabulary())
        if (keyOf(shownAs(w)) == key) return w.label;
    return tag;
}

bool before(const Word& a, const Word& b) {
    if (a.group != b.group) return a.group < b.group;
    if (a.place != b.place) return a.place < b.place;
    if (a.key == b.key) return false;
    const auto x = orderOf(a.label), y = orderOf(b.label);
    return x != y ? x < y : a.key < b.key;
}

std::vector<Word> suggest(const std::string& typed, const std::vector<Word>& inUse, std::size_t most) {
    const auto wanted = keyOf(typed);
    std::vector<Word> out;
    if (wanted.empty()) return out;
    const auto take = [&](const Word& w) {
        if (out.size() < most && tidy(w.label) == w.label && std::none_of(out.begin(), out.end(), [&](const Word& o) { return o.key == w.key; })) out.push_back(w);
    };
    // The word it already is, by whatever spelling; then those that begin with it, then those with it further in.
    if (const auto is = word(meant(typed)); is.group != Group::other) take(is);
    const bool english = lang::english();  // else as they are shown as well
    for (const bool begins : {true, false}) {
        const auto fits = [&](const std::string& key) { const auto at = key.find(wanted); return begins ? at == 0 : at != key.npos && at != 0; };
        std::vector<Word> found;
        for (const auto* words : {&inUse, &vocabulary()})
            for (const auto& w : *words)
                if (fits(w.key) || fits(keyOf(w.label)) || (!english && fits(keyOf(shownAs(w))))) found.push_back(w);
        if (begins)  // and by its other spellings
            for (const auto& [spelt, at] : table().byKey)
                if (fits(spelt)) found.push_back(table().words[at]);
        std::stable_sort(found.begin(), found.end(), before);
        for (const auto& w : found) take(w);
    }
    return out;
}

std::string kindOf(const Pack& pack) {
    return !pack.source.empty() ? pack.source : pack.cameras.empty() ? "Earlier imports" : "MMD";
}

std::vector<Word> worked(const Pack& pack) {
    std::vector<Word> out;
    const auto people = pack.roles.size();
    static const Word counts[]{known("Solo"), known("Two people"), known("Three people"), known("Four people"), known("Five people"), known("Six people"), known("Seven people"), known("Eight people")};
    if (people >= 1 && people <= std::size(counts)) out.push_back(counts[people - 1]);
    if (people >= 4) out.push_back(known("Group"));
    int women = 0, men = 0;
    for (std::size_t r = 0; r < people; ++r) {
        const auto sex = roleSex(pack, r);
        women += sex == "female";
        men += sex == "male";
    }
    const int parts = static_cast<int>(people);
    if (women && men) out.push_back(known("Men and women"));
    else if (parts && women == parts) out.push_back(known("Women only"));
    else if (parts && men == parts) out.push_back(known("Men only"));
    else if (parts && !women && !men) out.push_back(known("Parts for anyone"));
    if (parts >= 3 && parts <= 8 && women + men == parts) out.push_back(mixWord(women, men));
    if (std::any_of(pack.roles.begin(), pack.roles.end(), [](const Role& r) { return r.rule.asks(); })) out.push_back(known("Reserved parts"));
    if (!pack.sounds.empty()) out.push_back(known("Sound"));
    if (!pack.cameras.empty() || std::any_of(pack.shots.begin(), pack.shots.end(), [](const Shot& s) { return !s.cue; })) out.push_back(known("Camera"));
    if (!pack.expressions.empty()) out.push_back(known("Faces"));
    if (!pack.attachments.empty()) out.push_back(known("Held objects"));
    if (std::any_of(pack.events.begin(), pack.events.end(), [](const Event& e) {
            return e.action.rfind("outfit.", 0) == 0 || e.action.rfind("part.", 0) == 0 || e.action.rfind("hexappeal.", 0) == 0;
        }))
        out.push_back(known("Outfit changes"));
    if (!pack.effects.empty()) out.push_back(known("Screen effects"));
    if (pack.sections.size() > 1) out.push_back(known("Several stages"));
    if (pack.repeat || pack.ending == Pack::Ending::loop ||
        std::any_of(pack.sections.begin(), pack.sections.end(), [](const Section& s) { return s.mode == Section::Mode::loop; }))
        out.push_back(known("Loops"));
    // A kind the vocabulary has no word for (a later version's, another tool's) is still a kind.
    auto kind = word(kindOf(pack));
    if (!kind.key.empty()) {
        if (kind.group == Group::other) kind.group = Group::kind;
        out.push_back(std::move(kind));
    }
    return out;
}

std::vector<Word> words(const std::vector<std::string>& tags) {
    std::vector<Word> out;
    out.reserve(tags.size());
    for (const auto& tag : tags) out.push_back(word(tag));
    return out;
}

std::vector<Tag> together(const std::vector<Word>& authors, const std::vector<Word>& worked, const std::vector<Word>& owns,
                          const std::vector<std::string>& hidden) {
    std::vector<Tag> out;
    // By their keys, not by looking through the list: a pack is someone else's file, and may have any number of tags.
    std::unordered_map<std::string, std::size_t> at;
    const auto put = [&](const std::vector<Word>& from, unsigned whose) {
        for (const auto& w : from) {
            if (w.key.empty()) continue;
            const auto [found, fresh] = at.emplace(w.key, out.size());
            if (fresh) out.push_back({w, whose, false});
            else out[found->second].from |= whose;
        }
    };
    put(worked, automatic);
    put(authors, author);
    put(owns, own);
    for (const auto& key : hidden)
        if (const auto found = at.find(key); found != at.end()) out[found->second].hidden = true;
    std::sort(out.begin(), out.end(), [](const Tag& a, const Tag& b) { return before(a.word, b.word); });
    return out;
}

std::string tidy(const std::string& typed) {
    auto out = line(typed);
    // Characters, not bytes, so a name in any script has the same room; never cut inside one.
    std::size_t letters = 0, end = 0;
    while (end < out.size() && letters < longestTag) {
        ++end;
        while (end < out.size() && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) ++end;
        ++letters;
    }
    out.resize(end);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

bool listOf(const shelf::Shelf& shelf, const std::string& pack, const std::string& name, std::vector<std::string>& list) {
    list.clear();
    return shelf::list(shelf, pack, name, list) || !shelf::has(shelf, pack, name);
}

std::vector<std::string> ownOf(const shelf::Shelf& shelf, const std::string& pack) {
    std::vector<std::string> list;
    listOf(shelf, pack, ownName, list);
    return list;
}

std::vector<std::string> hiddenOf(const shelf::Shelf& shelf, const std::string& pack) {
    std::vector<std::string> list;
    listOf(shelf, pack, hiddenName, list);
    // As kept by a version whose vocabulary was another: the word it is now.
    for (auto& key : list)
        if (auto now = word(key).key; !now.empty()) key = std::move(now);
    return list;
}

bool add(shelf::Shelf& shelf, const std::string& pack, const std::string& typed, std::string* why) {
    if (pack.empty()) return false;
    std::vector<std::string> list;
    if (!listOf(shelf, pack, ownName, list)) {
        if (why) *why = leftAlone;
        return false;
    }
    std::unordered_set<std::string> there;
    for (const auto& tag : list) there.insert(word(tag).key);
    bool changed = false, added = false;
    for (std::size_t at = 0; at <= typed.size();) {
        const auto comma = (std::min)(typed.find(',', at), typed.size());
        const auto tag = tidy(meant(typed.substr(at, comma - at)));
        at = comma + 1;
        const auto w = word(tag);
        if (w.key.empty()) continue;
        changed |= show(shelf, pack, w.key);
        if (there.count(w.key)) continue;
        if (list.size() >= mostOwn) {
            if (why) *why = TRN_SAY(static_cast<long long>(mostOwn), "A pack has room for {n} tag of your own.", "A pack has room for {n} tags of your own.", {"n", mostOwn});
            continue;
        }
        there.insert(w.key);
        list.push_back(tag);
        added = true;
    }
    return (added && keep(shelf, pack, ownName, list)) || changed;
}

bool takeOff(shelf::Shelf& shelf, const std::string& pack, const Tag& tag, std::string* why) {
    if (pack.empty() || tag.word.key.empty()) return false;
    bool changed = false;
    auto list = ownOf(shelf, pack);
    const auto before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const std::string& t) { return word(t).key == tag.word.key; }), list.end());
    if (list.size() != before) changed = keep(shelf, pack, ownName, list);
    if (!(tag.from & (author | automatic))) return changed;
    // The keys as they were kept, not as this version reads them: another vocabulary may tell two of them apart.
    if (!listOf(shelf, pack, hiddenName, list)) {
        if (why) *why = leftAlone;
        return changed;
    }
    if (std::any_of(list.begin(), list.end(), [&](const std::string& key) { return word(key).key == tag.word.key; })) return changed;
    if (list.size() >= mostHidden) {
        if (why) *why = TRN_SAY(static_cast<long long>(mostHidden), "A pack has room for {n} hidden tag.", "A pack has room for {n} hidden tags.", {"n", mostHidden});
        return changed;
    }
    list.push_back(tag.word.key);
    return keep(shelf, pack, hiddenName, list) || changed;
}

bool show(shelf::Shelf& shelf, const std::string& pack, const std::string& key) {
    std::vector<std::string> list;
    listOf(shelf, pack, hiddenName, list);
    const auto wanted = word(key).key;
    const auto at = std::remove_if(list.begin(), list.end(), [&](const std::string& hidden) { return word(hidden).key == wanted; });
    if (wanted.empty() || at == list.end()) return false;
    list.erase(at, list.end());
    return keep(shelf, pack, hiddenName, list);
}

}
