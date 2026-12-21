#pragma once
// Shared instrument face, logical pixels at 1040 x 680. Graphics primitives in each host.
// BEGIN SHARED
inline int bankStart(int b) { return b==0 ? 0 : (b==1 ? 8 : 24); }
inline int bankSize(int b) { return b==0 ? 8 : (b==1 ? 16 : 23); }
inline int slot(const Patch& p) { return bankStart(p.bank)+p.specimen; }
inline int center(int i) { return i<4 ? 132+157*i : 778+130*(i-4); }
inline int lo(int i, const Patch& p) {
    if (i==1) return 1;
    if (i==13) return p.source==3 ? 2 : 30;
    return 0;
}
inline int hi(int i, const Patch& p) {
    if (i==0) return bankSize(p.bank)-1;
    if (i==1) return 300;
    if (i==2 || i==3) return 1000;
    if (i==4) return p.bank==2 ? 100 : 127;
    if (i==13) return p.source==3 ? 90 : 300;
    if (i==14) return 3;
    return 100;
}
inline int getVal(int i, const Patch& p) {
    if (i==0) return p.specimen;
    if (i==1) return p.speed;
    if (i==2) return p.head;
    if (i==3) return p.tail;
    if (i==4) return p.color;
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
    if (i==4) p.color=n;
    if (i==5) p.level=n;
    if (i==13 && p.source==3) p.threshold=n;
    if (i==13 && p.source!=3) p.bpm=n;
    if (i==14) p.div=n;
}
inline void choose(int i, Patch& p) {
    if (i>=6 && i<=8 && p.bank!=i-6) {
        p.bank=i-6;
        p.specimen=0;
        p.loop=p.bank==0 ? 0 : 1;
        p.color=p.bank==2 ? 61 : 0;
    }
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
    return i==0 ? "SPECIMEN" : i==1 ? "SPEED" : i==2 ? "HEAD" : i==3 ? "TAIL" : i==4 ? (p.bank==2 ? "AM RATE" : "GNARL") : "LEVEL";
}
inline Text valueName(int i, const Patch& p) {
    if (i==0) return join(two(1+p.specimen),join(" / ",two(bankSize(p.bank))));
    if (i==1) return join(decimal(p.speed,100),"x");
    if (i==2 || i==3) return join(decimal(getVal(i,p),10),"%");
    if (i==4) return p.bank==2 ? number(amRate(p.color)) : number(p.color);
    return join(number(p.level),"%");
}
inline void dial(int i, const Patch& p, bool selected) {
    int x=center(i);
    int y=341;
    int r=i<4 ? 49 : 39;
    double f=(getVal(i,p)-lo(i,p))*1.0/(hi(i,p)-lo(i,p));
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
    box(0,0,1040,680,0,"#343832","#10120f");
    box(14,11,1012,656,15,"#fcfbf2","#94948b");
    box(16,14,1008,649,13,"#eeede2","#dcdacd");
    for (int i=0;i<4;i++) {
        int x=i%2==0 ? 34 : 1006;
        int y=i<2 ? 33 : 644;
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
    label(53,116,"GMØ   /   MSG     •     SAMPLE OSCILLATOR",15,1,ink,0);
    label(53,144,"SOUND BANK",12,1,muted,0);
    for (int i=0;i<3;i++) {
        key(52+114*i,158,108,46,i==0 ? "GMØ" : (i==1 ? "MSG II" : "WT AM"),p.bank==i ? 1 : 0,down==6+i);
        if (p.bank==i) disk(65+114*i,180,3.8,"#ff9864",rust);
    }
    box(413,38,575,171,11,"#77776f","#f9f8ec");
    box(415,40,571,166,10,"#32352f","#171a15");
    box(423,48,555,150,6,"#0e1b14","#14291e");
    int id=slot(p);
    int n=sizeOf(id);
    int a=beginCell(n,p.head);
    int b=endCell(n,a,p.tail);
    Text name=p.bank==0 ? "BELL  " : (p.bank==1 ? "WAVE  " : "AM  ");
    label(440,69,join(name,two(p.specimen+1)),19,2,lit,0);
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
    label(460,181,status,14,2,lit,0);
    label(961,181,join(decimal(p.speed,100),"x"),14,2,lit,2);
    line(53,226,986,226,1.5,ink);
    line(700,243,700,438,1,"#a9a99d");
    for (int i=0;i<6;i++) dial(i,p,focus==i);
    line(53,454,986,454,1.5,ink);
    label(55,480,"CLOCK IN",14,1,ink,0);
    label(539,480,p.source==3 ? "PULSE   /   INPUT 1" : p.source==2 ? "MIDI   /   24 PPQN" : p.source==1 ? "INTERNAL" : "FREE",13,2,muted,2);
    for (int i=0;i<4;i++) key(55+i*121,503,116,45,i==0 ? "MANUAL" : i==1 ? "INT" : i==2 ? "MIDI" : "PULSE",p.source==i ? 1 : 0,down==i+9);
    for (int i=0;i<2;i++) {
        int x=55+160*i;
        bool enabled=i==0 ? (p.source==1 || p.source==3) : p.source!=0;
        box(x,561,152,55,5,enabled ? "#242722" : "#cccbbf",enabled ? "#242722" : "#cccbbf");
        Text c=enabled ? lit : muted;
        label(x+76,575,i==0 ? (p.source==3 ? "THRESHOLD" : "TEMPO") : (p.source==3 ? "DIVIDE" : "RATE"),11,1,c,1);
        Text val=i==0 ? (p.source==3 ? join(number(p.threshold),"%") : join(number(p.bpm)," BPM")) : (p.source==3 ? join("/",number(1<<p.div)) : join("1/",number(4<<p.div)));
        label(x+76,598,enabled ? val : "—",17,2,c,1);
        if (enabled) {
            label(x+13,591,"-",18,2,c,1);
            label(x+139,591,"+",18,2,c,1);
        }
    }
    key(377,561,157,56,p.run!=0 ? "DISARM" : (p.source==1 ? "START" : p.source==0 ? "FREE" : "ARM"),p.run!=0 ? 2 : 1,down==15);
    label(574,480,"PERFORM",14,1,ink,0);
    line(555,472,555,616,1,"#aaa99e");
    key(574,503,108,113,"LOOP",p.loop!=0 ? 1 : 0,down==16);
    disk(628,527,5,p.loop!=0 ? "#e4ffc0" : "#8e9185",p.loop!=0 ? "#94ea46" : muted);
    key(691,503,108,113,"STOP",1,down==18);
    box(740,522,10,10,1,cream,cream);
    key(808,503,179,113,"BANG!",2,down==17);
    disk(897,527,5,flash!=0 ? "#f5ffed" : "#ac3512",flash!=0 ? lit : "#782307");
    label(55,641,"DRAG OR SCROLL    /    SHIFT FOR FINE    /    DOUBLE-CLICK TO RESET",12,2,muted,0);
    label(986,641,"SPACE  BANG     L  LOOP     ESC  STOP",12,2,ink,2);
}
// END SHARED

