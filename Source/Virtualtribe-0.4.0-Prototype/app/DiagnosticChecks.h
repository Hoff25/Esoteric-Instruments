// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Diagnostics.h"
#include <cmath>

namespace studio {
inline bool runDiagnosticChecks(juce::String& details){
    using namespace emx;
    bool passed=true;
    auto check=[&](bool ok,const juce::String& label){
        passed=passed && ok;
        details<<(ok?"PASS ":"FAIL ")<<label<<"\n";
    };
    {
        DiagnosticHistory h;
        Metrics m;
        constexpr std::int64_t start=1000000000;
        h.device({start,1,0,"Injected",48000,480,true});
        check(h.capture(0,false,false,start) && h.report().contains("MISSING history"),
              "Mark flags missing callbacks");
        h.discard();
        h.activity.playing=true;
        h.activity.slot=1;
        h.activity.step=6;
        h.activity.peak=.5f;
        h.activity.tempo=1500;
        h.append(start,480,m,start+100000);
        h.activity.controls[0]={{Op::Tube,0,0,42},false};
        h.activity.count=1;
        h.append(start+16000000,960,m,start+16100000); // 16 ms interval vs 10 ms
        h.activity.count=0;
        h.append(start+36000000,240,m,start+42000000); // 6 ms work vs 5 ms
        h.capture(0,false,false,start+43000000);
        const auto first=h.report();
        check(m.lateStarts==1 && m.late==1 && std::abs(m.worstGapMs-20.)<1.e-6 &&
              first.contains("late starts (>1.5x)=1") && first.contains("Slow renders (>current block budget)=1") &&
              first.contains("16.000/10.000  0.100/20.000") && first.contains("20.000/20.000  6.000/5.000") &&
              first.contains("LATE  Tube(0,0,42)") && first.contains("BPM SLOW") &&
              first.contains("SHORT") && first.contains("0.500  B/7"),
              "injected late start and slow work distinguished with variable buffers, step, peak and control");
        const auto next=start+100000000;
        h.device({next,3,0,"Restart",48000,1,true});
        h.activity.playing=false;
        for(std::int64_t i=0;i<DiagnosticHistory::rows+10;++i){
            const auto time=next+i*1000000000/48000;
            h.append(time,1,m,time+100);
        }
        const auto markTime=next+(DiagnosticHistory::rows+10LL)*1000000000/48000;
        check(m.lateStarts==1 && !h.capture(2,true,true,markTime) && h.report()==first,
              "restart resets interval and a second Mark preserves the first through wrap");
        h.discard();
        check(h.capture(0,false,false,markTime) && h.report().contains("5 s window") &&
              h.report().contains("callbacks=240000"),"full five seconds at 48 kHz with one-frame callbacks after wrap");
    }

    {
        DiagnosticHistory h;
        Metrics m;
        constexpr std::int64_t start=1000000000LL,block=10000000LL;
        auto at=[&](int i){return start+i*block;};
        auto append=[&](int i){h.append(at(i),480,m,at(i)+100000);};
        auto report=[&](int i){
            h.discard();
            return h.capture(0,false,false,at(i)+200000) ? h.report() : juce::String{};
        };
        h.device({start,1,0,"Old",48000,480,true});
        append(0);
        h.device({at(1),1,0,"Old",48000,480,false,true});
        h.device({at(610),3,0,"New",48000,480,true});
        append(610);
        const auto first=report(610);
        check(first.contains("SHORT or incomplete history") && first.contains("callbacks=1") && m.lateStarts==0,
              "long disconnect followed by one callback cannot fill Mark history");
        for(int i=611;i<=1120;++i)append(i);
        check(report(1120).contains("5 s window"),"continuous post-restart callbacks recover full window");
        h.device({at(1121),3,0,"New",48000,480,false,true});
        h.device({at(1148),5,0,"Final",48000,480,true});
        for(int i=1148;i<=1300;++i)append(i);
        const auto over=report(1300);
        check(over.contains("SHORT or incomplete history")&&over.contains("#3 lost")&&over.contains("#5 open")&&m.lateStarts==0,
              "mid-window device loss flags incomplete coverage without inventing a late start");
        for(int i=1301;i<=1710;++i)append(i);
        append(1740);
        const auto late=report(1740);
        check(late.contains("300.000/10.000")&&late.contains("late starts (>1.5x)=1")&&
              late.contains("SHORT or incomplete history")&&m.lateStarts==1,
              "same-generation 300 ms interruption preserves start gap and flags incomplete coverage");
        append(2250);
        const auto boundary=report(2250);
        check(boundary.contains("SHORT or incomplete history")&&boundary.contains("callbacks=1"),
              "a boundary-spanning gap is not complete history");
        for(int i=2251;i<=2790;++i)append(i);
        check(report(2790).contains("5 s window"),"old interruption expires after continuous callbacks");
    }

    for(int rate:{44100,48000}){
        const juce::String hz=juce::String(rate)+" Hz";
        std::vector<Event> a(8192),b(8192);
        Trace leftTrace{a.data(),a.size()},rightTrace{b.data(),b.size()};
        Runtime on,off;
        off.setDiagnosticsEnabled(false);
        on.link.offlineEngine().trace(&leftTrace);
        off.link.offlineEngine().trace(&rightTrace);
        auto start=[&](Runtime& d){
            d.link.replace(response());
            d.rate=rate;d.frames=512;d.name="Synthetic";
            d.link.begin(rate);d.beginHistory();d.accepting=true;
        };
        start(on);start(off);
        float l[512]{},r[512]{},l2[512]{},r2[512]{};
        float* output[]={l,r};
        float* reference[]={l2,r2};
        constexpr int lengths[]={1,64,257,512,39,127,411};
        bool same=true,marked=false;
        float maxDiff=0;
        for(int i=0;i<960;++i){
            const int n=lengths[i%7];
            for(auto* d:{&on,&off}){
                if(i==0)d->link.submit({Op::Play});
                if(i==180)d->link.submit({Op::Slot,0,0,1});
                if(i%11==0)d->link.submit({Op::Cutoff,0,0,i%125});
                if(i%17==0)d->link.submit({Op::Mute,Kick,0,(i/17)%2});
                if(i%23==0)d->link.submit({Op::Preview,Closed});
                if(i%53==0)d->link.submit({Op::Preview,Snare});
                if(i%19==0)d->link.submit({Op::Cutoff,Answer,0,(i+8)%125});
                if(i%29==0)d->link.submit({Op::KickBody,Kick,0,(i+63)%128});
                if(i==860)d->link.submit({Op::Stop});
                if(i==900)d->link.submit({Op::Play});
                d->link.flush();
            }
            on.protectedCallback(output,2,n,[]() noexcept {});
            off.protectedCallback(reference,2,n,[]() noexcept {});
            for(int j=0;j<n;++j){
                const float dl=std::abs(l[j]-l2[j]),dr=std::abs(r[j]-r2[j]);
                same=same && std::isfinite(dl) && std::isfinite(dr);
                maxDiff=std::max(maxDiff,std::max(dl,dr));
            }
            if(i==150)marked=on.mark() && !off.mark();
        }
        same=same && leftTrace.used && !leftTrace.overflow && !rightTrace.overflow &&
             leftTrace.used==rightTrace.used && !on.link.failed() && !off.link.failed();
        for(size_t i=0;same && i<leftTrace.used;++i){
            const auto& x=a[i];const auto& y=b[i];
            same=x.sample==y.sample && x.kind==y.kind && x.slot==y.slot && x.step==y.step &&
                 x.part==y.part && x.value==y.value && x.gain==y.gain;
        }
        check(same && maxDiff<=1.e-6f && marked,"diagnostics on/off "+hz+"  events="+
              juce::String(int(leftTrace.used))+"  maximum stereo error="+juce::String(maxDiff,9));
        on.link.submit({Op::Tube,0,0,50});
        on.disconnect(true);off.disconnect();
        const auto before=on.markReport();
        start(on);
        on.protectedCallback(output,2,512,[]() noexcept {});
        check(on.hasMark() && !on.mark() && before.contains("Synthetic") &&
              before.contains("Cutoff(") && before==on.markReport(),"immutable capture through simulated loss "+hz);
        on.discardMark();
        check(!on.hasMark() && on.markReport().isEmpty() && on.mark() &&
              on.markReport().contains("pending discarded=1") && on.markReport().contains("#3  512  fresh"),
              "discard allows new capture with loss count and fresh interval "+hz);
        on.disconnect();
    }
    return passed;
}
}
