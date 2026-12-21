// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Engine.h"

namespace emx {
inline Session after16(){
    auto a=response();
    auto& p=a.patterns[0];
    for(int i=0;i<16;++i){
        p.steps[Bass][i]=0;
        p.steps[Closed][i]=i==2||i==6||i==10||i==14;
        p.steps[Open][i]=0;
    }
    int notes[]{33,36,40,33,36,40}, j=0;
    for(int i : {0,3,6,8,11,14}){
        p.steps[Bass][i]=1;p.note[i]=notes[j++];p.gate[i]=i%8==6?4:8;
    }
    p.length[Closed]=15;
    p.sound[Closed].source=3;
    p.length[Snare]=7;p.division[Snare]=1;
    p.steps[Snare][0]=1;p.sound[Snare].source=11;
    p.sound[Snare].delay=59;p.sound[Snare].room=30;p.level[Snare]=48;
    p.sound[Answer].room=36;p.level[Answer]=46;
    p.pin[Answer][14]=p.pin[Answer][15]=1;
    return a;
}
}
