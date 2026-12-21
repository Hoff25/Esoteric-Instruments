// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include "Rack.h"
#include "Granular.h"
#include "RainKick.h"
#include "Forest.h"
#include "Weave.h"
#include "Dialogue.h"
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
    bool temporary = false;
};

struct Clock {
    Tick next = 0, width = 0;
    int local = -1, length = 16, division = 0;
};

bool validSound(const Sound& s, int id) noexcept {
    return range(s.source,0,isDrum(id) ? userBase+userCount-1 : 0)
        && range(s.pitch,-24,24) && range(s.first,0,999) && range(s.last,s.first+1,1000)
        && range(s.fade,0,50) && range(s.gain,0,127) && range(s.insert,0,2)
        && range(s.amount,0,127) && range(s.delay,0,127) && range(s.room,0,127);
}

// Proposals contain the complete row. Reject the entire edit if any protected
// cell changed, including the pitch and duration of a pinned or hidden rest.
bool editable(const Pattern& p, int id, const Row& r, bool live) noexcept {
    if (r.seed < 0 || r.method < 0) return false;
    const Row old = p.row(id);
    int added = 0;
    for (int j=0; j<64; ++j) {
        if (r.hit[j] > 1) return false;
        const bool synth = id == Bass || id == Answer;
        if (synth && (!range(r.note[j],24,72) || !range(r.gate[j],1,64))) return false;
        if (r.hit[j] == old.hit[j] &&
            (!synth || (r.note[j] == old.note[j] && r.gate[j] == old.gate[j]))) continue;
        if (p.pin[id][j] || j >= p.length[id]) return false;
        if (live && (old.hit[j] || !r.hit[j] || ++added > 3)) return false;
    }
    return !live || added > 0;
}
} // namespace

bool valid(const Session& a) noexcept {
    if (!range(a.instrument,Platform,Animalist)||!a.master.valid()||!range(a.tempo,200,3000) || !range(a.tube,0,100) || !range(a.trim,-60,0)
        || !range(a.slot,0,1) || !all(a.mute,0,1) || !all(a.streamMute,0,1)) return false;
    for (const Pattern& p : a.patterns) {
        if (!validDevices(p.devices)) return false;
        for (auto& row : p.steps) if (!all(row,0,1)) return false;
        for (int j=16; j<64; ++j) if (p.steps[Accent][j]) return false;
        if (!all(p.length,1,64) || !all(p.division,0,4)
            || !range(p.delaySteps,1,8) || !range(p.size,0,127)) return false;
        for (int i=0; i<Accent; ++i)
            if (!all(p.pin[i],0,1) || p.seed[i]<0 || p.method[i]<0
                || !validSound(p.sound[i],i)) return false;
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
    Rack rack;
    RainKick rain;
    Granular granular;
    SampleView callBank[userCount]{};
    Weave paths;
    Dialogue dialogue;
    MasterBus bus;
    double groupGain=1.,groupRate=.002;
    int speed()const noexcept{return data.instrument==Animalist?clockSpeed(data.tempo,data.master):data.tempo;}
    bool animals()const noexcept{return data.instrument==Animalist;}
    struct PendingGrain {
        int countdown=0, pitch=0, position=0, length=0;
        double gain=0.;
    } upcoming[streamCount];
    int cursor[streamCount]{-1,-1,-1,-1};
    double weight[streamCount]{1.,1.,1.,1.};
    bool weave=false;
    int lastStream=-1,onsets=0;
    void clearCalls() noexcept {
        weave=animals();dialogue.reset(); lastStream=-1; onsets=0;
        paths.reset(); granular.clear();
        for(auto& note:upcoming)note={};
        for(auto& gain:weight)gain=1.;
    }
    void alignStreams() noexcept {
        for(auto& pos:cursor)pos=-1;
    }
    bool call(int v, int interval=0, double gain=1.,int position=0,int duration=0,bool auditionNow=false) noexcept {
        if((data.streamMute[v]||data.streamMute[streamCount])&&!granular.fading(v))return true;
        auto& param=pattern().devices.voice[v];
        const int id=param[VSource];
        SampleView wav{};
        if(id>=userBase){
            wav=callBank[id-userBase];
            if(!wav.pcm) return false;
        }
        granular.trigger(v,param,wav,interval,gain,position,duration,animals()?&data.master:nullptr,auditionNow&&animals());
        lastStream=v;
        if(onsets<2147483647)++onsets;
        return true;
    }
    void score() noexcept {
        if(data.instrument==Tribalist)return;
        const auto& d=pattern().devices;
        for(int i=0;i<streamCount;++i)cursor[i]=(cursor[i]+1)%d.cycle[i];
        auto queue=[this](int v,int pitch,double g,int pos,int len,int offset){
                // One bounded, sample-counted onset per stream. Even maximum drift
                // is shorter than one sixteenth, so nothing can queue behind it.
                const int delay=int(150LL*rate*offset/(1024LL*speed()));
                upcoming[v]={delay+1,pitch,pos,len,g};
            };
        if(animals())dialogue.tick(d,data.master,cursor,step,weight,queue);
        else if(weave && gen)paths.tick(d,cursor,step,weight,queue);
        else for(int v=0;v<streamCount;++v) if((d.hits[v]>>cursor[v])&1)call(v);
    }
    int hatRoute=Open;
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
    Clock clocks[Accent]{};
    int bar = -1, activeSource[Accent]{};
    bool land = false, throwing[Accent]{};
    bool gen = false, auditionPlaying = false, temporary[Accent]{};
    int audition = -1, undoPart = -1;
    Row proposal{}, previous{};

    bool live = false, ready = false, frozen = false, skipped = false, haveReply = false;
    int listenBar = -1, replyNumber = 0;
    std::uint64_t run = 0;
    Row prepared{}, reply{};
    int meetPart=-1, meetStep=-1;
    Tick meetAt=0;
    // Both rows run on the same integral timeline. Scan at most 513
    // occurrences of the chosen local step, only when the user arms it.
    bool meet(int id,int key,int bars) noexcept {
        if(!bars){meetPart=-1;return true;}
        if(!running || pending>=0 || land || live || audition>=0 ||
           !range(bars,1,16) || !range(id,Open,Answer))return false;
        const auto& p=pattern();
        const auto& a=clocks[id];
        const auto& k=clocks[Kick];
        if(!range(key,0,a.length-1) || !p.steps[id][key] || data.mute[id] || data.mute[Kick])return false;
        for(int i:{id,int(Kick)})if(clocks[i].length!=p.length[i] || clocks[i].division!=p.division[i])return false;
        const int distance=(key-a.local-1+a.length)%a.length;
        for(Tick at=a.next+distance*a.width;at<=phase+bars*loop;at+=a.length*a.width){
            if(at<k.next || (at-k.next)%k.width)continue;
            const int pos=int((k.local+1+(at-k.next)/k.width)%k.length);
            if(!p.steps[Kick][pos])continue;
            meetPart=id;meetStep=key;meetAt=at;return true;
        }
        return false;
    }
    void routeHit(int id) noexcept {
        const bool align=meetPart==id && phase>=meetAt;
        if(align){event(Kind::Meet,id,meetStep);meetPart=-1;}
        if(align || throwing[id]){rack.throwHit(id);throwing[id]=false;}
    }

    int nextReply() const noexcept {
        return live && !frozen && bar >= listenBar && replyNumber < 4 ? bar+1 : -1;
    }
    const Row* overlay(int id) const noexcept {
        if (auditionPlaying && audition == id) return &proposal;
        if (live && id == Answer && replyNumber && !skipped) return &reply;
        return nullptr;
    }
    void startClock(int id, Tick at) noexcept {
        // Both sample rates give a multiple of 24 ticks per sixteenth,
        // including exact quarter gates at every supported division.
        constexpr int sixths[] = {6,12,3,8,4};
        const int div = pattern().division[id];
        clocks[id] = {at,span/6*sixths[div],-1,pattern().length[id],div};
        activeSource[id] = pattern().sound[id].source;
    }
    void releaseOverlay(int id) noexcept {
        if (temporary[id]) cut(id);
        else if (isDrum(id) && rolls[id].temporary) rolls[id] = {};
    }
    void discard() noexcept {
        meetPart=-1;
        if (auditionPlaying) releaseOverlay(audition);
        if (live) releaseOverlay(Answer);
        audition = listenBar = -1;
        auditionPlaying = live = ready = frozen = skipped = haveReply = false;
        replyNumber = 0;
    }
    void changed() noexcept {
        discard();
        undoPart = -1;
        ++revision;
    }
    void writeRow(int id, const Row& r, bool saveUndo) noexcept {
        if (saveUndo) previous = pattern().row(id);
        // Keep converts an already sounding overlay to ordinary playback.
        if (saveUndo && overlay(id)) {
            temporary[id] = false;
            if (isDrum(id)) rolls[id].temporary = false;
        }
        changed();
        if (saveUndo) undoPart = id;
        Pattern& p = pattern();
        p.seed[id] = r.seed;
        p.method[id] = r.method;
        for (int j=0; j<64; ++j) {
            p.steps[id][j] = r.hit[j];
            if (id == Bass || id == Answer) {
                (id == Bass ? p.note : p.note2)[j] = r.note[j];
                (id == Bass ? p.gate : p.gate2)[j] = r.gate[j];
            }
        }
    }
    void downbeat(Tick at) noexcept {
        ++bar;
        if (at && pending >= 0) select(pending);
        else {
            if (land) {discard();alignStreams();}
            for (int i=0; i<Accent; ++i) {
                const bool restart = land || clocks[i].length != pattern().length[i]
                    || clocks[i].division != pattern().division[i];
                const int source = pattern().sound[i].source;
                if (restart || source != activeSource[i]) cut(i,true);
                if (restart) startClock(i,at);
                else activeSource[i] = source;
            }
        }
        land = false;
        if (!live || bar <= listenBar) return;
        releaseOverlay(Answer);
        if (replyNumber == 4) {
            discard();
            return;
        }
        ++replyNumber;
        skipped = !(ready || frozen);
        if (ready && !frozen) {
            reply = prepared;
            haveReply = true;
        }
        ready = false;
    }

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
        discard();
        gen=data.instrument!=Platform;land=false;
        bus.reset(rate,data.master);
        groupGain=data.streamMute[streamCount]?0.:1.;groupRate=1./(4*length);
        bar = -1;
        running = latched = false;
        pending = step = -1;
        phase = samples = nextStep = 0;
        cancel();
        rack.reset(rate);
        rain.reset(rate);
        granular.reset(rate);
        alignStreams();
        clearCalls();
        kick = {}; hat = {}; snare = {}; synth = {}; answer = {};
        for (auto& tube : tubes) tube = {};
        for (auto& group : rolls) group = {};
        for (bool& b : preview) b = false;
        for (int i=0; i<Accent; ++i) {
            throwing[i] = temporary[i] = false;
            startClock(i,0);
        }
        initLevels();
    }
    void fail() noexcept { clear(); fault = true; }
    void cut(int part, bool keepPreview = false) noexcept {
        rack.cut(part);
        if(part==Kick) rain.cut();
        temporary[part] = false;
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
        clearCalls();alignStreams();
        data.slot = slot;
        pending = -1;
        manual = latched = false;
        changed();
        for (int i=0; i<Accent; ++i) {
            startClock(i,running ? nextStep : 0);
            throwing[i] = false;
        }
        event(Kind::Switch);
    }
    void capture() noexcept {
        if (take != Recording || phase < start + captured*span) return;
        if (captured < 16) {
            staging.points[captured++] = pattern().cutoff;
            event(Kind::Capture, Bass, pattern().cutoff);
        } else {
            pattern().lane = staging;
            changed();
            take = Idle;
            event(Kind::Commit, Bass);
        }
    }
    double accent(int id, bool strong) const noexcept {
        const Pattern& p = pattern();
        if (!p.accent[id]) return 1;
        return 1 + (strong ? .27 : -.70) * (p.strength/127.);
    }
    void drums(const bool* due) noexcept {
        const Pattern& p = pattern();
        bool hit[Snare+1]{}, first[Snare+1]{};
        for (int i : drumParts) {
            const Group& g = rolls[i];
            const Clock& c = clocks[i];
            if (due[i] && !data.mute[i]) {
                const Row* row = overlay(i);
                first[i] = row ? row->hit[c.local] != 0 : p.steps[i][c.local] != 0;
                // Variation is keyed to the bar and never writes to the sequence.
                // Keep kick, pinned steps and explicit fill auditions intact.
                if(data.instrument==Tribalist && i!=Kick && !row && !p.pin[i][c.local] && bar>0){
                    unsigned k=unsigned(bar)*2654435761u+unsigned(c.local*71+i*37+p.devices.field[Seed]);
                    k^=k>>16;k*=0x85ebca6bu;k^=k>>13;
                    const int energy=p.devices.field[Activity];
                    if(energy && i==Closed && first[i] && c.local%4!=2 && int(k%640)<energy)first[i]=false;
                    else if(!first[i] && (i==Closed || (i==Snare && step>11)) && int(k%920)<energy){
                        bool present=false;
                        for(int j=0;j<c.length;++j)present|=p.steps[i][j]!=0;
                        first[i]=present;
                    }
                }
            }
            // Cross-multiply to round fractional triplets up, never early.
            hit[i] = first[i] || preview[i] ||
                (g.next < g.count && (phase-g.start)*g.count >= c.width*g.next);
        }
        if (hit[Closed]) hit[Open] = false;
        for (int i : drumParts) {
            Group& g = rolls[i];
            const Clock& c = clocks[i];
            if (hit[i]) {
                double gain;
                if (first[i]) {
                    gain = accent(i,p.steps[Accent][step] != 0);
                    g = {c.next-c.width,p.roll[i] ? p.rollType : 1,1,gain,!p.steps[i][c.local]};
                } else if (preview[i]) gain = accent(i,true);
                else gain = g.gain;
                temporary[i] = (first[i] || !preview[i]) && g.temporary;
                if(i==Open || i==Closed)hatRoute=i;
                if(activeSource[i])drumVoice(i).cut(length);
                else if(i==Kick && p.devices.kick[KOn])rain.hit(p.devices.kick,data.tempo,gain);
                else drumVoice(i).hit(i,gain,length);
                rack.hit(i,activeSource[i],gain,p.sound[i]);
                routeHit(i);
                event(Kind::Hit,i,first[i] || preview[i] ? 0 : g.next,gain);
            }
            if (g.next < g.count && (phase-g.start)*g.count >= c.width*g.next) ++g.next;
            preview[i] = false;
        }
    }
    void playSynth(int id, Synth& voice) noexcept {
        const Pattern& p = pattern();
        const Clock& c = clocks[id];
        const int j = c.local;
        const Row* row = overlay(id);
        if (data.mute[id] || !(row ? row->hit[j] : p.steps[id][j])) return;
        const int authored = id == Bass ? p.note[j] : p.note2[j];
        const int duration = id == Bass ? p.gate[j] : p.gate2[j];
        const int note = row ? row->note[j] : authored;
        const int gate = row ? row->gate[j] : duration;
        temporary[id] = !p.steps[id][j] || note != authored || gate != duration;
        if (id == Bass && p.lane.valid) { hold = curve(); latched = true; }
        event(voice.active ? Kind::Legato : Kind::Attack,id,note);
        rack.hit(id,0,1.,p.sound[id]);
        routeHit(id);
        voice.onset(note,c.next-c.width + gate*c.width/4,rate);
    }
    void dispatch() noexcept {
        if (running && phase >= nextStep) {
            step = int((nextStep/span)%16);
            if (step == 0) downbeat(nextStep);
            nextStep += span;
            event(Kind::Step);
            score();
        }
        if(weave && running){
            for(int j=0;j<streamCount;++j){
                auto& n=upcoming[j];
                if(n.countdown && --n.countdown==0)
                    call(j,n.pitch,n.gain,n.position,n.length);
            }
        }
        if(animals())return;
        if (synth.active && phase >= synth.end) {
            event(Kind::Release,Bass);
            cut(Bass);
        }
        if (answer.active && phase >= answer.end) {
            event(Kind::Release,Answer);
            cut(Answer);
        }
        capture();
        bool due[Accent]{};
        if (running) {
            for (int i=0; i<Accent; ++i) {
                Clock& c = clocks[i];
                if (phase < c.next) continue;
                due[i] = true;
                c.next += c.width;
                c.local = (c.local+1)%c.length;
                if (i == audition && c.local == 0) {
                    if (auditionPlaying) discard();
                    else auditionPlaying = true;
                }
            }
            if (due[Bass]) playSynth(Bass,synth);
            if (due[Answer]) playSynth(Answer,answer);
        }
        drums(due);
        if(meetPart>=0 && phase>=meetAt)meetPart=-1; // a choked open hat cannot defer a throw
    }
    void mix(double& l,double& r) noexcept {
        const Pattern& p = pattern();
        if(animals()){
            l=r=0.;
            granular.mix(p.devices,data.streamMute,weight,l,r);
            bus.mix(data.master,l,r);
            // Gate the return as well as the dry strips, without erasing a capture.
            groupGain=data.streamMute[streamCount]?std::max(0.,groupGain-groupRate):std::min(1.,groupGain+groupRate);
            const double level=groupGain*groupGain*(3.-2.*groupGain);
            l*=level;r*=level;
            return;
        }
        for (int i=0; i<Accent; ++i) levels[i].tick(p.level[i]/127.,length);
        const double low = synth.tick(dt,length,levels[Bass].y,cutoff.tick(target(),length),
            resonance.tick(p.resonance,length),drive.tick(p.drive,length),bypass);
        const double high = answer.tick(dt,length,levels[Answer].y,cutoff2.tick(p.cutoff2,length),
            resonance2.tick(p.resonance2,length),drive2.tick(p.drive2,length),bypass);
        const double body = kickBody.tick(p.kickBody/127.,length);
        double model[Accent]{}, lin[Accent];
        for(int i=0;i<Accent;++i)lin[i]=levels[i].y;
        model[Kick]=kick.tick(dt,levels,length,body)+rain.tick()*lin[Kick];
        model[hatRoute]=hat.tick(dt,levels,length);
        model[Bass]=low;
        model[Snare]=snare.tick(dt,levels,length);
        model[Answer]=high;
        rack.mix(p,data.tempo,data.mute,lin,model,l,r);
        if(data.instrument==Platform)granular.mix(p.devices,data.streamMute,weight,l,r);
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
    s->changed();
    stop();
    return true;
}

void Engine::clearBank() noexcept {
    s->clearCalls();
    for(auto& wav:s->callBank) wav={};
    s->rack.clearBank();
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
    const int rowId = part == 0 && (c.op == Op::Note || c.op == Op::Gate) ? Bass : part;
    const bool step = range(i,0,range(rowId,Kick,Answer) ? p.length[rowId]-1 : 15);
    auto write = [&](int& field, int lo = 0, int hi = 127) {
        if (!range(v,lo,hi)) return false;
        if (field != v) { field = v; t.changed(); }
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
        if (t.running) {
            t.pending = v == a.slot ? -1 : v;
            if (t.pending >= 0) t.discard();
        }
        else if (v != a.slot) t.select(v);
        return true;
    case Op::Tempo: return !t.running && write(a.tempo,200,3000);
    case Op::Tube: return write(a.tube,0,100);
    case Op::Trim:
        if (!write(a.trim,-60,0)) return false;
        t.setTrim();
        return true;
    case Op::Mute:
        if(range(part,firstStream,streamBus)){
            if(!range(v,0,1)||!range(i,0,1))return false;
            const int target=part-firstStream;
            auto& flag=a.streamMute[target];
            // A live mute must not cancel an in-flight S2 reply or a held fill.
            if(flag!=v){
                const int frames=i&&t.running?int(2400LL*t.rate/t.speed()):0;
                if(t.animals()&&target==streamCount)t.groupRate=1./(frames?frames:4*t.length);
                for(int id=0;id<streamCount;++id){
                    const bool old=a.streamMute[id]||a.streamMute[streamCount];
                    const bool next=(id==target?v:a.streamMute[id])||(target==streamCount?v:a.streamMute[streamCount]);
                    t.granular.transition(id,old,next,frames);
                }
                if(v && !frames)
                    for(int id=0;id<streamCount;++id)
                        if(target==id||target==streamCount)t.upcoming[id]={};
                flag=v;++t.revision;
            }
            return true;
        }
        if (!voice || !write(a.mute[part],0,1)) return false;
        if (v) {
            t.cut(part);
            t.throwing[part] = false;
        }
        return true;
    case Op::Level:
        if(range(part,firstStream,streamBus-1))return write(p.devices.voice[part-firstStream][VLevel]);
        return voice && write(p.level[part]);
    case Op::Roll: return drum && write(p.roll[part],0,1);
    case Op::AccentEnable: return drum && write(p.accent[part],0,1);
    case Op::RollType: return write(p.rollType,2,4);
    case Op::Strength: return write(p.strength);
    case Op::Toggle:
        if (!range(part,Kick,Accent) || !step || (voice && p.pin[part][i])) return false;
        p.steps[part][i] ^= 1;
        t.changed();
        return true;
    case Op::KickBody: return part == Kick && write(p.kickBody);
    case Op::Note: return (s1 || s2) && step && !p.pin[rowId][i] && write(s2 ? p.note2[i] : p.note[i],24,72);
    case Op::Gate: return (s1 || s2) && step && !p.pin[rowId][i] && write(s2 ? p.gate2[i] : p.gate[i],1,64);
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
    case Op::Length:
    case Op::Division:
        if (!voice) return false;
        if (c.op == Op::Length ? !write(p.length[part],1,64) : !write(p.division[part],0,4))
            return false;
        if (!t.running) t.startClock(part,0);
        return true;
    case Op::Land:
        if (!t.running) return false;
        t.meetPart=-1;
        t.land = !t.land;
        return true;
    case Op::Pin: return voice && step && write(p.pin[part][i],0,1);
    case Op::MasterEdit:
        if(i==DelayMs&&a.master.value[Feedback]==100)return false;
        if(!t.animals() || !Master::accepts(i,v))return false;
        return write(a.master.value[i],minMaster[i],maxMaster[i]);
    case Op::FlushDelay:
        if(!t.animals())return false;
        if(a.master.value[Feedback]==100){a.master.value[Feedback]=40;t.changed();}
        t.bus.clear();
        return true;
    case Op::Gen:
        if(a.instrument!=Platform)return false;
        if (!range(v,0,1)) return false;
        t.gen = v != 0;
        if (!t.gen) {
            if(t.weave)t.clearCalls();
            t.discard();
        }
        return true;
    case Op::Audition:
    case Op::Keep:
        if (t.weave) return false;
        if (!voice || t.pending >= 0 || c.revision != t.revision) return false;
        if (v == 2 && c.op == Op::Keep) {
            if (!s2 || !t.live || !t.replyNumber || t.skipped || i != t.bar || c.run != t.run)
                return false;
            t.writeRow(Answer,t.reply,true);
            return true;
        }
        if (t.live || !range(v,0,1) || (v && !t.gen) || (!v && c.row.method > 1)
            || !editable(p,part,c.row,false)) return false;
        if (c.op == Op::Keep) t.writeRow(part,c.row,true);
        else {
            t.discard();
            t.audition = part;
            t.proposal = c.row;
        }
        return true;
    case Op::Cancel:
        if(t.weave)t.clearCalls();
        t.discard();
        return true;
    case Op::Undo:
        if (t.undoPart < 0 || t.pending >= 0) return false;
        t.writeRow(t.undoPart,t.previous,false);
        return true;
    case Op::Live:
        if(t.weave)return false;
        if (!s2 || !t.gen || !t.running || t.pending >= 0 || t.live) return false;
        for (int id : {Bass,Answer})
            if (p.length[id] != 16 || p.division[id] || t.clocks[id].length != 16
                || t.clocks[id].division) return false;
        t.discard();
        t.live = true;
        ++t.run;
        t.listenBar = t.bar+1;
        return true;
    case Op::Reply:
        if (!s2 || !t.live || t.ready || c.run != t.run || c.revision != t.revision
            || i < 0 || i != t.nextReply() || !editable(p,part,c.row,true)) return false;
        t.prepared = c.row;
        t.ready = true;
        return true;
    case Op::Freeze:
        if (!t.live || !range(v,0,1) || (v && !t.haveReply)) return false;
        t.frozen = v != 0;
        if (t.frozen) t.ready = false;
        return true;
    case Op::Source:
        if(i && i!=a.slot+1)return false;
        if (!drum || !write(p.sound[part].source,0,userBase+userCount-1)) return false;
        if (!t.running && t.activeSource[part] != v) {
            t.cut(part);
            t.activeSource[part] = v;
        }
        return true;
    case Op::Pitch: return drum && write(p.sound[part].pitch,-24,24);
    case Op::First: return drum && write(p.sound[part].first,0,p.sound[part].last-1);
    case Op::Last: return drum && write(p.sound[part].last,p.sound[part].first+1,1000);
    case Op::Fade: return drum && write(p.sound[part].fade,0,50);
    case Op::Gain: return drum && write(p.sound[part].gain);
    case Op::Insert: return voice && write(p.sound[part].insert,0,2);
    case Op::Amount: return voice && write(p.sound[part].amount);
    case Op::Delay: return voice && write(p.sound[part].delay);
    case Op::Room: return voice && write(p.sound[part].room);
    case Op::DelaySteps: return write(p.delaySteps,1,8);
    case Op::Size: return write(p.size);
    case Op::Throw:
        if (!voice || !range(v,0,1)) return false;
        t.throwing[part] = v != 0;
        return true;
    case Op::Meet: return t.meet(part,i,v);
    case Op::Bind:
        if(!t.rack.bind(v,c.sample))return false;
        t.callBank[v-userBase]=c.sample;
        return true;
    case Op::Device: {
        if((c.run && c.run!=std::uint64_t(a.slot+1)) || !deviceRange(part,i,v))return false;
        int& control=*deviceSlot(p.devices,part,i);
        if(control==v)return true;
        if(part==0 && i==KOn && !t.activeSource[Kick]) t.cut(Kick);
        if(range(part,1,streamCount) && i==VSource){t.granular.cut(part-1);t.upcoming[part-1]={};}
        return write(control);
    }
    case Op::StreamLength:
        if(!range(part,0,streamCount-1) || !write(p.devices.cycle[part],1,16))return false;
        if(t.cursor[part]>=v)t.cursor[part]=v-1;
        return true;
    case Op::DeviceMask:
        return range(part,0,streamCount-1)&&write(p.devices.hits[part],0,65535);
    case Op::DeviceStep:
        if(!range(part,0,streamCount-1)||!range(i,0,15))return false;
        p.devices.hits[part]^=1<<i;
        t.changed();
        return true;
    case Op::VoicePreset:
        if(!range(part,0,streamCount-1)||!range(v,0,4))return false;
        t.granular.cut(part);t.upcoming[part]={};
        patchVoice(p.devices,part,v);
        t.changed();
        return true;
    case Op::Call: return a.instrument!=Tribalist && range(part,0,streamCount-1)&&t.call(part,0,1.,0,0,true);
    case Op::Weave:
        if(a.instrument!=Platform)return false;
        if(!range(v,0,1)||(v && (!t.gen||!t.running||t.live||t.audition>=0||t.pending>=0)))return false;
        if(t.weave!=(v!=0)){
            if(!v)t.clearCalls();
            else {t.paths.reset();t.weave=true;}
        }
        return true;
    case Op::Listen: return t.rack.listen(v);
    }
    return false;
}

Snapshot Engine::snapshot() const noexcept {
    const State& t = *s;
    const double progress = t.take == Recording ?
        std::min(1.,double(t.phase-t.start)/t.loop) : 0.;
    Snapshot out{t.data,t.pending,t.step,t.take,t.running,t.fault,progress,t.target(),t.revision};
    for (int i=0; i<Accent; ++i) {
        out.local[i] = t.clocks[i].local;
        out.activeLength[i] = t.clocks[i].length;
        out.activeDivision[i] = t.clocks[i].division;
        out.activeSource[i] = t.activeSource[i];
        out.throwing[i] = t.throwing[i];
    }
    out.bar = t.bar;
    out.land = t.land;
    out.meetPart=t.meetPart;
    if(t.meetPart>=0){
        out.meetStep=t.meetStep;
        out.meetBeats=std::max(0.,double(t.meetAt-t.phase)/(4*t.span));
    }
    out.gen = t.gen;
    out.weave=t.weave;
    out.speaker=t.dialogue.speaker();out.answering=t.dialogue.answering();
    out.held=t.bus.frozen();
    out.lastStream=t.lastStream;
    out.onsets=t.onsets;
    for(int i=0;i<streamCount;++i){
        out.streamStep[i]=t.cursor[i];out.streamMeter[i]=t.granular.meter(i);
        out.streamGate[i]=t.granular.gate(i);
    }
    out.undo = t.undoPart >= 0;
    out.audition = t.audition;
    out.auditionPlaying = t.auditionPlaying;
    out.live = t.live;
    out.frozen = t.frozen;
    out.ready = t.ready;
    out.skipped = t.skipped;
    out.listenBar = t.listenBar;
    out.nextReply = t.nextReply();
    out.replyNumber = t.replyNumber;
    out.run = t.run;
    if (t.live && t.replyNumber && !t.skipped) out.reply = t.reply;
    return out;
}

void Engine::process(float* left, float* right, int frames, float* dry) noexcept {
    State& t = *s;
    for (int i=0; i<frames; ++i) {
        if (!t.fault) {
            t.dispatch();
            double x,y;
            t.mix(x,y);
            t.output(x,y,left[i],right[i]);
            if (dry) dry[i] = t.fault ? 0 : float(x);
            if (t.running) t.phase += t.speed();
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
