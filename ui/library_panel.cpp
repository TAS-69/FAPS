#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "library_panel.h"

#include "cast_panel.h"
#include "skin.h"
#include "studio.h"
#include "words.h"

#include "../core/folders.h"
#include "../core/tags.h"
#include "../game/config.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace faps::ui {
namespace {

using catalogue::Order;
using catalogue::Say;
using catalogue::SortBy;
using catalogue::Term;
using skin::bad;
using skin::cream;
using skin::gold;
using skin::quiet;

using Folder = std::string;  // a pack's folder as text: what tells two packs apart, whatever their ids say

PanelFiles files;

// One of the player's folders as the list shows it now; the first is no folder.
struct Group {
    std::string path, title;
    std::vector<std::size_t> rows;    // the packs in it, by their place in the library
    std::vector<std::size_t> inside;  // the folders in it, by their place among these
    std::size_t packs = 0;            // in it and in the folders inside it
};

struct Panel {
    // The library, kept until it is read again, a pack is saved or the shelf changes.
    catalogue::Catalogue catalogue;
    catalogue::View view;
    bool stale = true, everRead = false, shelfRead = false;
    std::unordered_map<Folder, std::size_t> at;       // where each pack is in the library
    std::unordered_map<Folder, std::int64_t> days;    // the day each folder was made; packs seen once stay in it
    std::uint64_t wordsSeen = 0;
    unsigned words = lang::generation();              // the language the packs were last gone over in
    std::unordered_set<std::string> tagKeys, kindKeys;  // what the library has at all
    bool anyFavourite = false;
    std::vector<std::string> kinds;                   // the tabs after All
    std::vector<tags::Word> inUse;                    // for suggesting tags

    // What waits for Library.json to be read.
    struct Came { std::string key; std::int64_t when; cast::From from; };
    std::vector<Came> came;
    struct Played { std::string key; std::int64_t when; };
    std::vector<Played> played;
    std::int64_t counted = -1;  // the last scene counted as played, by its serial

    // What is asked of the list. `asked` is the filter without what cannot be met just now, and with the tab.
    catalogue::Filter filter, asked;
    Order order;
    bool settingsRead = false, tooLong = false, anyOf = false, searchCleared = false;
    std::string tab = "All";
    std::uint64_t edits = 1, askedEdits = 0, askedWords = 0;
    std::string askedTab;
    bool askedNear = false, filtering = false;

    // The list in its folders.
    std::vector<Group> groups;
    folders::Library grouped;
    std::uint64_t groupedView = 0;
    std::string groupedTab;
    std::size_t listed = 0, inTab = 0;

    // Marked with Ctrl or Shift, to do something with several at once.
    std::unordered_set<Folder> marks;
    Folder anchor;
    std::vector<const std::vector<std::size_t>*> drawn;  // the rows drawn this frame, for Shift
    Folder rangeTo;

    // What a menu or a button asked for. Changes wait until the list is drawn: the rows must not change under it.
    std::vector<std::function<void()>> after;
    std::vector<Folder> menuFor, tagsFor, mineFor;
    bool openMenu = false, openTags = false, openMine = false;
    int mineToo = 0;  // packs signed with the same names that count as the player's from then on too
    Folder dragged, scrollTo;
    struct { int kind = 0; std::string path, name; } folderAsk;  // 1 new, 2 rename, 3 delete
    std::string newTag, tagWhy;  // why in English: drawn with lang::shown

    // The Filters list.
    struct Line { bool heading; std::string text; Term term; int packs; };
    std::vector<Line> lines;
    std::string findTag, linesFind;
    std::uint64_t linesView = 0;
    unsigned linesWords = 0;  // lang::generation, as the lines are in the player's language
    bool linesKinds = false;
};
Panel& panel() {
    static Panel p;
    return p;
}

ImU32 colour(const ImVec4& c, float alpha = 1.f) { return ImGui::GetColorU32({c.x, c.y, c.z, c.w * alpha}); }
std::int64_t today() { return static_cast<std::int64_t>(std::time(nullptr)); }

const shelf::Shelf& shelfNow() {
    static const shelf::Shelf none;
    return files.shelf ? files.shelf() : none;
}
bool shelfIsRead() { return files.shelfFile && files.shelfFile().ask(); }

// A pack's folder as the list has always told two packs of one name apart: by its characters' numbers, one after another.
std::string placeOf(const std::filesystem::path& folder) {
    std::string out;
    out.reserve(folder.native().size() * 2);
    for (const wchar_t c : folder.native()) {
        out += static_cast<char>(c >> 8);
        out += static_cast<char>(c & 0xff);
    }
    return out;
}

// The day a folder was made, in seconds since 1970; 0 when Windows cannot say.
std::int64_t dayOf(const std::filesystem::path& folder) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(folder.c_str(), GetFileExInfoStandard, &data)) return 0;
    const auto ticks = (static_cast<std::uint64_t>(data.ftCreationTime.dwHighDateTime) << 32) | data.ftCreationTime.dwLowDateTime;
    constexpr std::uint64_t from1970 = 116444736000000000ull;
    return ticks > from1970 ? static_cast<std::int64_t>((ticks - from1970) / 10000000ull) : 0;
}

// ---- What was noted --------------------------------------------------------------------------------------

// Puts on the shelf what waited for it. True when something was.
bool noteWaiting() {
    auto& p = panel();
    if ((p.came.empty() && p.played.empty()) || !shelfIsRead()) return false;
    auto& shelf = files.shelf();
    bool changed = false;
    for (const auto& c : p.came) {
        if (c.when) changed |= catalogue::noteAdded(shelf, c.key, c.when);
        changed |= cast::noteFrom(shelf, c.key, c.from);
    }
    for (const auto& c : p.played) changed |= catalogue::notePlayed(shelf, c.key, c.when);
    p.came.clear();
    p.played.clear();
    if (changed) files.shelfFile().save();
    return changed;
}

// ---- The library, kept -----------------------------------------------------------------------------------

void learnWords() {
    auto& p = panel();
    if (p.wordsSeen == p.catalogue.generation()) return;
    p.wordsSeen = p.catalogue.generation();
    p.tagKeys.clear();
    p.kindKeys.clear();
    p.inUse.clear();
    p.kinds.clear();
    p.anyFavourite = false;
    std::vector<std::string> kinds;
    std::unordered_set<std::string> known;
    for (const auto& e : p.catalogue.entries()) {
        for (const auto& t : e.words) {
            if (t.hidden || !p.tagKeys.insert(t.word.key).second) continue;
            if (t.from & (tags::author | tags::own)) p.inUse.push_back(t.word);
        }
        p.kindKeys.insert(e.kindKey);
        if (known.insert(e.kind).second) kinds.push_back(e.kind);
        p.anyFavourite |= e.favourite;
        for (const auto& own : e.ownTags) noteText(own);
    }
    // One tab for each kind of file the packs were made from, these first and in this order, then any other.
    for (const auto* kind : {"FBX", "GLB", "glTF", "MMD", "Skyrim HKX", "SexLab", "SexLab P+", "OStim", "Studio"})
        if (known.count(kind)) p.kinds.push_back(kind);
    for (const auto& kind : kinds)
        if (std::find(p.kinds.begin(), p.kinds.end(), kind) == p.kinds.end()) p.kinds.push_back(kind);
    if (p.tab != "All" && !known.count(p.tab)) p.tab = "All";
}

catalogue::Catalogue::Source sourceOf(const library::Item& item) {
    return {packKey(item), &item.pack, 0, placeOf(item.folder), panel().days[item.folder.u8string()]};
}

// Brings the list level with the library and the shelf when either was read again. Everything here asks for this first.
void level() {
    auto& s = studio();
    auto& p = panel();
    const bool read = shelfIsRead();
    if (read != p.shelfRead) {
        p.shelfRead = read;
        p.stale = true;
    }
    // Tags are searched by what they are called in the player's language as well.
    if (p.words != lang::generation()) {
        p.words = lang::generation();
        p.stale = true;
    }
    if (p.stale || p.catalogue.entries().size() != s.items.size()) {
        p.stale = false;
        std::vector<catalogue::Catalogue::Source> library;
        library.reserve(s.items.size());
        p.at.clear();
        for (std::size_t i = 0; i < s.items.size(); ++i) {
            const auto& item = s.items[i];
            const auto folder = item.folder.u8string();
            p.at.emplace(folder, i);
            // One that was not here when the library was last read came today. Not on the first look at it: then nothing
            // tells which are new, and their folders' own days are the best there is.
            if (const auto [day, fresh] = p.days.emplace(folder, 0); fresh) {
                day->second = dayOf(item.folder);
                if (p.everRead) p.came.push_back({packKey(item), today(), cast::From::unknown});
            }
            library.push_back(sourceOf(item));
        }
        p.everRead = true;
        noteWaiting();
        p.catalogue.refresh(library, shelfNow());
    }
    learnWords();
}

int indexOf(const Folder& folder) {
    const auto found = panel().at.find(folder);
    return found == panel().at.end() ? -1 : static_cast<int>(found->second);
}
int indexOf(const std::filesystem::path& folder) { return indexOf(folder.u8string()); }

std::vector<std::size_t> placesOf(const std::vector<Folder>& folders) {
    std::vector<std::size_t> out;
    for (const auto& folder : folders)
        if (const int i = indexOf(folder); i >= 0) out.push_back(static_cast<std::size_t>(i));
    return out;
}

// ---- The chosen order and filter, in Settings.ini --------------------------------------------------------

std::string plain(const std::wstring& text) {
    std::string out;
    for (const auto c : text) out += c < 0x80 ? static_cast<char>(c) : '?';
    return out;
}

void keepOrder() {
    const auto& order = panel().order;
    const auto line = catalogue::writeOrder(order);
    if (order == Order{}) config::remove(L"Play", L"Order");
    else config::write(L"Play", L"Order", std::wstring(line.begin(), line.end()));
    config::remove(L"Play", L"Sort");  // the five sorts there were before
}

// The filter changed. It is kept without the words searched for: those are for now.
void filterChanged() {
    auto& p = panel();
    ++p.edits;
    auto kept = p.filter;
    kept.text.clear();
    const auto line = catalogue::writeFilter(kept);
    p.tooLong = !catalogue::fitsSettings(line);
    if (line.empty() || p.tooLong) config::remove(L"Play", L"Filter");
    else config::write(L"Play", L"Filter", std::wstring(line.begin(), line.end()));
}

bool asksForTag(const std::vector<Term>& terms) {
    return std::any_of(terms.begin(), terms.end(), [](const Term& t) { return t.what == Term::What::tag; });
}

void readSettings() {
    auto& p = panel();
    if (p.settingsRead) return;
    p.settingsRead = true;
    if (const auto order = plain(config::text(L"Play", L"Order")); !order.empty()) p.order = catalogue::readOrder(order);
    else if (const int sort = config::number(L"Play", L"Sort", 0); sort > 0 && sort < 5) {
        // Name A-Z, Name Z-A, Shortest first, Longest first, Most actors first.
        static const Order were[]{{}, {SortBy::name, true}, {SortBy::length, false}, {SortBy::length, true}, {SortBy::cast, true}};
        p.order = were[sort];
        keepOrder();
    }
    catalogue::readFilter(plain(config::text(L"Play", L"Filter")), p.filter);
    p.filter.text.clear();
    p.anyOf = asksForTag(p.filter.any);
    ++p.edits;
}

// ---- The filter as it can be met now ---------------------------------------------------------------------

// Why something asked for is left out just now; nothing when it counts. A filter kept from another day may ask for a tag
// whose last pack is gone, or for people while nobody is near: it would empty the list and not say why.
const char* leftOut(const Term& t) {
    const auto& p = panel();
    switch (t.what) {
    case Term::What::tag:
        return p.tagKeys.count(tags::word(t.text).key) ? nullptr : TR("No pack in your library has this tag now, so it is left out of the filter until one does.");
    case Term::What::kind:
        return p.kindKeys.count(tags::word(t.text).key) ? nullptr : TR("You have no pack of this kind now, so it is left out of the filter until you do.");
    case Term::What::favourite: return p.anyFavourite ? nullptr : TR("You have no favourites now, so this is left out of the filter until you do.");
    case Term::What::nearby: return !studio().nearby.empty() ? nullptr : TR("Nobody is near to ask about just now, so this is left out of the filter until somebody is.");
    default: return nullptr;
    }
}

catalogue::Filter counting() {
    auto out = panel().filter;
    for (auto* list : {&out.all, &out.any, &out.none})
        list->erase(std::remove_if(list->begin(), list->end(), [](const Term& t) { return leftOut(t) != nullptr; }), list->end());
    return out;
}

// Who is near, for a filter that asks. Nobody to ask: such a term is left out above.
catalogue::Near nearNow() {
    catalogue::Near who;
    const auto& people = castPeople(true);
    who.stamp = castPeopleStamp();
    // Most packs ask the same of their parts: what is found for one holds for all that do. A library of a thousand is asked
    // anew each time somebody comes or goes.
    who.fits = [&people, found = std::make_shared<std::unordered_map<std::string, bool>>()](const catalogue::Entry& e) {
        std::vector<std::string> each;
        for (const auto& part : e.parts) each.push_back(part.sex + (part.rule.asks() ? ruleText(part.rule) : std::string()));
        std::sort(each.begin(), each.end());
        std::string asks;
        for (const auto& part : each) asks += part + '\n';
        const auto [at, fresh] = found->emplace(std::move(asks), false);
        if (fresh) at->second = cast::fits(e.parts, people);
        return at->second;
    };
    return who;
}

bool asksNear(const catalogue::Filter& filter) { return catalogue::sayOf(filter, catalogue::nearTerm()) != Say::off; }

// The rows the list has now, sorted into the player's folders again when anything they depend on has changed.
void arrangeRows() {
    auto& p = panel();
    const bool somebody = !studio().nearby.empty();
    if (p.askedEdits != p.edits || p.askedWords != p.wordsSeen || p.askedTab != p.tab || p.askedNear != somebody) {
        p.askedEdits = p.edits;
        p.askedWords = p.wordsSeen;
        p.askedTab = p.tab;
        p.askedNear = somebody;
        p.asked = counting();
        p.filtering = !p.asked.empty();
        if (p.tab != "All") p.asked.all.push_back(catalogue::kindTerm(p.tab));
    }
    const std::vector<std::size_t>* rows = nullptr;
    if (asksNear(p.asked)) {
        const auto who = nearNow();
        rows = &p.view.rows(p.catalogue, p.asked, p.order, &who);
    } else rows = &p.view.rows(p.catalogue, p.asked, p.order);
    const auto& lib = packFolders();
    if (!p.groups.empty() && p.groupedView == p.view.generation() && p.groupedTab == p.tab && p.grouped.folders == lib.folders && p.grouped.packs == lib.packs) return;
    p.groupedView = p.view.generation();
    p.groupedTab = p.tab;
    p.grouped = lib;
    p.groups.assign(1, {});
    p.listed = p.inTab = 0;
    std::unordered_map<std::string, std::size_t> at;
    for (const auto& folder : lib.folders) {
        const auto parent = at.find(folders::parentOf(folder));
        const auto here = p.groups.size();
        at.emplace(folder, here);
        p.groups.push_back({folder, {}, {}, {}, 0});
        p.groups[parent == at.end() ? 0 : parent->second].inside.push_back(here);
    }
    const auto& entries = p.catalogue.entries();
    std::unordered_set<Folder> listed;
    for (const auto row : *rows) {
        const auto& e = entries[row];
        if (p.tab != "All" && e.kind != p.tab) continue;  // a tab is one spelling, where a filter takes them all
        ++p.listed;
        const auto folder = folders::folderOf(lib, e.key);
        const auto found = at.find(folder);
        p.groups[found == at.end() ? 0 : found->second].rows.push_back(row);
        for (auto path = found == at.end() ? std::string() : folder; !path.empty(); path = folders::parentOf(path))
            if (const auto up = at.find(path); up != at.end()) ++p.groups[up->second].packs;
        if (!p.marks.empty())
            if (auto name = studio().items[row].folder.u8string(); p.marks.count(name)) listed.insert(std::move(name));
    }
    for (const auto& e : entries) p.inTab += p.tab == "All" || e.kind == p.tab;
    for (std::size_t i = 1; i < p.groups.size(); ++i)
        p.groups[i].title = folders::nameOf(p.groups[i].path) + " (" + std::to_string(p.groups[i].packs) + ")##folder:" + p.groups[i].path;
    // What is done to the marked packs is done to packs in sight in the list, never to ones a filter has taken out of it.
    p.marks = std::move(listed);
}

// ---- Small pieces ----------------------------------------------------------------------------------------

// A text cut to a width, with dots for what is left out.
std::string fitted(const std::string& text, float width) {
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    const char* rest = text.c_str();
    ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), (std::max)(0.f, width - ImGui::CalcTextSize("...").x), 0.f, text.c_str(), text.c_str() + text.size(), &rest);
    return std::string(text.c_str(), rest) + "...";
}

// Items one after another, onto a new line where the next would not fit.
struct Wrap {
    bool fresh = true;
    void place(float width) {
        if (!fresh && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
        fresh = false;
    }
};

enum class Tone { plain, chosen, faint, against };
enum class Pressed { nothing, label, cross };

float chipWidth(const std::string& text, bool cross) {
    const float s = studio().scale;
    return ImGui::CalcTextSize(text.c_str()).x + (cross ? 16.f + 22.f : 20.f) * s;
}

// A small rounded label, with a cross at its end to take it away. Each half says what it does when the pointer rests there.
Pressed chip(const char* id, const std::string& text, Tone tone, bool cross, const char* labelTip, const char* crossTip) {
    const float s = studio().scale, height = ImGui::GetTextLineHeight() + 6.f * s, end = cross ? 22.f * s : 0.f;
    const float width = chipWidth(text, cross);
    auto* draw = ImGui::GetWindowDrawList();
    const auto from = ImGui::GetCursorScreenPos();
    const ImVec2 to{from.x + width, from.y + height};
    const float round = height * .5f;
    auto pressed = Pressed::nothing;
    ImGui::PushID(id);
    ImGui::BeginGroup();
    if (ImGui::InvisibleButton("label", {width - end, height}, ImGuiButtonFlags_EnableNav)) pressed = Pressed::label;
    const bool over = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible);
    if (labelTip) tip(labelTip);
    bool overCross = false;
    if (cross) {
        ImGui::SameLine(0.f, 0.f);
        if (ImGui::InvisibleButton("cross", {end, height}, ImGuiButtonFlags_EnableNav)) pressed = Pressed::cross;
        overCross = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible);
        if (crossTip) tip(crossTip);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    const auto edge = tone == Tone::chosen ? gold : tone == Tone::against ? bad : skin::lavender;
    const float strength = tone == Tone::faint ? .45f : 1.f;
    draw->AddRectFilled(from, to, colour(over || overCross ? skin::plum : skin::night), round);
    draw->AddRect(from, to, colour(edge, strength * .8f), round, 0, 1.2f * s);
    ImGui::PushStyleColor(ImGuiCol_Text, {cream.x, cream.y, cream.z, strength});
    ImGui::RenderText({from.x + 10.f * s, from.y + 3.f * s}, text.c_str(), text.c_str() + text.size(), false);
    ImGui::PopStyleColor();
    if (cross) {
        const ImVec2 c{to.x - 13.f * s, (from.y + to.y) * .5f};
        const float arm = 3.6f * s;
        const auto ink = colour(overCross ? gold : quiet);
        draw->AddLine({c.x - arm, c.y - arm}, {c.x + arm, c.y + arm}, ink, 1.6f * s);
        draw->AddLine({c.x - arm, c.y + arm}, {c.x + arm, c.y - arm}, ink, 1.6f * s);
    }
    return pressed;
}

// Words of a line between chips, as tall as they are.
void chipWords(const char* text) {
    const float s = studio().scale;
    const auto at = ImGui::GetCursorScreenPos();
    ImGui::Dummy({ImGui::CalcTextSize(text).x, ImGui::GetTextLineHeight() + 6.f * s});
    ImGui::PushStyleColor(ImGuiCol_Text, gold);
    ImGui::RenderText({at.x, at.y + 3.f * s}, text, nullptr, false);
    ImGui::PopStyleColor();
}

std::string shownOf(std::size_t shown, std::size_t all) {
    // Translators: how many of all the packs there are the filters leave: "3 of 41 packs".
    return TRNF(static_cast<long long>(all), "{n} of 1 pack", "{n} of {all} packs", {"n", shown}, {"all", all});
}

std::string lengthWord(float seconds) {
    if (seconds >= 60.f && std::fmod(seconds, 60.f) == 0.f) {
        const auto minutes = static_cast<long long>(seconds / 60.f);
        return TRNF(minutes, "{n} minute", "{n} minutes", {"n", minutes});
    }
    char number[32];
    std::snprintf(number, sizeof number, "%g", seconds);
    // One with a fraction, from a filter written by hand, takes the form for many, and so does a single one, as it always has.
    return TRNF(std::floor(seconds) == seconds && seconds > 1.f ? static_cast<long long>(seconds) : 2, "{n} second", "{n} seconds", {"n", number});
}
std::string peopleWord(int n) { return TRNF(n, "{n} person", "{n} people", {"n", n}); }

// What a term asks, as its chip says it.
std::string termWord(const Term& t) {
    const int low = static_cast<int>(t.low), high = static_cast<int>(t.high);
    switch (t.what) {
    case Term::What::tag:
    case Term::What::kind: return tags::shownAs(tags::word(t.text));
    case Term::What::favourite: return TR("Favourites");
    case Term::What::nearby: return TR("Fits who is near");
    case Term::What::cast:
        if (!high) return TRNF(low, "{n} person or more", "{n} people or more", {"n", low});
        if (low == high) return peopleWord(low);
        if (low <= 1) return TRNF(high, "Up to {n} person", "Up to {n} people", {"n", high});
        return TRNF(high, "{from} to {n} person", "{from} to {n} people", {"from", low}, {"n", high});
    case Term::What::length:
        if (t.high <= 0.f) return TRF("{time} or longer", {"time", lengthWord(t.low)});
        if (t.low <= 0.f) return TRF("{time} or shorter", {"time", lengthWord(t.high)});
        // Translators: how long a pack lasts: "30 seconds to 2 minutes".
        return TRF("{from} to {to}", {"from", lengthWord(t.low)}, {"to", lengthWord(t.high)});
    }
    return {};
}

// ---- The search box and the filters ----------------------------------------------------------------------

void clearFilters() {
    auto& p = panel();
    p.filter = {};
    filterChanged();
}

void say(const Term& term, Say what) {
    catalogue::setSay(panel().filter, term, what);
    filterChanged();
}

// Before a list box: as wide as it was made (at 100%), and in another language as wide as what it shows needs. The popup it
// is in grows with it.
void boxWidth(const char* shows, float made) {
    const float width = made * studio().scale;
    ImGui::SetNextItemWidth(lang::english() ? width : (std::max)(width, ImGui::CalcTextSize(shows).x + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetFrameHeight()));
}

void sortRows() {
    auto& s = studio();
    auto& p = panel();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(TR("Sort by"));
    beside(92.f);
    const char* const sorted = lang::trc("sort by", catalogue::sortName(p.order.by));
    boxWidth(sorted, 150.f);
    if (ImGui::BeginCombo("##sort", sorted, ImGuiComboFlags_HeightLargest)) {
        for (int i = 0; i < catalogue::sortCount; ++i) {
            const auto by = static_cast<SortBy>(i);
            if (ImGui::Selectable(lang::labelc("sort by", catalogue::sortName(by)), by == p.order.by) && by != p.order.by) {
                p.order.by = by;
                p.order.descending = catalogue::usuallyDescending(by);
                keepOrder();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (skin::button((std::string(lang::tr(catalogue::directionName(p.order.by, p.order.descending))) + "###way").c_str(), {148.f * s.scale, 0})) {
        p.order.descending = !p.order.descending;
        keepOrder();
    }
    tip(TR("Turns the list round."));
    if (ImGui::Checkbox(TRL("Favourites first"), &p.order.favouritesFirst)) keepOrder();
}

void tickTerm(const char* label, const Term& term, const char* help) {
    const auto now = catalogue::sayOf(panel().filter, term);
    bool on = now == Say::all || now == Say::any;
    if (ImGui::Checkbox(label, &on)) say(term, on ? Say::all : Say::off);
    tip(help);
}

void peopleRow() {
    auto& p = panel();
    float low = 0.f, high = 0.f;
    const bool set = catalogue::rangeOf(p.filter, Term::What::cast, low, high);
    const int from = set ? (std::max)(1, static_cast<int>(low)) : 0, to = static_cast<int>(high);
    const auto put = [&](int a, int b) {
        catalogue::setRange(p.filter, Term::What::cast, static_cast<float>(a), static_cast<float>(b));
        filterChanged();
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(TR("People"));
    beside(92.f);
    const auto many = from ? peopleWord(from) : std::string(TR("Any number"));
    boxWidth(many.c_str(), 150.f);
    if (ImGui::BeginCombo("##people", many.c_str(), ImGuiComboFlags_HeightLargest)) {
        if (ImGui::Selectable(TRL("Any number"), !from)) put(0, 0);
        for (int n = 1; n <= 8; ++n)
            if (ImGui::Selectable(peopleWord(n).c_str(), n == from)) put(n, !from || from == to ? n : to ? (std::max)(n, to) : 0);
        ImGui::EndCombo();
    }
    if (!from) return;
    ImGui::SameLine();
    // Translators: ends a line that begins "2 people".
    const auto upTo = [](int n) { return TRF("up to {n}", {"n", n}); };
    // Translators: ends a line that begins "2 people".
    const char *const exactly = TR_MARK("exactly"), *const orMore = TR_MARK("or more");
    const auto end = to && to != from ? upTo(to) : std::string(lang::tr(to ? exactly : orMore));
    boxWidth(end.c_str(), 148.f);
    if (ImGui::BeginCombo("##peopleto", end.c_str(), ImGuiComboFlags_HeightLargest)) {
        if (ImGui::Selectable(lang::label(exactly), to == from)) put(from, from);
        if (ImGui::Selectable(lang::label(orMore), !to)) put(from, 0);
        for (int n = from + 1; n <= 8; ++n)
            if (ImGui::Selectable(upTo(n).c_str(), n == to)) put(from, n);
        ImGui::EndCombo();
    }
}

void lengthRow() {
    auto& p = panel();
    float low = 0.f, high = 0.f;
    catalogue::rangeOf(p.filter, Term::What::length, low, high);
    const auto put = [&](float a, float b) {
        catalogue::setRange(p.filter, Term::What::length, a, b);
        filterChanged();
    };
    static constexpr float steps[]{5.f, 10.f, 20.f, 30.f, 60.f, 120.f, 180.f, 300.f, 600.f, 1200.f};
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(TR("Length"));
    const auto choose = [&](const char* id, float made, float now, const char* none, const char* some, const std::function<void(float)>& take) {
        const auto shows = now > 0.f ? lang::format(some, {{"time", lengthWord(now)}}) : std::string(none);
        boxWidth(shows.c_str(), made);
        if (!ImGui::BeginCombo(id, shows.c_str(), ImGuiComboFlags_HeightLargest)) return;
        if (ImGui::Selectable(none, now <= 0.f)) take(0.f);
        for (const float step : steps)
            if (ImGui::Selectable(lang::format(some, {{"time", lengthWord(step)}}).c_str(), step == now)) take(step);
        ImGui::EndCombo();
    };
    beside(92.f);
    choose("##longer", 150.f, low, TR("However short"), TR("{time} or longer"), [&](float v) { put(v, high); });
    ImGui::SameLine();
    choose("##shorter", 148.f, high, TR("However long"), TR("{time} or shorter"), [&](float v) { put(low, v); });
}

// The tags and kinds to choose from, under their headings, those that have what is typed in the box above them.
void tagLines() {
    auto& p = panel();
    const bool kinds = p.tab == "All";  // in a kind's own tab every pack is of that kind
    if (!p.lines.empty() && p.linesView == p.view.generation() && p.linesFind == p.findTag && p.linesKinds == kinds && p.linesWords == lang::generation()) return;
    p.linesView = p.view.generation();
    p.linesFind = p.findTag;
    p.linesKinds = kinds;
    p.linesWords = lang::generation();
    p.lines.clear();
    const auto wanted = tags::fold(p.findTag), typed = tags::word(tags::meant(p.findTag)).key;
    const auto found = [&](const tags::Word& w) { return wanted.empty() || tags::fold(w.label).find(wanted) != std::string::npos || w.key == typed ||
            (!lang::english() && tags::fold(tags::shownAs(w)).find(wanted) != std::string::npos); };
    const auto heading = [&](const char* text) { p.lines.push_back({true, text, {}, 0}); };
    const auto group = [&](tags::Group which) {
        bool first = true;
        for (const auto& c : p.view.tagCounts(p.catalogue)) {
            if (c.word.group != which || !found(c.word)) continue;
            if (first) heading(lang::trc("tag group", tags::groupName(which)));
            first = false;
            p.lines.push_back({false, tags::shownAs(c.word), catalogue::tagTerm(c.word.label), c.packs});
        }
    };
    using G = tags::Group;
    for (const auto which : {G::cast, G::scene, G::act, G::position, G::mood, G::place, G::has}) group(which);
    if (kinds) {
        bool first = true;
        for (const auto& c : p.view.kindCounts(p.catalogue)) {
            if (!found(c.word)) continue;
            if (first) heading(lang::trc("tag group", tags::groupName(G::kind)));
            first = false;
            p.lines.push_back({false, tags::shownAs(c.word), catalogue::kindTerm(c.word.label), c.packs});
        }
    }
    // Marks for other mods tell a player little: after everything a player or an author wrote.
    for (const auto which : {G::source, G::other, G::notes}) group(which);
}

void tagList(float height) {
    auto& s = studio();
    auto& p = panel();
    tagLines();
    if (!ImGui::BeginChild("tags", {398.f * s.scale, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        ImGui::EndChild();
        return;
    }
    if (p.lines.empty()) ImGui::TextColored(quiet, p.findTag.empty() ? TR("Your packs have no tags.") : TR("No tag like that."));
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(p.lines.size()), ImGui::GetTextLineHeightWithSpacing());
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const auto& line = p.lines[static_cast<std::size_t>(i)];
            if (line.heading) {
                ImGui::TextColored(gold, "%s", line.text.c_str());
                continue;
            }
            const auto now = catalogue::sayOf(p.filter, line.term);
            const auto at = ImGui::GetCursorScreenPos();
            const float font = ImGui::GetFontSize(), box = font * .92f;
            ImGui::PushID(i);
            // Once for packs with it, again for packs without it, once more for either.
            if (ImGui::Selectable("##tag", false, ImGuiSelectableFlags_NoAutoClosePopups)) {
                const auto wants = line.term.what == Term::What::kind || p.anyOf ? Say::any : Say::all;
                const auto next = now == Say::off ? wants : now == Say::none ? Say::off : Say::none;
                const auto term = line.term;
                p.after.push_back([term, next] { say(term, next); });
            }
            tip(TR("Click for packs with it, again for packs without it, and once more to leave it open."));
            ImGui::PopID();
            auto* draw = ImGui::GetWindowDrawList();
            const ImVec2 from{at.x + 2.f * s.scale, at.y + (font - box) * .5f}, to{from.x + box, from.y + box};
            draw->AddRectFilled(from, to, colour(skin::well), 3.f * s.scale);
            draw->AddRect(from, to, colour(now == Say::none ? bad : now == Say::off ? quiet : gold, now == Say::off ? .6f : 1.f), 3.f * s.scale, 0, 1.2f * s.scale);
            if (now == Say::none) {
                const float in = box * .28f;
                draw->AddLine({from.x + in, from.y + in}, {to.x - in, to.y - in}, colour(bad), 1.8f * s.scale);
                draw->AddLine({from.x + in, to.y - in}, {to.x - in, from.y + in}, colour(bad), 1.8f * s.scale);
            } else if (now != Say::off) ImGui::RenderCheckMark(draw, {from.x + box * .16f, from.y + box * .16f}, colour(gold), box * .68f);
            char number[16];
            std::snprintf(number, sizeof number, "%d", line.packs);
            const float width = ImGui::CalcTextSize(number).x, right = ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x - 4.f * s.scale;
            const float left = to.x + 8.f * s.scale;
            const bool dim = !line.packs && now == Say::off;
            if (dim) ImGui::PushStyleColor(ImGuiCol_Text, quiet);
            const auto name = fitted(line.text, right - width - 10.f * s.scale - left);
            ImGui::RenderText({left, at.y}, name.c_str(), name.c_str() + name.size(), false);
            if (dim) ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, quiet);
            ImGui::RenderText({right - width, at.y}, number, nullptr, false);
            ImGui::PopStyleColor();
        }
    ImGui::EndChild();
}

void filterPopup() {
    auto& s = studio();
    auto& p = panel();
    const auto screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, (std::max)(200.f, screen.y - 16.f)});
    if (!ImGui::BeginPopup("browse options")) return;
    if (ImGui::IsWindowAppearing()) p.findTag.clear();
    sortRows();
    ImGui::SeparatorText(TR("Show only"));
    tickTerm(TRL("My favourites"), catalogue::favouriteTerm(), TR("Packs you have made a favourite: right-click one in the list, or click the star beside its name."));
    beside(200.f);
    tickTerm(TRL("Fits who is near"), catalogue::nearTerm(), TR("Packs whose every part somebody near you can take, by whose part it is and the rules on it."));
    peopleRow();
    lengthRow();
    ImGui::SeparatorText(TR("Tags"));
    ImGui::SetNextItemWidth(398.f * s.scale);
    inputText("##findTag", p.findTag, TR("Find a tag"));
    const auto mode = [&](bool any) {
        if (p.anyOf == any) return;
        p.anyOf = any;
        auto terms = any ? p.filter.all : p.filter.any;
        for (const auto& t : terms)
            if (t.what == Term::What::tag) catalogue::setSay(p.filter, t, any ? Say::any : Say::all);
        filterChanged();
    };
    if (ImGui::RadioButton(TRL("Every tag chosen"), !p.anyOf)) mode(false);
    tip(TR("A pack must have all the tags you tick."));
    beside(200.f);
    if (ImGui::RadioButton(TRL("Any one of them"), p.anyOf)) mode(true);
    tip(TR("One of the tags you tick is enough."));
    // What is left of the screen's height, at a large interface size, and no more than a comfortable list at others.
    const float below = ImGui::GetFrameHeightWithSpacing() * (p.tooLong ? 3.f : 1.f) + ImGui::GetStyle().WindowPadding.y * 2.f;
    tagList(std::clamp(screen.y - 16.f - ImGui::GetCursorPosY() - below, 80.f, 250.f * s.scale));
    ImGui::BeginDisabled(p.filter.empty());
    if (skin::button(TRL("Clear filters"))) clearFilters();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, "%s", shownOf(p.listed, p.inTab).c_str());
    if (p.tooLong) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 398.f * s.scale);
        ImGui::TextColored(quiet, TR("This filter is too long to be remembered: it holds until you close the game."));
        ImGui::PopTextWrapPos();
    }
    ImGui::EndPopup();
}

void searchRow() {
    auto& s = studio();
    auto& p = panel();
    const auto chosen = p.filter.count();
    const std::string label = chosen ? TRLF("Filters ({n})##browse", {"n", chosen}) : std::string(TRL("Filters##browse"));
    ImGui::SetNextItemWidth((std::max)(1.f, ImGui::GetContentRegionAvail().x - skin::buttonWidth(label.c_str(), 96.f * s.scale) - ImGui::GetStyle().ItemSpacing.x));
    // A box still being typed in holds its own words, and would put them back.
    if (p.searchCleared)
        if (auto* typing = ImGui::GetInputTextState(ImGui::GetID("##search"))) typing->ReloadUserBufAndMoveToEnd();
    p.searchCleared = false;
    if (inputText("##search", p.filter.text, TR("Search packs and tags"))) ++p.edits;
    ImGui::SameLine();
    if (skin::button(label.c_str(), {96.f * s.scale, 0})) ImGui::OpenPopup("browse options");
    tip(TR("Sort the list, or show only some of your packs."));
    filterPopup();
}

// What the filter asks for, each part to be changed or taken out where it stands, and how many packs that leaves.
void chipRow() {
    auto& s = studio();
    auto& p = panel();
    if (!p.filter.count()) return;
    Wrap wrap;
    int id = 0;
    const float widest = ImGui::GetContentRegionAvail().x - 60.f * s.scale;
    const auto draw = [&](const Term& t, Say how) {
        const char* const out = leftOut(t);
        const auto text = fitted(how == Say::none ? TRF("Not: {what}", {"what", termWord(t)}) : termWord(t), widest);
        wrap.place(chipWidth(text, true));
        ImGui::PushID(id++);
        const auto pressed = chip("chip", text, out ? Tone::faint : how == Say::none ? Tone::against : how == Say::any ? Tone::chosen : Tone::plain, true,
                                  out ? out : TR("Click to change how it counts."), TR("Takes this out of the filter."));
        if (pressed == Pressed::cross) p.after.push_back([t] { say(t, Say::off); });
        const bool ranged = t.what == Term::What::cast || t.what == Term::What::length;
        if (pressed == Pressed::label) ImGui::OpenPopup(ranged ? "range" : "how");
        if (ImGui::BeginPopup("how")) {
            const auto item = [&](const char* label, Say what) {
                if (ImGui::MenuItem(label, nullptr, how == what)) p.after.push_back([t, what] { say(t, what); });
            };
            item(TRL("Packs must have this"), Say::all);
            item(TRL("This or another marked so is enough"), Say::any);
            item(TRL("Packs must not have this"), Say::none);
            item(TRL("Take it out"), Say::off);
            ImGui::EndPopup();
        }
        if (ImGui::BeginPopup("range")) {
            if (t.what == Term::What::cast) peopleRow();
            else lengthRow();
            ImGui::EndPopup();
        }
        ImGui::PopID();
    };
    // Copies: what the popups above change is the filter itself.
    const auto all = p.filter.all, any = p.filter.any, none = p.filter.none;
    for (const auto& t : all) draw(t, Say::all);
    if (any.size() > 1) {
        // On the line the first of them is on.
        wrap.place(ImGui::CalcTextSize(TR("Any of:")).x + ImGui::GetStyle().ItemSpacing.x + chipWidth(fitted(termWord(any.front()), widest), true));
        chipWords(TR("Any of:"));
    }
    for (const auto& t : any) draw(t, Say::any);
    for (const auto& t : none) draw(t, Say::none);
    const auto count = p.tab == "All" ? shownOf(p.listed, p.inTab)
                                      : TRNF(static_cast<long long>(p.inTab), "{n} of 1 pack in {kind}", "{n} of {all} packs in {kind}", {"n", p.listed}, {"all", p.inTab}, {"kind", lang::trc("tag", p.tab.c_str())});
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(quiet, "%s", count.c_str());
    ImGui::SameLine();
    if (skin::button(TRLC("button", "Clear##chips"))) p.after.push_back(clearFilters);
    tip(TR("Shows every pack again: takes out the filters and the search."));
}

// ---- Folders ---------------------------------------------------------------------------------------------

bool foldersRead() { return files.foldersFile && files.foldersFile().ask(); }

// While the player's folders cannot be read, nothing about them is changed: what they have is not known.
bool mayChangeFolders() {
    static const std::string why = TR_MARK("Your folders cannot be read just now, so they cannot be changed. Try again in a moment.");
    auto& s = studio();
    if (foldersRead()) {
        if (s.message == why) s.message.clear();
        return true;
    }
    s.say(why, true);
    return false;
}

void askFolder(int kind, const std::string& path) {
    auto& ask = panel().folderAsk;
    ask.kind = kind;
    ask.path = path;
    ask.name = kind == 2 ? folders::nameOf(path) : std::string();
}

void moveTo(const std::vector<std::string>& keys, const std::string& path) {
    if (!mayChangeFolders()) return;
    bool moved = false;
    for (const auto& key : keys) moved |= folders::move(packFolders(), key, path);
    if (moved) savePackFolders();
}

std::vector<std::string> keysOf(const std::vector<Folder>& packs) {
    std::vector<std::string> keys;
    for (const auto at : placesOf(packs)) keys.push_back(panel().catalogue.entries()[at].key);
    return keys;
}

// The packs a click on this one is about: all that are marked when it is one of them.
std::vector<Folder> meant(const Folder& folder) {
    const auto& p = panel();
    std::vector<Folder> out;
    if (p.marks.size() > 1 && p.marks.count(folder)) {
        // In the library's order, so what is said of several is said the same way each time.
        for (const auto& item : studio().items)
            if (auto name = item.folder.u8string(); p.marks.count(name)) out.push_back(std::move(name));
    } else out.push_back(folder);
    return out;
}

void dropInto(const std::string& path) {
    if (!ImGui::BeginDragDropTarget()) return;
    if (const auto* payload = ImGui::AcceptDragDropPayload("FAPS_PACK")) {
        auto& p = panel();
        const std::string key(static_cast<const char*>(payload->Data));
        auto keys = p.dragged.empty() ? std::vector<std::string>() : keysOf(meant(p.dragged));
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys = {key};
        p.after.push_back([keys, path] { moveTo(keys, path); });
    }
    ImGui::EndDragDropTarget();
}

void folderPopup() {
    auto& s = studio();
    auto& ask = panel().folderAsk;
    if (!ask.kind) return;
    auto& lib = packFolders();
    ImGui::OpenPopup("folder ask");
    if (!ImGui::BeginPopup("folder ask")) {
        ask.kind = 0;
        return;
    }
    if (ask.kind == 3) {
        ImGui::Text(TR("Delete the folder \"%s\"?"), folders::nameOf(ask.path).c_str());
        ImGui::TextColored(quiet, TR("Its packs stay in your library, in no folder; folders inside it go too."));
        if (skin::button(TRL("Delete it"), {0, 0}, skin::Candy::coral)) {
            if (mayChangeFolders() && folders::remove(lib, ask.path)) savePackFolders();
            ask.kind = 0;
        }
    } else {
        const auto title = ask.kind == 2 ? std::string(TR("The folder's new name")) : ask.path.empty() ? std::string(TR("A new folder")) : TRF("A new folder in {folder}", {"folder", folders::nameOf(ask.path)});
        ImGui::TextUnformatted(title.c_str());
        ImGui::SetNextItemWidth(240.f * s.scale);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        inputText("##foldername", ask.name, TR("Name"));
        const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
        if ((skin::button(ask.kind == 1 ? TRL("Make it") : TRL("Rename it"), {0, 0}, skin::Candy::coral) || entered) && mayChangeFolders()) {
            std::string made;
            const bool done = ask.kind == 1 ? folders::add(lib, ask.path, ask.name, made) : folders::rename(lib, ask.path, ask.name, made);
            if (done) {
                savePackFolders();
                ask.kind = 0;
            } else s.say(folders::tidyName(ask.name).empty() ? TR_MARK("A folder needs a name.") : TR_MARK("There's a folder of that name there already."), true);
        }
    }
    ImGui::SameLine();
    if (skin::button(TRL("Cancel"))) ask.kind = 0;
    if (!ask.kind) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// Why folders are missing, or that a change to them is not in their file yet: for as long as it is so.
void folderLine() {
    const bool read = foldersRead();
    if (read && !files.foldersFile().unsaved()) return;
    ImGui::TextColored(quiet, "%s", read ? TR("Not saved yet: Folders.json cannot be written.") : TR("Your folders are not shown: Folders.json cannot be read just now."));
    tip(read ? TR("Your folders are kept in bin64\\FAPS\\Folders.json. Another program may have the file open, or it is read-only. They "
                  "stay as you have them until you close the game, and saving is tried again until it works.")
             : TR("Your folders are kept in bin64\\FAPS\\Folders.json. Another program may have the file open, or it is blocked. It is "
                  "tried again until it works; until then no folder can be made or changed, so that none of yours is lost."));
}

// ---- The list --------------------------------------------------------------------------------------------

void tabBar() {
    auto& s = studio();
    auto& p = panel();
    // A little in from the window's edge, so the first tab is easy to hit (in game a first click on All missed it).
    ImGui::Indent(6.f * s.scale);
    if (ImGui::BeginTabBar("##kinds", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (std::size_t i = 0; i <= p.kinds.size(); ++i) {
            const std::string kind = i ? p.kinds[i - 1] : std::string("All");
            // Translators: the tab with every pack, before those for each kind of pack.
            if (ImGui::BeginTabItem(steady(i ? lang::labelc("tag", kind.c_str()) : TRLC("tab", "All")))) {
                p.tab = kind;
                ImGui::EndTabItem();
            }
        }
        if (ImGui::TabItemButton("+##newfolder", ImGuiTabItemFlags_Trailing)) askFolder(1, "");
        tip(TR("A folder of your own. Drag packs into it, or right-click a pack: Move to folder."));
        ImGui::EndTabBar();
    }
    ImGui::Unindent(6.f * s.scale);
}

// What a row says at its right: how long and for how many, as always, or what the list is sorted by when that is not it.
std::string detailOf(const catalogue::Entry& e) {
    switch (panel().order.by) {
    case SortBy::kind:
    case SortBy::author:
    case SortBy::added:
    case SortBy::played:
    case SortBy::plays: return catalogue::figure(e, panel().order.by, today());
    default: break;
    }
    char text[64];
    std::snprintf(text, sizeof text, "%d:%04.1f", static_cast<int>(e.seconds) / 60, std::fmod(static_cast<double>(e.seconds), 60.));
    return e.people > 1 ? std::string(text) + "  x" + std::to_string(e.people) : std::string(text);
}

// Whether the list has this pack now: not one a filter or a tab has taken out of it.
bool inList(const std::filesystem::path& folder) {
    const int index = indexOf(folder);
    if (index < 0) return false;
    const auto& groups = panel().groups;
    return std::any_of(groups.begin(), groups.end(), [&](const Group& g) { return std::find(g.rows.begin(), g.rows.end(), static_cast<std::size_t>(index)) != g.rows.end(); });
}

void packRow(std::size_t index) {
    auto& s = studio();
    auto& p = panel();
    const auto& item = s.items[index];
    const auto& e = p.catalogue.entries()[index];
    const auto folder = item.folder.u8string();
    const bool marked = p.marks.count(folder) != 0;
    ImGui::PushID(folder.c_str());
    const auto at = ImGui::GetCursorScreenPos();
    const float font = ImGui::GetFontSize(), edge = ImGui::GetContentRegionMax().x - 4.f * s.scale;
    if (ImGui::Selectable("##pack", item.folder == s.chosen || marked, ImGuiSelectableFlags_AllowDoubleClick)) {
        const auto& io = ImGui::GetIO();
        if (io.KeyShift && !p.anchor.empty()) p.rangeTo = folder;
        else if (io.KeyCtrl) {
            // The first one marked takes the chosen pack with it: that is what looks selected already. Not when it is out of
            // the list, where nobody would see that it is changed along with the rest.
            if (marked) p.marks.erase(folder);
            else {
                if (p.marks.empty() && !s.chosen.empty() && s.chosen != item.folder && inList(s.chosen)) p.marks.insert(s.chosen.u8string());
                p.marks.insert(folder);
            }
            p.anchor = folder;
        } else {
            p.marks.clear();
            p.anchor = folder;
            p.after.push_back([where = item.folder, play = ImGui::IsMouseDoubleClicked(0)] {
                studio().choose(where);
                if (play) studio().play(0.);
            });
        }
    }
    if (p.scrollTo == folder) {
        ImGui::SetScrollHereY(.5f);
        p.scrollTo.clear();
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup)) {
        p.menuFor = meant(folder);
        p.openMenu = true;
    }
    if (ImGui::BeginDragDropSource()) {
        p.dragged = folder;
        ImGui::SetDragDropPayload("FAPS_PACK", e.key.c_str(), e.key.size() + 1);
        const auto many = meant(folder).size();
        ImGui::TextUnformatted(many > 1 ? TRNF(static_cast<long long>(many), "{n} pack", "{n} packs", {"n", many}).c_str() : e.name.c_str());
        ImGui::EndDragDropSource();
    }
    const auto detail = fitted(detailOf(e), (std::max)(40.f, edge * .45f));
    const float width = ImGui::CalcTextSize(detail.c_str()).x, right = ImGui::GetWindowPos().x - ImGui::GetScrollX() + edge - width;
    float left = at.x;
    if (e.favourite) {
        skin::sparkle(ImGui::GetWindowDrawList(), {left + font * .36f, at.y + font * .52f}, font * .4f, colour(gold));
        left += font * .95f;
    }
    const auto name = fitted(e.name, right - 8.f * s.scale - left);
    if (name.size() != e.name.size()) tip(e.name.c_str());
    ImGui::RenderText({left, at.y}, name.c_str(), name.c_str() + name.size(), false);
    if (marked) {
        const auto from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(from, {from.x + 3.f * s.scale, to.y}, colour(gold));
    }
    ImGui::SameLine(edge - width);
    ImGui::TextColored(quiet, "%s", detail.c_str());
    ImGui::PopID();
}

void packRows(const std::vector<std::size_t>& rows) {
    auto& p = panel();
    if (rows.empty()) return;
    p.drawn.push_back(&rows);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), ImGui::GetTextLineHeightWithSpacing());
    // The row being dragged is drawn even when the list has been scrolled past it, or the drag would end there; so is the
    // one to scroll to.
    const auto keep = [&](const Folder& folder) {
        const int index = folder.empty() ? -1 : indexOf(folder);
        if (index < 0) return;
        if (const auto row = std::find(rows.begin(), rows.end(), static_cast<std::size_t>(index)); row != rows.end()) clipper.IncludeItemByIndex(static_cast<int>(row - rows.begin()));
    };
    if (ImGui::IsDragDropActive()) keep(p.dragged);
    keep(p.scrollTo);
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) packRow(rows[static_cast<std::size_t>(i)]);
}

void drawFolder(std::size_t which) {
    auto& p = panel();
    const auto& group = p.groups[which];
    if (p.filtering && !group.packs) return;
    if (p.filtering) ImGui::SetNextItemOpen(true);
    const bool open = ImGui::TreeNodeEx(group.title.c_str(), ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen);
    dropInto(group.path);
    if (ImGui::BeginPopupContextItem(("folder:" + group.path).c_str())) {
        if (ImGui::MenuItem(TRL("New folder inside..."))) askFolder(1, group.path);
        if (ImGui::MenuItem(TRL("Rename..."))) askFolder(2, group.path);
        if (ImGui::MenuItem(TRL("Delete folder..."))) askFolder(3, group.path);
        ImGui::EndPopup();
    }
    if (!open) return;
    for (const auto inside : group.inside) drawFolder(inside);
    packRows(group.rows);
    ImGui::TreePop();
}

// From where the last click was to this one, over the rows as they are drawn: those of closed folders are not among them.
void markRange() {
    auto& p = panel();
    if (p.rangeTo.empty()) return;
    std::vector<std::size_t> rows;
    for (const auto* some : p.drawn) rows.insert(rows.end(), some->begin(), some->end());
    const auto place = [&](const Folder& folder) {
        const int index = indexOf(folder);
        return index < 0 ? rows.end() : std::find(rows.begin(), rows.end(), static_cast<std::size_t>(index));
    };
    auto from = place(p.anchor), to = place(p.rangeTo);
    if (from == rows.end()) from = to;
    if (to != rows.end()) {
        if (to < from) std::swap(from, to);
        p.marks.clear();
        for (auto row = from; row <= to; ++row) p.marks.insert(studio().items[*row].folder.u8string());
    }
    p.rangeTo.clear();
}

// Why nothing can be kept for a pack just now, where what would change it is greyed for it.
constexpr const char* unreadText = TR_MARK("Your favourites and tags cannot be read just now: another program may have Library.json (bin64\\FAPS) open. It is tried again until it works.");
void unreadLine() {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 320.f * studio().scale);
    ImGui::TextColored(quiet, "%s", lang::tr(unreadText));
    ImGui::PopTextWrapPos();
}

void setFavourites(const std::vector<Folder>& packs, bool on) {
    if (!shelfReady()) return;
    std::vector<std::string> changed;
    for (const auto& key : keysOf(packs))
        if (catalogue::setFavourite(files.shelf(), key, on)) changed.push_back(key);
    if (changed.empty()) return;
    files.shelfFile().save();
    panel().catalogue.shelved(changed, shelfNow());
}

void packMenu() {
    auto& p = panel();
    if (p.openMenu) ImGui::OpenPopup("pack menu");
    p.openMenu = false;
    if (!ImGui::BeginPopup("pack menu")) return;
    const auto places = placesOf(p.menuFor);
    if (places.empty()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const auto& entries = p.catalogue.entries();
    const bool many = places.size() > 1;
    if (many) ImGui::TextColored(gold, TRN(static_cast<long long>(places.size()), "%zu pack", "%zu packs"), places.size());
    if (ImGui::BeginMenu(TRL("Move to folder"))) {
        const auto& lib = packFolders();
        const auto keys = keysOf(p.menuFor);
        const auto in = [&](const std::string& folder) { return std::all_of(keys.begin(), keys.end(), [&](const std::string& key) { return folders::folderOf(lib, key) == folder; }); };
        const auto move = [&](const std::string& folder) { p.after.push_back([keys, folder] { moveTo(keys, folder); }); };
        if (ImGui::MenuItem(TRL("No folder"), nullptr, in(""))) move("");
        for (const auto& folder : lib.folders) {
            const auto depth = static_cast<std::size_t>(std::count(folder.begin(), folder.end(), '/'));
            if (ImGui::MenuItem((std::string(depth * 3, ' ') + folders::nameOf(folder) + "##" + folder).c_str(), nullptr, in(folder))) move(folder);
        }
        if (ImGui::MenuItem(TRL("New folder..."))) askFolder(1, "");
        ImGui::EndMenu();
    }
    ImGui::BeginDisabled(!p.shelfRead);
    const auto every = [&](const auto& is) { return std::all_of(places.begin(), places.end(), [&](std::size_t at) { return is(entries[at]); }); };
    const bool favourite = every([](const catalogue::Entry& e) { return e.favourite; });
    if (ImGui::MenuItem(TRL("Favourite"), nullptr, favourite)) p.after.push_back([packs = p.menuFor, favourite] { setFavourites(packs, !favourite); });
    if (ImGui::MenuItem(TRL("Tags..."))) {
        p.tagsFor = p.menuFor;
        p.openTags = true;
    }
    const bool mine = every([](const catalogue::Entry& e) { return e.from == cast::From::player; });
    if (ImGui::MenuItem(many ? TRL("These packs are mine") : TRL("This pack is mine"), nullptr, mine)) {
        if (mine) p.after.push_back([packs = p.menuFor] {
            std::vector<std::filesystem::path> folders;
            for (const auto& folder : packs) folders.push_back(std::filesystem::u8path(folder));
            sayMine(folders, false);
        });
        else {
            p.mineFor = p.menuFor;
            p.openMine = true;
        }
    }
    ImGui::EndDisabled();
    if (!p.shelfRead) unreadLine();
    ImGui::EndPopup();
}

void drawList() {
    auto& s = studio();
    auto& p = panel();
    p.drawn.clear();
    if (ImGui::BeginChild("library", {0, 184.f * s.scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        skin::backdrop(ImGui::GetWindowDrawList(), 0, ImGui::GetWindowDrawList()->VtxBuffer.Size);
        for (const auto top : p.groups[0].inside) drawFolder(top);
        packRows(p.groups[0].rows);
        // While a pack is dragged: a place to drop it out of any folder.
        if (const auto* payload = ImGui::GetDragDropPayload(); payload && payload->IsDataType("FAPS_PACK") && !packFolders().folders.empty()) {
            ImGui::Selectable(TRL("Drop here: no folder"), false, ImGuiSelectableFlags_Disabled);
            dropInto("");
        }
        if (s.items.empty()) ImGui::TextWrapped(TR("Import an animation to begin. You can also put files in bin64\\FAPS\\Drop animations here."));
        else if (p.filtering && !p.listed) {
            ImGui::TextUnformatted(TR("No packs match these filters."));
            if (skin::button(TRL("Show every pack"))) p.after.push_back(clearFilters);
        }
        packMenu();
        folderPopup();
        p.scrollTo.clear();  // in no row drawn: its folder is closed, or another tab has it
    }
    ImGui::EndChild();
    markRange();
    if (p.marks.size() > 1) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(quiet, TRN(static_cast<long long>(p.marks.size()), "%zu pack marked. Right-click it.", "%zu packs marked. Right-click one of them."), p.marks.size());
        ImGui::SameLine();
        if (skin::button(TRL("Unmark"))) p.marks.clear();
    }
}

// ---- Tags ------------------------------------------------------------------------------------------------

void addTags(const std::vector<Folder>& packs, const std::string& typed) {
    auto& p = panel();
    p.tagWhy.clear();
    if (tags::tidy(typed).empty() && typed.find(',') == typed.npos) return;
    if (!shelfReady()) return;
    bool changed = false;
    const auto keys = keysOf(packs);
    for (const auto& key : keys) {
        std::string why;
        changed |= tags::add(files.shelf(), key, typed, &why);
        if (!why.empty()) p.tagWhy = why;
    }
    if (!changed) return;
    files.shelfFile().save();
    p.catalogue.shelved(keys, shelfNow());
    p.newTag.clear();
}

void takeTagOff(const std::vector<Folder>& packs, const tags::Tag& tag) {
    auto& p = panel();
    p.tagWhy.clear();
    if (!shelfReady()) return;
    std::vector<std::string> changed;
    for (const auto& key : keysOf(packs)) {
        std::string why;
        if (tags::takeOff(files.shelf(), key, tag, &why)) changed.push_back(key);
        if (!why.empty()) p.tagWhy = why;
    }
    files.shelfFile().save();
    p.catalogue.shelved(changed, shelfNow());
}

void showTag(const Folder& pack, const std::string& tag) {
    if (!shelfReady()) return;
    for (const auto& key : keysOf({pack}))
        if (tags::show(files.shelf(), key, tag)) shelfChanged(key);
}

void tagsPopup() {
    auto& s = studio();
    auto& p = panel();
    if (p.openTags) {
        ImGui::OpenPopup("pack tags");
        p.newTag.clear();
        p.tagWhy.clear();
    }
    p.openTags = false;
    const auto screen = ImGui::GetIO().DisplaySize;
    const float wide = widthOf("pack tags", 380.f) * s.scale;
    ImGui::SetNextWindowSizeConstraints({wide, 0}, {wide, (std::max)(200.f, screen.y - 16.f)});
    if (!ImGui::BeginPopup("pack tags")) return;
    keepOnScreen();
    const auto places = placesOf(p.tagsFor);
    if (places.empty()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const auto& entries = p.catalogue.entries();
    ImGui::PushTextWrapPos(0.f);
    if (places.size() == 1) ImGui::TextColored(gold, "%s", entries[places[0]].name.c_str());
    else ImGui::TextColored(gold, TRN(static_cast<long long>(places.size()), "Tags for %zu pack", "Tags for %zu packs"), places.size());
    ImGui::PopTextWrapPos();
    if (!p.shelfRead) {
        unreadLine();
        ImGui::EndPopup();
        return;
    }
    const float widest = ImGui::GetContentRegionAvail().x - 60.f * s.scale;
    int id = 0;
    const auto chipFor = [&](Wrap& wrap, const tags::Tag& tag, const std::string& label, Tone tone, const char* labelTip, const char* crossTip) {
        const auto text = fitted(label, widest);
        wrap.place(chipWidth(text, true));
        ImGui::PushID(id++);
        if (chip("tag", text, tone, true, labelTip, crossTip) == Pressed::cross) p.after.push_back([packs = p.tagsFor, tag] { takeTagOff(packs, tag); });
        ImGui::PopID();
    };
    if (places.size() == 1) {
        const auto& words = entries[places[0]].words;
        Wrap wrap;
        for (const auto& tag : words) {
            if (tag.hidden) continue;
            if (tag.from & tags::own) chipFor(wrap, tag, tags::shownAs(tag.word), Tone::chosen, TR("Yours."), TR("Takes this tag off the pack."));
            else if (tag.from & tags::author) chipFor(wrap, tag, tags::shownAs(tag.word), Tone::plain, TR("From the pack's author."), TR("Hides this tag for you. The pack is not changed."));
            else chipFor(wrap, tag, tags::shownAs(tag.word), Tone::faint, TR("F.A.P.S works this out from the pack."), TR("Hides this tag for you. The pack is not changed."));
        }
        if (wrap.fresh) ImGui::TextColored(quiet, TR("No tags yet."));
        if (std::any_of(words.begin(), words.end(), [](const tags::Tag& t) { return t.hidden; })) {
            ImGui::TextColored(quiet, TR("Hidden by you. Click one to show it again."));
            Wrap hidden;
            for (const auto& tag : words) {
                if (!tag.hidden) continue;
                const auto text = fitted(tags::shownAs(tag.word), widest);
                hidden.place(chipWidth(text, false));
                ImGui::PushID(id++);
                if (chip("hidden", text, Tone::faint, false, TR("Shows this tag again."), nullptr) == Pressed::label)
                    p.after.push_back([pack = p.tagsFor[0], key = tag.word.key] { showTag(pack, key); });
                ImGui::PopID();
            }
        }
    } else {
        // Of several packs, the player's own tags: how many of them have each.
        std::map<std::string, std::pair<tags::Tag, std::size_t>> own;
        for (const auto at : places)
            for (const auto& tag : entries[at].words)
                if ((tag.from & tags::own) && !tag.hidden) {
                    auto& one = own.emplace(tag.word.label, std::make_pair(tag, std::size_t{0})).first->second;
                    ++one.second;
                }
        Wrap wrap;
        for (const auto& [label, one] : own) {
            auto tag = one.first;
            tag.from = tags::own;  // taken off where it is theirs, and hidden nowhere
            const auto name = tags::shownAs(tag.word);
            chipFor(wrap, tag, one.second == places.size() ? name : name + " (" + std::to_string(one.second) + ")", Tone::chosen, TR("Yours, with how many of these packs have it."),
                    TR("Takes this tag off all of them."));
        }
        if (own.empty()) ImGui::TextColored(quiet, TR("You have given these packs no tags yet."));
    }
    ImGui::Spacing();
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - skin::buttonWidth(TRL("Add")) - ImGui::GetStyle().ItemSpacing.x);
    if (inputText("##addtag", p.newTag, TR("Add a tag, or several with commas"))) p.tagWhy.clear();
    const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    ImGui::SameLine();
    if (skin::button(TRL("Add"), {0, 0}, skin::Candy::coral) || entered) p.after.push_back([packs = p.tagsFor, typed = p.newTag] { addTags(packs, typed); });
    // What goes on from what is being typed: the last of several.
    const auto comma = p.newTag.rfind(',');
    const auto before = comma == p.newTag.npos ? std::string() : p.newTag.substr(0, comma + 1);
    Wrap wrap;
    for (const auto& word : tags::suggest(comma == p.newTag.npos ? p.newTag : p.newTag.substr(comma + 1), p.inUse, 8)) {
        const auto text = fitted(tags::shownAs(word), widest);
        wrap.place(chipWidth(text, false));
        ImGui::PushID(id++);
        if (chip("suggested", text, Tone::plain, false, TR("Adds this tag."), nullptr) == Pressed::label)
            p.after.push_back([packs = p.tagsFor, typed = before + word.label] { addTags(packs, typed); });
        ImGui::PopID();
    }
    ImGui::PushTextWrapPos(0.f);
    if (!p.tagWhy.empty()) ImGui::TextColored(bad, "%s", lang::shown(p.tagWhy).c_str());
    shelfLine();
    ImGui::TextColored(quiet, TR("Your tags stay with you, in bin64\\FAPS\\Library.json. The pack is not changed."));
    ImGui::PopTextWrapPos();
    noteWidth("pack tags");
    ImGui::EndPopup();
}

void minePopup() {
    auto& s = studio();
    auto& p = panel();
    if (p.openMine) ImGui::OpenPopup("pack mine");
    p.openMine = false;
    if (!ImGui::BeginPopup("pack mine")) return;
    const auto places = placesOf(p.mineFor);
    if (places.empty()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const bool one = places.size() == 1;
    if (ImGui::IsWindowAppearing()) p.mineToo = signedAlike(p.mineFor);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 360.f * s.scale);
    if (one) ImGui::Text(TR("Is \"%s\" your own pack?"), p.catalogue.entries()[places[0]].name.c_str());
    else ImGui::Text(TRN(static_cast<long long>(places.size()), "Is this %zu pack your own?", "Are these %zu packs your own?"), places.size());
    ImGui::TextColored(quiet, one ? TR("Say so for a pack you made or imported yourself. Rules you have set for who may take its parts are then written into the pack and go "
                                       "with it when you share it, and a part its author locked is open to you.")
                                  : TR("Say so for packs you made or imported yourself. Rules you have set for who may take their parts are then written into the packs and go "
                                       "with them when you share them, and a part their author locked is open to you."));
    const auto others = std::count_if(places.begin(), places.end(), [&](std::size_t at) { return p.catalogue.entries()[at].from == cast::From::elsewhere; });
    if (others == 1) ImGui::TextColored(gold, one ? TR("As far as F.A.P.S can tell, someone else made it.") : TR("As far as F.A.P.S can tell, someone else made one of them."));
    if (others > 1) ImGui::TextColored(gold, TR("As far as F.A.P.S can tell, someone else made %d of them."), static_cast<int>(others));
    if (p.mineToo == 1) ImGui::TextColored(gold, TR("Another pack in your library is signed with the same name. It counts as yours from then on too."));
    if (p.mineToo > 1) ImGui::TextColored(gold, TR("%d other packs in your library are signed with the same name. They count as yours from then on too."), p.mineToo);
    ImGui::PopTextWrapPos();
    if (skin::button(one ? TRL("It is mine") : TRL("They are mine"), {0, 0}, skin::Candy::coral)) {
        p.after.push_back([packs = p.mineFor] {
            std::vector<std::filesystem::path> folders;
            for (const auto& folder : packs) folders.push_back(std::filesystem::u8path(folder));
            sayMine(folders, true);
        });
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (skin::button(TRL("Cancel"))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// Whether a new pack is a copy of one that was here before it, for whose it is: the same in all but its id and name.
const library::Item* copiedFrom(const Pack& pack) {
    const auto text = [](Pack one) {
        one.id.clear();
        one.name.clear();
        return packText(one);
    };
    std::string made;
    for (const auto& item : studio().items) {
        const auto& other = item.pack;
        if (other.roles.size() != pack.roles.size() || other.clips.size() != pack.clips.size() || other.source != pack.source || other.author != pack.author ||
            pack.name != other.name + " copy")
            continue;
        if (made.empty()) made = text(pack);
        if (text(other) == made) return &item;
    }
    return nullptr;
}

}

// ---- What the Play window calls --------------------------------------------------------------------------

void setPanelFiles(const PanelFiles& given) { files = given; }

void libraryPanel() {
    auto& p = panel();
    readSettings();
    level();
    arrangeRows();
    searchRow();
    chipRow();
    tabBar();
    folderLine();
    arrangeRows();  // the tab may have changed
    drawList();
    tagsPopup();
    minePopup();
    std::vector<std::function<void()>> after;
    after.swap(p.after);
    for (const auto& act : after) act();
}

void packTitle() {
    auto& s = studio();
    auto& p = panel();
    level();
    const int at = indexOf(s.chosen);
    const float gap = 6.f * s.scale, words = ImGui::CalcTextSize(TR("Tags...")).x + 16.f * s.scale;
    ImGui::PushFont(s.title);
    const float height = ImGui::GetTextLineHeight(), whole = ImGui::GetContentRegionAvail().x;
    const auto name = fitted(s.draft.name, at < 0 ? whole : whole - words - height - gap * 2.f);
    ImGui::TextUnformatted(name.c_str(), name.c_str() + name.size());
    ImGui::PopFont();
    if (name != s.draft.name) tip(s.draft.name.c_str());
    if (at < 0) return;
    // At the end of the same line and no taller than it: below, they would push the Play button down.
    const auto& e = p.catalogue.entries()[static_cast<std::size_t>(at)];
    const auto chosen = s.chosen.u8string();
    const bool favourite = e.favourite;
    auto* draw = ImGui::GetWindowDrawList();
    const auto control = [&](const char* id, float width, const char* help) {
        const bool pressed = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_NoNavOverride | ImGuiHoveredFlags_AllowWhenDisabled)) showTip(p.shelfRead ? help : lang::tr(unreadText));
        return pressed;
    };
    const auto over = [&] { return p.shelfRead && (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)); };
    const float faint = p.shelfRead ? 1.f : .4f;
    ImGui::BeginDisabled(!p.shelfRead);
    ImGui::SameLine(ImGui::GetContentRegionMax().x - words - gap - height, 0.f);
    if (control("favourite", height, favourite ? TR("One of your favourites. Click to take it out of them.") : TR("Makes this pack a favourite. Filters can show your favourites alone, or first."))) setFavourites({chosen}, !favourite);
    {
        const auto from = ImGui::GetItemRectMin();
        const ImVec2 middle{from.x + height * .5f, from.y + height * .5f};
        const bool lit = over();
        if (lit) draw->AddCircleFilled(middle, height * .5f, colour(skin::plum));
        skin::sparkle(draw, middle, height * .45f, colour(favourite ? gold : lit ? cream : quiet, faint * (favourite || lit ? 1.f : .55f)));
    }
    ImGui::SameLine(0.f, gap);
    if (control("tags", words, TR("Tags of your own to find this pack by, and its author's to hide."))) {
        p.tagsFor = {chosen};
        p.openTags = true;
    }
    {
        const auto from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
        draw->AddRectFilled(from, to, colour(over() ? skin::plum : skin::night, faint), height * .5f);
        draw->AddRect(from, to, colour(skin::lavender, .8f * faint), height * .5f, 0, 1.2f * s.scale);
        draw->AddText({from.x + 8.f * s.scale, from.y + (height - ImGui::GetTextLineHeight()) * .5f}, colour(cream, faint), TR("Tags..."));
    }
    ImGui::EndDisabled();
}

void packDetails() {
    auto& s = studio();
    auto& p = panel();
    level();
    const int at = indexOf(s.chosen);
    if (at < 0) return;
    const auto& e = p.catalogue.entries()[static_cast<std::size_t>(at)];
    std::string words;
    for (const auto& tag : e.words)
        if (!tag.hidden && (tag.from & (tags::author | tags::own))) words += (words.empty() ? "" : ", ") + tags::shownAs(tag.word);
    if (!words.empty()) ImGui::TextWrapped(TR("Tags: %s"), words.c_str());
}

void packHistory() {
    auto& s = studio();
    auto& p = panel();
    level();
    if (!p.shelfRead) {
        ImGui::TextWrapped("%s", lang::tr(unreadText));
        return;
    }
    shelfLine();
    const int at = indexOf(s.chosen);
    if (at < 0) return;
    const auto& e = p.catalogue.entries()[static_cast<std::size_t>(at)];
    const auto now = today();
    const auto added = catalogue::figure(e, SortBy::added, now), played = catalogue::figure(e, SortBy::played, now);
    if (!e.added && !e.played) return;
    // Translators: {added} and {played} are "just now", "3 days ago" and the like.
    const auto when = !e.played ? TRF("Added {added}. Not played yet.", {"added", added}) : !e.added ? TRF("Last played {played}.", {"played", played})
                                : TRF("Added {added}. Last played {played}.", {"added", added}, {"played", played});
    ImGui::TextColored(quiet, "%s", when.c_str());
    if (e.plays) tip(TRNF(e.plays, "Played once.", "Played {n} times.", {"n", e.plays}).c_str());
}

void libraryFrame() {
    auto& p = panel();
    level();
    castFrame();
    const auto& scene = studio().scene;
    // Once for a scene, when it first plays: not for one opened to look at with the slider, nor for each time round. Only
    // the player's own: what another mod plays is not what they chose.
    if (scene.open && scene.playing && scene.flags.byPlayer && p.counted != scene.serial) {
        p.counted = scene.serial;
        const auto key = !scene.packId.empty() ? scene.packId : studio().chosen.empty() ? std::string() : "folder:" + studio().chosen.filename().u8string();
        if (!key.empty()) p.played.push_back({key, today()});
    }
    if (p.came.empty() && p.played.empty()) return;
    std::vector<std::string> keys;
    for (const auto& c : p.came) keys.push_back(c.key);
    for (const auto& c : p.played) keys.push_back(c.key);
    if (noteWaiting()) p.catalogue.shelved(keys, shelfNow());
}

void libraryRead() { panel().stale = true; }

void librarySaved(const std::filesystem::path& folder) {
    auto& s = studio();
    auto& p = panel();
    const int at = indexOf(folder);
    if (p.stale || at < 0 || static_cast<std::size_t>(at) >= s.items.size() || p.catalogue.entries().size() != s.items.size() || s.items[static_cast<std::size_t>(at)].folder != folder) {
        p.stale = true;
        return;
    }
    p.catalogue.changed(static_cast<std::size_t>(at), sourceOf(s.items[static_cast<std::size_t>(at)]), shelfNow());
}

void libraryArrived(const library::Result& result, Arrival how) {
    if (result.folder.empty()) return;
    const auto& items = studio().items;
    const bool here = std::any_of(items.begin(), items.end(), [&](const library::Item& item) { return item.folder == result.folder; });
    if (here && how != Arrival::installed) return;  // it was the player's or not before, and still is
    auto from = how == Arrival::made ? cast::From::player : how == Arrival::installed ? cast::From::elsewhere : cast::From::unknown;
    // A copy of somebody else's pack is no more the player's than the pack was.
    if (how == Arrival::made)
        if (const auto* original = copiedFrom(result.pack)) from = packFrom(original->folder);
    // The day of one installed over another is the day the first came, which nobody noted: its folder still says.
    panel().came.push_back({packKey({result.folder, result.pack}), here ? 0 : today(), from});
    panel().stale = true;
}

void showInLibrary(const std::filesystem::path& folder) {
    auto& p = panel();
    readSettings();
    level();
    const int at = indexOf(folder);
    if (at < 0) return;
    const auto& e = p.catalogue.entries()[static_cast<std::size_t>(at)];
    auto terms = counting();
    terms.text.clear();
    const auto who = asksNear(terms) ? nearNow() : catalogue::Near{};
    if (!catalogue::matches(e, terms, &who)) {
        const auto text = p.filter.text;
        p.filter = {};
        p.filter.text = text;
        filterChanged();
    }
    catalogue::Filter typed;
    typed.text = p.filter.text;
    if (!catalogue::matches(e, typed)) {
        p.filter.text.clear();
        p.searchCleared = true;
        ++p.edits;
    }
    p.scrollTo = folder.u8string();
}

// ---- For the cast panel and the Studio -------------------------------------------------------------------

bool shelfReady() {
    static const std::string why = TR_MARK("Your Library.json (bin64\\FAPS) cannot be read just now, so nothing can be kept for a pack. Try again in a moment.");
    auto& s = studio();
    if (shelfIsRead()) {
        if (s.message == why) s.message.clear();
        return true;
    }
    s.say(why, true);
    return false;
}

bool shelfUnwritten() { return files.shelfFile && files.shelfFile().unsaved(); }

void shelfLine() {
    if (!shelfUnwritten()) return;
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(gold, TR("Not saved yet: Library.json cannot be written."));
    ImGui::PopTextWrapPos();
    tip(TR("Your favourites, tags, rules and saved casts are kept in bin64\\FAPS\\Library.json. Another program may have the file open, or it is read-only. "
           "They hold until you close the game, and saving is tried again until it works."));
}

std::string cutToFit(const std::string& text, float width) { return fitted(text, width); }

void keepOnScreen() {
    const auto at = ImGui::GetWindowPos();
    const float edge = 8.f, highest = (std::max)(edge, ImGui::GetIO().DisplaySize.y - edge - ImGui::GetWindowSize().y);
    if (at.y > highest) ImGui::SetWindowPos({at.x, highest});
}

shelf::Shelf* panelShelf() { return files.shelf && shelfIsRead() ? &files.shelf() : nullptr; }

void shelfChanged(const std::string& key) {
    if (!files.shelfFile) return;
    files.shelfFile().save();
    panel().catalogue.shelved(key, shelfNow());
}

int signedAlike(const std::vector<std::string>& folders) {
    level();
    const auto& entries = panel().catalogue.entries();
    const auto places = placesOf(folders);
    std::set<std::string> names;
    for (const auto at : places)
        if (auto name = tags::orderOf(entries[at].author); !name.empty()) names.insert(std::move(name));
    if (names.empty() || !shelfReady()) return 0;
    int out = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        // One noted by itself, as the player's or as somebody else's, stays what it is.
        cast::From from{};
        out += entries[i].from != cast::From::player && std::find(places.begin(), places.end(), i) == places.end() && names.count(tags::orderOf(entries[i].author)) &&
               !cast::noted(files.shelf(), entries[i].key, from);
    }
    return out;
}

void askMine(const std::vector<std::filesystem::path>& folders) {
    auto& p = panel();
    p.mineFor.clear();
    for (const auto& folder : folders) p.mineFor.push_back(folder.u8string());
    p.openMine = !folders.empty();
}

cast::From packFrom(const std::filesystem::path& folder) {
    level();
    const int at = indexOf(folder);
    return at < 0 ? cast::From::unknown : panel().catalogue.entries()[static_cast<std::size_t>(at)].from;
}

void sayMine(const std::vector<std::filesystem::path>& folders, bool mine) {
    auto& s = studio();
    auto& p = panel();
    if (folders.empty() || !shelfReady()) return;
    level();
    auto& shelf = files.shelf();
    s.save();  // the pack being edited, so that what is written below starts from it
    std::string failed;
    for (const auto& folder : folders) {
        const int at = indexOf(folder);
        if (at < 0) continue;
        auto& item = s.items[static_cast<std::size_t>(at)];
        const auto key = packKey(item);
        if (!mine) {
            cast::forgetFrom(shelf, key);
            // Theirs still by the name it is signed with: that they say otherwise is noted then.
            p.catalogue.shelved(key, shelf);
            if (p.catalogue.entries()[static_cast<std::size_t>(at)].from == cast::From::player) cast::noteFrom(shelf, key, cast::From::elsewhere);
            continue;
        }
        const auto before = cast::partsFor(cast::partsOf(item.pack), key, shelf, cast::From::player);
        if (std::none_of(before.begin(), before.end(), [](const cast::Part& part) { return part.changed; })) {
            cast::noteFrom(shelf, key, cast::From::player);
            continue;
        }
        // Their rules go into the pack, and off the shelf only once it is saved.
        const auto kept = shelf;
        auto pack = item.folder == s.chosen ? s.draft : item.pack;
        cast::noteFrom(shelf, key, cast::From::player);
        std::string why;
        for (std::size_t role = 0; role < before.size(); ++role)
            if (before[role].changed) cast::setRule(pack, key, shelf, cast::From::player, role, before[role].rule, why);
        bool saved = false;
        if (item.folder == s.chosen) {
            s.remember();
            s.draft = std::move(pack);
            s.changed();
            s.save();
            saved = !s.dirty;
        } else {
            pack.tidy();
            saved = savePack(item.folder, pack, why);
            if (saved) {
                item.pack = std::move(pack);
                s.unsaved.erase(item.folder);
            } else failed = why;
        }
        if (!saved) {
            shelf = kept;
            cast::noteFrom(shelf, key, cast::From::player);
        }
    }
    files.shelfFile().save();
    if (!failed.empty()) s.say(failed, true);
    p.stale = true;  // a name signed with may now tell of other packs too
}

const catalogue::Catalogue& libraryCatalogue() {
    level();
    return panel().catalogue;
}

}
