// The player's own say on their packs (core/shelf.h): a value kept for one pack and read back, of each kind; one pack's
// values never another's; what the shelf does not know kept as it came; and a file that is damaged, or was edited by
// hand into something odd, read as far as it makes sense - kept in Library.json, never in a pack. Then the file itself:
// read and written whole, never written over while another program has it, and nothing left beside it; and its keeper,
// which Folders.json is kept by too: when it reads, when it waits, when it tries again, and what it says of it.
#include <windows.h>

#include "../core/shelf.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using namespace faps;
using namespace faps::shelf;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
// The shelf in its file, as the window has it.
Loaded load(const std::filesystem::path& file, Shelf& shelf) {
    return faps::shelf::load(file, [&](const std::string& text) { read(text, shelf); });
}
bool save(const std::filesystem::path& file, const Shelf& shelf) { return faps::shelf::save(file, write(shelf)); }
}

int main() {
    Shelf made;
    bool on = false;
    double amount = 0.;
    std::string word;
    std::vector<std::string> words;

    // ---- A value of each kind, for one pack ----
    check(!has(made, "dance-one", "mmdCamera.correct") && !flag(made, "dance-one", "mmdCamera.correct", on), "a pack starts with no say of its own");
    check(setFlag(made, "dance-one", "mmdCamera.correct", true) && flag(made, "dance-one", "mmdCamera.correct", on) && on, "a switch kept for a pack");
    check(setNumber(made, "dance-one", "mmdCamera.offset", -12.5) && number(made, "dance-one", "mmdCamera.offset", amount) && amount == -12.5,
          "a number kept for a pack, fraction and all");
    check(setText(made, "dance-one", "note", u8"\"Quoted\" \\ and\na second line, 右手グー") && text(made, "dance-one", "note", word) &&
              word == u8"\"Quoted\" \\ and\na second line, 右手グー",
          "a text kept for a pack");
    check(setList(made, "dance-one", "tags", {"slow", "two dancers"}) && list(made, "dance-one", "tags", words) && words.size() == 2 && words[1] == "two dancers",
          "a list of texts kept for a pack");
    check(setFlag(made, "dance-one", "mmdCamera.correct", false) && flag(made, "dance-one", "mmdCamera.correct", on) && !on && made.packs["dance-one"].size() == 4,
          "set again, a value takes the place of the one before");
    // A value is of the kind it was set as, and of no other.
    check(!number(made, "dance-one", "mmdCamera.correct", amount) && !flag(made, "dance-one", "mmdCamera.offset", on) && !text(made, "dance-one", "tags", word) &&
              !list(made, "dance-one", "note", words) && amount == -12.5,
          "a value read as another kind is not there, and what was asked into is left alone");
    check(!setFlag(made, "", "x", true) && !setNumber(made, "dance-one", "", 1.) && made.packs.size() == 1, "nothing is kept for a pack without an id, or under no name");
    check(!setNumber(made, "dance-one", "bad", std::numeric_limits<double>::quiet_NaN()) && !setNumber(made, "dance-one", "bad", std::numeric_limits<double>::infinity()) &&
              !has(made, "dance-one", "bad"),
          "a number that is none is not kept");

    // ---- Another pack's values are its own ----
    check(setFlag(made, "dance-two", "mmdCamera.correct", true) && setNumber(made, "dance-two", "mmdCamera.offset", 30.) && setFlag(made, "dance-two", "favourite", true),
          "a second pack takes values under the same names");
    check(flag(made, "dance-one", "mmdCamera.correct", on) && !on && number(made, "dance-one", "mmdCamera.offset", amount) && amount == -12.5,
          "and the first pack's are untouched");
    check(clearAll(made, "dance-two", "mmdCamera.") == 2 && !has(made, "dance-two", "mmdCamera.correct") && has(made, "dance-two", "favourite"),
          "all one feature keeps for a pack is taken away together, and nothing else of that pack");
    check(has(made, "dance-one", "mmdCamera.offset") && has(made, "dance-one", "mmdCamera.correct"), "nor anything of another pack");
    check(clear(made, "dance-two", "favourite") && !made.packs.count("dance-two"), "a pack left with nothing is taken off the shelf");
    check(!clear(made, "dance-two", "favourite") && !clear(made, "dance-one", "nothing") && clearAll(made, "nobody", "mmdCamera.") == 0, "taking away what is not there takes nothing away");

    // ---- To the file and back ----
    setNumber(made, "folder:My dance", "lastPlayed", 1798000000.);
    setNumber(made, "dance-one", "third", 1. / 3.);
    const auto written = write(made);
    Shelf back;
    check(read(written, back), "Library.json reads back");
    check(back.packs.size() == 2 && flag(back, "dance-one", "mmdCamera.correct", on) && !on && number(back, "dance-one", "mmdCamera.offset", amount) && amount == -12.5 &&
              text(back, "dance-one", "note", word) && word == u8"\"Quoted\" \\ and\na second line, 右手グー" && list(back, "dance-one", "tags", words) && words.size() == 2 &&
              words[0] == "slow" && number(back, "folder:My dance", "lastPlayed", amount) && amount == 1798000000. && number(back, "dance-one", "third", amount) &&
              amount == 1. / 3.,
          "every value comes back as it was kept: switches, numbers to the last digit, texts and lists");
    check(write(back) == written, "and written again, the file is the same");
    check(written.find("\"lastPlayed\":1798000000}") != written.npos, "a whole number is written as one");

    // ---- What the shelf does not know, it keeps ----
    const std::string later = R"({"format":3,"theme":{"colour":"teal","sizes":[1,2.5,null]},"packs":{)"
                              R"("dance-one":{"mmdCamera.correct":true,"rating":{"stars":4,"by":["me"]},"playCount":17,"nothing":null},)"
                              R"("dance-two":{"savedCast":[{"role":1,"who":"Damiane"}]}},"recent":["dance-two","dance-one"]})";
    Shelf newer;
    check(read(later, newer) && newer.format == 3 && newer.rest.size() == 2 && newer.packs.size() == 2, "a later version's file reads");
    check(setNumber(newer, "dance-one", "mmdCamera.offset", 8.) && setFlag(newer, "dance-three", "mmdCamera.correct", true), "values are set in it");
    Shelf again;
    check(read(write(newer), again), "and it reads back");
    const auto keptAs = [&](const char* pack, const char* name, json::Value::Type type) {
        const auto found = again.packs.find(pack);
        if (found == again.packs.end()) return false;
        for (const auto& [key, value] : found->second)
            if (key == name) return value.type == type;
        return false;
    };
    check(again.format == 3, "its format is not marked down");
    check(again.rest.size() == 2 && again.rest[0].first == "theme" && again.rest[0].second.isObject() && again.rest[0].second.object.size() == 2 &&
              again.rest[0].second.object[1].second.array.size() == 3 && again.rest[0].second.object[1].second.array[1].number == 2.5 &&
              again.rest[0].second.object[1].second.array[2].isNull() && again.rest[1].first == "recent" && again.rest[1].second.array.size() == 2,
          "what else the file holds at its top is kept as it came");
    check(keptAs("dance-one", "rating", json::Value::Type::object) && keptAs("dance-one", "nothing", json::Value::Type::null) && number(again, "dance-one", "playCount", amount) &&
              amount == 17. && keptAs("dance-two", "savedCast", json::Value::Type::array),
          "and so are a pack's values under names it does not know, of kinds it has no word for");
    check(flag(again, "dance-one", "mmdCamera.correct", on) && on && number(again, "dance-one", "mmdCamera.offset", amount) && amount == 8. &&
              flag(again, "dance-three", "mmdCamera.correct", on) && on,
          "beside what was set");
    check(!list(again, "dance-two", "savedCast", words) && !list(again, "dance-one", "rating", words), "a list of anything but texts is kept, and is no list of texts");

    // ---- A damaged file, and one edited by hand into something odd ----
    Shelf none;
    setFlag(none, "left", "over", true);
    check(!read("", none) && none.packs.empty() && none.rest.empty() && none.format == 1, "an empty file is no shelf: nothing is read, and nothing is left from before");
    check(!read("{\"format\":1,\"packs\":{\"dance-one\":{\"mmdCamera.corr", none) && none.packs.empty(), "a file cut short is no shelf");
    check(!read("not json at all", none) && !read("[1,2,3]", none) && !read("\"packs\"", none), "nor is anything that is not a set of named values");
    Shelf odd;
    check(read(R"({"packs":{"":{"a":true},"p":7,"q":["x"],"r":{"":1,"a":1,"a":2},"s":{}},"format":"one"})", odd), "a file edited by hand into something odd still reads");
    check(odd.packs.size() == 1 && number(odd, "r", "a", amount) && amount == 2. && odd.packs["r"].size() == 1 && odd.format == 1,
          "what makes no sense in it is passed over: a pack without an id, one that is no set of values, a value without a name");
    Shelf wrong;
    check(read(R"({"packs":["dance-one"],"format":0})", wrong) && wrong.packs.empty() && wrong.format == 1, "packs that are no set of packs are none");
    Shelf empty;
    check(read("{}", empty) && empty.packs.empty() && write(empty) == "{\"format\":1,\n\"packs\":{}}\n", "an empty shelf is written as one");

    // ---- The file itself ----
    // Library.json holds every pack's values, so the one thing it must never be is written over unread. Here another
    // program has it open, as a virus scanner, a backup or an editor might at the moment F.A.P.S first asks for it.
    {
        namespace fs = std::filesystem;
        std::error_code ignored;
        const auto dir = fs::temp_directory_path() / L"faps-shelf-test";
        fs::remove_all(dir, ignored);
        const auto file = dir / L"FAPS" / L"Library.json", temporary = dir / L"FAPS" / L"Library.json.tmp", aside = dir / L"FAPS" / L"Library.damaged.json";
        const auto bytes = [](const fs::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto put = [](const fs::path& path, const std::string& text) {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        };
        // Another program's hold on a file: `sharing` 0 lets nobody else open it at all; FILE_SHARE_READ lets it be read
        // but neither written, replaced nor moved.
        const auto hold = [](const fs::path& path, DWORD sharing) {
            return CreateFileW(path.c_str(), GENERIC_READ, sharing, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        };
        check(asideOf(file) == aside, "a damaged Library.json is put aside as Library.damaged.json");

        Shelf mine;
        setFlag(mine, "left", "over", true);
        check(load(file, mine) == Loaded::read && mine.packs.empty() && !fs::exists(dir), "no file yet: an empty shelf, read, and nothing made");
        setFlag(mine, "dance-one", "mmdCamera.correct", true);
        check(save(file, mine) && bytes(file) == write(mine) && !fs::exists(temporary), "saved: its folder made, the file written whole, nothing left beside it");
        Shelf back2;
        check(load(file, back2) == Loaded::read && flag(back2, "dance-one", "mmdCamera.correct", on) && on, "and read back from its file");

        // Someone else's file: another pack's own values and tags, held with no sharing while it is first asked for.
        const std::string theirs = "{\"format\":1,\n\"packs\":{\n\"dance-two\":{\"mmdCamera.correct\":true,\"mmdCamera.offset\":25,\"tags\":[\"slow\",\"duet\"]}\n}}\n";
        put(file, theirs);
        HANDLE held = hold(file, 0);
        check(held != INVALID_HANDLE_VALUE, "the file is held with no sharing");
        Shelf first;
        setFlag(first, "left", "over", true);
        check(load(file, first) == Loaded::held && first.packs.size() == 1 && has(first, "left", "over"), "a file that cannot be opened is held, not absent: nothing is given out as read from it");
        check(!fs::exists(aside), "and it is not put aside as damaged");
        // What must not happen next is a write. Whoever keeps the shelf waits; but even a write tried now leaves the file be.
        setFlag(first, "dance-one", "mmdCamera.correct", true);
        check(!save(file, first), "a write while the file is held does not go through");
        CloseHandle(held);
        check(bytes(file) == theirs && !fs::exists(temporary), "the file is as it was, and no temporary file is left beside it");
        // Let go of, it reads; a value set then goes in beside the other pack's.
        Shelf second;
        check(load(file, second) == Loaded::read && number(second, "dance-two", "mmdCamera.offset", amount) && amount == 25. && list(second, "dance-two", "tags", words) &&
                  words.size() == 2,
              "let go of, the file reads: the other pack's values and tags are there");
        setFlag(second, "dance-one", "mmdCamera.correct", true);
        Shelf third;
        check(save(file, second) && load(file, third) == Loaded::read && has(third, "dance-one", "mmdCamera.correct") && number(third, "dance-two", "mmdCamera.offset", amount) &&
                  amount == 25. && list(third, "dance-two", "tags", words) && words.size() == 2 && !fs::exists(temporary),
              "one pack's value saved: the other pack's are still in the file");

        // Held so that it can be read but not replaced (a program reading it): the save waits, the file is whole.
        const auto before = bytes(file);
        held = hold(file, FILE_SHARE_READ);
        setNumber(third, "dance-one", "mmdCamera.offset", 12.);
        check(held != INVALID_HANDLE_VALUE && !save(file, third) && bytes(file) == before && !fs::exists(temporary),
              "a file being read by another program is not replaced under it: the save fails, the file is as it was, nothing is left beside it");
        CloseHandle(held);
        check(save(file, third) && bytes(file) == write(third) && !fs::exists(temporary), "and tried again once it is let go of, the save goes through");

        // No shelf at all: put aside whole, and the shelf starts empty. One that cannot be put aside is left where it is.
        const std::string cut = "{\"format\":1,\"packs\":{\"dance-one\":{\"mmdCamera.corr";
        put(file, cut);
        held = hold(file, FILE_SHARE_READ);
        Shelf damaged;
        check(held != INVALID_HANDLE_VALUE && load(file, damaged) == Loaded::held && bytes(file) == cut && !fs::exists(aside),
              "a damaged file that cannot be put aside just now stays where it is, to be tried again");
        CloseHandle(held);
        setFlag(damaged, "left", "over", true);
        check(faps::shelf::load(file, [&](const std::string& text) { read(text, damaged); }, nullptr, true) == Loaded::cut && has(damaged, "left", "over") && bytes(file) == cut && !fs::exists(aside),
              "asked to leave a damaged file where it is, it is only told of, and nothing is given out as read from it");
        check(load(file, damaged) == Loaded::damaged && damaged.packs.empty() && !fs::exists(file) && bytes(aside) == cut, "a damaged file is put aside, every byte of it, and the shelf starts empty");
        setFlag(damaged, "dance-three", "favourite", true);
        check(save(file, damaged) && bytes(aside) == cut && bytes(file) == write(damaged), "the new file is written beside the one put aside");
        // A second damaged file does not take the first one's place: that is the one the player had most in. Nor a third.
        for (const int number : {2, 3}) {
            const std::string worse = "{\"packs\":" + std::to_string(number);
            put(file, worse);
            fs::path to;
            check(faps::shelf::load(file, [&](const std::string& text) { read(text, damaged); }, &to) == Loaded::damaged && to == asideOf(file, number) && bytes(to) == worse &&
                      bytes(aside) == cut && !fs::exists(file),
                  number == 2 ? "a second damaged file is put aside beside the first, which stays as it was" : "and a third beside both");
        }
        check(asideOf(file, 2).filename() == L"Library.damaged-2.json", "the second goes by the name Library.damaged-2.json");
        // An empty file has nothing to lose and is no damage: told apart from both, and left alone.
        put(file, "");
        Shelf nothing;
        setFlag(nothing, "left", "over", true);
        check(load(file, nothing) == Loaded::empty && nothing.packs.empty() && fs::exists(file) && bytes(aside) == cut, "an empty file is an empty shelf, not a damaged one");
        // Something that is no file in its place is not written over either.
        fs::remove(file, ignored);
        fs::create_directories(file, ignored);
        check(load(file, nothing) == Loaded::held && !save(file, mine) && fs::is_directory(file) && !fs::exists(temporary), "a folder in the file's place is neither read nor written over");
        // A read-only file reads, is not written over, and is written once it no longer is.
        fs::remove_all(file, ignored);
        put(file, theirs);
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
        check(load(file, nothing) == Loaded::read && nothing.packs.size() == 1 && !save(file, mine) && bytes(file) == theirs && !fs::exists(temporary),
              "a read-only file is read and not written over, and nothing is left beside it");
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
        check(save(file, mine) && bytes(file) == write(mine), "and written once it is not read-only any more");
        check(whole(theirs) && whole("{}") && !whole("") && !whole(cut) && !whole("[1]") && !whole("7"), "a set of named values is whole; a file cut short, or anything else, is not");

        // ---- Its keeper ----
        // What the window goes through: asked before the file is used, told of a change, and given a turn each frame.
        struct Kept {
            Shelf shelf;
            std::vector<std::string> told;
            Keeper keeper;
            explicit Kept(const fs::path& path)
                : keeper(path, [this](const std::string& text) { read(text, shelf); }, [this] { return write(shelf); },
                         [this](const std::string& line) { told.push_back(line); }) {}
            // Frames until something is so, at most so many; -1: it never was.
            int until(int most, const std::function<bool()>& so) {
                for (int frame = 1; frame <= most; ++frame) {
                    keeper.frame();
                    if (so()) return frame;
                }
                return -1;
            }
            bool said(const char* text) const { return !told.empty() && told.back().find(text) != std::string::npos; }
        };
        const auto clear = [&] { fs::remove_all(dir / L"FAPS", ignored); fs::create_directories(dir / L"FAPS", ignored); };
        // Held as it is first asked for. The frames in which it is tried again: half a second on, then twice as long
        // after each, never more than ten seconds. Not every frame: each try opens the file, and the program that has it
        // is not helped by sixty of them a second.
        {
            clear();
            put(file, theirs);
            held = hold(file, 0);
            Kept k(file);
            for (int i = 0; i < 100; ++i) k.keeper.frame();
            check(k.keeper.tries() == 0, "a file nobody has asked for is not tried");
            check(!k.keeper.ask() && !k.keeper.ask() && k.keeper.tries() == 1 && k.said("cannot be read just now"), "held as it is first asked for: tried once, however often it is asked for, and said");
            std::vector<int> tried;
            for (int frame = 1; frame <= 3000; ++frame) {
                const int was = k.keeper.tries();
                k.keeper.frame();
                if (k.keeper.tries() != was) tried.push_back(frame);
            }
            check(tried == std::vector<int>{30, 90, 210, 450, 930, 1530, 2130, 2730}, "tried again after half a second, then after twice as long each time, ten seconds at the most");
            setFlag(k.shelf, "dance-one", "mmdCamera.correct", true);
            k.keeper.save();
            check(k.told.size() == 1 && !k.keeper.unsaved(), "a change made before the file has been read is not written, and all this is said once");
            CloseHandle(held);
            check(bytes(file) == theirs, "the file is as it was");
            const int read = k.until(600, [&] { return k.keeper.ask(); });
            check(read > 0 && k.shelf.packs.size() == 1 && has(k.shelf, "dance-two", "tags") && k.said("has been read now"), "let go of, it is read within ten seconds, and what it holds is what is held");
            const int after = k.keeper.tries();
            for (int i = 0; i < 2000; ++i) k.keeper.frame();
            check(k.keeper.tries() == after, "read, and with nothing to write, it is not tried again");
            // A write that does not go through.
            held = hold(file, FILE_SHARE_READ);
            setFlag(k.shelf, "dance-one", "mmdCamera.correct", true);
            k.keeper.save();
            check(k.keeper.unsaved() && k.said("could not be written") && bytes(file) == theirs, "a write that does not go through: the change is known not to be saved, and said");
            tried.clear();
            for (int frame = 1; frame <= 500; ++frame) {
                const int was = k.keeper.tries();
                k.keeper.frame();
                if (k.keeper.tries() != was) tried.push_back(frame);
            }
            check(tried == std::vector<int>{30, 90, 210, 450} && k.keeper.unsaved(), "it is tried again as a read is");
            CloseHandle(held);
            const int early = k.until(429, [&] { return !k.keeper.unsaved(); }), through = k.until(1, [&] { return !k.keeper.unsaved(); });
            check(early == -1 && through == 1 && bytes(file) == write(k.shelf) && k.said("has been written now"), "and let go of, it is written at the next try, not before");
            // The wait is short again for the next trouble, and a change made in the middle of a wait goes in at once.
            held = hold(file, FILE_SHARE_READ);
            setNumber(k.shelf, "dance-one", "mmdCamera.offset", 5.);
            k.keeper.save();
            for (int i = 0; i < 100; ++i) k.keeper.frame();
            CloseHandle(held);
            setNumber(k.shelf, "dance-one", "mmdCamera.offset", 6.);
            k.keeper.save();
            check(!k.keeper.unsaved() && bytes(file) == write(k.shelf), "a change made while waiting is tried at once, and takes the earlier one with it");
            held = hold(file, FILE_SHARE_READ);
            k.keeper.save();
            check(k.until(100, [&, was = k.keeper.tries()] { return k.keeper.tries() != was; }) == 30, "after it has worked, the first wait is half a second again");
            CloseHandle(held);
        }
        // No file yet: nothing to wait for.
        {
            clear();
            Kept k(file);
            setFlag(k.shelf, "left", "over", true);
            check(k.keeper.ask() && k.shelf.packs.empty() && k.told.empty() && !fs::exists(file), "no file yet: read at once, nothing said, nothing made");
            setFlag(k.shelf, "dance-one", "favourite", true);
            k.keeper.save();
            check(!k.keeper.unsaved() && bytes(file) == write(k.shelf), "and the first change makes it");
            check(k.keeper.setAside().empty(), "nothing was put aside");
        }
        // An empty file, which a program writing straight into its place leaves for a moment: waited for like a held
        // one, so that what is written there is read, not written over. One that stays empty is taken for what it is.
        {
            clear();
            put(file, "");
            Kept k(file);
            check(!k.keeper.ask() && k.said("empty just now"), "an empty file is waited for at first");
            setFlag(k.shelf, "dance-one", "favourite", true);
            k.keeper.save();
            check(bytes(file).empty(), "and nothing is written into it meanwhile");
            put(file, theirs);
            check(k.until(60, [&] { return k.keeper.ask(); }) == 30 && has(k.shelf, "dance-two", "tags") && !has(k.shelf, "dance-one", "favourite"), "written by the other program, it is read half a second later");
            clear();
            put(file, "");
            Kept stays(file);
            check(!stays.keeper.ask() && stays.until(600, [&] { return stays.keeper.ask(); }) == 90 && stays.shelf.packs.empty(), "one that stays empty is an empty file after a second and a half");
            setFlag(stays.shelf, "dance-one", "favourite", true);
            stays.keeper.save();
            check(!stays.keeper.unsaved() && bytes(file) == write(stays.shelf), "and is written like any other");
            // Held for a while first, then empty: the empty file is waited for all the same.
            clear();
            put(file, theirs);
            held = hold(file, 0);
            Kept late(file);
            late.keeper.ask();
            for (int i = 0; i < 300; ++i) late.keeper.frame();
            CloseHandle(held);
            put(file, "");
            for (int i = 0; i < 240; ++i) late.keeper.frame();
            check(late.keeper.tries() == 5 && !late.keeper.ask(), "empty only after it was held for a while, it is waited for all the same");
        }
        // Not whole: caught half written, perhaps, so it is waited for as an empty one is. Finished by the program at it,
        // it is read, and was never moved from under that program.
        {
            clear();
            put(file, cut);
            Kept k(file);
            check(!k.keeper.ask() && k.said("not whole just now") && bytes(file) == cut && !fs::exists(aside), "a file that is not whole is waited for at first, and left where it is");
            setFlag(k.shelf, "dance-one", "favourite", true);
            k.keeper.save();
            check(bytes(file) == cut, "and nothing is written over it meanwhile");
            put(file, theirs);
            check(k.until(60, [&] { return k.keeper.ask(); }) == 30 && has(k.shelf, "dance-two", "tags") && !fs::exists(aside) && k.said("has been read now"),
                  "written to its end by the other program, it is read half a second later, and nothing is put aside");
            // Emptied first, half written at the next look, and whole at the one after: one and the same writing.
            clear();
            put(file, "");
            Kept slow(file);
            slow.keeper.ask();
            put(file, cut);
            check(slow.until(30, [&] { return slow.keeper.ask(); }) == -1 && bytes(file) == cut, "empty, and then half written, it is waited for still");
            put(file, theirs);
            check(slow.until(60, [&] { return slow.keeper.ask(); }) == 60 && has(slow.shelf, "dance-two", "tags") && !fs::exists(aside), "and read once it is whole");
        }
        // Damaged for good: after those few tries it is put aside, said by its name, and read from then on.
        {
            clear();
            put(file, cut);
            put(aside, "the first");
            Kept k(file);
            check(!k.keeper.ask() && k.until(600, [&] { return k.keeper.ask(); }) == 90 && k.shelf.packs.empty() && k.said("Library.damaged-2.json") && bytes(asideOf(file, 2)) == cut &&
                      bytes(aside) == "the first" && !fs::exists(file),
                  "a damaged file is put aside after a second and a half, beside an earlier one, and which is said");
            check(k.keeper.setAside() == asideOf(file, 2), "and where it was put is known, for the window to say");
            setFlag(k.shelf, "dance-one", "favourite", true);
            k.keeper.save();
            check(!k.keeper.unsaved() && bytes(file) == write(k.shelf) && bytes(asideOf(file, 2)) == cut, "and the new file is written beside it");
        }
        fs::remove_all(dir, ignored);
    }

    std::printf("shelf: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
