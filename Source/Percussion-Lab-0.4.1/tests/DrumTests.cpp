// SPDX-License-Identifier: MIT
// Eight-row core tests: test sounds, sample player, sequencer, MIDI rows and pattern text. No JUCE.
#include "DrumKit.h"
#include "DrumMachine.h"
#include "MidiInput.h"
#include "SamplePlayer.h"
#include "TestMain.h"
#include "TestSounds.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
using namespace ei::perc;
using ei::perc::test::check;
using Sizes = std::vector<std::uint32_t>;

const std::vector<Sizes> blockPlans = {{1}, {32}, {64}, {257}, {512}, {4096}, {7, 0, 300, 1, 4096, 13, 512}};

std::vector<float> renderBlocks(DrumMachine& m, const SharedPattern& p, std::size_t total, const Sizes& sizes) {
    std::vector<float> out(total, -9.0f);
    std::size_t at = 0, k = 0;
    while (at < total) {
        const auto n = std::min<std::size_t>(sizes[k++ % sizes.size()], total - at);
        m.render(out.data() + at, static_cast<std::uint32_t>(n), p);
        at += n;
    }
    return out;
}

// Start of step k (counting on across passes), derived from the clock's tick arithmetic:
// half-step h begins at the first sample n with n * tempo >= h * ticksPerHalfStep.
std::size_t stepStart(std::uint64_t k, int bpm, std::uint32_t rate) {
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

// Independent expectation: each row plays its sound from 'at' until the row's next hit (a retrigger
// cuts) or the sample's end; rows add in row order; the sum is clamped at the output limit.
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

void same(const std::vector<float>& got, const std::vector<float>& want, const std::string& what) {
    check(got.size() == want.size(), what + ": length differs");
    for (std::size_t i = 0; i < got.size(); ++i)
        if (got[i] != want[i])
            throw std::runtime_error(what + ": first difference at sample " + std::to_string(i) + " (got " +
                                     std::to_string(got[i]) + ", expected " + std::to_string(want[i]) + ")");
}

Pattern emptyPattern(int bpm = 120) {
    Pattern p;
    p.tempoBpm = bpm;
    return p;
}

double rms(const std::vector<float>& x, std::size_t from, std::size_t count) {
    double sum = 0.0;
    for (std::size_t i = from; i < from + count; ++i) sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(count));
}

void soundsDeterministicFinite() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (int s = 0; s < soundCount; ++s) {
            const auto a = makeTestSound(s, rate), b = makeTestSound(s, rate);
            const std::string what = std::string(soundName(s)) + " at " + std::to_string(static_cast<int>(rate));
            check(a == b, what + ": not deterministic");
            check(a.size() == static_cast<std::size_t>(std::lround(testSoundSeconds(s) * rate)), what + ": wrong length");
            float peak = 0.0f;
            for (float v : a) {
                check(std::isfinite(v), what + ": not finite");
                peak = std::max(peak, std::abs(v));
            }
            check(peak == testSoundPeak, what + ": peak is not exactly testSoundPeak");
            check(a.back() == 0.0f, what + ": does not end at zero");
        }
    }
    check(makeTestSound(8, 48000.0).empty(), "sound 8 exists");
    check(makeTestSound(0, std::nan("")).size() == static_cast<std::size_t>(std::lround(0.45 * 48000.0)),
          "an unusable rate does not fall back to 48 kHz");
}

void soundsDistinct() {
    std::vector<std::vector<float>> s;
    for (int i = 0; i < soundCount; ++i) s.push_back(makeTestSound(i, 48000.0));
    auto zcr = [](const std::vector<float>& x) {
        std::size_t n = 0;
        for (std::size_t i = 1; i < x.size(); ++i) n += (x[i - 1] < 0.0f) != (x[i] < 0.0f);
        return static_cast<double>(n) / static_cast<double>(x.size());
    };
    for (int a = 0; a < soundCount; ++a) {
        std::cout << "  " << soundName(a) << ": " << s[static_cast<std::size_t>(a)].size() << " samples, zero-crossing rate "
                  << zcr(s[static_cast<std::size_t>(a)]) << '\n';
        for (int b = a + 1; b < soundCount; ++b) {
            const auto& x = s[static_cast<std::size_t>(a)];
            const auto& y = s[static_cast<std::size_t>(b)];
            const auto n = std::min(x.size(), y.size());
            double xy = 0, xx = 0, yy = 0;
            for (std::size_t i = 0; i < n; ++i) { xy += x[i] * y[i]; xx += x[i] * x[i]; yy += y[i] * y[i]; }
            const double corr = std::abs(xy) / std::sqrt(xx * yy);
            const double lengths = static_cast<double>(std::max(x.size(), y.size())) / static_cast<double>(n);
            const double z = std::max(zcr(x), zcr(y)) / std::min(zcr(x), zcr(y));
            check(corr < 0.9 || lengths >= 1.3 || z >= 1.3,
                  std::string(soundName(a)) + " and " + soundName(b) + " are not distinguishable");
        }
    }
}

void playerSplitIdentical() {
    const auto kick = makeTestSound(0, 48000.0);
    const std::size_t total = kick.size() + 500;
    std::vector<float> want(total, 0.0f);
    for (std::size_t i = 0; i < kick.size(); ++i) want[i] = kick[i] * 0.6f;
    for (const auto& sizes : blockPlans) {
        SamplePlayer p;
        p.prepare(48000.0);
        p.trigger(kick.data(), static_cast<std::uint32_t>(kick.size()), 0.6f);
        std::vector<float> out(total, 0.0f);
        std::size_t at = 0, k = 0;
        while (at < total) {
            const auto n = std::min<std::size_t>(sizes[k++ % sizes.size()], total - at);
            p.renderAdd(out.data() + at, static_cast<std::uint32_t>(n));
            at += n;
        }
        same(out, want, "player with block size " + std::to_string(sizes[0]));
    }
}

void playerReleaseFade() {
    const auto kick = makeTestSound(0, 48000.0);
    SamplePlayer p;
    p.prepare(48000.0);
    check(p.releaseSamples() == 96, "release is not 2 ms at 48 kHz");
    p.trigger(kick.data(), static_cast<std::uint32_t>(kick.size()), 0.6f);
    std::vector<float> out(1300, 0.0f);
    p.renderAdd(out.data(), 1000);
    p.release();
    p.renderAdd(out.data() + 1000, 300);
    for (std::uint32_t i = 0; i < 96; ++i) {
        float v = kick[1000 + i] * 0.6f;
        v *= static_cast<float>(96 - i) / 96.0f;
        check(out[1000 + i] == v, "release fade wrong at sample " + std::to_string(i));
    }
    for (std::size_t i = 1096; i < out.size(); ++i) check(out[i] == 0.0f, "not silent after the release fade");
    check(!p.active(), "player still active after the fade");
    std::vector<float> again(10, 0.0f);
    p.trigger(kick.data(), static_cast<std::uint32_t>(kick.size()), 1.0f);
    p.renderAdd(again.data(), 10);
    for (std::size_t i = 0; i < 10; ++i) check(again[i] == kick[i], "retrigger does not restart the sample");
}

void stepTiming() {
    for (std::uint32_t rate : {44100u, 48000u}) {
        for (int bpm : {120, 128, 137}) {
            DrumMachine m;
            m.prepare(rate);
            Pattern p = emptyPattern(bpm);
            for (auto& s : p.steps[0]) s = Step::hit;
            SharedPattern shared(p);
            m.play();
            const std::size_t total = stepStart(32, bpm, rate) + 100;
            std::vector<Hit> hits;
            for (std::uint64_t k = 0; stepStart(k, bpm, rate) < total; ++k)
                hits.push_back({stepStart(k, bpm, rate), 0, 0, DrumMachine::hitGain});
            same(renderBlocks(m, shared, total, {512}), expected(m, hits, total),
                 "steps at " + std::to_string(bpm) + " BPM, " + std::to_string(rate) + " Hz");
        }
    }
}

void rowMapping() {
    DrumMachine m;
    Pattern p = emptyPattern();
    std::vector<Hit> hits;
    for (int r = 0; r < rowCount; ++r) {
        p.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(2 * r)] = Step::hit;
        p.sound[static_cast<std::size_t>(r)] = static_cast<std::uint8_t>(7 - r);
        hits.push_back({stepStart(static_cast<std::uint64_t>(2 * r), 120, 48000), r, 7 - r, DrumMachine::hitGain});
    }
    SharedPattern shared(p);
    m.play();
    const std::size_t total = stepStart(16, 120, 48000) - 1;
    same(renderBlocks(m, shared, total, {512}), expected(m, hits, total), "one hit per row, sounds reassigned");
}

void allEightCoexist() {
    DrumMachine m;
    Pattern p = emptyPattern();
    std::vector<Hit> hits;
    for (int r = 0; r < rowCount; ++r) {
        p.steps[static_cast<std::size_t>(r)][0] = Step::hit;
        hits.push_back({0, r, r, DrumMachine::hitGain});
    }
    SharedPattern shared(p);
    m.play();
    const std::size_t total = 22000;
    const auto out = renderBlocks(m, shared, total, {512});
    same(out, expected(m, hits, total), "all eight rows on one step");
    std::cout << "  all eight hits on one step: peak before the safety clamp " << m.peakBeforeLimit() << '\n';
    check(m.peakBeforeLimit() < DrumMachine::outputLimit, "eight hits on one step drive the output into the clamp");
    for (int r = 0; r < rowCount; ++r) {
        auto without = hits;
        without.erase(without.begin() + r);
        const auto other = expected(m, without, total);
        double diff = 0.0;
        for (std::size_t i = 0; i < total; ++i) diff = std::max(diff, static_cast<double>(std::abs(out[i] - other[i])));
        check(diff > 1e-3, std::string(rowName(r)) + " is not audible in the shared step");
    }
}

void accentStronger() {
    DrumMachine m;
    Pattern p = emptyPattern();
    p.steps[1][0] = Step::hit;
    p.steps[1][8] = Step::accent;
    SharedPattern shared(p);
    m.play();
    const auto out = renderBlocks(m, shared, stepStart(16, 120, 48000), {512});
    const auto len = m.sound(1).size();
    const double ratio = rms(out, stepStart(8, 120, 48000), len) / rms(out, 0, len);
    std::cout << "  accent / hit RMS on the snare row: " << ratio << " (" << 20.0 * std::log10(ratio) << " dB)\n";
    check(std::abs(ratio - DrumMachine::accentGain / DrumMachine::hitGain) < 1e-4, "accent ratio is not accent/hit gain");
    check(ratio > 1.5, "accent is not clearly stronger than a hit");
}

void liveEditNextPass() {
    DrumMachine m;
    SharedPattern shared(emptyPattern());
    m.play();
    const std::size_t editAt = stepStart(5, 120, 48000) + 100; // during step 6 of the first pass
    const std::size_t total = stepStart(32, 120, 48000) + 10000;
    std::vector<float> out(total, 0.0f);
    m.render(out.data(), static_cast<std::uint32_t>(editAt), shared);
    shared.steps[3][2].store(static_cast<std::uint8_t>(Step::hit)); // already passed in this pass
    shared.steps[3][9].store(static_cast<std::uint8_t>(Step::hit)); // still ahead in this pass
    m.render(out.data() + editAt, static_cast<std::uint32_t>(total - editAt), shared);
    const std::vector<Hit> hits = {{stepStart(9, 120, 48000), 3, 3, DrumMachine::hitGain},
                                   {stepStart(18, 120, 48000), 3, 3, DrumMachine::hitGain},
                                   {stepStart(25, 120, 48000), 3, 3, DrumMachine::hitGain}};
    same(out, expected(m, hits, total), "edits during playback");
}

void stopAndRestart() {
    DrumMachine m;
    Pattern p = emptyPattern();
    p.steps[0][0] = Step::accent;
    SharedPattern shared(p);
    m.play();
    std::vector<float> out(3500, 0.0f);
    m.render(out.data(), 3000, shared);
    check(m.currentStep() == 0, "current step is not step 1");
    m.stop();
    check(m.currentStep() == -1, "current step shown after stop");
    m.render(out.data() + 3000, 500, shared);
    const auto& kick = m.sound(0);
    const auto fade = m.releaseSamples();
    for (std::uint32_t i = 0; i < fade; ++i) {
        float v = kick[3000 + i] * DrumMachine::accentGain;
        v *= static_cast<float>(fade - i) / static_cast<float>(fade);
        check(out[3000 + i] == v, "stop does not fade the kick at sample " + std::to_string(i));
    }
    for (std::size_t i = 3000 + fade; i < out.size(); ++i) check(out[i] == 0.0f, "sound after stop and fade");
    m.play();
    std::vector<float> again(100, 0.0f);
    m.render(again.data(), 100, shared);
    for (std::size_t i = 0; i < 100; ++i) check(again[i] == kick[i], "play does not restart at step 1");
}

void tempoChange() {
    DrumMachine m;
    Pattern p = emptyPattern(120);
    SharedPattern shared(p);
    m.play();
    std::vector<std::size_t> starts;
    int last = -1;
    float sample = 0.0f;
    for (std::size_t n = 0; n < 200000; ++n) {
        if (n == 50000) shared.tempoBpm.store(150);
        m.render(&sample, 1, shared);
        if (m.currentStep() != last) { starts.push_back(n); last = m.currentStep(); }
    }
    check(starts.size() > 12, "too few steps");
    for (std::size_t i = 1; i < starts.size() && starts[i] <= 48000; ++i)
        check(starts[i] - starts[i - 1] == 6000, "120 BPM step is not 6,000 samples");
    for (std::size_t i = starts.size() - 5; i < starts.size(); ++i)
        check(starts[i] - starts[i - 1] == 4800, "150 BPM step is not 4,800 samples after the change");
}

void midiNoteRows() {
    DrumMachine m;
    Pattern p = emptyPattern();
    p.note[6] = 38; // the rim row now shares the snare's note
    SharedPattern shared(p);
    std::vector<float> out(30000, 0.0f);
    m.noteOn(38, 127, shared);
    m.render(out.data(), 1000, shared);
    m.noteOn(39, 64, shared);
    m.noteOn(60, 127, shared); // no row
    m.noteOn(42, 0, shared);   // velocity 0
    m.render(out.data() + 1000, 29000, shared);
    const float clap = DrumMachine::accentGain * 64.0f / 127.0f;
    same(out, expected(m, {{0, 1, 1, 1.0f}, {0, 6, 6, 1.0f}, {1000, 2, 2, clap}}, out.size()), "MIDI notes");
}

void outputLimit() {
    DrumMachine m;
    Pattern p = emptyPattern();
    for (int r = 0; r < rowCount; ++r) {
        p.steps[static_cast<std::size_t>(r)][0] = Step::accent;
        p.sound[static_cast<std::size_t>(r)] = 0;
    }
    SharedPattern shared(p);
    m.play();
    const auto out = renderBlocks(m, shared, 4000, {512});
    float peak = 0.0f;
    for (float v : out) {
        check(std::isfinite(v), "output not finite");
        peak = std::max(peak, std::abs(v));
    }
    std::cout << "  eight accented kicks: peak before clamp " << m.peakBeforeLimit() << ", after " << peak << '\n';
    check(m.peakBeforeLimit() > DrumMachine::outputLimit, "test did not drive the sum past the limit");
    check(peak == DrumMachine::outputLimit, "safety clamp not at 0.95");
}

void patternText() {
    std::array<Step, stepCount> row{};
    check(rowFromText("X.x.............", row), "valid row rejected");
    check(row[0] == Step::accent && row[2] == Step::hit && row[1] == Step::rest, "row parsed wrongly");
    check(rowToText(row) == "X.x.............", "row text does not round-trip");
    for (const char* bad : {"", "x", "...............", ".................", "...............o", "X.x............ "}) {
        auto copy = row;
        check(!rowFromText(bad, copy), std::string("invalid row accepted: '") + bad + "'");
        check(copy == row, "rejected text changed the row");
    }
    const Pattern s = starterPattern();
    check(isValid(s) && s.tempoBpm == 128, "starter pattern invalid or not 128 BPM");
    check(rowToText(s.steps[0]) == "X...x...x...x...", "starter kick is not four on the floor");
    SharedPattern shared(s);
    check(shared.load() == s, "shared pattern does not round-trip");
    Pattern bad = s;
    bad.sound[3] = 8;
    check(!isValid(bad), "sound 8 accepted");
}

void blockSizes() {
    const std::size_t total = 2 * stepStart(16, 128, 48000) + 20000;
    DrumMachine ref;
    SharedPattern shared(starterPattern());
    ref.play();
    const auto want = renderBlocks(ref, shared, total, {static_cast<std::uint32_t>(total)});
    double energy = 0.0;
    for (float v : want) energy += static_cast<double>(v) * v;
    check(energy > 1.0, "starter groove is silent");
    for (const auto& sizes : blockPlans) {
        DrumMachine m;
        m.play();
        same(renderBlocks(m, shared, total, sizes), want, "block plan starting " + std::to_string(sizes[0]));
    }
}

void prepareRates() {
    DrumMachine m;
    m.prepare(96000.0);
    check(m.sound(0).size() == static_cast<std::size_t>(std::lround(0.45 * 96000.0)), "sounds not built at 96 kHz");
    check(m.releaseSamples() == 192, "release not 2 ms at 96 kHz");
    m.prepare(std::nan(""));
    check(m.sampleRate() == 48000.0 && m.sound(0).size() == 21600, "unusable rate does not fall back to 48 kHz");
    SharedPattern shared(starterPattern());
    m.play();
    std::vector<float> out(100, 0.0f);
    m.render(out.data(), 100, shared);
    m.prepare(48000.0);
    check(!m.playing(), "prepare does not stop");
    m.render(out.data(), 100, shared);
    check(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; }), "prepare does not silence");
}

void midiBytes() {
    auto read = [](std::initializer_list<std::uint8_t> bytes) {
        const std::vector<std::uint8_t> v(bytes);
        return readMidi(v.data(), static_cast<int>(v.size()));
    };
    auto is = [](const MidiAction& a, MidiAction::Kind kind, int note = 0, int velocity = 0) {
        return a.kind == kind && a.note == note && a.velocity == velocity;
    };
    check(is(read({0x90, 36, 127}), MidiAction::noteOn, 36, 127), "note-on channel 1 not read");
    check(is(read({0x99, 38, 1}), MidiAction::noteOn, 38, 1), "note-on channel 10 not read");
    check(is(read({0x90, 36, 0}), MidiAction::none), "note-on with velocity 0 (a note-off) triggers");
    check(is(read({0x80, 36, 64}), MidiAction::none), "note-off triggers");
    check(is(read({0xb3, 120, 0}), MidiAction::allSoundOff), "all sound off (CC 120) not read");
    check(is(read({0xbf, 123, 0}), MidiAction::allNotesOff), "all notes off (CC 123) not read");
    check(is(read({0xb0, 7, 100}), MidiAction::none), "an ordinary controller acts");
    check(is(read({0xc0, 5}), MidiAction::none), "a program change acts");
    check(is(read({0xf0, 0x7d, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xf7}), MidiAction::none), "System Exclusive acts");
    check(is(read({0xf0, 0x90, 36, 127, 0xf7}), MidiAction::none), "note bytes inside System Exclusive act");
    check(is(read({0xf8, 0, 0}), MidiAction::none), "a system real-time byte acts");
    check(readMidi(nullptr, 3).kind == MidiAction::none && readMidi(nullptr, 0).kind == MidiAction::none, "no data acts");
    const std::uint8_t two[] = {0x90, 36};
    check(readMidi(two, 2).kind == MidiAction::none, "a truncated note-on acts");
}

// ---- Playing along with a host ----

// Hits while a host plays from 'ppq' at 'bpm' for 'total' samples: sixteenth k starts at the first sample at or
// after (k / 4 - ppq) quarters, to within a ten-thousandth of a sample. No step plays before quarter 0.
std::vector<Hit> hostHits(const Pattern& p, double ppq, double bpm, std::size_t total, std::size_t from = 0) {
    std::vector<Hit> hits;
    for (auto k = static_cast<std::int64_t>(std::ceil(std::max(ppq, 0.0) * 4.0 - 1.0e-9));; ++k) {
        const double at = (static_cast<double>(k) * 0.25 - ppq) * 60.0 * 48000.0 / bpm;
        const auto n = static_cast<std::size_t>(std::max(0.0, std::ceil(at - 1.0e-4)));
        if (n >= total) return hits;
        for (int r = 0; r < rowCount; ++r) {
            const Step s = p.steps[static_cast<std::size_t>(r)][static_cast<std::size_t>(k % stepCount)];
            if (s != Step::rest) hits.push_back({from + n, r, p.sound[static_cast<std::size_t>(r)], s == Step::accent ? DrumMachine::accentGain : DrumMachine::hitGain});
        }
    }
}

// Renders while the host plays from 'ppq'. The host gives its position once per 'perBlock' render calls, as when
// MIDI notes split a block. 'ppq' moves on with the host.
std::vector<float> renderHost(DrumMachine& m, const SharedPattern& p, double& ppq, double bpm, std::size_t total, const Sizes& sizes, int perBlock = 1) {
    std::vector<float> out(total, -9.0f);
    std::size_t at = 0, k = 0;
    const double start = ppq;
    while (at < total) {
        ei::acid::HostPosition host;
        host.ppq = start + static_cast<double>(at) * bpm / (60.0 * 48000.0);
        host.bpm = bpm;
        m.followHost(host);
        for (int part = 0; part < perBlock && at < total; ++part) {
            const auto n = std::min<std::size_t>(sizes[k++ % sizes.size()], total - at);
            m.render(out.data() + at, static_cast<std::uint32_t>(n), p);
            at += n;
        }
    }
    ppq = start + static_cast<double>(total) * bpm / (60.0 * 48000.0);
    return out;
}

void hostClock() {
    const Pattern kit = starterPattern();
    const SharedPattern p(kit);
    const std::size_t total = 120000;
    for (double bpm : {40.0, 97.3, 150.0, 300.0})
        for (double from : {0.0, 2.5, 4001.37, -0.6})
            for (const auto& sizes : blockPlans)
                for (int perBlock : {1, 3}) {
                    DrumMachine m;
                    double ppq = from;
                    const auto out = renderHost(m, p, ppq, bpm, total, sizes, perBlock);
                    same(out, expected(m, hostHits(kit, from, bpm, total), total), "host at " + std::to_string(bpm) + " BPM from quarter " + std::to_string(from));
                }
}

// A loop or a jump starts the new place on its exact sample and releases the old sounds; stop releases; a restart
// goes on from the host's position; a tempo change keeps the place in the bar.
void hostJumpsAndStop() {
    const Pattern kit = starterPattern();
    const SharedPattern p(kit);
    DrumMachine m;
    const std::size_t fade = m.releaseSamples();
    const auto tailIsOnlyNew = [&](const std::vector<float>& out, double ppq, double bpm, const std::string& what) {
        auto want = expected(m, hostHits(kit, ppq, bpm, out.size()), out.size());
        std::size_t same = 0;
        for (std::size_t i = fade + 1; i < out.size(); ++i) same += out[i] == want[i];
        check(same == out.size() - fade - 1, what + ": not exactly the new place after the old sounds faded");
    };
    double ppq = 3.0;
    renderHost(m, p, ppq, 120.0, 24000, {512}); // up to quarter 4
    check(m.currentStep() == 15 && m.playing(), "the step shown is not the host's");
    for (double to : {0.0, 2.25, 9.1}) {
        ppq = to;
        tailIsOnlyNew(renderHost(m, p, ppq, 120.0, 40000, {512}), to, 120.0, "jump to quarter " + std::to_string(to));
    }
    m.stop();
    const auto after = renderBlocks(m, p, 9000, {256});
    check(std::all_of(after.begin() + static_cast<std::ptrdiff_t>(fade) + 1, after.end(), [](float v) { return v == 0.0f; }) && m.currentStep() == -1,
          "the host's stop leaves sound or a step");
    ppq = 6.5;
    tailIsOnlyNew(renderHost(m, p, ppq, 120.0, 30000, {512}), 6.5, 120.0, "restart at quarter 6.5");

    DrumMachine t;
    ppq = 0.0;
    const std::size_t first = 20000, second = 60000;
    auto out = renderHost(t, p, ppq, 120.0, first, {512});
    const double change = ppq;
    const auto rest = renderHost(t, p, ppq, 173.0, second, {512});
    out.insert(out.end(), rest.begin(), rest.end());
    auto hits = hostHits(kit, 0.0, 120.0, first);
    const auto later = hostHits(kit, change, 173.0, second, first);
    hits.insert(hits.end(), later.begin(), later.end());
    same(out, expected(t, hits, first + second), "a host tempo change");

    t.stop();
    renderBlocks(t, p, 200, {200});
    t.play(); // the internal clock again, from step 1
    same(renderBlocks(t, p, 30000, {512}), expected(t, [&] {
             std::vector<Hit> own;
             for (std::uint64_t k = 0; stepStart(k, kit.tempoBpm, 48000) < 30000; ++k)
                 for (int r = 0; r < rowCount; ++r) {
                     const Step s = kit.steps[static_cast<std::size_t>(r)][k % stepCount];
                     if (s != Step::rest) own.push_back({stepStart(k, kit.tempoBpm, 48000), r, r, s == Step::accent ? DrumMachine::accentGain : DrumMachine::hitGain});
                 }
             return own;
         }(), 30000), "the internal clock after a host");
}

// A MIDI note on the first sample of a host's start, seek or loop is new: it plays in full, also next to a step on
// that sample. Only what sounded before fades. 0.3.0 cut such a note after 2 ms.
void hostNoteOnFirstSample() {
    using ei::acid::HostPosition;
    constexpr std::size_t total = 4096;
    constexpr std::uint32_t before = 200;
    const auto at = [](std::optional<double> ppq, std::optional<double> bar, std::optional<std::int64_t> sample) {
        HostPosition h;
        h.ppq = ppq;
        h.barStart = bar;
        h.sample = sample;
        return h;
    };
    const double moved = 2.1 + before * 120.0 / (60.0 * 48000.0); // where quarter 2.1 has got to after 'before' samples
    // Each arrives at step 1 on its first sample. Without 'from' the host stood still.
    const struct { const char* name; std::optional<HostPosition> from; HostPosition to; } arrivals[] = {
        {"start", {}, at(0.0, {}, 0)},
        {"start without a position", {}, at({}, {}, 0)},
        {"seek", at(1.1, {}, 0), at(8.0, {}, 0)},
        {"loop", at(3.6, {}, 0), at(0.0, {}, 0)},
        {"jump of the sample count", at({}, {}, 100), at({}, {}, 90000)},
        {"another bar start", at(2.1, 0.0, 0), at(moved, moved, 0)}};
    int cut = 0, trials = 0;
    for (const auto& arrival : arrivals)
        for (int row = 0; row < rowCount; ++row)
            for (std::uint32_t offset : {0u, 1u, 7u})
                for (const bool step : {false, true})
                    for (const int old : {row, (row + 3) % rowCount}) {
                        Pattern kit;
                        const int other = (row + 1) % rowCount;
                        if (step) kit.steps[static_cast<std::size_t>(other)][0] = Step::hit;
                        const SharedPattern p(kit);
                        DrumMachine m;
                        const auto play = [&](bool note) {
                            m.prepare(48000);
                            if (arrival.from) m.followHost(*arrival.from);
                            renderBlocks(m, p, 10, {10}); // past the first sample, so that this sound is sure to last
                            m.noteOn(kit.note[static_cast<std::size_t>(old)], 100, p);
                            renderBlocks(m, p, before - 10, {before});
                            m.followHost(arrival.to);
                            std::vector<float> out(total);
                            if (offset > 0) m.render(out.data(), offset, p);
                            if (note) m.noteOn(kit.note[static_cast<std::size_t>(row)], 127, p);
                            m.render(out.data() + offset, static_cast<std::uint32_t>(total) - offset, p);
                            return out;
                        };
                        const auto with = play(true), without = play(false);
                        std::vector<Hit> hits{{offset, row, row, 1.0f}};
                        const auto alone = expected(m, hits, total);
                        if (step) hits.push_back({0, other, other, DrumMachine::hitGain});
                        const auto want = expected(m, hits, total);
                        const std::size_t faded = m.releaseSamples() + 1;
                        bool good = true;
                        for (std::size_t i = faded; i < total; ++i) good = good && with[i] == want[i];
                        if (old != row) // the old sound fades underneath, exactly as without the note
                            for (std::size_t i = 0; i < faded; ++i) good = good && std::abs(with[i] - without[i] - alone[i]) < 1.0e-6f;
                        ++trials;
                        if (!good && cut++ < 6) std::cout << "  FAIL: " << arrival.name << ", " << rowName(row) << " at sample " << offset << (step ? " with" : " without") << " a step\n";
                        check(std::any_of(without.begin(), without.begin() + 20, [](float v) { return v != 0.0f; }), "test setup: nothing sounded before");
                    }
    std::cout << "  " << cut << " of " << trials << " MIDI notes near a host's arrival were not played in full\n";
    check(cut == 0, "a MIDI note is cut where the host starts or jumps");

    // All notes off, on the same sample but after the note, still releases it.
    DrumMachine m;
    const SharedPattern p{Pattern{}};
    m.noteOn(Pattern{}.note[0], 127, p);
    m.releaseAll();
    const auto out = renderBlocks(m, p, 4096, {512});
    check(out[5] != 0.0f && std::all_of(out.begin() + static_cast<std::ptrdiff_t>(m.releaseSamples()) + 1, out.end(), [](float v) { return v == 0.0f; }),
          "All notes off does not release a note that came on the same sample");
}

const ei::perc::test::Case cases[] = {
    {"sounds_deterministic_finite", soundsDeterministicFinite},
    {"sounds_distinct", soundsDistinct},
    {"player_split_identical", playerSplitIdentical},
    {"player_release_fade", playerReleaseFade},
    {"step_timing", stepTiming},
    {"row_mapping", rowMapping},
    {"all_eight_coexist", allEightCoexist},
    {"accent_stronger", accentStronger},
    {"live_edit_next_pass", liveEditNextPass},
    {"stop_and_restart", stopAndRestart},
    {"tempo_change", tempoChange},
    {"midi_note_rows", midiNoteRows},
    {"output_limit", outputLimit},
    {"pattern_text", patternText},
    {"block_sizes", blockSizes},
    {"prepare_rates", prepareRates},
    {"midi_bytes", midiBytes},
    {"host_clock", hostClock},
    {"host_jumps_and_stop", hostJumpsAndStop},
    {"host_note_on_first_sample", hostNoteOnFirstSample},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
