// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>

namespace ei {
// Audio-thread owned. Commands apply before the next generated sample.
// No allocation, locks, JUCE dependency or autonomous musical decisions.
class SineSource {
public:
    void prepare(double sampleRate) noexcept;
    void setRunning(bool running) noexcept;
    void setGain(float gain) noexcept;
    void process(float* output, std::size_t count) noexcept;
private:
    void updateTarget() noexcept;
    double sampleRate_ = 48000.0;
    double phase_ = 0.0;
    double amplitude_ = 0.0;
    double target_ = 0.0;
    double increment_ = 0.0;
    std::size_t remaining_ = 0;
    float gain_ = 0.1f;
    bool running_ = false;
};
}
