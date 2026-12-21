// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Devices.h"
#include "Engine.h"
#include <algorithm>
#include <cmath>

namespace emx {

// Four independent heads, each with four overlapping grains. Nothing in this
// instrument advances the sequencer or consumes the generator's random stream.
class Granular {
    static constexpr int tableSize = 2048;
    static constexpr int tapeRate = 24000;
    static constexpr int tapeSize = 36000;
    static constexpr int delaySize = 16384; // up to 273 ms at 48 kHz
    static constexpr int quantum = 16;

    static double unit(int x) noexcept { return x / 127.; }
    static double bipolar(int x) noexcept { return (x - 64) / (x < 64 ? 64. : 63.); }
    static double wrap(double x) noexcept {
        const double u=x-std::floor(x);
        return u<1. ? u : 0.; // a tiny negative x can round up to exactly 1
    }
    static double limit(double x) noexcept { return std::clamp(x, 0., 1.); }
    static double lerp(double a, double b, double u) noexcept { return a + u * (b - a); }
    static double soft(double x) noexcept { return x / std::sqrt(1. + x*x); }
    static double clean(double x) noexcept { return std::abs(x) < 1.e-16 ? 0. : x; }

    // Constructed once, when the first Engine is constructed off the audio
    // thread. All original tapes are read by the same heads as user PCM.
    struct Tapes {
        double table[tableSize+1];
        float pcm[internalTapes][tapeSize];

        double sine(double phase) const noexcept {
            const double x = wrap(phase) * tableSize;
            const int i = int(x);
            return lerp(table[i], table[i+1], x-i);
        }
        Tapes() noexcept {
            for (int i = 0; i <= tableSize; ++i)
                table[i] = std::sin(i * (6.283185307179586 / tableSize));

            constexpr int low[]{697,770,941,852,1070,1270,1070,1270,1650,1850,2100,980};
            constexpr int high[]{1209,1477,1336,1209,2025,2225,2225,2025,2300,2100,1650,1180};
            constexpr int vowel[][3]{{760,1180,2540},{310,2180,2890},{480,880,2400},
                                     {510,1730,2450},{360,720,2320},{680,1070,2510}};
            double throat=0., a=0., b=0., pulse=0., whistle=0., companion=0., file=0.;
            for (int i=0; i<tapeSize; ++i) {
                const double t = i / double(tapeRate);
                // A changing reed with a low half-rate fold and irregular trill.
                const double jaw = .5 + .5*sine(1.7*t + .1*sine(5*t));
                throat += (192. + 102.*jaw + 6.*sine(6.7*t) + 2.*sine(31.*t)) / tapeRate;
                const double trill = .5 + .5*sine(22.*t + .6*sine(2.3*t));
                const double reed = sine(throat + (.04+.19*jaw)*sine(2.012*throat))
                                  + .34*sine(2*throat) + .21*sine(.5*throat)
                                  + .23*sine(3*throat + .18*sine(1.02*throat));
                pcm[0][i] = float((.74+.24*trill)*soft(1.16*reed));

                // Keypad pairs give way to a keyed two-carrier handshake.
                const int key = i / (tapeSize/12);
                const double bit = (int(t*63.) % 3 == 1) ? 1. : -1.;
                a += (low[key] + (key<4 ? 0. : 110.*bit)) / tapeRate;
                b += (high[key] + (key<4 ? 0. : -85.*bit)) / tapeRate;
                const double gate = .83+.17*sine(t*8.-.25);
                pcm[1][i] = float(gate*(.51*sine(a+.047*sine(b))+.43*sine(b)+.05*sine(a*2.)));

                // Synchronous decaying formant bursts, a short breath and a
                // moving glottal pitch. These are synthetic vowel transitions.
                const int syll = i / (tapeSize/6);
                const double u = wrap(4*t);
                pulse = wrap(pulse+(152.+28.*sine(t*2.1)+16.*sine(.48*u))/tapeRate);
                double mouth = .33*sine(pulse) + .09*sine(pulse*2.);
                for (int j=0; j<3; ++j) {
                    const double f = lerp(vowel[syll][j],vowel[(syll+1)%6][j],u*u);
                    mouth += (.91-.22*j)*sine(pulse*f/167.)*(1.-pulse)*(1.-pulse);
                }
                const double hiss = sine(3470.*t+.76*sine(1911.*t+.32*sine(538.*t)));
                const double onset = limit(u*12.);
                pcm[2][i] = float(soft(1.9*mouth*onset+.42*(1.-onset)*hiss)*limit((1.-u)*10.));

                // Two independently swept whistles slip in and out of partial lock.
                const double crest=.5+.5*sine(3.2*t+.28*sine(1.7*t));
                const double p=660.+630.*crest+280.*sine(1.6*t)+93.*sine(19.1*t);
                whistle+=p/tapeRate;
                companion+=(p*(1.46+.47*crest)+100.*sine(7.*t))/tapeRate;
                const double flutter=.73+.24*sine(9.*t+.37*sine(2.6*t));
                pcm[3][i]=float(flutter*(.65*sine(whistle+.047*sine(companion))+
                            .27*crest*sine(companion)+.12*sine(2.*whistle)+.042*hiss));

                // A synthetic insect scrape with accelerating teeth and a resonant shell.
                const double bow=.5+.5*sine(3.61*t+.21*sine(1.49*t));
                file=wrap(file+(28.+68.*bow+5.*sine(17.*t))/tapeRate);
                const double tooth=(1.-file)*(1.-file);
                const double rasp=sine(2280.*t+.21*sine(511.*t))+
                                  .62*sine(3310.*t+.36*sine(810.*t))+.25*hiss;
                pcm[4][i]=float((.28+.67*bow)*(.13+.8*tooth)*soft(1.32*rasp));
            }
        }
    };
    static const Tapes& sharedTapes() noexcept {
        static const Tapes data;
        return data;
    }
    const Tapes& tapes = sharedTapes();

    struct Grain {
        double pos=0., phase=1., step=0., speed=0., gain=0.;
    };
    struct Voice {
        double attackFrames=0.,decayFrames=0.,sustain=1.,releaseFrames=0.;
        SampleView sample{};
        bool audition=false;
        Grain grains[4]{};
        int age=0, duration=0, tail=0, countdown=0, serial=0, reverse=0, slot=-1;
        double scan=0., pitch=0., pitchDelta=0., offset=0., gain=0., feather=1.;
        double flutter=0., tremolo=1., tremoloDelta=0.;
        double carrier=0., ringStep=0., metal=0.;
        double band=0., low=0., g=0., damp=0., norm=0., throat=0.;
        double level=0., panL=0., panR=0., drive=0., echo=0., space=0.;
        double highPass=0., memoryL=0., memoryR=0., previous=0., from=0.;
        int write=0, valid=0;
    };
    // These buffers are never bulk-cleared in the callback. valid tracks how
    // many samples of each line were written since the latest cut.
    struct Lines {
        float l[delaySize], r[delaySize], comb[delaySize];
    };
    Voice voices[streamCount];
    Lines lines[streamCount];
    struct Strip {
        double scene=1., gate=1., peak=0.;
        double increment=0.;
        bool closed=false;
    } strips[streamCount];
    int rate=48000, fade=96, delayL=9168, delayR=13104, roomL=1488, roomR=2256;
    double slew=.006;

    static int length(int sr, int n) noexcept {
        return int(.045 * sr * std::pow(6./.045,unit(n)) + .5);
    }
    static double tap(const Voice& v, const float* buffer, int n) noexcept {
        return n <= v.valid ? buffer[(v.write+delaySize-n) & (delaySize-1)] : 0.;
    }
    void control(Voice& v, const int* p) const noexcept {
        const double t = limit(double(v.age)/v.duration);
        const double motion = unit(p[VFlutter]);
        const double metal = unit(p[VMachine]);
        const double vibrato = tapes.sine(v.flutter + .15*tapes.sine(v.flutter*.37));
        v.flutter += (3.4+51.*motion*motion)*quantum/rate;
        const double bend = 24.*bipolar(p[VContour])*(t-.5);
        const double call = bend + motion*motion*4.8*vibrato;
        const double notes = v.offset+24.*bipolar(p[VTune])
                           + lerp(call, 3.*std::round(call/3.), metal*metal);
        const double target = std::exp2(std::clamp(notes,-48.,36.)/12.);
        const double amp = 1.-motion*motion*.45*(1.-vibrato);
        if (!v.age) { v.pitch=target; v.tremolo=amp; }
        v.pitchDelta = (target-v.pitch)/quantum;
        v.tremoloDelta = (amp-v.tremolo)/quantum;

        // A moving bandpass articulates the same grains as the metal path.
        const double throat = unit(p[VThroat]);
        const double f = (290.+2220.*throat*throat) *
                         (1.+.21*tapes.sine(.8*t)+.18*motion*vibrato);
        const double x = 3.141592653589793*f/rate;
        v.g = x*(1.+x*x/3.);
        v.damp = 1.1-.87*throat;
        v.norm = 1./(1.+v.g*(v.g+v.damp));
        v.ringStep = ((v.serial & 1) ? 1070. : 1270.)*(.44+.56*metal)/rate;
    }

    // Frozen vowels and longer howls should blend through a grain change.
    // Match a few samples near the expected centre of the overlap, nudging
    // only the incoming head, by at most 5 ms in either direction.
    static double align(const Voice& v, double pos, double speed, int frames) noexcept {
        const Grain* old=nullptr;
        for (const auto& h:v.grains)
            if (h.phase<1. && speed*h.speed>0. && (!old || h.phase<old->phase)) old=&h;
        if (!old) return pos;
        const double overlap = std::min(double(frames),(1.-old->phase)/old->step);
        const double centre = .5*overlap*v.pitch;
        const double stride = v.sample.rate*.0005;
        const double count = v.sample.frames;
        const double here = old->pos+centre*old->speed;
        const double there = pos+centre*speed;
        if (overlap<64. || here<4*stride || here>=count-4*stride ||
            there<14*stride || there>=count-14*stride) return pos;
        double target[7];
        for (int j=0; j<7; ++j) target[j]=read(v.sample,here+(j-3)*stride);
        double best=1.e9, result=pos;
        for(int k=-20; k<=20; ++k) {
            const double move=k*.5*stride;
            if(pos+move<0. || pos+move>=count) continue;
            double error=.00005*k*k;
            for(int j=0; j<7; ++j) {
                const double diff=target[j]-read(v.sample,there+move+(j-3)*stride);
                error+=diff*diff;
            }
            if(error<best) { best=error; result=pos+move; }
        }
        return result;
    }

    void launch(Voice& v, const int* p) const noexcept {
        Grain* head=nullptr;
        for (auto& h : v.grains) if (h.phase>=1.) { head=&h; break; }
        if (!head) { v.countdown=1; return; }

        // Every jump in this cycle skips at least one source region, including
        // the wrap. At full shred, reject neighbours of the previous actual
        // slot even while scrubbing. No parallel intelligible dry path.
        constexpr int route[]{0,11,5,21,15,2,17,9,23,4,19,6,14,1,12,22,10,16,3,20,7,18,8,13};
        constexpr double accents[]{1.,.61,.87,.94,.46,.78,1.,.63};
        constexpr int shift[]{0,7,-5,12,3,-7,5,-12};
        const int n = v.serial++;
        const double scatter = unit(p[VScatter]);
        const double shred = unit(p[VShred]);
        const double fracture = shred*shred;
        const double swirl = tapes.sine(.381966*n)*.73+tapes.sine(.17321*n)*.27;
        const double jitter = tapes.sine(.26973*n);
        const double start = unit(p[VPosition])*(1.-1./v.sample.frames);
        double pos = wrap(start+v.scan + scatter*swirl*.135);
        int slot = (int(pos*24.) + route[n%24])%24;
        if (v.slot>=0 && ((slot+25-v.slot)%24)<=2) slot=(slot+7)%24;
        v.slot = slot;
        const double scrambled = (slot+.26+.21*jitter*scatter)/24.;
        pos = wrap(pos + fracture*(wrap(scrambled-pos+.5)-.5));

        const double base = .005*std::pow(40.,unit(p[VGrain]));
        const bool consonant = n%3!=1;
        const double fragment = consonant ? .008+.012*unit(p[VGrain])
                                          : .035+.045*unit(p[VGrain]);
        const double seconds = lerp(base,fragment,fracture)*(1.+.25*scatter*jitter);
        const int frames = std::clamp(int(seconds*rate+.5),32,v.duration);
        const double overlap = lerp(.58+3.32*unit(p[VDensity]),
                                    .81+1.16*unit(p[VDensity]),fracture);
        double hop = frames / overlap;
        if (n%8==6) hop += fracture*.021*rate;
        v.countdown = int(hop+.5);

        v.reverse += p[VReverse];
        const bool back = v.reverse>=127;
        if (back) v.reverse-=127;
        const double tune = scatter*jitter*2.2 + fracture*shift[n%8];
        const double speed = double(v.sample.rate)/rate * std::exp2(tune/12.);
        const double strength = lerp(1., accents[n%8],shred);
        head->speed = back ? -speed : speed;
        head->pos = pos*v.sample.frames;
        if (seconds>.065 && scatter<.28 && shred<.19)
            head->pos = align(v,head->pos,head->speed,frames);
        head->phase = 0.;
        head->step = 1./frames;
        head->gain = strength * (overlap>2. ? std::sqrt(2./overlap) : 1.);
    }

    static double read(SampleView s, double pos) noexcept {
        if (pos>=s.frames || pos<0.) pos=0.;
        const int i = int(pos);
        const double x = lerp(s.pcm[i],s.pcm[i+1<s.frames ? i+1 : 0],pos-i);
        return std::isfinite(x) ? std::clamp(x,-1.,1.) : 0.;
    }
    double render(Voice& v, const int* p) const noexcept {
        if (v.age % quantum == 0) control(v,p);
        if (v.countdown<=0) launch(v,p);
        --v.countdown;
        double y=0.;
        const double count=v.sample.frames;
        for (auto& h:v.grains) {
            if (h.phase>=1.) continue;
            const double window = .5-.5*tapes.sine(h.phase+.25);
            const double edge = std::min(h.pos,count-h.pos);
            double x = read(v.sample,h.pos);
            const double delta = v.pitch*h.speed;
            // Small aperture when transposing upwards, preserving the user's
            // original bandwidth at unity. Wrap even a one-frame sample safely.
            if (std::abs(delta)>1.25) {
                double next = h.pos+.5*delta;
                if (next>=count || next<0.) next = wrap(next/count)*count;
                x = .5*(x+read(v.sample,next));
            }
            y += x * h.gain * window * std::min(1.,edge*v.feather);
            h.phase += h.step;
            h.pos += delta;
            if (h.pos>=count || h.pos<0.) h.pos = wrap(h.pos/count)*count;
        }
        v.pitch += v.pitchDelta;
        v.tremolo += v.tremoloDelta;
        v.scan = wrap(v.scan+2.*bipolar(p[VScan])*v.sample.rate/(rate*count));
        const double attack=limit(double(v.age)/(v.attackFrames>0.?v.attackFrames:fade));
        const double release=limit(double(v.duration-v.age)/(v.attackFrames>0.?v.releaseFrames:std::min(v.duration/4,fade*6)));
        if(v.attackFrames>0.)y*=1.-(1.-v.sustain)*limit((v.age-v.attackFrames)/v.decayFrames);
        ++v.age;
        return y * v.tremolo * v.gain * attack * release + v.from*(1.-attack);
    }

    void process(Voice& v, Lines& line, const int* p, double& l, double& r) const noexcept {
        if (!v.tail) return;
        auto smooth = [this](double& dest,double value) { dest=clean(dest+slew*(value-dest)); };
        smooth(v.level,unit(p[VLevel]));
        smooth(v.drive,unit(p[VDrive]));
        smooth(v.throat,unit(p[VThroat]));
        smooth(v.metal,unit(p[VMachine]));
        smooth(v.echo,unit(p[VEcho]));
        smooth(v.space,unit(p[VSpace]));
        const double pan = unit(p[VPan])*.25;
        smooth(v.panL,tapes.sine(.25-pan));
        smooth(v.panR,tapes.sine(pan));

        const bool active = v.age<v.duration;
        const double raw = active ? render(v,p) : 0.;
        v.previous=raw;
        const double bp = (v.band+v.g*(raw-v.low))*v.norm;
        const double lp = v.low+v.g*bp;
        v.band=clean(2.*bp-v.band);
        v.low=clean(2.*lp-v.low);
        const double throat = lerp(raw, .41*raw+1.77*v.damp*bp, v.throat);
        v.carrier = wrap(v.carrier+v.ringStep);
        const double ring = tapes.sine(v.carrier+.095*v.metal*tapes.sine(2.*v.carrier));
        const double carrier = lerp(throat,1.42*throat*ring,v.metal);
        const double comb = tap(v,line.comb,rate/319);
        line.comb[v.write]=float(clean(carrier+.67*v.metal*comb));
        const double saturated = soft((carrier+.58*v.metal*comb)*(1.+3.4*v.drive*v.drive));
        v.highPass = clean(v.highPass + (127./rate)*(saturated-v.highPass));
        const double dry = saturated-v.highPass;

        // Cross-fed filtered echoes with separate early reflections. Even at
        // full send, the sum of absolute feedback weights stays below unity.
        const double a = v.echo*tap(v,line.l,delayL);
        const double b = v.echo*tap(v,line.r,delayR);
        const double earlyL = v.space*tap(v,line.r,roomL);
        const double earlyR = v.space*tap(v,line.l,roomR);
        v.memoryL=clean(.6*v.memoryL+.4*(.54*b+.35*earlyL));
        v.memoryR=clean(.6*v.memoryR+.4*(.54*a-.35*earlyR));
        line.l[v.write]=float(dry+v.memoryL);
        line.r[v.write]=float(dry+v.memoryR);
        v.write = (v.write+1)&(delaySize-1);
        if (v.valid<delaySize) ++v.valid;
        const double volume = v.level*limit(double(v.tail)/(8*fade));
        l += volume*.55*soft(1.08*(v.panL*dry+.42*a+.31*earlyL));
        r += volume*.55*soft(1.08*(v.panR*dry+.42*b+.31*earlyR));
        if (!active && --v.tail==0) v=Voice{};
    }

public:
    void reset(int sampleRate) noexcept {
        rate = sampleRate==44100 ? 44100 : 48000;
        fade = rate/500;
        delayL=rate*191/1000; delayR=rate*273/1000;
        roomL=rate*31/1000; roomR=rate*47/1000;
        slew=1./(.004*rate);
        clear();
    }
    void clear() noexcept {
        for(int i=0;i<streamCount;++i){cut(i); strips[i]=Strip{};}
    }
    // A soft mute continues the current phrase until the ramp reaches zero.
    // Hard mutes reject new hits immediately. Neither writes to the patch.
    void transition(int i,bool wasOff,bool nowOff,int frames) noexcept {
        if(wasOff==nowOff)return;
        auto& strip=strips[i];
        if(!strip.increment && wasOff)strip.gate=0.;
        strip.increment=frames>0?1./frames:0.;
    }
    bool fading(int i) const noexcept {return strips[i].increment>0.;}
    int gate(int i) const noexcept {return int(127*strips[i].gate);}
    int meter(int i) const noexcept {return int(127*limit(strips[i].peak*4.));}
    void cut(int i) noexcept { if (i>=0 && i<streamCount) voices[i]=Voice{}; }

    void trigger(int i, const int* p, SampleView source, int semitoneOffset, double gain, int position=0, int duration=0,const Master* settings=nullptr,bool audition=false) noexcept {
        if (i<0 || i>=streamCount || !p) return;
        if (p[VSource]>=0 && p[VSource]<internalTapes) source={tapes.pcm[p[VSource]],tapeSize,tapeRate};
        if (!source.pcm || source.frames<1 || source.rate<8000 || source.rate>192000
            || source.frames>source.rate*8 || !std::isfinite(gain)) { cut(i); return; }
        auto& v=voices[i];
        if (source.pcm!=v.sample.pcm) cut(i);
        if (!v.tail) {
            v.level=unit(p[VLevel]); v.drive=unit(p[VDrive]); v.throat=unit(p[VThroat]);
            v.metal=unit(p[VMachine]); v.echo=unit(p[VEcho]); v.space=unit(p[VSpace]);
            v.panL=tapes.sine(.25-.25*unit(p[VPan]));
            v.panR=tapes.sine(.25*unit(p[VPan]));
        }
        v.sample=source;
        v.audition=audition;
        v.feather=1./std::min(.0015*source.rate,std::max(1.,source.frames/8.));
        for(auto& h:v.grains) h=Grain{};
        v.duration=length(rate,std::clamp(p[VLength]+duration,0,127));
        if(settings){
            const auto* e=settings->value;
            // Keep each articulation proportional on calls shorter than the envelope.
            const double scale=std::min(rate*.001,.88*v.duration/std::max(1,e[AttackMs]+e[DecayMs]+e[ReleaseMs]));
            v.attackFrames=std::max(double(fade),scale*e[AttackMs]);
            v.decayFrames=std::max(1.,scale*e[DecayMs]);
            v.sustain=e[Sustain]*.01;
            v.releaseFrames=std::max(double(fade),scale*e[ReleaseMs]);
        } else v.attackFrames=0.;
        v.age=v.countdown=v.serial=v.reverse=0;
        v.slot=-1;
        v.scan=position/127.;v.flutter=0.;
        v.from=v.previous;
        v.offset=semitoneOffset;
        v.gain=std::clamp(gain,0.,2.);
        v.tail=rate*4;
    }
    void mix(const Devices& d,const int* muted,const double* weight,double& left,double& right) noexcept {
        for(int i=0;i<streamCount;++i){
            auto& s=strips[i];
            const bool off=muted[i] || muted[streamCount];
            if(off && !voices[i].tail && !s.increment)s.gate=0.;
            const double rateStep=s.increment?s.increment:1./(4*fade);
            s.gate=off?std::max(0.,s.gate-rateStep):std::min(1.,s.gate+rateStep);
            if((off && s.gate<1.e-9)||(!off&&s.gate>1.-1.e-9)){
                s.gate=off?0.:1.;s.increment=0.;
            }
            const double target=voices[i].audition?1.:weight[i];
            s.scene=clean(s.scene+(target-s.scene)*(slew*(voices[i].audition?.75:.05)));
            if(off && s.gate==0. && !s.closed){cut(i);s.closed=true;s.peak=0.;}
            if(!off)s.closed=false;
            if(!voices[i].tail){s.peak=0.;continue;}
            double a=0.,b=0.;
            process(voices[i],lines[i],d.voice[i],a,b);
            const double vol=s.gate*s.gate*(3.-2.*s.gate)*s.scene;
            left+=a*vol;right+=b*vol;
            s.peak=std::max(s.peak*(1.-slew*.04),std::max(std::abs(a),std::abs(b))*vol);
        }
    }
};
}

