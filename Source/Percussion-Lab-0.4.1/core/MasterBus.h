// SPDX-License-Identifier: MIT
#pragma once
#include "VoiceShape.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// The master effects on the sum of the eight voices: distortion, then a stereo-linked compressor.
namespace ei::perc {
enum class MasterControl : std::uint8_t { distortion, drive, compressor, threshold, ratio, attack, release, makeup };
constexpr int masterControlCount = 8;

inline constexpr std::array<ControlInfo, masterControlCount> masterControls{{
    {"distortion", "Distortion", 0, 1, 0},         // 0 is bypass
    {"masterDrive", "Drive", 1, 100, 40, " %"},
    {"compressor", "Compressor", 0, 1, 0},         // 0 is bypass
    {"threshold", "Threshold", -40, 0, -18, " dB"},
    {"ratio", "Ratio", 15, 200, 40, ":1", 10},     // tenths, to 1
    {"attack", "Attack", 1, 1000, 100, " ms", 10}, // tenths of a ms
    {"release", "Release", 10, 1000, 120, " ms"},
    {"makeup", "Makeup", 0, 18, 3, " dB"},         // 3 dB keeps a full kit about as loud as bypassed
}};

constexpr const ControlInfo& info(MasterControl c) noexcept { return masterControls[static_cast<std::size_t>(c)]; }
constexpr bool inRange(MasterControl c, int v) noexcept { return v >= info(c).low && v <= info(c).high; }

using MasterSettings = ControlValues<MasterControl, masterControls>;

// False for a control of an effect that is bypassed.
constexpr bool isHeard(const MasterSettings& s, MasterControl c) noexcept {
    if (c == MasterControl::distortion || c == MasterControl::compressor) return true;
    return s.get(c == MasterControl::drive ? MasterControl::distortion : MasterControl::compressor) != 0;
}

// Processes one or two channels in place. With both effects bypassed the samples are not touched at all.
// Silence in gives silence out: neither effect has a tail. Switching and moving controls glide in about 10 ms.
class MasterBus {
public:
    static constexpr double reference = 0.4; // level that keeps its peak when distorted
    static constexpr double maxGain = 12.0;
    static constexpr double kneeDb = 6.0;

    void prepare(double sampleRateHz) noexcept {
        rate = sampleRateHz;
        glide = 1.0 / (0.010 * rate);
        fresh = true;
        silence();
    }

    // Forgets what went before, so the next samples start from silence.
    void silence() noexcept {
        previous = {};
        held = reduction = 0.0;
    }

    // How far the compressor is turning the mix down now, in dB.
    double reductionDb() const noexcept { return reduction * compressorMix; }

    void process(float* const* out, int channels, std::uint32_t count, const MasterSettings& s) noexcept {
        const double distortionOn = s.get(MasterControl::distortion), compressorOn = s.get(MasterControl::compressor);
        const double driveWanted = s.get(MasterControl::drive) * 0.01, makeupWanted = s.get(MasterControl::makeup);
        if (fresh || distortionMix == 0.0) setDrive(driveWanted); // nothing to glide from
        if (fresh || compressorMix == 0.0) makeup = makeupWanted;
        if (fresh) { distortionMix = distortionOn; compressorMix = compressorOn; }
        fresh = false;

        const double threshold = s.get(MasterControl::threshold), slope = 1.0 - 10.0 / s.get(MasterControl::ratio);
        const double kneeStart = std::pow(10.0, (threshold - kneeDb * 0.5) / 20.0);
        const double attack = 1.0 - std::exp(-1.0 / (s.get(MasterControl::attack) * 0.0001 * rate));
        const double keep = std::exp(-1.0 / (s.get(MasterControl::release) * 0.001 * rate));

        for (std::uint32_t i = 0; i < count; ++i) {
            ramp(distortionMix, distortionOn);
            ramp(compressorMix, compressorOn);
            if (distortionMix > 0.0) {
                if (drive != driveWanted) setDrive(std::abs(driveWanted - drive) < 1.0e-4 ? driveWanted : drive + (driveWanted - drive) * glide);
                for (int c = 0; c < channels; ++c) {
                    const double x = out[c][i];
                    const double y = saturate(previous[static_cast<std::size_t>(c)] * gain, x * gain) * scale;
                    out[c][i] = static_cast<float>(x + distortionMix * (y - x));
                    previous[static_cast<std::size_t>(c)] = x;
                }
            } else {
                for (int c = 0; c < channels; ++c) previous[static_cast<std::size_t>(c)] = out[c][i];
            }
            if (compressorMix > 0.0) {
                makeup = std::abs(makeupWanted - makeup) < 1.0e-3 ? makeupWanted : makeup + (makeupWanted - makeup) * glide;
                double peak = 0.0; // of all channels together, so the stereo image stays put
                for (int c = 0; c < channels; ++c) peak = std::max(peak, std::abs(static_cast<double>(out[c][i])));
                double wanted = 0.0;
                if (peak > kneeStart) {
                    const double over = 20.0 * std::log10(peak) - threshold, into = over + kneeDb * 0.5;
                    wanted = slope * (over >= kneeDb * 0.5 ? over : into * into / (2.0 * kneeDb));
                }
                held = std::max(wanted, held < 1.0e-6 ? 0.0 : held * keep);
                reduction += (held - reduction) * attack;
                if (held == 0.0 && reduction < 1.0e-6) reduction = 0.0;
                const double g = 1.0 + compressorMix * (std::pow(10.0, (makeup - reduction) / 20.0) - 1.0);
                for (int c = 0; c < channels; ++c) out[c][i] = static_cast<float>(out[c][i] * g);
            } else {
                held = reduction = 0.0;
            }
        }
    }

private:
    void ramp(double& mix, double target) const noexcept {
        if (mix < target) mix = std::min(target, mix + glide);
        else if (mix > target) mix = std::max(target, mix - glide);
    }

    void setDrive(double d) noexcept {
        if (d == drive) return;
        drive = d;
        const double g = d * d * maxGain;
        gain = g / reference;
        scale = reference / std::tanh(g);
    }

    // tanh, averaged between two neighbouring samples (first-order antiderivative anti-aliasing). It keeps most
    // of the added harmonics from folding back, and softens the very top, as tape does.
    static double saturate(double from, double to) noexcept {
        const double step = to - from;
        if (std::abs(step) < 1.0e-5) return std::tanh(0.5 * (from + to));
        return (logCosh(to) - logCosh(from)) / step;
    }
    static double logCosh(double x) noexcept {
        const double a = std::abs(x);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
    }

    double rate = 48000.0, glide = 1.0 / 480.0;
    double distortionMix = 0.0, compressorMix = 0.0;
    double drive = 0.0, gain = 0.0, scale = 1.0, makeup = 0.0;
    double held = 0.0, reduction = 0.0; // dB
    std::array<double, 2> previous{};
    bool fresh = true;
};
}
