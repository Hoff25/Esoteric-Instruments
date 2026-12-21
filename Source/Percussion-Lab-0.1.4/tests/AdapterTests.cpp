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
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h> // the message pump that delivers queued JUCE callbacks in the menu tests
#endif
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#define PL_COUNT_ALLOCATIONS 1
#endif

namespace {
using ei::perc::DrumMachine;
using ei::perc::Pattern;
using ei::perc::Step;
using ei::perc::rowCount;
using ei::perc::stepCount;
using ei::perc::test::check;
using Event = std::pair<std::size_t, juce::MidiMessage>; // absolute sample position, message

constexpr float sentinel = 7.0f;

// Heap use inside processBlock, counted on the calling thread with the Debug CRT allocation hook.
// JUCE allocates with std::malloc, which an operator new counter would miss. Release builds have no
// hook, so there the count is not measured (allocationsMeasured is false).
namespace heap {
thread_local bool measuring = false;
thread_local long allocations = 0;
thread_local long frees = 0;
#ifdef PL_COUNT_ALLOCATIONS
constexpr bool allocationsMeasured = true;
int __cdecl hook(int kind, void*, std::size_t, int, long, const unsigned char*, int) {
    if (measuring) {
        if (kind == _HOOK_ALLOC || kind == _HOOK_REALLOC) ++allocations;
        if (kind == _HOOK_FREE) ++frees;
    }
    return 1;
}
const auto installed = _CrtSetAllocHook(hook);
#else
constexpr bool allocationsMeasured = false;
#endif
}

// One processBlock call; fails if it allocated or freed memory (where that can be measured).
void processChecked(PercussionProcessor& p, juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    heap::allocations = heap::frees = 0;
    heap::measuring = true;
    p.processBlock(audio, midi);
    heap::measuring = false;
    check(heap::allocations == 0 && heap::frees == 0,
          "processBlock made " + std::to_string(heap::allocations) + " allocations and " + std::to_string(heap::frees) + " frees");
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
    heap::allocations = heap::frees = 0;
    heap::measuring = true;
    p->processBlock(audio, midi);
    heap::measuring = false;
    if (heap::allocationsMeasured)
        std::cout << "  12- and 300-byte SysEx, two notes, a program change: " << heap::allocations << " allocations, "
                  << heap::frees << " frees during processBlock\n";
    else
        std::cout << "  allocation count not measured: this configuration has no Debug CRT allocation hook\n";
    check(heap::allocations == 0 && heap::frees == 0, "processBlock allocated or freed memory for ignored long MIDI messages");
    std::vector<float> out(4096);
    for (int i = 0; i < 4096; ++i) out[static_cast<std::size_t>(i)] = audio.getSample(0, i);
    same(out, expected(p->machine(), {{100, 1, 1, 1.0f}, {200, 0, 0, 1.0f}}, out.size()), "notes around long MIDI messages");
}

// A pattern saved by 0.1.0 still opens: PROJECT MANAGER's voice-isolation fixture, loaded in 0.1.0 by
// the ChatGPT reviewer (Voice isolation.perclab,
// SHA-256 1042b33074afbad53b2e83c75695c40b8177b205d8ccd0c8c20372d84edf2f51).
void opens010Pattern() {
    const char* text = R"(<?xml version="1.0" encoding="UTF-8"?>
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
    auto p = makeProcessor();
    const auto xml = juce::parseXML(juce::String(text));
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
    rejected(goodState("format=\"2\"", "format=\"3\""), "format 3");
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

// The reviewer's 0.1.2 reproduction: the editor's own 30 Hz timer runs while message delivery is held back.
void choiceSurvivesOwnTimer() {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const bool soundMenu : {true, false}) {
        auto p = makeProcessor(512);
        p->setPattern(menuTestPattern());
        auto ed = openEditor(*p);
        auto& box = childTitled<juce::ComboBox>(*ed, soundMenu ? "Kick sound" : "Kick MIDI note");
        const int id = soundMenu ? 7 : 61;
        deliverQueuedMessages();
        box.setSelectedId(id);
        Sleep(85); // at least two timer periods pass with nothing delivered
        deliverQueuedMessages();
        Sleep(85);
        deliverQueuedMessages();
        const int stored = soundMenu ? p->getPattern().sound[0] + 1 : p->getPattern().note[0] + 1;
        check(box.getSelectedId() == id && stored == id, std::string(soundMenu ? "sound" : "note") +
                                                             " choice lost while the editor's timer ran with messages held for 85 ms");
    }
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
        if (failure.empty() && !shows(*ed, last)) failure = "attempt " + std::to_string(attempt) + ": the menus do not show the host's load";
    }
    quit.store(true);
    host.join();
    std::cout << "  " << attempt << " host loads made while the editor refreshed\n";
    check(failure.empty(), failure);
}

// The editor: grid geometry, click cycling, and a snapshot when PL_SNAPSHOT names a PNG path.
void editorGrid() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = makeProcessor();
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    auto* ed = dynamic_cast<PercussionEditor*>(editor.get());
    check(ed != nullptr, "createEditor did not return the PERCUSSION LAB editor");
    check(ed->getWidth() == 1000 && ed->getHeight() == 470, "editor size changed");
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
    {"editor_grid", editorGrid},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
