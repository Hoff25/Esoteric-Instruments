#include "Files.h"
#include <filesystem>
namespace stamp {
using namespace juce;
Bank scan(const File& dir){
    auto list=dir.findChildFiles(File::findFiles,false,"*.wav");
    list.sort();return list;
}
Source readShot(const File& f,bool rhythm){
    if(!f.hasFileExtension("wav")||!f.existsAsFile())throw std::runtime_error("Missing sample or wrong format. Choose a WAV.");
    auto stream=f.createInputStream();
    if(!stream)throw std::runtime_error("Cannot open the sample.");
    std::unique_ptr<AudioFormatReader> reader(WavAudioFormat().createReaderFor(stream.release(),true));
    if(!reader||reader->sampleRate<8000||reader->sampleRate>192000||reader->lengthInSamples<1||
       reader->lengthInSamples>reader->sampleRate*(rhythm?32:8)||reader->numChannels<1||reader->numChannels>2)
        throw std::runtime_error(rhythm?"Choose a mono or stereo WAV loop of up to 32 seconds.":"Choose a mono or stereo WAV of up to 8 seconds, 8 to 192 kHz.");
    int n=int(reader->lengthInSamples);
    AudioBuffer<float> buf(int(reader->numChannels),n);
    if(!reader->read(buf.getArrayOfWritePointers(),buf.getNumChannels(),0,n))
        throw std::runtime_error("Incomplete WAV.");
    return slicer::convert(f.getFullPathName().toStdString(),int(reader->sampleRate),
                           buf.getReadPointer(0),buf.getReadPointer(buf.getNumChannels()-1),n);
}
Kit initial(const Bank& bank){
    Kit k;
    const int chosen[]={0,31,34,41,5,30,23,46};
    for(int row=0;row<rows;row++){
        auto prefix=String(chosen[row]).paddedLeft('0',3)+" - ";
        for(auto& f:bank)if(f.getFileName().startsWith(prefix)){
            try{k.lane[row].replace(readShot(f));}catch(const std::exception&){}
            break;
        }
    }
    return k;
}
static void protect(const Kit& kit,const File& f){
    for(auto& t:kit.lane)if(t.sample){
        auto src=pathOf(t.sample);
        std::error_code ec;
        if(f==src||std::filesystem::equivalent(f.getFullPathName().toWideCharPointer(),
              src.getFullPathName().toWideCharPointer(),ec))
            throw std::runtime_error("That is an input sample. Choose another filename.");
    }
}
void writeLoop(const Kit& k,const Loop& loop,const File& dest){
    protect(k,dest);
    if(!loop.audio||loop.peak<=0||loop.bpm!=k.bpm||loop.bars!=k.bars||int(loop.audio->size())!=k.frames())
        throw std::runtime_error("No audible loop yet. Check hits, samples and mutes.");
    slicer::write(dest,*loop.audio);
}
void saveSession(const Kit& kit,const File& dest,const File& bank){
    protect(kit,dest);
    XmlElement root("Stamp");
    root.setAttribute("version",1);root.setAttribute("bpm",kit.bpm);
    root.setAttribute("bars",kit.bars);root.setAttribute("tight",kit.tight);
    for(auto& t:kit.lane){
        auto* e=root.createNewChildElement("lane");
        if(t.sample){
            auto f=pathOf(t.sample);
            if(f.getParentDirectory()==bank)e->setAttribute("bank",f.getFileName());
            else e->setAttribute("file",f.getFullPathName());
        }
        e->setAttribute("db",t.db);e->setAttribute("pitch",t.pitch);
        e->setAttribute("start",t.start);e->setAttribute("length",t.length);
        e->setAttribute("mute",t.mute);e->setAttribute("solo",t.solo);e->setAttribute("reverse",t.reverse);
        String cells;for(auto v:t.hit)cells+=String(int(v));
        e->setAttribute("grid",cells);
    }
    if(!root.writeTo(dest))throw std::runtime_error("Could not save this pattern.");
}
Kit openSession(const File& f,const File& bank){
    auto fail=[](){throw std::runtime_error("Invalid RITUALIST project. Current pattern kept.");};
    if(f.getSize()>131072)fail();
    auto root=XmlDocument::parse(f);
    if(!root||!root->hasTagName("Stamp")||root->getIntAttribute("version")!=1||root->getNumChildElements()!=rows)fail();
    Kit k;k.bpm=root->getIntAttribute("bpm");k.bars=root->getIntAttribute("bars");k.tight=root->getBoolAttribute("tight",true);
    if(k.bpm<30||k.bpm>300||k.bars<1||k.bars>maxBars)fail();
    for(int i=0;i<rows;i++){
        auto* e=root->getChildElement(i);auto& t=k.lane[i];
        if(!e->hasTagName("lane"))fail();
        String local=e->getStringAttribute("bank"),path=e->getStringAttribute("file");
        if(local.isNotEmpty()){
            if(local.containsAnyOf("\\/:")||path.isNotEmpty())fail();
            t.sample=readShot(bank.getChildFile(local));
        }else if(path.isNotEmpty()){
            if(!File::isAbsolutePath(path)||path.startsWith("\\\\")||path.startsWith("//"))fail();
            t.sample=readShot(File(path));
        }
        t.db=e->getIntAttribute("db");t.pitch=e->getIntAttribute("pitch");
        t.start=e->getIntAttribute("start");t.length=e->getIntAttribute("length");
        t.mute=e->getBoolAttribute("mute");t.solo=e->getBoolAttribute("solo");t.reverse=e->getBoolAttribute("reverse");
        if(t.db< -48||t.db>6||t.pitch< -24||t.pitch>24||t.start<0||t.start>std::max(0,t.duration()-1)||
           t.length<0||t.length>t.duration()-t.start)fail();
        auto cells=e->getStringAttribute("grid");
        if(cells.length()!=int(t.hit.size())||!cells.containsOnly("012"))fail();
        for(int j=0;j<cells.length();j++)t.hit[j]=uint8_t(cells[j]-'0');
    }
    return k;
}
}
