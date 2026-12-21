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
        send(Op::Device,3,seed,Seed);
        send(Op::Play);send(Op::Gen,0,1);send(Op::Dialogue,0,1);
    }
};
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const fs::path folder(argv[1]);
    fs::create_directories(folder);
    DemoTake a;
    // 0..4.8 s: four kicks per setting. Same master gain throughout.
    for(int bend:{32,64,96}){
        auto s=forest();auto& p=s.patterns[0];
        p.devices.kick[KBend]=bend;
        p.devices.hits[0]=p.devices.hits[1]=0;
        for(int i=1;i<6;++i)s.mute[i]=1;
        a.load(s);a.send(Op::Play);a.play(16);
    }
    // A held call answers staccato chirps. Neither grid nor GEN is active.
    a.load(forest());
    a.send(Op::VoicePreset,0,0);a.send(Op::Call,0);a.play(39);
    a.send(Op::VoicePreset,1,1);
    for(int n:{2,2,3,4,5}){a.send(Op::Call,1);a.play(n);}
    a.send(Op::VoicePreset,0,2);a.send(Op::Call,0);a.play(13);
    a.send(Op::VoicePreset,1,3);
    for(int n:{7,3,6}){a.send(Op::Call,1);a.play(n);}
    a.send(Op::VoicePreset,0,4);
    for(int pos:{14,110,66}){a.send(Op::Device,1,pos,VPosition);a.send(Op::Call,0);a.play(6);}
    a.play(10);a.fade();
    // 16 s: programmed groove, then 8 bars of Dialogue, then rising kick.
    a.load(forest());a.send(Op::Play);a.play(32);a.gen(23);a.play(128);
    a.send(Op::Device,0,96,KBend);a.send(Op::VoicePreset,1,4);
    a.send(Op::Device,3,100,Activity);a.play(64);a.fade();
    a.write(folder/"Virtualtribe-0.4.0-Listening.wav");
    for(int seed:{23,91}){
        DemoTake t;t.load(forest());t.gen(seed);t.play(32*16);t.fade();
        std::cout<<"Seed "<<seed<<" onsets="<<t.engine.snapshot().exchange<<"\n";
        t.write(folder/("Dialogue-"+std::to_string(seed)+".wav"));
    }
}

