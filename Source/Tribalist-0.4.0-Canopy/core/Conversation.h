// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Devices.h"
namespace emx {
// This clock is advanced exclusively in explicit Dialogue mode. A phrase
// has three accents. Its last accent can move, be interrupted, go missing
// or be completed by the other player. The two masks are never rewritten.
class Conversation {
    std::uint32_t random=1;
    int origin=2,spacing=3,root=0,caller=0,style=0,seed=-1;
    int masks[2]{}, cadences[2]{};
    bool carry=false;
    int draw(int n) noexcept {
        random^=random<<13; random^=random>>17; random^=random<<5;
        return int((std::uint64_t(random)*std::uint32_t(n))>>32);
    }
    void score(const int* f,int bar) noexcept {
        const int volume=f[Activity];
        const int phase=bar%8;
        if(!phase || draw(128)>=f[Memory]+16){
            origin=draw(4); spacing=2+draw(2); root=draw(8)-4;
            if(draw(2)) caller^=1;
            style=draw(3);
        }
        const int other=caller^1;
        masks[0]=masks[1]=cadences[0]=cadences[1]=0;
        if(!volume){carry=false;return;}
        const int delay=draw(128)<f[Synchrony]?0:1+draw(2);
        const int a=origin, b=a+spacing;
        const int c=b+spacing+((phase==2||phase==4||phase==5)?1:0);
        const int reply=c+2+delay;
        if(carry) masks[other]|=1<<1;
        carry=false;
        if(phase==7 && volume<96) return;
        if(volume<48 && draw(48)>=volume) return;
        masks[caller]|=(1<<a)|(1<<b);
        if(phase==3){
            masks[other]|=1<<(c-1); // cut in
        }else if(phase==5){
            carry=true; // complete the space after the next downbeat
            return;
        }else masks[caller]|=1<<c;
        if(phase==6 || draw(128)<volume+24){
            masks[other]|=1<<reply;
            if(reply+spacing<16 && draw(128)<volume+10)masks[other]|=1<<(reply+spacing);
        }
        if(phase==4 && draw(128)<f[Synchrony])masks[other]|=1<<b;
        if(volume>70){
            masks[other]|=1<<(b-1);
            if(draw(58)<volume-70) masks[caller]|=1<<(a+1);
            if(volume>100) masks[other]|=1<<(reply-1);
        }
        cadences[caller]=1<<c; cadences[other]=1<<reply;
    }
public:
    void reset() noexcept { *this=Conversation{}; }
    template<class Trigger>
    void tick(const int* f,int bar,int step, Trigger trigger) noexcept {
        if(step==0 || seed<0){
            if(f[Seed]!=seed){
                seed=f[Seed];random=0xa38c71d5u^(0x9e3779b9u*unsigned(seed+1));
                caller=draw(2); carry=false;
                origin=2;spacing=3;root=0;style=0;
            }
            score(f,bar);
        }
        for(int v=0;v<2;++v)if(f[Activity] && (masks[v]&(1<<step))){
            const bool end=(cadences[v]&(1<<step))!=0;
            const int interval=end?(style==0?-5:style==1?3:7):(step==origin?0:2);
            trigger(v,root+(v==caller?interval:-interval),end?1.:step==origin?.93:.74);
        }
    }
};
}

