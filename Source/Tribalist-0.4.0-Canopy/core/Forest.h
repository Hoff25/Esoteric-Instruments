// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"

namespace emx {
// One-shot patches. Each lane retains its stereo position. The speech patch
// keeps the user's take when one is already assigned, otherwise uses vowels.
inline void patchVoice(Devices& d,int v,int which) noexcept {
    constexpr int patches[5][VCount]={
        // src vol key len pos scan grain dens scat rev glide flutter throat machine shred dirt echo air pan
        {0, 94, 51,122, 18, 68, 109, 91,  9,  0, 91, 20, 95,  4,  0, 42, 44, 68,64},
        {0, 95, 93, 34, 24, 93,  53, 89, 29, 11, 31, 78, 77, 12, 18, 41, 28, 38,64},
        {0, 90, 62, 70, 72, 49,  81, 87, 11, 13,102, 43, 82, 23, 12, 60, 33, 54,64},
        {1, 79, 63, 53, 17, 99,  52, 65, 20,  0, 70, 43, 57, 78, 31, 37, 22, 23,64},
        {2,102, 58, 65, 37, 85,  47, 74, 56, 49, 78, 53, 54, 29,123, 51, 26, 40,64}
    };
    if (v<0 || v>1 || which<0 || which>4) return;
    auto& p=d.voice[v];
    const int source=p[VSource], pan=p[VPan];
    for(int k=0;k<VCount;++k) p[k]=patches[which][k];
    p[VPan]=pan;
    if(which==4 && source>=userBase)p[VSource]=source;
}

inline Session forest() noexcept {
    Session s;
    s.tube=22;
    for(int bank=0;bank<2;++bank){
        auto& p=s.patterns[bank];
        for(int k=0;k<16;k+=4) p.steps[Kick][k]=1;
        p.level[Kick]=106; p.level[Closed]=43; p.level[Open]=24;
        p.level[Snare]=34; p.level[Answer]=58;
        p.length[Closed]=bank?15:16;
        for(int k:{2,6,9,10,14})p.steps[Closed][k]=1;
        p.steps[Snare][bank?11:12]=1;
        p.steps[Open][bank?6:14]=1;
        p.sound[Snare].room=27;
        p.sound[Open].delay=13;
        p.sound[Closed].insert=2;
        p.sound[Closed].amount=39;
        auto& d=p.devices;
        d.kick[KOn]=1;
        d.kick[KBend]=bank?96:32;
        patchVoice(d,0,bank?2:1);
        patchVoice(d,1,bank?4:3);
        d.hits[0]=bank?0x0102:0x0124;
        d.hits[1]=bank?0x5030:0x4800;
        d.field[Seed]=bank?91:23;
        if(!bank){d.voice[1][VLength]=38;d.voice[1][VTune]=53;}
    }
    return s;
}
}

