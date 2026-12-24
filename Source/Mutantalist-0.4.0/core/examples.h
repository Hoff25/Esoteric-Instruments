#pragma once
#include "engine.h"
struct Example {
    const char *name,*detail;
    int tune,bass,drive,delay,wet,regen,tone,grains,ms,rate,spread,transpose,reverse;
};
inline constexpr Example scenes[]={
    {"Hollow Point","Grime / 42 Hz body",42,54,23,200,9,24,44,0,45,34,32,0,0},
    {"Rubber Coil","Bending FM bass",44,0,42,188,28,47,63,12,56,31,20,7,10},
    {"Iron Choir","Wega / tuned steel",49,68,31,125,32,66,59,19,51,43,21,-5,18},
    {"Ghost Station","Dub chord throws",44,0,10,375,82,83,32,8,66,35,23,12,0},
    {"Backdraft","Long C / reversed tails",49,51,72,500,24,43,26,27,93,26,56,-12,77},
    {"Frog Code","Throats and insects",55,61,19,264,49,62,70,53,43,65,58,5,21},
    {"Vowel Mist","Reversed vowel cloud",44,32,13,579,48,68,39,86,154,56,89,7,78},
    {"Needle Teeth","Uptempo 3 / microcuts",52,48,78,83,30,58,52,32,19,86,18,-7,31},
    {"Copper Rain","Bell grains in octaves",44,0,34,416,58,76,71,68,88,39,83,12,54},
    {"Acid Relay","Sliding saw and hats",43,29,53,300,30,56,53,7,46,22,18,0,10},
    {"Motor Shrine","Bowed steel / feedback",39,54,48,27,71,93,39,41,98,36,49,-12,11},
    {"Collapse","Grime and Wega swarm",41,45,43,164,27,51,41,29,31,67,39,7,48}
};
constexpr int sceneCount=int(sizeof(scenes)/sizeof(*scenes));
#include "gains.h"
inline Patch example(const Clip& bank,int i){
    const auto& q=scenes[i];Patch p;
    p.data=bank.pcm.data();p.cuts=bank.cues;p.specimen=i;
    p.level=sceneGains[i];
    p.subOn=q.bass>0;p.bass=q.bass?q.bass:53;p.bassHz=q.tune;p.round=q.drive;
    p.delayMs=q.delay;p.echo=q.wet;p.feedback=q.regen;p.filter=q.tone;
    p.grain=q.grains;p.grainSize=q.ms;p.density=q.rate;p.spray=q.spread;p.pitch=q.transpose;p.rev=q.reverse;
    if(i==2){p.assignA=p.effect=5;p.regen=53;p.motion=12;}
    if(i==9){p.assignA=p.effect=2;p.regen=48;p.motion=49;p.sweep=40;}
    if(i==10){p.assignA=p.effect=1;p.regen=68;p.motion=75;p.sweep=56;}
    return p;
}
