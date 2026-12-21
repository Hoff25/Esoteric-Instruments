// SPDX-License-Identifier: AGPL-3.0-only
#include "Engine.h"
#include <iostream>
#include <chrono>
#include <string>
#include <cmath>
#include <fstream>
#include <algorithm>
#include <stdexcept>
#include <vector>
#include <cstring>
#include <array>
using namespace callsign;
static int checks=0;
void verify(bool ok,const char* why){if(!ok)throw std::runtime_error(why);++checks;}
void checkScore(){
    for(int style=0;style<Count;++style)for(int seed=1;seed<=400;++seed){
        auto a=compose(style,seed);auto b=compose(style,seed);
        for(int t=0;t<Turns;++t){
            auto& p=a.line[t];
            verify(p.count>=4&&p.count<=MaxCells&&p.count==b.line[t].count,"cell count");
            verify(p.voice==(style==Newsreel||(style>=Mirror&&t%2)),"talker");
            for(int j=0;j<p.count;++j){
                auto& g=p.note[j];
                verify(g.begin>0&&g.begin+g.len<1.f&&g.len>0&&g.vowel>=0&&g.vowel<6,"bar bounds");
                if(j)verify(g.begin>=p.note[j-1].begin+p.note[j-1].len-.0001f,"overlap");
                verify(b.line[t].note[j].pitch==g.pitch&&b.line[t].note[j].begin==g.begin,"stable take");
                for(int h:{0,100}){auto key=notePitch(g,p.voice,style,t,h*.01f,1.f);verify(key>=25&&key<=85,"pitch bound");}
            }
            if(style==Mirror&&t%2){
                auto& prev=a.line[t-1];
                verify(p.question&&!prev.question&&p.count==prev.count&&p.note[p.count-1].bend>0&&prev.note[prev.count-1].bend<0,"statement question");
                int k=0;
                for(int w:{1,0})for(int j=0;j<prev.count;++j)if(prev.note[j].word==w){
                    auto& g=p.note[k++];verify(g.word==w&&g.vowel==prev.note[j].vowel,"swapped word identity");
                }
            }
            if(style==Debate&&t){
                for(int h:{0,50,100})verify(intensity(style,t,h*.01f)>intensity(style,t-1,h*.01f),"rising heat");
                auto& prev=a.line[t-1];
                for(int j=0;j<3;++j)verify(p.note[j].vowel==prev.note[prev.count-3+j].vowel,"reference to last phrase");
            }
        }
    }
    std::cout<<"2000 scores checked across five modes\n";
}
void sound(int style,int rate,int tempo,int heat,int expression,int color,int vol,int turns,const std::string& path){
    Engine e;e.prepare(rate);e.setScore(compose(style,23));
    e.control(true,tempo,heat,expression,color,vol);
    std::ofstream out;
    if(path.size()){out.open(path,std::ios::binary);verify(out.good(),"open render file");}
    double power=0,peak=0,jump=0;float prev=0;
    float l[512],r[512],st[1024];
    int frames=int(std::round(turns*240.*rate/tempo));
    for(int i=0;i<frames;){
        int n=std::min(frames-i,i%2?512:267);e.render(l,r,n);
        for(int j=0;j<n;++j){
            st[j*2]=l[j];st[j*2+1]=r[j];
            power+=double(l[j])*l[j]+double(r[j])*r[j];
            peak=std::max({peak,std::abs(double(l[j])),std::abs(double(r[j]))});
            jump=std::max(jump,std::abs(double(l[j])-prev));prev=l[j];
        }
        if(out.is_open())out.write(reinterpret_cast<char*>(st),sizeof(float)*2*n);
        i+=n;
        verify(e.turn()>=0&&e.turn()<8&&e.progress()>=0.f&&e.progress()<=1.f,"clock");
    }
    double rms=std::sqrt(power/(2*frames));
    verify(peak<.85&&rms>.003&&std::isfinite(rms),"level or invalid float");
    if(path.size()){verify(out.good(),"write render");std::cout<<path<<" peak "<<peak<<" RMS "<<rms<<" greatest delta "<<jump<<"\n";}
    e.control(false,tempo,heat,expression,color,vol);for(int i=0;i<8;i++)e.render(l,r,512);
    for(int j=0;j<512;++j)verify(l[j]==0&&r[j]==0,"stop silence");
}
int main(int argc,char** argv){
    try{
        std::cout<<"Score size "<<sizeof(Score)<<"\n";
        verify(sizeof(Score)<=12288,"bounded score payload");
        if(argc==3&&std::string(argv[1])=="--render"){
            const int heat[]{32,43,35,27,85},inf[]{75,68,85,75,82},rf[]{80,71,22,32,28};
            for(int m=0;m<5;++m)sound(m,48000,120,heat[m],inf[m],rf[m],55,8,std::string(argv[2])+"/"+std::to_string(m)+".raw");
            sound(0,48000,120,32,75,0,55,8,std::string(argv[2])+"/clean.raw");
        }else{
            checkScore();
            for(int m=0;m<5;++m)for(int sr:{32000,44100,48000,96000})for(int h:{0,100})
                sound(m,sr,h?180:72,h,h,100-h,100,2,"");
            for(int m=0;m<5;++m)sound(m,44100,123,100,90,16,85,9,"");
            Engine e;float l[400],r[400];e.prepare(48000);
            for(unsigned k=1;k<=2500;++k){
                if(k%7==1)e.setScore(compose(k%5,k));
                e.control(k%19!=0,73+k%108,k%101,k%101,k%101,k%101);
                e.render(l,r,400);
                for(auto x:l)verify(std::isfinite(x)&&std::abs(x)<.90f,"bound during transport and score changes");
            }
        }
        std::cout<<"PASS "<<checks<<" assertions\n";
    }catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
}
