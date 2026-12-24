#pragma once
#include <memory>
#include <cmath>
#include <algorithm>

namespace inter {
struct Stereo {
    float l{},r{};
    Stereo operator*(float v) const {return {l*v,r*v};}
    Stereo operator+(Stereo b) const {return {l+b.l,r+b.r};}
    float peak() const {return std::max(std::abs(l),std::abs(r));}
};
enum Param {X,Y,Mode,Sense,Detail,Formant,Wet,DryA,DryB,Size,Room,Damp,Monitor,Align,Split,Master,Count};
enum Algorithm {Classic,Weave,Tight,ClassicLL,WeaveLL};
struct Spec {const char* id; const char* name; float lo,hi,step,initial; const char* unit;};
inline constexpr Spec spec[]={
 {"xfade","Crossfade",0,100,.1f,0,"%"},{"morph","Morph",0,100,.1f,50,"%"},
 {"algorithm","Algorithm",0,4,1,0,""},{"sense","Amp Sense",0,100,.1f,50,"%"},
 {"detail","Complexity",0,100,.1f,65,"%"},{"formant","Formants",-12,12,.1f,0," st"},
 {"wet","Morph level",-90,12,.1f,0," dB"},{"a","Input A",-90,12,.1f,-90," dB"},
 {"b","Input B",-90,12,.1f,-90," dB"},{"size","Size",0,100,.1f,45,"%"},
 {"room","Mix",0,100,.1f,0,"%"},{"damping","Damping",0,100,.1f,55,"%"},
 {"monitor","Monitor",0,3,1,0,""},{"align","Align A",0,1,1,0,""},
 {"dual","Dual mono",0,1,1,0,""},{"master","Output",-90,12,.1f,0," dB"}};
static_assert(sizeof(spec)/sizeof(spec[0])==Count);
struct Params {
    float v[Count]{};
    Params(){for(int i=0;i<Count;i++)v[i]=spec[i].initial;}
    float& operator[](int i){return v[i];}
    float operator[](int i)const{return v[i];}
};
inline int delay(int mode){return mode<=Weave?2048:512;}
class Engine {
    struct Data;
    std::unique_ptr<Data> data;
public:
    Engine();
    ~Engine();
    void prepare(double rate);
    void reset() noexcept;
    int latency() const noexcept;
    void set(const Params&) noexcept;
    Stereo tick(Stereo a,Stereo b) noexcept;
};
}
