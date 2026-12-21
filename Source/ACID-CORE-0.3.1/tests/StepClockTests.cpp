// SPDX-License-Identifier: MIT
#include "StepClock.h"
#include "PatternPlayer.h"
#include "HostGrid.h"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using ei::acid::StepBoundary;
using ei::acid::StepClock;
constexpr auto bpm = StepClock::unitsPerBpm;

void check(bool valid, const char* message) {
    if (!valid) {
        std::cerr << "FAIL: " << message << std::endl;
        std::exit(EXIT_FAILURE);
    }
}

struct Segment {
    std::uint32_t samples;
    std::uint32_t tempo;
};

void checkTimeline(std::uint32_t rate, const std::vector<Segment>& segments,
                   const std::vector<std::uint32_t>& blocks,
                   const std::vector<std::uint64_t>& expected) {
    StepClock clock(rate);
    std::size_t next = 0, block = 0;
    std::uint64_t elapsed = 0;
    for (const auto& segment : segments) {
        auto remaining = segment.samples;
        while (remaining > 0) {
            const auto length = std::min(remaining, blocks[block++ % blocks.size()]);
            clock.advance(length, segment.tempo, [&](auto offset, int step, StepBoundary boundary) {
                check(offset < length, "Boundary outside half-open callback");
                check(next < expected.size(), "Unexpected extra boundary");
                check(elapsed + offset == expected[next], "Boundary on wrong sample");
                check(step == static_cast<int>((next / 2) % 16), "Wrong pattern step");
                check(boundary == (next % 2 == 0 ? StepBoundary::start : StepBoundary::midpoint),
                      "Wrong boundary type");
                ++next;
            });
            elapsed += length;
            check(clock.samplePosition() == elapsed, "Sample counter lost time");
            remaining -= length;
        }
    }
    check(next == expected.size(), "Missing clock boundary");
}

void gridTests() {
    std::vector<std::uint64_t> expected;
    for (int half = 0; half < 96; ++half) expected.push_back(3000ULL * half);
    for (auto block : {1u,32u,64u,257u,512u,4096u,5999u,6000u,6001u,65536u})
        checkTimeline(48000, {{288000,120*bpm}}, {0,block}, expected);
    std::vector<std::uint32_t> irregular{0};
    std::uint32_t seed = 19;
    for (int i = 0; i < 128; ++i) {
        seed = 1664525u * seed + 1013904223u;
        irregular.push_back(seed % 8193);
    }
    checkTimeline(48000, {{288000,120*bpm}}, irregular, expected);
    std::cout << "PASS 48 kHz: three bars, block ends, empty blocks and irregular partitions\n";

    checkTimeline(44100, {{16539,120*bpm}}, {0,257}, {0,2757,5513,8269,11025,13782,16538});
    checkTimeline(48000, {{4500,120*bpm},{6001,150*bpm}}, {512}, {0,3000,5700,8100,10500});
    checkTimeline(48000, {{1500,120*bpm},{15001,60*bpm}}, {512}, {0,4500,10500,16500});
    // The midpoint falls inside the last sample interval at the old tempo.
    // The slower tempo begins at the rounded boundary and must preserve that excess phase.
    checkTimeline(44100, {{2757,120*bpm},{5512,60*bpm}}, {0,6000}, {0,2757,8268});
    std::cout << "PASS fractional boundaries and tempo changes during a step and gate\n";
}

void fractionalTempoTest() {
    constexpr std::uint32_t rate = 96000, tempo = 137'125'000, samples = 1'000'000;
    std::vector<std::uint64_t> expected;
    for (std::uint64_t half = 0; ; ++half) {
        const auto numerator = half * 60 * rate * bpm;
        const auto denominator = 8ULL * tempo;
        const auto roundedUp = (numerator + denominator - 1) / denominator;
        if (roundedUp >= samples) break;
        expected.push_back(roundedUp);
    }
    checkTimeline(rate, {{samples,tempo}}, {7,65536,0,513}, expected);
    std::cout << "PASS 96 kHz at 137.125 BPM against absolute rational boundaries\n";
}

void carriedNoteTests() {
    using namespace ei::acid;
    for (bool reset : {false,true}) {
        Voice actual, reference;
        actual.prepare(48000);
        reference.prepare(48000);
        Pattern pattern;
        pattern.steps[0] = {36,true,true};
        pattern.steps[1] = {48,true,true};
        PatternPlayer player;
        auto compare = [&](int count) {
            std::vector<float> out(count), expected(count);
            int cursor = 0;
            auto render = [&](int end) {
                actual.render(out.data()+cursor,end-cursor);
                cursor=end;
            };
            player.advance(count,pattern,actual,render);
            render(count);
            reference.render(expected.data(),count);
            check(out==expected,"Carried note or attack changed");
        };
        reference.noteOn(36);
        compare(100);
        pattern.steps[0] = {41,true,false};
        compare(5900); // current note keeps its original pitch and outgoing slide
        if (reset) {
            player.resetOnNextStep();
            reference.release();
            reference.noteOn(41);
        } else {
            reference.noteOn(48,1,true);
        }
        compare(3000);
    }
}

void longRunTest() {
    StepClock clock(48000);
    std::uint64_t nextSample = 0;
    for (auto length : {0xffff'ffffu, 6000u}) {
        const auto base = clock.samplePosition();
        clock.advance(length, 120*bpm, [&](auto offset, int, StepBoundary) {
            check(base + offset == nextSample, "Boundary lost on long timeline");
            nextSample += 3000;
        });
    }
    check(clock.samplePosition() == 0xffff'ffffULL + 6000, "Sample counter wrapped at 32 bits");
    check(nextSample >= clock.samplePosition(), "Missing final boundary");
    std::cout << "PASS absolute positions across the 32-bit sample-counter boundary\n";
}

void hostTempoAndJitter() {
    ei::acid::HostGrid grid(48000);
    ei::acid::HostPosition host;
    std::vector<std::uint64_t> events;
    std::uint64_t elapsed = 0;
    int segments = 0;
    auto block = [&](int length, double ppq, double tempo) {
        host.ppq = ppq;
        host.bpm = tempo;
        grid.advance(length, host, [&] { ++segments; },
            [&](std::uint32_t offset, int, StepBoundary) { events.push_back(elapsed + offset); });
        elapsed += length;
    };
    block(1500, 0, 120);
    block(4500, 0.0625, 60); // midpoint moves from sample 3000 to 4500
    block(1490, 0.15625, 120);
    // At 120 BPM the next start is at 8250. Skip over it just before the boundary.
    block(750, 0.15625 + 1490.0 / 24000, 120);
    block(1, 0.25 + 5.0 / 24000, 120);
    block(32, 0.25 - 4.0 / 24000, 120); // a small backward correction must not replay it
    check(events == std::vector<std::uint64_t>{0,4500,8240}, "Host tempo or PPQ jitter changed grid events");
    check(segments == 1, "Continuous tempo or sub-ms PPQ drift caused a restart");
    std::cout << "PASS host tempo change and small bidirectional PPQ corrections\n";
}
}

int main() {
    try {
        gridTests();
        fractionalTempoTest();
        longRunTest();
        carriedNoteTests();
        hostTempoAndJitter();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
