// SPDX-License-Identifier: MIT
// Checkpoint C, Level 2 bar-grid sync: shared types and the checker.
// Test-only code. JUCE-free C++17.
#pragma once
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace ei::fixture {

// What the host reports at the start of one callback.
struct HostCallback {
    std::int64_t hostSample;   // project timeline sample (negative in pre-roll, jumps on seek/loop)
    double ppq;                // quarter notes at callback start
    double bpm;
    bool playing;
    std::uint32_t length;      // may be 0
};

enum class Kind { off, on };

struct Event {
    std::uint32_t offset;      // samples from callback start
    Kind kind;
    int step;                  // 0..15. The test pattern plays note 36 + step.
    bool legato;               // note-on only
};

// Wrap the code under test in this interface.
// The test pattern has all 16 steps gated; bit i of slideSteps puts slide-out on step i.
struct Subject {
    virtual ~Subject() = default;
    virtual void prepare(std::uint32_t sampleRate, std::uint16_t slideSteps) = 0;
    virtual void process(const HostCallback&, std::vector<Event>& out) = 0;
};

// A stretch of host time with no jump inside it, as the plugin observes it.
struct Segment {
    std::int64_t hostSample;
    double ppq;
    double bpm;
    bool playing;
    std::uint32_t length;
};

// 'sample' counts every sample the plugin has processed, starting at 0. It never jumps.
struct Expected {
    std::uint64_t sample;
    Kind kind;
    int step;
    bool legato;
};

struct Case {
    std::string name;
    std::string what;
    std::uint32_t rate;
    std::uint16_t slideSteps;
    std::uint32_t block;       // callback size of the supplied input table
    bool anyBlockSize;         // true: the same trace must appear for every callback size
    std::vector<Segment> segments;
    std::vector<Expected> expected;
};

// Cut the segments into callbacks. 'sizes' is used cyclically and may contain zeros.
inline std::vector<HostCallback> callbacks(const Case& test, const std::vector<std::uint32_t>& sizes) {
    std::vector<HostCallback> result;
    std::size_t next = 0;
    for (const auto& segment : test.segments) {
        std::uint32_t done = 0;
        while (done < segment.length) {
            auto length = sizes[next++ % sizes.size()];
            if (length > segment.length - done) length = segment.length - done;
            const auto moved = segment.playing ? done : 0u;
            result.push_back({segment.hostSample + moved,
                              segment.ppq + moved * segment.bpm / (60.0 * test.rate),
                              segment.bpm, segment.playing, length});
            done += length;
        }
    }
    return result;
}

inline std::string describe(std::uint64_t sample, Kind kind, int step, bool legato) {
    std::ostringstream text;
    text << (kind == Kind::on ? "on " : "off") << " step " << step << " at sample " << sample;
    if (legato) text << " (legato)";
    return text.str();
}

// Returns an empty string on success, otherwise the first difference.
inline std::string check(const Case& test, Subject& subject, const std::vector<std::uint32_t>& sizes) {
    subject.prepare(test.rate, test.slideSteps);
    std::uint64_t elapsed = 0;
    std::size_t next = 0, index = 0;
    std::vector<Event> events;
    for (const auto& callback : callbacks(test, sizes)) {
        events.clear();
        subject.process(callback, events);
        std::uint32_t previous = 0;
        for (const auto& event : events) {
            if (event.offset >= callback.length || event.offset < previous)
                return "offset out of range or out of order in callback " + std::to_string(index);
            previous = event.offset;
            const auto actual = describe(elapsed + event.offset, event.kind, event.step,
                                         event.kind == Kind::on && event.legato);
            if (next >= test.expected.size()) return "unexpected extra event: " + actual;
            const auto& want = test.expected[next];
            const auto wanted = describe(want.sample, want.kind, want.step, want.legato);
            if (actual != wanted) return "expected " + wanted + ", got " + actual;
            ++next;
        }
        elapsed += callback.length;
        ++index;
    }
    if (next < test.expected.size()) {
        const auto& want = test.expected[next];
        return "missing " + describe(want.sample, want.kind, want.step, want.legato);
    }
    return {};
}

}
