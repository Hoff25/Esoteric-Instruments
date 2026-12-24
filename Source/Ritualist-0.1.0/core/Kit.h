#pragma once
#include "Core.h"
#include <array>
#include <cstdint>

namespace stamp {
using slicer::Audio;
using slicer::Frame;
using slicer::Source;
constexpr int rate=slicer::rate, rows=8, width=16, maxBars=4;
using Pattern=std::array<uint8_t,width*maxBars>;
struct Lane {
    Source sample;
    Pattern hit{};
    int db=-6,pitch=0,start=0,length=0; // milliseconds, zero length = full remainder
    bool mute=false,solo=false,reverse=false;
    int duration()const{return sample?(sample->size()+47)/48:0;}
    void replace(Source sound){
        sample=std::move(sound);start=length=0;
    }
};
struct Kit {
    std::array<Lane,rows> lane;
    int bpm=150,bars=1;
    bool tight=true;
    int steps()const{return bars*width;}
    int boundary(int i)const{return int(std::round(i*(15./bpm*rate)));}
    int frames()const{return boundary(steps());}
    bool audible(int row)const;
    int nearest(double phase)const;
    void copyBar(int from,int to);
};
struct Loop {
    std::shared_ptr<const Audio> audio;
    int bpm=0,bars=0;
    std::array<bool,width*maxBars> pattern{},detected{};
    int hits=0,misses=0,ghosts=0;
    float peak=0,trim=1;
};
// Re-map detected attacks of an existing recording. No beat generation or tempo guessing.
int lift(Kit&,int row,Source);
Audio prepare(const Lane&);
Loop mix(const Kit&);
}
