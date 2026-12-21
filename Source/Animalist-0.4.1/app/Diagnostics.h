// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Runtime.h"
#include <algorithm>
#include <chrono>
#include <vector>

namespace studio {

// Filled by the render owner only. Stop is separate from the 64-command drain.
struct BlockActivity {
    struct Control { emx::Command command; bool rejected; };
    std::array<Control,65> controls{};
    unsigned count=0;
    float peak=0;
    int step=-1, slot=0, take=0, tempo=0;
    bool playing=false, fault=false;
};

class DiagnosticHistory {
public:
    using Ns=std::int64_t;
    static Ns now() noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    struct Row {
        Ns start, gap, work;
        std::uint64_t commandEnd, generation, missed;
        int frames, previous, rate, tempo, step, slot, take;
        float peak;
        unsigned commands;
        bool playing, fault;
        bool spaced() const noexcept {return previous && double(gap)*rate>1.e9*previous;}
        bool late() const noexcept {return previous && double(gap)*rate>1.5e9*previous;}
        bool slow() const noexcept {return double(work)*rate>1.e9*frames;}
    };
    struct Device {
        Ns when=0;
        std::uint64_t generation=0, discarded=0;
        juce::String name;
        int rate=0, frames=0;
        bool opened=false, lost=false, overflow=false, fault=false, silent=false;
    };

    // Both cursors use sequential consistency. Once the UI raises copying and
    // reads published, at most one already-admitted block plus 96 more may
    // write beyond that point. The UI never reads this reserved part of either
    // ring. A preempted UI costs history (counted), never an audio-thread wait.
    static constexpr unsigned allowance=96;
    static constexpr unsigned rows=245760; // >5 seconds even at 48 kHz, one frame
    static constexpr unsigned commands=8192;
    static constexpr unsigned controlSlots=2*commands;
    static_assert((allowance+1)*65 < controlSlots-commands);
    static constexpr Ns window=5000000000LL;
    DiagnosticHistory():ring(rows),controls(controlSlots) {
        saved.reserve(rows);
        savedControls.reserve(commands);
    }

    // Called with the device quiescent, including between endpoint generations.
    void device(Device change) {
        if(change.opened){
            previous=0;
            generation=change.generation;
            sampleRate=change.rate;
        }
        devices[deviceCount++ % devices.size()]=change;
    }

    BlockActivity activity;
    void append(Ns start,int frames,Metrics& stats,Ns syntheticEnd=0) noexcept {
        const auto gap=previous ? start-lastStart : 0;
        auto& a=activity;
        Row r{start,gap,0,commandCount+a.count,generation,missed,frames,previous,sampleRate,
              a.tempo,a.step,a.slot,a.take,a.peak,a.count,a.playing,a.fault};
        previous=frames;
        lastStart=start;
        if(r.late())++stats.lateStarts;
        stats.worstGapMs=std::max(stats.worstGapMs,double(gap)*1.e-6);
        const bool pin=copying.load();
        if(!pin)whileCopying=0;
        const bool store=!pin || whileCopying<allowance;
        if(store){
            if(pin)++whileCopying;
            for(unsigned i=0;i<a.count;++i)
                controls[commandCount++ % controlSlots]=a.controls[i];
        }else ++missed;
        r.work=(syntheticEnd ? syntheticEnd : now())-start;
        measure(stats,r.work,frames,sampleRate);
        if(store){
            ring[next++ % rows]=r;
            published.store(next);
        }
    }
    static void measure(Metrics& stats,Ns work,int n,int rate) noexcept {
        const double load=double(work)*rate/(1.e9*n);
        stats.worstMs=std::max(stats.worstMs,double(work)*1.e-6);
        stats.maxLoad=std::max(stats.maxLoad,load);
        if(load>1.)++stats.late;
    }

    // UI thread only. Take a copy of completed blocks, newest first. Vectors
    // have full capacity before the device starts. All text generation is deferred.
    bool capture(std::uint64_t refused,bool fault,bool overflow,Ns syntheticTime=0) noexcept {
        if(retained || !deviceCount)return false;
        copying.store(true);
        auto end=published.load();
        markTime=syntheticTime ? syntheticTime : now();
        const auto limit=std::min<std::uint64_t>(end,rows-allowance-1);
        saved.clear();
        savedControls.clear();
        covered=false;
        for(std::uint64_t i=0;i<limit;++i){
            const auto& row=ring[--end % rows];
            // An old generation (or a long gap) cannot supply a missing left edge.
            // A callback exactly on the boundary needs no preceding context.
            if(row.start<markTime-window){
                covered=!saved.empty() && saved.back().generation==row.generation &&
                        saved.back().missed==row.missed && !saved.back().late();
                break;
            }
            saved.push_back(row);
            if(row.start==markTime-window){covered=true;break;}
        }
        if(!saved.empty()){
            const auto last=saved.front().commandEnd;
            const auto first=saved.back().commandEnd-saved.back().commands;
            controlBase=std::max(first,last>commands ? last-commands : 0);
            for(auto i=controlBase;i<last;++i)savedControls.push_back(controls[i % controlSlots]);
        }
        copying.store(false);
        savedDevices=devices;
        savedDeviceCount=deviceCount;
        savedRefused=refused;
        savedFault=fault;
        savedOverflow=overflow;
        retained=true;
        return true;
    }
    void discard() {retained=false;}
    bool marked() const {return retained;}
    juce::String report() const;
private:
    std::vector<Row> ring;
    std::vector<BlockActivity::Control> controls;
    std::atomic<bool> copying{false};
    std::atomic<std::uint64_t> published{0};
    std::uint64_t next=0, commandCount=0, generation=0, missed=0;
    unsigned whileCopying=0;
    Ns lastStart=0;
    int previous=0, sampleRate=0;
    std::array<Device,64> devices{}, savedDevices{};
    std::uint64_t deviceCount=0, savedDeviceCount=0, savedRefused=0, controlBase=0;
    std::vector<Row> saved;
    std::vector<BlockActivity::Control> savedControls;
    Ns markTime=0;
    bool retained=false, covered=false, savedFault=false, savedOverflow=false;
};
}
