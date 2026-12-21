// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>

namespace emx {
// Platform is the neutral representation used to read legacy material.
// The two applications set a fixed route before putting it on the bridge.
enum Instrument {Platform,Tribalist,Animalist};
enum MasterIndex {Speed,Layers,EchoMix,DelayMs,Feedback,Equaliser,AttackMs,DecayMs,Sustain,ReleaseMs,BitDepth,HoldSamples,CrushMix,MasterCount};
constexpr int minMaster[MasterCount]={25,1,0,20,0,0,0,0,0,0,3,1,0};
constexpr int maxMaster[MasterCount]={400,4,100,1500,100,5,1200,1800,100,3000,16,48,100};
struct Master {
    int value[MasterCount]{100,3,21,375,42,0,6,95,82,160,9,3,0};
    static bool accepts(int key,int v) noexcept {
        return key>=0 && key<MasterCount && v>=minMaster[key] && v<=maxMaster[key];
    }
    bool valid()const noexcept {
        for(int i=0;i<MasterCount;++i)if(!accepts(i,value[i]))return false;
        return true;
    }
};
inline int clockSpeed(int tempo,const Master& fx) noexcept {
    return std::clamp((tempo*fx.value[Speed]+50)/100,200,12000);
}
// The memory is allocated with the engine. Clear is constant-time. In the
// held state the read head wraps over a fixed slice and no samples are written.
class MasterBus {
    static constexpr int capacity=144008;
    float tape[2][capacity]{};
    int rate=48000,write=0,available=0,held=0,unroll=0,loop=0,start=0,remain=0,skip=0;
    int tap=1,next=1,cross=0,fade=240;
    double wet=0,regen=0,colour=0,loAlpha=0,hiAlpha=0;
    double bass[2]{},top[2]{},quant[2]{},g[3]{1,1,1};
    bool primed=false;
    static double clean(double x) noexcept {return std::abs(x)<1.e-25?0.:x;}
    static int wrap(int k) noexcept {return k>=capacity?k-capacity:k<0?k+capacity:k;}
    double read(int ch,int lag) const noexcept {
        return lag<=available?tape[ch][wrap(write-lag)]:0.;
    }
public:
    bool frozen() const noexcept {return held>0;}
    void clear() noexcept {available=held=unroll=loop=write=remain=start=cross=0; primed=false;}
    void reset(int sr,const Master& fx) noexcept {
        clear();rate=sr;fade=sr/100;
        tap=next=std::max(1,sr*fx.value[DelayMs]/1000);
        wet=fx.value[EchoMix]*.01;regen=std::min(.99,fx.value[Feedback]*.01); colour=fx.value[CrushMix]*.01;
        loAlpha=1.-std::exp(-6.283185307*240/sr);
        hiAlpha=1.-std::exp(-6.283185307*3300/sr);
        skip=0;
        for(int i=0;i<2;++i)bass[i]=top[i]=quant[i]=0.;
        for(auto& k:g)k=1.;
    }
    void mix(const Master& fx,double& left,double& right) noexcept {
        const auto* p=fx.value;
        const double a=.003;
        wet+=a*(.01*p[EchoMix]-wet);
        regen+=a*(std::min(.99,.01*p[Feedback])-regen);
        colour+=a*(.01*p[CrushMix]-colour);
        // Flat, warm, air, telephone, hollow and low cut.
        static constexpr double eq[][3]={{1,1,1},{1.35,1,.62},{.70,1,1.56},{.06,1.45,.09},{1.14,.42,1.22},{.16,.94,1.17}};
        for(int i=0;i<3;++i)g[i]+=a*(eq[p[Equaliser]][i]-g[i]);
        const int wanted=rate*p[DelayMs]/1000;
        if(!held && !unroll && !cross && tap!=wanted){next=wanted;cross=fade;}
        if(held && p[Feedback]!=100){
            // Continue from the current loop position, now with normal feedback.
            // Unwind one complete revolution into the new delay at the
            // original tap rate. The tape has room for both intervals.
            unroll=held;available=0;held=0;cross=0;
            regen=std::min(.99,.01*p[Feedback]);
        }
        if(!held && !unroll && p[Feedback]==100 && primed && !remain && !cross && available>=tap){
            held=tap;start=wrap(write-held);loop=0;
        }
        const double in[2]={left,right};
        if(!primed && (std::abs(left)+std::abs(right)>1.e-7)){primed=true;remain=wanted;}
        if(remain>0)--remain;
        if(skip>=p[HoldSamples])skip=0;
        const double q=double(1u<<(p[BitDepth]-1));
        double processed[2]{},delay[2]{};
        for(int i=0;i<2;++i){
            bass[i]=clean(bass[i]+loAlpha*(in[i]-bass[i]));
            top[i]=clean(top[i]+hiAlpha*(in[i]-top[i]));
            double y=g[0]*bass[i]+g[1]*(top[i]-bass[i])+g[2]*(in[i]-top[i]);
            if(!skip)quant[i]=std::round(y*q)/q;
            processed[i]=y+(quant[i]-y)*colour;
            if(held||unroll)delay[i]=tape[i][wrap(start+loop)];
            else{
                delay[i]=read(i,tap);
                if(cross)delay[i]+=(read(i,next)-delay[i])*(1.-double(cross)/fade);
            }
        }
        if(++skip>=p[HoldSamples])skip=0;
        if(held){if(++loop==held)loop=0;}
        else{
            for(int i=0;i<2;++i){
                const double val=clean(processed[i]+regen*delay[1-i]);
                tape[i][write]=float(std::clamp(val,-1.,1.));
            }
            if(unroll){--unroll;if(++loop==tap)loop=0;}
            write=wrap(write+1);available=std::min(capacity,available+1);
            if(cross && --cross==0)tap=next;
        }
        left=processed[0]+wet*delay[0];right=processed[1]+wet*delay[1];
    }
};
}

