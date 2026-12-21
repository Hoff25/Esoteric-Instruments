// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace ei::perc {
// One voice's shaping controls. Whole numbers, so a saved pattern reopens exactly.
enum class Control : std::uint8_t {
    filter, cutoff, resonance, envelopeAmount, envelopeDecay, drive, decay, level, lfoTarget, lfoRate, lfoDepth
};
constexpr int controlCount = 11;

enum FilterMode { filterOff, lowPass, bandPass, highPass };
enum LfoTarget { lfoOff, lfoCutoff, lfoPitch };

struct ControlInfo {
    const char* key;  // name in a saved pattern
    const char* name; // name on screen
    int low, high, neutral;
};

constexpr int fullDecay = 2000;  // at this setting the sample plays its own length, with no envelope
constexpr int silentLevel = -60; // at this setting the voice is silent

constexpr std::array<ControlInfo, controlCount> controls{{
    {"filter", "Filter", filterOff, highPass, filterOff},
    {"cutoff", "Cutoff", 20, 20000, 1000},                     // Hz
    {"resonance", "Resonance", 0, 100, 0},                     // percent
    {"envAmount", "Filter env", -60, 60, 0},                   // semitones added to the cutoff at the trigger
    {"envDecay", "Env decay", 5, 2000, 200},                   // ms to fall by 60 dB
    {"drive", "Overdrive", 0, 100, 0},                         // percent
    {"decay", "Amp decay", 5, fullDecay, fullDecay},           // ms to fall by 60 dB
    {"level", "Level", silentLevel, 6, 0},                     // dB
    {"lfo", "LFO to", lfoOff, lfoPitch, lfoOff},
    {"lfoRate", "LFO rate", 10, 2000, 400},                    // hundredths of a Hz
    {"lfoDepth", "LFO depth", 0, 100, 50},                     // percent of 2 octaves (cutoff) or 12 semitones (pitch)
}};

constexpr const ControlInfo& info(Control c) noexcept { return controls[static_cast<std::size_t>(c)]; }

struct VoiceShape {
    std::array<std::int16_t, controlCount> values{};

    constexpr VoiceShape() noexcept {
        for (std::size_t c = 0; c < controls.size(); ++c) values[c] = static_cast<std::int16_t>(controls[c].neutral);
    }
    constexpr int get(Control c) const noexcept { return values[static_cast<std::size_t>(c)]; }
    constexpr void set(Control c, int v) noexcept { values[static_cast<std::size_t>(c)] = static_cast<std::int16_t>(v); }
    bool operator==(const VoiceShape& o) const noexcept { return values == o.values; }
    bool operator!=(const VoiceShape& o) const noexcept { return values != o.values; }
};

// False for a control that cannot be heard in this shape: the filter's while the filter is off, the LFO's
// while it has nothing to move.
constexpr bool isHeard(const VoiceShape& s, Control c) noexcept {
    const bool filtering = s.get(Control::filter) != filterOff;
    switch (c) {
        case Control::cutoff:
        case Control::resonance:
        case Control::envelopeAmount: return filtering;
        case Control::envelopeDecay: return filtering && s.get(Control::envelopeAmount) != 0;
        case Control::lfoRate:
        case Control::lfoDepth: return s.get(Control::lfoTarget) == lfoPitch || (filtering && s.get(Control::lfoTarget) == lfoCutoff);
        default: return true;
    }
}

constexpr bool inRange(Control c, int v) noexcept { return v >= info(c).low && v <= info(c).high; }

constexpr bool isValid(const VoiceShape& s) noexcept {
    for (std::size_t c = 0; c < controls.size(); ++c)
        if (!inRange(static_cast<Control>(c), s.values[c])) return false;
    return true;
}
}
