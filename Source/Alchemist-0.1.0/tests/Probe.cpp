#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>
using namespace juce;
int errors=0;
void check(bool good,const String& label){std::printf("%s  %s\n",good?"PASS":"FAIL",label.toRawUTF8());if(!good)++errors;}
#include "Replay.h"
#include "Report.h"
int main(int argc,char** argv){
    ScopedJuceInitialiser_GUI gui;
    if(argc!=2&&argc!=3)return 2;
    File path=File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[1]));
    std::printf("Host loading %s\n",path.getFullPathName().toRawUTF8());
    VST3PluginFormat format;
    OwnedArray<PluginDescription> desc;
    format.findAllTypesForFile(desc,path.getFullPathName());
    check(desc.size()==1 && !desc[0]->isInstrument,"scan one audio effect");if(desc.size()!=1)return 2;
    check(desc[0]->name=="Alchemist","host sees Alchemist");
    if(argc==3&&String(argv[2]).endsWithIgnoreCase(".vst3")){
        OwnedArray<PluginDescription> old;
        format.findAllTypesForFile(old,File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[2])).getFullPathName());
        if(old.size()!=1||old[0]->name!="Interform")return 2;
        check(old[0]->uniqueId==desc[0]->uniqueId,"same VST3 identifier");
        String message;
        auto before=format.createInstanceFromDescription(*old[0],48000,256,message);
        auto after=format.createInstanceFromDescription(*desc[0],48000,256,message);
        if(!before||!after)return 2;
        MemoryBlock saved;
        for(auto* p:before->getParameters())if(p->getName(64)=="Crossfade")p->setValueNotifyingHost(.31f);
        before->getStateInformation(saved);
        after->setStateInformation(saved.getData(),int(saved.getSize()));
        bool restored=false;
        for(auto* p:after->getParameters())if(p->getName(64)=="Crossfade")restored=std::abs(p->getValue()-.31f)<.002f;
        check(restored,"Interform saved state restored by Alchemist");
        return errors?1:0;
    }
    if(argc==3&&String(argv[2])=="--check-report"){testReport(format,*desc[0],path);return errors?1:0;}
    if(argc==3){replay(format,*desc[0],File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[2])));return errors?1:0;}
    String reason;
    auto fx=format.createInstanceFromDescription(*desc[0],48000,256,reason);
    check(fx!=nullptr,"instantiate "+reason);if(!fx)return 2;
    check(fx->getBusCount(true)==2&&fx->getBusCount(false)==1,"main plus auxiliary audio input");
    if(fx->getBusCount(true)!=2)return 2;
    auto layout=fx->getBusesLayout();
    layout.inputBuses.set(0,AudioChannelSet::stereo());
    layout.inputBuses.set(1,AudioChannelSet::stereo());
    layout.outputBuses.set(0,AudioChannelSet::stereo());
    check(fx->setBusesLayout(layout),"activate stereo auxiliary B");
    auto param=[&](String label)->AudioProcessorParameter*{
        for(auto* p:fx->getParameters())if(p->getName(64)==label)return p;
        return nullptr;
    };
    auto* x=param("Crossfade");auto* y=param("Morph");auto* alg=param("Algorithm");
    check(x&&y&&alg&&x->isAutomatable()&&y->isAutomatable(),"independent XY automation");
    if(!(x&&y&&alg))return 2;
    fx->setRateAndBufferSizeDetails(48000,256);
    AudioBuffer<float> b(4,256);MidiBuffer midi;
    fx->prepareToPlay(48000,256);
    auto feed=[&](){
        for(int ch=0;ch<4;ch++)FloatVectorOperations::fill(b.getWritePointer(ch),.03125f*(ch+1),256);
        fx->processBlock(b,midi);midi.clear();
    };
    for(int m=0;m<5;++m){
        alg->setValueNotifyingHost(.25f*m);
        for(int i=0;i<4;i++){
            x->setValueNotifyingHost(float(i&1));y->setValueNotifyingHost(float(i>>1));
            for(int j=0;j<90;j++)feed();
            int src=(i==0||i==3)?1:3;
            auto l=b.getSample(0,190),r=b.getSample(1,190);
            check(std::abs(l-src*.03125f)<.00015f && std::abs(r-(src+1)*.03125f)<.00015f,
                  "mode "+String(m)+" corner "+String(i)+" output "+String(l,5)+", "+String(r,5));
        }
    }
    x->setValueNotifyingHost(.27f);y->setValueNotifyingHost(.74f);feed();
    MemoryBlock state;fx->getStateInformation(state);
    check(state.getSize()>0,"host state saved");
    auto other=format.createInstanceFromDescription(*desc[0],48000,256,reason);
    if(!other)return 2;
    other->setStateInformation(state.getData(),int(state.getSize()));
    for(auto* p:other->getParameters())if(p->getName(64)=="Crossfade")
        check(std::abs(p->getValue()-.27f)<.002f,"state restored in independent instance");
    {
        std::unique_ptr<AudioProcessorEditor> view(fx->createEditorAndMakeActive());
        check(view && view->getWidth()>500,"plug-in editor opened");
    }
    fx->releaseResources();
    layout.inputBuses.set(1,AudioChannelSet::disabled());
    check(fx->setBusesLayout(layout),"disconnect sidechain");
    fx->prepareToPlay(48000,256);
    for(int j=0;j<10;j++)feed();
    fx->releaseResources();
    return errors?1:0;
}
