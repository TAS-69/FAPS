#pragma once

#include "../core/lang.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Which language F.A.P.S's windows are in, and where its words come from: the tables built into FAPS.asi (lang\*.po), then
// the player's own files in bin64\FAPS\Languages. [Settings] Language is auto, en, or a table's code (its file's name).
namespace faps::language {

// ---- What the computer says, each from its own text (tests\lang_tests.cpp) -------------------------------
// All of them give a code as the tables have them ("de", "zh-Hans"), and nothing where there is nothing to go by.

// The game's options as it keeps them: the language of its text. It writes only what differs from what it starts with,
// so it may well say nothing. The language of its voices, beside it, is another matter.
std::string fromGameOptions(std::string_view xml);
// Steam's record of an installed game (appmanifest_*.acf): the folder it is in, and the language chosen for it.
struct Installed {
    std::string folder, language;
};
Installed fromManifest(std::string_view acf);
// Windows' own, by its number (LANGID).
std::string fromWindows(unsigned short id);

// The table that serves a language: its own, one for the same language elsewhere ("de" for "de-AT"), and for
// traditional Chinese the simplified one while it has none. Empty when there is none.
std::string tableFor(const std::string& code);
// A code however a file or a setting spells it ("ES", "pt_BR", "ZH_hans"), in the one form it is compared in: "es", "pt-BR",
// "zh-Hans".
std::string inForm(const std::string& code);
// What a file's name, in that form, may be to be a language's.
bool goodCode(const std::string& name);

// ---- The language in use ---------------------------------------------------------------------------------

// Reads every table and the setting, and puts the language to use. Once at start, before anything is drawn.
void start();
// The player's files again, as they are now.
void readAgain();
// The setting as it stands: "auto", or a code.
const std::string& setting();
void choose(const std::string& code);
// The language Automatic comes to: the first of the game's text, Steam's for the game and Windows' own that says one.
// Outside the game it is English.
const std::string& automatic();

// There are no letters here to draw the language in use with: English instead, till one is chosen anew.
void cannotBeDrawn();

// The language in use as a file to work on (a new one while it is English). Empty, and why, when it cannot be written.
std::filesystem::path writeOut(std::string& why);
std::filesystem::path folder();  // bin64\FAPS\Languages

}
