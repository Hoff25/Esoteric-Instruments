// SPDX-License-Identifier: MIT
#pragma once
#include "MasterBus.h"
#include "VoiceShape.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <string>

// The eight-row pattern: rows, steps, sound assignments, MIDI notes, voice shaping, master effects and tempo.
namespace ei::perc {
constexpr int rowCount = 8;
constexpr int stepCount = 16;
constexpr int soundCount = 8;
constexpr int minTempoBpm = 40;
constexpr int maxTempoBpm = 300;

enum class Step : std::uint8_t { rest = 0, hit = 1, accent = 2 };

// Row names, in row order. The eight test sounds use the same names and order.
inline const char* rowName(int row) noexcept {
    static constexpr const char* names[rowCount] = {"Kick", "Snare", "Clap", "Closed hat",
                                                    "Open hat", "Tom", "Rim", "Bell"};
    return row >= 0 && row < rowCount ? names[row] : "";
}
inline const char* soundName(int sound) noexcept { return rowName(sound); }

// General MIDI drum notes: kick 36, snare 38, clap 39, closed hat 42, open hat 46, low tom 45,
// side stick 37, cowbell 56.
constexpr std::array<std::uint8_t, rowCount> defaultNotes{36, 38, 39, 42, 46, 45, 37, 56};

struct Pattern {
    std::array<std::array<Step, stepCount>, rowCount> steps{};
    std::array<std::uint8_t, rowCount> sound{0, 1, 2, 3, 4, 5, 6, 7};
    std::array<std::uint8_t, rowCount> note = defaultNotes;
    std::array<VoiceShape, rowCount> shape{}; // neutral
    MasterSettings master{};                  // both effects bypassed
    int tempoBpm = 120;

    bool operator==(const Pattern& o) const noexcept {
        return steps == o.steps && sound == o.sound && note == o.note && shape == o.shape && master == o.master && tempoBpm == o.tempoBpm;
    }
    bool operator!=(const Pattern& o) const noexcept { return !(*this == o); }
};

// One row as 16 characters: '.' rest, 'x' hit, 'X' accent.
inline std::string rowToText(const std::array<Step, stepCount>& row) {
    std::string text(stepCount, '.');
    for (int s = 0; s < stepCount; ++s)
        text[static_cast<std::size_t>(s)] = row[static_cast<std::size_t>(s)] == Step::accent ? 'X'
                                          : row[static_cast<std::size_t>(s)] == Step::hit    ? 'x' : '.';
    return text;
}

// False, with 'row' unchanged, unless 'text' is exactly 16 of '.', 'x' and 'X'.
inline bool rowFromText(const std::string& text, std::array<Step, stepCount>& row) noexcept {
    if (text.size() != static_cast<std::size_t>(stepCount)) return false;
    std::array<Step, stepCount> parsed{};
    for (std::size_t s = 0; s < text.size(); ++s) {
        if (text[s] == '.') parsed[s] = Step::rest;
        else if (text[s] == 'x') parsed[s] = Step::hit;
        else if (text[s] == 'X') parsed[s] = Step::accent;
        else return false;
    }
    row = parsed;
    return true;
}

inline bool isValid(const Pattern& p) noexcept {
    if (p.tempoBpm < minTempoBpm || p.tempoBpm > maxTempoBpm || !isValid(p.master)) return false;
    for (int r = 0; r < rowCount; ++r) {
        if (p.sound[static_cast<std::size_t>(r)] >= soundCount || p.note[static_cast<std::size_t>(r)] > 127) return false;
        if (!isValid(p.shape[static_cast<std::size_t>(r)])) return false;
        for (auto s : p.steps[static_cast<std::size_t>(r)])
            if (s != Step::rest && s != Step::hit && s != Step::accent) return false;
    }
    return true;
}

// The groove a new instrument opens with: four on the floor at 128 BPM.
inline Pattern starterPattern() {
    static constexpr const char* rows[rowCount] = {
        "X...x...x...x...",  // Kick
        "..............x.",  // Snare
        "....X.......x...",  // Clap
        "..x...x...x...x.",  // Closed hat
        "...........x....",  // Open hat
        ".............x..",  // Tom
        "...x......x.....",  // Rim
        ".......x........"}; // Bell
    Pattern p;
    p.tempoBpm = 128;
    for (int r = 0; r < rowCount; ++r) rowFromText(rows[r], p.steps[static_cast<std::size_t>(r)]);
    return p;
}

// The pattern shared between the editor (message thread) and the audio thread, without locks.
// Each value is its own atomic, so an edit is seen whole at the next step the audio thread reads.
struct SharedPattern {
    std::array<std::array<std::atomic<std::uint8_t>, stepCount>, rowCount> steps;
    std::array<std::atomic<std::uint8_t>, rowCount> sound;
    std::array<std::atomic<std::uint8_t>, rowCount> note;
    std::array<std::array<std::atomic<std::int16_t>, controlCount>, rowCount> shape;
    std::array<std::atomic<std::int16_t>, masterControlCount> master;
    std::atomic<int> tempoBpm;

    explicit SharedPattern(const Pattern& p = Pattern{}) noexcept { store(p); }

    void store(const Pattern& p) noexcept {
        for (std::size_t r = 0; r < rowCount; ++r) {
            for (std::size_t s = 0; s < stepCount; ++s)
                steps[r][s].store(static_cast<std::uint8_t>(p.steps[r][s]), std::memory_order_relaxed);
            sound[r].store(p.sound[r], std::memory_order_relaxed);
            note[r].store(p.note[r], std::memory_order_relaxed);
            for (std::size_t c = 0; c < controlCount; ++c) shape[r][c].store(p.shape[r].values[c], std::memory_order_relaxed);
        }
        for (std::size_t c = 0; c < masterControlCount; ++c) master[c].store(p.master.values[c], std::memory_order_relaxed);
        tempoBpm.store(p.tempoBpm, std::memory_order_relaxed);
    }

    Pattern load() const noexcept {
        Pattern p;
        for (std::size_t r = 0; r < rowCount; ++r) {
            for (std::size_t s = 0; s < stepCount; ++s)
                p.steps[r][s] = static_cast<Step>(steps[r][s].load(std::memory_order_relaxed));
            p.sound[r] = sound[r].load(std::memory_order_relaxed);
            p.note[r] = note[r].load(std::memory_order_relaxed);
            p.shape[r] = voiceShape(static_cast<int>(r));
        }
        p.master = masterSettings();
        p.tempoBpm = tempoBpm.load(std::memory_order_relaxed);
        return p;
    }

    VoiceShape voiceShape(int row) const noexcept {
        VoiceShape s;
        for (std::size_t c = 0; c < controlCount; ++c)
            s.values[c] = shape[static_cast<std::size_t>(row)][c].load(std::memory_order_relaxed);
        return s;
    }

    MasterSettings masterSettings() const noexcept {
        MasterSettings s;
        for (std::size_t c = 0; c < masterControlCount; ++c) s.values[c] = master[c].load(std::memory_order_relaxed);
        return s;
    }

    Step step(int row, int index) const noexcept {
        return static_cast<Step>(steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(index)]
                                     .load(std::memory_order_relaxed));
    }
};
}
