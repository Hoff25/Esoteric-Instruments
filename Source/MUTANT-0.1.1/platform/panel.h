#pragma once
// Shared instrument face, logical pixels at 1040 x 764. Graphics primitives in each host.
// BEGIN SHARED
inline int slot(const Patch& p) { return p.specimen; }
// First 40% of travel is 0..0.2x, next 40% is 0.2..1x, final 20% is 1..1.5x.
inline double speedPosition(int n) {
    return n<=200 ? n*2.0 : (n<=1000 ? 400+(n-200)*0.5 : 800+(n-1000)*0.4);
}
inline int speedAt(double x) {
    return truncInt(0.5+(x<=400 ? x*0.5 : (x<=800 ? 200+(x-400)*2 : 1000+(x-800)*2.5)));
}
inline int center(int i) { return i<4 ? 132+157*i : 778+130*(i-4); }
inline int lo(int i, const Patch& p) {
    if (i==22) return 2;
    if (i==13) return p.source==3 ? 2 : 30;
    return 0;
}
inline int hi(int i, const Patch& p) {
    if (i==0) return 31;
    if (i==1) return 1500;
    if (i==2 || i==3) return 1000;
    if (i==4) return p.lockOn ? 8 : 100;
    if (i==22) return 128;
    if (i==13) return p.source==3 ? 90 : 300;
    if (i==14) return 3;
    return 100;
}
inline int getVal(int i, const Patch& p) {
    if (i==0) return p.specimen;
    if (i==1) return p.speed;
    if (i==2) return p.head;
    if (i==3) return p.tail;
    if (i==4) return p.lockOn ? p.ratio : p.color;
    if (i==20) return p.subLevel;
    if (i==21) return p.mix;
    if (i==22) return p.sweep;
    if (i==5) return p.level;
    if (i==13) return p.source==3 ? p.threshold : p.bpm;
    return p.div;
}
inline void setVal(int i, Patch& p, int val) {
    int a=lo(i,p);
    int b=hi(i,p);
    int n=val<a ? a : (val>b ? b : val);
    if (i==0) p.specimen=n;
    if (i==1) p.speed=n;
    if (i==2) p.head=n;
    if (i==3) p.tail=n;
    if (i==4 && !p.lockOn) p.color=n;
    if (i==4 && p.lockOn) p.ratio=n;
    if (i==20) p.subLevel=n;
    if (i==21) p.mix=n;
    if (i==22) p.sweep=n;
    if (i==5) p.level=n;
    if (i==13 && p.source==3) p.threshold=n;
    if (i==13 && p.source!=3) p.bpm=n;
    if (i==14) p.div=n;
}
inline int slideVal(int i, int x, const Patch& p) {
    double f=(x-56-242*(i-20))/209.0;
    return lo(i,p)+truncInt(f*(hi(i,p)-lo(i,p))+0.5);
}
inline int dragVal(int i, int start, double distance, bool fine, const Patch& p) {
    if (i==1 && fine) return truncInt(start+distance+0.5);
    if (i==1) return speedAt(speedPosition(start)+distance*1000.0/180);
    return truncInt(0.5+start+distance*(hi(i,p)-lo(i,p))/(fine?1600:180));
}
inline void choose(int i, Patch& p) {
    if (i==6) p.subOn=1-p.subOn;
    if (i==7 || i==8) p.effect=p.effect==i-6 ? 0 : i-6;
    if (i==23) p.lockOn=1-p.lockOn;
    if (i>=24 && i<=32) p.specimen=i-1;
    if (i>=9 && i<=12 && i-9!=p.source) {
        p.source=i-9;
        p.run=0;
        p.div=p.source==3 ? 0 : 2;
    }
    if (i==15 && p.source!=0) p.run=1-p.run;
    if (i==16) p.loop=1-p.loop;
    if (i==18) p.run=0;
}
inline int hit(int x, int y, const Patch& p) {
    if (x>=355 && x<=392 && y>=47 && y<=86) return 19;
    if (x>=50 && x<392 && y>=156 && y<=207) return 6+truncInt((x-50)/114);
    if (y>=236 && y<=444) {
        for (int i=0;i<6;i++) if (absNum(x-center(i))<(i<4 ? 74 : 62)) return i;
    }
    if (y>=467 && y<=524) {
        for (int i=0;i<3;i++) if (x>=50+242*i && x<=272+242*i) return 20+i;
        if (x>=786 && x<=986) return 23;
    }
    y-=84;
    if (x>=55 && x<539 && y>=505 && y<=549) return 9+truncInt((x-55)/121);
    if (y>=562 && y<=618) {
        if (x>=55 && x<210 && (p.source==1 || p.source==3)) return 13;
        if (x>=215 && x<370 && p.source!=0) return 14;
        if (x>=377 && x<539 && p.source!=0) return 15;
    }
    if (y>=495 && y<=619) {
        if (x>=574 && x<683) return 16;
        if (x>=691 && x<800) return 18;
        if (x>=808 && x<988) return 17;
    }
    return -1;
}
inline Text paramName(int i, const Patch& p) {
    return i==0 ? "SPECIMEN" : i==1 ? "SPEED" : i==2 ? "HEAD" : i==3 ? "TAIL" : i==4 ? (p.lockOn ? "AM RATIO" : "AM RATE") : "LEVEL";
}
inline Text valueName(int i, const Patch& p) {
    if (i==0) return join(two(1+p.specimen)," / 32");
    if (i==1) return join(decimal(p.speed,1000),"x");
    if (i==2 || i==3) return join(decimal(getVal(i,p),10),"%");
    if (i==4 && p.lockOn) return join(number(ratioTop(p.ratio)),join(" : ",number(ratioBottom(p.ratio))));
    if (i==4) return number(amRate(p.color));
    if (i==22) return join(decimal(p.sweep,10)," s");
    if (i==20 || i==21) return join(number(getVal(i,p)),"%");
    return join(number(p.level),"%");
}
inline void dial(int i, const Patch& p, bool selected) {
    int x=center(i);
    int y=341;
    int r=i<4 ? 49 : 39;
    double f=(getVal(i,p)-lo(i,p))*1.0/(hi(i,p)-lo(i,p));
    if (i==1) f=speedPosition(p.speed)/1000.0;
    Text ink="#202321";
    Text orange="#ef501c";
    label(x,255,paramName(i,p),16,1,ink,1);
    for (int k=0;k<=40;k++) {
        double a=(-140+7*k)*0.017453293;
        double l=r+(k%5==0 ? 16 : 11);
        line(x+sinNum(a)*(r+6),y-cosNum(a)*(r+6),x+sinNum(a)*l,y-cosNum(a)*l,k%5==0 ? 2.4 : 1.15,
            k<=f*40 ? orange : "#77796f");
    }
    disk(x+1,y+5,r+2,"#a4a295","#a4a295");
    if (i==1) disk(x+70,y-7,3.8,orange,orange);
    disk(x,y+3,r+1,"#484a42","#131511");
    disk(x,y,r,"#4c4e46","#0b0c0b");
    for (int k=0;k<52;k++) {
        double a=k*0.120830487;
        line(x+sinNum(a)*(r-5),y-cosNum(a)*(r-5),x+sinNum(a)*(r-1),y-cosNum(a)*(r-1),1.6,"#111310");
    }
    disk(x,y-1,r-6,"#73746d","#191a18");
    disk(x,y-1,r-8,"#43453f","#252622");
    double angle=(f*280-140)*0.017453293;
    line(x+sinNum(angle)*13,y-1-cosNum(angle)*13,x+sinNum(angle)*(r-5),y-1-cosNum(angle)*(r-5),5,i==0 ? "#ff632e" : "#fcf8df");
    box(x-50,408,100,28,5,selected ? ink : "#d4d2c4",selected ? ink : "#d4d2c4");
    label(x,422,valueName(i,p),16,2,selected ? "#f8f6e8" : ink,1);
}
inline void slider(int i, const Patch& p, bool selected) {
    int x=56+(i-20)*242;
    bool on=i==20 ? p.subOn!=0 : p.effect!=0;
    Text ink=on || selected ? "#202321" : "#65685f";
    Text name=i==20 ? "SUB LEVEL" : (i==21 ? "FX MIX" : "SWEEP");
    label(x,479,name,14,1,ink,0);
    label(x+209,479,valueName(i,p),15,2,ink,2);
    int w=truncInt(209.0*(getVal(i,p)-lo(i,p))/(hi(i,p)-lo(i,p)));
    box(x-3,503,215,8,4,"#3e423a","#575b51");
    line(x,507,x+w,507,4,on ? "#ff632e" : "#a8ac9e");
    box(x+w-7,495,15,24,3,"#535650","#1e211c");
    line(x+w,500,x+w,514,2,selected ? "#ff632e" : "#fcf8ec");
}
inline void key(int x,int y,int w,int h, Text name, int style, bool down) {
    Text top=style==2 ? "#ff783d" : style==1 ? "#484b45" : "#f8f7ed";
    Text base=style==2 ? "#ec4716" : style==1 ? "#242622" : "#d9d8cb";
    Text ink=style==1 ? "#f9f8ed" : "#181a16";
    int d=down ? 3 : 0;
    box(x,y,w,h,6,"#2f312c","#151713");
    box(x+2,y+2+d,w-4,h-7,4,top,base);
    label(x+w/2,y+h/2-2+d,name,h>85 ? (style==2 ? 29 : 18) : 14,1,ink,1);
}
inline void face(const Patch& p, int position, int flash, int focus, int down, Text status) {
    Text ink="#22251f";
    Text muted="#626459";
    Text cream="#e9e7da";
    Text lit="#befb91";
    Text rust="#f4511e";
    box(0,0,1040,764,0,"#343832","#10120f");
    box(14,11,1012,740,15,"#fcfbf2","#94948b");
    box(16,14,1008,733,13,"#eeede2","#dcdacd");
    for (int i=0;i<4;i++) {
        int x=i%2==0 ? 34 : 1006;
        int y=i<2 ? 33 : 728;
        disk(x,y,8,"#55564d","#efeee3");
        disk(x,y,6,"#fffdf4","#9d9c92");
        line(x-3,y+3,x+3,y-3,2,"#56584e");
    }
    for (int k=0;k<6;k++) {
        line(56+k*9,93,76+k*9,51,6,rust);
    }
    label(129,72,"MUTANT",44,3,ink,0);
    disk(373,66,14,ink,ink);
    label(373,66,"i",19,2,cream,1);
    label(53,116,"WT AM     /     WAVETABLE OSCILLATOR",15,1,ink,0);
    label(53,144,"OCTAVE",12,1,muted,0);
    label(167,144,"MODULATION",12,1,muted,0);
    for (int i=0;i<3;i++) {
        bool on=i==0 ? p.subOn!=0 : p.effect==i;
        key(52+114*i,158,108,46,i==0 ? "SUB -1" : (i==1 ? "FLANGE" : "PHASER"),on ? 1 : 0,down==6+i);
        if (on) disk(64+114*i,180,3.5,"#ff9864",rust);
    }
    box(413,38,575,171,11,"#77776f","#f9f8ec");
    box(415,40,571,166,10,"#32352f","#171a15");
    box(423,48,555,150,6,"#0e1b14","#14291e");
    int id=slot(p);
    int n=sizeOf(id);
    int a=beginCell(n,p.head);
    int b=endCell(n,a,p.tail);
    Text name=id<23 ? waveName(id) : join(two(id+1),join("  ",waveName(id)));
    label(440,69,name,19,2,lit,0);
    label(705,69,join(number(b-a)," CELLS"),15,2,"#89b989",1);
    label(961,69,p.loop!=0 ? "LOOP" : "ONE SHOT",15,2,lit,2);
    int l=truncInt(440+520.0*a/n);
    int r=truncInt(440+520.0*b/n);
    box(l,86,r-l+1,77,0,"#20392b","#20392b");
    for (int i=0;i<=16;i++) line(440+i*32.5,86,440+i*32.5,163,1,"#2e4a36");
    line(440,124,960,124,1,"#547456");
    wave(id,l,r);
    line(l,84,l,165,2,lit);
    line(r,84,r,165,2,lit);
    line(l,85,l+6,85,3,lit);
    line(r-6,164,r,164,3,lit);
    if (position>=0) {
        double cursor=440+520.0*position/n;
        line(cursor,84,cursor,166,2.4,"#fffde6");
    }
    disk(445,181,4,flash!=0 ? "#f0ffd7" : "#59835b",flash!=0 ? lit : "#59835b");
    label(460,181,p.speed==0 ? "PAUSED  /  ZERO SPEED" : status,14,2,lit,0);
    label(961,181,valueName(1,p),14,2,lit,2);
    line(53,226,986,226,1.5,ink);
    line(700,243,700,438,1,"#a9a99d");
    for (int i=0;i<6;i++) dial(i,p,focus==i);
    line(53,454,986,454,1.5,ink);
    for (int i=20;i<=22;i++) slider(i,p,focus==i);
    key(786,470,200,52,"AM LOCK",p.lockOn ? 1 : 0,down==23);
    disk(806,495,4,p.lockOn ? "#ff9864" : "#86897c",p.lockOn ? "#ff9864" : "#86897c");
    line(53,538,986,538,1.5,ink);
    label(55,564,"CLOCK IN",14,1,ink,0);
    label(539,564,p.source==3 ? "PULSE   /   INPUT 1" : p.source==2 ? "MIDI   /   24 PPQN" : p.source==1 ? "INTERNAL" : "FREE",13,2,muted,2);
    for (int i=0;i<4;i++) key(55+i*121,587,116,45,i==0 ? "MANUAL" : i==1 ? "INT" : i==2 ? "MIDI" : "PULSE",p.source==i ? 1 : 0,down==i+9);
    for (int i=0;i<2;i++) {
        int x=55+160*i;
        bool enabled=i==0 ? (p.source==1 || p.source==3) : p.source!=0;
        box(x,645,152,55,5,enabled ? "#242722" : "#cccbbf",enabled ? "#242722" : "#cccbbf");
        Text c=enabled ? lit : muted;
        label(x+76,659,i==0 ? (p.source==3 ? "THRESHOLD" : "TEMPO") : (p.source==3 ? "DIVIDE" : "RATE"),11,1,c,1);
        Text val=i==0 ? (p.source==3 ? join(number(p.threshold),"%") : join(number(p.bpm)," BPM")) : (p.source==3 ? join("/",number(1<<p.div)) : join("1/",number(4<<p.div)));
        label(x+76,682,enabled ? val : "—",17,2,c,1);
        if (enabled) {
            label(x+13,675,"-",18,2,c,1);
            label(x+139,675,"+",18,2,c,1);
        }
    }
    key(377,645,157,56,p.run!=0 ? "DISARM" : (p.source==1 ? "START" : p.source==0 ? "FREE" : "ARM"),p.run!=0 ? 2 : 1,down==15);
    label(574,564,"PERFORM",14,1,ink,0);
    line(555,556,555,700,1,"#aaa99e");
    key(574,587,108,113,"LOOP",p.loop!=0 ? 1 : 0,down==16);
    disk(628,611,5,p.loop!=0 ? "#e4ffc0" : "#8e9185",p.loop!=0 ? "#94ea46" : muted);
    key(691,587,108,113,"STOP",1,down==18);
    box(740,606,10,10,1,cream,cream);
    key(808,587,179,113,"BANG!",2,down==17);
    disk(897,611,5,flash!=0 ? "#f5ffed" : "#ac3512",flash!=0 ? lit : "#782307");
    label(55,725,"1–9  NEW WAVES     B  SUB     F  FLANGE     P  PHASER     R  AM LOCK",12,2,muted,0);
    label(986,725,"SPACE  BANG     L  LOOP     ESC  STOP",12,2,ink,2);
}
// END SHARED
