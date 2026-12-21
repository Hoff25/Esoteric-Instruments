// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PatternPlayer.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <mutex>
#include <thread>

namespace ei::app {
class StandalonePattern {
public:
    using Pattern = acid::Pattern;
    using Step = acid::PatternStep;

    // Exactly four stock AudioParameterFloat values, in normalised coordinates.
    // Output, clock, source, channel and transport never enter a mark.
    struct Snapshot {
        Pattern live;
        std::array<Step,16> marked{};
        std::array<float,4> sound{};
        unsigned ticket = 0;
    };
    std::array<juce::RangedAudioParameter*,4> tone{};
    std::atomic<int> hostBpmTenths{0};
    std::atomic<bool> marked{false};
    std::atomic<unsigned> loaded{0}, edits{0}, recalls{0};
    bool queued() const noexcept { return request.load() > completed; }

    Pattern copy() {
        const std::lock_guard<std::mutex> lock(writerMutex);
        settle();
        return editable.live;
    }
    template <class Edit>
    void edit(Edit change) {
        const std::lock_guard<std::mutex> lock(writerMutex);
        settle();
        change(editable.live);
        publish();
        ++edits;
    }
    void mark() {
        const std::lock_guard<std::mutex> lock(writerMutex);
        cancelOrSettle();
        editable.marked = editable.live.steps;
        for (size_t i = 0; i < tone.size(); ++i)
            editable.sound[i] = tone[i]->getValue();
        marked.store(true);
    }
    void toggleReturn(bool playing) {
        const std::lock_guard<std::mutex> lock(writerMutex);
        if (!marked.load()) return;
        settle();
        if (editable.ticket != 0) { cancelOrSettle(); return; }
        if (++serial <= completed) serial = completed + 1;
        editable.ticket = serial;
        if (playing) { request.store(serial); publish(); }
        else { apply(editable); settle(); }
    }
    void replace(const Pattern& data) {
        const std::lock_guard<std::mutex> lock(writerMutex);
        cancelOrSettle();
        marked.store(false);
        editable.live = data;
        publish();
        ++loaded;
    }

    // The control thread delivers notifications only after the sound is current.
    // Read the latest value so a newer automation point wins over the old mark.
    void flushToneChanges() {
        if (notify.exchange(false))
            for (auto* p : tone) p->sendValueChangedMessageToListeners(p->getValue());
    }

    // Audio thread only. The reader owns this slot until its next exchange.
    Snapshot& acquire() noexcept {
        if (middle.load(std::memory_order_acquire) & dirty)
            reader = middle.exchange(reader, std::memory_order_acq_rel) & ~dirty;
        auto& snapshot = slots[reader];
        // An edit published just before the downbeat can still carry that ticket.
        if (snapshot.ticket && snapshot.ticket == lastApplied)
            snapshot.live.steps = snapshot.marked;
        return snapshot;
    }
    bool downbeat(Snapshot& snapshot) noexcept {
        if (!activate(snapshot)) return false;
        lastApplied = snapshot.ticket;
        return true;
    }
    void cancelQueued() noexcept {
        auto pending = request.load();
        if (pending > completed) request.compare_exchange_strong(pending, 0);
    }

    void play() noexcept { transport.fetch_or(1u); }
    void stop() noexcept {
        cancelQueued();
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
    // Only the renderer may claim a queued ticket. Immediate (stopped) recall
    // claims a fresh unpublished ticket on the producer. No retry on audio.
    static constexpr unsigned applying = 1, completed = 2;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    bool activate(Snapshot& snapshot) noexcept {
        unsigned expected = snapshot.ticket;
        if (!expected || !request.compare_exchange_strong(expected, applying)) return false;
        apply(snapshot);
        return true;
    }
    void apply(Snapshot& snapshot) noexcept {
        snapshot.live.steps = snapshot.marked;
        // JUCE 9 AudioParameterFloat::setValue converts and stores a float.
        // It has no listeners or mutex. Never call setValueNotifyingHost here.
        for (size_t i = 0; i < tone.size(); ++i) tone[i]->setValue(snapshot.sound[i]);
        ++recalls; notify.store(true);
        ++edits;
        request.store(completed);
    }
    // Producer only, under writerMutex. No renderer path enters this section.
    void settle() {
        if (!editable.ticket) return;
        unsigned phase = request.load();
        while (phase == applying) { std::this_thread::yield(); phase = request.load(); }
        if (phase > completed) return;
        if (phase == completed) editable.live.steps = editable.marked;
        editable.ticket = 0;
        request.store(0);
        publish();
    }
    void cancelOrSettle() {
        unsigned expected = editable.ticket;
        if (expected) request.compare_exchange_strong(expected, 0);
        settle();
    }
    void publish() {
        slots[writer] = editable;
        writer = middle.exchange(writer | dirty, std::memory_order_acq_rel) & ~dirty;
    }
    std::atomic<unsigned> request{0};
    unsigned serial = completed, lastApplied = 0;
    std::atomic<bool> notify{false};
    static constexpr int dirty = 4;
    mutable std::mutex writerMutex;
    Snapshot editable;
    std::array<Snapshot,3> slots{};
    int writer = 0, reader = 2;
    std::atomic<int> middle{1};
};
}
