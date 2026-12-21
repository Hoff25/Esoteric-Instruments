// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Devices.h"
#include "Master.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace emx {
constexpr int soundRevision = 1;
enum Part { Kick = 0, Open = 1, Closed = 2, Bass = 3, Snare = 4, Answer = 5, Accent = 6 }; // Accent is step-only
constexpr int firstStream=Accent+1, streamBus=firstStream+streamCount;
enum Motion { Off, Smooth, TrigHold };
enum Take { Idle, Armed, Recording };

struct Lane {
    int valid = 0;
    double phase = 0; // start as fraction of loop, [0,1)
    int points[16]{};
};
constexpr int userBase = 13, userCount = 32;
struct SampleView {
    const float* pcm = nullptr; // mono immutable, held for the life of a bank
    int frames = 0, rate = 0;
};
struct Sound {
    int source=0, pitch=0, first=0, last=1000, fade=3, gain=80; // 0 model, 1..12 factory, 13..44 user. +/-24 semitones, permille, 0..50 ms, 0..127
    int insert=0, amount=64, delay=0, room=0; // 0 off, 1 filter, 2 saturation. amounts 0..127
};
struct Row {
    std::uint8_t hit[64]{}, note[64]{}, gate[64]{}; // all synth values must be valid, incl rests
    int seed=0, method=0; // 0..2147483647, versioned algorithm code, 0 means authored
};
struct Pattern {
    int steps[7][64]{}; // flags 0/1
    int note[64]{45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45,45};
    int gate[64]{4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4}; // quarter-steps
    int note2[64]{60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60,60};
    int gate2[64]{4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4};
    int level[6]{80,80,80,80,80,80};
    int roll[5]{}, accent[5]{}; // indexed by drum part, Bass slot stays zero
    int rollType = 3, strength = 64;
    int cutoff = 72, resonance = 64, drive = 18, motion = Off;
    int cutoff2 = 72, resonance2 = 64, drive2 = 18;
    int kickBody = 0;
    Lane lane{};
    int length[6]{16,16,16,16,16,16}, division[6]{}; // 0=1/16,1=1/8,2=1/32,3=1/8T,4=1/16T
    int pin[6][64]{}, seed[6]{}, method[6]{};
    Sound sound[6]{};
    int delaySteps=3, size=64; // 1..8 sixteenths, 0..127
    Devices devices{};
    Row row(int part) const noexcept {
        Row r;
        if(part>=0 && part<6){
            r.seed=seed[part]; r.method=method[part];
            for(int i=0;i<64;i++){
                r.hit[i]=std::uint8_t(steps[part][i]);
                r.note[i]=std::uint8_t(part==Answer ? note2[i] : note[i]);
                r.gate[i]=std::uint8_t(part==Answer ? gate2[i] : gate[i]);
            }
        }
        return r;
    }
};
struct Session {
    Master master{};
    int instrument=Platform;
    Pattern patterns[2]{};
    int tempo = 1500, tube = 15, trim = -12, slot = 0; // tenths BPM, %, dB, 0/1
    int mute[6]{};
    int streamMute[streamCount+1]{}; // Individual mutes followed by the shared bus.
};
Session examples() noexcept; // A and B. Use Session{} for blank.
Session response() noexcept; // Separate six-part demo
bool valid(const Session&) noexcept;

enum class Op {
    Play, Stop, Reset, Rec, Slot, Tempo, Tube, Trim, Mute, Level,
    Roll, AccentEnable, RollType, Strength, Toggle, Note, Gate,
    Cutoff, CutoffRelease, Resonance, Drive, Motion, Preview, KickBody,
    Length, Division, Land, Pin, Gen, Audition, Keep, Cancel, Undo, Live, Reply, Freeze,
    Bind, Source, Pitch, First, Last, Fade, Gain, Insert, Amount, Delay, Room, DelaySteps, Size, Throw, Listen,
    Meet, // part, local step index, max wait bars 1..16 or 0 to cancel
    Device, DeviceStep, DeviceMask, Call, Weave, VoicePreset, StreamLength, MasterEdit, FlushDelay
};
struct Command {
    Op op;
    int part = 0, index = 0, value = 0;
    Row row{};
    std::uint64_t revision=0, run=0; // Audition, Keep and Reply require revision; Reply also requires run and index=target master bar
    SampleView sample{}; // Bind uses value=id, Listen uses value=id for quiet preview
    // Toggle uses part and step index, Note/Gate use index and value.
    // Synth controls use Bass (or legacy zero) or Answer. Rec and Motion
    // are S1 only. KickBody uses Kick and value.
    // Preview uses part. Per-part switches and levels use part and value.
    // Mute firstStream..streamBus uses index 1 for a one-bar fade, 0 for de-click.
    // All others use value if needed. Cutoff starts/updates override,
    // follow with CutoffRelease on mouse up (also for +/- clicks).
};
struct Snapshot {
    Session session{};
    int pending = -1, step = -1, take = Idle;
    bool playing = false, fault = false;
    double progress = 0, effective = 72; // take fraction, cutoff control target
    std::uint64_t revision = 0; // monotonically advances on session writes
    int local[6]{-1,-1,-1,-1,-1,-1}, activeLength[6]{}, activeDivision[6]{}, activeSource[6]{};
    int bar=-1; // 0-based monotonic since start
    bool land=false, gen=false, undo=false, throwing[6]{};
    int audition=-1; // -1 none, else part
    bool live=false, frozen=false, ready=false, skipped=false;
    int listenBar=-1, nextReply=-1, replyNumber=0; // target bar to prepare, -1 if none. replyNumber 1..4 while playing
    std::uint64_t run=0;
    bool auditionPlaying=false;
    Row reply{}; // currently sounding reply
    int meetPart=-1, meetStep=-1;
    double meetBeats=0;
    bool weave=false, held=false, answering=false;
    int speaker=-1;
    int lastStream=-1, onsets=0;
    int streamStep[streamCount]{-1,-1,-1,-1}, streamMeter[streamCount]{}, streamGate[streamCount]{};
};
static_assert(std::is_trivially_copyable_v<Command> &&
              std::is_trivially_copyable_v<Snapshot> &&
              std::is_trivially_copyable_v<Session>);

enum class Kind { Step, Hit, Attack, Legato, Release, Switch, Capture, Commit, Meet };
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
    void clearBank() noexcept; // quiescent and stopped only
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
