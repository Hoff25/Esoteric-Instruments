#include "../core/examples.h"
#include <cstdio>
// Emit meters only. The comparison never creates a sound file.
int main(){
    auto bank=openWave("data/material.wav");
    auto e=std::make_unique<Engine>();
    for(int id=0;id<sceneCount;++id){
        // Match the native and worklet 80-frame release on preset changes.
        Frame release=e->last;
        silence(*e);setLivePatch(*e,example(bank,id));bang(*e);
        double l=0,r=0,d=0;
        for(int k=0;k<SR;k++){
            auto y=process(*e);
            if(id&&k<80){
                float w=float(80-k)/80;
                y.l+=(release.l-y.l)*w;y.r+=(release.r-y.r)*w;
            }
            l+=double(y.l)*y.l;r+=double(y.r)*y.r;d+=std::abs(y.l-y.r);
        }
        printf("%d %.12g %.12g %.12g\n",id,std::sqrt(l/SR),std::sqrt(r/SR),d/SR);
    }
}
