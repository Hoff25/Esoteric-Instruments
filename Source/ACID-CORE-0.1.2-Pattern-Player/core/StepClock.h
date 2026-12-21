// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstdint>

namespace ei::acid {
enum class StepBoundary { start, midpoint };

// Standalone clock for a repeating bar of sixteen sixteenths.
class StepClock {
public:
    static constexpr std::uint32_t unitsPerBpm = 1'000'000;

    explicit StepClock(std::uint32_t sampleRateHz) noexcept
        : ticksPerHalfStep(15ULL * unitsPerBpm * sampleRateHz / 2),
          phase(ticksPerHalfStep) {}

    std::uint64_t samplePosition() const noexcept { return position; }

    // Report boundaries in [0, samples), with a zero-based step index.
    // A caller can split a block at a tempo change and retain fractional phase.
    template <class Visitor>
    void advance(std::uint32_t samples, std::uint32_t tempoMicroBpm, Visitor&& visit) noexcept {
        if (ticksPerHalfStep == 0) return;
        const auto tempo = std::clamp(tempoMicroBpm, 40 * unitsPerBpm, 300 * unitsPerBpm);
        std::uint32_t offset = 0;
        while (offset < samples) {
            while (phase >= ticksPerHalfStep) {
                visit(offset, nextHalfStep / 2,
                      nextHalfStep % 2 == 0 ? StepBoundary::start : StepBoundary::midpoint);
                nextHalfStep = (nextHalfStep + 1) % 32;
                phase -= ticksPerHalfStep;
            }
            // One sample adds 'tempo' ticks. Carry any overshoot into the next half-step.
            const auto untilBoundary = (ticksPerHalfStep - phase + tempo - 1) / tempo;
            const auto span = std::min<std::uint64_t>(samples - offset, untilBoundary);
            phase += span * tempo;
            offset += static_cast<std::uint32_t>(span);
        }
        position += samples;
    }

private:
    std::uint64_t ticksPerHalfStep;
    std::uint64_t phase;
    std::uint64_t position = 0;
    int nextHalfStep = 0;
};
}
