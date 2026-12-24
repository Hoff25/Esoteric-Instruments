// Standalone VST3 smoke host. Uses only Steinberg interfaces and Win32.
// The parent HWND stays hidden throughout. All audio stays in memory.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>
#include "../core/engine.h"
#include "../core/examples.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
using namespace Steinberg;
using namespace Steinberg::Vst;

static void check(bool valid,const char* expr,int line) {
    if (!valid) {
        std::fprintf(stderr,"FAIL host.cpp:%d  %s  (Win32 %lu)\n",line,expr,GetLastError());
        std::exit(1);
    }
}
#define REQUIRE(x) check(!!(x),#x,__LINE__)
#define OK(x) REQUIRE((x)==kResultOk)

// Host-owned services live on the stack, with the host's own reference held.
template<class T, const char* Id> struct Service : T {
    std::atomic<uint32> refs{1};
    tresult PLUGIN_API queryInterface(const TUID id,void** out) override {
        if (!out) return kInvalidArgument;
        *out=nullptr;
        if (std::memcmp(id,Id,16) && std::memcmp(id,FUnknown_iid,16)) return kNoInterface;
        *out=static_cast<T*>(this); addRef(); return kResultOk;
    }
    uint32 PLUGIN_API addRef() override {return ++refs;}
    uint32 PLUGIN_API release() override {return --refs;}
};
struct Host : Service<IHostApplication,IHostApplication_iid> {
    tresult PLUGIN_API getName(String128 name) override {
        const char16_t s[]=u"Mutant test host"; std::memcpy(name,s,sizeof s); return kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID,TUID,void** out) override {
        *out=nullptr; return kNoInterface;
    }
};
struct Handler : Service<IComponentHandler,IComponentHandler_iid> {
    tresult PLUGIN_API beginEdit(ParamID) override {return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID,ParamValue) override {return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID) override {return kResultOk;}
    tresult PLUGIN_API restartComponent(int32) override {return kResultOk;}
};
struct ViewFrame : Service<IPlugFrame,IPlugFrame_iid> {
    tresult PLUGIN_API resizeView(IPlugView* view,ViewRect* r) override {return view->onSize(r);}
};
struct Stream : Service<IBStream,IBStream_iid> {
    std::vector<char> bytes;
    int32 pos=0;
    tresult PLUGIN_API read(void* buf,int32 n,int32* done) override {
        if(n<0) return kInvalidArgument;
        int32 count=std::min(n,int32(bytes.size())-pos);
        if(count) std::memcpy(buf,bytes.data()+pos,count);
        pos+=count; if(done)*done=count;
        return count==n?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API write(void* buf,int32 n,int32* done) override {
        if(n<0 || n>80*1024*1024-pos) return kInvalidArgument;
        if(pos+n>int32(bytes.size())) bytes.resize(pos+n);
        if(n) std::memcpy(bytes.data()+pos,buf,n);
        pos+=n; if(done)*done=n; return kResultOk;
    }
    tresult PLUGIN_API seek(int64 off,int32 mode,int64* result) override {
        const int64 base=mode==kIBSeekSet?0:mode==kIBSeekCur?pos:int64(bytes.size());
        if(off< -base || off>int64(bytes.size())-base) return kInvalidArgument;
        pos=int32(base+off); if(result)*result=pos; return kResultOk;
    }
    tresult PLUGIN_API tell(int64* result) override {*result=pos; return kResultOk;}
};
struct Notes : Service<IEventList,IEventList_iid> {
    Event event{};
    void set(bool on,int offset,int16 pitch) {
        event={};event.sampleOffset=offset;event.type=on?Event::kNoteOnEvent:Event::kNoteOffEvent;
        if(on){event.noteOn.pitch=pitch;event.noteOn.noteId=pitch;event.noteOn.velocity=0.9f;}
        else {event.noteOff.pitch=pitch;event.noteOff.noteId=pitch;}
    }
    int32 PLUGIN_API getEventCount() override {return 1;}
    tresult PLUGIN_API getEvent(int32 i,Event& e) override {
        if(i) return kInvalidArgument;
        e=event; return kResultOk;
    }
    tresult PLUGIN_API addEvent(Event&) override {return kNotImplemented;}
};
struct Point : Service<IParamValueQueue,IParamValueQueue_iid> {
    double value=0;
    ParamID PLUGIN_API getParameterId() override {return 1;} // Speed
    int32 PLUGIN_API getPointCount() override {return 1;}
    tresult PLUGIN_API getPoint(int32 i,int32& off,ParamValue& val) override {
        if(i) return kInvalidArgument;
        off=0; val=value; return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32,ParamValue,int32&) override {return kNotImplemented;}
};
struct Changes : Service<IParameterChanges,IParameterChanges_iid> {
    Point speed;
    int32 PLUGIN_API getParameterCount() override {return 1;}
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override {return i?nullptr:&speed;}
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID&,int32&) override {return nullptr;}
};

static void stateTest(IComponent* component,IEditController* controller) {
    REQUIRE(controller->getParameterCount()==4);
    const double defaults[]={0,1.0/1.5,0,1};
    const double edits[]={10.0/31,0.61,0.037,0.970};
    Stream original,custom,again;
    OK(component->getState(&original));
    REQUIRE(original.bytes.size()==792);
    REQUIRE(std::abs(controller->normalizedParamToPlain(1,0.5)-0.75)<1e-10);
    REQUIRE(std::abs(controller->normalizedParamToPlain(1,0.4/1.5)-0.4)<1e-10);
    std::puts("PASS VST host 50 percent = 0.750x, dial noon = 0.400x at 26.667 percent automation");
    for (ParamID id=0;id<4;++id) {
        ParameterInfo info{}; OK(controller->getParameterInfo(id,info));
        REQUIRE(info.id==id && info.title[0] && (info.flags&ParameterInfo::kCanAutomate));
        REQUIRE(std::abs(info.defaultNormalizedValue-defaults[id])<1e-6);
        REQUIRE(std::abs(controller->getParamNormalized(id)-defaults[id])<1e-6);
        String128 text{}; OK(controller->getParamStringByValue(id,edits[id],text));
        REQUIRE(text[0]!=0);
        ParamValue parsed=0; OK(controller->getParamValueByString(id,text,parsed));
        REQUIRE(std::abs(parsed-edits[id])<1e-6);
        OK(controller->setParamNormalized(id,edits[id]));
        REQUIRE(std::abs(controller->getParamNormalized(id)-edits[id])<1e-6);
    }
    OK(component->getState(&custom)); REQUIRE(custom.bytes!=original.bytes);
    auto restore=[&](Stream& stream,const double* expected) {
        stream.pos=0; OK(component->setState(&stream));
        for(ParamID id=0;id<4;++id) REQUIRE(std::abs(controller->getParamNormalized(id)-expected[id])<1e-6);
    };
    restore(original,defaults); restore(custom,edits);
    OK(component->getState(&again)); REQUIRE(again.bytes==custom.bytes);
    restore(original,defaults);
    for (bool truncate:{false,true}) {
        Stream invalid,after; invalid.bytes=custom.bytes;
        if (truncate) invalid.bytes.pop_back(); else invalid.bytes.front()^=1;
        REQUIRE(component->setState(&invalid)!=kResultOk);
        OK(component->getState(&after)); REQUIRE(after.bytes==original.bytes);
    }
    std::printf("PASS 4 automatable controls, text conversion, %zu-byte state recall, bad magic and truncation rejected\n",original.bytes.size());
}

// Send deterministic panel input to this hidden child only. No global input.
static void click(HWND child,int x,int y) {
    SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(x,y));
}
static void menuTest(IComponent* comp,HWND child) {
    Stream original,fx,lfo,closed,restored;
    OK(comp->getState(&original));
    SendMessageW(child,WM_KEYDOWN,VK_F4,0);
    Stream fourth;OK(comp->getState(&fourth));REQUIRE(fourth.bytes[16]==3);
    original.pos=0;OK(comp->setState(&original));
    click(child,565,224);click(child,412,335);
    OK(comp->getState(&fx)); REQUIRE(fx.bytes!=original.bytes);
    click(child,654,220);click(child,559,335);click(child,590,395);click(child,310,454);click(child,366,519);
    OK(comp->getState(&lfo)); REQUIRE(lfo.bytes!=fx.bytes);
    click(child,90,221);OK(comp->getState(&closed)); REQUIRE(lfo.bytes==closed.bytes);
    original.pos=lfo.pos=0;
    OK(comp->setState(&original)); OK(comp->setState(&lfo));
    OK(comp->getState(&restored)); REQUIRE(restored.bytes==lfo.bytes);
    click(child,200,223);click(child,712,484);click(child,321,482);
    Stream cut,edited,back,withBank,again;
    OK(comp->getState(&cut));
    REQUIRE(cut.bytes.size()==792+8*8*48000);
    SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(190,342));
    SendMessageW(child,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(212,342));
    SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(212,342));
    OK(comp->getState(&edited)); REQUIRE(cut.bytes!=edited.bytes);
    click(child,750,223);click(child,495,335);
    OK(comp->getState(&withBank));REQUIRE(withBank.bytes.size()==cut.bytes.size());
    withBank.pos=0;OK(comp->setState(&withBank)); OK(comp->getState(&again));REQUIRE(again.bytes==withBank.bytes);
    click(child,752,223);click(child,880,280);
    OK(comp->getState(&back));REQUIRE(edited.bytes==back.bytes);
    original.pos=0;OK(comp->setState(&original));
    edited.pos=0;OK(comp->setState(&edited));Stream imported;OK(comp->getState(&imported));
    REQUIRE(edited.bytes==imported.bytes);
    for(int k=0;k<4;k++){
        Stream bad,checkState;bad.bytes=edited.bytes;
        if(!k)bad.bytes.pop_back();
        if(k==1)std::memset(bad.bytes.data()+792,0xff,4);
        if(k==2)std::memset(bad.bytes.data()+528,0,4);
        if(k==3)std::memset(bad.bytes.data()+8,0x7f,4);
        REQUIRE(comp->setState(&bad)!=kResultOk);
        OK(comp->getState(&checkState)); REQUIRE(checkState.bytes==imported.bytes);
    }
    original.pos=0;OK(comp->setState(&original));
    std::puts("PASS F4, FX, four LFOs, working PCM, dragged marker, example switch, My Sample, invalid/truncated state rejected");
    // Simulate a file drop solely on the hidden editor. No shell interaction.
    const auto file=std::filesystem::absolute("data/material.wav").wstring();
    HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+(file.size()+2)*sizeof(wchar_t));
    REQUIRE(h);
    auto* drop=static_cast<DROPFILES*>(GlobalLock(h));REQUIRE(drop);
    drop->pFiles=sizeof(DROPFILES);drop->fWide=TRUE;
    std::memcpy(drop+1,file.c_str(),file.size()*sizeof(wchar_t));GlobalUnlock(h);
    SendMessageW(child,WM_DROPFILES,reinterpret_cast<WPARAM>(h),0);
    Stream wav;OK(comp->getState(&wav));REQUIRE(wav.bytes.size()==792+96*48000*8);
    wav.pos=0;OK(comp->setState(&wav));
    Stream after;OK(comp->getState(&after));REQUIRE(wav.bytes==after.bytes);
    original.pos=0;OK(comp->setState(&original));
    std::puts("PASS WAV file drop, embedded 96-second user source, cue points and exact session round trip");
}
static void clockTest(IComponent* comp,IAudioProcessor* dsp,HWND child,int channels) {
    SpeakerArrangement aux=channels==1?SpeakerArr::kMono:SpeakerArr::kStereo,out=SpeakerArr::kStereo;
    OK(dsp->setBusArrangements(&aux,1,&out,1));
    OK(comp->activateBus(kAudio,kInput,0,true));
    ProcessSetup setup{kRealtime,kSample32,512,48000};
    OK(dsp->setupProcessing(setup)); OK(comp->setActive(true)); OK(dsp->setProcessing(true));
    float in[2][512]{},left[512]{},right[512]{};
    float* src[]={in[0],in[1]}; float* dst[]={left,right};
    AudioBusBuffers input,output;
    input.numChannels=channels;input.channelBuffers32=src;
    output.numChannels=2;output.channelBuffers32=dst;
    ProcessContext ctx{};ctx.sampleRate=48000;ctx.tempo=120;
    ctx.state=ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
    ProcessData d;d.processMode=kRealtime;d.symbolicSampleSize=kSample32;d.processContext=&ctx;
    d.numSamples=512;d.numInputs=1;d.inputs=&input;d.numOutputs=1;d.outputs=&output;
    auto block=[&](int silence) {
        output.silenceFlags=0;
        OK(dsp->process(d));
        bool audible=false;
        for(int i=0;i<512;++i) {
            REQUIRE(std::abs(left[i])<=1 && std::abs(right[i])<=1);
            if(i<silence) REQUIRE(left[i]==0 && right[i]==0);
            if(i>silence && left[i] && right[i]) audible=true;
        }
        REQUIRE(audible==(silence<512));
    };
    click(child,420,647); click(child,100,150); // Pulse, Start
    block(512);
    in[0][111]=1;
    block(111); // impulse on INPUT 1, no signal beforehand
    in[0][111]=0;
    click(child,260,645); click(child,100,150); // MIDI, Start
    block(512);
    Notes note;
    note.set(true,12,60); d.inputEvents=&note; block(12); // armed, waiting for host
    note.set(false,0,60); block(0); d.inputEvents=nullptr; block(512);
    ctx.state|=ProcessContext::kPlaying; block(0); // downbeat
    ctx.state&=~uint32(ProcessContext::kPlaying); block(512);
    ctx.projectTimeSamples=24000-113; ctx.projectTimeMusic=double(ctx.projectTimeSamples)/24000;
    ctx.state|=ProcessContext::kPlaying; block(113); // restart 113 samples before the next beat
    ctx.state&=~uint32(ProcessContext::kPlaying); block(512);
    // At 123 BPM, beat 1 lands between samples 23414 and 23415.
    ctx.tempo=123;ctx.projectTimeSamples=23415;ctx.projectTimeMusic=23415*123.0/(60*48000);
    ctx.state|=ProcessContext::kPlaying; block(0);
    ctx.state&=~uint32(ProcessContext::kPlaying); block(512);
    click(child,120,647); block(512); // Free, stopped
    click(child,100,150); block(0);   // Free, manual Start
    click(child,100,150); block(512); // Free, manual Stop
    OK(dsp->setProcessing(false)); OK(comp->setActive(false));
    OK(comp->activateBus(kAudio,kInput,0,false));
    std::printf("PASS %d-channel aux Pulse input 1, armed release, MIDI downbeat, offset and fractional restart, Free start/stop\n",channels);
}
static void editorTest(IComponent* comp,IAudioProcessor* dsp,IEditController* controller) {
    HWND parent=CreateWindowExW(0,L"STATIC",L"Muted VST3 test",WS_POPUP,0,0,1200,900,
                                nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    REQUIRE(parent && !IsWindowVisible(parent));
    ViewFrame frame;
    for(int i=0;i<2;++i) {
        IPlugView* view=controller->createView(ViewType::kEditor);
        REQUIRE(view); OK(view->isPlatformTypeSupported(kPlatformTypeHWND));
        OK(view->setFrame(&frame));
        ViewRect size{}; OK(view->getSize(&size));
        REQUIRE(size.getWidth()>0 && size.getHeight()>0);
        OK(view->attached(parent,kPlatformTypeHWND));
        HWND child=GetWindow(parent,GW_CHILD);
        REQUIRE(child && GetParent(child)==parent && !IsWindowVisible(child));
        ViewRect native{0,0,1040,764}; OK(view->onSize(&native));
        if(!i) menuTest(comp,child);
        clockTest(comp,dsp,child,2-i);
        OK(view->canResize());
        ViewRect adjusted{0,0,910,669}; OK(view->checkSizeConstraint(&adjusted)); OK(view->onSize(&adjusted));
        RECT r{}; REQUIRE(GetClientRect(child,&r));
        REQUIRE(r.right==adjusted.getWidth() && r.bottom==adjusted.getHeight());
        OK(view->removed()); REQUIRE(!IsWindow(child));
        OK(view->setFrame(nullptr)); view->release();
    }
    REQUIRE(DestroyWindow(parent) && frame.refs==1);
    std::puts("PASS two hidden HWND editor attach, resize, detach and release cycles");
}

template<class T> void audioTest(IComponent* comp,IAudioProcessor* dsp,int rate) {
    constexpr int size=sizeof(T)==4?kSample32:kSample64;
    OK(dsp->canProcessSampleSize(size));
    ProcessSetup setup{kRealtime,size,1024,double(rate)};
    OK(dsp->setupProcessing(setup)); OK(comp->setActive(true)); OK(dsp->setProcessing(true));
    std::array<T,1025> left{},right{};
    T* channels[]={left.data(),right.data()}; T* inactive[]={nullptr};
    AudioBusBuffers input,output;
    input.numChannels=1; input.silenceFlags=1; output.numChannels=2;
    if constexpr(sizeof(T)==4){input.channelBuffers32=inactive;output.channelBuffers32=channels;}
    else {input.channelBuffers64=inactive;output.channelBuffers64=channels;}
    ProcessContext context{};context.sampleRate=rate;context.tempo=161;
    context.state=ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid|ProcessContext::kPlaying;
    ProcessData d;d.processMode=kRealtime;d.symbolicSampleSize=size;d.processContext=&context;
    d.numInputs=1;d.inputs=&input;d.numOutputs=1;d.outputs=&output;
    Notes note; Changes changes;
    auto block=[&](int n,int prefix=0) {
        d.numSamples=n;left.fill(2);right.fill(2);output.silenceFlags=0;
        OK(dsp->process(d));
        REQUIRE(left[n]==2 && right[n]==2);
        double peak=0;
        for(int i=0;i<n;++i) {
            double l=std::abs(left[i]),r=std::abs(right[i]);
            REQUIRE(l<=1 && r<=1);
            if(i<prefix) REQUIRE(l==0 && r==0);
            peak=std::max(peak,std::min(l,r));
        }
        if(peak>0) REQUIRE((output.silenceFlags&3)==0);
        d.inputEvents=nullptr; d.inputParameterChanges=nullptr;
        context.projectTimeSamples+=n;
        context.projectTimeMusic=context.projectTimeSamples*(context.tempo/(60.0*rate));
        return peak;
    };
    REQUIRE(block(1,1)==0 && block(37,37)==0);
    note.set(true,23,60);d.inputEvents=&note;
    REQUIRE(block(129,23)>0);
    for(int n:{63,128,511,1024}) REQUIRE(block(n)>0);
    // Send speed zero and resume through the audio-thread automation queue.
    d.inputParameterChanges=&changes;block(1024);block(1024);
    REQUIRE(block(128,128)==0);
    changes.speed.value=0.10; d.inputParameterChanges=&changes;REQUIRE(block(256)>0);
    note.set(true,12,65); d.inputEvents=&note;REQUIRE(block(256)>0);
    note.set(false,7,60); d.inputEvents=&note;block(1024);
    REQUIRE(block(256)>0); // second key still held
    note.set(false,7,65); d.inputEvents=&note;block(7+rate/200);
    REQUIRE(block(256,256)==0);
    note.set(true,11,67); d.inputEvents=&note;REQUIRE(block(257,11)>0);
    context.state&=~uint32(ProcessContext::kPlaying);
    REQUIRE(block(512,512)==0);
    OK(dsp->setProcessing(false)); OK(comp->setActive(false));
    std::printf("PASS %d Hz %zu-bit stereo, blocks 1..1024, offsets, automation, last-key release <=5ms, host stop\n",rate,8*sizeof(T));
}

// Compare the staged DLL against the same source and DSP as Windows.
static void parityTest(IComponent* comp,IAudioProcessor* dsp){
    Stream initial;OK(comp->getState(&initial));
    Clip bank=openWave(L"data/material.wav");
    ProcessSetup setup{kOffline,kSample32,128,48000};
    OK(dsp->setupProcessing(setup)); OK(comp->setActive(true)); OK(dsp->setProcessing(true));
    float left[128]{},right[128]{};
    float* channels[]={left,right};
    AudioBusBuffers out;out.numChannels=2;out.channelBuffers32=channels;
    ProcessData d;d.processMode=kOffline;d.symbolicSampleSize=kSample32;
    d.numSamples=128;d.numOutputs=1;d.outputs=&out;
    auto ref=std::make_unique<Engine>();
    bool stereo=false;
    for(int region=0;region<12;region++){
        // Keep Speed modulation enabled at zero depth. It must not
        // change a slice addressed by a note on channel 10.
        if(region==6){
            initial.bytes[16+24*4]=1;
            initial.bytes[16+26*4]=0;
        }
        initial.pos=0;OK(comp->setState(&initial));
        Patch p=example(bank,0);
        p.specimen=region;
        silence(*ref);setLivePatch(*ref,p);bang(*ref);
        Notes note;note.set(true,0,int16(36+region));note.event.noteOn.channel=9;
        d.inputEvents=&note;
        for(int k=0;k<48000;k+=128){
            OK(dsp->process(d));d.inputEvents=nullptr;
            for(int i=0;i<128;i++){
                Frame expected=process(*ref);
                REQUIRE(std::abs(left[i]-expected.l)<0.000002 && std::abs(right[i]-expected.r)<0.000002);
                stereo|=left[i]!=right[i];
            }
        }
    }
    REQUIRE(stereo);
    initial.bytes[16+24*4]=0;initial.bytes[16+26*4]=20;
    initial.pos=0;OK(comp->setState(&initial));
    OK(dsp->setProcessing(false));OK(comp->setActive(false));
    std::puts("PASS offline stereo, channel 10 regions 36-47 with and without LFO vs standalone core, 576000 frames within 0.000002");
}
template<class Proc> static Proc exported(HMODULE dll,const char* name) {
    FARPROC f=GetProcAddress(dll,name);
    Proc result=nullptr;
    static_assert(sizeof(f)==sizeof(result));
    std::memcpy(&result,&f,sizeof(result)); return result;
}
int wmain(int argc,wchar_t** argv) {

    REQUIRE(argc==2 && sizeof(void*)==8);
    REQUIRE(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    HMODULE dll=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    REQUIRE(dll);
    auto init=exported<bool(PLUGIN_API*)()>(dll,"InitDll");
    auto exitDll=exported<bool(PLUGIN_API*)()>(dll,"ExitDll");
    auto getFactory=exported<IPluginFactory*(PLUGIN_API*)()>(dll,"GetPluginFactory");
    REQUIRE(getFactory && (!init || init()));
    IPluginFactory* factory=getFactory(); REQUIRE(factory && factory->countClasses()==1);
    PFactoryInfo info{}; PClassInfo cls{};
    OK(factory->getFactoryInfo(&info));OK(factory->getClassInfo(0,&cls));
    REQUIRE(info.vendor[0] && _stricmp(cls.name,"Mutantalist")==0 && !std::strcmp(cls.category,kVstAudioEffectClass));
    IPluginFactory2* extended=nullptr; PClassInfo2 details{};
    OK(factory->queryInterface(IPluginFactory2_iid,reinterpret_cast<void**>(&extended))); REQUIRE(extended);
    OK(extended->getClassInfo2(0,&details)); extended->release();
    REQUIRE(!std::memcmp(cls.cid,details.cid,16) && !std::strcmp(details.version,"0.4.0"));
    REQUIRE(std::strstr(details.subCategories,"Instrument") && std::strstr(details.subCategories,"Synth"));
    std::printf("PASS factory %s / %s %s / %s / %s\n",info.vendor,cls.name,details.version,cls.category,details.subCategories);
    Host host; Handler handler;
    IComponent* comp=nullptr; IAudioProcessor* dsp=nullptr; IEditController* controller=nullptr;
    OK(factory->createInstance(cls.cid,IComponent_iid,reinterpret_cast<void**>(&comp))); REQUIRE(comp);
    OK(comp->initialize(&host));
    OK(comp->queryInterface(IAudioProcessor_iid,reinterpret_cast<void**>(&dsp))); REQUIRE(dsp);
    OK(comp->queryInterface(IEditController_iid,reinterpret_cast<void**>(&controller))); REQUIRE(controller);
    OK(controller->setComponentHandler(&handler));
    REQUIRE(comp->getBusCount(kAudio,kOutput)==1 && comp->getBusCount(kAudio,kInput)==1);
    REQUIRE(comp->getBusCount(kEvent,kInput)==1);
    BusInfo bus{};
    OK(comp->getBusInfo(kAudio,kOutput,0,bus));REQUIRE(bus.busType==kMain && bus.channelCount==2);
    OK(comp->getBusInfo(kAudio,kInput,0,bus));REQUIRE(bus.busType==kAux && !(bus.flags&BusInfo::kDefaultActive));
    OK(comp->getBusInfo(kEvent,kInput,0,bus));REQUIRE(bus.channelCount==16);
    SpeakerArrangement aux=SpeakerArr::kMono,mainOut=SpeakerArr::kStereo;
    OK(dsp->setBusArrangements(&aux,1,&mainOut,1));
    OK(comp->activateBus(kAudio,kInput,0,false));OK(comp->activateBus(kAudio,kOutput,0,true));
    OK(comp->activateBus(kEvent,kInput,0,true));
    std::puts("PASS initialization, stereo main out, optional mono aux in, 16-channel event bus");
    {
        stateTest(comp,controller);
        editorTest(comp,dsp,controller);
        parityTest(comp,dsp);
        for(int rate:{32000,44100,48000,88200,96000,192000}) {audioTest<float>(comp,dsp,rate);audioTest<double>(comp,dsp,rate);}
    }
    OK(controller->setComponentHandler(nullptr));
    controller->release(); dsp->release(); OK(comp->terminate()); comp->release();
    factory->release();
    REQUIRE(host.refs==1 && handler.refs==1);
    REQUIRE(!exitDll || exitDll()); REQUIRE(FreeLibrary(dll));
    CoUninitialize(); std::puts("PASS VST3 shutdown and unload, memory only");
}
