// F.A.P.S's keys (game/keys.h): which keys an action may have, and what Settings says with Num Lock off; reading them
// from Settings.ini and FAPS.ini; a key set in Settings kept in Settings.ini, and set back; two actions swapping a key; a
// key set by hand in FAPS.ini kept through updates; what reading settled kept too; and waiting for a key, numpad Enter
// told from Enter, keys held from another program left alone; the sixth action, Camera, on the numpad's '.', with a
// Settings.ini from before it existed and with that key already another action's; what that key steps through (the
// free camera, then each role's eyes, the player's own first), which role a choice means, what is kept for one, and
// when the key and the middle click do anything; the seventh, Exact, which has no key until the player gives it one and
// may lose it again. Then the emergency key: on at a fresh install, opening
// the window, retired by the window's own key or by Menu given a key and marked in Settings.ini, kept on while only
// another action's key is set, back on when Menu moves to a key nobody pressed, never on where keys were set already,
// switched off or moved in the files, turned on again, never read once retired, its hint and its words. Each case has
// a folder of its own, standing in for bin64.
// keys_tests.exe <folder>
#include "../core/lang.h"
#include "../game/camera.h"
#include "../game/keys.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace faps;
using keys::numpadEnter;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}

enum { menu, play, studio, next, scene, camera, exact };

struct Files {
    std::wstring own, shipped;  // FAPS\Settings.ini and FAPS.ini
};
std::filesystem::path root;

// A bin64 of its own, empty: no Settings.ini and no FAPS.ini.
Files fresh(const wchar_t* name) {
    const auto bin = root / name;
    std::error_code ignored;
    std::filesystem::remove_all(bin, ignored);
    std::filesystem::create_directories(bin, ignored);
    return {(bin / L"FAPS" / L"Settings.ini").wstring(), (bin / L"FAPS.ini").wstring()};
}
// FAPS.ini as F.A.P.S ships it.
void shipAsMade(const Files& f) {
    for (const auto& a : keys::actions) WritePrivateProfileStringW(L"Keys", a.key, std::to_wstring(a.made).c_str(), f.shipped.c_str());
}
void put(const std::wstring& file, const wchar_t* key, const wchar_t* value) {
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ignored);
    WritePrivateProfileStringW(L"Keys", key, value, file.c_str());
}
// What a file has for a key; "-" for nothing.
std::wstring get(const std::wstring& file, const wchar_t* key) {
    std::wstring value;
    return config::textIn(file, L"Keys", key, value) ? value : L"-";
}
bool noKeysSection(const std::wstring& file) {
    wchar_t text[64]{};
    return GetPrivateProfileSectionW(L"Keys", text, 64, file.c_str()) == 0;
}

void whichKeys() {
    const int taken[] = {'Q', 'E', 'Z', '1', '0', VK_F1, VK_F5, VK_F12, VK_F24, VK_NUMPAD0, VK_NUMPAD9, VK_MULTIPLY, VK_ADD, VK_SUBTRACT,
                         VK_DIVIDE, VK_DECIMAL, numpadEnter, VK_INSERT, VK_HOME, VK_END, VK_PRIOR, VK_NEXT, VK_SCROLL,
                         VK_OEM_1, VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD, VK_OEM_2, VK_OEM_3, VK_OEM_4, VK_OEM_7, VK_OEM_102};
    bool all = true;
    for (const int key : taken) all = all && keys::allowed(key);
    check(all, "letters, digits, F1 to F24, the numpad and numpad Enter, Insert to Page Down, Scroll Lock, punctuation are taken");
    const int refused[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2, VK_ESCAPE, VK_LWIN, VK_RWIN, VK_APPS, VK_MENU,
                           VK_LMENU, VK_RMENU, VK_SHIFT, VK_LSHIFT, VK_CONTROL, VK_RCONTROL, 'W', 'A', 'S', 'D', VK_SPACE, VK_RETURN,
                           VK_TAB, VK_LEFT, VK_UP, VK_DELETE, VK_CAPITAL, VK_NUMLOCK, VK_SNAPSHOT, VK_PAUSE, VK_CLEAR, VK_BACK,
                           VK_VOLUME_UP, 0, -5, 256, 300};
    bool none = true;
    for (const int key : refused) none = none && !keys::allowed(key) && keys::refusal(key) && *keys::refusal(key);
    check(none, "mouse buttons, Escape, the Windows keys, Alt, Shift, Ctrl, WASD, Space, Enter, Tab, arrows, Delete, the locks, "
                "Print Screen, Pause, Clear and what isn't a key are refused, each with a reason");
    check(keys::refusedNote(VK_PAUSE, false) ==
              "Pause can't be a F.A.P.S key: Windows lets go of it the moment it is pressed, too soon for F.A.P.S to see.",
          "Pause: refused, as Windows lets go of it at once and a frame's look never finds it down");
    check(keys::refusedNote('Q', false).empty() && keys::refusedNote(VK_INSERT, true).empty(), "nothing refused to say of a key that is taken");
    check(keys::name(numpadEnter) == "Num Enter" && keys::name(VK_MULTIPLY) == "Num *" && keys::name(VK_F5) == "F5" &&
              keys::name(VK_NUMPAD7) == "Num 7" && keys::name(VK_PRIOR) == "Page Up" && keys::name(VK_INSERT) == "Insert" &&
              keys::name(VK_CLEAR) == "Clear",
          "names: Num Enter, Num *, F5, Num 7, Page Up, Insert, Clear");
    const auto q = keys::name('Q');
    check(!q.empty() && q.rfind("key ", 0) != 0, "a letter is named as the keyboard has it");
}

// What is said of a key is kept in English and drawn in the player's language, the keys in it as well.
void inAnotherLanguage() {
    const auto one = [](const char* context, const char* english, const char* german) {
        return (*context ? "msgctxt \"" + std::string(context) + "\"\n" : std::string()) + "msgid \"" + english + "\"\nmsgstr \"" + german + "\"\n\n";
    };
    lang::setSources({{"de", "msgid \"\"\nmsgstr \"Language: de\\n\"\n\n" + one("key", "Up arrow", "Pfeil hoch") + one("", "it moves through F.A.P.S's windows", "sie geht durch die Fenster von F.A.P.S") +
                                 one("", "{key} can't be a F.A.P.S key: {why}.", "{key} kann keine Taste von F.A.P.S sein: {why}.") + one("", "Home", "Startseite") + one("key", "Home", "Pos1") +
                                 one("", "Num {key}", "Num-{key}") + one("", "No key", "Keine Taste")}});
    lang::use("de");
    const auto note = keys::refusedNote(VK_UP, false);
    check(note == "Up arrow can't be a F.A.P.S key: it moves through F.A.P.S's windows.", "in another language what is said is kept in English");
    check(lang::shown(note) == "Pfeil hoch kann keine Taste von F.A.P.S sein: sie geht durch die Fenster von F.A.P.S.", "and drawn in that, its key and its reason too");
    check(lang::shown(keys::name(VK_HOME)) == "Pos1" && lang::shown(keys::name(VK_MULTIPLY)) == "Num-*" && lang::shown(keys::name(VK_NUMPAD7)) == "Num-7" && lang::shown(keys::name(keys::none)) == "Keine Taste" &&
              lang::shown(keys::name(VK_F5)) == "F5" && lang::shown(keys::name(VK_END)) == "End",
          "the keys' names, one that is a word of its own elsewhere, and one without a translation");
    lang::use("en");
    lang::setSources({});
    check(lang::shown(note) == note, "and in English it is itself");
}

// With Num Lock off the numpad's digits send Insert, End, the arrows, Clear and so on. Settings then says so, and
// never that a numpad key can't be taken while the numpad can.
void numLock() {
    const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
    const int sent[] = {VK_INSERT, VK_END, VK_DOWN, VK_NEXT, VK_LEFT, VK_CLEAR, VK_RIGHT, VK_HOME, VK_UP, VK_PRIOR, VK_DELETE};
    bool all = true, noContradiction = true;
    for (const int key : sent) {
        all = all && keys::numpadWithoutNumLock(key);
        if (keys::allowed(key)) continue;
        noContradiction = noContradiction && !has(keys::refusedNote(key, true), "the numpad") &&
                          !has(keys::refusedNote(key, false), "the numpad,");
    }
    check(all && !keys::numpadWithoutNumLock(VK_NUMPAD0) && !keys::numpadWithoutNumLock('Q') && !keys::numpadWithoutNumLock(VK_MULTIPLY),
          "the eleven codes the numpad sends with Num Lock off are known, and no others");
    check(noContradiction, "a refused one never reads as 'F.A.P.S takes ... the numpad'");
    check(keys::refusedNote(VK_CLEAR, true) == "Num Lock is off, so numpad 5 is Clear, which can't be a F.A.P.S key. Turn Num Lock on and press it again.",
          "numpad 5 with Num Lock off: says Num Lock is off");
    check(has(keys::refusedNote(VK_CLEAR, false), "numpad 5 with Num Lock off"), "Clear with Num Lock read as on still says what it is");
    check(keys::refusedNote(VK_UP, true) ==
              "Num Lock is off, so numpad 8 is Up arrow, which can't be a F.A.P.S key: it moves through F.A.P.S's windows. Turn Num Lock on and "
              "press it again.",
          "numpad 8 with Num Lock off: Num Lock is off, and why the Up arrow isn't taken");
    check(keys::refusedNote(VK_UP, false) == "Up arrow can't be a F.A.P.S key: it moves through F.A.P.S's windows.",
          "the Up arrow with Num Lock on: no word of Num Lock");
    check(keys::refusedNote(VK_SPACE, true) == "Space can't be a F.A.P.S key: Space raises the free camera, and plays and pauses in the Studio.",
          "a key the numpad never sends: no word of Num Lock either way");
    check(keys::numLockNote(VK_INSERT, true) == " Num Lock is off, so numpad 0 is Insert too. For Num 0 itself, turn Num Lock on and set it again.",
          "Insert taken with Num Lock off: says numpad 0 is Insert too");
    check(keys::numLockNote(VK_INSERT, false).empty() && keys::numLockNote('Q', true).empty() && keys::numLockNote(VK_NUMPAD0, true).empty(),
          "nothing added with Num Lock on, or for a key the numpad doesn't send then");
}

void unset() {
    const auto f = fresh(L"unset");
    const auto r = keys::read(f.own, f.shipped);
    check(r.keys == keys::made() && r.notes.empty(), "no files: F.A.P.S's own keys, nothing to say");
    check(keys::migrate(f.own, f.shipped).empty() && !std::filesystem::exists(f.own), "and nothing kept, no Settings.ini made");
    shipAsMade(f);
    check(keys::read(f.own, f.shipped).keys == keys::made() && keys::migrate(f.own, f.shipped).empty() && !std::filesystem::exists(f.own),
          "FAPS.ini as shipped: the same");
}

void setAndBack() {
    auto f = fresh(L"set");
    int told = 0;
    static int* counter = nullptr;
    counter = &told;
    config::settingsWritten = [] { ++*counter; };
    keys::save(f.own, f.shipped, play, VK_F5);
    check(get(f.own, L"Play") == L"116" && keys::read(f.own, f.shipped).keys[play] == VK_F5, "a key set: in Settings.ini, read back");
    check(told == 1, "Settings.ini's watcher is told of the write");
    keys::save(f.own, f.shipped, play, VK_MULTIPLY);
    check(get(f.own, L"Play") == L"-" && noKeysSection(f.own), "set back with no FAPS.ini: out of Settings.ini, [Keys] and all");
    check(told == 2, "and told of that too");
    config::settingsWritten = nullptr;

    f = fresh(L"back-shipped");
    shipAsMade(f);
    keys::save(f.own, f.shipped, next, VK_F6);
    keys::save(f.own, f.shipped, next, VK_ADD);
    check(get(f.own, L"Next") == L"-" && keys::read(f.own, f.shipped).keys[next] == VK_ADD, "set back, FAPS.ini as shipped: out of Settings.ini");

    f = fresh(L"back-edited");
    shipAsMade(f);
    put(f.shipped, L"Play", L"117");  // F6, set by hand in FAPS.ini
    put(f.own, L"Play", L"116");      // F5, set in game since
    keys::save(f.own, f.shipped, play, VK_MULTIPLY);
    check(get(f.own, L"Play") == L"106" && keys::read(f.own, f.shipped).keys[play] == VK_MULTIPLY,
          "set back, FAPS.ini edited by hand: written, so FAPS.ini's F6 doesn't come back");
    shipAsMade(f);  // an update
    check(keys::read(f.own, f.shipped).keys[play] == VK_MULTIPLY, "still Num * after an update");
    keys::save(f.own, f.shipped, play, VK_MULTIPLY);
    check(get(f.own, L"Play") == L"-", "set back again with FAPS.ini as shipped: out of Settings.ini");

    f = fresh(L"back-broken");
    put(f.shipped, L"Play", L"abc");
    put(f.own, L"Play", L"116");
    keys::save(f.own, f.shipped, play, VK_MULTIPLY);
    check(get(f.own, L"Play") == L"-", "a FAPS.ini value that isn't a key counts as none");
}

void migration() {
    auto f = fresh(L"migrate");
    shipAsMade(f);
    put(f.shipped, L"Menu", L"118");    // F7, but Settings.ini has F8
    put(f.shipped, L"Play", L"117");    // F6: kept
    put(f.shipped, L"Studio", L"abc");  // not a key
    put(f.shipped, L"Scene", L"5");     // a mouse button
    put(f.own, L"Menu", L"119");
    const auto kept = keys::migrate(f.own, f.shipped);
    check(kept.size() == 1 && kept[0] == play && get(f.own, L"Play") == L"117", "only FAPS.ini's F6 for Play is copied");
    check(get(f.own, L"Menu") == L"119" && get(f.own, L"Studio") == L"-" && get(f.own, L"Next") == L"-" && get(f.own, L"Scene") == L"-",
          "Settings.ini's own Menu is kept; invalid, refused and F.A.P.S's own keys aren't copied");
    check(keys::migrate(f.own, f.shipped).empty(), "a second start copies nothing");
    const auto notes = keys::read(f.own, f.shipped).notes;
    check(notes.size() == 3 && notes[0].find("Menu=118") != std::string::npos && notes[0].find("isn't used") != std::string::npos,
          "the log says FAPS.ini's Menu isn't used, Settings.ini's is (and why Studio's and Scene's are left out)");
    shipAsMade(f);  // an update
    const auto after = keys::read(f.own, f.shipped).keys;
    check(after[play] == VK_F6 && after[menu] == VK_F8 && after[studio] == VK_SUBTRACT && after[scene] == VK_DIVIDE,
          "after an update: Play is still F6, Menu F8, the rest F.A.P.S's own");

    f = fresh(L"migrate-made");
    put(f.shipped, L"Play", L"117");
    put(f.own, L"Play", L"106");  // set back in game, FAPS.ini edited
    check(keys::migrate(f.own, f.shipped).empty() && get(f.own, L"Play") == L"106" && keys::read(f.own, f.shipped).keys[play] == VK_MULTIPLY,
          "never over Settings.ini, even where it has F.A.P.S's own key");

    f = fresh(L"migrate-broken");
    put(f.shipped, L"Play", L"117");
    put(f.own, L"Play", L"0");
    check(keys::migrate(f.own, f.shipped).empty() && get(f.own, L"Play") == L"0", "nor over a value in Settings.ini that isn't a key");

    f = fresh(L"migrate-taken");
    put(f.shipped, L"Play", L"117");
    put(f.own, L"Next", L"117");  // Next was given F6 in game
    const auto r = keys::read(f.own, f.shipped);
    check(keys::migrate(f.own, f.shipped).empty() && get(f.own, L"Play") == L"-", "a FAPS.ini key another action has in Settings.ini isn't copied");
    check(r.keys[next] == VK_F6 && r.keys[play] == VK_MULTIPLY && r.notes.size() == 1, "Next keeps F6, Play takes its own, and the log says so");
}

// A start as ui/menu.cpp's readKeys has it: FAPS.ini's hand edits copied, the keys read, what was settled kept.
keys::Set start(const Files& f, std::vector<std::string>* notes = nullptr) {
    keys::migrate(f.own, f.shipped);
    const auto r = keys::read(f.own, f.shipped);
    if (notes) *notes = r.notes;
    keys::keep(f.own, f.shipped, r.keys);
    return r.keys;
}
// A key set in Settings, as setKey does it.
void setInGame(const Files& f, keys::Set& set, std::size_t action, int key) {
    keys::choose(set, action, key);
    keys::keep(f.own, f.shipped, set);
}

// What reading settled at start is kept, so a later start, or an update, gives every action the key Settings showed.
void settled() {
    auto f = fresh(L"keep-clean");
    shipAsMade(f);
    check(keys::keep(f.own, f.shipped, keys::made()).empty() && !std::filesystem::exists(f.own),
          "nothing settled: nothing kept, no Settings.ini made");

    // Play put on Num / by hand in FAPS.ini, which Scene has as shipped: Play keeps it, Scene takes Num *.
    f = fresh(L"keep-duplicate");
    shipAsMade(f);
    put(f.shipped, L"Play", L"111");
    std::vector<std::string> notes;
    auto set = start(f, &notes);
    check(set[play] == VK_DIVIDE && set[scene] == VK_MULTIPLY && notes.size() == 1, "FAPS.ini's Play=Num /: Scene takes Num *, and the log says so");
    check(get(f.own, L"Play") == L"111" && get(f.own, L"Scene") == L"106", "both kept in Settings.ini");
    check(keys::keep(f.own, f.shipped, set).empty(), "a second keep has nothing to do");
    setInGame(f, set, menu, 'E');
    const auto shown = set;
    check(start(f, &notes) == shown && notes.empty(), "Menu set to E in game; the next start gives Scene Num * still, with nothing to say");
    shipAsMade(f);  // an update
    check(start(f) == shown, "and so does the start after an update");

    // Next given F6 in game, which FAPS.ini has for Play by hand: Play takes its own, kept so FAPS.ini's F6 can't come
    // back once Next moves on.
    f = fresh(L"keep-loser");
    shipAsMade(f);
    put(f.shipped, L"Play", L"117");
    put(f.own, L"Next", L"117");
    set = start(f);
    check(set[next] == VK_F6 && set[play] == VK_MULTIPLY && get(f.own, L"Play") == L"106", "Play's Num * is kept in Settings.ini");
    setInGame(f, set, next, VK_F9);
    check(start(f) == set && set[play] == VK_MULTIPLY, "Next moved to F9: Play is still Num * at the next start, not FAPS.ini's F6");

    // Two actions given one key by hand in Settings.ini: the second takes its own, and its line comes out.
    f = fresh(L"keep-own-duplicate");
    shipAsMade(f);
    put(f.own, L"Menu", L"117");
    put(f.own, L"Play", L"117");
    set = start(f);
    check(set[menu] == VK_F6 && set[play] == VK_MULTIPLY && get(f.own, L"Play") == L"-" && keys::read(f.own, f.shipped).notes.empty(),
          "Settings.ini's Menu and Play both F6: Play's own Num *, its line taken out, nothing to say next time");

    // A FAPS.ini key in use behind a Settings.ini value that can't be a key: written over it, so an update keeps it.
    f = fresh(L"keep-broken");
    shipAsMade(f);
    put(f.shipped, L"Play", L"117");
    put(f.own, L"Play", L"0");
    set = start(f);
    check(set[play] == VK_F6 && get(f.own, L"Play") == L"117", "Settings.ini's Play=0 left out, FAPS.ini's F6 used: F6 written over the 0");
    shipAsMade(f);  // an update
    check(start(f)[play] == VK_F6, "still F6 after an update");

    // A value that can't be a key, with F.A.P.S's own key in use: left as it is (the log says so each start).
    f = fresh(L"keep-broken-made");
    shipAsMade(f);
    put(f.own, L"Menu", L"13");
    check(start(f) == keys::made() && get(f.own, L"Menu") == L"13", "Settings.ini's Menu=13 (Enter) left out and left alone");
}

void invalid() {
    const auto f = fresh(L"invalid");
    put(f.own, L"Menu", L"27");     // Escape
    put(f.own, L"Play", L"abc");
    put(f.own, L"Studio", L"0");
    put(f.own, L"Next", L"300");
    put(f.own, L"Scene", L"13");    // the main Enter
    put(f.shipped, L"Play", L"91");  // a Windows key
    const auto r = keys::read(f.own, f.shipped);
    check(r.keys == keys::made(), "keys that can't be taken are left out: F.A.P.S's own instead");
    check(r.notes.size() == 6, "one note each for the log");
    check(r.refused == std::vector<std::pair<std::size_t, int>>{{menu, VK_ESCAPE}, {scene, VK_RETURN}},
          "for Settings to tell: the ones in Settings.ini that are keys, though not ones to take");
    check(keys::leftOutNote(next, VK_SPACE, VK_ADD) ==
              "Next was Space, which can't be a F.A.P.S key any more: Space raises the free camera, and plays and pauses in the Studio. It is Num + now. Click it to give it another.",
          "which action, which key, why not, and what it has now");
    put(f.own, L"Menu", L"269");
    put(f.shipped, L"Play", L"116");
    const auto again = keys::read(f.own, f.shipped);
    check(again.keys[menu] == numpadEnter && again.keys[play] == VK_F5, "269 is numpad Enter; a broken Settings.ini value falls back to FAPS.ini's");
    put(f.own, L"Menu", L"106");  // Play's own, by hand
    put(f.own, L"Play", nullptr);
    put(f.shipped, L"Play", nullptr);
    const auto both = keys::read(f.own, f.shipped);
    check(both.keys[menu] == VK_MULTIPLY && both.keys[play] == numpadEnter, "Menu set to Play's own key: Play takes the one left free");
}

void swaps() {
    auto set = keys::made();
    check(keys::choose(set, play, VK_SUBTRACT) == studio && set[play] == VK_SUBTRACT && set[studio] == VK_MULTIPLY, "Play takes Studio's key: they swap");
    check(keys::choose(set, play, VK_SUBTRACT) == -1 && set[play] == VK_SUBTRACT && set[studio] == VK_MULTIPLY, "the key it has: nothing changes");
    check(keys::choose(set, next, VK_F5) == -1 && set[next] == VK_F5, "a key no one has: no swap");
    const auto f = fresh(L"swap");
    shipAsMade(f);
    keys::save(f.own, f.shipped, play, set[play]);
    keys::save(f.own, f.shipped, studio, set[studio]);
    auto r = keys::read(f.own, f.shipped);
    check(r.keys[play] == VK_SUBTRACT && r.keys[studio] == VK_MULTIPLY && r.notes.empty(), "both kept in Settings.ini, read back swapped");
    check(keys::choose(set, play, VK_MULTIPLY) == studio && set[play] == VK_MULTIPLY && set[studio] == VK_SUBTRACT, "Play back to its own: Studio too");
    keys::save(f.own, f.shipped, play, set[play]);
    keys::save(f.own, f.shipped, studio, set[studio]);
    check(noKeysSection(f.own) && keys::read(f.own, f.shipped).keys == keys::made(), "and out of Settings.ini, [Keys] and all");
}

void waiting() {
    keys::Wait::Down down{};
    keys::Wait w;
    const auto step = [&](bool numpad, unsigned long long at) { return w.step(down, numpad, at); };
    using O = keys::Wait::Outcome;
    down[VK_F5] = true;
    w.begin(down);
    check(step(false, 0).outcome == O::none, "a key held as the wait begins doesn't count");
    down[VK_F5] = false;
    step(false, 16);
    down[VK_F5] = true;
    auto s = step(false, 32);
    check(s.outcome == O::taken && s.key == VK_F5, "pressed again, it is taken");

    down = {};
    w.begin(down);
    down[VK_LBUTTON] = down[VK_RBUTTON] = down[VK_MBUTTON] = true;
    check(step(false, 0).outcome == O::none, "clicks are the windows', never a key");
    down[VK_XBUTTON1] = true;
    s = step(false, 16);
    check(s.outcome == O::refused && s.key == VK_XBUTTON1, "a side mouse button is refused");
    down[VK_SPACE] = true;
    s = step(false, 32);
    check(s.outcome == O::refused && s.key == VK_SPACE, "Space is refused");
    down['Q'] = true;
    s = step(false, 48);
    check(s.outcome == O::taken && s.key == 'Q', "and the wait goes on: Q is taken");

    down = {};
    w.begin(down);
    down[VK_ESCAPE] = true;
    check(step(false, 0).outcome == O::cancelled, "Escape gives up");

    down = {};
    w.begin(down);
    down[VK_RETURN] = true;
    check(step(false, 0).outcome == O::none && step(false, 100).outcome == O::none, "Enter down: numpad or not, not told yet");
    s = step(true, 116);
    check(s.outcome == O::taken && s.key == numpadEnter, "its message says numpad Enter: taken");

    down = {};
    w.begin(down);
    down[VK_RETURN] = true;
    s = step(true, 0);
    check(s.outcome == O::taken && s.key == numpadEnter, "numpad Enter's key and message in one frame");

    down = {};
    w.begin(down);
    s = step(true, 0);
    check(s.outcome == O::taken && s.key == numpadEnter, "numpad Enter's message alone, the key too quick to see");

    down = {};
    w.begin(down);
    down[VK_RETURN] = true;
    step(false, 0);
    down[VK_RETURN] = false;
    s = step(false, 90);
    check(s.outcome == O::refused && s.key == VK_RETURN, "Enter let go with no numpad message: the main Enter, refused");

    down = {};
    w.begin(down);
    down[VK_RETURN] = true;
    step(false, 0);
    check(step(false, 200).outcome == O::none, "held a moment: still not told");
    s = step(false, 260);
    check(s.outcome == O::refused && s.key == VK_RETURN, "held past a quarter of a second: the main Enter");

    // Another program in front (ui/menu.cpp's pollKeyWait calls away instead of step then).
    down = {};
    w.begin(down);
    w.away();
    down['K'] = true;  // typed elsewhere, still held as the game comes back in front
    w.away();
    check(step(false, 0).outcome == O::none && step(false, 16).outcome == O::none, "a key held from another program isn't taken back in front");
    down['K'] = false;
    step(false, 32);
    down['K'] = true;
    s = step(false, 48);
    check(s.outcome == O::taken && s.key == 'K', "let go and pressed again in the game, it is");

    down = {};
    w.begin(down);
    down['K'] = true;
    w.away();  // pressed and let go elsewhere, between two looks
    down['K'] = false;
    check(step(false, 0).outcome == O::none, "a key let go elsewhere leaves nothing behind");

    down = {};
    w.begin(down);
    down[VK_RETURN] = true;
    step(false, 0);  // Enter down, not told yet, and the game loses the front
    w.away();
    down[VK_RETURN] = false;
    check(step(false, 300).outcome == O::none, "an Enter not told when the game lost the front isn't told after");

    down = {};
    w.begin(down);
    w.away();
    s = step(true, 0);
    check(s.outcome == O::taken && s.key == numpadEnter, "numpad Enter's message on the first look back in front is taken");

    // Should Pause ever read as down, it is refused, not taken.
    down = {};
    w.begin(down);
    down[VK_PAUSE] = true;
    s = step(false, 0);
    check(s.outcome == O::refused && s.key == VK_PAUSE, "Pause seen down: refused");
}

// ---- The emergency key ---------------------------------------------------------------------------------------------

using Emergency = keys::Emergency;
using State = keys::Emergency::State;
using Why = keys::Emergency::Why;
const wchar_t* const retiredMark = keys::emergencyMark;
bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// FAPS.ini as F.A.P.S ships it now: the six keys, and the emergency key's entry.
void shipWithEmergency(const Files& f) {
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"122");
}
// A start as ui/menu.cpp's readKeys has it, to its end: the keys settled, then the emergency key read and its mark kept.
Emergency startAll(const Files& f, keys::Set& set, std::vector<std::string>* notes = nullptr) {
    set = start(f);
    auto e = Emergency::read(f.own, f.shipped, notes);
    e.keep(f.own);
    return e;
}
// The emergency key pressed, as PollToggle reads it: only the key watched() gives is looked at.
Emergency::Press pressEmergency(Emergency& e, bool open, const keys::Set& set) { return e.press(false, e.watched(set) != 0, open, set); }

using Change = keys::Emergency::Change;
// What ui/menu.cpp does with the emergency key after Settings changed the keys: told, and its mark kept when it says so.
Change tell(const Files& f, Emergency& e, const keys::Set& was, const keys::Set& set, int pressedFor) {
    const auto change = e.keysChanged(was, set, pressedFor);
    if (change != Change::none) e.keep(f.own);
    return change;
}
// An action given the key the player pressed for it in Settings (setKey, from the wait for a key).
Change pressFor(const Files& f, keys::Set& set, Emergency& e, std::size_t action, int key) {
    const auto was = set;
    setInGame(f, set, action, key);
    return tell(f, e, was, set, static_cast<int>(action));
}
// F.A.P.S's own key put back for an action by a right-click: no key is pressed for that.
Change ownFor(const Files& f, keys::Set& set, Emergency& e, std::size_t action) {
    const auto was = set;
    setInGame(f, set, action, keys::actions[action].made);
    return tell(f, e, was, set, -1);
}
// Default keys: all six back to F.A.P.S's own, and no key pressed for that either.
Change defaults(const Files& f, keys::Set& set, Emergency& e) {
    const auto was = set;
    set = keys::made();
    keys::keep(f.own, f.shipped, set);
    return tell(f, e, was, set, -1);
}

// The sixth action: Camera, which steps from the free camera through each role's eyes. Its own key is the numpad's '.',
// which none of the other five has and which the emergency key is not; an install from before it existed gets it
// without anything written; where a player had already given that key to another action, theirs stays and Camera
// takes the first of F.A.P.S's own that is free; and it is set, kept and put back as the others are.
void cameraKey() {
    const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
    check(std::wstring(keys::actions[camera].key) == L"Camera" && std::string(keys::actions[camera].name) == "Camera", "the sixth action is Camera");
    const auto own = keys::made();
    bool apart = true, allAllowed = true;
    for (std::size_t i = 0; i < own.size(); ++i) {
        if (keys::mayHaveNone(i)) continue;
        allAllowed = allAllowed && keys::allowed(own[i]);
        for (std::size_t j = i + 1; j < own.size(); ++j) apart = apart && own[i] != own[j];
    }
    check(own[camera] == VK_DECIMAL && keys::name(own[camera]) == "Num ." && apart && allAllowed && own[camera] != keys::emergencyMade,
          "Camera's own key is Num ., a key F.A.P.S takes, no other action's own and not the emergency key");
    // With Num Lock off that key sends Delete, which no action may have: Settings says so of a press, and the key
    // simply does nothing until Num Lock is on.
    check(!keys::allowed(VK_DELETE) && std::string(keys::numpadWithoutNumLock(VK_DELETE)) == "." &&
              keys::refusedNote(VK_DELETE, true) ==
                  "Num Lock is off, so numpad . is Delete, which can't be a F.A.P.S key: the Studio removes what is chosen with it. Turn Num Lock on and "
                  "press it again.",
          "with Num Lock off Num . is Delete, which is refused, and Settings says why");

    // An install whose Settings.ini is from before Camera had a key: five keys set in game, nothing for Camera.
    auto f = fresh(L"camera-before");
    shipAsMade(f);
    put(f.own, L"Menu", L"116");
    put(f.own, L"Play", L"117");
    std::vector<std::string> notes;
    auto set = start(f, &notes);
    check(set[menu] == VK_F5 && set[play] == VK_F6 && set[camera] == VK_DECIMAL && notes.empty(), "a Settings.ini from before the Camera key: Camera is Num ., the rest as set");
    check(get(f.own, L"Camera") == L"-", "and nothing is written for it");

    // FAPS.ini from before it too (an update not yet through): still Num ., from nowhere but F.A.P.S's own.
    f = fresh(L"camera-old-shipped");
    for (std::size_t i = 0; i < camera; ++i) WritePrivateProfileStringW(L"Keys", keys::actions[i].key, std::to_wstring(keys::actions[i].made).c_str(), f.shipped.c_str());
    set = start(f, &notes);
    check(set == keys::made() && notes.empty() && !std::filesystem::exists(f.own), "a FAPS.ini without Camera: Num . all the same, and no Settings.ini made");

    // A player who had put Menu on Num . before Camera existed keeps it: Camera takes the first of F.A.P.S's own that
    // nobody has, which is the Num Enter Menu left, and that is kept so every later start reads the same.
    f = fresh(L"camera-taken");
    shipAsMade(f);
    put(f.own, L"Menu", L"110");
    set = start(f, &notes);
    check(set[menu] == VK_DECIMAL && set[camera] == numpadEnter && notes.size() == 1 &&
              notes[0] == "Camera and Menu both have Num .: Menu keeps it, Camera takes Num Enter.",
          "Num . already Menu's: Menu keeps it, Camera takes Num Enter, and the log says so");
    check(get(f.own, L"Menu") == L"110" && get(f.own, L"Camera") == std::to_wstring(numpadEnter), "both kept in Settings.ini");
    const auto shown = set;
    check(start(f, &notes) == shown && notes.empty(), "the next start reads the same, with nothing to say");
    shipAsMade(f);  // an update
    check(start(f) == shown, "and so does the start after an update");

    // Set in game, kept, and set back, as any other.
    f = fresh(L"camera-set");
    shipAsMade(f);
    set = start(f);
    setInGame(f, set, camera, VK_F7);
    check(set[camera] == VK_F7 && get(f.own, L"Camera") == L"118" && start(f) == set, "Camera set to F7 in game: kept in Settings.ini, and read back");
    setInGame(f, set, camera, VK_DIVIDE);
    check(set[camera] == VK_DIVIDE && set[scene] == VK_F7 && get(f.own, L"Scene") == L"118", "given Scene's key, the two swap");
    setInGame(f, set, scene, VK_DIVIDE);
    setInGame(f, set, camera, VK_DECIMAL);
    check(set == keys::made() && noKeysSection(f.own), "put back to Num ., nothing is left in Settings.ini");

    // The emergency key goes by Menu's key alone: Camera's key says nothing of Menu's, so it stays on, marked to stay
    // on at later starts; and given to Camera itself it is Camera's alone.
    f = fresh(L"camera-emergency");
    shipWithEmergency(f);
    auto e = startAll(f, set);
    check(e.state(set) == keys::Emergency::State::on, "(a fresh install: the emergency key is on)");
    check(pressFor(f, set, e, camera, VK_F7) == Change::kept && e.state(set) == keys::Emergency::State::on && get(f.own, keys::emergencyMark) == L"0",
          "Camera given a key: the emergency key stays on, and is marked to stay on");
    e = startAll(f, set);
    check(e.state(set) == keys::Emergency::State::on && set[camera] == VK_F7, "and it is on at the next start, Camera's key kept");
    pressFor(f, set, e, camera, VK_F11);
    bool urgent = false;
    check(e.state(set) == keys::Emergency::State::taken && e.watched(set) == 0 && e.status(set) == "Emergency key: none (F11 is Camera's key)" &&
              has(e.advice(set, urgent), "F11 is Camera's key now") && urgent,
          "F11 given to Camera: it is Camera's alone, Settings says so and warns");
    check(defaults(f, set, e) == Change::none && set == keys::made() && e.state(set) == keys::Emergency::State::on,
          "Default keys puts all six back, Camera's among them, and F11 opens F.A.P.S again");
}

// A fresh install: on, and it opens the window as often as it likes without retiring.
void emergencyFresh() {
    auto f = fresh(L"emergency-fresh");
    keys::Set set{};
    auto e = startAll(f, set);
    check(e.state(set) == State::on && e.key() == VK_F11 && e.watched(set) == VK_F11 && e.why() == Why::none, "no files at all: the emergency key is F11, and on");
    check(!std::filesystem::exists(f.own), "nothing to keep: no Settings.ini made");
    check(keys::allowed(keys::emergencyMade) && e.holder(keys::made()) == -1, "F11 is a key F.A.P.S takes, and none of the six actions' own");
    f = fresh(L"emergency-shipped");
    shipWithEmergency(f);
    e = startAll(f, set);
    check(e.state(set) == State::on && e.key() == VK_F11 && !std::filesystem::exists(f.own), "FAPS.ini as shipped: the same");
    check(!keys::setByPlayer(f.own, f.shipped), "FAPS.ini's own keys aren't the player's");

    auto p = pressEmergency(e, false, set);
    check(p.toggle && p.byEmergency && !p.retired, "pressed with the window closed: it opens, and Settings is to show its keys");
    check(e.state(set) == State::on, "opening with the emergency key doesn't retire it");
    p = pressEmergency(e, true, set);
    check(p.toggle && !p.byEmergency && !p.retired, "pressed with the window open: it goes away, as with the window's own key");
    for (int i = 0; i < 20; ++i) pressEmergency(e, i % 2 != 0, set);
    e.keep(f.own);
    check(e.state(set) == State::on && !std::filesystem::exists(f.own), "opened and put away ten times more: still on, nothing marked");
    check(Emergency::read(f.own, f.shipped).state(set) == State::on, "and on at the next start");
    p = e.press(false, false, false, set);
    check(!p.toggle && !p.byEmergency && !p.retired, "neither key pressed: nothing happens");
}

// The window opened with its own key: retired, and the mark is what Settings.ini keeps.
void emergencyOwnKey() {
    const auto f = fresh(L"emergency-own-key");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    pressEmergency(e, false, set);
    auto p = e.press(true, false, true, set);
    check(p.toggle && !p.retired && e.state(set) == State::on, "opened with the emergency key, put away with the window's own: still on");
    p = e.press(true, false, false, set);
    check(p.toggle && p.retired && !p.byEmergency, "opened with the window's own key: the window opens, and the emergency key retires");
    check(e.state(set) == State::retired && e.why() == Why::ownKey && e.watched(set) == 0, "retired: no key is watched");
    check(get(f.own, retiredMark) == L"-", "not in Settings.ini until it is kept");
    e.keep(f.own);
    check(get(f.own, retiredMark) == L"2", "kept: EmergencyRetired=2 under Settings.ini's [Keys]");
    check(get(f.own, L"Menu") == L"-" && start(f) == keys::made(), "and nothing else there: the keys are F.A.P.S's own still");
    p = e.press(true, false, false, set);
    check(p.toggle && !p.retired, "the window's own key again: it opens, and there is nothing new to keep");
    auto next = Emergency::read(f.own, f.shipped);
    check(next.state(set) == State::retired && next.why() == Why::ownKey, "the next start reads it retired, and why");
    check(has(next.told(set), "is retired (F.A.P.S was opened with its own key)"), "and FAPS.log is told so");
    shipWithEmergency(f);  // an update
    check(startAll(f, set).state(set) == State::retired, "still retired after an update");

    const auto g = fresh(L"emergency-both");
    e = startAll(g, set);
    p = e.press(true, true, false, set);
    check(p.toggle && p.retired && !p.byEmergency && e.state(set) == State::retired, "both keys in one frame: the window's own has it, once");
}

// Menu given a key in Settings, by the player pressing it: retired, and the mark is what Settings.ini keeps.
void emergencyMenuSet() {
    auto f = fresh(L"emergency-menu-set");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    pressEmergency(e, false, set);
    check(pressFor(f, set, e, menu, VK_F5) == Change::retired && e.state(set) == State::retired && e.why() == Why::menuSet && e.watched(set) == 0,
          "Menu given a key the player pressed for it: retired, and no key is watched");
    check(get(f.own, retiredMark) == L"1" && get(f.own, L"Menu") == L"116", "kept: EmergencyRetired=1, beside the key");
    check(!pressEmergency(e, true, set).toggle && e.press(true, false, false, set).toggle, "F11 moves nothing now, and Menu's key opens the window");
    check(pressFor(f, set, e, next, VK_F6) == Change::none && pressFor(f, set, e, menu, VK_F7) == Change::none && e.state(set) == State::retired,
          "more keys set, Menu's among them: retired, and nothing new to keep");
    e = startAll(f, set);
    check(e.state(set) == State::retired && e.why() == Why::menuSet && set[menu] == VK_F7 && set[next] == VK_F6, "the next start reads it retired, and the keys set");
    check(has(e.told(set), "is retired (Menu was given a key)"), "and FAPS.log says why");

    // The key Menu has already, pressed for it: no key changed, but F.A.P.S saw the player press Menu's key.
    f = fresh(L"emergency-menu-same");
    e = startAll(f, set);
    check(pressFor(f, set, e, menu, numpadEnter) == Change::retired && set == keys::made() && e.state(set) == State::retired,
          "numpad Enter pressed for Menu, which has it: the player has Menu's key, so retired");
    check(get(f.own, retiredMark) == L"1" && get(f.own, L"Menu") == L"-", "kept, with no key of the player's in Settings.ini");

    // Menu given another action's key: the two swap, and Menu has the key that was pressed.
    f = fresh(L"emergency-menu-swap");
    e = startAll(f, set);
    check(pressFor(f, set, e, menu, VK_MULTIPLY) == Change::retired && set[play] == numpadEnter && e.state(set) == State::retired,
          "Num * pressed for Menu, Play taking numpad Enter: retired");
}

// Another action's key set first, with Menu still on a key the keyboard may not have: the emergency key stays on, at
// later starts too. Retiring here locked the player out for good (F11 dead, Menu on numpad Enter, no hint).
void emergencyOtherKeyFirst() {
    auto f = fresh(L"emergency-other-first");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    check(pressEmergency(e, false, set).byEmergency, "the window opened with the emergency key");
    check(pressFor(f, set, e, next, VK_F6) == Change::kept && e.state(set) == State::on && e.watched(set) == VK_F11 && set[menu] == numpadEnter,
          "Next given a key first, Menu still on numpad Enter: the emergency key stays on");
    check(get(f.own, retiredMark) == L"0" && get(f.own, L"Next") == L"117", "kept: EmergencyRetired=0 beside the key, so the next start doesn't take it for retired");
    check(has(e.told(set), "is on still (a key was set, but not Menu's)"), "FAPS.log says it is on still, and why");
    bool urgent = true;
    check(has(e.advice(set, urgent), "Click Menu's key below") && !urgent, "Settings goes on saying what to do");
    auto p = pressEmergency(e, true, set);
    check(p.toggle && !p.byEmergency, "the window put away with it");
    p = pressEmergency(e, false, set);
    check(p.toggle && p.byEmergency, "and opened with it again: nobody is locked out");
    check(pressFor(f, set, e, play, VK_F5) == Change::none && pressFor(f, set, e, scene, VK_F9) == Change::none && e.state(set) == State::on,
          "more keys set, none of them Menu's: on, and nothing new to keep");
    e = startAll(f, set);
    check(e.state(set) == State::on && set[next] == VK_F6 && set[menu] == numpadEnter, "the next start: on, though Settings.ini has keys");
    check(e.hint(set) == "Num Enter opens F.A.P.S. No such key on your keyboard? F11 opens it too.", "with its hint");
    check(has(e.told(set), "is on (Settings.ini's EmergencyRetired=0 keeps it on)"), "and FAPS.log says what keeps it on");
    check(pressEmergency(e, false, set).byEmergency, "F11 opens the window");
    shipWithEmergency(f);  // an update
    check(startAll(f, set).state(set) == State::on, "on after an update too");
    check(pressFor(f, set, e, menu, VK_F7) == Change::retired && get(f.own, retiredMark) == L"1", "Menu given a key at last: retired, EmergencyRetired=1");
    check(startAll(f, set).state(set) == State::retired, "and retired at the next start");

    // The window opened with Menu's key after another action's key was set: retired by that.
    f = fresh(L"emergency-other-then-own");
    e = startAll(f, set);
    pressFor(f, set, e, play, VK_F5);
    p = e.press(true, false, false, set);
    e.keep(f.own);
    check(p.retired && e.why() == Why::ownKey && get(f.own, retiredMark) == L"2", "Play's key set, then the window opened with numpad Enter: retired, EmergencyRetired=2");

    // Two other actions swapping keys leave Menu's as it was.
    f = fresh(L"emergency-other-swap");
    e = startAll(f, set);
    check(pressFor(f, set, e, play, VK_SUBTRACT) == Change::kept && set[studio] == VK_MULTIPLY && e.state(set) == State::on,
          "Play and Studio swapping keys: on");

    f = fresh(L"emergency-same");
    e = startAll(f, set);
    check(pressFor(f, set, e, play, VK_MULTIPLY) == Change::none && e.state(set) == State::on && !std::filesystem::exists(f.own),
          "an action given the key it has: nothing changed, nothing marked");
}

// Menu moved to a key nobody pressed for it: a retired emergency key is back on, so there is still a key that opens
// the window on a keyboard without that one.
void emergencyMenuMoved() {
    auto f = fresh(L"emergency-default");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    pressEmergency(e, false, set);
    pressFor(f, set, e, menu, VK_F5);
    pressFor(f, set, e, play, VK_F6);
    check(e.state(set) == State::retired && e.backNote(set).empty(), "Menu on F5 by a press: retired");
    check(defaults(f, set, e) == Change::back && set == keys::made() && e.state(set) == State::on && e.watched(set) == VK_F11 && e.why() == Why::none,
          "Default keys puts Menu back on numpad Enter, which nobody pressed: the emergency key is on again");
    check(get(f.own, retiredMark) == L"0" && get(f.own, L"Menu") == L"-" && get(f.own, L"Play") == L"-", "kept: EmergencyRetired=0, and no key left in Settings.ini");
    check(e.backNote(set) == " F11 opens F.A.P.S again.", "Settings says so");
    check(has(e.told(set), "is on again (Menu's key was changed without being pressed)"), "and FAPS.log, with why");
    pressEmergency(e, true, set);
    auto p = pressEmergency(e, false, set);
    check(p.toggle && p.byEmergency, "the window put away, then opened with F11: nobody is locked out");
    e = startAll(f, set);
    check(e.state(set) == State::on && !e.hint(set).empty() && set == keys::made(), "on at the next start, with its hint");
    p = e.press(true, false, false, set);
    check(p.retired && e.state(set) == State::retired, "and retired again once the window is opened with numpad Enter");

    // F.A.P.S's own key put back by a right-click: another action's changes nothing, Menu's brings it back.
    f = fresh(L"emergency-own-back");
    e = startAll(f, set);
    pressFor(f, set, e, menu, VK_F5);
    pressFor(f, set, e, play, VK_F6);
    check(ownFor(f, set, e, play) == Change::none && e.state(set) == State::retired && get(f.own, retiredMark) == L"1",
          "Play's own key put back while retired: Menu's is as it was, so retired still");
    check(ownFor(f, set, e, menu) == Change::back && set == keys::made() && e.state(set) == State::on && get(f.own, retiredMark) == L"0",
          "Menu's own key put back by a right-click: on again");
    check(ownFor(f, set, e, menu) == Change::none && e.state(set) == State::on, "and once more, with nothing to change: on, nothing new to keep");

    // Menu's key pressed for another action: the two swap, and Menu is left with a key nobody pressed for it.
    f = fresh(L"emergency-swap-away");
    e = startAll(f, set);
    pressFor(f, set, e, menu, VK_F5);
    check(pressFor(f, set, e, play, VK_F5) == Change::back && set[menu] == VK_MULTIPLY && set[play] == VK_F5 && e.state(set) == State::on,
          "F5, Menu's key, pressed for Play, Menu taking Num *: on again");
    check(e.backNote(set) == " F11 opens F.A.P.S again.", "and Settings says so");
    p = e.press(true, false, false, set);
    check(p.retired, "the window opened with Num *: the player has it, so retired");

    // Default keys with Menu on its own key throughout: nothing of Menu's moved, so nothing comes back.
    f = fresh(L"emergency-default-same-menu");
    e = startAll(f, set);
    e.press(true, false, false, set);
    e.keep(f.own);
    pressFor(f, set, e, play, VK_F5);
    check(defaults(f, set, e) == Change::none && e.state(set) == State::retired && get(f.own, retiredMark) == L"2",
          "retired by numpad Enter, then Default keys with Menu on numpad Enter all along: retired still");

    // On, and Menu moved without a press: on, and kept so.
    f = fresh(L"emergency-on-default");
    e = startAll(f, set);
    pressFor(f, set, e, play, VK_F5);
    check(defaults(f, set, e) == Change::none && e.state(set) == State::on && get(f.own, retiredMark) == L"0", "on, a key set and Default keys after: on");
    f = fresh(L"emergency-on-swap");
    e = startAll(f, set);
    check(pressFor(f, set, e, play, numpadEnter) == Change::kept && set[menu] == VK_MULTIPLY && e.state(set) == State::on && get(f.own, retiredMark) == L"0",
          "on, and numpad Enter pressed for Play, Menu taking Num *: on, and kept on for the next start");
    check(startAll(f, set).state(set) == State::on && set[menu] == VK_MULTIPLY, "where it is on, though both keys are in Settings.ini");
}

// Where the player set a key before, it is never on.
void emergencySetBefore() {
    auto f = fresh(L"emergency-had-key");
    shipWithEmergency(f);
    put(f.own, L"Play", L"116");  // set in game, by a version before the emergency key
    keys::Set set{};
    auto e = startAll(f, set);
    check(e.state(set) == State::retired && e.why() == Why::setBefore && e.watched(set) == 0, "a key in Settings.ini already: never on");
    check(get(f.own, retiredMark) == L"3", "and marked at that first start: EmergencyRetired=3");
    const auto p = pressEmergency(e, false, set);
    check(!p.toggle && !p.byEmergency, "its key opens nothing");
    put(f.own, L"Play", nullptr);  // taken out by hand since
    check(startAll(f, set).state(set) == State::retired && set == keys::made(), "the key taken out of Settings.ini by hand: retired stays retired");

    // A key set by hand in FAPS.ini, from before keys were set in game.
    f = fresh(L"emergency-carried");
    shipWithEmergency(f);
    put(f.shipped, L"Play", L"117");
    check(keys::setByPlayer(f.own, f.shipped), "a FAPS.ini key that isn't F.A.P.S's own is the player's, before it is copied");
    e = startAll(f, set);
    check(e.state(set) == State::retired && e.why() == Why::setBefore && set[play] == VK_F6, "carried over from FAPS.ini: never on");
    check(get(f.own, L"Play") == L"117" && get(f.own, retiredMark) == L"3", "Settings.ini has the key and the mark");
    shipWithEmergency(f);  // an update puts FAPS.ini back
    check(startAll(f, set).state(set) == State::retired && set[play] == VK_F6, "after an update: retired still, Play F6 still");

    // A hand edit that didn't work is no key of the player's: this is whom the emergency key is for.
    f = fresh(L"emergency-bad-edit");
    shipWithEmergency(f);
    put(f.shipped, L"Menu", L"F5");  // a name, not a code
    put(f.own, L"Menu", L"13");      // the main Enter, which F.A.P.S doesn't take
    put(f.own, L"Play", L"0");
    e = startAll(f, set);
    check(!keys::setByPlayer(f.own, f.shipped) && e.state(set) == State::on && set == keys::made(), "keys that couldn't be taken don't count: on");
    check(get(f.own, retiredMark) == L"-", "and nothing is marked");
}

// Switched off, or moved to another key, in the files.
void emergencyInFiles() {
    auto f = fresh(L"emergency-off");
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"0");
    keys::Set set{};
    std::vector<std::string> notes;
    auto e = startAll(f, set, &notes);
    check(e.state(set) == State::off && e.key() == 0 && e.watched(set) == 0 && notes.empty(), "Emergency=0 in FAPS.ini: no emergency key");
    check(!pressEmergency(e, false, set).toggle && !e.press(false, true, false, set).toggle, "nothing opens the window but its own key");
    check(e.hint(set).empty() && e.status(set) == "Emergency key: none (off in FAPS.ini)" &&
              e.told(set) == "No emergency key: Emergency is empty or 0 in FAPS.ini's [Keys].",
          "no hint; Settings and FAPS.log say it is off in FAPS.ini");
    check(!e.turnOn(set) && e.state(set) == State::off, "Settings can't turn on what the files switch off");
    check(pressFor(f, set, e, play, VK_F5) == Change::kept && e.state(set) == State::off, "another action's key set while it is off: marked to stay on, and off still");
    check(pressFor(f, set, e, menu, VK_F6) == Change::retired && e.state(set) == State::off, "Menu's key set while it is off is marked all the same");
    shipWithEmergency(f);  // a later FAPS.ini has the key again
    check(get(f.own, retiredMark) == L"1" && startAll(f, set).state(set) == State::retired, "so a FAPS.ini with the key back finds it retired");

    f = fresh(L"emergency-empty");
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"");
    e = startAll(f, set);
    check(e.state(set) == State::off, "Emergency= with nothing after it: no emergency key either");

    f = fresh(L"emergency-moved");
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"119");
    e = startAll(f, set, &notes);
    check(e.state(set) == State::on && e.key() == VK_F8 && e.watched(set) == VK_F8 && notes.empty(), "Emergency=119: F8 is the emergency key");
    check(e.hint(set) == "Num Enter opens F.A.P.S. No such key on your keyboard? F8 opens it too.", "and the hint names it");
    put(f.own, keys::emergencyEntry, L"0");
    e = startAll(f, set);
    check(e.state(set) == State::off && e.status(set) == "Emergency key: none (off in Settings.ini)", "Settings.ini's entry wins: off there, off");
    put(f.own, keys::emergencyEntry, L"120");
    put(f.shipped, keys::emergencyEntry, L"0");
    e = startAll(f, set);
    check(e.state(set) == State::on && e.key() == VK_F9, "and a key there wins over FAPS.ini's 0");
    check(!keys::setByPlayer(f.own, f.shipped) && get(f.own, retiredMark) == L"-", "the emergency key's own entry isn't a key the player set");

    f = fresh(L"emergency-refused");
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"27");  // Escape
    notes.clear();
    e = startAll(f, set, &notes);
    check(e.state(set) == State::on && e.key() == VK_F11 && notes.size() == 1 &&
              notes[0] == "FAPS.ini's [Keys] Emergency=27 (Esc) is left out: Escape closes F.A.P.S's windows and stops a scene.",
          "a key F.A.P.S doesn't take is left out, with a note: F11 as made");
    put(f.shipped, keys::emergencyEntry, L"off");
    notes.clear();
    e = startAll(f, set, &notes);
    check(e.state(set) == State::on && e.key() == VK_F11 && notes.size() == 1 && has(notes[0], "Emergency=off is left out: it isn't a key code"),
          "a word isn't a key code, nor a way to switch it off: left out, F11 as made");
    put(f.own, keys::emergencyEntry, L"abc");
    put(f.shipped, keys::emergencyEntry, L"119");
    notes.clear();
    e = startAll(f, set, &notes);
    check(e.key() == VK_F8 && notes.size() == 1 && has(notes[0], "Settings.ini's [Keys] Emergency=abc"), "Settings.ini's left out: FAPS.ini's stands in");

    // Put on a key one of the actions has: one press mustn't do two things, so the action keeps it.
    f = fresh(L"emergency-clash");
    shipAsMade(f);
    put(f.shipped, keys::emergencyEntry, L"106");
    e = startAll(f, set);
    check(e.state(set) == State::taken && e.watched(set) == 0 && e.holder(set) == play && !pressEmergency(e, false, set).toggle,
          "Emergency=106, Play's own key: Play has it, and there is no emergency key");
    check(e.status(set) == "Emergency key: none (Num * is Play's key)" && e.told(set) == "No emergency key: Num * is Play's key." && e.hint(set).empty(),
          "Settings and FAPS.log say whose key it is; no hint");
}

// Settings turns it on again: on through later starts, whatever keys are set, until it retires by the same rules.
void emergencyOnAgain() {
    const auto f = fresh(L"emergency-again");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    pressFor(f, set, e, menu, VK_F5);
    check(e.state(set) == State::retired && get(f.own, retiredMark) == L"1", "retired by Menu's key set in Settings");
    check(e.turnOn(set) && e.state(set) == State::on && e.watched(set) == VK_F11 && e.why() == Why::none, "turned on again in Settings: on");
    check(!e.turnOn(set), "turning on what is on changes nothing");
    e.keep(f.own);
    check(get(f.own, retiredMark) == L"0", "kept: EmergencyRetired=0");
    check(has(e.told(set), "is on again (turned on by the player)"), "and FAPS.log is told so");
    e = startAll(f, set);
    check(e.state(set) == State::on && set[menu] == VK_F5 && get(f.own, retiredMark) == L"0", "the next start: on, though Menu has a key of the player's");
    check(has(e.told(set), "is on (Settings.ini's EmergencyRetired=0 keeps it on)"), "and FAPS.log says what keeps it on");
    auto p = e.press(true, false, true, set);
    check(!p.retired && e.state(set) == State::on, "the windows put away with their own key: still on");
    p = pressEmergency(e, false, set);
    check(p.toggle && p.byEmergency, "and it opens the window again");
    check(pressFor(f, set, e, play, VK_F6) == Change::none && e.state(set) == State::on, "another action's key set: still on");
    p = e.press(true, false, false, set);
    check(p.retired && e.state(set) == State::retired && e.why() == Why::ownKey, "the window opened with its own key: retired again");
    e.keep(f.own);
    check(get(f.own, retiredMark) == L"2" && startAll(f, set).state(set) == State::retired, "and kept so");
    e = startAll(f, set);
    e.turnOn(set);
    check(pressFor(f, set, e, menu, VK_F7) == Change::retired && e.state(set) == State::retired && e.why() == Why::menuSet,
          "turned on once more, then Menu given a key: retired again");

    // A mark in words of someone's own retires it too, and is left as written.
    const auto g = fresh(L"emergency-marked");
    put(g.own, retiredMark, L"yes");
    e = startAll(g, set);
    check(e.state(set) == State::retired && e.why() == Why::marked && get(g.own, retiredMark) == L"yes", "EmergencyRetired=yes by hand: retired, the mark left alone");
    check(e.turnOn(set) && e.state(set) == State::on, "and Settings turns that on again as well");
    e.keep(g.own);
    check(get(g.own, retiredMark) == L"0", "kept");
}

// The emergency key itself given to one of the six actions.
void emergencyOnAnAction() {
    // To Menu: F11 is Menu's key from then on, and the emergency key is done.
    auto f = fresh(L"emergency-itself");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    check(pressFor(f, set, e, menu, VK_F11) == Change::retired && e.state(set) == State::retired && e.watched(set) == 0,
          "Menu given F11 while the emergency key is on: Menu's key by a press, so it retires");
    check(!pressEmergency(e, false, set).toggle && e.press(true, false, false, set).toggle, "F11 opens the window as Menu's key, once, and as nothing else");
    check(e.holder(set) == menu && !e.turnOn(set) && e.state(set) == State::retired, "it can't be turned on again while Menu has its key");
    check(e.status(set) == "Emergency key: F11, retired", "Settings says it is retired");
    check(pressFor(f, set, e, menu, VK_F5) == Change::none && e.holder(set) == -1 && e.turnOn(set) && e.state(set) == State::on, "Menu moved to F5: now it can be");

    // To another action, with Menu still on numpad Enter: the action's alone, and Settings warns before the window closes.
    f = fresh(L"emergency-itself-other");
    shipWithEmergency(f);
    e = startAll(f, set);
    pressEmergency(e, false, set);
    check(pressFor(f, set, e, play, VK_F11) == Change::kept && e.state(set) == State::taken && e.watched(set) == 0 && !pressEmergency(e, true, set).toggle,
          "Play given F11 while the emergency key is on: Play's alone, and it moves the window no more");
    bool urgent = false;
    check(e.advice(set, urgent) == "F11 is Play's key now, so it no longer opens F.A.P.S. Menu's key is Num Enter: if your keyboard doesn't have it, give "
                                   "Menu a key before you close this window." &&
              urgent,
          "Settings warns: Menu is still on a key the keyboard may not have");
    check(e.status(set) == "Emergency key: none (F11 is Play's key)" && e.hint(set).empty() && get(f.own, retiredMark) == L"0", "its line says whose key it is; no hint");
    check(pressFor(f, set, e, play, VK_F5) == Change::none && e.state(set) == State::on && has(e.advice(set, urgent), "Click Menu's key below") && !urgent,
          "Play moved off F11: the emergency key again, and on");
    pressFor(f, set, e, play, VK_F11);
    check(pressFor(f, set, e, menu, VK_F6) == Change::retired && e.advice(set, urgent).empty() && !urgent, "or Menu given a key with F11 on Play: retired, nothing to warn of");

    // Play has F11, and numpad Enter is pressed for Play: the two swap, and F11 is Menu's key without a press for it.
    f = fresh(L"emergency-itself-swapped");
    e = startAll(f, set);
    pressFor(f, set, e, play, VK_F11);
    pressFor(f, set, e, play, numpadEnter);
    check(set[menu] == VK_F11 && e.state(set) == State::taken && e.watched(set) == 0 && e.advice(set, urgent).empty() && !urgent,
          "F11 Menu's own by a swap: Menu's alone, and no warning, as F11 opens the window still");
    const auto p = e.press(true, false, false, set);
    check(p.toggle && p.retired && e.state(set) == State::retired, "opened with it as Menu's key: retired");

    // Turned on again, and an action put on its key by hand since: the action keeps the key.
    f = fresh(L"emergency-itself-by-hand");
    shipWithEmergency(f);
    put(f.own, retiredMark, L"0");
    put(f.own, L"Play", L"122");
    e = startAll(f, set);
    check(set[play] == VK_F11 && e.state(set) == State::taken && e.watched(set) == 0 && e.hint(set).empty(), "on again, but Play has F11: Play's alone, no hint");
    check(e.told(set) == "No emergency key: F11 is Play's key.", "and FAPS.log says whose it is");
    check(pressFor(f, set, e, play, VK_F5) == Change::none && e.state(set) == State::on && e.watched(set) == VK_F11, "Play moved off it in Settings: the emergency key again, and on");
}

// What it says: the hint only while it is on, Settings' line, FAPS.log's, and the words above the keys.
void emergencyWords() {
    const auto f = fresh(L"emergency-words");
    shipWithEmergency(f);
    keys::Set set{};
    auto e = startAll(f, set);
    check(e.hint(set) == "Num Enter opens F.A.P.S. No such key on your keyboard? F11 opens it too.", "the hint while it is on: both keys by name");
    check(e.status(set) == "Emergency key: F11, on", "Settings' line while it is on");
    check(e.told(set) == "The emergency key, F11, is on: it opens F.A.P.S until Menu is given a key or F.A.P.S is opened with Num Enter.",
          "FAPS.log's line while it is on");
    bool urgent = true;
    check(e.advice(set, urgent) ==
                  "You opened F.A.P.S with F11, its emergency key. Click Menu's key below, then press a key your keyboard has. F11 stops opening "
                  "F.A.P.S once you give Menu a key here, or open F.A.P.S with Menu's key." &&
              !urgent,
          "opened with it: what to do, and when it stops");
    check(e.backNote(set) == " F11 opens F.A.P.S again.", "what Settings adds to its note when a change of keys brings it back on");

    pressFor(f, set, e, menu, VK_F5);
    check(e.hint(set).empty() && e.backNote(set).empty(), "retired: no hint, and nothing said of it being back");
    check(e.status(set) == "Emergency key: F11, retired", "Settings' line once retired");
    check(e.told(set) == "The emergency key, F11, is retired (Menu was given a key): F.A.P.S doesn't read it, so another mod can have it.",
          "FAPS.log's line once retired");
    urgent = true;
    check(e.advice(set, urgent).empty() && !urgent, "Menu has a key the player pressed: nothing more to say above the keys");

    const auto g = fresh(L"emergency-words-before");
    put(g.own, L"Scene", L"120");
    e = startAll(g, set);
    check(e.told(set) == "The emergency key, F11, is retired (keys were set already): F.A.P.S doesn't read it, so another mod can have it." &&
              e.hint(set).empty(),
          "keys set before: FAPS.log says why it is retired, and there is no hint");
}
}

// What the Camera key steps through, and what the Play window's View list chooses between (keys::viewOrder, nextView,
// viewedRole, chosenFor): the free camera, then first person through each role with someone in it, the player's own
// first, then the free camera again; the player's own role kept as "my own", not by its number; and when the key and
// the middle click do anything at all.
void cameraViews() {
    using Roles = std::vector<keys::ViewRole>;
    using Order = std::vector<int>;
    // The key pressed `presses` times from the free camera: the views it goes to (a role from 0; -1 the free camera).
    const auto round = [](const Roles& roles, int presses, bool firstPerson = false, int chosen = 0) {
        Order went;
        for (int i = 0; i < presses; ++i) {
            const int to = keys::nextView(roles, firstPerson, chosen);
            went.push_back(to);
            firstPerson = to >= 0;
            if (firstPerson) chosen = keys::chosenFor(roles, to);
        }
        return went;
    };
    // Three roles, the player in the middle one.
    const Roles trio{{"Lead", true, false}, {"Partner", true, true}, {"Third", true, false}};
    check(keys::viewOrder(trio) == Order{1, 0, 2}, "the Camera key's order: the player's own role first, then the others as the pack lists them");
    check(round(trio, 5) == Order{1, 0, 2, -1, 1}, "pressed five times: own eyes, each other role's, the free camera, own eyes again");
    check(keys::chosenFor(trio, 1) == 0 && keys::chosenFor(trio, 0) == 1 && keys::chosenFor(trio, 2) == 3 && keys::chosenFor(trio, 7) == 0 &&
              keys::chosenFor(trio, -1) == 0,
          "what is kept: the player's own role as 0, another by its number from 1");
    check(keys::viewedRole(trio, 0) == 1 && keys::viewedRole(trio, 1) == 0 && keys::viewedRole(trio, 3) == 2, "0 means the role the player is cast in, N the scene's role N");
    check(keys::viewedRole(trio, 4) == 1 && keys::viewedRole(trio, 16) == 1 && keys::viewedRole(trio, -3) == 1,
          "a role the scene does not have falls back to the player's own");
    // Kept as 0, the player's own role is their own in the next pack too, wherever they are cast in it.
    const Roles nextPack{{"Dancer", true, false}, {"Singer", true, false}, {"Watcher", true, true}};
    check(keys::viewedRole(nextPack, keys::chosenFor(trio, 1)) == 2, "own eyes chosen in one pack are own eyes in the next, in whichever role");
    // A role with nobody in it is passed over; chosen all the same (by the list, before its character left), the key
    // goes on to the first that has someone.
    const Roles gap{{"Lead", true, true}, {"Empty", false, false}, {"Third", true, false}};
    check(keys::viewOrder(gap) == Order{0, 2} && round(gap, 3) == Order{0, 2, -1}, "a role with nobody in it is passed over");
    check(keys::viewedRole(gap, 2) == 1 && keys::nextView(gap, true, 2) == 0, "from a role whose character has left, the key goes to the first role with someone in it");
    // The player not in the scene: the cast roles as the pack lists them, each kept by its number.
    const Roles others{{"A", true, false}, {"B", true, false}};
    check(round(others, 3) == Order{0, 1, -1} && keys::chosenFor(others, 0) == 1 && keys::chosenFor(others, 1) == 2 && keys::viewedRole(others, 0) == 0,
          "the player not cast: the cast roles in the pack's order, and 0 means the first of them");
    // Nobody to look through: the key leaves the free camera where it is, and leaves first person for it.
    const Roles nobody{{"A", false, false}, {"B", false, false}};
    check(keys::nextView(nobody, false, 0) == -1 && keys::nextView(nobody, true, 1) == -1 && keys::nextView({}, false, 0) == -1 && keys::nextView({}, true, 0) == -1,
          "with nobody to look through the key goes to the free camera, and stays there");
    check(keys::viewedRole(nobody, 0) == 0 && keys::viewedRole({}, 0) == -1 && keys::viewedRole({}, 3) == -1, "nobody cast: the first role is named; no roles: none");
    // When they act. The key: a scene filmed, the free camera wanted, and that camera with the view.
    static_assert(keys::cameraKeyActs(true, true, true), "a scene filmed with the free camera: the Camera key changes the view");
    static_assert(!keys::cameraKeyActs(false, true, true) && !keys::cameraKeyActs(true, false, true) && !keys::cameraKeyActs(true, true, false) &&
                      !keys::cameraKeyActs(false, false, false),
                  "no scene, the free camera off, or the free camera without the view (unavailable on this game version): it does nothing");
    // The middle click: first person has the view and no window of F.A.P.S's is open.
    static_assert(keys::ctrlIsForStudio(true, true, false), "Ctrl with the Studio open is a shortcut's: the camera stays where it is");
    static_assert(!keys::ctrlIsForStudio(false, true, false) && !keys::ctrlIsForStudio(true, false, false) && !keys::ctrlIsForStudio(true, true, true),
                  "and it moves the camera down with the Studio shut, or while the right button is held to look around");
    static_assert(keys::middleClickRecentres(false, true), "first person with every window closed: a middle click looks straight ahead");
    static_assert(!keys::middleClickRecentres(true, true) && !keys::middleClickRecentres(false, false) && !keys::middleClickRecentres(true, false),
                  "a window open (the Studio drags with it), or not in first person: it is nobody's");
    check(true, "the Camera key acts only on a view of F.A.P.S's own, and the middle click only in first person with the windows closed");
    // What the keys that fly the free camera make of the player's own speed for it.
    camera::Controls plain, fast, slow;
    fast.fast = slow.slow = true;
    const float made[]{camera::flyingSpeed(plain), camera::flyingSpeed(fast), camera::flyingSpeed(slow)};
    plain.pace = fast.pace = slow.pace = 2.5f;
    check(made[0] == 2.f && made[1] == 6.f && made[2] == .5f && camera::flyingSpeed(plain) == 5.f && camera::flyingSpeed(fast) == 15.f && camera::flyingSpeed(slow) == 1.25f,
          "the free camera flies as fast as made times the player's own speed, with Shift and Alt as without");
}

// The seventh action: Exact, which has no key until the player gives it one, may lose it again, and never leaves
// another action without the key that one must have.
void exactKey() {
    check(keys::actions.size() == 9 && std::wstring(keys::actions[exact].key) == L"Exact" && keys::made()[exact] == keys::none && keys::mayHaveNone(exact) &&
              keys::name(keys::none) == "No key",
          "there are nine actions; the seventh, Exact, has no key as made");
    bool newer = std::wstring(keys::actions[7].key) == L"Gear" && std::wstring(keys::actions[8].key) == L"HideHud";
    for (const std::size_t i : {7, 8}) newer = newer && keys::made()[i] == keys::none && keys::mayHaveNone(i);
    check(newer, "nor have the eighth and the ninth, Gear and HideHud");
    bool others = true;
    for (std::size_t i = 0; i < exact; ++i) others = others && !keys::mayHaveNone(i) && keys::made()[i] != keys::none;
    check(others, "and is the only one that may be without");

    // As shipped, from before it existed, and with an entry of 0 or nothing: no key, nothing to say, nothing written.
    std::vector<std::string> notes;
    for (const wchar_t* shipped : {L"0", L"", static_cast<const wchar_t*>(nullptr)}) {
        const auto f = fresh(L"exact-unset");
        shipAsMade(f);
        put(f.shipped, L"Exact", shipped);
        const auto set = start(f, &notes);
        check(set == keys::made() && notes.empty() && !std::filesystem::exists(f.own), "FAPS.ini without a key for Exact: none, nothing said, no Settings.ini made");
    }

    // Given a key in game, kept, and taken away again.
    auto f = fresh(L"exact-set");
    shipAsMade(f);
    auto set = start(f);
    setInGame(f, set, exact, VK_F6);
    check(set[exact] == VK_F6 && get(f.own, L"Exact") == L"117" && start(f, &notes) == set && notes.empty(), "set to F6: in Settings.ini, read back");
    shipAsMade(f);  // an update
    check(start(f) == set, "and still F6 after an update");
    setInGame(f, set, exact, keys::none);
    check(set == keys::made() && noKeysSection(f.own) && start(f) == keys::made(), "its key taken away: out of Settings.ini, [Keys] and all");

    // FAPS.ini edited by hand to have one: used and copied; taken away in game, it does not come back.
    f = fresh(L"exact-by-hand");
    shipAsMade(f);
    put(f.shipped, L"Exact", L"117");
    set = start(f, &notes);
    check(set[exact] == VK_F6 && get(f.own, L"Exact") == L"117", "FAPS.ini's F6 by hand: used, and copied into Settings.ini");
    setInGame(f, set, exact, keys::none);
    check(set[exact] == keys::none && get(f.own, L"Exact") == L"0" && start(f, &notes)[exact] == keys::none && notes.empty(),
          "taken away in game: 0 in Settings.ini, so FAPS.ini's F6 stays out, with nothing to say");
    check(keys::keep(f.own, f.shipped, set).empty() && keys::filed(f.own, f.shipped, exact, false) == keys::none, "and nothing more to keep");

    // A key that must be another action's: swapped where this one has a key to give, refused where it has none.
    set = keys::made();
    check(keys::keptBy(set, exact, VK_MULTIPLY) == play && keys::choose(set, exact, VK_MULTIPLY) == -1 && set == keys::made(),
          "Exact, without a key, can't take Play's: nothing changes");
    check(keys::keptBy(set, exact, VK_F6) == -1 && keys::keptBy(set, play, VK_SUBTRACT) == -1 && keys::keptBy(set, exact, keys::none) == -1,
          "a key nobody has, a swap between two that have one, and no key at all are nobody's to refuse");
    keys::choose(set, exact, VK_F6);
    check(keys::keptBy(set, exact, VK_MULTIPLY) == -1 && keys::choose(set, exact, VK_MULTIPLY) == play && set[exact] == VK_MULTIPLY && set[play] == VK_F6,
          "with F6 to give, Exact takes Play's key and Play takes F6");
    check(keys::choose(set, play, VK_MULTIPLY) == exact && set[play] == VK_MULTIPLY && set[exact] == VK_F6, "and Play takes it back");
    const auto before = set;
    check(keys::choose(set, play, keys::none) == -1 && set == before, "an action that must have a key never loses it");

    // One key for two actions in the files: Exact goes without, wherever its key stands, and the other keeps its own.
    f = fresh(L"exact-clash");
    shipAsMade(f);
    put(f.own, L"Exact", L"106");  // Play's own, which Play has from FAPS.ini alone
    set = start(f, &notes);
    check(set == keys::made() && notes.size() == 1 && notes[0] == "Exact and Play both have Num *: Play keeps it, Exact has no key.",
          "Settings.ini's Exact on Play's own key: Play keeps it, Exact has none, and the log says so");
    check(start(f, &notes) == keys::made() && notes.empty(), "nothing left to say at the next start");
    // All six of F.A.P.S's own keys wanted, one of them by Exact: the six still have one each.
    f = fresh(L"exact-clash-all");
    shipAsMade(f);
    put(f.own, L"Exact", L"107");
    put(f.own, L"Menu", L"106");
    set = start(f, &notes);
    bool each = set[exact] == keys::none;
    for (std::size_t i = 0; i < exact; ++i)
        for (std::size_t j = i + 1; j < exact; ++j) each = each && set[i] && set[i] != set[j];
    check(each && set[menu] == VK_MULTIPLY && set[play] == numpadEnter && set[next] == VK_ADD, "with Menu moved too, the six that must have a key have one each");

    // A key F.A.P.S can't take is left out as for the others.
    f = fresh(L"exact-refused");
    shipAsMade(f);
    put(f.own, L"Exact", L"27");
    set = start(f, &notes);
    check(set == keys::made() && notes.size() == 1 && notes[0].find("Exact=27 (Esc) is left out") != std::string::npos, "Escape for Exact is left out, with a note");

    // The emergency key: a key for Exact says nothing of Menu's, and it can't be both.
    f = fresh(L"exact-emergency");
    shipAsMade(f);
    set = start(f);
    auto e = Emergency::read(f.own, f.shipped);
    check(e.holder(set) == -1, "with no key, Exact is nobody the emergency key clashes with");
    const auto was = set;
    keys::choose(set, exact, keys::emergencyMade);
    e.keysChanged(was, set, exact);
    check(e.state(set) == keys::Emergency::State::taken && e.holder(set) == exact, "Exact on F11: the emergency key gives way");
    keys::choose(set, exact, keys::none);
    check(e.state(set) == keys::Emergency::State::on, "and is on again once Exact has no key");
}

int wmain(int argc, wchar_t** argv) {
    // The profile calls want full paths: a bare name would be looked for in the Windows folder.
    root = std::filesystem::absolute(argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path(L"keys"));
    whichKeys();
    inAnotherLanguage();
    numLock();
    unset();
    setAndBack();
    migration();
    settled();
    invalid();
    swaps();
    waiting();
    cameraKey();
    cameraViews();
    exactKey();
    emergencyFresh();
    emergencyOwnKey();
    emergencyMenuSet();
    emergencyOtherKeyFirst();
    emergencyMenuMoved();
    emergencySetBefore();
    emergencyInFiles();
    emergencyOnAgain();
    emergencyOnAnAction();
    emergencyWords();
    std::printf("keys: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
