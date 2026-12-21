// SPDX-License-Identifier: MIT
#pragma once
#include "AcidVoice.h"
#include "StepClock.h"
#include <array>

namespace ei::acid {
struct PatternStep {
    int note = 36;
    bool gate = false;
    bool slide = false;
};

struct Pattern {
    std::array<PatternStep,16> steps{};
    int bpm = 120;
};

class PatternPlayer {
public:
    explicit PatternPlayer(std::uint32_t rate = 48000) noexcept : clock(rate) {}
    int currentStep() const noexcept { return index; }
    void resetOnNextStep() noexcept { resetPending = true; }

    template <class RenderUntil>
    void advance(std::uint32_t length, const Pattern& pattern, Voice& voice, RenderUntil renderUntil) noexcept {
        clock.advance(length, pattern.bpm * StepClock::unitsPerBpm,
            [&](std::uint32_t offset, int, StepBoundary boundary) {
                renderUntil(static_cast<int>(offset));
                if (boundary == StepBoundary::midpoint) {
                    if (held && !slide) { voice.release(); held = false; }
                    return;
                }
                if (resetPending) {
                    if (held) voice.release();
                    held = false;
                    index = -1;
                    resetPending = false;
                }
                index = (index + 1) % static_cast<int>(pattern.steps.size());
                const auto step = pattern.steps[static_cast<std::size_t>(index)];
                if (step.gate) voice.noteOn(step.note, 1.0f, held);
                else if (held) voice.release();
                held = step.gate;
                slide = step.slide;
            });
    }

private:
    StepClock clock;
    int index = -1;
    bool held = false, slide = false, resetPending = false;
};
}
