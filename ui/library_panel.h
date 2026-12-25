#pragma once

#include "../core/cast.h"
#include "../core/catalogue.h"
#include "../core/shelf.h"
#include "../game/library.h"

#include <filesystem>
#include <string>
#include <vector>

// The Play window's library: its search and filters, the tabs, the player's folders and the list, and beside it what a
// player keeps for a pack: favourites, tags of their own, whose it is. core/catalogue.h does the sorting and filtering;
// here it is drawn and the player's clicks are kept on their shelf (Library.json), never in a pack. The one exception is a
// pack they have said is their own: rules they had set for it go into it then (sayMine).
namespace faps::ui {

// ---- The player's two files, which the Play window holds --------------------------------------------------

struct PanelFiles {
    shelf::Shelf& (*shelf)() = nullptr;         // what Library.json holds
    shelf::Keeper& (*shelfFile)() = nullptr;    // and the file itself
    shelf::Keeper& (*foldersFile)() = nullptr;  // Folders.json's; what it holds is packFolders (ui/studio.h)
};
// Once, before anything here is drawn or called.
void setPanelFiles(const PanelFiles& files);

// ---- What the Play window calls --------------------------------------------------------------------------

// From the search box down to the end of the list.
void libraryPanel();
// The chosen pack's name, and at the end of the same line whether it is a favourite, and its tags.
void packTitle();
// Under it: the tags its author and the player gave it, when it has any.
void packDetails();
// Under the Play button, so that it never pushes it down: when the pack came and when it was last played.
void packHistory();
// Each frame, whichever window is open, or none: counts a scene played, and notes what waited for Library.json.
void libraryFrame();

// The library was read again (Studio::refresh), or one pack in it was saved (Studio::save).
void libraryRead();
void librarySaved(const std::filesystem::path& folder);

// A pack came into the library. Before the library is read again, so a job that only changed a pack already there (a clip
// added, an export) is told from one that made it.
enum class Arrival {
    made,       // imported, or made with New: the player's own
    installed,  // from a .fapspack: someone else's, unless it is known to be the player's
    unsure,     // nobody can say here
};
void libraryArrived(const library::Result& result, Arrival how);
// Takes out the search and the filters that would keep a pack out of the list, and scrolls the list to it.
void showInLibrary(const std::filesystem::path& folder);

// ---- For the cast panel and the Studio -------------------------------------------------------------------

// Whether what the player keeps for a pack can be changed now: Library.json has been read. Says why not when it has not.
bool shelfReady();
// Whether something the player changed is not in Library.json yet, because the file cannot be written; and the line that says
// so, while it is so. What was changed holds until the game closes.
bool shelfUnwritten();
void shelfLine();
// What the player keeps, once Library.json has been read; null until then.
shelf::Shelf* panelShelf();
// Something the shelf holds for a pack was changed: written, and the list brought level.
void shelfChanged(const std::string& key);
// Whose a pack in the library is, for its rules (core/cast.h).
cast::From packFrom(const std::filesystem::path& folder);
// The player says packs are their own, or that they are not after all. Said to be theirs, the rules they had set for its
// parts are put into the pack, as setRule has it.
void sayMine(const std::vector<std::filesystem::path>& folders, bool mine);
// Asks first whether they are, in the Play window, and says so for them on a yes. One signed name stands for every pack that
// has it: how many others count as the player's from then on (signedAlike, by the packs' folders) is part of the question.
void askMine(const std::vector<std::filesystem::path>& folders);
int signedAlike(const std::vector<std::string>& folders);
const catalogue::Catalogue& libraryCatalogue();
// A text cut to a width in the font drawn now, with three dots where it was.
std::string cutToFit(const std::string& text, float width);
// Right after a popup is begun: one that has grown since it was opened (a cast saved in it, people to choose from) moves up
// rather than off the foot of the screen. ImGui finds a popup its place only once, as it opens.
void keepOnScreen();

}
