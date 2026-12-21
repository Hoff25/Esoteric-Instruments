// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include "Forest.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace emx;
namespace {
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr); std::exit(1); } } while (false)

using Samples = std::vector<float>;
float peak(const Samples& x, int begin=0) {
    float p=0;
    for (auto i=x.begin()+begin; i!=x.end(); ++i) p=std::max(p,std::abs(*i));
    return p;
}

struct Audio {
    Samples left,right,dry;
    Audio(Engine& e,int count,int block=257) : left(count),right(count),dry(count) {
        for (int i=0;i<count;i+=block)
            e.process(left.data()+i,right.data()+i,std::min(block,count-i),dry.data()+i);
        CHECK(!e.snapshot().fault);
        for (int i=0;i<count;++i)
            CHECK(std::isfinite(left[i]) && std::isfinite(right[i]) && std::isfinite(dry[i]));
    }
    bool silent() const { return peak(left)==0 && peak(right)==0 && peak(dry)==0; }
    bool operator==(const Audio& b) const { return left==b.left && right==b.right && dry==b.dry; }
};

void bindPcm(Engine& e,int id,const Samples& pcm,int rate) {
    Command c{Op::Bind,0,0,id};
    c.sample={pcm.data(),int(pcm.size()),rate};
    CHECK(e.apply(c));
}

void commands() {
    const Samples pcm(32,.1f);
    Engine e;
    CHECK(e.load(Session{}));
    bindPcm(e,userBase+userCount-1,pcm,24000);
    const int counts[]={KCount,VCount,VCount,FCount};
    for (int group=0;group<4;++group) {
        CHECK(!e.apply({Op::Device,group,-1,0}));
        CHECK(!e.apply({Op::Device,group,counts[group],0}));
        for (int index=0;index<counts[group];++index) {
            const int hi=group==0 && index==KOn ? 1 :
                (group==1 || group==2) && index==VSource ? userBase+userCount-1 : 127;
            for (int value : {hi,0}) {
                CHECK(e.apply({Op::Device,group,index,value}));
                auto s=e.snapshot().session;
                CHECK(*deviceSlot(s.patterns[0].devices,group,index)==value && valid(s));
            }
            CHECK(!e.apply({Op::Device,group,index,-1}));
            CHECK(!e.apply({Op::Device,group,index,hi+1}));
            Session bad{};
            *deviceSlot(bad.patterns[1].devices,group,index)=hi+1;
            CHECK(!valid(bad) && !e.load(bad));
        }
    }
    const auto revision=e.snapshot().revision;
    for (Command bad : {Command{Op::Device,-1},Command{Op::Device,4},Command{Op::Device,1,VSource,3},
            Command{Op::Device,2,VSource,12},Command{Op::DeviceStep,-1},Command{Op::DeviceStep,1,16},
            Command{Op::DeviceStep,0,-1},Command{Op::DeviceMask,2},Command{Op::DeviceMask,1,0,-1},
            Command{Op::DeviceMask,0,0,65536},Command{Op::Call,2},Command{Op::Call,-1},
            Command{Op::VoicePreset,2},Command{Op::VoicePreset,0,0,5},Command{Op::VoicePreset,1,0,-1}})
        CHECK(!e.apply(bad));
    CHECK(e.snapshot().revision==revision);
    for (int i=0;i<2;++i) {
        CHECK(e.apply({Op::DeviceMask,i,0,65535}));
        CHECK(e.apply({Op::DeviceStep,i,15}));
        CHECK(e.snapshot().session.patterns[0].devices.hits[i]==32767);
        CHECK(e.apply({Op::DeviceStep,i,15}));
        CHECK(e.snapshot().session.patterns[0].devices.hits[i]==65535);
    }
    CHECK(e.apply({Op::Slot,0,0,1}));
    CHECK(e.snapshot().session.patterns[1].devices.hits[1]==0);
}

void kick(int rate) {
    Engine e;
    CHECK(e.prepare(rate));
    Session s{};
    auto& p=s.patterns[0];
    auto& k=p.devices.kick;
    const int beat=rate*4/10, attack=rate*90/1000;
    auto hit=[&] {
        CHECK(e.load(s) && e.apply({Op::Preview,Kick}));
        return Audio(e,beat).dry; // Before Tube's DC blocker, which has its own decay.
    };
    const auto legacy=hit();
    k[KOn]=1;
    k[KTail]=0;
    const auto shortHit=hit();
    CHECK(peak(shortHit)>.01f && shortHit!=legacy);
    k[KTail]=92;
    Samples previous;
    for (int bend : {32,64,96}) {
        k[KBend]=bend;
        const auto x=hit();
        CHECK(std::equal(x.begin(),x.begin()+attack,shortHit.begin()));
        CHECK(peak(x,rate/4)>.01f && peak(x,rate/4)>peak(shortHit,rate/4));
        CHECK(peak(x,beat-rate*8/1000)==0 && x!=previous);
        previous=x;
    }
    k[KOn]=0;
    CHECK(hit()==legacy);
    p.sound[Kick].source=1;
    const auto sample=hit();
    k[KOn]=1;
    CHECK(hit()==sample && peak(sample)>0);
    p.sound[Kick].source=0;
    CHECK(e.load(s) && e.apply({Op::Preview,Kick}) && !Audio(e,rate/8).silent());
    CHECK(e.apply({Op::Mute,Kick,0,1}));
    CHECK(peak(Audio(e,rate/10).dry,rate/100)==0);
}

void voices(int rate) {
    // Two known, immutable mono bindings distinguish reading PCM from a synth fallback.
    Samples wave(12000),zeros(12000);
    for (int i=0;i<int(wave.size());++i) wave[i]=float(.5*std::sin(.037*i+.000003*i*i));
    Engine e;
    CHECK(e.prepare(rate) && e.load(Session{}));
    bindPcm(e,userBase,wave,24000);
    bindPcm(e,userBase+1,zeros,24000);
    for (int id=0;id<2;++id) {
        auto call=[&](int block) {
            e.stop();
            CHECK(e.apply({Op::Call,id}));
            return Audio(e,rate/2,block);
        };
        for (int preset=0;preset<5;++preset) {
            CHECK(e.apply({Op::Device,id+1,VSource,userBase}));
            CHECK(e.apply({Op::VoicePreset,id,0,preset}));
            const int src=e.snapshot().session.patterns[0].devices.voice[id][VSource];
            CHECK(preset==4 ? src==userBase : src>=0 && src<3);
            const auto x=call(53);
            CHECK(!x.silent() && x==call(1024));
        }
        CHECK(e.apply({Op::Device,id+1,VShred,0}));
        const auto straight=call(64);
        CHECK(e.apply({Op::Device,id+1,VShred,127}));
        const auto shredded=call(64);
        CHECK(!shredded.silent() && !(shredded==straight));
        CHECK(e.apply({Op::Device,id+1,VSource,userBase+1}));
        CHECK(peak(Audio(e,rate/4).dry,rate/100)==0);
        CHECK(call(128).silent());
        CHECK(e.apply({Op::Device,id+1,VSource,2}));
        CHECK(e.apply({Op::Device,id+1,VLength,127}));
        CHECK(e.apply({Op::Call,id}));
        CHECK(peak(Audio(e,2*rate).left,rate)>0);
        CHECK(e.apply({Op::Stop}) && Audio(e,rate/2).silent());
    }
    e.clearBank();
    Session missing{};
    missing.patterns[0].devices.voice[0][VSource]=userBase;
    missing.patterns[0].devices.hits[0]=1;
    CHECK(e.load(missing) && e.apply({Op::Play}) && Audio(e,rate/2).silent());
}

void transport(int rate) {
    Engine e;
    const int step=rate/10,bar=16*step;
    CHECK(e.prepare(rate) && e.load(forest()) && e.apply({Op::Play}));
    const Audio first(e,bar*2,113);
    CHECK(!first.silent() && !e.snapshot().gen && !e.snapshot().dialogue);
    CHECK(e.apply({Op::Reset}) && e.snapshot().playing);
    CHECK(first==Audio(e,bar*2,1024));

    Session s{};
    s.patterns[0].devices.hits[1]=1<<15;
    CHECK(e.load(s) && e.apply({Op::Play}));
    CHECK(Audio(e,step*15).silent() && !Audio(e,step).silent());
    CHECK(e.apply({Op::Slot,0,0,1}));
    Audio switchOver(e,step);
    CHECK(e.snapshot().session.slot==1 && peak(switchOver.dry,rate/100)==0);

    s=Session{};
    s.patterns[0].devices.field[Activity]=127;
    const Command start{Op::Dialogue,0,0,1};
    CHECK(e.load(s) && e.apply({Op::Gen,0,0,1}) && !e.apply(start));
    CHECK(e.apply({Op::Gen}) && e.apply({Op::Play}) && !e.apply(start));
    CHECK(Audio(e,bar).silent());
    CHECK(e.apply({Op::Gen,0,0,1}) && e.apply({Op::Live,Answer}) && !e.apply(start));
    CHECK(e.apply({Op::Cancel}));
    auto dialogue=[&](int block) {
        e.stop();
        CHECK(e.apply({Op::Play}) && e.apply({Op::Gen,0,0,1}));
        CHECK(!e.apply({Op::Dialogue,0,0,2}) && e.apply(start));
        CHECK(!e.apply({Op::Live,Answer}));
        const auto before=e.snapshot().revision;
        Audio audio(e,bar*3,block);
        const auto after=e.snapshot();
        CHECK(after.dialogue && after.exchange>1 && after.lastCaller>=0 && after.lastCaller<=1);
        CHECK(after.revision==before && !audio.silent());
        return audio;
    };
    const auto a=dialogue(79);
    CHECK(a==dialogue(512));
    CHECK(e.apply({Op::Gen}) && !e.snapshot().dialogue);
    CHECK(peak(Audio(e,bar).dry,rate/100)==0);
    CHECK(e.apply({Op::Gen,0,0,1}) && e.apply(start));
    CHECK(!Audio(e,bar*2).silent() && e.apply({Op::Reset}));
    CHECK(e.snapshot().playing && !e.snapshot().gen && !e.snapshot().dialogue && Audio(e,bar).silent());
    CHECK(e.apply({Op::Call,0}) && !Audio(e,step).silent());
    CHECK(e.apply({Op::Stop}) && !e.snapshot().playing && Audio(e,bar).silent());
}

void soak(int rate) {
    Engine e;
    CHECK(e.prepare(rate) && e.load(forest()) && e.apply({Op::Play}));
    CHECK(e.apply({Op::Gen,0,0,1}) && e.apply({Op::Dialogue,0,0,1}));
    constexpr int sizes[]={64,127,256,512,73,1024,441};
    int block=0,edits=0;
    float l[1024],r[1024];
    for (int phase=0;phase<2;++phase) {
        const auto start=e.snapshot();
        float maxLevel=0;
        for (int frames=0;frames<300*rate;) {
            if (phase && frames>=edits*(rate/20)) {
                const int knobs[]={VPosition,VGrain,VScatter,VReverse,VContour,VFlutter,VMachine,VShred,VEcho,VSpace};
                const int n=edits++;
                CHECK(e.apply({Op::Device,1+n%2,knobs[(n/2)%10],(n*17)%128}));
                if (n%11==0) CHECK(e.apply({Op::Device,0,KBend,(n*13)%128}));
            }
            const int count=std::min(sizes[block++%7],300*rate-frames);
            e.process(l,r,count);
            for (int i=0;i<count;++i) {
                CHECK(std::isfinite(l[i]) && std::isfinite(r[i]));
                maxLevel=std::max({maxLevel,std::abs(l[i]),std::abs(r[i])});
            }
            frames+=count;
        }
        const auto s=e.snapshot();
        CHECK(s.dialogue && s.exchange>start.exchange+100);
        CHECK(s.playing && !s.fault && valid(s.session) && maxLevel>0 && maxLevel<=1);
        std::printf("PASS %d Hz, 300 s offline, %d voice nudges, peak %.6f\n",rate,edits,maxLevel);
    }
    e.stop();
    CHECK(Audio(e,rate).silent());
}
}

int main(int argc,char** argv) {
    if (argc==2 && std::strcmp(argv[1],"--soak")==0) {
        for (int rate : {44100,48000}) soak(rate);
        return 0;
    }
    if (argc!=1) return 2;
    commands();
    for (int rate : {44100,48000}) {
        kick(rate);
        voices(rate);
        transport(rate);
        std::printf("PASS %d Hz, Rainforest kick, granular calls, WAV, manual and GEN transport\n",rate);
    }
}
