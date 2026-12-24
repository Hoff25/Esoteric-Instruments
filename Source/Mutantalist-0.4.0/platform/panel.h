#pragma once
#include "../core/examples.h"
#include "../core/slicer.h"
#ifdef MT_PORT
struct Surface {
    const Clip& bank;
    std::shared_ptr<Clip> custom;
    Text fileTitle;
    int marker=-1;
    explicit Surface(const Clip& source):bank(source){}
#else
static Clip bank;
static std::unique_ptr<Clip> custom;
static Text fileTitle;
static int marker=-1;
#endif
inline bool isBank(const Patch& p){return p.data==bank.pcm.data();}
inline int study(const Patch& p){return isBank(p)?std::min(p.specimen,sceneCount-1):-1;}
inline Text sliceName(const Patch& p){
    if(isBank(p))return two(p.specimen+1)+"  "+scenes[study(p)].name;
    return two(p.specimen+1)+"  "+fileTitle;
}
static constexpr auto INK="#20231f",PAPER="#edece2",LIT="#c1fb9c",MUTED="#a7bba8",RUST="#fa5621",COLD="#17271e";
inline double speedPosition(int n) {
    return n<=200 ? n*2.0 : (n<=1000 ? 400+(n-200)*0.5 : 800+(n-1000)*0.4);
}
inline int speedAt(double x) {
    return truncInt(0.5+(x<=400 ? x*0.5 : (x<=800 ? 200+(x-400)*2 : 1000+(x-800)*2.5)));
}
inline int center(int i) { return 166+236*i; }
inline bool rateId(int i) { return i>=100 && i<=103; }
inline bool depthId(int i) { return i>=104 && i<=107; }

inline bool isSlider(int i){
    return i==4||i==5||i==20||i==22||i==37||depthId(i)||(i>=150&&i<=163);
}
inline bool knob(int i){return (i>=0 && i<4)||i==13||i==14||isSlider(i)||rateId(i);}
inline int lo(int i,const Patch& p){
    if(i==22||i==13)return 2;
    if(i==150)return p.bassHz==0?0:25;
    if(i==154)return 8;
    if(i==158)return 9;
    if(i==159)return 3;
    if(i==161)return -24;
    return rateId(i)?1:0;
}
inline int hi(int i,const Patch& p){
    if(i==0)return p.cuts.count-1;
    if(i==150)return 95;
    if(i==154)return 1200;
    if(i==158)return 210;
    if(i==159)return 100;
    if(i==161)return 24;
    if (i==1) return 1500;
    if (i==2 || i==3) return 1000;
    if (i==4) return p.lockOn ? 8 : 100;
    if (i==22) return 128;
    if (i==13) return 90;
    if (i==14) return 3;
    if (rateId(i)) return 2000;
    return 100;
}

inline int& field(Patch& p,int i){
    if(rateId(i))return p.lfo[i-100].rate;
    if(depthId(i))return p.lfo[i-104].depth;
    switch(i){
    case 0:return p.specimen;case 1:return p.speed;case 2:return p.head;case 3:return p.tail;
    case 4:return p.lockOn?p.ratio:p.color;case 5:return p.level;
    case 13:return p.threshold;case 14:return p.div;case 20:return p.regen;
    case 22:return p.sweep;case 37:return p.motion;
    case 150:return p.bassHz;case 151:return p.bass;case 152:return p.round;case 153:return p.ring;
    case 154:return p.delayMs;case 155:return p.echo;case 156:return p.feedback;case 157:return p.filter;
    case 158:return p.grainSize;case 159:return p.density;case 160:return p.spray;case 161:return p.pitch;
    case 162:return p.rev;case 163:return p.grain;
    default:return p.level;
    }
}
inline int getVal(int i,const Patch& p){Patch q=p;return field(q,i);}
inline void setVal(int i,Patch& p,int val){
    if(i==150)val=std::max(25,val);
    field(p,i)=std::clamp(val,lo(i,p),hi(i,p));
}
struct Param {int id,x,y,w;const char* title;};
static constexpr Param sliders[]={
    {151,83,374,245,"Bass"},{152,395,374,245,"Drive"},{150,705,374,247,"Tuning"},
    {153,83,474,245,"Ring Mod"},{4,395,474,245,"Mod rate"},{5,705,474,247,"Output"},
    {154,84,345,382,"Time"},{155,84,400,382,"Delay mix"},{156,84,455,382,"Feedback"},{157,84,510,382,"Tone"},
    {163,558,345,392,"Grain mix"},{158,558,400,178,"Size"},{159,773,400,177,"Density"},
    {160,558,455,178,"Spread"},{161,773,455,177,"Pitch"},{162,558,510,392,"Reverse"},
    {22,83,505,246,"Sweep"},{20,396,505,246,"FX feedback"},{37,705,505,246,"Motion"}};
inline Param getParam(int i){
    if(depthId(i))return {i,845,345+61*(i-104),116,""};
    for(auto& q:sliders)if(q.id==i)return q;
    return {i,0,0,1,""};
}
inline int sliderStart(int i){return getParam(i).x;}
inline int sliderLength(int i){return getParam(i).w;}
inline int sliderAt(int i,int x,const Patch& p){
    auto q=getParam(i);double f=std::clamp(double(x-q.x)/q.w,0.,1.);
    return int(std::round(lo(i,p)+f*(hi(i,p)-lo(i,p))));
}
inline int clickDelta(int i,int x,const Patch&) {
    if (!rateId(i) && i!=13 && i!=14) return 0;
    int dx=x-(i==13 ? 875 : i==14 ? 630 : 727);
    int threshold=rateId(i) ? 49 : 68;
    return dx < -threshold ? -1 : (dx > threshold ? 1 : 0);
}
inline int dragVal(int i, int start, double distance, bool fine, const Patch& p) {
    if ((i==1 || rateId(i)) && fine) return truncInt(start+distance+0.5);
    if (i==1) return speedAt(speedPosition(start)+distance*1000.0/180);
    if (rateId(i)) return truncInt(0.5+std::clamp(start*std::exp2(distance/30.0),1.0,2000.0));
    return truncInt(0.5+start+distance*(hi(i,p)-lo(i,p))/(fine?1600:180));
}

inline void choose(int i,Patch& p){
    if(i==19)p.menu=p.menu?0:1;
    if(i>=130 && i<=136)p.menu=i-130;
    if(i==38)p.bassHz=p.bassHz?0:44;
    if (i==6) p.subOn=1-p.subOn;
    if (i==7) p.effect=p.effect!=0 ? 0 : p.assignA;
    if (i==8) p.effectB=p.effectB!=0 ? 0 : p.assignB;
    if (i==23) p.lockOn=1-p.lockOn;
    if (i==36) p.rare=1-p.rare;
    if (i>=40 && i<=44) p.effect=p.assignA=i-39;
    if (i>=45 && i<=49) p.effectB=p.assignB=i-44;
    if (i>=60 && i<=91) p.lfo[(i-60)/8].wave=(i-60)%8;
    if ((i==9 || i==11 || i==12) && i-9!=p.source) {
        p.source=i-9;
        p.run=0;
        p.div=p.source==3 ? 0 : 2;
    }
    if (i==15) p.run=1-p.run;
    if (i==16) p.loop=1-p.loop;
    if (i==17 && p.source==0) p.run=1;
    if (i==18) {
        p.run=0;

    }
}

inline Text paramName(int i,const Patch&){
    return i==0?"SAMPLE SELECT":i==1?"SPEED":i==2?"HEAD":"TAIL";
}
inline Text fxName(int i) {
    return i==1 ? "FLANGE" : i==2 ? "PHASER" : i==3 ? "SCATTER" : i==4 ? "GLIDE" : "RESONATOR";
}
inline Text waveLabel(int i) {
    static const char* namesLfo[]={"OFF","SINE","TRIANGLE","SQUARE","RISING SAW","FALLING SAW","STEPPED RANDOM","SMOOTH RANDOM"};
    return namesLfo[std::clamp(i,0,7)];
}
inline Text valueName(int i, const Patch& p) {
    if (i==0) return two(1+p.specimen)+" / "+two(p.cuts.count);
    if(i==150)return p.bassHz==0?"SUB -1":number(p.bassHz)+" Hz";
    if(i==154||i==158)return number(getVal(i,p))+" ms";
    if(i==159)return number(p.density)+"/s";
    if(i==161)return (p.pitch>0?"+":Text(""))+number(p.pitch)+" st";
    if (i==1) return decimal(p.speed,1000)+"x";
    if (i==2 || i==3) return decimal(getVal(i,p),10)+"%";
    if (i==4 && p.lockOn) return number(ratioTop(p.ratio))+" : "+number(ratioBottom(p.ratio));
    if (i==4) return number(amRate(p.color));
    if (i==14) return p.source==3 ? "/"+number(1<<p.div) : "1/"+number(4<<p.div);
    if (i==22) return decimal(p.sweep,10)+" s";
    if (rateId(i)) return number(getVal(i,p)/100)+"."+two(getVal(i,p)%100)+" Hz";
    return number(getVal(i,p))+"%";
}
inline void key(int x,int y,int w,int h, const Text& name, int style, bool down) {
    Text top=style==2 ? "#ff783d" : style==1 ? "#484b45" : "#f8f7ed";
    Text base=style==2 ? "#ec4716" : style==1 ? "#242622" : "#d9d8cb";
    Text ink=style==1 ? "#f9f8ed" : "#181a16";
    int d=down ? 3 : 0;
    box(x,y,w,h,6,"#2f312c","#151713");
    box(x+2,y+2+d,w-4,h-7,4,top,base);
    if (!name.empty()) label(x+w/2,y+h/2-2+d,name,w<65 ? 11 : 14,1,ink,1);
}
inline double knobFraction(int i,const Patch& p){
    return i==1?speedPosition(p.speed)/1000.:double(getVal(i,p))/std::max(1,hi(i,p));
}
inline void dial(int i, const Patch& p, const Patch& live, bool selected) {
    int x=center(i),y=395,r=71;
    Text ink="#202321",orange="#ef501c";
    bool moving=p.lfo[i].wave!=0;
    double f=knobFraction(i,p),lf=knobFraction(i,live);
    label(x,277,paramName(i,p),18,1,ink,1);
    for (int k=0;k<=40;k++) {
        double a=(-140+7*k)*0.017453293;
        double l=r+(k%5==0 ? 21 : 14);
        line(x+sinNum(a)*(r+7),y-cosNum(a)*(r+7),x+sinNum(a)*l,y-cosNum(a)*l,k%5==0 ? 3.0 : 1.5,
            k<=f*40 ? orange : "#77796f");
    }
    if (i==1) {
        double a=84*0.017453293;
        disk(x+sinNum(a)*104,y-cosNum(a)*104,3.8,orange,orange);
    }
    if (moving) {
        double a=(lf*280-140)*0.017453293;
        disk(x+sinNum(a)*98,y-cosNum(a)*98,6,"#234537","#102f20");
        disk(x+sinNum(a)*98,y-cosNum(a)*98,3.6,"#eaffbc","#91df65");
    }
    disk(x+2,y+6,r+2,"#a4a295","#a4a295");
    disk(x,y+3,r+1,"#484a42","#131511");
    disk(x,y,r,"#4c4e46","#0b0c0b");
    for (int k=0;k<72;k++) {
        double a=k*0.087266463;
        line(x+sinNum(a)*(r-7),y-cosNum(a)*(r-7),x+sinNum(a)*(r-1),y-cosNum(a)*(r-1),2.2,"#111310");
    }
    disk(x,y-1,r-8,"#73746d","#191a18");
    disk(x,y-1,r-11,"#43453f","#252622");
    double angle=(f*280-140)*0.017453293;
    line(x+sinNum(angle)*19,y-1-cosNum(angle)*19,x+sinNum(angle)*(r-7),y-1-cosNum(angle)*(r-7),7,i==0 ? "#ff632e" : "#fcf8df");
    box(x-72,486,144,36,6,selected ? ink : "#d4d2c4",selected ? ink : "#d4d2c4");
    label(x,504,valueName(i,p),21,2,selected ? "#f8f6e8" : ink,1);
    if (moving) {
        box(x-72,528,144,26,4,"#14291e","#10251a");
        label(x-60,541,"LFO",13,2,"#97b99d",0);
        label(x+60,541,valueName(i,live),15,2,"#befb91",2);
    } else label(x,541,"LFO OFF",13,2,"#72756a",1);
}
inline void slider(int i,int y,const Text& name,const Patch& p,int focus) {
    int x=sliderStart(i),length=sliderLength(i),w=truncInt(0.5+1.0*length*(getVal(i,p)-lo(i,p))/(hi(i,p)-lo(i,p)));
    Text accent=focus==i ? "#ff9766" : "#befb91";
    label(x,y-24,name,13,1,"#e1eedc",0);
    label(x+length,y-24,valueName(i,p),15,2,accent,2);
    box(x-3,y-4,length+6,8,4,"#0e1611","#14261f");
    line(x,y,x+w,y,4,accent);
    box(x+w-7,y-12,15,24,3,"#868f81","#1e211c");
    line(x+w,y-7,x+w,y+7,2,accent);
}
inline void numberField(int i,int x,int y,int width,int h,const Patch& p,bool enabled,int focus) {
    Text bg=enabled ? "#17271d" : "#d5d3c7",fg=enabled ? "#befb91" : "#737468";
    box(x-width/2,y-h/2,width,h,5,enabled ? "#112016" : "#c2c1b6",bg);
    label(x,y,enabled ? valueName(i,p) : "-",i==14 || i==13 ? 20 : 15,2,focus==i ? "#ff9864" : fg,1);
    if (enabled) {
        label(x-width/2+15,y,"-",19,2,fg,1);
        label(x+width/2-15,y,"+",19,2,fg,1);
    }
}
inline void waveKey(int x,int y,int shape,bool selected,bool pushed) {
    key(x-22,y-22,44,44,shape==0 ? "OFF" : "",selected ? 2 : 1,pushed);
    if (shape==0) return;
    y+=pushed ? 1 : -2;
    Text c=selected ? "#191e18" : "#e4eee0";
    if (shape==1) {
        for(int k=0;k<24;k++) line(x-13+k*26.0/24,y-8*sinNum(k*0.261799388),
            x-13+(k+1)*26.0/24,y-8*sinNum((k+1)*0.261799388),2,c);
    } else if (shape==2) {
        line(x-13,y,x-6,y-9,2,c);line(x-6,y-9,x+6,y+9,2,c);line(x+6,y+9,x+13,y,2,c);
    } else if (shape==3) {
        line(x-12,y+8,x-12,y-8,2,c);line(x-13,y-8,x,y-8,2,c);line(x,y-8,x,y+8,2,c);line(x,y+8,x+13,y+8,2,c);
    } else if (shape==4 || shape==5) {
        int d=shape==4 ? 9 : -9;
        line(x-12,y+d,x+12,y-d,2,c);line(x+12,y-d,x+12,y+d,2,c);
    } else {
        const int steps[]={4,-8,0,-4,8};
        for(int k=0;k<4;k++) {
            double a=x-13+k*6.5;
            if (shape==6) {
                line(a,y+steps[k],a+6.5,y+steps[k],2,c);
                line(a+6.5,y+steps[k],a+6.5,y+steps[k+1],2,c);
            } else {
                for (int m=0;m<5;m++) {
                    double b=0.5-0.5*cosNum(m*0.62831853),e=0.5-0.5*cosNum((m+1)*0.62831853);
                    line(a+1.3*m,y+steps[k]+b*(steps[k+1]-steps[k]),a+1.3*(m+1),y+steps[k]+e*(steps[k+1]-steps[k]),2,c);
                }
            }
        }
    }
}
inline void modulationMenu(const Patch& p,int focus,int down) {
    Text muted="#b7c8b7";
    label(76,294,"TARGET",13,1,muted,0);
    label(242,294,"WAVEFORM",13,1,muted,0);
    label(727,294,"RATE",13,1,muted,1);
    label(845,294,"DEPTH",13,1,muted,0);
    for(int j=0;j<4;j++) {
        int y=334+j*61;
        int shape=p.lfo[j].wave;
        if(j!=0) line(75,y-31,966,y-31,1,"#455449");
        label(76,y-9,paramName(j,p),16,1,"#f7f6eb",0);
        label(76,y+11,waveLabel(shape),14,2,shape!=0 ? "#befb91" : muted,0);
        for(int w=0;w<8;w++) waveKey(263+w*48,y,w,w==shape,down==60+j*8+w);
        numberField(100+j,727,y,158,43,p,true,focus);
        slider(104+j,y+11,"",p,focus);
    }
}

inline bool inside(int x,int y,int left,int top,int width,int height){
    return x>=left&&x<left+width&&y>=top&&y<top+height;
}
static constexpr int nx[]={52,148,259,362,529,621,704};
static constexpr int nw[]={90,105,97,161,86,77,132};
static constexpr const char* tabs[]={"PLAY","SLICER","VOICE","DELAY + GRAIN","FX A/B","LFO","EXAMPLES"};
inline int hit(int x,int y,const Patch& p){
    if(y>=201&&y<=243){
        for(int i=0;i<7;i++)if(inside(x,y,nx[i],201,nw[i],43))return 130+i;
        if(x>=847&&x<=935)return 120;
        if(x>=942&&x<989)return 35;
    }
    if(inside(x,y,52,127,339,52))return 15+(x-52)/113;
    if(inside(x,y,435,71,530,76))return 210;
    if(y>=614&&y<=675){
        if(x>=52&&x<498)return x<200?9:(x<350?11:12);
        if(p.source>=2&&absNum(x-630)<=108)return 14;
        if(p.source==3&&absNum(x-875)<=108)return 13;
    }
    if(!inside(x,y,52,257,936,306))return -1;
    if(!p.menu){
        for(int i=0;i<4;i++)if(absNum(x-center(i))<=108&&y<=525)return i;
    }else if(p.menu==1){
        if(inside(x,y,77,310,886,137))return 211;
        if(inside(x,y,77,466,96,44))return 220;
        if(inside(x,y,181,466,300,44))return 221+(x-181)/60;
        if(inside(x,y,495,466,134,44))return 226;
        if(inside(x,y,639,466,167,44))return 227;
        if(inside(x,y,816,466,146,44))return 228;
    }else if(p.menu==2){
        if(inside(x,y,78,278,136,42))return 6;
        if(inside(x,y,224,278,177,42))return 38;
        if(inside(x,y,411,278,192,42))return 23;
        if(inside(x,y,617,278,186,42))return 36;
        if(inside(x,y,813,278,146,42))return 33;
    }else if(p.menu==4){
        for(int row=0;row<2;row++){
            if(absNum(y-335-69*row)>26)continue;
            if(x>=74&&x<=169)return 7+row;
            for(int j=0;j<5;j++)if(absNum(x-254-158*j)<=73)return 40+row*5+j;
        }
    }else if(p.menu==5){
        for(int j=0;j<4;j++){
            if(absNum(y-334-61*j)>24)continue;
            for(int w=0;w<8;w++)if(absNum(x-263-48*w)<=22)return 60+8*j+w;
            if(absNum(x-727)<=79)return 100+j;
            if(x>=835&&x<=972)return 104+j;
        }
    }else if(p.menu==6){
        if(inside(x,y,793,267,176,35)&&custom)return 229;
        for(int j=0;j<sceneCount;j++)if(inside(x,y,74+(j%3)*301,310+j/3*60,290,52))return 180+j;
    }
    for(auto& q:sliders){
        int page=q.id>=154?3:q.id==22||q.id==20||q.id==37?4:2;
        if(page==p.menu&&inside(x,y,q.x-8,q.y-15,q.w+16,31))return q.id;
    }
    return -1;
}
inline void drawParams(int page,const Patch& p,int focus){
    for(auto& q:sliders){
        int owner=q.id>=154?3:q.id==22||q.id==20||q.id==37?4:2;
        if(owner==page)slider(q.id,q.y,q.title,p,focus);
    }
}
inline void voicePage(const Patch& p,int focus,int down,int lights){
    key(78,278,136,42,p.subOn?"BASS ON":"BASS OFF",p.subOn?2:1,down==6);
    key(224,278,177,42,p.bassHz?"TUNED BASS":"SUB -1",p.bassHz?0:2,down==38);
    key(411,278,192,42,p.lockOn?"RING LOCKED":"RING FREE",p.lockOn?2:1,down==23);
    key(617,278,186,42,p.rare?"RARE KICK  ON":"RARE KICK  OFF",p.rare?2:1,down==36);
    key(813,278,146,42,"KICK   K",lights?2:0,down==33);
    drawParams(2,p,focus);
    line(83,417,954,417,1,"#48594a");
    label(83,532,p.bassHz?"Tuned bass follows the source level. Switch to Sub -1 for short loops.":"Sub -1 completes a cycle every two loops. Drag Tuning to return to a fixed pitch.",15,1,MUTED,0);
}
inline void echoPage(const Patch& p,int focus){
    label(83,287,"STEREO DELAY",16,1,PAPER,0);
    label(468,287,p.echo?"PING PONG":"DRY",14,2,LIT,2);
    label(557,287,"GRANULAR TEXTURE",16,1,PAPER,0);
    label(951,287,p.grain?"ACTIVE":"DRY",14,2,LIT,2);
    line(513,279,513,533,1,"#657a68");
    drawParams(3,p,focus);
}
inline void fxPage(const Patch& p,int focus,int down){
    label(76,286,"FX A feeds FX B. Tap the slot to bypass it.",15,1,MUTED,0);
    for(int row=0;row<2;row++){
        int y=335+69*row;
        bool on=(row==0?p.effect:p.effectB)!=0;
        key(74,y-24,95,50,row==0?"FX A":"FX B",on?0:1,down==7+row);
        for(int j=0;j<5;j++){
            bool active=(row==0?p.assignA:p.assignB)==j+1;
            key(181+158*j,y-24,146,50,fxName(j+1),active?(on?2:0):1,down==40+row*5+j);
        }
    }
    drawParams(4,p,focus);
}
inline void libraryPage(const Patch& p,int down){
    label(75,285,"Click a study to play it. F1 to F12 recall the same sounds.",15,1,MUTED,0);
    if(custom)key(793,267,176,35,"MY SAMPLE",isBank(p)?1:2,down==229);
    for(int i=0;i<sceneCount;i++){
        int x=74+i%3*301,y=310+i/3*60;
        bool on=i==study(p);
        box(x,y,290,52,5,on?"#ff793d":down==180+i?"#667364":"#404c42",on?"#f0541c":"#29322c");
        label(x+23,y+26,two(i+1),18,2,on?INK:LIT,1);
        line(x+45,y+9,x+45,y+43,1,on?"#bd4418":"#697969");
        label(x+57,y+16,scenes[i].name,17,1,on?INK:PAPER,0);
        label(x+57,y+36,scenes[i].detail,14,2,on?INK:MUTED,0);
    }
}

struct Scope {
    const Frame* data=nullptr;
    int size=0,w=0;
    float low[900]{},high[900]{};
    void draw(const Frame* d,int n,int left,int top,int width,int h,int a,int b){
        if(data!=d||size!=n||w!=width){
            data=d;size=n;w=width;
            for(int j=0;j<w;j++){
                int start=int(int64_t(j)*n/w),end=std::max(start+1,int(int64_t(j+1)*n/w));
                float lo=1,hi=-1;
                for(int k=start;k<end;k++){
                    auto value=data[k];
                    lo=std::min({lo,value.l,value.r});hi=std::max({hi,value.l,value.r});
                }
                low[j]=lo;high[j]=hi;
            }
        }
        box(left,top,w,h,0,"#0e1912","#0e1912");
        box(a,top,std::max(1,b-a),h,0,"#233e2e","#203528");
        for(int i=1;i<16;i++)line(left+w*i/16,top,left+w*i/16,top+h,1,"#304837");
        line(left,top+h/2,left+w,top+h/2,1,"#48634b");
        double last=top+.5*h;
        for(int i=0;i<w;i++){
            int x=i+left;
            double m=top+h*(.5-.46*high[i]),v=top+h*(.5-.46*low[i]);
            auto c=x>=a&&x<b?LIT:"#68836a";
            if(i)line(x-1,last,x,m,1.05,c);
            if(m<v)line(x,m,x,v,1.1,c);
            last=v;
        }
    }
};
#ifndef MT_PORT
static
#endif
Scope smallScope,fullScope;
inline void slicePage(const Patch& p,const Patch& shown,int pos,int down){
    auto& q=p.cuts;
    int n=q.at[q.count],id=std::min(shown.specimen,q.count-1);
    auto px=[&](int k){return 80+int(double(k)*880/n);};
    label(79,288,isBank(p)?"Choose a study and press Cut study to edit its waveform.":"Select a part to hear it. Double-click to split or drag a marker.",15,1,PAPER,0);
    label(961,288,two(id+1)+" / "+two(q.count)+"   "+number(q.at[id+1]-q.at[id])+" FRAMES",14,2,LIT,2);
    fullScope.draw(p.data,n,80,315,880,126,px(q.at[id]),px(q.at[id+1]));
    for(int i=0;i<q.count;i++){
        int x=px(q.at[i]),w=px(q.at[i+1])-x;
        auto c=i==marker||i==id?RUST:"#92b397";
        line(x,312,x,446,i==id?2.3:1.5,c);
        box(x-3,310,7,9,1,c,c);
        if(w>=25)label(x+w/2,452,two(i+1),12,2,i==id?LIT:MUTED,1);
    }
    if(pos>=0)line(px(q.at[id]+pos),315,px(q.at[id]+pos),441,2,"#fffdf0");
    key(77,466,96,44,"AUTO",isBank(p)?1:2,down==220);
    for(int i=0;i<5;i++){
        int divisions=i?2<<i:1;
        key(181+i*60,466,55,44,number(divisions),1,down==221+i);
    }
    key(495,466,134,44,"JOIN",1,down==226);
    key(639,466,167,44,isBank(p)?"CUT STUDY":"RESET CUTS",isBank(p)?2:1,down==227);
    key(816,466,146,44,"SAVE CUT",0,down==228);
    label(80,534,isBank(p)?"Cut Study replaces My Sample. Save the current edit first if you want to keep it.":
        "Right-click a cut to join. Wheel a marker to nudge it. Hold Shift for one frame.",14,1,MUTED,0);
}
inline void face(const Patch& p,int position,int flash,int focus,int down,Text status,int lights,const Patch& live){
    box(0,0,1040,764,0,"#343832","#10120f");
    box(14,11,1012,740,15,"#fcfbf2","#94948b");
    box(16,14,1008,733,13,"#eeede2","#dcdacd");
    for(int j=0;j<4;j++){
        int x=j%2==0?34:1006,y=j<2?33:728;
        disk(x,y,8,"#55564d","#efeee3");disk(x,y,6,"#fffdf4","#9d9c92");
        line(x-3,y+3,x+3,y-3,2,"#56584e");
    }
    for(int j=0;j<6;j++)line(56+j*8,79,71+j*8,44,5.2,RUST);
    label(119,61,"MUTANTALIST",31,3,INK,0);
    label(54,101,"ESOTERIC DEVICES",15,1,INK,0);
    label(386,101,"BY CULT OF 23",15,2,"#625f55",2);
    key(52,127,107,52,p.run?"STOP":"START",p.run?2:1,down==15);
    key(165,127,107,52,"LOOP",p.loop?1:0,down==16);
    disk(179,151,4,p.loop?LIT:"#8e9185",p.loop?"#94ea46":"#727469");
    key(278,127,107,52,"TRIGGER",2,down==17);
    box(412,28,576,156,10,"#63665a","#f9f8ef");
    box(414,30,572,151,9,"#32352f","#171a15");
    box(420,36,560,139,5,"#0e1b14","#14291e");
    int n=live.length(),a=beginCell(n,live.head),b=endCell(n,a,live.tail);
    label(438,54,sliceName(live),18,2,LIT,0);
    label(962,54,p.loop?"LOOP":"ONE SHOT",14,2,MUTED,2);
    int l=440+int(520.*a/n),r=440+int(520.*b/n);
    smallScope.draw(p.data+live.cuts.at[live.specimen],n,440,72,520,70,l,r);
    line(l,70,l,144,2.4,RUST);line(r,70,r,144,2.4,RUST);
    line(l,70,l+6,70,3,RUST);line(r-6,144,r,144,3,RUST);
    if(position>=0&&position<n){
        double cursor=440+520.*position/n;line(cursor,70,cursor,144,2.2,"#fffde6");
    }
    disk(443,159,4,flash?"#f0ffd7":"#59835b",flash?LIT:"#59835b");
    label(455,159,live.speed==0?"PAUSED":status,14,2,LIT,0);
    Text duration=b-a<480?number(b-a)+" frames":number((b-a)/48)+" ms";
    label(745,159,duration+"   "+number(a)+" - "+number(b-1),13,2,MUTED,1);
    label(962,159,valueName(1,live),14,2,LIT,2);
    for(int j=0;j<7;j++)key(nx[j],201,nw[j],44,tabs[j],p.menu==j?2:1,down==130+j);
    key(847,201,88,44,"LOAD WAV",0,down==120);key(942,201,45,44,"?",0,down==35);
    if(!p.menu){for(int i=0;i<4;i++)dial(i,p,live,focus==i);}
    else{
        box(52,257,936,306,10,"#6e7469","#f6f4ea");box(54,259,932,302,9,"#313932","#151c18");
        if(p.menu==1)slicePage(p,live,position,down);
        if(p.menu==2)voicePage(p,focus,down,lights);
        if(p.menu==3)echoPage(p,focus);
        if(p.menu==4)fxPage(p,focus,down);
        if(p.menu==5)modulationMenu(p,focus,down);
        if(p.menu==6)libraryPage(p,down);
    }
    Text ink=INK,muted="#626459";
    line(53,572,986,572,1.5,ink);
    label(54,597,"CLOCK SOURCE",14,1,ink,0);
    label(495,597,p.source==3 ? "INPUT 1" : p.source==2 ? "24 PPQN" : "FREE",13,2,muted,2);
    for(int j=0;j<3;j++) {
        int src=j==0 ? 0 : j+1;
        key(53+150*j,615,143,59,j==0 ? "FREE" : j==1 ? "MIDI" : "PULSE",p.source==src ? 1 : 0,down==9+src);
    }
    label(523,597,"DIVISION",14,1,p.source>=2 ? ink : muted,0);
    label(768,597,"PULSE THRESHOLD",14,1,p.source==3 ? ink : muted,0);
    numberField(14,630,644,216,57,p,p.source>=2,focus);
    numberField(13,875,644,216,57,p,p.source==3,focus);
    line(53,697,986,697,1,"#a9a99d");
    label(55,722,"0.4.0    F1-F12 STUDIES   1-9 SLICES   SHIFT FINE",13,2,muted,0);
    label(986,722,"K KICK   SPACE TRIGGER   L LOOP   ESC STOP",13,2,ink,2);
}
#ifdef MT_PORT
};
#endif
