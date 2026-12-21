// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Forest.h"
namespace studio {
constexpr bool animal=EI_ANIMAL!=0;
constexpr int instrument=animal?emx::Animalist:emx::Tribalist;
constexpr auto unitName=animal?"Animalist":"Tribalist";
inline emx::Session localise(emx::Session s){
    s.instrument=instrument;
    for(auto& p:s.patterns){
        if constexpr(animal){
            for(auto& a:p.sound)a.source=0;
        }else{
            for(auto& v:p.devices.voice)v[emx::VSource]=0;
            for(auto& row:p.devices.hits)row=0;
        }
    }
    return s;
}
inline emx::Session factory(){
    auto s=localise(emx::forest());
    if constexpr(animal){
        s.trim=-8;s.tube=18;
        s.patterns[0].devices.field[emx::Activity]=72;
        s.patterns[1].devices.field[emx::Activity]=88;
    }
    return s;
}
inline emx::Session soundscape(int id){
    auto s=factory();using namespace emx;
    auto* f=s.master.value;
    if(id==1){
        s.slot=1;f[Speed]=165;f[CrushMix]=36;f[Equaliser]=3;f[Layers]=4;
    }else if(id==2){
        f[Speed]=48;f[Layers]=2;f[EchoMix]=37;f[Feedback]=66;
        f[AttackMs]=110;f[ReleaseMs]=500;f[Equaliser]=1;
        for(auto& p:s.patterns){
            p.devices.field[Activity]=42;
            for(auto& v:p.devices.voice)v[VLength]=105;
        }
    }
    return s;
}
}
