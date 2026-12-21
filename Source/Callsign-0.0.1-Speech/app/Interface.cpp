// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace callsign {
using namespace juce;
bool storeFresh(const File& file,const void* bytes,size_t size){
    if(size>0x7fffffffu)return false;
    auto h=CreateFileW(file.getFullPathName().toWideCharPointer(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    DWORD count=0;
    bool ok=WriteFile(h,bytes,DWORD(size),&count,nullptr)!=0&&count==size;
    return CloseHandle(h)!=0&&ok;
}
void Panel::paint(Graphics& g){
    const int t=playing?std::clamp(testing?testTurn:device.turn(),0,Turns-1):0;
    float prog=playing?(testing?testProgress:device.progress()):0;
    float k=scale();g.fillAll(Colour(0xff171f1e));
    g.addTransform(AffineTransform::scale(k).translated((getWidth()-W*k)/2.f,(getHeight()-H*k)/2.f));
    auto fill=[&](R r,Colour c,float curve=0){g.setColour(c);g.fillRoundedRectangle(r,curve);};
    auto rim=[&](R r,Colour c,float sz=1.f,float curve=2.f){g.setColour(c);g.drawRoundedRectangle(r,curve,sz);};
    auto stroke=[&](float x,float y,float a,float b,Colour c,float w=1.f){g.setColour(c);g.drawLine(x,y,a,b,w);};
    auto dot=[&](float x,float y,float d,Colour c){g.setColour(c);g.fillEllipse(x-d,y-d,2.f*d,2.f*d);};
    constexpr int L=Justification::centredLeft,C=Justification::centred,Rt=Justification::centredRight;
    auto text=[&](R r,String s,float size,Colour colour,int align=Justification::centredLeft,int weight=1,float tracking=0.f){
        auto font=Font(FontOptions(weight==2?"Consolas":"Segoe UI",size,weight==1?Font::bold:Font::plain));
        g.setColour(colour);g.setFont(font.withExtraKerningFactor(tracking));
        g.drawText(s,r,Justification(align),true);
    };
    auto emboss=[&](R r,Colour c,bool active){
        fill(r.translated(0,3),Colour(0xff797b6e),6);
        fill(r.expanded(.75f),ink.withAlpha(.35f),6);
        g.setGradientFill(ColourGradient(c.brighter(active?.01f:.065f),0,r.getY(),c.darker(active?.025f:.045f),0,r.getBottom(),false));
        g.fillRoundedRectangle(r,5);
        stroke(r.getX()+5,r.getY()+1,r.getRight()-5,r.getY()+1,ivory.withAlpha(.45f));
    };
    auto ruler=[&](float y){stroke(37,y,1083,y,line,1.3f);stroke(37,y+1.6f,1083,y+1.6f,ivory);};
    auto hardware=[&](float x,float y){
        dot(x,y+1,5.6f,ivory);dot(x,y,5.2f,Colour(0xff878e83));dot(x,y,4.2f,line);
        stroke(x-2.8f,y+2.8f,x+2.8f,y-2.8f,iron,1.2f);
    };
    g.setGradientFill(ColourGradient(Colour(0xfff0ecdd),0,0,Colour(0xffd5d0bd),0,710,false));
    g.fillRect(0,0,W,H);
    fill({0,0,9,H},ink);fill({W-9,0,9,H},ink);
    for(float y:{18.f,692.f})for(float x:{22.f,1098.f})hardware(x,y);
    // Original station insignia.
    for(float d:{13.f,21.f,29.f}){
        for(int side:{-1,1}){
            Path q;auto a=side*MathConstants<float>::halfPi;
            q.addCentredArc(70,49,d,d,0,a-.78f,a+.78f,true);
            g.setColour(persimmon);g.strokePath(q,PathStrokeType(3.2f));
        }
    }
    dot(70,49,6,persimmon);
    text({113,14,280,62},"CALLSIGN",46,ink,L,1,.045f);
    stroke(374,27,374,69,line,1.4f);
    text({399,22,295,26},"ESOTERIC INSTRUMENTS",16,ink,L,1,.08f);
    text({399,48,284,22},"SPEECH SYNTHESIZER    /    01",14,iron,L,2);
    for(int j=0;j<12;++j)fill({655.f+j*6.5f,32,3.8f,30},meter*2.f>float(j)/12.f?(j<9?Colour(0xff13866e):persimmon):line,1.2f);
    R a=shape(Audio);
    rim(a,hover==Audio?persimmon:line,1.2f,6);
    String dev=testing?"Stereo output":device.ok()?device.name():"Choose output";
    text({776,24,280,20},testing||device.ok()?String("AUDIO    /    ")+String(testing?48.:device.rate()/1000.,1)+" kHz":"AUDIO OFF",13,device.ok()||testing?iron:persimmon,L,2);
    text({776,43,275,26},dev,16,ink);
    Path caret;caret.addTriangle(1056,46,1068,46,1062,53);g.setColour(ink);g.fillPath(caret);
    ruler(94);
    text({38,107,277,25},"MONOLOGUE",15.6f,iron,L,1,.106f);
    text({38,273,277,25},"DIALOGUE",15.6f,iron,L,1,.106f);
    for(int i=0;i<5;++i){
        auto r=shape(i);bool sel=i==style;auto fg=sel?ivory:ink;
        emboss(r,sel?ink:hover==i?Colour(0xffffffff):ivory,sel);
        text({r.getX()+12,r.getY(),28,53},String("0")+String(i+1),15,sel?amber:iron,C,2);
        text({r.getX()+56,r.getY()-1,185,53},names[i],20,fg);
        dot(r.getRight()-22,r.getCentreY(),6,sel?persimmon.darker(.45f):line);
        dot(r.getRight()-22,r.getCentreY(),4,sel?Colour(0xffff884d):line.darker(.13f));
    }
    for(int j=0;j<4;++j)for(int i=0;i<33;++i){
        float x=47+i*8.15f+(j%2)*4,y=512+j*9.f;
        dot(x,y+1.2f,2.4f,ivory);dot(x,y,2.25f,iron);
    }
    stroke(332,116,332,545,line);stroke(333.5f,116,333.5f,545,ivory);
    // A window on one current, beat-aligned utterance.
    R screen{351,116,731,262};
    fill(screen.expanded(2.f).translated(0,1.4f),ivory,12);
    fill(screen.expanded(1),Colour(0xff444f43),11);fill(screen,ink,10);
    g.setGradientFill(ColourGradient(Colour(0xff0a211f),0,121,Colour(0xff173731),0,370,false));
    g.fillRoundedRectangle(screen.reduced(5),7);
    auto& p=score.line[t];
    Colour channel=p.voice?amber:lime;
    dot(381,142,4.7f,playing?amber:green.withAlpha(.5f));
    text({395,128,280,28},playing?"GEN ON   /   ON AIR":"GEN READY   /   STOPPED",15,playing?amber:green,L,2);
    text({707,128,349,28},"TAKE "+String(take).paddedLeft('0',3)+"      TURN "+String(t+1)+" / 8",15,green,Rt,2);
    text({375,149,445,49},names[style],34,ivory);
    String who=style==Bulletin?"RADIO  1936":style==Newsreel?"FILM  1937":String(p.voice?"B  /  ":"A  /  ")+(p.question?"QUESTION ?":"STATEMENT .");
    text({806,153,250,42},who,17,channel,Rt,2);
    text({377,191,680,27},captions[style],16,Colour(0xffd4e4cd),L,0);
    constexpr float sx=379,sy=229,sw=674,sh=72;
    for(int z=0;z<=16;z++){float x=sx+sw*z/16;stroke(x,sy,x,sy+sh,green.withAlpha(z%4?.10f:.33f));}
    for(int z=0;z<4;++z)stroke(sx,sy+z*24,sx+sw,sy+z*24,green.withAlpha(.14f));
    for(int i=0;i<p.count;++i){
        auto& v=p.note[i];
        float f=notePitch(v,p.voice,style,t,values[0]*.01f,values[1]*.01f);
        float yy=std::clamp(280-(f-(p.voice&&style!=Newsreel?55.f:46.f))*2.43f,sy+10,sy+sh-8);
        float x=sx+sw*v.begin,w=std::max(3.f,sw*v.len-2.f),h=2+v.force*4.4f;
        bool now=playing&&v.begin<=prog&&prog<v.begin+v.len;
        Colour print=now?ivory:channel.withAlpha(v.word?.78f:1.f);
        float delta=std::clamp(-v.bend*values[1]*.028f,-11.f,11.f);
        Path q;q.startNewSubPath(x,yy);q.quadraticTo(x+w*.58f,yy-3,x+w,yy+delta);
        g.setColour(print);g.strokePath(q,PathStrokeType(h,PathStrokeType::curved,PathStrokeType::rounded));
    }
    if(playing)stroke(sx+sw*prog,sy-1,sx+sw*prog,sy+sh+2,ivory,1.5f);
    for(int i=0;i<8;++i){
        bool sel=t==i;
        R r{377.f+85.5f*i,320,78,32};
        Colour tint=score.line[i].voice?amber:lime;
        fill(r,sel?tint:tint.withAlpha(.1f),3.5f);
        text(r,style<Mirror?String("0")+String(i+1):String(score.line[i].voice?"B":"A")+(score.line[i].question?"  ?":"  ."),16,sel?dark:tint,C,2);
    }
    const char* dials[]={"HEAT","INFLECTION","RADIO"};
    for(int i=0;i<3;++i){
        auto rect=shape(i+Knob);float cx=rect.getCentreX(),cy=466;
        const double sweep=2.36,ang=-sweep+2*sweep*values[i]*.01;
        auto rad=[&](double v,double r){return Point<float>(cx+float(std::sin(v)*r),cy-float(std::cos(v)*r));};
        for(int j=0;j<21;++j){
            double f=-sweep+j*sweep*.1;
            auto p1=rad(f,j%5?55:53),p2=rad(f,61);
            stroke(p1.x,p1.y,p2.x,p2.y,f<=ang?persimmon:iron.withAlpha(.58f),j%5?1.4f:2.7f);
        }
        dot(cx,cy+4,48,ink.withAlpha(.22f));
        dot(cx,cy,47,ink);
        g.setGradientFill(ColourGradient(Colour(0xff596760),cx-20,cy-43,Colour(0xff152422),cx+12,cy+38,false));
        g.fillEllipse(cx-44,cy-44,88,88);dot(cx,cy,35,Colour(0xff21302d));
        if(hover==Knob+i||drag==i){g.setColour(persimmon);g.drawEllipse(cx-48,cy-48,96,96,1.8f);}
        auto mark=rad(ang,31),tip=rad(ang,44);
        stroke(mark.x,mark.y,tip.x,tip.y,Colour(0xffff9766),4.8f);
        text({cx-34,cy-22,68,44},String(values[i]),25,ivory,C,2);
        text({cx-104,520,208,32},dials[i],17,ink,C,1,.085f);
        if(i==0&&style==Debate)text({cx+56,445,62,44},String(int(std::round(intensity(style,t,values[0]*.01f)*100)))+"%",15,persimmon,C,2);
    }
    ruler(565);
    const char* transport[]={"PLAY","STOP","NEW TAKE","SAVE WAV"};
    for(int j=Play;j<=Export;++j){
        auto r=shape(j);
        emboss(r,j==Play?(playing?Colour(0xffab3518):persimmon):hover==j?Colours::white:ivory,j==Play);
        auto fg=j==Play?ivory:ink;
        if(j==Play){Path q;q.addTriangle(60,613,60,631,75,622);g.setColour(fg);g.fillPath(q);}
        if(j==Stop)fill({193,615,14,14},fg,1);
        text(r.translated(j<=Stop?12.f:0.f,0),transport[j-Play],18,fg,C,1,.025f);
    }
    for(int j=3;j<5;++j){
        auto r=shape(j+Knob);auto x=r.getCentreX();
        fill(r,ink,6);
        text({r.getX(),r.getY(),42,60},"-",29,lime,C,2);text({r.getRight()-42,r.getY(),42,60},"+",25,lime,C,2);
        text({x-58,594,116,21},j==3?"BPM":"LEVEL",13.5f,green,C,2);
        text({x-58,611,116,40},String(values[j]),27,ivory,C,2);
    }
    String tip="Space plays or stops    /    1-5 choose a preset    /    N makes a new take    /    Drag a dial vertically";
    if(hover>=0&&hover<5)tip="Choose "+String(names[hover])+". Each preset starts at take 023 with its own tone settings.";
    if(hover==Export)tip="Save all eight turns as a new stereo WAV using the current settings.";
    if(hover==New)tip="Generate a fresh eight-turn loop. Select the preset again to recall take 023.";
    if(hover==Audio)tip="Choose a stereo Windows output. Changing output stops playback.";
    if(hover==10)tip=style==Debate?"Heat controls how far the argument climbs. The percentage shows the current intensity.":"Heat raises pitch and sharpens the attack. At high values some syllables split in two.";
    if(hover==11)tip="Inflection moves between stepped notes and sliding speech contours.";
    if(hover==12)tip="Radio blends the dry voice with the narrower sound of a vintage receiver.";
    if(hover>=13)tip="Click minus or plus, drag vertically or use the mouse wheel.";
    if(!testing&&!device.ok())tip=device.error()+"  Click Audio to retry.";
    if(info.isNotEmpty())tip=info;
    text({38,667,952,26},tip,15,iron,L,0);text({990,667,92,26},"v0.0.1",14,iron,Rt,2);
}
int Panel::checks(const File& dir){
    if(dir.createDirectory().failed())return 2;
    String log;int failed=0;
    auto test=[&](bool ok,const String& title){log<<(ok?"PASS ":"FAIL ")<<title<<"\n";if(!ok)++failed;};
    // Drive the real output entry without opening the listener's sound card.
    {
        auto audio=std::make_unique<Output>();auto& x=*audio;
        float a[256]{},b[256]{};float* pair[]{a,b};
        x.sampleRate=48000;x.accepting.store(true);x.publish(compose(0,23));
        x.control(false,120,32,75,80,55);
        auto push=[&](){x.audioDeviceIOCallbackWithContext(nullptr,0,pair,2,256,{});};
        auto silent=[&](){for(int j=0;j<256;++j)if(a[j]!=0||b[j]!=0)return false;return true;};
        push();test(silent(),"Output starts silent");
        x.control(true,120,32,75,80,55);
        float maxLevel=0;
        for(int i=0;i<396;++i){push();maxLevel=std::max(maxLevel,x.peak());}
        test(maxLevel>.01f&&maxLevel<.8f&&x.turn()==1,"Published score reaches callback and starts turn 2");
        x.publish(compose(3,10));x.publish(compose(1,11));x.publish(compose(4,12));push();
        test(x.scores[x.readSlot].seed==12&&x.turn()==0,"Latest of three offered scores restarts the phrase");
        x.control(false,120,40,65,58,50);push();push();push();
        test(silent()&&x.progress()==0,"Output fades and stops");
        x.control(true,120,40,65,58,50);
        for(int i=0;i<33;++i)push();
        x.audioDeviceStopped();push();
        test(x.lost.load()&&silent(),"Loss silences subsequent callbacks");
        x.close();push();test(silent(),"Closed output stays silent");
    }
    auto p=std::make_unique<Panel>(true);
    auto press=[&](float x,float y){p->action(p->at({x,y}));};
    auto shot=[&](String n){
        auto im=p->createComponentSnapshot(p->getLocalBounds(),true,1.f);
        PNGImageFormat png;
        FileOutputStream out(dir.getChildFile(n+".png"));
        out.setPosition(0);out.truncate();
        test(out.openedOk()&&png.writeImageToStream(im,out),"Snapshot "+n);
    };
    test(!p->playing&&p->take==23&&p->style==0,"Starts stopped on Pre-war News");
    shot("Pre-war-News");
    auto f=dir.getChildFile("News.wav");
    test(saveWave(f,p->score,120,32,75,80,55)&&f.getSize()==3072044,"One stereo 16-second file");
    MemoryBlock reference;f.loadFileAsData(reference);
    test(!saveWave(f,p->score,120,65,56,70,0),"Refuse to replace an existing file");
    MemoryBlock compare;f.loadFileAsData(compare);test(reference==compare,"Existing file intact");
    press(81,620);test(p->playing,"Play");
    for(int id=0;id<5;++id){
        auto pt=shape(id).getCentre();press(pt.x,pt.y);
        test(p->style==id&&p->take==23&&p->values[0]==defaults[id][0]&&p->values[2]==defaults[id][2],"Recall "+String(names[id]));
        p->testTurn=3;p->testProgress=.56f;
        if(id==2)shot("Mirror");if(id==4)shot("Debate");
        press(395,611);test(p->take==24&&p->score.seed==24&&p->playing,"New take during playback");
    }
    press(205,620);test(!p->playing,"Stop");
    p->keyPressed(KeyPress('1'));p->keyPressed(KeyPress('N'));test(p->style==0&&p->take==24,"Preset and take by keyboard");
    p->keyPressed(KeyPress(KeyPress::spaceKey));test(p->playing,"Space");
    p->keyPressed(KeyPress(KeyPress::escapeKey));test(!p->playing,"Escape");
    p->adjust(3,192);p->adjust(4,-3);test(p->values[3]==180&&p->values[4]==0,"Bounded BPM and level");
    for(int i=0;i<15;++i)test(p->at(shape(i).getCentre())==i,"Hit region "+String(i));
    p->setSize(773,492);p->choose(1);shot("Compact");
    p->setSize(1680,1065);p->choose(3);shot("Large");
    log<<"Failures "<<failed<<"\n";
    if(!dir.getChildFile("checks.txt").replaceWithText(log))return 2;
    return failed?1:0;
}
}
