// SPDX-License-Identifier: MIT
// Per-voice shaping: neutral exactness, each control on its own, and isolation between rows.
#include "DrumKit.h"
#include "DrumMachine.h"
#include "SamplePlayer.h"
#include "TestMain.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace ei::perc;
using ei::perc::test::check;
using Audio = std::vector<float>;
using Settings = std::vector<std::pair<Control, int>>;
constexpr double pi = 3.141592653589793;

VoiceShape shaped(const Settings& settings) {
    VoiceShape s;
    for (const auto& [c, v] : settings) s.set(c, v);
    check(isValid(s), "test setup: a control is out of range");
    return s;
}

Audio sine(double hz, std::size_t length, double rate = 48000.0, double peak = 0.2) {
    Audio x(length);
    for (std::size_t i = 0; i < length; ++i) x[i] = static_cast<float>(peak * std::sin(2.0 * pi * hz * static_cast<double>(i) / rate));
    return x;
}

Audio play(const Audio& sample, const VoiceShape& shape, std::size_t total, std::uint32_t block = 512, double rate = 48000.0, float gain = 1.0f) {
    SamplePlayer p;
    p.prepare(rate);
    p.setShape(shape);
    p.trigger(sample.data(), static_cast<std::uint32_t>(sample.size()), gain);
    Audio out(total, 0.0f);
    for (std::size_t at = 0; at < total;) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, total - at));
        p.renderAdd(out.data() + at, n);
        at += n;
    }
    return out;
}

double rms(const Audio& x, std::size_t from, std::size_t to) {
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i) sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(to - from));
}
double peakOf(const Audio& x) {
    double p = 0.0;
    for (float v : x) p = std::max(p, std::abs(static_cast<double>(v)));
    return p;
}
double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

// Steady gain in dB through the filter for a sine at 'hz'.
double gainAt(double hz, const VoiceShape& s) {
    const auto x = sine(hz, 48000);
    return db(rms(play(x, s, x.size()), 24000, 48000) / rms(x, 24000, 48000));
}

const Settings busy{{Control::filter, lowPass}, {Control::cutoff, 900}, {Control::resonance, 80}, {Control::envelopeAmount, 36},
                    {Control::envelopeDecay, 90}, {Control::drive, 60}, {Control::decay, 300}, {Control::level, -3},
                    {Control::lfoTarget, lfoPitch}, {Control::lfoRate, 730}, {Control::lfoDepth, 70}};

void neutralIsExact() {
    const auto x = sine(997.0, 9001);
    Audio want(12000, 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) want[i] = x[i] * 0.6f;
    check(play(x, VoiceShape{}, want.size(), 512, 48000.0, 0.6f) == want, "a neutral voice is not exactly sample * gain");
    const auto idle = shaped({{Control::cutoff, 90}, {Control::resonance, 100}, {Control::envelopeAmount, 60}, {Control::envelopeDecay, 5},
                              {Control::lfoRate, 2000}, {Control::lfoDepth, 100}});
    check(play(x, idle, want.size(), 512, 48000.0, 0.6f) == want, "filter or LFO settings are heard while the filter and LFO are off");
}

void blockSplits() {
    const auto x = sine(440.0, 15000);
    for (const int target : {lfoOff, lfoCutoff, lfoPitch}) {
        auto s = shaped(busy);
        s.set(Control::lfoTarget, target);
        const auto want = play(x, s, 40000, 40000);
        for (const std::uint32_t block : {1u, 7u, 16u, 17u, 64u, 513u})
            check(play(x, s, 40000, block) == want, "blocks of " + std::to_string(block) + " change the output");
    }
}

void filterModes() {
    for (const int hz : {200, 1000, 4000}) {
        const auto at = [&](int mode, double ratio) { return gainAt(hz * ratio, shaped({{Control::filter, mode}, {Control::cutoff, hz}})); };
        check(at(lowPass, 1.0 / 16) > -1.0 && at(lowPass, 4.0) < -20.0, "low-pass does not pass lows and cut highs at " + std::to_string(hz));
        check(at(highPass, 4.0) > -1.5 && at(highPass, 1.0 / 16) < -40.0, "high-pass does not pass highs and cut lows at " + std::to_string(hz));
        check(std::abs(at(bandPass, 1.0)) < 0.5 && at(bandPass, 1.0 / 16) < -15.0 && at(bandPass, 4.0) < -5.0,
              "band-pass does not pass its centre and cut both sides at " + std::to_string(hz));
    }
}

void resonancePeaks() {
    const auto at = [](int resonance) { return gainAt(1000, shaped({{Control::filter, lowPass}, {Control::cutoff, 1000}, {Control::resonance, resonance}})); };
    const double flat = at(0), half = at(50), full = at(100);
    const double low = gainAt(62.5, shaped({{Control::filter, lowPass}, {Control::cutoff, 1000}, {Control::resonance, 100}}));
    const double centre = gainAt(1000, shaped({{Control::filter, bandPass}, {Control::cutoff, 1000}, {Control::resonance, 100}}));
    std::cout << "  low-pass gain at the cutoff: " << flat << ", " << half << ", " << full << " dB at resonance 0, 50, 100; far below it at 100: " << low
              << " dB; band-pass centre at 100: " << centre << " dB\n";
    check(std::abs(flat + 6.0) < 0.5 && half > flat + 3.0 && std::abs(full - 11.3) < 0.5, "resonance does not raise the cutoff from -6 to +11 dB");
    check(std::abs(low + 8.7) < 0.5 && std::abs(centre - 8.7) < 0.5, "resonance does not lower the passband or raise the band-pass centre by 9 dB");
}

void filterEnvelope() {
    const auto x = sine(4000.0, 48000);
    const Settings base{{Control::filter, lowPass}, {Control::cutoff, 250}, {Control::envelopeDecay, 400}};
    auto with = base;
    with.push_back({Control::envelopeAmount, 60});
    const auto still = play(x, shaped(base), x.size()), swept = play(x, shaped(with), x.size());
    check(rms(swept, 480, 1440) > 10.0 * rms(still, 480, 1440), "the filter envelope does not open the filter at the trigger");
    check(std::abs(db(rms(swept, 40000, 48000) / rms(still, 40000, 48000))) < 0.2, "the filter envelope does not fall back to the cutoff");
    // It shapes brightness only: a low tone keeps its loudness through the sweep.
    const auto low = sine(20.0, 48000);
    check(std::abs(db(rms(play(low, shaped(with), low.size()), 0, 4800) / rms(low, 0, 4800))) < 1.5, "the filter envelope changes the amplitude");
}

void amplitudeDecay() {
    const Audio flat(48000, 0.2f);
    for (const int ms : {20, 100, 500}) {
        const auto out = play(flat, shaped({{Control::decay, ms}}), flat.size());
        const auto end = static_cast<std::size_t>(ms * 48);
        check(std::abs(out[0] - 0.2f) < 1.0e-6f && std::abs(db(out[end / 2] / 0.2) + 30.0) < 0.1 && std::abs(db(out[end] / 0.2) + 60.0) < 0.1,
              "amp decay " + std::to_string(ms) + " ms does not fall 60 dB in that time");
    }
    // Independent of the filter envelope: the two scale separately.
    const auto x = sine(300.0, 24000);
    auto s = shaped({{Control::filter, lowPass}, {Control::cutoff, 800}, {Control::envelopeAmount, 24}, {Control::envelopeDecay, 150}});
    const auto filtered = play(x, s, x.size());
    s.set(Control::decay, 100);
    const auto both = play(x, s, x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        check(std::abs(both[i] - filtered[i] * std::exp(-6.907755278982137 * static_cast<double>(i) / 4800.0)) < 1.0e-6, "amp decay changes the filter envelope");
}

void overdrive() {
    const auto x = sine(200.0, 24000);
    double last = rms(x, 0, 24000);
    for (const int drive : {20, 50, 100}) {
        const auto out = play(x, shaped({{Control::drive, drive}}), x.size());
        const double now = rms(out, 0, 24000);
        check(now > last * 1.01, "overdrive " + std::to_string(drive) + " is not denser than the setting below it");
        check(peakOf(out) <= 0.2001, "overdrive raises the peak of a full-scale sound");
        last = now;
    }
}

void levelControl() {
    const auto x = sine(200.0, 9600);
    check(std::abs(db(peakOf(play(x, shaped({{Control::level, 6}}), x.size())) / 0.2) - 6.0) < 0.01, "level +6 dB is wrong");
    check(std::abs(db(peakOf(play(x, shaped({{Control::level, -12}}), x.size())) / 0.2) + 12.0) < 0.01, "level -12 dB is wrong");
    check(peakOf(play(x, shaped({{Control::level, silentLevel}}), x.size())) == 0.0, "the lowest level is not silent");
}

void lfoTargets() {
    const auto x = sine(500.0, 48000);
    const Settings filter{{Control::filter, lowPass}, {Control::cutoff, 500}, {Control::lfoRate, 200}, {Control::lfoDepth, 100}};
    const auto with = [&](int target, int depth) {
        auto s = shaped(filter);
        s.set(Control::lfoTarget, target);
        s.set(Control::lfoDepth, depth);
        return s;
    };
    const auto still = play(x, with(lfoOff, 100), x.size());
    check(play(x, with(lfoCutoff, 0), x.size()) == still && play(x, with(lfoPitch, 0), x.size()) == still, "an LFO at depth 0 is heard");
    // 2 Hz: the first quarter second raises the target, the second lowers it.
    const auto cutoff = play(x, with(lfoCutoff, 100), x.size());
    check(rms(cutoff, 4000, 8000) > 1.5 * rms(still, 4000, 8000) && rms(cutoff, 16000, 20000) < 0.5 * rms(still, 16000, 20000),
          "the LFO does not move the cutoff both ways");
    const auto crossings = [](const Audio& a, std::size_t from, std::size_t to) {
        int n = 0;
        for (std::size_t i = from + 1; i < to; ++i) n += a[i - 1] < 0.0f && a[i] >= 0.0f;
        return n;
    };
    auto pitch = shaped({{Control::lfoTarget, lfoPitch}, {Control::lfoRate, 200}, {Control::lfoDepth, 100}});
    const auto bent = play(x, pitch, x.size());
    const int up = crossings(bent, 4000, 8000), down = crossings(bent, 16000, 20000), plain = crossings(x, 4000, 8000);
    std::cout << "  cycles per 4000 samples: up " << up << ", unmodulated " << plain << ", down " << down << '\n';
    check(up > plain * 1.8 && up <= plain * 2.05 && down < plain * 0.56 && down >= plain * 0.48, "the LFO does not bend pitch one octave each way");
}

// The filter envelope starts again on every hit, also on one that comes before it has fallen.
void filterEnvelopeRestarts() {
    const auto x = sine(4000.0, 48000);
    SamplePlayer p;
    p.prepare(48000.0);
    p.setShape(shaped({{Control::filter, lowPass}, {Control::cutoff, 250}, {Control::envelopeAmount, 60}, {Control::envelopeDecay, 400}}));
    const auto hit = [&](std::size_t length) {
        p.trigger(x.data(), static_cast<std::uint32_t>(x.size()), 1.0f);
        Audio out(length, 0.0f);
        p.renderAdd(out.data(), static_cast<std::uint32_t>(length));
        return out;
    };
    const auto first = hit(24000), early = hit(4000), late = hit(24000);
    check(rms(first, 0, 2000) > 10.0 * rms(first, 20000, 22000), "test setup: the envelope does not fall");
    check(std::equal(early.begin(), early.end(), first.begin()) && late == first, "the filter envelope does not restart at every hit");
}

// The LFO restarts on every hit (PROJECT MANAGER, 03:38), so hits of one strength in a bar are the same.
void lfoTiming() {
    Pattern p;
    for (int s = 0; s < stepCount; s += 4) p.steps[3][static_cast<std::size_t>(s)] = Step::hit;
    p.shape[3] = shaped({{Control::lfoTarget, lfoPitch}, {Control::lfoRate, 130}, {Control::lfoDepth, 100}});
    const SharedPattern shared(p);
    DrumMachine m;
    const auto render = [&](std::uint32_t count) { Audio out(count); m.render(out.data(), count, shared); return out; };
    m.play();
    const auto first = render(96000);
    for (const std::ptrdiff_t hit : {24000, 48000, 72000})
        check(std::equal(first.begin(), first.begin() + 24000, first.begin() + hit), "the LFO does not restart at every hit");
    m.stop();
    render(12345);
    m.play();
    check(render(96000) == first, "a second Play does not sound like the first");
}

// A control moved while its voice sounds glides there; it does not jump.
void movingControlsGlide() {
    const Audio flat(9600, 0.1f);
    for (const auto& [control, value] : Settings{{Control::level, silentLevel}, {Control::level, 6}, {Control::drive, 100}}) {
        VoiceShape shape;
        SamplePlayer p;
        p.prepare(48000.0);
        p.setShape(shape);
        p.trigger(flat.data(), 9600, 1.0f);
        Audio out(9600, 0.0f);
        p.renderAdd(out.data(), 1000);
        shape.set(control, value);
        p.setShape(shape);
        p.renderAdd(out.data() + 1000, 8000);
        double jump = 0.0;
        for (std::size_t i = 1000; i < 9000; ++i) jump = std::max(jump, std::abs(static_cast<double>(out[i]) - out[i - 1]));
        std::cout << "  " << info(control).name << " to " << value << ": largest step " << jump << ", from " << out[999] << " to " << out[8999] << '\n';
        check(std::abs(out[8999] - out[999]) > 0.05f, std::string("test setup: ") + info(control).name + " did not move the output");
        check(jump < 0.01, std::string(info(control).name) + " jumps while the voice sounds");
    }
}

// The panel dims the controls that isHeard() says do nothing. Each really does nothing, and every other is heard.
void dimmedControls() {
    const auto x = sine(700.0, 12000);
    for (const int filter : {filterOff, lowPass})
        for (const int target : {lfoOff, lfoCutoff, lfoPitch})
            for (const int amount : {0, 24}) {
                const auto base = shaped({{Control::filter, filter}, {Control::cutoff, 900}, {Control::envelopeAmount, amount}, {Control::lfoTarget, target}});
                const auto before = play(x, base, 14000);
                for (int c = 0; c < controlCount; ++c) {
                    const auto control = static_cast<Control>(c);
                    if (control == Control::filter || control == Control::lfoTarget) continue;
                    auto moved = base;
                    moved.set(control, base.get(control) == info(control).low ? info(control).high : info(control).low);
                    check((play(x, moved, 14000) != before) == isHeard(base, control),
                          std::string(info(control).name) + (isHeard(base, control) ? " is lit but does nothing" : " is dimmed but is heard"));
                }
            }
}

void releaseAndRetrigger() {
    const auto x = sine(60.0, 4800);
    const auto s = shaped({{Control::filter, lowPass}, {Control::cutoff, 60}, {Control::resonance, 100}});
    const auto ring = play(x, s, 96000);
    check(rms(ring, 4900, 6000) > 0.01, "a resonant filter is cut off when the sample ends");
    check(std::all_of(ring.begin() + 90000, ring.end(), [](float v) { return v == 0.0f; }), "the filter's ring never ends");
    for (const std::uint32_t at : {1000u, 5000u}) { // while the sample plays, and while only the filter rings
        SamplePlayer p;
        p.prepare(48000.0);
        p.setShape(s);
        p.trigger(x.data(), 4800, 1.0f);
        Audio out(at + 4000, 0.0f);
        p.renderAdd(out.data(), at);
        check(p.active(), "test setup: the voice already ended");
        p.release();
        p.renderAdd(out.data() + at, 1000);
        check(!p.active() && std::all_of(out.begin() + at + 96, out.begin() + at + 1000, [](float v) { return v == 0.0f; }), "release does not end in 2 ms");
        p.trigger(x.data(), 4800, 1.0f);
        p.renderAdd(out.data() + at + 1000, 3000);
        check(std::equal(out.begin() + at + 1000, out.end(), ring.begin()), "a retrigger does not start afresh");
    }
}

void extremesStayFinite() {
    const Audio loud(6000, 1.0f);
    int runs = 0;
    for (const double rate : {8000.0, 44100.0, 96000.0})
        for (const int mode : {lowPass, bandPass, highPass})
            for (const int cutoff : {20, 20000})
                for (const int amount : {-60, 60})
                    for (const int target : {lfoCutoff, lfoPitch}) {
                        const auto s = shaped({{Control::filter, mode}, {Control::cutoff, cutoff}, {Control::resonance, 100}, {Control::envelopeAmount, amount},
                                               {Control::envelopeDecay, 5}, {Control::drive, 100}, {Control::level, 6}, {Control::lfoTarget, target},
                                               {Control::lfoRate, 2000}, {Control::lfoDepth, 100}});
                        for (float v : play(loud, s, 12000, 64, rate)) check(std::isfinite(v) && std::abs(v) < 1.0f, "an extreme setting is unstable");
                        ++runs;
                    }
    std::cout << "  " << runs << " extreme settings stayed finite and under full scale\n";
}

// The tail the plugin declares to its host covers the longest one any setting can make.
void tailIsCovered() {
    DrumMachine bank;
    double longest = 0.0;
    for (int sound = 0; sound < soundCount; ++sound)
        for (const int mode : {lowPass, bandPass, highPass})
            for (const int lfoRate : {0, 10, 50, 100, 150, 200, 300, 500, 1000}) { // 0: no LFO
                SamplePlayer p;
                p.prepare(48000.0);
                p.setShape(shaped({{Control::filter, mode}, {Control::cutoff, 20}, {Control::resonance, 100}, {Control::level, 6},
                                   {Control::lfoTarget, lfoRate > 0 ? lfoPitch : lfoOff}, {Control::lfoRate, std::max(lfoRate, 10)},
                                   {Control::lfoDepth, 100}}));
                Audio block(480);
                p.trigger(bank.sound(sound).data(), static_cast<std::uint32_t>(bank.sound(sound).size()), 1.0f);
                int blocks = 0;
                for (; p.active() && blocks < 1000; ++blocks) p.renderAdd(block.data(), 480);
                longest = std::max(longest, blocks * 0.01);
            }
    std::cout << "  longest tail " << longest << " s, declared " << DrumMachine::longestTailSeconds << " s\n";
    check(longest > 1.0 && longest <= DrumMachine::longestTailSeconds, "a voice can sound longer than the declared tail");
}

// PROJECT MANAGER's voice-isolation pattern: every row on step 1, each row on a step of its own, and the
// closed hat (row 4) also between and on other rows' steps, accented on step 12.
Pattern isolationPattern() {
    static constexpr const char* rows[rowCount] = {"x.x.............", "x...x...........", "x....x..........", "x.....x..x.X...x",
                                                   "x.......x.......", "x.........x.....", "x...........x...", "x.............x."};
    Pattern p;
    p.tempoBpm = 128;
    for (std::size_t r = 0; r < rowCount; ++r) check(rowFromText(rows[r], p.steps[r]), "test setup: a bad row");
    return p;
}

Audio bar(const Pattern& p, float* peak = nullptr) {
    DrumMachine m;
    const SharedPattern shared(p);
    m.play();
    Audio out(90000);
    for (std::size_t at = 0; at < out.size(); at += 500) m.render(out.data() + at, 500, shared);
    if (peak != nullptr) *peak = m.peakBeforeLimit();
    return out;
}

void rowIsolation() {
    constexpr std::size_t hat = 3;
    auto muted = isolationPattern();
    muted.steps[hat] = {};
    const auto others = bar(muted);
    const auto neutral = bar(isolationPattern());
    const std::vector<std::pair<std::string, Settings>> changes{
        {"low-pass", {{Control::filter, lowPass}, {Control::cutoff, 3000}}},
        {"band-pass", {{Control::filter, bandPass}, {Control::cutoff, 3000}}},
        {"high-pass", {{Control::filter, highPass}, {Control::cutoff, 9000}}},
        {"filter envelope", {{Control::filter, lowPass}, {Control::cutoff, 1000}, {Control::envelopeAmount, 48}}},
        {"amp decay", {{Control::decay, 20}}},
        {"overdrive", {{Control::drive, 80}}},
        {"level -12 dB", {{Control::level, -12}}},
        {"level +6 dB", {{Control::level, 6}}},
        {"low-pass, full resonance", {{Control::filter, lowPass}, {Control::cutoff, 16000}, {Control::resonance, 100}}},
        {"band-pass, full resonance", {{Control::filter, bandPass}, {Control::cutoff, 16000}, {Control::resonance, 100}}},
        {"high-pass, full resonance", {{Control::filter, highPass}, {Control::cutoff, 16000}, {Control::resonance, 100}}},
        {"LFO on cutoff", {{Control::filter, lowPass}, {Control::cutoff, 3000}, {Control::lfoTarget, lfoCutoff}, {Control::lfoRate, 2000}}},
        {"LFO on pitch", {{Control::lfoTarget, lfoPitch}, {Control::lfoRate, 2000}, {Control::lfoDepth, 100}}}};
    for (const auto& [name, settings] : changes) {
        auto full = isolationPattern(), alone = isolationPattern(), hatMuted = muted;
        for (std::size_t r = 0; r < rowCount; ++r)
            if (r != hat) alone.steps[r] = {};
        full.shape[hat] = alone.shape[hat] = hatMuted.shape[hat] = shaped(settings);
        float peak = 0.0f;
        const auto mix = bar(full, &peak), solo = bar(alone);
        check(peak < DrumMachine::outputLimit, name + " on the closed hat drives the mix into the safety clamp");
        check(mix != neutral, name + " on the closed hat is not heard");
        check(bar(hatMuted) == others, name + " on the muted closed hat changes another row");
        double worst = 0.0;
        for (std::size_t i = 0; i < mix.size(); ++i) worst = std::max(worst, std::abs(static_cast<double>(mix[i]) - solo[i] - others[i]));
        std::cout << "  " << name << ": the other seven rows differ by at most " << worst << "; mix peak " << peak << '\n';
        check(worst < 2.0e-7, name + " on the closed hat changes the other rows in the mix");
    }
}

const ei::perc::test::Case cases[] = {
    {"neutral_is_exact", neutralIsExact}, {"block_splits", blockSplits}, {"filter_modes", filterModes},
    {"resonance_peaks", resonancePeaks}, {"filter_envelope", filterEnvelope}, {"filter_envelope_restarts", filterEnvelopeRestarts}, {"amplitude_decay", amplitudeDecay},
    {"overdrive", overdrive}, {"level_control", levelControl}, {"lfo_targets", lfoTargets},
    {"lfo_timing", lfoTiming}, {"moving_controls_glide", movingControlsGlide}, {"dimmed_controls", dimmedControls},
    {"release_and_retrigger", releaseAndRetrigger}, {"extremes_stay_finite", extremesStayFinite}, {"tail_is_covered", tailIsCovered},
    {"row_isolation", rowIsolation},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
