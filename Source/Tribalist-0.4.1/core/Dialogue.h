// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Weave.h"
#include "Master.h"

namespace emx {
// One foreground phrase passes its last pitch to the next voice. Independent
// stream clocks provide quieter overlapping material. Mute never reseeds a part.
class Dialogue {
    Weave background;
    std::uint32_t x=1;
    int seed=-1,lead=-1,partner=-1,due=0,left=0,base=0,direction=1,pitch=0;
    int age[streamCount]{},order[streamCount]{},stamp=0;
    bool reply=false;
    int draw(int n) noexcept {
        x^=x<<13;x^=x>>17;x^=x<<5;
        return int((std::uint64_t(x)*unsigned(n))>>32);
    }
    static bool enabled(const Devices& d,int v) noexcept {
        return v>=0 && (d.hits[v]&((1<<d.cycle[v])-1))!=0;
    }
    int choose(const Devices& d,int exclude) noexcept {
        int pool[4],n=0;
        for(int i=0;i<4;i++)if(i!=exclude && enabled(d,i))pool[n++]=i;
        return n?pool[draw(n)]:enabled(d,exclude)?exclude:-1;
    }
public:
    void reset() noexcept {*this=Dialogue{};}
    int speaker()const noexcept{return lead;}
    bool answering()const noexcept{return reply;}
    template<class Trigger>
    void tick(const Devices& d,const Master& fx,const int* cursor,int step,double* gains,Trigger trigger) noexcept {
        const auto* f=d.field;
        if(seed<0 || (step==0 && seed!=f[Seed])){
            reset();seed=f[Seed];x=unsigned(seed+9)*0x9e3779b9u;
            lead=enabled(d,0)?0:choose(d,-1);
        }
        const int layers=fx.value[Layers],energy=f[Activity];
        struct Event {int pitch=0,pos=0,len=0,offset=0;double gain=0.;};
        Event pending[4]{};
        double bed[4]{};
        for(auto& v:age)if(v>0)--v;
        background.tick(d,cursor,step,bed,[&](int i,int p,double v,int pos,int len,int offset){
            if(layers>=2 && i!=lead && (layers==4 || draw(4)<layers-1))
                pending[i]={p,pos,len,offset,v*.76};
        });
        if(!energy){
            for(int i=0;i<4;i++){age[i]=0;gains[i]=0.;}
            due=left=0;return;
        }
        if(!enabled(d,lead)) {lead=choose(d,-1);due=left=0;}
        if(lead<0){for(int i=0;i<4;++i)gains[i]=0.;return;}
        if(due>0)--due;
        int now=-1;
        if(!due){
            if(!left){
                const int prev=lead;
                if(stamp){
                    reply=!reply;
                    lead=reply&&enabled(d,partner)?partner:choose(d,prev);
                }
                partner=choose(d,lead);
                if(!reply || draw(128)>=f[Memory])base=draw(11)-5;
                pitch=reply?std::clamp(base-direction*(2+draw(5)),-10,10):base;
                direction=reply?-direction:(draw(2)?1:-1);
                left=d.voice[lead][VLength]>75?1:1+draw(2+energy/26);
            }
            now=lead;
            const bool accent=(d.hits[lead]&(1<<cursor[lead]))!=0;
            const int swing=stamp?draw(1024)*(127-f[Synchrony])/(accent?460:205):0;
            pending[lead]={pitch,draw(63)-31,draw(19)-9,swing,accent?1.12:.94};
            pitch=std::clamp(pitch+direction*(1+draw(4)),-11,11);
            --left;
            const int space=2+(127-energy)/17+draw(4)+std::max(0,d.voice[lead][VLength]-50)/10;
            due=left?1+draw(2):space;
        }
        // Keep the most recent heads, giving the foreground first choice.
        // Old gains slew to zero in the granular mixer, including their tails.
        for(int k=0;k<5;++k){
            const int i=k==4?now:k;
            if(i<0 || (k<4 && i==now) || pending[i].gain<=0)continue;
            if(i!=now && i!=lead && agesActive()>=layers)continue;
            age[i]=14+d.voice[i][VLength]/3;order[i]=++stamp;
        }
        while(agesActive()>layers){
            int victim=-1;
            for(int j=0;j<4;++j)if(age[j]&&(victim<0||order[j]<order[victim]))victim=j;
            if(victim<0)break;
            age[victim]=0;
        }
        for(int i=0;i<4;++i){
            if(!enabled(d,i))age[i]=0;
            gains[i]=age[i]?(i==lead?1.:.36+.56*bed[i]):0.;
            auto e=pending[i];
            if(age[i] && e.gain>0)trigger(i,e.pitch,e.gain,e.pos,e.len,e.offset);
        }
    }
private:
    int agesActive()const noexcept {int n=0;for(int a:age)n+=a>0;return n;}
};
}

