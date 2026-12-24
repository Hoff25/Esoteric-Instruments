#include "Wav.h"
#include <filesystem>
#include <sstream>
#include <iomanip>
namespace slicer {
Source read(const File& path) {
    auto stream=path.createInputStream();
    if(!stream)throw std::runtime_error("Cannot open this file.");
    std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat().createReaderFor(stream.release(),true));
    if(!reader || reader->numChannels<1 || reader->numChannels>2 || reader->lengthInSamples<1 ||
       !(reader->sampleRate>=8000 && reader->sampleRate<=192000))
        throw std::runtime_error("Choose a non-empty mono or stereo WAV (8 to 192 kHz).");
    if(reader->lengthInSamples>reader->sampleRate*120)throw std::runtime_error("Choose a WAV of 120 seconds or less.");
    int frames=(int)reader->lengthInSamples;
    juce::AudioBuffer<float> buf((int)reader->numChannels,frames);
    if(!reader->read(buf.getArrayOfWritePointers(),buf.getNumChannels(),0,frames))
        throw std::runtime_error("Incomplete WAV data.");
    auto l=buf.getReadPointer(0),r=buf.getReadPointer(buf.getNumChannels()-1);
    return convert(path.getFullPathName().toStdString(),(int)reader->sampleRate,l,r,frames);
}
template<class SourceFn>
static void writeChunks(const File& file,int frames,SourceFn source) {
    juce::TemporaryFile temp(file);
    {
        auto s=temp.getFile().createOutputStream();
        if(!s||!s->openedOk())throw std::runtime_error("Cannot create output WAV.");
        auto bytes=frames*4;
        s->write("RIFF",4);s->writeInt(36+bytes);s->write("WAVEfmt ",8);s->writeInt(16);
        s->writeShort(1);s->writeShort(2);s->writeInt(rate);s->writeInt(rate*4);
        s->writeShort(4);s->writeShort(16);s->write("data",4);s->writeInt(bytes);
        source([&](const Audio& audio){
            for(auto f:audio)for(float v:{f.l,f.r})s->writeShort((short)std::clamp((int)std::lround(v*32768.),-32768,32767));
        });
        s->flush();
        if(s->getStatus().failed()||s->getPosition()!=bytes+44)throw std::runtime_error("WAV write failed.");
    }
    if(!temp.overwriteTargetFileWithTemporary())throw std::runtime_error("Cannot replace destination WAV.");
}
void write(const File& file,const Audio& audio) {
    writeChunks(file,int(audio.size()),[&](auto emit){emit(audio);});
}
void exportResult(const File& file,const Mix& m,bool loop){
    if(m.emptyB)throw std::runtime_error("B has no active slices.");
    for(auto& l:m.project.lane){
        std::error_code ec;
        File input(String::fromUTF8(l.src->path.c_str()));
        if(file==input||std::filesystem::equivalent(file.getFullPathName().toWideCharPointer(),input.getFullPathName().toWideCharPointer(),ec))
            throw std::runtime_error("Choose a new file to preserve your input.");
    }
    if(loop && m.drifting()){
        int frames=m.printFrames();
        writeChunks(file,frames,[&](auto emit){
            for(int start=0;start<frames;start+=m.cycle())
                emit(loopSpan(m,start,std::min(frames-start,m.cycle())));
        });
        return;
    }
    if(!loop || m.wrap.empty()){write(file,m.result);return;}
    Audio one(m.result.begin(),m.result.begin()+m.cycle());
    std::copy(m.wrap.begin(),m.wrap.end(),one.begin());
    write(file,one);
}
void storeTrace(const File& file,const Trace& t){
    if(!file.hasFileExtension("slicertrace"))throw std::runtime_error("Choose a .slicertrace filename.");
    std::ostringstream s;s.imbue(std::locale::classic());
    s<<"SLICER-TRACE-1 "<<t.period<<" "<<t.points.size()<<"\n"<<std::setprecision(9);
    for(auto& p:t.points)s<<p.frame<<" "<<p.x<<" "<<p.y<<"\n";
    auto data=s.str();
    if(!file.replaceWithData(data.data(),data.size()))throw std::runtime_error("Could not save this take.");
}
std::shared_ptr<const Trace> loadTrace(const File& f){
    const auto invalid=std::runtime_error("Invalid gesture. Choose a Slicer take.");
    if(!f.existsAsFile() || f.getSize()>300000)throw invalid;
    std::istringstream s(f.loadFileAsString().toStdString());s.imbue(std::locale::classic());
    auto t=std::make_shared<Trace>();
    std::string tag;int count=0,last=-1;
    if(!(s>>tag>>t->period>>count)||tag!="SLICER-TRACE-1"||count<1||count>5000||
       t->period<4800||t->period>rate*31)throw invalid;
    for(int i=0;i<count;++i){
        PointXY p{};
        if(!(s>>p.frame>>p.x>>p.y)||(!i&&p.frame!=0)||p.frame<=last||p.frame>=t->period||
           !(p.x>=0&&p.x<=1&&p.y>=0&&p.y<=1))throw invalid;
        t->points.push_back(p);last=p.frame;
    }
    if(s>>tag)throw invalid;
    return t;
}
std::shared_ptr<const Trace> sweep(){
    auto t=std::make_shared<Trace>();
    t->period=5*31440;
    t->points={{0,.08f,.18f},{10944,.33f,.92f},{27900,.55f,.81f},{35000,.46f,.92f},
        {41700,.08f,.53f},{65000,.14f,.38f},{72900,.94f,.74f},{89600,.92f,.85f},
        {94500,.96f,.9f},{105000,.16f,.98f},{128000,.24f,.77f},{136000,.63f,.12f},
        {145000,.75f,.91f},{154000,.15f,.24f}};
    return t;
}
}
