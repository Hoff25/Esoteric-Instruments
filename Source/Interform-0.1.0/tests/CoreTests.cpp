#include "Engine.h"
#include <cstdio>
#include <vector>
#include <cstdlib>
using namespace inter;
int errors=0;
void check(bool good,const char* msg){std::printf("%s  %s\n",good?"PASS":"FAIL",msg);if(!good)++errors;}
Stereo diff(Stereo a,Stereo b){return a+b*(-1);}
Stereo signal(int i,int p){
    // Deterministic broadband and periodic test components with independent stereo content.
    float noise=(float((unsigned(i*17+p)*2654435761u)>>16)/65536.f-.5f)*.03f;
    float mod=(i%(p*26)<p*7)?1.f:.25f;
    return {mod*(.14f*std::sin(float(i)*6.283185f/p)+noise),
            mod*(.12f*std::cos(float(i)*10.f/p)-noise)};
}
using Samples=std::vector<Stereo>;
Samples run(Params p,int n=15000,int rate=48000,int block=113){
    Engine e;e.prepare(rate);Samples r(n);
    for(int i=0;i<n;++i){if(i%block==0)e.set(p);r[i]=e.tick(signal(i,83),signal(i,31));}
    return r;
}
double distance(const Samples& a,const Samples& b){
    double sum=0;for(size_t i=4000;i<a.size();i++){auto c=diff(a[i],b[i]);sum+=c.l*c.l+c.r*c.r;}return std::sqrt(sum/a.size());
}
int main(){
    for(int m=0;m<5;m++){
        Params p;p[Mode]=float(m);int d=delay(m);
        std::printf("Mode %d\n",m);
        bool latency=true,corners=true,silent=true;
        for(int sr:{44100,48000,88200,96000,176400,192000}){
            Engine e;e.prepare(sr);p[X]=p[Y]=0;e.set(p);
            int onset=-1;
            for(int i=0;i<d+200;i++){
                auto o=e.tick({i==0?1.f:0.f,0},{});
                if(onset<0 && o.peak()>.01f)onset=i;
            }
            latency&=onset==d && e.latency()==d;
            e.reset();e.set(p);for(int i=0;i<4096;i++)silent&=e.tick({},{}).peak()==0;
        }
        check(latency,"impulse delay at six sample rates");check(silent,"reset and silence");
        for(int corner=0;corner<4;corner++){
            p[X]=(corner&1)*100.f;p[Y]=(corner>>1)*100.f;
            auto out=run(p,8000);int per=corner==0||corner==3?83:31;
            for(int i=d;i<8000;++i)corners&=diff(out[i],signal(i-d,per)).peak()<.00003f;
        }
        check(corners,"four neutral corners recover stereo sources");
        p[Y]=50;p[X]=0;auto l=run(p);p[X]=100;auto r=run(p);
        p[X]=50;p[Y]=0;auto dry=run(p);
        std::printf("Directional RMS %.6f, vs blend %.6f %.6f\n",distance(l,r),distance(l,dry),distance(r,dry));
        check(distance(l,r)>.004 && distance(l,dry)>.003 && distance(r,dry)>.003,"different directional transformations");
        p[X]=0;p[Y]=50;check(distance(run(p,15000,48000,1),l)==0,"partition independent");
        for(auto f:{Sense,Detail,Formant}){auto q=p;q[f]=spec[f].hi;check(distance(run(q),l)>.0001,spec[f].name);}
        p[Y]=0;p[Formant]=7;check(distance(run(p),run(Params{}))>0 && distance(run(p),[&]{auto q=p;q[Formant]=0;return run(q);}())>.001,"formants at a corner");
        p[Room]=85;p[DryA]=-5;p[DryB]=-9;
        for(int s=1;s<=3;s++){
            p[Monitor]=float(s);auto o=run(p);float worst=0;
            for(int i=d;i<12000;i++)worst=std::max(worst,diff(o[i],signal(i-d,s==2?31:83)).peak());
            check(worst<.00001f,s==1?"Solo A dry":s==2?"Solo B dry":"bypass returns A");
        }
        p[Monitor]=0;p[Wet]=-90;p[DryB]=-90;p[DryA]=0;auto wet=run(p);
        p[Room]=0;check(distance(wet,run(p))>.001,"post-mixer room on dry A");
        p[Align]=1;auto aligned=run(p);check(diff(aligned[2*d+77],signal(77,83)).peak()<.00001f,"Align offsets A by one engine delay");
    }
    Params p;p[Detail]=0;p[Y]=50;
    Engine e;e.prepare(48000);e.set(p);float early=0,late=0;
    for(int i=0;i<26000;i++){
        auto o=e.tick(signal(i,83),i<11000?Stereo{}:signal(i,31));
        if(i>6000 && i<10000)early+=o.peak();
        if(i>19000 && i<23000)late+=o.peak();
    }
    check(early<.005f && late>1,"minimum Classic transfers amplitude from B to A");
    bool sane=true;
    for(int j=0;j<20;j++){
        p[Mode]=float(j%5);p[Formant]=j%2?12.f:-12.f;p[Room]=100;p[Size]=100;
        e.set(p);for(int i=0;i<6000;i++){
            auto s=e.tick(signal(i,19),signal(i,107)*.001f);
            sane&=std::isfinite(s.l)&&std::isfinite(s.r)&&s.peak()<5;
        }
        sane&=e.latency()==delay(j%5);
    }
    check(sane,"switch modes under unequal sustained input");
    return errors?1:0;
}
