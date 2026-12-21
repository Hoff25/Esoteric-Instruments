// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Devices.h"
#include <cmath>

namespace emx {

// Monophonic. Every hit latches its own sound and quarter-note length.
class RainKick {
    static constexpr double tau = 6.283185307179586;
    double dt = 1. / 48000, dcRate = 0, edgeRate = 0;
    double tune = 1, punch = 1, drive = 1, tail = 0, bend = 0, grit = 0;
    double amplitude = 0, end = 0, phase = 0, dc = 0, edge = 0;
    double last = 0, carry = 0, fade = 0;
    int frame = 0;

    static double rise(double x) noexcept {
        return x <= 0 ? 0 : x >= 1 ? 1 : .5 - .5 * std::cos(.5 * tau * x);
    }

    static double bell(double x) noexcept { return std::exp(-x * x); }

    // Keep the clean bottom of the waveform and round off only the crests.
    static double knee(double x) noexcept {
        const double excess = std::abs(x) - .88;
        if (excess <= 0) return x;
        return std::copysign(.88 + excess / (1 + 6 * excess), x);
    }

    double strike(double t, double p) const noexcept {
        const double skin = std::exp(-t / .098) * (.84 + .23 * bell((t - .038) / .031));
        const double body = skin * (std::sin(p) + .15 * std::sin(2 * p + .34)
                                                  + .08 * std::sin(3 * p + .28));
        double tap = 0;
        if (t < .070) {
            // Short inharmonic attack with a repeatable, phase-modulated click.
            const double click = std::sin(tau * 3671 * t + 2.8 * std::sin(tau * 1433 * t))
                               + std::sin(tau * 5839 * t + 1.9 * std::sin(tau * 2081 * t));
            tap = punch * (.64 * std::exp(-t / .0054) * std::sin(2.07 * p)
                        + .37 * std::exp(-t / .011) * std::sin(1.47 * p + .33)
                        + .23 * std::exp(-t / .0026) * click) * (1 - rise((t - .050) / .020));
        }
        const double core = .70 * std::tanh(2.94 * drive * (body + tap)) + .40 * body + .33 * tap;
        const double snap = std::tanh(4.5 * core) - .75 * core;
        return (core + .43 * punch * snap * (1 - rise(t / .105)))
             * rise(t / .00055) * (1 - rise((t - .113) / .072));
    }

    double rumble(double t, double p, double u) noexcept {
        // u runs from zero at 90 ms to one at the end of the hit. Broad
        // gestures follow the beat, while the little pressure pulses run free.
        const double r = p - .16;
        const double rasp = std::sin(3 * r + .69 + .30 * std::sin(r))
                          + .45 * std::sin(4 * r - .22 + .27 * std::sin(1.018 * r));
        const double air = std::sin(tau * 137 * t + 1.6 * std::sin(tau * 61 * t))
                         + .7 * std::sin(tau * 241 * t + 1.2 * std::sin(tau * 87 * t));
        const double bloom = 1 + .64 * bell((u - .672) / .0795);
        const double x = .76 * std::sin(p) + .14 * std::sin(2 * p + .8)
                       + grit * bloom * (.104 * rasp + .032 * air);
        const double pulse = .86 + .13 * std::cos(tau * 10 * (t - .19))
                                 + .09 * std::cos(tau * 5 * (t - .18));
        const double z = (.68 * std::tanh(1.94 * drive * x) + .33 * x) * pulse;
        // High-pass just the distorted parallel path to preserve sub pitch.
        const double hot = z * (1 + .18 * air);
        const double dirt = std::tanh(3.41 * hot + .48 * hot * hot) - .89 * z;
        edge += edgeRate * (dirt - edge);
        return tail * (.86 * z + .269 * grit * (dirt - edge))
             * rise(u / .278) * (1 - rise((u - .768) / .219));
    }

public:
    void reset(int sampleRate) noexcept {
        *this = RainKick{};
        dt = 1. / (sampleRate > 0 ? sampleRate : 48000);
        dcRate = 1 - std::exp(-tau * 14 * dt);
        edgeRate = 1 - std::exp(-tau * 94 * dt);
    }

    void cut() noexcept {
        if (end <= 0) return;
        carry = last;
        fade = carry == 0 ? 0 : 1;
        end = 0;
    }

    void hit(const int* k, int tempoTenths, double gain) noexcept {
        cut();
        tune = std::exp2((k[KTune] - 64) * (7. / (64 * 12)));
        punch = k[KPunch] / 80.;
        drive = std::exp2((k[KDrive] - 74) / 47.);
        tail = .69 * k[KTail] / 92.;
        bend = (k[KBend] - 64) * (5. / (32 * 12));
        grit = k[KGrit] / 80.;
        const double beat = 600. / (tempoTenths > 0 ? tempoTenths : 1500);
        end = k[KDecay] <= 115 ? .070 + (beat - .078) * k[KDecay] / 115.
                               : beat - .008 * (127 - k[KDecay]) / 12.;
        amplitude = gain;
        frame = 0;
        phase = dc = edge = 0;
    }

    double tick() noexcept {
        double out = 0;
        const double t = frame * dt;
        if (t < end) {
            ++frame;
            double hz = 54.8 + (.37 + .63 * punch) * (129 * std::exp(-t / .0085)
                      + 245 * std::exp(-t / .00165)) + 24 * std::exp(-t / .036);
            const double p = phase + .16;
            double signal = t < .185 ? strike(t, p) : 0;
            if (t > .090 && tail > 0) {
                const double u = (t - .090) / (end - .090);
                const double target = 47.6045 * std::exp2(bend * (rise(u / .815) - .5));
                hz += (target - hz) * rise(u / .156);
                signal += rumble(t, p, u);
            }
            phase += tau * dt * tune * hz;
            dc += dcRate * (signal - dc);
            // Finish on the last sample, including at a full-quarter decay.
            // A hit on the very next sample then starts without a crossfade.
            const double remaining = end - frame * dt;
            if (remaining <= 1e-10) end = 0;
            else out = amplitude * knee(signal - dc) * rise(remaining / .0125);
        }
        // Restart even a rapid roll from the actual preceding output. A cut
        // uses the same short crossfade, with silence as the destination.
        if (fade > 0) {
            out += (carry - out) * rise(fade);
            fade -= dt / .0025;
        }
        last = out;
        return out;
    }
};

} // namespace emx
