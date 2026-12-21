#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace fm {
struct Frame { float left = 0, right = 0; };

struct Division { const char* text; double quarters; };
inline constexpr std::array<Division, 11> divisions {{
    { "1/32", .125 }, { "1/16", .25 }, { "1/8 T", 1.0/3 }, { "3/32", .375 },
    { "1/8", .5 }, { "1/4 T", 2.0/3 }, { "3/16", .75 }, { "1/4", 1 },
    { "3/8", 1.5 }, { "1/2", 2 }, { "1/1", 4 }
}};

enum class Filter { off, low, band, high };
struct Patch {
    Filter filter = Filter::off;
    float cutoff = 4200, resonance = .28f, drive = .22f;
    float feedback = .58f, mix = .60f;
    bool driveOn = false, echo = false, sync = true;
    int division = 6, milliseconds = 300;
};

struct Settings {
    Patch patch;
    float output = .50f;
    int bpm = 150;
    bool bypass = false, throwing = false;
    std::uint32_t kills = 0;
    double delayMs() const noexcept;
    int samples(double rate) const noexcept;
};

// Single control-panel owner. Mark is a patch, deliberately excluding the clock,
// transport, output, global bypass, momentary gesture and audio history.
struct Panel {
    Settings now;
    Patch saved;
    bool marked = false;
    void pushEncoder() noexcept;
    void turnEncoder(int delta) noexcept;
    bool tap(double milliseconds) noexcept;
    void mark() noexcept { saved = now.patch; marked = true; }
    bool recall() noexcept;
    void kill() noexcept;
private:
    double lastTap = -1;
};

// One UI writer and one audio reader each own a slot. The third slot is
// exchanged atomically. Publications can coalesce. A Kill is sticky by serial.
class Mailbox {
    static_assert(std::atomic<int>::is_always_lock_free);
    std::array<Settings, 3> slots {};
    int writer = 0, reader = 1;
    std::atomic<int> middle { 2 };
    static constexpr int dirty = 4;
public:
    void publish(const Settings& settings) noexcept {
        slots[writer] = settings;
        writer = middle.exchange(writer | dirty, std::memory_order_acq_rel) & ~dirty;
    }
    bool take(Settings& result) noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return false;
        reader = middle.exchange(reader, std::memory_order_acq_rel) & ~dirty;
        result = slots[reader];
        return true;
    }
};

class Matrix {
public:
    // prepare allocates once, before the callback is attached.
    void prepare(double rate, const Settings&);
    void reset(const Settings&) noexcept;
    void set(const Settings&) noexcept;
    Frame tick(Frame input) noexcept;
    std::size_t delayBytes() const noexcept { return (buffer.size()+background.size()) * sizeof(Frame); }
private:
    struct Ramp {
        float value = 0, target = 0, step = 0;
        int left = 0;
        void aim(float end, int length) noexcept;
        float next() noexcept;
    };
    struct Channel {
        float band = 0, low = 0, damped = 0, previous = 0;
        bool continuous = false, taperIn = false;
        float filtered(float x, float g, float k, float lp, float bp, float hp) noexcept;
    };
    struct ReadHeads { int a = 1, b = 1; float blend = 0; };
    Frame read(ReadHeads, int available) const noexcept;
    void apply(const Settings&, int smoothing) noexcept;
    void eraseTail() noexcept;
    void finishSend() noexcept;
    float window(int position) const noexcept;

    double hz = 48000;
    std::vector<Frame> buffer;
    // The last 4 ms of feedback plus protected attacks, so closing the
    // send can taper just its sustained contribution.
    std::vector<Frame> background;
    int captured = 0, recent = 0;
    int cursor = 0, valid = 0;
    Channel l, r;
    Ramp cutoff, damping, drive, feedback, mix, output, lowPass, bandPass, highPass, driveOn, bypass;
    float tone = .5f;
    bool send = false;
    ReadHeads heads, fading;
    int desired = 1, transition = 0, transitionLength = 1;
    int fadeLeft = 0, fadeLength = 1, oldValid = 0;
    std::uint32_t kills = 0;
};
} // namespace fm
