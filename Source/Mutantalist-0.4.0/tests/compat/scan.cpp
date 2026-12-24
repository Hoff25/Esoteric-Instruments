// Independent compatibility check. JUCE is only linked into this local test host.
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>
using namespace juce;
#define REQUIRE(c) do{if(!(c)){printf("FAIL line %d: %s\n",__LINE__,#c);return 1;}}while(false)
int main(int argc,char** argv){
    REQUIRE(argc==2);
    ScopedJuceInitialiser_GUI gui;
    File path=File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[1]));
    VST3PluginFormat format;
    OwnedArray<PluginDescription> desc;
    format.findAllTypesForFile(desc,path.getFullPathName());
    REQUIRE(desc.size()==1);
    auto& d=*desc[0];
    printf("JUCE scan %s, %s, %s\n",d.name.toRawUTF8(),d.category.toRawUTF8(),d.version.toRawUTF8());
    REQUIRE(d.isInstrument&&d.name=="Mutantalist");
    String reason;
    auto first=format.createInstanceFromDescription(d,48000,256,reason);
    auto second=format.createInstanceFromDescription(d,48000,256,reason);
    REQUIRE(first&&second);
    for(auto* inst:{first.get(),second.get()}){
        REQUIRE(inst->acceptsMidi()&&inst->getTotalNumOutputChannels()==2);
        REQUIRE(inst->hasEditor()&&inst->getParameters().size()>=4);
        inst->setRateAndBufferSizeDetails(48000,256);inst->prepareToPlay(48000,256);
    }
    AudioBuffer<float> b(2,256);MidiBuffer midi;
    auto level=[&](auto& inst){b.clear();inst->processBlock(b,midi);midi.clear();return b.getMagnitude(0,256);};
    midi.addEvent(MidiMessage::noteOn(1,60,0.9f),20);
    REQUIRE(level(first)>0);REQUIRE(level(second)==0);REQUIRE(level(first)>0);
    printf("PASS accepted MIDI, hidden second instance stayed silent\n");
    first->getParameters()[1]->setValueNotifyingHost(.4f);
    level(first);
    MemoryBlock state;first->getStateInformation(state);REQUIRE(state.getSize()>700);
    second->setStateInformation(state.getData(),int(state.getSize()));
    level(second);
    REQUIRE(std::abs(second->getParameters()[1]->getValue()-.4f)<.001f);
    for(auto* inst:{first.get(),second.get()}){
        std::unique_ptr<AudioProcessorEditor> editor(inst->createEditorIfNeeded());
        REQUIRE(editor&&editor->getWidth()>0&&editor->getHeight()>0);
        editor.reset();inst->releaseResources();
    }
    printf("PASS independent JUCE host scan, editor creation, automation, cross-instance state and release\n");
}
