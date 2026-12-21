// SPDX-License-Identifier: AGPL-3.0-only
// Audio thread (processBlock): no allocation, locks, waits, I/O, logging or messages.
#include "PercussionProcessor.h"
#include "PercussionEditor.h"
#include "MidiInput.h"
#include <algorithm>

using ei::perc::Pattern;
using ei::perc::Step;
using ei::perc::rowCount;

PercussionProcessor::PercussionProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}

bool PercussionProcessor::isBusesLayoutSupported(const BusesLayout& buses) const {
    return buses.getMainInputChannelSet().isDisabled()
        && buses.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void PercussionProcessor::prepareToPlay(double rate, int) {
    drums.prepare(rate); // builds the sound bank, stops and silences
    shownStep.store(-1, std::memory_order_relaxed);
}

void PercussionProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int length = buffer.getNumSamples();
    if (buffer.getNumChannels() == 0) return;

    // Play and Stop take effect at the start of the block. A Stop press releases even when idle.
    const std::uint32_t snapshot = transport.load(std::memory_order_acquire); // one read per block
    const std::uint32_t stops = snapshot >> 1;
    if (stops != stopsApplied) {
        stopsApplied = stops;
        drums.stop();
    }
    if ((snapshot & 1u) != 0 && !drums.playing()) drums.play();

    float* out = buffer.getWritePointer(0);
    int cursor = 0;
    for (const auto event : midi) {
        // The bytes are read in place: building a juce::MidiMessage would copy long ones to the heap.
        const auto action = ei::perc::readMidi(event.data, event.numBytes);
        if (action.kind == ei::perc::MidiAction::none) continue;
        const int at = std::clamp(event.samplePosition, cursor, length);
        drums.render(out + cursor, static_cast<std::uint32_t>(at - cursor), shared);
        cursor = at;
        if (action.kind == ei::perc::MidiAction::noteOn) drums.noteOn(action.note, action.velocity, shared);
        else if (action.kind == ei::perc::MidiAction::allSoundOff) drums.silenceAll();
        else if (action.kind == ei::perc::MidiAction::allNotesOff) drums.releaseAll();
    }
    drums.render(out + cursor, static_cast<std::uint32_t>(length - cursor), shared);
    for (int channel = 1; channel < buffer.getNumChannels(); ++channel)
        buffer.copyFrom(channel, 0, buffer, 0, 0, length);
    shownStep.store(drums.currentStep(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* PercussionProcessor::createEditor() { return new PercussionEditor(*this); }

void PercussionProcessor::setStep(int row, int step, Step value) noexcept {
    if (row < 0 || row >= rowCount || step < 0 || step >= ei::perc::stepCount) return;
    if (value != Step::rest && value != Step::hit && value != Step::accent) return;
    shared.steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(step)].store(
        static_cast<std::uint8_t>(value), std::memory_order_relaxed);
}

void PercussionProcessor::setSound(int row, int sound) noexcept {
    if (row >= 0 && row < rowCount && sound >= 0 && sound < ei::perc::soundCount)
        shared.sound[static_cast<std::size_t>(row)].store(static_cast<std::uint8_t>(sound), std::memory_order_relaxed);
}

void PercussionProcessor::setNote(int row, int note) noexcept {
    if (row >= 0 && row < rowCount && note >= 0 && note <= 127)
        shared.note[static_cast<std::size_t>(row)].store(static_cast<std::uint8_t>(note), std::memory_order_relaxed);
}

void PercussionProcessor::setTempo(int bpm) noexcept {
    shared.tempoBpm.store(std::clamp(bpm, ei::perc::minTempoBpm, ei::perc::maxTempoBpm), std::memory_order_relaxed);
}

void PercussionProcessor::setControl(int row, ei::perc::Control control, int value) noexcept {
    if (row >= 0 && row < rowCount && ei::perc::inRange(control, value))
        shared.shape[static_cast<std::size_t>(row)][static_cast<std::size_t>(control)].store(static_cast<std::int16_t>(value), std::memory_order_relaxed);
}

// ---- State: <PercussionLab format="3" tempo="128"> with eight <Row index sound note steps .../>, where
// "..." is one whole number per shaping control, under its key in VoiceShape.h. Format 2 (0.1.0 to 0.1.4)
// has the first four attributes only, and opens with neutral voices. ----

std::unique_ptr<juce::XmlElement> PercussionProcessor::stateXml() const {
    const Pattern p = shared.load();
    auto xml = std::make_unique<juce::XmlElement>(stateTag);
    xml->setAttribute("format", stateFormat);
    xml->setAttribute("tempo", p.tempoBpm);
    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        auto* row = xml->createNewChildElement("Row");
        row->setAttribute("index", r);
        row->setAttribute("sound", static_cast<int>(p.sound[i]));
        row->setAttribute("note", static_cast<int>(p.note[i]));
        row->setAttribute("steps", juce::String(ei::perc::rowToText(p.steps[i])));
        for (std::size_t c = 0; c < ei::perc::controls.size(); ++c)
            row->setAttribute(ei::perc::controls[c].key, static_cast<int>(p.shape[i].values[c]));
    }
    return xml;
}

namespace {
// A whole number written as 1 to 3 decimal digits, nothing else.
bool readInt(const juce::XmlElement& e, const char* name, int low, int high, int& value) {
    const auto text = e.getStringAttribute(name);
    if (text.isEmpty() || text.length() > 3 || !text.containsOnly("0123456789")) return false;
    const int v = text.getIntValue();
    if (v < low || v > high) return false;
    value = v;
    return true;
}

// Reads every shaping control, each a whole number exactly as juce::String writes it and in range.
bool readShape(const juce::XmlElement& e, ei::perc::VoiceShape& shape) {
    for (std::size_t c = 0; c < ei::perc::controls.size(); ++c) {
        const auto text = e.getStringAttribute(ei::perc::controls[c].key);
        const int v = text.getIntValue();
        if (text != juce::String(v) || !ei::perc::inRange(static_cast<ei::perc::Control>(c), v)) return false;
        shape.values[c] = static_cast<std::int16_t>(v);
    }
    return true;
}

bool hasExactly(const juce::XmlElement& e, std::initializer_list<const char*> names, int others = 0) {
    if (e.getNumAttributes() != static_cast<int>(names.size()) + others) return false;
    for (const char* n : names)
        if (!e.hasAttribute(n)) return false;
    return true;
}
}

bool PercussionProcessor::loadStateXml(const juce::XmlElement& xml) {
    if (!xml.hasTagName(stateTag) || !hasExactly(xml, {"format", "tempo"})) return false;
    const auto format = xml.getStringAttribute("format");
    const bool hasShapes = format == juce::String(stateFormat);
    if (!hasShapes && format != "2") return false;
    Pattern p;
    if (!readInt(xml, "tempo", ei::perc::minTempoBpm, ei::perc::maxTempoBpm, p.tempoBpm)) return false;
    if (xml.getNumChildElements() != rowCount) return false;
    std::array<bool, rowCount> seen{};
    for (const auto* row : xml.getChildIterator()) {
        if (!row->hasTagName("Row") || !hasExactly(*row, {"index", "sound", "note", "steps"}, hasShapes ? ei::perc::controlCount : 0)) return false;
        int index = 0, sound = 0, note = 0;
        if (!readInt(*row, "index", 0, rowCount - 1, index) || seen[static_cast<std::size_t>(index)]) return false;
        if (!readInt(*row, "sound", 0, ei::perc::soundCount - 1, sound) || !readInt(*row, "note", 0, 127, note))
            return false;
        const auto i = static_cast<std::size_t>(index);
        if (!ei::perc::rowFromText(row->getStringAttribute("steps").toStdString(), p.steps[i])) return false;
        if (hasShapes && !readShape(*row, p.shape[i])) return false;
        p.sound[i] = static_cast<std::uint8_t>(sound);
        p.note[i] = static_cast<std::uint8_t>(note);
        seen[i] = true;
    }
    replacePattern(p); // every value above was checked as it was read
    return true;
}

void PercussionProcessor::getStateInformation(juce::MemoryBlock& data) {
    copyXmlToBinary(*stateXml(), data);
}

// Accepts formats 3 and 2. Anything else, P0's format 1 included, leaves the pattern unchanged.
void PercussionProcessor::setStateInformation(const void* data, int bytes) {
    if (const auto xml = getXmlFromBinary(data, bytes)) loadStateXml(*xml);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PercussionProcessor(); }
