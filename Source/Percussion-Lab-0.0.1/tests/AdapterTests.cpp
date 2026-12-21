// SPDX-License-Identifier: AGPL-3.0-only
// Headless smoke tests of the JUCE adapter through the juce::AudioProcessor interface only.
#include <juce_audio_utils/juce_audio_utils.h>
#include "ClickVoice.h"
#include "TestMain.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {
using ei::perc::ClickVoice;
using ei::perc::test::check;
using Event = std::pair<int, juce::MidiMessage>;

constexpr float sentinel = 7.0f;

std::unique_ptr<juce::AudioProcessor> makeProcessor(int maxBlock = 4096) {
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    check(p != nullptr, "createPluginFilter returned null");
    check(p->getTotalNumOutputChannels() == 2, "output is not stereo");
    p->setRateAndBufferSizeDetails(48000, maxBlock);
    p->prepareToPlay(48000, maxBlock);
    return p;
}

// One callback. Every output sample starts as a sentinel, so the processor must write all of them.
std::vector<float> process(juce::AudioProcessor& p, int length, const std::vector<Event>& events = {}) {
    juce::AudioBuffer<float> audio(2, length);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i) audio.setSample(c, i, sentinel);
    juce::MidiBuffer midi;
    for (const auto& e : events) midi.addEvent(e.second, e.first);
    p.processBlock(audio, midi);
    std::vector<float> left(static_cast<std::size_t>(length));
    for (int i = 0; i < length; ++i) {
        left[static_cast<std::size_t>(i)] = audio.getSample(0, i);
        check(audio.getSample(1, i) == left[static_cast<std::size_t>(i)], "left and right differ");
    }
    return left;
}

juce::MidiMessage noteOn(int note = 36) { return juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)); }

bool silent(const std::vector<float>& audio) {
    return std::all_of(audio.begin(), audio.end(), [](float s) { return s == 0.0f; });
}

struct Head final : juce::AudioPlayHead {
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    // 120 BPM at 48 kHz: one quarter note is 24,000 samples.
    void at(std::int64_t sample, bool playing) {
        info.setIsPlaying(playing);
        info.setBpm(120.0);
        info.setTimeInSamples(sample);
        info.setPpqPosition(static_cast<double>(sample) / 24000.0);
    }
};

// ---- MIDI note-on renders the core click at the exact sample offset ----

const std::vector<std::int64_t> triggers{0, 1000, 1100, 4095, 4096, 12289, 19999};
constexpr std::int64_t total = 20000;

std::vector<float> coreReference() {
    ClickVoice voice;
    voice.prepare(48000.0);
    std::vector<float> out(total);
    std::int64_t cursor = 0;
    for (const auto t : triggers) {
        voice.render(out.data() + cursor, static_cast<std::uint32_t>(t - cursor));
        cursor = t;
        voice.trigger();
    }
    voice.render(out.data() + cursor, static_cast<std::uint32_t>(total - cursor));
    return out;
}

std::vector<float> renderThroughAdapter(const std::vector<int>& blocks) {
    auto p = makeProcessor();
    // Each note-on is followed by its note-off 50 samples later; a note-off must not cut the click.
    std::vector<std::pair<std::int64_t, juce::MidiMessage>> events;
    for (const auto t : triggers) {
        events.emplace_back(t, noteOn());
        if (t + 50 < total) events.emplace_back(t + 50, juce::MidiMessage::noteOff(1, 36));
    }
    std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<float> out;
    std::size_t next = 0, block = 0;
    std::int64_t position = 0;
    while (position < total) {
        const auto length = std::min<std::int64_t>(blocks[block++ % blocks.size()], total - position);
        std::vector<Event> inBlock;
        while (next < events.size() && events[next].first < position + length) {
            inBlock.emplace_back(static_cast<int>(events[next].first - position), events[next].second);
            ++next;
        }
        const auto audio = process(*p, static_cast<int>(length), inBlock);
        out.insert(out.end(), audio.begin(), audio.end());
        position += length;
    }
    return out;
}

void midiOnsetBlockSizes() {
    const auto reference = coreReference();
    std::vector<std::vector<int>> schedules;
    for (const int size : {1, 32, 64, 257, 512, 4096}) schedules.push_back({0, size});
    std::vector<int> irregular{0};
    std::uint32_t seed = 29;
    for (int i = 0; i < 64; ++i) {
        seed = 1664525u * seed + 1013904223u;
        irregular.push_back(static_cast<int>(seed % 1025)); // includes empty and one-sample blocks
    }
    schedules.push_back(irregular);
    for (const auto& blocks : schedules) {
        const auto name = blocks.size() == 2 ? "blocks {0," + std::to_string(blocks[1]) + "}" : std::string("irregular blocks");
        const auto out = renderThroughAdapter(blocks);
        check(out.size() == reference.size(), name + ": wrong length");
        for (const auto t : triggers)
            check(out[static_cast<std::size_t>(t)] == ClickVoice::peak, name + ": click does not start at sample " + std::to_string(t));
        for (std::size_t i = 0; i < out.size(); ++i)
            check(out[i] == reference[i], name + ": output differs from the core click at sample " + std::to_string(i));
    }
}

// ---- Silence: zeros from the next sample ----

void silencedByMessage(const juce::MidiMessage& message, const char* what) {
    auto p = makeProcessor();
    const auto first = process(*p, 256, {{0, noteOn()}, {50, message}});
    check(first[0] == ClickVoice::peak, std::string(what) + ": no click");
    check(first[49] != 0.0f, std::string(what) + ": click ended before the message");
    check(silent({first.begin() + 50, first.end()}), std::string(what) + ": sound after the message");
    check(silent(process(*p, 256)), std::string(what) + ": sound in the next block");
}

void allNotesOff() { silencedByMessage(juce::MidiMessage::allNotesOff(1), "all notes off (CC 123)"); }
void allSoundOff() { silencedByMessage(juce::MidiMessage::allSoundOff(1), "all sound off (CC 120)"); }

// A click triggered at sample 200 of a 256-sample block still sounds in the next block.
std::unique_ptr<juce::AudioProcessor> clickRinging(Head* head = nullptr, bool playing = false) {
    auto p = makeProcessor(256);
    if (head) {
        head->at(0, playing);
        p->setPlayHead(head);
    }
    const auto first = process(*p, 256, {{200, noteOn()}});
    check(first[200] == ClickVoice::peak, "no click at sample 200");
    return p;
}

void tailControl() {
    auto p = clickRinging();
    check(!silent(process(*p, 256)), "control: the click should continue into the next block");
    Head head;
    auto q = clickRinging(&head, true);
    head.at(256, true);
    check(!silent(process(*q, 256)), "control: continuous playback should not cut the click");
}

void resetSilences() {
    auto p = clickRinging();
    p->reset();
    check(silent(process(*p, 256)), "sound after reset()");
}

void prepareSilences() {
    auto p = clickRinging();
    p->prepareToPlay(48000, 256);
    check(silent(process(*p, 256)), "sound after prepareToPlay()");
}

void transportStop() {
    Head head;
    auto p = clickRinging(&head, true);
    head.at(256, false);
    check(silent(process(*p, 256)), "sound after the host stopped");
}

void transportSeek() {
    Head head;
    auto p = clickRinging(&head, true);
    head.at(256 + 96000, true); // jump forward one bar while playing
    check(silent(process(*p, 256)), "sound after the host jumped");
}

void transportStart() {
    Head head;
    auto p = clickRinging(&head, false);
    head.at(256, true);
    check(silent(process(*p, 256)), "sound after the host started");
}

// ---- State ----

juce::MemoryBlock save(juce::AudioProcessor& p) {
    juce::MemoryBlock data;
    p.getStateInformation(data);
    return data;
}

juce::MemoryBlock binary(const juce::String& xmlText) {
    const auto xml = juce::parseXML(xmlText);
    check(xml != nullptr, "test XML does not parse");
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary(*xml, data);
    return data;
}

void stateRoundTrip() {
    auto p = makeProcessor();
    const auto saved = save(*p);
    check(saved.getSize() > 0, "empty state was not saved");
    const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    check(xml && xml->hasTagName("PercussionLab") && xml->getStringAttribute("format") == "1",
          "saved state is not <PercussionLab format=\"1\"/>");
    p->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(save(*p) == saved, "state changed after restoring it");
    auto fresh = makeProcessor();
    fresh->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(save(*fresh) == saved, "a new instance restored a different state");
}

void rejectsMalformed(const juce::MemoryBlock& bad, const std::string& name) {
    auto p = makeProcessor();
    const auto before = save(*p);
    p->setStateInformation(bad.getData(), static_cast<int>(bad.getSize()));
    check(save(*p) == before, name + " changed the settings");
    const auto audio = process(*p, 64, {{10, noteOn()}});
    check(audio[10] == ClickVoice::peak && silent({audio.begin(), audio.begin() + 10}),
          name + " broke the click");
}

void rejectsGarbage() {
    const char text[] = "not a PERCUSSION LAB state";
    rejectsMalformed(juce::MemoryBlock(text, sizeof(text)), "garbage bytes");
    rejectsMalformed(juce::MemoryBlock(70000, true), "oversized block");
    auto p = makeProcessor();
    const auto before = save(*p);
    p->setStateInformation(nullptr, 0);
    check(save(*p) == before, "an empty block changed the settings");
}
void rejectsWrongTag() { rejectsMalformed(binary("<AcidVoiceV1 format=\"1\"/>"), "another processor's tag"); }
void rejectsWrongFormat() { rejectsMalformed(binary("<PercussionLab format=\"2\"/>"), "an unknown format"); }
void rejectsExtraAttribute() { rejectsMalformed(binary("<PercussionLab format=\"1\" level=\"3\"/>"), "an extra attribute"); }
void rejectsChildElement() { rejectsMalformed(binary("<PercussionLab format=\"1\"><PARAM id=\"x\"/></PercussionLab>"), "a child element"); }

const ei::perc::test::Case cases[] = {
    {"midi_onset_block_sizes", midiOnsetBlockSizes},
    {"all_notes_off", allNotesOff},
    {"all_sound_off", allSoundOff},
    {"tail_control", tailControl},
    {"reset_silences", resetSilences},
    {"prepare_silences", prepareSilences},
    {"transport_stop", transportStop},
    {"transport_seek", transportSeek},
    {"transport_start", transportStart},
    {"state_round_trip", stateRoundTrip},
    {"state_rejects_garbage", rejectsGarbage},
    {"state_rejects_wrong_tag", rejectsWrongTag},
    {"state_rejects_wrong_format", rejectsWrongFormat},
    {"state_rejects_extra_attribute", rejectsExtraAttribute},
    {"state_rejects_child_element", rejectsChildElement},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
