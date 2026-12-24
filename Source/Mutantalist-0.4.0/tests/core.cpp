#include "../core/examples.h"
#include "../core/slicer.h"
#include "../core/modulation.h"
#include <cassert>
#include <cstdio>
static void imports(){
    for(int bits:{8,16,24,32,33}){
        Clip c=openWave("build/import-"+std::to_string(bits)+".wav");
        assert(c.size()==SR);
        double error=0;
        for(int j=0;j<c.size();j++){
            auto a=c.pcm[j];assert(std::isfinite(a.l)&&std::isfinite(a.r));
            if(j<30||j>=SR-30)continue;
            double target=.63*std::sin(TAU*j*440/SR);
            error+=std::abs(a.l-target)+std::abs(a.r-target*((bits==8||bits==24)?1:-.5));
        }
        printf("format %d sample error %.7f\n",bits,error/SR);
        assert(error/SR<(bits==8?.012:.001));
        saveCut("build/export.wav",c.pcm.data()+333,12221);
        Clip d=openWave("build/export.wav");assert(d.size()==12221);
        for(int j=0;j<d.size();j++){
            assert(std::abs(c.pcm[j+333].l-d.pcm[j].l)<.00006);
            assert(std::abs(c.pcm[j+333].r-d.pcm[j].r)<.00006);
        }
    }
    std::ifstream in("build/import-16.wav",std::ios::binary);
    std::vector<uint8_t> v((std::istreambuf_iterator<char>(in)),{});
    for(size_t n=0;n<v.size();n+=509){
        bool failed=false;try{loadWave(v.data(),n);}catch(const std::runtime_error&){failed=true;}
        assert(failed);
    }
    for(int j:{0,8,16,22+8,22+10,22+14,22+20,22+22,22+28}){
        auto t=v;t[j]=255;
        bool failed=false;try{loadWave(t.data(),t.size());}catch(const std::runtime_error&){failed=true;}
        if(!failed)printf("Malformed header offset %d accepted\n",j);
        assert(failed);
    }
    puts("PASS WAV imports, export round trip, truncated files, malformed headers");
}
static void slicer(){
    Clip c;c.pcm.resize(SR*2);
    for(int k=0;k<8;k++)for(int j=0;j<2400;j++){
        float x=float(std::sin(TAU*371*j/SR)*std::exp(-j/500.));
        c.pcm[k*12000+j]={x,x};
    }
    auto q=autoSlice(c);printf("8 onsets found %d\n",q.count);
    assert(q.count==8);
    for(int j=0;j<8;j++)assert(std::abs(q.at[j]-12000*j)<98);
    for(int n:{10,11,20,27,370,2089,96000,8100000}){
        Slices a;a.grid(32,n);assert(a.count==std::min(n/10,32));
        for(int j=1;j<a.count;j++){
            a.move(j,0);a.move(j,n);
            assert(a.at[j]-a.at[j-1]>=10&&a.at[j+1]-a.at[j]>=10);
        }
        while(a.count>1)a.erase(1);
        assert(a.at[0]==0&&a.at[1]==n&&a.find(n-1)==0);
        for(int j=1;j<34;j++){int r=a.add(10*j);assert((r>0)==(j<32&&n>=10*(j+1)));}
    }
    auto reel=openWave("data/material.wav");
    assert(reel.cues.count==12&&reel.size()==96*SR);
    for(int i=0;i<12;i++)assert(reel.cues.at[i]==i*SR*8);
    puts("PASS 8 hit auto slice, limits, 10-frame minimum, 32 markers, drag/join and matching cue set");
}
static void effects(){
    auto t=std::make_unique<Texture>();
    Patch p;p.echo=100;p.delayMs=100;p.feedback=100;p.filter=95;
    double echo1=0,echo2=0,tail=0;
    for(int i=0;i<20*SR;i++){
        auto a=t->tick(i==0?.58:0.,i==0?.58:0.,p);
        assert(std::isfinite(a.l)&&std::isfinite(a.r));
        if(i>0&&i<4800)assert(!a.l&&!a.r);
        if(i==4800)echo1=a.l;
        if(i==9600)echo2=a.r;
        if(i>19*SR)tail+=a.l*a.l+a.r*a.r;
    }
    printf("delay, cross echo, tail %.6f %.6f %.9f\n",echo1,echo2,tail);
    assert(echo1>.1&&echo2>.05&&tail<.00005);
    t->reset();p.feedback=0;
    for(int i=0;i<14400;i++){
        auto a=t->tick(i==0?.58:0.,i==0?.58:0.,p);
        if(i>=9600)assert(std::abs(a.r)<1e-6);
    }
    p.echo=0;p.grain=100;p.density=72;p.grainSize=130;p.spray=46;p.pitch=-7;
    double energy=0,delta=0;
    std::vector<Frame> forward;
    for(int r:{0,100}){
        t->reset();p.rev=r;
        for(int i=0;i<SR;i++){
            double x=.33*std::sin(i*.18);
            auto z=t->tick(x,x,p);
            if(!r){forward.push_back(z);energy+=std::abs(z.l-z.r);}
            else delta+=std::abs(z.r-forward[i].r);
        }
    }
    assert(energy>25&&delta>25);
    printf("PASS feedback decay, exact first arrival, stereo grain difference %.3f, reverse difference %.3f\n",energy,delta);
}
static void transport(){
    auto c=openWave("build/import-24.wav");
    auto s=std::make_unique<Engine>();Patch p;p.cuts=c.cues;p.data=c.pcm.data();p.source=2;p.run=1;p.div=2;
    setLivePatch(*s,p);midi(*s,250);
    for(int i=0;i<24;i++)midi(*s,248);
    assert(s->hits==4&&s->v.active);
    midi(*s,252);assert(!s->v.active&&!s->transport);
    midi(*s,248);assert(s->hits==4);
    midi(*s,251);midi(*s,248);assert(s->hits==5);
    midi(*s,242);assert(!s->v.active);
    p.source=3;p.div=1;setLivePatch(*s,p);
    for(int i=0;i<12;i++){pulse(*s,.8,20);for(int j=0;j<500;j++)pulse(*s,.0,20);}
    assert(s->hits==11);
    for(int i=0;i<SR*4;i++)process(*s);
    assert(!s->v.active);
    p.source=0;p.loop=0;p.speed=1000;p.cuts.grid(8,SR);p.head=1000;
    setLivePatch(*s,p);bang(*s);
    for(int i=0;i<10;i++){assert(s->v.active);process(*s);}
    assert(!s->v.active);
    p.loop=1;p.head=0;setLivePatch(*s,p);bang(*s);
    for(int i=0;i<800;i++)process(*s);
    p.speed=0;setLivePatch(*s,p);
    auto pos=s->v.pos;for(int i=0;i<1000;i++)process(*s);
    assert(s->v.pos==pos&&!s->last.l&&!s->last.r);
    manualHit(*s);double total=0;for(int i=0;i<2000;i++)total+=std::abs(process(*s).l);
    assert(total>40);
    silence(*s);
    for(int i=0;i<1000;i++){auto a=process(*s);assert(!a.l&&!a.r);}
    puts("PASS free, 10-frame one-shot, paused transport and kick, MIDI PPQN and stop, pulse division and timeouts");
}
static void stress(){
    auto c=openWave("build/import-24.wav");
    auto s=std::make_unique<Engine>();Patch p;p.cuts.grid(32,SR);p.data=c.pcm.data();
    p.echo=100;p.feedback=100;p.grain=100;p.spray=100;p.grainSize=210;p.density=100;
    p.subOn=1;p.bass=100;p.level=100;p.motion=100;p.regen=100;p.sweep=2;
    for(int j=0;j<25;j++){
        p.effect=j/5+1;p.effectB=j%5+1;p.pitch=j%2?24:-24;p.rev=(j%3)*50;
        p.delayMs=j%2?1200:8;p.ring=j*4;
        Modulation m;
        for(int i=0;i<4;i++)p.lfo[i]={1+(j+i)%7,2000-173*i,100};
        p.speed=750;p.head=500;p.tail=500;p.specimen=15;
        m.assign(p);setLivePatch(*s,p);bang(*s);
        for(int k=0;k<SR;k++){
            if(k%16==0){
                auto q=m.current(p,SR);setLivePatch(*s,q);m.advance(p,16,SR);
                assert(s->offset==q.cuts.at[q.specimen]);
                assert(s->v.end<=q.length()&&s->v.end-s->v.first>=10);
            }
            auto a=process(*s);
            assert(std::isfinite(a.l)&&std::isfinite(a.r)&&std::abs(a.l)<.921&&std::abs(a.r)<.921);
            assert(s->v.pos>=s->v.first&&s->v.pos<s->v.end);
        }
    }
    puts("PASS all 25 FX pairs, max delay feedback, four LFOs, moving cuts and grain extremes over 1.2M stereo frames");
}
int main(){setvbuf(stdout,nullptr,_IONBF,0);imports();slicer();effects();transport();stress();}
