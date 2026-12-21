// SPDX-License-Identifier: AGPL-3.0-only
// PERCUSSION LAB P0 adapter: JUCE plumbing around the JUCE-free core.
// Audio thread: no allocation, locks, waits, I/O, logging or messages.
#include <juce_audio_utils/juce_audio_utils.h>
#include "ClickVoice.h"
#include "HostGrid.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace {
// P0 has no settings. The saved state is this element with one attribute; later
// work orders add their settings to it and raise the format number.
const char* const stateTag = "PercussionLab";
constexpr int stateFormat = 1;

class Processor final : public juce::AudioProcessor {
public:
    Processor()
        : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
        settings.setProperty("format", stateFormat, nullptr);
    }

    const juce::String getName() const override { return "PERCUSSION LAB"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return ei::perc::ClickVoice::lengthSeconds; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    bool isBusesLayoutSupported(const BusesLayout& buses) const override {
        return buses.getMainInputChannelSet().isDisabled()
            && buses.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void prepareToPlay(double rate, int) override {
        voice.prepare(rate); // silences
        const auto gridRate = std::isfinite(rate) && rate >= 8000 && rate <= 768000
            ? static_cast<std::uint32_t>(std::lround(rate)) : 48000u;
        hostGrid = ei::acid::HostGrid(gridRate);
        wasPlaying = false;
    }
    // prepareToPlay silences the voice before processing resumes.
    void releaseResources() override {}
    void reset() override { clearNotes(); }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        const int length = buffer.getNumSamples();
        if (buffer.getNumChannels() == 0) return;
        followTransport(length);
        float* out = buffer.getWritePointer(0);
        int cursor = 0;
        for (const auto event : midi) {
            const int at = std::clamp(event.samplePosition, cursor, length);
            voice.render(out + cursor, static_cast<std::uint32_t>(at - cursor));
            cursor = at;
            const auto message = event.getMessage();
            if (message.isNoteOn())
                voice.trigger();
            else if (message.isAllNotesOff() || message.isAllSoundOff())
                voice.silence();
        }
        voice.render(out + cursor, static_cast<std::uint32_t>(length - cursor));
        for (int channel = 1; channel < buffer.getNumChannels(); ++channel)
            buffer.copyFrom(channel, 0, buffer, 0, 0, length);
    }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }

    void getStateInformation(juce::MemoryBlock& data) override {
        const std::lock_guard<std::mutex> lock(stateMutex);
        if (auto xml = settings.createXml()) copyXmlToBinary(*xml, data);
    }

    // Accepts only this processor's own format. Anything else leaves the settings unchanged.
    // getXmlFromBinary returns null for empty, short, oversized-garbage or non-XML blocks.
    void setStateInformation(const void* data, int bytes) override {
        const auto xml = getXmlFromBinary(data, bytes);
        if (!xml || !xml->hasTagName(stateTag)) return;
        if (xml->getNumAttributes() != 1 || xml->getStringAttribute("format") != juce::String(stateFormat)) return;
        if (xml->getNumChildElements() != 0) return;
        const std::lock_guard<std::mutex> lock(stateMutex);
        settings = juce::ValueTree::fromXml(*xml);
    }

private:
    void clearNotes() {
        voice.silence();
        hostGrid.stop();
        wasPlaying = false;
    }

    // Start, stop and seek release the click at the start of the block (AGENTS.md).
    void followTransport(int length) {
        ei::acid::HostPosition host;
        bool playing = false;
        if (auto* head = getPlayHead()) {
            if (const auto position = head->getPosition()) {
                playing = position->getIsPlaying();
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) host.ppq = *ppq;
                if (const auto bar = position->getPpqPositionOfLastBarStart(); bar && std::isfinite(*bar))
                    host.barStart = *bar;
                if (const auto sample = position->getTimeInSamples()) host.sample = *sample;
                if (const auto bpm = position->getBpm(); bpm && std::isfinite(*bpm) && *bpm > 0) host.bpm = *bpm;
            }
        }
        if (playing) {
            hostGrid.advance(static_cast<std::uint32_t>(length), host, [this] { voice.silence(); },
                             [](std::uint32_t, int, ei::acid::StepBoundary) {});
        } else if (wasPlaying) {
            hostGrid.stop();
            voice.silence();
        }
        wasPlaying = playing;
    }

    ei::perc::ClickVoice voice;
    ei::acid::HostGrid hostGrid;
    bool wasPlaying = false;
    std::mutex stateMutex; // message thread only; never taken on the audio thread
    juce::ValueTree settings{stateTag};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Processor)
};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
