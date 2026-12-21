// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
namespace callsign {
constexpr int Turns=8,MaxCells=16;
enum Preset { Bulletin, Newsreel, Mirror, Chat, Debate, Count };
struct Gesture {
    float begin=0, len=0, pitch=0, bend=0, force=0, air=0;
    int vowel=0, word=0;
};
struct Phrase {
    int voice=0,count=0;
    bool question=false;
    Gesture note[MaxCells]{};
};
struct Score {
    int style=0;
    unsigned seed=0;
    Phrase line[Turns]{};
};
Score compose(int preset,unsigned seed) noexcept;
float intensity(int preset,int turn,float amount) noexcept;
float notePitch(const Gesture&,int voice,int style,int turn,float heat,float inflection) noexcept;
class Engine{
public:
    void prepare(int sampleRate) noexcept;
    void setScore(const Score&) noexcept;
    void control(bool play,int bpm,int heat,int expression,int radio,int volume) noexcept;
    void render(float* l,float* r,int n) noexcept;
    int turn() const noexcept {return which;}
    float progress() const noexcept {return float(position);}
private:
    struct Resonator {
        float a=0,b=0,c=0,x=0,y=0;
        void tune(float hz,float bw,float sr) noexcept;
        float process(float v) noexcept;
    };
    void start(const Gesture&,bool second) noexcept;
    void fade() noexcept;
    void resetClock() noexcept;
    void sample(float& l,float& r) noexcept;
    Score score{};
    Resonator tract[3]{};
    Gesture note{};
    bool on=false,active=false,echoSyllable=false;
    int which=0,idx=0,age=0,total=0,voice=0;
    double position=0,step=0;
    float sr=48000,heat=.4f,inf=.65f,rf=.6f,level=.5f,radio=.6f,volume=.5f;
    float phase=0,subphase=0,modphase=0,drift=0,drive=0,pan=0,panGoal=0;
    float hz=150,startHz=150,cachedTarget=150,currentPitch=150;
    float freq[3]{},from[3]{},lastPulse=0;
    float low=0,prevNoise=0,hiss=0,lp=0,band=0,high=0;
    unsigned noise=77;
    int echoCursor=0,validHistory=0,echoA=0,echoB=0;
    float delay[32768]{};
    float prevL=0,prevR=0,bleedL=0,bleedR=0;
    int tail=0;
};
}
