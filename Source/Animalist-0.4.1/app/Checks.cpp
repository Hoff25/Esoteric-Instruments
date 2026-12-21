// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Forest.h"
#include "SessionFile.h"
#include "DiagnosticChecks.h"
#include "StorageChecks.h"
#include "Exports.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace studio {
namespace {
using namespace emx;
using namespace juce;
struct Evidence {
    String lines;
    int passed=0, failed=0;
    void check(bool result, const String& name){
        if(result)++passed;else ++failed;
        lines << (result?"PASS ":"FAIL ") << name << "\n";
    }
};
// A deliberately unhelpful endpoint: stop() returns without joining its final callback.
struct SimDevice final : AudioIODevice {
    explicit SimDevice(String n):AudioIODevice(n,"Simulation"){}
    double rate=0;
    int block=0;
    AudioIODeviceCallback* sink=nullptr;
    StringArray getOutputChannelNames() override{return {"L","R"};}
    StringArray getInputChannelNames() override{return {};}
    Array<double> getAvailableSampleRates() override{return {44100.,48000.};}
    Array<int> getAvailableBufferSizes() override{return {256,512};}
    int getDefaultBufferSize() override{return 512;}
    String open(const BigInteger&,const BigInteger&,double r,int n) override{rate=r;block=n;return {};}
    void close() override{stop();rate=0;}
    bool isOpen() override{return rate>0;}
    void start(AudioIODeviceCallback* c) override{sink=c;if(sink)sink->audioDeviceAboutToStart(this);}
    void stop() override{if(sink)sink->audioDeviceStopped();sink=nullptr;}
    bool isPlaying() override{return sink!=nullptr;}
    String getLastError() override{return {};}
    int getCurrentBufferSizeSamples() override{return block;}
    double getCurrentSampleRate() override{return rate;}
    int getCurrentBitDepth() override{return 32;}
    BigInteger getActiveOutputChannels() const override{return BigInteger(3);}
    BigInteger getActiveInputChannels() const override{return {};}
    int getOutputLatencyInSamples() override{return 0;}
    int getInputLatencyInSamples() override{return 0;}
};
struct SimType final : AudioIODeviceType {
    std::function<void()> onCreate;
    SimType():AudioIODeviceType("Simulation"){}
    void scanForDevices() override{}
    StringArray getDeviceNames(bool input) const override{return input?StringArray{}:StringArray{"One","Two"};}
    int getDefaultDeviceIndex(bool) const override{return 0;}
    int getIndexOfDevice(AudioIODevice* d,bool in) const override{return getDeviceNames(in).indexOf(d->getName());}
    bool hasSeparateInputsAndOutputs() const override{return true;}
    AudioIODevice* createDevice(const String& nameIn,const String&) override{if(onCreate)onCreate();return new SimDevice(nameIn);}
};
}

struct Diagnostics {
    static void forestTitle(Panel& ui){ui.title="Rainforest";ui.saved=ui.runtime.link.view().state.revision;}
    static void menuChecks(const File&,Evidence&,float);
    static void saveChecks(const File&,Evidence&);
    static String cue(const Snapshot& s){return Panel::liveCue(s);}
    static bool hasIdea(const Panel& p){return p.idea.has_value();}
    static void pendingWav(Evidence& t){
        Runtime d;auto& b=d.link;
        d.type=std::make_unique<SimType>();
        if(!d.connect("One",48000,512))throw std::runtime_error("simulated device start");
        auto a=std::make_shared<Asset>();a->rate=48000;a->pcm.resize(2048,.5f);a->name="Pending.wav";
        d.assets[1]=a;
        Command bind{Op::Bind,Snare,0,userBase+1};bind.sample=a->view();
        b.submit(bind);
        d.disconnect(true);
        if(!d.connect("One",48000,512))throw std::runtime_error("simulated device restart");
        b.submit({Op::Listen,Snare,0,userBase+1});
        float l[512]{},r[512]{};
        b.audio(l,r,512);b.read();
        t.check(!b.view().rejected && std::abs(l[12])>1.e-6f,"device loss before WAV binding still permits preview after reconnect");
        d.disconnect();
    }

    static void unbind(Panel& u, Op op){
        u.hits.erase(std::remove_if(u.hits.begin(),u.hits.end(),
                    [op](const auto& h){return h.command.op==op;}),u.hits.end());
    }
    static bool refusedSave(Panel& u,const File& f){
        const auto s=u.runtime.link.view().state;
        return u.dirty()&&!u.saveTo(f,s.session,s.revision)&&u.dirty();
    }
    static bool recall(Panel& u,const File& f){
        const auto s=u.runtime.link.view().state;
        if(s.playing || s.take!=Idle || u.runtime.link.pending() ||
           !u.saveTo(f,s.session,s.revision) || u.dirty())return false;
        u.install(Session{},"Blank");
        if(!u.openFrom(f))return false;
        const auto& now=u.runtime.link.view().state;
        return !now.playing && !u.dirty() && now.take==Idle && encode(now.session)==encode(s.session);
    }
    static void loss(const File& dir,Evidence& t,bool overlap){
        Runtime d;Panel u(d,false);
        auto& b=d.link;
        auto x=response();
        auto& prev=x.patterns[0].lane;
        prev.valid=1;prev.phase=.375;
        for(int i=0;i<16;++i)prev.points[i]=40+2*i;
        d.type=std::make_unique<SimType>();
        if(!b.replace(x)||!d.connect("One",48000,512))throw std::runtime_error("simulated device start");
        const auto epoch=b.generation();
        float left[512]{},right[512]{};float* out[]={left,right};
        auto dispatch=[&]{d.audioDeviceIOCallbackWithContext(nullptr,0,out,2,512,{});d.tick();};
        b.submit({Op::Drive,0,0,39}); b.submit({Op::Slot,0,0,1});
        b.submit({Op::Note,Answer,2,68}); b.submit({Op::Cutoff,Answer,0,46});
        b.submit({Op::Level,Snare,0,59}); b.submit({Op::KickBody,Kick,0,71});
        b.submit({Op::Resonance,0,0,49}); b.submit({Op::Slot,0,0,0});
        b.submit({Op::Rec});b.submit({Op::Play});b.submit({Op::Cutoff,0,0,92});d.tick();dispatch();
        t.check(b.view().state.take==Recording,"replacing existing sweep at loss");
        u.createComponentSnapshot(u.getLocalBounds(),true,1.f);
        auto source=Desktop::getInstance().getMainMouseSource();
        const Point<float> oldLocation(669.f,36.f);
        t.check(u.hit(oldLocation)<0,"faceplate remains inert during recording");
        const Point<float> at(669.f,36.f+u.headerHeight());
        const MouseEvent click(source,at,ModifierKeys(ModifierKeys::leftButtonModifier),
            0,0,0,0,0,&u,&u,Time::getCurrentTime(),at,Time::getCurrentTime(),1,false);
        u.mouseDown(click);u.mouseUp(click);
        const auto mark=d.markReport();
        t.check(d.hasMark() && mark.contains("One") && b.view().state.playing && !b.pending(),
                "click Mark while recording keeps transport and take");
        u.mouseDown(click);u.mouseUp(click);
        t.check(d.hasMark() && d.markReport()==mark && !u.writeReport(dir.getChildFile("NoLiveExport.txt")),
                "repeat mark retains first report and writing is stopped only");
        b.submit({Op::Note,0,15,66});
        std::atomic<bool> exiting{false},finished{false};
        bool waited=false,held=false;
        std::thread worker;
        if(overlap){
            worker=std::thread([&]{
                d.protectedCallback(out,2,512,[&]{
                    // This latch exists only in the synthetic device. The live callback never waits.
                    exiting=true;
                    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);
                    while(!finished && !d.waitingForExit && std::chrono::steady_clock::now()<end)
                        std::this_thread::yield();
                    waited=d.waitingForExit && !finished;
                    if(waited)held=b.held.has_value();
                });
            });
            while(!exiting)std::this_thread::yield();
        }else dispatch();
        b.submit({Op::Note,0,15,68});
        b.submit({Op::Tube,0,0,88});
        d.audioDeviceError("endpoint loss");
        d.tick();
        finished=true;
        if(worker.joinable())worker.join();
        if(overlap){
            t.check(waited && d.inFlight==0,"disconnect waits for a callback still exiting");
            t.check(held,"device error detected before flushing a held knob");
        }
        x.patterns[1].note2[2]=68;x.patterns[1].cutoff2=46;
        x.patterns[1].level[Snare]=59;x.patterns[1].kickBody=71;
        x.patterns[0].drive=39;x.patterns[1].resonance=49;x.patterns[0].note[15]=66;
        x.patterns[0].cutoff=92; // manual edit survives, incomplete motion lane does not
        const auto& s=b.view().state;
        t.check(!d.connected() && !b.running() && !s.playing && s.take==Idle &&
                b.lost()==2 && d.error.contains("2 pending") && encode(s.session)==encode(x),
                "loss retains both applied patterns, previous sweep and last step only");
        t.check(recall(u,dir.getChildFile(overlap?"Loss-exit.emxstudy":"Loss-idle.emxstudy")) &&
                !d.connected() && !b.submit({Op::Play}),"save and reopen via panel while detached");
        const bool ok=d.connect("Two",44100,256);
        t.check(ok && d.name=="Two" && d.rate==44100 && d.frames==256 && !s.playing &&
               !b.sendInGeneration({Op::Play},epoch) && encode(s.session)==encode(x),
               "replacement device opens stopped and rejects old commands");
        if(ok){
            d.audioDeviceIOCallbackWithContext(nullptr,0,out,2,256,{});d.tick();
            t.check(!s.playing && std::all_of(left,left+256,[](float a){return a==0;}),
                    "first replacement buffer stays silent");
            auto report=dir.getChildFile(overlap?"Timing-restart.txt":"Timing-loss.txt");
            t.check(d.hasMark() && d.markReport().contains("One") && !u.writeReport(dir.getChildFile("No.emxstudy"))
                    && d.hasMark() && u.writeReport(report) && !d.hasMark() && report.loadFileAsString().contains("One"),
                    "mark survives device change, protects sessions and clears on successful text export");
            t.check(report.loadFileAsString().startsWith("Tribalist 0.4.0 / Esoteric Devices"),
                    "saved Mark report identifies this build");
        }
    }
};
namespace {
struct PadProbe {
    Runtime runtime;
    Panel ui;
    float scale=1.f;
    float a[512]{},b[512]{};
    explicit PadProbe(int rate=48000):ui(runtime,false) {runtime.link.begin(rate);draw();}
    ~PadProbe(){runtime.link.quiesced();}
    juce::Image draw(float z=1){
        scale=z;ui.setSize(juce::roundToInt(Panel::designWidth*z),juce::roundToInt(ui.layoutHeight()*z));
        return ui.createComponentSnapshot(ui.getLocalBounds(),true,1.f);
    }
    void run(int n=64){
        runtime.link.flush();
        while(n>0){const int len=std::min(n,512);runtime.link.audio(a,b,len);n-=len;}
        runtime.link.read();
    }
    const Snapshot& state() const {return runtime.link.view().state;}
    MouseEvent event(float x,float y,float origin, bool shift=false) {
        auto source=Desktop::getInstance().getMainMouseSource();
        const auto top=ui.headerHeight();
        return MouseEvent(source,{x*scale,(top+y)*scale},ModifierKeys(ModifierKeys::leftButtonModifier|(shift?ModifierKeys::shiftModifier:0)),
            0,0,0,0,0,&ui,&ui,Time::getCurrentTime(),{x*scale,(top+origin)*scale},Time::getCurrentTime(),1,y!=origin);
    }
    void click(float x,float y,bool shift=false){
        auto e=event(x,y,y,shift); ui.mouseDown(e);ui.mouseUp(e);run();draw(scale);
    }
    void dragTo(float x,float y,int old,int next){
        auto e=event(x,y,y);ui.mouseDown(e);
        auto d=event(x,y-(next-old)/.82f,y);ui.mouseDrag(d);ui.mouseUp(d);run();draw(scale);
    }
    void snap(const File& f,float size){
        auto im=draw(size);
        PNGImageFormat png;
        FileOutputStream out(f);
        out.setPosition(0);out.truncate();
        if(!out.openedOk()||!png.writeImageToStream(im,out))throw std::runtime_error("image write failed");
    }
};
void gestures(const File& dir,Evidence& t,float scale){
    PadProbe u;
    u.draw(scale);
    const auto& s=u.state();
    const auto& p=s.session.patterns[0];
    auto quiet=[&]{return std::all_of(u.a,u.a+64,[](float a){return a==0;});};
    u.click(120,186);t.check(quiet(),"name selects kick without a preview");
    u.click(147,93);u.click(50,186);t.check(!quiet(),"number pad auditions kick");
    u.click(147,93);u.click(50,186,true);t.check(quiet(),"shifted pad is quiet");
    u.click(317,186);u.click(50,186);t.check(quiet(),"muted pad is quiet");
    u.click(317,186);u.click(122,335);
    u.dragTo(690,226,p.resonance,80);u.dragTo(808,226,p.drive,30);
    t.check(p.resonance==80 && p.drive==30,"live bass edits through both dials");
    u.click(75,94);u.run(38336);
    t.check(s.playing&&s.step==7,"Play at scale "+String(scale));
    u.click(657,90); // between bars
    t.check(s.pending==1,"queued pattern and blink");
    if(scale==1)u.snap(dir.getChildFile("Panel.png"),1);
    else u.snap(dir.getChildFile("Panel-150.png"),1.5f);
    u.click(335,95);t.check(s.take==Idle,"Rec disabled while queued");
    u.click(590,95);u.click(335,95);
    t.check(s.pending==-1&&s.take==Armed,"cancel B and arm cutoff");
    u.dragTo(571,230,p.cutoff,35);
    t.check(s.take==Recording,"drag starts capture");
    u.click(657,95);t.check(s.pending==-1,"record blocks queued changes");
    u.run(32000);u.dragTo(571,230,35,102);u.run(45000);
    t.check(s.take==Idle&&p.lane.valid&&p.lane.points[0]==35&&p.lane.points[15]==102,"recorded complete cutoff ride");
    u.click(798,375);
    t.check(p.motion==TrigHold,"switch to Trig Hold");
    u.click(317,186);t.check(s.session.mute[Kick]==1,"mute kick");
    u.run(76800);
    u.click(317,186);t.check(!s.session.mute[Kick],"restore kick");
    u.click(657,95);u.run(76800);
    t.check(s.session.slot==1&&s.pending==-1,"switch to B");
    u.click(317,334);t.check(s.session.mute[Bass]==1,"mute B bass");
    auto& q=s.session.patterns[1];
    if(!q.roll[2])u.click(386,286);
    u.click(412,488);t.check(q.rollType==2&&q.roll[2]==1,"hat double");
    u.click(486,488);t.check(q.rollType==3,"hat triple");
    u.click(486,488);t.check(q.rollType==4,"hat quadruple");
    u.click(412,488);
    u.dragTo(250,488,q.strength,0);
    t.check(q.rollType==3 && q.strength==0,"return roll to three, lower accent strength to zero");
    u.dragTo(250,488,0,64);
    t.check(q.strength==64 && q.accent[0] && !q.accent[1] && !q.accent[2] &&
            q.steps[Accent][0] && q.steps[Accent][8],"raise kick-only accents on 1 and 9 to 64");
    u.click(486,187);t.check(q.accent[0]==0,"kick accent disabled");
    u.click(486,187);u.click(110,486);u.click(54,609);
    t.check(!q.steps[Accent][0]&&q.accent[0]==1,"accent row independent of kick");
    u.click(54,609);u.dragTo(932,228,s.session.tube,0);
    const int trim=s.session.trim;
    t.check(s.session.tube==0,"main gain at minimum");
    u.dragTo(932,228,0,62);
    t.check(s.session.tube==62&&q.steps[Accent][0]==1&&trim==s.session.trim,"raise main gain at fixed trim");
    u.click(246,90);t.check(s.playing&&s.step==0,"reset to first step");
    u.click(147,93);t.check(!s.playing,"stop and silence");
    u.click(122,335);u.click(52,613);
    const int old=q.note[0],gate=q.gate[0];
    u.click(663,545);u.click(835,545);
    t.check(q.note[0]==old+1&&q.gate[0]==gate+1,"step note and quarter gate");
    u.click(253,542);u.click(52,613);
    t.check(!q.steps[Bass][0]&&q.note[0]==old+1,"toggle retains pitch");
    u.click(120,186,true);u.click(54,613);
    t.check(!q.steps[Kick][0],"quiet part select and step edit");
    u.click(54,613);u.click(122,335);u.click(52,613);
    u.click(317,334);u.click(590,95);
    t.check(s.session.slot==0 && !s.session.mute[Bass] && p.lane.valid && p.motion==TrigHold,
            "return to A with bass enabled");
    t.check(Diagnostics::recall(u.ui,dir.getChildFile(scale==1?"Performed.emxstudy":"Performed-150.emxstudy")),
            "save the performed A and B pair, clear it and reopen through panel");
    u.runtime.link.begin(48000);u.draw(scale);
    u.click(75,94);const auto first=s.effective;
    bool moved=false;
    for(int i=1;i<16;++i){u.run(4800);moved=moved||std::abs(s.effective-first)>30;}
    t.check(s.playing && moved && p.lane.valid,"recalled motion changes the filter on playback");
    u.click(147,93);
}
void files(const File& dir,Evidence& t){
    const auto f=dir.getChildFile("Recovery.emxstudy");
    Bridge r;r.begin(48000);
    std::array<float,512> l{},h{};
    auto process=[&]{r.flush();r.audio(l.data(),h.data(),512);r.read();};
    auto put=[&](Op op,int value,int part=0){r.submit({op,part,0,value});};
    put(Op::Drive,39);put(Op::Slot,1);put(Op::Resonance,49);put(Op::Slot,0);
    put(Op::Rec,0);put(Op::Play,0);put(Op::Cutoff,44);process();
    for(int i=0;i<151;++i)process();
    put(Op::CutoffRelease,0);process();
    const auto old=r.view().state.session.patterns[0].lane;
    t.check(old.valid&&old.points[0]==44,"existing sweep");
    put(Op::Rec,0);put(Op::Cutoff,92);process();
    const auto epoch=r.generation();
    r.submit({Op::Note,0,15,66});
    // A final callback exits before control resumes, then the endpoint never calls again.
    std::thread ending([&]{r.audio(l.data(),h.data(),512);});
    ending.join();
    r.submit({Op::Note,0,15,68});
    r.quiesced();
    const auto state=r.view().state;
    const auto& x=state.session;
    t.check(!r.running()&&!state.playing&&state.take==Idle&&r.lost()==1,"detached without new callback, one queued edit discarded");
    t.check(x.patterns[0].drive==39&&x.patterns[1].resonance==49&&x.patterns[0].note[15]==66&&
        x.patterns[0].lane.points[0]==44,"both patterns and previous complete motion retained");
    Session dest;
    t.check(writeSession(f,x)&&readSession(f,dest)&&encode(dest)==encode(x),"device-free save and exact recall");
    t.check(!writeSession(f,Session{},true)&&readSession(f,dest)&&encode(dest)==encode(x),"write failure retains old session");
    auto truncated=encode(x);truncated.setSize(27);
    auto newer=encode(x);static_cast<char*>(newer.getData())[4]=5;
    // Make the unknown version self-consistent so this tests the version gate, not the checksum.
    const auto rehash=[](MemoryBlock& block){
        auto* raw=static_cast<unsigned char*>(block.getData());
        std::uint32_t h=2166136261u;
        for(size_t i=0;i<block.getSize()-4;++i)h=(h^raw[i])*16777619u;
        for(int i=0;i<4;++i)raw[block.getSize()-4+i]=static_cast<unsigned char>(h>>(i*8));
    };
    rehash(newer);
    auto invalid=x;invalid.tempo=19;
    auto nan=x;nan.patterns[1].lane.phase=std::numeric_limits<double>::quiet_NaN();
    auto corrupt=encode(x);static_cast<char*>(corrupt.getData())[67]^=1;
    t.check(!decode(truncated,dest)&&!decode(encode(invalid),dest)&&!decode(encode(nan),dest)&&
        !decode(newer,dest)&&!decode(corrupt,dest)&&encode(dest)==encode(x),"reject damaged, invalid, nonfinite and newer files atomically");
    auto badNew=x;badNew.patterns[1].kickBody=128;
    auto badS2=x;badS2.patterns[0].note2[0]=23;
    auto extra=encode(x);extra.setSize(extra.getSize()+1,true);
    auto oversized=dir.getChildFile("Oversized.test");
    t.check(!decode(encode(badNew),dest)&&!decode(encode(badS2),dest)&&
        oversized.replaceWithData(extra.getData(),extra.getSize())&&!readSession(oversized,dest)&&
        encode(dest)==encode(x),"reject invalid v3 fields and oversized file without changing state");
    r.replace(dest);r.begin(44100);
    t.check(!r.sendInGeneration({Op::Play},epoch)&&!r.view().state.playing&&
            r.view().state.session.patterns[0].lane.phase==old.phase,"old-generation command rejected and musical phase retained");
    r.quiesced();
    Engine a,b;a.load(x);b.load(dest);a.apply({Op::Play});b.apply({Op::Play});
    float aa[512],ab[512],ba[512],bb[512];bool same=true;
    for(int i=0;i<320;++i){
        a.process(aa,ab,512);b.process(ba,bb,512);
        for(int j=0;j<512;++j)same=same&&aa[j]==ba[j]&&ab[j]==bb[j];
    }
    t.check(same,"two-bar reopened audio identical");
    r.begin(48000);
    for(int i=0;i<65;++i)r.submit({Op::Toggle,Kick,1});
    r.submit({Op::Play});r.submit({Op::Stop});process();process();
    t.check(!r.view().state.playing,"stop defeats stale play behind >64 messages");
    for(auto opcode:{Op::Preview,Op::Rec}){
        r.quiesced();r.begin(48000);
        for(int i=0;i<127;++i)r.submit({Op::Toggle,Kick,1});
        r.submit({opcode,Kick});r.submit({Op::Stop});process();process();
        const bool quiet=std::all_of(l.begin(),l.end(),[](float v){return v==0;});
        t.check(!r.view().state.playing&&r.view().state.take==Idle&&quiet,
                opcode==Op::Rec?"stop cancels queued take arming":"stop cancels queued preview");
        r.submit({Op::Play});process();
        t.check(r.view().state.playing,"play after stopped queue drains");
    }
    r.quiesced();r.begin(48000);
    for(int i=0;i<257;++i)r.submit({Op::Toggle,Kick,1});
    process();
    t.check(r.failed()&&r.overflowed()&&!r.view().state.playing&&
        std::all_of(l.begin(),l.end(),[](float v){return v==0;}),"overflow stops independently of queue space");
    r.quiesced();
}
struct Spectrum {double band;std::array<double,13> levels;std::vector<float> signal;};
Spectrum sweep(int sr,int res,int drive,Evidence& t,bool skipRes=false,bool skipDrive=false,
               bool drums=false,bool bypass=false){
    PadProbe pad(sr);
    pad.runtime.link.quiesced();
    Session session;
    auto& p=session.patterns[0];
    if(drums){p.steps[Kick][0]=1;p.steps[Open][2]=1;p.steps[Closed][3]=1;}
    else {p.steps[Bass][0]=1;p.note[0]=45;p.gate[0]=64;}
    p.resonance=p.drive=0;p.cutoff=72;
    pad.runtime.link.replace(session);
    pad.runtime.link.offlineEngine().bypassDrive(bypass);
    pad.runtime.link.begin(sr);pad.draw();
    if(skipRes)Diagnostics::unbind(pad.ui,Op::Resonance);
    pad.dragTo(690,226,0,res);
    if(skipDrive)Diagnostics::unbind(pad.ui,Op::Drive);
    pad.dragTo(808,226,0,drive);
    const auto& q=pad.state().session.patterns[0];
    t.check(q.resonance==(skipRes?0:res)&&q.drive==(skipDrive?0:drive),"physical knob input "+String(q.resonance)+"/"+String(q.drive));
    pad.runtime.link.submit({Op::Play});
    Spectrum result{};
    auto& dry=result.signal;
    dry.resize(sr*5/4);
    std::vector<float> l(dry.size()),r(dry.size());
    pad.runtime.link.audio(l.data(),r.data(),int(dry.size()),dry.data());
    if(drums)return result;
    double energy=0;
    for(int i=0;i<sr;++i)energy+=double(dry[sr/4+i])*dry[sr/4+i];
    if(energy<=0)throw std::runtime_error("silent bass binding");
    const double match=std::sqrt(sr/energy);
    for(int h=1;h<=12;h++){
        double x=0,y=0;
        for(int i=0;i<sr;++i){
            const auto theta=MathConstants<double>::twoPi*110*h*i/sr;
            x+=std::cos(theta)*dry[sr/4+i]*match;y+=std::sin(theta)*dry[sr/4+i]*match;
        }
        result.levels[h]=x*x+y*y;
    }
    const auto f=result.levels[1];
    if(f<1e-10)throw std::runtime_error("silent bass binding");
    double band=0;
    for(int h=1;h<=12;h++){
        if(h>=9&&h<=11)band+=result.levels[h]/f;
        result.levels[h]=10*std::log10(std::max(1e-20,result.levels[h]/f));
    }
    result.band=10*std::log10(std::max(1e-20,band));return result;
}
void controls(Evidence& t,int sr){
    auto r0=sweep(sr,0,0,t),r1=sweep(sr,96,0,t),rBroken=sweep(sr,96,0,t,true);
    auto d0=sweep(sr,32,0,t),d1=sweep(sr,32,96,t),dBroken=sweep(sr,32,96,t,false,true);
    auto dist=[&](const Spectrum& s){
        double v=0;
        for(int i=2;i<=12;++i)if(std::min(s.levels[i],d0.levels[i])>-50)
             v=std::max(v,std::abs(s.levels[i]-d0.levels[i]));
        return v;
    };
    t.lines<<"UI path at "<<sr<<" Hz: peak band delta "<<String(r1.band-r0.band,3)<<" dB, drive delta "<<String(dist(d1),3)<<" dB, disconnected "<<String(rBroken.band-r0.band,3)<<"/"<<String(dist(dBroken),3)<<" dB\n";
    t.check(r1.band-r0.band>=3&&rBroken.band-r0.band<3,"resonance threshold and disconnected control failure");
    t.check(dist(d1)>=1&&dist(dBroken)<1,"drive threshold and disconnected control failure");
    auto diff=[](const Spectrum& a,const Spectrum& b){
        float error=0;
        for(size_t i=0;i<a.signal.size();++i)error=std::max(error,std::abs(a.signal[i]-b.signal[i]));
        return error;
    };
    auto reference=sweep(sr,32,0,t,false,false,false,true);
    t.check(diff(d0,reference)<=1.e-6f,"panel Drive 0 matches hard bypass");
    auto kit=sweep(sr,0,0,t,false,false,true);
    auto kitRes=sweep(sr,96,0,t,false,false,true);
    auto kitD0=sweep(sr,32,0,t,false,false,true);
    auto kitD1=sweep(sr,32,96,t,false,false,true);
    t.check(std::any_of(kit.signal.begin(),kit.signal.end(),[](float v){return std::abs(v)>.01f;}) &&
            diff(kit,kitRes)<=1.e-6f && diff(kitD0,kitD1)<=1.e-6f,
            "drums alone stay identical through both bass knob gestures");
}
}
// Run on a dated four-part reference build, then again with migrated v1 sessions.
// The external verifier compares raw floats and all trace fields across the two.
static void checkLegacy(const File& dir,Evidence& t){
    auto fixtures=File::getCurrentWorkingDirectory().getChildFile("reference/Sessions");
    FileOutputStream audio(dir.getChildFile("Legacy.f32"));
    audio.setPosition(0);audio.truncate();
    String events;
    for (auto label:{"Blank","Night-Relay","Performed"}){
        const auto src=fixtures.getChildFile(String(label)+".emxstudy");
        Session session;
        if(!readSession(src,session))throw std::runtime_error("Missing or unreadable v1 session in reference/Sessions");
        MemoryBlock data;
        auto sentinel=response();
        if(!src.loadFileAsData(data))throw std::runtime_error("Missing legacy session");
        auto bytes=static_cast<unsigned char*>(data.getData());
        bytes[30]^=1;
        const bool corrupt=!decode(data,sentinel);
        data.setSize(1223);
        t.check(corrupt&&!decode(data,sentinel)&&encode(sentinel)==encode(response()),String("reject corrupt and short v1 ")+label);
        const auto original=dir.getChildFile(String("Protected-")+label+".emxstudy");
        t.check(src.copyFileTo(original)&&!writeSession(original,response())&&original.hasIdenticalContentTo(src),
                String("v1 cannot be replaced in place ")+label);
        const auto dest=dir.getChildFile(String("Copy-")+label+".emxstudy");
        Session again;
        t.check(writeSession(dest,session)&&readSession(dest,again)&&encode(again)==encode(session),
                String("independent round trip for ")+label);
        for (int sr:{44100,48000}) for(int slot:{0,1}){
            Engine e; std::array<Event,512> list{};
            Trace trace{list.data(),list.size()}; e.trace(&trace);
            if(!(e.prepare(sr)&&e.load(again)&&!e.snapshot().playing&&e.apply({Op::Slot,0,0,slot})&&e.apply({Op::Play})))
                throw std::runtime_error("Legacy state");
            const int length=sr*16/5;
            std::vector<float> l(length),r(length);
            e.process(l.data(),r.data(),length);
            if(trace.overflow||l!=r||e.snapshot().fault||!audio.write(l.data(),l.size()*sizeof(float)))
                throw std::runtime_error("Legacy reference output");
            events<<label<<" "<<sr<<" "<<slot<<"\n";
            for(size_t i=0;i<trace.used;++i){
                auto v=list[i];
                events<<juce::int64(v.sample)<<" "<<int(v.kind)<<" "<<v.slot<<" "<<v.step<<" "<<v.part
                      <<" "<<v.value<<" "<<String(v.gain,15)<<"\n";
            }
        }
    }
    audio.flush();
    t.check(audio.getStatus().wasOk()&&dir.getChildFile("Legacy-events.txt").replaceWithText(events),
            "exported both slots at both rates for all three v1 fixtures");
}
static void responseGestures(const File& dir,Evidence& t,float scale){
    PadProbe u;
    auto& bridge=u.runtime.link;
    bridge.quiesced();
    t.check(bridge.replace(response()),"load Response");
    bridge.begin(48000);
    u.draw(scale);
    const auto& s=u.state();
    const auto& p=s.session.patterns[1];
    u.click(657,90);
    // Two pointer events before a repaint must never edit the stale S1 filter.
    auto select=u.event(125,438,438);
    u.ui.mouseDown(select);u.ui.mouseUp(select);
    auto fast=u.event(602,304,304);
    u.ui.mouseDown(fast);u.ui.mouseUp(fast);u.run();u.draw(scale);
    t.check(p.cutoff==72&&p.cutoff2==72,"rapid S2 selection cannot write the stale S1 filter");
    u.click(72,95);u.run(10500);
    u.snap(dir.getChildFile(scale==1?"Response.png":"Response-150.png"),scale);
    u.click(338,92);
    t.check(s.session.slot==1&&s.playing&&s.take==Idle&&s.step==2,"S2 disables REC and leaves playback running");
    u.click(148,95);
    u.click(188,610);
    u.click(663,545);u.click(835,545);
    t.check(p.note2[2]==65&&p.gate2[2]==5&&p.note[2]==45&&p.gate[2]==4,"S2 note and gate isolated");
    u.dragTo(571,230,p.cutoff2,33);
    u.dragTo(690,230,p.resonance2,47);
    u.dragTo(808,230,p.drive2,86);
    t.check(p.cutoff2==33&&p.resonance2==47&&p.drive2==86&&p.cutoff==72&&p.resonance==64&&p.drive==18,
            "S2 controls leave S1 intact");
    u.click(602,304);
    t.check(p.cutoff2==34&&p.cutoff==72,"S2 cutoff increment routed to S2");
    u.click(231,545);u.click(55,610);u.click(317,435);
    t.check(p.steps[Answer][0]&&s.session.mute[Answer]&&!s.session.mute[Bass],"S2 trigger and mute");
    u.click(316,435);u.click(317,336);
    t.check(!s.session.mute[Answer]&&s.session.mute[Bass],"mute S1 independently");
    u.click(148,95);u.click(54,385);
    t.check(std::any_of(std::begin(u.a),std::begin(u.a)+64,[](float a){return std::abs(a)>.0001f;}),"D2 number auditions snare");
    u.click(386,385);u.click(450,385);u.click(317,385);u.click(55,610);u.click(270,385);
    t.check(p.roll[Snare]&&p.accent[Snare]&&p.steps[Snare][0]&&p.level[Snare]==65&&s.session.mute[Snare],"D2 roll, accent, mute, trigger and level");
    u.click(920,465);
    t.check(p.kickBody==0&&s.session.patterns[0].kickBody==96,"Original on B only");
    u.dragTo(575,477,0,58);
    t.check(p.kickBody==58,"Body drag");
    u.click(1020,465);
    t.check(p.kickBody==96,"Body shortcut");
    u.click(122,335);u.click(335,95);u.click(125,436);
    u.click(75,93);u.dragTo(571,230,72,49);u.click(125,436);
    t.check(s.take==Recording&&p.cutoff2==34,"S1 editor locked during arm and recording");
    u.run(77000);
    t.check(s.take==Idle&&p.lane.valid&&p.lane.points[0]==49&&p.cutoff2==34,"S1 recording commits independently");
    u.click(148,95);
    auto v1=dir.getChildFile("Protected-Night-Relay.emxstudy");
    const auto before=encode(s.session);
    t.check(Diagnostics::refusedSave(u.ui,v1)&&
            before==encode(u.state().session),"protected original and unsaved six-part edits survive failed panel save");
    bridge.quiesced();
    Session again{};
    auto save=dir.getChildFile(scale==1?"Six.edited.emxstudy":"Six.edited-150.emxstudy");
    t.check(writeSession(save,s.session)&&readSession(save,again)&&encode(again)==encode(s.session)&&
            bridge.replace(again)&&!u.state().playing&&u.state().session.slot==1,"full v3 recall stopped, including edits and mutes");
}
static void sessionExports(const File& dir,Evidence& t){
    auto comparison=examples();
    comparison.patterns[1]=comparison.patterns[0];
    for(int i=0;i<2;++i){
        auto& p=comparison.patterns[i];
        p.level[Kick]=127;p.level[Open]=p.level[Closed]=p.level[Bass]=38;
        p.kickBody=i?96:0;
    }
    auto save=[&](String label,const Session& value){
        const auto file=dir.getChildFile(label+".emxstudy");
        Session copy{};
        t.check(writeSession(file,value)&&readSession(file,copy)&&encode(copy)==encode(value)&&
                file.getSize()>1224&&file.getSize()==juce::int64(encode(value).getSize()),"verified "+label);
    };
    save("After-16",after16());save("Response",response());save("Kick-Body-AB",comparison);
    save("Rainforest",forest());
}
static void studioChecks(const File& dir,Evidence& t,float scale){
    PadProbe pad;
    auto& link=pad.runtime.link;
    link.quiesced();
    t.check(link.replace(after16()),"open the After 16 pair for panel tests");
    link.begin(48000);
    pad.draw(scale);
    auto step=[&](int n=64){pad.run(n);pad.ui.tickForTest();pad.draw(scale);};
    auto click=[&](float x,float y){pad.click(x,y);pad.ui.tickForTest();pad.draw(scale);};
    auto shot=[&](const String& name){if(scale==1)pad.snap(dir.getChildFile("After16-"+name+".png"),scale);};
    const auto& st=pad.state();
    const auto& p=st.session.patterns[0];
    click(70,93);step(51000);shot("Mix");
    click(110,287);click(652,158);click(805,477);shot("Track");
    t.check(st.meetPart==Closed && st.meetStep==2 && st.meetBeats>0,"Meet from Track predicts the next hat and kick coincidence");
    click(805,477);t.check(st.meetPart<0,"cancel Meet from Track");
    click(716,275);click(934,548);click(52,612);
    t.check(p.length[Closed]==17 && st.activeLength[Closed]==15,"Track/P2 pad 17 queues without moving the clock");
    click(894,360); // eighth triplets
    step(28000);
    t.check(st.activeLength[Closed]==17 && st.activeDivision[Closed]==3,"local triplet and length restart on next bar");
    click(737,96);t.check(st.land,"Land queues");
    step(76800);
    t.check(!st.land && st.local[Closed]==0 && st.local[Snare]==0,"Land unifies moving rows");
    click(157,93);
    click(132,337);click(946,154);
    click(986,274);click(630,273);click(829,385); // tile seven steps into eight
    t.check(st.audition==Bass && Diagnostics::hasIdea(pad.ui),"Manual Repeat queues a visible idea");
    click(844,95);
    t.check(st.gen && st.audition==Bass && Diagnostics::hasIdea(pad.ui),"enabling GEN retains the Manual audition and outline");
    click(844,95);t.check(!st.gen && st.audition<0&&!Diagnostics::hasIdea(pad.ui),"leaving GEN removes preview and outline");
    click(870,211);
    click(830,386);
    t.check(!st.gen && st.audition<0,"Manual blocks Continue even when its panel is selected");
    click(846,92);
    click(986,274); // Replace
    click(563,385);click(1059,613);click(563,385);
    t.check(st.gen && p.pin[Bass][15],"pin a rest on S1");
    click(827,385);shot("Fill");
    t.check(st.audition==Bass,"Continue previews the selected bass row");
    click(986,385);
    t.check(st.undo && p.method[Bass]==3 && !p.steps[Bass][15],"Keep commits an inferred row with protected silence");
    click(681,430);
    t.check(!st.undo && p.method[Bass]==0 && p.note[0]==33 && p.steps[Bass][14],"Undo restores authored phrase");
    click(711,211);click(829,385);
    t.check(st.audition<0,"Random refuses an impossible count with Empty Only");
    click(986,274);click(829,385);
    t.check(st.audition==Bass,"Random makes an audition");
    click(564,429);
    t.check(st.audition<0,"cancel proposal");
    click(74,89);click(1033,156);click(592,402);
    t.check(st.live && st.gen && st.listenBar==1,"arm Live for S2 from performance panel");
    t.check(Diagnostics::cue(st).startsWith("Armed."),"before listen bar show armed");
    step(76800);step();
    t.check(st.ready && st.nextReply==2,"Live prepared the first reply outside the audio callback");
    t.check(Diagnostics::cue(st).startsWith("First reply ready"),"show queued first reply");
    step(76800);
    t.check(st.replyNumber==1&&!st.skipped && !st.reply.hit[14]&&!st.reply.hit[15],"Live sounds with protected final two rests");
    shot("Live");
    t.check(Diagnostics::cue(st).startsWith("Playing reply 1 of 4."),"sounding bar precedes readiness for the next");
    auto skipped=st;skipped.skipped=true;skipped.ready=true;
    t.check(Diagnostics::cue(skipped).startsWith("Reply skipped"),"skipped cue takes priority over an upcoming reply");
    click(751,405);step(76800);t.check(st.frozen && st.replyNumber==2,"Freeze holds next reply");
    click(870,404);
    t.check(!st.live && st.undo && p.method[Answer]==4,"Live Keep turns S2 reply into editable notes");
    click(842,88);
    t.check(!st.gen && p.method[Answer]==4,"Manual keeps explicit S2 edits");
    click(154,93);click(114,388);click(852,151);
    click(839,271);click(642,349);
    t.check(p.sound[Snare].insert==2 && p.sound[Snare].delay==60 && p.sound[Kick].delay==0,"isolated snare saturation and send");
    auto hold=pad.event(588,424,424);
    pad.ui.mouseDown(hold);step();
    t.check(st.throwing[Snare],"Throw armed while held");
    pad.ui.mouseUp(hold);step();
    t.check(!st.throwing[Snare],"Throw cancels before the hit");
    shot("FX");
    if(scale!=1)return;
    MemoryOutputStream data;
    data.write("RIFF",4);data.writeInt(36+9600);data.write("WAVEfmt ",8);data.writeInt(16);
    data.writeShort(1);data.writeShort(1);data.writeInt(48000);data.writeInt(96000);
    data.writeShort(2);data.writeShort(16);data.write("data",4);data.writeInt(9600);
    for(int i=0;i<4800;++i)data.writeShort(short(14000*std::sin(.057*i)*std::exp(-.001*i)));
    const File wave=dir.getChildFile("Pluck.wav");
    t.check(wave.replaceWithData(data.getData(),data.getDataSize()),"write WAV fixture");
    auto& rt=pad.runtime;
    pad.ui.filesDropped({wave.getFullPathName()},101,389+pad.ui.headerHeight());
    for(int i=0;i<80 && !rt.assets[0];++i){Thread::sleep(4);step();}
    step(512);
    t.check(rt.assets[0]&&p.sound[Snare].source==11 && std::any_of(pad.a,pad.a+512,[](float x){return std::abs(x)>1e-5f;}),
            "drop onto drum, preview WAV, leave current sound intact");
    shot("Sound");
    click(74,92);click(1020,247);
    t.check(p.sound[Snare].source==userBase && st.activeSource[Snare]==11,"Assign waits for the bar");
    step(76800);
    t.check(st.activeSource[Snare]==userBase,"Assign switches on downbeat");
    click(151,93);
    link.quiesced();
    t.check(Diagnostics::recall(pad.ui,dir.getChildFile("Drop.emxstudy")) && rt.assets[0] && rt.assets[0]->pcm.size()==4800,
            "portable sample and both patterns through panel save, new and reopen");
    link.begin(48000);
    link.submit({Op::Preview,Snare});pad.run(512);
    t.check(std::any_of(pad.a,pad.a+512,[](float x){return std::abs(x)>1e-5f;}),"reopened WAV reaches the production mix");
    t.check(!st.playing && !st.gen && !link.failed() && !link.view().rejected,"reopen stopped in Manual, all studio commands accepted");
}
static void checkDevices(const File& dir,Evidence& t,float scale){
    PadProbe pad;
    auto& link=pad.runtime.link;
    link.quiesced();
    t.check(link.replace(forest()),"prepare Rainforest for pad checks");
    link.begin(48000);
    Diagnostics::forestTitle(pad.ui);
    auto draw=[&]{pad.ui.tickForTest();pad.draw(scale);};
    auto tap=[&](int x,int y){pad.click(float(x),float(y));draw();};
    const auto& state=pad.state();
    const auto& d=state.session.patterns[0].devices;
    draw();tap(370,36);
    pad.snap(dir.getChildFile(scale==1?"Devices.png":"Devices-150.png"),scale);
    tap(270,170);t.check(!d.kick[KOn],"Rain toggle");
    tap(270,170);tap(265,463);
    t.check(d.kick[KOn]&&d.kick[KBend]==96,"Rain up");
    pad.dragTo(105,249,80,103);
    pad.dragTo(530,279,d.voice[0][VLength],77);
    t.check(d.kick[KPunch]==103 && d.voice[0][VLength]==77,"kick and voice drags at current zoom");
    link.submit({Op::Device,1,VGrain,56});link.submit({Op::Device,1,VDensity,106});pad.run();
    t.check(d.voice[0][VGrain]==56&&d.voice[0][VDensity]==106,"same tick distinct knobs survive coalescing");
    tap(494,170);tap(623,170);tap(143,608);
    t.check(d.voice[1][VLength]>110 && state.lastStream==1,"stream two plays a long howl");
    tap(324,569);t.check((d.hits[0]&1)!=0,"first stream pad");
    for(int i=0;i<streamCount;++i){
        tap(188,570+37*i);
        t.check(state.session.streamMute[i]==1,"independent stream row mute "+String(i+1));
    }
    tap(779,36);t.check(state.session.streamMute[streamCount]==1,"mute all leads on Devices");
    tap(275,34);
    tap(779,36);
    t.check(!state.session.streamMute[streamCount]&&state.session.streamMute[3],"Mixer restores individual mute states");
    for(int i=0;i<streamCount;++i){
        tap(260+267*i,690);t.check(!state.session.streamMute[i],"Mixer restores stream "+String(i+1));
        const int before=d.voice[i][VLevel];
        tap(226+267*i,691);
        t.check(d.voice[i][VLevel]==before+1,"shared mixer level "+String(i+1));
    }
    tap(871,691);tap(142,682);
    t.check(state.lastStream==3,"Mixer jumps to stream four");
    const int cycle=d.cycle[3];tap(234,682);
    t.check(d.cycle[3]==cycle-1,"stream length edit");
    tap(289,682);t.check(d.cycle[3]==cycle,"restore stream length");
    auto press=[&](int k){pad.ui.keyPressed(KeyPress(k));pad.run();draw();};
    press('G');t.check(state.lastStream==3,"fourth stream key");
    press('3');press('L');
    t.check(state.session.streamMute[2]&&state.session.streamMute[streamCount],"keyboard stream and group mute");
    press('3');press('L');tap(494,170);
    tap(70,93);tap(844,95);tap(114,532);pad.run(103000);draw();
    t.check(state.playing&&state.gen&&state.weave&&state.onsets>0,"visible weave selects generated voices");
    if(scale==1)pad.snap(dir.getChildFile("Weave.png"),scale);
    pad.click(187,570,true);pad.run(36000);draw();
    t.check(state.weave && state.session.streamMute[0] && state.streamGate[0]>50 && state.streamGate[0]<80,
        "Shift-click fades one stream under Weave");
    tap(188,570);pad.run(1200);draw();
    t.check(state.streamGate[0]==127,"ordinary click restores stream");
    pad.click(773,35,true);pad.run(36000);draw();
    t.check(state.session.streamMute[streamCount] && state.streamGate[3]>50 && state.streamGate[3]<80,
        "Shift-click group fade reaches every strip");
    tap(773,35);pad.run(1200);draw();
    tap(844,95);
    t.check(!state.gen&&!state.weave&&(d.hits[0]&1),"Manual returns to authored masks");
    tap(148,95);
    if(scale==1){
        const auto wave=dir.getChildFile("Pluck.wav");
        pad.ui.filesDropped({wave.getFullPathName()},560,610+pad.ui.headerHeight());
        for(int i=0;i<100 && !pad.runtime.assets[0];++i){Thread::sleep(4);pad.run();draw();}
        pad.run();draw();tap(1020,170);tap(145,611);
        t.check(d.voice[1][VSource]==userBase&&d.voice[1][VShred]>110&&state.lastStream==1
                &&state.session.patterns[0].sound[Kick].source==0,"drop and Shred retain WAV without drum assignment");
        t.check(!link.failed()&&!link.view().rejected,"uninterrupted device commands");
    }
}
#include "MenuChecks.h"
#include "SaveChecks.h"
int runThemeChecks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    Evidence t;
    try{
        for(const auto scale:{1.f,1.5f}){
            PadProbe pad;
            auto& link=pad.runtime.link;
            link.quiesced();t.check(link.replace(forest()),"theme session");link.begin(48000);
            Diagnostics::forestTitle(pad.ui);
            t.check(pad.ui.headerHeight()==104,"default canopy");
            auto step=[&](int x,int y){pad.click(float(x),float(y));pad.ui.tickForTest();pad.draw(scale);};
            pad.draw(scale);step(370,36);
            pad.snap(dir.getChildFile(scale==1?"Devices.png":"Devices-150.png"),scale);
            if(scale==1){
                step(70,93);step(844,95);step(114,532);pad.run(103000);pad.ui.tickForTest();
                t.check(pad.state().weave,"weave active");
                pad.snap(dir.getChildFile("Playing.png"),1);
                step(532,170);pad.snap(dir.getChildFile("Stream3.png"),1);
                step(278,36);pad.snap(dir.getChildFile("Mixer.png"),1);
                step(1066,37);step(479,326);pad.snap(dir.getChildFile("Themes.png"),1);
                step(795,588);
                t.check(pad.ui.headerHeight()==0,"classic geometry");
                step(963,588);t.check(pad.ui.headerHeight()==104&&pad.state().weave,"restore Canopy while playing");
            }
        }
    }catch(const std::exception& e){t.check(false,e.what());}
    t.lines<<"Passed "<<t.passed<<"  Failed "<<t.failed<<"\n";
    if(!dir.getChildFile("checks.txt").replaceWithText(t.lines))return 2;
    return t.failed==0?0:1;
}
int runChecks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    Evidence t;
    try{
        String details;
        const bool ok=runDiagnosticChecks(details);
        t.lines<<details<<"\n";
        t.check(ok,"mark history, timing classifier and transparent diagnostics");
        String storageReport;
        t.check(runStorageChecks(dir,storageReport),"portable samples and legacy sessions");
        t.lines<<storageReport<<"\n";
        Diagnostics::saveChecks(dir,t);
        Diagnostics::menuChecks(dir,t,1);
        Diagnostics::menuChecks(dir,t,1.5f);
        runExportChecks(dir.getChildFile("Export-tests"),[&](bool ok,const String& name){t.check(ok,name);});
        Diagnostics::pendingWav(t);
        studioChecks(dir,t,1);studioChecks(dir,t,1.5f);
        checkDevices(dir,t,1);checkDevices(dir,t,1.5f);
        // Optional offline diagnostic. The caller must stage the WAV locally.
        // No fixture or output from this check is part of the build package.
        const auto speech=dir.getChildFile("SpeechFixture.wav");
        if(speech.existsAsFile()){
            String error;
            Bank samples{};
            samples[0]=loadWave(speech,error);
            t.check(samples[0]!=nullptr,"local speech import "+error);
            if(samples[0]){
                Session v{};
                auto& d=v.patterns[0].devices;
                d.voice[0][VSource]=userBase;
                patchVoice(d,0,4);
                d.hits[0]=(1<<2)|(1<<5)|(1<<9);
                auto path=dir.getChildFile("Private-voice-test.wav");
                error=writeExport(path,ExportKind::Mix,2,false,v,samples);
                t.check(error.isEmpty()&&path.getSize()>10000,"local speech to Shred mix "+error);
            }
        }
        checkLegacy(dir,t);
        responseGestures(dir,t,1);responseGestures(dir,t,1.5f);
        sessionExports(dir,t);
        gestures(dir,t,1);gestures(dir,t,1.5f);
        files(dir,t);
        Diagnostics::loss(dir,t,false);Diagnostics::loss(dir,t,true);
        controls(t,44100);controls(t,48000);
        t.check(writeSession(dir.getChildFile("Night-Relay.emxstudy"),examples()),"save initial demo");
        t.check(writeSession(dir.getChildFile("Blank.emxstudy"),Session{}),"save blank pair");
    }catch(const std::exception& e){t.check(false,e.what());}
    t.lines<<"Passed "<<t.passed<<"  Failed "<<t.failed<<"\n";
    if(!dir.getChildFile("checks.txt").replaceWithText(t.lines))return 2;
    return t.failed==0?0:1;
}
} // namespace studio
