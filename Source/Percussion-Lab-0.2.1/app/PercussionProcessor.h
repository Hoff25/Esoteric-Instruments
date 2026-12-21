// SPDX-License-Identifier: AGPL-3.0-only
// PERCUSSION LAB adapter: JUCE plumbing around the JUCE-free core.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "DrumKit.h"
#include "DrumMachine.h"
#include <atomic>

class PercussionProcessor final : public juce::AudioProcessor {
public:
    static constexpr const char* stateTag = "PercussionLab";
    static constexpr int stateFormat = 3;   // 1 was P0's empty state
    static constexpr const char* fileExtension = ".perclab";

    PercussionProcessor();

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
    }
    bool isPlayRequested() const noexcept { return (transport.load(std::memory_order_relaxed) & 1u) != 0; }
    int displayedStep() const noexcept { return shownStep.load(std::memory_order_relaxed); }
    ei::perc::Step getStep(int row, int step) const noexcept { return shared.step(row, step); }
    void setStep(int row, int step, ei::perc::Step value) noexcept;
    void setSound(int row, int sound) noexcept;
    void setNote(int row, int note) noexcept;
    void setTempo(int bpm) noexcept;
    void setControl(int row, ei::perc::Control control, int value) noexcept; // ignores a value out of range
    ei::perc::Pattern getPattern() const noexcept { return shared.load(); }
    void setPattern(const ei::perc::Pattern& p) noexcept { if (ei::perc::isValid(p)) replacePattern(p); }
    // Counts whole-pattern loads: setPattern, an opened file, host state. The editor drops a value that was
    // still being typed when one of them happened.
    std::uint32_t patternLoads() const noexcept { return loads.load(std::memory_order_acquire); }

    // The saved state, as XML. load returns false, and changes nothing, for anything malformed.
    std::unique_ptr<juce::XmlElement> stateXml() const;
    bool loadStateXml(const juce::XmlElement& xml);

    // For tests: the core instrument (sound bank, release length, peak before the safety clamp).
    const ei::perc::DrumMachine& machine() const noexcept { return drums; }

private:
    void replacePattern(const ei::perc::Pattern& p) noexcept {
        loads.fetch_add(1, std::memory_order_acq_rel);
        shared.store(p);
    }

    ei::perc::SharedPattern shared{ei::perc::starterPattern()};
    std::atomic<std::uint32_t> loads{0};
    ei::perc::DrumMachine drums;
    std::atomic<std::uint32_t> transport{0}; // bit 0: Play requested; bits 1-31: Stop presses
    std::uint32_t stopsApplied = 0;          // audio thread only
    std::atomic<int> shownStep{-1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PercussionProcessor)
};
