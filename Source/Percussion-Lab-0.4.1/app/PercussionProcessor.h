// SPDX-License-Identifier: AGPL-3.0-only
// PERCUSSION LAB adapter: JUCE plumbing around the JUCE-free core.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "DrumKit.h"
#include "DrumMachine.h"
#include "LiveState.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>

class PercussionProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    static constexpr const char* stateTag = "PercussionLab";
    static constexpr int stateFormat = 4;   // 1 was P0's empty state
    static constexpr const char* fileExtension = ".perclab";

    PercussionProcessor();
    ~PercussionProcessor() override { stopTimer(); }

    const juce::String getName() const override { return "PERCUSSION LAB"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return ei::perc::DrumMachine::longestTailSeconds; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool isBusesLayoutSupported(const BusesLayout& buses) const override;

    void prepareToPlay(double rate, int maxBlock) override;
    void releaseResources() override {}
    void reset() override { drums.silenceAll(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void* data, int bytes) override;

    // ---- Controls for the editor and tests (message thread). The audio thread reads them without locks.
    // Stop is a command: each press releases every sounding note at the next block, whether or not
    // the sequencer is running (a MIDI audition while idle included). The play request (bit 0) and
    // the count of Stop presses (the other bits) share one atomic word, so the audio thread always
    // reads both from the same moment: a Stop can never be seen without its cleared play request.
    void setPlaying(bool shouldPlay) noexcept {
        auto now = transport.load(std::memory_order_relaxed);
        std::uint32_t next = 0;
        do {
            const std::uint32_t stops = (now >> 1) + (shouldPlay ? 0u : 1u);
            next = (stops << 1) | (shouldPlay ? 1u : 0u);
        } while (!transport.compare_exchange_weak(now, next, std::memory_order_acq_rel, std::memory_order_relaxed));
        if (!shouldPlay) live.queuedReturn.cancel(); // Stop keeps the variation; the audio thread cancels too
    }
    bool isPlayRequested() const noexcept { return (transport.load(std::memory_order_relaxed) & 1u) != 0; }
    int displayedStep() const noexcept { return shownStep.load(std::memory_order_relaxed); }
    ei::perc::Step getStep(int row, int step) const noexcept { return shared.step(row, step); }
    void setStep(int row, int step, ei::perc::Step value) noexcept;
    void setSound(int row, int sound) noexcept;
    void setNote(int row, int note) noexcept;
    void setTempo(int bpm) noexcept;
    void setControl(int row, ei::perc::Control control, int value) noexcept; // ignores a value out of range
    ei::perc::Pattern getPattern() const noexcept {
        const std::lock_guard<std::mutex> one(loading);
        return coherentPattern();
    }
    void setMaster(ei::perc::MasterControl control, int value) noexcept; // ignores a value out of range
    void setPattern(const ei::perc::Pattern& p) noexcept { if (ei::perc::isValid(p)) replacePattern(p); }
    // Counts whole-pattern loads: setPattern, an opened file, host state, and each Return. The editor drops a value
    // that was still being typed, and a sound still being browsed, when one of them happened.
    std::uint32_t patternLoads() const noexcept {
        return loads.load(std::memory_order_acquire) + live.queuedReturn.appliedCount();
    }
    // The pattern now, the one the host loaded last, and how many it has loaded, all from the same moment.
    struct HostView { ei::perc::Pattern now, loaded; std::uint32_t loads = 0; };
    // Message thread. The editor normally reports its own edits. Keep watching a queued Return
    // if the host closes the editor before the next downbeat.
    void watchReturnAfterClose(const HostView&);
    void finishWatchingReturn(const HostView&);
    HostView hostView() const noexcept {
        const std::lock_guard<std::mutex> one(loading);
        return {coherentPattern(), loadedByHost, hostLoads};
    }
    // Runs 'change', which may set several values. A host may load on another thread: neither can land inside the
    // other. With 'since', a count from patternLoads(), nothing is changed if a pattern was loaded after that.
    // The lock is held for a few reads or stores only, and never by the audio thread.
    // Returns false if nothing was changed.
    template <typename Change>
    bool edit(std::optional<std::uint32_t> since, Change&& change) {
        const std::lock_guard<std::mutex> one(loading);
        if (since && patternLoads() != *since) return false;
        // A read-modify-write gesture reads through the held lock, never by locking getPattern() again.
        if constexpr (std::is_invocable_v<Change, const ei::perc::Pattern&>) change(coherentPattern());
        else change();
        return true;
    }

    // ---- The live panel (message thread): mutes, the output trim, Mark and Return. None of it is saved. A pattern
    // load clears mutes, Mark and any queued Return. Output stays under the player's control.
    void toggleMute(int row) noexcept;
    ei::perc::RowMask mutedRows() const noexcept { return live.muted.load(std::memory_order_relaxed); }
    bool isMuted(int row) const noexcept { return row >= 0 && row < ei::perc::rowCount && (mutedRows() & ei::perc::rowBit(row)) != 0; }
    void setOutputDb(int db) noexcept;
    int outputDb() const noexcept { return live.outputDb.load(std::memory_order_relaxed); }
    // Keeps the pattern and the mutes as they are now, and cancels a queued Return.
    void mark();
    bool hasMark() const;
    // Return: while the sequencer runs, queues the marked kit for the start of step 1; a second press before then
    // cancels it. While stopped, puts it back at once. Tempo, MIDI notes, output and the clock stay as they are.
    enum class ReturnPress { noMark, queued, cancelled, applied, busy };
    ReturnPress pressReturn();
    bool returnPending() const noexcept { return live.queuedReturn.pending(); }
    std::uint32_t returnsApplied() const noexcept { return live.queuedReturn.appliedCount(); } // by the audio thread
    // Counts processed blocks, so the window can tell when its host has stopped calling.
    std::uint32_t processedBlocks() const noexcept { return blocks.load(std::memory_order_relaxed); }

    // The plug-in plays along with its host and has no transport of its own.
    bool followsHost() const noexcept { return wrapperType == wrapperType_VST3; }
    float hostTempo() const noexcept { return shownHostTempo.load(std::memory_order_relaxed); } // 0 while it stands still
    float gainReductionDb() const noexcept { return shownReduction.load(std::memory_order_relaxed); }

    // The saved state, as XML. load returns false, and changes nothing, for anything malformed.
    std::unique_ptr<juce::XmlElement> stateXml() const;
    bool loadStateXml(const juce::XmlElement& xml, bool byHost = false);

    // For tests: the core instrument (sound bank, release length, peak before the safety clamp).
    const ei::perc::DrumMachine& machine() const noexcept { return drums; }

private:
    void timerCallback() override;
    std::optional<HostView> closedWithPendingReturn;
    std::optional<ei::acid::HostPosition> playingHost() const;
    bool sequencerRunning() const noexcept;

    // Message / state threads only, under 'loading'. The audio thread may already own the slot for this
    // downbeat. Let its bounded copy finish before publishing a newer kit or capturing the next mark.
    void cancelBeforeReplace() noexcept {
        live.queuedReturn.cancel();
        while (live.queuedReturn.inProgress()) std::this_thread::yield();
    }

    ei::perc::Pattern coherentPattern() const noexcept {
        for (;;) {
            const auto before = returnsApplied();
            const auto p = shared.load();
            if (!live.queuedReturn.inProgress() && before == returnsApplied()) return p;
        }
    }

    void replacePattern(const ei::perc::Pattern& p, bool byHost = false) noexcept {
        const std::lock_guard<std::mutex> one(loading);
        loads.fetch_add(1, std::memory_order_acq_rel);
        cancelBeforeReplace();
        marks = false;
        shared.store(p);
        live.muted.store(0, std::memory_order_relaxed);
        if (!byHost) return;
        loadedByHost = p;
        ++hostLoads;
    }

    ei::perc::SharedPattern shared{ei::perc::starterPattern()};
    std::atomic<std::uint32_t> loads{0};
    mutable std::mutex loading; // whole patterns against each other and against edits; see edit()
    ei::perc::Pattern loadedByHost; // this and the next: only under 'loading'
    std::uint32_t hostLoads = 0;
    ei::perc::DrumMachine drums;
    ei::perc::Performance live;
    ei::perc::Snapshot marked; // this and the next: only under 'loading'
    bool marks = false;
    std::atomic<std::uint32_t> blocks{0};
    std::atomic<std::uint32_t> transport{0}; // bit 0: Play requested; bits 1-31: Stop presses
    std::uint32_t stopsApplied = 0;          // audio thread only
    std::atomic<int> shownStep{-1};
    std::atomic<float> shownHostTempo{0.0f}, shownReduction{0.0f};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PercussionProcessor)
};
