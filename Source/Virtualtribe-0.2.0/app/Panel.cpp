// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "SessionFile.h"
#include <algorithm>
#include <cmath>

namespace studio {
using namespace emx;
using namespace juce;
using WeakPanel=Component::SafePointer<Panel>;
Panel::Panel(Runtime& r,bool automatic):runtime(r){
    setOpaque(true);
    setWantsKeyboardFocus(true);
    saved=runtime.link.view().state.revision;
    setSize(designWidth,designHeight);
    if(automatic)startTimerHz(50);
}
Panel::~Panel(){stopTimer();}
float Panel::scale() const {
    return std::min(float(getWidth())/designWidth,float(getHeight())/designHeight);
}
bool Panel::dirty() const {
    return runtime.link.view().state.revision!=saved || runtime.link.pending();
}
void Panel::message(const String& t){
    info=t;messageUntil=Time::getMillisecondCounterHiRes()+3700;
}
void Panel::timerCallback(){
    runtime.tick();
    if(runtime.link.view().rejected!=seenRejects) {
        seenRejects=runtime.link.view().rejected;
        message("Action unavailable. Stop playback or finish your motion take.");
    }
    const auto& s=runtime.link.view().state;
    if(whenStopped && !s.playing && s.take==Idle && !runtime.link.pending()){
        auto f=std::move(whenStopped);whenStopped={};f();return;
    }
    repaint();
}
void Panel::submit(Command c){
    const auto& s=runtime.link.view().state;
    // A very fast switch can precede repaint. Never use the old editor's hit map on the other synth.
    const bool synthEdit=c.op==Op::Note||c.op==Op::Gate||c.op==Op::Cutoff||c.op==Op::Drive||c.op==Op::Resonance;
    if(synthEdit&&((part==Answer)!=(c.part==Answer)))return;
    if(part==Answer && (c.op==Op::Rec||c.op==Op::Motion)){message("Select S1 Bass for cutoff motion.");return;}
    if(c.op==Op::Rec && s.pending!=-1){message("Cancel the queued pattern before recording.");return;}
    if((c.op==Op::Motion || c.op==Op::Slot) && s.take!=Idle){message("Finish the cutoff take or click REC to cancel.");return;}
    if(c.op==Op::Tempo && s.playing){message("Stop before changing the tempo.");return;}
    if(!runtime.link.submit(c))message("Check Audio or stop before editing.");
}
void Panel::untilStopped(std::function<void()> action){
    finishDrag();
    runtime.tick();
    if(!runtime.link.view().state.playing && runtime.link.view().state.take==Idle && !runtime.link.pending()) {
        action();return;
    }
    whenStopped=std::move(action);
    submit({Op::Stop});
}
void Panel::requestClose(){
    if(confirming||chooser||whenStopped)return;
    untilStopped([this]{
        if(runtime.hasMark()){offerReport(true);return;}
        confirm([]{JUCEApplication::getInstance()->quit();});
    });
}
void Panel::mark(){
    if(runtime.hasMark()){
        if(runtime.link.view().state.playing || runtime.link.view().state.take!=Idle)
            message("First mark kept. Stop and click REPORT to save or discard it.");
        else offerReport(false);
        return;
    }
    if(runtime.mark())message("Marked. Keep playing. Stop and click REPORT to save the timing history.");
    else message("No timing history yet. Check Audio and try again.");
}
void Panel::offerReport(bool quitting){
    if(!runtime.hasMark())return;
    confirming=true;
    AlertWindow::showYesNoCancelBox(MessageBoxIconType::QuestionIcon,"Save audio timing report?",
        "The report contains device and timing details, pattern steps and control activity. No audio is recorded.",
        "Save report","Discard","Cancel",this,
        ModalCallbackFunction::create([w=WeakPanel(this),quitting](int choice){
            if(!w)return;
            w->confirming=false;
            if(choice==1)w->saveReport(quitting);
            if(choice==2){
                w->runtime.discardMark();
                w->message("Mark discarded.");
                if(quitting)w->requestClose();
            }
        }));
}
bool Panel::writeReport(const File& file){
    const auto& s=runtime.link.view().state;
    if(!file.hasFileExtension("txt")||s.playing||s.take!=Idle||!runtime.hasMark())return false;
    const auto text=runtime.markReport();
    if(text.isEmpty()||!file.replaceWithText(text,false,false,"\n"))return false;
    runtime.discardMark();
    return true;
}
void Panel::saveReport(bool quitting){
    const auto name="Virtualtribe-"+Time::getCurrentTime().formatted("%Y%m%d-%H%M%S")+".txt";
    chooser=std::make_unique<FileChooser>("Save local timing report",
        File::getSpecialLocation(File::userDocumentsDirectory).getChildFile(name),"*.txt",true);
    chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|
                         FileBrowserComponent::warnAboutOverwriting,
        [w=WeakPanel(this),quitting](const FileChooser& ch){
            if(!w)return;
            auto f=ch.getResult();w->chooser.reset();
            if(f==File{})return;
            if(f.getFileExtension().isEmpty()){
                f=f.withFileExtension("txt");
                if(f.exists()){w->message("Choose a new report name. Mark kept.");return;}
            }
            if(!w->writeReport(f)){w->message("Could not save .txt report. Mark kept.");return;}
            w->message("Timing report saved locally.");
            if(quitting)w->requestClose();
        });
}
void Panel::confirm(std::function<void()> action){
    if(!dirty()){action();return;}
    confirming=true;
    AlertWindow::showYesNoCancelBox(MessageBoxIconType::QuestionIcon,"Keep your session?",
       "There are unsaved changes in this session.","Save","Discard","Cancel",this,
       ModalCallbackFunction::create([w=WeakPanel(this),action=std::move(action)](int result){
           if(!w)return;
           w->confirming=false;
           if(result==1)w->save(action);
           if(result==2)action();
       }));
}
void Panel::install(const Session& s,String n){
    if(!runtime.replace(s)){message("Invalid session. Current session kept.");return;}
    title=n;part=Bass;focusStep=0;edit=true;
    saved=runtime.link.view().state.revision;
    message("Session ready. Press Play to start.");
}
void Panel::save(std::function<void()> after){
    const auto& v=runtime.link.view().state;
    if(v.playing||v.take!=Idle||runtime.link.pending()){message("Stop and retry saving.");return;}
    const Session s=v.session;
    const auto revision=v.revision;
    chooser=std::make_unique<FileChooser>("Save both patterns",
        File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Groove.emxstudy"),"*.emxstudy",true);
    chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|
                          FileBrowserComponent::warnAboutOverwriting,
        [w=WeakPanel(this),after=std::move(after),s,revision](const FileChooser& ch){
            if(!w)return;
            auto f=ch.getResult();w->chooser.reset();
            if(f==File{})return;
            if(!f.hasFileExtension("emxstudy")){
                f=f.withFileExtension("emxstudy");
                if(f.exists()){w->message("Choose the existing .emxstudy file to confirm replacement.");return;}
            }
            if(!w->saveTo(f,s,revision))return;
            if(after&&!w->dirty())after();
        });
}
void Panel::load(){
    chooser=std::make_unique<FileChooser>("Open a Virtualtribe or EMX Study session",File{},"*.emxstudy",true);
    chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
        [w=WeakPanel(this)](const FileChooser& ch){
            if(!w)return;
            const auto f=ch.getResult();w->chooser.reset();
            if(f==File{})return;
            w->openFrom(f);
        });
}
bool Panel::saveTo(const File& f,const Session& s,std::uint64_t revision){
    if(!writeSession(f,s)){message("Save failed. Choose a new name. Older files are protected and edits kept.");return false;}
    title=f.getFileNameWithoutExtension();saved=revision;message("Saved both patterns.");
    return true;
}
bool Panel::openFrom(const File& f){
    Session s;
    if(!readSession(f,s)){message("Unreadable session. Your edits were kept.");return false;}
    install(s,f.getFileNameWithoutExtension());
    return true;
}
void Panel::sessionMenu(){
    PopupMenu menu;
    menu.addItem(1,"Save both patterns...");
    menu.addItem(2,"Open session...");
    menu.addSeparator();
    menu.addItem(5,"Response  /  Six parts");
    menu.addItem(3,"Night relay  /  Original");
    menu.addItem(4,"New blank session");
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMinimumWidth(222),
        [w=WeakPanel(this)](int id){
            if(!w||id==0)return;
            w->untilStopped([w,id]{
                if(!w)return;
                if(id==1){w->save();return;}
                w->confirm([w,id]{
                    if(!w)return;
                    if(id==2)w->load();
                    if(id==5)w->install(response(),"Response");
                    if(id==3)w->install(examples(),"Night relay");
                    if(id==4)w->install(Session{},"Untitled");
                });
            });
        });
}
void Panel::audioMenu(){
    if(runtime.link.view().state.playing || runtime.link.view().state.take!=Idle){
        message("Stop playback and finish recording before changing devices.");return;
    }
    auto caps=runtime.query(runtime.name);
    PopupMenu menu;
    menu.addSectionHeader("Windows shared stereo");
    menu.addItem(1,"Retry default output");
    menu.addItem(2,"Disconnect",runtime.connected());
    PopupMenu devices,rates,sizes;
    for(int i=0;i<caps.endpoints.size();++i)
        devices.addItem(100+i,caps.endpoints[i],true,runtime.connected()&&caps.endpoints[i]==runtime.name);
    for(int i=0;i<caps.rates.size();++i)
        rates.addItem(1000+i,String(int(caps.rates[i]))+" Hz",true,caps.rates[i]==runtime.rate);
    for(int i=0;i<caps.sizes.size();++i)
        sizes.addItem(2000+i,String(caps.sizes[i])+" frames",true,caps.sizes[i]==runtime.frames);
    menu.addSubMenu("Device",devices,!caps.endpoints.isEmpty());
    menu.addSubMenu("Sample rate",rates,runtime.connected());
    menu.addSubMenu("Buffer",sizes,runtime.connected());
    if(runtime.connected())menu.addSectionHeader(runtime.name.substring(0,55));
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMinimumWidth(240),
        [w=WeakPanel(this),caps](int id){
            if(!w||id==0)return;
            auto& d=w->runtime;
            if(id==2){d.disconnect();d.error="Disconnected. Reconnect in Audio.";return;}
            if(id==1)d.connect();
            else if(id>=2000)d.connect(d.name,d.rate,caps.sizes[id-2000]);
            else if(id>=1000)d.connect(d.name,int(caps.rates[id-1000]),d.frames);
            else d.connect(caps.endpoints[id-100]);
            if(d.connected())w->message("Output ready. "+d.name);
        });
}
} // namespace studio

namespace studio {
namespace {
using R=juce::Rectangle<float>;
const Colour bg(0xff0c1622), plate(0xff142536),well(0xff0c1c2a),field(0xff1a3145), keyface(0xff31495e),
             pale(0xffdcecf4), dim(0xffa4bdd0), mint(0xff6cf1cb), amber(0xffffb16d), white(0xfff1f8fc),
             faint(0xff405d70), red(0xffff8070);
const char* shortNames[]={"KICK","OPEN HAT","CLOSED HAT","BASS","SNARE","ANSWER","DRUM ACCENT"};
const char* partNum[]={"01","6A","6B","S1","02","S2","AC"};
String two(int n){return String(n).paddedLeft('0',2);}
String noteName(int n){
    const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return String(names[n%12])+String(n/12-1);
}
}
void Panel::paint(Graphics& g){
    g.fillAll(bg);
    const auto k=scale();
    if(k<=0)return;
    g.addTransform(AffineTransform::scale(k).translated((getWidth()-designWidth*k)*.5f,(getHeight()-designHeight*k)*.5f));
    hits.clear();
    auto box=[&](R r,Colour c,float radius=5.f){g.setColour(c);g.fillRoundedRectangle(r,radius);};
    auto rim=[&](R r,Colour c,float thick=1.f){g.setColour(c);g.drawRoundedRectangle(r,5.f,thick);};
    auto text=[&](R r,String s,float size,Colour colour=white,int align=Justification::centred,bool bold=true){
        g.setColour(colour);
        g.setFont(Font(FontOptions("Segoe UI",size,bold?Font::bold:Font::plain)));
        g.drawFittedText(s,r.toNearestInt(),Justification(align),1,.8f);
    };
    auto add=[&](R r,Action a,Command c,String tip,int lo=0,int hi=0,int delta=0,bool variable=false){
        const bool over=hover==(int)hits.size();
        hits.push_back({r,a,c,tip,lo,hi,delta,variable});
        if(over)rim(r.expanded(.6f),white.withAlpha(.8f),1.2f);
    };
    auto button=[&](R r,String name,Command c,bool active,String tip,Colour light=mint,Action a=Action::Control){
        box(r,active?light:keyface);
        text(r,name,14,active?well:white);
        add(r,a,c,tip);
    };
    auto numeric=[&](R r,Command c,int lo,int hi,String label,String tip,int stride=1){
        box(r,well);
        R dec=r.removeFromLeft(19),inc=r.removeFromRight(19);
        text(dec,"-",18,dim);text(inc,"+",16,dim);
        text(r,label,15,white);
        add(dec,Action::Control,c,tip,lo,hi,-stride,true);
        add(inc,Action::Control,c,tip,lo,hi,stride,true);
        add(r,Action::Control,c,tip,lo,hi,0,true);
    };
    const auto& view=runtime.link.view();
    const auto& st=view.state;
    const auto& s=st.session;
    const auto& p=s.patterns[s.slot];
    const bool second=part==Answer, pitched=part==Bass||second;
    const int voice=second?Answer:Bass;
    const auto& notes=second?p.note2:p.note;
    const auto& gates=second?p.gate2:p.gate;
    const bool blink=(int(Time::getMillisecondCounterHiRes()/240.)&1)==0;
    const auto cmd=[](Op op,int value=0,int ch=0,int i=0){return Command{op,ch,i,value};};
    box({12,10,1096,718},plate,13);
    // Wordmark and status strip.
    box({30,25,6,23},mint,2);
    text({46,18,169,34},"VIRTUALTRIBE",24,white,Justification::centredLeft);
    text({221,20,158,32},"ESOTERIC INSTRUMENTS",12,dim,Justification::centredLeft);
    text({381,18,238,33},title+(dirty()?"  *":""),16,white,Justification::centred,false);
    const bool marked=runtime.hasMark();
    button({632,20,82,32},marked?(st.playing||st.take!=Idle?"MARKED":"REPORT"):"MARK",cmd(Op::Stop),marked,
           marked?"Your first mark is kept. Stop to save or discard it.":"Bookmark the last five seconds of timing data. No audio is recorded. Shortcut M.",amber,Action::Mark);
    const String status=runtime.connected()?String(runtime.rate/1000.,runtime.rate==44100?1:0)+" kHz  /  "+String(runtime.frames)+" frames":"AUDIO OFF";
    text({737,17,139,36},status,13,runtime.connected()?mint:amber,Justification::centredRight);
    button({892,20,78,32},"AUDIO",cmd(Op::Stop),false,"Output device, sample rate and buffer. Change while stopped.",mint,Action::Audio);
    button({980,20,110,32},"SESSION",cmd(Op::Stop),false,"Save, open, load demos or start blank.",mint,Action::Session);
    box({28,64,1064,62},well,7);
    button({39,75,82,40},"PLAY",cmd(Op::Play),st.playing,"Start playback. Space toggles transport.");
    button({129,75,78,40},"STOP",cmd(Op::Stop),false,"Stop, silence all parts and cancel pending changes.");
    button({215,75,76,40},"RESET",cmd(Op::Reset),false,"Restart the current loop on step 1.");
    if(second){
        box({299,75,84,40},field);
        text({299,75,84,40},"S1 REC",14,dim);
    }else button({299,75,84,40},st.take==Idle?"REC":"CANCEL",cmd(Op::Rec),st.take!=Idle,"Arm one loop of S1 cutoff motion. Click again to cancel.",red);
    numeric({398,75,112,40},cmd(Op::Tempo,s.tempo),200,3000,String(s.tempo/10.,1),"Tempo in BPM. Drag while stopped or use the wheel. Hold Shift for tenths.",10);
    text({511,76,45,38},"BPM",13,dim);
    for(int i=0;i<2;++i){
        R r(568.f+i*62,75,54,40);
        button(r,i?"B":"A",cmd(Op::Slot,i),s.slot==i||(st.pending==i&&blink),
               "Select a pattern. While playing, queue for the next bar. Select the current pattern to cancel.",
               s.slot==i?mint:amber);
        if(st.pending==i)rim(r,amber,2);
    }
    const auto caption=st.take==Recording?"RECORDING  "+String(roundToInt(100*st.progress))+"%":
        st.take==Armed?String(st.playing?"ARMED   /   MOVE CUTOFF":"ARMED   /   PRESS PLAY"):
        st.pending!=-1?String(st.pending?"B QUEUED":"A QUEUED"):String(st.playing?"PLAYING":"STOPPED");
    text({703,76,209,38},caption,15,st.take!=Idle?red:(st.pending!=-1?amber:dim),Justification::centredLeft);
    for(int i=0;i<16;++i)box({919.f+9.9f*i,88,7,14},st.step==i?mint:(i%4==0?faint:keyface),1.5f);
    if(st.take==Recording)box({704,112,float(200*st.progress),2.5f},red,1);
    // Parts, accent lane and the two independent gain stages.
    text({32,136,172,26},"PART",13,dim,Justification::centredLeft);
    const char* labels[]={"LEVEL","MUTE","ROLL","ACCENT"};
    for(int i=0;i<4;i++)text({211.f+i*71,136,69,26},labels[i],12,dim);
    for(int i=0;i<6;++i){
        const float y=167.f+50*i;
        const bool selected=part==i;
        const auto color=selected?well:white;
        R r(30,y,172,42);
        box(r,selected?mint:keyface);
        text({36,y,36,42},partNum[i],13,selected?field:dim);
        text({78,y,119,42},shortNames[i],15,color,Justification::centredLeft);
        add({30,y,44,42},Action::Part,cmd(Op::Preview,0,i),(i==Bass||i==Answer)?"Select this synth to edit its filter, pitch and gates.":"Play one hit. Shift-click or click the name to select quietly.");
        add({74,y,128,42},Action::Part,cmd(Op::Preview,1,i),(i==Bass||i==Answer)?"Select this synth to edit its filter, pitch and gates.":"Select quietly. Click the number to play one hit.");
        numeric({210,y,72,42},cmd(Op::Level,p.level[i],i),0,127,String(p.level[i]),"Part level. Drag vertically, use the wheel or click + / -.");
        button({289,y,57,42},s.mute[i]?"MUTE":"M",cmd(Op::Mute,!s.mute[i],i),s.mute[i]!=0,"Mute or restore this part.",amber);
        if(i==Bass||i==Answer){
            if(voice==i)text({355,y,140,42},second?"EDITING S2":"EDITING S1",13,mint,Justification::centredLeft);
        }else{
            button({355,y,66,42},p.roll[i]?"ON":"OFF",cmd(Op::Roll,!p.roll[i],i),p.roll[i]!=0,"Apply the selected number of hits to each trigger.");
            button({429,y,66,42},p.accent[i]?"ON":"OFF",cmd(Op::AccentEnable,!p.accent[i],i),p.accent[i]!=0,"Respond to the drum accent row.");
        }
    }
    button({30,468,172,39},"DRUM ACCENT",cmd(Op::Preview,0,Accent),part==Accent,"Select the shared drum accent row. Accent steps have no sound of their own.",amber,Action::Part);
    numeric({210,468,87,39},cmd(Op::Strength,p.strength),0,127,String(p.strength),"Accent strength. 0 makes all hits equal.");
    text({308,468,97,39},"ROLL TYPE",13,dim);
    numeric({406,468,89,39},cmd(Op::RollType,p.rollType),2,4,String(p.rollType),"Total hits per drum trigger. Choose 2, 3 or 4.");
    box({512,145,355,262},field,9);box({878,145,212,262},field,9);
    text({530,152,318,34},second?"S2    /    ANSWER     /     SAW  +  LPF":"S1    /    BASS     /     SAW  +  LPF",15,white,Justification::centredLeft);
    text({891,152,186,34},"MAIN OUTPUT",15,white,Justification::centredLeft);
    auto dial=[&](float x,const String& label,Command c,int lo,int hi,const String& suffix,const String& tip){
        constexpr float y=230;
        float frac=float(c.value-lo)/float(hi-lo);
        float start=-2.35f,stop=start+4.7f*frac;
        auto arc=[&](float end,Colour col){
            Path path;path.addCentredArc(x,y,32,32,0,start,end,true);
            g.setColour(col);g.strokePath(path,PathStrokeType(3.2f,PathStrokeType::curved,PathStrokeType::rounded));
        };
        g.setColour(well);g.fillEllipse(x-32,y-30,64,65);
        arc(2.35f,faint);arc(stop,c.op==Op::Tube?amber:mint);
        g.setGradientFill(ColourGradient(keyface,x,y-24,plate,x,y+27,false));
        g.fillEllipse(x-26,y-26,52,52);
        g.setColour(white);g.drawLine(x+9*std::sin(stop),y-9*std::cos(stop),x+23*std::sin(stop),y-23*std::cos(stop),2.7f);
        add({x-38,190,76,76},Action::Control,c,tip,lo,hi,0,true);
        text({x-52,265,104,22},label,13,dim);
        numeric({x-42,290,84,29},c,lo,hi,String(c.value)+suffix,tip);
    };
    dial(571,"CUTOFF",cmd(Op::Cutoff,second?p.cutoff2:p.cutoff,voice),0,127,"","Drag cutoff vertically. Hold Shift for fine changes. S1 REC captures a loop from the first move.");
    dial(690,"RESONANCE",cmd(Op::Resonance,second?p.resonance2:p.resonance,voice),0,127,"","Emphasize frequencies around the filter cutoff.");
    dial(808,"DRIVE",cmd(Op::Drive,second?p.drive2:p.drive,voice),0,127,"","Synth distortion after the filter. 0 bypasses this stage.");
    dial(932,"TUBE GAIN",cmd(Op::Tube,s.tube),0,100,"%","Modeled stereo saturation. Start at low trim.");
    dial(1036,"TRIM  /  dB",cmd(Op::Trim,s.trim),-60,0,"","Output gain after the tube model.");
    if(second){
        text({529,330,318,27},"S2   /   LIVE FILTER",13,mint,Justification::centredLeft);
        text({529,357,318,32},"Select S1 Bass to record cutoff motion.",15,dim,Justification::centredLeft,false);
    }else{
        text({529,326,212,31},p.lane.valid?"S1 MOTION   /   SAVED":"S1 MOTION",12,dim,Justification::centredLeft);
        text({744,326,105,31},"NOW   "+String(roundToInt(st.effective)),13,mint,Justification::centredRight);
        for(int i=0;i<3;++i)button({527.f+i*110,358,104,35},i==0?"OFF":i==1?"SMOOTH":"TRIG HOLD",cmd(Op::Motion,i),i==p.motion,
               i==0?"Use the stored cutoff. The recording is retained.":i==1?"Move continuously between captured cutoff values.":"Hold the cutoff heard at each note trigger.");
    }
    for(int ch=0;ch<2;ch++){
        text({888,337.f+ch*26,20,23},ch?"R":"L",12,dim);
        const float a=std::max(.0001f,view.peak[ch]);
        const float units=1.f+20.f*std::log10(a)/42.f;
        for(int i=0;i<21;i++)box({912.f+i*7.7f,342.f+ch*26,5.6f,13},i<units*21?(i<18?mint:(i<20?amber:red)):keyface,1.3f);
    }
    // Per-pattern kick support. Values 0 and 96 allow an immediate A/B while playing.
    box({512,418,578,89},field,9);
    text({530,427,119,27},"KICK BODY",15,white,Justification::centredLeft);
    const String bodyTip="Add sustain and harmonics to the kick. Zero recalls the original sound. Stored per pattern.";
    numeric({529,459,98,34},cmd(Op::KickBody,p.kickBody,Kick),0,127,String(p.kickBody),bodyTip);
    for(int i=0;i<32;++i)box({649.f+i*6.4f,436,4.2f,11},i*4<p.kickBody?amber:keyface,1.4f);
    text({649,459,208,34},"Sustain and harmonics",15,dim,Justification::centredLeft,false);
    button({881,442,90,42},"ORIGINAL",cmd(Op::KickBody,0,Kick),p.kickBody==0,"Set Kick Body to zero on this pattern.",amber);
    button({980,442,93,42},"BODY  96",cmd(Op::KickBody,96,Kick),p.kickBody==96,"Try the Response kick on this pattern.",amber);
    text({32,525,164,42},String(partNum[part])+"   /   "+shortNames[part],15,part==Accent?amber:mint,Justification::centredLeft);
    button({206,529,86,34},"TRIGGER",cmd(Op::Toggle,0),!edit||!pitched,"Toggle note triggers on the sixteen keys.",mint,Action::Mode);
    if(pitched){
        button({300,529,65,34},"EDIT",cmd(Op::Toggle,1),edit,"Select a step without changing its trigger. Set pitch and gate time.",mint,Action::Mode);
        text({382,525,89,42},"STEP  "+two(focusStep+1),14,dim);
        text({482,525,50,42},"NOTE",13,dim);
        numeric({534,529,136,34},cmd(Op::Note,notes[focusStep],voice,focusStep),24,72,
                String(notes[focusStep])+" / "+noteName(notes[focusStep]),"Note number and pitch for the selected step.");
        text({678,525,53,42},"GATE",13,dim);
        numeric({736,529,108,34},cmd(Op::Gate,gates[focusStep],voice,focusStep),1,64,
                String(gates[focusStep]*.25,2),"Length in steps. Overlap the next note for legato.");
    }
    text({871,525,214,42},"01 BAR    /    16 STEPS",14,dim,Justification::centredRight);
    for(int i=0;i<16;++i){
        float x=32.f+65*i+7*(i/4);
        const bool active=p.steps[part][i]!=0;
        const bool selected=i==focusStep&&pitched&&edit;
        const bool here=st.playing&&st.step==i;
        R r(x,586,59,80);
        if(here)box({x+3,575,53,5},amber,2);
        if(selected)rim(r.expanded(3),mint,1.7f);
        box(r.translated(0,4),well);
        box(r,active?(part==Accent?amber:pale):keyface);
        if(active)box({x+18,593,23,4},part==Accent?well:Colour(0xff196084),1.6f);
        text({x,602,59,33},two(i+1),22,active?well:pale);
        text({x,636,59,21},pitched?noteName(notes[i]):(active?"ON":"-"),13,active?field:dim);
        add(r,Action::Step,cmd(Op::Toggle,0,part,i),pitched&&edit?"Select step "+two(i+1)+" to edit its pitch and gate. Switch to Trigger to add or remove a note.":"Toggle "+String(shortNames[part])+" on step "+two(i+1)+".");
    }
    String hint="Click a part, then a step. Drag a value up or down. Space plays or stops.";
    auto tone=dim;
    if(hover>=0&&hover<(int)hits.size())hint=hits[hover].tip;
    if(runtime.error.isNotEmpty()){hint=runtime.error;tone=amber;}
    if(Time::getMillisecondCounterHiRes()<messageUntil){hint=info;tone=amber;}
    text({32,681,936,32},hint,15,tone,Justification::centredLeft,false);
    text({960,681,129,32},"v0.2.0   /   MX",12,dim,Justification::centredRight);
}

int Panel::hit(Point<float> pixel) const{
    const auto k=scale();if(k<=0)return -1;
    const auto pos=Point<float>((pixel.x-(getWidth()-designWidth*k)*.5f)/k,
                                (pixel.y-(getHeight()-designHeight*k)*.5f)/k);
    for(size_t i=0;i<hits.size();++i)if(hits[i].rect.contains(pos))return int(i);
    return -1;
}
void Panel::mouseDown(const MouseEvent& e){
    if(whenStopped||chooser||confirming)return;
    const int i=hit(e.position);if(i<0)return;
    auto h=hits[i];auto c=h.command;
    if(h.variable){
        if(h.delta){
            c.value=jlimit(h.low,h.high,c.value+(e.mods.isShiftDown()?(h.delta<0?-1:1):h.delta));
            submit(c);if(c.op==Op::Cutoff)submit({Op::CutoffRelease,c.part});
        }else{
            drag=h;initialValue=c.value;originY=e.position.y;dragged=false;
        }
    }else switch(h.action){
        case Action::Part:
            if(c.part==Answer&&(runtime.link.view().state.take!=Idle||runtime.link.pending())){
                message("Finish the S1 take or pending edit first.");break;
            }
            part=c.part;
            if((part<Bass||part==Snare)&&!c.value&&!e.mods.isShiftDown())submit(c);
            break;
        case Action::Mode: edit=c.value==1;break;
        case Action::Step:
            c.part=part;
            focusStep=c.index;
            if((part!=Bass&&part!=Answer)||!edit)submit(c);
            break;
        case Action::Audio:audioMenu();break;
        case Action::Session:sessionMenu();break;
        case Action::Mark:mark();break;
        default:submit(c);break;
    }
    repaint();
}
void Panel::mouseDrag(const MouseEvent& e){
    if(!drag)return;
    auto h=*drag;auto c=h.command;
    const auto speed=c.op==Op::Tempo?10.f:(c.op==Op::RollType?.05f:.82f);
    const auto mult=e.mods.isShiftDown()?.1f:1.f;
    const int v=initialValue+roundToInt((originY-e.position.y)/scale()*speed*mult);
    c.value=jlimit(h.low,h.high,v);
    if(c.value!=h.command.value){
        submit(c);dragged=true;drag->command=c;
    }
}
void Panel::finishDrag(){
    if(drag&&dragged&&drag->command.op==Op::Cutoff)submit({Op::CutoffRelease,drag->command.part});
    drag.reset();dragged=false;
}
void Panel::mouseUp(const MouseEvent&){finishDrag();}
void Panel::mouseMove(const MouseEvent& e){
    const int i=hit(e.position);
    if(i==hover)return;
    hover=i;
    setMouseCursor(i<0?MouseCursor::NormalCursor:(hits[i].variable&&!hits[i].delta?
                    MouseCursor::UpDownResizeCursor:MouseCursor::PointingHandCursor));
    repaint();
}
void Panel::mouseExit(const MouseEvent&){hover=-1;repaint();}
void Panel::mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w){
    const int i=hit(e.position);
    if(i<0||!hits[i].variable||w.deltaY==0||drag||whenStopped||chooser||confirming)return;
    auto h=hits[i];auto c=h.command;
    const int inc=(c.op==Op::Tempo&&!e.mods.isShiftDown()?10:1)*(w.deltaY>0?1:-1);
    c.value=jlimit(h.low,h.high,c.value+inc);
    submit(c);
    if(c.op==Op::Cutoff)submit({Op::CutoffRelease,c.part});
}
bool Panel::keyPressed(const KeyPress& key){
    if(chooser||whenStopped||confirming)return false;
    if(key==KeyPress::spaceKey){
        submit({runtime.link.view().state.playing?Op::Stop:Op::Play});return true;
    }
    if(key==KeyPress::escapeKey){submit({Op::Stop});return true;}
    if(key.getKeyCode()=='M'&&!key.getModifiers().isAnyModifierKeyDown()){
        if(!runtime.hasMark())mark();
        else message("First mark kept. Stop and click REPORT to save it.");
        return true;
    }
    if(key.getModifiers().isCommandDown()&&key.getKeyCode()=='S'){
        untilStopped([this]{save();});return true;
    }
    if(key.getModifiers().isCommandDown()&&key.getKeyCode()=='O'){
        untilStopped([this]{confirm([this]{load();});});return true;
    }
    return false;
}
} // namespace studio
