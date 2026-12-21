#include "Matrix.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <thread>

using namespace fm;
namespace {
int errors = 0;
void check(bool pass, const char* text) {
    std::cout << (pass ? "PASS " : "FAIL ") << text << "\n";
    if (!pass) ++errors;
}

void timing() {
    Matrix fx;
    for (int rate : {44100, 48000, 96000}) {
        Panel p;
        auto& s = p.now;
        s.output = s.patch.mix = 1;
        s.throwing = true;
        fx.prepare(rate, s);
        const int time = rate * 3 / 10;
        int first = -1;
        bool isolated = true, direct = true, gated = true;
        double darkPeak = 0, darkSum = 0;
        for (int i = 0; i < 3*time; ++i) {
            if (i == 1) { s.throwing = false; fx.set(s); }
            const float kick = i == 127 ? -.43f : 0;
            const auto v = fx.tick({i == 0 ? .50f : 0, kick});
            if (i == 0) direct &= v.left == .50f;
            if (i > 0 && v.left != 0 && first < 0) first = i;
            if (i == time) direct &= v.left == .50f;
            if (i < time) direct &= v.right == kick;
            if (i >= time) isolated &= v.right == 0;
            if (i == time + 127) gated &= v.right == 0;
            if (i >= 2*time) {
                darkSum += v.left;
                darkPeak = std::max(darkPeak, double(v.left));
            }
        }
        std::cout << rate << " Hz first " << first << ", second peak " << darkPeak
                  << ", sum " << darkSum << ", delay bytes " << fx.delayBytes() << "\n";
        check(first == time && s.samples(rate) == time, "150 BPM 3/16 exact onset");
        check(direct && isolated && gated, "dry stereo preserved and later hit excluded");
        check(darkPeak > 0 && darkPeak < .2 && std::abs(darkSum - .29) < .00001,
              "feedback repeat is attenuated and low-passed");
    }
    Settings s;
    s.patch.division = 10;
    s.bpm = 40;
    s.patch.echo = true;
    fx.prepare(48000, s);
    fx.tick({0,.5f});
    bool silent = true;
    for (int i=1; i<288000; ++i) { const auto v = fx.tick({}); silent &= !v.left && !v.right; }
    check(silent && fx.tick({}).right == .15f, "full 6 second bar at 40 BPM");
}

void controls() {
    Panel p;
    check(!p.recall() && !p.marked, "empty memory");
    p.pushEncoder();
    check(!p.now.patch.sync && p.now.patch.milliseconds == 300, "encoder to ms preserves time");
    p.now.patch.milliseconds = 290;
    p.pushEncoder();
    check(p.now.patch.sync && p.now.patch.division == 6, "nearest division");
    p.turnEncoder(200); check(p.now.bpm == 300, "upper BPM");
    p.turnEncoder(-310); check(p.now.bpm == 40, "lower BPM");
    check(!p.tap(0) && !p.tap(120) && p.tap(400) && p.now.bpm == 150
          && !p.tap(3000) && p.tap(3500) && p.now.bpm == 120, "tap debounce and restart");
    auto& s = p.now;
    check(p.tap(3700) && p.now.bpm == 300 && p.tap(5200) && p.now.bpm == 40, "Tap covers endpoints");
    p.now.bpm = 120;
    s.patch.filter = Filter::band;
    s.throwing = s.patch.driveOn = s.patch.echo = true;
    s.patch.feedback = .8f;
    s.patch.cutoff = 2500;
    p.mark();
    p.kill();
    s.patch = {};
    s.throwing = s.bypass = true;
    s.output = .6f;
    p.turnEncoder(10);
    check(p.recall() && s.patch.filter == Filter::band && s.patch.driveOn && s.patch.echo && s.patch.feedback == .8f
          && s.patch.cutoff == 2500 && s.bpm == 130 && s.output == .6f && s.bypass && !s.throwing && s.kills == 1,
          "return restores patch, excludes transport controls, level, bypass, Throw, Kill serial");
    p.kill();
    check(!s.patch.echo && !s.throwing && s.kills == 2, "Kill closes both sends");
}

void kills() {
    Matrix fx;
    Panel p;
    auto& s = p.now;
    s.patch.sync = false; s.patch.milliseconds = 20;
    s.throwing = s.patch.echo = true;
    s.patch.feedback = .96f;
    fx.prepare(48000, s);
    p.mark();
    Frame before;
    for (int i=0; i<340000; ++i) before = fx.tick({.2f, 0});
    p.kill();
    fx.set(s);
    bool dry = true, silent = true, fade = true;
    float last = before.left - .1f;
    int firstSilent = -1;
    for (int i=0; i<310000; ++i) {
        if (i == 120) { p.kill(); fx.set(s); }
        const float kick = i % 300 < 100 ? .33f : -.25f;
        const auto v = fx.tick({0,kick});
        if (v.left == 0 && firstSilent < 0) firstSilent = i;
        fade &= v.left <= last + .00001f && std::abs(v.left - last) < .005f;
        last = v.left;
        dry &= v.right == .5f * kick;
        if (i >= 240) silent &= v.left == 0;
    }
    std::cout << "Kill reached zero at sample " << firstSilent << "\n";
    check(before.left > .2f && dry && fade && silent && firstSilent == 239,
          "5 ms Kill preserves direct after wrap, repeated Kill and silence");
    p.recall(); fx.set(s);
    bool clean = true;
    for (int i=0; i<300000; ++i) { auto v = fx.tick({}); clean &= !v.left && !v.right; }
    check(clean, "Return cannot retrieve old audio");
    fx.tick({.25f,0}); p.kill(); s.throwing = true; fx.set(s); fx.tick({0,.5f});
    for (int i=1; i<960; ++i) fx.tick({});
    auto next = fx.tick({});
    check(!next.left && next.right == .15f, "immediate re-throw after Kill contains only new input");
    fx.reset(s);
    clean = true;
    for (int i=0; i<2000; ++i) { auto v = fx.tick({}); clean &= !v.left && !v.right; }
    check(clean, "source reset empties ring and filter memory");
}

void colour() {
    Settings s;
    Matrix fx;
    fx.prepare(48000, s);
    const Frame dry{.42f,-.21f};
    const auto normal = fx.tick(dry);
    s.patch.driveOn = true; fx.set(s);
    Frame driven;
    for (int i=0; i<500; ++i) driven = fx.tick(dry);
    check(normal.left == .21f && driven.left > normal.left && driven.right < normal.right, "drive gain");
    s.patch.driveOn = false; s.patch.filter = Filter::low; s.patch.cutoff = 90; fx.set(s);
    Frame filtered;
    for (int i=0; i<6000; ++i) filtered = fx.tick({i % 2 ? .4f : -.4f, 0});
    check(std::abs(filtered.left) < .001f, "filter attenuates high frequency input");
    s.patch.driveOn = true; s.patch.echo = true; s.patch.resonance = .9f; fx.set(s);
    for (int i=0; i<30000; ++i) filtered = fx.tick(dry);
    s.bypass = true; fx.set(s);
    bool smooth = true, exact = true;
    for (int i=0; i<1000; ++i) {
        const auto v = fx.tick(dry);
        smooth &= std::abs(v.left - filtered.left) < .02f;
        if (i >= 239) exact &= v.left == normal.left && v.right == normal.right;
        filtered = v;
    }
    check(smooth && exact, "smooth bypass reaches sample-identical stereo at output level");
    s.bypass = false; fx.set(s);
    smooth = true;
    for (int i=0; i<500; ++i) {
        auto v = fx.tick(dry);
        smooth &= std::abs(v.left - filtered.left) < .02f;
        filtered = v;
    }
    check(smooth && filtered.left > normal.left, "bypass release crossfades back to processed path");
}

void modes() {
    Matrix fx;
    Settings s;
    s.patch.cutoff = 1000;
    s.patch.resonance = .5;
    s.output = 1;
    fx.prepare(48000, s);
    for (auto mode : {Filter::low, Filter::band, Filter::high, Filter::off}) {
        for (int i=0;i<2000;++i) fx.tick({.2f,0});
        float last = fx.tick({.2f,0}).left;
        s.patch.filter = mode;
        fx.set(s);
        bool smooth = true;
        for (int i=0;i<500;++i) {
            float v=fx.tick({.2f,0}).left;
            smooth &= std::abs(v-last) < .002f;
            last = v;
        }
        check(smooth, "mode switch 5 ms crossfade");
        auto gain = [&](double frequency) {
            double sum = 0;
            for (int i=0;i<9600;++i) {
                const auto v = fx.tick({.1f*float(std::sin(6.28318530718*frequency*i/48000)),0});
                if (i>=4800) sum += v.left*v.left;
            }
            return std::sqrt(sum/24.0);
        };
        auto bass = gain(100), mid = gain(1000), top = gain(10000);
        std::cout << "filter " << int(mode) << " gain at 100 Hz, 1 kHz, 10 kHz " << bass << " " << mid << " " << top << "\n";
        if (mode == Filter::low) check(bass>.9 && top<.02, "LP passes bass");
        if (mode == Filter::band) check(bass<.15 && top<.15 && mid>1, "BP passes mid");
        if (mode == Filter::high) check(bass<.02 && top>.9, "HP passes highs");
        if (mode == Filter::off) check(bass>.99 && mid>.99 && top>.99, "Off passes dry");
    }
}
void stress() {
    Matrix fx;
    Settings s;
    s.patch.filter = Filter::high;
    s.patch.driveOn = s.patch.echo = true;
    s.patch.feedback = 100;
    s.patch.resonance = 1;
    s.patch.sync = false;
    s.output = s.patch.mix = 1;
    fx.prepare(48000, s);
    bool ok = true;
    float peak = 0;
    for (int i=0; i<48000*35; ++i) {
        if (i%113 == 0) {
            s.patch.milliseconds = 20 + i % 5981;
            s.patch.cutoff = (i%2) ? 35.f : 20000.f;
            fx.set(s);
        }
        const auto v = fx.tick({i%5 ? 1.f : -1.f,0});
        ok &= std::isfinite(v.left) && std::abs(v.left) <= 1 && v.right == 0;
        peak = std::max(peak, std::abs(v.left));
    }
    check(ok && peak > .5f, "35 seconds over-range feedback, rapid time and cutoff changes, stereo isolation");
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    s.patch.feedback = s.output = s.patch.cutoff = nan;
    fx.reset(s);
    const auto bad = fx.tick({nan, std::numeric_limits<float>::infinity()});
    check(!bad.left && !bad.right, "non-finite guards");
}

void exchange() {
    Mailbox queue;
    Settings current, incoming;
    current.kills = 4;
    queue.publish(current);
    current.output = .3f;
    queue.publish(current);
    check(queue.take(incoming) && incoming.output == .3f && incoming.kills == 4 && !queue.take(incoming),
          "coalescing does not lose Kill");
    std::thread writer([&]{
        for (int i=1; i<=100000; ++i) {
            current.kills = i;
            current.bpm = i;
            current.patch.cutoff = float(i);
            queue.publish(current);
        }
    });
    bool coherent = true;
    int latest = 0;
    while (latest != 100000) {
        if (!queue.take(incoming)) continue;
        coherent &= incoming.bpm > latest && incoming.kills == unsigned(incoming.bpm)
                    && incoming.patch.cutoff == float(incoming.bpm);
        latest = incoming.bpm;
    }
    writer.join();
    check(coherent, "100000 concurrent publications, coherent monotonic snapshots");
}
} // namespace
int main() {
    controls(); timing(); kills(); colour(); modes(); stress(); exchange();
    std::cout << errors << " errors\n";
    return errors != 0;
}
