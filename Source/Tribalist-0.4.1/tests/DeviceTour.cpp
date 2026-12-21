// SPDX-License-Identifier: AGPL-3.0-only
#include "Forest.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace emx;
namespace fs=std::filesystem;
constexpr int rate=48000;
struct DemoTake {
    Engine engine;
    std::vector<float> l,r;
    void load(const Session& s){
        if(!engine.load(s)) throw std::runtime_error("invalid session");
    }
    void send(Op op,int part=0,int value=0,int index=0){
        if(!engine.apply({op,part,index,value}))throw std::runtime_error("command rejected");
    }
    void play(int steps){
        int n=steps*4800;
        auto at=l.size();
        l.resize(at+n);r.resize(at+n);
        engine.process(l.data()+at,r.data()+at,n);
        if(engine.snapshot().fault)throw std::runtime_error("audio fault");
    }
    void fade(){
        for(int i=0;i<960;++i)for(auto* c:{&l,&r})
            (*c)[c->size()-1-i]*=i/960.f;
    }
    void write(const fs::path& out){
        std::ofstream f(out,std::ios::binary);
        f.exceptions(std::ios::failbit|std::ios::badbit);
        auto put=[&](std::uint32_t x,int n=4){for(int i=0;i<n;++i)f.put(char((x>>(8*i))&255));};
        auto n=std::uint32_t(l.size()*6);
        f<<"RIFF";put(36+n);f<<"WAVEfmt ";put(16);put(1,2);put(2,2);
        put(rate);put(rate*6);put(6,2);put(24,2);f<<"data";put(n);
        double peak=0,rms=0;
        for(std::size_t j=0;j<l.size();++j)for(double x:{l[j],r[j]}){
            if(!std::isfinite(x)||std::abs(x)>=1)throw std::runtime_error("render clipped");
            peak=std::max(peak,std::abs(x));rms+=x*x;
            put(std::uint32_t(std::lround(8388607*x)),3);
        }
        f.close();
        if(peak<.01 || fs::file_size(out)!=44+n)throw std::runtime_error("bad audio");
        std::cout<<out<<" duration="<<l.size()/double(rate)<<"s peak="<<20*std::log10(peak)
                 <<" dBFS rms="<<10*std::log10(rms/(2*l.size()))<<" dBFS\n";
    }
    void gen(int seed) {
        send(Op::Device,fieldGroup,seed,Seed);
        send(Op::Play);send(Op::Gen,0,1);send(Op::Weave,0,1);
    }
};
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const fs::path folder=argv[1];
    fs::create_directories(folder);
    const auto scene=forest();
    // 32 bars. Start with the generated canopy unaccompanied, then bring in
    // percussion. The bus mute and the individual mutes are real live commands.
    DemoTake take;
    auto s=scene;
    for(auto& m:s.mute)m=1;
    take.load(s);take.gen(23);
    take.play(16*6);
    for(int id=0;id<Accent;++id)take.send(Op::Mute,id,0);
    take.play(16*6);
    take.send(Op::Mute,streamBus,1,1);take.play(16*2);
    take.send(Op::Mute,streamBus,0,1);
    take.play(16*6);
    take.send(Op::Device,fieldGroup,108,Activity);
    take.send(Op::Device,fieldGroup,32,Synchrony);
    take.play(16*8);
    for(int id=0;id<Accent;++id)take.send(Op::Mute,id,1);
    take.play(16*4);
    take.fade();
    take.write(folder/"Tribalist-Streams.wav");
    for(int seed:{23,91}){
        DemoTake study;study.load(s);study.gen(seed);study.play(16*32);study.fade();
        std::cout<<"Seed "<<seed<<" onsets="<<study.engine.snapshot().onsets<<"\n";
        study.write(folder/("Forest-"+std::to_string(seed)+".wav"));
    }
    DemoTake grid;grid.load(scene);grid.send(Op::Play);grid.play(16*12);grid.fade();
    grid.write(folder/"Manual.wav");
    return 0;
}

