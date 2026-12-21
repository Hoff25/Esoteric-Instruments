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
    lastMuted = 0;
    outputGain = 1.0;
    outputGlide = 1.0 - std::exp(-1.0 / (0.010 * rate)); // about 10 ms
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

void DrumMachine::noteOn(int note, int velocity, SharedPattern& pattern, Performance& live) noexcept {
    // The adapter rendered [block start, MIDI offset). If 01 is *at* this offset, the next render
    // has not seen it yet. Peek using the same clock, including host rounding, jumps and PPQ anchor.
    // Only the real render advances time and triggers the programmed steps.
    if (velocity > 0 && isPlaying && live.queuedReturn.pending()) {
        const auto inspect = [&](std::uint32_t, int index, ei::acid::StepBoundary type) {
            if (index == 0 && type == ei::acid::StepBoundary::start)
                live.queuedReturn.apply(pattern, live.muted);
        };
        if (hostLed) {
            auto peek = hostClock;
            peek.advance(1, host, [] {}, inspect);
        } else {
            auto peek = clock;
            const auto tempo = static_cast<std::uint32_t>(pattern.tempoBpm.load(std::memory_order_relaxed));
            peek.advance(1, tempo * ei::acid::StepClock::unitsPerBpm, inspect);
        }
    }
    noteOn(note, velocity, pattern);
}

void DrumMachine::renderVoices(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept {
    for (int row = 0; row < rowCount; ++row) {
        auto& v = voices[static_cast<std::size_t>(row)];
        v.setShape(pattern.voiceShape(row));
        v.renderAdd(out, count);
    }
}

// A row muted since the last look fades what it plays. A sound that has not started yet, such as a MIDI note on
// this very sample, plays on: mutes silence the row's steps only.
void DrumMachine::releaseNewlyMuted(RowMask muted) noexcept {
    const RowMask newly = static_cast<RowMask>(muted & ~lastMuted);
    lastMuted = muted;
    for (int row = 0; row < rowCount; ++row)
        if ((newly & rowBit(row)) != 0 && voices[static_cast<std::size_t>(row)].started()) voices[static_cast<std::size_t>(row)].release();
}

void DrumMachine::render(float* const* out, int channels, std::uint32_t count, const SharedPattern& pattern) noexcept {
    renderWith(out, channels, count, pattern, nullptr, nullptr);
}

void DrumMachine::render(float* const* out, int channels, std::uint32_t count, SharedPattern& pattern, Performance& live) noexcept {
    renderWith(out, channels, count, pattern, &pattern, &live);
}

// 'writable' and 'live' are null for the first overload; for the second, 'writable' is 'pattern' itself.
void DrumMachine::renderWith(float* const* out, int channels, std::uint32_t count, const SharedPattern& pattern, SharedPattern* writable, Performance* live) noexcept {
    float* const mix = out[0];
    std::fill(mix, mix + count, 0.0f);
    std::uint32_t cursor = 0;
    RowMask muted = 0;
    if (live) {
        muted = live->muted.load(std::memory_order_relaxed);
        releaseNewlyMuted(muted);
    }
    const MasterSettings masterBefore = pattern.masterSettings();
    std::uint32_t returnedAt = count; // where a queued Return was put back; count if none was
    const auto onBoundary = [&](std::uint32_t offset, int index, ei::acid::StepBoundary type) {
        if (type != ei::acid::StepBoundary::start) return;
        renderVoices(mix + cursor, offset - cursor, pattern);
        cursor = offset;
        step = index;
        if (live) {
            // Just before step 1's hits: the marked kit is back for them, and nothing has to be triggered twice.
            if (index == 0 && live->queuedReturn.apply(*writable, live->muted)) returnedAt = offset;
            muted = live->muted.load(std::memory_order_relaxed);
            releaseNewlyMuted(muted);
        }
        for (int row = 0; row < rowCount; ++row) {
            const Step s = pattern.step(row, index);
            if (s != Step::rest && (muted & rowBit(row)) == 0) trigger(row, s == Step::accent ? accentGain : hitGain, pattern);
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
    if (returnedAt < count) {
        // The master settings change where the kit came back, not at the start of the block.
        float* const tail[2] = {out[0] + returnedAt, out[channels > 1 ? 1 : 0] + returnedAt};
        master.process(out, channels, returnedAt, masterBefore);
        master.process(tail, channels, count - returnedAt, pattern.masterSettings());
    } else {
        master.process(out, channels, count, pattern.masterSettings());
    }
    const int db = live ? std::clamp(live->outputDb.load(std::memory_order_relaxed), minOutputDb, maxOutputDb) : unityOutputDb;
    const double wanted = db <= minOutputDb ? 0.0 : std::pow(10.0, db / 20.0);
    const bool trimmed = outputGain != 1.0 || wanted != 1.0;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (trimmed) {
            outputGain = std::abs(wanted - outputGain) < 1.0e-6 ? wanted : outputGain + (wanted - outputGain) * outputGlide;
            for (int c = 0; c < channels; ++c) out[c][i] = static_cast<float>(out[c][i] * outputGain);
        }
        for (int c = 0; c < channels; ++c) {
            peak = std::max(peak, std::abs(out[c][i]));
            out[c][i] = std::clamp(out[c][i], -outputLimit, outputLimit);
        }
    }
}
}
