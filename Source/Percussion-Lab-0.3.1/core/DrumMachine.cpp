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
    master.prepare(rate);
    clock = ei::acid::StepClock(clockRate);
    hostClock = ei::acid::HostGrid(clockRate);
    isPlaying = hostLed = false;
    step = -1;
    peak = 0.0f;
}

void DrumMachine::play() noexcept {
    if (isPlaying) return;
    clock = ei::acid::StepClock(clockRate); // the first boundary is step 1, at offset 0
    isPlaying = true;
    hostLed = false;
    step = -1;
}

void DrumMachine::followHost(const ei::acid::HostPosition& at) noexcept {
    if (!hostLed) step = -1;
    isPlaying = hostLed = true;
    host = at;
}

void DrumMachine::stop() noexcept {
    isPlaying = hostLed = false;
    hostClock.stop();
    step = -1;
    releaseAll();
}

void DrumMachine::releaseAll() noexcept {
    for (auto& v : voices) v.release();
}

void DrumMachine::silenceAll() noexcept {
    for (auto& v : voices) v.silence();
    master.silence();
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

void DrumMachine::render(float* const* out, int channels, std::uint32_t count, const SharedPattern& pattern) noexcept {
    float* const mix = out[0];
    std::fill(mix, mix + count, 0.0f);
    std::uint32_t cursor = 0;
    const auto onBoundary = [&](std::uint32_t offset, int index, ei::acid::StepBoundary type) {
        if (type != ei::acid::StepBoundary::start) return;
        renderVoices(mix + cursor, offset - cursor, pattern);
        cursor = offset;
        step = index;
        for (int row = 0; row < rowCount; ++row) {
            const Step s = pattern.step(row, index);
            if (s != Step::rest) trigger(row, s == Step::accent ? accentGain : hitGain, pattern);
        }
    };
    if (hostLed) {
        // Where the host starts or jumps, the old sounds fade. A MIDI note on that very sample has been triggered
        // already, but belongs to the new place.
        const auto releaseOld = [this] { for (auto& v : voices) if (v.started()) v.release(); };
        hostClock.advance(count, host, releaseOld, onBoundary);
        // Where the host will be at the next rendered sample, for a block that MIDI notes split up.
        if (host.ppq) *host.ppq += count * host.bpm / (60.0 * rate);
        if (host.sample) *host.sample += count;
    } else if (isPlaying) {
        const int bpm = std::clamp(pattern.tempoBpm.load(std::memory_order_relaxed), minTempoBpm, maxTempoBpm);
        clock.advance(count, static_cast<std::uint32_t>(bpm) * ei::acid::StepClock::unitsPerBpm, onBoundary);
    }
    renderVoices(mix + cursor, count - cursor, pattern);
    for (int c = 1; c < channels; ++c) std::copy(mix, mix + count, out[c]);
    master.process(out, channels, count, pattern.masterSettings());
    for (int c = 0; c < channels; ++c)
        for (std::uint32_t i = 0; i < count; ++i) {
            peak = std::max(peak, std::abs(out[c][i]));
            out[c][i] = std::clamp(out[c][i], -outputLimit, outputLimit);
        }
}
}
