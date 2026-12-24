#include "../ports/player.h"
#define API(name) extern "C" __attribute__((export_name(#name)))
static Player voice;
static Patch nextPatch;
static Frame library[96*SR], imported[180*SR];
static float left[2048],right[2048],input[2048];
static int16_t mono[96*SR];
static float info[8];
static unsigned serial;
static Frame release;
static int fade;
API(bankBuffer) int16_t* bankBuffer(){return mono;}
API(init) void init(int seed){
    for(int i=0;i<96*SR;i++)library[i]={mono[i]/32768.f,mono[i]/32768.f};
    voice.engine.eventSeed=seed>0?seed:739313;
}
API(inputBuffer) float* inputBuffer(){return input;}
API(leftBuffer) float* leftBuffer(){return left;}
API(rightBuffer) float* rightBuffer(){return right;}
API(reading) float* reading(){return info;}
API(sampleBuffer) Frame* sampleBuffer(){return imported;}
API(packet) Patch* packet(){return &nextPatch;}
API(send) void send(int action,int user,unsigned generation){
    auto& e=voice.engine;
    nextPatch.data=user?imported:library;
    if(action==18||e.p.data!=nextPatch.data||action==120){
        if(e.started||e.drums.kickAge){release=e.last;fade=80;}
        silence(e);voice.mod={};
    }
    voice.settings=nextPatch;voice.update();
    if(action==17||(action==120&&nextPatch.run&&!nextPatch.source))bang(e);
    if(action==33)manualHit(e);
    serial=generation;
}
API(clockIn) void clockIn(int code){midi(voice.engine,code);}
API(audio) void audio(int n,int pulseConnected){
    Engine& e=voice.engine;
    for(int i=0;i<n;++i){
        voice.refresh();
        if(pulseConnected&&e.armed&&e.source==3)pulse(e,input[i],voice.settings.threshold);
        Frame f=process(e);
        if(fade){
            float w=fade--/80.f;
            f.l+=(release.l-f.l)*w;f.r+=(release.r-f.r)*w;
        }
        left[i]=f.l;right[i]=f.r;
    }
    auto word=voice.display();
    for(int j=0;j<4;j++)info[j]=float((word>>(16*j))&65535)/65536;
    info[4]=float(serial&65535)/65536;info[5]=-0.5f;
}
