// SPDX-License-Identifier: AGPL-3.0-only
// Ten minutes of sample time, unpaced. Deliberately independent of the host.
#include "Demo.h"
#include "Fill.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

using namespace emx;
static void check(bool ok){if(!ok)throw std::runtime_error("engine contract violated during endurance run");}
static void run(int rate){
    Engine e;
    std::vector<float> sample(2400);
    for(int i=0;i<2400;++i)sample[i]=float(std::sin(i*.1)*std::exp(-.002*i));
    auto pair=after16();
    pair.tempo=1373;
    pair.patterns[1].sound[Snare].source=userBase;
    pair.patterns[1].sound[Snare].insert=1;
    pair.patterns[1].sound[Answer].insert=2;
    check(e.prepare(rate)&&e.load(pair));
    Command bind{Op::Bind,Snare,0,userBase};
    bind.sample={sample.data(),int(sample.size()),48000};
    check(e.apply(bind));check(e.apply({Op::Play}));
    int changes=0, step=0;
    auto send=[&](Command c){check(e.apply(c));++changes;};
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    int frames=0,blocks=0,deadlines=0,switches=0;
    float l[1024],r[1024],peak=0;double worst=0,energy=0,stereo=0;
    const int sizes[]={128,512,256,441,1024,73,960,480,127,241};
    while(frames<rate*600){
        if(frames>=int((std::int64_t(step)*rate*32)/1000)){
            send({Op::Cutoff,Bass,0,30+step%92});
            if(step%12==11)send({Op::CutoffRelease});
            if(step%41==0)send({Op::Mute,Kick,0,(step/41)%2});
            if(step%64==0){send({Op::Slot,0,0,(step/64)%2});++switches;}
            if(step%8==0)send({Op::Resonance,Bass,0,step%120});
            if(step%11==0)send({Op::Tube,0,0,step%98});
            if(step%9==0)send({Op::KickBody,Kick,0,step%128});
            if(step%7==0)send({Op::Cutoff,Answer,0,20+step%104});
            if(step%7==1)send({Op::CutoffRelease,Answer});
            if(step%89==0)send({Op::Length,Closed,0,13+step%4});
            if(step%27==0)send({Op::Room,Snare,0,step%100});
            if(step%43==0)send({Op::Delay,Answer,0,step%100});
            if(step%173==0)send({Op::Land});
            if(step%101==0)send({Op::Division,Closed,0,step%5});
            if(step%107==0)send({Op::DelaySteps,0,0,1+step%8});
            if(step%109==0)send({Op::Amount,Snare,0,step%128});
            if(step%199==0)send({Op::Throw,Bass,0,1});
            ++step;
        }
        const int n=std::min(sizes[blocks%10],rate*600-frames);
        const auto time=Clock::now();
        e.process(l,r,n);
        const double seconds=std::chrono::duration<double>(Clock::now()-time).count();
        worst=std::max(worst,seconds);
        if(seconds*rate>n)++deadlines;
        for(int i=0;i<n;++i){
            check(std::isfinite(l[i])&&std::isfinite(r[i]));
            peak=std::max({peak,std::abs(l[i]),std::abs(r[i])});
            energy+=l[i]*l[i]+r[i]*r[i];stereo+=std::abs(l[i]-r[i]);
        }
        frames+=n;++blocks;
    }
    const double wall=std::chrono::duration<double>(Clock::now()-start).count();
    auto state=e.snapshot();
    check(!state.gen&&state.playing&&!state.fault&&valid(state.session)&&peak>0&&peak<1&&energy>1&&stereo>1);
    e.stop();e.process(l,r,1024);
    for(int i=0;i<1024;++i)check(l[i]==0&&r[i]==0);
    std::printf("PASS %d Hz, 600 seconds unpaced, %d frames, %d blocks, %d edits including %d slot requests, peak %.6f. CPU host elapsed %.3fs. Longest process %.3f ms. Blocks slower than nominal duration %d. Finite, stereo, stopped silence. No device.\n",
         rate,frames,blocks,changes,switches,peak,wall,worst*1000,deadlines);
    std::fflush(stdout);
}
int main(){
    try{run(44100);run(48000);}
    catch(const std::exception& e){std::printf("FAIL %s\n",e.what());return 1;}
}
