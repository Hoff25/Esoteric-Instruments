// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

using namespace emx;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { ++failures; std::printf("FAIL line %d: %s\n",__LINE__,#test); } } while (false)
using Audio = std::vector<float>;
using Events = std::vector<Event>;
using Tick = std::int64_t;

double peak(const Audio& a) {
    double m = 0;
    for (float x : a) {
        if (!std::isfinite(x)) return std::numeric_limits<double>::infinity();
        m = std::max(m,std::abs(double(x)));
    }
    return m;
}
double distance(const Audio& a, const Audio& b) {
    if (a.size()!=b.size()) return 1e6;
    double d = 0;
    for (std::size_t i=0; i<a.size(); ++i)
        d = std::max(d,std::abs(double(a[i])-b[i]));
    return d;
}
bool same(const Events& a, const Events& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i=0; i<a.size(); ++i) {
        const Event& x=a[i]; const Event& y=b[i];
        if (x.sample != y.sample || x.kind != y.kind || x.slot != y.slot
            || x.step != y.step || x.part != y.part || x.value != y.value || x.gain != y.gain)
            return false;
    }
    return true;
}
struct Run {
    Engine engine;
    Events events;
    Trace trace;
    Audio left, right, dry;
    int pos = 0;
    explicit Run(Session data = examples(), int rate = 48000, int cap = 512)
        : events(cap), trace{events.data(),events.size()} {
        CHECK(engine.prepare(rate));
        CHECK(engine.load(data));
        engine.trace(&trace);
    }
    bool send(Op op, int v = 0, int part = 0, int index = 0) {
        return engine.apply({op,part,index,v});
    }
    void set(Op op, int v = 0, int part = 0, int index = 0) {
        CHECK(send(op,v,part,index));
    }
    void to(int end, int block = 257) {
        CHECK(end >= pos);
        for (auto v : {&left,&right,&dry}) v->resize(end);
        constexpr int split[] = {17,513,31,1,79,1011,53};
        for (int j=0; pos<end; ++j) {
            const int n = std::min(end-pos,block ? block : split[j%7]);
            engine.process(left.data()+pos,right.data()+pos,n,dry.data()+pos);
            pos += n;
        }
        CHECK(!engine.snapshot().fault && !trace.overflow);
    }
    Events get(Kind kind, int part = -1) const {
        Events result;
        for (std::size_t i=0; i<trace.used; ++i) {
            const Event& e=events[i];
            if (e.kind == kind && (part < 0 || part == e.part)) result.push_back(e);
        }
        return result;
    }
    bool has(Kind kind, int time, int part = -1) const {
        for (const Event& e : get(kind,part)) if (e.sample == time) return true;
        return false;
    }
    Snapshot snap() const { return engine.snapshot(); }
};

void clockAndTransport() {
    Run a;
    a.set(Op::Play);
    CHECK(!a.send(Op::Tempo,1400));
    a.to(38400);
    a.set(Op::Slot,1);
    CHECK(!a.send(Op::Rec) && a.snap().pending == 1);
    a.to(76800);
    CHECK(a.snap().session.slot == 0 && a.snap().step == 15);
    a.to(76801);
    CHECK(a.has(Kind::Legato,19200) && a.has(Kind::Release,33600));
    CHECK(!a.has(Kind::Release,20400) && !a.has(Kind::Attack,19200));
    CHECK(a.has(Kind::Hit,48000,Closed) && !a.has(Kind::Hit,48000,Open));
    CHECK(a.has(Kind::Switch,76800) && a.get(Kind::Switch).size()==1);
    CHECK(a.snap().session.slot == 1 && a.snap().step == 0 && a.snap().pending == -1);
    std::printf("Trace 48k 150 BPM (kind: 0 step,1 hit,2 attack,3 legato,4 release,5 switch)\n");
    for (std::size_t i=0; i<a.trace.used; ++i) {
        const Event& e = a.events[i];
        std::printf("  %lld kind=%d slot=%d step=%d part=%d value=%d\n",
            static_cast<long long>(e.sample),int(e.kind),e.slot,e.step+1,e.part,e.value);
    }
    Run b;
    b.set(Op::Gate,16,Bass,0);
    b.set(Op::Play);
    b.to(19201);
    CHECK(b.has(Kind::Release,19200) && b.has(Kind::Attack,19200));
    CHECK(!b.has(Kind::Legato,19200));
    b.set(Op::Slot,1);
    b.set(Op::Slot,0);
    CHECK(b.snap().pending == -1);
    b.set(Op::Slot,1);
    b.set(Op::Reset);
    CHECK(b.snap().pending == -1 && b.snap().playing);
    b.to(19202);
    CHECK(b.snap().step == 0 && b.left.back() == a.left.front());
    b.set(Op::Slot,1);
    b.set(Op::Stop);
    b.to(20202);
    CHECK(!b.snap().playing && b.snap().step == -1 && b.snap().pending == -1);
    CHECK(peak(Audio(b.left.end()-1000,b.left.end())) == 0);
    b.set(Op::Slot,1);
    CHECK(b.snap().session.slot == 1);
    for (int offset : {-1,0,1}) {
        Run r;
        r.set(Op::Play);
        r.to(76800+offset);
        r.set(Op::Mute,1,Kick);
        r.set(Op::Slot,1);
        r.to(153601);
        CHECK(r.get(Kind::Switch).size() == 1);
        CHECK(r.has(Kind::Switch,offset>0 ? 153600 : 76800));
        CHECK(r.snap().session.mute[Kick] == 1 && !r.has(Kind::Hit,153600,Kick));
    }
    Session p{};
    p.patterns[0].steps[Bass][15] = p.patterns[0].steps[Bass][0] = 1;
    p.patterns[0].gate[15] = 5;
    Run across(p);
    across.set(Op::Play);
    across.to(76801);
    CHECK(across.has(Kind::Legato,76800));
    Run change(p);
    change.set(Op::Play);
    change.to(76799);
    change.set(Op::Slot,1);
    change.to(77000);
    CHECK(peak(Audio(change.dry.begin()+76896,change.dry.end())) == 0);
}

void motion() {
    Run a;
    a.set(Op::Rec);
    CHECK(!a.send(Op::Slot,1) && !a.send(Op::Motion,Off));
    a.set(Op::Cutoff,44);
    a.set(Op::Play);
    a.set(Op::Cutoff,44);
    a.to(21600);
    CHECK(a.snap().take == Armed);
    a.set(Op::Cutoff,45);
    a.to(26400);
    a.set(Op::Cutoff,93);
    a.set(Op::CutoffRelease);
    a.to(98400);
    CHECK(a.snap().take == Recording && !a.snap().session.patterns[0].lane.valid);
    CHECK(a.snap().progress == 1 && a.snap().effective == 93);
    a.to(98401);
    auto lane = a.snap().session.patterns[0].lane;
    CHECK(a.snap().take == Idle && lane.valid && lane.phase == 4.5/16);
    CHECK(lane.points[0] == 45 && lane.points[1] == 93 && lane.points[15] == 93);
    CHECK(a.has(Kind::Commit,98400) && a.get(Kind::Capture).size() == 16);
    std::printf("Take first=%lld commit=%lld phase=%.9f\n",
        static_cast<long long>(a.get(Kind::Capture).front().sample),
        static_cast<long long>(a.get(Kind::Commit).front().sample),lane.phase);
    Session saved = a.snap().session;
    for (Op action : {Op::Stop,Op::Reset,Op::Rec}) {
        Run r(saved);
        r.set(Op::Play);
        r.to(72500);
        r.set(Op::Rec);
        r.set(Op::Cutoff,56);
        r.to(145000);
        CHECK(!r.send(Op::Slot,1) && !r.send(Op::Motion,Off));
        r.set(action);
        r.to(150000);
        auto p = r.snap().session.patterns[0];
        CHECK(p.lane.phase == lane.phase && std::equal(lane.points,lane.points+16,p.lane.points));
        CHECK(r.snap().take == Idle && r.get(Kind::Commit).empty());
    }
    Run recover(saved);
    recover.set(Op::Play);
    recover.set(Op::Rec);
    recover.set(Op::Cutoff,96);
    recover.to(512);
    recover.set(Op::Toggle,0,Open,15);
    recover.engine.stop();
    CHECK(recover.engine.prepare(44100));
    auto q = recover.snap();
    CHECK(!q.playing && q.take == Idle && q.session.patterns[0].steps[Open][15]);
    CHECK(q.session.patterns[0].lane.phase == lane.phase && q.session.patterns[0].lane.points[0]==45);
    for (int rate : {44100,48000}) {
        Run r(saved,rate);
        r.set(Op::Play);
        r.to(rate*45/100);
        CHECK(std::abs(r.snap().effective-45) < 1e-8);
        r.to(rate*5/10);
        CHECK(std::abs(r.snap().effective-69) < 1e-8);
    }

    Session p{};
    Pattern& x=p.patterns[0];
    x.steps[Bass][0] = 1;
    x.gate[0] = 12;
    x.lane = {1,0,{32,96,78}};
    for (int mode : {Off,Smooth,TrigHold}) {
        x.motion = mode;
        Run r(p);
        r.set(Op::Play);
        r.to(2400);
        const double expected = mode==Off ? 72 : mode==Smooth ? 64 : 32;
        std::printf("Control mode=%d sample=2400 value=%.4f\n",mode,r.snap().effective);
        CHECK(r.snap().effective == expected);
        r.set(Op::Cutoff,88);
        CHECK(r.snap().effective == 88);
        r.set(Op::CutoffRelease);
        CHECK(r.snap().effective == (mode==Off ? 88 : expected));
        r.set(Op::Toggle,0,Bass,1);
        r.to(4801);
        CHECK(r.has(Kind::Legato,4800));
        if (mode == TrigHold) CHECK(r.snap().effective == 96);
        r.to(74400);
        if (mode == Smooth) CHECK(r.snap().effective == 16);
    }
}

void drums() {
    for (int count : {2,3,4}) {
        Run r;
        r.set(Op::Slot,1);
        r.set(Op::Mute,1,Bass);
        r.set(Op::RollType,count);
        r.set(Op::Strength,127);
        r.set(Op::Play);
        r.to(9601);
        r.set(Op::RollType,count==4 ? 2 : 4);
        r.to(19201);
        const auto hats=r.get(Kind::Hit,Closed), kicks=r.get(Kind::Hit,Kick);
        CHECK(hats.size() == std::size_t(count));
        for (std::size_t i=0; i<hats.size(); ++i)
            CHECK(hats[i].sample == 9600 + Tick(i)*4800/count && hats[i].gain == 1);
        CHECK(kicks.size()==2 && std::abs(kicks[0].gain-1.27)<1e-9 && std::abs(kicks[1].gain-.30)<1e-9);
        if (hats.size()>1 && kicks.size()>1)
            std::printf("Roll n=%d start=%lld spacing=%lld kick gains=%.2f %.2f\n",count,
                static_cast<long long>(hats[0].sample),static_cast<long long>(hats[1].sample-hats[0].sample),
                kicks[0].gain,kicks[1].gain);
    }
    Session a{};
    Pattern& p=a.patterns[0];
    p.steps[Open][0] = p.steps[Closed][0] = p.roll[Open] = p.roll[Closed] = 1;
    p.accent[Closed] = p.steps[Accent][0] = 1;
    p.strength = 127;
    Run h(a);
    h.set(Op::Play);
    h.to(1);
    h.set(Op::Strength,0);
    h.to(4800);
    CHECK(h.get(Kind::Hit,Open).empty() && h.get(Kind::Hit,Closed).size()==3);
    for (auto& e : h.get(Kind::Hit)) CHECK(e.gain==1.27);
    Run m(a);
    m.set(Op::Mute,1,Closed);
    m.set(Op::Play);
    m.to(100);
    m.set(Op::Mute,1,Open);
    m.to(300);
    m.set(Op::Preview,0,Open);
    m.set(Op::Mute,0,Open);
    m.to(4800);
    CHECK(m.get(Kind::Hit).size()==1 && m.has(Kind::Hit,0,Open));
    CHECK(peak(Audio(m.dry.begin()+196,m.dry.end()))==0);
    Run audition(a);
    audition.set(Op::Preview,0,Closed);
    audition.set(Op::Preview,0,Open);
    audition.to(9600);
    auto hits = audition.get(Kind::Hit);
    CHECK(hits.size()==1 && hits[0].part==Closed && hits[0].gain==1.27);
    Run choke(a);
    choke.set(Op::Preview,0,Open);
    choke.to(1600);
    choke.set(Op::Preview,0,Closed);
    choke.to(6400);
    CHECK(std::equal(choke.dry.begin()+1696,choke.dry.end(),audition.dry.begin()+96));

    // Same-sample previews are pending dispatch, not outgoing voices.
    Session crossing{};
    crossing.patterns[1].steps[Open][0]=1;
    Run boundary(crossing);
    boundary.set(Op::Play);
    boundary.to(76800);
    boundary.set(Op::Slot,1);
    boundary.set(Op::Preview,0,Closed);
    boundary.set(Op::Preview,0,Kick);
    boundary.set(Op::Preview,0,Snare);
    boundary.to(76801);
    CHECK(boundary.has(Kind::Hit,76800,Closed));
    CHECK(!boundary.has(Kind::Hit,76800,Open));
    CHECK(boundary.has(Kind::Hit,76800,Kick));
    CHECK(boundary.has(Kind::Hit,76800,Snare));
    Session openOnly{};
    Run openPreview(openOnly);
    openPreview.set(Op::Play);
    openPreview.to(76800);
    openPreview.set(Op::Slot,1);
    openPreview.set(Op::Preview,0,Open);
    openPreview.to(76801);
    CHECK(openPreview.has(Kind::Hit,76800,Open));
}


void snareTests(int rate) {
    // Audition and sequence share exactly one voice per drum. The three
    // simultaneous paths must add to their isolated pre-tube renders.
    const int step = rate/10;
    Session a{};
    auto& p = a.patterns[0];
    for (int id : {Kick,Open,Closed,Snare}) p.steps[id][0] = 1;
    Run together(a,rate), preview(a,rate);
    together.set(Op::Play);
    for (int id : {Snare,Closed,Kick,Open}) preview.set(Op::Preview,0,id);
    together.to(step);
    preview.to(step,1);
    CHECK(together.get(Kind::Hit).size()==3 && !together.has(Kind::Hit,0,Open));
    CHECK(preview.get(Kind::Hit).size()==3 && !preview.has(Kind::Hit,0,Open));
    CHECK(preview.dry == together.dry && peak(preview.dry)>.05);
    Audio sum(step);
    for (int id : {Snare,Kick,Closed}) {
        Run single(a,rate);
        single.set(Op::Preview,0,id);
        single.to(step);
        CHECK(single.has(Kind::Hit,0,id) && peak(single.dry)>.05);
        for (int j=0; j<step; ++j) sum[j]+=single.dry[j];
        if (id == Snare) CHECK(peak(Audio(single.dry.begin()+step/2,single.dry.end()))>.01);
    }
    CHECK(distance(sum,together.dry)<1e-6);
    a.mute[Snare] = 1;
    Run absent(a,rate);
    absent.set(Op::Preview,0,Snare);
    absent.set(Op::Play);
    absent.to(step);
    CHECK(!absent.has(Kind::Hit,0,Snare) && distance(sum,absent.dry)>.05);
    a.mute[Snare] = 0;
    p.level[Snare] = 0;
    Run silent(a,rate);
    silent.set(Op::Play);
    silent.to(step);
    CHECK(silent.has(Kind::Hit,0,Snare) && silent.dry==absent.dry);

    for (int count : {2,3,4}) {
        Run r(Session{},rate);
        r.set(Op::Toggle,0,Snare,0);
        r.set(Op::Toggle,0,Snare,1);
        r.set(Op::Toggle,0,Accent,0);
        r.set(Op::Roll,1,Snare);
        r.set(Op::AccentEnable,1,Snare);
        r.set(Op::Strength,127);
        r.set(Op::RollType,count);
        r.set(Op::Preview,0,Snare);
        r.set(Op::Play);
        r.to(step+1);
        r.set(Op::Mute,1,Snare);
        r.set(Op::Preview,0,Snare);
        r.set(Op::Mute,0,Snare);
        r.to(step*2);
        const auto hits = r.get(Kind::Hit,Snare);
        CHECK(hits.size()==std::size_t(count+1));
        for (int j=0; j<int(hits.size()); ++j) {
            CHECK(hits[j].sample == (step*j+count-1)/count);
            CHECK(hits[j].value == j%count);
            CHECK(std::abs(hits[j].gain-(j<count ? 1.27 : .30))<1e-9);
        }
        CHECK(peak(Audio(r.dry.begin()+step+1+rate/500,r.dry.end()))==0);
    }
    Run bad(Session{},rate);
    const auto rev=bad.snap().revision;
    for (int id : {-1,int(Bass),int(Accent),Accent+1}) {
        CHECK(!bad.send(Op::Roll,1,id) && !bad.send(Op::AccentEnable,1,id));
        CHECK(!bad.send(Op::Preview,0,id));
    }
    for (Op op : {Op::Rec,Op::Motion,Op::Note,Op::Gate,Op::Cutoff,Op::CutoffRelease,Op::Resonance,Op::Drive})
        CHECK(!bad.send(op,op==Op::Note ? 60 : 1,Snare));
    CHECK(!bad.send(Op::Mute,2,Snare) && !bad.send(Op::Level,128,Snare));
    CHECK(!bad.send(Op::Roll,-1,Snare) && !bad.send(Op::AccentEnable,2,Snare));
    CHECK(!bad.send(Op::Toggle,0,Snare,16));
    for (int* field : {&p.roll[Bass],&p.accent[Bass],&p.roll[Snare],&p.accent[Snare],
                       &a.mute[Snare],&p.steps[Snare][15],&p.level[Snare]}) {
        *field = field==&p.roll[Bass] || field==&p.accent[Bass] ? 1 : -1;
        CHECK(!bad.engine.load(a));
        *field = 0;
    }
    CHECK(valid(a) && bad.snap().revision==rev);
    std::printf("rate=%d D2 simultaneous dry_error=%.9g muted_difference=%.6g\n",
                rate,distance(sum,together.dry),distance(sum,absent.dry));
}

void answerTests(int rate) {
    const int step=rate/10;
    Session a{};
    auto& p=a.patterns[0];
    p.steps[Answer][0]=p.steps[Answer][4]=p.steps[Answer][5]=1;
    p.gate2[0]=17;
    p.gate2[5]=1;
    p.note2[4]=64;
    p.note2[5]=67;
    Run gates(a,rate);
    gates.set(Op::Play);
    gates.to(6*step);
    CHECK(gates.has(Kind::Attack,0,Answer) && gates.has(Kind::Legato,4*step,Answer));
    CHECK(gates.has(Kind::Release,5*step,Answer) && gates.has(Kind::Attack,5*step,Answer));
    CHECK(gates.has(Kind::Release,5*step+(step+3)/4,Answer));
    CHECK(gates.get(Kind::Release).size()==2 && gates.get(Kind::Attack,Bass).empty());
    CHECK(peak(Audio(gates.dry.begin()+5*step+step/2,gates.dry.end()))==0);

    p.steps[Bass][0]=1;
    p.gate[0]=64;
    p.lane={1,0,{27,86,30}};
    p.motion=Smooth;
    Run both(a,rate);
    a.mute[Answer]=1;
    Run low(a,rate);
    a.mute[Answer]=0;
    a.mute[Bass]=1;
    Run high(a,rate);
    for (Run* r : {&both,&low,&high}) {
        r->set(Op::Play);
        r->to(step);
    }
    Audio sum=low.dry;
    for (int j=0; j<step; ++j) sum[j]+=high.dry[j];
    CHECK(distance(sum,both.dry)<1e-6 && peak(high.dry)>.02 && peak(low.dry)>.02);
    both.set(Op::Mute,1,Bass);
    both.to(5*step);
    high.to(5*step);
    CHECK(std::equal(both.dry.begin()+step+rate/500,both.dry.end(),high.dry.begin()+step+rate/500));
    both.set(Op::Mute,1,Answer);
    both.to(6*step);
    CHECK(!both.has(Kind::Attack,5*step,Answer));
    CHECK(peak(Audio(both.dry.begin()+5*step+rate/500,both.dry.end()))==0);

    // Compare S2 against the same phrase and controls played through S1.
    auto phrase = [&](int id, int cutoffValue, int res, int driveValue, bool bypass=false) {
        Run r(Session{},rate);
        r.engine.bypassDrive(bypass);
        r.set(Op::Note,63,id,0);
        r.set(Op::Gate,9,id,0);
        r.set(Op::Toggle,0,id,0);
        r.set(Op::Cutoff,cutoffValue,id);
        r.set(Op::CutoffRelease,0,id);
        r.set(Op::Resonance,res,id);
        r.set(Op::Drive,driveValue,id);
        r.set(Op::Level,109,id);
        r.set(Op::Play);
        r.to(3*step);
        CHECK(r.has(Kind::Release,(9*step+3)/4,id));
        return r.dry;
    };
    const Audio ref=phrase(Answer,82,92,0);
    CHECK(ref==phrase(Bass,82,92,0));
    CHECK(distance(ref,phrase(Answer,33,92,0))>.01);
    CHECK(distance(ref,phrase(Answer,82,0,0))>.01);
    CHECK(distance(ref,phrase(Answer,82,92,127))>.01);
    CHECK(ref==phrase(Answer,82,92,127,true)); // negative control

    a.mute[Bass]=0;
    Run take(a,rate);
    take.set(Op::Play);
    take.set(Op::Cutoff,45,Bass);
    take.set(Op::CutoffRelease,0,Answer);
    CHECK(take.snap().effective==45);
    take.set(Op::CutoffRelease,0,Bass);
    CHECK(take.snap().effective==27);
    take.set(Op::Rec,0,Bass);
    take.set(Op::Cutoff,98,Answer);
    CHECK(take.snap().take==Armed && take.snap().effective==27);
    take.set(Op::Cutoff,41,Bass);
    take.to(step);
    CHECK(!take.send(Op::Rec,0,Answer) && !take.send(Op::Motion,Off,Answer));
    CHECK(take.snap().take==Recording);
    take.set(Op::Cutoff,56,Answer);
    take.set(Op::Resonance,95,Answer);
    take.set(Op::Drive,47,Answer);
    take.set(Op::Note,72,Answer,3);
    take.set(Op::Gate,64,Answer,3);
    take.set(Op::Toggle,0,Answer,3);
    take.set(Op::Toggle,0,Answer,3);
    take.to(16*step+1);
    const Pattern out=take.snap().session.patterns[0];
    CHECK(out.cutoff==41 && out.resonance==64 && out.drive==18 && out.note[3]==45 && out.gate[3]==4);
    CHECK(out.cutoff2==56 && out.resonance2==95 && out.drive2==47);
    CHECK(out.note2[3]==72 && out.gate2[3]==64 && !out.steps[Answer][3]);
    CHECK(take.get(Kind::Capture,Bass).size()==16 && take.has(Kind::Commit,16*step,Bass));
    CHECK(take.get(Kind::Capture,Answer).empty() && take.get(Kind::Commit,Answer).empty());
    for (int value : out.lane.points) CHECK(value==41);
    const auto rev=take.snap().revision;
    CHECK(!take.send(Op::Rec,0,Answer) && !take.send(Op::Motion,Smooth,Answer));
    CHECK(!take.send(Op::Roll,1,Answer) && !take.send(Op::AccentEnable,1,Answer));
    CHECK(!take.send(Op::Preview,0,Answer) && !take.send(Op::Note,23,Answer));
    CHECK(!take.send(Op::Note,60,Answer,-1) && !take.send(Op::Gate,1,Answer,16));
    CHECK(!take.send(Op::Gate,65,Answer) && !take.send(Op::Cutoff,-1,Answer));
    CHECK(!take.send(Op::Resonance,128,Answer) && !take.send(Op::Drive,128,Answer));
    for (int* field : {&p.cutoff2,&p.resonance2,&p.drive2,&p.level[Answer],&p.note2[15],
                       &p.gate2[0],&p.steps[Answer][7],&a.mute[Answer],&p.kickBody}) {
        const int saved=*field;
        *field=128;
        CHECK(!take.engine.load(a));
        *field=saved;
    }
    CHECK(valid(a) && take.snap().revision==rev && take.snap().playing);
    take.engine.stop();
    CHECK(take.engine.prepare(rate==44100 ? 48000 : 44100));
    take.to(17*step);
    CHECK(!take.snap().playing && take.snap().session.patterns[0].drive2==47);
    CHECK(peak(Audio(take.left.begin()+16*step+1,take.left.end()))==0);
    std::printf("rate=%d S2 independent gates, filter, mute, recording and recovery checked\n",rate);
}

void responseTests(int rate) {
    const Session a=response();
    const int step=rate/10, bar=step*16;
    Run r(a,rate);
    r.set(Op::Play);
    r.to(bar/2);
    r.set(Op::Slot,1);
    r.to(bar);
    CHECK(r.get(Kind::Hit,Snare).empty() && r.get(Kind::Attack,Answer).empty());
    CHECK(r.snap().session.slot==0 && r.snap().pending==1);
    r.to(bar+1);
    CHECK(r.get(Kind::Switch).size()==1 && r.has(Kind::Switch,bar));
    CHECK(r.snap().session.slot==1 && r.snap().pending==-1);
    r.to(2*bar);
    const Events hits=r.get(Kind::Hit,Snare), notes=r.get(Kind::Attack,Answer);
    CHECK(hits.size()==2 && r.has(Kind::Hit,bar+step*4,Snare) && r.has(Kind::Hit,bar+step*12,Snare));
    CHECK(notes.size()==4 && r.get(Kind::Hit,Closed).size()==14);
    constexpr int melody[]={64,60,67,64};
    for (int j=0; j<4; ++j) {
        const int at=bar+step*(2+4*j);
        CHECK(j<int(notes.size()) && notes[j].value==melody[j] && notes[j].sample==at);
        CHECK(r.has(Kind::Release,at+step,Answer));
    }
    CHECK(peak(r.left)<std::pow(10.,-3./20.) && peak(r.left)>.02);
    std::printf("rate=%d Response switch=%d S2 onsets=%zu D2 hits=%zu peak=%.3f dBFS\n",
                rate,bar,notes.size(),hits.size(),20*std::log10(peak(r.left)));
    Session crossing{};
    for (auto& p : crossing.patterns) p.steps[Answer][0]=1;
    crossing.patterns[0].steps[Answer][15]=1;
    crossing.patterns[0].gate2[15]=8;
    for (int offset : {-1,0,1}) {
        Run change(crossing,rate);
        change.set(Op::Play);
        change.to(bar+offset);
        change.set(Op::Slot,1);
        change.to(2*bar+1);
        const int at=offset>0 ? 2*bar : bar;
        CHECK(change.has(Kind::Switch,at) && change.get(Kind::Switch).size()==1);
        CHECK(change.has(Kind::Attack,at,Answer) && !change.has(Kind::Legato,at,Answer));
        CHECK(change.has(Kind::Legato,bar,Answer)==(offset>0));
    }
}

// Check every ideal deadline against the rendered sample time by integer
// cross-products, including triplets, quarter gates and unswung downbeats.
void longClock(int rate) {
    constexpr int tempo = 1373, bars = 1000;
    Session a{};
    a.tempo = tempo;
    const Tick span = 150*rate;
    const Tick end = (span*16*bars + tempo-1)/tempo;
    Run r(a,rate,bars*16);
    r.set(Op::Play);
    std::array<float,512> left{},right{};
    for (Tick i=0; i<end; i+=512)
        r.engine.process(left.data(),right.data(),int(std::min<Tick>(512,end-i)));
    CHECK(!r.trace.overflow && r.trace.used==bars*16);
    Tick worst=0;
    for (std::size_t i=0; i<r.trace.used; ++i) {
        const Event& e=r.events[i];
        Tick error = e.sample*tempo - Tick(i)*span;
        CHECK(e.kind==Kind::Step && e.step==int(i%16) && error>=0 && error<tempo);
        worst=std::max(worst,error);
    }
    std::printf("rate=%d tempo=137.3 bars=%d deadlines=%zu worst_late_samples=%.9f\n",
        rate,bars,r.trace.used,double(worst)/tempo);

    a.patterns[0].roll[Kick] = 1;
    for (int j=0; j<16; ++j) {
        a.patterns[0].steps[Kick][j]=1;
        a.patterns[0].steps[Bass][j]=1;
        a.patterns[0].gate[j]=1;
    }
    Run v(a,rate,512);
    v.set(Op::Play);
    v.to(int((span*16*4 + tempo-1)/tempo));
    auto hits = v.get(Kind::Hit);
    auto releases = v.get(Kind::Release);
    CHECK(hits.size()==192 && releases.size()==64);
    for (std::size_t i=0; i<hits.size(); ++i) {
        Tick error = hits[i].sample*tempo*3 - Tick(i)*span;
        CHECK(error>=0 && error<tempo*3);
    }
    for (std::size_t i=0; i<releases.size(); ++i) {
        Tick error = releases[i].sample*tempo*4 - (4*Tick(i)+1)*span;
        CHECK(error>=0 && error<tempo*4);
    }
}

void blockInvariance(int rate, Session a) {
    a.tempo = 1373;
    Audio main, dry;
    Events reference;
    for (int block : {1,64,257,512,0}) {
        Run r(a,rate);
        r.set(Op::Play);
        r.to(15678,block);
        r.set(Op::Rec);
        r.set(Op::Cutoff,39);
        r.to(36001,block);
        r.set(Op::Cutoff,116);
        r.set(Op::CutoffRelease);
        r.to(113777,block);
        r.set(Op::Mute,1,Kick);
        r.to(154321,block);
        r.set(Op::Mute,0,Kick);
        r.set(Op::Slot,1);
        r.to(286900,block);
        r.events.resize(r.trace.used);
        if (block==1) { main=r.left; dry=r.dry; reference=r.events; }
        CHECK(same(reference,r.events) && r.get(Kind::Switch).size()==1);
        CHECK(distance(main,r.left)<=1e-6 && distance(main,r.right)<=1e-6 && distance(dry,r.dry)<=1e-6);
        std::printf("rate=%d block=%d (0 irregular) events=%zu equal=%d audio_error=%.9g dry_error=%.9g\n",
            rate,block,r.trace.used,int(same(reference,r.events)),distance(main,r.left),distance(dry,r.dry));
    }
}

double harmonic(const Audio& x, int rate, int hz) {
    double real = 0, imag = 0;
    for (int i=0; i<rate; ++i) {
        const double phase = 6.283185307179586 * i * hz / rate;
        real += x[i+rate/4]*std::cos(phase);
        imag += x[i+rate/4]*std::sin(phase);
    }
    return (real*real+imag*imag)*4./rate/rate;
}
double ratio(const Audio& x, int rate) {
    return 10*std::log10(harmonic(x,rate,300)/harmonic(x,rate,100));
}
void tube(int rate) {
    auto measure = [&](int amount, int trim) {
        Run r(Session{},rate);
        r.set(Op::Tube,amount);
        r.set(Op::Trim,trim);
        Audio x(5*rate/4), y(x.size());
        for (int i=0; i<int(x.size()); ++i)
            x[i] = float(std::pow(10.,-12./20.)*std::sin(6.283185307179586*100*i/rate));
        r.engine.injectTube(x.data(),y.data(),int(x.size()));
        CHECK(peak(y)==0 && peak(x)>.01);
        return x;
    };
    Audio low=measure(0,-12), high=measure(100,-12), pad=measure(100,-18);
    double change = ratio(high,rate)-ratio(low,rate);
    double drift = ratio(pad,rate)-ratio(high,rate);
    double attenuation = 10*std::log10(harmonic(pad,rate,100)/harmonic(high,rate,100));
    std::printf("rate=%d tube H3/H1 low=%.3f high=%.3f delta=%.3f trim_drift=%.6f trim_change=%.6f dB\n",
        rate,ratio(low,rate),ratio(high,rate),change,drift,attenuation);
    CHECK(change>=3 && std::abs(drift)<=.1 && std::abs(attenuation+6)<.01);
}

Audio solo(int rate, int resonance, int drive, bool bypass = false, bool drumsOnly = false) {
    Session a = examples();
    auto& p = a.patterns[0];
    for (int i=1;i<16;++i) p.steps[Bass][i]=0;
    p.gate[0]=64;
    p.motion=Off;
    for (int i=0;i<4;++i) a.mute[i] = int((i==Bass)==drumsOnly);
    Run r(a,rate);
    r.engine.bypassDrive(bypass);
    r.set(Op::Resonance,resonance);
    r.set(Op::Drive,drive);
    r.set(Op::Play);
    r.to(5*rate/4);
    return r.dry;
}
double band(const Audio& x,int rate) {
    double power=0;
    for (int h=9; h<=11; ++h) power+=harmonic(x,rate,110*h);
    return 10*std::log10(power/harmonic(x,rate,110));
}
double driveChange(Audio a, Audio b, int rate) {
    auto energy = [&](const Audio& x) {
        double e=0;
        for (int i=rate/4; i<rate*5/4; ++i) e+=double(x[i])*x[i];
        return e;
    };
    double factor = std::sqrt(energy(a)/energy(b));
    for (float& x : b) x=float(x*factor);
    double result=0;
    for (int h=2; h<=12; ++h) {
        double before=10*std::log10(harmonic(a,rate,h*110)/harmonic(a,rate,110));
        double after=10*std::log10(harmonic(b,rate,h*110)/harmonic(b,rate,110));
        if (std::min(before,after)>-50) result=std::max(result,std::abs(after-before));
    }
    return result;
}
void bass(int rate) {
    const auto flat=solo(rate,0,0), res=solo(rate,96,0);
    const auto clean=solo(rate,32,0), driven=solo(rate,32,96);
    double boost=band(res,rate)-band(flat,rate);
    double delta=driveChange(clean,driven,rate);
    double bypass=distance(clean,solo(rate,32,0,true));
    double drumRes=distance(solo(rate,0,0,false,true),solo(rate,96,0,false,true));
    double drumDrive=distance(solo(rate,32,0,false,true),solo(rate,32,96,false,true));
    std::printf("rate=%d bass band_delta=%.3f dB drive_change=%.3f dB bypass_error=%.9g drum_res_error=%.9g drum_drive_error=%.9g\n",
        rate,boost,delta,bypass,drumRes,drumDrive);
    CHECK(peak(flat)>.01 && boost>=3 && delta>=1 && bypass<=1e-6 && drumRes<=1e-6 && drumDrive<=1e-6);

    const double unpluggedRes=band(solo(rate,0,0),rate)-band(flat,rate);
    const double unpluggedDrive=driveChange(clean,solo(rate,32,96,true),rate);
    std::printf("NEGATIVE disconnected resonance %.3f dB expected FAIL <3, drive %.3f dB expected FAIL <1\n",
                unpluggedRes,unpluggedDrive);
    CHECK(unpluggedRes<3 && unpluggedDrive<1);
}

void kickBodyTests(int rate) {
    Session a{};
    a.patterns[0].steps[Kick][0]=1;
    Run legacy(a,rate), body(a,rate), live(a,rate);
    CHECK(!body.send(Op::KickBody,1,Snare) && !body.send(Op::KickBody,-1));
    CHECK(!body.send(Op::KickBody,128));
    body.set(Op::KickBody,96);
    CHECK(body.snap().session.patterns[0].kickBody==96 && body.snap().session.patterns[1].kickBody==0);
    const int first=rate*3/100, end=rate/5, ramp=rate/500;
    for (Run* r : {&legacy,&body,&live}) {
        r->set(Op::Play);
        r->to(first);
    }
    live.set(Op::KickBody,96);
    for (Run* r : {&legacy,&body,&live}) r->to(end);
    double before=0, after=0, maxError=0;
    constexpr double pi=3.14159265358979323846;
    for (int j=0; j<end; ++j) {
        const double t=j*(1./rate);
        const double cycles=51*t+(137*.016)*(1-std::exp(-t/.016));
        const double expected=(.82*std::sin(2*pi*cycles)*std::exp(-t/.104)
            + .18*std::sin(2*pi*1811*t)*std::exp(-t/.0013))*(80./127.);
        maxError=std::max(maxError,std::abs(legacy.dry[j]-expected));
        const double weight=std::clamp(double(j-first+1)/ramp,0.,1.);
        CHECK(std::abs(live.dry[j]-(legacy.dry[j]*(1-weight)+body.dry[j]*weight))<1e-6);
        if (j>=first) {
            before+=double(legacy.left[j])*legacy.left[j];
            after+=double(body.left[j])*body.left[j];
        }
    }
    const double boost=10*std::log10(after/before);
    CHECK(maxError<1e-6 && boost>1.5 && boost<3.5);
    Session other=response();
    other.slot=1;
    other.mute[Kick]=1;
    Run off(other,rate), on(other,rate);
    off.set(Op::KickBody,0);
    on.set(Op::KickBody,127);
    for (Run* r : {&off,&on}) {
        r->set(Op::Play);
        r->to(rate);
    }
    CHECK(off.dry==on.dry && off.left==on.left && peak(on.dry)>.02);
    std::printf("rate=%d kick Body 96 30-200ms change=%.3f dB v1_error=%.9g other_error=%.9g\n",
                rate,boost,maxError,distance(off.dry,on.dry));
}

void levels(int rate) {
    for (int i=0; i<Accent; ++i) {
        Session a{};
        a.patterns[0].steps[i][0]=1;
        a.patterns[0].cutoff=127;
        a.tube=0;
        Run r(a,rate);
        r.set(Op::Play);
        r.to(rate/20);
        std::printf("rate=%d part=%d peak_50ms=%.3f dBFS\n",rate,i,20*std::log10(peak(r.left)));
        CHECK(peak(r.left)>.01);
    }
    for (int i=0; i<2; ++i) {
        Run r(examples(),rate);
        r.set(Op::Slot,i);
        r.set(Op::Play);
        r.to(rate*32/10);
        std::printf("rate=%d example=%c peak=%.3f dBFS\n",rate,'A'+i,20*std::log10(peak(r.left)));
        CHECK(peak(r.left)<std::pow(10.,-3./20.) && peak(r.left)>.02);
    }
    Session a{};
    a.tempo=3000;
    a.tube=100;
    a.trim=0;
    auto& p=a.patterns[0];
    for (auto& row : p.steps) std::fill(row,row+16,1);
    for (auto& g : p.gate) g=64;
    for (auto& g : p.gate2) g=64;
    for (auto& l : p.level) l=127;
    for (int id : {Kick,Open,Closed,Snare}) p.roll[id]=p.accent[id]=1;
    p.rollType=4;
    p.strength=p.resonance=p.cutoff=p.drive=127;
    p.kickBody=p.resonance2=p.cutoff2=p.drive2=127;
    Run r(a,rate,4096);
    r.set(Op::Play);
    for (int i=0;i<480;++i) {
        r.set(Op::Cutoff,(i%2)*127);
        r.set(Op::Drive,(i%3)==0 ? 127 : 0);
        r.set(Op::Cutoff,(i%2)==0 ? 127 : 0,Answer);
        r.set(Op::Drive,(i%3)==0 ? 0 : 127,Answer);
        r.to(r.pos+257);
    }
    std::printf("rate=%d stress peak=%.6g dry_peak=%.6g\n",rate,peak(r.left),peak(r.dry));
    CHECK(peak(r.left)<1 && peak(r.right)<1 && peak(r.dry)<10);
}

void errors() {
    Run b(Session{});
    b.set(Op::Play);
    b.to(12000);
    CHECK(peak(b.left)==0 && peak(b.right)==0);
    CHECK(!b.send(Op::Level,21,Accent) && !b.send(Op::Preview,0,Bass));
    CHECK(!b.send(Op::Toggle,0,-1) && !b.send(Op::Toggle,0,Bass,16));
    CHECK(!b.send(Op::Note,73) && !b.send(Op::Gate,0) && !b.send(Op::Mute,2));
    CHECK(!b.engine.prepare(96000) && b.snap().playing);
    Session a=examples();
    a.patterns[1].lane.phase=std::numeric_limits<double>::quiet_NaN();
    CHECK(!b.engine.load(a) && b.snap().playing);
    b.set(Op::Toggle,0,Bass,2);
    b.set(Op::Note,32,Bass,2);
    b.set(Op::Gate,19,Bass,2);
    b.set(Op::Toggle,0,Bass,2);
    auto p=b.snap().session.patterns[0];
    CHECK(p.note[2]==32 && p.gate[2]==19 && !p.steps[Bass][2]);
    float l[3]={std::numeric_limits<float>::infinity(),1,1}, r[3]={1,1,1};
    b.engine.injectTube(l,r,3);
    CHECK(b.snap().fault && !b.snap().playing && !b.send(Op::Play));
    CHECK(l[0]==0 && r[0]==0 && l[2]==0 && r[2]==0);
    CHECK(b.engine.prepare(44100) && !b.snap().fault && !b.snap().playing);
}
} // namespace

int main() {
    clockAndTransport();
    motion();
    drums();
    errors();
    for (int rate : {44100,48000}) {
        snareTests(rate);
        answerTests(rate);
        responseTests(rate);
        kickBodyTests(rate);
        blockInvariance(rate,examples());
        blockInvariance(rate,response());
        Session layered=examples();
        layered.patterns[1].steps[Snare][0]=layered.patterns[1].roll[Snare]=1;
        blockInvariance(rate,layered);
        levels(rate);
        tube(rate);
        bass(rate);
        longClock(rate);
    }
    std::printf("core contract: %d failures\n",failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
