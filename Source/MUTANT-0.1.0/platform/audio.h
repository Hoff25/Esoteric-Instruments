#pragma once
#include <mmsystem.h>
#include <atomic>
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
struct Audio {
    static constexpr int frames=192,rate=48000,blocks=4;
    struct Buffer {WAVEHDR hdr{};short data[frames*2]{};};
    Buffer out[blocks]{},in[blocks]{};
    struct Capture {unsigned generation=0;short data[frames*2]{};};
    Mail<Capture,16> incoming;
    Mail<Command,512> commands;
    Mail<MidiEvent,256> events;
    Engine s{};
    Patch p{};
    unsigned generation=0,writeBlock=0,readBlock=0;
    HANDLE ready=nullptr;
    HWAVEOUT output=nullptr;
    HWAVEIN input=nullptr;
    std::thread driver,reader;
    HANDLE captureReady=nullptr;
    std::atomic<bool> closing{false};
    std::atomic<bool> quitting{false},failed{false},inputError{false};
    std::atomic<unsigned> display{0},outputBlocks{0},audible{0};

    bool testing=false;

    // Real-time kernel. Host calls, preparation, UI and device lifecycle stay outside.
    void render(short* dst){
        Command c{};
        for(int i=0;i<512 && commands.pop(c);i++){
            p=c.patch;
            generation=c.generation;
            int id=slot(p);
            configure(s,p,lengths[id],offsets[id],rate);
            if(c.action==17)bang(s);
            if(c.action==18)silence(s);
        }
        MidiEvent m{};
        for(int i=0;i<256 && events.pop(m);i++)if(m.generation==generation)midi(s,m.msg);
        if(commands.overflow.exchange(false)||events.overflow.exchange(false)){
            silence(s);s.armed=false;failed=true;
        }
        Capture rec;
        bool full=incoming.pop(rec) && rec.generation==generation;
        if(incoming.overflow.exchange(false)){silence(s);s.armed=false;inputError=true;}
        int peak=0;
        for(int k=0;k<frames;k++){
            if(full && s.source==3 && s.armed)pulse(s,rec.data[k*2]/32768.0,p.threshold);
            double y=sample(s,pcm);
            short v=short(y*32767);
            if(v>peak)peak=v;
            dst[k*2]=dst[k*2+1]=testing?0:v;
        }
        if(testing&&peak>0)audible++;
        display.store((s.v.active?(s.v.pos>>14)+1:0)|(s.pulseFlash?65536:0)|(s.timeout?131072:0),std::memory_order_relaxed);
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

