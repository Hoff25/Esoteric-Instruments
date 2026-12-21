// SPDX-License-Identifier: MIT
// Core tests for the P0 click voice. Plain C++17, no JUCE.
#include "ClickVoice.h"
#include "TestMain.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {
using ei::perc::ClickVoice;
using ei::perc::test::check;

constexpr float sentinel = 7.0f; // never a valid output sample
const std::vector<std::uint64_t> triggers{0, 1000, 1100, 4095, 4096, 12289, 19999};
constexpr std::uint64_t total = 20000;

// Simulates a host: callbacks of the given lengths (cycled), each split at the triggers inside it.
std::vector<float> renderTimeline(const std::vector<std::uint32_t>& blocks) {
    ClickVoice voice;
    voice.prepare(48000.0);
    std::vector<float> out(total, sentinel);
    std::size_t nextTrigger = 0, block = 0;
    std::uint64_t position = 0;
    while (position < total) {
        const auto length = std::min<std::uint64_t>(blocks[block++ % blocks.size()], total - position);
        const auto end = position + length;
        auto cursor = position;
        while (nextTrigger < triggers.size() && triggers[nextTrigger] < end) {
            voice.render(out.data() + cursor, static_cast<std::uint32_t>(triggers[nextTrigger] - cursor));
            cursor = triggers[nextTrigger++];
            voice.trigger();
        }
        voice.render(out.data() + cursor, static_cast<std::uint32_t>(end - cursor));
        position = end;
    }
    check(nextTrigger == triggers.size(), "a trigger was not delivered");
    return out;
}

std::string describe(const std::vector<std::uint32_t>& blocks) {
    if (blocks.size() == 2) return "blocks {0," + std::to_string(blocks[1]) + "}";
    return "irregular blocks";
}

void onsetAndBlockSizes() {
    const auto reference = renderTimeline({static_cast<std::uint32_t>(total)});
    std::uint64_t previous = 0;
    bool first = true;
    for (const auto t : triggers) {
        check(reference[t] == ClickVoice::peak, "click does not start at trigger sample " + std::to_string(t));
        if (t > 0 && (first || t - previous >= 240))
            check(reference[t - 1] == 0.0f, "sound before the isolated click at sample " + std::to_string(t));
        previous = t;
        first = false;
    }
    std::vector<std::vector<std::uint32_t>> schedules;
    for (const std::uint32_t size : {1u, 32u, 64u, 257u, 512u, 4096u}) schedules.push_back({0, size});
    std::vector<std::uint32_t> irregular{0};
    std::uint32_t seed = 23;
    for (int i = 0; i < 64; ++i) {
        seed = 1664525u * seed + 1013904223u;
        irregular.push_back(seed % 1025); // includes empty and one-sample blocks
    }
    schedules.push_back(irregular);
    for (const auto& blocks : schedules) {
        const auto out = renderTimeline(blocks);
        for (std::uint64_t i = 0; i < total; ++i)
            check(out[i] == reference[i], describe(blocks) + " differ at sample " + std::to_string(i));
    }
}

void clickShape() {
    for (const double rate : {48000.0, 96000.0}) {
        ClickVoice voice;
        voice.prepare(rate);
        const auto length = voice.lengthSamples();
        check(length == static_cast<std::uint32_t>(std::lround(0.005 * rate)), "click is not 5 ms long");
        std::vector<float> out(length);
        voice.trigger();
        voice.render(out.data(), length);
        for (std::uint32_t n = 0; n < length; ++n) {
            const double expected = 0.9 * std::cos(2.0 * 3.141592653589793 * 1500.0 * n / rate)
                                    * std::exp(-8.0 * n / length);
            check(std::abs(out[n] - expected) < 1e-6, "click shape differs at sample " + std::to_string(n));
        }
    }
}

void peakAndFinite() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const double rate : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0, 768000.0,
                              0.0, -1.0, 7999.0, 1e9, nan, inf}) {
        ClickVoice voice;
        voice.prepare(rate);
        std::vector<float> out(40000, sentinel);
        voice.trigger();
        voice.render(out.data(), static_cast<std::uint32_t>(out.size()));
        const auto name = "rate " + std::to_string(rate);
        check(out[0] == ClickVoice::peak, name + ": no click");
        for (const float s : out) {
            check(std::isfinite(s), name + ": sample is not finite");
            check(std::abs(s) <= 0.95f, name + ": peak above 0.95");
        }
    }
}

void silentAfterClick() {
    for (const double rate : {44100.0, 48000.0}) {
        ClickVoice voice;
        voice.prepare(rate);
        const auto length = voice.lengthSamples();
        std::vector<float> out(length + 48000, sentinel);
        voice.trigger();
        voice.render(out.data(), static_cast<std::uint32_t>(out.size()));
        check(out[length - 1] != 0.0f, "click ended early");
        for (std::size_t i = length; i < out.size(); ++i)
            check(out[i] == 0.0f, "sound after the click at sample " + std::to_string(i));
        check(!voice.active(), "voice still active after the click");
    }
}

void silenceFromNextSample() {
    for (const std::uint32_t before : {0u, 1u, 17u, 239u}) {
        ClickVoice voice;
        std::vector<float> out(1000, sentinel);
        voice.trigger();
        voice.render(out.data(), before);
        voice.silence();
        voice.render(out.data(), static_cast<std::uint32_t>(out.size()));
        for (const float s : out) check(s == 0.0f, "sound after silence() at " + std::to_string(before));
        check(!voice.active(), "voice active after silence()");
        voice.trigger();
        voice.render(out.data(), 1);
        check(out[0] == ClickVoice::peak, "no click after silence()");
    }
}

void prepareSilences() {
    for (const double rate : {48000.0, 96000.0}) {
        ClickVoice voice;
        std::vector<float> out(1000, sentinel);
        voice.trigger();
        voice.render(out.data(), 10);
        voice.prepare(rate);
        voice.render(out.data(), static_cast<std::uint32_t>(out.size()));
        for (const float s : out) check(s == 0.0f, "sound after prepare()");
        check(!voice.active(), "voice active after prepare()");
    }
}

const ei::perc::test::Case cases[] = {
    {"onset_block_sizes", onsetAndBlockSizes},
    {"click_shape", clickShape},
    {"peak_and_finite", peakAndFinite},
    {"silent_after_click", silentAfterClick},
    {"silence_next_sample", silenceFromNextSample},
    {"prepare_silences", prepareSilences},
};
}

int main(int argc, char** argv) { return ei::perc::test::runCases(cases, argc, argv); }
