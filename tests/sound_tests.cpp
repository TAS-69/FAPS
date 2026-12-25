// The time stretcher sounds plays through: at an even speed it is the file itself; faster or slower it keeps its pitch.
// A long stop fades the sound itself to silence. Decoded files are let go when nothing wants them any more, and never
// while one is still decoding or a voice plays it.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../game/sound.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {
// A 16-bit WAV of a quiet tone, `seconds` long.
void writeWav(const std::filesystem::path& file, double seconds, int channels, int perSecond) {
    std::vector<std::int16_t> samples(static_cast<std::size_t>(seconds * perSecond) * channels);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<std::int16_t>(8000 * std::sin(static_cast<double>(i / channels) * 6.283185307 * 440. / perSecond));
    const std::uint32_t data = static_cast<std::uint32_t>(samples.size() * 2), riff = 36 + data, fmt = 16;
    const std::uint32_t rate = static_cast<std::uint32_t>(perSecond), bytes = rate * static_cast<std::uint32_t>(channels) * 2;
    const std::uint16_t pcm = 1, count = static_cast<std::uint16_t>(channels), align = static_cast<std::uint16_t>(channels * 2), bits = 16;
    std::ofstream out(file, std::ios::binary);
    const auto put = [&](const void* p, std::size_t n) { out.write(static_cast<const char*>(p), static_cast<std::streamsize>(n)); };
    put("RIFF", 4); put(&riff, 4); put("WAVEfmt ", 8); put(&fmt, 4); put(&pcm, 2); put(&count, 2); put(&rate, 4); put(&bytes, 4);
    put(&align, 2); put(&bits, 2); put("data", 4); put(&data, 4); put(samples.data(), data);
}

bool decoded(const std::filesystem::path& file) {
    for (int i = 0; i < 1000 && faps::sound::state(file) == faps::sound::State::loading; ++i) Sleep(10);
    return faps::sound::state(file) == faps::sound::State::ready;
}
}

int main() {
    namespace sound = faps::sound;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failures;
            std::printf("FAILED: %s\n", what);
        }
    };
    constexpr int rate = 48000;
    constexpr double tone = 440.;
    std::vector<std::int16_t> wave(rate * 4);
    for (std::size_t i = 0; i < wave.size(); ++i) wave[i] = static_cast<std::int16_t>(12000 * std::sin(6.283185307 * tone * i / rate));
    // Even: sample for sample, after the first window fades in.
    {
        const auto out = sound::stretchForTests(wave, rate, 1., 3.);
        int worst = 0;
        for (std::size_t i = 2000; i < out.size(); ++i) worst = (std::max)(worst, std::abs(out[i] - wave[i]));
        std::printf("even speed: largest difference from the file %d of 32768\n", worst);
        check(worst <= 2, "at an even speed the sound is the file itself");
    }
    // Faster and slower: the same pitch (zero crossings a second), and the file goes by that much faster or slower.
    for (const double speed : {.5, .75, 1.5, 2.}) {
        const auto out = sound::stretchForTests(wave, rate, speed, 1.5);
        int crossings = 0;
        for (std::size_t i = 4800; i + 1 < out.size(); ++i) crossings += (out[i] < 0) != (out[i + 1] < 0);
        const double heard = crossings / 2. / ((out.size() - 4801) / double(rate));
        std::printf("speed %.2f: pitch %.1f Hz (made %.0f Hz)\n", speed, heard, tone);
        check(std::abs(heard - tone) < 6., "the pitch stays the same at any speed");
    }
    const auto full = sound::stretchForTests(wave, rate, 2., 10.);
    std::printf("4 s of sound at double speed lasts %.2f s\n", full.size() / double(rate));
    check(std::abs(full.size() / double(rate) - 2.) < .1, "a faster sound is over sooner");

    // A song stopped as its scene finishes fades over a second: the sound itself lowered steadily, hop by hop (20 ms), to
    // silence, and then its stream ends, though it loops.
    {
        const std::vector<std::int16_t> level(rate, 16000);
        const auto out = sound::fadeForTests(level, rate, .2, 1.);
        const auto hop = static_cast<std::size_t>(rate / 50);
        std::vector<int> peaks;
        for (std::size_t at = static_cast<std::size_t>(.2 * rate); at + hop <= out.size(); at += hop) {
            int peak = 0;
            for (std::size_t i = at; i < at + hop; ++i) peak = (std::max)(peak, std::abs(int(out[i])));
            peaks.push_back(peak);
        }
        bool falling = true;
        for (std::size_t i = 1; i < peaks.size(); ++i) falling &= peaks[i] <= peaks[i - 1];
        const double fadeSeconds = out.size() / double(rate) - .2;
        std::printf("a 1 s fade: %.3f s, %zu hops, loudest %d at its start and %d at its end\n", fadeSeconds, peaks.size(),
                    peaks.empty() ? 0 : peaks.front(), peaks.empty() ? 0 : peaks.back());
        check(std::abs(fadeSeconds - 1.) < .03, "a 1 s fade lasts a second, and then the stream ends");
        check(falling && !peaks.empty() && peaks.front() > 16000 * 9 / 10 && peaks.back() < 16000 / 20, "and it lowers the sound steadily to silence");
    }

    // Letting go of decoded files.
    {
        const auto dir = std::filesystem::temp_directory_path() / L"faps-sound-tests";
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
        std::filesystem::create_directories(dir);
        const auto a = dir / L"a.wav", b = dir / L"b.wav", c = dir / L"c.wav", d = dir / L"d.wav";
        for (const auto& f : {a, b, c, d}) writeWav(f, 1., 1, 44100);
        for (const auto& f : {a, b, c}) sound::prepare(f);
        const bool decodes = decoded(a) && decoded(b) && decoded(c);
        std::string why;
        sound::state(a, &why);
        check(decodes, "three small files decode");
        if (!decodes) std::printf("  (%s)\n", why.c_str());
        // Silent and looping, the voice plays a.wav throughout. With no audio device no voice plays, and the checks of a
        // file a voice plays are left out.
        const bool device = decodes && sound::play(1, a, 0., 0.f, true);
        if (!device) std::printf("No voice plays here (no audio device?): the checks of files a voice plays are left out.\n");
        Sleep(400);  // none of them asked for within the last 0.25 s
        sound::forget({b}, .25);
        if (device) check(sound::state(a) == sound::State::ready, "a file a voice plays is kept");
        check(sound::state(b) == sound::State::ready, "a file kept is kept");
        check(sound::state(c) == sound::State::unknown, "a file nothing plays, keeps or asked for lately is let go");
        // Still decoding: the worker writes it when done, so it is never let go before then.
        sound::holdDecodingForTests(true);
        sound::prepare(c);
        const bool waiting = sound::state(c) == sound::State::loading;
        sound::forget({}, 0.);
        const bool keptWaiting = sound::state(c) == sound::State::loading;
        sound::forget(c);
        check(waiting && keptWaiting && sound::state(c) == sound::State::loading, "a file still decoding is kept, by either forget");
        sound::holdDecodingForTests(false);
        check(decoded(c) && std::abs(sound::length(c) - 1.) < .01, "and it decodes as before once let through");
        // Asked for lately: a scene playing it, or a pack showing its wave, asks every frame.
        sound::prepare(d);
        check(decoded(d), "d.wav decodes");
        sound::prepare(d);
        sound::forget({}, .25);
        check(sound::state(d) == sound::State::ready, "a file asked for within `lately` is kept");
        sound::forget({}, 0.);
        check(sound::state(d) == sound::State::unknown && sound::state(b) == sound::State::unknown && sound::state(c) == sound::State::unknown,
              "with no `lately`, every file nothing plays or keeps is let go");
        // A file let go and asked for again decodes again, the same: what an import waiting on one does if it was let go.
        sound::prepare(d);
        check(decoded(d) && std::abs(sound::length(d) - 1.) < .01, "a file let go and asked for again decodes again");
        if (device) {
            check(sound::state(a) == sound::State::ready, "while the file a voice plays stays");
            sound::forget(a);
            check(sound::state(a) == sound::State::ready, "forget(file) keeps a file a voice plays");
            sound::stop(1, 1.f);
            sound::forget(a);
            check(sound::state(a) == sound::State::unknown, "and lets it go once no voice plays it");
            // A voice fading out keeps its own share of the sound: its file can be let go, and the voice ends by itself.
            sound::prepare(b);
            check(decoded(b) && sound::play(2, b, 0., 0.f, true), "a voice plays b.wav");
            sound::stop(2, 1.f);
            sound::forget({}, 0.);
            Sleep(1300);
            check(sound::state(b) == sound::State::unknown && !sound::active(2), "a fading voice's file can be let go; the voice ends by itself");
        }
        std::filesystem::remove_all(dir, ignored);
    }
    if (failures) std::printf("%d checks failed\n", failures);
    else std::printf("Sound checks passed\n");
    return failures ? 1 : 0;
}
