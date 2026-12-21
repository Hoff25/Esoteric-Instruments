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
    static constexpr int stateFormat = 2;   // 1 was P0's empty state
    static constexpr const char* fileExtension = ".perclab";

    PercussionProcessor();

    const juce::String getName() const override { return "PERCUSSION LAB"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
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
    // the sequencer is running (a MIDI audition while idle included).
    void setPlaying(bool shouldPlay) noexcept {
        if (!shouldPlay) stopPresses.fetch_add(1, std::memory_order_relaxed);
        playRequested.store(shouldPlay, std::memory_order_release);
    }
    bool isPlayRequested() const noexcept { return playRequested.load(std::memory_order_relaxed); }
    int displayedStep() const noexcept { return shownStep.load(std::memory_order_relaxed); }
    ei::perc::Step getStep(int row, int step) const noexcept { return shared.step(row, step); }
    void setStep(int row, int step, ei::perc::Step value) noexcept;
    void setSound(int row, int sound) noexcept;
    void setNote(int row, int note) noexcept;
    void setTempo(int bpm) noexcept;
    ei::perc::Pattern getPattern() const noexcept { return shared.load(); }
    void setPattern(const ei::perc::Pattern& p) noexcept { if (ei::perc::isValid(p)) shared.store(p); }

    // The saved state, as XML. load returns false, and changes nothing, for anything malformed.
    std::unique_ptr<juce::XmlElement> stateXml() const;
    bool loadStateXml(const juce::XmlElement& xml);

    // For tests: the core instrument (sound bank, release length, peak before the safety clamp).
    const ei::perc::DrumMachine& machine() const noexcept { return drums; }

private:
    ei::perc::SharedPattern shared{ei::perc::starterPattern()};
    ei::perc::DrumMachine drums;
    std::atomic<bool> playRequested{false};
    std::atomic<std::uint32_t> stopPresses{0};
    std::uint32_t stopsApplied = 0; // audio thread only
    std::atomic<int> shownStep{-1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PercussionProcessor)
};
