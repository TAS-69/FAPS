#pragma once

// F.A.P.S's own keys: the actions that may have one, the keys they may be, and where they are kept. Set in game
// (Settings), a key is kept in FAPS\Settings.ini whenever it isn't F.A.P.S's own, so the FAPS.ini that DMM puts back on
// every update can't take it away. Reading looks in Settings.ini, then FAPS.ini, then takes F.A.P.S's own. What the
// files don't give an action on their own (two actions given one key, settled at start) is kept there too, so the keys
// Settings shows are the ones the next start reads, update or not. Whatever reads or writes takes both files, so the
// tests can give their own (tests/keys_tests.cpp). Last comes the emergency key (Emergency): one more key that opens
// the window, for a keyboard without the window's own, until the player has been seen to press the window's own.

#include "../core/lang.h"
#include "config.h"

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace faps::keys {

// Numpad Enter has the main Enter's key code: past the 256 codes, F.A.P.S gives it one of its own.
constexpr int numpadEnter = 0x100 + VK_RETURN;

struct Action {
    const wchar_t* key;  // its name under [Keys]
    const char* name;    // the same, for what F.A.P.S says: in English, drawn with lang::tr
    int made;            // F.A.P.S's own key for it; none (0) for one that has no key until the player gives it one
    const char* what;    // what it does, in English as well
};
// Camera is the numpad's '.', the one key of the numpad's edge the other five leave free (its digits are left to other
// mods: Witching Hour summons with them). With Num Lock off that key sends Delete, which no action may have, so it
// does nothing until Num Lock is on or Camera is given another key (numpadWithoutNumLock).
// Exact, Gear and HideHud have none as made: few will want each on a key, and a key F.A.P.S takes unasked may be one
// another mod has.
constexpr int none = 0;
// Translators: these are the names of F.A.P.S's keys in Settings: "Play", "Studio" and "Camera" are its windows as well. Each
// is read alone and inside sentences ("F11 is Play's key"), and begins its own line in Settings ("Play: the Play window").
constexpr std::array<Action, 9> actions{{{L"Menu", TR_MARK("Menu"), numpadEnter, TR_MARK("Menu: open or close F.A.P.S")},
                                         {L"Play", TR_MARK("Play"), VK_MULTIPLY, TR_MARK("Play: the Play window")},
                                         {L"Studio", TR_MARK("Studio"), VK_SUBTRACT, TR_MARK("Studio: the Studio and timeline")},
                                         {L"Next", TR_MARK("Next"), VK_ADD, TR_MARK("Next: the scene's trigger")},
                                         {L"Scene", TR_MARK("Scene"), VK_DIVIDE, TR_MARK("Scene: play, pause; hold to stop")},
                                         {L"Camera", TR_MARK("Camera"), VK_DECIMAL, TR_MARK("Camera: free camera, or a role's eyes")},
                                         {L"Exact", TR_MARK("Exact"), none, TR_MARK("Exact: exact alignment on or off")},
                                         {L"Gear", TR_MARK("Gear"), none, TR_MARK("Gear: hide or show everyone's gear")},
                                         {L"HideHud", TR_MARK("HUD"), none, TR_MARK("HUD: hide the game's HUD while you film")}}};
using Set = std::array<int, actions.size()>;
// An action that may be without a key. The others always have one.
constexpr bool mayHaveNone(std::size_t action) { return actions[action].made == none; }

inline Set made() {
    Set keys{};
    for (std::size_t i = 0; i < keys.size(); ++i) keys[i] = actions[i].made;
    return keys;
}

// Why a key can't be one of F.A.P.S's, or nullptr when it can. Taken: letters, digits, F1 to F24, the numpad and its
// Enter, Insert, Home, End, Page Up and Down, Scroll Lock and punctuation. Refused: what F.A.P.S's windows, its free
// camera or Windows already do something with, so the one key would do two things at once; what F.A.P.S can't see held
// down (Pause), and what isn't a key. In English, as all that is said here: lang::shown draws it.
inline const char* refusal(int key) {
    // Translators: each of these ends a sentence: "Up arrow can't be a F.A.P.S key: it moves through F.A.P.S's windows."
    switch (key) {
    case VK_LBUTTON: case VK_RBUTTON: case VK_MBUTTON: case VK_XBUTTON1: case VK_XBUTTON2:
        return TR_MARK("mouse buttons work F.A.P.S's windows and the camera");
    case VK_ESCAPE: return TR_MARK("Escape closes F.A.P.S's windows and stops a scene");
    case VK_LWIN: case VK_RWIN: case VK_APPS: return TR_MARK("Windows keeps it for itself");
    case VK_MENU: case VK_LMENU: case VK_RMENU: return TR_MARK("Alt slows the free camera, and Windows takes it with Tab and F4");
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return TR_MARK("Shift speeds the free camera up and types capitals");
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return TR_MARK("Ctrl sinks the free camera, and undoes and redoes in the Studio");
    case 'W': case 'A': case 'S': case 'D': return TR_MARK("it flies the free camera");
    case VK_SPACE: return TR_MARK("Space raises the free camera, and plays and pauses in the Studio");
    case VK_RETURN: return TR_MARK("Enter chooses in F.A.P.S's windows (numpad Enter can be one)");
    case VK_TAB: case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: return TR_MARK("it moves through F.A.P.S's windows");
    case VK_DELETE: return TR_MARK("the Studio removes what is chosen with it");
    case VK_CAPITAL: case VK_NUMLOCK: return TR_MARK("it switches the keyboard over (Num Lock changes what the numpad sends)");
    case VK_SNAPSHOT: return TR_MARK("Windows and Steam take it for screenshots");
    // Windows sends Pause's press and its letting go together, so F.A.P.S, looking once a frame, never finds it down.
    // Taking it would need its messages counted, as numpad Enter's are (overlay/hooks/input.cpp).
    case VK_PAUSE: return TR_MARK("Windows lets go of it the moment it is pressed, too soon for F.A.P.S to see");
    // Only the numpad's 5 sends Clear, with Num Lock off (numpadWithoutNumLock).
    case VK_CLEAR: return TR_MARK("it is numpad 5 with Num Lock off (with Num Lock on, numpad 5 is Num 5)");
    case numpadEnter: case VK_INSERT: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_SCROLL:
        return nullptr;
    }
    const bool letterOrDigit = (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9');
    const bool numpad = key >= VK_NUMPAD0 && key <= VK_DIVIDE;
    const bool function = key >= VK_F1 && key <= VK_F24;
    const bool punctuation = (key >= VK_OEM_1 && key <= VK_OEM_3) || (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102;
    if (letterOrDigit || numpad || function || punctuation) return nullptr;
    return TR_MARK("F.A.P.S takes letters, digits, F-keys, the numpad, punctuation, Insert, Home, End, Page Up and Page Down");
}
inline bool allowed(int key) { return refusal(key) == nullptr; }

// A key's name as F.A.P.S shows it: "Num *", "F5", "Page Up"; letters and punctuation as the keyboard's layout has them.
inline std::string name(int key) {
    if (key == none) return TR_MARK("No key");
    // Translators: a key of the numpad, by what is on it: "Num 5", "Num *".
    const auto num = [](const std::string& on) { return TR_SAY("Num {key}", {"key", on}); };
    // Named here: what Windows names in capitals or shares a scan code with a numpad key, and the mouse buttons.
    // Translators: the keys as a keyboard of your language has them on it.
    static const std::pair<int, const char*> named[] = {
        {numpadEnter, TRC_MARK("key", "Num Enter")},
        {VK_INSERT, TRC_MARK("key", "Insert")},
        {VK_HOME, TRC_MARK("key", "Home")},
        {VK_END, TRC_MARK("key", "End")},
        {VK_PRIOR, TRC_MARK("key", "Page Up")},
        {VK_NEXT, TRC_MARK("key", "Page Down")},
        {VK_PAUSE, TRC_MARK("key", "Pause")},
        {VK_SCROLL, TRC_MARK("key", "Scroll Lock")},
        {VK_NUMLOCK, TRC_MARK("key", "Num Lock")},
        {VK_SNAPSHOT, TRC_MARK("key", "Print Screen")},
        {VK_ESCAPE, TRC_MARK("key", "Esc")},
        {VK_SPACE, TRC_MARK("key", "Space")},
        {VK_RETURN, TRC_MARK("key", "Enter")},
        {VK_TAB, TRC_MARK("key", "Tab")},
        {VK_BACK, TRC_MARK("key", "Backspace")},
        {VK_DELETE, TRC_MARK("key", "Delete")},
        {VK_CAPITAL, TRC_MARK("key", "Caps Lock")},
        {VK_LEFT, TRC_MARK("key", "Left arrow")},
        {VK_RIGHT, TRC_MARK("key", "Right arrow")},
        {VK_UP, TRC_MARK("key", "Up arrow")},
        {VK_DOWN, TRC_MARK("key", "Down arrow")},
        {VK_SHIFT, TRC_MARK("key", "Shift")},
        {VK_LSHIFT, TRC_MARK("key", "Shift")},
        {VK_RSHIFT, TRC_MARK("key", "Shift")},
        {VK_CONTROL, TRC_MARK("key", "Ctrl")},
        {VK_LCONTROL, TRC_MARK("key", "Ctrl")},
        {VK_RCONTROL, TRC_MARK("key", "Ctrl")},
        {VK_MENU, TRC_MARK("key", "Alt")},
        {VK_LMENU, TRC_MARK("key", "Alt")},
        {VK_RMENU, TRC_MARK("key", "Alt")},
        {VK_LWIN, TRC_MARK("key", "Windows key")},
        {VK_RWIN, TRC_MARK("key", "Windows key")},
        // Translators: the key between Alt and Ctrl that opens a menu, not F.A.P.S's own Menu.
        {VK_APPS, TRC_MARK("key", "Menu key")},
        {VK_LBUTTON, TRC_MARK("key", "Left mouse button")},
        {VK_RBUTTON, TRC_MARK("key", "Right mouse button")},
        {VK_MBUTTON, TRC_MARK("key", "Middle mouse button")},
        {VK_XBUTTON1, TRC_MARK("key", "Mouse button 4")},
        {VK_XBUTTON2, TRC_MARK("key", "Mouse button 5")},
        // Translators: what the numpad's 5 sends with Num Lock off.
        {VK_CLEAR, TRC_MARK("key", "Clear")}};
    static const std::pair<int, const char*> signs[] = {{VK_MULTIPLY, "*"}, {VK_ADD, "+"}, {VK_SUBTRACT, "-"}, {VK_DIVIDE, "/"}, {VK_DECIMAL, "."}};
    for (const auto& [code, text] : named)
        if (code == key) return lang::messageC("key", text);
    for (const auto& [code, text] : signs)
        if (code == key) return num(text);
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return num(std::to_string(key - VK_NUMPAD0));
    if (key >= VK_F1 && key <= VK_F24) return "F" + std::to_string(key - VK_F1 + 1);
    const UINT code = key > 0 && key < 256 ? MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC) : 0;
    wchar_t text[64]{};
    const int length = code ? GetKeyNameTextW(static_cast<LONG>(code << 16), text, 64) : 0;
    char utf8[256]{};
    const int bytes = length > 0 ? WideCharToMultiByte(CP_UTF8, 0, text, length, utf8, sizeof utf8, nullptr, nullptr) : 0;
    // Translators: a key nothing has a name for, by its number.
    return bytes > 0 ? std::string(utf8, static_cast<std::size_t>(bytes)) : TR_SAY("key {code}", {"code", key});
}

// With Num Lock off, the numpad's digits and its '.' send the codes of the keys between the main keyboard and the
// numpad instead: numpad 0 is Insert, 8 the Up arrow, '.' Delete, and 5 Clear. Which numpad key sends `key` then, or
// nullptr. F.A.P.S reads keys by their code, so it can't tell numpad 0 from Insert: it takes them as what they send.
inline const char* numpadWithoutNumLock(int key) {
    switch (key) {
    case VK_INSERT: return "0";
    case VK_END: return "1";
    case VK_DOWN: return "2";
    case VK_NEXT: return "3";
    case VK_LEFT: return "4";
    case VK_CLEAR: return "5";
    case VK_RIGHT: return "6";
    case VK_HOME: return "7";
    case VK_UP: return "8";
    case VK_PRIOR: return "9";
    case VK_DELETE: return ".";
    }
    return nullptr;
}

// What Settings says of a key it won't take (nothing for one it takes). With Num Lock off and a key the numpad sends
// then, it says so first: the player most likely pressed the numpad key, and would otherwise read about an arrow or Clear.
inline std::string refusedNote(int key, bool numLockOff) {
    const char* why = refusal(key);
    if (!why) return {};
    const char* digit = numLockOff ? numpadWithoutNumLock(key) : nullptr;
    const auto is = lang::inner("key", name(key)), because = lang::inner("why", why);
    // Translators: {why} is one of the reasons in game/keys.h: "it moves through F.A.P.S's windows".
    if (!digit) return TR_SAY("{key} can't be a F.A.P.S key: {why}.", is, because);
    if (key == VK_CLEAR) return TR_SAY("Num Lock is off, so numpad {digit} is {key}, which can't be a F.A.P.S key. Turn Num Lock on and press it again.", {"digit", digit}, is);
    return TR_SAY("Num Lock is off, so numpad {digit} is {key}, which can't be a F.A.P.S key: {why}. Turn Num Lock on and press it again.", {"digit", digit}, is, because);
}

// Added to what Settings says when a key is taken with Num Lock off and the numpad sends it too: that key works from
// the numpad as well until Num Lock goes on, and the numpad digit itself needs Num Lock. Empty otherwise.
inline std::string numLockNote(int key, bool numLockOff) {
    const char* digit = numLockOff ? numpadWithoutNumLock(key) : nullptr;
    if (!digit) return {};
    return " " + TR_SAY("Num Lock is off, so numpad {digit} is {key} too. For Num {digit} itself, turn Num Lock on and set it again.", {"digit", digit}, lang::inner("key", name(key)));
}

// Whether a file says, of an action that may be without a key, that it has none: empty or 0.
inline bool noneIn(const std::wstring& file, std::size_t action) {
    std::wstring text;
    return mayHaveNone(action) && config::textIn(file, L"Keys", actions[action].key, text) && text.find_first_not_of(L'0') == std::wstring::npos;
}

// One action's key as one file has it: 0 when the file has none, or one F.A.P.S can't take (and then `why` says so).
inline int in(const std::wstring& file, std::size_t action, std::string* why = nullptr) {
    std::wstring text;
    if (!config::textIn(file, L"Keys", actions[action].key, text) || noneIn(file, action)) return 0;
    const int key = _wtoi(text.c_str());
    const char* refused = key > 0 ? refusal(key) : "it isn't a key code";
    if (!refused) return key;
    if (why) {
        char shown[64]{};
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, shown, sizeof shown - 1, nullptr, nullptr);
        *why = std::string(actions[action].name) + "=" + shown;
        if (key > 0 && key < 256) *why += " (" + name(key) + ")";
        *why += std::string(" is left out: ") + refused;
    }
    return 0;
}

struct Reading {
    Set keys{};
    std::vector<std::string> notes;  // what was left out, and why, for FAPS.log
    std::vector<std::pair<std::size_t, int>> refused;  // the player's own among those, for Settings: the action, and the key Settings.ini has for it
};

// What Settings says of a key the player has in Settings.ini that can't be one: F.A.P.S 1.0.5 and before took any. `now`
// is the key the action has instead.
inline std::string leftOutNote(std::size_t action, int key, int now) {
    const auto who = lang::inner("action", actions[action].name), was = lang::inner("key", name(key)), why = lang::inner("why", refusal(key));
    // Translators: {action} is one of F.A.P.S's keys by its name ("Play"), {key} and {now} are keys of the keyboard, {why} is one
    // of the reasons in game/keys.h: "it moves through F.A.P.S's windows".
    if (now == none) return TR_SAY("{action} was {key}, which can't be a F.A.P.S key any more: {why}. {action} has no key now. Click it to give it another.", who, was, why);
    return TR_SAY("{action} was {key}, which can't be a F.A.P.S key any more: {why}. It is {now} now. Click it to give it another.", who, was, why, lang::inner("now", name(now)));
}

// Every action's key: Settings.ini's when it can be one, else FAPS.ini's, else F.A.P.S's own. Two actions given one key
// leave it to the one Settings.ini gave it to, then FAPS.ini, then the first; the other takes back its own, or the first
// of F.A.P.S's own no other action has. An action that may be without a key comes after all of those: it never takes a
// key from one that must have one, and goes without where it would.
inline Reading read(const std::wstring& own, const std::wstring& shipped) {
    Reading r;
    std::array<int, actions.size()> from{};  // 0 Settings.ini, 1 FAPS.ini, 2 F.A.P.S's own
    for (std::size_t i = 0; i < actions.size(); ++i) {
        std::string why;
        r.keys[i] = in(own, i, &why);
        if (!why.empty()) {
            r.notes.push_back("Settings.ini's [Keys] " + why + ".");
            std::wstring text;
            if (config::textIn(own, L"Keys", actions[i].key, text))
                if (const int key = _wtoi(text.c_str()); key > 0 && key < 256) r.refused.push_back({i, key});
        }
        // A key edited into FAPS.ini (DMM's Config) once Settings.ini has one does nothing: the log says so.
        const int byHand = r.keys[i] ? in(shipped, i) : 0;
        if (byHand && byHand != r.keys[i] && byHand != actions[i].made)
            r.notes.push_back("FAPS.ini's [Keys] " + std::string(actions[i].name) + "=" + std::to_string(byHand) + " (" + name(byHand) +
                              ") isn't used: Settings.ini's " + name(r.keys[i]) + " is. Change it in F.A.P.S's Settings.");
        if (r.keys[i] || noneIn(own, i)) continue;
        why.clear();
        r.keys[i] = in(shipped, i, &why);
        if (!why.empty()) r.notes.push_back("FAPS.ini's [Keys] " + why + ".");
        from[i] = r.keys[i] ? 1 : 2;
        if (!r.keys[i]) r.keys[i] = actions[i].made;
    }
    Set placed{};
    const auto holder = [&](int key) {
        for (std::size_t j = 0; j < placed.size(); ++j)
            if (placed[j] == key) return static_cast<int>(j);
        return -1;
    };
    for (int rank = 0; rank < 3; ++rank)
        for (std::size_t i = 0; i < actions.size(); ++i)
            if (!mayHaveNone(i) && from[i] == rank && holder(r.keys[i]) < 0) placed[i] = r.keys[i];
    // F.A.P.S's own key for an action, or when another has it, the first of F.A.P.S's own none has (there is always
    // one: as many of them as actions that must have one, and this one isn't placed).
    const auto freeKey = [&](std::size_t i) {
        if (holder(actions[i].made) < 0) return actions[i].made;
        for (const auto& a : actions)
            if (a.made != none && holder(a.made) < 0) return a.made;
        return actions[i].made;
    };
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (placed[i] || mayHaveNone(i)) continue;
        const auto& other = actions[static_cast<std::size_t>(holder(r.keys[i]))];
        placed[i] = freeKey(i);
        r.notes.push_back(std::string(actions[i].name) + " and " + other.name + " both have " + name(r.keys[i]) + ": " + other.name +
                          " keeps it, " + actions[i].name + " takes " + name(placed[i]) + ".");
    }
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (!mayHaveNone(i) || r.keys[i] == none) continue;
        if (const int has = holder(r.keys[i]); has >= 0) {
            const std::string other = actions[static_cast<std::size_t>(has)].name;
            r.notes.push_back(std::string(actions[i].name) + " and " + other + " both have " + name(r.keys[i]) + ": " + other + " keeps it, " +
                              actions[i].name + " has no key.");
        } else placed[i] = r.keys[i];
    }
    r.keys = placed;
    return r;
}

// Keeps one action's key in Settings.ini: whenever it isn't F.A.P.S's own, and also when it is but FAPS.ini has another,
// so a FAPS.ini edited by hand can't bring an old key back. Otherwise it comes out.
inline void save(const std::wstring& own, const std::wstring& shipped, std::size_t action, int key) {
    const auto& a = actions[action];
    const int inShipped = in(shipped, action);
    if (key == a.made && (inShipped == 0 || inShipped == a.made)) config::removeFrom(own, L"Keys", a.key);
    else config::writeTo(own, L"Keys", a.key, std::to_wstring(key));
}

// One action's key as the files give it on their own, before two actions given one key are settled: Settings.ini's
// when it can be one, else FAPS.ini's, else F.A.P.S's own. `updated` reads FAPS.ini as an update leaves it: as shipped,
// with F.A.P.S's own.
inline int filed(const std::wstring& own, const std::wstring& shipped, std::size_t action, bool updated) {
    if (const int key = in(own, action); key || noneIn(own, action)) return key;
    if (const int key = updated ? 0 : in(shipped, action)) return key;
    return actions[action].made;
}

// Saves (save) every action whose key the files wouldn't give it on their own, now or after an update, so the next
// start reads what Settings shows. Besides keys set in game, that is a key settled at start because another action had
// it, and a FAPS.ini key in use behind a Settings.ini value that can't be a key (written over: it was never used).
// Returns the actions saved.
inline std::vector<std::size_t> keep(const std::wstring& own, const std::wstring& shipped, const Set& keys) {
    std::vector<std::size_t> kept;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (filed(own, shipped, i, false) == keys[i] && filed(own, shipped, i, true) == keys[i]) continue;
        save(own, shipped, i, keys[i]);
        kept.push_back(i);
    }
    return kept;
}

// The action a key can't be taken from for this one, or -1: it has that key and must have one, and this one has none to
// give it in return.
inline int keptBy(const Set& keys, std::size_t action, int key) {
    if (key == none || keys[action] != none) return -1;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (i != action && keys[i] == key && !mayHaveNone(i)) return static_cast<int>(i);
    return -1;
}

// Gives an action a key. Another action that had it swaps: it takes this one's old key. Returns that one, or -1. Nothing
// changes where the other would be left without one it must have (keptBy). `key` is none to take away the key of an
// action that may be without.
inline int choose(Set& keys, std::size_t action, int key) {
    if (keptBy(keys, action, key) >= 0 || (key == none && !mayHaveNone(action))) return -1;
    if (key == none) {
        keys[action] = none;
        return -1;
    }
    int other = -1;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (i != action && keys[i] == key) {
            keys[i] = keys[action];
            other = static_cast<int>(i);
        }
    keys[action] = key;
    return other;
}

// Before keys were set in game they were set in FAPS.ini, which every update puts back as shipped. Each key there that
// can be one, isn't F.A.P.S's own, is in use (no other action has it) and Settings.ini has nothing at all for, is copied
// into Settings.ini, so the next update doesn't lose it. What Settings.ini has is never written over here (keep, after,
// writes over a value there that can't be a key when FAPS.ini's is the one in use). Returns the actions copied.
inline std::vector<std::size_t> migrate(const std::wstring& own, const std::wstring& shipped) {
    const auto now = read(own, shipped).keys;
    std::vector<std::size_t> kept;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const int key = in(shipped, i);
        std::wstring there;
        if (!key || key == actions[i].made || key != now[i] || config::textIn(own, L"Keys", actions[i].key, there)) continue;
        config::writeTo(own, L"Keys", actions[i].key, std::to_wstring(key));
        kept.push_back(i);
    }
    return kept;
}

// Waiting for the key an action is to have, as Settings does. Fed every frame with the keys down and whether numpad Enter
// was pressed, it says what came of it: nothing yet, a key taken, a key refused (the wait goes on) or Escape (given up).
class Wait {
public:
    enum class Outcome { none, taken, refused, cancelled };
    struct Step {
        Outcome outcome = Outcome::none;
        int key = 0;
    };
    using Down = std::array<bool, 256>;

    // Keys already down as the wait begins count only once let go and pressed again.
    void begin(const Down& down) {
        down_ = down;
        enter_ = false;
        away_ = false;
    }

    // Instead of step, on a frame when another program is in front. Keys pressed there aren't for F.A.P.S, so the keys
    // down when the game is back in front count as if the wait began then: only once let go and pressed again.
    void away() { away_ = true; }

    Step step(const Down& down, bool numpadEnterPressed, unsigned long long now) {
        // Back in front, the keys down now are where the wait begins. A numpad Enter press still counts: its message
        // only reaches the game's window while the game is in front.
        if (away_) begin(down);
        int pressed = numpadEnterPressed ? numpadEnter : 0;
        // The left, right and middle buttons are the windows' own: a click is never a key.
        for (int key = VK_CANCEL; key < 256; ++key) {
            const auto at = static_cast<std::size_t>(key);
            const bool fresh = down[at] && !down_[at] && key != VK_MBUTTON;
            down_[at] = down[at];
            if (!fresh || pressed) continue;
            if (key == VK_RETURN) {
                enter_ = true;
                enterAt_ = now;
            } else pressed = key;
        }
        if (pressed == numpadEnter) enter_ = false;
        // Numpad Enter's message comes a moment after its key is down: none by the time the key is let go, or within a
        // quarter of a second, and it was the main Enter.
        if (!pressed && enter_ && (!down[VK_RETURN] || now - enterAt_ > 250)) {
            pressed = VK_RETURN;
            enter_ = false;
        }
        if (!pressed) return {};
        if (pressed == VK_ESCAPE) return {Outcome::cancelled, pressed};
        return {allowed(pressed) ? Outcome::taken : Outcome::refused, pressed};
    }

private:
    Down down_{};
    bool enter_ = false;  // Enter went down at enterAt_: numpad or main, not told yet
    unsigned long long enterAt_ = 0;
    bool away_ = false;  // another program was in front since the last step
};

// ---- The emergency key ---------------------------------------------------------------------------------------------
//
// The window's own key is numpad Enter as shipped, the keys are set in the window, and many keyboards have no numpad:
// a player who can't press that key could never reach Settings to choose another. So one more key, F11 as shipped,
// opens the window as well - but only until F.A.P.S has seen the player press Menu's key: in Settings, as the key
// Menu is to have, or to open the window. Then it retires, marked in Settings.ini so no update brings it back, and
// F.A.P.S never reads that key again: another mod's menu can have it.
//
// It retires on Menu's key alone. Another action's key says nothing of Menu's, and retiring on it would leave a
// keyboard without Menu's key no way in at all, with only a file to edit by hand: so it stays on. For the same reason
// it comes back on when Settings moves Menu to a key that wasn't pressed for it (Default keys, F.A.P.S's own by
// right-click, two actions swapping): the key the player was seen to press no longer opens the window. Settings can
// turn it on again too. On again, it retires by the same rules. Nothing here looks at the keyboard or the game, so
// the tests walk through every step.

// F.A.P.S's own emergency key.
constexpr int emergencyMade = VK_F11;
// Its entry under [Keys], in either file (Settings.ini's first, as with every setting): the key's code, or empty or 0
// for no emergency key at all.
constexpr wchar_t emergencyEntry[] = L"Emergency";
// Its mark under [Keys], in Settings.ini alone: why it retired (Emergency::Why's numbers; anything else retires it
// as well), or 0 while it is to stay on whatever keys are set (Emergency::Stays).
constexpr wchar_t emergencyMark[] = L"EmergencyRetired";

// Whether the player has set a key already: Settings.ini gives an action one F.A.P.S can take (keys set in game go
// there, and FAPS.ini's hand edits are copied there at start), or FAPS.ini gives one a key that isn't F.A.P.S's own (a
// hand edit not copied yet). A value that can't be a key doesn't count: a hand edit gone wrong is exactly whom the
// emergency key is for.
inline bool setByPlayer(const std::wstring& own, const std::wstring& shipped) {
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (in(own, i)) return true;
        const int byHand = in(shipped, i);
        if (byHand && byHand != actions[i].made) return true;
    }
    return false;
}

class Emergency {
public:
    enum class State {
        on,       // it opens the window
        retired,  // the player has Menu's key: the emergency key is never read
        off,      // the files say there is none
        taken     // one of the actions has that key, and one press mustn't do two things: it is the action's
    };
    // Why it retired; kept in Settings.ini by number.
    enum class Why {
        none = 0,
        menuSet = 1,    // Menu was given a key in Settings, by the player pressing it
        ownKey = 2,     // the window was opened with its own key
        setBefore = 3,  // keys were set already when this was first looked at
        marked = 4      // Settings.ini's mark says so, in words of someone's own
    };
    // Why it stays on at later starts whatever keys the files have by then; all of these are a mark of 0. Without one,
    // a start that finds a key set takes the player to have keys of their own (read).
    enum class Stays {
        no,         // nothing marked: on as a fresh install has it
        marked,     // the mark was 0 at start
        turnedOn,   // Settings turned it on again
        menuMoved,  // retired, until Settings moved Menu to a key that wasn't pressed for it
        otherKey    // another action was given a key, or Menu moved without a press, while it was on
    };
    // What a change of keys in Settings did to it (keysChanged). All but none: the mark is to be kept (keep).
    enum class Change {
        none,
        retired,  // Menu was given the key the player pressed for it
        back,     // retired, and on again: Menu went to a key that wasn't pressed for it
        kept      // on, and to stay on at later starts though a key is set now
    };

    // As the files have it at start. An install where the player has set a key and nothing is marked yet is retired
    // here and now; keep() marks it. What can't be the emergency key is left out, with a note for FAPS.log, and the
    // next file's (or F.A.P.S's own) stands in, as with the actions' keys.
    static Emergency read(const std::wstring& own, const std::wstring& shipped, std::vector<std::string>* notes = nullptr) {
        Emergency e;
        const std::pair<const std::wstring*, const char*> files[] = {{&own, "Settings.ini"}, {&shipped, "FAPS.ini"}};
        for (const auto& [file, called] : files) {
            std::wstring text;
            if (!config::textIn(*file, L"Keys", emergencyEntry, text)) continue;
            if (text.find_first_not_of(L'0') == std::wstring::npos) {  // empty, or 0
                e.key_ = 0;
                e.offIn_ = called;
                break;
            }
            const int key = _wtoi(text.c_str());
            const char* refused = key > 0 ? refusal(key) : "it isn't a key code";
            if (!refused) {
                e.key_ = key;
                break;
            }
            if (!notes) continue;
            char shown[64]{};
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, shown, sizeof shown - 1, nullptr, nullptr);
            std::string note = std::string(called) + "'s [Keys] Emergency=" + shown;
            if (key > 0 && key < 256) note += " (" + name(key) + ")";
            notes->push_back(note + " is left out: " + refused + ".");
        }
        std::wstring mark;
        if (config::textIn(own, L"Keys", emergencyMark, mark) && !mark.empty()) {
            const int number = _wtoi(mark.c_str());
            if (mark.find_first_not_of(L'0') == std::wstring::npos) e.stays_ = Stays::marked;
            else {
                e.retired_ = true;
                e.why_ = number >= 1 && number <= 3 ? static_cast<Why>(number) : Why::marked;
            }
        } else if (setByPlayer(own, shipped)) {
            e.retired_ = true;
            e.why_ = Why::setBefore;
        }
        return e;
    }

    // Keeps the mark in Settings.ini as it stands now, written only when the file says otherwise. On as a fresh
    // install has it, there is nothing to keep, and no Settings.ini is made for it.
    void keep(const std::wstring& own) const {
        if (why_ == Why::marked || (!retired_ && stays_ == Stays::no)) return;
        const auto wanted = std::to_wstring(retired_ ? static_cast<int>(why_) : 0);
        std::wstring there;
        if (!config::textIn(own, L"Keys", emergencyMark, there) || there != wanted) config::writeTo(own, L"Keys", emergencyMark, wanted);
    }

    int key() const { return key_; }  // 0 when the files say there is none
    Why why() const { return why_; }
    // The action that has the emergency key as its own, or -1.
    int holder(const Set& keys) const {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (key_ && keys[i] == key_) return static_cast<int>(i);
        return -1;
    }
    State state(const Set& keys) const {
        if (!key_) return State::off;
        if (retired_) return State::retired;
        return holder(keys) >= 0 ? State::taken : State::on;
    }
    // The key to read for it this frame: none unless it is on. Retired, off or taken, F.A.P.S doesn't so much as look
    // at the key, so whatever else has it has it whole.
    int watched(const Set& keys) const { return state(keys) == State::on ? key_ : 0; }

    // One frame's presses of the two keys that open the window. `own`: the window's own key was pressed; `emergency`:
    // this one was; `open`: the window is open now.
    struct Press {
        bool toggle = false;       // the windows open, or go away, as the window's own key has it
        bool byEmergency = false;  // opened with the emergency key: Settings shows its keys, and what to do
        bool retired = false;      // the emergency key retired on this press: its mark is to be kept (keep)
    };
    Press press(bool own, bool emergency, bool open, const Set& keys) {
        Press p;
        // Both in one frame: the window's own key has it, and the windows move once. Opening with the window's own
        // key shows the player has it; putting the windows away with it says less (Settings may have just turned the
        // emergency key on again), and opening with the emergency key says nothing.
        if (own) {
            p.toggle = true;
            p.retired = !open && retire(Why::ownKey);
        } else if (emergency && state(keys) == State::on) {
            p.toggle = true;
            p.byEmergency = !open;
        }
        return p;
    }
    // Settings changed the keys, or was given a key for an action. `pressedFor`: the action given the key the player
    // just pressed for it, or -1 when no key was pressed (Default keys, F.A.P.S's own by right-click). Switched off in
    // the files it is marked all the same, so an update that brings the key back finds it as the player left it.
    Change keysChanged(const Set& was, const Set& now, int pressedFor) {
        // Menu given the key the player pressed for it, new or the one it had: they have that key.
        if (pressedFor == 0) return retire(Why::menuSet) ? Change::retired : Change::none;
        if (now == was) return Change::none;
        // Another action's key says nothing of Menu's: retired stays retired, and what is on stays on. Retiring on it
        // would leave a keyboard without Menu's key with no key that opens the window.
        if (retired_ && now[0] == was[0]) return Change::none;
        // Menu moved without a press (Default keys, F.A.P.S's own by right-click, two actions swapping) is on a key
        // the player may not have: retired, it is on again. On, it stays on, and at later starts too, though the files
        // have a key by then.
        const auto change = retired_ ? Change::back : stays_ == Stays::no ? Change::kept : Change::none;
        if (retired_) stays_ = Stays::menuMoved;
        else if (stays_ == Stays::no) stays_ = Stays::otherKey;
        retired_ = false;
        why_ = Why::none;
        return change;
    }
    // Settings turns it on again. Not while an action has that key, nor when the files say there is none. True when
    // that turned it on: the mark is to be kept, and it is on at later starts too, whatever keys are set, until it
    // retires again.
    bool turnOn(const Set& keys) {
        if (!key_ || !retired_ || holder(keys) >= 0) return false;
        retired_ = false;
        stays_ = Stays::turnedOn;
        why_ = Why::none;
        return true;
    }

    // The line on screen at start, while it is on: the window's key, and the key for a keyboard without it. Empty
    // otherwise: nothing is said of a key F.A.P.S doesn't read.
    std::string hint(const Set& keys) const {
        if (state(keys) != State::on) return {};
        return TR_SAY("{key} opens F.A.P.S. No such key on your keyboard? {emergency} opens it too.", lang::inner("key", name(keys[0])), lang::inner("emergency", name(key_)));
    }
    // Settings' line beside the keys.
    std::string status(const Set& keys) const {
        const auto key = lang::inner("key", name(key_));
        switch (state(keys)) {
        case State::on: return TR_SAY("Emergency key: {key}, on", key);
        case State::retired: return TR_SAY("Emergency key: {key}, retired", key);
        // Translators: {action} is one of F.A.P.S's keys by its name: "Play".
        case State::taken: return TR_SAY("Emergency key: none ({key} is {action}'s key)", key, holderIn(keys));
        // Translators: {file} is FAPS.ini or Settings.ini.
        default: return TR_SAY("Emergency key: none (off in {file})", {"file", offIn_});
        }
    }
    // For FAPS.log, at start and whenever it changes.
    std::string told(const Set& keys) const {
        switch (state(keys)) {
        case State::on: {
            const char* how = stays_ == Stays::turnedOn    ? " again (turned on by the player)"
                              : stays_ == Stays::menuMoved ? " again (Menu's key was changed without being pressed)"
                              : stays_ == Stays::otherKey  ? " still (a key was set, but not Menu's)"
                              : stays_ == Stays::marked    ? " (Settings.ini's EmergencyRetired=0 keeps it on)"
                                                           : "";
            return "The emergency key, " + name(key_) + ", is on" + how + ": it opens F.A.P.S until Menu is given a key or F.A.P.S is opened with " +
                   name(keys[0]) + ".";
        }
        case State::retired: {
            const char* reason = why_ == Why::menuSet     ? "Menu was given a key"
                                 : why_ == Why::ownKey    ? "F.A.P.S was opened with its own key"
                                 : why_ == Why::setBefore ? "keys were set already"
                                                          : "Settings.ini's EmergencyRetired says so";
            return "The emergency key, " + name(key_) + ", is retired (" + reason + "): F.A.P.S doesn't read it, so another mod can have it.";
        }
        case State::taken:
            return "No emergency key: " + name(key_) + " is " + actions[static_cast<std::size_t>(holder(keys))].name + "'s key.";
        default: return std::string("No emergency key: Emergency is empty or 0 in ") + offIn_ + "'s [Keys].";
        }
    }
    // What Settings says above its keys when the window was opened with the emergency key. While it is on: what to
    // do, and when it stops. Given to another action since, it opens the window no more while Menu is still on a key
    // the player hasn't been seen to press: a warning (`urgent`), as closing the window now could leave no key that
    // opens it. Empty otherwise: retired, or Menu's own key now, the player has a key that opens the window.
    std::string advice(const Set& keys, bool& urgent) const {
        urgent = false;
        const auto now = state(keys);
        if (now == State::on)
            return TR_SAY("You opened F.A.P.S with {key}, its emergency key. Click Menu's key below, then press a key your keyboard has. {key} stops opening F.A.P.S once you give Menu a key here, or open F.A.P.S with Menu's key.",
                          lang::inner("key", name(key_)));
        const int has = holder(keys);
        if (now != State::taken || has == 0) return {};
        urgent = true;
        // Translators: {action} is one of F.A.P.S's keys by its name: "Play".
        return TR_SAY("{key} is {action}'s key now, so it no longer opens F.A.P.S. Menu's key is {menu}: if your keyboard doesn't have it, give Menu a key before you close this window.",
                      lang::inner("key", name(key_)), holderIn(keys), lang::inner("menu", name(keys[0])));
    }
    // Added to what Settings says of a change of keys that brought it back on (Change::back), so the player knows the
    // key opens the window again. Short, to stay on the line of what it is added to: the line under the keys, and its
    // tooltip, say the rest. Empty unless it is on.
    std::string backNote(const Set& keys) const {
        if (state(keys) != State::on) return {};
        return " " + TR_SAY("{key} opens F.A.P.S again.", lang::inner("key", name(key_)));
    }

private:
    // The name of the action that has the emergency key as its own.
    lang::Value holderIn(const Set& keys) const { return lang::inner("action", actions[static_cast<std::size_t>(holder(keys))].name); }

    bool retire(Why why) {
        if (retired_) return false;
        retired_ = true;
        stays_ = Stays::no;
        why_ = why;
        return true;
    }

    int key_ = emergencyMade;
    const char* offIn_ = "FAPS.ini";  // the file that says there is none
    bool retired_ = false;
    Stays stays_ = Stays::no;  // on, whatever keys the files have: Settings.ini's mark is 0
    Why why_ = Why::none;
};

// ---- What the Camera key steps through ---------------------------------------------------------------------------
// The free camera, or first person through one of the scene's roles: the Camera key steps through them, and the Play
// window's View list chooses between the same (ui/menu.cpp). Apart from the windows, so it is checked alone.

// A role of the scene, as the choice sees it: its name, whether somebody who can be looked through is cast in it, and
// whether that is the player.
struct ViewRole {
    std::string name;
    bool cast = false, player = false;
};

// The role a view is through, from 0, for what the player chose (`chosen`: 0 their own role, N the scene's role N):
// that role while the scene has it, else the one the player is cast in, else the first with anyone in it, else the
// first. -1 with no roles at all.
inline int viewedRole(const std::vector<ViewRole>& roles, int chosen) {
    if (chosen >= 1 && static_cast<std::size_t>(chosen) <= roles.size()) return chosen - 1;
    for (std::size_t i = 0; i < roles.size(); ++i)
        if (roles[i].cast && roles[i].player) return static_cast<int>(i);
    for (std::size_t i = 0; i < roles.size(); ++i)
        if (roles[i].cast) return static_cast<int>(i);
    return roles.empty() ? -1 : 0;
}

// What is kept for a role chosen (from 0): the player's own role as 0, not by its number, so the next pack's view is
// the player's own again; any other by its number from 1.
inline int chosenFor(const std::vector<ViewRole>& roles, int role) {
    if (role < 0 || static_cast<std::size_t>(role) >= roles.size()) return 0;
    return roles[static_cast<std::size_t>(role)].player ? 0 : role + 1;
}

// The roles the Camera key steps through, in its order: the player's own first, then the others with someone in them
// as the pack lists them. A role with nobody in it is passed over.
inline std::vector<int> viewOrder(const std::vector<ViewRole>& roles) {
    std::vector<int> order;
    for (std::size_t i = 0; i < roles.size(); ++i)
        if (roles[i].cast && roles[i].player) order.push_back(static_cast<int>(i));
    for (std::size_t i = 0; i < roles.size(); ++i)
        if (roles[i].cast && !roles[i].player) order.push_back(static_cast<int>(i));
    return order;
}

// The view the Camera key goes to next: a role from 0, or -1 for the free camera. From the free camera, the first
// role in its order; from a role in it, the one after, and after the last the free camera; from a role that is not in
// it (nobody cast there now), the first again. With nobody to look through at all it is the free camera.
inline int nextView(const std::vector<ViewRole>& roles, bool firstPerson, int chosen) {
    const auto order = viewOrder(roles);
    std::size_t at = order.size();
    if (firstPerson) {
        const int viewed = viewedRole(roles, chosen);
        for (std::size_t i = 0; i < order.size(); ++i)
            if (order[i] == viewed) at = i;
    }
    const std::size_t next = at == order.size() ? 0 : at + 1;
    return next < order.size() ? order[next] : -1;
}

// The Camera key changes the view only while there is one of F.A.P.S's to change: a scene filmed with the free
// camera, and that camera with the view. Without - no scene, the free camera off, or its way into the game not there
// on this game version - a press does nothing, and switches nothing on for a scene that would never be filmed.
constexpr bool cameraKeyActs(bool performing, bool freeCamera, bool hasView) { return performing && freeCamera && hasView; }

// A middle click looks straight ahead again only while first person has the view and every window of F.A.P.S's is put
// away: with one open, the middle button is the Studio's own.
constexpr bool middleClickRecentres(bool anyWindowOpen, bool firstPersonHasView) { return !anyWindowOpen && firstPersonHasView; }

// Ctrl held over the Studio is the start of one of its shortcuts (Ctrl+C, Ctrl+S, Ctrl+Z...), not the camera's way
// down, and the letter with it is not a way to fly. With the right button held the player is flying: Ctrl is down again.
constexpr bool ctrlIsForStudio(bool studioOpen, bool ctrlHeld, bool lookingAround) { return studioOpen && ctrlHeld && !lookingAround; }

}  // namespace faps::keys
