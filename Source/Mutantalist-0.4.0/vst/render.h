#pragma once

// Included inside namespace mutant. All storage belongs to one component.
// No memory allocation, device access or UI callbacks occur in process().
constexpr int Restore=200;

struct Automation {
    IParamValueQueue* queue=nullptr;
    int32 cursor=0,total=0,offset=0;
    ParamValue value=0;
    void advance(){
        while(cursor<total){
            if(queue->getPoint(cursor++,offset,value)==kResultOk && std::isfinite(value))return;
        }
        queue=nullptr;
    }
    void start(IParamValueQueue* q){
        queue=q;total=q->getPointCount();advance();
    }
    bool apply(int frame,int id,Patch& p){
        int current=getVal(id,p),next=current;
        while(queue && offset<=frame){next=quantize(id,value);advance();}
        if(current==next)return false;
        setVal(id,p,next);return true;
    }
};
struct Note {
    int32 id;
    int channel,pitch;
    bool same(const Note& other)const{
        return channel==other.channel && pitch==other.pitch && (id<0 || other.id<0 || id==other.id);
    }
};
struct Renderer : Player {
    int rate=SR,releaseLeft=0,held=0;
    Note notes[256]{};
    bool notesEnabled=true,outputEnabled=true,pulseEnabled=false;
    bool playing=false,manual=false,clockValid=false;
    double nextTick=0,beatStep=0;
    uint64_t applied=0;
    Frame prior{},current{};
    int phase=0;
    bool primed=false;
    void flushRate(){phase=0;prior=current={};primed=false;}
    // The sound bank, cut positions, LFO and delay lines all run at 48 kHz.
    // Fractional rates carry phase between host blocks.
    Frame tick(){
        refresh();return ::process(engine);
    }
    Frame converted(){
        if(rate==SR)return tick();
        if(!primed){
            prior=current=tick();primed=true;
        }
        while(phase>=rate){phase-=rate;prior=current;current=tick();}
        float t=float(phase)/float(rate);
        phase+=SR;
        return {prior.l+(current.l-prior.l)*t,prior.r+(current.r-prior.r)*t};
    }
    void stop(){
        silence(engine);flushRate();addressed=-1;
        manual=false;held=0;releaseLeft=0;step=0;clockValid=false;
        if(!engine.armed)settings.run=0;
    }
    void reset(Bridge& bridge){
        stop();playing=false;bridge.frame.store(0);
    }
    void command(const Command& c){
        if(c.action==Restore||c.action==Recall||c.action==Stop||settings.data!=c.settings.data){
            stop();mod={};
        }
        if(c.action==Play||c.settings.specimen!=settings.specimen)addressed=-1;
        settings=c.settings;applied=c.serial;
        update();
        if(c.action==Play||(c.action==Recall&&settings.run&&settings.source==0)){
            manual=true;releaseLeft=0;bang(engine);
        }
        if(c.action==Kick)manualHit(engine);
        if(c.action==15)clockValid=false;
    }
    void note(const Event& e){
        if(e.busIndex!=0)return;
        if(e.type!=Event::kNoteOnEvent && e.type!=Event::kNoteOffEvent)return;
        const bool on=e.type==Event::kNoteOnEvent;
        Note key=on ? Note{e.noteOn.noteId,e.noteOn.channel,e.noteOn.pitch}
                    : Note{e.noteOff.noteId,e.noteOff.channel,e.noteOff.pitch};
        if(key.channel<0 || key.channel>=16 || key.pitch<0 || key.pitch>=128)return;
        int n=0;
        while(n<held && !notes[n].same(key))++n;
        if(on && e.noteOn.velocity>0){
            if(n==held){
                if(held==256)return;
                notes[held++]=key;
            }
            releaseLeft=0;
            // Channel 10 can address individual regions without changing
            // the editor's saved selection or recalling an effects preset.
            addressed=key.channel==9&&key.pitch>=36&&key.pitch<36+settings.cuts.count?key.pitch-36:-1;
            update();
            bang(engine);
        }else if(n<held){
            notes[n]=notes[--held];
            if(!held && !manual && !(engine.armed && engine.timeout>0))releaseLeft=std::max(1,rate/250);
        }
    }
    // In MIDI mode the DAW supplies transport and tempo in place of a
    // hardware MIDI port. At a seek or loop boundary follow its beat grid.
    void transport(ProcessContext* ctx){
        if(!ctx)return;
        bool rolling=(ctx->state & ProcessContext::kPlaying)!=0;
        if(playing && !rolling)stop();
        playing=rolling;
        if(!playing || engine.source!=2 || !engine.armed){clockValid=false;return;}
        double bpm=(ctx->state & ProcessContext::kTempoValid) ? ctx->tempo : 120;
        if(!std::isfinite(bpm) || bpm<=0 || bpm>4000)bpm=120;
        beatStep=24*bpm/(60.0*rate);
        if((ctx->state & ProcessContext::kProjectTimeMusicValid) && std::isfinite(ctx->projectTimeMusic)){
            double ticks=ctx->projectTimeMusic*24.0;
            if(std::abs(ticks)<1.0e12){
                // Include fractional ticks just after the previous block's final sample.
                double first=std::floor(ticks-beatStep+1e-7)+1;
                nextTick=first-ticks;
                int interval=engine.interval;
                engine.pulseCount=int((int64(first)%interval + interval)%interval);
                clockValid=true;
            }
        }
        if(!clockValid){nextTick=0;engine.pulseCount=0;clockValid=true;}
    }
    tresult run(ProcessData& data,Bridge& bridge){
        struct FlushDenormals {
            unsigned prev=_mm_getcsr();
            FlushDenormals(){_mm_setcsr(prev|0x8040u);}
            ~FlushDenormals(){_mm_setcsr(prev);}
        } guard;
        Command c{};
        for(int i=0;i<256 && bridge.take(c);i++)command(c);
        if(bridge.overflow.exchange(false)){settings.run=0;stop();update();}
        Patch before=settings;
        bridge.readKnobs(settings);
        if(before.specimen!=settings.specimen)addressed=-1;
        if(changedPosition(before,settings))update();
        int expected[4];
        for(int i=0;i<4;i++)expected[i]=getVal(i,settings);
        Automation lanes[4];
        if(auto* changes=data.inputParameterChanges){
            int count=changes->getParameterCount();
            for(int i=0;i<count;i++){
                auto* q=changes->getParameterData(i);
                if(q && q->getParameterId()<4)lanes[q->getParameterId()].start(q);
            }
        }
        transport(data.processContext);
        IEventList* events=notesEnabled ? data.inputEvents : nullptr;
        int32 eventIndex=0,count=events ? events->getEventCount() : 0;
        Event event{};
        auto nextEvent=[&]{
            while(eventIndex<count)if(events->getEvent(eventIndex++,event)==kResultOk)return true;
            return false;
        };
        bool pending=nextEvent();
        bool useFloat=data.symbolicSampleSize==kSample32;
        AudioBusBuffers* input=(pulseEnabled && data.numInputs>0 && data.inputs) ? data.inputs : nullptr;
        AudioBusBuffers* output=(data.numOutputs>0 && data.outputs) ? data.outputs : nullptr;
        const float* in32=nullptr;
        const double* in64=nullptr;
        if(input && input->numChannels>0 && !(input->silenceFlags&1)){
            if(useFloat && input->channelBuffers32)in32=input->channelBuffers32[0];
            if(!useFloat && input->channelBuffers64)in64=input->channelBuffers64[0];
        }
        bool audible=false;
        // Hosts can flush parameter changes with a zero-length, busless call.
        for(int frame=0;frame<std::max(1,data.numSamples);++frame){
            int priorRegion=settings.specimen;
            bool changed=false;
            for(int i=0;i<4;i++)if(lanes[i].queue)changed|=lanes[i].apply(frame,i,settings);
            if(priorRegion!=settings.specimen)addressed=-1;
            if(changed)update();
            while(pending && event.sampleOffset<=frame){note(event);pending=nextEvent();}
            if(!data.numSamples)break;
            if(engine.armed && engine.source==2 && playing && clockValid){
                if(nextTick<=1e-7){external(engine);nextTick+=1;}
                nextTick-=beatStep;
            }
            if(engine.armed && engine.source==3){
                double x=in32 ? in32[frame] : in64 ? in64[frame] : 0;
                // Refractory time is in host frames. The watchdog is in engine frames.
                bool edge=x>=settings.threshold*.01&&!engine.high&&engine.guard<=1;
                pulse(engine,x,settings.threshold);
                if(edge)engine.guard=rate/100;
            }
            if(engine.armed && engine.timeout>0)releaseLeft=0;
            auto y=converted();
            if(releaseLeft){
                float fade=float(releaseLeft)/float(std::max(1,rate/250));
                y.l*=fade;y.r*=fade;
                if(--releaseLeft==0)stop();
            }
            if(manual && !engine.v.active){manual=false;if(!engine.armed)settings.run=0;}
            if(!outputEnabled)y={};
            audible|=y.l!=0||y.r!=0;
            if(output && outputEnabled)for(int ch=0;ch<std::min(2,output->numChannels);++ch){
                if(useFloat && output->channelBuffers32 && output->channelBuffers32[ch])
                    output->channelBuffers32[ch][frame]=ch?y.r:y.l;
                if(!useFloat && output->channelBuffers64 && output->channelBuffers64[ch])
                    output->channelBuffers64[ch][frame]=ch?y.r:y.l;
            }
        }
        if(output)output->silenceFlags=audible ? 0 : (output->numChannels==1 ? 1 : 3);
        // Keep host automation visible without overwriting a concurrent editor edit.
        for(int i=0;i<4;i++){
            int n=getVal(i,settings);
            if(n!=expected[i])bridge.knobs[i].compare_exchange_strong(expected[i],n);
        }
        bridge.frame.store(display(),std::memory_order_relaxed);
        bridge.done.store(applied,std::memory_order_release);
        return kResultOk;
    }
};
