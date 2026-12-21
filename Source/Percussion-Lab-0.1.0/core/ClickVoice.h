// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace ei::perc {
// P0 test signal, not a drum: a 5 ms cosine burst with an exponential decay.
// Each sample depends only on its index inside the click, so the output is
// identical for any split into render calls. No random number generator.
class ClickVoice {
public:
    static constexpr double lengthSeconds = 0.005;
    static constexpr double frequencyHz = 1500.0;
    static constexpr float peak = 0.9f; // the first sample of every click

    ClickVoice() noexcept { prepare(48000.0); }

    // Rates outside 8 kHz to 768 kHz, or not finite, fall back to 48 kHz. Silences the voice.
    void prepare(double sampleRateHz) noexcept;
    // The click's first sample is the next rendered sample. A retrigger restarts the click.
    void trigger() noexcept { index = 0; }
    // Output is zero from the next rendered sample.
    void silence() noexcept { index = length; }
    // Writes 'count' samples, overwriting 'out'.
    void render(float* out, std::uint32_t count) noexcept;

    bool active() const noexcept { return index < length; }
    std::uint32_t lengthSamples() const noexcept { return length; }

private:
    double rate = 48000.0;
    double decayPerSample = 0.0;
    std::uint32_t length = 0;
    std::uint32_t index = 0;
};
}
