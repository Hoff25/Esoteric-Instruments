#include "Processor.h"
namespace inter {
Processor::Processor(bool desktop):AudioProcessor(BusesProperties()
   .withInput("A",AudioChannelSet::stereo(),true)
   .withInput("B Sidechain",AudioChannelSet::stereo(),false)
   .withOutput("Output",AudioChannelSet::stereo(),true)),desk(desktop){
    for(int i=0;i<Count;i++){
        auto s=spec[i];ParameterID id{s.id,1};
        if(i==Mode||i==Monitor)param[i]=new AudioParameterChoice(id,s.name,i==Mode?algorithms():monitors(),int(s.initial));
        else if(i==Split||i==Align)param[i]=new AudioParameterBool(id,s.name,false);
        else param[i]=new AudioParameterFloat(id,s.name,NormalisableRange<float>(s.lo,s.hi,s.step),s.initial,
           AudioParameterFloatAttributes().withLabel(s.unit).withStringFromValueFunction([i](float v,int){
              return spec[i].lo==-90&&v<=-90?String("Off"):String(v,1);
           }).withValueFromStringFunction([i](String s){return s.equalsIgnoreCase("off")?spec[i].lo:s.getFloatValue();}));
        addParameter(param[i]);mapping[i]=-1;curve[i]=0;pending[i]=-1;
    }
    for(auto& m:meters)m=0;
    if(defaults().existsAsFile())load(XmlDocument::parse(defaults()).get(),false);
    if(!desk)hostCheck.begin();
    startTimerHz(50);
}
Processor::~Processor(){stopTimer();}
Params Processor::values()const{
    Params p;for(int i=0;i<Count;i++)p[i]=value(i);return p;
}
void Processor::change(int i,float v,bool bracket){
    auto* a=param[i];
    if(bracket)a->beginChangeGesture();
    a->setValueNotifyingHost(a->convertTo0to1(std::clamp(v,spec[i].lo,spec[i].hi)));
    if(bracket)a->endChangeGesture();
}
void Processor::timerCallback(){
    hostCheck.flush();
    int delayNow=latency.load();
    if(getLatencySamples()!=delayNow)setLatencySamples(delayNow);
    for(int i=0;i<Count;i++){
        int n=pending[i].exchange(-1);
        if(n>=0){
            float f=n/127.f;
            if(curve[i]==1)f*=f;
            if(curve[i]==2)f=std::sqrt(f);
            change(i,param[i]->convertFrom0to1(f));
        }
    }
}
void Processor::midiCC(int cc,int val)noexcept{
    int capture=learn.exchange(-1);
    if(capture>=0 && capture<Count)mapping[capture]=cc;
    for(int i=0;i<Count;i++)if(mapping[i]==cc)pending[i]=val;
}
bool Processor::isBusesLayoutSupported(const BusesLayout& l)const{
    auto ok=[](auto set){return set==AudioChannelSet::stereo()||set==AudioChannelSet::mono();};
    return l.inputBuses.size()==2 && l.outputBuses.size()==1 && ok(l.getMainInputChannelSet()) &&
       ok(l.getMainOutputChannelSet()) && (l.inputBuses[1].isDisabled()||ok(l.inputBuses[1]));
}
void Processor::prepareToPlay(double sr,int){
    engine.prepare(sr);clear=false;
    int d=delay(int(value(Mode)));latency=d;setLatencySamples(d);
    for(auto& m:meters)m=0;
}
void Processor::render(const float* al,const float* ar,const float* bl,const float* br,float* l,float* r,int n,bool bypass)noexcept{
    ScopedNoDenormals denormals;
    Params p=values();
    if(clear.exchange(false))engine.reset();
    if(bypass)p[Monitor]=3;
    bool split=p[Split]>.5f;
    hasB=split?ar!=nullptr:bl!=nullptr;
    engine.set(p);
    float peaks[6]{};
    for(int j=0;j<n;j++){
        Stereo a{al?al[j]:0,ar?ar[j]:split?0:al?al[j]:0},b{bl?bl[j]:0,br?br[j]:bl?bl[j]:0};
        auto o=engine.tick(a,b);
        if(split){b={a.r,a.r};a.r=a.l;}
        float input[]={a.l,a.r,b.l,b.r,o.l,o.r};
        for(int i=0;i<6;i++)peaks[i]=std::max(peaks[i],std::abs(input[i]));
        if(r){l[j]=o.l;r[j]=o.r;}else l[j]=(o.l+o.r)*.5f;
    }
    if(hostCheck.active())hostCheck.observe(p,peaks,bl!=nullptr,n,isNonRealtime());
    latency=engine.latency();
    for(int i=0;i<6;i++)if(peaks[i]>meters[i].load())meters[i]=peaks[i];
}
void Processor::block(AudioBuffer<float>& data,MidiBuffer& midi,bool bypass){
    for(auto meta:midi)if(meta.numBytes==3 && (meta.data[0]&0xf0)==0xb0)midiCC(meta.data[1],meta.data[2]);
    midi.clear();
    const int first=getChannelCountOfBus(true,0),second=getChannelCountOfBus(true,1);
    int in=data.getNumChannels();
    if(in<first||!first){data.clear();return;}
    auto v=data.getArrayOfWritePointers();
    render(v[0],first==2?v[1]:nullptr,second&&in>first?v[first]:nullptr,second==2&&in>first+1?v[first+1]:nullptr,
           v[0],getChannelCountOfBus(false,0)==2 && in>1?v[1]:nullptr,data.getNumSamples(),bypass);
}
void Processor::processBlock(AudioBuffer<float>& b,MidiBuffer& m){block(b,m,false);}
void Processor::processBlockBypassed(AudioBuffer<float>& b,MidiBuffer& m){block(b,m,true);}
File Processor::presets(){return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Esoteric Instruments/Interform/Presets");}
File Processor::defaults(){return presets().getSiblingFile("Default.interform");}
void Processor::remember(String label){
    const ScopedLock guard(stateLock);title=label;baseline=values();
}
bool Processor::modified()const{
    for(int i=0;i<Count;i++)if(i!=Monitor&&std::abs(value(i)-baseline[i])>.001f)return true;
    return false;
}
void Processor::factory(int index){
    Params v;v[Mode]=float(index);
    for(int i=0;i<Count;i++)if(i!=Align && i!=Split)change(i,v[i]);
    remember(index?algorithms()[index]:"Initial");
}
std::unique_ptr<XmlElement> Processor::save(bool routing)const{
    const ScopedLock guard(stateLock);auto xml=std::make_unique<XmlElement>("Interform");
    xml->setAttribute("version",1);xml->setAttribute("name",title);
    for(int i=0;i<Count;i++){
        String id=spec[i].id;
        if(!routing&&(i==Align||i==Split||i==Monitor))continue;
        xml->setAttribute(id,double(value(i)));
        if(routing){
            xml->setAttribute(id+"CC",mapping[i].load());xml->setAttribute(id+"Curve",curve[i].load());
            xml->setAttribute(id+"Base",double(baseline[i]));
        }
    }
    return xml;
}
bool Processor::load(const XmlElement* x,bool routing){
    if(!x||!x->hasTagName("Interform")||x->getIntAttribute("version")!=1)return false;
    Params v=values();
    for(int i=0;i<Count;i++){
        if(!routing&&(i==Align||i==Split||i==Monitor))continue;
        double n=x->getDoubleAttribute(spec[i].id,1.e8);
        if(!std::isfinite(n)||n<spec[i].lo-.001||n>spec[i].hi+.001)return false;
        v[i]=float(n);
    }
    if(!routing)v[Monitor]=0;
    for(int i=0;i<Count;i++){
        if(routing){
            param[i]->setValueNotifyingHost(param[i]->convertTo0to1(v[i]));
            String id=spec[i].id;
            mapping[i]=std::clamp(x->getIntAttribute(id+"CC",-1),-1,127);
            curve[i]=std::clamp(x->getIntAttribute(id+"Curve",0),0,2);
            baseline[i]=float(x->getDoubleAttribute(id+"Base",v[i]));
        }else if(i!=Align&&i!=Split)change(i,v[i]);
    }
    title=x->getStringAttribute("name","Restored");
    if(!routing)baseline=values();
    return true;
}
void Processor::getStateInformation(MemoryBlock& out){hostCheck.state(true);const ScopedLock guard(stateLock);copyXmlToBinary(*save(),out);}
void Processor::setStateInformation(const void* ptr,int n){hostCheck.state(false);const ScopedLock guard(stateLock);load(getXmlFromBinary(ptr,n).get());}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new inter::Processor();}
