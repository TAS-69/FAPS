#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "sound.h"
#include "../core/lang.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

// Decoding follows FAPS's music.cpp (by TAS-69).
namespace faps::sound {
namespace {
using Microsoft::WRL::ComPtr;

constexpr double longest = 30. * 60.;
constexpr std::size_t peakCount = 600;

struct Track {
    std::vector<std::int16_t> samples;
    std::vector<float> peaks;
    WAVEFORMATEX format{};
    std::size_t frames() const { return format.nChannels ? samples.size() / format.nChannels : 0; }
    double seconds() const { return format.nSamplesPerSec ? double(frames()) / format.nSamplesPerSec : 0.; }
};

struct File {
    State state = State::loading;
    std::shared_ptr<const Track> track;
    std::string error;
    ULONGLONG asked = 0;  // when it was last asked for: a scene playing it, or a pack showing its wave, asks every frame
};

// A voice is streamed through a time stretcher, so it can play faster or slower and keep its pitch: overlapping
// windows of the file are laid end to end, each taken where it best continues the last (WSOLA). At an even speed the
// windows meet exactly and the sound is the file itself.
struct Stream final : IXAudio2VoiceCallback {
    std::shared_ptr<const Track> track;
    IXAudio2SourceVoice* voice = nullptr;
    bool loop = false;
    std::atomic<float> rate{1.f};

    std::mutex lock;  // the stretcher's state, between the audio thread and the game's
    int channels = 1, window = 0, hop = 0, search = 0;
    std::vector<float> shape, tail;
    double read = 0., previous = 0.;
    bool first = true, finished = false;
    static constexpr int queued = 4;
    std::array<std::vector<std::int16_t>, queued> out;
    int next = 0;
    // A fade to silence as the voice stops: the sound itself lowered frame by frame (XAudio2's own volume ramp lasts a few
    // milliseconds), then the stream ends.
    float gain = 1.f, fall = 0.f;  // fall: the gain lost each frame, 0 while not fading
    std::uint64_t produced = 0;
    struct Mark { std::uint64_t out; double in; float rate; };
    std::deque<Mark> marks;

    void start(std::shared_ptr<const Track> t, double fromFrame, bool looping) {
        track = std::move(t);
        loop = looping;
        channels = track->format.nChannels;
        const int perSecond = static_cast<int>(track->format.nSamplesPerSec);
        hop = (std::max)(64, perSecond / 50);  // 20 ms
        window = hop * 2;
        search = (std::max)(16, perSecond / 125);  // 8 ms either way
        shape.resize(static_cast<std::size_t>(window));
        for (int n = 0; n < window; ++n) shape[static_cast<std::size_t>(n)] = .5f - .5f * std::cos(6.28318530718f * n / window);
        tail.assign(static_cast<std::size_t>(hop * channels), 0.f);
        for (auto& b : out) b.assign(static_cast<std::size_t>(hop * channels), 0);
        read = previous = fromFrame;
    }
    float at(std::int64_t frame, int channel) const {
        const auto total = static_cast<std::int64_t>(track->frames());
        if (loop) frame = ((frame % total) + total) % total;
        else if (frame < 0 || frame >= total) return 0.f;
        return track->samples[static_cast<std::size_t>(frame) * channels + channel] / 32768.f;
    }
    float mono(std::int64_t frame) const {
        float sum = 0.f;
        for (int c = 0; c < channels; ++c) sum += at(frame, c);
        return sum;
    }
    // One hop of output: the last window's second half laid over this window's first.
    bool step(std::int16_t* to) {
        const float r = std::clamp(rate.load(), .1f, 4.f);
        const auto total = static_cast<double>(track->frames());
        if (!loop && read >= total + hop) return false;
        if (fall > 0.f && gain <= 0.f) return false;
        auto target = static_cast<std::int64_t>(std::floor(read));
        if (!first) {
            // Where the last window would have gone on, and the place near `target` that sounds most like it.
            const auto natural = static_cast<std::int64_t>(std::floor(previous)) + hop;
            if (std::abs(r - 1.f) > 1e-4f || natural != target) {
                double best = -1e30;
                std::int64_t chosen = target;
                for (int d = -search; d <= search; d += 2) {
                    const auto candidate = target + d;
                    double sum = 0., energy = 1e-9;
                    for (int k = 0; k < hop; k += 4) {
                        const float a = mono(natural + k), b = mono(candidate + k);
                        sum += a * b;
                        energy += b * b;
                    }
                    const double score = sum / std::sqrt(energy);
                    if (score > best) {
                        best = score;
                        chosen = candidate;
                    }
                }
                target = chosen;
            }
        }
        for (int n = 0; n < hop; ++n) {
            for (int c = 0; c < channels; ++c) {
                const auto i = static_cast<std::size_t>(n * channels + c);
                const float v = tail[i] + at(target + n, c) * shape[static_cast<std::size_t>(n)];
                to[i] = static_cast<std::int16_t>(std::clamp(v * gain * 32768.f, -32768.f, 32767.f));
                tail[i] = at(target + hop + n, c) * shape[static_cast<std::size_t>(hop + n)];
            }
            if (fall > 0.f) gain = (std::max)(0.f, gain - fall);
        }
        marks.push_back({produced, read, r});
        while (marks.size() > 64) marks.pop_front();
        produced += static_cast<std::uint64_t>(hop);
        previous = static_cast<double>(target);
        read += hop * r;
        if (loop && read >= total) read -= total;
        first = false;
        return true;
    }
    void fadeOut(double seconds) {
        std::lock_guard hold(lock);
        fall = static_cast<float>(1. / (std::max)(1., seconds * track->format.nSamplesPerSec));
    }
    void submit() {
        std::lock_guard hold(lock);
        if (finished || !voice) return;
        auto& buffer = out[static_cast<std::size_t>(next)];
        XAUDIO2_BUFFER b{};
        if (!step(buffer.data())) {
            finished = true;
            b.Flags = XAUDIO2_END_OF_STREAM;
            b.AudioBytes = static_cast<UINT32>(channels * 2);
            std::fill(buffer.begin(), buffer.begin() + channels, std::int16_t{0});
        } else b.AudioBytes = static_cast<UINT32>(buffer.size() * 2);
        b.pAudioData = reinterpret_cast<const BYTE*>(buffer.data());
        next = (next + 1) % queued;
        voice->SubmitSourceBuffer(&b);
    }
    // Where in the file the sound now heard was taken from.
    double position(std::uint64_t played) {
        std::lock_guard hold(lock);
        if (marks.empty()) return read / track->format.nSamplesPerSec;
        const Mark* m = &marks.front();
        for (const auto& candidate : marks)
            if (candidate.out <= played) m = &candidate;
        double in = m->in + static_cast<double>(played - (std::min)(played, m->out)) * m->rate;
        const double total = static_cast<double>(track->frames());
        if (loop) in = std::fmod(in, total);
        return in / track->format.nSamplesPerSec;
    }

    void STDMETHODCALLTYPE OnBufferEnd(void*) override { submit(); }
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
    void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
};

struct Voice {
    IXAudio2SourceVoice* voice = nullptr;
    std::shared_ptr<const Track> track;
    std::shared_ptr<Stream> stream;
    bool loop = false;
    double estimate = 0., at = 0.;
};

std::mutex guard;  // everything below
std::map<std::wstring, File> files;
std::map<std::uint64_t, Voice> voices;
float masterVolume = 1.f;
ComPtr<IXAudio2> engine;
IXAudio2MasteringVoice* output = nullptr;

// One worker decodes files, and closes voices, which can wait on the audio thread.
std::condition_variable wake;
std::deque<std::filesystem::path> wanted;
struct Closing { Voice voice; ULONGLONG at; };
std::deque<Closing> closing;
bool started = false;
bool held = false;  // tests: files asked for wait (holdDecodingForTests)

double now() {
    static const double frequency = [] {
        LARGE_INTEGER v;
        QueryPerformanceFrequency(&v);
        return double(v.QuadPart);
    }();
    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    return double(v.QuadPart) / frequency;
}

std::shared_ptr<Track> decode(const std::filesystem::path& path, std::string& error) {
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) {
        error = TR_MARK("The sound could not be opened. Use WAV, MP3, M4A, AAC, WMA or FLAC.");
        return {};
    }
    constexpr auto stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    ComPtr<IMFMediaType> type, actual;
    if (FAILED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE)) ||
        FAILED(reader->SetStreamSelection(stream, TRUE)) || FAILED(MFCreateMediaType(&type)) ||
        FAILED(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || FAILED(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
        FAILED(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || FAILED(reader->SetCurrentMediaType(stream, nullptr, type.Get())) ||
        FAILED(reader->GetCurrentMediaType(stream, &actual))) {
        error = TR_MARK("The file has no sound that can be decoded.");
        return {};
    }
    auto track = std::make_shared<Track>();
    auto& f = track->format;
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = static_cast<WORD>(MFGetAttributeUINT32(actual.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0));
    f.nSamplesPerSec = MFGetAttributeUINT32(actual.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
    f.wBitsPerSample = 16;
    f.nBlockAlign = static_cast<WORD>(f.nChannels * 2);
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    if (f.nChannels < 1 || f.nChannels > 8 || f.nSamplesPerSec < 8000 || f.nSamplesPerSec > 192000) {
        error = TR_MARK("The sound's channel layout or rate is not supported.");
        return {};
    }
    const auto limit = static_cast<std::size_t>(longest * f.nSamplesPerSec) * f.nChannels;
    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &sample))) {
            error = TR_MARK("The sound is damaged.");
            return {};
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;
        ComPtr<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        DWORD bytes = 0;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &bytes))) {
            error = TR_MARK("Part of the sound could not be decoded.");
            return {};
        }
        const auto* values = reinterpret_cast<const std::int16_t*>(data);
        track->samples.insert(track->samples.end(), values, values + bytes / 2);
        buffer->Unlock();
        if (track->samples.size() > limit) {
            error = TR_MARK("The sound is longer than 30 minutes.");
            return {};
        }
    }
    if (!track->frames()) {
        error = TR_MARK("The file holds no sound.");
        return {};
    }
    track->peaks.assign(peakCount, 0.f);
    for (std::size_t i = 0; i < track->samples.size(); ++i) {
        auto& peak = track->peaks[i * peakCount / track->samples.size()];
        peak = (std::max)(peak, std::abs(track->samples[i] / 32768.f));
    }
    return track;
}

// Keeps its own multithreaded apartment for the life of the process, so the game's threads keep theirs.
void work() {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const bool media = com && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    {
        ComPtr<IXAudio2> made;
        IXAudio2MasteringVoice* master = nullptr;
        if (com && SUCCEEDED(XAudio2Create(&made, 0, XAUDIO2_DEFAULT_PROCESSOR)) && SUCCEEDED(made->CreateMasteringVoice(&master))) {
            std::lock_guard lock(guard);
            engine = made;
            output = master;
        }
    }
    for (;;) {
        std::filesystem::path next;
        std::vector<Voice> dead;
        {
            std::unique_lock lock(guard);
            wake.wait_for(lock, std::chrono::milliseconds(closing.empty() ? 5000 : 30), [] { return !wanted.empty() && !held; });
            const auto t = GetTickCount64();
            while (!closing.empty() && closing.front().at <= t) {
                dead.push_back(std::move(closing.front().voice));
                closing.pop_front();
            }
            if (!wanted.empty() && !held) {
                next = wanted.front();
                wanted.pop_front();
            }
        }
        for (auto& voice : dead) if (voice.voice) voice.voice->DestroyVoice();
        if (next.empty()) continue;
        std::string error;
        std::shared_ptr<Track> track;
        try {
            if (media) track = decode(next, error);
            else error = TR_MARK("Windows Media Foundation is not available.");
        } catch (...) { error = TR_MARK("The sound could not be decoded."); }
        std::lock_guard lock(guard);
        auto& file = files[next.wstring()];
        file.state = track ? State::ready : State::failed;
        file.track = std::move(track);
        file.error = std::move(error);
    }
}

// Longer than this, a fade lowers the sound itself rather than leaving it to XAudio2's short ramp.
constexpr float gentleFade = .25f;

void close(Voice& voice, float fade) {
    if (!voice.voice) return;
    // A short ramp to silence, or a gentle fade after the buffers already queued (Stream::queued hops of 20 ms); then the
    // worker lets it go.
    const bool gentle = fade > gentleFade && voice.stream;
    if (gentle) voice.stream->fadeOut(fade);
    else voice.voice->SetVolume(0.f);
    if (fade <= 0.f) voice.voice->Stop();
    const float seconds = (std::max)(0.f, fade) + (gentle ? .1f : 0.f);
    closing.push_back({voice, GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.f) + 30});
    voice.voice = nullptr;
    wake.notify_one();
}

bool ended(Voice& voice) {
    XAUDIO2_VOICE_STATE state{};
    voice.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return state.BuffersQueued == 0;
}

// Never let go whatever is kept: still decoding (the worker writes it when done), or played by a voice.
bool busy(const File& file) {
    return file.state == State::loading ||
           (file.track && std::any_of(voices.begin(), voices.end(), [&](const auto& v) { return v.second.track == file.track; }));
}

}

bool isSoundFile(const std::filesystem::path& path) {
    for (const auto* type : fileExtensions)
        if (_wcsicmp(path.extension().c_str(), type) == 0) return true;
    return false;
}

bool isPickableSound(const std::filesystem::path& path) {
    if (isSoundFile(path)) return true;
    for (const auto* type : {L".xwm", L".fuz"})
        if (_wcsicmp(path.extension().c_str(), type) == 0) return true;
    return false;
}

void prepare(const std::filesystem::path& file) {
    if (file.empty()) return;
    std::lock_guard lock(guard);
    const auto key = file.wstring();
    if (const auto found = files.find(key); found != files.end()) {
        found->second.asked = GetTickCount64();
        return;
    }
    files[key].asked = GetTickCount64();
    wanted.push_back(file);
    if (!started) {
        started = true;
        try { std::thread(work).detach(); } catch (...) { started = false; }
    }
    wake.notify_one();
}

State state(const std::filesystem::path& file, std::string* error) {
    std::lock_guard lock(guard);
    const auto found = files.find(file.wstring());
    if (found == files.end()) return State::unknown;
    if (error) *error = found->second.error;
    return found->second.state;
}

double length(const std::filesystem::path& file) {
    std::lock_guard lock(guard);
    const auto found = files.find(file.wstring());
    return found == files.end() || !found->second.track ? 0. : found->second.track->seconds();
}

const float* peaks(const std::filesystem::path& file, std::size_t& count) {
    std::lock_guard lock(guard);
    const auto found = files.find(file.wstring());
    count = found == files.end() || !found->second.track ? 0 : found->second.track->peaks.size();
    return count ? found->second.track->peaks.data() : nullptr;
}

void forget(const std::vector<std::filesystem::path>& keep, double lately) {
    std::set<std::wstring> kept;
    for (const auto& file : keep) kept.insert(file.wstring());
    const auto recent = static_cast<ULONGLONG>((std::max)(0., lately) * 1000.);
    std::lock_guard lock(guard);
    const auto t = GetTickCount64();
    for (auto it = files.begin(); it != files.end();) {
        const bool stays = kept.count(it->first) || t - it->second.asked < recent || busy(it->second);
        it = stays ? std::next(it) : files.erase(it);
    }
}

void forget(const std::filesystem::path& file) {
    std::lock_guard lock(guard);
    const auto found = files.find(file.wstring());
    if (found != files.end() && !busy(found->second)) files.erase(found);
}

bool play(std::uint64_t id, const std::filesystem::path& file, double from, float volume, bool loop) {
    prepare(file);
    std::lock_guard lock(guard);
    if (const auto old = voices.find(id); old != voices.end()) {
        close(old->second, .03f);
        voices.erase(old);
    }
    const auto found = files.find(file.wstring());
    if (found == files.end() || !found->second.track || !engine || !output || !std::isfinite(from) || from < 0.) return false;
    const auto& track = found->second.track;
    const auto total = track->frames();
    auto first = static_cast<std::uint64_t>(from * track->format.nSamplesPerSec);
    if (loop) first %= total;
    else if (first >= total) return false;
    Voice made;
    made.stream = std::make_shared<Stream>();
    made.stream->start(track, static_cast<double>(first), loop);
    if (FAILED(engine->CreateSourceVoice(&made.voice, &track->format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, made.stream.get()))) return false;
    made.stream->voice = made.voice;
    for (int i = 0; i < Stream::queued; ++i) made.stream->submit();
    if (FAILED(made.voice->SetVolume(volume)) || FAILED(made.voice->Start())) {
        made.voice->DestroyVoice();
        return false;
    }
    made.track = track;
    made.loop = loop;
    made.estimate = double(first) / track->format.nSamplesPerSec;
    made.at = now();
    voices[id] = made;
    return true;
}

void stop(std::uint64_t id, float fade) {
    std::lock_guard lock(guard);
    const auto found = voices.find(id);
    if (found == voices.end()) return;
    close(found->second, fade);
    voices.erase(found);
}

void stopAll() {
    std::lock_guard lock(guard);
    for (auto& [id, voice] : voices) close(voice, .05f);
    voices.clear();
}

void setVolume(std::uint64_t id, float volume) {
    std::lock_guard lock(guard);
    const auto found = voices.find(id);
    if (found != voices.end()) found->second.voice->SetVolume(volume);
}

bool active(std::uint64_t id) {
    std::lock_guard lock(guard);
    const auto found = voices.find(id);
    return found != voices.end() && !ended(found->second);
}

std::optional<double> position(std::uint64_t id) {
    std::lock_guard lock(guard);
    const auto found = voices.find(id);
    if (found == voices.end()) return {};
    auto& voice = found->second;
    XAUDIO2_VOICE_STATE state{};
    voice.voice->GetState(&state);
    if (!state.BuffersQueued) return {};
    const double heard = voice.stream->position(state.SamplesPlayed);
    const double speed = std::clamp(static_cast<double>(voice.stream->rate.load()), .1, 4.);
    // The count moves in passes of about 10 ms. A smooth clock between them eases towards it and never goes back.
    const double t = now();
    double predicted = voice.estimate + (t - voice.at) * speed;
    const double error = heard - predicted;
    predicted = std::abs(error) > .06 ? heard : predicted + error * .08;
    if (!voice.loop) predicted = (std::max)(predicted, voice.estimate);
    voice.estimate = predicted;
    voice.at = t;
    return voice.loop ? std::fmod(predicted, voice.track->seconds()) : predicted;
}

std::vector<std::int16_t> stretchForTests(const std::vector<std::int16_t>& samples, int perSecond, double rate, double seconds) {
    auto track = std::make_shared<Track>();
    track->samples = samples;
    track->format.nChannels = 1;
    track->format.nSamplesPerSec = static_cast<DWORD>(perSecond);
    Stream stream;
    stream.start(track, 0., false);
    stream.rate.store(static_cast<float>(rate));
    std::vector<std::int16_t> out;
    std::vector<std::int16_t> block(static_cast<std::size_t>(stream.hop));
    while (out.size() < static_cast<std::size_t>(seconds * perSecond) && stream.step(block.data())) out.insert(out.end(), block.begin(), block.end());
    return out;
}

std::vector<std::int16_t> fadeForTests(const std::vector<std::int16_t>& samples, int perSecond, double steady, double fade) {
    auto track = std::make_shared<Track>();
    track->samples = samples;
    track->format.nChannels = 1;
    track->format.nSamplesPerSec = static_cast<DWORD>(perSecond);
    Stream stream;
    stream.start(track, 0., true);
    std::vector<std::int16_t> out;
    std::vector<std::int16_t> block(static_cast<std::size_t>(stream.hop));
    bool fading = false;
    const auto most = static_cast<std::size_t>((steady + fade + 1.) * perSecond);
    while (out.size() < most) {
        if (!fading && out.size() >= static_cast<std::size_t>(steady * perSecond)) {
            stream.fadeOut(fade);
            fading = true;
        }
        if (!stream.step(block.data())) break;
        out.insert(out.end(), block.begin(), block.end());
    }
    return out;
}

void holdDecodingForTests(bool hold) {
    {
        std::lock_guard lock(guard);
        held = hold;
    }
    wake.notify_one();
}

void setRate(std::uint64_t id, double rate) {
    std::lock_guard lock(guard);
    const auto found = voices.find(id);
    if (found != voices.end() && found->second.stream) found->second.stream->rate.store(static_cast<float>(std::clamp(rate, .1, 4.)));
}

void setMaster(float volume) {
    std::lock_guard lock(guard);
    masterVolume = std::clamp(volume, 0.f, 1.f);
    if (output) output->SetVolume(masterVolume);
}

float master() {
    std::lock_guard lock(guard);
    return masterVolume;
}

}
