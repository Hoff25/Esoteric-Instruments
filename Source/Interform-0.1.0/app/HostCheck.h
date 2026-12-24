#pragma once
#include "Engine.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>

namespace inter {
// In a dated playtest only. The callback never touches files, clocks or JUCE messages.
// Each instance owns its own report. No audio, MIDI, timestamps of gestures or project names.
class HostCheck {
    using File=juce::File;
    using String=juce::String;
    using Time=juce::Time;
    std::atomic<bool> enabled{false};
    std::atomic<int> blocks{0},main{0},aux{0},auxBus{0},dual{0},both{0},output{0},offline{0},
        changedX{0},changedY{0},changedDetail{0},modes{0},lastSize{0},reads{0},writes{0};
    float x=0,y=0,c=0;
    File marker,report;
    String host;
    juce::int64 until=0;
    int lastWritten=-1;
    juce::uint32 next=0;
public:
    bool active()const noexcept{return enabled.load(std::memory_order_relaxed);}
    void begin(){
        auto module=File::getSpecialLocation(File::currentExecutableFile);
        auto folder=module.getParentDirectory().getParentDirectory().getParentDirectory().getParentDirectory();
        if(module.getFileName()!="Interform.vst3"||folder.getParentDirectory().getFileName()!="playtests")return;
        if(juce::PluginHostType().isBitwigStudio())host="Bitwig";
        else if(File::getSpecialLocation(File::hostApplicationPath).getFileName()=="Probe.exe")host="Probe";
        else return;
        marker=folder.getChildFile(host+".arm");
        if(!marker.existsAsFile()||marker.getSize()>32)return;
        auto now=Time::currentTimeMillis();
        until=marker.loadFileAsString().trim().getLargeIntValue();
        if(until<=now||until-now>600000)return;
        report=folder.getChildFile(host+"-"+String(until)+"-"+juce::Uuid().toString()+".json");
        enabled=true;
    }
    void state(bool saving) noexcept {if(active())++(saving?writes:reads);}
    void observe(const Params& p,const float* peaks,bool hasAux,int frames,bool bounce) noexcept {
        if(!active()||frames==0)return;
        const bool split=p[Split]>.5f;
        const bool a=std::max(peaks[0],peaks[1])>1.e-5f;
        const bool b=hasAux&&!split&&std::max(peaks[2],peaks[3])>1.e-5f;
        if(a)++main;
        if(b)++aux;
        if(hasAux&&!split)++auxBus;
        if(split)++dual;
        if(a&&b)++both;
        if(std::max(peaks[4],peaks[5])>1.e-5f)++output;
        if(bounce)++offline;
        if(blocks.load()!=0){
            if(x!=p[X])++changedX;
            if(y!=p[Y])++changedY;
            if(c!=p[Detail])++changedDetail;
        }
        x=p[X];y=p[Y];c=p[Detail];modes.fetch_or(1<<int(p[Mode]));lastSize=frames;++blocks;
    }
    void flush(bool force=false){
        if(!active())return;
        auto tick=Time::getMillisecondCounter();
        if(!force&&next&&juce::int32(tick-next)<0)return;
        next=tick+1000;
        if(!marker.existsAsFile()||marker.getSize()>32||marker.loadFileAsString().trim()!=String(until)){
            enabled=false;return;
        }
        int n=blocks.load();
        if(Time::currentTimeMillis()>=until)enabled=false;
        if(n==0||(!force&&n==lastWritten))return;
        auto* counters=new juce::DynamicObject();juce::var data(counters);
        auto add=[&](const char* name,int value){counters->setProperty(name,value);};
        counters->setProperty("host",host);add("blocks",n);add("lastBlockSize",lastSize);
        add("mainSignal",main);add("externalBus",auxBus);add("externalSignal",aux);add("bothSignals",both);
        add("dualMono",dual);add("outputSignal",output);add("offlineBlocks",offline);
        add("xChanges",changedX);add("yChanges",changedY);add("complexityChanges",changedDetail);
        add("modesBitmask",modes);add("stateReads",reads);add("stateWrites",writes);
        if(report.replaceWithText(juce::JSON::toString(data)))lastWritten=n;
        else enabled=false;
    }
};
}
