#pragma once
#include "../core/modulation.h"
#define MT_PORT
#include "../platform/panel.h"

// The main thread owns the UI and editable clips. A patch is a read-only
// view of one of these buffers. All pointer events use design coordinates.
enum Action { Paint=-2, Update=-1, Play=17, Stop=18, Kick=33,
              Recall=120, Open=-3, Save=-4, Help=-5, Full=-6 };

struct Device : Surface {
    Patch panel, saved;
    Slices original;
    int down=-1, focus=-1, startX=0, startY=0, initial=0;
    bool local=false;
    explicit Device(const Clip& library):Surface(library),panel(example(library,0)){}
    void up(){ down=focus=marker=-1; }
    void invalidate(){ fullScope.data=smallScope.data=nullptr; local=false; up(); }
    int install(Clip next,Text name) {
        auto slot=std::make_shared<Clip>(std::move(next));
        auto q=slot->cues.count>1?slot->cues:autoSlice(*slot);
        custom=std::move(slot);fileTitle=std::move(name);invalidate();
        panel=Patch{};panel.data=custom->pcm.data();panel.cuts=original=q;
        panel.subOn=panel.loop=0;panel.menu=1;saved=panel;
        return Recall;
    }
    int recall(int i) {
        if(i<0||i>=sceneCount)return Paint;
        if(!isBank(panel))saved=panel;
        int menu=panel.menu;
        panel=example(bank,i);panel.menu=menu;panel.run=1;local=false;
        return Recall;
    }
    int part(int i) {
        if(i<0 || i>=panel.cuts.count)return Paint;
        if(isBank(panel))return recall(i);
        panel.specimen=i;panel.head=0;panel.tail=1000;
        return press(Play);
    }
    int reset(Slices q,int id=0) {
        panel.cuts=q;panel.specimen=std::clamp(id,0,q.count-1);
        panel.head=0;panel.tail=1000;panel.run=0;local=false;
        return Recall;
    }
    int remove(int k) {
        if(isBank(panel)||k<=0||k>=panel.cuts.count)return Paint;
        Slices q=panel.cuts;q.erase(k);return reset(q,k-1);
    }
    int grid(int id){
        if(id==228)return Save;
        if(isBank(panel)){
            if(id==226)return Paint;
            auto p=panel.data+panel.cuts.at[panel.specimen];
            Clip clip;clip.pcm.assign(p,p+panel.length());clip.cues.grid(1,clip.size());
            install(std::move(clip),scenes[panel.specimen].name);
            if(id==220||id==227)return Recall;
        }
        if(id==226)return remove(std::max(1,panel.specimen));
        Slices q=original;
        if(id==220)q=autoSlice(*custom);
        if(id>=221&&id<=225)q.grid(id==221?1:2<<(id-221),custom->size());
        return reset(q);
    }
    int press(int id){
        if(id==120)return Open;
        if(id==35)return Help;
        if(id>=180&&id<180+sceneCount)return recall(id-180);
        if(id>=240&&id<272)return part(id-240);
        if(id>=220&&id<=228)return grid(id);
        if(id==229&&custom){
            if(isBank(panel))panel=saved;
            panel.menu=1;panel.run=0;local=false;return Recall;
        }
        if(id==15&&local)id=Stop;
        int source=panel.source;
        choose(id,panel);
        if(id==19||(id>=130&&id<=136))return Paint;
        if(id==Stop||source!=panel.source||(id==15&&!panel.run)){
            local=false;panel.run=0;return Stop;
        }
        if(id==Play)local=panel.source>=2&&!panel.run;
        if(id==15&&panel.run&&!panel.source)return Play;
        return id==Play||id==Kick?id:Update;
    }
    int frameAt(int x){
        int n=panel.cuts.at[panel.cuts.count];
        return std::clamp(int((x-80)*double(n)/880),0,n-1);
    }
    int nearCut(int x){
        auto& q=panel.cuts;
        int found=-1;double distance=6.01;
        for(int i=1;i<q.count;i++){
            double d=std::abs(80+880.*q.at[i]/q.at[q.count]-x);
            if(d<distance){found=i;distance=d;}
        }
        return found;
    }
    int begin(int x,int y,bool twice,bool right){
        up();int id=hit(x,y,panel);
        if(right)return id==211?remove(nearCut(x)):Paint;
        if(id<0)return Paint;
        down=id;startX=x;startY=y;
        if(id==211){
            int pos=frameAt(x);
            if(!isBank(panel)){
                marker=nearCut(x);
                if(marker>0){initial=panel.cuts.at[marker];return Paint;}
                if(twice){
                    down=-1;
                    Slices q=panel.cuts;
                    if(q.count==MAXCUT)return Full;
                    int i=q.add(snap(*custom,pos,48));
                    return i>0?reset(q,i):Paint;
                }
            }
            down=-1;return part(panel.cuts.find(pos));
        }
        if(id==210){
            int n=panel.length(),a=beginCell(n,panel.head),b=endCell(n,a,panel.tail);
            int k=int((x-440)*double(n)/520);
            focus=std::abs(k-a)<std::abs(k-b)?2:3;
            initial=getVal(focus,panel);return Paint;
        }
        if(!knob(id))return press(id);
        if(twice){
            int v=id==4&&panel.lockOn?4:id==14&&panel.source==3?0:getVal(id,Patch{});
            setVal(id,panel,v);down=-1;return Update;
        }
        focus=id;
        if(isSlider(id))setVal(id,panel,sliderAt(id,x,panel));
        else setVal(id,panel,getVal(id,panel)+clickDelta(id,x,panel));
        initial=getVal(id,panel);return Update;
    }
    int drag(int x,int y,bool fine){
        if(down==211&&marker>0&&!isBank(panel)){
            int k=fine?initial+x-startX:snap(*custom,frameAt(x),60);
            panel.cuts.move(marker,k);return Update;
        }
        if(down==210&&(focus==2||focus==3)){
            int n=panel.length(),a=beginCell(n,panel.head);
            double distance=(x-startX)*(fine?.1:1.)*1000./520;
            if(focus==3)distance*=double(n)/std::max(1,n-a-10);
            setVal(focus,panel,initial+int(std::round(distance)));return Update;
        }
        if(knob(down)){
            int v=isSlider(down)?sliderAt(down,x,panel):dragVal(down,initial,startY-y+(x-startX)*.35,fine,panel);
            setVal(down,panel,v);return Update;
        }
        return Paint;
    }
    int wheel(int x,int y,int step,bool fine){
        int id=hit(x,y,panel);
        if(id==211&&!isBank(panel)){
            int j=nearCut(x);
            if(j>0){panel.cuts.move(j,panel.cuts.at[j]+step*(fine?1:48));return Update;}
        }
        if(!knob(id))return Paint;
        if(!fine&&(id==1||id==2||id==3||rateId(id)))step*=10;
        setVal(id,panel,getVal(id,panel)+step);return Update;
    }
    const Frame* cut(int& frames){
        int n=panel.length(),a=beginCell(n,panel.head);
        frames=endCell(n,a,panel.tail)-a;
        return panel.data+panel.cuts.at[panel.specimen]+a;
    }
    void finished(uint64_t info){
        if(!(info&0xffffff)&&(!panel.source||local)){panel.run=0;local=false;}
    }
    void draw(uint64_t info,const char* clock){
        Patch shown=panel;if(local)shown.run=1;
        Patch live=shown;
        int pos=int(info&0xffffff)-1;
        if(pos>=0){
            live.specimen=std::min(shown.cuts.count-1,int((info>>28)&31));
            live.speed=int((info>>33)&2047);live.head=int((info>>44)&1023);
            live.tail=int((info>>54)&1023);
        }
        Text status=panel.run&&panel.source>=2?
            join(info&(1<<25)?"SYNC / ":"WAIT / ",panel.source==2?clock:"PULSE"):
            pos>=0?"PLAYING":panel.source==0?"FREE":"READY";
        face(shown,pos,int(info>>24)&1,focus,down,status,int(info>>26)&1,live);
    }
};
