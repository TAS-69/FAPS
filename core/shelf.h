#pragma once

#include "json.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The player's own say on their packs: what they have chosen for one pack rather than for all of them. Kept beside the
// library (bin64\FAPS\Library.json) by each pack's id, never in a pack, so packs and their exports never change and a
// pack shared with someone else carries none of it. A pack has values by name, each a switch, a number, a text or a
// list of texts. Whoever keeps values here names them after itself ("mmdCamera.offset"); the shelf neither knows nor
// checks what they mean, so something added later - the player's own tags, favourites, when a pack was last played -
// keeps its values here too without the file changing shape. And what it does not know, it keeps: a name written by a
// later version, a value of a kind it has no word for, anything else in the file, is read, held and written back.
namespace faps::shelf {

struct Shelf {
    // The file's format as read; written back no lower, so a later version's file is not marked down.
    int format = 1;
    // Pack id -> its values, in the order they were first set, each as the file has it.
    std::map<std::string, std::vector<std::pair<std::string, json::Value>>> packs;
    // Everything else at the top of the file, kept as it came.
    std::vector<std::pair<std::string, json::Value>> rest;
};

// A pack's value by name, when it has one and it is of that kind. A number may be whole or have a fraction.
bool has(const Shelf& shelf, const std::string& pack, const std::string& name);
bool flag(const Shelf& shelf, const std::string& pack, const std::string& name, bool& value);
bool number(const Shelf& shelf, const std::string& pack, const std::string& name, double& value);
bool text(const Shelf& shelf, const std::string& pack, const std::string& name, std::string& value);
bool list(const Shelf& shelf, const std::string& pack, const std::string& name, std::vector<std::string>& value);

// Sets one, in place of whatever that pack had under the name. False, and nothing kept, for a pack without an id, a
// value without a name, or a number that is none (not finite).
bool setFlag(Shelf& shelf, const std::string& pack, const std::string& name, bool value);
bool setNumber(Shelf& shelf, const std::string& pack, const std::string& name, double value);
bool setText(Shelf& shelf, const std::string& pack, const std::string& name, const std::string& value);
bool setList(Shelf& shelf, const std::string& pack, const std::string& name, const std::vector<std::string>& value);
// Takes one away. A pack left with nothing is taken off the shelf. False when it was not there.
bool clear(Shelf& shelf, const std::string& pack, const std::string& name);
// Takes away every value of a pack whose name begins with `prefix` ("mmdCamera."): all one feature keeps for it. How
// many went.
int clearAll(Shelf& shelf, const std::string& pack, const std::string& prefix);

// To Library.json, a pack to a line.
std::string write(const Shelf& shelf);
// And from it, tolerantly: an entry that makes no sense (a pack without an id, one that is not a set of values) is
// passed over and the rest is read. False when the text is no shelf at all (not JSON, or not a JSON object): `shelf`
// is then empty, and whoever reads the file can put it aside rather than write over it.
bool read(const std::string& text, Shelf& shelf);

// ---- The player's own small files ----------------------------------------------------------------------
// Library.json, and Folders.json beside it (core/folders.h): each a set of named values, in one short file that holds
// what the player chose for every pack. So such a file is never written over unread: one that is there but cannot be
// had just now is not one that is not there.

// Whether a text is a set of named values at all (a JSON object), as every such file is; one cut short is not.
bool whole(const std::string& text);

// Takes what a file holds: a whole one's text, or an empty one where there is no file yet or nothing in it - what is
// held is then empty.
using Take = std::function<void(const std::string& text)>;
enum class Loaded {
    read,     // read; or there is no file yet, and there is nothing in it
    empty,    // there, with nothing in it: another program may have only just begun to write it
    damaged,  // there, and not whole: put aside, every byte of it, under the first name of asideOf's that is free
    held,     // there, but it could not be opened, read through, or put aside: another program has it, or it is blocked.
              // Nothing was given to `take`. Try again later, and write nothing until it has been read
    cut,      // there, and not whole, and left where it is because the caller asked for that (`leave`): as with `held`
              // nothing was given to `take`
};
// `aside`: where a damaged one was put. `leave`: one that is not whole is not put aside yet, only told of (`cut`):
// another program may be in the middle of writing it.
Loaded load(const std::filesystem::path& file, const Take& take, std::filesystem::path* aside = nullptr, bool leave = false);
// Where a file that is none is put aside: Library.json as Library.damaged.json, and the `number`th after that as
// Library.damaged-2.json and so on: the first is the one with the most in it, so a later one never takes its place.
std::filesystem::path asideOf(const std::filesystem::path& file, int number = 1);
// Writes a file whole: to one beside it (its name with .tmp), which then takes its place, so it is never left half
// written. False when that could not be done - its folder cannot be made or written in, the file is read-only, or
// another program has it open: the file is then as it was, nothing is left beside it, and it is worth trying again
// later.
bool save(const std::filesystem::path& file, const std::string& text);

// Keeps one such file for whoever holds what is in it: reads it as it is first asked for, and again and again while it
// cannot be had; writes it only once it has been read; and tries a write that did not go through again.
class Keeper {
public:
    // `take`: what is read. `give`: what to write. `tell`: a line for the log.
    Keeper(std::filesystem::path file, Take take, std::function<std::string()> give, std::function<void(const std::string& line)> tell);
    // Before what it holds is used: the first time, the file is read. Whether it has been: until then what is held is
    // empty and says nothing of the file, and nothing may be changed in it.
    bool ask();
    // What is held was changed: written now, or, when that does not go through, a little later (frame).
    void save();
    // A change is not in the file yet.
    bool unsaved() const { return unsaved_; }
    // Each frame: a file still to be read, or a change still to be written, is tried again once its wait is over.
    void frame();
    // How often the file has been tried so far, for reading or writing.
    int tries() const { return tries_; }
    // The file was damaged and what is held started afresh: where the file as it was is kept. Empty: nothing of the kind.
    const std::filesystem::path& setAside() const { return setAside_; }

    // Frames waited before the first new try, half a second's worth; twice as many after each that fails, ten seconds'
    // worth at the most.
    static constexpr int firstWait = 30, longestWait = 600;
    // An empty file, and one that is not whole, is taken for a held one the first few times: a program that writes a
    // file straight into its place empties it first, and has written half of it in between. After a second and a half
    // it is an empty file, or a damaged one. Put aside at once, a file caught half written was finished under its new
    // name: the player's values ended up whole in the damaged file, and missing from the real one.
    static constexpr int emptyTries = 3;

private:
    void load();

    std::filesystem::path file_, setAside_;
    Take take_;
    std::function<std::string()> give_;
    std::function<void(const std::string&)> tell_;
    bool asked_ = false, read_ = false, unsaved_ = false;
    int waited_ = 0, wait_ = firstWait, tries_ = 0, empties_ = 0;
    bool toldHeld_ = false, toldUnsaved_ = false;  // told once, until it works again
};

}
