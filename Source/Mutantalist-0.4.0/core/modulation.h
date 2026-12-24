#pragma once
#include "engine.h"
#include <cmath>

// Each destination keeps its own phase and random sequence. One phase unit is
// 1/(100*sample rate) cycles. Whole units avoid drift at slow settings.
struct Modulator {
    int phase=0, seed=1, mode=0;
    double from=0,to=0;
    double draw(){
        seed=nextNoise(seed);
        return (2.0*seed/2147483647.0)-1;
    }
    void select(int type){
        if(type==mode)return;
        mode=type;
        phase=0;
        if(type==6 || type==7){
            from=draw();
            to=draw();
        }
    }
    void advance(int frames,int rate,int sampleRate){
        if(!mode)return;
        phase+=frames*rate;
        if(phase>=sampleRate*100){
            phase-=sampleRate*100;
            if(mode==6 || mode==7){from=to;to=draw();}
        }
    }
    double position(int sampleRate) const{
        const double t=double(phase)/(sampleRate*100);
        switch(mode){
        case 1:return std::sin(t*6.283185307179586);
        case 2:return t<0.25 ? 4*t : (t<0.75 ? 2-4*t : 4*t-4);
        case 3:return t<0.5 ? 1 : -1;
        case 4:return 2*t-1;
        case 5:return 1-2*t;
        case 6:return from;
        case 7:return from+(to-from)*(t*t*(3-2*t));
        default:return 0;
        }
    }
    int apply(int base,int range,int depth,int sampleRate)const{
        if(!mode || depth==0)return base;
        // The knob remains the centre. Clip rather than wrap at both stops.
        const double v=base+position(sampleRate)*(range*0.005*depth);
        return v<=0 ? 0 : (v>=range ? range : int(v+0.5));
    }
};

struct Modulation {
    Modulator channel[4]{{0,235339},{0,437531},{0,753733},{0,896081}};
    bool enabled=false;
    void assign(const Patch& p){
        enabled=false;
        for(int i=0;i<4;i++){
            channel[i].select(p.lfo[i].wave);
            if(p.lfo[i].wave)enabled=true;
        }
    }
    void advance(const Patch& p,int frames,int rate){
        for(int i=0;i<4;i++)channel[i].advance(frames,p.lfo[i].rate,rate);
    }
    Patch current(const Patch& base,int rate)const{
        Patch live=base;
        live.specimen=channel[0].apply(base.specimen,base.cuts.count-1,base.lfo[0].depth,rate);
        live.speed=channel[1].apply(base.speed,1500,base.lfo[1].depth,rate);
        live.head=channel[2].apply(base.head,1000,base.lfo[2].depth,rate);
        live.tail=channel[3].apply(base.tail,1000,base.lfo[3].depth,rate);
        return live;
    }
};

inline bool changedPosition(const Patch& a,const Patch& b){
    return a.specimen!=b.specimen || a.speed!=b.speed || a.head!=b.head || a.tail!=b.tail;
}
