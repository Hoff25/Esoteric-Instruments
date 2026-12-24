#pragma once
#include "../core/modulation.h"
// One atomic readout per block. 24 bits hold the position of a 180 second WAV.
inline uint64_t readout(const Engine& e,const Patch& p){
    return uint64_t(e.v.active?int(e.v.pos)+1:0) | (e.pulseFlash?1u<<24:0) |
        (e.timeout?1u<<25:0) | (e.drums.kickFlash?1u<<26:0) |
        (uint64_t(p.specimen)<<28) | (uint64_t(p.speed)<<33) |
        (uint64_t(p.head)<<44) | (uint64_t(p.tail)<<54);
}
struct Player {
    Engine engine;
    Modulation mod;
    Patch settings,live;
    int step=0,addressed=-1;
    Patch target()const{
        Patch base=settings;
        if(addressed>=0&&addressed<base.cuts.count)base.specimen=addressed;
        return mod.enabled?mod.current(base,SR):base;
    }
    void update(){
        mod.assign(settings);
        live=target();
        setLivePatch(engine,live);
    }
    void refresh(){
        if(!step&&mod.enabled&&(engine.v.active||engine.armed)){
            Patch next=target();
            if(changedPosition(next,live)){live=next;setLivePatch(engine,live);}
            mod.advance(settings,16,SR);
        }
        step=(step+1)&15;
    }
    uint64_t display()const{return readout(engine,engine.v.active?live:settings);}
};
