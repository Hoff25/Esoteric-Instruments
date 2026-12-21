// SPDX-License-Identifier: MIT
#pragma once
#include "VoiceShape.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ei::perc {
// One voice: one-shot sample playback > filter > overdrive > amplitude envelope and level.
// Every drum sound takes this path, test sounds included. With neutral controls each stage is skipped
// and the output is exactly sample * gain.
// The player reads a sample buffer it does not own; the buffer must outlive the sound.
// Modulation is worked out every 'tick' samples counted from the trigger, and the LFO phase is an
// integer, so any split into render calls gives identical output while the controls stay put.
class SamplePlayer {
public:
    static constexpr double releaseSeconds = 0.002;  // fade on release, to avoid a click
    static constexpr std::uint32_t tick = 16;        // samples between modulation updates
    static constexpr float driveReference = 0.2f;    // sample level the overdrive treats as full scale
    static constexpr double maxDriveGain = 12.0;

    void prepare(double sampleRateHz) noexcept {
        rate = std::isfinite(sampleRateHz) && sampleRateHz > 0 ? sampleRateHz : 48000.0;
        fadeLength = static_cast<std::uint32_t>(std::max(1L, std::lround(rate * releaseSeconds)));
        glide = 1.0 - std::exp(-static_cast<double>(tick) / (0.010 * rate));
        silence();
    }

    // Controls for the samples rendered next. A sounding voice glides to them in about 10 ms; a hit starts on them.
    void setShape(const VoiceShape& s) noexcept { shape = s; }

    // Starts the sample, both envelopes and the LFO from their beginning at the next rendered sample.
    // A retrigger cuts the sound that is playing.
    void trigger(const float* data, std::uint32_t length, float gain) noexcept {
        sample = data;
        size = data ? length : 0;
        position = 0.0;
        level = gain;
        fadeLeft = 0;
        sinceTrigger = lfoPhase = 0;
        filterEnvelope = amplitude = 1.0;
        low = band = 0.0;
        ringing = false;
        sounding = size > 0;
    }

    // Fades out over releaseSamples(); output is zero from then on.
    void release() noexcept {
        if (active() && fadeLeft == 0) fadeLeft = fadeLength;
    }

    // Output is zero from the next rendered sample.
    void silence() noexcept {
        sounding = ringing = false;
        fadeLeft = 0;
    }

    // True while the sample plays, and while a resonant filter still rings after its end.
    bool active() const noexcept { return sounding || ringing; }
    // True once the first sample of the current sound has been rendered.
    bool started() const noexcept { return sinceTrigger > 0; }
    std::uint32_t releaseSamples() const noexcept { return fadeLength; }

    // Adds 'count' samples to 'out'.
    void renderAdd(float* out, std::uint32_t count) noexcept {
        const auto step = static_cast<std::uint32_t>(std::llround(value(Control::lfoRate) * 0.01 * 4294967296.0 / rate));
        for (std::uint32_t i = 0; i < count && active(); ++i) {
            if (sinceTrigger % tick == 0) update(sinceTrigger == 0);
            ++sinceTrigger;
            if (!active()) return; // the ring has died away
            lfoPhase += step;
            float v = nextSample();
            if (filterMode != filterOff) v = filtered(v);
            if (driveGain > 0.0) v = static_cast<float>(std::tanh(driveGain * v / driveReference) * driveScale);
            v *= level;
            if (shaped) {
                v *= static_cast<float>(amplitude * loudness);
                amplitude *= amplitudeStep;
            }
            if (fadeLeft > 0) {
                v *= static_cast<float>(fadeLeft) / static_cast<float>(fadeLength);
                if (--fadeLeft == 0) sounding = ringing = false;
            }
            out[i] += v;
        }
    }

private:
    int value(Control c) const noexcept { return shape.get(c); }

    // Per-sample factor that falls by 60 dB in 'ms', over 'samples' samples.
    double fall(int ms, double samples) const noexcept { return std::exp(-6.907755278982137 * samples / (ms * 0.001 * rate)); }

    // amount 1 lands exactly on the target, so neutral controls stay exact.
    static void approach(double& current, double target, double amount) noexcept {
        current = amount >= 1.0 ? target : current + (target - current) * amount;
    }

    void update(bool first) noexcept {
        const double amount = first ? 1.0 : glide;
        const double lfo = std::sin(lfoPhase * (6.283185307179586 / 4294967296.0)) * value(Control::lfoDepth) * 0.01;
        const int target = value(Control::lfoTarget);

        speed = target == lfoPitch ? std::exp2(lfo) : 1.0; // up to one octave either way

        const int mode = value(Control::filter);
        if (mode != filterMode) {
            if (filterMode == filterOff) low = band = 0.0;
            filterMode = mode;
        }
        approach(cutoffOctave, std::log2(static_cast<double>(value(Control::cutoff))), amount);
        approach(damping, 2.0 - 0.019 * value(Control::resonance), amount); // Q from 0.5 to 10
        // Full resonance would raise a low-pass or high-pass peak by 20 dB, enough for one voice to overload
        // the mix. Share it: the peak rises about 11 dB and the passband drops 9; a band-pass peak rises 9.
        resonanceGain = std::cbrt(damping * 0.5);
        if (filterMode != filterOff) {
            const double octave = cutoffOctave + filterEnvelope * value(Control::envelopeAmount) / 12.0 +
                                  (target == lfoCutoff ? 2.0 * lfo : 0.0);
            const double hz = std::clamp(std::exp2(octave), 20.0, std::min(20000.0, 0.45 * rate));
            const double g = std::tan(3.141592653589793 * hz / rate);
            a1 = 1.0 / (1.0 + g * (g + damping));
            a2 = g * a1;
            a3 = g * a2;
        } else if (ringing) {
            ringing = false;
        }
        filterEnvelope *= fall(value(Control::envelopeDecay), tick);
        if (ringing && std::abs(low) + std::abs(band) < 1.0e-6) ringing = false;

        // The setting glides, not the gain, which would jump audibly over its first steps.
        approach(drive, value(Control::drive) * 0.01, amount);
        if (value(Control::drive) == 0 && drive < 0.005) drive = 0.0;
        driveGain = drive * drive * maxDriveGain;
        driveScale = driveGain > 0.0 ? driveReference / std::tanh(driveGain) : 0.0;

        const int db = value(Control::level), ms = value(Control::decay);
        approach(loudness, db <= silentLevel ? 0.0 : std::pow(10.0, db / 20.0), amount);
        amplitudeStep = ms >= fullDecay ? 1.0 : fall(ms, 1.0);
        shaped = amplitude != 1.0 || amplitudeStep != 1.0 || loudness != 1.0;
    }

    // The next input sample, interpolated only when the pitch LFO has moved off a whole frame.
    float nextSample() noexcept {
        if (!sounding) return 0.0f;
        const auto at = static_cast<std::uint32_t>(position);
        const double part = position - at;
        float v = sample[at];
        if (part > 0.0) v += static_cast<float>(part * ((at + 1 < size ? sample[at + 1] : 0.0f) - v));
        position += speed;
        if (position >= size) {
            sounding = false;
            ringing = filterMode != filterOff;
        }
        return v;
    }

    // Trapezoidal state-variable filter: stable while its cutoff moves.
    float filtered(float input) noexcept {
        const double high = input - low;
        const double newBand = a1 * band + a2 * high, newLow = low + a2 * band + a3 * high;
        band = 2.0 * newBand - band;
        low = 2.0 * newLow - low;
        return static_cast<float>(filterMode == lowPass    ? newLow * resonanceGain
                                  : filterMode == bandPass ? damping * newBand / resonanceGain
                                                           : (input - damping * newBand - newLow) * resonanceGain);
    }

    VoiceShape shape;
    const float* sample = nullptr;
    std::uint32_t size = 0;
    double position = 0.0, speed = 1.0;
    double rate = 48000.0, glide = 0.0;
    std::uint32_t fadeLength = 96, fadeLeft = 0;
    std::uint32_t sinceTrigger = 0, lfoPhase = 0;
    float level = 0.0f;
    bool sounding = false, ringing = false, shaped = false;
    int filterMode = filterOff;
    double cutoffOctave = 0.0, damping = 2.0, resonanceGain = 1.0, filterEnvelope = 1.0;
    double a1 = 0.0, a2 = 0.0, a3 = 0.0, low = 0.0, band = 0.0;
    double drive = 0.0, driveGain = 0.0, driveScale = 0.0;
    double amplitude = 1.0, amplitudeStep = 1.0, loudness = 1.0;
};
}
