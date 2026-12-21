// SPDX-License-Identifier: MIT
#include "SineSource.h"
#include <algorithm>
#include <cmath>

namespace ei {
void SineSource::prepare(double sampleRate) noexcept {
    sampleRate_ = std::isfinite(sampleRate) && sampleRate >= 8000.0 ? sampleRate : 48000.0;
    phase_ = amplitude_ = target_ = increment_ = 0.0;
    remaining_ = 0;
    running_ = false;
    gain_ = 0.1f;
}
void SineSource::setRunning(bool running) noexcept {
    running_ = running;
    updateTarget();
}
void SineSource::setGain(float gain) noexcept {
    gain_ = std::isfinite(gain) ? std::clamp(gain, 0.0f, 0.2f) : 0.0f;
    updateTarget();
}
void SineSource::updateTarget() noexcept {
    const double next = running_ ? static_cast<double>(gain_) : 0.0;
    if (next == target_) return; // Repeated block controls must not restart ramps.
    target_ = next;
    remaining_ = static_cast<std::size_t>(std::lround(0.010 * sampleRate_));
    increment_ = (target_ - amplitude_) / static_cast<double>(remaining_);
}
void SineSource::process(float* output, std::size_t count) noexcept {
    constexpr double twoPi = 6.283185307179586476925286766559;
    for (std::size_t i = 0; i < count; ++i) {
        if (remaining_ > 0) {
            amplitude_ += increment_;
            if (--remaining_ == 0) amplitude_ = target_;
        }
        output[i] = static_cast<float>(std::sin(twoPi * phase_) * amplitude_);
        phase_ += 440.0 / sampleRate_;
        if (phase_ >= 1.0) phase_ -= 1.0;
    }
}
}
