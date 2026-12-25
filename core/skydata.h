#pragma once

#include "bsa.h"
#include "plugin.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Where Skyrim's data comes from when F.A.P.S imports a Skyrim scene: "roots", each Skyrim's Data folder or a copy of
// one (a pack, SexLab Framework kept beside the packs, a Mod Organizer mod), asked in order. A root offers its loose
// files and the files in its own top-level archives (.bsa), a loose file winning over an archived one, and the sound
// records in its own plugins. Paths inside a root are relative to it and compared as Skyrim does (dataPath(): any case,
// either slash). Archives and plugins are opened the first time something needs them and kept for the session, shared
// by every root that has them (keyed by path, size and time written). Everything here is safe to use from several
// threads at once. All of it is read from the player's own files; none of it is ever run.
namespace faps::skyrim {

constexpr std::size_t maxRoots = 64;
constexpr std::size_t maxArchives = 256;  // in one root
constexpr std::size_t maxPlugins = 1024;  // in one root

// Whether a folder looks like Skyrim's Data folder or a mod's copy of one: a Sound, SKSE or meshes folder, or a .bsa,
// .esm, .esp, .esl or OSoundtracks_*.ini file directly inside.
bool looksLikeData(const std::filesystem::path& folder);

class Root {
public:
    explicit Root(std::filesystem::path folder = {});

    const std::filesystem::path& folder() const { return folder_; }

    // Whether anything lies under `folder` ("" for the whole root): a loose file or an archived one.
    bool has(std::string_view folder) const;
    // Whether a file is here, loose or archived.
    bool contains(std::string_view path) const;
    // Every file under `folder` ("" for the whole root), recursively: paths relative to the root as dataPath() makes
    // them, sorted, each once (a loose file and an archived one of the same path are the same file).
    std::vector<std::string> list(std::string_view folder) const;
    // A file's bytes: the loose file when there is one, else from the first archive (by name) that reads it. False with
    // a reason when it isn't here, would leave the root ("..\"), or is larger than maxDataFile.
    bool read(std::string_view path, std::vector<unsigned char>& out, std::string& error) const;
    // Where a file is read from, for notes: the loose file, or the archive holding it. Empty when it isn't here.
    std::filesystem::path origin(std::string_view path) const;
    // The file Skyrim plays for a descriptor's file: the path itself, or the same name as .xwm, .fuz or .wav (Skyrim's
    // own archives keep .xwm where descriptors say .wav). Empty when none of them is here.
    std::string soundFile(std::string_view path) const;
    // Loose files directly in the root whose names match `pattern` (any case; * and ? as wildcards), such as
    // "OSoundtracks_*.ini": their names as on disk (UTF-8), sorted. Read them with read().
    std::vector<std::string> top(std::string_view pattern) const;

    // The root's top-level archives that opened, sorted by name (at most maxArchives).
    std::vector<std::shared_ptr<const Bsa>> archives() const;
    // The root's plugins (.esm, .esp and .esl at its top) that opened, in load order as far as it can be told without
    // the game: masters (and .esl) first, then by name (at most maxPlugins).
    std::vector<std::shared_ptr<const Plugin>> plugins() const;
    // The archives and plugins here that couldn't be read, "<file name>: <reason>", once they have been asked for.
    std::vector<std::string> problems() const;

private:
    struct State;
    std::filesystem::path folder_;
    std::shared_ptr<State> state_;
};

// A sound as Skyrim would play it, found through a plugin's records.
struct ResolvedSound {
    std::string editorId;            // the descriptor's (SNDR) editor id
    std::string plugin;              // the plugin it was found in ("SexLab.esm")
    std::size_t root = 0;            // that plugin's root, in Data::roots(): ask it for the files first
    std::vector<std::string> files;  // relative to Data ("sound\fx\sexlab\fxsex01\000.wav"); see Root::soundFile()
    bool looping = false;
    float attenuation = 0.f;         // dB quieter
};

class Data {
public:
    Data() = default;
    // Exactly these roots, in order: folders that aren't there and repeats are left out, at most maxRoots.
    explicit Data(const std::vector<std::filesystem::path>& folders);
    // The roots for importing a Skyrim scene, in the order they are asked (see nearbyRoots(), skyrimData() and
    // modOrganizerMods()):
    //  1. the pack's own Data folder `packData` (its meshes\actors\character\animations folder, as skyrim::Clips::folder
    //     gives it, will do too);
    //  2. the folders up from `sceneFile` that look like Data, and the folders in them that do, so SexLab Framework kept
    //     beside the packs is found;
    //  3. Skyrim Special Edition's Data folder;
    //  4. Mod Organizer 2's mods that look like Data.
    // Either path may be empty.
    static Data around(const std::filesystem::path& packData, const std::filesystem::path& sceneFile);

    const std::vector<Root>& roots() const { return roots_; }

    // The first root with anything under `folder` (relative to Data): where a framework's files are taken from, whole,
    // never mixed across roots. Null when no root has it.
    const Root* first(std::string_view folder) const;
    // The first root holding a file, as Root::soundFile() finds it (so .xwm and .fuz stand in for .wav), asking
    // `prefer` before the rest. Null when none has it; `found` gets the path as that root holds it.
    const Root* holding(std::string_view path, std::string* found = nullptr, const Root* prefer = nullptr) const;
    // A sound by editor id, any case: a descriptor (SNDR), or a marker (SOUN) followed to its descriptor (looked for in
    // the marker's root first, then in every root). The first root whose plugins name it; within a root, the plugin
    // that loads last wins.
    std::optional<ResolvedSound> sound(std::string_view editorId) const;
    // A sound by the plugin that made it and its form id (only the low 24 bits count), such as ("SexLab.esm",
    // 0x065A31): a descriptor, or a marker followed to its descriptor.
    std::optional<ResolvedSound> sound(std::string_view plugin, std::uint32_t formId) const;

private:
    std::optional<ResolvedSound> follow(const SoundMarker& marker, const Plugin& plugin, std::size_t root) const;
    std::vector<Root> roots_;
};

// The folders near a scene, in the order Data::around() asks them (its steps 1 and 2): `packData`, then from the scene
// file's folder up (at most 8 folders, never the drive's top) each folder that looks like Data and, after it, the
// folders in it that do, by name. At most 48, so Skyrim's own Data always has room.
std::vector<std::filesystem::path> nearbyRoots(const std::filesystem::path& packData, const std::filesystem::path& sceneFile);
// Skyrim Special Edition's Data folder: where the registry says it is installed, else in Steam's libraries. Empty when
// it isn't found.
std::filesystem::path skyrimData();
// Mod Organizer 2's mod folders that look like Data, for every instance in `instances` (by default
// %LOCALAPPDATA%\ModOrganizer) that manages Skyrim: its overwrite folder and its enabled mods, highest priority first
// when its profile's modlist.txt says, else every mod by name; within an instance those with sounds (a Sound folder,
// an archive or an OSoundtracks ini) come first. Odd or missing settings fall back to MO2's defaults.
std::vector<std::filesystem::path> modOrganizerMods(const std::filesystem::path& instances = {});

}  // namespace faps::skyrim
