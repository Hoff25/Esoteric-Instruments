// SPDX-License-Identifier: AGPL-3.0-only
#include "Runtime.h"
#include "Diagnostics.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <iomanip>
#include <sstream>

namespace studio {
using namespace emx;
static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free &&
              std::atomic<std::uint64_t>::is_always_lock_free);
Bridge::Bridge(){live.state=engine.snapshot(); displayed=live;}
void Bridge::begin(int sr) {
    jassert(!online);
    ++generationId;
    panic=false; failure=false; overflow=false;
    pushed=0; popped=0; middle=1; back=2; front=0;
    held.reset();
    if(!engine.prepare(sr)){fault();return;}
    displayed.state=engine.snapshot();
    displayed.applied=lastSent;
    live=displayed;
    online=true;
}
void Bridge::quiesced(){
    // The device has been stopped and all in-flight callbacks have exited.
    if(!online) return;
    online=false;
    lostCount=lastSent-live.applied+(held?1:0);
    held.reset();
    engine.stop();
    live.state=engine.snapshot();
    live.applied=lastSent;
    live.peak[0]=live.peak[1]=0;
    displayed=live;
    ++generationId;
}
bool Bridge::replace(const Session& s){
    if(online || !valid(s) || !engine.load(s)) return false;
    live.state=engine.snapshot();
    displayed=live;
    return true;
}
bool Bridge::submit(Command c){
    // UI drags use the last value of a control per UI tick, preserving order at edges.
    if(online && (c.op==Op::MasterEdit||c.op==Op::Level||c.op==Op::Cutoff||c.op==Op::Drive||c.op==Op::Resonance||
                  c.op==Op::Tube||c.op==Op::Trim||c.op==Op::KickBody||c.op==Op::Strength||
                  (c.op==Op::Device && (c.part==fieldGroup || c.index>0)))){
        if(held && (held->op!=c.op || held->part!=c.part || held->index!=c.index || held->run!=c.run)) flush();
        held=c;
        return !failed();
    }
    flush();
    return sendInGeneration(c,generationId);
}
void Bridge::flush(){
    if(held){auto c=*held;held.reset();sendInGeneration(c,generationId);}
}
bool Bridge::sendInGeneration(Command c,std::uint64_t epoch){
    if(epoch!=generationId){++refusedCount;return false;}
    if(!online){
        if(c.op==Op::Play||c.op==Op::Preview||c.op==Op::Call||c.op==Op::Rec) return false;
        const bool ok=engine.apply(c);
        live.state=engine.snapshot();displayed=live;
        return ok;
    }
    if(c.op==Op::Stop){panic.store(true,std::memory_order_release);return true;}
    if(failed()||panic.load(std::memory_order_acquire)){++refusedCount;return false;}
    const auto w=pushed.load(std::memory_order_relaxed);
    if(w-popped.load(std::memory_order_acquire)>=queue.size()){
        overflow.store(true,std::memory_order_release); fault();++refusedCount;return false;
    }
    queue[w%queue.size()]={c,epoch,++lastSent};
    pushed.store(w+1,std::memory_order_release);
    return true;
}
void Bridge::publish() noexcept{
    live.state=engine.snapshot();
    slots[back]=live;
    back=middle.exchange(back|4u,std::memory_order_acq_rel)&3u;
}
const View& Bridge::read(){
    if(online && (middle.load(std::memory_order_acquire)&4u)){
        front=middle.exchange(front,std::memory_order_acq_rel)&3u;
        displayed=slots[front];
    }
    return displayed;
}
void Bridge::audio(float* left,float* right,int n,float* dry,BlockActivity* activity) noexcept{
    if(activity){activity->count=0;activity->peak=0;}
    auto finish=[&]() noexcept {
        publish();
        if(activity){
            activity->step=live.state.step;
            activity->slot=live.state.session.slot;
            activity->tempo=live.state.session.tempo;
            activity->take=live.state.take;
            activity->playing=live.state.playing;
            activity->fault=live.state.fault || failed();
        }
    };
    auto r=popped.load(std::memory_order_relaxed);
    // Keep Stop asserted across partial drains. The producer refrains from
    // enqueueing until every command that preceded Stop has been handled.
    // Acquire the stop request BEFORE reading the producer's write cursor.
    const bool stop=panic.load(std::memory_order_acquire);
    const auto end=pushed.load(std::memory_order_acquire);
    if(failed()){
        engine.stop();
        std::fill_n(left,n,0.f); std::fill_n(right,n,0.f);
        if(dry)std::fill_n(dry,n,0.f);
        finish();return;
    }
    for(unsigned count=0;r!=end && count<64;++count,++r){
        const auto m=queue[r%queue.size()];
        if(m.epoch!=generationId)continue;
        const bool rejected=!engine.apply(m.control);
        if(rejected)++live.rejected;
        if(activity)activity->controls[activity->count++]={m.control,rejected};
        live.applied=m.serial;
    }
    popped.store(r,std::memory_order_release);
    if(stop){
        engine.stop();
        if(activity)activity->controls[activity->count++]={{Op::Stop},false};
        if(r==end)panic.store(false,std::memory_order_release);
    }
    engine.process(left,right,n,dry);
    float a=0,b=0;
    for(int i=0;i<n;++i){
        if(!std::isfinite(left[i])||!std::isfinite(right[i])){fault();break;}
        a=std::max(a,std::abs(left[i]));b=std::max(b,std::abs(right[i]));
    }
    if(engine.snapshot().fault)fault();
    if(activity)activity->peak=std::max(a,b);
    a=std::max(live.peak[0]*.91f,a);b=std::max(live.peak[1]*.91f,b);
    if(failed()){std::fill_n(left,n,0.f);std::fill_n(right,n,0.f);engine.stop();a=b=0.f;}
    live.peak[0]=a; live.peak[1]=b; finish();
}

Runtime::Runtime()=default;
Runtime::~Runtime(){disconnect();}
void Runtime::setDiagnosticsEnabled(bool enable){
    if(!link.running())diagnosticsEnabled=enable;
}
void Runtime::beginHistory(){
    if(!diagnosticsEnabled)return;
    if(!history)history=std::make_unique<DiagnosticHistory>();
    history->device({DiagnosticHistory::now(),link.generation(),0,name,rate,frames,
                     true,false,false,false,silentTest});
}
bool Runtime::mark(){
    return diagnosticsEnabled && history &&
           history->capture(link.refused(),link.failed(),link.overflowed());
}
bool Runtime::hasMark() const {return history && history->marked();}
void Runtime::discardMark(){if(history)history->discard();}
juce::String Runtime::markReport() const {return hasMark() ? history->report() : juce::String{};}
void Runtime::ensureType(){
    if(!type)type.reset(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared));
}
Capabilities Runtime::query(juce::String target){
    Capabilities caps;
    ensureType();
    if(!type)return caps;
    type->scanForDevices();
    caps.endpoints=type->getDeviceNames(false);
    if(caps.endpoints.isEmpty())return caps;
    caps.current=caps.endpoints.indexOf(target);
    if(caps.current<0)caps.current=juce::jlimit(0,caps.endpoints.size()-1,type->getDefaultDeviceIndex(false));
    std::unique_ptr<juce::AudioIODevice> d(type->createDevice(caps.endpoints[caps.current],{}));
    if(!d)return caps;
    for(auto r:d->getAvailableSampleRates())if(r==44100||r==48000)caps.rates.add(r);
    caps.sizes=d->getAvailableBufferSizes();
    return caps;
}
bool Runtime::connect(juce::String requested,int rateHint,int bufferHint){
    disconnect();
    error.clear();
    auto caps=query(requested);
    if(caps.current<0){error="No WASAPI output. Connect a device and choose Audio.";return false;}
    if(requested.isNotEmpty()&&!caps.endpoints.contains(requested)){error="Output unavailable. Choose another device.";return false;}
    name=caps.endpoints[caps.current];
    if(caps.rates.isEmpty()){error="Output needs 44.1 or 48 kHz. Choose another device.";return false;}
    if(!caps.rates.contains(rateHint))rateHint=caps.rates.contains(48000.)?48000:44100;
    endpoint.reset(type->createDevice(name,{}));
    if(!endpoint){error="Cannot open this device.";return false;}
    juce::BigInteger outputs;outputs.setRange(0,2,true);
    if(!caps.sizes.contains(bufferHint))bufferHint=endpoint->getDefaultBufferSize();
    error=endpoint->open({},outputs,rateHint,bufferHint);
    if(error.isNotEmpty()||!endpoint->isOpen()){
        if(error.isEmpty())error="Output failed to open.";
        disconnect();return false;
    }
    rate=juce::roundToInt(endpoint->getCurrentSampleRate());frames=endpoint->getCurrentBufferSizeSamples();
    if((rate!=44100&&rate!=48000)||frames<=0||endpoint->getActiveOutputChannels().countNumberOfSetBits()!=2){
        error="Unsupported output format. Select stereo 44.1 or 48 kHz.";disconnect();return false;
    }
    metrics={};dropped=false;
    // A previous endpoint may have vanished before consuming a queued Bind.
    // Reconstruct the entire immutable registry on the stopped consumer.
    link.offlineEngine().clearBank();
    for(int i=0;i<userCount;++i)if(assets[i]){
        Command bind{Op::Bind,0,0,userBase+i};bind.sample=assets[i]->view();
        if(!link.submit(bind)){error="Could not restore the sample bank.";disconnect();return false;}
    }
    link.begin(rate);
    if(!link.running()){error="Engine preparation failed.";disconnect();return false;}
    beginHistory();
    lastProgress=juce::Time::getMillisecondCounterHiRes();lastCount=counter=0;
    accepting=true;
    endpoint->start(this);
    if(!endpoint->isPlaying()){error="Device did not start.";disconnect();return false;}
    return true;
}
void Runtime::disconnect(bool lost){
    accepting.store(false,std::memory_order_release);
    if(endpoint){
        endpoint->stop();
        endpoint->close();
        endpoint.reset();
        if(inFlight.load(std::memory_order_acquire)){
            waitingForExit=true;
            while(inFlight.load(std::memory_order_acquire))std::this_thread::yield();
            waitingForExit=false;
        }
    }
    const bool running=link.running();
    const auto generation=link.generation();
    link.quiesced();
    if(running && diagnosticsEnabled && history)
        history->device({DiagnosticHistory::now(),generation,link.lost(),name,rate,frames,
                         false,lost,link.overflowed(),link.failed(),silentTest});
    dropped=false;
    if(lost){
        error=link.overflowed()?"Control queue full.":(link.failed()?"Audio safety stop.":"Audio device lost.");
        error+=" Applied edits kept. "+juce::String(static_cast<juce::int64>(link.lost()))+" pending discarded. Retry in Audio.";
    }
}
void Runtime::tick(){
    if(!connected()){link.flush();link.read();return;}
    auto now=juce::Time::getMillisecondCounterHiRes();
    const auto calls=counter.load(std::memory_order_acquire);
    if(calls!=lastCount){lastProgress=now;lastCount=calls;}
    if(link.failed() || dropped.load() || !endpoint->isOpen() || !endpoint->isPlaying() || now-lastProgress>2500){
        disconnect(true);return;
    }
    link.flush();link.read();
}
bool Runtime::replace(const Session& s,Bank bank){
    if(!valid(s))return false;
    const bool resume=connected();const auto device=name;const int oldRate=rate,oldFrames=frames;
    disconnect();
    if(!link.replace(s))return false;
    link.offlineEngine().clearBank();
    assets=std::move(bank);
    for(int i=0;i<userCount;++i)if(assets[i]){
        Command c{Op::Bind,0,0,userBase+i};c.sample=assets[i]->view();
        if(!link.submit(c))error="Missing sample. Relink in Sound.";
    }
    if(resume)connect(device,oldRate,oldFrames);
    return true;
}
void Runtime::audioDeviceAboutToStart(juce::AudioIODevice* device){
    if(juce::roundToInt(device->getCurrentSampleRate())!=rate)dropped=true;
}
void Runtime::audioDeviceStopped(){if(accepting.load())dropped=true;}
void Runtime::audioDeviceError(const juce::String&){dropped=true;}
void Runtime::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int channels,
                                               int n,const juce::AudioIODeviceCallbackContext&){
    protectedCallback(out,channels,n,[]() noexcept {});
}
void Runtime::renderBlock(float* const* out,int channels,int n) noexcept{
    const auto t=DiagnosticHistory::now();
    if(accepting.load(std::memory_order_acquire) && !dropped.load() &&
       channels==2 && out[0]&&out[1] && n>0){
        auto* recorder=diagnosticsEnabled ? history.get() : nullptr;
        link.audio(out[0],out[1],n,nullptr,recorder ? &recorder->activity : nullptr);
        if(link.failed())++metrics.invalid;
        if(silentTest){std::fill_n(out[0],n,0.f);std::fill_n(out[1],n,0.f);}
        ++metrics.calls;
        metrics.frames+=n;
        if(!metrics.smallest||n<metrics.smallest)metrics.smallest=n;
        metrics.largest=std::max(metrics.largest,n);
        if(recorder)recorder->append(t,n,metrics);
        else DiagnosticHistory::measure(metrics,DiagnosticHistory::now()-t,n,rate);
        counter.fetch_add(1,std::memory_order_release);
    }else{
        for(int ch=0;ch<channels;++ch)if(out[ch])std::fill_n(out[ch],n,0.f);
        if(accepting.load())dropped.store(true);
    }
}

static const char* operation(Op code){
    switch(code){
        case Op::Play:return "Play";
        case Op::Stop:return "Stop";
        case Op::Reset:return "Reset";
        case Op::Rec:return "Rec";
        case Op::Slot:return "Slot";
        case Op::Tempo:return "Tempo";
        case Op::Tube:return "Tube";
        case Op::Trim:return "Trim";
        case Op::Mute:return "Mute";
        case Op::Level:return "Level";
        case Op::Roll:return "Roll";
        case Op::AccentEnable:return "AccentEnable";
        case Op::RollType:return "RollType";
        case Op::Strength:return "Strength";
        case Op::Toggle:return "Toggle";
        case Op::Note:return "Note";
        case Op::Gate:return "Gate";
        case Op::Cutoff:return "Cutoff";
        case Op::CutoffRelease:return "CutoffRelease";
        case Op::Resonance:return "Resonance";
        case Op::Drive:return "Drive";
        case Op::Motion:return "Motion";
        case Op::Preview:return "Preview";
        case Op::KickBody:return "KickBody";
        case Op::Length:return "Length";
        case Op::Division:return "Division";
        case Op::Land:return "Land";
        case Op::Pin:return "Pin";
        case Op::Gen:return "Gen";
        case Op::Audition:return "Audition";
        case Op::Keep:return "Keep";
        case Op::Cancel:return "Cancel";
        case Op::Undo:return "Undo";
        case Op::Live:return "Live";
        case Op::Reply:return "Reply";
        case Op::Freeze:return "Freeze";
        case Op::Bind:return "Bind";
        case Op::Source:return "Source";
        case Op::Pitch:return "Pitch";
        case Op::First:return "First";
        case Op::Last:return "Last";
        case Op::Fade:return "Fade";
        case Op::Gain:return "Gain";
        case Op::Insert:return "Insert";
        case Op::Amount:return "Amount";
        case Op::Delay:return "Delay";
        case Op::Room:return "Room";
        case Op::DelaySteps:return "DelaySteps";
        case Op::Size:return "Size";
        case Op::Throw:return "Throw";
        case Op::Listen:return "Listen";
        case Op::Meet:return "Meet";
        case Op::Device:return "Device";
        case Op::DeviceStep:return "Device step";
        case Op::DeviceMask:return "Device mask";
        case Op::Call:return "Call";
        case Op::Weave:return "Weave";
        case Op::MasterEdit:return "Master edit";
        case Op::FlushDelay:return "Clear delay";
        case Op::StreamLength:return "Stream length";
        case Op::VoicePreset:return "Voice preset";
        default:return "Other";
    }
}

juce::String DiagnosticHistory::report() const {
    if(!retained)return {};
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::fixed<<std::setprecision(3);
    auto ms=[&](Ns t){return double(t-markTime)*1.e-6;};
    s<<(EI_ANIMAL?"Animalist ":"Tribalist ")<<juce::JUCEApplicationBase::getInstance()->getApplicationVersion().toStdString()
     <<" / Esoteric Devices   Local playback report\n"
     <<"0 ms = UI Mark gesture (steady clock "<<markTime<<" ns). Audible onset unknown.\n"
     <<"Device underruns unknown. Timing flags alone do not identify a cause. No audio stored.\n\n"
     <<"Output history (ms relative to Mark)\n";
    const auto first=savedDeviceCount>devices.size() ? savedDeviceCount-devices.size() : 0;
    if(first && savedDevices[first % devices.size()].when>markTime-window)
        s<<"Earlier device details unavailable.\n";
    bool deviceChange=false;
    for(auto i=first;i<savedDeviceCount;++i){
        const auto& d=savedDevices[i % devices.size()];
        if(d.when>markTime-window && d.when<=markTime)deviceChange=true;
        if(i+1<savedDeviceCount && savedDevices[(i+1) % devices.size()].when<markTime-window)continue;
        s<<ms(d.when)<<" ms  #"<<d.generation<<(d.opened?" open ":d.lost?" lost ":" closed ")
         <<d.name.toStdString()<<"  "<<d.rate<<" Hz  nominal "<<d.frames<<" frames"
         <<(d.silent?" (silent test)":"");
        if(!d.opened)s<<"  pending discarded="<<d.discarded<<"  queue overflow="<<d.overflow<<"  fault="<<d.fault;
        s<<"\n";
    }
    s<<"At Mark: refused submissions since launch="<<savedRefused
     <<"  queue overflow="<<savedOverflow<<"  fault="<<savedFault<<"\n\n";
    if(saved.empty()){
        s<<"MISSING history: no completed callbacks in the preceding five seconds.\n";
        return juce::String::fromUTF8(s.str().c_str());
    }
    const auto& newest=saved.front();
    const auto& oldest=saved.back();
    const auto omitted=newest.missed-oldest.missed;
    const bool stale=double(markTime-newest.start)>2.e9*newest.frames/newest.rate;
    // Distinguish an interval in this window from the period immediately before it.
    const bool interrupted=std::any_of(saved.begin(),saved.end(),[&](const auto& r){
        return r.start>markTime-window && r.late();
    });
    const bool continuous=covered && !omitted && !stale && !deviceChange && !interrupted &&
                          newest.generation==oldest.generation;
    s<<(continuous ? "5 s window" : "SHORT or incomplete history")
     <<"  first="<<ms(oldest.start)<<" ms  last="<<ms(newest.start)
     <<" ms  callbacks="<<saved.size()<<"  skipped history entries="<<omitted<<"\n";
    if(deviceChange)s<<"Output opened, closed or changed during the window.\n";
    if(interrupted)s<<"Callback interval above 1.5 periods. Cause unknown.\n";
    int lo=newest.frames,hi=lo,over=0,late=0,slow=0,faults=0,rejected=0;
    float peak=0;
    Ns worstWork=0,worstGap=0;
    for(const auto& r:saved){
        lo=std::min(lo,r.frames);hi=std::max(hi,r.frames);
        peak=std::max(peak,r.peak);
        worstWork=std::max(worstWork,r.work);worstGap=std::max(worstGap,r.gap);
        over+=r.spaced();late+=r.late();slow+=r.slow();faults+=r.fault;
    }
    for(const auto& c:savedControls)rejected+=c.rejected;
    s<<"Observed frames="<<lo<<".."<<hi<<"  engine peak (full scale)="<<peak<<"  fault blocks="<<faults<<"\n"
     <<"Start intervals above previous block budget="<<over<<"  late starts (>1.5x)="<<late
     <<"  longest interval="<<double(worstGap)*1.e-6<<" ms\n"
     <<"Slow renders (>current block budget)="<<slow<<"  longest work="<<double(worstWork)*1.e-6<<" ms\n"
     <<"Control records="<<savedControls.size()<<"  rejected in records="<<rejected
     <<"  older control details omitted="<<controlBase-(oldest.commandEnd-oldest.commands)<<"\n\n"
     <<"Timeline of changes and timing flags (ms). Pattern and step at block end.\n"
     <<"Controls show zero-based part, index, value after drag coalescing.\n"
     <<"Start  Output  Frames  Interval/expected  Work/budget  Peak  Pattern/step  Transport  Flags/controls\n";
    // Keep reports short even with pathological input. Keep newest changes first
    // when selecting rows, then print chronologically. Totals cover all blocks.
    std::array<const Row*,256> timeline{};
    unsigned used=0,hidden=0;
    for(size_t i=0;i<saved.size();++i){
        const auto& r=saved[i];
        if(i && i+1<saved.size()){
            const auto& prev=saved[i+1];
            if(!r.commands && !r.late() && !r.slow() && !r.fault &&
               r.step==prev.step && r.slot==prev.slot && r.playing==prev.playing &&
               r.take==prev.take && r.generation==prev.generation && r.frames==prev.frames)continue;
        }
        if(used<timeline.size())timeline[used++]=&r;
        else ++hidden;
    }
    if(hidden)s<<"Earlier selected rows omitted="<<hidden<<"\n";
    while(used){
        const auto& r=*timeline[--used];
        s<<ms(r.start)<<"  #"<<r.generation<<"  "<<r.frames<<"  ";
        if(r.previous)s<<double(r.gap)*1.e-6<<"/"<<1000.*r.previous/r.rate;
        else s<<"fresh";
        s<<"  "<<double(r.work)*1.e-6<<"/"<<1000.*r.frames/r.rate<<"  "<<r.peak
         <<"  "<<(r.slot?'B':'A')<<"/"<<(r.step<0?"-":std::to_string(r.step+1))
         <<(r.playing?" play ":" stopped ")<<r.tempo*.1<<" BPM"
         <<(r.take==Recording?" recording":r.take==Armed?" armed":"")
         <<(r.late()?" LATE":"")<<(r.slow()?" SLOW":"")<<(r.fault?" FAULT":"");
        for(auto j=std::max(controlBase,r.commandEnd-r.commands);j<r.commandEnd;++j){
            const auto& control=savedControls[static_cast<size_t>(j-controlBase)];
            const auto& c=control.command;
            s<<"  "<<operation(c.op)<<"("<<c.part<<","<<c.index<<","<<c.value<<")"
             <<(control.rejected?" rejected":"");
        }
        s<<"\n";
    }
    s<<"0.000  MARK\n";
    return juce::String::fromUTF8(s.str().c_str());
}
}
