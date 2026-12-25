#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Sounds and music for scenes. Files decode in the background; a voice starts at an exact place in its file.
namespace faps::sound {

constexpr const wchar_t* fileFilter = L"*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac";
constexpr const wchar_t* fileExtensions[]{L".wav", L".mp3", L".m4a", L".aac", L".wma", L".flac"};
bool isSoundFile(const std::filesystem::path& path);
// What a player may pick to add: the files above, and Skyrim's .xwm and .fuz, which are made into WAVs as they are stored
// (core/skyaudio.h). A pack itself only ever holds the files above.
constexpr const wchar_t* pickFilter = L"*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac;*.xwm;*.fuz";
bool isPickableSound(const std::filesystem::path& path);

// Decodes ahead of time. Safe to call every frame.
void prepare(const std::filesystem::path& file);
enum class State { unknown, loading, ready, failed };
State state(const std::filesystem::path& file, std::string* error = nullptr);
double length(const std::filesystem::path& file);  // seconds; 0 until decoded
// Peaks for drawing, `count` of them over the whole file; empty until decoded.
const float* peaks(const std::filesystem::path& file, std::size_t& count);
// Frees the decoded sounds no longer wanted: all but those in `keep` (a pack about to play, or on show), those still
// decoding or played by a voice, and those asked for (prepare) within the last `lately` seconds.
void forget(const std::vector<std::filesystem::path>& keep, double lately = 0.);
// Frees one file's decoded sound, unless it is still decoding or a voice plays it.
void forget(const std::filesystem::path& file);

// Starts a voice under `id`, replacing any. False while the file is still decoding.
bool play(std::uint64_t id, const std::filesystem::path& file, double from, float volume, bool loop);
// Silent within `fadeSeconds`: at once (over the audio's own short ramp) for a short fade, gently for a longer one.
void stop(std::uint64_t id, float fadeSeconds = .03f);
void stopAll();
void setVolume(std::uint64_t id, float volume);
// Plays faster or slower than the file, keeping its pitch: 1 as recorded.
void setRate(std::uint64_t id, double rate);
// Tests: a mono sound stretched as a voice would play it, `seconds` of output.
std::vector<std::int16_t> stretchForTests(const std::vector<std::int16_t>& samples, int perSecond, double rate, double seconds);
// Tests: a mono sound looping as a voice would play it, `steady` seconds and then stopped with a fade of `fade` seconds:
// everything it gives until its stream ends.
std::vector<std::int16_t> fadeForTests(const std::vector<std::int16_t>& samples, int perSecond, double steady, double fade);
// Tests: while held, files asked for wait to be decoded, so a check can find one still decoding.
void holdDecodingForTests(bool hold);
bool active(std::uint64_t id);
// Where the voice is in its file, in seconds, smooth between audio passes. Empty once it has ended.
std::optional<double> position(std::uint64_t id);

void setMaster(float volume);
float master();

}
