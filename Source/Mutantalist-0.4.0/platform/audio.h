#pragma once
#include <mmsystem.h>
#include <atomic>
#include "../core/modulation.h"
#include <thread>

// One writer and one reader per queue. On overflow fail silent instead of losing a stop.
template<class Item, unsigned N> struct Mail {
    Item items[N]{};
    std::atomic<unsigned> head{0},tail{0};
    std::atomic<bool> overflow{false};
    void push(Item msg){
        unsigned h=head.load(std::memory_order_relaxed),next=(h+1)%N;
        if(next==tail.load(std::memory_order_acquire)){overflow=true;return;}
        items[h]=msg;head.store(next,std::memory_order_release);
    }
    bool pop(Item& msg){
        unsigned t=tail.load(std::memory_order_relaxed);
        if(t==head.load(std::memory_order_acquire))return false;
        msg=items[t];tail.store((t+1)%N,std::memory_order_release);return true;
    }
};
static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
struct Command{Patch patch;int action;unsigned generation;};
struct MidiEvent{int msg;unsigned generation;};
// The read head, status and four effective positions must come from the same buffer.
static_assert(std::atomic<uint64_t>::is_always_lock_free);
inline uint64_t packPositions(const Patch& p){
    return uint64_t(p.specimen) | (uint64_t(p.speed)<<5) |
           (uint64_t(p.head)<<16) | (uint64_t(p.tail)<<26);
}
inline Patch displayPatch(Patch p,uint64_t word){
    p.specimen=int(word&31);
    p.speed=int((word>>5)&2047);
    p.head=int((word>>16)&1023);
    p.tail=int((word>>26)&1023);
    return p;
}
struct Audio {
    static constexpr int frames=192,rate=48000,blocks=4;
    struct Buffer {WAVEHDR hdr{};short data[frames*2]{};};
    Buffer out[blocks]{},in[blocks]{};
    struct Capture {unsigned generation=0;short data[frames*2]{};};
    Mail<Capture,16> incoming;
    Mail<Command,512> commands;
    Mail<MidiEvent,256> events;
    Engine s{};
    Patch p{}, live{};
    Modulation mod;
    std::atomic<uint64_t> readout{0};
    static unsigned flags(uint64_t frame){return unsigned(frame&0xfffff);}
    unsigned indicators() const{return flags(readout.load(std::memory_order_relaxed));}
    std::atomic<unsigned> finished{0},ack{0};
    Frame release{}; int fade=0;
    bool trackShot=false;
    unsigned generation=0,writeBlock=0,readBlock=0;
    HANDLE ready=nullptr;
    HWAVEOUT output=nullptr;
    HWAVEIN input=nullptr;
    std::thread driver,reader;
    HANDLE captureReady=nullptr;
    std::atomic<bool> closing{false};
    std::atomic<bool> quitting{false},failed{false},inputError{false};
    std::atomic<unsigned> outputBlocks{0},audible{0};

    bool testing=false;

    // Real-time kernel. Host calls, preparation, UI and device lifecycle stay outside.
    void render(short* dst){
        Command c{};
        for(int i=0;i<512 && commands.pop(c);i++){
            if(c.action==18 || s.p.data!=c.patch.data || c.action==120){
                if(s.started || s.drums.kickAge){release=s.last;fade=80;}
                silence(s);trackShot=false;
                mod=Modulation{};
            }
            p=c.patch;
            generation=c.generation;
            mod.assign(p);
            live=mod.enabled ? mod.current(p,rate) : p;
            setLivePatch(s,live);
            if((c.action==120 && p.run && p.source==0) || c.action==17 || (c.action==15 && !p.source && p.run)){
                bang(s);
                trackShot=!s.armed;
            }
            if(c.action==18){silence(s);trackShot=false;}
            if(c.action==33)manualHit(s);
            ack.store(generation,std::memory_order_release);
        }
        MidiEvent m{};
        for(int i=0;i<256 && events.pop(m);i++)if(m.generation==generation)midi(s,m.msg);
        if(commands.overflow.exchange(false)||events.overflow.exchange(false)){
            silence(s);s.armed=false;failed=true;
        }
        Capture rec;
        bool full=incoming.pop(rec) && rec.generation==generation;
        if(incoming.overflow.exchange(false)){silence(s);s.armed=false;inputError=true;}
        constexpr int interval=16; // 3 kHz control rate, no phase reset on edits.
        static_assert(frames%interval==0);
        int peak=0;
        for(int k=0;k<frames;k++){
            if(mod.enabled && k%interval==0 && (s.v.active || s.armed)){
                Patch next=mod.current(p,rate);
                if(changedPosition(live,next)){
                    live=next;
                    setLivePatch(s,live);
                }
                mod.advance(p,interval,rate);
            }
            if(full && s.source==3 && s.armed)pulse(s,rec.data[k*2]/32768.0,p.threshold);
            auto y=process(s);
            if(fade){
                float w=fade--/80.f;
                y.l+=(release.l-y.l)*w;y.r+=(release.r-y.r)*w;
            }
            peak=std::max(peak,int(32767*std::max(std::abs(y.l),std::abs(y.r))));
            dst[k*2]=testing?0:short(y.l*32767);
            dst[k*2+1]=testing?0:short(y.r*32767);
        }
        if(testing&&peak>0)audible++;
        if(trackShot && !s.v.active){
            trackShot=false;
            finished.store(generation,std::memory_order_release);
        }
        unsigned status=(s.v.active?std::min(65534u,unsigned(65534.*s.v.pos/std::max(1,live.length())))+1:0)|(s.pulseFlash?65536:0)|
                        (s.timeout?131072:0)|(s.drums.kickFlash?262144:0);
        readout.store((packPositions(s.v.active?live:p)<<20)|status,std::memory_order_relaxed);
    }
    static WAVEFORMATEX format(){return {WAVE_FORMAT_PCM,2,rate,rate*4,4,16,0};}
    static void init(Buffer& b){b.hdr={};b.hdr.lpData=(LPSTR)b.data;b.hdr.dwBufferLength=sizeof b.data;}
    void closeCapture(){
        closing=true;
        if(captureReady)SetEvent(captureReady);
        if(reader.joinable())reader.join();
        if(input){
            waveInReset(input);
            for(auto& b:in)if(b.hdr.dwFlags&WHDR_PREPARED)waveInUnprepareHeader(input,&b.hdr,sizeof(WAVEHDR));
            waveInClose(input);input=nullptr;
        }
        if(captureReady){CloseHandle(captureReady);captureReady=nullptr;}
    }
    // Called on the control thread. Opening a capture device may take many output periods.
    bool capture(int id,unsigned token){
        closeCapture();
        auto f=format();
        captureReady=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!captureReady||waveInOpen(&input,id,&f,(DWORD_PTR)captureReady,0,CALLBACK_EVENT)!=MMSYSERR_NOERROR)return false;
        for(auto& b:in){
            init(b);
            if(waveInPrepareHeader(input,&b.hdr,sizeof(WAVEHDR))||waveInAddBuffer(input,&b.hdr,sizeof(WAVEHDR)))return false;
        }
        if(waveInStart(input)!=MMSYSERR_NOERROR)return false;
        readBlock=0;closing=false;
        reader=std::thread([this,token]{
            Capture rec;rec.generation=token;
            while(!closing){
                WaitForSingleObject(captureReady,50);
                for(int k=0;k<blocks && !closing;k++){
                    auto& b=in[readBlock];
                    if(!(b.hdr.dwFlags&WHDR_DONE))break;
                    if(b.hdr.dwBytesRecorded==sizeof b.data){
                        std::copy_n(b.data,frames*2,rec.data);
                        incoming.push(rec);
                    }
                    if(waveInAddBuffer(input,&b.hdr,sizeof(WAVEHDR))){inputError=true;return;}
                    readBlock=(readBlock+1)%blocks;
                }
            }
        });
        return true;
    }
    void pump(){
        while(!quitting){
            WaitForSingleObject(ready,30);

            for(int i=0;i<blocks;i++){
                auto& b=out[writeBlock];
                if(!(b.hdr.dwFlags&WHDR_DONE))break;
                render(b.data);
                if(waveOutWrite(output,&b.hdr,sizeof(WAVEHDR))){failed=true;return;}
                outputBlocks++;writeBlock=(writeBlock+1)%blocks;
            }
        }
    }
    bool start(){
        ready=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        WAVEFORMATEX f=format();
        if(!ready||waveOutOpen(&output,WAVE_MAPPER,&f,(DWORD_PTR)ready,0,CALLBACK_EVENT))return false;
        for(auto& b:out){
            init(b);
            if(waveOutPrepareHeader(output,&b.hdr,sizeof(WAVEHDR))||waveOutWrite(output,&b.hdr,sizeof(WAVEHDR)))return false;
        }
        driver=std::thread([this]{pump();});return true;
    }
    void stop(){
        quitting=true;
        if(ready)SetEvent(ready);
        if(driver.joinable())driver.join();
        closeCapture();
        if(output){
            waveOutReset(output);
            for(auto& b:out)if(b.hdr.dwFlags&WHDR_PREPARED)waveOutUnprepareHeader(output,&b.hdr,sizeof(WAVEHDR));
            waveOutClose(output);output=nullptr;
        }
        if(ready){CloseHandle(ready);ready=nullptr;}
    }
};
