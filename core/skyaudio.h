#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Skyrim's sound files made into files F.A.P.S plays. Skyrim keeps voices in .fuz (lip data, then the sound) and music
// and ambience in .xwm (WMA packets in a RIFF form of its own that Windows will not open); both come out as a WAV that
// Media Foundation decodes. WAV and MP3 pass through once checked. The bytes come from mods, so every read is checked
// and nothing here trusts a size it was given.
namespace faps::skyrim {

enum class AudioKind {
    unknown,
    wavePcm,    // RIFF WAVE of integer PCM
    waveOther,  // RIFF WAVE of another codec (float, ADPCM, WMA...): Media Foundation decides; or with no format at all
    xwma,       // RIFF XWMA, Skyrim's music and ambience
    fuz,        // FUZE: lip data and a RIFF sound
    mp3,        // MPEG-1/2/2.5 audio, layer III (or II), with or without an ID3 tag
};

// What the bytes look like, from their start (and a WAV's fmt chunk). Does not vouch for the rest of the file.
AudioKind sniffAudio(const unsigned char* data, std::size_t size);
const char* audioKindName(AudioKind kind);

// Larger sounds are refused before anything is copied.
constexpr std::size_t maxAudioBytes = 256u * 1024 * 1024;

struct PlayableAudio {
    std::vector<unsigned char> bytes;  // what to store
    std::wstring extension;            // what to store them under: L".wav" or L".mp3", from the content, not the name
    AudioKind kind = AudioKind::unknown;  // the sound itself: wavePcm, waveOther, xwma or mp3, never fuz
    bool fromFuz = false;                 // it came out of a .fuz
    std::uint16_t channels = 0;           // from the fmt chunk; 0 for MP3
    std::uint32_t rate = 0;
    // The frames (samples per channel) the sound decodes to where the file says: an xWMA's last dpds entry over two
    // bytes per channel, a PCM WAV's data over its block size. 0 when the file does not say (MP3, other codecs, an
    // xWMA whose dpds is missing or does not add up). For checking a decode, not for playing.
    std::uint64_t frames = 0;
    double seconds() const { return rate ? double(frames) / rate : 0.; }
};

// The bytes made playable: a .fuz unwrapped, an xWMA rewritten as a RIFF WAVE of the same WMA packets (the 10 bytes
// of decoder settings xWMA leaves out added to its fmt), a WAV or MP3 as it is. False with a reason, for the player,
// when the bytes are not a sound that can be used.
bool makePlayable(const unsigned char* data, std::size_t size, PlayableAudio& out, std::string& error);
bool makePlayable(const std::vector<unsigned char>& bytes, PlayableAudio& out, std::string& error);
// The same for a file on disk, refused unread when larger than maxAudioBytes.
bool readPlayable(const std::filesystem::path& file, PlayableAudio& out, std::string& error);

}  // namespace faps::skyrim
