// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include "Fill.h"
#include "Demo.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

// Original performance scripts, Esoteric Instruments EMX study, revision 1.
// WAV samples are generated solely by the standalone's production engine.
namespace {
using namespace emx;
namespace fs = std::filesystem;
constexpr int rate = 48000, stride = 4800;

struct Performance {
    Engine engine;
    std::vector<float> left, right, dry;
    void set(Op op, int value = 0, int part = 0, int step = 0) {
        if (!engine.apply({op,part,step,value})) throw std::runtime_error("Gesture refused");
    }
    void run(int steps) {
        const int n = steps*stride;
        const auto start = left.size();
        for (auto v : {&left,&right,&dry}) v->resize(start+n);
        engine.process(left.data()+start,right.data()+start,n,dry.data()+start);
        if (engine.snapshot().fault) throw std::runtime_error("Engine fault");
    }
    void ride() {
        set(Op::Rec);
        run(4);
        for (int v : {58,62,69,76,88,102,112,106,94,83,74,63,52,43,42,49}) {
            set(Op::Cutoff,v);
            run(1);
        }
        set(Op::CutoffRelease);
        run(12);
        if (engine.snapshot().take != Idle) throw std::runtime_error("Incomplete take");
    }
    void save(const fs::path& path, bool pre = false) const {
        std::ofstream out(path,std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        auto put = [&](std::uint32_t x, int n = 4) {
            for (int i=0; i<n; ++i) out.put(char((x>>(8*i)) & 255));
        };
        const auto bytes = std::uint32_t(left.size()*6);
        out << "RIFF"; put(36+bytes); out << "WAVEfmt "; put(16);
        put(1,2); put(2,2); put(rate); put(6*rate); put(6,2); put(24,2);
        out << "data"; put(bytes);
        double peak = 0;
        for (std::size_t i=0; i<left.size(); ++i) {
            for (const auto* ch : {&left,&right}) {
                const double x = pre ? dry[i] : (*ch)[i];
                if (!std::isfinite(x) || std::abs(x) >= 1) throw std::runtime_error("Bad render");
                peak = std::max(peak,std::abs(x));
                put(std::uint32_t(std::lround(8388607*x)),3);
            }
        }
        out.close();
        if (peak < .01 || fs::file_size(path) != 44+bytes) throw std::runtime_error("Bad WAV");
        std::cout << path << " stereo PCM24 48000 Hz frames=" << left.size()
                  << " peak_dBFS=" << 20*std::log10(peak) << '\n';
    }
};

void render(const fs::path& folder) {
    fs::create_directories(folder);
    Performance a;
    a.set(Op::Play);
    a.run(16);
    a.set(Op::Resonance,86);
    a.set(Op::Drive,42);
    a.ride();
    a.run(16);
    a.set(Op::Motion,TrigHold);
    a.run(16);
    a.set(Op::Mute,1,Kick);
    a.run(16);
    a.set(Op::Mute,0,Kick);
    a.run(8);
    a.set(Op::Slot,1);
    a.run(24);
    a.save(folder/"Ride.wav");

    Performance b;
    b.set(Op::Slot,1);
    b.set(Op::Mute,1,Bass);
    b.set(Op::Roll,0,Closed);
    b.set(Op::Tube,0);
    b.set(Op::Strength,0);
    b.set(Op::Play);
    b.run(16);
    b.set(Op::Strength,64);
    b.run(16);
    b.set(Op::Roll,1,Closed);
    for (int n : {2,3,4,3}) {
        b.set(Op::RollType,n);
        b.run(16);
    }
    for (int i=1; i<=16; ++i) {
        b.set(Op::Tube,5*i);
        b.run(1);
    }
    b.run(16);
    b.save(folder/"Heavy.wav");

    Performance jam;
    jam.set(Op::Cutoff,48);
    jam.set(Op::CutoffRelease);
    jam.set(Op::Mute,1,Open);
    jam.set(Op::Mute,1,Closed);
    jam.set(Op::Play);
    jam.run(16);
    jam.set(Op::Mute,0,Closed);
    jam.run(16);
    jam.set(Op::Mute,0,Open);
    jam.set(Op::Resonance,91);
    jam.ride();
    jam.run(16);
    jam.set(Op::Motion,TrigHold);
    jam.set(Op::Drive,63);
    jam.run(16);
    jam.set(Op::Mute,1,Kick);
    jam.run(12);
    jam.set(Op::Mute,0,Kick);
    jam.run(12);
    jam.set(Op::Slot,1);
    jam.run(24);
    jam.set(Op::Mute,1,Bass);
    for (int n : {2,3,4}) {
        jam.set(Op::RollType,n);
        jam.set(Op::Tube,16*n);
        jam.run(16);
    }
    jam.set(Op::RollType,3);
    jam.set(Op::Mute,0,Bass);
    jam.set(Op::Resonance,84);
    for (int v : {52,56,63,68,72,84,91,102}) {
        jam.set(Op::Cutoff,v);
        jam.run(2);
    }
    jam.set(Op::CutoffRelease);
    jam.set(Op::Slot,0);
    jam.run(16);
    jam.set(Op::Tube,24);
    jam.run(16);
    jam.set(Op::Motion,Smooth);
    jam.run(8);
    jam.set(Op::Mute,1,Kick);
    jam.run(8);
    jam.save(folder/"Relay.wav");

    Performance solo;
    solo.set(Op::Mute,1,Kick);
    solo.set(Op::Mute,1,Open);
    solo.set(Op::Mute,1,Closed);
    solo.set(Op::Tube,0);
    solo.set(Op::Drive,0);
    solo.set(Op::Resonance,32);
    solo.set(Op::Play);
    solo.run(32);
    solo.set(Op::Tube,60);
    solo.run(32);
    solo.save(folder/"Bass-dry.wav",true);
    solo.save(folder/"Bass-main.wav");

    auto fade=[](Performance& clip){
        for(auto* channel : {&clip.left,&clip.right})
            for(size_t i=0;i<480;++i)(*channel)[channel->size()-1-i]*=float(i)/479.f;
    };
    Performance comparison;
    // Two bars at each setting, two passes. Only Body changes. No gain matching.
    for(int body : {0,96,0,96}){
        auto s=examples();
        auto& p=s.patterns[0];
        p.level[Kick]=127;p.level[Bass]=p.level[Open]=p.level[Closed]=38;
        p.kickBody=body;
        if(!comparison.engine.load(s))throw std::runtime_error("Kick comparison load");
        comparison.set(Op::Play);comparison.run(32);fade(comparison);
    }
    comparison.save(folder/"Kick-Body-AB.wav");

    Performance song;
    if(!song.engine.load(response()))throw std::runtime_error("Response load");
    song.set(Op::Play);song.run(16);song.ride();
    song.run(8);song.set(Op::Slot,1);song.run(24);
    for(int v:{80,87,98,91,78,64,52,43}){
        song.set(Op::Cutoff,v,Answer);song.run(2);
    }
    song.set(Op::CutoffRelease,0,Answer);
    song.set(Op::Mute,1,Bass);song.run(16);
    song.set(Op::Mute,0,Bass);song.set(Op::Mute,1,Kick);song.run(8);
    song.set(Op::Slot,0);song.run(8);song.set(Op::Mute,0,Kick);
    song.run(32);fade(song);song.save(folder/"Response.wav");

    {
    // Same preset, engine and Fill implementation as the application.
    Performance jam;
    if(!jam.engine.load(after16()))throw std::runtime_error("After 16 load");
    jam.set(Op::Play);
    jam.set(Op::Meet,8,Closed,2);
    jam.run(64);
    jam.set(Op::Gen,1);jam.set(Op::Live,0,Answer);
    for(int i=0;i<4;i++){
        jam.run(16);
        auto state=jam.engine.snapshot();
        FillRequest req;
        req.mode=FillMode::Answer;req.source=Bass;req.part=Answer;
        req.first=req.from=0;req.last=req.to=15;req.gen=true;
        req.seed=int((state.run*1291u+state.nextReply*269u)&0x7fffffffu);
        req.variation=i%3;
        const auto result=fill(state.session.patterns[0],req);
        Command reply{Op::Reply,Answer,state.nextReply};
        reply.row=result.row;reply.revision=state.revision;reply.run=state.run;
        if(!result.ok || !jam.engine.apply(reply))throw std::runtime_error("Missing live reply");
        std::cout << "Live S2 bar " << state.nextReply+1 << " steps";
        for(int j=0;j<16;++j)if(reply.row.hit[j])std::cout << " " << j+1 << "/" << int(reply.row.note[j]);
        std::cout << '\n';
    }
    jam.run(16);
    if(jam.engine.snapshot().replyNumber!=4)throw std::runtime_error("Missing reply 4");
    jam.set(Op::Cancel);
    FillRequest req;req.gen=true;req.mode=FillMode::Continue;req.replace=true;
    req.seed=158;req.variation=1;
    const auto state=jam.engine.snapshot();
    const auto ending=fill(state.session.patterns[0],req);
    Command edit{Op::Keep,Bass,0,1};edit.row=ending.row;edit.revision=state.revision;
    if(!ending.ok || !jam.engine.apply(edit))throw std::runtime_error("Continue");
    jam.set(Op::Gen,0);jam.run(32);
    jam.set(Op::Throw,1,Bass);jam.run(16);jam.set(Op::Slot,1);jam.run(64);
    fade(jam);jam.save(folder/"After-16-Live.wav");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Usage: emx_render OUTPUT_DIRECTORY");
        render(argv[1]);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
