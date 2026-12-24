// Replay only measured transport data. Inputs are independent deterministic test signals.
// No Bitwig process, audio device, GUI loop or editor required.
#include <vector>
#include <cmath>
struct CapturedClock final : AudioPlayHead {
    PositionInfo info;
    Optional<PositionInfo> getPosition() const override {return info;}
};
struct Entry {int64 sample; double ppq,bpm; bool playing,looping;};
static std::vector<Entry> readTrace(const File& input){
    StringArray lines;input.readLines(lines);
    std::vector<Entry> result;
    if(!lines[0].contains("host: Bitwig Studio"))return {};
    int sequence=-1;
    for(int i=2;i<lines.size();++i){
        if(lines[i].isEmpty()||lines[i].startsWith("# wrap:"))continue;
        auto f=StringArray::fromTokens(lines[i],",","");
        if(f.size()<15||f[2]!="192"||f[3]!="48000"||f[10]!="137"||
           (sequence!=-1&&f[0].getIntValue()!=sequence+1))return {};
        sequence=f[0].getIntValue();
        result.push_back({f[8].getLargeIntValue(),f[9].getDoubleValue(),f[10].getDoubleValue(),f[4]=="1",f[6]=="1"});
    }
    return result;
}
static float stimulus(int ch,int64 frame){
    const auto index=uint32_t(frame)+7547u*uint32_t(ch);
    if(ch<2)return float((index*(ch==0?167u:353u))%1021u-0.0)/8192.f-.06f;
    return (index%193<24?.12f:.018f)*float(std::sin(index*.017*(ch+2)));
}
static void replay(VST3PluginFormat& format,const PluginDescription& desc,const File& input){
    auto trace=readTrace(input);
    std::printf("Transport fixture %s, %d blocks\n",input.getFullPathName().toRawUTF8(),int(trace.size()));
    check(trace.size()==4371,"Bitwig 3.1.2 transport capture, 48 kHz / 192");
    if(trace.size()!=4371)return;
    CapturedClock clock;
    String reason;
    auto create=[&](){
        auto fx=format.createInstanceFromDescription(desc,48000,192,reason);
        if(!fx||fx->getBusCount(true)!=2)return std::unique_ptr<AudioPluginInstance>{};
        auto layout=fx->getBusesLayout();
        layout.inputBuses.set(1,AudioChannelSet::stereo());
        if(!fx->setBusesLayout(layout))return std::unique_ptr<AudioPluginInstance>{};
        fx->setPlayHead(&clock);fx->setRateAndBufferSizeDetails(48000,192);
        return fx;
    };
    auto fx=create();check(fx!=nullptr,"open stereo 4-to-2 test instance");if(!fx)return;
    auto get=[](AudioPluginInstance& a,String name)->AudioProcessorParameter*{
        for(auto* q:a.getParameters())if(q->getName(64)==name)return q;
        return nullptr;
    };
    for(auto name:{"Algorithm","Monitor","Dual mono","Align A","Crossfade","Morph","Complexity","Mix","Output","Amp Sense","Formants","Morph level","Input A","Input B"})
        if(!get(*fx,name)){check(false,"missing "+String(name));return;}
    auto set=[&](AudioPluginInstance& a,String name,float value){
        auto* q=get(a,name);q->setValueNotifyingHost(value);
    };
    auto fill=[](AudioBuffer<float>& b,int64 start,bool playing=true){
        for(int ch=0;ch<4;ch++)for(int j=0;j<192;j++)
            b.setSample(ch,j,playing?stimulus(ch,start+j):0.f);
    };
    AudioBuffer<float> data(4,192);MidiBuffer midi;
    for(int j=0;j<3;j++){
        set(*fx,"Dual mono",j==1?0.f:1.f);set(*fx,"Align A",j==0?0.f:1.f);
        set(*fx,"Algorithm",0);set(*fx,"Monitor",1);
        fx->prepareToPlay(48000,192);
        double worst=0;
        for(int i=0;i<64;i++){
            int t=i*192;fill(data,t);fx->processBlock(data,midi);
            if(i>48)for(int ch=0;ch<2;ch++)for(int k=0;k<192;k++)
                worst=std::max(worst,std::abs(double(data.getSample(ch,k)-stimulus(ch,t+k-2048))));
        }
        fx->releaseResources();
        std::printf("Bypass max error %.8f\n",worst);
        check(worst<.00001,"bypass returns original stereo at one delay, "+String(j==0?"split":j==1?"align":"both"));
    }
    set(*fx,"Dual mono",0);set(*fx,"Align A",0);set(*fx,"Monitor",0);
    set(*fx,"Mix",0);set(*fx,"Output",90.f/102);set(*fx,"Morph level",90.f/102);
    set(*fx,"Input A",0);set(*fx,"Input B",0);set(*fx,"Amp Sense",.5f);set(*fx,"Formants",.5f);
    set(*fx,"Algorithm",0);set(*fx,"Crossfade",.26f);set(*fx,"Morph",.72f);set(*fx,"Complexity",.37f);
    fx->prepareToPlay(48000,192);
    fill(data,0);fx->processBlock(data,midi);
    MemoryBlock state;fx->getStateInformation(state);fx->releaseResources();
    auto other=create();
    if(!other||!state.getSize()){check(false,"state snapshot");return;}
    other->setStateInformation(state.getData(),int(state.getSize()));
    check(std::abs(get(*other,"Morph")->getValue()-.72f)<.001f&&std::abs(get(*other,"Crossfade")->getValue()-.26f)<.001f&&
          std::abs(get(*other,"Complexity")->getValue()-.37f)<.001f,"restore XY and processing in a fresh instance");
    auto render=[&](AudioPluginInstance& a,bool offline,bool automate,bool withB){
        a.setStateInformation(state.getData(),int(state.getSize()));
        a.setNonRealtime(offline);a.prepareToPlay(48000,192);
        std::vector<float> out;out.reserve(trace.size()*384);
        int wraps=0,stops=0;double previous=0;
        for(auto& row:trace){
            clock.info.setTimeInSamples(row.sample);clock.info.setBpm(row.bpm);
            clock.info.setPpqPosition(row.ppq);clock.info.setIsPlaying(row.playing);
            clock.info.setLoopPoints(AudioPlayHead::LoopPoints{4.,8.});clock.info.setIsLooping(row.looping);
            if(row.playing&&row.ppq<previous)++wraps;
            if(!row.playing)++stops;
            previous=row.ppq;
            float f=float(std::clamp((row.ppq-4.)/4.,0.,1.));
            if(automate){
                set(a,"Crossfade",f);set(a,"Morph",.5f+.38f*std::sin(f*6.283185f));
                set(a,"Complexity",.9f-.7f*f);
            }
            fill(data,row.sample,row.playing);
            if(!withB){data.clear(2,0,192);data.clear(3,0,192);}
            a.processBlock(data,midi);
            for(int j=0;j<192;j++)for(int ch=0;ch<2;ch++)out.push_back(data.getSample(ch,j));
        }
        std::printf("Offline %d, automation %d, B %d, wraps %d, stopped blocks %d\n",offline,automate,withB,wraps,stops);
        a.releaseResources();return out;
    };
    auto live=render(*fx,false,true,true);
    auto bounce=render(*other,true,true,true);
    auto flat=render(*other,true,false,true);
    auto muted=render(*other,true,true,false);
    double peak=0,delta=0,move=0,bEffect=0;bool finite=true;
    for(size_t i=0;i<live.size();i++){
        finite&=std::isfinite(live[i])&&std::isfinite(bounce[i])&&std::isfinite(flat[i])&&std::isfinite(muted[i]);
        peak=std::max(peak,std::abs(double(live[i])));
        delta=std::max(delta,std::abs(double(bounce[i]-live[i])));
        move+=std::abs(live[i]-flat[i]);bEffect+=std::abs(live[i]-muted[i]);
    }
    std::printf("Peak %.6f live/offline max error %.9f, mean change automation %.6f, B %.6f\n",peak,delta,move/live.size(),bEffect/live.size());
    check(finite&&peak>.01&&peak<2,"finite stereo result across loops and stop");
    check(move/live.size()>.001,"automation changes output against static parameters");
    check(bEffect/live.size()>.001,"sidechain contributes to transformed output");
    check(delta<.00001,"reopened offline render matches real-time processing");
}
