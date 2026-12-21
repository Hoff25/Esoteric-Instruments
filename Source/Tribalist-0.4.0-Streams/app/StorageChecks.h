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
    auto dialogue=wave(16,1,false);
    dialogue.append("VDAT\x03\x00\x00\x00" "xyz",11);
    static_cast<unsigned char*>(dialogue.getData())[4]=50;
    auto voice=importTestWave(dialogue);
    check(voice && voice->pcm.size()==1 && voice->pcm[0]==-.5f,"tolerate absent final VDAT padding only");
    dialogue.setSize(dialogue.getSize()-1);
    reject(dialogue,"truncated dialogue metadata");
    auto truncatedPcm=wave(16,1,false);
    truncatedPcm.setSize(truncatedPcm.getSize()-1);
    reject(truncatedPcm,"truncated dialogue PCM");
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

    // Exercise every possible assignment, including four assets used only
    // by the two granular lanes across the two patterns.
    Session devices;
    Bank clips{};
    for(int i=0;i<12;++i){
        auto clip=std::make_shared<Asset>();
        clip->rate=8000;
        clip->name=String("Clip-")+String(i)+".wav";
        clip->pcm={float(i)/16.f,-.25f,0.f};
        clips[i]=clip;
    }
    for(int slot=0;slot<2;++slot){
        auto& pattern=devices.patterns[slot];
        int id=userBase+6*slot;
        for(int drum:{Kick,Open,Closed,Snare})pattern.sound[drum].source=id++;
        auto& d=pattern.devices;
        d.kick[KOn]=slot;
        d.kick[KTail]=slot?127:0;
        d.voice[0][VSource]=id++;
        d.voice[1][VSource]=id;
        d.voice[1][VShred]=slot?127:1;
        d.hits[0]=slot?0x8001:0xaaaa;
        d.hits[1]=slot?0xffff:0x5555;
        d.field[Seed]=slot?127:0;
    }
    const auto portable=dir.getChildFile("Device patches.emxstudy");
    const auto v4=encode(devices);
    auto version=[](const MemoryBlock& bytes){
        return bytes.getSize()>=8 ? int(ByteOrder::littleEndianInt(
            static_cast<const std::uint8_t*>(bytes.getData())+4)) : -1;
    };
    MemoryBlock opened;
    bool complete=version(metadata)==3 && metadata.getSize()==9812 &&
                  version(v4)==4 && v4.getSize()==10228 &&
                  !writeSession(portable,devices) && !portable.exists() &&
                  writeSession(portable,devices,clips) && readSession(portable,dest,restored,&opened) &&
                  version(opened)==4 && encode(dest)==v4 && dest.patterns[1].devices.hits[1]==65535 &&
                  dest.patterns[0].devices.kick[KTail]==0 && dest.patterns[1].devices.voice[1][VShred]==127;
    for(int i=0;i<12;++i)
        complete=complete && restored[i] && restored[i]->name==clips[i]->name && restored[i]->pcm==clips[i]->pcm;
    check(complete,"v4 round trip, both device patches, masks, field settings and all 12 assigned WAVs");
    String migration;
    check(!writeSession(save,devices,clips,false,nullptr,nullptr,nullptr,&migration) &&
          migration.contains("Save As") && save.hasIdenticalContentTo(moved),
          "device edits require Save As to preserve v3");
    check(writeSession(portable,Session{},Bank{},false,nullptr,&opened) &&
          readSession(portable,dest,restored,&opened) && version(opened)==4 && restored==Bank{} &&
          writeSession(portable,devices,clips,false,nullptr,&opened),
          "reset and re-edit devices without downgrading an existing v4 session");
    dest=devices;
    check(decode(metadata,dest) && encode(dest)==metadata && !dest.patterns[1].devices.kick[KOn] &&
          !dest.patterns[0].devices.hits[0] && !dest.patterns[1].devices.hits[1],
          "opening v3 clears prior device triggers and retains exact v3 metadata");

    // Change pattern B inside the wire format and repair the checksum, so
    // failures exercise field validation independently of the writer.
    auto rejectDevice=[&](size_t field,std::uint32_t value){
        auto data=v4;
        if(data.getSize()!=10228) return false;
        auto* raw=static_cast<std::uint8_t*>(data.getData());
        const auto n=data.getSize();
        auto put=[&](size_t at,std::uint32_t word){
            for(int i=0;i<4;++i)raw[at+i]=std::uint8_t(word>>(8*i));
        };
        put(n-8-4*(KCount+2*VCount+2+FCount)+4*field,value);
        std::uint32_t hash=2166136261u;
        for(size_t i=0;i<n-4;++i)hash=(hash^raw[i])*16777619u;
        put(n-4,hash);
        return !decode(data,dest) && encode(dest)==metadata;
    };
    check(rejectDevice(KOn,2) && rejectDevice(KCount+VSource,3) &&
          rejectDevice(KCount+VCount+VSource,userBase+userCount) &&
          rejectDevice(KCount+2*VCount,65536) && rejectDevice(KCount+2*VCount+2+Seed,128),
          "v4 rejects checksum-valid invalid kick, voice sources, hit mask and field seed atomically");
    Session streams=devices;
    for(int i=12;i<16;++i){
        auto clip=std::make_shared<Asset>();clip->name=String(i)+".wav";clip->rate=8000;
        clip->pcm={.17f,-.08f,.1f};clips[i]=clip;
        auto& sd=streams.patterns[(i-12)/2].devices;
        const int row=2+i%2;
        sd.voice[row][VSource]=userBase+i;
        sd.voice[row][VFlutter]=i;
        sd.hits[row]=1<<row;sd.cycle[row]=i-1;
    }
    streams.streamMute[1]=streams.streamMute[streamCount]=1;
    const auto fresh=dir.getChildFile("Streams.emxstudy");
    const auto v5=encode(streams);
    check(version(v5)==5 && v5.getSize()==10600 &&
          writeSession(fresh,streams,clips) && readSession(fresh,dest,restored,&opened) &&
          version(opened)==5 && encode(dest)==v5 && restored[15] && restored[12] &&
          dest.streamMute[1] && dest.streamMute[streamCount] &&
          dest.patterns[1].devices.cycle[3]==14 && dest.patterns[1].devices.voice[3][VFlutter]==15,
          "v5 round trip four streams, group and individual mutes and sixteen WAVs");
    check(!writeSession(portable,streams,clips,false,nullptr,nullptr,nullptr,&migration) &&
          migration.contains("Save As") && readSession(portable,dest,restored,&opened) &&
          version(opened)==4 && encode(dest)==v4,"protect v4 from silent schema upgrade");
    streams.patterns[1].devices.cycle[2]=0;
    check(encode(streams).getSize()==0,"reject zero cycle");
    streams.patterns[1].devices.cycle[2]=13;streams.streamMute[3]=2;
    check(encode(streams).getSize()==0,"reject malformed stream mute");
    return passed;
}
} // namespace studio
