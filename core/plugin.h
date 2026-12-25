#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Skyrim's plugins (.esm, .esp, .esl: the TES4 record format Skyrim LE and SE share), read for their sounds only: the
// masters they build on, sound descriptors (SNDR: the files a sound picks from) and sound markers (SOUN: what scripts
// and annotations name, pointing at a descriptor). F.A.P.S's own reader, written from the format's public description.
// Every other record is skipped a whole top-level group at a time, so Skyrim.esm reads in a moment. Plugins come from
// other people's mods: every size is checked, decompression is capped for each record and for the whole plugin (in
// step with its size), names and paths longer than any real one are passed over, and a plugin that doesn't add up is
// refused with a reason.
namespace faps::skyrim {

// The largest plugin F.A.P.S reads (Skyrim.esm is about 250 MB).
constexpr std::uint64_t maxPluginSize = 512ull << 20;

struct SoundDescriptor {  // SNDR
    std::string editorId;
    std::uint32_t formId = 0;  // as the plugin stores it: the top byte picks a master, or (past them) the plugin itself
    // ANAM: the files it picks from, relative to the Data folder as dataPath() makes them
    // ("sound\fx\sexlab\fxsex01\000.wav"). Plugins write them relative to Data\Sound or with "Data\" in front; both end
    // up the same here. SexLab's stray trailing quote is gone.
    std::vector<std::string> files;
    bool looping = false;     // LNAM: it loops (or loops with an envelope) while it plays
    float attenuation = 0.f;  // BNAM: how much quieter it is played, in dB
};

struct SoundMarker {  // SOUN
    std::string editorId;
    std::uint32_t formId = 0;
    std::uint32_t descriptor = 0;  // SDSC: the descriptor it plays, as the plugin stores form ids (0: none)
    std::string file;              // FNAM: a file named directly, as older plugins do (relative to Data, or empty)
};

class Plugin {
public:
    // Reads the header and the SOUN and SNDR groups. False with a reason when it isn't a plugin this reader can vouch
    // for.
    bool open(const std::filesystem::path& file, std::string& error);

    const std::string& name() const { return name_; }                    // the file's name, "SexLab.esm"
    const std::vector<std::string>& masters() const { return masters_; }  // MAST, in order, as written
    // An .esm, or flagged as a master: it loads before the plugins that aren't.
    bool master() const { return master_; }
    const std::vector<SoundDescriptor>& descriptors() const { return descriptors_; }
    const std::vector<SoundMarker>& markers() const { return markers_; }

    // The plugin a form id stored in this one belongs to: masters()[top byte], or this plugin's own name.
    const std::string& owner(std::uint32_t formId) const;

    // A descriptor by editor id, any case: an SNDR's own, or a SOUN's followed through its SDSC when that descriptor is
    // in this plugin. Null when neither is here.
    const SoundDescriptor* descriptor(std::string_view editorId) const;
    // A record by what it is in the game: the plugin that made it (`plugin`, its file name in any case) and its form
    // id's low 24 bits. Finds this plugin's own records and its overrides of its masters' records.
    const SoundDescriptor* descriptor(std::string_view plugin, std::uint32_t id) const;
    // This plugin's own descriptor by form id (only the low 24 bits count).
    const SoundDescriptor* localDescriptor(std::uint32_t id) const { return descriptor(name_, id); }
    const SoundMarker* marker(std::string_view editorId) const;
    const SoundMarker* marker(std::string_view plugin, std::uint32_t id) const;

private:
    bool readGroup(const unsigned char* data, std::size_t size, int depth, std::string& error);
    bool readRecord(const unsigned char* header, const unsigned char* data, std::size_t size, std::string& error);
    // A compressed record's data (its size unpacked, then zlib) into `out`, its size charged first.
    bool unpack(const unsigned char* data, std::size_t size, std::vector<unsigned char>& out, std::string& error);
    // Counts bytes against what compressed sound records may cost (packedBudget_); false with a reason past it.
    bool charge(std::size_t bytes, std::string& error);
    // A form id as this plugin stores it with the top byte made the owner's place (past the masters: this plugin).
    std::uint32_t identity(std::uint32_t formId) const;
    // The same for a record named by its owner's file name and id; false when the owner is neither this plugin nor
    // one of its masters.
    bool identity(std::string_view plugin, std::uint32_t id, std::uint32_t& out) const;

    std::string name_;
    std::vector<std::string> masters_;
    bool master_ = false;
    std::vector<SoundDescriptor> descriptors_;
    std::vector<SoundMarker> markers_;
    std::unordered_map<std::string, std::size_t> descriptorNames_, markerNames_;  // lower-case editor id -> index
    std::unordered_map<std::uint32_t, std::size_t> descriptorIds_, markerIds_;    // identity() -> index
    std::size_t records_ = 0;
    std::size_t packedCost_ = 0;    // what compressed sound records cost so far: bytes unpacked and kept
    std::size_t packedBudget_ = 0;  // what they may cost, set from the file's size when it opens
};

}  // namespace faps::skyrim
