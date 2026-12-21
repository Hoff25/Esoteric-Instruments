#include "../core/engine.h"
#include "../build/data.h"
#include <cstdio>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <cstring>

static void selected(Engine& s,Patch p,int id,int rate=48000){
    configure(s,p,lengths[id],offsets[id],rate);
}
static void slow(){
    Engine s;Patch p;
    p.speed=10;p.loop=1;p.color=0;selected(s,p,0);bang(s);
    for(int k=0;k<48000;k++)sample(s,pcm);
    printf("AM phase after one second at 0.01x = %u\n",s.v.phase);fflush(stdout);
    if(s.v.phase<2400 || s.v.phase>2520)std::exit(11);
}
static void checks(){
    Engine s;Patch p;
    p.loop=0;selected(s,p,0);assert(!s.v.active);bang(s);
    int count=0;while(s.v.active){sample(s,pcm);count++;assert(count<50000);}
    assert(count==698);
    p.loop=1;p.tail=0;p.head=1000;p.speed=1500;selected(s,p,7);bang(s);
    assert(s.v.end-s.v.first==10 && s.v.end==lengths[7]);
    for(int k=0;k<50000;k++){
        sample(s,pcm);
        assert((s.v.pos>>14)<s.v.end && (s.v.pos>>14)>=s.v.first);
    }
    selected(s,p,9);assert((s.v.pos>>14)==s.v.first&&s.v.end==226);
    for(int k=0;k<10000;k++)sample(s,pcm);
    bang(s);assert((s.v.pos>>14)==s.v.first);
    p.source=2;p.run=1;p.div=2;selected(s,p,1);assert(!s.v.active);
    int n=s.hits;
    midi(s,250);for(int k=0;k<24;k++)midi(s,248);
    assert(s.hits==n+4);midi(s,252);assert(!s.v.active);
    midi(s,248);assert(!s.v.active);midi(s,251);midi(s,248);assert(s.v.active);
    midi(s,242);assert(!s.v.active);midi(s,250);midi(s,248);
    for(int k=0;k<48000;k++)sample(s,pcm);
    assert(!s.v.active);
    p.source=3;p.div=1;selected(s,p,2);n=s.hits;
    for(int k=0;k<48000;k++) {
        int ph=k%12000;double x=ph==5?0:ph<1600?.36:.04;
        pulse(s,x,20);sample(s,pcm);
    }
    assert(s.hits==n+2);
    for(int k=0;k<4*48000;k++)sample(s,pcm);
    assert(!s.v.active);
    p.source=1;p.bpm=150;p.div=2;selected(s,p,0);
    n=s.hits;for(int k=0;k<48000;k++)sample(s,pcm);assert(s.hits-n==10);
    p.run=0;selected(s,p,0);assert(!s.v.active&&sample(s,pcm)==0);
    assert(shape(250,16384)==122);
    assert(shape(7,32768)==-115);
    puts("PASS one-shot duration, 10-cell window, 226-cell table, hot swap, Bang, loop, source release, MIDI clock/transport/timeout, pulse hysteresis/division/timeout, internal, disarm, MSG vectors");
}
static void wtChecks(){
    for(int rate:{44100,48000,96000}){
        Engine s;Patch p;
        p.speed=1;p.color=0;selected(s,p,23,rate);bang(s);
        for(int i=0;i<rate;i++)sample(s,pcm);
        assert(std::abs(s.v.pos/16384.0-16.384)<.0001 && s.v.phase==255);
        p.speed=2000;selected(s,p,23,rate);
        assert(s.v.delta==std::floor(268435456.0*1.5/rate+.5));
        p.speed=-1;selected(s,p,23,rate);
        assert(s.v.delta==0);
    }
    puts("PASS 0.001x advances 16.384 cells in 1s, 0 to 1.5 engine clamp at 3 rates");
    for(int id:{0,9,23,31})for(int tail:{0,1000}){
        Engine s;Patch p;
        p.tail=tail;p.subOn=1;
        selected(s,p,id,16384);bang(s);
        int n=s.v.end-s.v.first;
        double first[238]{};
        for(int i=0;i<4*n;i++){
            double b=bassWave(s.v);
            if(i<n)first[i]=b;
            assert(std::abs(b-(i/n%2?-1:1)*first[i%n])<1e-12);
            if(i==n/2)assert(b>.99);
            sample(s,pcm);
        }
        assert(s.v.cycles==4);bang(s);assert(s.v.cycles==0 && bassWave(s.v)==0);
        for(int ratio=0;ratio<9;ratio++){
            p.lockOn=1;p.ratio=ratio;selected(s,p,id,16384);bang(s);
            int period=ratioBottom(ratio)*n;
            int seq[238*8]{};
            for(int i=0;i<period*3;i++){
                int v=readLane(s.v,pcm,s.offset);
                if (i<period)seq[i]=v;
                else assert(v==seq[i%period]);
            }
        }
    }
    puts("PASS sub has opposite halves, one cycle per two loops and deterministic retrigger. Nine ratios repeat for short, 226 and 238 cell loops");
    for(int fx:{0,1,2})for(int sub:{0,1}){
        Patch p;Engine s,plain;
        p.level=100;p.sweep=2;p.mix=100;p.effect=fx;p.subOn=sub;p.subLevel=100;
        selected(s,p,30);bang(s);
        Patch ref;ref.level=100;selected(plain,ref,30);bang(plain);
        double diff=0;
        for(int i=0;i<48000;i++){
            double y=sample(s,pcm);
            assert(std::isfinite(y)&&std::abs(y)<=.92);
            diff+=std::abs(y-sample(plain,pcm));
        }
        assert(fx||sub ? diff>50 : diff==0);
        auto pos=s.v.pos;auto phase=s.v.phase;p.speed=0;selected(s,p,30);
        for(int i=0;i<9600;i++){
            double y=sample(s,pcm);if(i>=480)assert(y==0);
        }
        assert(s.v.pos==pos && s.v.phase==phase && s.v.active && !s.filled);
        p.speed=732;selected(s,p,30);sample(s,pcm);assert(s.v.pos!=pos);
        for(int i=0;i<3000;i++)sample(s,pcm);
        silence(s);
        for(int i=0;i<12000;i++)assert(sample(s,pcm)==0);
        bang(s);for(int i=0;i<4096;i++)sample(s,pcm);
        p.source=2;selected(s,p,30);
        for(int i=0;i<4096;i++)assert(sample(s,pcm)==0);
    }
    for(int fx:{1,2}){
        Patch p;Engine s,ref;
        p.effect=fx;p.mix=0;selected(s,p,29);bang(s);
        p.effect=0;selected(ref,p,29);bang(ref);
        for(int i=0;i<5000;i++)assert(sample(s,pcm)==sample(ref,pcm));
        p.effect=fx;p.mix=65;selected(s,p,29);
        for(int i=0;i<8000;i++)sample(s,pcm);
        assert(s.filled==2048);
        p.effect=0;selected(s,p,29);
        for(int i=0;i<8000;i++)sample(s,pcm);
        assert(s.filled==0 && s.feedback==0 && s.flange==0 && s.phaser==0);
        for(double pole:s.poles)assert(pole==0);
    }
    puts("PASS both effect bypasses match dry at zero mix, and clear delay and filter memory after fade");
    puts("PASS sub and both effects alter dry signal independently, bounded output, 0x fade/hold/resume, Stop and source clear tails");
}
static void reference(){
    FILE* out=nullptr;fopen_s(&out,"build/reference.raw","wb");assert(out);
    for(int id=0;id<32;id++)for(int rate:{44100,48000,96000}){
        Engine s;Patch p;
        p.loop=1;p.speed=1270;p.color=73;p.head=145;p.tail=720;
        selected(s,p,id,rate);bang(s);int peak=0;
        for(int i=0;i<8192;i++){
            if(i==2048){p.speed=1500;p.tail=0;p.subOn=1;p.effect=1;selected(s,p,id,rate);}
            if(i==4096){p.head=1000;p.effect=2;p.lockOn=1;p.ratio=id%9;selected(s,p,id,rate);bang(s);}
            if(i==6144){p.speed=1;p.color=0;p.lockOn=0;selected(s,p,id,rate);}
            if(i==7168){p.speed=0;selected(s,p,id,rate);}
            if(i==7680){p.speed=719;selected(s,p,id,rate);}
            assert((s.v.pos>>14)<s.v.end);
            double y=sample(s,pcm);assert(std::abs(y)<=.92);
            short v=short(y*32767);peak=std::max(peak,std::abs(int(v)));fwrite(&v,2,1,out);
        }
        assert(peak>10);
    }
    fclose(out);puts("PASS 32 sources x 3 rates x 8192 samples, bounded and non-silent");
}
int main(int argc,char** argv){
    slow();if(argc>1&&strcmp(argv[1],"slow")==0)return 0;
    checks();wtChecks();reference();
}
