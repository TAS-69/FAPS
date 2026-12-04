// The time stretcher sounds plays through: at an even speed it is the file itself; faster or slower it keeps its pitch.
#include "../game/sound.h"

#include <cmath>
#include <cstdio>
#include <vector>

int main() {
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
        const auto out = faps::sound::stretchForTests(wave, rate, 1., 3.);
        int worst = 0;
        for (std::size_t i = 2000; i < out.size(); ++i) worst = (std::max)(worst, std::abs(out[i] - wave[i]));
        std::printf("even speed: largest difference from the file %d of 32768\n", worst);
        check(worst <= 2, "at an even speed the sound is the file itself");
    }
    // Faster and slower: the same pitch (zero crossings a second), and the file goes by that much faster or slower.
    for (const double speed : {.5, .75, 1.5, 2.}) {
        const auto out = faps::sound::stretchForTests(wave, rate, speed, 1.5);
        int crossings = 0;
        for (std::size_t i = 4800; i + 1 < out.size(); ++i) crossings += (out[i] < 0) != (out[i + 1] < 0);
        const double heard = crossings / 2. / ((out.size() - 4801) / double(rate));
        std::printf("speed %.2f: pitch %.1f Hz (made %.0f Hz)\n", speed, heard, tone);
        check(std::abs(heard - tone) < 6., "the pitch stays the same at any speed");
    }
    const auto full = faps::sound::stretchForTests(wave, rate, 2., 10.);
    std::printf("4 s of sound at double speed lasts %.2f s\n", full.size() / double(rate));
    check(std::abs(full.size() / double(rate) - 2.) < .1, "a faster sound is over sooner");
    if (failures) std::printf("%d checks failed\n", failures);
    return failures ? 1 : 0;
}
