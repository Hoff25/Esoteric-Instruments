// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include "Profiles.h"
#include <algorithm>
#include <cmath>

namespace callsign {
namespace {
constexpr float tau=6.28318530718f;
float clamp01(float a) {return std::clamp(a,0.f,1.f);}
float mix(float a,float b,float t){return a+(b-a)*t;}
unsigned hashNext(unsigned& x){
    x^=x<<13; x^=x>>17; x^=x<<5; return x;
}
struct Dice {
    unsigned state;
    float u(){return (hashNext(state)>>8)*(1.f/16777216.f);}
    int pick(int n){return int(u()*n);}
};
int draw(const fit::Model& model,int row,int prev,Dice& d){
    int weights[12],sum=0;
    for(int i=0;i<12;++i){
        weights[i]=model.weight[row][i]*26+model.weight[14][i];
        if(row==13||row==12)weights[i]+=model.weight[prev][i]*4;
        sum+=weights[i];
    }
    int z=d.pick(sum);
    for(int i=0;i<12;++i)if((z-=weights[i])<0)return i;
    return 0;
}
float scale(float st){
    constexpr int notes[]={-14,-12,-10,-9,-7,-5,-2,0,2,3,5,7,10,12,14,15,17,19};
    int best=0;
    for(int x:notes)if(std::abs(x-st)<std::abs(best-st))best=x;
    return float(best);
}
// Generate a musical clause from the aggregate accent and transition counts.
// No part of the production library decodes audio or estimates a voice.
void word(Phrase& line,const fit::Model& m,Dice& rng,int n,int id,int base){
    int state=12;
    for(int i=0;i<n;++i){
        state=draw(m,i==n-1?13:state,state,rng);
        const auto& c=m.cell[state];
        auto& g=line.note[line.count++];
        g.begin=float(std::clamp(c[0],.115,.35)); // inter-onset interval, allocated below
        g.len=float(c[1]);g.force=float(c[4]);g.air=float(c[6]);
        g.pitch=base+float(c[2])*.9f;
        g.bend=float(c[3]);g.word=id;
        g.vowel=(int(c[5]*5.0)+state+id+rng.pick(2))%6;
        if(!i){g.force=std::min(1.f,g.force+.16f);g.pitch+=1;}
    }
}
void place(Phrase& p,float space){
    float size=0;
    for(int i=0;i<p.count;++i){
        if(i>0&&p.note[i].word!=p.note[i-1].word)size+=space;
        size+=p.note[i].begin;
    }
    float ratio=.92f/size,t=.009f;
    for(int i=0;i<p.count;++i){
        auto& g=p.note[i];
        if(i>0&&g.word!=p.note[i-1].word)t+=ratio*space;
        const float gap=ratio*g.begin;
        g.begin=t;
        g.len=std::min(gap*.97f,std::max(.60f*gap,ratio*g.len*1.14f));
        t+=gap;
    }
}
void punctuation(Phrase& p){
    auto& last=p.note[p.count-1];
    last.len=std::min(.973f-last.begin,last.len*1.25f);
    last.force=std::max(last.force,.65f);
    last.pitch=p.question?5.f:0.f;
    last.bend=p.question?4.7f:-2.2f;
    if(p.count>2)p.note[p.count-2].pitch=p.question?2.f:3.f;
}
Phrase answer(const Phrase& call,bool question){
    Phrase r;r.voice=1;r.question=question;
    for(int w:{1,0}){
        float origin=2,finish=0;
        for(int i=0;i<call.count;++i)if(call.note[i].word==w){
            origin=std::min(origin,call.note[i].begin);
            finish=std::max(finish,call.note[i].begin+call.note[i].len);
        }
        // Preserve the rhythm inside each word. Interchange the two words.
        float offset=w==1?.009f:.522f;
        float factor=.407f/std::max(.01f,finish-origin);
        for(int i=0;i<call.count;++i)if(call.note[i].word==w){
            auto& out=r.note[r.count++];out=call.note[i];
            out.begin=offset+(out.begin-origin)*factor;out.len*=factor;
            out.bend*=-.65f;
        }
    }
    punctuation(r);return r;
}
float blep(float t,float dt){
    if(t<dt){float z=t/dt;return 2*z-z*z-1;}
    if(t>1-dt){float z=(t-1)/dt;return z*z+2*z+1;}
    return 0;
}
}
Score compose(int preset,unsigned seed) noexcept{
    Score s; s.style=std::clamp(preset,0,int(Count)-1);s.seed=seed;
    Dice dice{(seed+1u)*747796405u+2891336453u};if(!dice.state)dice.state=1936;
    for(int t=0;t<Turns;++t){
        auto& p=s.line[t];
        const bool reply=s.style>=Mirror&&t%2;
        if(s.style==Mirror&&reply){p=answer(s.line[t-1],true);continue;}
        p.voice=s.style==Newsreel||reply;
        const auto& m=p.voice?fit::cinema:fit::radio;
        p.question=(s.style==Chat&&(t==0||t==3||t==6)) || (s.style==Debate&&t%2==1&&t<7);
        int a=3+dice.pick(3),b=3+dice.pick(3);float space=.18f;
        if(s.style==Bulletin){a=3+dice.pick(2);b=5+dice.pick(3);space=.19f;}
        if(s.style==Newsreel){a=4+dice.pick(3);b=3+dice.pick(2);space=.12f;}
        if(s.style==Chat){a=2+dice.pick(3);b=2+dice.pick(2);space=.45f;}
        if(s.style==Debate){a=3+t/2;b=3+dice.pick(2)+t/3;space=.28f-.034f*t;}
        word(p,m,dice,a,0,(t%4==0?4:2));
        word(p,m,dice,b,1,t%2?-1:0);
        if(s.style==Debate&&t){
            // Carry the previous speaker's ending forward as the next opening.
            const auto& prev=s.line[t-1];
            for(int j=0;j<3;++j){
                const auto& g=prev.note[prev.count-3+j];auto& r=p.note[j];
                r.vowel=g.vowel;r.pitch=g.pitch+2;r.bend=-g.bend*.6f;
                r.force=std::max(.7f,g.force);
            }
        }
        if(s.style==Bulletin&&!(t%2)){
            // Recurring station motif.
            for(int j=0;j<3;++j){auto& g=p.note[j];g.pitch=j==0?7.f:j==1?3.f:5.f;g.vowel=j+1;}
        }
        place(p,space);
        punctuation(p);
    }
    return s;
}
float intensity(int style,int t,float heat) noexcept{
    float h=clamp01(heat);
    if(style==Debate)return clamp01(.08f+(float(t)/7.f)*(.25f+.66f*h)+h*.10f);
    return style==Chat?.64f*h:h;
}
float notePitch(const Gesture& g,int v,int style,int t,float heat,float inflection) noexcept{
    const float h=intensity(style,t,heat);
    const float root=(style==Newsreel?45.f:style==Bulletin?50.f:v?57.f:45.f);
    float pitch=g.pitch*(.72f+inflection*.52f);
    return root+mix(scale(pitch),pitch,.48f*inflection)+
        (style==Debate?h*9.f:h*3.f);
}
void Engine::Resonator::tune(float f,float width,float sampleRate) noexcept{
    const float rr=std::exp(-3.14159265f*width/sampleRate);
    a=2*rr*std::cos(tau*std::min(f,sampleRate*.42f)/sampleRate);b=rr*rr;
    c=(1-rr)*2.f*std::sin(tau*std::min(f,sampleRate*.42f)/sampleRate);
}
float Engine::Resonator::process(float v) noexcept{
    float z=c*v+a*x-b*y;y=x;x=z;return z;
}
void Engine::resetClock() noexcept{
    position=0;which=idx=age=total=voice=0;active=false;echoSyllable=false;
    phase=subphase=modphase=drift=pan=panGoal=0;
    low=hiss=prevNoise=lp=band=high=0;
    currentPitch=150;lastPulse=0;noise=score.seed|1u;validHistory=0;echoCursor=0;
    for(auto& f:tract)f=Resonator{};
}
void Engine::fade() noexcept{
    // Fade the last emitted value without touching the old score again.
    tail=int(sr*.006);bleedL=prevL;bleedR=prevR;
}
void Engine::prepare(int rate) noexcept{
    sr=float(std::clamp(rate,8000,384000));
    echoA=std::min(32765,int(.063f*sr));echoB=std::min(32766,int(.079f*sr));
    on=false;tail=0;prevL=prevR=0;resetClock();
}
void Engine::setScore(const Score& s) noexcept{
    if(on)fade();
    score=s;resetClock();
}
void Engine::control(bool play,int bpm,int newHeat,int exp,int color,int vol) noexcept{
    step=std::clamp(bpm,72,180)/(240.*double(sr));
    heat=clamp01(newHeat*.01f);inf=clamp01(exp*.01f);
    rf=clamp01(color*.01f);level=clamp01(vol*.01f);
    if(play!=on){if(!play)fade();resetClock();on=play;if(on){radio=rf;volume=level;}}
}
void Engine::start(const Gesture& g,bool second) noexcept{
    note=g;voice=score.line[which].voice;
    drive=intensity(score.style,which,heat);active=true;age=0;
    echoSyllable=!second&&drive>.65f&&idx%3==2&&g.len/step>sr*.089;
    total=std::max(40,int(g.len/step*(1.-.115*drive)));
    if(echoSyllable)total=int(.43*total);
    if(second)total=int(.52*total);
    auto pitch=notePitch(g,voice,score.style,which,heat,inf);
    cachedTarget=440.f*std::exp2((pitch-69.f+(second?2.f:0.f))/12.f);
    float delta=second?1.5f:std::clamp(g.bend*inf,-5.f,5.f);
    startHz=cachedTarget*std::exp2((-.48f*delta-.45f)/12.f);
    hz=cachedTarget*std::exp2(delta*.75f/12.f);
    panGoal=score.style>=Mirror?(voice?.26f:-.26f):0.f;
    constexpr float vowels[6][3]={{740,1180,2440},{430,1750,2500},{328,870,2230},{370,2170,2840},{570,900,2380},{530,1510,2440}};
    float shape=(voice?(score.style==Newsreel?.91f:1.095f):.98f)*(1.f+.072f*drive);
    const int consonant=(g.vowel+1+(g.word?3:1))%6;
    for(int i=0;i<3;++i){
        freq[i]=vowels[g.vowel][i]*shape; from[i]=vowels[consonant][i]*shape;
        tract[i].tune(from[i],(i==0?100.f:i==1?134.f:185.f)+drive*50.f,sr);
    }
}
void Engine::sample(float& l,float& r) noexcept{
    const auto& line=score.line[which];
    if(idx<line.count&&position>=line.note[idx].begin){start(line.note[idx],false);++idx;}
    if(active&&age>=total){
        if(echoSyllable)start(note,true);
        else active=false;
    }
    const float smooth=std::min(1.f,160.f/sr);
    pan+=smooth*(panGoal-pan);
    radio+=(rf-radio)*smooth;volume+=(level-volume)*smooth;
    const float n=float(int(hashNext(noise)>>9)-4194304)/4194304.f;
    const float air=n-prevNoise;prevNoise=n;
    drift+=4.65f/sr;if(drift>=1)drift-=1;
    float core=0,exciter=0;
    if(active){
        float u=float(age)/total,sec=age/sr;
        if((age&31)==0){
            float open=clamp01(sec*24.f)-.38f*clamp01((u-.61f)*2.8f);
            for(int i=0;i<3;++i)tract[i].tune(mix(from[i],freq[i],open),(i==0?100.f:i==1?134.f:185.f)+drive*50.f,sr);
        }
        const float env=std::min(1.f,sec*330)*clamp01((1-u)*7.f)*(1.f-.45f*u);
        const float glide=1.f+inf*.047f*std::sin(tau*(u-.15f))-.035f*clamp01((u-.8f)*5.f);
        const float tone=mix(startHz,hz,u)*glide+inf*1.25f*std::sin(tau*drift);
        currentPitch+=std::min(1.f,350.f/sr)*(tone-currentPitch);
        float dt=std::min(.14f,currentPitch/sr);
        phase+=dt;if(phase>=1)phase-=1;
        subphase+=dt*.5f;if(subphase>=1)subphase-=1;
        modphase+=dt*(voice?2.002f:2.994f);if(modphase>=1)modphase-=1;
        const float saw=2*phase-1-blep(phase,dt);
        const float toneBody=std::sin(tau*phase+(.16f+.84f*drive)*std::sin(tau*modphase));
        float amp=env*(.53f+.47f*note.force);
        const float breath=clamp01(1.f-sec*25.f)*(.085f+note.air*.82f);
        const float gate=clamp01((sec-.019f*note.air)*100.f);
        const float source=.72f*saw+.13f*toneBody;
        const float bright=std::clamp((source-lastPulse)*sr/6000.f,-3.3f,3.3f);
        lastPulse=source;
        exciter=amp*((.71f*source+.48f*bright)*gate+n*breath);
        core=amp*(gate*(.164f*toneBody+.082f*std::sin(tau*subphase))+.048f*breath*air);
        ++age;
    }
    float body=1.16f*tract[0].process(exciter)+1.06f*tract[1].process(exciter)+.59f*tract[2].process(exciter);
    float raw=core+body;
    // Small receiver: soft saturation, high pass, high frequency loss, and a quiet noise floor on voice only.
    low+=(raw-low)*(1.f-std::exp(-tau*245.f/sr));
    band+=((raw-low)-band)*(1.f-std::exp(-tau*3250.f/sr));
    lp+=(band-lp)*(1.f-std::exp(-tau*3700.f/sr));
    hiss+=smooth*((active?1.f:0.f)-hiss);
    float handset=.76f*std::tanh(2.05f*lp)+.0075f*n*hiss;
    float out=std::tanh(1.68f*mix(raw,handset,radio));
    const auto tap=[&](int i){return validHistory>=i?delay[(echoCursor-i)&32767]:0.f;};
    const float a=tap(echoA),b=tap(echoB);
    delay[echoCursor]=out+.17f*b;
    echoCursor=(echoCursor+1)&32767;validHistory=std::min(32768,validHistory+1);
    float trim=.48f*volume;
    l=trim*((1-pan)*out+.117f*a+.049f*b);
    r=trim*((1+pan)*out+.116f*b+.052f*a);
    position+=step;
    if(position>=1.){position-=1.;idx=0;which=(which+1)%Turns;active=echoSyllable=false;}
}
void Engine::render(float* l,float* r,int n) noexcept{
    for(int i=0;i<n;++i){
        float a=0,b=0;
        if(on)sample(a,b);
        if(tail>0){
            float f=clamp01(float(tail)/(.006f*sr));
            a=mix(a,bleedL,f);b=mix(b,bleedR,f);--tail;
        }
        l[i]=prevL=a;r[i]=prevR=b;
    }
}
}
