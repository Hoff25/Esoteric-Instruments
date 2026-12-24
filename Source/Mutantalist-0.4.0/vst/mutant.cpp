// VST3 single-component instrument. Only the VST3 interface headers are used.
// The player, wave bank, modulation and drawing code are shared with Mutantalist 0.4.0.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <new>
#include <xmmintrin.h>
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/gui/iplugview.h"
#include "../core/modulation.h"
#include <commdlg.h>
#include <shellapi.h>
#include "../ports/player.h"
#include "../platform/graphics.h"
#include "../ports/device.h"

namespace mutant {
using namespace Steinberg;
using namespace Steinberg::Vst;
static HINSTANCE module=nullptr;
static constexpr wchar_t editorClass[]=L"EI_Mutantalist_04_VST3_3a272b1a";
static constexpr char vendor[]="Esoteric Instruments";
static constexpr char version[]="0.4.0";
static constexpr TUID classId=INLINE_UID(0x6885FE2A,0x9FE34BD8,0x88FE4BE3,0x3A272B1A);

inline bool equalId(const char* x,const char* y){ return x && y && std::memcmp(x,y,16)==0; }
static void text128(TChar* dst,const char* src){
    int i=0;
    for(;i<127 && src[i];++i)dst[i]=TChar(src[i]);
    dst[i]=0;
}
static constexpr int steps[]={31,1500,1000,1000};
static constexpr const char* labels[]={"Sample Select","Speed","Head","Tail"};
static constexpr const char* units[]={"","x","%","%"};
inline double normalized(int i,int n){return double(n)/steps[i];}
inline int quantize(int i,double value){
    return std::isfinite(value) ? int(std::clamp(value,0.0,1.0)*steps[i]+0.5) : 0;
}

inline int getVal(int i,const Patch& p){
    return i==0?p.specimen:i==1?p.speed:i==2?p.head:p.tail;
}
inline void setVal(int i,Patch& p,int v){
    if(i==0)p.specimen=std::clamp(v,0,p.cuts.count-1);
    else if(i==1)p.speed=v;
    else if(i==2)p.head=v;
    else p.tail=v;
}
const Clip& library(){
    static const Clip source=[]{
        auto res=FindResourceW(module,MAKEINTRESOURCEW(2),RT_RCDATA);
        if(!res)throw std::runtime_error("Missing study bank");
        auto data=LockResource(LoadResource(module,res));
        if(!data)throw std::runtime_error("Invalid resource");
        auto clip=loadWave(static_cast<const uint8_t*>(data),SizeofResource(module,res));
        if(clip.cues.count!=sceneCount)throw std::runtime_error("Missing cues");
        return clip;
    }();
    return source;
}
#include "state.h"
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<int>::is_always_lock_free);

// A bounded SPSC queue carries complete menu edits and distinct strikes from
// the main thread. The four host-automated knobs are independent mailboxes.
struct Command {Patch settings;int action;uint64_t serial;};
struct Bridge {
    std::array<Command,256> queue{};
    std::atomic<unsigned> head{0},tail{0};
    std::atomic<bool> overflow{false};
    std::atomic<int> knobs[4]{};
    std::atomic<uint64_t> frame{0};
    // Retire replaced audio on the UI thread after a newer command
    // has reached the end of a render block.
    std::shared_ptr<Clip> active;
    std::vector<std::pair<uint64_t,std::shared_ptr<Clip>>> retired;
    uint64_t serial=0;
    std::atomic<uint64_t> done{0};
    void collect(){
        const auto n=done.load(std::memory_order_acquire);
        retired.erase(std::remove_if(retired.begin(),retired.end(),[&](auto& r){return r.first<=n;}),retired.end());
    }
    void send(const Patch& settings,int action,const std::shared_ptr<Clip>& clip){
        collect();
        unsigned index=head.load(std::memory_order_relaxed),next=(index+1)&255;
        if(next==tail.load(std::memory_order_acquire)){overflow=true;return;}
        if(active!=clip){
            if(active)retired.emplace_back(serial+1,active);
            active=clip;
        }
        queue[index]={settings,action,++serial};
        head.store(next,std::memory_order_release);
    }
    bool take(Command& item){
        unsigned index=tail.load(std::memory_order_relaxed);
        if(index==head.load(std::memory_order_acquire))return false;
        item=queue[index];
        tail.store((index+1)&255,std::memory_order_release);
        return true;
    }
    void readKnobs(Patch& p)const{
        for(int i=0;i<4;i++)setVal(i,p,knobs[i].load());
    }
};
#include "render.h"

class Instrument final : public IComponent, public IAudioProcessor, public IEditController,
                         public IProcessContextRequirements {
    std::atomic<uint32> refs{1};
    SpeakerArrangement input=SpeakerArr::kMono;
    bool initialized=false;
    Renderer player;
public:
    Device device;
    Patch& panel;
    Bridge bridge;
    IComponentHandler* handler=nullptr;
    unsigned redraw=0;
    Instrument():device(library()),panel(device.panel){
        for(int i=0;i<4;++i)bridge.knobs[i]=getVal(i,panel);
        player.settings=panel;
        player.update();
    }
    ~Instrument(){setComponentHandler(nullptr);}
    uint32 PLUGIN_API addRef() override {return ++refs;}
    uint32 PLUGIN_API release() override {
        auto n=--refs;if(!n)delete this;return n;
    }
    tresult PLUGIN_API queryInterface(const TUID id,void** out) override {
        if(!out)return kInvalidArgument;
        *out=nullptr;
        if(equalId(id,FUnknown_iid)||equalId(id,IPluginBase_iid)||equalId(id,IComponent_iid))
            *out=static_cast<IComponent*>(this);
        else if(equalId(id,IAudioProcessor_iid))*out=static_cast<IAudioProcessor*>(this);
        else if(equalId(id,IEditController_iid))*out=static_cast<IEditController*>(this);
        else if(equalId(id,IProcessContextRequirements_iid))*out=static_cast<IProcessContextRequirements*>(this);
        else return kNoInterface;
        addRef();
        return kResultOk;
    }
    tresult PLUGIN_API initialize(FUnknown*) override {
        if(initialized)return kResultFalse;
        initialized=true;return kResultOk;
    }
    tresult PLUGIN_API terminate() override {
        initialized=false;
        player.reset(bridge);
        return setComponentHandler(nullptr);
    }
    tresult PLUGIN_API getControllerClassId(TUID cid) override {
        if(cid)std::memset(cid,0,16);
        return kResultFalse; // IEditController lives on this same object
    }
    tresult PLUGIN_API setIoMode(IoMode) override {return kResultOk;}
    int32 PLUGIN_API getBusCount(MediaType type,BusDirection dir) override {
        return (type==kAudio && (dir==kInput || dir==kOutput)) || (type==kEvent && dir==kInput) ? 1 : 0;
    }
    tresult PLUGIN_API getBusInfo(MediaType type,BusDirection dir,int32 index,BusInfo& info) override {
        if(index!=0 || !getBusCount(type,dir))return kInvalidArgument;
        info={};info.mediaType=type;info.direction=dir;
        const bool aux=(type==kAudio && dir==kInput);
        info.busType=aux ? kAux : kMain;
        info.channelCount=type==kEvent ? 16 : aux && input==SpeakerArr::kMono ? 1 : 2;
        info.flags=aux ? 0u : uint32(BusInfo::kDefaultActive);
        text128(info.name,aux ? "Pulse" : type==kEvent ? "Notes" : "Stereo Out");
        return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&,RoutingInfo&) override{return kNotImplemented;}
    tresult PLUGIN_API activateBus(MediaType type,BusDirection dir,int32 index,TBool active) override {
        if(index!=0 || !getBusCount(type,dir))return kInvalidArgument;
        if(type==kEvent)player.notesEnabled=active!=0;
        else if(dir==kInput)player.pulseEnabled=active!=0;
        else player.outputEnabled=active!=0;
        return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool active) override {
        if(!active)player.reset(bridge);
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in,int32 nIn,SpeakerArrangement* out,int32 nOut) override {
        if(nOut!=1 || !out || out[0]!=SpeakerArr::kStereo || nIn<0 || nIn>1)return kResultFalse;
        if(nIn){
            if(!in || (in[0]!=SpeakerArr::kMono && in[0]!=SpeakerArr::kStereo))return kResultFalse;
            input=in[0];
        }
        return kResultOk;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection dir,int32 index,SpeakerArrangement& arr) override {
        if(index || !getBusCount(kAudio,dir))return kInvalidArgument;
        arr=dir==kInput ? input : SpeakerArr::kStereo;
        return kResultOk;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override {
        return (size==kSample32 || size==kSample64) ? kResultTrue : kResultFalse;
    }
    uint32 PLUGIN_API getLatencySamples() override {return 0;}
    uint32 PLUGIN_API getTailSamples() override {return kInfiniteTail;}
    uint32 PLUGIN_API getProcessContextRequirements() override {
        return kNeedTempo|kNeedProjectTimeMusic|kNeedTransportState;
    }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if(!std::isfinite(s.sampleRate)||s.sampleRate<16000||s.sampleRate>192000||
           canProcessSampleSize(s.symbolicSampleSize)!=kResultTrue)return kResultFalse;
        player.rate=int(s.sampleRate+0.5);
        player.reset(bridge);
        player.mod={};
        player.update();
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing(TBool processing) override {
        if(!processing)player.reset(bridge);
        return kResultOk;
    }
    tresult PLUGIN_API process(ProcessData& data) override {
        if(data.numSamples<0 || canProcessSampleSize(data.symbolicSampleSize)!=kResultTrue)return kInvalidArgument;
        return player.run(data,bridge);
    }
    tresult PLUGIN_API getState(IBStream* stream) override {
        if(!stream)return kInvalidArgument;
        try{
            Patch snapshot=panel;bridge.readKnobs(snapshot);
            return saveSession(stream,device,snapshot)?kResultOk:kResultFalse;
        }catch(...){return kInternalError;}
    }
    tresult PLUGIN_API setState(IBStream* stream) override {
        if(!stream)return kInvalidArgument;
        try{
            if(!restoreSession(stream,device))return kResultFalse;
            for(int i=0;i<4;i++)bridge.knobs[i]=getVal(i,panel);
            bridge.send(panel,Restore,device.custom);++redraw;
            return kResultOk;
        }catch(...){return kResultFalse;}
    }
    tresult PLUGIN_API setComponentState(IBStream* stream) override {return setState(stream);}
    int32 PLUGIN_API getParameterCount() override {return 4;}
    tresult PLUGIN_API getParameterInfo(int32 index,ParameterInfo& info) override {
        if(index<0 || index>=4)return kInvalidArgument;
        Patch initial=example(device.bank,0);
        info={};info.id=index;info.flags=ParameterInfo::kCanAutomate;
        info.stepCount=steps[index];info.defaultNormalizedValue=normalized(index,getVal(index,initial));
        text128(info.title,labels[index]);text128(info.shortTitle,index ? labels[index] : "Sample");
        text128(info.units,units[index]);
        return kResultOk;
    }
    ParamValue PLUGIN_API normalizedParamToPlain(ParamID id,ParamValue value) override {
        if(id>=4)return 0;
        int n=quantize(id,value);
        return id==0 ? n+1.0 : id==1 ? n*0.001 : n*0.1;
    }
    ParamValue PLUGIN_API plainParamToNormalized(ParamID id,ParamValue value) override {
        if(id>=4 || !std::isfinite(value))return 0;
        return std::clamp(id==0 ? (value-1)/31 : id==1 ? value/1.5 : value/100,0.0,1.0);
    }
    tresult PLUGIN_API getParamStringByValue(ParamID id,ParamValue value,String128 dst) override {
        if(id>=4 || !dst || !std::isfinite(value))return kInvalidArgument;
        char buf[64]{};
        std::snprintf(buf,sizeof buf,id==0 ? "%.0f" : id==1 ? "%.3f" : "%.1f",normalizedParamToPlain(id,value));
        text128(dst,buf);return kResultOk;
    }
    tresult PLUGIN_API getParamValueByString(ParamID id,TChar* src,ParamValue& value) override {
        if(id>=4 || !src)return kInvalidArgument;
        char buf[128]{};
        for(int i=0;i<127 && src[i];i++)buf[i]=char(src[i]);
        char* end=nullptr;
        double v=std::strtod(buf,&end);
        if(end==buf || !std::isfinite(v))return kResultFalse;
        while(*end==' ')++end;
        if(*end && std::strcmp(end,units[id]))return kResultFalse;
        value=plainParamToNormalized(id,v);return kResultOk;
    }
    ParamValue PLUGIN_API getParamNormalized(ParamID id) override {
        return id<4 ? normalized(id,bridge.knobs[id].load()) : 0;
    }
    tresult PLUGIN_API setParamNormalized(ParamID id,ParamValue value) override {
        if(id>=4 || !std::isfinite(value))return kInvalidArgument;
        bridge.knobs[id]=quantize(id,value);return kResultOk;
    }
    tresult PLUGIN_API setComponentHandler(IComponentHandler* next) override {
        if(next)next->addRef();
        if(handler)handler->release();
        handler=next;
        return kResultOk;
    }
    void markChanged(){
        if(!handler)return;
        IComponentHandler2* h=nullptr;
        if(handler->queryInterface(IComponentHandler2_iid,reinterpret_cast<void**>(&h))==kResultOk && h){
            h->setDirty(true);h->release();
        }
    }
    IPlugView* PLUGIN_API createView(FIDString name) override;
};
#include "editor.h"

class Factory final : public IPluginFactory3 {
    std::atomic<uint32> refs{1};
public:
    uint32 PLUGIN_API addRef() override {return ++refs;}
    uint32 PLUGIN_API release() override {auto n=--refs;if(!n)delete this;return n;}
    tresult PLUGIN_API queryInterface(const TUID id,void** out) override {
        if(!out)return kInvalidArgument;
        *out=nullptr;
        if(equalId(id,FUnknown_iid)||equalId(id,IPluginFactory_iid)||equalId(id,IPluginFactory2_iid)||equalId(id,IPluginFactory3_iid)){
            *out=static_cast<IPluginFactory3*>(this);addRef();return kResultOk;
        }
        return kNoInterface;
    }
    tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override {
        if(!info)return kInvalidArgument;
        *info=PFactoryInfo(vendor,"","",PFactoryInfo::kNoFlags);
        return kResultOk;
    }
    int32 PLUGIN_API countClasses() override {return 1;}
    tresult PLUGIN_API getClassInfo(int32 i,PClassInfo* info) override {
        if(i || !info)return kInvalidArgument;
        *info=PClassInfo(classId,PClassInfo::kManyInstances,kVstAudioEffectClass,"Mutantalist");
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfo2(int32 i,PClassInfo2* info) override {
        if(i || !info)return kInvalidArgument;
        *info=PClassInfo2(classId,PClassInfo::kManyInstances,kVstAudioEffectClass,"Mutantalist",
            kSimpleModeSupported,"Instrument|Synth",vendor,version,SDKVersionString);
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfoUnicode(int32 i,PClassInfoW* info) override {
        PClassInfo2 narrow;
        if(!info || getClassInfo2(i,&narrow)!=kResultOk)return kInvalidArgument;
        *info=PClassInfoW{};info->fromAscii(narrow);
        return kResultOk;
    }
    tresult PLUGIN_API setHostContext(FUnknown*) override {return kResultOk;}
    tresult PLUGIN_API createInstance(FIDString cid,FIDString requested,void** out) override {
        if(!out)return kInvalidArgument;
        *out=nullptr;
        if(!equalId(cid,classId))return kNoInterface;
        Instrument* plugin=nullptr;
        try{plugin=new Instrument;}catch(...){return kInternalError;}
        if(!plugin)return kOutOfMemory;
        auto result=plugin->queryInterface(requested,out);
        plugin->release();return result;
    }
};
} // namespace mutant

BOOL WINAPI DllMain(HINSTANCE dll,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH)mutant::module=dll;
    return TRUE;
}
extern "C" __declspec(dllexport) bool InitDll(){return true;}
extern "C" __declspec(dllexport) bool ExitDll(){
    UnregisterClassW(mutant::editorClass,mutant::module);
    return true;
}
extern "C" SMTG_EXPORT_SYMBOL Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory(){
    return new(std::nothrow) mutant::Factory;
}
