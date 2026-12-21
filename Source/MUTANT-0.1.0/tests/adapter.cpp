// Feed the Windows boundary without requesting microphone or MIDI access.
#define wWinMain unusedEntry
#include "../platform/windows.cpp"
#undef wWinMain
#include <cassert>
int main(){
    short buf[Audio::frames*2]{};
    Patch p;p.source=3;p.run=1;p.loop=1;p.div=0;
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
