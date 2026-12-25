#pragma once

#include "archive.h"
#include "children.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Who is who, by the installed game itself. The lists that come with F.A.P.S (core/grown.inc, children.h) are of one version of
// the game. An update, a DLC or a mod's files bring people they do not have, and nobody may be there to make them anew. So
// at every start the game's own files are read, as tools\people reads them: the tables of its characters and the look of
// each. They say what nothing else has to guess at:
//   a child   is who the game calls one ("_Child_" in their record), or gives a child's body or head (the bodies and heads
//             of its people are numbered, and the forties are its children's, for every race);
//   grown     is anyone else, of whatever race, height, voice or face, whom it calls an adult or old.
// The records and the looks are two witnesses. The lists stay, as what each of them is held against: one that no longer
// tells the listed children from the listed grown people, because an update writes it differently, is not asked, and the
// other still is. When neither can be read the lists are gone by, and a stranger is looked at.
// A creature of a kind the lists do not have is one of a people, as the harpies are, if its skeleton stands as a person's.
namespace faps::census {

// One set of the game's character tables, as they are in one of its archives; a part that is not there is empty.
struct Table {
    std::vector<unsigned char> head, body;            // characterinfo: who there is, and the record of each
    std::vector<unsigned char> looksHead, looksBody;  // characterappearanceindexinfo: which looks they have
};
// A character's look (.app_xml), in small letters: the bodies, heads and clothes it is made of. Its name is how the tables have it.
struct Look {
    std::string path, text;
};

// The game's folder as far as this is about it.
struct Files {
    std::vector<Table> tables;
    std::vector<Look> looks;                          // one that could not be read has no text
    std::map<std::string, archive::Entry> skeletons;  // the creatures' (character/model/2_mon/), by path
    unsigned unreadable = 0;
    std::size_t served = 0;  // how many of them are a mod's, that DMM hands to the game as it runs
};

struct Report {
    std::size_t characters = 0, children = 0, grown = 0, likely = 0, things = 0, unread = 0;
    // Of those the lists have: how many are in the files, and of how many either witness says the same.
    std::size_t listedChildren = 0, childrenByWords = 0, childrenByLooks = 0, listedGrown = 0, grownByWords = 0, grownByLooks = 0;
    bool words = false, looks = false;  // whether it is believed about the others
    std::size_t cut = 0;                // characters the tables count that could not be read
    std::size_t strangers = 0;          // people the lists do not have
    std::vector<std::string> some;      // the first of them, and what they were taken for
};

// What the files say of everybody in them.
Census take(const Files& files, Report& report);
// The game's and every DLC's, from the folder its archives are in, and those the mod manager serves beside them.
Files read(const std::filesystem::path& game);

}
