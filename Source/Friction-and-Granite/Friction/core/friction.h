#pragma once
#include <cmath>

// One deterministic voice, based on Thoret et al., DAFx 2013, sections 2 and 3.
// State is private to the instrument. All frequencies are in Hz, times in seconds.
namespace friction {
using std::sin;
using std::cos;
using std::exp;
using std::floor;
using std::sqrt;
using std::abs;

struct Bank {
    const float* pcm[3]{};
    int len[3]{};
};
struct Voice {
    double head[3]{};
    double grainFilter = 0;
    double real[6]{};
    double imag[6]{};
    double rc[6]{};
    double rs[6]{};
    double feed[6]{};
    double weight[6]{};
    double hz = 0;
    double targetHz = 0;
    double phase = 0;
    double beat = 0;
    double time = 0;
    double open = 0;
    double amp = 0;
    double drive = 0;
    double lag = 0;
    double rate = 48000;
    double x = 0;
    double y = 0;
    double mat = 0;
    double size = 0;
    double grit = 0;
    double ring = 0;
    double rubber = 0;
    double glass = 0;
    double filter = 0;
    double dull = 0;
    double noisePhase = 0;
    double kick = 0;
    double strike = 0;
    double scuff = 0;
    double fibre = 0;
    double grain = 0;
    double bend = 0;
    double metal = 0;
    double roughness = 0;
    double hardness = 0;
    double low = 0;
    double last = 0;
    double gain = 0;
    double breath = 0;
    double soft = 0;
    double ticks = 0;
    double active = 0;
    double release = 0;
    double braking = 0;
    double stopSample = 0;
};

// BEGIN SHARED
inline double clamp01(double x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
inline double smooth(double x) { double a = clamp01(x); return a*a*(3-2*a); }
inline double lower(double a, double b) { return a < b ? a : b; }
inline double sq(double x) { return x*x; }
inline double turn(double x) { return x-floor(x); }
inline double mix3(double a, double b, double c, double r, double g) {
    return a + (b-a)*r + (c-a)*g;
}
// Same two elliptical regions are drawn on the pad. Free vibration at the rim,
// a rapid attraction toward a mode inside it, stable lock in the interior.
inline double distance2(double x, double y, int zone) {
    if (zone==0) return sq((x-.465)/.155)+sq((y-.655)/.211);
    return sq((x-.809)/.107)+sq((y-.353)/.168);
}
inline double capture(double d) { return 1-smooth((d-.59)/.47); }

inline void clearVoice(Voice& v) {
    for (int i=0;i<6;++i) { v.real[i]=0; v.imag[i]=0; }
    for(int i=0;i<3;++i)v.head[i]=0;
    v.grainFilter=0;
    v.phase=0; v.beat=0; v.time=0; v.open=0; v.amp=0;
    v.filter=0; v.low=0; v.scuff=0; v.fibre=0; v.grain=0; v.bend=0; v.noisePhase=0; v.strike=0; v.hz=0; v.active=0; v.release=0; v.ticks=0;
}

// A rotating, damped complex pole pair. Frequency modulation rotates energy
// without multiplying its norm. The feed is scaled by the pole loss.
inline void mode(Voice& v, int i, double f, double width, double weight) {
    double a=6.283185307179586*lower(f/v.rate,.42);
    double r=exp(-3.141592653589793*width/v.rate);
    v.rc[i]=r*cos(a); v.rs[i]=r*sin(a);
    v.feed[i]=2*(1-r);
    v.weight[i]=weight;
}

inline void control(Voice& v) {
    double x=v.x, p=v.y, t=v.time, grit=v.grit;
    double r=1-abs(2*v.mat-1), g=clamp01(2*v.mat-1), m=1-r-g;
    v.rubber=r; v.glass=g; v.metal=m;
    double a=capture(distance2(x,p,0)), b=capture(distance2(x,p,1));
    double lock=a+b, free=1-lock;
    v.ring=lock;
    double scale=exp((.50-v.size)*1.61);
    // Four incommensurate slow components stand in for the paper's filtered
    // random term. There are no scheduled notes or autonomous control changes.
    double bend=.47*sin(14.71*t)+.28*sin(39.43*t)+.17*sin(73.81*t)+.08*sin(112.89*t);
    double buck=.55*sin(31.73*t)+.31*sin(55.17*t)+.14*sin(94.13*t);
    double flex=clamp01(2*(x-v.lag)+.5)*.5-.25;
    double squeeze=clamp01(.16+p*.86+.16*grit*buck);
    double sticky=smooth((.46-x)*3.2+p*.55);
    double edge=grit*(.17+.54*sticky+.34*p);
    double wobble=bend*edge+.09*grit*buck;
    // Wide door-like pitch travel with pressure-dependent jumps. Rubber
    // has a limited compass, a formant that opens, and more spring on reversals.
    double jump=.21*smooth((x-.18-.27*p+.049*grit*buck)*48)
                 -.31*smooth((x-.39-.26*p-.044*grit*bend)*45)
                 +.22*smooth((x-.56-.27*p+.021*grit*buck)*42);
    double pitch=17*exp(4.99*x-1.10*p+.21+jump+1.35*wobble);
    double bulb=91*exp(2.61*x-1.11*p+.13+.59*wobble+2.35*flex+.38*jump);
    double plate=167*exp(2.40*x-.67*p+.12+.85*wobble+.50*jump);
    double base=mix3(pitch,bulb,plate,r,g);
    double f1=scale*mix3(412,286,716,r,g);
    double f2=scale*mix3(1039,691,1531,r,g);
    double bodyHz=free*base*sqrt(scale)+a*f1+b*f2;
    v.targetHz=lower(v.rate*.158,bodyHz);
    double chattering=smooth((buck+.42-.68*grit*sticky)*4.0);
    double grip=1-(1-chattering)*sticky*grit*free*(.58+.40*m);
    double catching=smooth((.62-x)*3.2+p*.55);
    double skip=smooth((.47+.41*buck-.69*grit*catching+.36*bend)*6);
    grip*=1-(1-skip)*free*m*(.25+.75*grit);
    // Slip energy excites ringing modes. The fundamental still drives them
    // continuously. Grain changes how legato a stroke feels.
    v.kick=free*(1-smooth((v.targetHz-80)/460))*(.5+.55*p)*(.85+.6*buck);
    v.hardness=mix3(.33,.15,.34,r,g);
    v.roughness=free*grit*(.11+.53*m+.21*g)*(.24+.76*p);
    double motion=.5+.5*cos(6.283185307179586*v.beat);
    v.drive=grip*(1-lock*(.20+.47*g)*motion)*(.53+.47*squeeze);
    v.breath=(.52+4.4*x)*scale/v.rate;
    v.soft=clamp01(.05+.25*p+.33*grit+.18*m+.14*sticky-.32*g);
    v.dull=1-exp(-6.283185307179586*lower(.40*v.rate,
        mix3(3100+7200*v.soft,840+2550*v.soft,3400+7600*v.soft,r,g))/v.rate);
    double horn=1 + free*r*(.49*(x-.5)-.28*(p-.5)+.78*flex);
    double scrape=.82+.50*v.soft;
    mode(v,0,f1,mix3(10,76,3.8,r,g),mix3(1.02,1.30,1.35,r,g));
    mode(v,1,f2*horn,mix3(18,127,5,r,g),mix3(.88,1.32,1.24,r,g));
    mode(v,2,scale*mix3(217,443,1190,r,g),mix3(28,85,11,r,g),mix3(.51,.68,.58,r,g));
    mode(v,3,scale*mix3(1691,980*horn,2479,r,g),mix3(24,143,12,r,g),scrape*mix3(1.15,.85,.66,r,g));
    mode(v,4,scale*mix3(2670,1594*horn,3701,r,g),mix3(44,196,16,r,g),scrape*mix3(.96,.46,.66,r,g));
    mode(v,5,scale*mix3(4463,2116*horn,5237,r,g),mix3(75,285,23,r,g),scrape*mix3(.73,.19,.57,r,g));
}

// Harmonic excitation, Eq. 2-3. Sine recurrence with a 1/k slope, smoothly
// thinned near Nyquist. Rubber suppresses even harmonics for a hollow reed.
inline double exciter(Voice& v, double step) {
    double w=6.283185307179586*v.phase;
    double s=sin(w), c=cos(w), last=0, now=s;
    double edge=.154+.285*v.soft;
    double limit=lower(72.0,edge/step);
    if(limit<1.5) limit=1.5;
    double even=1-.78*v.rubber;
    double sum=0;
    for (int k=1;k<=72 && k<limit;++k) {
        double win=1-smooth((k/limit-.68)*3.125);
        double h=now*win/k;
        sum+=(k%2==0 ? h*even : h);
        double next=2*c*now-last;
        last=now; now=next;
    }
    return sum*(1-.82*v.ring)+s*.82*v.ring;
}

// Independent, continuously running heads under a material morph. Loop seams
// are crossfaded offline. One-shots stop at their last (zero) sample.
inline double play(Voice& v,const Bank& bank,int i,double ratio,bool loop) {
    double pos=v.head[i];
    int end=bank.len[i];
    if(pos>=end)return 0;
    int a=int(floor(pos));
    int b=a+1<end?a+1:(loop?0:a);
    double y=bank.pcm[i][a]+(bank.pcm[i][b]-bank.pcm[i][a])*(pos-a);
    pos+=ratio*32000/v.rate;
    if(loop&&pos>=end)pos-=end;
    v.head[i]=pos;
    return y;
}
// The middle 30 percent of the rail is sample-only, including both rings.
inline double materials(Voice& v,const Bank& bank,double synth){
    double p=v.y,x=v.x,g=v.grit;
    double s=1.28-.56*v.size;
    double tension=clamp01(.78*p+.24*x+1.5*(x-v.lag));
    double ratchet=play(v,bank,0,lower(1.39,s*(.33+.65*x+.27*tension)),true);
    double pull=play(v,bank,1,lower(1.39,s*(.42+.48*x+.36*tension)),true);
    double skin=ratchet*(1-.83*tension)+pull*(.12+.92*tension);
    v.grainFilter+=(skin-v.grainFilter)*(12000+19000*g)/v.rate;
    double texture=(.41+.38*g)*skin+.48*v.grainFilter;
    double recorded=texture*smooth(v.time/.009)*(1-smooth(v.release/.078));
    if(v.release>0)recorded+=1.12*play(v,bank,2,1,false);
    // Include both endpoints after the control is rounded to float32.
    double edge=smooth((abs(v.mat-.5)-.150001)/.349999);
    double out=edge*synth+(1-edge)*(.64+.46*p)*recorded*1.53*v.gain;
    double d=abs(out)-.72;
    if(d>0)out=(out<0?-1:1)*(.72+.21*d/(d+.21));
    return out;
}

// Inputs are unit parameters, sample rate >= 32 kHz. Gate -1 is panic,
// 0 is an ordinary release and 1 is sustained contact.
inline double sample(Voice& v, const Bank& bank, double rate, double x, double p, double material,
                     double size, double rough, double volume, double gate) {
    if ((gate<0 || (gate>0 && v.release>0)) && v.active>0) {
        v.stopSample=v.last; v.braking=1; clearVoice(v);
    }
    if (v.braking>0) {
        v.braking=clamp01(v.braking-250/rate);
        v.last=v.stopSample*smooth(v.braking);
        return v.last;
    }
    if (v.active==0) {
        if (gate<=0) return 0;
        v.rate=rate; v.active=1; v.x=x; v.y=p; v.mat=material; v.size=size;
        v.grit=rough; v.lag=x; v.gain=volume; v.strike=.36+.39*p;
    }
    double fine=1/rate;
    double glide=135*fine;
    v.x+=glide*(x-v.x); v.y+=glide*(p-v.y);
    v.lag+=13*fine*(v.x-v.lag);
    if(gate>0)v.mat+=57*fine*(material-v.mat);
    v.size+=62*fine*(size-v.size);
    v.grit+=74*fine*(rough-v.grit);
    v.gain+=110*fine*(volume-v.gain);
    v.time+=fine;
    if (v.ticks<=0) { control(v); v.ticks=16; }
    --v.ticks;
    if (v.hz==0) v.hz=v.targetHz;
    v.hz+=(v.targetHz-v.hz)*(595-300*v.rubber)*fine;
    // Keep slip timing independent of microscopic rounding in the resonators.
    // Singing disengages this fast texture as the fundamental locks.
    double texture=sin(6.283185307179586*v.noisePhase+2.6*v.amp+2*v.y);
    v.noisePhase=turn(v.noisePhase+fine*(79+29*v.x+58*v.amp));
    // Uneven contact at two scales. Slow partial slips change the next
    // cycle's length, faster surface vibrations are audible in the gaps.
    double grain=sin(6.283185307179586*v.grain);
    double fibre=sin(6.283185307179586*v.fibre+2.35*grain+texture);
    v.grain=turn(v.grain+fine*(1047+457*v.y+604*texture));
    v.fibre=turn(v.fibre+fine*(1967+713*v.x+857*sin(2414.93*v.time)));
    double step=v.hz*fine*(1+v.roughness*(.47*texture+.91*v.bend));
    bool slip=v.phase+step>=1;
    v.phase=turn(v.phase+step); v.beat=turn(v.beat+v.breath);
    double down=gate>0 ? 1 : 0;
    v.open+=(down-v.open)*(gate>0 ? 290 : 147)*fine;
    v.amp+=(v.drive-v.amp)*1260*fine;
    v.release=gate>0 ? 0 : v.release+fine;
    if (v.release>.54) { clearVoice(v); v.last=0; return 0; }
    double src=exciter(v,step)*v.open*v.amp*(1+v.roughness*.57*texture);
    double tooth=0;
    if (slip) {
        v.bend=.60*grain+.40*texture;
        tooth=v.amp*v.open*v.kick*(1+1.35*fibre*v.roughness);
        v.scuff=tooth;
    }
    v.scuff*=1-98*fine;
    double rubbing=v.roughness*(.25*v.amp*v.open+1.60*v.scuff+1.38*v.metal*v.open*(.58+.42*texture));
    src+=rubbing*(.89*fibre+.48*grain);
    double tap=(v.strike+tooth)*v.hardness;
    v.strike=0;
    v.filter+=(src-v.filter)*v.dull;
    double body=0;
    for (int i=0;i<6;++i) {
        double a=v.real[i], b=v.imag[i];
        v.real[i]=a*v.rc[i]-b*v.rs[i]+v.feed[i]*v.filter;
        v.imag[i]=a*v.rs[i]+b*v.rc[i]-tap/(1+.24*i);
        body+=v.real[i]*v.weight[i];
    }
    double dry=.33+.036*v.rubber-.155*v.glass-.065*v.metal*(1-v.ring);
    double sig=dry*v.filter+body*(1.37-.8*v.ring);
    v.low+=(sig-v.low)*105*fine;
    double fade=1-smooth((v.release-.21)/.23);
    double z=(sig-v.low)*1.42;
    v.last=materials(v,bank,fade*.59*v.gain*z/sqrt(1+z*z));
    return v.last;
}
// END SHARED
} // namespace friction
