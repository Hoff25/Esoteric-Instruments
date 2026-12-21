// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Output.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <algorithm>
namespace callsign {
using namespace juce;
using R=Rectangle<float>;
constexpr const char* names[]={"Pre-war News","Cinema Newsreel","Mirror","Small Talk","Debate"};
constexpr const char* captions[]={
    "Prague, 1936    /    A recurring headline opens each pair of phrases.",
    "US newsreel, 1937    /    A low, emphatic voice with short pauses.",
    "A states two ideas. B swaps their order and ends on a question.",
    "Two voices take short turns and leave room for a breath.",
    "Each voice picks up the last three sounds. Heat builds over eight turns."
};
constexpr int defaults[][3]={{32,75,80},{43,68,71},{35,85,22},{27,75,32},{85,82,28}};
bool storeFresh(const File&,const void*,size_t);
static bool saveWave(const File& file,const Score& s,int bpm,int heat,int inf,int radio,int gain){
    // Called only on the message thread, using an independent offline instance.
    if(file.exists()||!file.getParentDirectory().isDirectory())return false;
    constexpr int rate=48000;
    const int frames=int(std::round(240.*Turns*rate/bpm));
    auto e=std::make_unique<Engine>();e->prepare(rate);e->setScore(s);e->control(true,bpm,heat,inf,radio,gain);
    MemoryOutputStream stream(size_t(44+4*frames));
    stream.write("RIFF",4);stream.writeInt(36+4*frames);stream.write("WAVEfmt ",8);stream.writeInt(16);
    stream.writeShort(1);stream.writeShort(2);stream.writeInt(rate);stream.writeInt(rate*4);stream.writeShort(4);
    stream.writeShort(16);stream.write("data",4);stream.writeInt(frames*4);
    float l[512],r[512];
    for(int j=0;j<frames;j+=512){
        int n=std::min(frames-j,512);e->render(l,r,n);
        for(int k=0;k<n;++k){
            float taper=std::min(1.f,(frames-j-k-1)/480.f);
            for(float q:{l[k],r[k]})stream.writeShort(short(std::lround(32767.f*taper*std::clamp(q,-1.f,1.f))));
        }
    }
    // Reserve a new path exclusively, including against a concurrent Save dialog.
    return storeFresh(file,stream.getData(),stream.getDataSize());
}

class Panel final:public Component,private Timer {
public:
    static constexpr int W=1120,H=710;
    explicit Panel(bool check):testing(check){
        setWantsKeyboardFocus(true);setSize(W,H);setOpaque(true);
        choose(0);
        if(!testing){device.open();startTimerHz(30);}
    }
    ~Panel() override{stopTimer();device.close();}
    static int checks(const File&);
private:
    const Colour ink{0xff172926},iron{0xff4b5851},paper{0xffe6e1d1},ivory{0xfffff8e6};
    const Colour persimmon{0xffc74923},dark{0xff0e2623},lime{0xffb7f5bd},green{0xff67cab3},amber{0xffffb57f};
    const Colour line{0xffb2b1a3};
    bool testing=false,playing=false;
    Output device;
    Score score{};
    int style=0,values[5]={32,75,80,120,55};
    unsigned take=23;
    int drag=-1,original=0,hover=-1,testTurn=0;
    float testProgress=0,origin=0,meter=0;
    String info;
    double until=0;
    std::unique_ptr<FileChooser> picker;
    static constexpr int Play=5,Stop=6,New=7,Export=8,Audio=9,Knob=10;
    static R shape(int id){
        if(id>=0&&id<5)return {38.f,float(id<2?143+id*62:309+(id-2)*62),277.f,53.f};
        if(id>=Knob&&id<=Knob+2)return {357.f+(id-Knob)*245.f,395,224,162};
        switch(id){
            case Play:return {38,592,126,60};case Stop:return {174,592,111,60};
            case New:return {295,592,155,60};case Export:return {460,592,145,60};
            case Audio:return {761,23,321,50};
            case Knob+3:return {642,592,202,60};case Knob+4:return {861,592,221,60};
            default:return {};
        }
    }
    float scale()const{return std::min(float(getWidth())/W,float(getHeight())/H);}
    Point<float> local(Point<float> p)const{auto k=scale();return {(p.x-(getWidth()-W*k)/2.f)/k,(p.y-(getHeight()-H*k)/2.f)/k};}
    int at(Point<float> p)const{for(int j=0;j<15;++j)if(shape(j).contains(p))return j;return -1;}
    void say(const String& t){info=t;until=Time::getMillisecondCounterHiRes()+4300;repaint();}
    void update(){device.control(playing,values[3],values[0],values[1],values[2],values[4]);repaint();}
    void generate(){score=compose(style,take);device.publish(score);testTurn=0;testProgress=0;update();}
    void choose(int id){style=id;take=23;for(int j=0;j<3;++j)values[j]=defaults[id][j];generate();}
    void play(bool on){
        if(on&&!testing&&!device.ok()){say("Choose a stereo output using Audio at the top right.");return;}
        playing=on;if(!on){testTurn=0;testProgress=0;meter=0;}
        update();
    }
    void timerCallback()override{
        device.tick();
        if(!device.ok()&&playing)play(false);
        meter=std::max(device.peak(),meter*.88f);
        if(playing||meter>.0005f)repaint();
        if(until&&Time::getMillisecondCounterHiRes()>until){info={};until=0;repaint();}
    }
    void outputMenu(){
        play(false);
        auto choices=device.devices();PopupMenu m;
        m.addItem(1,"Use system default");
        for(int i=0;i<choices.size();++i)m.addItem(2+i,choices[i],true,device.name()==choices[i]);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(this),[w=SafePointer<Panel>(this),choices](int n){
            if(!w||!n)return;
            if(w->device.open(n==1?String{}:choices[n-2]))w->say("Output ready. Press Play to start.");
            else w->say(w->device.error());
        });
    }
    void exportAudio(){
        if(picker)return;
        const auto snapshot=score;std::array<int,5> knobs{};std::copy(values,values+5,knobs.begin());
        String label=String("Callsign - ")+names[style]+" - "+String(take)+".wav";
        picker=std::make_unique<FileChooser>("Export this eight-turn performance to a new WAV",File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(label),"*.wav");
        picker->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles,
          [w=SafePointer<Panel>(this),knobs,snapshot](const FileChooser& fc){
              if(!w)return;
              File f=fc.getResult();w->picker.reset();if(f==File())return;
              if(!f.hasFileExtension("wav"))f=f.getSiblingFile(f.getFileName()+".wav");
              if(f.exists()){w->say("File exists. Export again with a new name.");return;}
              w->say(saveWave(f,snapshot,knobs[3],knobs[0],knobs[1],knobs[2],knobs[4])?"Saved "+f.getFileName()+"   /   48 kHz stereo":"Export failed. Choose an unused filename in a writable folder.");
          });
    }
    void action(int id){
        info={};until=0;
        if(id>=0&&id<5){choose(id);return;}
        switch(id){
            case Play:play(true);break;case Stop:play(false);break;
            case New:if(++take>99999)take=1;generate();say("New take ready. The same preset will keep its voice.");break;
            case Audio:outputMenu();break;case Export:exportAudio();break;
        }
    }
    void adjust(int j,int v){values[j]=j==3?std::clamp(v,72,180):std::clamp(v,0,100);update();}
    void mouseDown(const MouseEvent& e)override{
        grabKeyboardFocus();auto pt=local(e.position);int id=at(pt);drag=-1;
        if(id<Knob){action(id);return;}
        int k=id-Knob;auto r=shape(id);
        if(k>=3&&(pt.x<r.getX()+41||pt.x>r.getRight()-41)){
            adjust(k,values[k]+(pt.x<r.getCentreX()?-1:1));return;
        }
        drag=k;original=values[k];origin=pt.y;
    }
    void mouseUp(const MouseEvent&)override{drag=-1;}
    void mouseDrag(const MouseEvent& e)override{
        if(drag>=0)adjust(drag,original+int(std::round((origin-local(e.position).y)*(e.mods.isShiftDown()?.19f:.85f))));
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& d)override{
        int k=at(local(e.position))-Knob;if(k>=0&&d.deltaY!=0)adjust(k,values[k]+(d.deltaY>0?1:-1));
    }
    void mouseDoubleClick(const MouseEvent& e)override{
        int k=at(local(e.position))-Knob;if(k>=0&&k<3)adjust(k,defaults[style][k]);
    }
    void mouseMove(const MouseEvent& e)override{
        int id=at(local(e.position));if(id!=hover){hover=id;setMouseCursor(id>=Knob&&id<13?MouseCursor::UpDownResizeCursor:id<0?MouseCursor::NormalCursor:MouseCursor::PointingHandCursor);repaint();}
    }
    void mouseExit(const MouseEvent&)override{hover=-1;repaint();}
    bool keyPressed(const KeyPress& k)override{
        if(k.getModifiers().isAnyModifierKeyDown())return false;
        int code=k.getKeyCode();
        if(k==KeyPress::spaceKey)play(!playing);
        else if(k==KeyPress::escapeKey)play(false);
        else if(code>='1'&&code<='5')choose(code-'1');
        else if(code=='N')action(New);
        else return false;
        return true;
    }
    void paint(Graphics&)override;
};
}
