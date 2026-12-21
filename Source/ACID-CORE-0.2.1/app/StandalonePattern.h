// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PatternPlayer.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <mutex>

namespace ei::app {
class StandalonePattern {
public:
    using Pattern = acid::Pattern;
    using Step = acid::PatternStep;

    Pattern copy() const {
        const std::lock_guard<std::mutex> lock(writerMutex);
        return editable;
    }
    template <class Edit>
    void edit(Edit change) {
        const std::lock_guard<std::mutex> lock(writerMutex);
        change(editable);
        slots[writer] = editable;
        writer = middle.exchange(writer | dirty, std::memory_order_acq_rel) & ~dirty;
    }
    // Audio thread only. The reader owns this slot until its next exchange.
    const Pattern& acquire() noexcept {
        if (middle.load(std::memory_order_acquire) & dirty)
            reader = middle.exchange(reader, std::memory_order_acq_rel) & ~dirty;
        return slots[reader];
    }

    void play() noexcept { transport.fetch_or(1u); }
    void stop() noexcept {
        // A Stop immediately followed by Play must still restart at step 1.
        auto old = transport.load();
        while (!transport.compare_exchange_weak(old, (old + 2u) & ~1u)) {}
    }
    std::atomic<unsigned> transport{0}, resets{0};
    std::atomic<int> playingStep{-1};
    enum ClockFlags { running = 1, localPhase = 2, localTempo = 4, barAnchor = 8,
                      unsupported = 16, noTransport = 32 };
    std::atomic<int> hostClock{noTransport};

    static juce::ValueTree encode(const Pattern& data) {
        juce::ValueTree pattern("PATTERN");
        pattern.setProperty("version",1,nullptr);
        pattern.setProperty("bpm",data.bpm,nullptr);
        for (auto step : data.steps) {
            juce::ValueTree child("STEP");
            child.setProperty("note",step.note,nullptr);
            child.setProperty("gate",int(step.gate),nullptr);
            child.setProperty("slide",int(step.slide),nullptr);
            pattern.appendChild(child,nullptr);
        }
        return pattern;
    }
    static bool decode(const juce::ValueTree& pattern, Pattern& data) {
        auto integer = [](const juce::var& value, int lo, int hi) {
            const auto s = value.toString();
            if (s.isEmpty() || s.length() > 3 || !s.containsOnly("0123456789")) return -1;
            const int n = s.getIntValue();
            return n >= lo && n <= hi ? n : -1;
        };
        if (integer(pattern["version"],1,1) != 1 || pattern.getNumChildren() != 16) return false;
        data.bpm = integer(pattern["bpm"],40,300);
        if (data.bpm < 0) return false;
        for (int i = 0; i < 16; ++i) {
            const auto child = pattern.getChild(i);
            const int note = integer(child["note"],24,72), gate = integer(child["gate"],0,1),
                      slide = integer(child["slide"],0,1);
            if (!child.hasType("STEP") || note < 0 || gate < 0 || slide < 0) return false;
            data.steps[static_cast<std::size_t>(i)] = {note,gate != 0,slide != 0};
        }
        return true;
    }
private:
    static constexpr int dirty = 4;
    mutable std::mutex writerMutex;
    Pattern editable;
    std::array<Pattern,3> slots{};
    int writer = 0, reader = 2;
    std::atomic<int> middle{1};
};
}
