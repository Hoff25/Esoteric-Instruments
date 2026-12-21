#include "../core/engine.h"
#include "../build/data.h"
#include <cstdio>
#include <algorithm>
#include <cmath>
// A single monophonic performance. Every change is explicit. 150 BPM, 10 bars.
int main(){
    FILE* f=nullptr;
    if(fopen_s(&f,"build/demo.raw","wb")!=0)return 1;
    Engine s;Patch p;
    const int scale[]={100,100,75,112,89,67,84,75,100,75,75,67,89,50,100,75};
    for(int bar=0;bar<10;bar++){
        double energy=0;int peak=0;
        for(int step=0;step<16;step++){
            const int tick=bar*16+step;
            int id=0;bool hit=step%4==0;
            p=Patch{};p.level=47;
            if(bar<2){
                id=bar*4+step/4;p.speed=bar==0?100:64;
            }else if(bar<4){
                id=bar==2?2:6;p.speed=40+(step%5)*7;
                p.head=(step*4)%19;p.tail=(step%4==0)?200:84;
                hit=step%4==0||step==3||step==6||step==11||step==14;
            }else if(bar<6){
                id=8+(bar-4)*8+step/2;p.loop=1;p.speed=scale[step];
                p.color=bar==4?0:step*6;
                hit=step%2==0;p.level=35;
            }else if(bar<8){
                id=24+(bar-6)*11+(step/4)*3;p.loop=1;p.speed=scale[step];p.color=35+(step*4);
                hit=step%4==0;p.level=27;
            }else{
                id=bar==8?0:4;p.loop=1;p.head=2+step;
                p.tail=step<8?24-step*3:step-8;
                p.speed=scale[step];p.level=40;
                hit=step%4==0||step==3||step==10||step==11;
            }
            p.bank=id<8?0:id<24?1:2;
            configure(s,p,lengths[id],offsets[id],48000);
            if(hit)bang(s);
            for(int i=0;i<4800;i++){
                double v=sample(s,pcm);
                if(tick==159)v*=double(4799-i)/4799;
                short z=short(v*32767);
                peak=std::max(peak,std::abs(int(z)));energy+=v*v;fwrite(&z,sizeof z,1,f);
            }
        }
        printf("Bar %d RMS %.2f dB peak %d\n",bar+1,10*log10(energy/76800),peak);
    }
    fclose(f);
}
