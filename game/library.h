#pragma once

#include "../core/fit.h"
#include "../core/pack.h"

#include <filesystem>
#include <string>
#include <vector>

// The user's packs on disk. Everything imported becomes a pack in the library and stays there, ready at the next launch.
namespace faps::library {

struct Item {
    std::filesystem::path folder;
    Pack pack;
};

// <game>/bin64/FAPS
void setHome(const std::filesystem::path& home);
const std::filesystem::path& home();
std::filesystem::path packsFolder();
std::filesystem::path exportsFolder();
std::filesystem::path dropFolder();

std::vector<Item> scan();

struct Result {
    std::filesystem::path folder;  // the pack made or changed
    Pack pack;
    std::string error;
    std::string note;
    // The exact companion cues from this job, so the editor can merge them into its current draft.
    std::vector<Expression> addedExpressions;
    std::vector<Camera> addedCameras;
    std::vector<Sound> addedSounds;
    // The pack was put in whole (installed from a .fapspack): an editor showing it reads it again, rather than taking
    // what it gained into its own copy (which kept that copy's clips and sounds and added the installed ones).
    bool whole = false;
    // Nothing was made of the pack or changed in it (an export): there is only the note to tell.
    bool only = false;
    // The other packs the same job made (files imported "Separately", a scene list's scenes): this one is the last.
    std::vector<Item> others;
};
// New packs from animation files. Together: one pack with a character for each file or skeleton. Otherwise one pack
// for each file. An MMD dance takes its camera, face and music files - those chosen with it, or else the only ones
// beside it. Its music starts with its first frame and keeps the time.
// Reads and bakes the files, so call it off the render thread.
Result importFiles(const std::vector<std::filesystem::path>& files, bool together);
// Adds an animation's motions to a pack at a moment on the timeline.
Result addAnimation(Item item, const std::filesystem::path& file, int role, float at);
Result addGameClip(Item item, const std::string& archivePath, int role, float at);
Result addSound(Item item, const std::filesystem::path& file, float at);
// Imports whatever is waiting in the drop folder; each file is taken once, each folder's files together.
std::vector<Result> importDropped();
Result newPack(const std::string& name);
// Moves a pack's folder to Removed, so a slip can be undone by hand.
bool removePack(const std::filesystem::path& folder, std::string& error);
Result duplicatePack(const Item& item);

// Body settings, remembered per character.
Girth girthOf(const std::string& character);
void saveGirth(const std::string& character, const Girth& girth);
// Whom a character plays as when parts are handed out, as chosen in the Body panel: "male", "female", or empty to go
// by the body the game draws them with.
std::string playsAs(const std::string& character);
void setPlaysAs(const std::string& character, const std::string& sex);

}
