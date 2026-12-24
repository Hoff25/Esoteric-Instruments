#include "Processor.h"
namespace inter {
namespace {
using Box=Rectangle<int>;
const Colour bg(0xff111618),panel(0xff1a2225),ink(0xfff0f3ea),sub(0xffa5b4b6),
        grid(0xff314045),aqua(0xff6ae3d5),amber(0xffffb16e),accent(0xffd0ed91);
Font font(float size,bool bold=false){return Font(FontOptions("Segoe UI",size,bold?Font::bold:Font::plain));}
void text(Graphics& g,Box box,String label,float size,Colour colour=ink,int align=Justification::centredLeft,bool bold=false){
    g.setColour(colour);g.setFont(font(size,bold));
    g.drawFittedText(label,box,Justification(align),1,.86f);
}
void plate(Graphics& g,Box b,Colour colour=panel,float r=7){
    g.setColour(colour);g.fillRoundedRectangle(b.toFloat(),r);
}
struct Dial final:Component,SettableTooltipClient{
    Processor& p;int i;Colour colour;
    TextEditor entry;bool grabbed=false,relative=false;
    float start=0;
    Dial(Processor& pr,int id):p(pr),i(id),colour(i==DryA?aqua:i==DryB?amber:accent){
        setName(spec[i].name);setWantsKeyboardFocus(true);
        setTooltip("Drag the line, click a number to type, or scroll. Shift for fine changes. Double-click to reset.");
        addChildComponent(entry);
        entry.setJustification(Justification::centredRight);entry.setInputRestrictions(10,"+-.0123456789");
        entry.setColour(TextEditor::backgroundColourId,bg);
        entry.setColour(TextEditor::focusedOutlineColourId,colour);
        entry.onReturnKey=[this]{commit();};
        entry.onEscapeKey=[this]{entry.setVisible(false);grabKeyboardFocus();};
        entry.onFocusLost=[this]{if(!entry.hasKeyboardFocus(false))commit();};
    }
    ~Dial() override {if(grabbed)p.param[i]->endChangeGesture();}
    void commit(){
        if(!entry.isVisible())return;
        auto s=entry.getText().trim();
        float val=0;
        if(!s.isEmpty()&&std::sscanf(s.toRawUTF8(),"%f",&val)==1)
            p.change(i,std::clamp(val,spec[i].lo,spec[i].hi));
        entry.setVisible(false);repaint();
    }
    void paint(Graphics& g)override{
        float v=p.value(i);auto b=getLocalBounds();
        auto top=b.removeFromTop(23);
        text(g,top.removeFromLeft(getWidth()-79),spec[i].name,15,ink);
        text(g,top,spec[i].lo==-90&&v<=-90?String("Off"):String(v,1)+spec[i].unit,15,colour,Justification::centredRight,true);
        int half=b.getCentreY();int x=4+roundToInt(p.param[i]->getValue()*(getWidth()-8));
        plate(g,{0,half-2,getWidth(),4},grid,2);plate(g,{0,half-2,x,4},colour,2);
        g.setColour(colour);g.fillEllipse(float(x-4),float(half-4),8,8);
        if(hasKeyboardFocus(false)){g.setColour(sub);g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),3,1);}
    }
    void mouseMove(const MouseEvent& e)override{setMouseCursor(e.y<24&&e.x>getWidth()-80?MouseCursor::IBeamCursor:MouseCursor::LeftRightResizeCursor);}
    void mouseDown(const MouseEvent& e)override{
        if(e.mods.isCtrlDown()||e.getNumberOfClicks()>1){p.change(i,spec[i].initial);return;}
        if(e.y<24&&e.x>getWidth()-80){
            entry.setBounds(getWidth()-80,0,80,24);
            entry.setText(String(p.value(i),1));entry.setVisible(true);entry.grabKeyboardFocus();entry.selectAll();return;
        }
        relative=e.mods.isShiftDown();start=p.param[i]->getValue();
        p.param[i]->beginChangeGesture();grabbed=true;mouseDrag(e);
    }
    void mouseDrag(const MouseEvent& e)override{
        if(grabbed){
            float f=relative?start+e.getDistanceFromDragStartX()/(getWidth()*8.f):(e.x-4.f)/(getWidth()-8);
            p.param[i]->setValueNotifyingHost(std::clamp(f,0.f,1.f));repaint();
        }
    }
    void mouseUp(const MouseEvent&)override{if(grabbed)p.param[i]->endChangeGesture();grabbed=false;}
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& d)override{
        if(d.deltaY)p.change(i,p.value(i)+(d.deltaY>0?1:-1)*(e.mods.isShiftDown()?.1f:1.f));
    }
    bool keyPressed(const KeyPress& k)override{
        if(k==KeyPress::leftKey||k==KeyPress::rightKey){
            p.change(i,p.value(i)+(k==KeyPress::leftKey?-1.f:1.f));return true;
        }
        return false;
    }
};
class Pad final:public Component,public SettableTooltipClient {
    Processor& p;bool moving=false;
    Rectangle<float> field()const{return getLocalBounds().reduced(27,25).toFloat();}
public:
    explicit Pad(Processor& pr):p(pr){
        setName("Morph pad");setMouseCursor(MouseCursor::CrosshairCursor);
        setTooltip("Up transforms the left A into B, or the right B into A. Across blends the two directions. Double-click to centre both.");
    }
    ~Pad()override{end();}
    void paint(Graphics& g)override{
        auto b=getLocalBounds();auto f=field();
        plate(g,b,Colour(0xff10181b));
        auto pos=f.getRelativePoint(p.value(X)*.01f,1-p.value(Y)*.01f);
        g.setGradientFill(ColourGradient(aqua.withAlpha(.11f),f.getBottomLeft(),amber.withAlpha(.06f),f.getTopLeft(),false));g.fillRect(f);
        for(int i=0;i<4;i++){
            int x=(i&1)?b.getRight()-27:0,y=i>=2?getHeight()-31:0;
            bool a=i==1||i==2;
            text(g,{x,y,27,30},a?"A":"B",20,a?aqua:amber,Justification::centred,true);
        }
        g.setColour(grid);g.drawRect(f,1);
        for(int j=1;j<16;++j){
            auto xy=f.getRelativePoint(j/16.f,j/16.f);
            if(j%4==0){
                g.setColour(grid);g.drawHorizontalLine(int(xy.y),f.getX(),f.getRight());g.drawVerticalLine(int(xy.x),f.getY(),f.getBottom());
            }
            for(int i=1;i<16;++i){
                auto pt=f.getRelativePoint(i/16.f,j/16.f);
                g.setColour(sub.withAlpha(.38f));g.fillEllipse(pt.x-1,pt.y-1,2,2);
            }
        }
        // Display the two directions and how far the current handle is from each.
        text(g,{40,1,getWidth()-80,23},"CROSSFADE",13,sub,Justification::centred,true);
        text(g,{40,getHeight()-25,getWidth()-80,24},"A  to  B                            B  to  A",14,sub,Justification::centred,true);
        g.setColour(accent.withAlpha(.6f));
        g.drawLine(pos.x,f.getY(),pos.x,f.getBottom());g.drawLine(f.getX(),pos.y,f.getRight(),pos.y);
        g.setColour(accent.withAlpha(.16f));g.fillEllipse(pos.x-17,pos.y-17,34,34);
        g.setColour(accent);g.drawEllipse(pos.x-12,pos.y-12,24,24,1.3f);g.fillEllipse(pos.x-5,pos.y-5,10,10);
    }
    void mouseDown(const MouseEvent& e)override{
        if(e.getNumberOfClicks()>1){p.change(X,50);p.change(Y,50);return;}
        if(e.mods.isCtrlDown()){p.change(X,spec[X].initial);p.change(Y,spec[Y].initial);return;}
        if(e.y<22&&e.x>50&&e.x<getWidth()-50){p.change(X,50);return;}
        p.param[X]->beginChangeGesture();p.param[Y]->beginChangeGesture();moving=true;mouseDrag(e);
    }
    void mouseDrag(const MouseEvent& e)override{
        if(!moving)return;
        auto f=field();p.change(X,100*(e.x-f.getX())/f.getWidth(),false);
        p.change(Y,100*(f.getBottom()-e.y)/f.getHeight(),false);repaint();
    }
    void end(){if(moving){p.param[X]->endChangeGesture();p.param[Y]->endChangeGesture();moving=false;}}
    void mouseUp(const MouseEvent&)override{end();}
};
struct Theme:LookAndFeel_V4{
    Theme(){
        setColour(TextButton::buttonColourId,Colour(0xff283439));
        setColour(TextButton::buttonOnColourId,accent);
        setColour(TextButton::textColourOffId,ink);
        setColour(TextButton::textColourOnId,bg);
        setColour(ComboBox::backgroundColourId,Colour(0xff273236));
        setColour(ComboBox::outlineColourId,grid);
        setColour(PopupMenu::backgroundColourId,panel);
        setColour(PopupMenu::textColourId,ink);
        setColour(PopupMenu::highlightedBackgroundColourId,grid);
    }
    Font getTextButtonFont(TextButton&,int)override{return font(14,true);}
    Font getComboBoxFont(ComboBox&)override{return font(16);}
    void drawButtonBackground(Graphics& g,Button& b,const Colour& c,bool hover,bool pressed)override{
        plate(g,b.getLocalBounds(),c.brighter(pressed?.22f:hover?.12f:0.f),5);
    }
};
struct Editor final:AudioProcessorEditor,private Timer {
    Processor& p;
    Theme theme;
    Pad pad;
    TextButton result[4],align,split,help,midi,preset,save,prev,next,cx,cy;
    ComboBox algorithm;
    std::array<std::unique_ptr<Dial>,Count> dial;
    std::unique_ptr<TooltipWindow> tips;
    std::unique_ptr<FileChooser> file;
    float level[6]{};
    String notice;int remaining=0;

    void say(String s){notice=s;remaining=140;}
    void button(TextButton& b,Box r,String label,std::function<void()> fn){
        addAndMakeVisible(b);b.setBounds(r);b.setButtonText(label);b.onClick=std::move(fn);
    }
    void slider(int i,int x,int y,int w){dial[i]=std::make_unique<Dial>(p,i);addAndMakeVisible(*dial[i]);dial[i]->setBounds(x,y,w,42);}
    Editor(Processor& pr):AudioProcessorEditor(pr),p(pr),pad(pr){
        setLookAndFeel(&theme);setSize(1000,572);setOpaque(true);
        tips=std::make_unique<TooltipWindow>(this,950);
        button(prev,{288,16,30,30},"<",[this]{step(-1);});button(next,{552,16,30,30},">",[this]{step(1);});
        button(preset,{324,16,222,30},"Initial",[this]{bank();});
        button(save,{588,16,67,30},"Save",[this]{choose(true);});
        button(midi,{784,16,89,30},"MIDI",[this]{midiMenu();});
        button(help,{880,16,100,30},"Routing ?",[this]{guide();});
        addAndMakeVisible(algorithm);algorithm.setBounds(33,111,205,36);
        algorithm.addItemList(algorithms(),1);
        algorithm.onChange=[this]{p.change(Mode,float(algorithm.getSelectedId()-1));};
        slider(Sense,33,164,205);slider(Detail,33,222,205);slider(Formant,33,280,205);
        button(split,{33,480,100,30},"Dual mono",[this]{p.change(Split,1-p.value(Split));});
        split.setTooltip("Use A left and A right as separate mono inputs. Ignores B.");
        button(align,{139,480,99,30},"Align A",[this]{p.change(Align,1-p.value(Align));});
        align.setTooltip("Delay A by the algorithm latency. Leave off if inputs already arrive together.");
        addAndMakeVisible(pad);pad.setBounds(282,110,436,327);
        button(cx,{281,488,201,23},"Centre X",[this]{p.change(X,50);});
        button(cy,{516,488,201,23},"Centre Y",[this]{p.change(Y,50);});
        slider(X,283,441,199);slider(Y,517,441,199);
        for(int i=0;i<4;i++)button(result[i],{766+(i%2)*104,104+36*(i/2),98,29},monitors()[i],[this,i]{p.change(Monitor,p.value(Monitor)==i?0.f:float(i));});
        slider(Wet,767,179,201);slider(DryA,767,225,201);slider(DryB,767,271,201);
        slider(Size,767,363,201);slider(Room,767,414,201);slider(Damp,767,465,201);
        slider(Master,764,526,160);
        timerCallback();startTimerHz(30);
    }
    ~Editor()override{stopTimer();tips.reset();setLookAndFeel(nullptr);}
    void timerCallback()override{
        const ScopedTryLock guard(p.stateLock);
        if(!guard.isLocked())return;
        preset.setButtonText(p.title+(p.modified()?"  *":"")+"    +");
        algorithm.setSelectedId(int(p.value(Mode))+1,dontSendNotification);
        for(int i=0;i<4;i++)result[i].setToggleState(p.value(Monitor)==i,dontSendNotification);
        for(int i=0;i<6;i++)level[i]=std::max(level[i]*.87f,p.meters[i].exchange(0));
        split.setToggleState(p.value(Split)>.5f,dontSendNotification);
        align.setToggleState(p.value(Align)>.5f,dontSendNotification);
        if(remaining>0)--remaining;
        repaint();
    }
    void meter(Graphics& g,int index,int x,int y,int w,Colour colour){
        for(int i=0;i<2;++i){
            float v=level[index+i];int fill=roundToInt(w*std::clamp(1+Decibels::gainToDecibels(v)/54.f,0.f,1.f));
            plate(g,{x,y+6*i,w,4},grid,2);
            if(fill>0)plate(g,{x,y+6*i,fill,4},v>=1?Colours::salmon:colour,2);
        }
    }
    void paint(Graphics& g)override{
        g.fillAll(bg);
        for(int i=0;i<5;i++){
            int h=9+int(21*std::sin(.78*i));
            plate(g,{20+i*6,31-h/2,4,h},i<3?aqua:amber,2);
        }
        text(g,{60,7,210,29},"ALCHEMIST",24,ink,Justification::centredLeft,true);
        text(g,{61,32,214,21},"ESOTERIC INSTRUMENTS",12,sub);
        plate(g,{16,65,239,276});plate(g,{16,351,239,174});
        plate(g,{265,65,470,460});plate(g,{745,65,239,258});plate(g,{745,333,239,192});
        auto section=[&](int x,int y,String s){text(g,{x,y,210,23},s,14,sub,Justification::centredLeft,true);};
        if(p.hostCheck.active())text(g,{660,16,120,30},"I/O check active",14,amber,Justification::centred,true);
        section(33,77,"01    PROCESS");section(33,361,"INPUTS");
        section(282,77,"02    MORPH PAD");section(767,77,"03    MIXER");section(767,339,"REVERB");
        text(g,{486,77,230,23},monitors()[int(p.value(Monitor))].toUpperCase(),14,accent,Justification::centredRight,true);
        for(int i=0;i<2;i++){
            int y=392+38*i;auto col=i?amber:aqua;
            String name=p.value(Split)>.5f?(i?"Right":"Left"):p.desk?(i?"Source B":"Source A"):(i?"Sidechain":"Main input");
            text(g,{34,y,120,21},(i?"B    ":"A    ")+name,15,col,Justification::centredLeft,true);
            if(i==1&&!p.hasB)text(g,{129,y,109,21},"No input",13,amber,Justification::centredRight);
            meter(g,i*2,34,y+22,203,col);
        }
        int learn=p.learn.load();
        String status=learn>=0?"MIDI learn   /   Move a controller for "+String(spec[learn].name)+"    /    MIDI to cancel":
            remaining?notice:!p.hasB?(p.desk?"Choose a B source above or split A with Dual mono.":"Connect track B in the host sidechain selector or use Dual mono."):
            std::max(level[2],level[3])<.00001f?"B is quiet. Check Solo B and input routing.":"Click a value to type. Shift-drag for precision. Double-click a slider to reset.";
        text(g,{21,534,564,25},status,14,learn>=0?accent:sub);
        text(g,{588,534,149,25},String(p.latency.load())+" samples",14,sub,Justification::centredRight);
        meter(g,4,935,547,45,accent);
    }
    void guide(){
        PopupMenu m;
        m.addSectionHeader("TWO SOURCES    /    ONE STEREO OUTPUT");
        if(p.desk){
            m.addItem(1,"Load A and B or select device inputs. Use Play both for files.",false);
            m.addItem(2,"Enable input monitoring only after checking your output level.",false);
        }else{
            m.addItem(1,"Live   /   Insert on A. Enable Sidechain and choose B under Audio From.",false);
            m.addItem(2,"Bitwig   /   Use the sidechain icon on the device and choose B.",false);
        }
        m.addItem(3,"Dual mono uses A left and right instead. Align A delays A by one engine latency.",false);
        m.addItem(4,"Check Solo A and Solo B. Return to Result to hear the processing.",false);
        m.addSeparator();m.addSectionHeader("PAD");
        m.addItem(5,"Start bottom left on A. Go up to turn A into B. The right edge reverses direction.",false);
        m.addItem(6,"Move across to blend directions. At the bottom you hear a plain crossfade.",false);
        m.addItem(7,"Classic favours tone. Interweave retains features. Tight follows attacks. LL reduces delay.",false);
        m.addItem(8,"Complexity controls detail. Amp Sense balances features. Formants shift tone colour.",false);
        m.addItem(9,"Solo skips the room. Bypass returns A. For MIDI learn, choose MIDI then a control.",false);
        m.addSeparator();m.addItem(10,"Tooltips",true,bool(tips));
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(&help),[safe=SafePointer<Editor>(this)](int id){
            if(safe&&id==10){if(safe->tips)safe->tips.reset();else safe->tips=std::make_unique<TooltipWindow>(safe.getComponent(),950);}
        });
    }
    void midiMenu(){
        if(p.learn.load()>=0){p.learn=-1;say("Learn cancelled");return;}
        PopupMenu m;m.addSectionHeader("MIDI LEARN    /    Choose a parameter, then move a CC");
        for(int i=0;i<Count;i++){
            PopupMenu subMenu;int base=10*(i+1);
            subMenu.addItem(base+1,"Learn  /  Linear");subMenu.addItem(base+2,"Learn  /  Slow start");
            subMenu.addItem(base+3,"Learn  /  Fast start");subMenu.addItem(base+4,"Clear mapping");
            int cc=p.mapping[i].load();
            m.addSubMenu(String(spec[i].name)+(cc<0?"":"    CC "+String(cc)),subMenu);
        }
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(&midi),[safe=SafePointer<Editor>(this)](int id){
            if(!safe||!id)return;int i=id/10-1;
            if(id%10==4)safe->p.mapping[i]=-1;else {safe->p.curve[i]=id%10-1;safe->p.learn=i;}
        });
    }
    Array<File> users;
    void list(){users=Processor::presets().findChildFiles(File::findFiles,false,"*.interform");users.sort();}
    void recall(File f){
        const ScopedLock l(p.stateLock);
        if(p.load(XmlDocument::parse(f).get(),false))p.remember(f.getFileNameWithoutExtension());else say("Invalid preset. Current settings kept.");
    }
    void step(int direction){
        list();int i=algorithms().indexOf(p.title);if(i<0)i=0;
        for(int j=0;j<users.size();j++)if(users[j].getFileNameWithoutExtension()==p.title)i=5+j;
        i=(i+direction+5+users.size())%(5+users.size());
        if(i<5)p.factory(i);else recall(users[i-5]);
    }
    void choose(bool writing){
        File dir=Processor::presets();
        if(writing&&dir.createDirectory().failed()){say("Cannot create the preset folder.");return;}
        file=std::make_unique<FileChooser>(writing?"Save shared preset":"Load shared preset",dir,"*.interform");
        int flags=FileBrowserComponent::canSelectFiles|(writing?FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode);
        file->launchAsync(flags,[safe=SafePointer<Editor>(this),writing](const FileChooser& c){
            auto f=c.getResult();if(!safe||f==File{})return;
            if(!writing){safe->recall(f);return;}
            f=f.withFileExtension("interform");auto xml=safe->p.save(false);
            xml->setAttribute("name",f.getFileNameWithoutExtension());
            if(xml->writeTo(f))safe->p.remember(f.getFileNameWithoutExtension());else safe->say("Could not save preset.");
        });
    }
    void bank(){
        list();PopupMenu m;m.addSectionHeader("FACTORY");
        for(int i=0;i<5;i++)m.addItem(i+1,algorithms()[i]);
        m.addSectionHeader("USER");
        for(int i=0;i<users.size();i++)m.addItem(101+i,users[i].getFileNameWithoutExtension());
        m.addItem(10,"Open preset...");m.addSeparator();m.addItem(11,"Make current settings the default");m.addItem(12,"Restore factory default");
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(&preset),[safe=SafePointer<Editor>(this)](int id){
            if(!safe||!id)return;
            if(id<=5)safe->p.factory(id-1);
            if(id>=101&&id-101<safe->users.size())safe->recall(safe->users[id-101]);
            if(id==10)safe->choose(false);
            if(id==11||id==12){
                if(id==12)safe->p.factory(0);
                File f=Processor::defaults();
                safe->say(f.getParentDirectory().createDirectory().wasOk()&&safe->p.save(false)->writeTo(f)?"Default stored.":"Could not store default.");
            }
        });
    }
};
}
AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
}
