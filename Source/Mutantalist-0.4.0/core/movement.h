#pragma once
// Each slot has a private delay line. A bypass or transport stop resets
// the valid length in O(1), so stale samples cannot enter the next patch.
struct Fx {
    int mode=0, next=0, cursor=0, filled=0, seed=1793;
    double wet=0, phase=0, regen=72, depth=60;
    double curve=0, aim=0, hold=0, low=0, band=0, tone=0, memory=0;
    double ring[16384]{}, poles[4]{};
};
// BEGIN SHARED
inline int nextNoise(int seed) {
    // Park-Miller with Schrage reduction, identical in C++ and the worklet.
    int n=16807*(seed%127773)-2836*truncInt(seed/127773);
    return n>0 ? n : n+2147483647;
}
inline double limitRange(double x,double a,double b){
    return x<a ? a : (x>b ? b : x);
}
inline double driveFx(double x) {
    double z=limitRange(x,-3,3);
    return z*(27+z*z)/(27+9*z*z);
}
inline void resetFx(Fx& f) {
    f.cursor=0;
    f.filled=0;
    f.phase=0;
    f.curve=0;
    f.aim=0;
    f.hold=0;
    f.low=0;
    f.band=0;
    f.tone=0;
    f.memory=0;
    for (int i=0;i<4;i++) f.poles[i]=0;
}
inline void selectFx(Fx& f,int mode,int regen,int depth,bool idle) {
    f.next=mode;
    if(idle){
        f.mode=mode;
        f.wet=mode==0 ? 0 : 1;
        f.regen=regen;
        f.depth=depth;
        resetFx(f);
    }
}
inline double fxPole(Fx& f,int stage,double x,double k){
    double a=(k-1)/(k+1);
    double y=a*x+f.poles[stage];
    f.poles[stage]=x-a*y;
    return y;
}
inline double fxTap(const Fx& f,double length){
    double d=limitRange(length,1,16382);
    int n=truncInt(d);
    int i=(f.cursor-n)&16383;
    double a=f.filled>=n ? f.ring[i] : 0;
    double b=f.filled>n ? f.ring[(i-1)&16383] : 0;
    return a+(d-n)*(b-a);
}
inline void fxWrite(Fx& f,double x){
    f.ring[f.cursor]=x;
    f.cursor=(f.cursor+1)&16383;
    if(f.filled<16384) f.filled++;
}
inline double echoVoice(Fx& f,double x,int rate,double step,double u) {
    // One smoothed sample-and-hold source moves time, band edges,
    // distortion bias and the low pass after the shaper.
    if(f.hold<=0) {
        f.seed=nextNoise(f.seed);
        f.aim=2.0*(f.seed/2147483647.0)-1;
        f.seed=nextNoise(f.seed);
        f.hold+=0.7+0.6*(f.seed/2147483647.0);
    }
    f.hold-=step*10;
    f.curve+=(f.aim-f.curve)*(f.mode==5?42.0:26.0)/rate;
    double d=f.depth*0.01;
    double m=2*u-1;
    double movement=d*(f.mode==3 ? 0.84*f.curve+0.16*m : (f.mode==4 ? m : 0.8*f.curve-0.2*m));
    double time=f.mode==3 ? 0.040+0.036*movement : (f.mode==4 ? 0.038+0.035*movement : 0.0058+0.0045*movement);
    double delayed=fxTap(f,time*rate);
    // A broad, moving band-pass in the return reduces low-end buildup.
    double edge=6.283185307179586*(280+175*movement)/rate;
    f.low+=edge/(1+edge)*(delayed-f.low);
    double width=6.283185307179586*(3550+2250*movement+480*m*d)/rate;
    f.band+=width/(1+width)*(delayed-f.low-f.band);
    double bias=0.35*movement;
    double gain=f.regen*0.01;
    double feedback=f.mode==5 ? gain*0.985 : gain*0.965;
    double wet=0.78*f.band+0.22*delayed;
    double excitation=x+feedback*wet;
    // Drive is inside the loop. Cancel the bias at zero input and taper
    // gain as the ring builds, so even max feedback decays after a hit.
    double shaped=195*(driveFx(excitation/195+bias)-driveFx(bias));
    double cutoff=6.283185307179586*(6600-3100*movement)/rate;
    f.tone+=cutoff/(1+cutoff)*(shaped-f.tone);
    fxWrite(f,f.tone);
    if(f.mode==5)return 0.62*x+1.06*wet;
    if(f.mode==4)return 0.54*x+0.94*wet;
    return 0.60*x+1.13*wet;
}
inline double runFx(Fx& f,double x,int rate,double step,int regen,int depth){
    // Fade down to direct audio for a reassignment. Never reinterpret
    // samples left by a different algorithm as its new feedback.
    if(f.mode!=f.next){
        f.wet-=240.0/rate;
        if(f.wet<=0){
            f.mode=f.next;
            f.wet=0;
            resetFx(f);
        }
    }else if(f.mode!=0 && f.wet<1){
        f.wet=limitRange(f.wet+160.0/rate,0,1);
    }
    if(f.mode==0)return x;
    f.regen=approach(f.regen,regen);
    f.depth=approach(f.depth,depth);
    double triangle=f.phase<0.5 ? f.phase*2 : 2-f.phase*2;
    double u=triangle*triangle*(3-2*triangle);
    f.phase+=step;
    if(f.phase>=1)f.phase-=1;
    double processed=0;
    if(f.mode<=2){
        // 72 / 60 recalls the original 0.1.2 regeneration and sweep.
        if(f.depth!=60)u=limitRange(0.5+(u-0.5)*f.depth/60,0,1);
        double r=f.regen<=72 ? f.regen/72.0 : 1+(f.regen-72)/35.0;
        if(f.mode==1){
            double comb=fxTap(f,rate*(0.00055+0.00475*u));
            fxWrite(f,x+(0.52*r)*comb);
            processed=x*(1-0.8)+comb*0.87;
        }else{
            double k=3.141592653589793*(95+1380*u*u)/rate;
            double y=fxPole(f,0,x+(0.33*r)*f.memory,k*0.66);
            y=fxPole(f,1,y,k);
            y=fxPole(f,2,y,k*1.58);
            f.memory=fxPole(f,3,y,k*2.52);
            processed=x*(1-0.8)+f.memory*0.95;
        }
    }else processed=echoVoice(f,x,rate,step,u);
    return f.wet==1 ? processed : x+f.wet*(processed-x);
}
// END SHARED
