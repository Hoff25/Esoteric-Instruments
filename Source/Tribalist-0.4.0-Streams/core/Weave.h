// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Devices.h"
#include <algorithm>
namespace emx {
// One clock and one repeatable random sequence per stream. Used only in GEN.
// An excursion lasts several beats or bars. Attacks form smaller flurries
// inside it. No lane is required to complete another lane's phrase.
class Weave {
    struct Path {
        std::uint32_t state=0;
        int age=0, span=0, next=0, pitch=0, shift=0, burst=0, direction=1;
        double height=0.;
        bool resting=false;
        int draw(int n) noexcept {
            state^=state<<13;state^=state>>17;state^=state<<5;
            return int((std::uint64_t(state)*unsigned(n))>>32);
        }
        void begin(int id,int key) noexcept {
            state=(unsigned(key+1)*0x9e3779b9u)^(unsigned(id+1)*0x85ebca6bu);
            if(!state)state=1;
            pitch=draw(9)-4;
            resting=id==1||id==3;
            span=resting?(id==1?4:14)+draw(7):21+draw(24);
            age=id==0?span/3:0;
            height=.75+.002*draw(120);
        }
    } paths[streamCount];
    int key=-1;
public:
    void reset() noexcept {*this=Weave{};}
    template<class Trigger>
    void tick(const Devices& d,const int* cursor,int step,double* gains,Trigger trigger) noexcept {
        const auto* f=d.field;
        if(key<0 || (step==0 && key!=f[Seed])){
            reset();key=f[Seed];
            for(int j=0;j<streamCount;++j)paths[j].begin(j,key);
        }
        for(int i=0;i<streamCount;++i){
            auto& lane=paths[i];
            const int activity=f[Activity], length=d.voice[i][VLength];
            const int mask=d.hits[i]&((1<<d.cycle[i])-1);
            if(lane.age>=lane.span){
                lane.age=lane.next=lane.burst=0;
                lane.resting=!lane.resting;
                if(lane.resting)lane.span=2+lane.draw(3+(127-activity)/3);
                else{
                    lane.span=9+length/8+activity/6+lane.draw(16+f[Memory]/4);
                    lane.height=.58+.004*lane.draw(106);
                    if(lane.draw(144)>=f[Memory])lane.pitch=lane.draw(17)-8;
                }
            }
            const int age=lane.age++;
            // Smoothstep crossfades run after the voice delay and before the master stage.
            const double x=std::min(1.,std::min(age+1,lane.span-age)/(.32*lane.span));
            gains[i]=lane.resting||!activity||!mask?0.:lane.height*x*x*(3.-2.*x);
            if(gains[i]==0. || age<lane.next)continue;
            const bool anchor=(mask&(1<<cursor[i]))!=0;
            if(!lane.burst && !anchor && age+2<lane.span && lane.draw(146)<f[Synchrony]){
                lane.next=age+1;continue;
            }
            if(!lane.burst){
                lane.burst=length>=70?1:1+lane.draw(2+activity/28);
                lane.direction=lane.draw(2)?1:-1;
                lane.shift=lane.draw(77)-38;
            }
            const int pitch=std::clamp(lane.pitch+lane.draw(3)-1,-12,12);
            const int variation=lane.draw(23)-11;
            // The fraction of a sixteenth left to drift contracts with Sync.
            // Keep an irregular subdivision even when two streams share an anchor.
            const int swing=lane.draw(1024)*(127-f[Synchrony])/(anchor?508:196);
            trigger(i,pitch,(anchor?.97:.66)+.002*lane.draw(100),lane.shift,variation,swing);
            lane.pitch=std::clamp(lane.pitch+lane.direction*lane.draw(4),-9,9);
            lane.shift=std::clamp(lane.shift+lane.draw(17)-8,-48,48);
            --lane.burst;
            const int breath=3+lane.draw(4+(127-activity)/7);
            lane.next=age+(lane.burst?1+lane.draw(2):breath+(length>70?length/8:0));
        }
    }
};
}
