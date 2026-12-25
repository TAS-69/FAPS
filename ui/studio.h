#pragma once

#include "../core/folders.h"
#include "../core/lang.h"
#include "../game/library.h"
#include "../game/stage.h"

#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <vector>

#include <imgui.h>

namespace faps::edits { struct Ref; }

// What the windows share.
namespace faps::ui {

// Text in any script can be drawn: characters beyond the interface's own fonts (an MMD file's Japanese name) come from
// Windows' fonts for them, once noted here; the fonts are rebuilt with them before the next frame. Packs in the library,
// messages and typed text are noted as they come.
void noteText(const std::string& text);
void notePack(const Pack& pack);
// The same for F.A.P.S's own words that are not in the language's table, such as the languages' names.
void noteWords(const std::string& text);

struct Studio {
    float scale = 1.f;
    ImFont* body = nullptr;
    ImFont* title = nullptr;
    ImFont* strong = nullptr;

    std::vector<library::Item> items;
    std::filesystem::path chosen;        // the pack being played or edited
    Pack draft;                          // that pack as edited
    bool mainOpen = false, playOpen = false, studioOpen = false, settingsOpen = false;
    bool anyOpen() const { return mainOpen || playOpen || studioOpen || settingsOpen; }

    std::vector<Character> nearby;
    std::vector<std::uintptr_t> cast;    // per role
    std::vector<bool> picked;            // per role: chosen in the cast list, not filled in
    std::vector<std::string> castAs;     // per role: whose body the one filled in had when they were cast
    std::vector<std::uint32_t> castKey;  // per role: the game's key for the character cast, to follow them to a new actor
    std::vector<unsigned long long> castLostAt;  // per role: when the character cast dropped out of the lists
    stage::Status scene;

    std::future<library::Result> job;    // an import, one at a time
    std::string jobName;                 // in English, as the message: drawn with lang::shown
    Pack jobPack;                        // the pack on show as the job began: what it added is what its result has beyond this
    std::string message;
    bool messageBad = false;
    bool messageKept = false;            // it is said nowhere else: what an import left out, say
    double messageFor = 0.;              // seconds it has been on show (ageMessage)

    std::vector<Pack> undo, redo;
    bool dirty = false;
    double savedAt = 0.;
    // The chosen pack's file would not take its edits (read-only, or open in another program); and packs left like that, as
    // they were edited, until their files do. Tried again later and later (saveFrame).
    bool stuck = false;
    std::map<std::filesystem::path, Pack> unsaved;
    unsigned long long tryAt = 0, tryWait = 0;
    unsigned reads = 0;                  // one more each time a pack is taken from the library: what was under way was of the one before
    unsigned changes = 0;                // one more with each change

    // In English, made with TR_SAY where it has values (core/lang.h): it is put into the player's language as it is drawn.
    void say(std::string text, bool bad = false) {
        noteText(text);
        message = std::move(text);
        messageBad = bad;
        messageKept = false;
        messageFor = 0.;
    }
    // Each frame that a window shows the message: one that only says what was done goes once it has had time to be read.
    // What went wrong, and what an import has to say, stays until something else is said. `seconds`: since the last frame,
    // which after the windows were away is all the time they were; only what was on show counts.
    void ageMessage(double seconds) {
        if (message.empty() || messageBad || messageKept) return;
        messageFor += (std::min)(seconds, .1);
        if (messageFor > 15. + .1 * static_cast<double>(message.size())) message.clear();
    }
    void refresh();
    void choose(const std::filesystem::path& folder);
    void remember();      // before a change, for undo
    void changed();       // after one: plays and saves it
    bool save();          // whether the pack's file has all of it now
    void saveFrame();     // each frame: writes what was changed a moment ago, and what could not be written before
    void back(bool forward);
    void start(std::string name, std::function<library::Result()> work);
    bool busy() const { return job.valid(); }
    void play(double from = -1.);
    void openScene();     // opens the scene without playing, for scrubbing
    stage::Cast castOf(std::size_t role) const;
    void fillCast();
};
Studio& studio();

// Asks for files on a thread of its own; the result comes back through `done` on the render thread.
void pickFiles(const wchar_t* title, const wchar_t* label, const wchar_t* patterns, bool several,
               std::function<void(std::vector<std::filesystem::path>)> done);
void pollPickers();
bool picking();

bool inputText(const char* label, std::string& value, const char* hint = nullptr);
void tip(const char* text);

// The player's own folders for their packs (core/folders.h), kept in bin64\FAPS\Folders.json, never in a pack.
folders::Library& packFolders();
void savePackFolders();
// The key a pack is filed by: its id, or its folder's name for a pack without one.
std::string packKey(const library::Item& item);

// What stays said for as long as it is so, not for one message: edits a pack's file would not take, and - till the player
// has seen it - that Library.json or Folders.json was damaged.
void unsavedPacks();
void damagedFiles();

void drawStudio();
// How large a pack not looked at before is first drawn on the timeline, in pixels a second; 0, as large as suits its length.
// The tests that drag by pixels want sixty.
extern double timelineOpensAt;
// What is selected on the timeline, the last of it what the controls under it are for.
const std::vector<edits::Ref>& selectedInStudio();

}
