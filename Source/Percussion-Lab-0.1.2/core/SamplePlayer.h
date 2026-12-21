// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ei::perc {
// One-shot sample playback for one row: the path every drum sound takes, test sounds included.
// The player reads a sample buffer it does not own; the buffer must outlive the sound.
// Each sample depends only on its position, so any split into render calls gives identical output.
class SamplePlayer {
public:
    static constexpr double releaseSeconds = 0.002; // fade on release, to avoid a click

    void prepare(double sampleRateHz) noexcept {
        const double rate = std::isfinite(sampleRateHz) && sampleRateHz > 0 ? sampleRateHz : 48000.0;
        fadeLength = static_cast<std::uint32_t>(std::max(1L, std::lround(rate * releaseSeconds)));
        silence();
    }

    // Starts the sample from its first frame at the next rendered sample. A retrigger cuts the
    // sound that is playing.
    void trigger(const float* data, std::uint32_t length, float gain) noexcept {
        sample = data;
        size = data ? length : 0;
        position = 0;
        level = gain;
        fadeLeft = 0;
    }

    // Fades out over releaseSamples(); output is zero from then on.
    void release() noexcept {
        if (active() && fadeLeft == 0) fadeLeft = fadeLength;
    }

    // Output is zero from the next rendered sample.
    void silence() noexcept {
        position = size;
        fadeLeft = 0;
    }

    bool active() const noexcept { return sample != nullptr && position < size; }
    std::uint32_t releaseSamples() const noexcept { return fadeLength; }

    // Adds 'count' samples to 'out'.
    void renderAdd(float* out, std::uint32_t count) noexcept {
        for (std::uint32_t i = 0; i < count && active(); ++i) {
            float v = sample[position++] * level;
            if (fadeLeft > 0) {
                v *= static_cast<float>(fadeLeft) / static_cast<float>(fadeLength);
                if (--fadeLeft == 0) position = size;
            }
            out[i] += v;
        }
    }

private:
    const float* sample = nullptr;
    std::uint32_t size = 0;
    std::uint32_t position = 0;
    std::uint32_t fadeLength = 96;
    std::uint32_t fadeLeft = 0;
    float level = 0.0f;
};
}
