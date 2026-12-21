#pragma once
#include "voice.h"
struct Patch {
    int bank=0, specimen=0, speed=100, head=0, tail=1000, color=0, level=52;
    int bpm=135, div=2, source=0, loop=0, run=0, threshold=20;
};
struct Engine {
    Voice v;
    int offset=0, rate=48000, source=0, div=2, bpm=135, interval=6;
    int guard=0, timeout=0, pulseCount=0, pulseFlash=0, hits=0;
    bool high=false, armed=false, transport=true;
    double clock=0, hp=0, prev=0, gain=0, target=0;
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
inline void silence(Engine& s) {
    s.v.active=false;
    s.pulseCount=0;
    s.clock=0;
    s.timeout=0;
    s.high=false;
    s.guard=0;
    s.pulseFlash=0;
    s.hp=0;
    s.prev=0;
}
inline void bang(Engine& s) {
    strike(s.v);
    s.pulseFlash=truncInt(s.rate/14);
    s.hits++;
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
    s.v.first=uint16_t(beginCell(n,p.head));
    s.v.end=uint16_t(endCell(n,s.v.first,p.tail));
    if ((s.v.pos>>14)<s.v.first || (s.v.pos>>14)>=s.v.end) s.v.pos=s.v.first<<14;
    s.v.mode=uint8_t(p.bank);
    s.v.step=truncInt(268435456.0*p.speed/(100*rate)+0.5);
    s.v.inc=uint16_t(amRate(p.color));
    s.v.wrap=uint8_t(p.color);
    s.v.loop=p.loop!=0;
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
    double x=tick(s.v,data,s.offset);
    s.hp=x-s.prev+0.9975*s.hp;
    s.prev=x;
    s.gain+=0.005*(s.target-s.gain);
    double y=s.hp*s.gain;
    return y>0.92 ? 0.92 : (y< -0.92 ? -0.92 : y);
}
// END SHARED

