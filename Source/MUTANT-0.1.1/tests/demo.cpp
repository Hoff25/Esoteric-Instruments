#include "../core/engine.h"
#include "../build/data.h"
#include <cstdio>
#include <cassert>
#include <cmath>
#include <algorithm>

// Four passes through the same programmed phrase. 150 BPM, 48 kHz mono.
// Each note, gate and knob movement is explicit and lives only in this render.
static constexpr int frames=4800;
static void play(FILE* out, Engine& s, Patch& p, int id, int speed, int level, int gate){
    p.speed=speed;
    p.level=level;
    configure(s,p,lengths[id],offsets[id],48000);
    if(level)bang(s);
    for(int k=0;k<frames;k++){
        if(k==gate){
            p.level=0;
            configure(s,p,lengths[id],offsets[id],48000);
        }
        double x=sample(s,pcm);
        assert(std::isfinite(x) && std::abs(x)<.92);
        short v=short(x*32767);
        fwrite(&v,sizeof v,1,out);
    }
}
int main(){
    FILE* f=nullptr;
    assert(fopen_s(&f,"build/demo.raw","wb")==0);
    // 0 is a rest. -1 extends the last gate without retriggering.
    const int notes[2][16]={
        {951,-1,0,951,0,1131,951,0,1425,0,951,-1,0,847,951,0},
        {951,0,951,1131,-1,0,1270,0,951,-1,0,713,0,847,1131,0}
    };
    for(int pass=0;pass<4;pass++){
        Engine s;Patch p;
        p.subOn=pass!=0;p.subLevel=63;p.effect=pass<2?0:pass-1;p.mix=62;p.sweep=32;
        p.lockOn=1;
        for(int bar=0;bar<4;bar++)for(int k=0;k<16;k++){
            const int* row=notes[bar%2];
            int id=bar<2?24:25;
            p.ratio=bar<2?4:6;
            int next=k<15?row[k+1]:0;
            if(row[k]<0){
                for(int j=0;j<frames;j++){
                    if(j==3250){p.level=0;configure(s,p,lengths[id],offsets[id],48000);}
                    double x=sample(s,pcm);
                    assert(std::isfinite(x)&&std::abs(x)<.92);
                    short v=short(x*32767);fwrite(&v,sizeof v,1,f);
                }
            }else{
                int gate=next<0?frames:(k%4==0?4060:(k%2==0?3070:2040));
                play(f,s,p,id,row[k]?row[k]:p.speed,row[k]?(k%4==0?42:32):0,gate);
            }
        }
    }
    fclose(f);
    assert(fopen_s(&f,"build/tour.raw","wb")==0);
    for(int id=23;id<32;id++){
        Engine s;Patch p;
        for(int k=0;k<16;k++){
            p.lockOn=k<8;p.ratio=4;p.color=61;
            int speed=k%4==3?750:1000;
            play(f,s,p,id,speed,k%4==2?0:34,k%4==0?4110:2800);
        }
    }
    fclose(f);
    puts("PASS native render, four identical 4-bar phrases (dry, sub, sub and flanger, sub and phaser), nine original waves, no output clamp");
}
