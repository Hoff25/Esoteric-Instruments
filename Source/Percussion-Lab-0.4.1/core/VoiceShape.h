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
    const char* unit = ""; // shown after the number
    int perUnit = 1;       // steps in one unit: 100 for hundredths of a Hz
};

constexpr int fullDecay = 2000;  // at this setting the sample plays its own length, with no envelope
constexpr int silentLevel = -60; // at this setting the voice is silent

inline constexpr std::array<ControlInfo, controlCount> controls{{
    {"filter", "Filter", filterOff, highPass, filterOff},
    {"cutoff", "Cutoff", 20, 20000, 1000, " Hz"},
    {"resonance", "Resonance", 0, 100, 0, " %"},
    {"envAmount", "Filter env", -60, 60, 0, " st"},         // semitones added to the cutoff at the trigger
    {"envDecay", "Env decay", 5, 2000, 200, " ms"},         // ms to fall by 60 dB
    {"drive", "Overdrive", 0, 100, 0, " %"},
    {"decay", "Amp decay", 5, fullDecay, fullDecay, " ms"}, // ms to fall by 60 dB
    {"level", "Level", silentLevel, 6, 0, " dB"},
    {"lfo", "LFO to", lfoOff, lfoPitch, lfoOff},
    {"lfoRate", "LFO rate", 10, 2000, 400, " Hz", 100},     // hundredths of a Hz
    {"lfoDepth", "LFO depth", 0, 100, 50, " %"},            // percent of 2 octaves (cutoff) or 12 semitones (pitch)
}};

constexpr const ControlInfo& info(Control c) noexcept { return controls[static_cast<std::size_t>(c)]; }

// One value per control in 'table', each at its neutral setting until changed.
template <typename Id, const auto& table>
struct ControlValues {
    std::array<std::int16_t, table.size()> values{};

    constexpr ControlValues() noexcept {
        for (std::size_t c = 0; c < table.size(); ++c) values[c] = static_cast<std::int16_t>(table[c].neutral);
    }
    constexpr int get(Id c) const noexcept { return values[static_cast<std::size_t>(c)]; }
    constexpr void set(Id c, int v) noexcept { values[static_cast<std::size_t>(c)] = static_cast<std::int16_t>(v); }
    bool operator==(const ControlValues& o) const noexcept { return values == o.values; }
    bool operator!=(const ControlValues& o) const noexcept { return values != o.values; }
};

using VoiceShape = ControlValues<Control, controls>;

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

template <typename Id, const auto& table>
constexpr bool isValid(const ControlValues<Id, table>& s) noexcept {
    for (std::size_t c = 0; c < table.size(); ++c)
        if (!inRange(static_cast<Id>(c), s.values[c])) return false;
    return true;
}
}
