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

    void release(Voice& voice) noexcept {
        if (held) voice.release();
        held = false;
        index = -1;
    }

    void boundary(int stepIndex, StepBoundary type, const Pattern& pattern, Voice& voice) noexcept {
        if (type == StepBoundary::midpoint) {
            if (held && !slide) { voice.release(); held = false; }
            return;
        }
        index = stepIndex;
        const auto step = pattern.steps[static_cast<std::size_t>(index)];
        if (step.gate) voice.noteOn(step.note, 1.0f, held);
        else if (held) voice.release();
        held = step.gate;
        slide = step.slide;
    }

    template <class RenderUntil>
    void advance(std::uint32_t length, const Pattern& pattern, Voice& voice, RenderUntil renderUntil) noexcept {
        advance(length, pattern, voice, renderUntil, [] {});
    }

    template <class RenderUntil, class BeforeDownbeat>
    void advance(std::uint32_t length, const Pattern& pattern, Voice& voice,
                 RenderUntil renderUntil, BeforeDownbeat beforeDownbeat) noexcept {
        clock.advance(length, pattern.bpm * StepClock::unitsPerBpm,
            [&](std::uint32_t offset, int step, StepBoundary type) {
                renderUntil(static_cast<int>(offset));
                if (resetPending && type == StepBoundary::start) {
                    release(voice);
                    firstStep = step;
                    resetPending = false;
                }
                const int nextIndex = (step - firstStep + 16) % 16;
                if (nextIndex == 0 && type == StepBoundary::start) beforeDownbeat();
                boundary(nextIndex, type, pattern, voice);
            });
    }

private:
    StepClock clock;
    int index = -1, firstStep = 0;
    bool held = false, slide = false, resetPending = false;
};
}
