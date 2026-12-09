#pragma once

#include <map>
#include <string>
#include <vector>

// The player's own folders for their packs, in the Play window and the Studio: kept beside the library
// (bin64\FAPS\Folders.json), never in a pack, so packs and their exports never change. A folder is named by its path from
// the top, its names joined by "/" ("Dances/Slow"); a pack is in one folder or none, by its id.
namespace faps::folders {

struct Library {
    std::vector<std::string> folders;          // every folder's path, parents before their folders
    std::map<std::string, std::string> packs;  // pack id -> the folder it's in
};

// A folder's name as given, tidied: no "/", no spaces at either end, 48 characters at most. Empty when nothing is left.
std::string tidyName(const std::string& name);
// A folder's own name, and the folder it's in ("" at the top).
std::string nameOf(const std::string& path);
std::string parentOf(const std::string& path);
bool exists(const Library& library, const std::string& path);

// A new folder in `parent` ("" for the top), named `name` - or "name 2", "name 3"... when one is there already. Its path in
// `made`. False when the name is empty or the parent isn't there.
bool add(Library& library, const std::string& parent, const std::string& name, std::string& made);
// A folder named again: its folders and packs go with it. False when it isn't there, the name is empty or taken.
bool rename(Library& library, const std::string& path, const std::string& name, std::string& renamed);
// A folder and the folders in it gone; their packs are in no folder again (they stay in the library).
bool remove(Library& library, const std::string& path);
// A pack put in a folder ("" for none). False when the folder isn't there.
bool move(Library& library, const std::string& pack, const std::string& path);
// The folder a pack is in ("" for none).
std::string folderOf(const Library& library, const std::string& pack);
// The folders directly in `parent` ("" for the top), by name.
std::vector<std::string> children(const Library& library, const std::string& parent);
// Whether `path` is `folder` or inside it.
bool within(const std::string& path, const std::string& folder);

// To and from Folders.json. A file that can't be read gives an empty library.
std::string write(const Library& library);
Library read(const std::string& text);

}
