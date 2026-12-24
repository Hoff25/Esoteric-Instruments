#include <string>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <vector>
#include <memory>

#define API(name) extern "C" __attribute__((export_name(#name)))
#define IMPORT(name) extern "C" __attribute__((import_module("canvas"),import_name(#name)))
using Text=std::string;
static Text join(const Text& a,const Text& b){return a+b;}
static Text number(int i){return std::to_string(i);}
static Text two(int i){return (i<10?"0":"")+number(i);}
static Text decimal(int n,int d){return number(n/d)+"."+(d==10?number(n%10):number(n%1000/100)+two(n%100));}
static double sinNum(double n){return std::sin(n);}
static double cosNum(double n){return std::cos(n);}
static int absNum(int n){return std::abs(n);}
IMPORT(stroke) void stroke(double,double,double,double,double,const char*);
IMPORT(dot) void dot(double,double,double,const char*,const char*);
IMPORT(rect) void rect(int,int,int,int,int,const char*,const char*);
IMPORT(text) void text(int,int,const char*,int,int,const char*,int);
static void line(double x,double y,double x2,double y2,double w,const Text& c){stroke(x,y,x2,y2,w,c.c_str());}
static void disk(double x,double y,double r,const Text& a,const Text& b){dot(x,y,r,a.c_str(),b.c_str());}
static void box(int x,int y,int w,int h,int r,const Text& a,const Text& b){rect(x,y,w,h,r,a.c_str(),b.c_str());}
static void label(int x,int y,const Text& s,int z,int f,const Text& c,int a){text(x,y,s.c_str(),z,f,c.c_str(),a);}
#include "../ports/device.h"

static Clip bank;
static std::unique_ptr<Device> ui;
static std::vector<uint8_t> bytes;
static char title[128]{};
static int length=0;
API(reserve) uint8_t* reserve(int n){bytes.resize(n);return bytes.data();}
API(filename) char* filename(){return title;}
API(load) int load(int isBank){
    Clip clip=loadWave(bytes.data(),bytes.size());
    std::vector<uint8_t>().swap(bytes);
    if(clip.size()<10)return 0;
    if(isBank){
        if(clip.cues.count!=sceneCount||clip.size()!=96*SR)return 0;
        bank=std::move(clip);ui=std::make_unique<Device>(bank);
    }else ui->install(std::move(clip),title);
    return 1;
}
API(show) void show(uint32_t a,uint32_t b,int current){
    uint64_t word=current?(uint64_t(b)<<32)|a:0;
    if(current)ui->finished(word);
    ui->draw(word,"MIDI");
}
API(hitTest) int hitTest(int x,int y){return ui->hit(x,y,ui->panel);}
API(cursor) int cursor(int x,int y){
    int i=hitTest(x,y);
    if(i==210||(i==211&&!ui->isBank(ui->panel)&&ui->nearCut(x)>0))return 2;
    return ui->knob(i)?(ui->isSlider(i)?2:3):i>=0?1:0;
}
API(press) int press(int id){return ui->press(id);}
API(click) int click(int x,int y,int dbl,int right){return ui->begin(x,y,dbl,right);}
API(drag) int drag(int x,int y,int fine){return ui->drag(x,y,fine);}
API(wheel) int wheel(int x,int y,int d,int fine){return ui->wheel(x,y,d,fine);}
API(lift) void lift(){ui->up();}
API(patch) const Patch* patch(){return &ui->panel;}
API(patchLen) int patchLen(){return sizeof(Patch);}
API(value) int value(int id){
    auto& p=ui->panel;
    switch(id){
    case -1:return p.source;case -2:return p.run;case -3:return p.menu;
    case -4:return p.cuts.count;case -5:return !ui->isBank(p);case -6:return p.loop;
    case -7:return ui->custom?ui->custom->size():0;
    case -8:return p.subOn;case -9:return p.effect;case -10:return p.lfo[0].wave;
    default:return id>=300&&id<=332?p.cuts.at[id-300]:ui->getVal(id,p);
    }
}
API(custom) const Frame* custom(){return ui->custom?ui->custom->pcm.data():nullptr;}
API(trim) const Frame* trim(){return ui->cut(length);}
API(frames) int frames(){return length;}
