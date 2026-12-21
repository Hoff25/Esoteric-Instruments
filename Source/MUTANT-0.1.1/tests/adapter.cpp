// Feed the Windows boundary without requesting microphone or MIDI access.
#define wWinMain unusedEntry
#include "../platform/windows.cpp"
#undef wWinMain
#include <cassert>
int main(){
    short buf[Audio::frames*2]{};
    Patch p;
    assert(hi(0,p)==31&&lo(1,p)==0&&hi(1,p)==1500);
    assert(valueName(1,p)=="1.000x");
    for(int i=0;i<=1500;i++)assert(speedAt(speedPosition(i))==i);
    assert(speedPosition(1000)==800 && speedPosition(200)==400);
    assert(dragVal(1,1000,1,true,p)==1001);
    assert(hit(99,180,p)==6 && hit(214,180,p)==7 && hit(352,180,p)==8);
    assert(hit(885,495,p)==23);
    for(int i=20;i<=22;i++){
        int x=56+(i-20)*242;
        assert(hit(x,501,p)==i && slideVal(i,x,p)==lo(i,p) && slideVal(i,x+209,p)==hi(i,p));
    }
    choose(24,p);assert(slot(p)==23 && waveName(slot(p))=="HOLLOW");
    choose(32,p);assert(slot(p)==31 && waveName(slot(p))=="COIL");
    choose(6,p);choose(7,p);choose(8,p);choose(23,p);
    assert(p.effect==2 && p.subOn==1 && p.lockOn==1 && slot(p)==31);
    assert(valueName(4,p)=="1 : 1");
    choose(8,p);assert(p.effect==0);
    puts("PASS native control map, all 1501 speed values, shortcut range, sub, FX selection, lock and slider limits");
    p=Patch{};p.subOn=1;p.effect=2;p.source=3;p.run=1;p.loop=1;p.div=0;
    audio.commands.push({p,15,1});
    Audio::Capture in;
    in.data[2]=21000;
    audio.incoming.push(in);audio.render(buf);
    assert(audio.s.hits==0); // capture from earlier activation
    in.generation=1;
    in.data[2]=0;in.data[3]=32000;
    audio.incoming.push(in);audio.render(buf);
    assert(audio.s.hits==0); // right channel
    in.data[3]=0;in.data[66]=25000;in.data[68]=25000;
    audio.incoming.push(in);audio.render(buf);
    assert(audio.s.hits==1&&audio.s.v.active);
    for(int k=0;k<33;k++)assert(buf[k*2]==0);
    assert(buf[66]!=0&&buf[66]==buf[67]);
    p.source=2;audio.commands.push({p,15,2});
    midiReceived(nullptr,MIM_DATA,1,248,0);
    audio.render(buf);assert(!audio.s.v.active);
    midiReceived(nullptr,MIM_DATA,2,250,0);
    for(int k=0;k<24;k++)midiReceived(nullptr,MIM_DATA,2,248,0);
    audio.render(buf);assert(audio.s.hits==2);
    midiReceived(nullptr,MIM_DATA,2,252,0);
    audio.render(buf);assert(!audio.s.v.active);
    for(auto x:buf)assert(x==0);
    midiReceived(nullptr,MIM_DATA,2,250,0);
    midiReceived(nullptr,MIM_DATA,2,248,0);
    audio.render(buf);assert(audio.s.v.active);
    midiReceived(nullptr,MIM_DATA,2,255,0);
    audio.render(buf);
    if(audio.s.v.active){puts("FAIL MIDI System Reset left a Windows loop sounding");return 9;}
    puts("PASS native MIDI System Reset");
    for(int i=0;i<270;i++)midiReceived(nullptr,MIM_DATA,2,248,0);
    audio.render(buf);assert(!audio.s.armed&&audio.failed);
    puts("PASS native input generation, channel 1, pulse offset and retrigger, MIDI callback division, stop, overflow fail-silent");
}
