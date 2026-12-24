#pragma once
#include <memory>
#include <string>
#include <array>
#include <map>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

namespace slicer {
constexpr int rate=48000;
constexpr int maxSlices=8192;
struct Frame { float l{},r{}; };
using Audio=std::vector<Frame>;
struct Clip {
    std::string path;
    int originalRate{};
    Audio data;
    std::vector<float> peaks;
    int size() const { return (int)data.size(); }
    float peak(int from,int to) const;
};
using Source=std::shared_ptr<const Clip>;
Source convert(std::string path, int originalRate, const float* l, const float* r, int frames);
inline const char* divisions[]={"1/16","1/8","1/4","1/32","25 ms","50 ms","100 ms","200 ms","Onsets","One hit"};
struct Lane {
    Source src;
    int grid=0;
    std::vector<int> cuts;
    int count() const { return (int)cuts.size()-1; }
    int index(int frame) const {
        return std::clamp((int)(std::upper_bound(cuts.begin(),cuts.end(),frame)-cuts.begin())-1,0,count()-1);
    }
    void reset(double bpm, bool trim=false);
};
struct PointXY {int frame;float x,y;};
struct Trace {
    std::vector<PointXY> points;
    int period=0;
    PointXY get(int frame) const;
};
struct Hybrid {
    std::shared_ptr<const Trace> trace;
    bool follow=false,lockTiming=false;
    bool moving() const {return enabled && follow && trace && trace->period>0;}
    bool enabled=false, reverse=false, compare=false, spill=true;
    int attack=7, join=14, pitch=-2, length=310, tail=48;
    int material=72, spectrum=79;
    bool operator==(const Hybrid& b)const{
        return trace==b.trace && follow==b.follow && lockTiming==b.lockTiming && enabled==b.enabled && spill==b.spill && reverse==b.reverse && compare==b.compare &&
               attack==b.attack && join==b.join && pitch==b.pitch && length==b.length &&
               tail==b.tail && material==b.material && spectrum==b.spectrum;
    }
};
struct Shape {int onset=0,attack=0,join=0,tail=0,end=0;};
struct Project {
    Hybrid hybrid;
    Lane lane[2];
    double bpm=150;
    int variation=0, fade=0, floor=-60;
    std::map<int,int> pins; // A step to B index, -1 is an explicit rest
    void remap(int laneChanged, const std::vector<int>& oldCuts);
};
struct Mix {
    Project project;
    std::vector<int> power[2], matches;
    Audio result;
    std::vector<Shape> shapes;
    Audio wrap;
    std::shared_ptr<const Trace> playbackTrace; // fitted copy only when Lock changes duration
    int pattern() const {auto& a=project.lane[0];return a.cuts.back()-a.cuts.front();}
    int hand() const {auto& h=project.hybrid;return !emptyB && h.moving() && !h.lockTiming?h.trace->period:pattern();}
    // A preparation window ends on a complete A pass. Only the two musical
    // clocks determine the sound. Neither is reset by a window boundary.
    int cycle() const {return ((hand()+pattern()-1)/pattern())*pattern();}
    int64_t realign() const {return std::lcm<int64_t>(pattern(),hand());}
    bool drifting() const {return cycle()%hand()!=0;}
    bool fullReturn() const {
        return !drifting() || (realign()<=600LL*rate && realign()/pattern()*project.lane[0].count()<=60000);
    }
    int printFrames() const {
        if(fullReturn())return int(realign());
        return cycle()*std::clamp(30*rate/cycle(),1,8);
    }
    const Frame& at(int track,int i,bool loop) const {
        if(track==2 && loop && i<(int)wrap.size())return wrap[i];
        return sound(track)[i];
    }
    bool emptyB=false;
    const Audio& sound(int track) const {return track==2?result:project.lane[track].src->data;}
};
using Render=std::shared_ptr<const Mix>;
Render render(const Project&);
void applyHybrid(Mix&);
Audio loopSpan(const Mix&,int64_t start,int frames);
void ballExample(Project&);
}
