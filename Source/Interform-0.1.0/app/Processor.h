#pragma once
#include "Engine.h"
#include "HostCheck.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
namespace inter {
using namespace juce;
inline StringArray algorithms() {return {"Classic","Interweave","Tight","Classic LL","Interweave LL"};}
inline StringArray monitors() {return {"Result","Solo A","Solo B","Bypass"};}
class Processor final:public AudioProcessor,private Timer {
public:
    explicit Processor(bool desktop=false);
    ~Processor()override;
    const bool desk;
    Engine engine;
    HostCheck hostCheck;
    std::array<RangedAudioParameter*,Count> param{};
    std::atomic<float> meters[6]{};
    std::atomic<bool> hasB{false};
    std::atomic<int> learn{-1},mapping[Count],curve[Count];
    std::atomic<int> pending[Count],latency{2048};
    std::atomic<bool> clear{false};
    Params values() const;
    float value(int i)const{return param[i]->convertFrom0to1(param[i]->getValue());}
    void change(int i,float v,bool bracket=true);
    void midiCC(int cc,int val) noexcept;
    void timerCallback()override;
    void render(const float* al,const float* ar,const float* bl,const float* br,
                float* l,float* r,int n,bool bypass=false)noexcept;
    void prepareToPlay(double,int)override;
    void reset()override{clear.store(true);}
    void releaseResources()override{reset();}
    void processBlock(AudioBuffer<float>&,MidiBuffer&)override;
    void processBlockBypassed(AudioBuffer<float>&,MidiBuffer&)override;
    void block(AudioBuffer<float>&,MidiBuffer&,bool bypass);
    bool isBusesLayoutSupported(const BusesLayout&)const override;
    const String getName()const override{return "Interform";}
    bool acceptsMidi()const override{return true;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 12.;}
    bool hasEditor()const override{return true;}
    AudioProcessorEditor* createEditor()override;
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const String getProgramName(int)override{return {};}
    void changeProgramName(int,const String&)override{}
    void getStateInformation(MemoryBlock&)override;
    void setStateInformation(const void*,int)override;
    std::unique_ptr<XmlElement> save(bool withRouting=true) const;
    bool load(const XmlElement*,bool withRouting=true);
    static File presets();
    static File defaults();
    void factory(int index);
    void remember(String label);
    bool modified()const;
    String title="Initial";
    Params baseline;
    // The host can restore state on a worker. Keep the saved label off the render path.
    mutable CriticalSection stateLock;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Processor)
};
}
