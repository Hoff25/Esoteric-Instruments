// SPDX-License-Identifier: AGPL-3.0-only
// Audio thread (processBlock): no allocation, locks, waits, I/O, logging or messages.
#include "PercussionProcessor.h"
#include "PercussionEditor.h"
#include "MidiInput.h"
#include <algorithm>
#include <cmath>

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
    live.queuedReturn.cancel();
    shownStep.store(-1, std::memory_order_relaxed);
    shownHostTempo.store(0.0f, std::memory_order_relaxed);
    shownReduction.store(0.0f, std::memory_order_relaxed);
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
    if (followsHost()) {
        const auto host = playingHost();
        if (host) drums.followHost(*host);
        else if (drums.playing()) drums.stop();
        shownHostTempo.store(host ? static_cast<float>(host->bpm) : 0.0f, std::memory_order_relaxed);
    } else if ((snapshot & 1u) != 0 && !drums.playing()) {
        drums.play();
    }
    if (!drums.playing()) live.queuedReturn.cancel(); // Stop cancels a queued Return and keeps the variation

    const int channels = std::min(buffer.getNumChannels(), 2);
    int cursor = 0;
    const auto renderUntil = [&](int end) {
        if (end == cursor) return;
        float* out[2] = {buffer.getWritePointer(0, cursor), buffer.getWritePointer(channels - 1, cursor)};
        drums.render(out, channels, static_cast<std::uint32_t>(end - cursor), shared, live);
        cursor = end;
    };
    for (const auto event : midi) {
        // The bytes are read in place: building a juce::MidiMessage would copy long ones to the heap.
        const auto action = ei::perc::readMidi(event.data, event.numBytes);
        if (action.kind == ei::perc::MidiAction::none) continue;
        renderUntil(std::clamp(event.samplePosition, cursor, length));
        if (action.kind == ei::perc::MidiAction::noteOn) {
            // Only a note with an actual sample in this block may claim a queued Return.
            if (event.samplePosition >= 0 && event.samplePosition < length)
                drums.noteOn(action.note, action.velocity, shared, live);
            else
                drums.noteOn(action.note, action.velocity, shared);
        }
        else if (action.kind == ei::perc::MidiAction::allSoundOff) drums.silenceAll();
        else if (action.kind == ei::perc::MidiAction::allNotesOff) drums.releaseAll();
    }
    renderUntil(length);
    for (int channel = channels; channel < buffer.getNumChannels(); ++channel) buffer.clear(channel, 0, length);
    shownStep.store(drums.currentStep(), std::memory_order_relaxed);
    shownReduction.store(static_cast<float>(drums.gainReductionDb()), std::memory_order_relaxed);
    blocks.fetch_add(1, std::memory_order_relaxed);
}

// The host's position at the start of this block, or nothing while it does not play.
std::optional<ei::acid::HostPosition> PercussionProcessor::playingHost() const {
    const auto* head = getPlayHead();
    const auto now = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    if (!now || !now->getIsPlaying()) return {};
    const auto usable = [](const juce::Optional<double>& quarters) { return quarters && std::abs(*quarters) < 1.0e12; }; // not for NaN
    ei::acid::HostPosition host;
    const auto ppq = now->getPpqPosition(), bar = now->getPpqPositionOfLastBarStart();
    if (usable(ppq)) host.ppq = *ppq;
    const auto meter = now->getTimeSignature();
    if (host.ppq && usable(bar) && meter && meter->numerator == 4 && meter->denominator == 4) host.barStart = *bar;
    if (const auto sample = now->getTimeInSamples()) host.sample = *sample;
    const auto bpm = now->getBpm();
    host.bpm = bpm && *bpm >= 1.0 && *bpm <= 999.0 ? *bpm : shared.tempoBpm.load(std::memory_order_relaxed);
    return host;
}

juce::AudioProcessorEditor* PercussionProcessor::createEditor() { return new PercussionEditor(*this); }

void PercussionProcessor::watchReturnAfterClose(const HostView& finalView) {
    closedWithPendingReturn = finalView;
    startTimerHz(30);
}

void PercussionProcessor::finishWatchingReturn(const HostView& current) {
    if (!closedWithPendingReturn) return;
    stopTimer();
    const auto& known = current.loads == closedWithPendingReturn->loads ? closedWithPendingReturn->now : current.loaded;
    const bool changed = current.now != known;
    closedWithPendingReturn.reset();
    if (changed) updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

void PercussionProcessor::timerCallback() {
    if (!returnPending()) finishWatchingReturn(hostView());
}

// ---- The live panel ----

void PercussionProcessor::toggleMute(int row) noexcept {
    if (row >= 0 && row < rowCount) live.muted.fetch_xor(ei::perc::rowBit(row), std::memory_order_relaxed);
}

void PercussionProcessor::setOutputDb(int db) noexcept {
    live.outputDb.store(std::clamp(db, ei::perc::minOutputDb, ei::perc::maxOutputDb), std::memory_order_relaxed);
}

void PercussionProcessor::mark() {
    const std::lock_guard<std::mutex> one(loading);
    cancelBeforeReplace();
    marked = {shared.load(), live.muted.load(std::memory_order_relaxed)};
    marks = true;
}

bool PercussionProcessor::hasMark() const {
    const std::lock_guard<std::mutex> one(loading);
    return marks;
}

// The standalone's own Play request, or the host's transport as the audio thread saw it last.
bool PercussionProcessor::sequencerRunning() const noexcept {
    if (!followsHost()) return isPlayRequested();
    return shownStep.load(std::memory_order_relaxed) >= 0 || shownHostTempo.load(std::memory_order_relaxed) > 0.0f;
}

PercussionProcessor::ReturnPress PercussionProcessor::pressReturn() {
    const std::lock_guard<std::mutex> one(loading);
    if (live.queuedReturn.cancel()) return ReturnPress::cancelled;
    if (live.queuedReturn.pending()) return ReturnPress::busy; // the audio thread is putting it back at this moment
    if (!marks) return ReturnPress::noMark;
    if (sequencerRunning()) return live.queuedReturn.queue(marked) ? ReturnPress::queued : ReturnPress::busy;
    loads.fetch_add(1, std::memory_order_acq_rel); // a value still being typed belongs to the variation
    ei::perc::restoreKit(shared, marked.kit);
    live.muted.store(marked.muted, std::memory_order_relaxed);
    return ReturnPress::applied;
}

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

void PercussionProcessor::setMaster(ei::perc::MasterControl control, int value) noexcept {
    if (ei::perc::inRange(control, value))
        shared.master[static_cast<std::size_t>(control)].store(static_cast<std::int16_t>(value), std::memory_order_relaxed);
}

// ---- State: <PercussionLab format="4" tempo="128" ...> with eight <Row index sound note steps .../>. Each "..."
// is one whole number per control, under its key in MasterBus.h and VoiceShape.h. Format 3 (0.2.x) has no master
// controls and opens with both effects bypassed. Format 2 (0.1.0 to 0.1.4) also opens with neutral voices. ----

namespace {
template <std::size_t count>
void writeControls(juce::XmlElement& e, const std::array<ei::perc::ControlInfo, count>& table, const std::array<std::int16_t, count>& values) {
    for (std::size_t c = 0; c < count; ++c) e.setAttribute(table[c].key, static_cast<int>(values[c]));
}
}

std::unique_ptr<juce::XmlElement> PercussionProcessor::stateXml() const {
    const Pattern p = getPattern();
    auto xml = std::make_unique<juce::XmlElement>(stateTag);
    xml->setAttribute("format", stateFormat);
    xml->setAttribute("tempo", p.tempoBpm);
    writeControls(*xml, ei::perc::masterControls, p.master.values);
    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        auto* row = xml->createNewChildElement("Row");
        row->setAttribute("index", r);
        row->setAttribute("sound", static_cast<int>(p.sound[i]));
        row->setAttribute("note", static_cast<int>(p.note[i]));
        row->setAttribute("steps", juce::String(ei::perc::rowToText(p.steps[i])));
        writeControls(*row, ei::perc::controls, p.shape[i].values);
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

// Reads every control in 'table', each a whole number exactly as juce::String writes it and in range.
template <std::size_t count>
bool readControls(const juce::XmlElement& e, const std::array<ei::perc::ControlInfo, count>& table, std::array<std::int16_t, count>& values) {
    for (std::size_t c = 0; c < count; ++c) {
        const auto text = e.getStringAttribute(table[c].key);
        const int v = text.getIntValue();
        if (text != juce::String(v) || v < table[c].low || v > table[c].high) return false;
        values[c] = static_cast<std::int16_t>(v);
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

bool PercussionProcessor::loadStateXml(const juce::XmlElement& xml, bool byHost) {
    const auto format = xml.getStringAttribute("format");
    const bool hasMaster = format == juce::String(stateFormat), hasShapes = hasMaster || format == "3";
    if (!hasShapes && format != "2") return false;
    if (!xml.hasTagName(stateTag) || !hasExactly(xml, {"format", "tempo"}, hasMaster ? ei::perc::masterControlCount : 0)) return false;
    Pattern p;
    if (hasMaster && !readControls(xml, ei::perc::masterControls, p.master.values)) return false;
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
        if (hasShapes && !readControls(*row, ei::perc::controls, p.shape[i].values)) return false;
        p.sound[i] = static_cast<std::uint8_t>(sound);
        p.note[i] = static_cast<std::uint8_t>(note);
        seen[i] = true;
    }
    replacePattern(p, byHost); // every value above was checked as it was read
    return true;
}

void PercussionProcessor::getStateInformation(juce::MemoryBlock& data) {
    copyXmlToBinary(*stateXml(), data);
}

// Accepts formats 4, 3 and 2. Anything else, P0's format 1 included, leaves the pattern unchanged.
void PercussionProcessor::setStateInformation(const void* data, int bytes) {
    if (const auto xml = getXmlFromBinary(data, bytes)) loadStateXml(*xml, true);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PercussionProcessor(); }
