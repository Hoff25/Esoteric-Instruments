#pragma once
#include "Kit.h"
#include "Wav.h"
#include <stdexcept>
namespace stamp {
using juce::File;
using juce::String;
using Bank=juce::Array<File>;
inline File pathOf(const Source& s){return s?File(String::fromUTF8(s->path.c_str())):File{};}
inline String title(const File& f){
    auto s=f.getFileNameWithoutExtension();
    return s.substring(3,6)==" - "&&s.substring(0,3).containsOnly("0123456789")?s.substring(6):s;
}
inline String loopName(const Kit& k){
    return "Ritualist_"+String(k.bpm)+"bpm_"+String(k.bars)+(k.bars==1?"bar":"bars");
}
Bank scan(const File& dir);
Kit initial(const Bank& bank);
Source readShot(const File& f,bool rhythm=false);
void saveSession(const Kit& kit,const File& dest,const File& bank);
Kit openSession(const File& f,const File& bank);
void writeLoop(const Kit& kit,const Loop& data,const File& dest);
}
