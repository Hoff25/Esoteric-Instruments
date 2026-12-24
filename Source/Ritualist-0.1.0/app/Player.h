#pragma once
#include "Kit.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <atomic>

namespace stamp {
using namespace juce;
// Latest-wins triple buffer. Only the UI owns or releases shared pointers.
// The consumer reads its current slot until it explicitly trades that slot back.
struct Deck {
    struct Slot {std::shared_ptr<const Audio> audio;int bars=1,bpm=150;unsigned epoch=0;};
    Slot slots[3];
    int front=0,back=2;
    std::atomic<int> middle{1};
    unsigned serial=0;
    double pos=0;
    Frame last{},before{};
    int fade=0;
    std::atomic<int> clock{-1};
    void offer(std::shared_ptr<const Audio> a={},int bars=1,int bpm=150,bool keep=false){
        if(!keep)++serial;
        slots[back]={std::move(a),bars,bpm,serial};
        back=middle.exchange(back|4,std::memory_order_acq_rel)&3;
    }
    void update()noexcept{
        if(!(middle.load(std::memory_order_acquire)&4))return;
        auto& old=slots[front];
        double bars=old.audio?pos*old.bars/old.audio->size():0;
        auto epoch=old.epoch;
        front=middle.exchange(front,std::memory_order_acq_rel)&3;
        auto& now=slots[front];
        bool carry=now.audio&&epoch==now.epoch;
        pos=carry?std::fmod(bars,now.bars)*now.audio->size()/now.bars:0;
        before=last;fade=carry?72:0;
        if(!now.audio)last={};
    }
    Frame tick(double advance,bool replay)noexcept{
        auto* data=slots[front].audio.get();
        if(!data||pos>=data->size())return {};
        int i=int(pos);
        float fraction=float(pos-i);
        auto a=(*data)[i];
        auto b=i+1<int(data->size())?(*data)[i+1]:replay?data->front():Frame{};
        Frame f{a.l+(b.l-a.l)*fraction,a.r+(b.r-a.r)*fraction};
        pos+=advance;
        if(replay&&pos>=data->size())pos-=data->size();
        if(fade){
            float g=float(fade--)/72;
            f={f.l*(1-g)+before.l*g,f.r*(1-g)+before.r*g};
        }
        last=f;return f;
    }
    void report()noexcept{
        const auto& s=slots[front];
        clock=s.audio&&pos<s.audio->size()?int(pos*width*s.bars*10000/s.audio->size()):-1;
    }
};
class Player final:private AudioIODeviceCallback {
    std::unique_ptr<AudioIODeviceType> type;
    std::unique_ptr<AudioIODevice> device;
    double advance=1;float smoothed=.45f;
    const bool muted;
    void audioDeviceAboutToStart(AudioIODevice* d)override{
        advance=double(rate)/d->getCurrentSampleRate();online=true;
    }
    void audioDeviceStopped()override{online=false;}
    void audioDeviceIOCallbackWithContext(const float*const*,int,float*const* out,int channels,int n,
                                         const AudioIODeviceCallbackContext&)override{
        process(out,channels,n);
    }
public:
    Deck loop,pad;
    std::atomic<bool> online{false};
    std::atomic<float> gain{.45f},peak{0};
    std::atomic<int> blocks{0};
    String name,error;
    explicit Player(bool silent):muted(silent){}
    ~Player()override{close();}
    void close(){
        if(device){device->stop();device->close();device.reset();}
        online=false;loop.offer();pad.offer();loop.clock=-1;pad.clock=-1;
    }
    StringArray devices(){
        if(!type)type.reset(AudioIODeviceType::createAudioIODeviceType_WASAPI(WASAPIDeviceMode::shared));
        if(!type)return {};
        type->scanForDevices();return type->getDeviceNames(false);
    }
    void open(String wanted={}){
        close();name.clear();error.clear();auto names=devices();
        if(wanted.isEmpty()&&names.size())wanted=names[std::max(0,type->getDefaultDeviceIndex(false))];
        if(wanted.isNotEmpty()&&names.contains(wanted))device.reset(type->createDevice(wanted,{}));
        if(!device){error="Choose a stereo output";return;}
        BigInteger stereo;stereo.setRange(0,2,true);
        error=device->open({},stereo,0,0);
        if(error.isNotEmpty()||!device->isOpen()||device->getCurrentSampleRate()<8000||
           device->getActiveOutputChannels()!=stereo){
            close();if(error.isEmpty())error="No stereo output";return;
        }
        name=wanted;smoothed=gain.load();device->start(this);
    }
    void process(float*const* out,int ch,int n)noexcept{
        loop.update();pad.update();float p=0,level=gain.load();
        for(int i=0;i<n;++i){
            auto a=loop.tick(advance,true),b=pad.tick(advance,false);
            smoothed+=(level-smoothed)*.004f;
            float l=std::clamp((a.l+b.l)*smoothed,-.98f,.98f);
            float r=std::clamp((a.r+b.r)*smoothed,-.98f,.98f);
            p=std::max({p,std::abs(l),std::abs(r)});
            if(ch>0&&out[0])out[0][i]=muted?0:l;
            if(ch>1&&out[1])out[1][i]=muted?0:r;
        }
        for(int j=2;j<ch;++j)if(out[j])std::fill_n(out[j],n,0.f);
        if(p>peak.load())peak=p;
        loop.report();pad.report();++blocks;
    }
};
}
