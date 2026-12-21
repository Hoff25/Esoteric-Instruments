// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace emx;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { ++failures; std::printf("FAIL line %d: %s\n",__LINE__,#test); } } while (false)
using Tick = std::int64_t;

struct Run {
    Engine engine;
    std::vector<Event> log = std::vector<Event>(2048);
    Trace trace{log.data(),log.size()};
    int pos = 0;
    explicit Run(Session data = {}, int rate = 48000) {
        CHECK(engine.prepare(rate));
        CHECK(engine.load(data));
        engine.trace(&trace);
    }
    void set(Op op, int part = 0, int value = 0, int index = 0) {
        CHECK(engine.apply({op,part,index,value}));
    }
    Snapshot snap() const { return engine.snapshot(); }
    void to(int end, int block = 0) {
        CHECK(end>=pos);
        float l[512],r[512];
        constexpr int split[] = {1,511,61,3,121};
        for (int k=0; pos<end; ++k) {
            const int n = std::min(end-pos,block ? block : split[k%5]);
            engine.process(l,r,n);
            pos += n;
        }
        CHECK(!trace.overflow && !snap().fault);
    }
    std::vector<Tick> times(Kind kind, int part) const {
        std::vector<Tick> result;
        for (std::size_t i=0; i<trace.used; ++i)
            if (log[i].kind == kind && log[i].part == part) result.push_back(log[i].sample);
        return result;
    }
    bool at(int sample, Kind kind, int part = -1, int value = -1) const {
        for (std::size_t i=0; i<trace.used; ++i) {
            const Event& e = log[i];
            if (e.sample == sample && e.kind == kind && e.part == part &&
                (value<0 || e.value == value)) return true;
        }
        return false;
    }
    Command edit(Op op, int part, int value) const {
        const auto s = snap();
        Command c{op,part,op==Op::Reply ? s.nextReply : s.bar,value};
        c.revision = s.revision;
        c.run = s.run;
        c.row = s.session.patterns[s.session.slot].row(part);
        return c;
    }
};

void localTimes(int rate) {
    const int step=rate/10, bar=step*16;
    Session a{};
    auto& p=a.patterns[0];
    p.length[Closed]=15;
    p.steps[Closed][2]=1;
    p.length[Snare]=7;
    p.division[Snare]=1;
    p.steps[Snare][0]=1;
    p.steps[Kick][0]=1;
    p.steps[Open][4]=1;
    p.division[Open]=2;
    p.accent[Closed]=p.steps[Accent][1]=1;
    p.strength=127;
    Run r(a,rate);
    r.set(Op::Play);
    r.to(4*bar);
    CHECK(r.times(Kind::Hit,Closed)==std::vector<Tick>({2*step,17*step,32*step,47*step,62*step}));
    CHECK(r.times(Kind::Hit,Snare)==std::vector<Tick>({0,14*step,28*step,42*step,56*step}));
    CHECK(r.times(Kind::Hit,Kick)==std::vector<Tick>({0,bar,2*bar,3*bar}));
    CHECK(!r.at(2*step,Kind::Hit,Open) && r.at(10*step,Kind::Hit,Open));
    for (std::size_t i=0; i<r.trace.used; ++i) {
        const auto& e=r.log[i];
        if (e.kind==Kind::Hit && e.part==Closed) {
            CHECK(e.step==(e.sample/step)%16);
            CHECK(std::abs(e.gain-(e.step==1 ? 1.27 : .30))<1e-10);
        }
    }

    // Independent integer oracle. No per-step rounding, including triplets
    // and gates whose deadlines fall between samples.
    constexpr int perBar[] = {16,8,32,12,24};
    constexpr int bpm10 = 1373, bars = 3;
    const Tick full = Tick(rate)*2400;
    for (int div=0; div<5; ++div) {
        Session grid{};
        grid.tempo=bpm10;
        auto& row=grid.patterns[0];
        row.division[Kick]=row.division[Bass]=div;
        row.length[Kick]=row.length[Bass]=1;
        row.steps[Kick][0]=row.steps[Bass][0]=row.roll[Kick]=1;
        row.gate[0]=1;
        const int n=bars*perBar[div];
        const Tick den=perBar[div]*bpm10;
        Run x(grid,rate);
        x.set(Op::Play);
        x.to(int((full*bars+bpm10-1)/bpm10),div==4 ? 1 : 0);
        const auto hits=x.times(Kind::Hit,Kick), gates=x.times(Kind::Release,Bass);
        CHECK(hits.size()==std::size_t(3*n) && gates.size()==std::size_t(n));
        for (std::size_t i=0; i<hits.size(); ++i)
            CHECK(hits[i]==(Tick(i)*full+3*den-1)/(3*den));
        for (std::size_t i=0; i<gates.size(); ++i)
            CHECK(gates[i]==((4*Tick(i)+1)*full+4*den-1)/(4*den));
    }
    std::printf("%d Hz: 15 sixteenths, 7 eighths, master accents, five divisions and quarter gates\n",rate);
}

void transitions(int rate) {
    const int step=rate/10, bar=step*16;
    Session a{};
    auto& p=a.patterns[0];
    p.length[Kick]=p.length[Bass]=p.length[Snare]=15;
    p.steps[Kick][0]=p.steps[Bass][0]=p.steps[Snare][0]=1;
    p.gate[0]=20;
    a.mute[Snare]=1;
    for (int offset : {-1,0,1}) {
        const int due=offset>0 ? 2*bar : bar;
        Run change(a,rate);
        change.set(Op::Play);
        change.to(bar+offset);
        change.set(Op::Length,Kick,7);
        change.set(Op::Division,Kick,1);
        change.set(Op::Source,Closed,1);
        change.to(due);
        CHECK(change.snap().activeLength[Kick]==15 && change.snap().activeDivision[Kick]==0);
        CHECK(change.snap().activeSource[Closed]==0);
        change.to(due+1);
        const auto s=change.snap();
        CHECK(s.activeLength[Kick]==7 && s.activeDivision[Kick]==1 && s.activeSource[Closed]==1);
        CHECK(s.local[Kick]==0 && s.local[Bass]==due/bar && s.local[Snare]==due/bar);
        CHECK(change.at(due,Kind::Hit,Kick) && change.times(Kind::Hit,Snare).empty());
        change.to(due+step+1);
        CHECK(change.snap().local[Kick]==0);
        Run land(a,rate);
        land.set(Op::Play);
        land.to(bar+offset);
        land.set(Op::Land);
        land.to(due);
        CHECK(land.snap().land);
        land.to(due+1);
        CHECK(!land.snap().land && land.snap().local[Snare]==0);
        CHECK(land.at(due,Kind::Hit,Kick) && land.at(due,Kind::Attack,Bass));
        CHECK(!land.at(due,Kind::Legato,Bass));
    }
    Run r(a,rate);
    r.set(Op::Play);
    r.to(1);
    r.set(Op::Land);
    r.set(Op::Land);
    r.to(bar+1);
    CHECK(r.snap().local[Kick]==1 && !r.at(bar,Kind::Hit,Kick));
    r.set(Op::Land);
    r.set(Op::Slot,0,1);
    r.to(2*bar+1);
    CHECK(r.at(2*bar,Kind::Switch) && !r.at(2*bar,Kind::Hit,Kick));
    CHECK(!r.snap().land && r.snap().activeLength[Kick]==16);
    r.set(Op::Land);
    r.set(Op::Reset);
    CHECK(r.snap().bar==-1 && !r.snap().land && r.snap().playing);
    r.to(2*bar+2);
    CHECK(r.snap().bar==0 && r.snap().local[Kick]==0);
    std::printf("%d Hz: length, speed, source and Land at bar %d +/-1 sample, A/B priority\n",rate,bar);
}

void edits() {
    Run x;
    x.set(Op::Length,Bass,64);
    x.set(Op::Note,Bass,57,63);
    x.set(Op::Toggle,Bass,0,63);
    x.set(Op::Length,Bass,7);
    CHECK(!x.engine.apply({Op::Toggle,Bass,63}));
    x.set(Op::Length,Bass,64);
    CHECK(x.snap().session.patterns[0].steps[Bass][63]==1 && x.snap().session.patterns[0].note[63]==57);
    x.set(Op::Length,Bass,3);
    x.set(Op::Pin,Bass,1,1);
    CHECK(!x.engine.apply({Op::Note,Bass,1,45}) && !x.engine.apply({Op::Toggle,Bass,1}));
    x.set(Op::Play);
    x.to(1);
    Command c=x.edit(Op::Audition,Bass,1);
    c.row.hit[0]=1;
    c.row.note[0]=58;
    c.row.method=2;
    c.row.seed=817;
    CHECK(!x.engine.apply(c));
    c.value=0;
    CHECK(!x.engine.apply(c));
    c.value=1;
    x.set(Op::Gen,0,1);
    Command bad=c;
    bad.row.gate[1]=7;
    CHECK(!x.engine.apply(bad));
    bad=c;
    bad.row.hit[63]=0;
    CHECK(!x.engine.apply(bad));
    CHECK(x.engine.apply(c));
    x.to(14400);
    CHECK(!x.snap().auditionPlaying && x.snap().audition==Bass);
    x.to(14401);
    CHECK(x.snap().auditionPlaying && x.at(14400,Kind::Attack,Bass,58));
    CHECK(!x.snap().session.patterns[0].steps[Bass][0]);
    x.to(28801);
    CHECK(x.snap().audition==-1 && !x.at(28800,Kind::Attack,Bass));
    c.op=Op::Keep;
    CHECK(x.engine.apply(c));
    x.set(Op::Gen,0,0);
    CHECK(!x.engine.apply(c));
    CHECK(x.snap().session.patterns[0].seed[Bass]==817 && x.snap().undo);
    x.to(43201);
    CHECK(x.at(43200,Kind::Attack,Bass,58));
    x.set(Op::Undo);
    CHECK(!x.snap().undo && !x.snap().session.patterns[0].steps[Bass][0]);
    CHECK(x.snap().session.patterns[0].note[0]==45 && x.snap().session.patterns[0].seed[Bass]==0);
    CHECK(!x.engine.apply({Op::Undo}));
    c=x.edit(Op::Keep,Kick,0);
    c.row.method=1;
    c.row.hit[3]=1;
    CHECK(x.engine.apply(c));
    x.set(Op::Toggle,Answer,0,4);
    CHECK(!x.snap().undo && !x.engine.apply(c));
    CHECK(x.snap().session.patterns[0].steps[Kick][3]==1);

    Run rolls;
    rolls.set(Op::Roll,Snare,1);
    rolls.set(Op::Gen,0,1);
    c=rolls.edit(Op::Audition,Snare,1);
    c.row.hit[0]=1;
    CHECK(rolls.engine.apply(c));
    rolls.set(Op::Play);
    rolls.to(1);
    rolls.set(Op::Gen,0,0);
    rolls.to(4800);
    CHECK(rolls.times(Kind::Hit,Snare)==std::vector<Tick>({0}));
    std::printf("Hidden steps, pinning, one-cycle audition, checked Keep, Undo, Manual and roll cancellation\n");
}

Command reply(Run& r) {
    auto c=r.edit(Op::Reply,Answer,1);
    c.row.hit[0]=1;
    c.row.note[0]=65;
    c.row.method=4;
    return c;
}

void liveTests() {
    constexpr int bar=76800, step=4800;
    Session a{};
    auto& p=a.patterns[0];
    p.steps[Bass][1]=p.steps[Bass][5]=p.steps[Answer][7]=p.pin[Answer][2]=1;
    Run x(a);
    CHECK(!x.engine.apply({Op::Live,Answer}));
    x.set(Op::Play);
    CHECK(!x.engine.apply({Op::Live,Answer}));
    x.set(Op::Gen,0,1);
    CHECK(!x.engine.apply({Op::Live,Bass}));
    x.to(9);
    x.set(Op::Live,Answer);
    CHECK(x.snap().listenBar==1 && x.snap().nextReply==-1);
    x.to(bar+1);
    CHECK(x.snap().nextReply==2 && !x.snap().ready && x.snap().replyNumber==0);
    Command c=reply(x);
    for (int j=0; j<8; ++j) {
        auto wrong=c;
        switch (j) {
        case 0: ++wrong.revision; break;
        case 1: ++wrong.run; break;
        case 2: ++wrong.index; break;
        case 3: wrong.part=Bass; break;
        case 4: wrong.row.hit[2]=1; break;
        case 5: wrong.row.note[7]=62; break;
        case 6: wrong.row.hit[7]=0; break;
        case 7: wrong.row.hit[4]=wrong.row.hit[8]=wrong.row.hit[9]=1; break;
        }
        CHECK(!x.engine.apply(wrong));
    }
    CHECK(!x.engine.apply({Op::Freeze,0,0,1}));
    x.to(2*bar);
    CHECK(x.engine.apply(c) && x.snap().ready && !x.engine.apply(c));
    x.to(2*bar+1);
    CHECK(x.snap().replyNumber==1 && x.snap().nextReply==3 && x.snap().reply.note[0]==65);
    CHECK(x.at(2*bar,Kind::Attack,Answer,65) && !x.snap().session.patterns[0].steps[Answer][0]);
    Command late=reply(x);
    x.to(3*bar+1);
    CHECK(x.snap().skipped && x.snap().replyNumber==2 && !x.engine.apply(late));
    CHECK(!x.at(3*bar,Kind::Attack,Answer) && !x.engine.apply(x.edit(Op::Keep,Answer,2)));
    CHECK(x.engine.apply(reply(x)));
    x.to(4*bar+1);
    CHECK(!x.snap().skipped && x.snap().replyNumber==3 && x.at(4*bar,Kind::Attack,Answer,65));
    CHECK(x.at(3*bar+7*step,Kind::Attack,Answer,60));
    x.set(Op::Freeze,0,1);
    CHECK(x.snap().frozen && x.snap().nextReply==-1);
    x.to(5*bar+1);
    CHECK(x.snap().replyNumber==4 && x.at(5*bar,Kind::Attack,Answer,65));
    x.to(6*bar+1);
    CHECK(!x.snap().live && !x.at(6*bar,Kind::Attack,Answer));
    CHECK(!x.snap().session.patterns[0].steps[Answer][0]);

    Run y(a);
    y.set(Op::Gen,0,1);
    y.set(Op::Play);
    y.set(Op::Live,Answer);
    y.to(1);
    auto stale=reply(y);
    CHECK(y.engine.apply(stale));
    y.set(Op::Cancel);
    CHECK(!y.engine.apply(stale) && !y.snap().live);
    y.set(Op::Live,Answer);
    y.to(bar+1);
    stale.index=y.snap().nextReply;
    CHECK(!y.engine.apply(stale));
    CHECK(y.engine.apply(reply(y)));
    y.to(2*bar+1);
    auto keep=y.edit(Op::Keep,Answer,2);
    ++keep.index;
    CHECK(!y.engine.apply(keep));
    --keep.index;
    CHECK(y.engine.apply(keep));
    CHECK(y.snap().undo && !y.snap().live && y.snap().session.patterns[0].note2[0]==65);
    y.set(Op::Undo);
    CHECK(!y.snap().session.patterns[0].steps[Answer][0] && y.snap().session.patterns[0].steps[Answer][7]);

    Run stall(a);
    stall.set(Op::Gen,0,1);
    stall.set(Op::Play);
    stall.set(Op::Live,Answer);
    stall.to(4*bar+1,512);
    CHECK(stall.snap().live && stall.snap().replyNumber==4 && stall.snap().skipped);
    stall.to(5*bar+1);
    CHECK(!stall.snap().live && stall.times(Kind::Attack,Answer).size()==5);
    for (Op action : {Op::Toggle,Op::Slot,Op::Gen,Op::Reset,Op::Stop,Op::Land}) {
        Run r(a);
        r.set(Op::Gen,0,1);
        r.set(Op::Play);
        r.set(Op::Live,Answer);
        r.to(1);
        auto old=reply(r);
        CHECK(r.engine.apply(old));
        r.set(action,Bass,action==Op::Slot ? 1 : 0);
        if (action==Op::Land) r.to(bar+1);
        CHECK(!r.snap().live && !r.snap().ready && !r.engine.apply(old));
    }
    Run device(a);
    device.set(Op::Gen,0,1);
    device.set(Op::Play);
    device.set(Op::Live,Answer);
    device.to(1);
    auto lost=reply(device);
    CHECK(device.engine.apply(lost) && device.engine.prepare(44100));
    CHECK(!device.snap().playing && !device.snap().gen && !device.snap().live && !device.engine.apply(lost));
    device.set(Op::Length,Bass,15);
    device.set(Op::Gen,0,1);
    device.set(Op::Play);
    CHECK(!device.engine.apply({Op::Live,Answer}));
    std::printf("Four scheduled live bars, skip, freeze, stale run, cancel, commit, undo, A/B, restart and device loss\n");
}

void coincidence(int rate) {
    Session a{};
    auto& p=a.patterns[0];
    p.length[Closed]=15;
    p.steps[Closed][2]=1;
    for(int i=0;i<16;i+=4)p.steps[Kick][i]=1;
    Run r(a,rate);
    r.set(Op::Play);r.to(1);
    CHECK(!r.engine.apply({Op::Meet,Closed,2,1}));
    CHECK(!r.engine.apply({Op::Meet,Closed,4,8}));
    r.set(Op::Meet,Closed,8,2);
    CHECK(r.snap().meetPart==Closed && std::abs(r.snap().meetBeats-8)<.001);
    const int at=rate*32/10;
    r.to(at);
    CHECK(r.times(Kind::Meet,Closed).empty());
    r.to(at+1);
    CHECK(r.at(at,Kind::Meet,Closed,2)&&r.at(at,Kind::Hit,Kick)&&r.at(at,Kind::Hit,Closed));
    CHECK(r.snap().meetPart==-1);
    r.set(Op::Meet,Closed,8,2);
    r.set(Op::Meet);
    r.to(4*at);
    CHECK(r.times(Kind::Meet,Closed).size()==1);
    r.set(Op::Meet,Closed,8,2);
    r.set(Op::Land);
    CHECK(r.snap().meetPart<0);
    std::printf("Meet: %d Hz, 15/16, wait bound, same sample, once, cancel and Land\n",rate);
}
void manualParity(int rate) {
    const auto a=response();
    Run clean(a,rate), tried(a,rate);
    tried.set(Op::Gen,0,1);
    auto c=tried.edit(Op::Audition,Answer,1);
    c.row.hit[0]=1;
    CHECK(tried.engine.apply(c));
    tried.set(Op::Gen,0,0);
    clean.set(Op::Play);
    tried.set(Op::Play);
    std::vector<float> l(rate*2),r(l.size()),dry(l.size()),u(l.size()),v(l.size()),w(l.size());
    clean.engine.process(l.data(),r.data(),int(l.size()),dry.data());
    for (int i=0; i<int(u.size()); i+=173)
        tried.engine.process(u.data()+i,v.data()+i,std::min(173,int(u.size())-i),w.data()+i);
    CHECK(l==u && r==v && dry==w && clean.trace.used==tried.trace.used);
    std::printf("%d Hz: Manual dry and stereo equality after leaving GEN, 173-frame splits\n",rate);
}
} // namespace

int main() {
    for (int rate : {44100,48000}) {
        localTimes(rate);
        transitions(rate);
        manualParity(rate);
        coincidence(rate);
    }
    edits();
    liveTests();
    std::printf("clock and GEN contract: %d failures\n",failures);
    return failures ? 1 : 0;
}
