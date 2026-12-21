// SPDX-License-Identifier: MIT
// The master effects: exact bypass, distortion, stereo-linked compression, their order, and silence.
#include "DrumMachine.h"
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
constexpr double pi = 3.141592653589793, rate = 48000.0;

struct Stereo {
    Audio left, right;
    bool operator==(const Stereo& o) const { return left == o.left && right == o.right; }
};

MasterSettings settings(std::initializer_list<std::pair<MasterControl, int>> list) {
    MasterSettings s;
    for (const auto& [c, v] : list) s.set(c, v);
    check(isValid(s), "test setup: a master control is out of range");
    return s;
}

Stereo process(MasterBus& bus, Stereo x, const MasterSettings& s, std::uint32_t block = 512) {
    for (std::size_t at = 0; at < x.left.size();) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x.left.size() - at));
        float* const out[2] = {x.left.data() + at, x.right.data() + at};
        bus.process(out, 2, n, s);
        at += n;
    }
    return x;
}
Stereo process(const Stereo& x, const MasterSettings& s, std::uint32_t block = 512, double sampleRate = rate) {
    MasterBus bus;
    bus.prepare(sampleRate);
    return process(bus, x, s, block);
}

Audio sine(double hz, double peak, std::size_t length) {
    Audio x(length);
    for (std::size_t i = 0; i < length; ++i) x[i] = static_cast<float>(peak * std::sin(2.0 * pi * hz * static_cast<double>(i) / rate));
    return x;
}
double peakOf(const Audio& x, std::size_t from = 0, std::size_t to = 0) {
    double p = 0.0;
    for (std::size_t i = from; i < (to ? to : x.size()); ++i) p = std::max(p, std::abs(static_cast<double>(x[i])));
    return p;
}
double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

// Level of one frequency in the last second of 'x', as a peak value.
double partial(const Audio& x, double hz) {
    double re = 0.0, im = 0.0;
    const std::size_t from = x.size() - 48000;
    for (std::size_t i = from; i < x.size(); ++i) {
        const double w = 2.0 * pi * hz * static_cast<double>(i) / rate;
        re += x[i] * std::cos(w);
        im += x[i] * std::sin(w);
    }
    return 2.0 * std::hypot(re, im) / 48000.0;
}

Pattern kit() {
    Pattern p = starterPattern();
    p.shape[3].set(Control::filter, highPass);
    p.shape[0].set(Control::drive, 40);
    return p;
}
Stereo play(const Pattern& p, std::size_t length, std::uint32_t block) {
    const SharedPattern shared(p);
    DrumMachine m;
    m.play();
    Stereo x{Audio(length), Audio(length)};
    for (std::size_t at = 0; at < length;) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, length - at));
        float* const out[2] = {x.left.data() + at, x.right.data() + at};
        m.render(out, 2, n, shared);
        at += n;
    }
    return x;
}

// Both effects off: no sample changes, whatever their other controls say, and again after they were on.
void bypassIsExact() {
    const Stereo in{sine(220, 0.9, 48000), sine(3100, 0.3, 48000)};
    const auto off = settings({{MasterControl::drive, 100}, {MasterControl::threshold, -40}, {MasterControl::makeup, 18}});
    check(process(in, MasterSettings{}) == in && process(in, off) == in, "a bypassed effect changes the sound");

    auto on = off;
    on.set(MasterControl::distortion, 1);
    on.set(MasterControl::compressor, 1);
    MasterBus bus;
    bus.prepare(rate);
    process(bus, in, on);
    const auto after = process(bus, in, off);
    for (std::size_t i = 481; i < in.left.size(); ++i)
        check(after.left[i] == in.left[i] && after.right[i] == in.right[i], "the sound is not the original again 10 ms after switching off");
    check(after.left != in.left, "test setup: switching off did not fade");

    // Switched on again, the compressor starts afresh: what it did before the bypass is forgotten.
    const auto slow = settings({{MasterControl::compressor, 1}, {MasterControl::threshold, -40}, {MasterControl::release, 1000}});
    const auto idle = settings({{MasterControl::threshold, -40}, {MasterControl::release, 1000}});
    const Stereo quiet{sine(220, 0.001, 4800), sine(220, 0.001, 4800)};
    MasterBus used, unused;
    used.prepare(rate);
    unused.prepare(rate);
    process(used, in, slow);
    check(used.reductionDb() > 10.0, "test setup: the compressor does not work");
    process(used, quiet, idle);
    process(unused, quiet, idle);
    check(process(used, quiet, slow) == process(unused, quiet, slow), "the compressor goes on from before the bypass");

    auto edited = kit();
    edited.master = off;
    const auto dry = play(kit(), 90000, 256);
    check(play(edited, 90000, 256) == dry && dry.left == dry.right && peakOf(dry.left) > 0.1, "the kit does not pass a bypassed master unchanged");
}

// The distortion against its own formula on slow material, its harmonics, and its level.
void distortionCurve() {
    double worst = 0.0;
    for (int drive : {1, 40, 70, 100}) {
        const double g = drive * drive * 0.0001 * 12.0;
        const Stereo in{sine(10, 0.4, 96000), sine(10, 0.05, 96000)};
        const auto out = process(in, settings({{MasterControl::distortion, 1}, {MasterControl::drive, drive}}));
        for (std::size_t i = 1; i < in.left.size(); ++i)
            for (const auto& [x, y] : {std::pair{&in.left, &out.left}, std::pair{&in.right, &out.right}}) {
                const double middle = 0.5 * (static_cast<double>((*x)[i]) + (*x)[i - 1]);
                worst = std::max(worst, std::abs((*y)[i] - 0.4 * std::tanh(g * middle / 0.4) / std::tanh(g)));
            }
        check(peakOf(out.left) <= 0.4 + 1.0e-6, "the distortion raises a full-scale peak");
    }
    std::cout << "  largest difference from the tanh curve " << worst << '\n';
    check(worst < 2.0e-5, "the distortion does not follow its curve");

    const Stereo tone{sine(1000, 0.4, 96000), sine(1000, 0.4, 96000)};
    const double mild = partial(process(tone, settings({{MasterControl::distortion, 1}, {MasterControl::drive, 20}})).left, 3000);
    const double strong = partial(process(tone, settings({{MasterControl::distortion, 1}, {MasterControl::drive, 100}})).left, 3000);
    std::cout << "  third harmonic at drive 20: " << db(mild / 0.4) << " dB, at 100: " << db(strong / 0.4) << " dB\n";
    check(mild > 1.0e-4 && strong > 10.0 * mild, "more drive does not add more harmonics");

    // 9.3 kHz: its 5th harmonic would fold back to 1.5 kHz. Compare with plain tanh at the same drive.
    const Stereo high{sine(9300, 0.4, 96000), sine(9300, 0.4, 96000)};
    const auto out = process(high, settings({{MasterControl::distortion, 1}, {MasterControl::drive, 100}})).left;
    Audio plain(high.left.size());
    for (std::size_t i = 0; i < plain.size(); ++i) plain[i] = static_cast<float>(0.4 * std::tanh(12.0 * high.left[i] / 0.4) / std::tanh(12.0));
    const double folded = db(partial(out, 1500) / partial(plain, 1500));
    std::cout << "  folded 5th harmonic against plain tanh: " << folded << " dB\n";
    check(folded < -15.0, "the distortion folds harmonics back as strongly as plain tanh");
}

// Steady tones: the level above the threshold shrinks by the ratio; below it nothing happens but the makeup.
void compressorCurve() {
    double worst = 0.0;
    for (int ratio : {20, 40, 200})
        for (int threshold : {-30, -18})
            for (double level : {-45.0, -12.0, -3.0}) {
                // A square wave has one constant peak, so the result is the curve itself.
                Audio x(96000);
                for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(std::pow(10.0, level / 20.0) * (i / 24 % 2 ? -1 : 1));
                const auto out = process({x, x}, settings({{MasterControl::compressor, 1}, {MasterControl::threshold, threshold},
                                                          {MasterControl::ratio, ratio}, {MasterControl::makeup, 5}})).left;
                const double wanted = (level > threshold + 3 ? threshold + (level - threshold) * 10.0 / ratio : level) + 5.0;
                worst = std::max(worst, std::abs(db(std::abs(out.back())) - wanted));
            }
    std::cout << "  largest difference from the static curve " << worst << " dB\n";
    check(worst < 0.01, "the compressor does not follow threshold, ratio and makeup");
}

// F02. At ratio 4:1 the 6 dB soft knee reduces a tone at threshold by 0.5625 dB.
void softKnee() {
    const auto s = settings({{MasterControl::compressor, 1}, {MasterControl::threshold, -18},
                            {MasterControl::ratio, 40}, {MasterControl::makeup, 0}});
    for (const auto& [over, expected] : {std::pair{-3.0, 0.0}, {-2.0, 0.0625}, {0.0, 0.5625}, {2.0, 1.5625}, {3.0, 2.25}}) {
        const double level = -18.0 + over;
        const Audio x(48000, static_cast<float>(std::pow(10.0, level / 20.0)));
        const auto out = process({x, x}, s);
        const double measured = level - db(out.left.back());
        std::cout << "  knee at " << over << " dB: " << measured << " dB reduction\n";
        check(std::abs(measured - expected) < 0.001, "F02 6 dB compressor knee");
    }
}

// A step in level: the reduction reaches 63% in the attack time, and falls to 37% in the release time.
void compressorTiming() {
    for (int attackMs : {5, 50})
        for (int releaseMs : {100, 400}) {
            const auto s = settings({{MasterControl::compressor, 1}, {MasterControl::threshold, -30}, {MasterControl::ratio, 200},
                                     {MasterControl::attack, attackMs * 10}, {MasterControl::release, releaseMs}});
            MasterBus bus;
            bus.prepare(rate);
            const auto loud = [&](std::size_t n, float v) { const Audio x(n, v); process(bus, {x, x}, s, 1); return bus.reductionDb(); };
            loud(960, 0.0f);
            const double full = 0.95 * (30.0 - 6.0206);
            const double attacked = loud(static_cast<std::size_t>(attackMs) * 48, 0.5f) / full;
            const double settled = loud(96000, 0.5f);
            const double released = loud(static_cast<std::size_t>(releaseMs) * 48, 0.0f) / settled;
            std::cout << "  attack " << attackMs << " ms reaches " << attacked << ", release " << releaseMs << " ms leaves " << released << '\n';
            check(std::abs(attacked - 0.632) < 0.01, "the attack time is wrong");
            check(std::abs(settled - full) < 0.01, "the compressor does not settle");
            check(released > 0.36 && released < (attackMs == 5 ? 0.40 : 0.62), "the release time is wrong");
        }
}

// Both channels get the same gain, set by the louder one, so the stereo image stays put.
void stereoLinked() {
    const auto s = settings({{MasterControl::compressor, 1}, {MasterControl::threshold, -30}, {MasterControl::makeup, 0}});
    const Audio loud = sine(150, 0.8, 24000), quiet = sine(150, 0.01, 24000);
    const auto linked = process({loud, quiet}, s), swapped = process({quiet, loud}, s);
    for (std::size_t i = 0; i < loud.size(); ++i)
        if (std::abs(loud[i]) > 0.01f)
            check(std::abs(linked.left[i] / loud[i] - linked.right[i] / quiet[i]) < 1.0e-5, "the channels get different gains");
    check(swapped.left == linked.right && swapped.right == linked.left, "the two channels are not treated alike");
    check(db(peakOf(linked.right, 12000) / 0.01) < -10.0, "the loud channel does not turn the quiet one down");
    const auto alone = process({quiet, quiet}, s);
    check(alone.left == quiet, "a channel under the threshold changes on its own");
}

// Distortion feeds the compressor, not the other way round.
void distortionComesFirst() {
    const Stereo in{sine(200, 0.15, 48000), sine(200, 0.15, 48000)};
    const auto dist = settings({{MasterControl::distortion, 1}, {MasterControl::drive, 90}});
    const auto comp = settings({{MasterControl::compressor, 1}});
    auto both = dist;
    both.set(MasterControl::compressor, 1);
    check(process(in, both) == process(process(in, dist), comp), "the two effects together are not distortion, then compression");
    check(!(process(in, both) == process(process(in, comp), dist)), "test setup: the order makes no difference");
}

// Any block size, with both effects on: the same samples.
void blockSizes() {
    auto p = kit();
    p.master = settings({{MasterControl::distortion, 1}, {MasterControl::drive, 60}, {MasterControl::compressor, 1}, {MasterControl::makeup, 6}});
    const auto whole = play(p, 60000, 60000);
    for (std::uint32_t block : {1u, 63u, 256u, 4096u}) check(play(p, 60000, block) == whole, "the sound depends on the block size");
    check(!(whole == play(kit(), 60000, 60000)), "the effects do nothing to the kit");
}

// Switching an effect or turning its controls never jumps.
void switchingGlides() {
    const Stereo in{sine(60, 0.35, 4800), sine(60, 0.35, 4800)};
    const auto biggestStep = [](const Audio& x) { double d = 0.0; for (std::size_t i = 1; i < x.size(); ++i) d = std::max(d, std::abs(static_cast<double>(x[i]) - x[i - 1])); return d; };
    const auto on = settings({{MasterControl::distortion, 1}, {MasterControl::compressor, 1}, {MasterControl::drive, 5}});
    auto turned = on;
    turned.set(MasterControl::drive, 50);
    turned.set(MasterControl::makeup, 6);
    for (const auto& [from, to] : {std::pair{MasterSettings{}, on}, std::pair{on, MasterSettings{}}, std::pair{on, turned}, std::pair{turned, on}}) {
        MasterBus bus;
        bus.prepare(rate);
        process(bus, in, from);
        auto x = process(bus, in, to); // the sine starts at zero again, so switch a quarter period later
        MasterBus again;
        again.prepare(rate);
        Stereo first{Audio(in.left.begin(), in.left.begin() + 200), Audio(in.left.begin(), in.left.begin() + 200)};
        Stereo rest{Audio(in.left.begin() + 200, in.left.end()), Audio(in.left.begin() + 200, in.left.end())};
        process(again, in, from);
        const auto a = process(again, first, from), b = process(again, rest, to);
        const double join = std::abs(static_cast<double>(b.left.front()) - a.left.back());
        const double steady = std::max(biggestStep(process(in, from).left), biggestStep(process(in, to).left));
        std::cout << "  step at the switch " << join << ", steepest in the steady sound " << steady << '\n';
        check(join < 1.5 * steady && biggestStep(b.left) < 1.5 * steady, "switching or turning a control jumps");
    }
}

// No tail: silence in is silence out at once, and Stop and All Sound Off stay immediate with both effects on.
void silenceAndStop() {
    const auto on = settings({{MasterControl::distortion, 1}, {MasterControl::drive, 100}, {MasterControl::compressor, 1}, {MasterControl::makeup, 18}});
    MasterBus bus;
    bus.prepare(rate);
    process(bus, {sine(90, 0.9, 9000), sine(90, 0.9, 9000)}, on);
    const auto after = process(bus, {Audio(9000), Audio(9000)}, on);
    check(peakOf(after.left, 1) == 0.0 && peakOf(after.right, 1) == 0.0, "an effect keeps sounding after its input");

    for (bool soundOff : {false, true}) {
        auto p = kit();
        p.master = on;
        const SharedPattern shared(p);
        DrumMachine m;
        m.play();
        Audio out(4000);
        m.render(out.data(), 4000, shared);
        check(std::abs(out.back()) > 0.0f, "test setup: nothing sounds");
        if (soundOff) m.silenceAll();
        m.stop();
        m.render(out.data(), 4000, shared);
        const std::size_t quietFrom = soundOff ? 0 : m.releaseSamples() + 1;
        check(peakOf(out, quietFrom) == 0.0, soundOff ? "All Sound Off is not immediate" : "Stop takes longer than its fade");
    }
}

void extremesStayFinite() {
    for (double sampleRate : {8000.0, 44100.0, 192000.0})
        for (int corner = 0; corner < 64; ++corner) {
            MasterSettings s;
            s.set(MasterControl::distortion, 1);
            s.set(MasterControl::compressor, 1);
            for (int c = 0; c < 6; ++c) {
                const auto id = static_cast<MasterControl>(c == 0 ? 1 : c + 2);
                s.set(id, corner >> c & 1 ? info(id).high : info(id).low);
            }
            Stereo x{sine(70, 8.0, 6000), sine(7000, 1.0e-6, 6000)};
            x.left[100] = -20.0f;
            for (const auto& out : {process(x, s, 64, sampleRate)})
                for (std::size_t i = 0; i < x.left.size(); ++i)
                    check(std::isfinite(out.left[i]) && std::isfinite(out.right[i]) && std::abs(out.left[i]) <= 20.0f * 7.95f, "an extreme setting is not finite or bounded");
        }
}

constexpr ei::perc::test::Case cases[] = {
    {"bypass_is_exact", bypassIsExact},
    {"distortion_curve", distortionCurve},
    {"compressor_curve", compressorCurve},
    {"soft_knee", softKnee},
    {"compressor_timing", compressorTiming},
    {"stereo_linked", stereoLinked},
    {"distortion_comes_first", distortionComesFirst},
    {"block_sizes", blockSizes},
    {"switching_glides", switchingGlides},
    {"silence_and_stop", silenceAndStop},
    {"extremes_stay_finite", extremesStayFinite},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
