// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include <algorithm>
#include <cmath>

namespace emx {
namespace {
constexpr double pi = 3.14159265358979323846;
using Tick = std::int64_t;
constexpr int drumParts[] = {Kick,Open,Closed,Snare};
bool isDrum(int part) noexcept {
    return part == Kick || part == Open || part == Closed || part == Snare;
}

// The Rudin-Shapiro sequence gives a repeatable, broadband wire excitation.
// Count overlapping '11' pairs modulo two with a fixed set of folds.
double wires(std::uint32_t n) noexcept {
    n &= n >> 1;
    n ^= n >> 16;
    n ^= n >> 8;
    n ^= n >> 4;
    n ^= n >> 2;
    n ^= n >> 1;
    return (n & 1u) ? -1. : 1.;
}

bool range(int n, int lo, int hi) noexcept { return n >= lo && n <= hi; }
template<std::size_t N>
bool all(const int (&values)[N], int lo, int hi) noexcept {
    for (int v : values) if (!range(v, lo, hi)) return false;
    return true;
}

struct Slew {
    double y = 0, target = 0, delta = 0;
    int count = 0;
    void reset(double x) noexcept { target = y = x; count = 0; }
    double tick(double x, int length) noexcept {
        if (target != x) {
            target = x;
            count = length;
            delta = (x - y) / length;
        }
        if (count) y = --count ? y + delta : target;
        return y;
    }
};

// One short release per path. Re-interruption starts from the actual last
// sample (including any unfinished ramp), so the storage bound is constant.
struct Tail {
    double last = 0, start = 0;
    int remaining = 0;
    void cut(int length) noexcept { start = last; remaining = length; }
    double mix(double sound, int length) noexcept {
        if (remaining) sound += start * (--remaining) / length;
        return last = sound;
    }
};

struct Drum {
    int part = -1;
    double gain = 0;
    Tick age = 0;
    double hp = 0, lp = 0;
    Tail tail;
    void cut(int length) noexcept {
        part = -1;
        tail.cut(length);
    }
    void hit(int id, double amp, int length) noexcept {
        cut(length);
        part = id;
        gain = amp;
        age = 0;
        hp = lp = 0;
    }
    double tick(double dt, const Slew* levels, int length, double body = 0) noexcept {
        if (part < 0) return tail.mix(0, length);
        const double t = (age++) * dt;
        double v;
        if (part == Kick) {
            // Instantaneous pitch falls from 188 to 51 Hz. A second,
            // very short resonant transient keeps the onset readable.
            const double cycles = 51*t + (137*.016) * (1 - std::exp(-t/.016));
            v = .82 * std::sin(2*pi*cycles) * std::exp(-t/.104)
              + .18 * std::sin(2*pi*1811*t) * std::exp(-t/.0013);
            if (body > 0) {
                // Reinforce the falling pitch after the first transient.
                // The harmonics decay earlier to leave space for the bass.
                const double angle = 2*pi*cycles;
                const double sustain = .36 * std::sin(angle) * std::exp(-t/.135)
                    * (1 - std::exp(-t/.020));
                const double punch = (.20 * std::sin(2*angle) + .15 * std::sin(3*angle))
                    * std::exp(-t/.095) * (1 - std::exp(-t/.004));
                v += body * (sustain + punch + .065 * std::sin(7*angle) * std::exp(-t/.011));
            }
        } else if (part == Snare) {
            // Two shell modes and band-limited wires with a short initial snap.
            const double cycles = 182*t + .72*(1 - std::exp(-t/.008));
            const double x = wires(static_cast<std::uint32_t>(age-1));
            hp += (x - hp) * (1 - std::exp(-2*pi*1400*dt));
            lp += (x - hp - lp) * (1 - std::exp(-2*pi*9400*dt));
            v = .50 * std::sin(2*pi*cycles) * std::exp(-t/.052)
              + .21 * std::sin(2*pi*1.63*cycles) * std::exp(-t/.031)
              + lp * std::min(1.,t/.0006) * (.34*std::exp(-t/.009) + .43*std::exp(-t/.071));
        } else {
            // Shared metal source. Six beating partials through a one-pole
            // high-pass. The initial splash decays faster than the wash.
            constexpr double hz[] = {3127,4519,5867,6931,8911,11593};
            double x = 0;
            for (double f : hz) x += std::sin(2*pi*f*t);
            hp += (x - hp) * (1 - std::exp(-2*pi*2500*dt));
            const double tau = part == Open ? .125 : .019;
            v = .149 * (x - hp) * (.44*std::exp(-t/.006) + .56*std::exp(-t/tau));
        }
        const double sample = v * levels[part].y * gain;
        if (t >= (part == Closed ? .28 : 1.8)) part = -1;
        return tail.mix(sample, length);
    }
};

// Saw with a quadratic correction spanning each slope discontinuity.
double saw(double p, double step) noexcept {
    double v = 2*p - 1;
    if (p < step) {
        const double x = p/step - 1;
        v += x*x;
    } else if (p > 1-step) {
        const double x = (p-1)/step + 1;
        v -= x*x;
    }
    return v;
}

struct Synth {
    bool active = false;
    Tick end = 0;
    double phase = 0, increment = 0, z1 = 0, z2 = 0, attack = 0;
    Tail tail;
    void cut(int length) noexcept {
        active = false;
        tail.cut(length);
    }
    void onset(int note, Tick deadline, int rate) noexcept {
        if (!active) phase = z1 = z2 = attack = 0;
        active = true;
        increment = 440 * std::exp2((note - 69) / 12.) / rate;
        end = deadline;
    }
    double tick(double dt, int length, double level, double cutoff,
                double resonance, double drive, bool bypass) noexcept {
        if (!active) return tail.mix(0, length);
        const double x = saw(phase, increment);
        phase += increment;
        if (phase >= 1) phase -= 1;

        // TPT state variable lowpass, k=1/Q. Prewarp for the selected rate.
        const double freq = 30 * std::pow(16000./30, cutoff/127.);
        const double g = std::tan(pi*freq*dt);
        const double k = 1.60 - resonance * (1.42/127);
        const double bp = (z1 + g*(x-z2)) / (1 + g*(g+k));
        double y = z2 + g*bp;
        z1 = 2*bp - z1;
        z2 = 2*y - z2;
        if (!bypass && drive > 0) {
            const double amount = drive/127;
            y += amount * (std::tanh(y*(1 + 6*amount)) - y);
        }
        attack = std::min(1., attack + 1./length);
        return tail.mix(.46 * y * attack * level, length);
    }
};

struct Tube {
    double dc = 0;
    double tick(double x, double amp, double trim, double dcRate) noexcept {
        constexpr double bias = .079;
        const double y = std::tanh(x*amp + bias) - std::tanh(bias);
        dc += (y - dc)*dcRate;
        // |y - dc| <= 2 even for an asymmetric sustained input.
        return .49 * (y - dc) * trim;
    }
};

struct Group {
    Tick start = 0;
    int count = 0, next = 0;
    double gain = 1;
};
} // namespace

bool valid(const Session& a) noexcept {
    if (!range(a.tempo,200,3000) || !range(a.tube,0,100) || !range(a.trim,-60,0)
        || !range(a.slot,0,1) || !all(a.mute,0,1)) return false;
    for (const Pattern& p : a.patterns) {
        for (auto& row : p.steps) if (!all(row,0,1)) return false;
        if (!all(p.note,24,72) || !all(p.gate,1,64) || !all(p.level,0,127)
            || !all(p.note2,24,72) || !all(p.gate2,1,64) || !range(p.kickBody,0,127)
            || !range(p.cutoff2,0,127) || !range(p.resonance2,0,127) || !range(p.drive2,0,127)
            || !all(p.roll,0,1) || !all(p.accent,0,1) || !range(p.rollType,2,4)
            || p.roll[Bass] || p.accent[Bass]
            || !range(p.strength,0,127) || !range(p.cutoff,0,127)
            || !range(p.resonance,0,127) || !range(p.drive,0,127)
            || !range(p.motion,Off,TrigHold) || !range(p.lane.valid,0,1)
            || !all(p.lane.points,0,127)
            || !(p.lane.phase >= 0 && p.lane.phase < 1)) return false;
    }
    return true;
}

Session examples() noexcept {
    Session a;
    for (int slot = 0; slot < 2; ++slot) {
        auto& p = a.patterns[slot];
        constexpr int melody[2][4] = {{45,48,52,45},{57,52,55,48}};
        for (int j = 0; j < 4; ++j) {
            const int i = j*4;
            p.steps[Kick][i] = p.steps[Bass][i] = 1;
            p.steps[slot ? Closed : Open][i+2] = 1;
            p.note[i] = melody[slot][j];
            p.gate[i] = j == 0 ? 17 : 12;
        }
    }
    Pattern& p = a.patterns[0];
    p.steps[Closed][3] = p.steps[Closed][10] = 1;
    p.motion = Smooth;
    Pattern& b = a.patterns[1];
    b.steps[Accent][0] = b.steps[Accent][8] = 1;
    b.accent[Kick] = b.roll[Closed] = 1;
    return a;
}

Session response() noexcept {
    Session a{};
    constexpr int bass[] = {45,48,52,45};
    constexpr int answer[] = {64,60,67,64};
    for (auto& p : a.patterns) {
        p.level[Kick] = 100;
        p.kickBody = 96;
        p.level[Open] = p.level[Closed] = p.level[Bass] = 48;
        p.level[Snare] = 64;
        p.level[Answer] = 38;
        for (int j=0; j<4; ++j) {
            const int i = j*4;
            p.steps[Kick][i] = p.steps[Bass][i] = 1;
            p.note[i] = bass[j];
            p.gate[i] = j == 0 ? 17 : 12;
        }
    }
    auto& first = a.patterns[0];
    auto& second = a.patterns[1];
    first.motion = Smooth;
    first.steps[Closed][3] = first.steps[Closed][10] = 1;
    second.steps[Snare][4] = second.steps[Snare][12] = 1;
    second.roll[Closed] = 1;
    for (int j=0; j<4; ++j) {
        const int i = j*4 + 2;
        first.steps[Open][i] = 1;
        second.steps[Closed][i] = second.steps[Answer][i] = 1;
        second.note2[i] = answer[j];
    }
    return a;
}

struct Engine::State {
    Session data = examples();
    Pattern& pattern() noexcept { return data.patterns[data.slot]; }
    const Pattern& pattern() const noexcept { return data.patterns[data.slot]; }

    int rate = 48000, length = 96;
    double dt = 1./48000, dcRate = 0;
    Tick samples = 0, phase = 0, nextStep = 0;
    Tick span = 150*48000, loop = span*16;
    std::uint64_t revision = 0;
    int step = -1, pending = -1;
    bool running = false, fault = false, bypass = false;
    Trace* log = nullptr;
    bool preview[Snare+1]{};
    Group rolls[Snare+1]{};
    Drum kick, hat, snare;
    Drum& drumVoice(int part) noexcept {
        return part == Snare ? snare : part == Kick ? kick : hat;
    }
    Synth synth, answer;
    Tube tubes[2];
    Slew tubeGain, outputGain, levels[Accent], cutoff, resonance, drive;
    Slew kickBody, cutoff2, resonance2, drive2;
    double outputTarget = 0;
    int take = Idle, captured = 0;
    Lane staging{};
    Tick start = 0;
    bool manual = false, latched = false;
    double hold = 0;

    void event(Kind type, int part = -1, int value = 0, double gain = 0) const noexcept {
        if (!log) return;
        if (log->used >= log->capacity) { log->overflow = true; return; }
        log->events[log->used++] = {samples,type,data.slot,step,part,value,gain};
    }
    void cancel() noexcept {
        take = Idle;
        captured = 0;
        manual = false;
    }
    double curve() const noexcept {
        const Lane& lane = pattern().lane;
        double x = double(phase % loop)/span - lane.phase*16;
        x -= 16*std::floor(x/16);
        const int i = int(x) % 16;
        return lane.points[i] + (x-std::floor(x))*(lane.points[(i+1)%16]-lane.points[i]);
    }
    double target() const noexcept {
        const Pattern& p = pattern();
        if (manual || take == Recording || !running || !p.lane.valid || p.motion == Off)
            return p.cutoff;
        if (p.motion == Smooth) return curve();
        return latched ? hold : p.cutoff;
    }
    void setTrim() noexcept { outputTarget = std::pow(10.,data.trim/20.); }
    void initLevels() noexcept {
        for (int i=0; i<Accent; ++i) levels[i].reset(pattern().level[i]/127.);
        tubeGain.reset(1 + .055*data.tube);
        setTrim();
        outputGain.reset(outputTarget);
        cutoff.reset(target());
        resonance.reset(pattern().resonance);
        drive.reset(pattern().drive);
        kickBody.reset(pattern().kickBody/127.);
        cutoff2.reset(pattern().cutoff2);
        resonance2.reset(pattern().resonance2);
        drive2.reset(pattern().drive2);
    }
    void clear() noexcept {
        running = latched = false;
        pending = step = -1;
        phase = samples = nextStep = 0;
        cancel();
        kick = {}; hat = {}; snare = {}; synth = {}; answer = {};
        for (auto& tube : tubes) tube = {};
        for (auto& group : rolls) group = {};
        for (bool& b : preview) b = false;
        initLevels();
    }
    void fail() noexcept { clear(); fault = true; }
    void cut(int part, bool keepPreview = false) noexcept {
        if (part == Bass) synth.cut(length);
        else if (part == Answer) answer.cut(length);
        else {
            Drum& drum = drumVoice(part);
            if (drum.part == part) drum.cut(length);
            rolls[part] = {};
            if (!keepPreview) preview[part] = false;
        }
    }
    void select(int slot) noexcept {
        // On a queued switch, auditions accepted for this sample participate
        // in the new downbeat's arbitration. Only outgoing sounds are cut.
        for (int i=0; i<Accent; ++i) cut(i,running);
        data.slot = slot;
        pending = -1;
        manual = latched = false;
        ++revision;
        event(Kind::Switch);
    }
    void capture() noexcept {
        if (take != Recording || phase < start + captured*span) return;
        if (captured < 16) {
            staging.points[captured++] = pattern().cutoff;
            event(Kind::Capture, Bass, pattern().cutoff);
        } else {
            pattern().lane = staging;
            ++revision;
            take = Idle;
            event(Kind::Commit, Bass);
        }
    }
    double accent(int id, bool strong) const noexcept {
        const Pattern& p = pattern();
        if (!p.accent[id]) return 1;
        return 1 + (strong ? .27 : -.70) * (p.strength/127.);
    }
    void drums(bool boundary, Tick at) noexcept {
        const Pattern& p = pattern();
        bool hit[Snare+1]{}, first[Snare+1]{};
        for (int i : drumParts) {
            const Group& g = rolls[i];
            first[i] = boundary && p.steps[i][step] && !data.mute[i];
            // Cross-multiply to round fractional triplets up, never early.
            hit[i] = first[i] || preview[i] ||
                (g.next < g.count && (phase-g.start)*g.count >= span*g.next);
        }
        if (hit[Closed]) hit[Open] = false;
        for (int i : drumParts) {
            if (hit[i]) {
                Group& g = rolls[i];
                double gain;
                if (first[i]) {
                    gain = accent(i,p.steps[Accent][step] != 0);
                    g = {at,p.roll[i] ? p.rollType : 1,1,gain};
                } else if (preview[i]) gain = accent(i,true);
                else gain = g.gain;
                drumVoice(i).hit(i,gain,length);
                event(Kind::Hit,i,first[i] || preview[i] ? 0 : g.next,gain);
            }
            Group& g = rolls[i];
            if (g.next < g.count && (phase-g.start)*g.count >= span*g.next) ++g.next;
            preview[i] = false;
        }
    }
    void dispatch() noexcept {
        const bool boundary = running && phase >= nextStep;
        const Tick at = nextStep;
        if (boundary) {
            step = int((at/span)%16);
            if (step == 0 && at && pending >= 0) select(pending);
            nextStep += span;
            event(Kind::Step);
        }
        if (synth.active && phase >= synth.end) {
            event(Kind::Release,Bass);
            synth.cut(length);
        }
        if (answer.active && phase >= answer.end) {
            event(Kind::Release,Answer);
            answer.cut(length);
        }
        capture();
        const Pattern& p = pattern();
        if (boundary && p.steps[Bass][step] && !data.mute[Bass]) {
            if (p.lane.valid) { hold = curve(); latched = true; }
            event(synth.active ? Kind::Legato : Kind::Attack,Bass,p.note[step]);
            synth.onset(p.note[step],at + p.gate[step]*span/4,rate);
        }
        if (boundary && p.steps[Answer][step] && !data.mute[Answer]) {
            event(answer.active ? Kind::Legato : Kind::Attack,Answer,p.note2[step]);
            answer.onset(p.note2[step],at + p.gate2[step]*span/4,rate);
        }
        drums(boundary,at);
    }
    double mix() noexcept {
        const Pattern& p = pattern();
        for (int i=0; i<Accent; ++i) levels[i].tick(p.level[i]/127.,length);
        const double low = synth.tick(dt,length,levels[Bass].y,cutoff.tick(target(),length),
            resonance.tick(p.resonance,length),drive.tick(p.drive,length),bypass);
        const double high = answer.tick(dt,length,levels[Answer].y,cutoff2.tick(p.cutoff2,length),
            resonance2.tick(p.resonance2,length),drive2.tick(p.drive2,length),bypass);
        const double body = kickBody.tick(p.kickBody/127.,length);
        return kick.tick(dt,levels,length,body) + hat.tick(dt,levels,length) + low
            + snare.tick(dt,levels,length) + high;
    }
    void output(double l, double r, float& a, float& b) noexcept {
        const double amp = tubeGain.tick(1 + .055*data.tube,length);
        const double trim = outputGain.tick(outputTarget,length);
        a = float(tubes[0].tick(l,amp,trim,dcRate));
        b = float(tubes[1].tick(r,amp,trim,dcRate));
        if (!(std::isfinite(l) && std::isfinite(r) && std::isfinite(a) && std::isfinite(b))) {
            a = b = 0;
            fail();
        }
    }
};

Engine::Engine() : s(std::make_unique<State>()) { prepare(48000); }
Engine::~Engine() = default;

bool Engine::prepare(int rate) noexcept {
    if (rate != 44100 && rate != 48000) return false;
    s->rate = rate;
    s->length = rate/500;
    s->dt = 1./rate;
    s->dcRate = 1 - std::exp(-2*pi*9/rate);
    s->span = 150*rate;
    s->loop = s->span*16;
    s->fault = false;
    stop();
    return true;
}

bool Engine::load(const Session& a) noexcept {
    if (!valid(a)) return false;
    s->data = a;
    ++s->revision;
    stop();
    return true;
}

void Engine::stop() noexcept { s->clear(); }

bool Engine::apply(Command c) noexcept {
    State& t = *s;
    if (t.fault && c.op != Op::Stop) return false;
    Session& a = t.data;
    Pattern& p = t.pattern();
    const int v = c.value, i = c.index, part = c.part;
    const bool voice = range(part,Kick,Accent-1), drum = isDrum(part);
    const bool s1 = part == 0 || part == Bass; // v1 synth controls default to zero
    const bool s2 = part == Answer;
    const bool step = range(i,0,15);
    auto write = [&](int& field, int lo = 0, int hi = 127) {
        if (!range(v,lo,hi)) return false;
        if (field != v) { field = v; ++t.revision; }
        return true;
    };
    switch (c.op) {
    case Op::Play:
        if (!t.running) {
            t.running = true;
            t.samples = 0;
            t.initLevels();
        }
        return true;
    case Op::Stop: stop(); return true;
    case Op::Reset: {
        const bool resume = t.running;
        stop();
        t.running = resume;
        return true;
    }
    case Op::Rec:
        if (!s1 || t.pending != -1) return false;
        if (t.take == Idle) t.take = Armed;
        else t.cancel();
        return true;
    case Op::Slot:
        if (t.take != Idle || !range(v,0,1)) return false;
        if (t.running) t.pending = v == a.slot ? -1 : v;
        else if (v != a.slot) t.select(v);
        return true;
    case Op::Tempo: return !t.running && write(a.tempo,200,3000);
    case Op::Tube: return write(a.tube,0,100);
    case Op::Trim:
        if (!write(a.trim,-60,0)) return false;
        t.setTrim();
        return true;
    case Op::Mute:
        if (!voice || !write(a.mute[part],0,1)) return false;
        if (v) t.cut(part);
        return true;
    case Op::Level: return voice && write(p.level[part]);
    case Op::Roll: return drum && write(p.roll[part],0,1);
    case Op::AccentEnable: return drum && write(p.accent[part],0,1);
    case Op::RollType: return write(p.rollType,2,4);
    case Op::Strength: return write(p.strength);
    case Op::Toggle:
        if (!range(part,Kick,Accent) || !step) return false;
        p.steps[part][i] ^= 1;
        ++t.revision;
        return true;
    case Op::KickBody: return part == Kick && write(p.kickBody);
    case Op::Note: return (s1 || s2) && step && write(s2 ? p.note2[i] : p.note[i],24,72);
    case Op::Gate: return (s1 || s2) && step && write(s2 ? p.gate2[i] : p.gate[i],1,64);
    case Op::Cutoff: {
        if (s2) return write(p.cutoff2);
        if (!s1) return false;
        const bool changed = v != p.cutoff;
        if (!write(p.cutoff)) return false;
        t.manual = true;
        if (changed && t.take == Armed && t.running) {
            t.take = Recording;
            t.start = t.phase;
            t.captured = 0;
            t.staging.valid = 1;
            t.staging.phase = double(t.start%t.loop)/t.loop;
            t.capture();
        }
        return true;
    }
    case Op::CutoffRelease:
        if (s2) return true; // no motion override on S2
        if (!s1) return false;
        t.manual = false;
        return true;
    case Op::Resonance: return (s1 || s2) && write(s2 ? p.resonance2 : p.resonance);
    case Op::Drive: return (s1 || s2) && write(s2 ? p.drive2 : p.drive);
    case Op::Motion: return s1 && t.take == Idle && write(p.motion,Off,TrigHold);
    case Op::Preview:
        if (!drum) return false;
        if (!a.mute[part]) t.preview[part] = true;
        return true;
    }
    return false;
}

Snapshot Engine::snapshot() const noexcept {
    const State& t = *s;
    const double progress = t.take == Recording ?
        std::min(1.,double(t.phase-t.start)/t.loop) : 0.;
    return {t.data,t.pending,t.step,t.take,t.running,t.fault,progress,t.target(),t.revision};
}

void Engine::process(float* left, float* right, int frames, float* dry) noexcept {
    State& t = *s;
    for (int i=0; i<frames; ++i) {
        if (!t.fault) {
            t.dispatch();
            const double x = t.mix();
            t.output(x,x,left[i],right[i]);
            if (dry) dry[i] = t.fault ? 0 : float(x);
            if (t.running) t.phase += t.data.tempo;
            ++t.samples;
        } else {
            left[i] = right[i] = 0;
            if (dry) dry[i] = 0;
        }
    }
}

void Engine::trace(Trace* log) noexcept { s->log = log; }
void Engine::bypassDrive(bool on) noexcept { s->bypass = on; }
void Engine::injectTube(float* left, float* right, int frames) noexcept {
    for (int i=0; i<frames; ++i) {
        if (s->fault) left[i] = right[i] = 0;
        else s->output(left[i],right[i],left[i],right[i]);
    }
}
} // namespace emx
