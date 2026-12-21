// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SessionFile.h"
#include <limits>

namespace studio {
inline bool runStorageChecks(const juce::File& dir,juce::String& report){
    using namespace emx;
    using namespace juce;
    bool passed=true;
    auto check=[&](bool ok,const String& label){
        report<<(ok?"PASS ":"FAIL ")<<label<<"\n";
        passed&=ok;
    };
    const auto reference=File::getCurrentWorkingDirectory().getChildFile("reference/V2");
    Session dest;
    Bank restored{};
    for(auto label:{"Response","Six.edited"}){
        auto src=reference.getChildFile(String(label)+".emxstudy");
        const auto protectedFile=dir.getChildFile(String("Protected-v2-")+label+".emxstudy");
        bool ok=src.getSize()==1824 && readSession(src,dest,restored);
        for(const auto& p:dest.patterns)
            for(int i=0;i<6;++i)
                ok&=p.length[i]==16 && !p.division[i] && !p.sound[i].source &&
                    !p.sound[i].insert && !p.sound[i].delay && !p.sound[i].room;
        if(String(label)=="Response") ok&=encode(dest)==encode(response());
        check(ok && src.copyFileTo(protectedFile) && !writeSession(protectedFile,Session{}) &&
              protectedFile.hasIdenticalContentTo(src),String("v2 default clocks, sound and protection ")+label);
        MemoryBlock bytes;
        bool corrupt=src.loadFileAsData(bytes) && bytes.getSize()==1824;
        if(corrupt){
            static_cast<char*>(bytes.getData())[55]^=1;
            corrupt=!decode(bytes,dest);
            bytes.setSize(1823);
        }
        check(corrupt && !decode(bytes,dest),String("reject damaged and short v2 ")+label);
    }

    auto wave=[](int bits,int channels,bool floating,int frames=1,int rate=48000){
        MemoryOutputStream out;
        const int stride=channels*bits/8,len=stride*frames;
        out.write("RIFF",4); out.writeInt(36+len+(len&1)); out.write("WAVEfmt ",8);
        out.writeInt(16); out.writeShort(floating?3:1); out.writeShort(short(channels));
        out.writeInt(rate); out.writeInt(rate*stride); out.writeShort(short(stride));
        out.writeShort(short(bits)); out.write("data",4); out.writeInt(len);
        for(int i=0;i<frames;++i) for(int j=0;j<channels;++j){
            if(floating) out.writeFloat(j?0.25f:-0.5f);
            else{
                for(int k=1;k<bits/8;++k) out.writeByte(0);
                out.writeByte(char(j?0x20:0xc0));
            }
        }
        if(len&1) out.writeByte(0);
        return out.getMemoryBlock();
    };
    const auto wav=dir.getChildFile("test-drum.wav");
    String error;
    auto importTestWave=[&](const MemoryBlock& data){
        error.clear();
        if(!wav.replaceWithData(data.getData(),data.getSize())) return std::shared_ptr<const Asset>{};
        return loadWave(wav,error);
    };
    for(int bits:{16,24,32}) for(int channels:{1,2}){
        auto a=importTestWave(wave(bits,channels,false));
        check(a && a->rate==48000 && a->pcm.size()==1 && a->pcm.front()==(channels==1?-0.5f:-0.125f),
              String("PCM decode ")+String(bits)+" bit, channels "+String(channels));
    }
    Bank bank{};
    bank[31]=importTestWave(wave(32,2,true,32,192000));
    bank[0]=importTestWave(wave(24,1,false,64000,8000));
    bank[3]=bank[0]; // unused
    check(bank[31] && bank[31]->pcm[0]==-0.125f && bank[0] && bank[0]->view().frames==64000,
          "float stereo, rate endpoints and eight second limit");
    auto reject=[&](MemoryBlock bytes,const String& label){
        check(!importTestWave(bytes) && error.isNotEmpty(),"reject WAV "+label);
    };
    reject(wave(16,1,false,64001,8000),"over eight seconds");
    reject(wave(16,3,false),"surround");
    reject(wave(16,1,false,1,7999),"invalid rate");
    auto bad=wave(32,1,true);
    auto* data=static_cast<unsigned char*>(bad.getData());
    data[47]=0x7f;data[46]=0xc0;
    reject(bad,"NaN");
    data[43]=0xff;
    reject(bad,"oversized chunk");
    bad.setSize(33);
    reject(bad,"truncated");

    Session s=response();
    auto& p=s.patterns[1];
    p.length[Bass]=15; p.division[Bass]=4;
    p.steps[Bass][63]=p.pin[Bass][63]=p.pin[Answer][51]=1;
    p.note[63]=64; p.gate[63]=31; p.note2[38]=38; p.gate2[38]=19;
    p.method[Bass]=2; p.seed[Bass]=std::numeric_limits<int>::max();
    p.sound[Snare]={userBase+31,-5,15,912,6,55,2,70,89,6};
    p.delaySteps=7;p.size=12;
    s.patterns[0].sound[Kick].source=userBase;
    s.patterns[0].sound[Open].source=userBase+31;
    auto save=dir.getChildFile("Portable.emxstudy");
    auto moved=dir.getChildFile("Relocated.emxstudy");
    const auto metadata=encode(s);
    check(writeSession(save,s,bank) && save.copyFileTo(moved) && readSession(moved,dest,restored) &&
          encode(dest)==metadata && restored[31] && restored[0] && !restored[3] &&
          restored[31]->name==wav.getFileName() && restored[31]->rate==192000 &&
          restored[31]->pcm==bank[31]->pcm && restored[0]->pcm==bank[0]->pcm &&
          dest.patterns[1].gate[63]==31 && dest.patterns[1].pin[Answer][51] &&
          dest.patterns[1].seed[Bass]==p.seed[Bass] && dest.patterns[1].sound[Snare].delay==89 &&
          moved.getSize()==juce::int64(metadata.getSize()+2*(16+wav.getFileName().getNumBytesAsUTF8())+4*(32+64000)),
          "portable A/B, deduplicate references, omit unused PCM, retain hidden notes and pins");
    check(!writeSession(save,examples(),bank,true) && !writeSession(save,s) &&
          save.hasIdenticalContentTo(moved),"interruption and missing binding preserve previous session");
    auto broken=std::make_shared<Asset>();
    broken->name="invalid.wav";broken->rate=44100;broken->pcm={std::numeric_limits<float>::infinity()};
    auto invalid=bank; invalid[31]=broken;
    check(!writeSession(save,s,invalid) && save.hasIdenticalContentTo(moved),"refuse nonfinite embedded PCM");
    MemoryBlock damage;
    bool loaded=moved.loadFileAsData(damage) && damage.getSize()>metadata.getSize();
    auto before=restored;
    if(loaded) static_cast<char*>(damage.getData())[damage.getSize()-5]^=1;
    auto badSave=dir.getChildFile("Broken-PCM.emxstudy");
    check(loaded && badSave.replaceWithData(damage.getData(),damage.getSize()) &&
          !readSession(badSave,dest,restored) && restored==before && encode(dest)==metadata &&
          !writeSession(badSave,s,bank),"reject damaged PCM atomically and protect damaged target");
    auto missing=dir.getChildFile("Missing.emxstudy");
    check(missing.replaceWithData(metadata.getData(),metadata.getSize()) &&
          readSession(missing,dest,restored) && restored==Bank{} &&
          dest.patterns[1].sound[Snare].source==userBase+31 &&
          !writeSession(missing,dest,restored) && writeSession(missing,dest,bank) &&
          readSession(missing,dest,restored) && restored[31] && restored[0],
          "missing IDs clear prior bindings, relink before save");
    return passed;
}
} // namespace studio
