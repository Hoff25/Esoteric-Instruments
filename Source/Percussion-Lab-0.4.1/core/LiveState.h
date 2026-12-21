// SPDX-License-Identifier: MIT
#pragma once
#include "DrumKit.h"
#include <atomic>
#include <cstddef>
#include <cstdint>

// Performance state beside the pattern: row mutes, the output trim and one marked kit. None of it is saved in a
// file or in a host's project. The editor writes it and the audio thread reads it, without locks or waits.
namespace ei::perc {
using RowMask = std::uint8_t;
static_assert(rowCount <= 8, "one bit per row");
constexpr RowMask rowBit(int row) noexcept { return static_cast<RowMask>(1u << row); }

constexpr int minOutputDb = -60; // silent
constexpr int maxOutputDb = 6;
constexpr int unityOutputDb = 0;

// What Mark keeps and Return puts back.
struct Snapshot {
    Pattern kit;
    RowMask muted = 0;
};

// Return puts back the steps, sounds, voices and master settings. The tempo and the MIDI notes stay as they are.
inline void restoreKit(SharedPattern& to, const Pattern& from) noexcept {
    constexpr auto relaxed = std::memory_order_relaxed;
    for (std::size_t r = 0; r < rowCount; ++r) {
        for (std::size_t s = 0; s < stepCount; ++s) to.steps[r][s].store(static_cast<std::uint8_t>(from.steps[r][s]), relaxed);
        to.sound[r].store(from.sound[r], relaxed);
        for (std::size_t c = 0; c < controlCount; ++c) to.shape[r][c].store(from.shape[r].values[c], relaxed);
    }
    for (std::size_t c = 0; c < masterControlCount; ++c) to.master[c].store(from.master.values[c], relaxed);
}

// One queued Return, handed from the message thread to the audio thread. The snapshot is copied into a slot that
// exists from the start, so the audio thread neither allocates nor waits. The message thread writes the slot only
// while nothing is queued; the audio thread reads it only after claiming the queued Return.
class QueuedReturn {
public:
    // Message thread. False, and nothing queued, while an earlier Return is still queued or being applied.
    bool queue(const Snapshot& s) noexcept {
        if (state.load(std::memory_order_acquire) != idle) return false;
        slot = s;
        state.store(queued, std::memory_order_release);
        return true;
    }

    // Either thread. True if a queued Return is now cancelled; false if none was queued or the audio thread is
    // applying it at this moment.
    bool cancel() noexcept {
        int expected = queued;
        return state.compare_exchange_strong(expected, idle, std::memory_order_acq_rel, std::memory_order_acquire);
    }

    // True while a Return is queued or being applied.
    bool pending() const noexcept { return state.load(std::memory_order_acquire) != idle; }
    bool inProgress() const noexcept { return state.load(std::memory_order_acquire) == applying; }

    // Audio thread. Puts a queued snapshot into 'pattern' and 'muted'. False, changing nothing, if none is queued.
    bool apply(SharedPattern& pattern, std::atomic<RowMask>& muted) noexcept {
        int expected = queued;
        if (!state.compare_exchange_strong(expected, applying, std::memory_order_acquire, std::memory_order_relaxed)) return false;
        restoreKit(pattern, slot.kit);
        muted.store(slot.muted, std::memory_order_relaxed);
        applied.fetch_add(1, std::memory_order_release);
        state.store(idle, std::memory_order_release);
        return true;
    }

    // How many Returns apply() has put back.
    std::uint32_t appliedCount() const noexcept { return applied.load(std::memory_order_acquire); }

private:
    enum : int { idle, queued, applying };
    Snapshot slot;
    std::atomic<int> state{idle};
    std::atomic<std::uint32_t> applied{0};
};

// What the audio thread reads beside the pattern.
struct Performance {
    std::atomic<RowMask> muted{0};           // bit r: row r's steps are silent
    std::atomic<int> outputDb{unityOutputDb}; // minOutputDb (silent) to maxOutputDb
    QueuedReturn queuedReturn;
};
}
