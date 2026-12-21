// SPDX-License-Identifier: MIT
#pragma once
#include "DrumKit.h"
#include "HostGrid.h"
#include "LiveState.h"
#include "MasterBus.h"
#include "SamplePlayer.h"
#include "StepClock.h"
#include <array>
#include <cstdint>
#include <vector>

namespace ei::perc {
// Eight sample-playing rows and the master effects, driven by an internal clock or by a host's position.
// Audio thread only, except prepare().
// The pattern is read at each step start, so an edit takes effect the next time its step comes round.
class DrumMachine {
public:
    static constexpr float hitGain = 0.6f;
    static constexpr float accentGain = 1.0f;
    static constexpr float outputLimit = 0.95f; // safety clamp after the master effects
    static constexpr double longestTailSeconds = 3.0; // pitch at its lowest, then the lowest filter ringing

    DrumMachine() { prepare(48000.0); }

    // Builds the sound bank at this rate (allocates: not on the audio thread). Stops and silences.
    // Unusable rates fall back to 48 kHz.
    void prepare(double sampleRateHz);

    // Step 1 starts at the next rendered sample. No effect while playing.
    void play() noexcept;
    // Plays along with a host instead, whose position at the next rendered sample is 'at'. Call it at the start of
    // every block while the host plays. A start, a loop or any other jump releases every row first.
    void followHost(const ei::acid::HostPosition& at) noexcept;
    // Stops the clock and releases every row (2 ms fade).
    void stop() noexcept;
    bool playing() const noexcept { return isPlaying; }
    // The step whose start was rendered last, 0 to 15; -1 when stopped.
    int currentStep() const noexcept { return isPlaying ? step : -1; }

    // Triggers every row mapped to 'note' at the next rendered sample, at accent level scaled by
    // velocity / 127. Velocity 0 does nothing.
    void noteOn(int note, int velocity, const SharedPattern& pattern) noexcept;
    // At the next in-block sample, take a pending downbeat Return before resolving the note's sound.
    void noteOn(int note, int velocity, SharedPattern& pattern, Performance& live) noexcept;
    void releaseAll() noexcept;  // 2 ms fade on every row
    void silenceAll() noexcept;  // zero from the next sample

    // Writes 'count' samples to one or two channels, overwriting them. Every row sounds; the output is not trimmed.
    void render(float* const* out, int channels, std::uint32_t count, const SharedPattern& pattern) noexcept;
    void render(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept { render(&out, 1, count, pattern); }
    // The same, with the live panel's state. A muted row's steps are silent; muting a row fades what it is playing
    // (2 ms), except a sound that starts on this very sample, such as a MIDI note. A queued Return goes into
    // 'pattern' and the mutes at the start of step 1, before that step's hits. The output is trimmed before the
    // safety clamp; at unity the samples are not touched.
    void render(float* const* out, int channels, std::uint32_t count, SharedPattern& pattern, Performance& live) noexcept;

    double sampleRate() const noexcept { return rate; }
    const std::vector<float>& sound(int index) const noexcept { return bank[static_cast<std::size_t>(index)]; }
    std::uint32_t releaseSamples() const noexcept { return voices[0].releaseSamples(); }
    double gainReductionDb() const noexcept { return master.reductionDb(); } // by the compressor, now
    // Largest magnitude before the safety clamp since the last resetPeak().
    float peakBeforeLimit() const noexcept { return peak; }
    void resetPeak() noexcept { peak = 0.0f; }

private:
    void trigger(int row, float gain, const SharedPattern& pattern) noexcept;
    void renderVoices(float* out, std::uint32_t count, const SharedPattern& pattern) noexcept;
    void renderWith(float* const* out, int channels, std::uint32_t count, const SharedPattern& pattern, SharedPattern* writable, Performance* live) noexcept;
    void releaseNewlyMuted(RowMask muted) noexcept;

    double rate = 48000.0;
    std::uint32_t clockRate = 48000;
    std::array<std::vector<float>, soundCount> bank;
    std::array<SamplePlayer, rowCount> voices;
    MasterBus master;
    ei::acid::StepClock clock{48000};
    ei::acid::HostGrid hostClock{48000};
    ei::acid::HostPosition host;
    bool isPlaying = false, hostLed = false;
    int step = -1;
    float peak = 0.0f;
    RowMask lastMuted = 0;
    double outputGain = 1.0, outputGlide = 1.0 / 480.0;
};
}
