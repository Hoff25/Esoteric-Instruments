// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace emx {
constexpr int soundRevision = 1;
enum Part { Kick, Open, Closed, Bass, Accent }; // Accent is step-only
enum Motion { Off, Smooth, TrigHold };
enum Take { Idle, Armed, Recording };

struct Lane {
    int valid = 0;
    double phase = 0; // start as fraction of loop, [0,1)
    int points[16]{};
};
struct Pattern {
    int steps[5][16]{}; // flags 0/1
    int note[16]{45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45};
    int gate[16]{4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4}; // quarter-steps
    int level[4]{80,80,80,80};
    int roll[3]{}, accent[3]{};
    int rollType = 3, strength = 64;
    int cutoff = 72, resonance = 64, drive = 18, motion = Off;
    Lane lane{};
};
struct Session {
    Pattern patterns[2]{};
    int tempo = 1500, tube = 15, trim = -12, slot = 0; // tenths BPM, %, dB, 0/1
    int mute[4]{};
};
Session examples() noexcept; // A and B. Use Session{} for blank.
bool valid(const Session&) noexcept;

enum class Op {
    Play, Stop, Reset, Rec, Slot, Tempo, Tube, Trim, Mute, Level,
    Roll, AccentEnable, RollType, Strength, Toggle, Note, Gate,
    Cutoff, CutoffRelease, Resonance, Drive, Motion, Preview
};
struct Command {
    Op op;
    int part = 0, index = 0, value = 0;
    // Toggle uses part and step index, Note/Gate use index and value.
    // Preview uses part. Per-part switches and levels use part and value.
    // All others use value if needed. Cutoff starts/updates override,
    // follow with CutoffRelease on mouse up (also for +/- clicks).
};
struct Snapshot {
    Session session{};
    int pending = -1, step = -1, take = Idle;
    bool playing = false, fault = false;
    double progress = 0, effective = 72; // take fraction, cutoff control target
    std::uint64_t revision = 0; // monotonically advances on session writes
};
static_assert(std::is_trivially_copyable_v<Command> &&
              std::is_trivially_copyable_v<Snapshot> &&
              std::is_trivially_copyable_v<Session>);

enum class Kind { Step, Hit, Attack, Legato, Release, Switch, Capture, Commit };
struct Event {
    std::int64_t sample;
    Kind kind;
    int slot, step, part, value;
    double gain;
};
struct Trace {
    Event* events;
    std::size_t capacity, used = 0;
    bool overflow = false;
};

// Single owner. Allocate only on construction. Start with examples at 48 kHz.
class Engine {
public:
    Engine();
    ~Engine();
    bool prepare(int rate) noexcept; // 44100 or 48000, preserve session, stop and clear fault
    bool load(const Session&) noexcept; // validate then replace, stopped
    void stop() noexcept; // synchronous, also for quiesced device loss
    bool apply(Command) noexcept; // false on invalid or conflicting command
    Snapshot snapshot() const noexcept;
    void process(float* left, float* right, int frames, float* dry = nullptr) noexcept;

    // Offline probes use production signal paths. Trace storage owned by caller.
    void trace(Trace*) noexcept;
    void bypassDrive(bool) noexcept;
    void injectTube(float* left, float* right, int frames) noexcept; // in-place
private:
    struct State;
    std::unique_ptr<State> s;
};
} // namespace emx
