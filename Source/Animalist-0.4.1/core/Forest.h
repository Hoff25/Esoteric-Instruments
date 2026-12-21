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
    if (v<0 || v>=streamCount || which<0 || which>4) return;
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
        // Staggered cycles against the common sixteenth. Start with breathing space.
        patchVoice(d,2,bank?1:0);
        patchVoice(d,3,bank?0:4);
        const int notes[2][4]={{0x0104,0x0400,0x0001,0x0040},{0x0040,0x0102,0x0820,0x0004}};
        const int lengths[2][4]={{13,15,16,11},{11,13,15,16}};
        const int levels[2][4]={{88,56,49,85},{73,61,75,53}};
        for(int i=0;i<streamCount;++i){
            d.hits[i]=notes[bank][i]; d.cycle[i]=lengths[bank][i];
            d.voice[i][VLevel]=levels[bank][i];
        }
        auto& low=d.voice[bank?3:2];
        low[VTune]=37; low[VLength]=93; low[VThroat]=82; low[VContour]=55;
        low[VSpace]=95; low[VEcho]=53;
        auto& bird=d.voice[bank?2:0];
        bird[VSource]=3; bird[VTune]=bank?79:68; bird[VLength]=bank?28:40;
        bird[VContour]=bank?88:52; bird[VFlutter]=40; bird[VThroat]=38;
        bird[VDrive]=16; bird[VPan]=26; bird[VEcho]=65; bird[VSpace]=78;
        if(!bank){
            auto& flit=d.voice[3];
            flit[VSource]=4; flit[VTune]=60; flit[VLength]=68; flit[VMachine]=12;
            flit[VScan]=86;flit[VShred]=32;flit[VFlutter]=26;flit[VContour]=60;
            flit[VThroat]=38;flit[VEcho]=61;flit[VSpace]=78;flit[VPan]=107;
            d.voice[1][VLength]=31;d.voice[1][VThroat]=44;d.voice[1][VSpace]=67;
            d.voice[1][VTune]=49;d.voice[1][VEcho]=68;
        }
        d.field[Seed]=bank?91:23;
        if(!bank){d.voice[1][VLength]=38;d.voice[1][VTune]=53;}
    }
    return s;
}
}

