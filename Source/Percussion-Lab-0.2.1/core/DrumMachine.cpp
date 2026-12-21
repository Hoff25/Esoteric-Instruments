// SPDX-License-Identifier: MIT
#include "DrumMachine.h"
#include "TestSounds.h"
#include <algorithm>
#include <cmath>

namespace ei::perc {
namespace {
bool usableRate(double r) noexcept { return std::isfinite(r) && r >= 8000.0 && r <= 768000.0; }
}

void DrumMachine::prepare(double sampleRateHz) {
    rate = usableRate(sampleRateHz) ? sampleRateHz : 48000.0;
    clockRate = static_cast<std::uint32_t>(std::lround(rate));
    for (int s = 0; s < soundCount; ++s) bank[static_cast<std::size_t>(s)] = makeTestSound(s, rate);
    for (auto& v : voices) v.prepare(rate); // silences
    clock = ei::acid::StepClock(clockRate);
    isPlaying = false;
    step = -1;
    peak = 0.0f;
}

void DrumMachine::play() noexcept {
    if (isPlaying) return;
    clock = ei::acid::StepClock(clockRate); // the first boundary is step 1, at offset 0
    isPlaying = true;
    step = -1;
}

void DrumMachine::stop() noexcept {
    isPlaying = false;
    step = -1;
    releaseAll();
}

void DrumMachine::releaseAll() noexcept {
    for (auto& v : voices) v.release();
}

void DrumMachine::silenceAll() noexcept {
    for (auto& v : voices) v.silence();
}

void DrumMachine::trigger(int row, float gain, const SharedPattern& pattern) noexcept {
    const auto assigned = pattern.sound[static_cast<std::size_t>(row)].load(std::memory_order_relaxed);
    const auto& sample = bank[std::min<std::size_t>(assigned, soundCount - 1)];
    voices[static_cast<std::size_t>(row)].trigger(sample.data(), static_cast<std::uint32_t>(sample.size()), gain);
}

void DrumMachine::noteOn(int note, int velocity, const SharedPattern& pattern) noexcept {
    if (velocity <= 0) return;
    const float gain = accentGain * static_cast<float>(std::min(velocity, 127)) / 127.0f;
    for (int row = 0; row < rowCount; ++row)
        if (pattern.note[static_cast<std::size_t>(row)].load(std::memory_order_relaxed) == note)
            trigger(row, gain, pattern);
}

void DrumMachine::renderVoices(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept {
    for (int row = 0; row < rowCount; ++row) {
        auto& v = voices[static_cast<std::size_t>(row)];
        v.setShape(pattern.voiceShape(row));
        v.renderAdd(out, count);
    }
}

void DrumMachine::render(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept {
    std::fill(out, out + count, 0.0f);
    std::uint32_t cursor = 0;
    if (isPlaying) {
        const int bpm = std::clamp(pattern.tempoBpm.load(std::memory_order_relaxed), minTempoBpm, maxTempoBpm);
        const auto tempo = static_cast<std::uint32_t>(bpm) * ei::acid::StepClock::unitsPerBpm;
        clock.advance(count, tempo, [&](std::uint32_t offset, int index, ei::acid::StepBoundary type) {
            if (type != ei::acid::StepBoundary::start) return;
            renderVoices(out + cursor, offset - cursor, pattern);
            cursor = offset;
            step = index;
            for (int row = 0; row < rowCount; ++row) {
                const Step s = pattern.step(row, index);
                if (s != Step::rest) trigger(row, s == Step::accent ? accentGain : hitGain, pattern);
            }
        });
    }
    renderVoices(out + cursor, count - cursor, pattern);
    for (std::uint32_t i = 0; i < count; ++i) {
        peak = std::max(peak, std::abs(out[i]));
        out[i] = std::clamp(out[i], -outputLimit, outputLimit);
    }
}
}
