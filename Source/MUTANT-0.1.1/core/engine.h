#pragma once
#include "voice.h"
struct Patch {
    int specimen=0, speed=1000, head=0, tail=1000, color=61, level=52;
    int bpm=135, div=2, source=0, loop=1, run=0, threshold=20;
    int subOn=0, subLevel=55, lockOn=0, ratio=4;
    int effect=0, mix=48, sweep=32;
};
// Extra state is local to the desktop/browser player. The MCU uses Voice alone.
struct Lane : Voice {
    double delta=0, remainder=0;
    int cycles=0, numerator=0, denominator=1;
};
struct Engine {
    Lane v;
    int offset=0, rate=48000, source=0, div=2, bpm=135, interval=6;
    int guard=0, timeout=0, pulseCount=0, pulseFlash=0, hits=0;
    bool high=false, armed=false, transport=true;
    double clock=0, hp=0, prev=0, gain=0, target=0;
    double subMix=0, subTarget=0, subHP=0, oldSub=0, last=0;
    double flange=0, phaser=0, fTarget=0, pTarget=0, lfo=0, lfoStep=0;
    double ring[2048]{}, poles[4]{}, feedback=0;
    int write=0, filled=0;
};
inline int truncInt(double d) { return int(d); }
// BEGIN SHARED
inline int beginCell(int n, int head) { return truncInt((n-10)*head/1000); }
inline int endCell(int n, int first, int tail) {
    return first+10+truncInt((n-first-10)*tail/1000);
}
inline int amRate(int color) {
    return color<=50 ? 15+truncInt(color*85/50) : 100+(color-50)*58;
}
inline int ratioTop(int i) {
    return i==3 || i==6 ? 2 : i==5 || i==7 ? 3 : i==8 ? 4 : 1;
}
inline int ratioBottom(int i) {
    return i==0 ? 8 : i==1 ? 4 : i==2 || i==5 ? 2 : i==3 ? 3 : 1;
}
inline void restart(Lane& v) {
    v.remainder=0;
    v.cycles=0;
    strike(v);
}
inline void clearSound(Engine& s) {
    s.hp=0;
    s.prev=0;
    s.oldSub=0;
    s.subHP=0;
    s.filled=0;
    s.feedback=0;
    for (int i=0;i<4;i++) s.poles[i]=0;
}
inline void silence(Engine& s) {
    s.v.active=false;
    s.pulseCount=0;
    s.clock=0;
    s.timeout=0;
    s.high=false;
    s.guard=0;
    s.pulseFlash=0;
    clearSound(s);
    s.lfo=0;
    s.last=0;
    s.subMix=s.subTarget;
    s.flange=s.fTarget;
    s.phaser=s.pTarget;
}
inline void bang(Engine& s) {
    restart(s.v);
    s.pulseFlash=truncInt(s.rate/14);
    s.hits++;
}
inline void setupLane(Lane& v, const Patch& p, int n, double delta) {
    v.first=uint16_t(beginCell(n,p.head));
    v.end=uint16_t(endCell(n,v.first,p.tail));
    if ((v.pos>>14)<v.first || (v.pos>>14)>=v.end) v.pos=wide(v.first)<<14;
    v.delta=delta;
    v.inc=uint16_t(amRate(p.color));
    v.loop=p.loop!=0;
    v.numerator=p.lockOn!=0 ? ratioTop(p.ratio) : 0;
    v.denominator=ratioBottom(p.ratio);
}
inline void configure(Engine& s, const Patch& p, int n, int offset, int rate) {
    if (s.source!=p.source || s.armed!=(p.run!=0)) {
        silence(s);
        s.transport=true;
    }
    s.source=p.source;
    s.rate=rate;
    s.armed=p.run!=0;
    s.offset=offset;
    // Keep the original integer increment at every 0.1.0 knob setting.
    // Fractional Q14 increments preserve the new thousandths at crawl speeds.
    int speed=p.speed<0 ? 0 : (p.speed>1500 ? 1500 : p.speed);
    double delta=268435456.0*speed/(1000.0*rate);
    if (speed%10==0) delta=truncInt(delta+0.5);
    setupLane(s.v,p,n,delta);
    if (delta==0) clearSound(s);
    s.subTarget=p.subOn ? p.subLevel*0.01 : 0;
    s.fTarget=p.effect==1 ? p.mix*0.01 : 0;
    s.pTarget=p.effect==2 ? p.mix*0.01 : 0;
    s.lfoStep=10.0/(rate*p.sweep);
    if (!s.v.active) {
        s.subMix=s.subTarget;
        s.flange=s.fTarget;
        s.phaser=s.pTarget;
    }
    s.target=p.level*0.00005;
    s.bpm=p.bpm;
    if (s.div!=p.div) s.pulseCount=0;
    s.div=p.div;
    s.interval=p.source==3 ? (1<<p.div) : (24>>p.div);
}
inline void external(Engine& s) {
    if (!s.armed || !s.transport || s.source<2) return;
    if (s.pulseCount==0) bang(s);
    s.pulseCount++;
    if (s.pulseCount>=s.interval) s.pulseCount=0;
    s.timeout=s.source==2 ? s.rate : 4*s.rate;
}
inline void midi(Engine& s, int msg) {
    if (!s.armed || s.source!=2) return;
    if (msg==248) external(s);
    if (msg==250 || msg==252 || msg==242 || msg==255) {
        silence(s);
        s.transport=msg==250;
    }
    if (msg==251) s.transport=true;
}
inline void pulse(Engine& s, double x, int threshold) {
    if (s.guard>0) s.guard--;
    if (x<=threshold*0.003) s.high=false;
    if (!s.high && x>=threshold*0.01) {
        s.high=true;
        if (s.guard==0) {
            external(s);
            s.guard=truncInt(s.rate/100);
        }
    }
}
inline int readLane(Lane& v, const uint8_t* data, int offset) {
    if (!v.active) return 0;
    int cell=v.pos>>14;
    if (v.numerator!=0) {
        // Derive the AM phase from the actual slice. 24 is a common multiple
        // of the ratio denominators, so even the ten-cell window never drifts.
        int length=v.end-v.first;
        int count=(v.cycles%v.denominator)*length+cell-v.first;
        v.phase=uint16_t(truncInt(65536.0*count*v.numerator/(length*v.denominator)));
    }
    v.remainder+=v.delta;
    v.step=wide(truncInt(v.remainder));
    v.remainder-=v.step;
    int x=tick(v,data,offset);
    if ((v.pos>>14)<wide(cell)) v.cycles=(v.cycles+1)%24;
    return x;
}
inline double approach(double current, double target) {
    double diff=target-current;
    return diff<0.000001 && diff>-0.000001 ? target : current+0.004*diff;
}
inline double bassWave(const Lane& v) {
    if (!v.active) return 0;
    // Each pass plays half of a rounded wave. Follow the actual slice, with
    // the same retrigger every time, even while the head or tail is moving.
    double t=(v.pos/16384.0-v.first)/(v.end-v.first);
    return 4*t*(1-t)*(v.cycles%2==0 ? 1 : -1);
}
inline double allPass(Engine& s, int stage, double x, double k) {
    double a=(k-1)/(k+1);
    double y=a*x+s.poles[stage];
    s.poles[stage]=x-a*y;
    return y;
}
inline double effects(Engine& s, double x) {
    s.flange=approach(s.flange,s.fTarget);
    s.phaser=approach(s.phaser,s.pTarget);
    if (s.flange==0 && s.phaser==0) {
        if (s.filled!=0) {
            s.filled=0;
            s.feedback=0;
            for (int i=0;i<4;i++) s.poles[i]=0;
        }
        return x;
    }
    double f=s.lfo<0.5 ? s.lfo*2 : 2-s.lfo*2;
    double u=f*f*(3-2*f);
    s.lfo+=s.lfoStep;
    if (s.lfo>=1) s.lfo-=1;
    // Read only samples written since the most recent stop or freeze.
    double delay=s.rate*(0.00055+0.00475*u);
    int n=truncInt(delay);
    int index=(s.write-n)&2047;
    double a=s.filled>=n ? s.ring[index] : 0;
    double b=s.filled>n ? s.ring[(index-1)&2047] : 0;
    double comb=a+(delay-n)*(b-a);
    s.ring[s.write]=x+0.52*comb;
    s.write=(s.write+1)&2047;
    if (s.filled<2048) s.filled++;
    // Stagger the four all-pass stages to move two broad notches together.
    double k=3.141592653589793*(95+1380*u*u)/s.rate;
    double y=allPass(s,0,x+0.33*s.feedback,k*0.66);
    y=allPass(s,1,y,k);
    y=allPass(s,2,y,k*1.58);
    s.feedback=allPass(s,3,y,k*2.52);
    return x*(1-0.8*(s.flange+s.phaser))+s.flange*comb*0.87+s.phaser*s.feedback*0.95;
}
inline double sample(Engine& s, const uint8_t* data) {
    if (s.pulseFlash>0) s.pulseFlash--;
    if (s.armed && s.source==1) {
        if (s.clock<=0) {
            bang(s);
            s.clock+=s.rate*60.0/(s.bpm*(1<<s.div));
        }
        s.clock-=1;
    }
    if (s.timeout>0 && --s.timeout==0) silence(s);
    if (s.v.delta==0) {
        // Pause all read heads. Fade the last output to exact digital silence.
        s.hp=0;
        s.prev=0;
        s.gain=0;
        s.last*=0.96;
        if (s.last<0.000001 && s.last>-0.000001) s.last=0;
        return s.last;
    }
    double sub=bassWave(s.v);
    double x=readLane(s.v,data,s.offset);
    s.hp=x-s.prev+0.9975*s.hp;
    s.prev=x;
    s.gain+=0.005*(s.target-s.gain);
    s.subHP=sub-s.oldSub+0.9985*s.subHP;
    s.oldSub=sub;
    s.subMix=approach(s.subMix,s.subTarget);
    // Add bass after the moving filters so the foundation stays centred.
    double y=(effects(s,s.hp)*(1-0.24*s.subMix)+105*s.subMix*s.subHP)*s.gain;
    s.last=y>0.92 ? 0.92 : (y< -0.92 ? -0.92 : y);
    return s.last;
}
// END SHARED

