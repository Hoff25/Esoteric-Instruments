// SPDX-License-Identifier: AGPL-3.0-only
#include <juce_audio_utils/juce_audio_utils.h>
#include "SineSource.h"

class Step0Processor final : public juce::AudioProcessor {
public:
    Step0Processor()
        : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          state(*this, nullptr, "Step0", makeParameters()) {
        running = state.getRawParameterValue("running");
        gain = state.getRawParameterValue("gain");
    }
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters() {
        juce::AudioProcessorValueTreeState::ParameterLayout result;
        result.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"running", 1}, "Tone on", false));
        result.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"gain", 1}, "Gain",
            juce::NormalisableRange<float>(0.0f, 0.2f, 0.001f), 0.1f));
        return result;
    }
    const juce::String getName() const override { return "Esoteric Step 0"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.01; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void prepareToPlay(double rate, int) override { source.prepare(rate); }
    void releaseResources() override { source.prepare(getSampleRate()); }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainOutputChannelSet() == juce::AudioChannelSet::mono()
            || layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        midi.clear(); buffer.clear();
        if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0) return;
        bool transportAllowsTone = true;
        // The standalone player supplies a sample clock without a DAW play state.
        if (wrapperType != wrapperType_Standalone) {
            if (auto* playhead = getPlayHead())
                if (const auto position = playhead->getPosition())
                    transportAllowsTone = position->getIsPlaying();
        }
        source.setGain(gain->load(std::memory_order_relaxed));
        source.setRunning(running->load(std::memory_order_relaxed) >= 0.5f && transportAllowsTone);
        source.process(buffer.getWritePointer(0), static_cast<std::size_t>(buffer.getNumSamples()));
        for (int channel = 1; channel < buffer.getNumChannels(); ++channel)
            buffer.copyFrom(channel, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    void getStateInformation(juce::MemoryBlock& destination) override {
        if (const auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, destination);
    }
    void setStateInformation(const void* data, int bytes) override {
        if (const auto xml = getXmlFromBinary(data, bytes)) {
            if (!xml->hasTagName(state.state.getType())) return;
            auto restored = juce::ValueTree::fromXml(*xml);
            for (auto parameter : restored)
                if (parameter.getProperty("id").toString() == "running") parameter.setProperty("value", 0.0f, nullptr);
            state.replaceState(restored); // Restored sessions always start with tone disabled.
        }
    }
private:
    ei::SineSource source;
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* running = nullptr;
    std::atomic<float>* gain = nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Step0Processor)
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Step0Processor(); }
