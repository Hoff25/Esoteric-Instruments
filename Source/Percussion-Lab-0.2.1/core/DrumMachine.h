// SPDX-License-Identifier: MIT
#pragma once
#include "DrumKit.h"
#include "SamplePlayer.h"
#include "StepClock.h"
#include <array>
#include <cstdint>
#include <vector>

namespace ei::perc {
// Eight sample-playing rows driven by one internal clock. Audio thread only, except prepare().
// The pattern is read at each step start, so an edit takes effect the next time its step comes round.
class DrumMachine {
public:
    static constexpr float hitGain = 0.6f;
    static constexpr float accentGain = 1.0f;
    static constexpr float outputLimit = 0.95f; // safety clamp on the summed output
    static constexpr double longestTailSeconds = 3.0; // pitch at its lowest, then the lowest filter ringing

    DrumMachine() { prepare(48000.0); }

    // Builds the sound bank at this rate (allocates: not on the audio thread). Stops and silences.
    // Unusable rates fall back to 48 kHz.
    void prepare(double sampleRateHz);

    // Step 1 starts at the next rendered sample. No effect while playing.
    void play() noexcept;
    // Stops the clock and releases every row (2 ms fade).
    void stop() noexcept;
    bool playing() const noexcept { return isPlaying; }
    // The step whose start was rendered last, 0 to 15; -1 when stopped.
    int currentStep() const noexcept { return isPlaying ? step : -1; }

    // Triggers every row mapped to 'note' at the next rendered sample, at accent level scaled by
    // velocity / 127. Velocity 0 does nothing.
    void noteOn(int note, int velocity, const SharedPattern& pattern) noexcept;
    void releaseAll() noexcept;  // 2 ms fade on every row
    void silenceAll() noexcept;  // zero from the next sample

    // Writes 'count' samples, overwriting 'out'.
    void render(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept;

    double sampleRate() const noexcept { return rate; }
    const std::vector<float>& sound(int index) const noexcept { return bank[static_cast<std::size_t>(index)]; }
    std::uint32_t releaseSamples() const noexcept { return voices[0].releaseSamples(); }
    // Largest magnitude before the safety clamp since the last resetPeak().
    float peakBeforeLimit() const noexcept { return peak; }
    void resetPeak() noexcept { peak = 0.0f; }

private:
    void trigger(int row, float gain, const SharedPattern& pattern) noexcept;
    void renderVoices(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept;

    double rate = 48000.0;
    std::uint32_t clockRate = 48000;
    std::array<std::vector<float>, soundCount> bank;
    std::array<SamplePlayer, rowCount> voices;
    ei::acid::StepClock clock{48000};
    bool isPlaying = false;
    int step = -1;
    float peak = 0.0f;
};
}
