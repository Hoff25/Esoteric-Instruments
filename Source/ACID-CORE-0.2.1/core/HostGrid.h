// SPDX-License-Identifier: MIT
#pragma once
#include "StepClock.h"
#include <cmath>
#include <limits>
#include <optional>

namespace ei::acid {
// A snapshot at the start of one real host callback. barStart is a 4/4 anchor.
struct HostPosition {
    std::optional<double> ppq, barStart;
    std::optional<std::int64_t> sample;
    double bpm = 120;
};

class HostGrid {
public:
    explicit HostGrid(std::uint32_t rate = 48000) noexcept
        : ticksPerHalf(7'500'000LL * rate), sampleRate(rate) {}

    template<class Release, class Visit>
    void advance(std::uint32_t length, const HostPosition& host, Release release, Visit visit) noexcept {
        if (length == 0) return;
        const auto tempo = std::max<std::int64_t>(1, std::llround(host.bpm * StepClock::unitsPerBpm));
        // A 4/4 bar advances the anchor by four quarters without changing this origin.
        const double anchor = host.barStart ? std::remainder(*host.barStart, 4.0) : 0.0;
        double origin = anchor < 0 ? anchor + 4.0 : anchor;
        if (std::abs(std::remainder(origin - previousOrigin, 4.0)) < 1.e-10) origin = previousOrigin;
        const bool positioned = host.ppq.has_value();
        // Bitwig can freeze project samples before Stop while PPQ continues exactly
        // on time. A repeated timestamp alone is ambiguous in that interval.
        const bool frozenSample = positioned && hadPpq && host.sample && host.sample == previousSample
                                  && std::abs(*host.ppq - predictedPpq) <= ppqNoise;
        const bool sampleJump = predictedSample && host.sample && *predictedSample != *host.sample && !frozenSample;
        const bool ppqJump = positioned && hadPpq && std::abs(*host.ppq - predictedPpq) > ppqTolerance;
        const bool newSegment = !active || positioned != hadPpq || sampleJump || ppqJump
                                || origin != previousOrigin;
        if (positioned) {
            const double halves = (*host.ppq - origin) * 8.0;
            half = static_cast<std::int64_t>(std::floor(halves));
            phase = std::llround((halves - static_cast<double>(half)) * static_cast<double>(ticksPerHalf));
        } else if (newSegment) {
            half = 0;
            phase = 0;
        }
        if (newSegment) {
            release();
            // A boundary crossed less than one sample ago rounds up to this sample.
            next = half + (phase < tempo ? 0 : 1);
        }
        // PPQ below zero is pre-roll even if the host supplies a bar anchor.
        next = std::max(next, static_cast<std::int64_t>(std::ceil(-origin * 8.0)));
        const auto endTicks = phase + static_cast<std::int64_t>(length) * tempo;
        const auto endHalf = half + endTicks / ticksPerHalf;
        // Remove double-to-fixed conversion noise (one ten-thousandth of a sample).
        const auto noise = tempo / 10'000;
        while (next <= endHalf + 1) {
            const auto distance = (next - half) * ticksPerHalf - phase - noise;
            const auto offset = distance <= 0 ? 0 : (distance + tempo - 1) / tempo;
            if (offset >= length) break;
            const int withinBar = static_cast<int>((next % 32 + 32) % 32);
            visit(static_cast<std::uint32_t>(offset), withinBar / 2,
                  withinBar % 2 == 0 ? StepBoundary::start : StepBoundary::midpoint);
            ++next;
        }
        half = endHalf;
        phase = endTicks % ticksPerHalf;
        predictedSample.reset();
        previousSample = host.sample;
        if (host.sample && *host.sample <= std::numeric_limits<std::int64_t>::max() - length)
            predictedSample = *host.sample + length;
        if (positioned) predictedPpq = *host.ppq + length * host.bpm / (60.0 * sampleRate);
        ppqTolerance = host.bpm / 60'000.0; // provisional 1 ms for PPQ-only discontinuities
        ppqNoise = host.bpm / (60.0 * sampleRate) * 0.0001;
        previousOrigin = origin;
        hadPpq = positioned;
        active = true;
    }

    void stop() noexcept { active = false; }

private:
    std::int64_t ticksPerHalf, half = 0, phase = 0, next = 0;
    std::uint32_t sampleRate;
    std::optional<std::int64_t> previousSample, predictedSample;
    double predictedPpq = 0, ppqTolerance = 0, ppqNoise = 0, previousOrigin = 0;
    bool active = false, hadPpq = false;
};
}
