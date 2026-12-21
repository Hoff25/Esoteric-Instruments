// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>

namespace ei::acid {
struct Controls {
    static constexpr float minQ = 0.707f;
    static constexpr float maxQ = 3.0f;
    float cutoffHz = 350.0f;
    float resonanceQ = 0.9f;
    float envOct = 2.0f;
    float decayMs = 180.0f;
    float level = 0.15f;
};

class Ramp {
public:
    void reset(double value) noexcept;
    void restart(double target, int samples) noexcept;
    void to(double target, int samples) noexcept;
    double next() noexcept;
    bool settled() const noexcept { return remaining == 0; }
    double value() const noexcept { return current; }
private:
    double current = 0, target = 0, step = 0;
    int remaining = 0;
};

class Saw {
public:
    double next(double cyclesPerSample) noexcept;
private:
    double phase = 0;
};

class LowPass {
public:
    double next(double input, double cutoffOverRate, double q) noexcept;
private:
    double integrator1 = 0, integrator2 = 0;
};

class Voice {
public:
    void prepare(double sampleRate, Controls initial = {}) noexcept;
    void setControls(Controls controls) noexcept;
    void noteOn(int note, float velocity = 1.0f, bool legato = false) noexcept;
    void noteOff(int note) noexcept;
    void release() noexcept;
    void render(float* output, std::size_t count) noexcept;
    double amplitude() const noexcept { return amp.value(); }
    double filterEnvelope() const noexcept { return env.value(); }
    double midiPitch() const noexcept { return pitch.value(); }
    std::uint64_t clampHits() const noexcept { return clampedSamples; }
private:
    void updatePitchIncrement() noexcept;
    double rate = 48000, pitchIncrement = 0;
    int attackSamples = 144, releaseSamples = 1200, smoothSamples = 480;
    int glideSamples = 2160;
    int activeNote = -1;
    bool sounding = false;
    std::uint64_t clampedSamples = 0;
    Saw saw;
    LowPass filter;
    Ramp amp, env, velocityGain, pitch;
    Ramp logCutoff, resonance, envAmount, decay, level;
    double lastDecay = -1, decayFactor = 0;
};
}
