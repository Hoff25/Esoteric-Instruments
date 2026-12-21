// SPDX-License-Identifier: MIT
#include "ClickVoice.h"
#include <cmath>

namespace ei::perc {
namespace {
constexpr double twoPi = 6.283185307179586476925286766559;
bool usableRate(double hz) noexcept { return std::isfinite(hz) && hz >= 8000.0 && hz <= 768000.0; }
}

void ClickVoice::prepare(double sampleRateHz) noexcept {
    rate = usableRate(sampleRateHz) ? sampleRateHz : 48000.0;
    length = static_cast<std::uint32_t>(std::lround(lengthSeconds * rate));
    // About -70 dB (e^-8) at the last sample, so the cut at the end is inaudible.
    decayPerSample = 8.0 / static_cast<double>(length);
    silence();
}

void ClickVoice::render(float* out, std::uint32_t count) noexcept {
    std::uint32_t at = index;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (at < length) {
            const double n = static_cast<double>(at);
            out[i] = static_cast<float>(peak * std::cos(twoPi * frequencyHz * n / rate)
                                        * std::exp(-decayPerSample * n));
            ++at;
        } else {
            out[i] = 0.0f;
        }
    }
    index = at;
}
}
