#define wWinMain unusedEntry
#include "../platform/windows.cpp"
#undef wWinMain
#include <cassert>
int main(){
    bank=openWave("data/material.wav");assert(bank.cues.count==12);
    Patch q=example(bank,0);
    for(int j=0;j<7;j++){
        int id=hit(nx[j]+nw[j]/2,225,q);assert(id==130+j);choose(id,q);assert(q.menu==j);
    }
    assert(hit(891,226,q)==120&&hit(962,225,q)==35);
    for(int j=0;j<12;j++)assert(hit(175+j%3*301,334+60*(j/3),q)==180+j);
    q.menu=1;assert(hit(440,400,q)==211&&hit(763,118,q)==210);
    assert(hit(98,486,q)==220&&hit(539,487,q)==226&&hit(730,489,q)==227&&hit(912,481,q)==228);
    for(int j=0;j<5;j++)assert(hit(197+j*60,483,q)==221+j);
    for(auto& u:sliders){
        int i=u.id;q.menu=i>=154?3:i==22||i==20||i==37?4:2;
        for(int x=u.x;x<=u.x+u.w;x++){
            assert(hit(x,u.y,q)==i);
            int k=sliderAt(i,x,q);setVal(i,q,k);assert(getVal(i,q)==k);
            if(x==u.x)assert(k==lo(i,q));if(x==u.x+u.w)assert(k==hi(i,q));
        }
    }
    q.menu=0;
    for(int j=0;j<4;j++){
        assert(hit(center(j),385,q)==j);
        for(int k=0;k<=hi(j,q);k++){
            setVal(j,q,k);
            assert(k==getVal(j,q)&&!changedPosition(q,displayPatch(Patch{},packPositions(q))));
        }
    }
    for(int j=0;j<=1500;j++)assert(speedAt(speedPosition(j))==j);
    q.menu=5;
    for(int j=0;j<4;j++){
        int y=334+61*j;
        for(int w=0;w<8;w++){
            int action=hit(263+48*w,y,q);assert(action==60+8*j+w);
            choose(action,q);assert(q.lfo[j].wave==w);
        }
        assert(hit(727,y,q)==100+j&&hit(845,y,q)==104+j);
    }
    q.menu=4;
    for(int j=0;j<5;j++){
        int x=254+158*j;assert(hit(x,335,q)==40+j&&hit(x,404,q)==45+j);
        choose(40+j,q);choose(45+j,q);assert(q.effect==j+1&&q.effectB==j+1);
    }
    choose(11,q);assert(q.source==2&&q.div==2&&hit(630,644,q)==14);
    choose(12,q);assert(q.source==3&&q.div==0&&hit(875,644,q)==13);
    choose(9,q);assert(!q.source&&!q.run);
    assert(hit(107,151,q)==15&&hit(221,151,q)==16&&hit(335,151,q)==17);
    puts("PASS 7 tabs, 12 recalls, 5 grids, waveform edit targets, dial travel and state packing, 32 LFO controls, stereo FX settings, external controls");
    probe=true;window=CreateWindowExW(0,L"STATIC",L"mutantalist-test",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    if(!window)return 83;
    short buf[Audio::frames*2]{};
    patch=example(bank,1);
    loadFile(L"build\\import-24.wav");audio.render(buf);
    assert(!isBank(patch)&&patch.menu==1);
    press(221);
    handle(window,WM_LBUTTONDBLCLK,0,MAKELPARAM(520,387));
    assert(patch.cuts.count==2&&std::abs(patch.cuts.at[1]-24000)<=48);
    handle(window,WM_LBUTTONDOWN,0,MAKELPARAM(520,380));
    handle(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(300,380));
    handle(window,WM_LBUTTONUP,0,MAKELPARAM(300,380));
    assert(std::abs(patch.cuts.at[1]-12000)<=60);
    handle(window,WM_RBUTTONDOWN,0,MAKELPARAM(300,380));
    assert(patch.cuts.count==1);
    press(224);assert(patch.cuts.count==16);
    selectPart(5,true);audio.render(buf);
    assert(audio.s.offset==15000&&audio.s.v.active);
    loadFile(L"build\\import-16.wav");audio.render(buf);
    assert(!audio.s.v.active&&!audio.s.texture.valid);
    updateReadout(window);assert(retired.empty());
    loadFile(L"build\\import-33.wav");press(180);press(229);audio.render(buf);
    assert(!isBank(patch)&&custom->size()==SR&&audio.s.p.data==custom->pcm.data());
    press(18);audio.render(buf);DestroyWindow(window);
    puts("PASS file load and replacement, double click, drag, right click, grid, audition, reclamation and example return");
}
