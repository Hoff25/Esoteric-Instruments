// SPDX-License-Identifier: AGPL-3.0-only
#include <juce_audio_utils/juce_audio_utils.h>
#include "AcidVoice.h"
#include "HostGrid.h"
#include "PatternPanel.h"

namespace {
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
Layout parameters(bool panel) {
    Layout result;
    result.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"source",1},
        "Play from", juce::StringArray{panel ? "Panel" : "Audition buttons","MIDI"}, 0));
    result.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"channel",1},
        "MIDI channel", 1, 16, 1));
    auto add = [&](const char* id, const char* name, float lo, float hi, float initial, bool log, int decimals) {
        juce::NormalisableRange<float> range(lo, hi);
        if (log) {
            range = {lo, hi,
                [](float a, float b, float x) { return a * std::pow(b/a, x); },
                [](float a, float b, float v) { return std::log(v/a) / std::log(b/a); }};
        }
        auto display = juce::AudioParameterFloatAttributes().withStringFromValueFunction(
            [decimals](float value, int) { return juce::String(value,decimals); });
        result.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1}, name, range, initial, display));
    };
    const ei::acid::Controls c;
    add("cutoffHz","Cutoff (Hz)",40,8000,c.cutoffHz,true,0);
    add("resonanceQ","Resonance (Q)",c.minQ,c.maxQ,c.resonanceQ,false,3);
    add("envOct","Filter envelope (octaves)",0,4,c.envOct,false,2);
    add("decayMs","Filter decay (ms)",30,1200,c.decayMs,true,0);
    add("level","Output",0,0.5f,c.level,false,3);
    return result;
}

class Processor final : public juce::AudioProcessor {
public:
    Processor() : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
        pattern.tone = {state.getParameter("cutoffHz"),state.getParameter("resonanceQ"),
                        state.getParameter("envOct"),state.getParameter("decayMs")};
    }
    const juce::String getName() const override { return "ACID CORE"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.025; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool isBusesLayoutSupported(const BusesLayout& buses) const override {
        const auto out = buses.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    }
    void clearNotes() {
        heldCount = 0;
        patternActive = false;
        hostGrid.stop();
        player = ei::acid::PatternPlayer(patternRate);
        pattern.playingStep.store(-1);
        audition.store(-1);
        auditionPlayed = -1;
        voice.release();
    }
    void prepareToPlay(double rate, int) override {
        pattern.cancelQueued();
        clearNotes();
        voice.prepare(rate, currentControls());
        patternRate = std::isfinite(rate) && rate >= 8000 && rate <= 768000
            ? static_cast<std::uint32_t>(std::lround(rate)) : 48000;
        hostRateSupported = std::isfinite(rate) && rate >= 44100 && rate <= 768000;
        hostGrid = ei::acid::HostGrid(patternRate);
        pattern.hostClock.store(ei::app::StandalonePattern::noTransport);
        pattern.transport.fetch_and(~1u);
        wasPlaying = false;
        lastSource = -1;
    }
    void releaseResources() override { pattern.cancelQueued(); pattern.transport.fetch_and(~1u); clearNotes(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals denormals;
        buffer.clear();
        const int length = buffer.getNumSamples();
        const auto revision = restoreRevision.load();
        const int source = static_cast<int>(sourceParam->load());
        const int channel = static_cast<int>(channelParam->load());
        const auto controls = currentControls();
        const bool panel = wrapperType == wrapperType_Standalone && source == 0;
        const bool hostPanel = wrapperType == wrapperType_VST3 && source == 0;
        const auto* head = getPlayHead();
        const auto pos = head ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const bool playing = pos && pos->getIsPlaying();
        if (hostPanel && length == 0) {
            // An explicit Stop is an edge even if the host supplies no audio.
            // Empty Play and absent position must not consume a grid boundary.
            if (pos && !playing) {
                pattern.cancelQueued();
                if (wasPlaying) clearNotes();
                wasPlaying = false;
                pattern.hostClock.store(0);
                showTempo(pos->getBpm());
            }
            midi.clear();
            return;
        }
        unsigned command = pattern.transport.load();
        auto* snapshot = (panel || hostPanel) && length > 0 ? &pattern.acquire() : nullptr;
        if (source != 0) pattern.cancelQueued();
        if (!panel && (command & 1u)) {
            pattern.transport.fetch_and(~1u);
            command &= ~1u;
        }
        const unsigned reset = pattern.resets.load();
        const bool restoring = (revision & 1u) || revision != restoreRevision.load();
        if (restoring || revision != lastRevision || (lastSource >= 0 && source != lastSource)
            || (source == 1 && channel != lastChannel) || (wasPlaying && !playing)
            || (panel && patternActive && command != lastPatternCommand))
            clearNotes();
        lastRevision = revision;
        lastSource = source;
        lastChannel = channel;
        wasPlaying = playing;
        if (!restoring) voice.setControls(controls);
        int cursor = 0;
        auto renderUntil = [&](int end) {
            if (end > cursor) renderSpan(buffer, cursor, end);
            cursor = end;
        };
        using Model = ei::app::StandalonePattern;
        if (hostPanel && !playing) {
            pattern.cancelQueued();
            pattern.hostClock.store(pos ? 0 : Model::noTransport);
            showTempo(pos ? pos->getBpm() : juce::Optional<double>{});
        }
        if (restoring) {
            midi.clear();
        } else if (hostPanel && playing) {
            playHostPattern(*pos, *snapshot, length, renderUntil);
        } else if (panel && (command & 1u)) {
            if (snapshot != nullptr) {
                if (!patternActive) {
                    clearNotes();
                    patternActive = true;
                    lastPatternCommand = command;
                } else if (reset != lastPatternReset) {
                    player.resetOnNextStep();
                }
                lastPatternReset = reset;
                player.advance(static_cast<std::uint32_t>(length), snapshot->live, voice, renderUntil,
                               [&] { recall(*snapshot); });
                pattern.playingStep.store(player.currentStep());
            }
        } else if (source == 0) {
            const int key = audition.load();
            if (key != auditionPlayed) {
                if (key >= 0) voice.noteOn(key);
                else voice.release();
                auditionPlayed = key;
            }
        } else {
            for (const auto event : midi) {
                if (event.numBytes != 3) continue;
                const int status = event.data[0];
                if ((status & 15) != channel - 1) continue;
                const int offset = length > 0 ? std::clamp(event.samplePosition, 0, length - 1) : 0;
                if (offset > cursor)
                    renderSpan(buffer, cursor, offset);
                cursor = offset;
                const int kind = status & 0xf0;
                const int note = event.data[1] & 127, value = event.data[2] & 127;
                if (kind == 0x90 && value > 0) keyDown(note, value);
                else if (kind == 0x80 || kind == 0x90) keyUp(note);
                else if (kind == 0xb0 && (note == 120 || note == 123)) clearNotes();
            }
        }
        midi.clear();
        if (length == 0) return;
        renderSpan(buffer, cursor, length);
        for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
            buffer.copyFrom(ch, 0, buffer, 0, 0, length);
    }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock& data) override {
        const std::lock_guard<std::mutex> lock(restoreMutex);
        // Save a coherent side of the downbeat even before the next editor tick.
        juce::ValueTree tree;
        unsigned before;
        do {
            before = pattern.edits.load();
            const auto dataToSave = pattern.copy();
            pattern.flushToneChanges();
            tree = state.copyState();
            if (hasPatternPanel())
                tree.appendChild(ei::app::StandalonePattern::encode(dataToSave), nullptr);
        } while (before != pattern.edits.load());
        if (auto xml = tree.createXml()) copyXmlToBinary(*xml, data);
    }
    void setStateInformation(const void* data, int bytes) override {
        if (bytes <= 0 || bytes > 65536) return;
        const auto xml = getXmlFromBinary(data, bytes);
        if (!xml || !xml->hasTagName("AcidVoiceV1")) return;
        auto tree = juce::ValueTree::fromXml(*xml);
        ei::acid::Pattern restoredPattern;
        if (const auto saved = tree.getChildWithName("PATTERN"); saved.isValid()) {
            if (!ei::app::StandalonePattern::decode(saved,restoredPattern)) return;
            tree.removeChild(saved,nullptr);
        }
        if (tree.getNumChildren() != getParameters().size()) return;
        for (auto* param : getParameters()) {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
            if (!ranged) return;
            auto child = tree.getChildWithProperty("id", ranged->paramID);
            if (!child.hasType("PARAM") || !child.hasProperty("value")) return;
            const auto str = child["value"].toString().toStdString();
            char* end = nullptr;
            const auto v = std::strtod(str.c_str(), &end);
            const auto& range = ranged->getNormalisableRange();
            if (end == str.c_str() || *end != '\0' || !std::isfinite(v)
                || static_cast<float>(v) < range.start) return;
            if (static_cast<float>(v) > range.end) {
                // Versions 0.1.0 and 0.1.1 stored resonance in physical Q up to 10.
                if (ranged->paramID != "resonanceQ" || v > 10.0) return;
                child.setProperty("value",range.end,nullptr);
            }
        }
        const std::lock_guard<std::mutex> lock(restoreMutex);
        ++restoreRevision;
        pattern.stop();
        pattern.replace(restoredPattern);
        pattern.flushToneChanges();
        state.replaceState(tree);
        ++restoreRevision;
    }
    std::atomic<int> audition{-1};
    ei::app::StandalonePattern pattern;
    juce::AudioProcessorValueTreeState& parametersForEditor() { return state; }
    bool hasPatternPanel() const { return wrapperType == wrapperType_Standalone || wrapperType == wrapperType_VST3; }
    bool panelEnabled() const { return sourceParam->load() < 0.5f; }
    bool auditionEnabled() const {
        return panelEnabled() && !(pattern.transport.load() & 1u)
            && (wrapperType != wrapperType_VST3 || !(pattern.hostClock.load() & ei::app::StandalonePattern::running));
    }
private:
    using Snapshot = ei::app::StandalonePattern::Snapshot;
    void showTempo(juce::Optional<double> bpm) noexcept {
        pattern.hostBpmTenths.store(bpm && std::isfinite(*bpm) && *bpm > 0 && *bpm <= 999
            ? static_cast<int>(std::lround(*bpm * 10)) : 0);
    }
    void recall(Snapshot& snapshot) noexcept {
        if (pattern.downbeat(snapshot)) voice.setControls(currentControls());
    }
    template<class RenderUntil>
    void playHostPattern(const juce::AudioPlayHead::PositionInfo& pos, Snapshot& snapshot,
                         int length, RenderUntil renderUntil) noexcept {
        using Model = ei::app::StandalonePattern;
        ei::acid::HostPosition host;
        int flags = Model::running;
        auto validPpq = [](auto value) {
            return value && std::isfinite(*value) && std::abs(*value) < 1.e12;
        };
        const auto ppq = pos.getPpqPosition();
        if (validPpq(ppq)) host.ppq = *ppq;
        else flags |= Model::localPhase;
        const auto bar = pos.getPpqPositionOfLastBarStart();
        const auto meter = pos.getTimeSignature();
        if (host.ppq && validPpq(bar) && meter && meter->numerator == 4 && meter->denominator == 4) {
            host.barStart = *bar;
            flags |= Model::barAnchor;
        }
        if (auto sample = pos.getTimeInSamples()) host.sample = *sample;
        const auto bpm = pos.getBpm();
        showTempo(bpm);
        if (bpm && std::isfinite(*bpm) && *bpm > 0) host.bpm = *bpm;
        else { host.bpm = snapshot.live.bpm; flags |= Model::localTempo; }
        if (!hostRateSupported || host.bpm > 999) {
            if (patternActive || auditionPlayed >= 0) clearNotes();
            flags |= Model::unsupported;
        } else {
            if (!patternActive) { clearNotes(); patternActive = true; }
            hostGrid.advance(static_cast<std::uint32_t>(length), host,
                [&] { player.release(voice); },
                [&](std::uint32_t offset, int step, ei::acid::StepBoundary type) {
                    renderUntil(static_cast<int>(offset));
                    if (step == 0 && type == ei::acid::StepBoundary::start) recall(snapshot);
                    player.boundary(step, type, snapshot.live, voice);
                });
            pattern.playingStep.store(player.currentStep());
        }
        pattern.hostClock.store(flags);
    }
    void renderSpan(juce::AudioBuffer<float>& buffer, int start, int end) noexcept {
        if (buffer.getNumChannels() > 0) {
            voice.render(buffer.getWritePointer(0, start), static_cast<std::size_t>(end - start));
            return;
        }
        // The host clock still advances when there is no output channel.
        constexpr int scratchSize = 256;
        float discarded[scratchSize];
        while (start < end) {
            const int count = std::min(end - start, scratchSize);
            voice.render(discarded, static_cast<std::size_t>(count));
            start += count;
        }
    }
    ei::acid::Controls currentControls() const noexcept {
        auto tone = [&](size_t i) {
            auto* p = pattern.tone[i];
            return p->convertFrom0to1(p->getValue());
        };
        return {tone(0), tone(1), tone(2), tone(3), level->load()};
    }
    void removeKey(int index) {
        for (int i = index + 1; i < heldCount; ++i) held[i-1] = held[i];
        --heldCount;
    }
    void keyDown(int note, int value) {
        bool overlap = heldCount > 0;
        for (int i = 0; i < heldCount; ++i) {
            if (held[i] == note) {
                removeKey(i);
                overlap = false;
                break;
            }
        }
        held[heldCount++] = note;
        velocities[note] = value / 127.0f;
        voice.noteOn(note, velocities[note], overlap);
    }
    void keyUp(int note) {
        for (int i = 0; i < heldCount; ++i) {
            if (held[i] != note) continue;
            const bool current = i == heldCount - 1;
            removeKey(i);
            if (current && heldCount > 0) {
                const auto back = held[heldCount-1];
                voice.noteOn(back, velocities[back], true);
            } else if (current) voice.noteOff(note);
            return;
        }
    }
    juce::AudioProcessorValueTreeState state{*this,nullptr,"AcidVoiceV1",parameters(hasPatternPanel())};
    std::atomic<float>* sourceParam = state.getRawParameterValue("source");
    std::atomic<float>* channelParam = state.getRawParameterValue("channel");
    std::atomic<float>* level = state.getRawParameterValue("level");
    ei::acid::Voice voice;
    ei::acid::PatternPlayer player;
    ei::acid::HostGrid hostGrid;
    bool hostRateSupported = false;
    std::uint32_t patternRate = 48000;
    unsigned lastPatternCommand = 0, lastPatternReset = 0;
    bool patternActive = false;
    std::mutex restoreMutex;
    std::atomic<unsigned> restoreRevision{0};
    unsigned lastRevision = 0;
    int heldCount = 0, auditionPlayed = -1, lastSource = -1, lastChannel = 1;
    bool wasPlaying = false;
    std::array<int,128> held{};
    std::array<float,128> velocities{};
};

#include "PerformanceEditor.h"
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
