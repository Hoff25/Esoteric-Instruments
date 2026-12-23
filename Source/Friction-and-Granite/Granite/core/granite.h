#pragma once
#include <cmath>
namespace granite {
using std::sin;
using std::cos;
using std::exp;
using std::floor;
using std::sqrt;
using std::abs;

struct Bank {
    const float* pcm[11]{};
    int len[11]{};
};

struct Voice {
    double pos[11]{};
    double real[3]{};
    double imag[3]{};
    double rc[3]{};
    double rs[3]{};
    double feed[3]{};
    double speed = 0;
    double mass = 0;
    double pressure = 0;
    double mat = 0;
    double grit = 0;
    double gain = 0;
    double envelope = 0;
    double current = 0;
    double active = 0;
    double tail = 0;
    double brake = 0;
    double held = 0;
    double ticks = 0;
    double rate = 48000;
    double pole = 0;
    double body = 0;
    double drift = 0;
    double low = 0;
    double sing = 0;
    double stoneStep = 0;
    double airStep = 0;
    double subStep = 0;
    double rockGain = 0;
    double airGain = 0;
    double subGain = 0;
};
// BEGIN SHARED
inline double clamp01(double x){return x<0 ? 0 : (x>1 ? 1 : x);}
inline double smooth(double x){double t=clamp01(x);return t*t*(3-2*t);}
inline double sq(double x){return x*x;}
inline double distance2(double x,double y,int zone){
    if(zone==0)return sq((x-.465)/.155)+sq((y-.655)/.211);
    return sq((x-.809)/.107)+sq((y-.353)/.168);
}
inline double capture(double d){return 1-smooth((d-.59)/.47);}
inline void clearVoice(Voice& v){
    v.envelope=0;v.current=0;v.active=0;v.tail=0;v.ticks=0;
    v.body=0;v.low=0;v.drift=0;
    for(int i=0;i<11;++i)v.pos[i]=0;
    for(int i=0;i<3;++i){v.real[i]=0;v.imag[i]=0;}
}
inline double readClip(Voice& v,const Bank& b,int i){
    double p=v.pos[i];
    int a=int(floor(p));
    int n=a+1==b.len[i]?0:a+1;
    return b.pcm[i][a]+(b.pcm[i][n]-b.pcm[i][a])*(p-a);
}
inline double morph(Voice& v,const Bank& b,int first,int span,double m){
    double u=m*span;
    int a=int(floor(u));
    if(a>=span)return readClip(v,b,first+span);
    double f=smooth(u-a);
    return sqrt(1-f)*readClip(v,b,first+a)+sqrt(f)*readClip(v,b,first+a+1);
}
// All three resonances are driven by the current scrape. No oscillators.
inline void mode(Voice& v,int i,double hz,double width,double strength){
    double r=exp(-3.141592653589793*width/v.rate);
    double a=6.283185307179586*hz/v.rate;
    v.rc[i]=r*cos(a);v.rs[i]=r*sin(a);
    v.feed[i]=(1-r)*strength;
}
inline void control(Voice& v){
    double x=v.speed,p=v.pressure,g=v.grit,m=v.mat;
    double a=capture(distance2(x,p,0)),b=capture(distance2(x,p,1));
    v.sing=a+b;
    // The three layers play continuously under the pressure crossfades.
    // Upper edge isolates the already-filtered sub. No full kick is stored.
    double ground=smooth((p-.14)/.265);
    double force=smooth((p-.645)/.285);
    v.airGain=(.22+.23*p)*sqrt(1-ground);
    v.rockGain=(.70+.68*p)*sqrt(ground)*(1-smooth((p-.79)/.175));
    v.subGain=1.09*sqrt(force);
    double scale=exp((.50-v.mass)*1.12);
    double ratio=32000/v.rate;
    double speed=(.38+1.24*x)*scale;
    v.stoneStep=ratio*(speed>1.55?1.55:speed);
    v.airStep=ratio*(.43+.75*x+.24*(1-v.mass));
    // Keep playback of kick middles at or below original speed.
    v.subStep=ratio*(.80+.14*x+.06*(1-v.mass));
    v.pole=1-exp(-6.283185307179586*(540+8950*g*g+1300*x)/v.rate);
    double f=scale*(168+138*m+132*b);
    mode(v,0,f,5+18*g,11);
    mode(v,1,f*(1.59+.13*m),9+23*g,10);
    mode(v,2,f*(2.43+.44*m),10+39*g,8);
}
// Gate -1 immediately clears playback state with a 4 ms de-click.
inline double sample(Voice& v,const Bank& bank,double rate,double x,double p,double m,double size,double grit,double level,double gate){
    if(gate<0&&v.active>0){
        v.held=v.current;clearVoice(v);v.brake=1;
    }
    if(v.brake>0){
        v.brake=clamp01(v.brake-250/rate);
        v.current=v.held*smooth(v.brake);
        return v.current;
    }
    if(v.active==0){
        if(gate<=0)return 0;
        v.rate=rate;v.active=1;v.speed=x;v.pressure=p;v.mat=m;
        v.mass=size;v.grit=grit;v.gain=level;
    }
    double dt=1/rate;
    v.speed+=(x-v.speed)*85*dt;
    v.pressure+=(p-v.pressure)*76*dt;
    v.mat+=(m-v.mat)*47*dt;
    v.mass+=(size-v.mass)*47*dt;
    v.grit+=(grit-v.grit)*55*dt;
    v.gain+=(level-v.gain)*130*dt;
    v.tail=gate>0?0:v.tail+dt;
    if(v.tail>=.32){clearVoice(v);return 0;}
    v.envelope+=((gate>0?1:0)-v.envelope)*(gate>0?142:37)*dt;
    if(v.ticks<=0){control(v);v.ticks=16;}
    --v.ticks;
    double rock=morph(v,bank,0,2,v.mat);
    double air=morph(v,bank,3,2,v.mat);
    double sub=morph(v,bank,6,4,v.mat);
    v.body+=(rock-v.body)*v.pole;
    v.low+=(rock-v.low)*630*dt;
    double rough=v.body+.46*v.grit*(v.body-v.low);
    double ring=0;
    for(int i=0;i<3;++i){
        double r=v.real[i],j=v.imag[i];
        v.real[i]=v.rc[i]*r-v.rs[i]*j+v.feed[i]*rough;
        v.imag[i]=v.rs[i]*r+v.rc[i]*j;
        ring+=v.real[i];
    }
    double colored=rough*(1-.63*v.sing)+v.sing*.54*ring;
    double mix=air*v.airGain+colored*v.rockGain+sub*v.subGain;
    // The recording itself modulates the texture, only on the scrape lane.
    v.drift+=(abs(rock)-v.drift)*55*dt;
    double step=v.stoneStep*(1+.29*v.grit*(v.drift-.12));
    if(step>1.55*32000/rate)step=1.55*32000/rate;
    for(int i=0;i<11;++i){
        v.pos[i]+=i<3?step:(i<6?v.airStep:v.subStep);
        if(v.pos[i]>=bank.len[i])v.pos[i]-=bank.len[i];
    }
    double out=mix*v.gain*v.envelope*(1-smooth((v.tail-.22)/.10));
    // Smooth protection only above 0.78. Isolated sub at default gain stays linear.
    double d=abs(out)-.78;
    if(d>0)out=(out<0?-1:1)*(.78+.18*d/(d+.18));
    v.current=out;
    return out;
}
// END SHARED
} // namespace granite
