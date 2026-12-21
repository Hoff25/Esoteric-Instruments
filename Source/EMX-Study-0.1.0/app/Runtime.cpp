// SPDX-License-Identifier: AGPL-3.0-only
#include "Runtime.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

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
    if(online && (c.op==Op::Level||c.op==Op::Cutoff||c.op==Op::Drive||c.op==Op::Resonance||
                  c.op==Op::Tube||c.op==Op::Trim||c.op==Op::Strength)){
        if(held && (held->op!=c.op || held->part!=c.part)) flush();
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
    if(epoch!=generationId) return false;
    if(!online){
        if(c.op==Op::Play||c.op==Op::Preview||c.op==Op::Rec) return false;
        const bool ok=engine.apply(c);
        live.state=engine.snapshot();displayed=live;
        return ok;
    }
    if(c.op==Op::Stop){panic.store(true,std::memory_order_release);return true;}
    if(failed()||panic.load(std::memory_order_acquire)) return false;
    const auto w=pushed.load(std::memory_order_relaxed);
    if(w-popped.load(std::memory_order_acquire)>=queue.size()){
        overflow.store(true,std::memory_order_release); fault();return false;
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
void Bridge::audio(float* left,float* right,int n,float* dry) noexcept{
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
        publish();return;
    }
    for(unsigned count=0;r!=end && count<64;++count,++r){
        const auto m=queue[r%queue.size()];
        if(m.epoch!=generationId)continue;
        if(!engine.apply(m.control))++live.rejected;
        live.applied=m.serial;
    }
    popped.store(r,std::memory_order_release);
    if(stop){
        engine.stop();
        if(r==end)panic.store(false,std::memory_order_release);
    }
    engine.process(left,right,n,dry);
    float a=live.peak[0]*.91f,b=live.peak[1]*.91f;
    for(int i=0;i<n;++i){
        if(!std::isfinite(left[i])||!std::isfinite(right[i])){fault();break;}
        a=std::max(a,std::abs(left[i]));b=std::max(b,std::abs(right[i]));
    }
    if(engine.snapshot().fault)fault();
    if(failed()){std::fill_n(left,n,0.f);std::fill_n(right,n,0.f);engine.stop();a=b=0.f;}
    live.peak[0]=a; live.peak[1]=b; publish();
}

Runtime::~Runtime(){disconnect();}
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
    link.begin(rate);
    if(!link.running()){error="Engine preparation failed.";disconnect();return false;}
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
    link.quiesced();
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
bool Runtime::replace(const Session& s){
    if(!valid(s))return false;
    const bool resume=connected();const auto device=name;const int oldRate=rate,oldFrames=frames;
    disconnect();
    if(!link.replace(s))return false;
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
    using clock=std::chrono::steady_clock;
    const auto t=clock::now();
    if(accepting.load(std::memory_order_acquire) && !dropped.load() &&
       channels==2 && out[0]&&out[1] && n>0){
        link.audio(out[0],out[1],n);
        if(link.failed())++metrics.invalid;
        if(silentTest){std::fill_n(out[0],n,0.f);std::fill_n(out[1],n,0.f);}
        ++metrics.calls;
        metrics.frames+=n;
        if(!metrics.smallest||n<metrics.smallest)metrics.smallest=n;
        metrics.largest=std::max(metrics.largest,n);
        const auto seconds=std::chrono::duration<double>(clock::now()-t).count();
        const double load=seconds*rate/n;
        metrics.worstMs=std::max(metrics.worstMs,seconds*1e3);
        metrics.maxLoad=std::max(metrics.maxLoad,load);
        if(load>1.)++metrics.late;
        counter.fetch_add(1,std::memory_order_release);
    }else{
        for(int ch=0;ch<channels;++ch)if(out[ch])std::fill_n(out[ch],n,0.f);
        if(accepting.load())dropped.store(true);
    }
}
}
