// SPDX-License-Identifier: MIT
#include "AcidVoice.h"
#include <algorithm>
#include <cmath>

namespace ei::acid {
namespace {
constexpr double pi = 3.14159265358979323846;
float bounded(float v, float low, float high, float fallback) noexcept {
    return std::isfinite(v) ? std::clamp(v, low, high) : fallback;
}
Controls boundedControls(Controls c) noexcept {
    const Controls defaults;
    return {bounded(c.cutoffHz,40,8000,defaults.cutoffHz),
            bounded(c.resonanceQ,Controls::minQ,Controls::maxQ,defaults.resonanceQ),
            bounded(c.envOct,0,4,defaults.envOct),
            bounded(c.decayMs,30,1200,defaults.decayMs), bounded(c.level,0,0.5f,0)};
}
}
void Ramp::reset(double v) noexcept {
    current = target = v;
    step = 0;
    remaining = 0;
}
void Ramp::to(double v, int samples) noexcept {
    if (v == target) return;
    restart(v, samples);
}
void Ramp::restart(double v, int samples) noexcept {
    target = v;
    remaining = samples;
    step = (target - current) / remaining;
}
double Ramp::next() noexcept {
    if (remaining > 0) {
        current += step;
        if (--remaining == 0) current = target;
    }
    return current;
}
double Saw::next(double dt) noexcept {
    double value = 2 * phase - 1;
    if (phase < dt) {
        const double t = 1 - phase / dt;
        value += t * t;
    } else if (phase > 1 - dt) {
        const double t = 1 + (phase - 1) / dt;
        value -= t * t;
    }
    phase += dt;
    if (phase >= 1) phase -= 1;
    return value;
}
double LowPass::next(double input, double cutoffOverRate, double q) noexcept {
    const double g = std::tan(pi * cutoffOverRate);
    const double band = (integrator1 + g * (input - integrator2)) / (1 + g * (g + 1 / q));
    const double low = integrator2 + g * band;
    integrator1 = 2 * band - integrator1;
    integrator2 = 2 * low - integrator2;
    return low;
}
void Voice::prepare(double sampleRate, Controls initial) noexcept {
    *this = Voice{};
    rate = std::isfinite(sampleRate) && sampleRate >= 8000 && sampleRate <= 768000
             ? sampleRate : 48000;
    attackSamples = static_cast<int>(std::lround(0.003 * rate));
    releaseSamples = static_cast<int>(std::lround(0.025 * rate));
    smoothSamples = static_cast<int>(std::lround(0.010 * rate));
    glideSamples = static_cast<int>(std::lround(0.045 * rate));
    initial = boundedControls(initial);
    logCutoff.reset(std::log2(static_cast<double>(initial.cutoffHz)));
    resonance.reset(initial.resonanceQ);
    envAmount.reset(initial.envOct);
    decay.reset(initial.decayMs);
    level.reset(initial.level);
}
void Voice::setControls(Controls c) noexcept {
    c = boundedControls(c);
    logCutoff.to(std::log2(static_cast<double>(c.cutoffHz)), smoothSamples);
    resonance.to(c.resonanceQ, smoothSamples);
    envAmount.to(c.envOct, smoothSamples);
    decay.to(c.decayMs, smoothSamples);
    level.to(c.level, smoothSamples);
}
void Voice::updatePitchIncrement() noexcept {
    pitchIncrement = std::min(0.49, 440.0 * std::exp2((pitch.value() - 69) / 12.0) / rate);
}
void Voice::noteOn(int note, float velocity, bool legato) noexcept {
    const bool attack = !legato || activeNote < 0;
    activeNote = std::clamp(note, 0, 127);
    if (attack) {
        pitch.reset(activeNote);
        updatePitchIncrement();
    } else {
        pitch.to(activeNote, glideSamples);
    }
    const auto gain = bounded(velocity,0,1,0);
    if (sounding) velocityGain.to(gain, attackSamples);
    else velocityGain.reset(gain);
    if (attack) {
        // A new attack starts at the instantaneous level, even mid-release.
        amp.restart(1, attackSamples);
        env.restart(1, attackSamples);
    }
    sounding = true;
}
void Voice::noteOff(int note) noexcept {
    if (activeNote == note) release();
}
void Voice::release() noexcept {
    activeNote = -1;
    amp.to(0, releaseSamples);
}
void Voice::render(float* output, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        const double base = logCutoff.next(), q = resonance.next(), amount = envAmount.next();
        const double decayMs = decay.next(), outputLevel = level.next();
        if (!pitch.settled()) {
            pitch.next();
            updatePitchIncrement();
        }
        if (!sounding) { output[i] = 0; continue; }
        if (env.settled()) {
            if (decayMs != lastDecay) {
                lastDecay = decayMs;
                decayFactor = std::exp(std::log(0.01) * 1000 / (rate * decayMs));
            }
            const double next = env.value() * decayFactor;
            env.reset(next < 1e-20 ? 0 : next);
        } else {
            env.next();
        }
        const double cutoff = std::clamp(std::exp2(base + amount * env.value()), 20.0, 0.45 * rate);
        const double low = filter.next(saw.next(pitchIncrement), cutoff / rate, q);
        const double compensation = 1.0 / std::sqrt(std::max(1.0, q));
        const double sample = low * amp.next() * velocityGain.next() * outputLevel * compensation;
        if (std::abs(sample) > 0.95) ++clampedSamples;
        output[i] = static_cast<float>(std::clamp(sample, -0.95, 0.95));
        if (activeNote < 0 && amp.settled()) {
            sounding = false;
            filter = LowPass{};
            env.reset(0);
        }
    }
}
}
