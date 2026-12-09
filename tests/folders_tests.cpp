// The player's own folders for their packs (core/folders.h): made, nested, named again, removed, packs moved in and out,
// and kept in Folders.json - never in a pack.
#include "../core/folders.h"

#include <cstdio>
#include <string>

using namespace faps::folders;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
}

int main() {
    Library lib;
    std::string made, slow, again;
    check(add(lib, "", "  Dances ", made) && made == "Dances", "a folder at the top, its name tidied");
    check(add(lib, "Dances", "Slow", slow) && slow == "Dances/Slow", "a folder inside it");
    check(!add(lib, "Nowhere", "X", again), "not inside a folder that isn't there");
    check(!add(lib, "", "  /  ", again), "not without a name");
    check(add(lib, "", "Dances", again) && again == "Dances 2", "a name taken: \"Dances 2\"");
    check(add(lib, "", "a/b\\c", again) && again == "abc", "slashes are taken out of a name");
    check(tidyName(std::string(60, 'x')).size() == 48, "names are 48 characters at most");
    check(children(lib, "").size() == 3 && children(lib, "Dances").size() == 1, "each folder's folders");

    check(move(lib, "pack-one", "Dances/Slow") && folderOf(lib, "pack-one") == "Dances/Slow", "a pack moved into a folder");
    check(move(lib, "pack-two", "Dances") && !move(lib, "pack-three", "Nowhere"), "not into a folder that isn't there");
    check(move(lib, "pack-two", "") && folderOf(lib, "pack-two").empty(), "and back out of any folder");
    move(lib, "pack-two", "Dances");

    std::string renamed;
    check(rename(lib, "Dances", "Moves", renamed) && renamed == "Moves", "a folder named again");
    check(exists(lib, "Moves/Slow") && !exists(lib, "Dances/Slow") && folderOf(lib, "pack-one") == "Moves/Slow" && folderOf(lib, "pack-two") == "Moves",
          "its folders and packs go with it");
    check(!rename(lib, "Moves", "Dances 2", renamed), "not to a name taken");

    const auto text = write(lib);
    const auto back = read(text);
    check(back.folders == lib.folders && back.packs == lib.packs, "Folders.json reads back as written");
    const auto odd = read(R"({"folders":["A/B/C"],"packs":{"p":"A/B","q":"Gone"}})");
    check(odd.folders.size() == 3 && folderOf(odd, "p") == "A/B" && folderOf(odd, "q").empty(), "a hand-edited file: parents put in, packs in folders not there let go");
    check(read("not json").folders.empty(), "a file that can't be read is an empty library");

    check(remove(lib, "Moves") && !exists(lib, "Moves") && !exists(lib, "Moves/Slow"), "a folder removed with the folders in it");
    check(folderOf(lib, "pack-one").empty() && folderOf(lib, "pack-two").empty(), "its packs are in no folder again");
    check(within("A/B", "A") && !within("AB", "A") && within("A", "A"), "inside a folder, by its path");

    std::printf("folders: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
