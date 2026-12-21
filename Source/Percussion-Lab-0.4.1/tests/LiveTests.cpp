// SPDX-License-Identifier: MIT
#include "LiveState.h"
#include "DrumMachine.h"
#include "TestMain.h"
#include <algorithm>
#include <cmath>
#include <vector>

using namespace ei::perc;
using test::check;
namespace {
using Audio = std::vector<float>;
constexpr int bar = 76800;

void snapshot() {
    SharedPattern current{starterPattern()};
    Performance live;
    Snapshot saved{current.load(), rowBit(4)};
    current.tempoBpm.store(184);
    current.note[0].store(96);
    current.sound[0].store(4);
    check(live.queuedReturn.queue(saved) && !live.queuedReturn.queue(saved), "only one pending slot");
    check(live.queuedReturn.apply(current, live.muted), "missing recall");
    saved.kit.tempoBpm = 184;
    saved.kit.note[0] = 96;
    check(current.load() == saved.kit && live.muted.load() == rowBit(4), "recall scope");
    check(!live.queuedReturn.apply(current, live.muted), "repeated recall");
    check(live.queuedReturn.queue(saved) && live.queuedReturn.cancel() && !live.queuedReturn.pending(), "cancel");
}

struct Fixture {
    DrumMachine synth;
    Performance live;
    SharedPattern pattern;
    Fixture() {
        synth.prepare(48000);
        pattern.tempoBpm.store(150);
    }
    Audio run(int n) {
        Audio left(static_cast<std::size_t>(n)), right(left.size());
        float* data[] = { left.data(), right.data() };
        synth.render(data, 2, static_cast<std::uint32_t>(n), pattern, live);
        check(left == right, "stereo");
        return left;
    }
};
bool silent(const Audio& x) { return std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; }); }

void mute() {
    for (int r = 0; r < rowCount; ++r) {
        const auto i = static_cast<std::size_t>(r);
        Fixture a, b;
        a.pattern.steps[i][0].store(static_cast<std::uint8_t>(Step::hit));
        a.live.muted.store(rowBit(r));
        a.synth.play();
        check(silent(a.run(1000)), "muted step audible");
        a.live.muted.store(0);
        a.run(1);
        a.live.muted.store(rowBit(r));
        for (auto* f : {&a, &b}) f->synth.noteOn(defaultNotes[i], 110, f->pattern);
        auto x = a.run(1000);
        check(x == b.run(1000) && !silent(x), "same-sample MIDI must survive mute");
        a.live.muted.store(0);
        a.synth.noteOn(defaultNotes[i], 110, a.pattern);
        a.run(16);
        a.live.muted.store(rowBit(r));
        a.run(96);
        check(silent(a.run(4096)), "new mute left an old tail");
    }
}

void output() {
    Fixture a, b;
    a.live.outputDb.store(-12);
    a.run(12000);
    b.run(12000);
    for (auto* f : {&a, &b}) f->synth.noteOn(36, 110, f->pattern);
    const auto trim = a.run(4800), normal = b.run(4800);
    check(!silent(normal), "empty trim control");
    for (std::size_t i = 0; i < trim.size(); ++i)
        check(std::abs(trim[i] - normal[i] * std::pow(10.0, -0.6)) < 1.e-7, "incorrect output gain");
    a.live.outputDb.store(minOutputDb);
    a.run(12000);
    a.synth.noteOn(36, 127, a.pattern);
    check(silent(a.run(4800)), "output minimum must be silent");
}

void downbeat() {
    // At 150 BPM, compare a split at 01 against one render spanning it. Use both master processors.
    for (bool on : {false, true}) {
        Fixture queued, direct;
        auto initial = starterPattern();
        initial.tempoBpm = 150;
        initial.master.set(MasterControl::compressor, on);
        initial.master.set(MasterControl::distortion, on);
        auto target = initial;
        target.steps[0][0] = Step::rest;
        target.steps[1][0] = Step::accent;
        target.sound[1] = 4;
        target.shape[1].set(Control::level, -6);
        target.master.set(MasterControl::compressor, !on);
        target.master.set(MasterControl::distortion, !on);
        for (auto* f : {&queued, &direct}) {
            f->pattern.store(initial);
            f->synth.play();
            f->run(bar - 59);
        }
        check(queued.live.queuedReturn.queue({target, rowBit(3)}), "failed to queue");
        Audio reference = direct.run(59);
        direct.pattern.store(target);
        direct.live.muted.store(rowBit(3));
        const auto tail = direct.run(12000);
        reference.insert(reference.end(), tail.begin(), tail.end());
        const auto result = queued.run(12059);
        check(queued.live.queuedReturn.appliedCount() == 1 && queued.live.muted.load() == rowBit(3), "missing downbeat recall");
        check(queued.pattern.load() == target && result == reference && !silent(reference), "kit or master switched at wrong sample");
    }
}
const test::Case cases[] = {{"snapshot", snapshot}, {"mute", mute}, {"output", output}, {"downbeat", downbeat}};
}
int main(int argc, char** argv) { return test::runCases(cases, argc, argv); }
