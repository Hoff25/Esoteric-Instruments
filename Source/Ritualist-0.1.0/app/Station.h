#pragma once
#include "Files.h"
#include "Player.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <deque>
#include <functional>
namespace stamp {
using namespace juce;
constexpr int W=1184,H=806,gridX=332,gridY=161,gapY=47;
using Rect=Rectangle<int>;
using Pt=Point<int>;
inline File home(){return File::getSpecialLocation(File::currentExecutableFile).getParentDirectory();}
inline int stepX(int i){return gridX+51*i+6*(i/4);}
inline int rowY(int i){return gridY+gapY*i;}
inline int whichRow(int y){return y<gridY||y>=rowY(rows)?-1:(y-gridY)/gapY;}
inline int whichStep(int x){
    if(x<gridX||x>1166)return -1;
    for(int i=1;i<width;i++)if(x<stepX(i)-2)return i-1;
    return 15;
}
inline String helpText(int i){
    static const char* text[]={
        "Drop a WAV on a row or click + to load one. Press 1 to 8 to hear the pads.",
        "Click empty squares to add hits. Drag along a row to paint. Right-drag erases.",
        "Shift-click for a louder accent. Click a lit step again to clear it. Ctrl+Z undoes a stroke.",
        "Space starts the loop. Tap in records pads 1 to 8 on the nearest step as it runs.",
        "Drop WAVs on rows to replace sounds. Hits stay in place. + opens a file.",
        "Drag the waveform ends to trim. Click a number to type or scroll over it. R flips the hit.",
        "Use + to add or restore a bar. Duplicate copies this bar to the end. Minus hides the last bar.",
        "Select a pad. Drop a loop on Lift rhythm to replace that row with its hits across all active bars.",
        "Cut keeps rests clear for Slicer. Spill lets tails cross steps and wrap to the start.",
        "In Slicer click Drums. Set A to 1/16 at this BPM. Drag the orange handle onto lane A.",
        "The B handle sends one trimmed hit. Set B to One hit in Slicer. Save keeps WAV links."
    };
    return text[i];
}
struct Station:Component,FileDragAndDropTarget,private Timer {
    struct Zone {Rect area;String key;};
    std::vector<Zone> zones;
    File bankDir=home().getChildFile("Samples");
    Bank bank=scan(bankDir);
    Kit kit=initial(bank);
    Loop rendered;
    int row=0,page=0,hoverRow=-1,drop=-1,guide=-1;
    bool playing=false,armed=false,building=false,dirty=false,dragStarted=false;
    int revision=1,ready=0,noticeTicks=0,flash=-1,flashTicks=0;
    float meter=0;
    String hover,status,press,document="Untitled";
    struct Snapshot {Kit kit;int page,row;String name;};
    std::deque<Snapshot> past,future;
    Player player;
    ThreadPool worker{1};
    std::unique_ptr<FileChooser> picker;
    std::vector<std::unique_ptr<TemporaryFile>> transfers;
    int lastSent=-1;File sent;
    TextEditor number;
    String field;
    Pt origin;
    int initialValue=0,lastCell=-1,stroke=0,paintRow=-1,trimEnd=0;
    bool moved=false;
    bool keys[rows]{};
    void focusLost(FocusChangeType)override{std::fill_n(keys,rows,false);}
    explicit Station(bool check=false):player(check){
        setOpaque(true);setSize(W,H);setWantsKeyboardFocus(true);
        addChildComponent(number);number.setInputRestrictions(6,"0123456789-");
        number.setJustification(Justification::centred);
        number.setColour(TextEditor::backgroundColourId,Colour(0xff171c20));
        number.setColour(TextEditor::textColourId,Colours::white);
        number.setColour(TextEditor::focusedOutlineColourId,Colour(0xffffad65));
        number.onReturnKey=[this]{finishNumber(true);};
        number.onEscapeKey=[this]{finishNumber(false);};
        number.onFocusLost=[this]{finishNumber(true);};
        renderNow();
        if(!check){player.open();startTimerHz(40);}
    }
    ~Station()override{
        stopTimer();number.onFocusLost=nullptr;player.close();worker.removeAllJobs(true,-1);
    }
    void say(String text){status=text;noticeTicks=125;repaint();}
    void publish(Loop next){
        rendered=std::move(next);ready=revision;
        if(!rendered.audio){stop();say("Render failed. Undo the last change.");return;}
        if(playing)player.loop.offer(rendered.audio,kit.bars,kit.bpm,true);
        repaint();
    }
    void renderNow(){publish(mix(kit));}
    void request(){
        if(building||ready==revision)return;
        building=true;
        worker.addJob([safe=SafePointer<Station>(this),k=kit,id=revision]{
            auto next=std::make_shared<Loop>();
            try{*next=mix(k);}catch(const std::exception&){}
            MessageManager::callAsync([safe,id,next]{
                if(!safe)return;
                auto& s=*safe.getComponent();s.building=false;
                if(id!=s.revision){s.request();return;}
                if(s.ready!=id)s.publish(std::move(*next));
            });
        });
    }
    void timerCallback()override{
        if(noticeTicks>0)--noticeTicks;
        if(flashTicks&&!--flashTicks)flash=-1;
        meter=std::max(meter*.86f,player.peak.exchange(0));
        if(!player.online&&playing)stop();
        request();repaint();
    }
    void stop(){
        playing=armed=false;player.loop.offer();player.pad.offer();flash=-1;
        repaint();
    }
    void play(){
        if(playing){stop();return;}
        if(!player.online){say("Click the device name below to choose a stereo output.");return;}
        if(ready!=revision||!rendered.audio)renderNow();
        player.pad.offer();player.loop.offer(rendered.audio,kit.bars,kit.bpm);playing=true;
        if(!rendered.hits&&!armed)say("The grid is empty. Paint hits or enable Tap in and play keys 1 to 8.");
    }
    void audition(int which,bool strong=false,bool tap=true){
        row=which;auto& t=kit.lane[row];
        if(!t.sample){say("Choose a sample with + or drop a WAV onto this row.");return;}
        if(!player.online){say("Select an output below to hear samples.");return;}
        auto audio=std::make_shared<Audio>(prepare(t));
        for(auto& f:*audio){float g=strong?1.f:.7f;f.l*=g;f.r*=g;}
        player.pad.offer(audio);flash=which;flashTicks=6;
        if(armed&&tap&&playing){
            int pos=std::max(0,player.loop.clock.load());
            int step=((pos+5000)/10000)%kit.steps();
            page=step/width;
            if(t.hit[step]!=(strong?2:1)){remember();t.hit[step]=strong?2:1;changed();}
        }
    }
    Snapshot snapshot()const{return {kit,page,row,document};}
    void remember(){
        if(past.size()>=32)past.pop_front();
        past.push_back(snapshot());future.clear();
    }
    void changed(){++revision;dirty=true;noticeTicks=0;repaint();}
    void undo(bool redo){
        auto& from=redo?future:past;auto& to=redo?past:future;
        if(from.empty())return;
        to.push_back(snapshot());auto& item=from.back();
        kit=item.kit;page=item.page;row=item.row;document=item.name;from.pop_back();
        player.pad.offer();changed();say(redo?"Redone.":"Undone.");
    }
    bool canSend()const{return ready==revision&&rendered.audio&&rendered.peak>0;}
    void replace(int which,const Array<File>& list);
    void session(const File& f);
    void choose(int what,bool closeAfter=false); // 0 sample, 1 open, 2 save, 3 export, 4 extract timing
    void importTiming(int which,const File&);
    void menu(int which);
    void deviceMenu();
    File prepareDrag(bool hit);
    void transfer(bool hit);
    String at(Pt p)const{for(auto it=zones.rbegin();it!=zones.rend();++it)if(it->area.contains(p))return it->key;return {};}
    bool isInterestedInFileDrag(const StringArray& f)override{
        return f.size()>0&&f.size()<=rows&&(f[0].endsWithIgnoreCase(".wav")||
             (f.size()==1&&File(f[0]).hasFileExtension("ritualist;stamp")));
    }
    void fileDragMove(const StringArray&,int x,int y)override{
        drop=whichRow(y);if(drop<0)drop=row;
        if(at({x,y})=="lift")drop=rows;
        repaint();
    }
    void fileDragExit(const StringArray&)override{drop=-1;repaint();}
    void filesDropped(const StringArray& files,int,int y)override;
    void paint(Graphics&)override;
    void mouseMove(const MouseEvent& e)override;
    void mouseExit(const MouseEvent&)override{hover.clear();hoverRow=-1;repaint();}
    void mouseDown(const MouseEvent&)override;
    void mouseDrag(const MouseEvent&)override;
    void mouseUp(const MouseEvent&)override;
    void mouseWheelMove(const MouseEvent&,const MouseWheelDetails&)override;
    bool keyPressed(const KeyPress&)override;
    bool keyStateChanged(bool)override;
    void action(const String&,bool shift);
    int value(const String&)const;
    void setValue(String,int);
    void startNumber(String);
    void finishNumber(bool);
};
}
