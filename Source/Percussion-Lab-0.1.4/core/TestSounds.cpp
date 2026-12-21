// SPDX-License-Identifier: MIT
#include "TestSounds.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ei::perc {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr std::array<double, 8> seconds{0.45, 0.25, 0.35, 0.08, 0.45, 0.35, 0.06, 0.35};
constexpr double tailFadeSeconds = 0.002;

bool usableRate(double rate) noexcept { return std::isfinite(rate) && rate >= 8000.0 && rate <= 768000.0; }

// White noise in [-1, 1] from an integer hash of the index: fixed, not random.
double hashNoise(std::uint32_t index, std::uint32_t seed) noexcept {
    std::uint32_t x = index * 747796405u + seed * 2891336453u + 1u;
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return static_cast<double>(x) / 2147483647.5 - 1.0;
}

// A sine whose frequency glides from 'start' down to 'end' with time constant 'glide'.
struct Glide {
    double phase = 0.0;
    double next(double t, double rate, double start, double end, double glide) noexcept {
        const double f = end + (start - end) * std::exp(-t / glide);
        const double v = std::sin(phase);
        phase += 2.0 * pi * f / rate;
        return v;
    }
};

void generate(int sound, double rate, std::vector<double>& x) {
    const auto n = x.size();
    Glide body;
    double prev = 0.0, prev2 = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double noise = hashNoise(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(sound + 1));
        const double d1 = noise - prev;                 // brighter noise
        const double d2 = d1 - (prev - prev2);          // brighter still
        prev2 = prev;
        prev = noise;
        double v = 0.0;
        switch (sound) {
        case 0: // kick: pitched body falling from 150 Hz to 50 Hz
            v = body.next(t, rate, 150.0, 50.0, 0.03) * std::exp(-t / 0.12);
            break;
        case 1: // snare: 185 Hz body and a bright noise burst
            v = 0.7 * std::sin(2.0 * pi * 185.0 * t) * std::exp(-t / 0.04) + 0.5 * d1 * std::exp(-t / 0.07);
            break;
        case 2: { // clap: three quick noise bursts, then a tail
            const double burst = t < 0.03 ? std::exp(-std::fmod(t, 0.01) / 0.003) : 0.0;
            const double tail = t >= 0.03 ? std::exp(-(t - 0.03) / 0.08) : 0.0;
            v = d1 * (burst + 0.8 * tail);
            break;
        }
        case 3: // closed hat: very bright noise, short
            v = d2 * std::exp(-t / 0.015);
            break;
        case 4: // open hat: very bright noise, long
            v = d2 * std::exp(-t / 0.12);
            break;
        case 5: // tom: pitched body falling from 170 Hz to 110 Hz
            v = body.next(t, rate, 170.0, 110.0, 0.05) * std::exp(-t / 0.15);
            break;
        case 6: // rim: two short tones, woody
            v = std::sin(2.0 * pi * 1700.0 * t) * std::exp(-t / 0.008)
              + 0.6 * std::sin(2.0 * pi * 420.0 * t) * std::exp(-t / 0.012);
            break;
        case 7: // bell: two rounded square tones at 540 and 800 Hz
            v = (std::tanh(3.0 * std::sin(2.0 * pi * 540.0 * t)) + std::tanh(3.0 * std::sin(2.0 * pi * 800.0 * t)))
              * std::exp(-t / 0.09);
            break;
        default:
            break;
        }
        x[i] = v;
    }
}
}

double testSoundSeconds(int sound) noexcept {
    return sound >= 0 && sound < static_cast<int>(seconds.size()) ? seconds[static_cast<std::size_t>(sound)] : 0.0;
}

std::vector<float> makeTestSound(int sound, double sampleRateHz) {
    const double rate = usableRate(sampleRateHz) ? sampleRateHz : 48000.0;
    const auto length = static_cast<std::size_t>(std::lround(testSoundSeconds(sound) * rate));
    if (length == 0) return {};
    std::vector<double> x(length);
    generate(sound, rate, x);

    // Linear fade over the last 2 ms, ending at exactly zero.
    const auto fade = std::min<std::size_t>(length, static_cast<std::size_t>(std::lround(tailFadeSeconds * rate)) + 1);
    for (std::size_t k = 0; k < fade; ++k)
        x[length - 1 - k] *= static_cast<double>(k) / static_cast<double>(fade - 1 == 0 ? 1 : fade - 1);

    double peak = 0.0;
    for (double v : x) peak = std::max(peak, std::abs(v));
    std::vector<float> out(length, 0.0f);
    if (peak > 0.0)
        for (std::size_t i = 0; i < length; ++i)
            out[i] = static_cast<float>(testSoundPeak * (x[i] / peak));
    return out;
}
}
