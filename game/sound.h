#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Sounds and music for scenes. Files decode in the background; a voice starts at an exact place in its file.
namespace faps::sound {

constexpr const wchar_t* fileFilter = L"*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac";
bool isSoundFile(const std::filesystem::path& path);

// Decodes ahead of time. Safe to call every frame.
void prepare(const std::filesystem::path& file);
enum class State { unknown, loading, ready, failed };
State state(const std::filesystem::path& file, std::string* error = nullptr);
double length(const std::filesystem::path& file);  // seconds; 0 until decoded
// Peaks for drawing, `count` of them over the whole file; empty until decoded.
const float* peaks(const std::filesystem::path& file, std::size_t& count);
void forget();  // Frees decoded sounds nothing plays.

// Starts a voice under `id`, replacing any. False while the file is still decoding.
bool play(std::uint64_t id, const std::filesystem::path& file, double from, float volume, bool loop);
void stop(std::uint64_t id, float fadeSeconds = .03f);
void stopAll();
void setVolume(std::uint64_t id, float volume);
// Plays faster or slower than the file, keeping its pitch: 1 as recorded.
void setRate(std::uint64_t id, double rate);
// Tests: a mono sound stretched as a voice would play it, `seconds` of output.
std::vector<std::int16_t> stretchForTests(const std::vector<std::int16_t>& samples, int perSecond, double rate, double seconds);
bool active(std::uint64_t id);
// Where the voice is in its file, in seconds, smooth between audio passes. Empty once it has ended.
std::optional<double> position(std::uint64_t id);

void setMaster(float volume);
float master();

}
