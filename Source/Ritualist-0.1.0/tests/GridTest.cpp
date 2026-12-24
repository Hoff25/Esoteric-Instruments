#include "Kit.h"
#include <cstdio>
using namespace stamp;
int errors=0;
void check(bool v,const char* label){std::printf("%s  %s\n",v?"PASS":"FAIL",label);if(!v)++errors;}
int main(){
    Kit k;
    auto s=std::make_shared<slicer::Clip>();
    s->data.resize(8111,{.25f,-.5f});
    auto& t=k.lane[0];t.sample=s;t.db=0;
    auto a=mix(k);
    check(!a.hits&&a.peak==0&&a.audio->size()==76800,"blank grid stays silent");
    bool good=true;
    for(int bpm=30;bpm<=300;bpm++){
        k.bpm=bpm;
        for(int bars=1;bars<=4;++bars){
            k.bars=bars;
            int n=int(std::round(bars*240.*48000/bpm));
            good&=k.frames()==n&&k.boundary(k.steps()-1)<n&&k.nearest(.9999)==0;
        }
    }
    check(good,"integer tempo range and quantised wrap");
    for(int bpm:{30,137,150,173,299,300}){
        k.bpm=bpm;k.bars=4;t.hit.fill(0);t.hit.back()=2;
        auto m=mix(k);
        check(m.detected.back()&&m.hits==1&&!m.misses&&!m.ghosts&&m.audio->at(0).l==0&&
            m.audio->at(k.boundary(63)).r==-.5f,"last step stays aligned in Slicer");
    }
    k.bars=1;k.bpm=150;t.hit.fill(0);t.hit[15]=2;
    k.tight=false;a=mix(k);
    check(a.ghosts==1&&a.detected[0]&&a.audio->at(0).l==.25f,"spill carries previous-cycle tail, gate reports extra step");
    k.tight=true;a=mix(k);
    check(!a.ghosts&&a.audio->back().r==0&&a.audio->at(0).r==0,"tight release leaves next step empty");
    t.hit[15]=1;a=mix(k);
    check(std::abs(a.audio->at(k.boundary(15)).r+.35)<.0001,"non-accent velocity");
    t.pitch=12;t.start=10;t.length=50;
    check(prepare(t).size()==1200,"trim and octave");
    t.pitch=0;t.length=0;t.start=0;
    s->data[0]={.75f,.6f};t.reverse=true;
    check(prepare(t).back().l==0&&prepare(t)[200].l==.25f,"reverse with end fade");
    t.reverse=false;
    k.copyBar(0,1);check(k.bars==2&&t.hit[31]==1&&t.hit[15]==1,"copy bar and extend");
    t.mute=true;check(mix(k).peak==0,"mute");
    t.mute=false;k.lane[1].sample=s;k.lane[1].solo=true;
    check(mix(k).peak==0,"silent solo isolates");
    for(auto& row:k.lane)row=t;
    a=mix(k);check(a.trim<1&&a.peak<.961f&&a.peak>.959f,"overlapping hits retain stereo balance with peak trim");
    auto quiet=std::make_shared<slicer::Clip>();quiet->data.resize(500,{.0001f,.0001f});
    Kit z;z.lane[0].hit[0]=1;z.lane[0].sample=quiet;
    check(mix(z).misses==1,"reports a hit lost to Slicer gate");
    Kit source;source.bpm=171;
    auto impulse=std::make_shared<slicer::Clip>();
    impulse->data.resize(rate);
    impulse->data[rate/2]={1.f,1.f};
    source.lane[0].hit[48]=2;source.lane[0].sample=s;
    int count=lift(source,0,impulse);
    check(count==1&&source.lane[0].hit[8]==1&&!source.lane[0].hit[0]&&source.lane[0].hit[48]==2&&
          source.lane[0].sample==s&&source.bpm==171,"onset lift keeps leading rest, target sound, tempo and hidden steps");
    impulse->data[rate/2]={};bool rejected=false;
    try{lift(source,0,impulse);}catch(...){rejected=true;}
    check(rejected&&source.lane[0].hit[8]==1,"silent rhythm source is non-destructive");
    impulse->data[0]={.4f,0};
    check(lift(source,1,impulse)==1&&source.lane[1].hit[0],"first-frame attack is kept");
    return errors?1:0;
}
