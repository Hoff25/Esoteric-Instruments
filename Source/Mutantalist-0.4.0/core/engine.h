#pragma once
#include "texture.h"
inline int truncInt(double d){return int(d);}
inline double approach(double a,double b){return std::abs(b-a)<1e-7 ? b:a+.004*(b-a);}
#include "hits.h"
#include "movement.h"
struct Lfo {int wave=0,rate=50,depth=20;};
struct Patch {
    Lfo lfo[4]{};
    const Frame* data=nullptr;
    Slices cuts;
    int specimen=0,speed=1000,head=0,tail=1000,color=36,level=63;
    int div=2,source=0,loop=1,run=0,threshold=20;
    int subOn=1,lockOn=0,ratio=4,ring=0,bassHz=44,bass=61,round=32;
    int effect=0,effectB=0,assignA=1,assignB=3,sweep=32;
    int regen=55,motion=55,rare=0,menu=0;
    int delayMs=375,echo=0,feedback=50,filter=52,grain=0,grainSize=72,density=29,spray=48,pitch=0,rev=24;
    int length() const {return cuts.at[specimen+1]-cuts.at[specimen];}
};
inline Frame Texture::tick(double l,double r,const Patch& p){
    double smooth=valid?.002:1.;
    wet+=(p.echo*.01-wet)*smooth;regen+=(p.feedback*.00976-regen)*smooth;
    amount+=(p.grain*.01-amount)*smooth;
    time+=(p.delayMs*48.-time)*(valid?.00053:1.);
    cutoff+=((.029+.72*p.filter*p.filter*.0001)-cutoff)*smooth;
    double mid=(l+r)*.5;
    hp+=.019*(mid-hp);cloud[cursor]=float(mid-hp);
    if(amount>.0001){
        if(--waiting<=0)spawn(p.grainSize,p.density,p.spray,p.pitch,p.rev);
        double gl=0,gr=0;
        for(auto& g:grains)if(g.duration){
            int d=int(g.delay),index=(cursor-d)&mask;
            if(d+1<=valid && d>=1){
                double a=cloud[index],v=a+(cloud[(index-1)&mask]-a)*(g.delay-d);
                double env=.5-.5*std::cos(TAU*g.age/g.duration);
                gl+=v*env*g.left;gr+=v*env*g.right;
            }
            g.delay+=g.step;
            if(++g.age>=g.duration)g.duration=0;
        }
        // Keep the bottom centred even with the grain control fully up.
        l+=amount*(gl*1.35-.89*(l-hp));r+=amount*(gr*1.35-.89*(r-hp));
    }else if(waiting){waiting=0;for(auto& g:grains)g.duration=0;}
    int d=int(time);double frac=time-d;
    Frame a=valid>=d?line[(cursor-d)&mask]:Frame{},b=valid>d?line[(cursor-d-1)&mask]:Frame{};
    double dl=a.l+(b.l-a.l)*frac,dr=a.r+(b.r-a.r)*frac;
    dcl+=.014*(dl-dcl);dcr+=.014*(dr-dcr);
    tonel+=cutoff*(dl-dcl-tonel);toner+=cutoff*(dr-dcr-toner);
    // Filter sub energy out of the return. The crossfeed and saturator both
    // have a small-signal gain of at most one before the feedback coefficient.
    double send=std::min(1.,wet*12);
    line[cursor]={float(driveFx(send*(.88*l+.12*r)+regen*toner)),
                  float(driveFx(send*.24*r+regen*tonel))};
    cursor=(cursor+1)&mask;if(valid<N-1)valid++;
    return {float((1-.29*wet)*l+wet*tonel*1.09),float((1-.29*wet)*r+wet*toner*1.09)};
}
inline int amRate(int color){return color<=50?15+color*85/50:100+(color-50)*58;}
inline int ratioTop(int i){return i==3||i==6?2:i==5||i==7?3:i==8?4:1;}
inline int ratioBottom(int i){return i==0?8:i==1?4:i==2||i==5?2:i==3?3:1;}
inline double softCeiling(double x){
    double d=std::abs(x)-.70;
    return d<=0?x:std::copysign(.70+.22*d/(.22+d),x);
}
struct Lane {
    double pos=0,delta=0;
    int first=0,end=0,cycles=0;
    bool active=false,loop=false;
};
struct Engine {
    Patch p;
    Lane v;
    int offset=0,rate=SR,source=0,div=2,interval=6;
    int guard=0,timeout=0,pulseCount=0,pulseFlash=0,hits=0;
    bool high=false,armed=false,transport=true,started=false;
    double amp=0,env=0,phase=0,rm=0,subMix=0,ringMix=0,bassLP=0,subDC=0,dryL=0,dryR=0;
    double lfoStep=0;
    Fx a{0,0,0,0,13729},b{};
    Hits drums{};
    int eventSeed=739313,waitTime=0;
    Texture texture;
    Frame last{},carry{};
    int smoothing=0;
};
inline void silence(Engine& s){
    s.v.active=s.started=s.high=false;
    s.pulseCount=s.timeout=s.guard=s.pulseFlash=s.waitTime=0;
    clearHits(s.drums);resetFx(s.a);resetFx(s.b);s.texture.reset();
    s.amp=s.env=s.phase=s.rm=s.bassLP=s.subDC=s.dryL=s.dryR=0;
    s.smoothing=0;s.last=s.carry=Frame{};
}
inline void bang(Engine& s){
    if(!s.p.data || s.v.end<=s.v.first)return;
    s.carry=s.last;s.smoothing=72;
    s.started=s.v.active=true;s.v.pos=s.v.first;s.v.cycles=0;s.phase=s.rm=0;
    s.pulseFlash=SR/14;s.hits++;
}
inline void setLivePatch(Engine& s,const Patch& p){
    if(s.source!=p.source || s.armed!=(p.run!=0 && p.source>=2) || s.p.data!=p.data){
        silence(s);s.transport=true;
    }
    s.source=p.source;s.armed=p.run!=0 && p.source>=2;
    auto& v=s.v;
    int n=p.length(),a=beginCell(n,p.head),b=endCell(n,a,p.tail);
    if(v.active && (s.p.specimen!=p.specimen || v.first!=a || v.end!=b)){
        if(s.p.specimen!=p.specimen){s.carry=s.last;s.smoothing=72;}
        double progress=(v.pos-v.first)/std::max(1,v.end-v.first);
        v.pos=a+std::clamp(progress,0.,.9999999999)*(b-a);
    }else if(!v.active)v.pos=a;
    v.first=a;v.end=b;v.loop=p.loop!=0;v.delta=p.speed*.001;
    s.offset=p.cuts.at[p.specimen];
    if(!s.started){s.subMix=p.subOn?p.bass*.01:0.;s.ringMix=p.ring*.01;}
    if(p.rare!=s.p.rare || p.speed==0)s.waitTime=0;
    selectFx(s.a,p.effect,p.regen,p.motion,!s.started);
    selectFx(s.b,p.effectB,p.regen,p.motion,!s.started);
    s.lfoStep=10./(SR*p.sweep);
    if(s.div!=p.div)s.pulseCount=0;
    s.div=p.div;s.interval=p.source==3?(1<<p.div):(24>>p.div);
    s.p=p;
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
inline double nextEvent(Engine& s){
    s.eventSeed=nextNoise(s.eventSeed);
    return s.eventSeed/2147483647.0;
}
inline void manualHit(Engine& s){
    fireHit(s.drums,s.rate,nextEvent(s));
    // Hand-played hits always restart the wait.
    s.waitTime=0;
}
inline void incidental(Engine& s){
    if(!s.p.rare || !s.started || (!s.v.active && !s.armed) || s.p.level==0){
        s.waitTime=0;
        return;
    }
    // Elapsed playing time only. Neither note count nor clock division
    // controls the density. A continuous loop also works without a clock.
    if(s.waitTime==0)s.waitTime=truncInt((8+14*nextEvent(s))*s.rate);
    if(--s.waitTime==0){
        // Preserve the kick's original probability, variation and timestamps.
        // Formerly occupied slots now stay silent and consume the same draw.
        if (nextEvent(s)<0.53) manualHit(s);
        else nextEvent(s);
    }
}

inline Frame process(Engine& s){
    if(s.pulseFlash>0)s.pulseFlash--;
    if(s.timeout && --s.timeout==0)silence(s);
    const auto& p=s.p;auto& v=s.v;
    s.amp=approach(s.amp,p.level*.009);
    double accent=hitSample(s.drums,SR)/255.;
    if(!s.started){
        float out=float(softCeiling(accent*s.amp));return {out,out};
    }
    if(v.delta==0){
        s.last.l*=.96f;s.last.r*=.96f;
        if(std::abs(s.last.l)<1e-7f)s.last.l=0;
        if(std::abs(s.last.r)<1e-7f)s.last.r=0;
        return {float(softCeiling(s.last.l+accent*s.amp)),float(softCeiling(s.last.r+accent*s.amp))};
    }
    if(p.rare)incidental(s);
    double l=0,r=0,sub=0;
    if(v.active){
        int i=int(v.pos),j=(i+1<v.end?i+1:v.loop?v.first:i);
        Frame a=p.data[s.offset+i],b=p.data[s.offset+j];
        double f=v.pos-i,span=v.end-v.first,relative=(v.pos-v.first)/span;
        double ramp=std::min(96.,span*.09);
        double seam=std::min({1.,(v.pos-v.first+1)/ramp,(v.end-v.pos)/ramp});
        l=(a.l+(b.l-a.l)*f)*seam;r=(a.r+(b.r-a.r)*f)*seam;
        s.ringMix=approach(s.ringMix,p.ring*.01);
        if(s.ringMix>.00001){
            auto turns=p.lockOn?(v.cycles+relative)*ratioTop(p.ratio)/ratioBottom(p.ratio):s.rm;
            double tri=1-4*std::abs((turns-std::floor(turns))-.5);
            l*=1+s.ringMix*(tri-1);r*=1+s.ringMix*(tri-1);
        }
        s.rm+=amRate(p.color)*v.delta/SR;s.rm-=std::floor(s.rm);
        s.subMix=approach(s.subMix,p.subOn?p.bass*.01:0.);
        double peak=std::min(1.,std::max(std::abs(l),std::abs(r))*1.45);
        s.env+=(peak-s.env)*(peak>s.env?.012:.00031);
        // Long bodies use a tuned, amplitude-following bass. For oscillator-
        // length loops, lock the lower voice to every second pass instead.
        double phase=p.bassHz==0?(v.cycles%2+relative)*.5:s.phase;
        double y=std::sin(TAU*phase);
        double bass=driveFx((1.+p.round*.033)*(y+.08*std::sin(2*TAU*phase)));
        s.bassLP+=.048*(bass-s.bassLP);
        sub=s.subMix*s.bassLP*s.env*(p.bassHz==0?1.:.96);
        if(p.bassHz==0){
            // Below audible loop rates the alternating half-waves would
            // otherwise push the cone in one direction for an entire slice.
            s.subDC+=.00261*(sub-s.subDC);
            sub-=s.subDC;
        }else s.subDC=0;
        s.phase+=p.bassHz*v.delta/SR;s.phase-=std::floor(s.phase);
        s.dryL+=.012*(l-s.dryL);s.dryR+=.012*(r-s.dryR);
        if(p.bassHz!=0){l-=.69*s.subMix*s.dryL;r-=.69*s.subMix*s.dryR;}
        // Release all source components together before the delay send.
        // Leave the return path running and keep steady loops untouched.
        if(!v.loop){
            double u=std::clamp((v.end-v.pos-v.delta)/std::min(span*.35,192.*v.delta),0.,1.);
            double fade=u*u*(3.-2.*u);
            l*=fade;r*=fade;sub*=fade;
        }
        v.pos+=v.delta;
        if(v.pos>=v.end){
            if(v.loop){v.pos-=span;v.cycles=(v.cycles+1)%24;}
            else v.active=false;
        }
    }
    double mid=(l+r)*.5;
    double m=runFx(s.a,mid*128,SR,s.lfoStep,p.regen,p.motion);
    m=runFx(s.b,m,SR,s.lfoStep*(s.a.mode==s.b.mode?.73:1.),p.regen,p.motion)/128-mid;
    Frame fx=s.texture.tick(l+m,r+m,p);
    Frame out{float(softCeiling((fx.l+sub+accent)*s.amp)),float(softCeiling((fx.r+sub+accent)*s.amp))};
    if(s.smoothing){
        float w=s.smoothing--/72.f;
        out.l+=(s.carry.l-out.l)*w;out.r+=(s.carry.r-out.r)*w;
    }
    return s.last=out;
}
