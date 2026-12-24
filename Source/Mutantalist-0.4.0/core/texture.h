#pragma once
#include "sample.h"
struct Patch;
struct Grain {
    double delay=0, step=0, left=0, right=0;
    int age=0,duration=0;
};
struct Texture {
    static constexpr int N=131072,mask=N-1;
    Frame line[N]{};
    float cloud[N]{};
    Grain grains[40]{};
    int cursor=0,valid=0,waiting=0,serial=0;
    double hp=0,tonel=0,toner=0,dcl=0,dcr=0,time=0,wet=0,amount=0,regen=0,cutoff=0;
    void reset(){
        valid=cursor=waiting=serial=0;
        hp=tonel=toner=dcl=dcr=time=0;
        wet=amount=regen=cutoff=0;
        for(auto& g:grains)g.duration=0;
    }
    void spawn(int ms,int density,int spray,int pitch,int rev){
        // Fixed low-discrepancy positions, with no autonomous note decisions.
        const double a=std::fmod(serial*.61803398875+.19,1.);
        const double pan=std::fmod(serial*.41421356+.35,1.);
        const bool backwards=std::fmod(serial*.75487766+.41,1.)<rev*.01;
        serial=(serial+1)%65536;
        waiting=SR/std::max(1,density);
        for(auto& g:grains)if(!g.duration){
            const double speed=std::exp2(pitch/12.)*(backwards?-1:1);
            g.duration=ms*48;g.age=0;g.step=1-speed;
            g.delay=4+std::max(0.,-g.step)*g.duration+spray*144*a;
            double level=1.65/std::sqrt(std::max(1.,ms*.001*density));
            g.left=std::sqrt(1-pan)*level;g.right=std::sqrt(pan)*level;
            break;
        }
    }
    Frame tick(double l,double r,const Patch& p);
};
