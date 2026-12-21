// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace emx {
constexpr int streamCount=4, fieldGroup=streamCount+1, internalTapes=5;
enum KickParam { KOn, KPunch, KDrive, KTune, KTail, KBend, KDecay, KGrit, KCount };
enum VoiceParam { VSource,VLevel,VTune,VLength,VPosition,VScan,VGrain,VDensity,VScatter,VReverse,VContour,VFlutter,VThroat,VMachine,VShred,VDrive,VEcho,VSpace,VPan,VCount };
enum FieldParam {Activity,Synchrony,Memory,Seed,FCount};
// All continuous controls 0..127. Centre 64 on bipolar controls.
// KOn 0/1. Voice source 0 throat, 1 modem, 2 syllables, 3 whistle, 4 cicada, 13..44 user.
// VLength 0..127 maps to 45 ms..6 s, VGrain 5..200 ms. VShred fragments and scrambles.
// VPosition normalized, VScan 64 freeze, VTune centre = unity, VContour pitch sweep.
struct Devices {
    int kick[KCount]{0,80,74,64,92,32,115,80};
    int voice[streamCount][VCount]{
        {0,90,74,51,30,87,52,80,27,6,40,34,71,16,14,39,26,34,46},
        {1,84,66,43,56,95,24,76,45,22,82,80,63,94,49,32,22,25,84},
        {0,78,40,112,26,70,83,86,17,14,47,45,87,9,10,26,60,78,57},
        {2,69,76,43,33,90,18,76,63,22,82,73,53,60,117,43,36,47,95}};
    int hits[streamCount]{}; // 16-bit masks, hidden steps are kept when shortening
    int cycle[streamCount]{16,16,16,16};
    int field[FCount]{56,77,80,23}; // seed 0..127
};
inline bool deviceRange(int group, int index, int value) noexcept {
    if (value<0 || value>127 || index<0) return false;
    if (group==0) return index<KCount && (index!=KOn || value<=1);
    if (group>=1 && group<=streamCount) return index<VCount && (index!=VSource || value<internalTapes || (value>=13 && value<=44));
    return group==fieldGroup && index<FCount;
}
inline bool validDevices(const Devices& d) noexcept {
    for(int k=0;k<KCount;++k) if(!deviceRange(0,k,d.kick[k])) return false;
    for(int i=0;i<streamCount;++i){
        if(d.cycle[i]<1 || d.cycle[i]>16)return false;
        if(d.hits[i]<0||d.hits[i]>65535)return false;
        for(int k=0;k<VCount;++k) if(!deviceRange(i+1,k,d.voice[i][k]))return false;
    }
    for(int k=0;k<FCount;++k) if(!deviceRange(fieldGroup,k,d.field[k]))return false;
    return true;
}
inline int* deviceSlot(Devices& d,int group,int index) noexcept {
    return group==0 ? &d.kick[index] : group==fieldGroup ? &d.field[index] : &d.voice[group-1][index];
}
}
