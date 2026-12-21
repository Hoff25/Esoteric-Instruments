// SPDX-License-Identifier: AGPL-3.0-only
// Headless tests of the eight-row JUCE adapter: the playtest checks, MIDI, state and the editor grid.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PercussionEditor.h"
#include "PercussionProcessor.h"
#include "TestMain.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h> // the message pump that delivers queued JUCE callbacks in the menu tests
#include "AudioThreadWatch.h"

namespace {
using ei::perc::Control;
using ei::perc::DrumMachine;
using ei::perc::MasterControl;
using ei::perc::Pattern;
using ei::perc::Step;
using ei::perc::rowCount;
using ei::perc::stepCount;
using ei::perc::test::check;
using Event = std::pair<std::size_t, juce::MidiMessage>; // absolute sample position, message

constexpr float sentinel = 7.0f;

// One processBlock call; fails if it used the heap, a lock, a wait, a file or a message.
void processChecked(PercussionProcessor& p, juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    const auto used = audiothread::watch([&] { p.processBlock(audio, midi); });
    check(used.names.empty(), "processBlock called " + used.names);
}

std::unique_ptr<PercussionProcessor> makeProcessor(int maxBlock = 4096) {
    auto p = std::make_unique<PercussionProcessor>();
    check(p->getTotalNumOutputChannels() == 2, "output is not stereo");
    p->setRateAndBufferSizeDetails(48000, maxBlock);
    p->prepareToPlay(48000, maxBlock);
    return p;
}

// Processes 'total' samples in blocks of 'block'. Every sample starts as a sentinel, so the processor
// must write all of them; left and right must be identical.
std::vector<float> run(PercussionProcessor& p, std::size_t total, int block, const std::vector<Event>& events = {}) {
    std::vector<float> out;
    out.reserve(total);
    for (std::size_t at = 0; at < total;) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), total - at));
        juce::AudioBuffer<float> audio(2, n);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) audio.setSample(c, i, sentinel);
        juce::MidiBuffer midi;
        for (const auto& e : events)
            if (e.first >= at && e.first < at + static_cast<std::size_t>(n)) midi.addEvent(e.second, static_cast<int>(e.first - at));
        processChecked(p, audio, midi);
        for (int i = 0; i < n; ++i) {
            check(audio.getSample(1, i) == audio.getSample(0, i), "left and right differ");
            out.push_back(audio.getSample(0, i));
        }
        at += static_cast<std::size_t>(n);
    }
    return out;
}

std::size_t stepStart(std::uint64_t k, int bpm, std::uint32_t rate = 48000) {
    const std::uint64_t ticks = 15ULL * 1'000'000ULL * rate / 2;
    const std::uint64_t tempo = static_cast<std::uint64_t>(bpm) * 1'000'000ULL;
    return static_cast<std::size_t>((2 * k * ticks + tempo - 1) / tempo);
}

struct Hit {
    std::size_t at;
    int row;
    int sound;
    float gain;
};

// Independent expectation, as in the core tests: a retrigger cuts its row; rows add in row order.
std::vector<float> expected(const DrumMachine& m, std::vector<Hit> hits, std::size_t total) {
    std::vector<std::vector<float>> rows(rowCount, std::vector<float>(total, 0.0f));
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.at < b.at; });
    for (std::size_t h = 0; h < hits.size(); ++h) {
        std::size_t end = total;
        for (std::size_t later = h + 1; later < hits.size(); ++later)
            if (hits[later].row == hits[h].row) { end = std::min(total, hits[later].at); break; }
        const auto& s = m.sound(hits[h].sound);
        for (std::size_t i = 0; i < s.size() && hits[h].at + i < end; ++i)
            rows[static_cast<std::size_t>(hits[h].row)][hits[h].at + i] = s[i] * hits[h].gain;
    }
    std::vector<float> out(total, 0.0f);
    for (std::size_t i = 0; i < total; ++i) {
        float v = 0.0f;
        for (int r = 0; r < rowCount; ++r) v += rows[static_cast<std::size_t>(r)][i];
        out[i] = std::clamp(v, -DrumMachine::outputLimit, DrumMachine::outputLimit);
    }
    return out;
}

// Every hit the pattern plays in 'passes' passes from Play.
std::vector<Hit> patternHits(const Pattern& p, int passes) {
    std::vector<Hit> hits;
    for (int pass = 0; pass < passes; ++pass)
        for (int s = 0; s < stepCount; ++s)
            for (int r = 0; r < rowCount; ++r) {
                const Step v = p.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(s)];
                if (v != Step::rest)
                    hits.push_back({stepStart(static_cast<std::uint64_t>(pass * stepCount + s), p.tempoBpm), r,
                                    p.sound[static_cast<std::size_t>(r)],
                                    v == Step::accent ? DrumMachine::accentGain : DrumMachine::hitGain});
            }
    return hits;
}

void same(const std::vector<float>& got, const std::vector<float>& want, const std::string& what) {
    check(got.size() == want.size(), what + ": length differs");
    for (std::size_t i = 0; i < got.size(); ++i)
        if (got[i] != want[i])
            throw std::runtime_error(what + ": first difference at sample " + std::to_string(i) + " (got " +
                                     std::to_string(got[i]) + ", expected " + std::to_string(want[i]) + ")");
}

bool silentFrom(const std::vector<float>& x, std::size_t from) {
    return std::all_of(x.begin() + static_cast<std::ptrdiff_t>(from), x.end(), [](float v) { return v == 0.0f; });
}

Pattern emptyPattern(int bpm = 120) {
    Pattern p;
    p.tempoBpm = bpm;
    return p;
}

// Playtest: open, press Play, hear the starter groove.
void starterGroovePlays() {
    auto p = makeProcessor();
    check(p->getPattern() == ei::perc::starterPattern(), "a new instrument does not open with the starter pattern");
    check(p->displayedStep() == -1, "a step is shown before Play");
    p->setPlaying(true);
    const std::size_t total = 2 * stepStart(16, 128) + 20000;
    const auto out = run(*p, total, 512);
    same(out, expected(p->machine(), patternHits(p->getPattern(), 3), total), "starter groove, two passes");
    double energy = 0.0;
    for (float v : out) energy += static_cast<double>(v) * v;
    check(energy > 1.0, "starter groove is silent");
    check(p->displayedStep() >= 0, "no step shown while playing");
}

// Playtest: one hit per row, a step shared by all eight, each row's mapped sound.
void rowsAndSharedStep() {
    auto p = makeProcessor();
    Pattern pat = emptyPattern();
    for (int r = 0; r < rowCount; ++r) {
        pat.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(r)] = Step::hit;
        pat.steps[static_cast<std::size_t>(r)][12] = Step::hit;
    }
    pat.sound = {3, 1, 2, 0, 4, 5, 6, 7}; // kick and closed hat rows swap sounds
    p->setPattern(pat);
    p->setPlaying(true);
    const std::size_t total = stepStart(16, 120) - 1;
    const auto out = run(*p, total, 512);
    const auto hits = patternHits(pat, 1);
    same(out, expected(p->machine(), hits, total), "one hit per row and a shared step");
    for (int r = 0; r < rowCount; ++r) {
        auto without = hits;
        without.erase(std::remove_if(without.begin(), without.end(), [r](const Hit& h) { return h.row == r && h.at == stepStart(12, 120); }),
                      without.end());
        const auto other = expected(p->machine(), without, total);
        double diff = 0.0;
        for (std::size_t i = 0; i < total; ++i) diff = std::max(diff, static_cast<double>(std::abs(out[i] - other[i])));
        check(diff > 1e-3, std::string(ei::perc::rowName(r)) + " cannot be heard on the shared step");
    }
    std::cout << "  shared step, all eight rows: peak before the safety clamp " << p->machine().peakBeforeLimit() << '\n';
}

// Playtest: an accented step is stronger than an ordinary hit on the same row.
void accentVersusHit() {
    auto p = makeProcessor();
    Pattern pat = emptyPattern();
    pat.steps[0][0] = Step::hit;
    pat.steps[0][8] = Step::accent;
    p->setPattern(pat);
    p->setPlaying(true);
    const auto out = run(*p, stepStart(16, 120), 512);
    const std::size_t len = p->machine().sound(0).size();
    auto rms = [&](std::size_t from) {
        double sum = 0.0;
        for (std::size_t i = from; i < from + len; ++i) sum += static_cast<double>(out[i]) * out[i];
        return std::sqrt(sum / static_cast<double>(len));
    };
    const double ratio = rms(stepStart(8, 120)) / rms(0);
    std::cout << "  kick row, accent / hit RMS: " << ratio << " (" << 20.0 * std::log10(ratio) << " dB)\n";
    check(ratio > 1.5, "accent is not clearly stronger than a hit");
}

// Playtest: a rest edited into a hit during playback is heard on the next pass.
void liveEdit() {
    auto p = makeProcessor();
    p->setPattern(emptyPattern());
    p->setPlaying(true);
    const std::size_t editAt = 32768; // a block boundary during step 6 of the first pass
    auto out = run(*p, editAt, 512);
    p->setStep(4, 2, Step::hit); // already passed
    p->setStep(4, 9, Step::accent); // still ahead
    const std::size_t total = stepStart(32, 120) + 5000;
    const auto rest = run(*p, total - editAt, 512);
    out.insert(out.end(), rest.begin(), rest.end());
    same(out, expected(p->machine(), {{stepStart(9, 120), 4, 4, DrumMachine::accentGain},
                                      {stepStart(18, 120), 4, 4, DrumMachine::hitGain},
                                      {stepStart(25, 120), 4, 4, DrumMachine::accentGain}}, total),
         "edits during playback");
}

// Each row has its own MIDI trigger, at the event's sample, for any block size.
void midiRowTriggers() {
    for (int block : {1, 32, 64, 257, 512, 4096}) {
        auto p = makeProcessor();
        p->setPattern(emptyPattern());
        p->setNote(7, 60); // the bell row moves to note 60
        std::vector<Event> events;
        std::vector<Hit> hits;
        for (int r = 0; r < rowCount; ++r) {
            const std::size_t at = 100 + 3001 * static_cast<std::size_t>(r);
            const int note = r == 7 ? 60 : ei::perc::defaultNotes[static_cast<std::size_t>(r)];
            events.push_back({at, juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(127))});
            hits.push_back({at, r, r, 1.0f});
        }
        events.push_back({30000, juce::MidiMessage::noteOn(1, 56, static_cast<juce::uint8>(127))}); // old bell note
        events.push_back({30500, juce::MidiMessage::noteOff(1, 36)}); // one-shots ignore note-off
        const std::size_t total = 60000;
        same(run(*p, total, block, events), expected(p->machine(), hits, total), "MIDI rows, block " + std::to_string(block));
    }
}

void stopReleases() {
    auto p = makeProcessor();
    Pattern pat = emptyPattern();
    pat.steps[0][0] = Step::accent;
    p->setPattern(pat);
    p->setPlaying(true);
    auto out = run(*p, 3072, 512);
    p->setPlaying(false);
    const auto after = run(*p, 2048, 512);
    check(after[0] != 0.0f, "stop cut the kick without a fade");
    check(silentFrom(after, p->machine().releaseSamples()), "sound continues after Stop and the release fade");
    check(p->displayedStep() == -1, "a step is shown after Stop");
}

// Reviewer's case: Stop pressed while the sequencer is idle, during a MIDI audition. The one-shot
// fades over the release and then stays silent; a fresh note afterwards plays from its start.
void stopWhileIdle() {
    auto p = makeProcessor(512);
    const auto& kick = p->machine().sound(0);
    const auto first = run(*p, 512, 512, {{0, juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(127))}});
    for (std::size_t i = 0; i < 512; ++i) check(first[i] == kick[i], "MIDI kick does not play while idle");
    check(!p->isPlayRequested(), "the sequencer started by itself");
    p->setPlaying(false); // the Stop button's call
    const auto stopped = run(*p, 512, 512);
    const auto fade = p->machine().releaseSamples();
    for (std::uint32_t i = 0; i < fade; ++i) {
        float v = kick[512 + i] * DrumMachine::accentGain;
        v *= static_cast<float>(fade - i) / static_cast<float>(fade);
        check(stopped[i] == v, "Stop while idle does not fade the kick at sample " + std::to_string(i));
    }
    float peak = 0.0f;
    std::size_t sounding = 0;
    for (std::size_t i = fade; i < stopped.size(); ++i)
        if (stopped[i] != 0.0f) { ++sounding; peak = std::max(peak, std::abs(stopped[i])); }
    check(sounding == 0, "Stop while idle: " + std::to_string(sounding) + " frames still sound after the " +
                             std::to_string(fade) + "-frame release (peak " + std::to_string(peak) + ")");
    const auto fresh = run(*p, 512, 512, {{0, juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(127))}});
    for (std::size_t i = 0; i < 512; ++i) check(fresh[i] == kick[i], "a fresh note after Stop does not play from its start");
    check(!p->isPlayRequested() && p->displayedStep() == -1, "Stop while idle started the sequencer");
}

// Reviewer's case on 0.1.1: Stop pressed on the control thread while the audio thread keeps rendering.
// After Stop returns and three more whole blocks have rendered, the sequencer must be stopped. The
// race window is tiny, so the case repeats Play / Stop until a Stop is lost, up to a fixed number of
// attempts or seconds, with 64-frame blocks as in the reviewer's run.
void concurrentStop() {
    auto p = makeProcessor(64);
    std::atomic<bool> quit{false};
    std::atomic<std::uint64_t> blocks{0};
    std::thread audio([&] {
        juce::AudioBuffer<float> buffer(2, 64);
        juce::MidiBuffer midi;
        while (!quit.load()) {
            p->processBlock(buffer, midi);
            blocks.fetch_add(1);
        }
    });
    auto waitBlocks = [&](std::uint64_t n) {
        const auto target = blocks.load() + n;
        while (blocks.load() < target) std::this_thread::yield();
    };
    constexpr int maxAttempts = 100000;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    int attempts = 0, lostAt = 0, stepAfter = -1;
    while (attempts < maxAttempts && std::chrono::steady_clock::now() < deadline) {
        ++attempts;
        p->setPlaying(true);
        waitBlocks(2);          // one whole block has run with Play applied
        p->setPlaying(false);   // Stop, racing the audio thread
        waitBlocks(4);          // the block in flight plus three whole blocks
        if (p->displayedStep() != -1 || p->isPlayRequested()) {
            lostAt = attempts;
            stepAfter = p->displayedStep();
            break;
        }
    }
    quit.store(true);
    audio.join();
    std::cout << "  " << attempts << " Play/Stop attempts with a concurrent audio thread"
              << (lostAt ? ", Stop lost on attempt " + std::to_string(lostAt) : std::string(", no Stop lost")) << '\n';
    check(lostAt == 0, "Stop lost on attempt " + std::to_string(lostAt) + ": requested=" + std::to_string(p->isPlayRequested()) +
                           ", sequencer still showing step " + std::to_string(stepAfter) + " after three more blocks");
}

// Reviewer's case: long MIDI messages the instrument ignores must not make processBlock allocate,
// and mapped notes in the same buffer still trigger at their sample.
void longMidiNoAllocation() {
    auto p = makeProcessor(4096);
    const juce::uint8 sysex12[] = {0xf0, 0x7d, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xf7};
    std::vector<juce::uint8> sysexLong(300, 0x11);
    sysexLong.front() = 0xf0;
    sysexLong.back() = 0xf7;
    juce::MidiBuffer midi;
    midi.addEvent(sysex12, static_cast<int>(sizeof(sysex12)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 38, static_cast<juce::uint8>(127)), 100);
    midi.addEvent(sysexLong.data(), static_cast<int>(sysexLong.size()), 150);
    midi.addEvent(juce::MidiMessage::noteOn(10, 36, static_cast<juce::uint8>(127)), 200);
    midi.addEvent(juce::MidiMessage::programChange(1, 5), 250);
    juce::AudioBuffer<float> audio(2, 4096);
    audio.clear();
    processChecked(*p, audio, midi);
    std::vector<float> out(4096);
    for (int i = 0; i < 4096; ++i) out[static_cast<std::size_t>(i)] = audio.getSample(0, i);
    same(out, expected(p->machine(), {{100, 1, 1, 1.0f}, {200, 0, 0, 1.0f}}, out.size()), "notes around long MIDI messages");
}

// A pattern saved by 0.1.0 still opens: PROJECT MANAGER's voice-isolation fixture, loaded in 0.1.0 by
// the ChatGPT reviewer (Voice isolation.perclab,
// SHA-256 1042b33074afbad53b2e83c75695c40b8177b205d8ccd0c8c20372d84edf2f51).
const char* const voiceIsolationText = R"(<?xml version="1.0" encoding="UTF-8"?>
<PercussionLab format="2" tempo="128">
  <Row index="0" sound="0" note="36" steps="x.x............."/>
  <Row index="1" sound="1" note="38" steps="x...x..........."/>
  <Row index="2" sound="2" note="39" steps="x....x.........."/>
  <Row index="3" sound="3" note="42" steps="x.....x..x.X...x"/>
  <Row index="4" sound="4" note="46" steps="x.......x......."/>
  <Row index="5" sound="5" note="45" steps="x.........x....."/>
  <Row index="6" sound="6" note="37" steps="x...........x..."/>
  <Row index="7" sound="7" note="56" steps="x.............x."/>
</PercussionLab>
)";

void opens010Pattern() {
    auto p = makeProcessor();
    const auto xml = juce::parseXML(juce::String(voiceIsolationText));
    check(xml != nullptr && p->loadStateXml(*xml), "the 0.1.0 voice-isolation pattern does not open");
    const Pattern got = p->getPattern();
    check(got.tempoBpm == 128 && ei::perc::rowToText(got.steps[3]) == "x.....x..x.X...x", "0.1.0 pattern read wrongly");
    for (int r = 0; r < rowCount; ++r)
        check(got.sound[static_cast<std::size_t>(r)] == r && got.note[static_cast<std::size_t>(r)] == ei::perc::defaultNotes[static_cast<std::size_t>(r)],
              "0.1.0 pattern assignments read wrongly");
}

void silencedBy(const juce::MidiMessage& message, std::size_t silentAfter, const std::string& what) {
    auto p = makeProcessor();
    const auto out = run(*p, 6000, 512, {{0, juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(127))},
                                         {3000, message}});
    check(out[100] != 0.0f, what + ": kick did not start");
    check(silentFrom(out, 3000 + silentAfter), what + ": sound continues");
}
void allNotesOff() { silencedBy(juce::MidiMessage::allNotesOff(1), 96, "all notes off (CC 123)"); }
void allSoundOff() { silencedBy(juce::MidiMessage::allSoundOff(1), 0, "all sound off (CC 120)"); }

void resetAndPrepareSilence() {
    for (int which = 0; which < 2; ++which) {
        auto p = makeProcessor();
        run(*p, 512, 512, {{0, juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(127))}});
        if (which == 0) p->reset();
        else p->prepareToPlay(48000, 4096);
        check(silentFrom(run(*p, 512, 512), 0), which == 0 ? "reset() keeps sounding" : "prepareToPlay() keeps sounding");
    }
}

// Playtest: stop, save, close, reopen: pattern, accents, tempo and sound assignments return.
void saveAndReopen() {
    auto p = makeProcessor();
    p->setStep(1, 3, Step::accent);
    p->setStep(0, 4, Step::rest);
    p->setStep(7, 15, Step::hit);
    p->setTempo(137);
    p->setSound(0, 5);
    p->setSound(5, 0);
    p->setNote(1, 40);
    p->setPlaying(true);
    run(*p, 10000, 512);
    p->setPlaying(false);
    run(*p, 512, 512);
    const Pattern edited = p->getPattern();

    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto reopened = makeProcessor(); // a fresh instrument, holding the starter pattern
    reopened->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    check(reopened->getPattern() == edited, "host state does not restore pattern, accents, tempo, sounds and notes");
    check(!reopened->isPlayRequested(), "a restored instrument starts playing by itself");

    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("pl-state", ".perclab");
    check(p->stateXml()->writeTo(file), "pattern file not written");
    auto fromFile = makeProcessor();
    const auto xml = juce::parseXML(file);
    check(xml != nullptr && fromFile->loadStateXml(*xml), "saved pattern file does not open");
    file.deleteFile();
    check(fromFile->getPattern() == edited, "file Save/Open does not restore the edits");

    for (auto* q : {p.get(), reopened.get(), fromFile.get()}) q->setPlaying(true);
    const std::size_t total = stepStart(16, 137) + 5000;
    const auto a = run(*p, total, 512);
    same(run(*reopened, total, 512), a, "reopened instrument plays differently");
    same(run(*fromFile, total, 512), a, "opened file plays differently");
}

void rejected(const juce::String& text, const std::string& what) {
    auto p = makeProcessor();
    p->setTempo(99);
    const Pattern before = p->getPattern();
    juce::MemoryBlock block;
    if (const auto xml = juce::parseXML(text)) juce::AudioProcessor::copyXmlToBinary(*xml, block);
    else block.append(text.toRawUTF8(), text.getNumBytesAsUTF8());
    p->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    check(p->getPattern() == before, "accepted " + what);
}

juce::String goodState(const juce::String& tweak = {}, const juce::String& with = {}) {
    juce::String rows;
    for (int r = 0; r < rowCount; ++r)
        rows << "<Row index=\"" << r << "\" sound=\"" << r << "\" note=\"" << (36 + r) << "\" steps=\"x...............\"/>";
    juce::String text = "<PercussionLab format=\"2\" tempo=\"120\">" + rows + "</PercussionLab>";
    return tweak.isEmpty() ? text : text.replaceFirstOccurrenceOf(tweak, with);
}

void stateValidation() {
    {   // the reference text itself must be accepted, or the rejections below prove nothing
        auto p = makeProcessor();
        const auto xml = juce::parseXML(goodState());
        check(xml != nullptr && p->loadStateXml(*xml), "a well-formed state is rejected");
        check(p->getPattern().tempoBpm == 120 && p->getPattern().note[3] == 39, "well-formed state read wrongly");
    }
    rejected("not xml at all", "garbage");
    rejected("<PercussionLab format=\"1\"/>", "P0's format 1");
    for (const char* format : {"", "0", "1", "02", "2.0", "5", "10"}) // each on a pattern that is right for format 2
        rejected(goodState("format=\"2\"", "format=\"" + std::string(format) + "\""), "format \"" + std::string(format) + "\"");
    rejected(goodState("format=\"2\"", "format=\"3\""), "format 3 without shaping values");
    rejected(goodState("format=\"2\"", "format=\"4\""), "format 4 without shaping and master values");
    rejected(goodState("<PercussionLab", "<AcidVoiceV1"), "another instrument's tag");
    rejected(goodState("tempo=\"120\"", "tempo=\"39\""), "tempo 39");
    rejected(goodState("tempo=\"120\"", "tempo=\"12x\""), "a non-numeric tempo");
    rejected(goodState("tempo=\"120\"", "tempo=\" 99\""), "a tempo with a leading space");
    rejected(goodState("tempo=\"120\"", "tempo=\"120\" extra=\"1\""), "an extra attribute");
    rejected(goodState("steps=\"x...............\"", "steps=\"x..............\""), "a 15-step row");
    rejected(goodState("steps=\"x...............\"", "steps=\"o...............\""), "an unknown step character");
    rejected(goodState("sound=\"3\"", "sound=\"8\""), "sound 8");
    rejected(goodState("note=\"36\"", "note=\"128\""), "note 128");
    rejected(goodState("index=\"7\"", "index=\"6\""), "a repeated row");
    rejected(goodState("<Row index=\"7\"", "<Raw index=\"7\""), "a wrong child element");
    rejected(goodState("</PercussionLab>", "<Row index=\"8\" sound=\"0\" note=\"0\" steps=\"................\"/></PercussionLab>"),
             "nine rows");
}

// A pattern missing a row is rejected on both loading paths and leaves an edited kit intact
// (coverage follow-up from PROJECT MANAGER after mutation AP20 survived on 0.1.2).
void stateRejectsMissingRow() {
    const auto sevenRows = goodState("<Row index=\"7\" sound=\"7\" note=\"43\" steps=\"x...............\"/>", "");
    check(sevenRows != goodState() && !sevenRows.contains("index=\"7\""), "test setup: row 8 not removed");
    for (int path = 0; path < 2; ++path) {
        auto p = makeProcessor();
        p->setTempo(99);
        p->setStep(2, 5, Step::accent);
        p->setSound(1, 6);
        p->setNote(4, 70);
        const Pattern before = p->getPattern();
        const auto xml = juce::parseXML(sevenRows);
        check(xml != nullptr, "seven-row text does not parse");
        const std::string where = path == 0 ? "file Open" : "host state";
        if (path == 0) {
            check(!p->loadStateXml(*xml), "file Open accepted a seven-row pattern");
        } else {
            juce::MemoryBlock block;
            juce::AudioProcessor::copyXmlToBinary(*xml, block);
            p->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
        }
        check(p->getPattern() == before, where + ": a seven-row pattern changed the edited kit");
    }
}

// The row menus. Choosing an item in a juce::ComboBox popup queues the change: juce_ComboBox.cpp:525
// calls setSelectedId with the default asynchronous notification, and onChange runs later on the message
// thread. The editor's 30 Hz refresh may run before or after that callback; both orders must keep the
// choice in the menu, in the stored pattern and in the next hit. (The 0.1.2 playtest; reproduced by
// PROJECT MANAGER on 12 December.)

// Delivers everything already queued on the JUCE message thread (this thread), in order.
void deliverQueuedMessages() {
    auto done = std::make_shared<bool>(false);
    check(juce::MessageManager::callAsync([done] { *done = true; }), "could not post to the message queue");
    const auto limit = GetTickCount64() + 2000;
    while (!*done && GetTickCount64() < limit) {
        MSG message{};
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    check(*done, "queued messages were not delivered within 2 seconds");
}

template <typename Control>
Control& childTitled(juce::Component& parent, const juce::String& title) {
    if (auto* ed = dynamic_cast<PercussionEditor*>(&parent)) return childTitled<Control>(ed->setupView(), title);
    for (auto* child : parent.getChildren())
        if (auto* c = dynamic_cast<Control*>(child); c != nullptr && (c->getTitle() == title || c->getName() == title)) return *c;
    throw std::runtime_error("the editor has no control titled " + title.toStdString());
}

// Chooses item 'id' as the popup does, and runs the editor's refresh (the whole body of its 30 Hz timer)
// before or after the queued callback, then once more.
void choose(PercussionEditor& ed, juce::ComboBox& box, int id, bool refreshBeforeCallback) {
    deliverQueuedMessages(); // nothing older is waiting, so only this choice's callback is queued
    box.setSelectedId(id);
    check(box.getSelectedId() == id, "test setup: the menu did not take the choice");
    if (refreshBeforeCallback) ed.refreshFromProcessor();
    deliverQueuedMessages();
    ed.refreshFromProcessor();
}

std::unique_ptr<PercussionEditor> openEditor(PercussionProcessor& p) {
    auto editor = std::unique_ptr<PercussionEditor>(dynamic_cast<PercussionEditor*>(p.createEditor()));
    check(editor != nullptr, "createEditor did not return the PERCUSSION LAB editor");
    editor->showPanel(false);
    deliverQueuedMessages();
    return editor;
}

// The Kick row with one hit on step 2 (sample 6000 at 120 BPM), and distinct settings on two other rows.
Pattern menuTestPattern() {
    Pattern pat = emptyPattern(120);
    pat.steps[0][1] = Step::hit;
    pat.sound[3] = 5;
    pat.note[3] = 50;
    pat.sound[6] = 1;
    pat.note[6] = 77;
    return pat;
}

const char* orderName(bool refreshBeforeCallback) {
    return refreshBeforeCallback ? "refresh before callback" : "callback before refresh";
}

// Every row's sound and MIDI note menu shows the pattern's values.
bool shows(juce::Component& ed, const Pattern& pat) {
    for (int r = 0; r < rowCount; ++r) {
        const auto row = juce::String(ei::perc::rowName(r));
        const auto i = static_cast<std::size_t>(r);
        if (childTitled<juce::ComboBox>(ed, row + " sound").getSelectedId() != pat.sound[i] + 1) return false;
        if (childTitled<juce::ComboBox>(ed, row + " MIDI note").getSelectedId() != pat.note[i] + 1) return false;
    }
    return true;
}

// Kick to Snare, Rim and Clap: while stopped, one sample before the hit and one sample after it.
void soundMenuChoice() {
    juce::ScopedJuceInitialiser_GUI gui;
    const std::size_t hitAt = stepStart(1, 120), nextPass = stepStart(1 + stepCount, 120), window = 1024;
    int failures = 0;
    for (const int target : {1, 6, 2})
        for (const int timing : {0, 1, 2})
            for (const bool refreshFirst : {false, true}) {
                auto p = makeProcessor(512);
                p->setPattern(menuTestPattern());
                auto ed = openEditor(*p);
                auto& box = childTitled<juce::ComboBox>(*ed, "Kick sound");
                const char* when = timing == 0 ? "stopped" : timing == 1 ? "one sample before the hit" : "one sample after the hit";
                const std::size_t cursor = timing == 0 ? 0 : timing == 1 ? hitAt - 1 : hitAt + 1;
                std::vector<float> out;
                if (timing != 0) {
                    p->setPlaying(true);
                    out = run(*p, cursor, 512);
                }
                choose(*ed, box, target + 1, refreshFirst);
                if (timing == 0) p->setPlaying(true);
                const std::size_t next = timing == 2 ? nextPass : hitAt;
                const auto rest = run(*p, next + window - cursor, 512);
                out.insert(out.end(), rest.begin(), rest.end());
                std::vector<Hit> hits;
                if (timing == 2) hits.push_back({hitAt, 0, 0, DrumMachine::hitGain}); // the Kick already playing may finish
                hits.push_back({next, 0, target, DrumMachine::hitGain});
                const auto want = expected(p->machine(), hits, out.size());
                const auto pat = p->getPattern();
                auto others = menuTestPattern();
                others.sound[0] = pat.sound[0];
                const bool shown = box.getSelectedId() == target + 1 && box.getText() == ei::perc::soundName(target);
                const bool stored = pat.sound[0] == target;
                const bool heard = out == want;
                const bool intact = pat == others;
                const bool pass = shown && stored && heard && intact;
                failures += pass ? 0 : 1;
                std::cout << "  " << (pass ? "pass" : "FAIL") << ": Kick > " << ei::perc::soundName(target) << ", " << when
                          << ", " << orderName(refreshFirst) << ": menu shows " << box.getText().toStdString() << ", stored "
                          << ei::perc::soundName(pat.sound[0]) << ", next hit " << (heard ? "is the chosen sound" : "is NOT the chosen sound")
                          << (intact ? "" : ", OTHER ROWS CHANGED") << '\n';
            }
    check(failures == 0, std::to_string(failures) + " of 18 sound choices were lost or changed something else");
}

// Two choices in a row, the first delivered without a refresh in between, then refreshed before the second.
bool secondChoiceKept(PercussionEditor& ed, juce::ComboBox& box, int first, int second) {
    deliverQueuedMessages();
    box.setSelectedId(first);
    deliverQueuedMessages();
    box.setSelectedId(second);
    ed.refreshFromProcessor();
    deliverQueuedMessages();
    ed.refreshFromProcessor();
    return box.getSelectedId() == second;
}

// The Kick row's MIDI note, 36 > 60, in both orders, stopped and playing; then two quick choices.
void noteMenuChoice() {
    juce::ScopedJuceInitialiser_GUI gui;
    int failures = 0;
    for (const bool playing : {false, true})
        for (const bool refreshFirst : {false, true}) {
            auto p = makeProcessor(512);
            p->setPattern(menuTestPattern());
            auto ed = openEditor(*p);
            auto& box = childTitled<juce::ComboBox>(*ed, "Kick MIDI note");
            if (playing) {
                p->setPlaying(true);
                run(*p, 3000, 512);
            }
            choose(*ed, box, 60 + 1, refreshFirst);
            const auto pat = p->getPattern();
            auto others = menuTestPattern();
            others.note[0] = pat.note[0];
            p->setPlaying(false);
            run(*p, 48000, 512); // let the sequenced Kick finish
            const bool oldNoteSilent = silentFrom(run(*p, 2000, 512, {{0, juce::MidiMessage::noteOn(1, 36, 1.0f)}}), 0);
            p->setPlaying(false); // releases anything note 36 started, so the next render hears only note 60
            run(*p, 48000, 512);
            const bool newNotePlays = !silentFrom(run(*p, 2000, 512, {{0, juce::MidiMessage::noteOn(1, 60, 1.0f)}}), 0);
            const bool pass = box.getSelectedId() == 61 && pat.note[0] == 60 && pat == others && oldNoteSilent && newNotePlays;
            failures += pass ? 0 : 1;
            std::cout << "  " << (pass ? "pass" : "FAIL") << ": Kick note 36 > 60, " << (playing ? "playing" : "stopped") << ", "
                      << orderName(refreshFirst) << ": menu shows note " << box.getSelectedId() - 1 << ", stored note "
                      << int(pat.note[0]) << ", MIDI 60 " << (newNotePlays ? "plays" : "is silent") << ", MIDI 36 "
                      << (oldNoteSilent ? "is silent" : "still plays") << '\n';
        }
    for (const bool soundMenu : {false, true}) {
        auto p = makeProcessor(512);
        p->setPattern(menuTestPattern());
        auto ed = openEditor(*p);
        auto& box = childTitled<juce::ComboBox>(*ed, soundMenu ? "Kick sound" : "Kick MIDI note");
        const int first = soundMenu ? 2 : 61, second = soundMenu ? 7 : 71;
        const bool kept = secondChoiceKept(*ed, box, first, second);
        const int stored = soundMenu ? p->getPattern().sound[0] + 1 : p->getPattern().note[0] + 1;
        const bool pass = kept && stored == second;
        failures += pass ? 0 : 1;
        std::cout << "  " << (pass ? "pass" : "FAIL") << ": two quick " << (soundMenu ? "sound" : "note")
                  << " choices: the second is " << (pass ? "kept" : "lost") << '\n';
    }
    check(failures == 0, std::to_string(failures) + " of 6 note and quick-choice checks failed");
}

// Intentional loads still reach the menus: host state, the Starter button, Open, and save then reopen.
void menusFollowPatternLoads() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor(512);
    p->setPattern(menuTestPattern());
    auto ed = openEditor(*p);
    check(shows(*ed, menuTestPattern()), "the menus do not show the pattern the editor opened with");
    choose(*ed, childTitled<juce::ComboBox>(*ed, "Kick sound"), 2, false);
    choose(*ed, childTitled<juce::ComboBox>(*ed, "Kick MIDI note"), 41, false);

    Pattern loaded = menuTestPattern();
    loaded.sound[0] = 7; // differs from the choice above
    loaded.note[0] = 36; // back to the value the menu first showed
    loaded.sound[3] = 0;
    loaded.note[6] = 90;
    {
        auto source = makeProcessor();
        source->setPattern(loaded);
        juce::MemoryBlock state;
        source->getStateInformation(state);
        p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    }
    ed->refreshFromProcessor();
    check(p->getPattern() == loaded && shows(*ed, loaded), "the menus do not follow a host state load");

    choose(*ed, childTitled<juce::ComboBox>(*ed, "Snare sound"), 4, false);
    childTitled<juce::TextButton>(*ed, "Starter pattern").triggerClick();
    deliverQueuedMessages();
    check(p->getPattern() == ei::perc::starterPattern() && shows(*ed, ei::perc::starterPattern()),
          "the menus do not follow the Starter pattern button");

    const auto xml = juce::parseXML(goodState());
    check(xml != nullptr && p->loadStateXml(*xml), "test setup: the pattern file text does not load");
    ed->refreshFromProcessor(); // as Open does after loading the file
    check(shows(*ed, p->getPattern()), "the menus do not follow an opened pattern file");

    choose(*ed, childTitled<juce::ComboBox>(*ed, "Tom sound"), 7, false);
    choose(*ed, childTitled<juce::ComboBox>(*ed, "Tom MIDI note"), 101, false);
    const auto saved = p->getPattern();
    check(saved.sound[5] == 6 && saved.note[5] == 100, "test setup: the Tom choices were not stored");
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto reopened = makeProcessor();
    reopened->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    auto ed2 = openEditor(*reopened);
    check(reopened->getPattern() == saved && shows(*ed2, saved), "save and reopen lost a menu choice");
}

// The ChatGPT reviewer's 0.1.3 findings. A choice must reach the instrument when the menu selects it, so
// a block rendered before JUCE delivers the menu's queued notification already uses it. A pattern load
// made after a choice must win in full, also when the choice's notification is still queued.

// Counts and prints each trial, so a failing log shows which orders fail.
struct Trials {
    int failures = 0, total = 0;
    void add(bool pass, const std::string& what) {
        ++total;
        failures += pass ? 0 : 1;
        std::cout << "  " << (pass ? "pass" : "FAIL") << ": " << what << '\n';
    }
    void finish(const std::string& what) const {
        check(failures == 0, std::to_string(failures) + " of " + std::to_string(total) + " " + what + " failed");
    }
};

const char* deliveryName(bool delivered) { return delivered ? "after its notification" : "before its notification"; }

void menuChoiceNextBlock() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    const std::size_t hitAt = stepStart(1, 120), window = 1024;
    auto hitIs = [&](PercussionProcessor& p, const std::vector<float>& out, int sound) {
        return out == expected(p.machine(), {{hitAt, 0, sound, DrumMachine::hitGain}}, out.size());
    };
    // Sound: the Kick row's hit on sample 6000, chosen while stopped and one sample before the hit.
    for (const int target : {1, 6, 2})
        for (const bool justBefore : {false, true})
            for (const bool delivered : {true, false}) {
                auto p = makeProcessor(512);
                p->setPattern(menuTestPattern());
                auto ed = openEditor(*p);
                auto& box = childTitled<juce::ComboBox>(*ed, "Kick sound");
                std::vector<float> out;
                if (justBefore) {
                    p->setPlaying(true);
                    out = run(*p, hitAt - 1, 512);
                }
                deliverQueuedMessages();
                box.setSelectedId(target + 1); // as the popup selects (juce_ComboBox.cpp:525)
                if (delivered) deliverQueuedMessages();
                if (!justBefore) p->setPlaying(true);
                const auto rest = run(*p, hitAt + window - out.size(), 512);
                out.insert(out.end(), rest.begin(), rest.end());
                const bool heard = hitIs(*p, out, target);
                deliverQueuedMessages();
                ed->refreshFromProcessor();
                const bool kept = box.getSelectedId() == target + 1 && p->getPattern().sound[0] == target;
                trials.add(heard && kept, std::string("Kick > ") + ei::perc::soundName(target) +
                                              (justBefore ? ", one sample before the hit" : ", stopped") + ", next block rendered " +
                                              deliveryName(delivered) + ": the hit " + (heard ? "is" : "is NOT") + " the chosen sound" +
                                              (kept ? "" : "; the choice was lost"));
            }
    {   // The keyboard selects through the same call as the popup.
        auto p = makeProcessor(512);
        p->setPattern(menuTestPattern());
        auto ed = openEditor(*p);
        auto& box = childTitled<juce::ComboBox>(*ed, "Kick sound");
        check(box.keyPressed(juce::KeyPress(juce::KeyPress::downKey)) && box.getSelectedId() == 2, "Down key did not select Snare");
        p->setPlaying(true);
        const bool heard = hitIs(*p, run(*p, hitAt + window, 512), 1);
        trials.add(heard, std::string("Kick > Snare with the Down key, next block rendered before its notification: the hit ") +
                              (heard ? "is" : "is NOT") + " the chosen sound");
    }
    // MIDI: every row's new note plays the row from the next block, and its old note no longer does.
    for (int r = 0; r < rowCount; ++r)
        for (const bool delivered : {true, false}) {
            const auto i = static_cast<std::size_t>(r);
            const int oldNote = menuTestPattern().note[i], newNote = 100 + r;
            auto p = makeProcessor(512);
            p->setPattern(menuTestPattern());
            auto ed = openEditor(*p);
            auto& box = childTitled<juce::ComboBox>(*ed, juce::String(ei::perc::rowName(r)) + " MIDI note");
            deliverQueuedMessages();
            box.setSelectedId(newNote + 1);
            if (delivered) deliverQueuedMessages();
            const auto heard = run(*p, 2000, 512, {{13, juce::MidiMessage::noteOn(1, newNote, 1.0f)}});
            p->setPlaying(false); // releases the row, so the next render hears only the old note
            run(*p, 48000, 512);
            const bool oldSilent = silentFrom(run(*p, 2000, 512, {{13, juce::MidiMessage::noteOn(1, oldNote, 1.0f)}}), 0);
            auto direct = makeProcessor(512); // the same choice made directly on the processor
            auto want = menuTestPattern();
            want.note[i] = static_cast<std::uint8_t>(newNote);
            direct->setPattern(want);
            const auto reference = run(*direct, 2000, 512, {{13, juce::MidiMessage::noteOn(1, newNote, 1.0f)}});
            const bool newPlays = heard == reference && !silentFrom(reference, 0);
            trials.add(newPlays && oldSilent, std::string(ei::perc::rowName(r)) + " note " + std::to_string(oldNote) + " > " +
                                                  std::to_string(newNote) + ", next block " + deliveryName(delivered) + ": new note " +
                                                  (newPlays ? "plays" : "does NOT play") + ", old note " + (oldSilent ? "is silent" : "STILL plays"));
        }
    trials.finish("next-block choices");
}

// Starter button, Open of a real file, and host state, each made after a choice whose notification is
// still queued or already delivered, and loading the value from before the choice or a different one.
void laterLoadWins() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    for (const bool soundMenu : {true, false})
        for (const int load : {0, 1, 2})
            for (const bool loadsPriorValue : {true, false})
                for (const bool delivered : {true, false}) {
                    Pattern loaded = ei::perc::starterPattern();
                    if (load != 0) {
                        loaded.tempoBpm = 97;
                        loaded.sound[5] = 2;
                        loaded.note[2] = 88;
                    }
                    Pattern before = menuTestPattern();
                    before.sound[0] = static_cast<std::uint8_t>(loadsPriorValue ? loaded.sound[0] : (loaded.sound[0] + 3) % ei::perc::soundCount);
                    before.note[0] = static_cast<std::uint8_t>(loadsPriorValue ? loaded.note[0] : loaded.note[0] + 10);
                    auto p = makeProcessor(512);
                    p->setPattern(before);
                    auto ed = openEditor(*p);
                    int choice = soundMenu ? 0 : 60;
                    while (soundMenu ? (choice == before.sound[0] || choice == loaded.sound[0])
                                     : (choice == before.note[0] || choice == loaded.note[0]))
                        ++choice;
                    auto& box = childTitled<juce::ComboBox>(*ed, soundMenu ? "Kick sound" : "Kick MIDI note");
                    deliverQueuedMessages();
                    box.setSelectedId(choice + 1);
                    if (delivered) deliverQueuedMessages();
                    const char* source = load == 0 ? "Starter button" : load == 1 ? "Open" : "host state";
                    if (load == 0) {
                        childTitled<juce::TextButton>(*ed, "Starter pattern").onClick(); // what a click runs
                    } else {
                        auto other = makeProcessor(512);
                        other->setPattern(loaded);
                        if (load == 1) { // as the editor's Open: parse the file, load it, refresh
                            const auto file = juce::File::createTempFile(".perclab");
                            check(other->stateXml()->writeTo(file), "could not write a temporary pattern file");
                            const auto xml = juce::parseXML(file);
                            check(xml != nullptr && p->loadStateXml(*xml), "could not open the temporary pattern file");
                            ed->refreshFromProcessor();
                            file.deleteFile();
                        } else {
                            juce::MemoryBlock state;
                            other->getStateInformation(state);
                            p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                        }
                    }
                    deliverQueuedMessages();
                    ed->refreshFromProcessor();
                    const bool stored = p->getPattern() == loaded, shown = shows(*ed, loaded);
                    trials.add(stored && shown, std::string(soundMenu ? "sound" : "note") + " choice, then " + source + " loading " +
                                                    (loadsPriorValue ? "the prior value" : "a different value") + " " + deliveryName(delivered) +
                                                    ": the load " + (stored ? "wins" : "is OVERWRITTEN") + (shown ? "" : "; the menus do not show it"));
                }
    trials.finish("loads after a choice");
}

// The editor's own 30 Hz timer runs while message delivery is held back. Choosing inside a delivered message
// with the timer already waiting lets the timer run before the choice's notification, the order in which 0.1.2
// lost the choice (the ChatGPT reviewer's editor-timer probe; the Claude reviewer asked for it here too).
void choiceSurvivesOwnTimer() {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const bool timerWaiting : {false, true})
        for (const int menu : {0, 1, 2}) {
            auto p = makeProcessor(512);
            p->setPattern(menuTestPattern());
            auto ed = openEditor(*p);
            auto& box = menu == 2 ? childTitled<juce::ComboBox>(*ed, "Voice Filter")
                                  : childTitled<juce::ComboBox>(*ed, menu == 0 ? "Kick sound" : "Kick MIDI note");
            const int id = menu == 0 ? 7 : menu == 1 ? 61 : 3;
            deliverQueuedMessages();
            if (timerWaiting) check(juce::MessageManager::callAsync([&box, id] { box.setSelectedId(id); }), "could not post the choice");
            else box.setSelectedId(id);
            for (int wait = 0; wait < 2; ++wait) {
                Sleep(85); // at least two timer periods pass with nothing delivered
                deliverQueuedMessages();
            }
            const auto pat = p->getPattern();
            const int stored = 1 + (menu == 0 ? pat.sound[0] : menu == 1 ? pat.note[0] : pat.shape[0].get(Control::filter));
            const std::string name = menu == 0 ? "sound" : menu == 1 ? "note" : "filter";
            check(box.getSelectedId() == id && stored == id, name + " choice lost while the editor's timer ran, with the timer " +
                                                                 (timerWaiting ? "waiting before the choice" : "due after the choice"));
        }
}

// ---- Per-voice shaping: the panel, saving, isolation and the audio thread ----

juce::String panelTitle(Control c) { return juce::String("Voice ") + ei::perc::info(c).name; }
juce::ComboBox& panelMenu(PercussionEditor& ed, Control c) { return childTitled<juce::ComboBox>(ed, panelTitle(c)); }
juce::Slider& panelSlider(PercussionEditor& ed, Control c) { return childTitled<juce::Slider>(ed, panelTitle(c)); }
bool isMenu(Control c) { return c == Control::filter || c == Control::lfoTarget; }

// A click on a row's name, as the mouse delivers it.
void selectVoice(PercussionEditor& ed, int row) { childTitled<juce::TextButton>(ed, juce::String(ei::perc::rowName(row)) + " voice").onClick(); }

// The panel shows this row's shape.
bool panelShows(PercussionEditor& ed, const Pattern& pat, int row) {
    if (ed.selectedRow() != row) return false;
    for (int c = 0; c < ei::perc::controlCount; ++c) {
        const auto control = static_cast<Control>(c);
        const int want = pat.shape[static_cast<std::size_t>(row)].get(control);
        auto& view = childTitled<juce::Component>(ed, panelTitle(control));
        if (view.getAlpha() != (ei::perc::isHeard(pat.shape[static_cast<std::size_t>(row)], control) ? 1.0f : 0.4f)) return false;
        if (isMenu(control)) {
            if (panelMenu(ed, control).getSelectedId() != want + 1) return false;
            continue;
        }
        auto& knob = panelSlider(ed, control);
        if (juce::roundToInt(knob.getValue()) != want) return false;
        for (auto* child : knob.getChildren())
            if (auto* box = dynamic_cast<juce::Label*>(child); box != nullptr && box->getText() != knob.getTextFromValue(want)) return false;
    }
    for (std::size_t c = 0; c < ei::perc::masterControls.size(); ++c) {
        const int want = pat.master.values[c];
        auto& view = childTitled<juce::Component>(ed, juce::String("Master ") + ei::perc::masterControls[c].name);
        if (view.getAlpha() != (ei::perc::isHeard(pat.master, static_cast<MasterControl>(c)) ? 1.0f : 0.4f)) return false;
        if (auto* button = dynamic_cast<juce::Button*>(&view)) {
            if (button->getToggleState() != (want != 0)) return false;
            continue;
        }
        auto& knob = dynamic_cast<juce::Slider&>(view);
        if (juce::roundToInt(knob.getValue()) != want) return false;
        for (auto* child : knob.getChildren())
            if (auto* box = dynamic_cast<juce::Label*>(child); box != nullptr && box->getText() != knob.getTextFromValue(want)) return false;
    }
    return true;
}

juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> at, juce::Point<float> from, bool dragged, int clicks = 1) {
    static juce::int64 time = 1000;
    const juce::Time now(time += 20);
    const auto buttons = dragged || clicks > 0 ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, buttons, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, dragged};
}

// Drags a knob vertically and leaves the button held down.
void dragBy(juce::Slider& s, float pixelsUp) {
    const auto start = juce::Point<float>(static_cast<float>(s.getWidth()) / 2, 30.0f);
    s.mouseDown(mouseAt(s, start, start, false));
    s.mouseDrag(mouseAt(s, start.translated(0.0f, -pixelsUp), start, true));
}

// Types into a knob's text box and leaves the box open.
void typeInto(juce::Slider& s, const juce::String& text) {
    for (auto* child : s.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child)) {
            box->showEditor();
            check(box->getCurrentTextEditor() != nullptr, "test setup: the text box did not open");
            box->getCurrentTextEditor()->setText(text, false);
            return;
        }
    check(false, "test setup: the knob has no text box");
}

// Every control differs from neutral and from its value on the other rows.
Pattern shapedPattern(int bpm = 120) {
    Pattern p = emptyPattern(bpm);
    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        p.steps[i][static_cast<std::size_t>(r)] = Step::hit;
        p.steps[i][15] = Step::accent;
        const int values[] = {1 + r % 3, 400 + 731 * r, 5 + 9 * r, 8 + 4 * r, 30 + 41 * r, 3 + 7 * r, 60 + 77 * r, -9 + r, 1 + r % 2, 150 + 97 * r, 20 + 6 * r};
        for (int c = 0; c < ei::perc::controlCount; ++c) p.shape[i].set(static_cast<Control>(c), values[c]);
    }
    p.master.values = {1, 55, 1, -27, 65, 35, 260, 4};
    check(ei::perc::isValid(p), "test setup: the shaped pattern is out of range");
    return p;
}

juce::MemoryBlock hostState(const juce::XmlElement& xml) {
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary(xml, block);
    return block;
}

// Loads through host state or through a real file, as Open does.
bool loadBy(PercussionProcessor& p, const juce::XmlElement& xml, bool file) {
    if (!file) {
        const auto state = hostState(xml);
        p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        return true;
    }
    const auto path = juce::File::createTempFile(".perclab");
    check(xml.writeTo(path), "could not write a temporary pattern file");
    const auto read = juce::parseXML(path);
    path.deleteFile();
    return read != nullptr && p.loadStateXml(*read);
}

void shapeSaveAndReopen() {
    std::vector<Pattern> patterns{shapedPattern()};
    for (const bool high : {false, true}) {
        Pattern edge = shapedPattern();
        for (std::size_t c = 0; c < ei::perc::masterControls.size(); ++c)
            edge.master.values[c] = static_cast<std::int16_t>(high ? ei::perc::masterControls[c].high : ei::perc::masterControls[c].low);
        for (auto& s : edge.shape)
            for (int c = 0; c < ei::perc::controlCount; ++c)
                s.set(static_cast<Control>(c), high ? ei::perc::info(static_cast<Control>(c)).high : ei::perc::info(static_cast<Control>(c)).low);
        patterns.push_back(edge);
    }
    for (const auto& pat : patterns)
        for (const bool file : {false, true}) {
            auto p = makeProcessor();
            p->setPattern(pat);
            check(p->getPattern() == pat, "test setup: the pattern was not stored");
            check(p->stateXml()->getStringAttribute("format") == "4", "a saved pattern is not format 4");
            auto q = makeProcessor();
            check(loadBy(*q, *p->stateXml(), file) && q->getPattern() == pat, std::string(file ? "file" : "host state") + " does not restore every shaping control");
            p->setPlaying(true);
            q->setPlaying(true);
            same(run(*q, 100000, 512), run(*p, 100000, 512), "a reopened shaped pattern plays differently");
        }
}

void shapeValidation() {
    auto source = makeProcessor();
    source->setPattern(shapedPattern());
    const auto good = source->stateXml();
    for (const bool file : {false, true}) {
        auto p = makeProcessor();
        check(loadBy(*p, *good, file) && p->getPattern() == shapedPattern(), "a well-formed shaped state is rejected");
    }
    int tried = 0;
    const auto reject = [&](const std::string& what, const std::function<void(juce::XmlElement&)>& change) {
        auto xml = std::make_unique<juce::XmlElement>(*good);
        change(*xml);
        for (const bool file : {false, true}) {
            auto p = makeProcessor();
            p->setTempo(99);
            p->setControl(2, Control::cutoff, 4321);
            const auto before = p->getPattern();
            const bool accepted = loadBy(*p, *xml, file);
            check(!file || !accepted, "file Open accepted " + what);
            check(p->getPattern() == before, "a rejected state changed the kit: " + what);
            ++tried;
        }
    };
    for (int c = 0; c < ei::perc::controlCount; ++c) {
        const auto& about = ei::perc::controls[static_cast<std::size_t>(c)];
        const auto set = [&](const juce::String& text) { return [&about, text](juce::XmlElement& x) { x.getChildElement(5)->setAttribute(about.key, text); }; };
        const std::string key = about.key;
        reject("a row without " + key, [&](juce::XmlElement& x) { x.getChildElement(5)->removeAttribute(about.key); });
        reject(key + " below its range", set(juce::String(about.low - 1)));
        reject(key + " above its range", set(juce::String(about.high + 1)));
        for (const char* text : {"", "x", "+1", "01", "1.0", " 1", "65537"}) reject(key + "=\"" + text + "\"", set(text));
    }
    reject("an extra row attribute", [](juce::XmlElement& x) { x.getChildElement(5)->setAttribute("extra", 1); });
    reject("format 2 with shaping values", [](juce::XmlElement& x) { x.setAttribute("format", 2); });
    reject("format 5", [](juce::XmlElement& x) { x.setAttribute("format", 5); });
    std::cout << "  " << tried << " malformed shaped states rejected without a change\n";
    auto p = makeProcessor();
    const auto before = p->getPattern();
    for (int c = 0; c < ei::perc::controlCount; ++c) {
        const auto control = static_cast<Control>(c);
        p->setControl(3, control, ei::perc::info(control).low - 1);
        p->setControl(3, control, ei::perc::info(control).high + 1);
        p->setControl(-1, control, ei::perc::info(control).low);
        p->setControl(rowCount, control, ei::perc::info(control).low);
    }
    check(p->getPattern() == before, "setControl stored a value out of range");
}

// Patterns from 0.1.0 to 0.1.4 open with neutral voices, also over a kit that was shaped.
void olderPatternsOpenNeutral() {
    for (const bool file : {false, true}) {
        auto p = makeProcessor();
        p->setPattern(shapedPattern());
        check(loadBy(*p, *juce::parseXML(juce::String(voiceIsolationText)), file), "a format 2 pattern does not open");
        check(p->getPattern().master == ei::perc::MasterSettings{}, "a format 2 pattern keeps the master settings of the kit before it");
        for (const auto& s : p->getPattern().shape) check(s == ei::perc::VoiceShape{}, "a format 2 pattern keeps the shaping of the kit before it");
        check(ei::perc::rowToText(p->getPattern().steps[3]) == "x.....x..x.X...x", "a format 2 pattern was read wrongly");
    }
}

// Each control on the panel, moved as the player moves it, is in the very next block, on its row alone.
void voiceControlNextBlock() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    constexpr int hat = 3;
    Pattern start = emptyPattern();
    start.steps[hat][0] = Step::hit;
    start.shape[1].set(Control::drive, 33); // another voice's setting, which must stay
    auto& shape = start.shape[hat];
    shape.set(Control::filter, ei::perc::lowPass);
    shape.set(Control::cutoff, 3000);
    shape.set(Control::resonance, 30);
    shape.set(Control::envelopeAmount, 12);
    shape.set(Control::drive, 30);
    shape.set(Control::decay, 300);
    shape.set(Control::level, -6);
    shape.set(Control::lfoTarget, ei::perc::lfoCutoff);
    shape.set(Control::lfoRate, 1500);
    const auto trial = [&](Control control, const std::string& gesture, const std::function<void(PercussionEditor&)>& move) {
        auto p = makeProcessor(512);
        p->setPattern(start);
        auto ed = openEditor(*p);
        selectVoice(*ed, hat);
        deliverQueuedMessages();
        move(*ed); // nothing is delivered between the gesture and the next block
        const auto pat = p->getPattern();
        p->setPlaying(true);
        const auto heard = run(*p, 4000, 512);
        auto only = start;
        only.shape[hat].set(control, pat.shape[hat].get(control));
        auto direct = makeProcessor(512);
        direct->setPattern(only);
        direct->setPlaying(true);
        auto before = makeProcessor(512);
        before->setPattern(start);
        before->setPlaying(true);
        const bool moved = pat.shape[hat].get(control) != shape.get(control), alone = pat == only;
        const bool inBlock = heard == run(*direct, 4000, 512) && heard != run(*before, 4000, 512);
        deliverQueuedMessages();
        ed->refreshFromProcessor();
        const bool kept = p->getPattern() == only && panelShows(*ed, only, hat);
        trials.add(moved && alone && inBlock && kept, std::string(ei::perc::info(control).name) + " by " + gesture + ": " + std::to_string(shape.get(control)) +
                       " > " + std::to_string(pat.shape[hat].get(control)) + (inBlock ? ", heard in the next block" : ", NOT heard in the next block") +
                       (alone ? "" : "; SOMETHING ELSE CHANGED") + (kept ? "" : "; LOST at the refresh"));
    };
    for (int c = 0; c < ei::perc::controlCount; ++c) {
        const auto control = static_cast<Control>(c);
        if (isMenu(control))
            for (int choice = 0; choice <= ei::perc::info(control).high; ++choice) {
                if (choice != shape.get(control)) trial(control, "menu", [=](PercussionEditor& ed) { panelMenu(ed, control).setSelectedId(choice + 1); });
            }
        else
            for (const float pixels : {40.0f, -40.0f})
                trial(control, pixels > 0 ? "dragging up" : "dragging down", [=](PercussionEditor& ed) { dragBy(panelSlider(ed, control), pixels); });
    }
    trial(Control::cutoff, "wheel", [](PercussionEditor& ed) {
        auto& s = panelSlider(ed, Control::cutoff);
        juce::MouseWheelDetails wheel{};
        wheel.deltaY = 0.3f;
        s.mouseWheelMove(mouseAt(s, {20.0f, 20.0f}, {20.0f, 20.0f}, false, 0), wheel);
    });
    trial(Control::cutoff, "Up key", [](PercussionEditor& ed) { check(panelSlider(ed, Control::cutoff).keyPressed(juce::KeyPress(juce::KeyPress::upKey)), "Up key ignored"); });
    trial(Control::cutoff, "double-click", [](PercussionEditor& ed) {
        auto& s = panelSlider(ed, Control::cutoff);
        s.mouseDoubleClick(mouseAt(s, {20.0f, 20.0f}, {20.0f, 20.0f}, false, 2));
    });
    trial(Control::decay, "typing", [](PercussionEditor& ed) {
        typeInto(panelSlider(ed, Control::decay), "45 ms");
        panelSlider(ed, Control::decay).hideTextBox(false); // what Return does
    });
    trials.finish("panel gestures");
}

// Selecting a voice shows it and changes nothing. A choice or a typed value stays with the voice it was made for.
void voiceSelection() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor(512);
    p->setPattern(shapedPattern());
    auto ed = openEditor(*p);
    check(panelShows(*ed, shapedPattern(), 0), "the panel does not open on the first voice");
    for (const int row : {3, 7, 0, 5, 1, 2, 6, 4}) {
        selectVoice(*ed, row);
        check(panelShows(*ed, shapedPattern(), row), std::string("the panel does not show ") + ei::perc::rowName(row));
        for (int r = 0; r < rowCount; ++r)
            check(childTitled<juce::TextButton>(*ed, juce::String(ei::perc::rowName(r)) + " voice").getToggleState() == (r == row), "the wrong row name is lit");
        deliverQueuedMessages();
        check(p->getPattern() == shapedPattern(), "selecting a voice changed the kit");
    }
    {   // neutral values show their units too
        auto q = makeProcessor(512);
        auto neutral = openEditor(*q);
        check(panelShows(*neutral, q->getPattern(), 0), "the panel does not show a neutral voice");
    }
    auto want = shapedPattern();
    selectVoice(*ed, 0);
    panelMenu(*ed, Control::filter).setSelectedId(ei::perc::highPass + 1); // its notification is still queued
    selectVoice(*ed, 3);
    deliverQueuedMessages();
    ed->refreshFromProcessor();
    want.shape[0].set(Control::filter, ei::perc::highPass);
    check(p->getPattern() == want && panelShows(*ed, want, 3), "a filter choice followed at once by another voice went wrong");

    selectVoice(*ed, 0);
    typeInto(panelSlider(*ed, Control::cutoff), "555 Hz"); // the box is still open
    selectVoice(*ed, 3);
    deliverQueuedMessages();
    ed->refreshFromProcessor();
    want.shape[0].set(Control::cutoff, 555);
    check(p->getPattern().shape[3] == want.shape[3], "a value typed for one voice landed on another");
    check(p->getPattern() == want && panelShows(*ed, want, 3), "a value typed just before selecting another voice was lost");
}

void panelFollowsLoads() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    for (const bool delivered : {true, false})
        for (const int load : {0, 1, 2, 3}) {
            auto p = makeProcessor(512);
            auto before = shapedPattern();
            p->setPattern(before);
            auto ed = openEditor(*p);
            selectVoice(*ed, 2);
            deliverQueuedMessages();
            panelMenu(*ed, Control::lfoTarget).setSelectedId(1);
            dragBy(panelSlider(*ed, Control::resonance), 30.0f);
            check(p->getPattern() != before, "test setup: the panel changed nothing");
            before = p->getPattern();
            if (delivered) deliverQueuedMessages();
            Pattern want = shapedPattern(97);
            std::swap(want.shape[2], want.shape[6]);
            if (load == 0) {
                want = ei::perc::starterPattern();
                childTitled<juce::TextButton>(*ed, "Starter pattern").onClick();
            } else if (load == 1) {
                want = before;
                want.shape[2] = {};
                childTitled<juce::TextButton>(*ed, "Neutral voice").onClick();
            } else {
                auto other = makeProcessor(512);
                other->setPattern(want);
                check(loadBy(*p, *other->stateXml(), load == 2), "test setup: the pattern did not load");
            }
            deliverQueuedMessages();
            ed->refreshFromProcessor();
            const char* names[] = {"Starter button", "Neutral voice button", "Open", "host state"};
            const bool stored = p->getPattern() == want, shown = panelShows(*ed, want, 2);
            trials.add(stored && shown, std::string("panel edits, then ") + names[load] + " " + deliveryName(delivered) + (stored ? "" : ": OVERWRITTEN") + (shown ? "" : ": NOT SHOWN"));
        }
    trials.finish("loads after a panel edit");
}

// Typed values (the ChatGPT reviewer's 0.2.0 finding). JUCE's text box saves typed text from a message it posts
// after Return or loss of focus. A value finished before a reset or load must never overwrite it, also when that
// message is still queued, the new value equals the old one, or the editor has not refreshed yet.

juce::Label& textBox(juce::Slider& s) {
    for (auto* child : s.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child)) return *box;
    throw std::runtime_error("the control has no text box");
}

enum class Ending { returnKey, focusLoss, leftOpen };

void endTyping(juce::Slider& s, Ending ending) {
    auto* typing = textBox(s).getCurrentTextEditor();
    check(typing != nullptr, "test setup: nothing is being typed");
    if (ending == Ending::returnKey) check(typing->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "Return was ignored");
    if (ending == Ending::focusLoss) typing->focusLost(juce::Component::focusChangedByMouseClick);
}

void typedValueThenLoad() {
    juce::ScopedJuceInitialiser_GUI gui;
    struct Field { Control control; const char* text; int value; };
    const Field fields[] = {{Control::cutoff, "4123 Hz", 4123}, {Control::resonance, "19 %", 19}, {Control::envelopeAmount, "-19 st", -19},
                            {Control::envelopeDecay, "25 ms", 25}, {Control::drive, "30 %", 30}, {Control::decay, "220 ms", 220},
                            {Control::level, "-12 dB", -12}, {Control::lfoRate, "8.40 Hz", 840}, {Control::lfoDepth, "90 %", 90}};
    constexpr int tempoField = 9, masterField = 10; // the tempo and a master knob, which take the same path
    const char* const endings[] = {"Return", "loss of focus", "box left open"};
    const char* const loads[] = {"Neutral voice", "Starter", "Open", "host state", "host state before a refresh"};
    Trials trials;
    for (const auto ending : {Ending::returnKey, Ending::focusLoss, Ending::leftOpen})
        for (int load = 0; load < 5; ++load)
            for (const bool sameValue : {true, false})
                for (const bool delivered : {true, false}) {
                    if (ending == Ending::leftOpen && delivered) continue; // nothing to deliver
                    int wrong = 0;
                    std::string first;
                    for (int field = 0; field <= masterField; ++field) {
                        const bool isTempo = field == tempoField, isMaster = field == masterField;
                        const auto& f = fields[field >= tempoField ? 0 : field];
                        const int row = (field + 3) % rowCount;
                        const auto r = static_cast<std::size_t>(row);
                        Pattern loaded = ei::perc::starterPattern(); // what the load leaves behind
                        if (load >= 2) {
                            loaded = shapedPattern(97);
                            loaded.shape[r].set(f.control, ei::perc::info(f.control).neutral);
                        }
                        Pattern start = loaded;
                        start.sound[6] = 2;
                        start.shape[r].set(Control::filter, ei::perc::highPass);
                        const int neutral = ei::perc::info(f.control).neutral;
                        start.shape[r].set(f.control, sameValue ? neutral : neutral == ei::perc::info(f.control).high ? neutral - 1 : neutral + 1);
                        if (!sameValue) start.tempoBpm = loaded.tempoBpm + 7;
                        if (!sameValue) start.master.set(MasterControl::threshold, -11);
                        auto p = makeProcessor(512);
                        p->setPattern(start);
                        auto ed = openEditor(*p);
                        selectVoice(*ed, row);
                        deliverQueuedMessages();
                        auto& control = isTempo ? childTitled<juce::Slider>(*ed, "Tempo") : isMaster ? childTitled<juce::Slider>(*ed, "Master Threshold") : panelSlider(*ed, f.control);
                        typeInto(control, isTempo ? "151" : isMaster ? "-31 dB" : f.text);
                        endTyping(control, ending);
                        if (delivered) deliverQueuedMessages();
                        auto want = loaded;
                        if (load == 0) {
                            want = start;
                            want.shape[r] = {};
                            if (isTempo) want.tempoBpm = 151; // Neutral voice leaves the tempo and master alone, so a typed one stays
                            if (isMaster) want.master.set(MasterControl::threshold, -31);
                            childTitled<juce::TextButton>(*ed, "Neutral voice").onClick();
                        } else if (load == 1) {
                            childTitled<juce::TextButton>(*ed, "Starter pattern").onClick();
                        } else {
                            auto other = makeProcessor(512);
                            other->setPattern(loaded);
                            check(loadBy(*p, *other->stateXml(), load == 2), "test setup: the pattern did not load");
                            if (load != 4) ed->refreshFromProcessor();
                        }
                        if (ending == Ending::leftOpen) // leaving the box later must not bring the old text back
                            if (auto* typing = textBox(control).getCurrentTextEditor()) typing->focusLost(juce::Component::focusChangedByMouseClick);
                        deliverQueuedMessages();
                        ed->refreshFromProcessor();
                        deliverQueuedMessages();
                        const bool stored = p->getPattern() == want;
                        const bool shown = panelShows(*ed, want, row) && juce::roundToInt(childTitled<juce::Slider>(*ed, "Tempo").getValue()) == want.tempoBpm;
                        auto reopened = makeProcessor(512), fresh = makeProcessor(512);
                        check(loadBy(*reopened, *p->stateXml(), field % 2 == 0), "a saved pattern does not open");
                        fresh->setPattern(want);
                        const int note = want.note[r];
                        p->setPlaying(false);
                        const auto wanted = run(*fresh, 3000, 512, {{0, juce::MidiMessage::noteOn(1, note, 1.0f)}});
                        const bool heard = run(*p, 3000, 512, {{0, juce::MidiMessage::noteOn(1, note, 1.0f)}}) == wanted &&
                                           run(*reopened, 3000, 512, {{0, juce::MidiMessage::noteOn(1, note, 1.0f)}}) == wanted;
                        if (!(stored && shown && heard && reopened->getPattern() == want)) {
                            if (wrong++ == 0) first = isTempo ? "Tempo" : isMaster ? "Master Threshold" : ei::perc::info(f.control).name;
                        }
                    }
                    trials.add(wrong == 0, std::string("typed, ") + endings[static_cast<int>(ending)] + (ending == Ending::leftOpen ? "" : delivered ? " delivered" : " still queued") +
                                               ", then " + loads[load] + " with " + (sameValue ? "the value from before" : "another value") + ": " +
                                               std::to_string(wrong) + " of 11 boxes overwrite it" + (wrong > 0 ? ", first " + first : ""));
                }
    trials.finish("orders of typing and loading");
}

// Typing still works: Return, leaving the box and clicking elsewhere keep the value, on the selected voice only and in the very next
// block; Escape drops it, also when the box is left straight afterwards.
void typedValueReachesItsVoice() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    for (const int ending : {0, 1, 2, 3}) {
        auto p = makeProcessor(512);
        p->setPattern(shapedPattern());
        auto ed = openEditor(*p);
        selectVoice(*ed, 3);
        deliverQueuedMessages();
        auto& knob = panelSlider(*ed, Control::cutoff);
        typeInto(knob, "777 Hz");
        auto want = shapedPattern();
        if (ending != 2) {
            if (ending == 3) static_cast<juce::Component&>(textBox(knob)).inputAttemptWhenModal(); // what JUCE calls for a click outside the box
            else endTyping(knob, ending == 0 ? Ending::returnKey : Ending::focusLoss);
            want.shape[3].set(Control::cutoff, 777);
        } else {
            check(textBox(knob).getCurrentTextEditor()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)), "Escape was ignored");
            if (auto* typing = textBox(knob).getCurrentTextEditor()) typing->focusLost(juce::Component::focusChangedByMouseClick);
        }
        const bool atOnce = p->getPattern() == want;
        deliverQueuedMessages();
        ed->refreshFromProcessor();
        const char* names[] = {"Return", "loss of focus", "Escape", "a click elsewhere"};
        trials.add(atOnce && p->getPattern() == want && panelShows(*ed, want, 3), std::string(names[ending]) + (atOnce ? ": done at once" : ": NOT done before the next block"));
    }
    trials.finish("ways to end typing");
}

// The same endings as Windows delivers them, through a real window (off screen): the box is deleted inside its own
// key or focus event, so this also shows that JUCE survives that. Runs in Debug too, whose heap checks would stop it.
void typedValueInWindow() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    for (int ending = 0; ending < 5; ++ending) {
        auto p = makeProcessor(512);
        p->setPattern(shapedPattern());
        auto ed = openEditor(*p);
        ed->showPanel(false);
        ed->setTopLeftPosition(-4000, -4000);
        ed->addToDesktop(0);
        ed->setVisible(true);
        auto* window = ed->getPeer();
        check(window != nullptr, "test setup: no window");
        selectVoice(*ed, 3);
        auto& knob = panelSlider(*ed, Control::cutoff);
        auto want = shapedPattern();
        typeInto(knob, "777 Hz");
        textBox(knob).getCurrentTextEditor()->grabKeyboardFocus();
        check(textBox(knob).getCurrentTextEditor()->hasKeyboardFocus(false), "test setup: the box has no keyboard focus");
        const char* names[] = {"Return", "Escape", "another window", "another control", "a second box"};
        if (ending == 0) check(window->handleKeyPress(juce::KeyPress(juce::KeyPress::returnKey, {}, '\r')), "Return was ignored");
        if (ending == 1) check(window->handleKeyPress(juce::KeyPress(juce::KeyPress::escapeKey, {}, 27)), "Escape was ignored");
        if (ending == 2) window->handleFocusLoss();
        if (ending == 3) ed->grabKeyboardFocus();
        if (ending == 4) typeInto(panelSlider(*ed, Control::decay), "220 ms"), textBox(panelSlider(*ed, Control::decay)).getCurrentTextEditor()->grabKeyboardFocus();
        if (ending != 1) want.shape[3].set(Control::cutoff, 777);
        const bool atOnce = p->getPattern() == want && textBox(knob).getCurrentTextEditor() == nullptr;
        if (ending == 4) {
            check(window->handleKeyPress(juce::KeyPress(juce::KeyPress::returnKey, {}, '\r')), "Return was ignored");
            want.shape[3].set(Control::decay, 220);
        }
        deliverQueuedMessages();
        ed->refreshFromProcessor();
        trials.add(atOnce && p->getPattern() == want && panelShows(*ed, want, 3), std::string("in a window, ended by ") + names[ending] + (atOnce ? ": done at once" : ": NOT done at once"));
    }
    trials.finish("ways to end typing in a window");
}

// A button pressed with the Return key is queued by JUCE too. A press made before a host load must not undo it.
void pressedButtonThenLoad() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    for (const char* name : {"Starter pattern", "Neutral voice", "+"}) {
        auto p = makeProcessor(512);
        p->setPattern(shapedPattern());
        auto ed = openEditor(*p);
        selectVoice(*ed, 2);
        deliverQueuedMessages();
        auto& parent = juce::String(name) == "+" ? static_cast<juce::Component&>(childTitled<juce::Slider>(*ed, "Tempo")) : *ed;
        check(static_cast<juce::Component&>(childTitled<juce::TextButton>(parent, name)).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "Return was ignored");
        const bool atOnce = p->getPattern() != shapedPattern();
        auto loaded = shapedPattern(97);
        std::swap(loaded.shape[2], loaded.shape[6]);
        auto other = makeProcessor(512);
        other->setPattern(loaded);
        check(loadBy(*p, *other->stateXml(), false), "test setup: the pattern did not load");
        deliverQueuedMessages();
        ed->refreshFromProcessor();
        const bool kept = p->getPattern() == loaded;
        trials.add(atOnce && kept, std::string("Return on ") + name + (atOnce ? "" : ": NOT done before the next block") + ", then a host load: the load " + (kept ? "wins" : "is OVERWRITTEN"));
    }
    trials.finish("pressed buttons");
}

// PROJECT MANAGER's renders of the accepted 0.1.4 (tests/reference-0.1.4). Neutral voices play exactly the same,
// and with the hat muted the other seven still do whatever the hat's shape is.
std::vector<float> reference(const char* name) {
    juce::WavAudioFormat format;
    const juce::File file(juce::String(PL_TEST_DATA) + "/reference-0.1.4/" + name);
    auto stream = file.createInputStream();
    check(stream != nullptr, std::string("missing reference ") + name);
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    check(reader != nullptr && reader->numChannels == 2 && reader->lengthInSamples == 90000, std::string("unexpected reference ") + name);
    juce::AudioBuffer<float> audio(2, 90000);
    check(reader->read(&audio, 0, 90000, 0, true, true), std::string("unreadable reference ") + name);
    check(std::equal(audio.getReadPointer(0), audio.getReadPointer(0) + 90000, audio.getReadPointer(1)), "the reference is not the same left and right");
    return {audio.getReadPointer(0), audio.getReadPointer(0) + 90000};
}

void matchesReference() {
    auto p = makeProcessor(512);
    check(p->loadStateXml(*juce::parseXML(juce::String(voiceIsolationText))), "the voice-isolation pattern does not open");
    const Pattern kit = p->getPattern();
    const auto bar = [](const Pattern& pat) {
        auto q = makeProcessor(512);
        q->setPattern(pat);
        q->setPlaying(true);
        return run(*q, 90000, 512);
    };
    auto hat = kit, others = kit;
    for (std::size_t r = 0; r < rowCount; ++r) (r == 3 ? others : hat).steps[r] = {};
    same(bar(kit), reference("Full kit.wav"), "the neutral kit differs from 0.1.4");
    same(bar(hat), reference("Closed hat.wav"), "the neutral closed hat differs from 0.1.4");
    const auto seven = reference("Other seven.wav");
    same(bar(others), seven, "the other seven voices differ from 0.1.4");
    for (const auto& shape : shapedPattern().shape) {
        others.shape[3] = shape;
        same(bar(others), seven, "a shaped but muted closed hat changes the other seven voices");
    }
}

// PROJECT MANAGER's playing test: shape only the closed hat, through the panel, on the voice-isolation
// pattern. The other seven rows must match a render with the hat muted, and a reopened save must play the same.
void isolationThroughPanel() {
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr int hat = 3;
    constexpr std::size_t length = 90000; // one bar at 128 BPM, 48 kHz
    auto p = makeProcessor(512);
    check(p->loadStateXml(*juce::parseXML(juce::String(voiceIsolationText))), "the voice-isolation pattern does not open");
    const Pattern opened = p->getPattern();
    const auto bar = [&](const Pattern& pat) {
        auto q = makeProcessor(512);
        q->setPattern(pat);
        q->setPlaying(true);
        return run(*q, length, 512);
    };
    auto muted = opened;
    muted.steps[hat] = {};
    const auto others = bar(muted);
    auto last = bar(opened);
    auto ed = openEditor(*p);
    selectVoice(*ed, hat);
    struct Move { std::string name; Control control; std::function<void()> make; };
    const std::vector<Move> moves{
        {"low-pass cutoff", Control::filter, [&] { panelMenu(*ed, Control::filter).setSelectedId(ei::perc::lowPass + 1); dragBy(panelSlider(*ed, Control::cutoff), 40.0f); }},
        {"band-pass cutoff", Control::filter, [&] { panelMenu(*ed, Control::filter).setSelectedId(ei::perc::bandPass + 1); dragBy(panelSlider(*ed, Control::cutoff), 10.0f); }},
        {"high-pass cutoff", Control::filter, [&] { panelMenu(*ed, Control::filter).setSelectedId(ei::perc::highPass + 1); dragBy(panelSlider(*ed, Control::cutoff), 10.0f); }},
        {"filter envelope", Control::envelopeAmount, [&] { dragBy(panelSlider(*ed, Control::envelopeAmount), -50.0f); }},
        {"amp decay", Control::decay, [&] { dragBy(panelSlider(*ed, Control::decay), -150.0f); }},
        {"overdrive", Control::drive, [&] { dragBy(panelSlider(*ed, Control::drive), 100.0f); }},
        {"LFO on cutoff", Control::lfoTarget, [&] { panelMenu(*ed, Control::lfoTarget).setSelectedId(ei::perc::lfoCutoff + 1); }},
        {"LFO on pitch", Control::lfoTarget, [&] { panelMenu(*ed, Control::lfoTarget).setSelectedId(ei::perc::lfoPitch + 1); }}};
    for (const auto& [name, control, make] : moves) {
        make();
        const auto pat = p->getPattern();
        auto hatOnly = opened;
        hatOnly.shape[hat] = pat.shape[hat];
        check(pat == hatOnly, name + " changed more than the closed hat's shape");
        auto solo = opened;
        for (int r = 0; r < rowCount; ++r)
            if (r != hat) solo.steps[static_cast<std::size_t>(r)] = {};
        solo.shape[hat] = pat.shape[hat];
        const auto mix = bar(pat), alone = bar(solo);
        auto without = pat; // the same kit with only this stage back at neutral
        without.shape[hat].set(control, ei::perc::info(control).neutral);
        check(mix != last && mix != bar(without), name + " is not heard");
        double worst = 0.0;
        for (std::size_t i = 0; i < length; ++i) worst = std::max(worst, std::abs(static_cast<double>(mix[i]) - alone[i] - others[i]));
        std::cout << "  " << name << ": the other seven rows differ by at most " << worst << '\n';
        check(worst < 2.0e-7, name + " on the closed hat changes the other rows");
        for (const bool file : {false, true}) {
            auto reopened = makeProcessor(512);
            check(loadBy(*reopened, *p->stateXml(), file) && reopened->getPattern() == pat, name + " is lost when saved and reopened");
            reopened->setPlaying(true);
            same(run(*reopened, length, 512), mix, name + ": the reopened pattern plays differently");
        }
        last = mix;
    }
}

// Every stage running on every voice, with notes and edits arriving, uses no heap on the audio thread.
void shapedPlaybackNoAllocation() {
    auto p = makeProcessor(512);
    auto busy = shapedPattern(180);
    for (auto& row : busy.steps) row.fill(Step::hit);
    p->setPattern(busy);
    p->setPlaying(true);
    juce::AudioBuffer<float> audio(2, 512);
    float loudest = 0.0f;
    for (int block = 0; block < 600; ++block) {
        for (int c = 0; c < ei::perc::controlCount; ++c) {
            const auto& about = ei::perc::controls[static_cast<std::size_t>(c)];
            p->setControl(block % rowCount, static_cast<Control>(c), about.low + (block * 37 + c * 11) % (about.high - about.low + 1));
        }
        for (int c = 0; c < ei::perc::masterControlCount; ++c) {
            const auto& about = ei::perc::masterControls[static_cast<std::size_t>(c)];
            p->setMaster(static_cast<MasterControl>(c), about.low + (block * 13 + c * 5) % (about.high - about.low + 1));
        }
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 36 + block % 12, 0.8f), block % 512);
        audio.clear();
        processChecked(*p, audio, midi);
        for (int i = 0; i < 512; ++i) check(std::isfinite(audio.getSample(0, i)), "shaped playback is not finite");
        loudest = std::max(loudest, audio.getMagnitude(0, 0, 512));
    }
    check(loudest > 0.05f, "test setup: nothing sounded");
    std::cout << "  600 blocks without a heap, lock, wait, file or message call\n";
}

// A host may load state from another thread while the editor refreshes its menus. A refresh must never
// write a value it read earlier back over a newer load.
void refreshKeepsHostLoads() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor(512);
    auto ed = openEditor(*p);
    std::array<Pattern, 3> pats{};
    for (std::size_t k = 0; k < pats.size(); ++k) {
        pats[k] = menuTestPattern();
        for (int r = 0; r < rowCount; ++r) {
            pats[k].sound[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>((r + static_cast<int>(k)) % ei::perc::soundCount);
            pats[k].note[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>(40 + r + 10 * static_cast<int>(k));
            pats[k].shape[static_cast<std::size_t>(r)] = shapedPattern().shape[static_cast<std::size_t>((r + static_cast<int>(k)) % rowCount)];
        }
    }
    std::atomic<int> start{-1}, finished{-1};
    std::atomic<bool> quit{false};
    std::thread host([&] {
        for (int attempt = 0; !quit.load(); ++attempt) {
            while (start.load() < attempt && !quit.load()) std::this_thread::yield();
            if (quit.load()) break;
            for (int k = 0; k < 3; ++k) p->setPattern(pats[static_cast<std::size_t>((attempt + k) % 3)]);
            finished.store(attempt);
        }
    });
    int attempt = 0;
    std::string failure;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (; attempt < 5000 && std::chrono::steady_clock::now() < until && failure.empty(); ++attempt) {
        start.store(attempt);
        while (finished.load() < attempt) ed->refreshFromProcessor();
        const auto last = pats[static_cast<std::size_t>((attempt + 2) % 3)];
        if (!(p->getPattern() == last)) failure = "attempt " + std::to_string(attempt) + ": a refresh wrote an older value over the host's load";
        ed->refreshFromProcessor();
        if (failure.empty() && !(shows(*ed, last) && panelShows(*ed, last, 0))) failure = "attempt " + std::to_string(attempt) + ": the menus do not show the host's load";
    }
    quit.store(true);
    host.join();
    std::cout << "  " << attempt << " host loads made while the editor refreshed\n";
    check(failure.empty(), failure);
}

// The same rule in a fixed order: a host load lands in the middle of a refresh, after the refresh has read the
// older pattern and before it sets the menus and knobs. Nothing older may be written over it. (The stress test
// above depends on timing, and missed mutation MC3 once the panel had made a refresh longer.)
void refreshWritesNothing() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor(512);
    auto ed = openEditor(*p);
    Pattern older = shapedPattern(101), newer = shapedPattern(102);
    newer.master.values = {0, 12, 1, -9, 30, 700, 90, 11};
    for (std::size_t r = 0; r < rowCount; ++r) {
        older.sound[r] = static_cast<std::uint8_t>((r + 1) % ei::perc::soundCount);
        newer.sound[r] = static_cast<std::uint8_t>((r + 2) % ei::perc::soundCount);
        older.note[r] = static_cast<std::uint8_t>(60 + r);
        newer.note[r] = static_cast<std::uint8_t>(80 + r);
        newer.shape[r] = shapedPattern().shape[(r + 1) % rowCount];
    }
    int loads = 0;
    auto& tempo = childTitled<juce::Slider>(*ed, "Tempo"); // the first control a refresh sets
    tempo.textFromValueFunction = [&](double v) {
        if (juce::roundToInt(v) == older.tempoBpm && loads++ == 0) p->setPattern(newer);
        return juce::String(juce::roundToInt(v));
    };
    p->setPattern(older);
    ed->refreshFromProcessor();
    check(loads > 0, "test setup: no load happened during the refresh");
    check(p->getPattern() == newer, "a refresh wrote an older value over a load made while it ran");
    deliverQueuedMessages();
    ed->refreshFromProcessor();
    check(p->getPattern() == newer && shows(*ed, newer) && panelShows(*ed, newer, 0), "the editor does not show the newer load");
}

// ---- Master effects and the Full kit delivery ----

juce::AudioBuffer<float> referenceAudio(const juce::String& path) {
    juce::WavAudioFormat format;
    auto stream = juce::File(juce::String(PL_TEST_DATA) + "/" + path).createInputStream();
    check(stream != nullptr, "missing reference " + path.toStdString());
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    check(reader != nullptr && reader->numChannels == 2 && reader->sampleRate == 48000.0, "unexpected reference " + path.toStdString());
    juce::AudioBuffer<float> audio(2, static_cast<int>(reader->lengthInSamples));
    check(reader->read(&audio, 0, audio.getNumSamples(), 0, true, true), "unreadable reference " + path.toStdString());
    return audio;
}
std::vector<float> leftOf(const juce::AudioBuffer<float>& a) { return {a.getReadPointer(0), a.getReadPointer(0) + a.getNumSamples()}; }

std::unique_ptr<juce::XmlElement> patternFile(const juce::String& path) {
    auto xml = juce::parseXML(juce::File(juce::String(PL_TEST_DATA) + "/" + path));
    check(xml != nullptr, "missing pattern " + path.toStdString());
    return xml;
}

double levelDb(const std::vector<float>& x) {
    double sum = 0.0;
    for (float v : x) sum += static_cast<double>(v) * v;
    return 10.0 * std::log10(std::max(sum / static_cast<double>(std::max<std::size_t>(x.size(), 1)), 1.0e-20));
}
double peakDb(const std::vector<float>& x) {
    double p = 1.0e-10;
    for (float v : x) p = std::max(p, std::abs(static_cast<double>(v)));
    return 20.0 * std::log10(p);
}

// PROJECT MANAGER's playing test: Full kit 150, four bars, through the panel's buttons. Bypass is the 0.1.4
// reference sample for sample, also after both effects have been on; each effect changes the kit on its own.
void fullKitMaster() {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto dry = leftOf(referenceAudio("reference-0.1.4/Full kit 150.wav"));
    auto p = makeProcessor(512);
    check(p->loadStateXml(*patternFile("reference-0.1.4/Full kit 150.perclab")), "Full kit 150 does not open");
    check(p->getPattern().master == ei::perc::MasterSettings{}, "Full kit 150 does not open bypassed");
    const auto kit = p->getPattern();
    auto ed = openEditor(*p);
    const auto press = [&](const char* name) { childTitled<juce::Button>(*ed, name).onClick(); };
    const auto fourBars = [&] {
        p->setPlaying(false);
        run(*p, 48000, 512); // long enough for a switched effect to settle
        p->setPlaying(true);
        return run(*p, dry.size(), 512);
    };
    const auto tell = [](const char* what, const std::vector<float>& x) {
        std::cout << "  " << what << ": RMS " << levelDb(x) << " dB, peak " << peakDb(x) << " dB\n";
    };
    same(fourBars(), dry, "bypassed, the kit is not the 0.1.4 reference");
    press("Master Distortion");
    const auto distorted = fourBars();
    press("Master Compressor");
    const auto both = fourBars();
    press("Master Distortion");
    const auto compressed = fourBars();
    check(p->gainReductionDb() > 0.0f, "no gain reduction is shown while the compressor works");
    press("Master Compressor");
    const auto again = fourBars();
    tell("bypass", dry);
    tell("distortion", distorted);
    tell("compressor", compressed);
    tell("both", both);
    same(again, dry, "bypassed again, the kit is not the 0.1.4 reference");
    check(p->getPattern() == kit, "switching the effects off again leaves something changed");
    // Step 1 is the kick alone, step 13 the accented kick, snare and clap together.
    const auto step = [](const std::vector<float>& x, int s) { return levelDb({x.begin() + 4800 * (s - 1), x.begin() + 4800 * s}); };
    for (const auto* x : {&dry, &distorted, &compressed, &both}) std::cout << "  step 1 " << step(*x, 1) << " dB, step 13 " << step(*x, 13) << " dB\n";
    const auto crest = [](const std::vector<float>& x) { return peakDb(x) - levelDb(x); };
    check(crest(dry) - crest(distorted) > 3.0, "the distortion does not thicken the kit");
    const auto turnedDown = [&](int s) { return step(dry, s) - step(compressed, s) + ei::perc::info(MasterControl::makeup).neutral; };
    check(turnedDown(13) > 2.0 && turnedDown(13) - turnedDown(1) > 0.5, "the compressor does not turn down the stacked step most");
    check(both != distorted && both != compressed && distorted != compressed, "two of the settings sound the same");
    for (const auto* x : {&distorted, &compressed, &both}) check(peakDb(*x) < -0.5, "an effect reaches the safety limit");
}

// 0.2.1's own file opens with its shaped hat, both effects bypassed, and plays what 0.2.1 played.
void opens021Pattern() {
    const auto xml = patternFile("reference-0.2.1/Full kit 150 - Filtered hat.perclab");
    const auto played = leftOf(referenceAudio("reference-0.2.1/Full kit 150 - Filtered hat.wav"));
    for (const bool file : {false, true}) {
        auto p = makeProcessor(512);
        p->setPattern(shapedPattern());
        check(p->getPattern().master != ei::perc::MasterSettings{}, "test setup: the kit before it has no master settings");
        check(loadBy(*p, *xml, file) && p->getPattern().tempoBpm == 150, "a 0.2.1 pattern does not open");
        check(p->getPattern().master == ei::perc::MasterSettings{}, "a 0.2.1 pattern keeps the master settings of the kit before it");
        check(p->getPattern().shape[3].get(Control::cutoff) == 3300 && p->getPattern().shape[3].get(Control::lfoRate) == 1250, "a 0.2.1 pattern loses its shaping");
        auto q = makeProcessor(512); // a new instrument, so nothing has to settle
        check(loadBy(*q, *xml, file), "a 0.2.1 pattern does not open");
        q->setPlaying(true);
        same(run(*q, played.size(), 512), played, "a 0.2.1 pattern plays differently");
    }
}

void masterValidation() {
    auto source = makeProcessor();
    source->setPattern(shapedPattern());
    const auto good = source->stateXml();
    int tried = 0;
    const auto reject = [&](const std::string& what, const std::function<void(juce::XmlElement&)>& change) {
        auto xml = std::make_unique<juce::XmlElement>(*good);
        change(*xml);
        for (const bool file : {false, true}) {
            auto p = makeProcessor();
            p->setMaster(MasterControl::threshold, -33);
            const auto before = p->getPattern();
            const bool accepted = loadBy(*p, *xml, file);
            check((!file || !accepted) && p->getPattern() == before, "accepted or half loaded: " + what);
            ++tried;
        }
    };
    for (const auto& about : ei::perc::masterControls) {
        const std::string key = about.key;
        reject("no " + key, [&](juce::XmlElement& x) { x.removeAttribute(about.key); });
        for (const juce::String& text : {juce::String(about.low - 1), juce::String(about.high + 1), juce::String(), juce::String("x"), juce::String("+1"), juce::String("01"), juce::String("1.0")})
            reject(key + "=\"" + text.toStdString() + "\"", [&](juce::XmlElement& x) { x.setAttribute(about.key, text); });
    }
    reject("an extra attribute", [](juce::XmlElement& x) { x.setAttribute("extra", 1); });
    for (int format : {2, 3, 5}) reject("format " + std::to_string(format) + " with master settings", [=](juce::XmlElement& x) { x.setAttribute("format", format); });
    reject("format 4 with a row without shaping", [](juce::XmlElement& x) { x.getChildElement(2)->removeAttribute("cutoff"); });
    std::cout << "  " << tried << " malformed master states rejected without a change\n";
    auto p = makeProcessor();
    const auto before = p->getPattern();
    for (int c = 0; c < ei::perc::masterControlCount; ++c) {
        const auto control = static_cast<MasterControl>(c);
        p->setMaster(control, ei::perc::info(control).low - 1);
        p->setMaster(control, ei::perc::info(control).high + 1);
    }
    auto bad = before;
    bad.master.values[3] = 1;
    p->setPattern(bad);
    check(p->getPattern() == before, "a master value out of range was stored");
}

// Each master control, moved as the player moves it, is in the very next block and changes nothing else.
void masterControlNextBlock() {
    juce::ScopedJuceInitialiser_GUI gui;
    Trials trials;
    Pattern start = shapedPattern();
    for (auto& row : start.steps) row[0] = Step::accent;
    for (int c = 0; c < ei::perc::masterControlCount; ++c)
        for (const int way : {0, 1, 2}) {
            const auto control = static_cast<MasterControl>(c);
            const auto& about = ei::perc::info(control);
            const bool isSwitch = about.high == 1;
            if (isSwitch && way == 2) continue;
            auto from = start;
            if (isSwitch) from.master.set(control, way);
            auto p = makeProcessor(512);
            p->setPattern(from);
            auto ed = openEditor(*p);
            const juce::String name = juce::String("Master ") + about.name;
            if (isSwitch) {
                auto& button = childTitled<juce::Button>(*ed, name);
                if (way == 0) button.onClick();
                else check(static_cast<juce::Component&>(button).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "Return was ignored");
            } else {
                auto& knob = childTitled<juce::Slider>(*ed, name);
                if (way < 2) dragBy(knob, way == 0 ? 40.0f : -40.0f);
                else {
                    typeInto(knob, juce::String(about.high / about.perUnit) + about.unit);
                    endTyping(knob, Ending::returnKey);
                }
            }
            auto only = from;
            only.master.set(control, p->getPattern().master.get(control));
            const bool moved = only != from && (way != 2 || only.master.get(control) == about.high), alone = p->getPattern() == only;
            const auto heardFrom = [](const Pattern& pat) {
                auto q = makeProcessor(512);
                q->setPattern(pat);
                q->setPlaying(true);
                return run(*q, 9000, 512);
            };
            p->setPlaying(true);
            const auto heard = run(*p, 9000, 512);
            const bool inBlock = heard == heardFrom(only) && heard != heardFrom(from);
            deliverQueuedMessages();
            ed->refreshFromProcessor();
            const bool kept = p->getPattern() == only && panelShows(*ed, only, 0);
            trials.add(moved && alone && inBlock && kept, name.toStdString() + (isSwitch ? (way == 0 ? " clicked" : " by Return") : way == 0 ? " dragged up" : way == 1 ? " dragged down" : " typed") + ": " +
                           std::to_string(from.master.get(control)) + " > " + std::to_string(only.master.get(control)) + (inBlock ? "" : ", NOT heard in the next block") +
                           (alone ? "" : "; SOMETHING ELSE CHANGED") + (kept ? "" : "; LOST at the refresh"));
        }
    trials.finish("master gestures");
}

// ---- The plug-in follows its host ----

struct Host final : juce::AudioPlayHead {
    bool there = true, playing = false, hasPpq = true, hasBpm = true, hasSample = true;
    double ppq = 0.0, bpm = 120.0;
    std::optional<double> bar;
    int beats = 4;
    juce::int64 sample = 1000;
    juce::Optional<PositionInfo> getPosition() const override {
        if (!there) return {};
        PositionInfo info;
        info.setIsPlaying(playing);
        if (hasPpq) info.setPpqPosition(ppq);
        if (hasBpm) info.setBpm(bpm);
        if (hasSample) info.setTimeInSamples(sample);
        if (bar) info.setPpqPositionOfLastBarStart(*bar);
        info.setTimeSignature(TimeSignature{beats, 4});
        return info;
    }
};

std::unique_ptr<PercussionProcessor> makePlugin(Host& host, int maxBlock = 4096) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_VST3); // as JUCE's VST3 wrapper does
    auto p = makeProcessor(maxBlock);
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    p->setPlayHead(&host);
    return p;
}

// As run(), while the host moves its position on after every block it plays.
std::vector<float> runHost(PercussionProcessor& p, Host& host, std::size_t total, int block, const std::vector<Event>& events = {}) {
    std::vector<float> out;
    for (std::size_t at = 0; at < total;) {
        const auto n = std::min<std::size_t>(static_cast<std::size_t>(block), total - at);
        std::vector<Event> now;
        for (const auto& e : events)
            if (e.first >= at && e.first < at + n) now.push_back({e.first - at, e.second});
        const auto part = run(p, n, block, now);
        out.insert(out.end(), part.begin(), part.end());
        if (host.playing) {
            host.ppq += static_cast<double>(n) * host.bpm / (60.0 * 48000.0);
            host.sample += static_cast<juce::int64>(n);
        }
        at += n;
    }
    return out;
}

// Hits from quarter 'ppq' on, when sixteenth 0 of the pattern is at quarter 0: the first sample at or after each.
std::vector<Hit> hitsFromQuarter(const Pattern& p, double ppq, double bpm, std::size_t total) {
    std::vector<Hit> hits;
    for (auto k = static_cast<long long>(std::ceil(std::max(ppq, 0.0) * 4.0 - 1.0e-9));; ++k) {
        const auto at = static_cast<std::size_t>(std::max(0.0, std::ceil((static_cast<double>(k) * 0.25 - ppq) * 60.0 * 48000.0 / bpm - 1.0e-4)));
        if (at >= total) return hits;
        for (int r = 0; r < rowCount; ++r) {
            const Step s = p.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(k % stepCount)];
            if (s != Step::rest) hits.push_back({at, r, p.sound[static_cast<std::size_t>(r)], s == Step::accent ? DrumMachine::accentGain : DrumMachine::hitGain});
        }
    }
}

void hostTransport() {
    const Pattern kit = ei::perc::starterPattern(); // 128 BPM, which a host with a tempo overrules
    constexpr std::size_t total = 100000;
    const auto plays = [&](const std::string& what, const std::function<void(Host&)>& set, double ppq, double bpm) {
        for (int block : {64, 512, 4096}) {
            Host host;
            host.playing = true;
            set(host);
            auto p = makePlugin(host);
            same(runHost(*p, host, total, block), expected(p->machine(), hitsFromQuarter(kit, ppq, bpm, total), total), what + ", block " + std::to_string(block));
            check(p->displayedStep() >= 0 && p->hostTempo() == static_cast<float>(bpm), what + ": the step or tempo is not shown");
        }
    };
    static constexpr double nan = std::numeric_limits<double>::quiet_NaN(), infinite = std::numeric_limits<double>::infinity();
    plays("host at 150 BPM", [](Host& h) { h.bpm = 150.0; }, 0.0, 150.0);
    plays("host at 97.3 BPM from quarter 2.5", [](Host& h) { h.bpm = 97.3; h.ppq = 2.5; }, 2.5, 97.3);
    plays("a bar that starts at quarter 5", [](Host& h) { h.ppq = 6.0; h.bar = 5.0; }, 1.0, 120.0);
    plays("a 3/4 bar is no anchor", [](Host& h) { h.ppq = 4.0; h.bar = 3.0; h.beats = 3; }, 4.0, 120.0);
    plays("no position", [](Host& h) { h.hasPpq = false; h.ppq = 3.0; }, 0.0, 120.0);
    plays("no position or sample count", [](Host& h) { h.hasPpq = h.hasSample = false; }, 0.0, 120.0);
    plays("a position that is no number", [](Host& h) { h.ppq = nan; }, 0.0, 120.0);
    plays("a bar start that is no number", [](Host& h) { h.bar = infinite; }, 0.0, 120.0);
    plays("no position and no tempo", [](Host& h) { h.hasPpq = h.hasBpm = false; }, 0.0, 128.0);
    for (double bad : {0.0, -5.0, 1.0e9, nan})
        plays("an unusable tempo", [bad](Host& h) { h.hasPpq = false; h.bpm = bad; }, 0.0, 128.0);

    // Not playing, the plug-in's own Play does nothing; MIDI notes still sound.
    Host host;
    auto p = makePlugin(host);
    p->setPlaying(true);
    check(silentFrom(runHost(*p, host, 30000, 512), 0) && p->displayedStep() == -1 && p->hostTempo() == 0.0f, "the plug-in plays although its host does not");
    const std::vector<Event> note{{100, juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(127))}};
    same(runHost(*p, host, 20000, 512, note), expected(p->machine(), {{100, 0, 0, 1.0f}}, 20000), "a MIDI note while the host stands still");

    // Play, stop, go on from elsewhere, loop back, change tempo. Every stop and jump fades what sounded in 2 ms.
    const std::size_t fade = p->machine().releaseSamples();
    const auto onlyNew = [&](std::size_t length, const std::string& what) {
        const double from = host.ppq;
        const auto out = runHost(*p, host, length, 512), want = expected(p->machine(), hitsFromQuarter(kit, from, host.bpm, length), length);
        check(std::equal(out.begin() + static_cast<std::ptrdiff_t>(fade) + 1, out.end(), want.begin() + static_cast<std::ptrdiff_t>(fade) + 1), what + ": not exactly the new place");
    };
    runHost(*p, host, 48000, 512);
    host.playing = true;
    onlyNew(45000, "play");
    host.playing = false;
    const auto stopped = runHost(*p, host, 9000, 512);
    check(stopped[0] != 0.0f && silentFrom(stopped, fade) && p->displayedStep() == -1, "the host's stop does not fade to silence");
    host.playing = true;
    host.ppq = 17.25;
    onlyNew(40000, "play from quarter 17.25");
    host.ppq = 16.0;
    onlyNew(40000, "loop back to quarter 16");
    host.there = false;
    check(silentFrom(runHost(*p, host, 9000, 512), fade), "the plug-in plays on without a host position");
    host.there = true;
    host.ppq = 0.0;
    onlyNew(20000, "the position is back");

    // Edits while the host plays are heard on the next pass, and MIDI notes inside a block keep the time. Without a
    // position the steps count from the host's start, and a new start begins at step 1 again.
    for (const int given : {2, 1, 0}) {
        Host other;
        other.playing = true;
        other.hasPpq = given == 2;
        other.hasSample = given >= 1;
        auto q = makePlugin(other);
        q->setPattern(emptyPattern());
        runHost(*q, other, 32768, 512);
        q->setStep(4, 2, Step::hit);
        q->setStep(4, 9, Step::accent);
        auto hits = hitsFromQuarter(q->getPattern(), other.ppq, 120.0, 120000);
        check(hits.size() == 3, "test setup: unexpected steps between the notes");
        std::vector<Event> events;
        for (std::size_t at : {std::size_t{10}, std::size_t{700}, std::size_t{701}, std::size_t{30000}, std::size_t{90123}}) {
            events.push_back({at, juce::MidiMessage::noteOn(1, 56, static_cast<juce::uint8>(127))});
            hits.push_back({at, 7, 7, 1.0f});
        }
        const char* names[] = {"no position", "a sample count", "a position"};
        same(runHost(*q, other, 120000, 512, events), expected(q->machine(), hits, 120000), std::string("edits and MIDI notes with ") + names[given]);
        if (given == 2) continue;
        other.playing = false;
        runHost(*q, other, 48000, 512);
        other.playing = true;
        same(runHost(*q, other, 60000, 512), expected(q->machine(), hitsFromQuarter(q->getPattern(), 0.0, 120.0, 60000), 60000), std::string("a new start with ") + names[given]);
    }

    // The standalone has its own transport and leaves the play head of its window alone.
    Host unused;
    unused.playing = true;
    auto alone = makeProcessor();
    alone->setPlayHead(&unused);
    check(silentFrom(run(*alone, 20000, 512), 0), "the standalone follows a play head");
}

struct HostEar final : juce::AudioProcessorListener {
    int dirty = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged) ++dirty; }
};

void hostEditor() {
    juce::ScopedJuceInitialiser_GUI gui;
    Host host;
    auto p = makePlugin(host, 512);
    auto ed = openEditor(*p);
    const auto visible = [](PercussionEditor& e, const char* title) {
        for (auto* child : e.setupView().getChildren()) {
            auto* button = dynamic_cast<juce::Button*>(child);
            if (child->getTitle() == title || (button != nullptr && button->getButtonText() == title)) return child->isVisible();
        }
        throw std::runtime_error(std::string("no control named ") + title);
    };
    auto alone = makeProcessor(512);
    auto own = openEditor(*alone);
    for (const char* title : {"Play", "Stop", "Tempo"}) check(visible(*own, title) && !visible(*ed, title), std::string(title) + " is shown in the plug-in, or missing in the standalone");
    check(visible(*ed, "Host transport") && !visible(*own, "Host transport"), "the host line is in the wrong window");
    auto& line = childTitled<juce::Label>(*ed, "Host transport");
    check(line.getText() == "Follows the host: stopped", "the host line is wrong while stopped");
    host.playing = true;
    host.bpm = 133.7;
    runHost(*p, host, 512, 512);
    ed->refreshFromProcessor();
    check(line.getText() == "Follows the host: 133.7 BPM", "the host line is wrong while playing");
    const juce::KeyPress space(juce::KeyPress::spaceKey);
    check(!ed->keyPressed(space) && !p->isPlayRequested(), "the plug-in keeps the space bar from its host");
    check(own->keyPressed(space) && alone->isPlayRequested(), "the space bar does not start the standalone");

    // Edits mark the host's project as changed; the host's own loads do not.
    HostEar ear;
    p->addListener(&ear);
    ed->refreshFromProcessor();
    check(ear.dirty == 0, "opening the window marks the project as changed");
    const std::vector<std::pair<const char*, std::function<void()>>> edits{
        {"a step", [&] { ed->grid().cycle(2, 5); }},
        {"a voice control", [&] { dragBy(panelSlider(*ed, Control::drive), 40.0f); }},
        {"a master switch", [&] { childTitled<juce::Button>(*ed, "Master Compressor").onClick(); }},
        {"the starter pattern", [&] { childTitled<juce::TextButton>(*ed, "Starter pattern").onClick(); }}};
    for (const auto& [name, make] : edits) {
        ear.dirty = 0;
        make();
        ed->refreshFromProcessor();
        ed->refreshFromProcessor();
        check(ear.dirty == 1, std::string(name) + " does not mark the project as changed once");
    }
    ear.dirty = 0;
    alone->setPattern(shapedPattern());
    check(loadBy(*p, *alone->stateXml(), false) && p->getPattern() == shapedPattern(), "test setup: the host did not load");
    ed->refreshFromProcessor();
    check(ear.dirty == 0, "the host's own load marks the project as changed");
    ed->grid().cycle(2, 5); // just before the window closes
    ed.reset();
    check(ear.dirty == 1, "an edit made just before closing does not mark the project as changed");
    p->removeListener(&ear);
}

// ---- The ChatGPT reviewer's findings on 0.3.0 ----

// MIDI notes in the host's own callback. Near its start, a seek or a loop they sound as they do while it stands still.
void hostMidiOnFirstSample() {
    Host host;
    auto p = makePlugin(host);
    p->setPattern(emptyPattern());
    constexpr std::size_t length = 4096;
    int cut = 0, trials = 0;
    for (int row = 0; row < rowCount; ++row) {
        const auto note = [&](std::size_t at) { return std::vector<Event>{{at, juce::MidiMessage::noteOn(10, p->getPattern().note[static_cast<std::size_t>(row)], static_cast<juce::uint8>(127))}}; };
        host.playing = false;
        p->reset();
        const auto idle = runHost(*p, host, length, 512, note(0));
        check(!silentFrom(idle, 200), "test setup: the note is silent");
        for (const char* arrival : {"start", "seek", "loop", "continuous"})
            for (std::size_t offset : {std::size_t{0}, std::size_t{1}, std::size_t{127}})
                for (int block : {64, 512}) {
                    host.playing = false;
                    runHost(*p, host, 512, 512);
                    p->reset();
                    host.playing = true;
                    host.ppq = 0.0;
                    const std::string how = arrival;
                    if (how != "start") runHost(*p, host, 2048, 512);
                    if (how == "seek") host.ppq = 6.0;
                    if (how == "loop") host.ppq = 0.0;
                    const auto out = runHost(*p, host, length + offset, block, note(offset));
                    const bool good = std::equal(idle.begin(), idle.end(), out.begin() + static_cast<std::ptrdiff_t>(offset));
                    ++trials;
                    if (!good && cut++ < 6) std::cout << "  FAIL: " << ei::perc::rowName(row) << " at sample " << offset << " of a " << how << ", block " << block << '\n';
                }
    }
    std::cout << "  " << cut << " of " << trials << " MIDI notes differ from the same note while the host stands still\n";
    check(cut == 0, "a MIDI note is cut where the host starts or jumps");
}

// Every edit next to a load by the host marks its project as changed once: before and after the window's next refresh,
// and when the window closes at once. The load itself does not. 0.3.0 missed every edit made before that refresh.
void hostHearsEditsAfterLoad() {
    juce::ScopedJuceInitialiser_GUI gui;
    Pattern before = ei::perc::starterPattern();
    before.shape[0].set(Control::cutoff, 3000);
    Pattern changed = shapedPattern();
    changed.steps[2][5] = Step::accent; // one click gives a rest, as in 'before'
    changed.shape[0].set(Control::cutoff, 2000);
    changed.master = {};
    check(before.steps[2][5] == Step::rest && before != changed, "test setup: unexpected patterns");
    Pattern backLater = before;
    backLater.steps[2][5] = Step::accent;

    using Act = std::function<void(PercussionEditor&, PercussionProcessor&)>;
    const std::vector<std::pair<std::string, Act>> edits{
        {"nothing", [](auto&, auto&) {}},
        {"a step", [](auto& e, auto&) { e.grid().cycle(2, 5); }},
        {"voice Cutoff", [](auto& e, auto&) { dragBy(panelSlider(e, Control::cutoff), 40.0f); }},
        {"the compressor switch", [](auto& e, auto&) { childTitled<juce::Button>(e, "Master Compressor").onClick(); }},
        {"master Threshold", [](auto& e, auto&) { dragBy(childTitled<juce::Slider>(e, "Master Threshold"), 40.0f); }},
        {"Neutral voice", [](auto& e, auto&) { childTitled<juce::TextButton>(e, "Neutral voice").onClick(); }},
        {"Starter pattern", [](auto& e, auto&) { childTitled<juce::TextButton>(e, "Starter pattern").onClick(); }},
        {"an opened file", [](auto&, auto& p) { // what Open... calls
             check(p.loadStateXml(*juce::parseXML(juce::String(voiceIsolationText))), "test setup: the file did not open");
         }}};
    int wrong = 0, trials = 0;
    const auto trial = [&](const std::string& what, const Act& first, const Pattern& loaded, bool accepted, bool refresh, const Act& edit, bool closeAtOnce, int want) {
        Host host;
        auto p = makePlugin(host, 512);
        p->setPattern(before);
        auto ed = openEditor(*p);
        HostEar ear;
        p->addListener(&ear);
        first(*ed, *p);
        auto other = makeProcessor(512);
        other->setPattern(loaded);
        const auto xml = other->stateXml();
        if (!accepted) xml->setAttribute("tempo", 7);
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary(*xml, state);
        p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        check(!accepted || p->getPattern() == loaded, "test setup: the host did not load");
        if (refresh) ed->refreshFromProcessor();
        const auto here = p->getPattern();
        edit(*ed, *p);
        check(want == 0 || refresh || !accepted || p->getPattern() != here, "test setup: the edit changes nothing");
        if (!closeAtOnce) {
            ed->refreshFromProcessor();
            ed->refreshFromProcessor();
        }
        ed.reset();
        p->removeListener(&ear);
        ++trials;
        if (ear.dirty == want) return;
        ++wrong;
        std::cout << "  FAIL: " << what << (refresh ? ", after a refresh" : ", before a refresh") << (closeAtOnce ? ", closed at once" : "") << ": told " << ear.dirty << " time(s), not " << want << '\n';
    };
    const Act nothing = edits[0].second, step = edits[1].second;
    for (const bool refresh : {false, true})
        for (const bool closeAtOnce : {false, true}) {
            for (const auto& [name, edit] : edits) {
                trial(name + " after another pattern", nothing, changed, true, refresh, edit, closeAtOnce, name == "nothing" ? 0 : 1);
                if (name != "nothing") trial(name + " after the same pattern", nothing, before, true, refresh, edit, closeAtOnce, 1);
            }
            trial("a step back to its value before the load", nothing, backLater, true, refresh, step, closeAtOnce, 1);
            trial("an edit that the load replaced", step, changed, true, refresh, nothing, closeAtOnce, 0);
            trial("an edit on both sides of the load", step, changed, true, refresh, step, closeAtOnce, 1);
            trial("an edit before a state that is refused", step, changed, false, refresh, nothing, closeAtOnce, 1);
        }
    std::cout << "  " << wrong << " of " << trials << " edits next to a host load were reported wrongly\n";
    check(wrong == 0, "the host does not hear of every edit next to its own load");
}

// The host loads on another thread while the window refreshes. None of its loads counts as an edit, and the first edit
// after them does.
void hostLoadsStayQuiet() {
    juce::ScopedJuceInitialiser_GUI gui;
    Host host;
    auto p = makePlugin(host, 512);
    auto ed = openEditor(*p);
    HostEar ear;
    p->addListener(&ear);
    auto other = makeProcessor(512);
    std::vector<juce::MemoryBlock> states(2);
    for (std::size_t i = 0; i < 2; ++i) {
        other->setPattern(i == 0 ? shapedPattern() : emptyPattern());
        other->getStateInformation(states[i]);
    }
    constexpr int loads = 4000;
    std::atomic<bool> done{false};
    std::thread loader([&] {
        for (int i = 0; i < loads; ++i) p->setStateInformation(states[static_cast<std::size_t>(i % 2)].getData(), static_cast<int>(states[static_cast<std::size_t>(i % 2)].getSize()));
        done = true;
    });
    int refreshes = 0;
    for (; !done; ++refreshes) ed->refreshFromProcessor();
    loader.join();
    ed->refreshFromProcessor();
    std::cout << "  " << ear.dirty << " false alarms in " << refreshes << " refreshes during " << loads << " host loads\n";
    check(refreshes > 200, "test setup: too few refreshes during the loads");
    check(ear.dirty == 0, "a load by the host counts as an edit");
    ed->grid().cycle(2, 5);
    ed->refreshFromProcessor();
    check(ear.dirty == 1, "the first edit after many loads is not told once");
    p->removeListener(&ear);
}

// ---- The reviewers' notes on 0.2.1 ----

// A host load that lands while a finished value is on its way to the kit wins. 0.2.1 looked for a load just before it
// stored the value, and lost one that arrived in between.
void typedNextToHostLoad() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto loaded = shapedPattern(97);
    std::swap(loaded.shape[2], loaded.shape[6]);
    auto p = makeProcessor(512);
    p->setPattern(shapedPattern());
    auto ed = openEditor(*p);
    selectVoice(*ed, 2);
    auto& knob = panelSlider(*ed, Control::cutoff);
    const auto read = knob.valueFromTextFunction;
    int loads = 0;
    knob.valueFromTextFunction = [&](const juce::String& text) { // between the two
        if (loads++ == 0) p->setPattern(loaded);
        return read(text);
    };
    typeInto(knob, "777 Hz");
    endTyping(knob, Ending::returnKey);
    check(loads > 0, "test setup: nothing was loaded on the way");
    deliverQueuedMessages();
    ed->refreshFromProcessor();
    check(p->getPattern() == loaded, "a typed value overwrote a host load made while it was on its way");
    check(panelShows(*ed, loaded, 2), "the panel does not show a host load made while a typed value was on its way");
}

// The same from a real second thread, next to typing, the Neutral button and a step click. A button or a click may
// come after the load; old typing may not; nothing may leave a mixture.
void editsNextToHostLoads() {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto before = shapedPattern();
    auto loaded = shapedPattern(97);
    std::swap(loaded.shape[2], loaded.shape[6]);
    auto p = makeProcessor(512);
    auto ed = openEditor(*p);
    selectVoice(*ed, 2);
    auto& knob = panelSlider(*ed, Control::cutoff);
    auto& neutral = childTitled<juce::TextButton>(*ed, "Neutral voice");
    std::atomic<int> go{0}, done{0};
    std::atomic<bool> quit{false};
    std::thread host([&] {
        for (int n = 1;; ++n) {
            while (go.load() < n) if (quit.load()) return;
            for (std::atomic<int> wait{(n * 37) % (n % 3 == 1 ? 6000 : 150)}; wait.fetch_sub(1) > 0;) {} // into the middle of the edit
            p->setPattern(loaded);
            done.store(n);
        }
    });
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    int tried = 0, wrong[3]{}, editLast[3]{};
    for (; tried < 6000 && std::chrono::steady_clock::now() < until; ++tried) {
        const int kind = tried % 3;
        p->setPattern(before);
        ed->refreshFromProcessor();
        if (kind == 0) typeInto(knob, "777 Hz");
        go.store(tried + 1);
        for (std::atomic<int> wait{kind == 2 ? tried % 100 : 0}; wait.fetch_sub(1) > 0;) {}
        if (kind == 0) endTyping(knob, Ending::returnKey);
        if (kind == 1) neutral.onClick();
        if (kind == 2) ed->grid().cycle(2, 5);
        while (done.load() < tried + 1) std::this_thread::yield();
        auto after = loaded;
        if (kind == 1) after.shape[2] = {};
        if (kind == 2) after.steps[2][5] = Step::hit;
        const auto now = p->getPattern();
        if (now == loaded) continue;
        if (kind != 0 && now == after) ++editLast[kind];
        else ++wrong[kind];
    }
    quit.store(true);
    host.join();
    const char* names[] = {"typing", "Neutral voice", "a step click"};
    for (int k = 0; k < 3; ++k) std::cout << "  " << tried / 3 << " host loads next to " << names[k] << ": the edit came last in " << editLast[k] << ", " << wrong[k] << " wrong\n";
    check(tried > 300, "test setup: too few loads");
    check(wrong[0] + wrong[1] + wrong[2] == 0, "an edit next to a host load left a mixture or an old value");
}

// A save made while the host loads on another thread holds one whole pattern, never parts of two.
void readsWholePatterns() {
    const std::array<Pattern, 2> whole{shapedPattern(97), ei::perc::starterPattern()};
    auto p = makeProcessor(512);
    p->setPattern(whole[0]);
    std::atomic<bool> quit{false};
    std::thread host([&] { for (std::size_t n = 0; !quit.load(); ++n) p->setPattern(whole[n % 2]); });
    int mixed = 0, mixedSaves = 0;
    for (int read = 0; read < 100000; ++read) {
        const auto now = p->getPattern();
        if (now != whole[0] && now != whole[1]) ++mixed;
    }
    std::vector<std::unique_ptr<juce::XmlElement>> saves;
    for (int save = 0; save < 5000; ++save) saves.push_back(p->stateXml());
    quit.store(true);
    host.join();
    auto opened = makeProcessor(512);
    for (const auto& xml : saves) {
        check(opened->loadStateXml(*xml), "a save made during loads does not open");
        if (opened->getPattern() != whole[0] && opened->getPattern() != whole[1]) ++mixedSaves;
    }
    std::cout << "  during loads: 100000 reads, " << mixed << " wrong, and " << saves.size() << " saves, " << mixedSaves << " wrong\n";
    check(mixed == 0 && mixedSaves == 0, "a read or save during a load holds parts of two patterns");
}

// A text box left open closes when a pattern is loaded, also when the load brings the value it already showed.
void outdatedBoxCloses() {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const char* title : {"Tempo", "Voice Cutoff", "Voice LFO rate"}) {
        auto p = makeProcessor(512);
        p->setPattern(shapedPattern());
        auto ed = openEditor(*p);
        auto loaded = shapedPattern();
        loaded.sound[5] = 1;
        auto& knob = childTitled<juce::Slider>(*ed, title);
        typeInto(knob, "99");
        ed->refreshFromProcessor();
        check(textBox(knob).getCurrentTextEditor() != nullptr, std::string(title) + ": a refresh closes a box in use");
        p->setPattern(loaded);
        ed->refreshFromProcessor();
        check(textBox(knob).getCurrentTextEditor() == nullptr, std::string(title) + ": an outdated text box stays open after a load");
        check(p->getPattern() == loaded, std::string(title) + ": the outdated text was used");
    }
}

// Typed numbers: a decimal comma works as a point, plain numbers as before, and text that is not clearly a number
// leaves the control as it is.
void typedNumbers() {
    juce::ScopedJuceInitialiser_GUI gui;
    struct Typed { const char* title; const char* text; int value; };
    const Typed typed[] = {
        {"Voice LFO rate", "3,5", 350}, {"Voice LFO rate", "3.5 Hz", 350}, {"Voice LFO rate", "3,50 Hz", 350}, {"Voice LFO rate", "12", 1200}, {"Voice LFO rate", "0,13", 13},
        {"Voice Cutoff", "3300", 3300}, {"Voice Cutoff", "3300 Hz", 3300}, {"Voice Cutoff", "3300hz", 3300}, {"Voice Cutoff", "440,4", 440}, {"Voice Cutoff", "99999", 20000}, {"Voice Cutoff", "1", 20},
        {"Voice Cutoff", "3,300", 1234}, {"Voice Cutoff", "3.300", 1234}, {"Voice Cutoff", "3.3k", 1234}, {"Voice Cutoff", "3,3 kHz", 1234}, {"Voice Cutoff", "1,000.5", 1234},
        {"Voice Cutoff", "", 1234}, {"Voice Cutoff", "Hz", 1234}, {"Voice Cutoff", "-", 1234},
        {"Voice Filter env", "-7", -7}, {"Voice Filter env", "+12 st", 12}, {"Voice Filter env", "7-", 5},
        {"Voice Level", "-6,4 dB", -6}, {"Voice Level", "silent", ei::perc::silentLevel}, {"Voice Amp decay", "Full", ei::perc::fullDecay}, {"Voice Amp decay", "45 ms", 45},
        {"Tempo", "151", 151}, {"Tempo", "97,3", 97}, {"Tempo", "140 bpm", 140}, {"Tempo", "fast", 111}, {"Tempo", "1.200", 111},
        {"Master Ratio", "2,5", 25}, {"Master Ratio", "4:1", 40}, {"Master Ratio", "4.5 : 1", 45}, {"Master Attack", "0.3 ms", 3}, {"Master Threshold", "-24", -24}, {"Master Drive", "62 %", 62}, {"Master Release", "1,000", 260}};
    Trials trials;
    for (const auto& c : typed) {
        auto p = makeProcessor(512);
        auto start = shapedPattern(111);
        start.shape[0].set(Control::cutoff, 1234);
        start.shape[0].set(Control::envelopeAmount, 5);
        p->setPattern(start);
        auto ed = openEditor(*p);
        bool there = false;
        for (auto* child : ed->setupView().getChildren()) there = there || child->getTitle() == c.title;
        if (!there) continue; // 0.2.1 has no master controls
        auto& knob = childTitled<juce::Slider>(*ed, c.title);
        typeInto(knob, c.text);
        endTyping(knob, Ending::returnKey);
        deliverQueuedMessages();
        ed->refreshFromProcessor();
        const int got = juce::roundToInt(knob.getValue());
        const bool right = got == c.value && panelShows(*ed, p->getPattern(), 0);
        trials.add(right, std::string(c.title) + " \"" + c.text + "\": " + std::to_string(got) + (right ? "" : ", NOT " + std::to_string(c.value)));
    }
    trials.finish("typed numbers");
}

// Every menu choice and every value can be read where it is shown, and no two controls overlap. JUCE squeezes a
// text to 70% of its width before it cuts it off.
void panelTextsFit() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor(512);
    auto ed = openEditor(*p);
    std::string cut;
    int texts = 0;
    const auto fits = [&](juce::Component& view, juce::Label& box, const juce::String& text) {
        const auto room = box.getBorderSize().subtractedFrom(box.getLocalBounds()).getWidth();
        const auto needed = juce::GlyphArrangement::getStringWidth(box.getLookAndFeel().getLabelFont(box), text);
        ++texts;
        if (needed * juce::Font::getDefaultMinimumHorizontalScaleFactor() > static_cast<float>(room))
            cut += (cut.empty() ? "" : "; ") + view.getTitle().toStdString() + " \"" + text.toStdString() + "\" needs " + std::to_string(juce::roundToInt(needed)) + " of " + std::to_string(room);
    };
    for (auto* child : ed->setupView().getChildren()) {
        if (!child->isVisible()) continue;
        check(ed->getLocalBounds().contains(child->getBounds()), child->getTitle().toStdString() + " is outside the window");
        for (auto* other : ed->setupView().getChildren())
            check(other == child || !other->isVisible() || !other->getBounds().intersects(child->getBounds()), child->getTitle().toStdString() + " and " + other->getTitle().toStdString() + " overlap");
        if (auto* menu = dynamic_cast<juce::ComboBox*>(child))
            for (auto* inner : menu->getChildren())
                if (auto* box = dynamic_cast<juce::Label*>(inner))
                    for (int i = 0; i < menu->getNumItems(); ++i) fits(*menu, *box, menu->getItemText(i));
        if (auto* knob = dynamic_cast<juce::Slider*>(child))
            for (const double v : {knob->getMinimum(), knob->getMaximum(), knob->getMinimum() + 1.0, knob->getMaximum() - 1.0})
                fits(*knob, textBox(*knob), knob->getTextFromValue(v));
    }
    std::cout << "  " << texts << " texts measured" << (cut.empty() ? "" : ", cut: " + cut) << '\n';
    check(texts > 50 && cut.empty(), "a text does not fit: " + cut);
}

// The audio thread watch itself: it must see each kind of call it is there for, in this configuration.
void watchSeesCalls() {
    std::mutex lock;
    juce::CriticalSection section;
    const auto seen = [](const std::string& what, bool heap, const std::function<void()>& work) {
        const auto used = audiothread::watch(work);
        std::cout << "  " << what << ": " << used.names << '\n';
        check((heap ? used.heap : used.other) > 0, "the watch misses " + what);
    };
    volatile std::size_t size = 1000; // so that the compiler cannot leave an allocation out
    seen("new", true, [&] { std::vector<std::unique_ptr<int>> v; v.push_back(std::make_unique<int>(static_cast<int>(size))); });
    seen("a vector", true, [&] { std::vector<float> v(size); check(v[size - 1] == 0.0f, "vector"); });
    seen("a JUCE buffer", true, [&] { juce::AudioBuffer<float> b(2, static_cast<int>(size)); b.clear(); });
    seen("a JUCE string", true, [&] { juce::String s("text"); s << static_cast<int>(size); });
    seen("std::mutex", false, [&] { const std::lock_guard<std::mutex> one(lock); });
    seen("juce::CriticalSection", false, [&] { const juce::ScopedLock one(section); });
    auto p = makeProcessor(512);
    seen("reading the whole pattern", false, [&] { p->getPattern(); });
    check(audiothread::watch([] {}).names.empty(), "the watch counts nothing as something");
}

// The editor: grid geometry, click cycling, and a snapshot when PL_SNAPSHOT names a PNG path.
void editorGrid() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor();
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    auto* ed = dynamic_cast<PercussionEditor*>(editor.get());
    check(ed != nullptr, "createEditor did not return the PERCUSSION LAB editor");
    check(ed->getWidth() == 1000 && ed->getHeight() == 750, "editor size changed");
    auto& grid = ed->grid();
    check(grid.getWidth() > 0 && grid.getHeight() > 0, "grid has no area");
    for (int r = 0; r < rowCount; ++r)
        for (int s = 0; s < stepCount; ++s) {
            int row = -1, step = -1;
            check(grid.cellAt(grid.cellBounds(r, s).getCentre(), row, step) && row == r && step == s,
                  "cell " + std::to_string(r) + "," + std::to_string(s) + " does not map back to itself");
        }
    p->setStep(2, 5, Step::rest);
    const Step cycleOrder[] = {Step::hit, Step::accent, Step::rest};
    for (Step want : cycleOrder) {
        grid.cycle(2, 5);
        check(p->getStep(2, 5) == want, "a click does not cycle rest > hit > accent > rest");
    }
    p->setPlaying(true);
    run(*p, 7000, 512);
    ed->refreshFromProcessor();
    const auto image = ed->createComponentSnapshot(ed->getLocalBounds());
    check(image.isValid(), "editor snapshot failed");
    const auto path = juce::SystemStats::getEnvironmentVariable("PL_SNAPSHOT", {});
    if (path.isNotEmpty()) {
        juce::File file(path);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat png;
        check(stream.openedOk() && png.writeImageToStream(image, stream), "snapshot not written");
        std::cout << "  editor snapshot written to " << path << '\n';
    }
    editor.reset();
}

const ei::perc::test::Case cases[] = {
    {"starter_groove_plays", starterGroovePlays},
    {"rows_and_shared_step", rowsAndSharedStep},
    {"accent_versus_hit", accentVersusHit},
    {"live_edit", liveEdit},
    {"midi_row_triggers", midiRowTriggers},
    {"stop_releases", stopReleases},
    {"stop_while_idle", stopWhileIdle},
    {"concurrent_stop", concurrentStop},
    {"long_midi_no_allocation", longMidiNoAllocation},
    {"opens_0_1_0_pattern", opens010Pattern},
    {"all_notes_off", allNotesOff},
    {"all_sound_off", allSoundOff},
    {"reset_and_prepare_silence", resetAndPrepareSilence},
    {"save_and_reopen", saveAndReopen},
    {"state_validation", stateValidation},
    {"state_rejects_missing_row", stateRejectsMissingRow},
    {"sound_menu_choice", soundMenuChoice},
    {"note_menu_choice", noteMenuChoice},
    {"menus_follow_pattern_loads", menusFollowPatternLoads},
    {"menu_choice_next_block", menuChoiceNextBlock},
    {"later_load_wins", laterLoadWins},
    {"choice_survives_own_timer", choiceSurvivesOwnTimer},
    {"refresh_keeps_host_loads", refreshKeepsHostLoads},
    {"refresh_writes_nothing", refreshWritesNothing},
    {"shape_save_and_reopen", shapeSaveAndReopen},
    {"shape_validation", shapeValidation},
    {"older_patterns_open_neutral", olderPatternsOpenNeutral},
    {"voice_control_next_block", voiceControlNextBlock},
    {"voice_selection", voiceSelection},
    {"panel_follows_loads", panelFollowsLoads},
    {"typed_value_then_load", typedValueThenLoad},
    {"typed_value_reaches_its_voice", typedValueReachesItsVoice},
    {"typed_value_in_a_window", typedValueInWindow},
    {"pressed_button_then_load", pressedButtonThenLoad},
    {"matches_0_1_4_reference", matchesReference},
    {"isolation_through_panel", isolationThroughPanel},
    {"shaped_playback_no_allocation", shapedPlaybackNoAllocation},
    {"watch_sees_calls", watchSeesCalls},
    {"full_kit_master", fullKitMaster},
    {"opens_0_2_1_pattern", opens021Pattern},
    {"master_validation", masterValidation},
    {"master_control_next_block", masterControlNextBlock},
    {"host_transport", hostTransport},
    {"host_editor", hostEditor},
    {"host_midi_on_first_sample", hostMidiOnFirstSample},
    {"host_hears_edits_after_load", hostHearsEditsAfterLoad},
    {"host_loads_stay_quiet", hostLoadsStayQuiet},
    {"typed_next_to_host_load", typedNextToHostLoad},
    {"edits_next_to_host_loads", editsNextToHostLoads},
    {"reads_whole_patterns", readsWholePatterns},
    {"outdated_box_closes", outdatedBoxCloses},
    {"typed_numbers", typedNumbers},
    {"panel_texts_fit", panelTextsFit},
    {"editor_grid", editorGrid},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
