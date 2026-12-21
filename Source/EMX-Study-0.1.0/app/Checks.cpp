// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "SessionFile.h"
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
    SimType():AudioIODeviceType("Simulation"){}
    void scanForDevices() override{}
    StringArray getDeviceNames(bool input) const override{return input?StringArray{}:StringArray{"One","Two"};}
    int getDefaultDeviceIndex(bool) const override{return 0;}
    int getIndexOfDevice(AudioIODevice* d,bool in) const override{return getDeviceNames(in).indexOf(d->getName());}
    bool hasSeparateInputsAndOutputs() const override{return true;}
    AudioIODevice* createDevice(const String& nameIn,const String&) override{return new SimDevice(nameIn);}
};
}

struct Diagnostics {
    static void unbind(Panel& u, Op op){
        u.hits.erase(std::remove_if(u.hits.begin(),u.hits.end(),
                    [op](const auto& h){return h.command.op==op;}),u.hits.end());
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
        auto x=examples();
        auto& prev=x.patterns[0].lane;
        prev.valid=1;prev.phase=.375;
        for(int i=0;i<16;++i)prev.points[i]=40+2*i;
        d.type=std::make_unique<SimType>();
        if(!b.replace(x)||!d.connect("One",48000,512))throw std::runtime_error("simulated device start");
        const auto epoch=b.generation();
        float left[512]{},right[512]{};float* out[]={left,right};
        auto dispatch=[&]{d.audioDeviceIOCallbackWithContext(nullptr,0,out,2,512,{});d.tick();};
        b.submit({Op::Drive,0,0,39}); b.submit({Op::Slot,0,0,1});
        b.submit({Op::Resonance,0,0,49}); b.submit({Op::Slot,0,0,0});
        b.submit({Op::Rec});b.submit({Op::Play});b.submit({Op::Cutoff,0,0,92});d.tick();dispatch();
        t.check(b.view().state.take==Recording,"replacing existing sweep at loss");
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
        scale=z;ui.setSize(juce::roundToInt(Panel::designWidth*z),juce::roundToInt(Panel::designHeight*z));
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
        return MouseEvent(source,{x*scale,y*scale},ModifierKeys(ModifierKeys::leftButtonModifier|(shift?ModifierKeys::shiftModifier:0)),
            0,0,0,0,0,&ui,&ui,Time::getCurrentTime(),{x*scale,origin*scale},Time::getCurrentTime(),1,y!=origin);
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
    u.click(412,388);t.check(q.rollType==2&&q.roll[2]==1,"hat double");
    u.click(486,388);t.check(q.rollType==3,"hat triple");
    u.click(486,388);t.check(q.rollType==4,"hat quadruple");
    u.click(412,388);
    u.dragTo(250,388,q.strength,0);
    t.check(q.rollType==3 && q.strength==0,"return roll to three, lower accent strength to zero");
    u.dragTo(250,388,0,64);
    t.check(q.strength==64 && q.accent[0] && !q.accent[1] && !q.accent[2] &&
            q.steps[Accent][0] && q.steps[Accent][8],"raise kick-only accents on 1 and 9 to 64");
    u.click(486,187);t.check(q.accent[0]==0,"kick accent disabled");
    u.click(486,187);u.click(110,386);u.click(54,509);
    t.check(!q.steps[Accent][0]&&q.accent[0]==1,"accent row independent of kick");
    u.click(54,509);u.dragTo(932,228,s.session.tube,0);
    const int trim=s.session.trim;
    t.check(s.session.tube==0,"main gain at minimum");
    u.dragTo(932,228,0,62);
    t.check(s.session.tube==62&&q.steps[Accent][0]==1&&trim==s.session.trim,"raise main gain at fixed trim");
    u.click(246,90);t.check(s.playing&&s.step==0,"reset to first step");
    u.click(147,93);t.check(!s.playing,"stop and silence");
    u.click(122,335);u.click(52,513);
    const int old=q.note[0],gate=q.gate[0];
    u.click(663,445);u.click(835,445);
    t.check(q.note[0]==old+1&&q.gate[0]==gate+1,"step note and quarter gate");
    u.click(253,442);u.click(52,513);
    t.check(!q.steps[Bass][0]&&q.note[0]==old+1,"toggle retains pitch");
    u.click(120,186,true);u.click(54,513);
    t.check(!q.steps[Kick][0],"quiet part select and step edit");
    u.click(54,513);u.click(122,335);u.click(52,513);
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
    auto newer=encode(x);static_cast<char*>(newer.getData())[4]=2;
    auto invalid=x;invalid.tempo=19;
    auto nan=x;nan.patterns[1].lane.phase=std::numeric_limits<double>::quiet_NaN();
    auto corrupt=encode(x);static_cast<char*>(corrupt.getData())[67]^=1;
    t.check(!decode(truncated,dest)&&!decode(encode(invalid),dest)&&!decode(encode(nan),dest)&&
        !decode(newer,dest)&&!decode(corrupt,dest)&&encode(dest)==encode(x),"reject damaged, invalid, nonfinite and newer files atomically");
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
int runChecks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    Evidence t;
    try{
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
