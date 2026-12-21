// SPDX-License-Identifier: AGPL-3.0-only
#include "Exports.h"
#include "Devices.h"
#include "Rack.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace studio {
namespace {
using juce::File;
using juce::String;
using namespace emx;
constexpr int rate=48000;
constexpr int drums[]={Kick,Open,Closed,Snare};
constexpr const char* names[]={"01 Kick","6A Open hat","6B Closed hat","S1 Bass","02 Snare","S2 Answer"};
constexpr const char* voiceNames[]={"Voice A","Voice B","Voice C","Voice D"};
const char* conflict="That name is taken. Choose a new name.";
const char* ioError="Could not write export. Check permissions, path length and free space.";

void require(bool ok,const char* message){
    if(!ok) throw String(message);
}

// On Windows, MoveFileW commits a sibling in one rename and refuses an existing
// destination even if it appeared during rendering. JUCE moveFileTo may replace.
// Only remove files we created, never a conflicting entry or an unknown child.
struct Staging {
    File path;
    bool directory;
    std::vector<File> files;

    Staging(const File& target,bool folder)
        : path(target.getSiblingFile(".vt-"+juce::Uuid().toString()+".tmp")),directory(folder){
        if(directory)require(CreateDirectoryW(path.getFullPathName().toWideCharPointer(),nullptr)!=0,ioError);
    }
    ~Staging(){
        for(const auto& f:files)DeleteFileW(f.getFullPathName().toWideCharPointer());
        if(directory)RemoveDirectoryW(path.getFullPathName().toWideCharPointer());
    }
    void write(const String& name,const void* bytes,DWORD count){
        files.push_back(directory ? path.getChildFile(name) : path);
        HANDLE h=CreateFileW(files.back().getFullPathName().toWideCharPointer(),GENERIC_WRITE,0,
                             nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE){
            files.pop_back();
            throw String(ioError);
        }
        DWORD wrote=0;
        LARGE_INTEGER size{};
        const bool ok=WriteFile(h,bytes,count,&wrote,nullptr) && wrote==count &&
                      FlushFileBuffers(h) && GetFileSizeEx(h,&size) && size.QuadPart==count;
        const bool closed=CloseHandle(h)!=0;
        require(ok && closed,ioError);
    }
    void text(const String& name,const String& content){
        write(name,content.toRawUTF8(),DWORD(content.getNumBytesAsUTF8()));
    }
    void publish(const File& target){
        if(!MoveFileW(path.getFullPathName().toWideCharPointer(),target.getFullPathName().toWideCharPointer()))
            throw String(target.exists()?conflict:ioError);
        files.clear();
        directory=false;
    }
};

using Used=std::array<bool,userCount>;
Used prepare(Engine& engine,const Session& session,const Bank& bank,bool drumKit){
    require(engine.prepare(rate),"Cannot prepare offline audio.");
    Used used{};
    const auto bindSource=[&](int source){
        if(source<userBase) return;
        const int index=source-userBase;
        require(index<userCount,"Invalid sample ID.");
        if(used[index]) return;
        const auto& a=bank[index];
        require(a!=nullptr,"Missing sample. Relink or replace it before exporting.");
        require(a->rate>=8000 && a->rate<=192000 && !a->pcm.empty() && a->pcm.size()<=size_t(8*a->rate) &&
                a->name.isNotEmpty() && a->name.getNumBytesAsUTF8()<=1024 &&
                !a->name.containsAnyOf("\\/:\t\r\n") &&
                std::all_of(a->pcm.begin(),a->pcm.end(),[](float v){return std::isfinite(v) && std::abs(v)<=1;}),
                "Invalid imported sample. Relink or replace it before exporting.");
        Command bind{Op::Bind,0,0,source};
        bind.sample=a->view();
        require(engine.apply(bind),"Could not bind an imported sample.");
        used[index]=true;
    };
    for(int slot=0;slot<2;++slot)if(drumKit || slot==session.slot){
        const auto& p=session.patterns[slot];
        for(int id:drums) bindSource(p.sound[id].source);
        // The kit writes the raw data of every bound ID. Never include a
        // private vocal recording solely because a granular voice uses it.
        if(!drumKit) for(const auto& voice:p.devices.voice) bindSource(voice[VSource]);
    }
    return used;
}

// Stop clears the effects and Mute cuts the voices. Instead remove only future
// triggers on this private engine, including pinned hits, at the exact downbeat.
void decay(Engine& engine,const Pattern& p){
    for(int v=0;v<streamCount;++v)if(p.devices.hits[v])
        require(engine.apply({Op::DeviceMask,v,0,0}),"Cannot start voice decay.");
    for(int id=0;id<Accent;++id)
        for(int step=0;step<p.length[id];++step)if(p.steps[id][step]){
            if(p.pin[id][step])require(engine.apply({Op::Pin,id,step,0}),"Cannot start decay.");
            require(engine.apply({Op::Toggle,id,step}),"Cannot start decay.");
        }
}

// Maximum 16 bars at 20 BPM plus 2 s = 55,872,000 PCM bytes. Keep only
// one file in memory. An isolated Preview also lets us trim quantised silence.
void render(Staging& output,const String& name,Engine& engine,const Session& s,
            int frames,bool tail,int shot=-1){
    require(engine.load(s) && engine.apply({shot<0?Op::Play:Op::Preview,shot<0?0:shot}),
            "Cannot start offline playback.");
    constexpr int block=4096;
    float left[block],right[block];
    const int total=frames+(tail?2*rate:0);
    std::vector<std::uint8_t> wav(44+6*total);
    auto* out=wav.data()+44;
    int last=0;
    for(int pos=0;pos<total;){
        if(pos==frames)decay(engine,s.patterns[s.slot]);
        const int n=std::min(block,(pos<frames?frames:total)-pos);
        engine.process(left,right,n);
        require(!engine.snapshot().fault,"Audio safety stop during export.");
        for(int i=0;i<n;++i){
            const int remaining=total-pos-i-1;
            const double fade=tail && remaining<240 ? remaining/240. : 1.;
            for(float x:{left[i],right[i]}){
                require(std::isfinite(x) && std::abs(x)<1.f,"Invalid or clipped export. Reduce the output level.");
                const auto word=std::uint32_t(std::lround(8388607.*x*fade));
                if(word)last=pos+i+1;
                *out++=std::uint8_t(word);
                *out++=std::uint8_t(word>>8);
                *out++=std::uint8_t(word>>16);
            }
        }
        pos+=n;
    }
    engine.stop();
    if(shot>=0){
        if(!last)throw String("Silent hit in ")+name+". Check sample, gain and trim.";
        require(last<total,"One-shot exceeded its playback window.");
    }
    const int samples=shot<0 ? total : std::min(total,last+240);
    const int bytes=6*samples;
    juce::MemoryOutputStream header(wav.data(),44);
    header.write("RIFF",4);header.writeInt(36+bytes);header.write("WAVEfmt ",8);
    header.writeInt(16);header.writeShort(1);header.writeShort(2);
    header.writeInt(rate);header.writeInt(rate*6);header.writeShort(6);header.writeShort(24);
    header.write("data",4);header.writeInt(bytes);
    require(header.getDataSize()==44,ioError);
    output.write(name,wav.data(),DWORD(44+bytes));
}

String sourceName(int index){return "Source-"+String(index+userBase)+".wav";}

// Raw means the unedited mono floating-point data actually held by the session.
// The imported file's original stereo channels and metadata are not retained.
void writeSource(Staging& out,int index,const Asset& a){
    const int count=int(a.pcm.size()),bytes=count*4;
    juce::MemoryOutputStream wav(size_t(bytes+58));
    wav.write("RIFF",4);wav.writeInt(50+bytes);wav.write("WAVEfmt ",8);
    wav.writeInt(18);wav.writeShort(3);wav.writeShort(1);
    wav.writeInt(a.rate);wav.writeInt(4*a.rate);wav.writeShort(4);wav.writeShort(32);wav.writeShort(0);
    wav.write("fact",4);wav.writeInt(4);wav.writeInt(count);
    wav.write("data",4);wav.writeInt(bytes);
    for(float sample:a.pcm)wav.writeFloat(sample);
    require(wav.getDataSize()==size_t(bytes+58),ioError);
    out.write(sourceName(index),wav.getData(),DWORD(wav.getDataSize()));
}

void kit(Staging& out,Engine& engine,Session s,const Bank& bank,const Used& used){
    String map;
    map<<"Esoteric Devices / Tribalist sample set\r\n"
       <<"A and B one-shots, stereo 48 kHz PCM24. Each hit includes its insert, model Body and Tube ("
       <<s.tube<<"%). Track level 80, output 0 dB. No mutes, accent, rolls, delay or room.\r\n"
       <<"Source files contain unedited mono drum imports at the imported rate, 32-bit float.\r\n"
       <<"Sample start and end are in thousandths. Pitch is in semitones. Fade is in ms.\r\n";
    s.trim=0;
    for(int slot=0;slot<2;++slot){
        s.slot=slot;
        auto& p=s.patterns[slot];
        for(auto& mask:p.devices.hits)mask=0;
        map<<"\r\nPattern "<<(slot?"B":"A")<<"   Kick Body "<<p.kickBody<<"\r\n";
        for(int id:drums){
            const auto file=String(slot?"B ":"A ")+names[id]+".wav";
            auto& a=p.sound[id];
            s.mute[id]=p.accent[id]=a.delay=a.room=0;
            p.level[id]=80;
            const bool rain=id==Kick && a.source==0 && p.devices.kick[KOn];
            map<<file<<"    "<<(rain ? "Rainforest Kick" : Rack::name(a.source));
            // Rainforest decay can reach one beat (3 s at 20 BPM). Allow
            // another half second below for filter and DC release.
            double duration=rain ? 600./s.tempo : (a.source ? 1. : 1.8);
            if(a.source>=userBase){
                const int index=a.source-userBase;
                const auto& src=*bank[index];
                duration=double(src.pcm.size())/src.rate;
                map<<"    "<<src.name<<" ("<<sourceName(index)<<")";
            }
            if(a.source){
                duration*=std::exp2(-a.pitch/12.);
                map<<"    pitch "<<a.pitch<<" start "<<a.first<<" end "<<a.last
                   <<" fade "<<a.fade<<" gain "<<a.gain;
            }
            map<<"    insert "<<(a.insert==1?"filter":a.insert==2?"saturation":"off")<<" "<<a.amount<<"\r\n";
            render(out,file,engine,s,int(std::ceil((duration+.5)*rate)),false,id);
        }
    }
    for(int index=0;index<userCount;++index)if(used[index])writeSource(out,index,*bank[index]);
    out.text("Sample set.txt",map);
}
} // namespace

juce::String writeExport(const juce::File& destination,ExportKind kind,int bars,bool tail,
                         const emx::Session& session,const Bank& bank){
    try{
        const bool animals=session.instrument==Animalist;
        require(!animals||kind!=ExportKind::Kit,"Use Mix or Stems for Animalist.");
        require(kind==ExportKind::Mix || kind==ExportKind::Stems || kind==ExportKind::Kit,"Unknown export format.");
        require(emx::valid(session),"Cannot export an invalid session.");
        require(kind==ExportKind::Kit || bars==1 || bars==2 || bars==4 || bars==8 || bars==16,
                "Choose 1, 2, 4, 8 or 16 bars.");
        require(destination!=File{} && destination.getParentDirectory().isDirectory() &&
                !destination.getFileName().containsAnyOf(":") && !destination.getFileName().endsWithChar('.') &&
                destination.getFileName()==destination.getFileName().trimEnd(),"Choose a valid export location.");
        require(!destination.exists(),conflict);
        require(kind!=ExportKind::Mix || destination.hasFileExtension("wav"),"Choose a new .wav file.");
        Engine engine;
        const auto used=prepare(engine,session,bank,kind==ExportKind::Kit);
        Staging output(destination,kind!=ExportKind::Mix);
        if(kind==ExportKind::Kit)kit(output,engine,session,bank,used);
        else{
            // First frame on or after the next downbeat, using the core's integral tick clock.
            const int bpm=animals?clockSpeed(session.tempo,session.master):session.tempo;
            const int frames=int((2400LL*rate*bars+bpm-1)/bpm);
            if(kind==ExportKind::Mix)render(output,{},engine,session,frames,tail);
            else{
                auto solo=session;
                auto& d=solo.patterns[session.slot].devices;
                const auto& programmed=session.patterns[session.slot].devices;
                if(!animals){
                    for(auto& mask:d.hits)mask=0;
                    for(int id=0;id<Accent;++id){
                        for(int i=0;i<Accent;++i)solo.mute[i]=int(i!=id);
                        render(output,String(names[id])+".wav",engine,solo,frames,tail);
                    }
                }else{
                    // All clocks and masks advance identically. Solo only the output.
                    solo.streamMute[streamCount]=0;
                    for(int v=0;v<streamCount;++v)if(programmed.hits[v]&((1<<programmed.cycle[v])-1)){
                        for(int i=0;i<streamCount;++i)solo.streamMute[i]=int(i!=v);
                        render(output,String(voiceNames[v])+".wav",engine,solo,frames,tail);
                    }
                }
                String info;
                info<<"Esoteric Devices / "<<(animals?"Animalist":"Tribalist")<<" stems    Pattern "<<(session.slot?"B":"A")<<"    "<<String(bpm*.1,1)
                    <<" BPM    "<<bars<<" bars"<<(tail?" + 2 s decay":"")<<"\r\n"
                    <<"Stereo 48 kHz PCM24. Align all WAVs at the same start time.\r\n"
                    <<(animals?"One generated stem per enabled stream.\r\n":"Six tracks with generated percussion. Keep S2 replies before export.\r\n")
                    <<"Each track plays solo, including muted parts, through its own inserts, sends, Tube and Trim.\r\n"
                    <<"Hats play independently. Solo processing means these stems may sum differently from the mix.\r\n";
                output.text("Stems.txt",info);
            }
        }
        output.publish(destination);
        return {};
    }catch(const juce::String& error){return error;}
    catch(...){return "Export failed. Check available memory and disk space.";}
}

#include "ExportChecks.h"
} // namespace studio
