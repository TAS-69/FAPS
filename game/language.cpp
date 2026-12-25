#include "language.h"

#include "../overlay/core/log.h"
#include "config.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>

namespace faps::language {
namespace {

// The tables in FAPS.asi (lang\lang.rc), in the order the list has them.
constexpr std::pair<int, const char*> builtIn[]{{201, "de"}, {202, "fr"}, {203, "zh-Hans"}};
constexpr std::size_t mostBytes = 8u << 20;

struct State {
    std::string setting = "auto", automatic = "en", from;
};
State& state() {
    static State s;
    return s;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string code(const std::pair<const char*, const char*>* table, std::size_t count, std::string_view word) {
    const auto wanted = lower(word);
    for (std::size_t i = 0; i < count; ++i)
        if (wanted == table[i].first) return table[i].second;
    return {};
}

// A file's text; empty when it cannot be read or is far too long to be one of these.
std::string textOf(const std::filesystem::path& path) {
    std::error_code unread;
    const auto size = std::filesystem::file_size(path, unread);
    if (unread || size > mostBytes) return {};
    std::ifstream file(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(file), {}};
    // Notepad's "Unicode", either way round.
    const bool little = text.compare(0, 2, "\xFF\xFE") == 0, big = text.compare(0, 2, "\xFE\xFF") == 0;
    if (!little && !big) return text;
    std::wstring wide;
    for (std::size_t i = 2; i + 1 < text.size(); i += 2)
        wide += static_cast<wchar_t>(static_cast<unsigned char>(text[little ? i : i + 1]) | static_cast<unsigned char>(text[little ? i + 1 : i]) << 8);
    std::string narrow(wide.size() * 3, '\0');
    narrow.resize(static_cast<std::size_t>((std::max)(0, WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), narrow.data(), static_cast<int>(narrow.size()), nullptr, nullptr))));
    return narrow;
}

std::string built(int id) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&built), &module);
    const auto found = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    if (!found) return {};
    const auto data = LoadResource(module, found);
    const auto* text = data ? static_cast<const char*>(LockResource(data)) : nullptr;
    return text ? std::string(text, SizeofResource(module, found)) : std::string();
}

bool inGame() {
    wchar_t exe[32768]{};
    const auto length = GetModuleFileNameW(nullptr, exe, 32768);
    return length && length < 32768 && _wcsicmp(std::filesystem::path(exe).filename().c_str(), L"CrimsonDesert.exe") == 0;
}

std::string gameSays() {
    wchar_t local[MAX_PATH]{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!length || length >= MAX_PATH) return {};
    return fromGameOptions(textOf(std::filesystem::path(local) / L"Pearl Abyss" / L"CD" / L"save" / L"user_engine_option_save.xml"));
}

// ...\steamapps\common\<the game>\bin64: the records lie in steamapps, one for each game.
std::string steamSays() {
    const auto game = config::folder().parent_path();
    std::error_code unread;
    for (std::filesystem::directory_iterator at(game.parent_path().parent_path(), unread), end; !unread && at != end; at.increment(unread)) {
        const auto name = at->path().filename().wstring();
        if (_wcsnicmp(name.c_str(), L"appmanifest_", 12) != 0 || at->path().extension() != L".acf") continue;
        const auto record = fromManifest(textOf(at->path()));
        if (!record.folder.empty() && _wcsicmp(lang::wide(record.folder.c_str()).c_str(), game.filename().c_str()) == 0) return record.language;
    }
    return {};
}

void lookAround() {
    auto& s = state();
    s.automatic = "en";
    s.from = "nothing says otherwise";
    if (!inGame()) return;
    std::string said = gameSays();
    if (!said.empty()) s.from = "the game's text";
    else if (said = steamSays(); !said.empty()) s.from = "Steam's language for the game";
    else if (said = fromWindows(GetUserDefaultUILanguage()); !said.empty()) s.from = "Windows' language";
    if (said.empty()) return;
    const auto table = tableFor(said);
    if (table.empty()) s.from += " (" + said + ", for which there is no table)";
    else s.automatic = table;
}

void readTables() {
    std::vector<lang::Source> all;
    for (const auto& [id, name] : builtIn)
        if (auto text = built(id); !text.empty()) all.push_back({name, std::move(text), false});
    std::vector<std::filesystem::path> theirs;
    std::error_code unread;
    for (std::filesystem::directory_iterator at(folder(), unread), end; !unread && at != end; at.increment(unread))
        if (std::error_code odd; _wcsicmp(at->path().extension().c_str(), L".po") == 0 && at->is_regular_file(odd)) theirs.push_back(at->path());
    std::sort(theirs.begin(), theirs.end());
    for (const auto& path : theirs) {
        const auto name = path.stem().u8string(), itsCode = inForm(name);
        if (!goodCode(itsCode)) {
            LOG("Languages\\%s.po is not used: a language's file has its code for a name, such as es.po or pt-BR.po.", name.c_str());
            continue;
        }
        all.push_back({itsCode, textOf(path), true, name});
    }
    lang::setSources(std::move(all));
    for (const auto& one : lang::languages()) {
        if (one.player) LOG("Languages: %s (%s) has %zu strings, with those of the player's file.", one.name.c_str(), one.code.c_str(), one.used);
        const std::size_t shown = (std::min)(one.problems.size(), std::size_t{20});
        for (std::size_t i = 0; i < shown; ++i) LOG("Languages: %s", one.problems[i].c_str());
        if (const auto more = one.problems.size() - shown + one.more) LOG("Languages: and %zu more like these.", more);
    }
}

void putToUse() {
    auto& s = state();
    const bool alone = s.setting == "auto";
    const auto wanted = alone ? s.automatic : s.setting;
#ifdef FAPS_RELEASE
    const bool made = wanted != "pseudo" && lang::use(wanted);
#else
    const bool made = lang::use(wanted);
#endif
    if (!made) lang::use("en");
    if (alone) LOG("Language: %s, chosen by itself (%s).", lang::inUse().c_str(), s.from.c_str());
    else if (made) LOG("Language: %s.", lang::inUse().c_str());
    else LOG("Language: %s is set, and there is no table for it. English is used.", wanted.c_str());
}

}

// ---- What the computer says ------------------------------------------------------------------------------

std::string fromGameOptions(std::string_view xml) {
    static constexpr std::pair<const char*, const char*> words[]{
        {"kor", "ko"}, {"eng", "en"}, {"jpn", "ja"}, {"rus", "ru"}, {"tur", "tr"}, {"spa-es", "es"}, {"spa-mx", "es-419"}, {"fre", "fr"},
        {"ger", "de"}, {"ita", "it"}, {"pol", "pl"}, {"por-br", "pt-BR"}, {"zho-tw", "zh-Hant"}, {"zho-cn", "zh-Hans"}, {"ara", "ar"}};
    const auto name = xml.find("\"_textLanguage\"");
    if (name == std::string_view::npos) return {};
    // Its own tag, whichever way round its two parts stand.
    const auto from = xml.rfind('<', name), to = xml.find('>', name);
    if (from == std::string_view::npos || to == std::string_view::npos) return {};
    const auto tag = xml.substr(from, to - from);
    static constexpr std::string_view value = "_value=\"";
    const auto at = tag.find(value);
    if (at == std::string_view::npos) return {};
    const auto word = tag.substr(at + value.size());
    return code(words, std::size(words), word.substr(0, word.find('"')));
}

Installed fromManifest(std::string_view acf) {
    static constexpr std::pair<const char*, const char*> words[]{
        {"english", "en"}, {"german", "de"}, {"french", "fr"}, {"schinese", "zh-Hans"}, {"tchinese", "zh-Hant"}, {"italian", "it"}, {"koreana", "ko"}, {"korean", "ko"},
        {"spanish", "es"}, {"latam", "es-419"}, {"russian", "ru"}, {"japanese", "ja"}, {"portuguese", "pt"}, {"brazilian", "pt-BR"}, {"polish", "pl"}, {"turkish", "tr"},
        {"arabic", "ar"}, {"danish", "da"}, {"dutch", "nl"}, {"finnish", "fi"}, {"norwegian", "no"}, {"swedish", "sv"}, {"hungarian", "hu"}, {"czech", "cs"},
        {"romanian", "ro"}, {"bulgarian", "bg"}, {"greek", "el"}, {"thai", "th"}, {"ukrainian", "uk"}, {"vietnamese", "vi"}, {"indonesian", "id"}};
    // "key" "value", or "key" { ... }, over and over. The language stands in UserConfig; MountedConfig's, beside it, is of
    // the files there are, which are still another language's until Steam has fetched the new ones.
    Installed out;
    std::vector<std::string> within;
    std::string key;
    bool haveKey = false;
    for (std::size_t i = 0; i < acf.size(); ++i) {
        const char c = acf[i];
        if (c == '{') {
            within.push_back(haveKey ? lower(key) : std::string());
            haveKey = false;
        } else if (c == '}') {
            if (!within.empty()) within.pop_back();
            haveKey = false;
        } else if (c == '"') {
            std::string text;
            for (++i; i < acf.size() && acf[i] != '"'; ++i) {
                if (acf[i] == '\\' && i + 1 < acf.size()) ++i;
                text += acf[i];
            }
            if (!haveKey) {
                key = std::move(text);
                haveKey = true;
                continue;
            }
            haveKey = false;
            const auto name = lower(key);
            if (within.size() == 1 && name == "installdir") out.folder = std::move(text);
            else if (within.size() == 2 && within[1] == "userconfig" && name == "language") out.language = code(words, std::size(words), text);
        }
    }
    return out;
}

std::string fromWindows(unsigned short id) {
    if (!id) return {};
    if (PRIMARYLANGID(id) == LANG_CHINESE) {
        const auto where = SUBLANGID(id);
        return id == 0x7C04 || where == SUBLANG_CHINESE_TRADITIONAL || where == SUBLANG_CHINESE_HONGKONG || where == SUBLANG_CHINESE_MACAU ? "zh-Hant" : "zh-Hans";
    }
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (!LCIDToLocaleName(MAKELCID(id, SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) return {};
    std::string out;
    for (const wchar_t* c = name; *c && *c < 128; ++c) out += static_cast<char>(*c);
    return out;
}

std::string tableFor(const std::string& wanted) {
    if (wanted.empty()) return {};
    const auto all = lang::languages();
    const auto of = [&](const std::string& name) -> std::string {
        for (const auto& one : all)
            if (lower(one.code) == lower(name)) return one.code;
        return {};
    };
    if (auto own = of(wanted); !own.empty()) return own;
    const auto family = lower(wanted).substr(0, wanted.find('-'));
    if (family == "zh") return of("zh-Hans");
    if (auto base = of(family); !base.empty()) return base;
    for (const auto& one : all)
        if (lower(one.code).compare(0, family.size() + 1, family + "-") == 0) return one.code;
    return {};
}

std::string inForm(const std::string& code) {
    std::string out;
    for (std::size_t at = 0; at < code.size();) {
        const auto end = (std::min)(code.find_first_of("-_", at), code.size());
        auto part = lower(std::string_view(code).substr(at, end - at));
        at = end + 1;
        if (part.empty()) continue;
        // Behind the language a script, of four letters, begins with a capital, and a country's two both are.
        const std::size_t capitals = out.empty() ? 0 : part.size() == 4 ? 1 : part.size() == 2 ? 2 : 0;
        for (std::size_t i = 0; i < capitals; ++i) part[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(part[i])));
        out += (out.empty() ? "" : "-") + part;
    }
    return out;
}

bool goodCode(const std::string& name) {
    return name.size() >= 2 && name.size() <= 20 && std::isalpha(static_cast<unsigned char>(name[0])) && lower(name) != "en" && lower(name) != "auto" && lower(name) != "pseudo" &&
           std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

// ---- The language in use ---------------------------------------------------------------------------------

std::filesystem::path folder() { return config::folder() / L"FAPS" / L"Languages"; }

void start() {
    readTables();
    lookAround();
    auto& s = state();
    std::string set;
    for (const wchar_t c : config::text(L"Settings", L"Language", L"auto"))
        if (c > L' ' && c < 128) set += static_cast<char>(c);
    s.setting = inForm(set);
    if (s.setting.empty()) s.setting = "auto";
    putToUse();
}

void readAgain() {
    readTables();
    lookAround();
    putToUse();
}

const std::string& setting() { return state().setting; }
const std::string& automatic() { return state().automatic; }

void choose(const std::string& wanted) {
    auto& s = state();
    s.setting = wanted;
    // As config::save has it for numbers: kept in Settings.ini while it is not what FAPS.ini says.
    const std::wstring text(wanted.begin(), wanted.end());
    std::wstring shipped;
    if (!config::textIn(config::shipped(), L"Settings", L"Language", shipped) || shipped.empty()) shipped = L"auto";
    if (text == shipped) config::remove(L"Settings", L"Language");
    else config::write(L"Settings", L"Language", text);
    putToUse();
}

void cannotBeDrawn() {
    LOG("Language: Windows has no font here for %s. English is used.", lang::inUse().c_str());
    lang::use("en");
}

std::filesystem::path writeOut(std::string& why) {
    // In a folder of its own: beside the player's files it would be one of them, and stand in for every later table.
    const auto place = folder() / L"To translate";
    const auto current = lang::inUse();
    const bool fresh = current == "en" || current == "pseudo";
    const auto path = place / (fresh ? std::wstring(L"new.po") : lang::wide(current.c_str()) + L".po");
    std::error_code failed;
    std::filesystem::create_directories(place, failed);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << lang::toTranslate(fresh ? "new" : current);
    file.close();
    if (!file) {
        why = lang::message(TR_MARK("{file} could not be written. Is it open in another program?"), {{"file", path.filename().u8string()}});
        return {};
    }
    return path;
}

}
