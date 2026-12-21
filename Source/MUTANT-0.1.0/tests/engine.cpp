#include "../core/engine.h"
#include "../build/data.h"
#include <cstdio>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <cstring>

static void selected(Engine& s,Patch p,int id,int rate=48000){
    p.bank=id<8?0:id<24?1:2;
    configure(s,p,lengths[id],offsets[id],rate);
}
static void slow(){
    Engine s;Patch p;
    p.speed=1;p.loop=1;p.color=0;selected(s,p,24);bang(s);
    for(int k=0;k<48000;k++)sample(s,pcm);
    printf("AM phase after one second at 0.01x = %u\n",s.v.phase);fflush(stdout);
    if(s.v.phase<2400 || s.v.phase>2520)std::exit(11);
}
static void checks(){
    Engine s;Patch p;
    selected(s,p,0);assert(!s.v.active);bang(s);
    int count=0;while(s.v.active){sample(s,pcm);count++;assert(count<50000);}
    assert(std::abs(count-47930)<12);
    p.loop=1;p.tail=0;p.head=1000;p.speed=300;selected(s,p,7);bang(s);
    assert(s.v.end-s.v.first==10 && s.v.end==lengths[7]);
    for(int k=0;k<50000;k++){
        sample(s,pcm);
        assert((s.v.pos>>14)<s.v.end && (s.v.pos>>14)>=s.v.first);
    }
    selected(s,p,33);assert((s.v.pos>>14)==s.v.first&&s.v.end==226);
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
    assert(shape(1,240,32,0)==-112);assert(shape(2,250,0,16384)==122);
    assert(shape(2,7,0,32768)==-115);
    puts("PASS one-shot duration, 10-cell window, 226-cell table, hot swap, Bang, loop, source release, MIDI clock/transport/timeout, pulse hysteresis/division/timeout, internal, disarm, MSG vectors");
}
static void reference(){
    FILE* out=nullptr;fopen_s(&out,"build/reference.raw","wb");assert(out);
    for(int id=0;id<47;id++)for(int rate:{44100,48000,96000}){
        Engine s;Patch p;
        p.loop=1;p.speed=127;p.color=73;p.head=145;p.tail=720;
        selected(s,p,id,rate);bang(s);int peak=0;
        for(int i=0;i<8192;i++){
            if(i==2048){p.speed=300;p.tail=0;selected(s,p,id,rate);}
            if(i==4096){p.head=1000;selected(s,p,id,rate);bang(s);}
            if(i==6144){p.speed=1;p.color=0;selected(s,p,id,rate);}
            assert((s.v.pos>>14)<s.v.end);
            double y=sample(s,pcm);assert(std::abs(y)<=.92);
            short v=short(y*32767);peak=std::max(peak,std::abs(int(v)));fwrite(&v,2,1,out);
        }
        assert(peak>10);
    }
    fclose(out);puts("PASS 47 sources x 3 rates x 8192 samples, bounded and non-silent");
}
int main(int argc,char** argv){
    slow();if(argc>1&&strcmp(argv[1],"slow")==0)return 0;
    checks();reference();
}
