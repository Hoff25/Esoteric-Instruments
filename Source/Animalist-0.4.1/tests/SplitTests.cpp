// SPDX-License-Identifier: AGPL-3.0-only
#include "Forest.h"
#include "Dialogue.h"
#include <iostream>
#include <cmath>
#include <algorithm>
#include <memory>
#include <vector>
#include <cstring>

using namespace emx;
namespace {
int errors=0;
void check(bool pass,const char* label){
    std::cout<<(pass?"PASS ":"FAIL ")<<label<<"\n";
    if(!pass)++errors;
}
Session init(int role){
    auto s=forest();s.instrument=role;return s;
}
using Audio=std::vector<float>;
Audio run(Engine& e,int frames,int block=239){
    Audio buffer(frames*2);
    for(int i=0;i<frames;i+=block){
        int n=std::min(block,frames-i);
        e.process(buffer.data()+i,buffer.data()+i+frames,n);
    }
    return buffer;
}
Audio play(Session s,int rate,int frames,int block=239){
    Engine e;
    if(!e.prepare(rate)||!e.load(s)||!e.apply({Op::Play})){++errors;return {};}
    return run(e,frames,block);
}
double peak(const Audio& a){
    double p=0;for(auto v:a){if(!std::isfinite(v))return 2.;p=std::max(p,double(std::abs(v)));}return p;
}
void exercise(int sr){
    std::cout<<"Sample rate "<<sr<<"\n";
    Engine engine;
    auto a=init(Animalist),t=init(Tribalist);
    check(engine.prepare(sr)&&engine.load(a)&&engine.snapshot().gen&&engine.snapshot().weave&&!engine.snapshot().playing,"ready on launch, silent transport");
    check(!engine.apply({Op::Gen,0,0,0})&&!engine.apply({Op::Weave,0,0,0}),"mode switches cannot disable dialogue");
    engine.apply({Op::Play});
    auto start=run(engine,sr);
    check(peak(start)>.005 && peak(start)<1 && engine.snapshot().onsets>0,"generated sound on first play");
    engine.apply({Op::Reset});check(start==run(engine,sr,501),"reset is seeded and block invariant");
    engine.apply({Op::Slot,0,0,1});run(engine,sr);
    check(engine.snapshot().session.slot==1&&engine.snapshot().weave&&engine.snapshot().onsets>0,"generated B after queued switch");
    engine.stop();check(engine.snapshot().gen&&engine.snapshot().weave&&peak(run(engine,4096))==0.,"stop clears voices, generation stays ready");
    auto empty=init(Animalist);
    for(auto& mask:empty.patterns[0].devices.hits)mask=0;
    engine.load(empty);engine.apply({Op::Play});
    check(peak(run(engine,2*sr))==0.,"empty accent rows rest");
    engine.apply({Op::Call,1});
    check(peak(run(engine,sr/2))>.001,"direct audition while generator is resting");
    engine.stop();
    auto noDrums=a;for(auto& x:noDrums.mute)x=1;
    check(play(noDrums,sr,sr*2)==play(a,sr,sr*2),"Animalist never routes drum or synth signals");
    auto noVoices=t;for(auto& x:noVoices.streamMute)x=1;
    check(play(noVoices,sr,sr*2)==play(t,sr,sr*2),"Tribalist never routes granular voices");
    check(engine.load(t)&&engine.snapshot().gen&&!engine.snapshot().weave&&!engine.apply({Op::Call,0})&&!engine.apply({Op::Gen}),"independent rhythm transport");
    auto flat=t;flat.patterns[0].devices.field[Activity]=0;
    t.patterns[0].devices.field[Activity]=127;
    check(play(t,sr,sr*7)!=play(flat,sr,sr*7),"generated percussion is audible");
    for(int j:{Closed,Snare})for(int i=0;i<16;++i)t.patterns[0].pin[j][i]=1;
    check(play(t,sr,sr*7)==play(flat,sr,sr*7),"pinned percussion does not drift");
    engine.load(a);engine.apply({Op::Play});
    engine.apply({Op::MasterEdit,0,Speed,200});run(engine,sr);
    check(engine.snapshot().bar==1&&engine.snapshot().step==3,"double speed, stable pulse count");
    engine.apply({Op::MasterEdit,0,Speed,50});run(engine,sr);
    check(engine.snapshot().bar==1&&engine.snapshot().step==8,"live half speed preserves phase");
    bool controls=true;
    for(int i=0;i<MasterCount;i++){
        controls&=!engine.apply({Op::MasterEdit,0,i,maxMaster[i]+1});
        controls&=!engine.apply({Op::MasterEdit,0,i,minMaster[i]-1});
        controls&=engine.apply({Op::MasterEdit,0,i,maxMaster[i]});
        controls&=engine.apply({Op::MasterEdit,0,i,minMaster[i]});
    }
    check(controls&&!engine.apply({Op::MasterEdit,0,-1,0}),"all master bounds");
    auto dry=a;dry.master.value[EchoMix]=0;dry.master.value[CrushMix]=0;
    const auto base=play(dry,sr,sr);
    for(int i:{AttackMs,DecayMs,Sustain,ReleaseMs,Equaliser,CrushMix,EchoMix}){
        auto wet=dry;wet.master.value[i]=i==Sustain?15:maxMaster[i];
        std::cout<<"Parameter "<<i<<" ";
        check(play(wet,sr,sr)!=base,"changes audible output");
    }
    auto crush=dry;crush.master.value[HoldSamples]=38;crush.master.value[BitDepth]=4;
    check(play(crush,sr,sr)==base,"crusher mix zero bypasses quantization and sample hold");
    auto slow=a;slow.master.value[Speed]=25;slow.master.value[Layers]=1;
    auto fast=a;fast.master.value[Speed]=400;fast.master.value[Layers]=4;
    check(peak(play(slow,sr,2*sr))>0&&peak(play(fast,sr,2*sr))>0,"extreme rates produce sound");
    for(int n=1;n<=4;++n){
        Dialogue d;int cursor[]{0,0,0,0},calls=0,answers=0,high=0,mask=0;bool bound=true;
        double gain[4];auto input=a.patterns[0].devices;
        input.field[Activity]=118;Master m;m.value[Layers]=n;
        for(int i=0;i<1024;++i){
            for(int j=0;j<4;++j)cursor[j]=i%input.cycle[j];
            d.tick(input,m,cursor,i%16,gain,[&](int j,int,double,int,int,int){mask|=1<<j;});
            int live=0;for(auto g:gain)live+=g>0;
            high=std::max(live,high);bound&=live<=n;
            if(d.answering())++answers;else ++calls;
        }
        check(bound&&high==n&&calls&&answers&&mask==15,"layer cap and four-way call / reply");
    }
    auto bus=std::make_unique<MasterBus>();Master m;
    auto set=[&](int idx,int value){m.value[idx]=value;};
    set(DelayMs,50);set(EchoMix,100);set(Feedback,0);
    bus->reset(sr,m);
    const int lag=sr/20;
    bool timing=true;
    for(int k=0;k<lag;++k){
        double x=k==0?.25:0.,y=0.;bus->mix(m,x,y);
        if(k!=0&&std::abs(x)>1e-8)timing=false;
    }
    set(Feedback,100);
    double maxErr=0;
    for(int k=0;k<lag*200;++k){
        const double input=k%97==0?.35:0.;
        double x=input,y=0.;bus->mix(m,x,y);
        maxErr=std::max(maxErr,std::abs(x-input-(k%lag==0?.25:0.)));
    }
    check(timing&&bus->frozen()&&maxErr<1e-6,"exact delay, 200 infinite repeats, no growth or overdub");
    set(Feedback,50);double l=0,r=0;bus->mix(m,l,r);
    check(!bus->frozen()&&std::abs(l-.25)<1e-5,"release transitions into finite echo");
    for(int j=0;j<lag;++j){l=r=0;bus->mix(m,l,r);}
    check(std::abs(r-.125)<1.e-5,"released loop decays into the opposite channel");
    bus->clear();l=r=0;bus->mix(m,l,r);
    check(std::abs(l)+std::abs(r)<1.e-6&&!bus->frozen(),"clear empties held memory");
    engine.load(a);engine.apply({Op::Play});run(engine,sr);
    engine.apply({Op::MasterEdit,0,Feedback,100});run(engine,sr);
    check(engine.snapshot().held,"live infinite latch captures");
    check(!engine.apply({Op::MasterEdit,0,DelayMs,740}),"held loop length locked until release");
    engine.apply({Op::MasterEdit,0,Equaliser,4});
    engine.apply({Op::Slot,0,0,1});
    run(engine,2*sr);
    check(engine.snapshot().session.slot==1 && engine.snapshot().held && engine.snapshot().session.master.value[Equaliser]==4,"global held delay and EQ survive a pattern switch");
    engine.apply({Op::Mute,streamBus,0,1});run(engine,sr/4);
    check(peak(run(engine,sr))<1e-6,"mute all silences even a held delay");
    engine.apply({Op::FlushDelay});check(!engine.snapshot().held&&engine.snapshot().session.master.value[Feedback]<100,"clear releases capture");
    engine.apply({Op::Mute,streamBus,0,0});engine.apply({Op::MasterEdit,0,Feedback,100});run(engine,2*sr);
    engine.stop();check(!engine.snapshot().held&&peak(run(engine,sr))==0.,"stop clears infinite delay");
    bool safe=true;engine.load(a);engine.apply({Op::Play});
    for(int i=0;i<3500;++i){
        int p=i%MasterCount;
        engine.apply({Op::MasterEdit,0,p,(i/13)%2?maxMaster[p]:minMaster[p]});
        auto span=run(engine,411);
        safe&=peak(span)<1.&& !engine.snapshot().fault;
    }
    check(safe,"bounded, finite playback during 3500 extreme live edits");
}
}
int main(){
    exercise(44100);exercise(48000);
    std::cout<<"Failures "<<errors<<"\n";return errors?1:0;
}
