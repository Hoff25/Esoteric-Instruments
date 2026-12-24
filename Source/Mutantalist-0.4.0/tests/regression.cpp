#define wWinMain unusedEntry
#include "../platform/windows.cpp"
#undef wWinMain
#include <cstdio>
static short buf[Audio::frames*2]{};
int main(){
    probe=true;
    // In this fixture, route UI invalidations to our own private message window.
    window=CreateWindowExW(0,L"STATIC",L"mutantalist-test",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    if(!window)return 89;
    bank=openWave("data/material.wav");
    patch=example(bank,3);patch.head=10;patch.tail=600;patch.feedback=17;patch.level=39;
    patch.speed=750;patch.lfo[1]={1,20,1};patch.source=2;patch.div=3;
    change(0,6);audio.render(buf);
    bool keep=patch.specimen==6&&patch.speed==750&&patch.feedback==17&&patch.level==39&&
        patch.lfo[1].wave==1&&patch.head==10&&patch.tail==600&&patch.source==2&&patch.div==3;
    printf("%s dial preserves FX, speed, trim, level, clock and LFO\n",keep?"PASS":"FAIL");
    loadFile(L"build\\import-16.wav");audio.render(buf);
    editGrid(222);patch.echo=77;patch.feedback=79;selectPart(0,true);
    for(int i=0;i<16;i++)audio.render(buf);
    int prior=audio.s.texture.valid;
    selectPart(1,true);audio.render(buf);
    bool carry=audio.s.texture.valid==prior+Audio::frames;
    printf("%s echo survives same recording retrigger, valid samples %d -> %d\n",carry?"PASS":"FAIL",prior,audio.s.texture.valid);
    press(18);audio.render(buf);
    bool stop=audio.s.texture.valid==0;
    printf("%s echo clears at Stop\n",stop?"PASS":"FAIL");
    auto synth=std::make_unique<Engine>();
    std::vector<Frame> s(SR*2);
    for(int j=0;j<int(s.size());j++)s[j].l=s[j].r=float(.46*std::sin(TAU*234*j/SR));
    Patch q;q.data=s.data();q.cuts.grid(1,int(s.size()));q.subOn=1;q.bass=100;q.bassHz=0;
    setLivePatch(*synth,q);bang(*synth);
    double bias=0;
    for(int i=0;i<2*SR;i++)bias+=process(*synth).l/(2*SR);
    bool dc=std::abs(bias)<.005;
    printf("%s sub -1 on two-second clips is DC clean (mean %.6f)\n",dc?"PASS":"FAIL",bias);
    press(221);
    patch.feedback=26;patch.head=185;patch.tail=654;patch.lfo[0]={1,10,57};
    press(136);press(229);audio.render(buf);
    bool recall=patch.menu==1&&patch.feedback==26&&patch.head==185&&patch.tail==654&&patch.cuts.count==1&&patch.lfo[0].wave==1;
    printf("%s My Sample while already editing retains current cuts, trim, feedback, modulation\n",recall?"PASS":"FAIL");
    Patch single=patch;single.cuts.grid(1,SR);single.specimen=0;
    bool guards=knobFraction(0,single)==0.&&std::isfinite(knobFraction(0,single));
    printf("%s single-region live dial avoids zero division (runtime check)\n",guards?"PASS":"FAIL");
    double worst=0;
    q.loop=0;q.bassHz=41;q.level=89;q.subOn=1;q.bass=100;
    for(int tune:{0,41})for(int speed:{250,750,1000,1500})for(int fall:{79,200,461,557,720,971}){
        silence(*synth);q.bassHz=tune;q.speed=speed;q.tail=fall;setLivePatch(*synth,q);bang(*synth);
        Frame last{};while(synth->v.active)last=process(*synth);
        Frame after=process(*synth);
        worst=std::max(worst,double(std::abs(last.l-after.l)));
    }
    bool tail=worst<.018;
    printf("%s tuned and locked bass one-shot worst jump at end of 48 trims %.8f\n",tail?"PASS":"FAIL",worst);
    DestroyWindow(window);
    return keep&&carry&&stop&&dc&&recall&&guards&&tail?0:1;
}
