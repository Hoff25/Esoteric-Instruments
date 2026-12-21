// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Finish.h"
#include "Canopy.h"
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
    setSize(designWidth,layoutHeight());
    if(automatic){
        title=animal?"Canopy":"Rainforest";
        preferenceFile=File::getSpecialLocation(File::userApplicationDataDirectory)
                        .getChildFile(String("Esoteric Devices/")+unitName+"/0.4.1/Appearance.xml");
        restorePreferences();
        startTimerHz(50);
    }
}
Panel::~Panel(){stopTimer();}
float Panel::scale() const {
    return std::min(float(getWidth())/designWidth,float(getHeight())/layoutHeight());
}
bool Panel::dirty() const {
    return runtime.link.view().state.revision!=saved || runtime.link.pending();
}
void Panel::message(const String& t){
    info=t;messageUntil=Time::getMillisecondCounterHiRes()+3700;
}
void Panel::timerCallback(){
    runtime.tick();
    studioTick();
    checkExport();
    if(runtime.link.view().rejected!=seenRejects) {
        seenRejects=runtime.link.view().rejected;
        message(tab==1?"No match in range or clock change pending. Try a different step or wait limit.":
                    "Action unavailable. Check the current step, pattern or motion take.");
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
    if(c.op==Op::Stop||c.op==Op::Reset||c.op==Op::Slot||c.op==Op::Cancel)idea.reset();
    if(c.op==Op::MasterEdit&&c.index==Feedback&&c.value==100&&s.session.master.value[Feedback]<100)lastFeedback=s.session.master.value[Feedback];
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
    if(renderJob.valid()){message("Export in progress. Please close after it finishes.");return;}
    showMenu(ClosedPage);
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
    const auto name=String(unitName)+"-"+Time::getCurrentTime().formatted("%Y%m%d-%H%M%S")+".txt";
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
void Panel::install(const Session& s,String n,Bank bank){
    if(!runtime.replace(localise(s),std::move(bank))){message("Invalid session. Current session kept.");return;}
    document=File{};documentImage.reset();
    title=n;part=Bass;focusStep=0;edit=true;
    deviceVoice=0;
    switchPage(0);
    lastFeedback=s.master.value[Feedback]<100?s.master.value[Feedback]:42;
    ++sessionSerial;tab=page=algo=0;picked=throwPart=-1;request={};
    for(auto& lesson:lessons)lesson.reset();
    lastSlot=s.slot;idea.reset();pinMode=endMode=false;
    resetRange();
    saved=runtime.link.view().state.revision;
    message("Session ready. Press Play to start.");
}
void Panel::save(std::function<void()> after,bool asCopy){
    const auto& v=runtime.link.view().state;
    if(v.playing||v.take!=Idle||runtime.link.pending()){message("Stop and retry saving.");return;}
    const Session s=v.session;
    const auto revision=v.revision;
    if(!asCopy && quickSaveReady()){
        if(saveTo(document,s,revision) && after && !dirty())after();
        return;
    }
    const auto parent=documentImage.getSize()>0?document.getParentDirectory():File::getSpecialLocation(File::userDocumentsDirectory);
    const auto safe=File::createLegalFileName(title).substring(0,80).trim();
    auto suggestion=parent.getNonexistentChildFile(safe.isEmpty()?"Groove":safe,".emxstudy",true);
    const auto prompt=(!asCopy&&documentImage.getSize()>0)?"File changed or unavailable. Save as a new session":"Save session as";
    chooser=std::make_unique<FileChooser>(prompt,suggestion,"*.emxstudy",true);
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
    chooser=std::make_unique<FileChooser>("Open an Esoteric Devices .emxstudy session",File{},"*.emxstudy",true);
    chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
        [w=WeakPanel(this)](const FileChooser& ch){
            if(!w)return;
            const auto f=ch.getResult();w->chooser.reset();
            if(f==File{})return;
            w->openFrom(f);
        });
}
bool Panel::saveTo(const File& f,const Session& s,std::uint64_t revision){
    MemoryBlock written;
    String trouble;
    const auto* expected=(documentImage.getSize()&&f==document)?&documentImage:nullptr;
    if(!writeSession(f,s,runtime.assets,false,nullptr,expected,&written,&trouble)){
        message(trouble.isEmpty()?"Save failed. Relink missing WAVs or choose a new name. Older files are protected.":trouble);return false;
    }
    title=f.getFileNameWithoutExtension();saved=revision;rememberFile(f,std::move(written));message("Saved both patterns.");
    return true;
}
bool Panel::openFrom(const File& f){
    Session s;
    Bank bank;
    MemoryBlock opened;
    if(!readSession(f,s,bank,&opened)){message("Unreadable session. Your edits were kept.");return false;}
    if(s.instrument!=Platform && s.instrument!=instrument){
        message(String("This file opens in ")+(animal?"Tribalist.":"Animalist."));return false;
    }
    const auto before=sessionSerial;
    const auto mapped=localise(s);
    // Keep only assets that the imported device actually references.
    bool used[userCount]{};
    for(const auto& pat:mapped.patterns){
        for(const auto& sound:pat.sound)if(sound.source>=userBase)used[sound.source-userBase]=true;
        for(auto& v:pat.devices.voice)if(v[VSource]>=userBase)used[v[VSource]-userBase]=true;
    }
    for(int i=0;i<userCount;++i)if(!used[i])bank[i].reset();
    install(mapped,f.getFileNameWithoutExtension(),std::move(bank));
    if(before==sessionSerial)return false;
    if(s.instrument==Platform){opened.reset();message("Imported a copy. Save As keeps the earlier session intact.");}
    rememberFile(f,std::move(opened));
    for(const auto& p:mapped.patterns){
        for(const auto& a:p.sound)if(a.source>=userBase&&!runtime.assets[a.source-userBase])message("Missing WAV. Select the silent row and use Sound > Relink.");
        for(const auto& v:p.devices.voice)if(v[VSource]>=userBase&&!runtime.assets[v[VSource]-userBase])
            message("Voice WAV missing. In Voice Lab choose the affected voice and click Relink.");
    }
    return true;
}
} // namespace studio

namespace studio {
namespace {
using R=juce::Rectangle<float>;
const char* shortNames[]={"KICK","OPEN HAT","CLOSED HAT","BASS","SNARE","ANSWER","DRUM ACCENT"};
const char* partNum[]={"01","6A","6B","S1","02","S2","AC"};
String two(int n){return String(n).paddedLeft('0',2);}
String noteName(int n){
    const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return String(names[n%12])+String(n/12-1);
}
}
String Panel::liveCue(const Snapshot& st){
    if(!st.live)return "Press Play, then arm S2 for a four-bar response.";
    if(st.skipped)return "Reply skipped. Your S2 part keeps playing.";
    if(st.replyNumber){
        const String now="Playing reply "+String(st.replyNumber)+" of 4. ";
        if(st.replyNumber==4)return now+"Last chance to keep this reply.";
        if(st.frozen)return now+"Frozen for the rest of the run.";
        return now+(st.ready?"The next reply is ready.":"Keep commits this bar to S2.");
    }
    if(st.bar<st.listenBar)return "Armed. Listening starts on the next downbeat.";
    return st.ready?"First reply ready for the next bar.":"Listening to the S1 phrase...";
}
void Panel::paint(Graphics& g){
    const auto& finish=finishFor(theme);
    const auto bg=finish.bg,
               plate=finish.plate,
               well=finish.well,
               field=finish.field,
               keyface=finish.keyface,
               pale=finish.pale,
               dim=finish.dim,
               mint=finish.mint,
               amber=finish.amber,
               white=finish.white,
               faint=finish.faint,
               red=finish.red;
    g.fillAll(bg);
    const auto k=scale();
    if(k<=0)return;
    g.addTransform(AffineTransform::scale(k).translated((getWidth()-designWidth*k)*.5f,controlsTop(k)));
    const bool forestFinish=theme==canopyId;
    if(forestFinish)canopy::draw(g,{0,-104,1120,104});
    hits.clear();
    auto box=[&](R r,Colour c,float radius=5.f){
        g.setColour(c);
        if(!forestFinish){g.fillRoundedRectangle(r,radius);return;}
        if(r.getWidth()<14 || r.getHeight()<14){g.fillRect(r);return;}
        const auto cut=radius>=7?4.f:2.f;
        g.fillRect(r.reduced(cut,0));
        g.fillRect(r.getX(),r.getY()+cut,cut,r.getHeight()-2*cut);
        g.fillRect(r.getRight()-cut,r.getY()+cut,cut,r.getHeight()-2*cut);
        if(c==well)return;
        g.setColour(c.brighter(c==plate?.09f:.15f));
        g.fillRect(r.getX()+cut,r.getY(),r.getWidth()-2*cut,1.f);
        g.setColour(c.darker(.34f));g.fillRect(r.getX()+cut,r.getBottom()-2,r.getWidth()-2*cut,2.f);
    };
    auto rim=[&](R r,Colour c,float thick=1.f){
        g.setColour(c);if(forestFinish)g.drawRect(r,thick);else g.drawRoundedRectangle(r,5.f,thick);
    };
    auto text=[&](R r,String s,float size,Colour colour={},int align=Justification::centred,bool bold=true){
        g.setColour(colour.isTransparent()?white:colour);
        g.setFont(Font(FontOptions("Segoe UI",size,bold?Font::bold:Font::plain)));
        g.drawFittedText(s,r.toNearestInt(),Justification(align),1,.8f);
    };
    auto add=[&](R r,Action a,Command c,String tip,int lo=0,int hi=0,int delta=0,bool variable=false){
        const bool over=menuPage==ClosedPage && hover==(int)hits.size();
        hits.push_back({r,a,c,tip,lo,hi,delta,variable});
        if(over)rim(r.expanded(.6f),white.withAlpha(.8f),1.2f);
    };
    auto button=[&](R r,String name,Command c,bool active,String tip,Colour light={},Action a=Action::Control){
        box(r,active?(light.isTransparent()?mint:light):keyface);
        text(r,name,14,active?well:white);
        add(r,a,c,tip);
    };
    auto numeric=[&](R r,Command c,int lo,int hi,String label,String tip,int stride=1,Action mode=Action::Control){
        box(r,well);
        R dec=r.removeFromLeft(19),inc=r.removeFromRight(19);
        text(dec,"-",18,dim);text(inc,"+",16,dim);
        text(r,label,15,white);
        add(dec,mode,c,tip,lo,hi,-stride,true);
        add(inc,mode,c,tip,lo,hi,stride,true);
        add(r,mode,c,tip,lo,hi,0,true);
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
    if(forestFinish){
        box({12,0,1096,728},plate,13);
        box({12,0,1096,2},Colour(0xff165553));
        // The two channels use the audio bridge's existing peak readings.
        for(int channel=0;channel<2;++channel){
            float y=21.f+16*channel;
            text({30,y-3,13,16},channel?"R":"L",12,dim);
            const float db=20.f*std::log10(std::max(.0001f,view.peak[channel]));
            for(int i=0;i<22;++i){
                auto c=i>=20?amber:i>=16?pale:mint;
                box({49.f+i*8,y,6,9},db>=-54.f+2.5f*i?c:c.withMultipliedBrightness(.24f));
            }
        }
    }else box({12,10,1096,718},plate,13);
    // Wordmark and status strip.
    if(!forestFinish){
        if(theme==0)box({30,25,6,23},mint,2);
        else paintSignature(g,theme,{30,22,32,28});
        text({theme==0?46.f:71.f,18,169,34},animal?"ANIMALIST":"TRIBALIST",24,white,Justification::centredLeft);
    }
    auto action=[&](R r,const String& label,int t,int v,bool on,const String& hint,Colour col={}){
        button(r,label,cmd(Op::Cancel,v,part,t),on,hint,col,Action::Tool);
    };
    if(animal){
        action({242,17,92,38},"MIXER",Workspace,0,panelPage==0,"Balance the four sounds. Click a name to edit grains.");
        action({340,17,99,38},"VOICE LAB",Workspace,1,panelPage==1,"Choose a source and shape one stream at a time.");
        action({445,17,109,38},"MASTER FX",Workspace,2,panelPage==2,"Global EQ, envelopes and bitcrushing for every stream.",pale);
    }else{
        action({242,17,147,38},"GROOVE",Workspace,0,panelPage==0,"Six tracks, their effects and the step sequencer.");
        action({395,17,159,38},"RAIN KICK",Workspace,1,panelPage==1,"Shape the kick and control generated hat and snare accents.",pale);
    }
    text({560,17,158,36},title.substring(0,19)+(dirty()?"  *":""),15,forestFinish?pale:white);
    const bool marked=runtime.hasMark();
    if(!animal)button({723,17,119,38},marked?(st.playing||st.take!=Idle?"MARKED":"REPORT"):"MARK",cmd(Op::Stop),marked,
           marked?"Your first mark is kept. Stop to save or discard it.":"Bookmark the last five seconds of timing data. No audio is recorded. Shortcut M.",amber,Action::Mark);
    const String status=runtime.connected()?String(runtime.rate/1000.,runtime.rate==44100?1:0)+" kHz  /  "+String(runtime.frames)+" frames":"AUDIO OFF";
    const bool busy=renderJob.valid();
    const auto& d=p.devices;
    const bool leadsOff=s.streamMute[streamCount]!=0;
    const Colour streamInk[]{mint,amber,forestFinish?Colour(0xff99c5ff):pale,forestFinish?Colour(0xffffb65c):white};
    const char* streamKeys[]={"A","S","F","G"};
    auto muteStream=[&](int i,R rect){
        const bool off=s.streamMute[i]!=0;
        button(rect,off?"MUTED":"M",cmd(Op::Mute,!off,firstStream+i),off,
               "Mute or restore stream "+String(i+1)+". Shift-click for a one-bar fade. Shortcut "+String(i+1)+".",amber);
        if(st.streamGate[i]>0 && st.streamGate[i]<127)
            box({rect.getX()+1,rect.getBottom()-4,(rect.getWidth()-2)*st.streamGate[i]/127.f,3},white,1);
    };
    if(animal)button({723,17,119,38},leadsOff?"ALL MUTED":"MUTE ALL",cmd(Op::Mute,!leadsOff,streamBus),leadsOff,
        "Mute all four streams. Shift-click to fade over one bar. Individual mutes are kept. Shortcut L.",red);
    text({849,17,177,36},busy?String("EXPORTING..."):runtime.connected()?status:String("AUDIO OFF   /   F10"),
        13,busy||!runtime.connected()?amber:mint,Justification::centredRight);
    const R launcher(1046,16,44,40);
    const bool opened=menuPage!=ClosedPage;
    box(launcher,opened?mint:keyface,7);
    g.setColour(opened?well:white);
    if(opened){
        g.drawLine(1061,29,1075,43,2.4f);
        g.drawLine(1075,29,1061,43,2.4f);
    }else{
        for(auto y : {29.f,35.f,41.f})g.fillRoundedRectangle(1058,y,20.f,2.f,1.f);
        add(launcher,Action::Menu,Command{Op::Stop,Go,SessionPage},"App menu   /   Session, export, audio, themes and tutorials.   F10");
    }
    box({28,64,1064,62},well,7);
    button({39,75,82,40},"PLAY",cmd(Op::Play),st.playing,"Start playback. Space toggles transport.");
    button({129,75,78,40},"STOP",cmd(Op::Stop),false,"Stop, silence all parts and cancel pending changes.");
    button({215,75,76,40},"RESET",cmd(Op::Reset),false,"Restart the current loop on step 1.");
    if(animal){
        button({299,75,84,40},"GUIDE",Command{Op::Stop,Go,HelpPage},false,"Open Animalist tutorials. F1.",mint,Action::Menu);
    }else if(second){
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
    button({697,75,82,40},st.land?"LANDING":"LAND",cmd(Op::Land),st.land,
        "Align all tracks at the next bar. Press again to cancel. A queued pattern takes priority.",amber);
    for(int i=0;i<5;++i){
        const int h=st.playing?5+(i*11+std::max(0,st.step)*7)%19:5;
        box({806.f+i*6,95.f-h*.5f,4.f,float(h)},st.playing?mint:dim);
    }
    text({839,75,50,40},"GEN",15,st.playing?mint:dim);
    const String stateLabel=animal?(st.pending!=-1?caption:st.playing?"GENERATING":"READY"):
        st.live?(st.replyNumber?(String(st.skipped?"SKIPPED  ":"REPLY  ")+String(st.replyNumber)+"/4"):(st.ready?"READY":st.bar<st.listenBar?"ARMED":"LISTENING")):
        st.audition>=0?String(st.auditionPlaying?"AUDITION":"NEXT CYCLE"):caption;
    text({911,71,170,23},stateLabel,13,st.take==Recording?red:st.weave||st.live||st.pending>=0?amber:dim);
    for(int i=0;i<16;++i)box({919.f+9.9f*i,98,7,12},st.step==i?mint:(i%4==0?faint:keyface),1.5f);
    if(st.take==Recording)box({919,115,float(156*st.progress),2.5f},red,1);
    if(animal||panelPage==1){
        const auto kickInk=forestFinish?pale:mint;
        auto device=[&](int group,int index,int value){
            auto c=cmd(Op::Device,value,group,index);
            c.run=s.slot+1;
            return c;
        };
        auto lane=[&](R r,Command c,const String& label,const String& tip,Colour light,bool bipolar=false,
                      const String& value={}){
            const auto x=r.getX(), y=r.getY(), w=r.getWidth(), h=r.getHeight();
            box(r,well,5);
            const auto val=value.isEmpty()?String(c.value):value;
            if(forestFinish){
                const bool tall=h>55;
                text(tall?R(x+9,y+3,w-16,22):R(x+8,y+1,w-16,h-13),label,tall?14.f:13.f,dim,Justification::centredLeft);
                g.setColour(tall?light:white);
                g.setFont(Font(FontOptions("Consolas",tall?(h<68?20.f:23.f):17.f,Font::bold)));
                g.drawFittedText(val,(tall?R(x+8,y+(h<68?19:23),w-16,h<68?24:28):R(x+8,y+1,w-16,h-13)).toNearestInt(),
                                Justification(tall?Justification::centredLeft:Justification::centredRight),1);
                const int count=tall?16:19;
                const float extent=(w-18)/count;
                const float ay=y+h-(tall?15.f:12.f);
                const int stop=roundToInt(count*c.value/127.f);
                const int base=bipolar?count/2:0;
                for(int j=0;j<count;++j){
                    const bool lit=j>=std::min(base,stop)&&j<std::max(base,stop);
                    box({x+9+extent*j,ay,extent-1.6f,tall?7.f:5.f},lit?light:keyface);
                }
                box({x+8+(w-18)*c.value/127.f,ay-2,2.f,tall?11.f:9.f},white);
                add(r,Action::Control,c,tip,0,127,0,true);
                return;
            }
            text({x+9,y+3,w-17,h-11},label,13,dim,Justification::centredLeft);
            text({x+7,y+3,w-15,h-11},val,15,white,Justification::centredRight);
            const float length=w-18, base=x+9+(bipolar?length*64.f/127:0);
            const float end=x+9+length*c.value/127.f;
            box({x+9,y+h-10,length,3},keyface,1.5f);
            if(end!=base)box({std::min(base,end),y+h-10,std::abs(end-base),3},light,1.5f);
            box({end-2,y+h-12,4,7},light,1.5f);
            add(r,Action::Control,c,tip,0,127,0,true);
        };
        struct Parameter {int index;const char* name;const char* tip;bool bipolar=false;};
        if(!animal){
        // The kick uses the same track, mute, effects and clock as the original model.
        box({28,140,306,354},field,9);
        text({42,151,108,36},"RAIN KICK",18,forestFinish?kickInk:white,Justification::centredLeft);
        if(s.mute[Kick])button({149,152,70,34},"UNMUTE",cmd(Op::Mute,0,Kick),true,"Unmute the kick in the mixer.",amber);
        else button({149,152,70,34},"HIT",cmd(Op::Preview,0,Kick),false,"Hear the current kick through its mixer channel.");
        const auto* kick=d.kick;
        button({227,152,93,34},kick[KOn]?"RAIN ON":"RAIN OFF",device(0,KOn,!kick[KOn]),kick[KOn]!=0,
               "Use Rain instead of the original kick model. An assigned WAV takes priority.",kickInk);
        if(p.sound[Kick].source){
            text({42,193,140,31},"WAV OVERRIDE",13,amber,Justification::centredLeft);
            action({186,193,134,31},"USE MODEL",UseKick,0,false,"Replace the selected WAV with the model on the kick track.");
        }else{
            const auto ms=roundToInt(1000.*(kick[KDecay]<=115?.070+(600./s.tempo-.078)*kick[KDecay]/115.:
                                                         600./s.tempo-.008*(127-kick[KDecay])/12.));
            const String label=st.activeSource[Kick]?"Model on next bar":kick[KOn]?"Pulse   /   "+String(ms)+" ms":"Original model";
            text({42,190,185,34},label,15,kick[KOn]?kickInk:dim,Justification::centredLeft,false);
            text({223,190,96,34},"TRACK   01",12,dim,Justification::centredRight);
        }

        const Parameter drum[]={
            {KPunch,"PUNCH","Strength of the click and initial pitch dive. Each hit takes the current settings."},
            {KDrive,"DRIVE","Saturate the body and the pitched rumble."},
            {KTune,"TUNE","Transpose the entire kick by up to seven semitones. 64 is the original pitch.",true},
            {KGrit,"GRIT","Add a rasping parallel layer over the sub."},
            {KTail,"RUMBLE","Blend in a pitched tail after the first 90 ms. At zero only the attack and body remain."},
            {KDecay,"DECAY","Stretch to the beat. 115 leaves an 8 ms gap before the next quarter. 127 fills the beat."},
            {KBend,"BEND","Pitch sweep of the tail. 32 falls five semitones, 64 stays level and 96 rises five.",true}};
        for(int i=0;i<7;++i){
            const auto& q=drum[i];
            lane({42.f+143*(i%2),228.f+54*(i/2),135,46},device(0,q.index,kick[q.index]),
                 q.name,q.tip,kick[KOn]?kickInk:dim,q.bipolar);
        }
        lane({185,390,135,46},cmd(Op::Level,p.level[Kick],Kick),"LEVEL","Kick level, shared with the mixer.",kickInk);
        for(int i=0;i<3;++i){
            const int bend=32+32*i;
            button({42.f+i*95,447,88,34},i==0?"DOWN":i==1?"FLAT":"UP",device(0,KBend,bend),kick[KBend]==bend,
                   "Set the direction of the rumble. The attack stays the same.",forestFinish?kickInk:amber);
        }
        box({344,140,748,354},field,9);
        text({362,151,344,30},"RUMBLE   /   PITCH PATH",16,pale,Justification::centredLeft);
        text({701,151,370,30},kick[KOn]?"RAIN MODEL":"ORIGINAL KICK ACTIVE",14,kick[KOn]?mint:amber,Justification::centredRight);
        box({361,193,712,157},well,5);
        for(int i=1;i<8;i++)box({361.f+i*89,195,1,152},keyface);
        for(int j=0;j<3;j++)box({365,229.f+40*j,703,1},keyface);
        const float delta=(kick[KBend]-64)/6.4f;
        const float end=456+601*kick[KDecay]/127.f;
        g.setColour(kickInk);
        for(int i=0;i<158;++i){
            const auto y=[&](float t){return 269.f-57.f*std::exp(-t*14.f)-delta*6.f*t;};
            g.drawLine(374+(end-374)*i/158,y(i/158.f),374+(end-374)*(i+1)/158,y((i+1)/158.f),2.6f);
        }
        text({376,314,346,26},"ATTACK                     TAIL",13,dim,Justification::centredLeft);
        text({763,314,290,26},"BEND    "+String(delta,1)+" st",15,white,Justification::centredRight);
        text({361,359,713,25},"Shape guide    /    The first click stays in place as the tail rises or falls.",15,dim,Justification::centredLeft,false);
        text({362,397,710,24},"KICK ROW    /    FIRST 16 STEPS",14,white,Justification::centredLeft);
        for(int j=0;j<16;++j){
            R r(362.f+j*44.5f,431,39,45);
            if(j<p.length[Kick])button(r,two(j+1),cmd(Op::Toggle,0,Kick,j),p.steps[Kick][j]!=0,"Toggle a kick. The full sequence is in Groove.",kickInk);
            else {box(r,well);text(r,"-",13,dim);}
            if(st.playing && st.local[Kick]==j)rim(r.expanded(1),white);
        }
        box({28,506,1064,194},field,9);
        text({43,517,602,29},"PERCUSSION   /   GENERATED DETAIL",15,pale,Justification::centredLeft);
        lane({43,560,207,80},device(fieldGroup,Activity,d.field[Activity]),"VARIATION","Amount of hat and snare embellishment from bar two onward. Zero leaves the pattern unchanged.",mint);
        lane({261,560,207,80},device(fieldGroup,Seed,d.field[Seed]),"SEED","Select another repeatable set of rhythmic accents.",amber);
        for(int j=0;j<2;++j){
            const auto id=j?Snare:Closed;
            const float y=552.f+j*52;
            text({499,y,132,44},j?"SNARE":"CLOSED HAT",13,white,Justification::centredLeft);
            numeric({628,y,156,40},cmd(Op::Level,p.level[id],id),0,127,String(p.level[id]),"Row level, shared with Groove.");
            button({796,y,129,40},s.mute[id]?"MUTED":"MUTE",cmd(Op::Mute,!s.mute[id],id),s.mute[id],"Mute this row.",amber);
        }
        button({939,552,136,92},s.mute[Kick]?"KICK MUTED":"MUTE KICK",cmd(Op::Mute,!s.mute[Kick],Kick),s.mute[Kick],"Mute the kick without losing your settings.",amber);
        text({43,659,1030,28},"Accents follow the seed. Pinned steps stay fixed. Return to Groove for the six-track mixer and sequence.",15,dim,Justification::centredLeft,false);

        }else{
        const auto* fx=s.master.value;
        auto fxcmd=[&](int i,int value){return cmd(Op::MasterEdit,value,0,i);};
        auto global=[&](float x,float y,float w,int i,String name,String value,String tip,Colour col){
            const int v=fx[i],lo=minMaster[i],hi=maxMaster[i];
            R r(x,y,w,58);
            box(r,well);
            text({x+9,y+3,w-15,19},name,12,dim,Justification::centredLeft);
            text({x+9,y+20,w-16,25},value,19,col,Justification::centredLeft);
            int steps=std::min(24,int((w-18)/6));
            const float stride=(w-18)/steps;
            for(int j=0;j<steps;++j)
                box({x+9+stride*j,y+47,stride-1.6f,5},j*(hi-lo)<steps*(v-lo)?col:keyface);
            if(i!=DelayMs || fx[Feedback]!=100)add(r,Action::Control,fxcmd(i,v),tip,lo,hi,0,true);
        };
        auto pc=[&](int i){return String(fx[i])+"%";};
        auto ms=[&](int i){return String(fx[i])+" ms";};
        const bool hold=fx[Feedback]==100;
        box({28,140,306,354},field,9);
        text({42,151,154,25},"ALL STREAMS",16,pale,Justification::centredLeft);
        text({191,151,129,25},String(clockSpeed(s.tempo,s.master)*.1,1)+" BPM",14,mint,Justification::centredRight);
        global(42,185,135,Speed,"SPEED",String(fx[Speed]*.01,2)+" x","Rate of every phrase and row. Change it while playing without shifting pitch.",mint);
        global(185,185,135,Layers,"LAYERS",String(fx[Layers])+" / 4","Limit simultaneous voices. One passes a single line between the streams. Four allows the whole forest.",mint);
        global(42,251,135,EchoMix,"ECHO",pc(EchoMix),"Return level of the stereo delay. Zero is dry. Increase to hear the captured loop.",amber);
        global(185,251,135,DelayMs,"DELAY TIME",hold?"LOCKED":ms(DelayMs),"Time between repeats, from 20 to 1500 ms. Release Infinite to edit.",hold?dim:amber);
        global(42,317,135,Feedback,"FEEDBACK",hold?"INFINITE":pc(Feedback),"How much returns to the delay. At 100 the last interval loops without adding new sound.",amber);
        button({185,317,135,58},hold?"RELEASE":"INFINITE",fxcmd(Feedback,hold?lastFeedback:100),hold,
               "Capture one interval forever. Release returns to the previous feedback. Clear empties only the delay.",amber);
        button({42,383,135,39},"CLEAR DELAY",cmd(Op::FlushDelay),false,"Empty the loop now and release Infinite. The four streams keep playing.");
        text({185,383,135,39},hold?(st.held?"LOOP HELD":"LISTENING"):"STEREO ECHO",13,hold?amber:dim);
        text({42,438,100,37},"OUTPUT",13,dim,Justification::centredLeft);
        numeric({140,438,180,37},cmd(Op::Trim,s.trim),-60,0,String(s.trim)+" dB","Final output trim for this device, including all effects.");
        const char* soundNames[]={"Throat","Modem","Syllables","Whistle","Cicada"};
        if(panelPage==0){
            box({344,140,748,354},field,9);
            text({359,150,214,29},"STREAM MIXER",17,white,Justification::centredLeft);
            text({596,150,479,29},"Choose a sound to edit its voice",15,dim,Justification::centredRight,false);
            for(int j=0;j<4;++j){
                const auto* v=d.voice[j];const int id=v[VSource];
                const auto ink=streamInk[j];
                const float y=188.f+75*j;
                const bool silent=s.streamMute[j]||leadsOff;
                box({359,y,5,62},silent?dim:ink);
                button({371,y,45,62},streamKeys[j],cmd(Op::Call,0,j),st.streamMeter[j]>6,
                    "Play a single call from stream "+String(j+1)+". Generated phrases continue.",ink);
                const String src=id>=userBase?sourceName(id):String(soundNames[id]);
                action({423,y,162,36},src.substring(0,20)+"   >",VoiceSelect,j,false,"Open this voice in the grain editor.",ink);
                text({425,y+38,151,21},silent?"MUTED":st.speaker==j&&st.playing?(st.answering?"REPLY":"CALL"):"STREAM  "+String(j+1),
                    12,silent?dim:ink,Justification::centredLeft);
                for(int t=0;t<12;++t)box({495.f+7*t,y+44,5,9},st.streamMeter[j]*12>127*t?ink:keyface);
                lane({593,y,132,62},device(j+1,VLevel,v[VLevel]),"LEVEL","Level of stream "+String(j+1)+".",ink);
                lane({732,y,132,62},device(j+1,VLength,v[VLength]),"LENGTH","Duration of each call. Go short for chatter or long for howls.",ink,false,
                      String(roundToInt(45.*std::pow(6000./45,v[VLength]/127.)))+" ms");
                lane({871,y,130,62},device(j+1,VPan,v[VPan]),"PAN","Stereo placement of this stream.",ink,true,
                      v[VPan]==64?String("C"):String(v[VPan]<64?"L ":"R ")+String(std::abs(v[VPan]-64)));
                muteStream(j,{1008,y,70,62});
            }
        }else if(panelPage==2){
            box({344,140,748,354},field,9);
            text({359,150,138,27},"MASTER EQ",16,pale,Justification::centredLeft);
            const char* eq[]={"FLAT","WARM","AIR","RADIO","HOLLOW","LOW CUT"};
            for(int i=0;i<6;++i)button({359.f+i*121,183,114,36},eq[i],fxcmd(Equaliser,i),fx[Equaliser]==i,
                "Shape the full field before the echo. Flat restores the dry frequency balance.",mint);
            text({359,231,275,26},"ENVELOPE   /   EVERY CALL",15,pale,Justification::centredLeft);
            const auto ink=streamInk[2];
            const float peakX=717+64.f*fx[AttackMs]/1200, fallX=peakX+25+65.f*fx[DecayMs]/1800;
            const float releaseX=1054-94.f*fx[ReleaseMs]/3000,sy=254-25.f*fx[Sustain]/100;
            g.setColour(ink);g.drawLine(707,254,peakX,229,2);g.drawLine(peakX,229,fallX,sy,2);
            g.drawLine(fallX,sy,releaseX,sy,2);g.drawLine(releaseX,sy,1075,254,2);
            global(359,266,174,AttackMs,"ATTACK",ms(AttackMs),"Fade in each new call. Short calls scale the envelope to fit.",ink);
            global(540,266,174,DecayMs,"DECAY",ms(DecayMs),"Fall from peak level to Sustain.",ink);
            global(721,266,174,Sustain,"SUSTAIN",pc(Sustain),"Level through the body of each call.",ink);
            global(902,266,174,ReleaseMs,"RELEASE",ms(ReleaseMs),"Fade out before the next breath. Echo continues after the dry voice.",ink);
            text({359,337,232,26},"BITCRUSHER",15,pale,Justification::centredLeft);
            text({603,337,472,26},fx[CrushMix]?"ACTIVE   /   REDUCED RESOLUTION":"BYPASSED   /   RAISE MIX TO HEAR",13,fx[CrushMix]?amber:dim,Justification::centredRight);
            global(359,371,235,BitDepth,"DEPTH",String(fx[BitDepth])+" bit","Lower values turn smooth tones into hard-edged steps.",amber);
            global(601,371,235,HoldSamples,"SAMPLE HOLD",String(fx[HoldSamples])+" samples","Hold one sample longer for metallic alias tones.",amber);
            global(843,371,233,CrushMix,"MIX",pc(CrushMix),"Blend bitcrushing with the original sound. Zero bypasses the crusher.",amber);
            text({359,442,717,35},"Applies to all four streams in A and B. Drag values vertically or use the wheel.",15,dim,Justification::centredLeft,false);
        }else{

        box({344,140,748,354},field,9);
        const auto colour=streamInk[deviceVoice];
        text({357,151,82,36},"STREAM",17,forestFinish?colour:white,Justification::centredLeft);
        for(int i=0;i<streamCount;++i)
            action({438.f+i*39,152,34,34},String(i+1),VoiceSelect,i,deviceVoice==i,
                   "Edit stream "+String(i+1)+". Trigger it with "+streamKeys[i]+".",streamInk[i]);
        const auto* v=d.voice[deviceVoice];
        const char* names[]={"HOWL","CHATTER","MATE","DIAL-UP","SHRED"};
        const char* tips[]={"Load an extended howl on this voice. Switch source afterwards to stretch your own WAV.",
              "Load a fast, scattered animal call.","Load a pitched mating call.",
              "Load a metallic two-tone modem call.","Scramble the selected WAV into brief syllables. Without a WAV this uses synthetic syllables."};
        for(int i=0;i<5;++i)
            button({598.f+i*97,152,91,34},names[i],cmd(Op::VoicePreset,i,deviceVoice),false,tips[i]);
        const int source=v[VSource];
        const bool imported=source>=userBase;
        const bool missing=imported&&!runtime.assets[source-userBase];
        const char* sourceNames[]={"Throat","Modem","Syllables","Whistle","Cicada"};
        const auto sourceLabel=imported?sourceName(source):String(sourceNames[source]);
        action({358,197,245,39},sourceLabel.substring(0,27)+"    +",VoiceSource,0,missing,
               "Select a sound source for the current voice. Your knob settings are preserved.",red);
        action({610,197,108,39},missing?"RELINK":"LOAD WAV",VoiceImport,0,false,
               "Load a WAV up to 8 seconds, or drop it here. Session files store the original audio.");
        if(imported&&!missing){
            const auto& pcm=runtime.assets[source-userBase]->pcm;
            const size_t n=pcm.size(), stride=std::max(size_t(1),n/7000);
            box({727,197,352,39},well);
            for(size_t j=0;j<168;++j){
                float peak=0;
                for(size_t i=j*n/168;i<(j+1)*n/168;i+=stride)peak=std::max(peak,std::abs(pcm[i]));
                const float amplitude=std::min(16.f,.6f+peak*16.f);
                box({735.f+2*j,216.f-amplitude,1.4f,2*amplitude},dim,.7f);
            }
            box({734.f+335*v[VPosition]/127.f,199,2.4f,35},colour,1);
            add({727,197,352,39},Action::Control,device(deviceVoice+1,VPosition,v[VPosition]),
                "Drag vertically to move through the WAV. Shred breaks the playback order.",0,127,0,true);
        }else{
            const char* cues[]={"Vocal folds   /   Try long grains and slow scan","Tone pairs   /   Raise Machine for metallic edges",
                                "Synthetic vowels   /   Try Shred or drop a WAV",
                                "Twin whistles   /   Try Scan and Glide",
                                "Insect rasp   /   Try Density and Flutter"};
            text({731,197,346,39},missing?"Choose a new WAV for this voice":cues[source],14,missing?red:dim,Justification::centredLeft,false);
        }
        const Parameter voiceParams[]={
            {VTune,"TUNE","Voice pitch, up to 24 semitones either way. 64 is the source pitch.",true},
            {VLength,"LENGTH","Duration of the next call, from 45 ms to 6 seconds."},
            {VContour,"GLIDE","Pitch sweep across the call. Below 64 falls, above 64 rises.",true},
            {VFlutter,"FLUTTER","Modulate pitch, volume and the moving throat resonance."},
            {VThroat,"THROAT","Sweep and emphasize a vocal resonance."},
            {VMachine,"MACHINE","Move toward stepped tones, ring modulation and a resonant comb."},
            {VPosition,"POSITION","Choose the starting point in the source. Try freezing Scan to sustain a single vowel."},
            {VScan,"SCAN","Move through the source backwards or forwards. 64 freezes the playhead.",true},
            {VGrain,"GRAIN","Base grain window, from 5 to 200 ms. Shred reshapes these windows."},
            {VDensity,"DENSITY","Change the overlap between grains, from separated fragments to a continuous sound."},
            {VScatter,"SCATTER","Spread grains around the playhead."},
            {VReverse,"REVERSE","Fraction of grains played backwards. At 127 every grain runs in reverse."},
            {VShred,"SHRED","Jump between short fragments. At maximum, consecutive source regions are skipped."},
            {VDrive,"DRIVE","Increase saturation for this voice."},
            {VEcho,"ECHO","Feed the voice into filtered stereo echoes."},
            {VSpace,"SPACE","Blend in early reflections for depth."},
            {VPan,"PAN","Place the voice in the stereo field.",true},
            {VLevel,"LEVEL","Output of this voice, including its effects. Zero silences it."}};
        static_assert(sizeof(voiceParams)/sizeof(Parameter)==VCount-1);
        for(int i=0;i<VCount-1;++i){
            const auto& q=voiceParams[i];
            const int n=v[q.index];
            String val;
            if(q.index==VLength){
                const auto ms=45.*std::pow(6000./45,n/127.);
                val=ms>=1000?String(ms*.001,2)+"s":String(roundToInt(ms))+"ms";
            }
            if(q.index==VGrain)val=String(roundToInt(5*std::pow(40.,n/127.)))+"ms";
            if(q.index==VScan&&n==64)val="HOLD";
            lane({358.f+121*(i%6),249.f+79*(i/6),115,72},
                 device(deviceVoice+1,q.index,n),q.name,q.tip,colour,q.bipolar,val);
        }
        }
        box({28,501,1064,49},field,8);
        text({40,508,120,35},"DIALOGUE",14,amber);
        const Parameter group[]={
            {Activity,"ACTIVITY","How often streams return and how tightly attacks cluster. Zero fades all streams."},
            {Synchrony,"SYNC","Increase the pull of each row's lit steps on its generated attacks."},
            {Memory,"MEMORY","Hold phrases and pitch contours for longer."},
            {Seed,"SEED","Select a repeatable variation. Changes take effect on the next bar."}};
        for(int i=0;i<FCount;++i){
            const auto& f=group[i];
            lane({171.f+i*143,505,136,41},device(fieldGroup,f.index,d.field[f.index]),f.name,f.tip,amber);
        }
        const auto statusLine=leadsOff?String("L   /   RESTORE ALL"):!st.playing?String("SPACE   /   BEGIN"):
            !d.field[Activity]?String("REST   /   RAISE ACTIVITY"):st.speaker<0?String("ADD A LIT STEP"):
            (st.answering?String("REPLY"):String("CALL"))+"   /   STREAM  "+String(st.speaker+1);
        text({747,507,329,37},statusLine,14,amber,Justification::centredRight);
        for(int j=0;j<streamCount;++j){
            const auto ink=streamInk[j];
            const bool silent=leadsOff||s.streamMute[j];
            const auto lamp=silent?dim:ink;
            const float y=556.f+j*37;
            action({29,y,89,31},"STREAM "+String(j+1),VoiceSelect,j,deviceVoice==j,
                   "Select this stream to edit its sound. Drop a WAV anywhere on its row.",ink);
            button({123,y,39,31},streamKeys[j],cmd(Op::Call,0,j),false,
                   "Play stream "+String(j+1)+". Shortcut "+streamKeys[j]+".");
            if(st.streamMeter[j])box({125,y+25,35.f*st.streamMeter[j]/127.f,4},lamp,1);
            muteStream(j,{167,y,55,31});
            numeric({227,y,69,31},cmd(Op::StreamLength,d.cycle[j],j),1,16,String(d.cycle[j]),
                    "Steps in this stream. Shortening a row keeps its hidden notes. LAND aligns all rows.");
            for(int i=0;i<16;++i){
                const R pad(305.f+i*48+6*(i/4),y,44,31);
                const bool on=(d.hits[j]&(1<<i))!=0, active=i<d.cycle[j];
                box(pad,!active?well:on?lamp:keyface);
                text(pad,two(i+1),14,!active?faint:on?well:(i%4==0?white:dim));
                if(on&&!active)box({pad.getX()+16,y+25,12,2},dim,1);
                if(st.playing&&st.streamStep[j]==i)rim(pad.expanded(1),white,1.7f);
                if(active)add(pad,Action::Control,cmd(Op::DeviceStep,0,j,i),
                        "Accent this step in the dialogue. Clear all lit steps to rest a voice.");
            }
        }
        }
    }else{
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
        text({78,y,96,42},shortNames[i],15,color,Justification::centredLeft);
        text({173,y,27,42},two(p.length[i]),12,selected?well:(p.length[i]!=16?amber:dim));
        if(st.playing && st.local[i]>=0){
            box({38,y+36,155,2},selected?well.withAlpha(.22f):faint,1);
            box({38,y+36,155.f*(st.local[i]+1)/std::max(1,st.activeLength[i]),2},selected?well:mint,1);
        }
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
    // Keep every editor explicit. Switching tabs never changes playback.
    const char* tabs[]={"LEVELS","TIMING","SOUND","FX","FILL","REPLIES"};
    const char* tips[]={"Synth, output and Kick Body.","Set an independent cycle length and speed.","Choose a drum source, import a WAV and edit playback.","Process this track and send it to the stereo returns.","Write or predict a section, then audition, keep or cancel.","Four reply bars from S1 Bass to S2 Answer."};
    for(int i=0;i<6;++i)action({512.f+97*i,140,92,34},tabs[i],Tab,i,tab==i,tips[i],i>=4?amber:mint);
    if(tab==0||part==Accent){
    box({512,181,355,226},field,9);box({878,181,212,226},field,9);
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
    text({649,459,208,34},p.devices.kick[KOn]?"Bypassed by Rain kick":"Sustain and harmonics",15,p.devices.kick[KOn]?amber:dim,Justification::centredLeft,false);
    button({881,442,90,42},"ORIGINAL",cmd(Op::KickBody,0,Kick),p.kickBody==0,"Set Kick Body to zero on this pattern.",amber);
    button({980,442,93,42},"BODY  96",cmd(Op::KickBody,96,Kick),p.kickBody==96,"Try the Response kick on this pattern.",amber);
    }else{
        const auto& a=p.sound[part];
        const char* divisions[]={"1/16","1/8","1/32","1/8 T","1/16 T"};
        const auto channel=String(partNum[part])+"   /   "+shortNames[part];
        box({512,183,578,324},field,9);
        auto label=[&](float x,float y,float w,const String& v,Colour col={},float size=13){
            text({x,y,w,23},v,size,col.isTransparent()?dim:col,Justification::centredLeft);
        };
        auto infoLine=[&](float y,const String& line,Colour col={}){
            text({528,y,545,25},line,14,col.isTransparent()?dim:col,Justification::centredLeft,false);
        };
        auto param=[&](float x,float y,float w,const String& name,Op op,int value,int lo,int hi,
                       const String& suffix,const String& tip,int stride=1){
            label(x+2,y,w,name);
            numeric({x,y+25,w,34},cmd(op,value,part),lo,hi,String(value)+suffix,tip,stride);
        };
        auto fieldNum=[&](float x,float y,float w,const String& name,int code,int v,int lo,int hi,String val={}){
            label(x+2,y,w,name);
            numeric({x,y+23,w,29},cmd(Op::Cancel,v,part,code),lo,hi,val.isEmpty()?String(v+1):val,
                   "Adjust "+name.toLowerCase()+". Drag vertically or use the wheel.",1,Action::Setting);
        };
        if(tab==1){
            label(529,195,270,channel,mint,16);
            const int pos=st.local[part];
            const bool waiting=p.length[part]!=st.activeLength[part]||p.division[part]!=st.activeDivision[part];
            text({791,195,281,23},waiting?"CHANGES NEXT BAR":String(st.playing?"LOCAL   "+two(pos+1)+"  /  "+two(st.activeLength[part]):"READY"),14,waiting?amber:dim,Justification::centredRight);
            param(529,235,122,"LENGTH",Op::Length,p.length[part],1,64,"","Steps per cycle. Shortening keeps the hidden notes.");
            action({660,260,120,34},endMode?"PICK A PAD":"SET END",SetEnd,0,endMode,"Turn this on and press the last step. Pick a page first for long tracks.",amber);
            label(802,235,270,"CYCLE LENGTH   /   QUARTER NOTES");
            constexpr int sixths[]={6,12,3,8,4};
            const double beats=p.length[part]*sixths[p.division[part]]/24.;
            text({801,260,271,34},String(beats,2)+" beats    /    "+String(beats*600./s.tempo,2)+" s",17,pale,Justification::centredLeft);
            label(529,312,300,"STEP TIME");
            for(int i=0;i<5;++i)button({529.f+110*i,340,102,36},divisions[i],cmd(Op::Division,i,part),p.division[part]==i,
                "The track takes one step per selected note value. T means triplet.");
            for(int i=0;i<64;i++){
                float xx=529+8.54f*i;
                box({xx,399,6.6f,19},i==pos?amber:i>=p.length[part]?well:p.steps[part][i]?mint:keyface,1.3f);
            }
            if(part!=Kick || st.meetPart>=0){
                fieldNum(529,441,96,"MEET STEP",MeetStep,meetStep,0,p.length[part]-1);
                fieldNum(637,441,96,"MAX BARS",MeetLimit,meetBars,1,16,String(meetBars));
                action({747,461,130,33},st.meetPart<0?"MEET KICK":"CANCEL",MeetArm,0,st.meetPart>=0,
                    "Throw this step into delay once when it meets a kick. A choke or edit cancels it.",amber);
                if(st.meetPart>=0){
                    label(889,441,184,String(partNum[st.meetPart])+"   /   STEP "+two(st.meetStep+1));
                    label(889,469,184,String(st.meetBeats,1)+" beats to echo",amber);
                }else{
                    label(889,441,184,"ONE DELAY THROW");
                    label(889,469,184,"On the next shared hit",mint);
                }
            }else{
                infoLine(437,"Choose another row to send its next shared hit with the kick to delay.");
                infoLine(465,"LAND brings all six clocks back to step 1 on the next downbeat.",mint);
            }
        }else if(tab==2){
            label(529,194,228,channel,mint,16);
            if(pitched){
                infoLine(241,"S1 and S2 are synthesizers. Shape them on Levels or add effects on FX.");
                infoLine(276,"Use the step keys below to edit triggers, notes and gate lengths.");
                infoLine(325,"Choose a drum row to import a WAV or try the three built-in kits.");
                action({529,395,167,42},"OPEN MIX",Tab,0,false,"Open synth controls.");
                action({706,395,167,42},"OPEN FX",Tab,3,false,"Process this synthesizer.");
            }else{
                const bool missing=a.source>=userBase && !runtime.assets[a.source-userBase];
                text({760,194,312,23},String(st.activeSource[part]!=a.source?"NEXT BAR   /   ":"IN USE   /   ")+sourceName(a.source),14,missing?red:pale,Justification::centredRight);
                action({529,230,221,37},sourceName(selectedSource())+"    +",Pick,0,false,"Choose Model, a factory sample or a loaded WAV. Preview before assigning.");
                action({758,230,96,37},missing?"RELINK":"IMPORT",Import,0,false,"Load an 8-second or shorter WAV, or drop it on a drum track.");
                action({862,230,96,37},"LISTEN",Listen,0,false,"Audition the raw WAV quietly before assigning it. The model uses the track level.");
                action({966,230,106,37},"ASSIGN",Assign,0,picked>=0,"Assign to this row. During play the change lands at the next bar.",amber);
                if(selectedSource()>=userBase && runtime.assets[selectedSource()-userBase]){
                    const auto& asset=*runtime.assets[selectedSource()-userBase];
                    const size_t n=asset.pcm.size();
                    box({529,279,544,55},well);
                    for(size_t j=0;j<180;++j){
                        float peak=0;
                        size_t step=std::max(size_t(1),n/9000);
                        for(size_t i=j*n/180;i<(j+1)*n/180;i+=step)peak=std::max(peak,std::abs(asset.pcm[i]));
                        const float h=std::min(24.f,1.f+peak*24);
                        box({531.f+3*j,306-h,2,h*2},j*1000>=180*a.first&&j*1000<180*a.last?mint:faint,1);
                    }
                }else{
                    infoLine(283,selectedSource()==0?"Model uses the original synthesized drum. WAV controls affect samples only.":
                        "Clean, driven and metallic one-shots. Click Listen, then Assign.");
                    infoLine(309,"Drop one WAV here. Both patterns keep their used sounds when saved.");
                }
                param(529,347,92,"PITCH",Op::Pitch,a.pitch,-24,24,"","Pitch change in semitones.");
                param(631,347,104,"START",Op::First,a.first,0,a.last-1,"","First position per thousand. 250 starts a quarter of the way through.",10);
                param(745,347,104,"END",Op::Last,a.last,a.first+1,1000,"","Last position per thousand. Shift with +/- for fine changes.",10);
                param(859,347,102,"FADE",Op::Fade,a.fade,0,50," ms","Fade in and out at each end of the hit.");
                param(971,347,101,"GAIN",Op::Gain,a.gain,0,127,"","Sample level before track gain. 80 is unity.");
                infoLine(426,"Start and End run from 0 to 1000. A short fade softens hard cuts.");
                infoLine(460,"WAV    /    Mono or stereo   /   8 s maximum   /   32 slots per session",mint);
            }
        }else if(tab==3){
            label(529,194,290,channel,mint,16);
            label(825,194,250,"INSERT   /   BEFORE SENDS");
            const char* fx[]={"OFF","FILTER","SATURATE"};
            for(int i=0;i<3;i++)button({529.f+126*i,253,118,35},fx[i],cmd(Op::Insert,i,part),a.insert==i,
                "Choose one independent insert for the selected track.");
            param(915,228,157,a.insert==1?"CUTOFF":"AMOUNT",Op::Amount,a.amount,0,127,"","Adjust filter cutoff or saturation depth.");
            param(529,308,125,"DELAY SEND",Op::Delay,a.delay,0,127,"","Send only this track to the shared stereo delay.");
            param(665,308,125,"ROOM SEND",Op::Room,a.room,0,127,"","Send only this track to the shared reverb.");
            param(811,308,125,"TIME   /   16THS",Op::DelaySteps,p.delaySteps,1,8,"","Length of the shared delay in master sixteenths.");
            param(947,308,125,"ROOM SIZE",Op::Size,p.size,0,127,"","Set the decay of the shared room.");
            action({529,397,173,43},st.throwing[part]?"ARMED":"HOLD THROW",ThrowOnce,0,st.throwing[part],"Hold until the next attack to send it into delay once.",amber);
            label(718,394,353,"Send the next hit to delay once.",pale,15);
            label(718,418,353,"Release before the hit to cancel.");
            infoLine(461,"Mute lets echoes ring out. Stop clears all tails.",mint);
        }else if(tab==4){
            const char* modes[]={"REPEAT","RANDOM","CONTINUE","ANSWER"};
            const char* modeTips[]={"Tile the source selection into the target. The source remains unchanged.","Place the specified number of hits in available space. Requires GEN.","Predict an ending from the source rhythm and note intervals. Requires GEN.","Suggest a reply to another track in its gaps. Requires GEN."};
            for(int i=0;i<4;i++)action({529.f+138*i,195,129,32},modes[i],Algorithm,i,algo==i,modeTips[i],i?amber:mint);
            fieldNum(529,236,87,"READ",First,request.first,0,request.last);
            fieldNum(622,236,87,"THRU",Last,request.last,request.first,p.length[request.source]-1);
            fieldNum(724,236,87,"WRITE",From,request.from,0,request.to);
            fieldNum(817,236,87,"THRU",To,request.to,request.from,p.length[part]-1);
            action({917,258,155,30},request.replace?"REPLACE":"EMPTY ONLY",Replace,0,request.replace,"Empty only protects existing hits. Replace may clear or move unpinned hits.",amber);
            if(algo==3)action({529,321,103,30},"READ "+String(partNum[request.source]),SourcePart,0,false,"Choose which track to answer.");
            else if(algo==2)fieldNum(529,299,103,"LAND ON",Landing,request.landing?request.landing:23,23,72,request.landing?noteName(request.landing):"AUTO");
            else if(algo==1)fieldNum(529,299,103,"HITS",Count,request.count,1,64,String(request.count));
            if(algo){
                if(algo==3)fieldNum(640,299,90,"HITS",Count,request.count,1,64,String(request.count));
                else if(algo==1)fieldNum(640,299,90,"SPACING",Spacing,request.spacing,1,64,String(request.spacing));
                if(pitched){
                    fieldNum(738,299,91,"LOW",Low,request.low,24,request.high,noteName(request.low));
                    fieldNum(837,299,91,"HIGH",High,request.high,request.low,72,noteName(request.high));
                }
                if(algo>=2)action({937,321,135,30},lessons[request.source]?"FORGET":"TEACH",Teach,0,bool(lessons[request.source]),
                    "Add the source as an example for this session. Press again to forget it.");
            }else{
                infoLine(309,"Repeat copies notes, gates and rests. Try the result for one cycle.");
            }
            action({529,367,102,34},pinMode?"PINNING":"PIN PADS",PinMode,0,pinMode,"Tap keys below to protect hits or silence. Click Pin again to finish.",amber);
            if(algo>=2)for(int j=0;j<3;++j)action({642.f+46*j,367,40,34},String(j+1),Variant,j,variant==j&&bool(idea),"Audition a ranked variation. Sparse phrases can have fewer alternatives.",amber);
            else label(651,373,125,partNum[part],mint);
            action({795,367,129,34},algo?"NEW TAKE":"TRY",Try,0,false,"Hear one local cycle. The outline shows what Keep will write.");
            action({933,367,139,34},"KEEP",Apply,0,bool(idea),"Write this proposed row to the pattern in one undoable edit.");
            action({529,414,102,33},"CANCEL",Clear,0,false,"Remove the proposal and keep the original.");
            button({641,414,101,33},"UNDO",cmd(Op::Undo),st.undo,"Undo the latest kept fill before the next pattern edit.");
            label(758,419,314,idea?(String("TAKE  ")+String(variant+1)+"    /    "+(st.auditionPlaying?"PLAYING":st.audition>=0?"NEXT CYCLE":"PREVIEW")):String(algo&&!st.gen?"LIGHT GEN TO GENERATE":"SELECT STEPS TO FILL"),idea?amber:dim);
            infoLine(461,algo==3?"Choose the source under Read. Pinned steps stay protected.":"Mint marks the source. Orange marks the destination. Outlines show changes.");
        }else if(tab==5){
            label(529,194,336,"S1   BASS      /      S2   ANSWER",mint,16);
            text({853,194,219,23},stateLabel,14,st.live?amber:dim,Justification::centredRight);
            label(529,233,530,"LISTEN FOR ONE BAR                         FOUR REPLY BARS");
            for(int j=0;j<5;++j){
                const bool now=st.live&&st.replyNumber==j&&(j||st.bar>=st.listenBar);
                box({529.f+j*110,260,102,42},now?(st.skipped?red:j?amber:mint):well);
                text({529.f+j*110,260,102,42},now&&st.skipped?String("SKIPPED"):j?String(j):"S1",15,now?well:dim);
            }
            fieldNum(529,313,107,"LOW",Low,request.low,24,request.high,noteName(request.low));
            fieldNum(648,313,107,"HIGH",High,request.high,request.low,72,noteName(request.high));
            label(775,320,301,"Both synths need 16 steps at 1/16.");
            label(775,344,301,"Existing notes and pinned rests stay.");
            action({529,385,146,40},st.live?"CANCEL":"ARM S2",ReplyLive,0,st.live,"While playing, answer S1 on S2 for four bars. Changes cancel the run.",amber);
            action({685,385,126,40},st.frozen?"FROZEN":"FREEZE",FreezeLive,0,st.frozen,"Repeat the latest reply for the remaining bars.");
            action({821,385,123,40},"KEEP",Apply,0,st.live&&st.replyNumber&&!st.skipped,"Commit this bar to S2 and end the run.");
            button({954,385,118,40},"UNDO",cmd(Op::Undo),st.undo,"Undo a kept fill before the next edit.");
            infoLine(449,liveCue(st),st.live?amber:mint);
            infoLine(473,"Keep saves one reply. Stop removes uncommitted notes.");
        }
    }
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
    if(part!=Accent)for(int j=0;j<4;++j)
        action({865.f+57*j,529,51,34},"P"+String(j+1),Page,j,j==page,
               "Show steps "+String(j*16+1)+" to "+String(j*16+16)+". Pages never alter the clock.");
    else text({871,525,214,42},"MASTER   /   16 STEPS",14,dim,Justification::centredRight);
    for(int i=0;i<16;++i){
        float x=32.f+65*i+7*(i/4);
        const int j=i+page*16;
        const bool enabled=part==Accent?j<16:j<p.length[part];
        const Row* preview=idea && idea->part==part && idea->revision==st.revision?&idea->row:
            part==Answer&&st.live&&st.replyNumber&&!st.skipped?&st.reply:nullptr;
        const bool changed=preview && (preview->hit[j]!=p.steps[part][j]||
             (pitched && (preview->note[j]!=notes[j] || preview->gate[j]!=gates[j])));
        const bool active=changed?preview->hit[j]!=0:p.steps[part][j]!=0;
        const bool selected=j==focusStep&&pitched&&edit;
        const bool here=st.playing && (part==Accent?st.step:st.local[part])==j;
        const bool locked=part!=Accent && p.pin[part][j]!=0;
        R r(x,586,59,80);
        if(here)box({x+3,575,53,5},amber,2);
        if(changed||selected)rim(r.expanded(3),changed?amber:mint,changed?2.3f:1.6f);
        box(r.translated(0,4),well);
        box(r,enabled?(active?(part==Accent||changed?amber:pale):keyface):well);
        if(active&&enabled)box({x+18,593,23,4},part==Accent||changed?well:field,1.6f);
        if(locked)box({x+5,591,7,7},active?plate:amber,2);
        text({x,602,59,33},two(j+1),22,!enabled?faint:active?well:pale);
        text({x,636,59,21},!enabled?String(endMode?"SET":"-"):locked?String("PIN"):
             pitched?noteName(changed?preview->note[j]:notes[j]):String(active?"ON":"-"),13,!enabled?dim:active?field:dim);
        if(tab==4 && j>=request.from && j<=request.to)box({x+3,672,53,3},amber,1);
        else if(tab==4 && request.source==part && j>=request.first && j<=request.last)box({x+3,672,53,3},mint,1);
        if(enabled||endMode)add(r,Action::Step,cmd(Op::Toggle,0,part,j),endMode?"Set the final step of this row.":pinMode?"Protect or release this step, including a rest.":
            pitched&&edit?"Select step "+two(j+1)+" to edit its pitch and gate. Switch to Trigger to add or remove a note.":"Toggle "+String(shortNames[part])+" on step "+two(j+1)+".");
    }
    const char* guides[]={"Balance the synths and output","Loop length, division and alignment","Drum sources and WAV import","Inserts, sends and throws","Write and audition a variation","Let S2 answer the bass"};
    text({32,678,800,30},String(tabs[tab])+"     /     "+guides[tab],14,pale,Justification::centredLeft);
    button({926,678,162,28},"TUTORIALS    F1",Command{Op::Stop,Go,HelpPage},false,"Open the playing guide.",mint,Action::Menu);
    }
    String hint=animal?"A S F G play streams. 1-4 mute. L mutes all. Shift-click M to fade. D cycles pages. F1 opens tutorials.":
                       "D switches Groove and Rain Kick. Space plays or stops. F1 opens tutorials.";
    auto tone=dim;
    if(hover>=0&&hover<(int)hits.size())hint=hits[hover].tip;
    if(runtime.error.isNotEmpty()){hint=runtime.error;tone=amber;}
    if(Time::getMillisecondCounterHiRes()<messageUntil){hint=info;tone=amber;}
    text({32,709,936,19},hint,14,tone,Justification::centredLeft,false);
    text({960,709,129,19},"v"+JUCEApplication::getInstance()->getApplicationVersion()+"   /   GEN",12,dim,Justification::centredRight);
    if(opened)paintMenu(g);
}

int Panel::hit(Point<float> pixel) const{
    const auto k=scale();if(k<=0)return -1;
    const auto pos=Point<float>((pixel.x-(getWidth()-designWidth*k)*.5f)/k,
                                (pixel.y-controlsTop(k))/k);
    for(size_t i=0;i<hits.size();++i)if(hits[i].rect.contains(pos))return int(i);
    return -1;
}
void Panel::mouseDown(const MouseEvent& e){
    if(whenStopped||chooser||confirming)return;
    const int i=hit(e.position);
    if(menuPage!=ClosedPage){
        if(i>=0 && hits[i].action==Action::Menu){
            auto c=hits[i].command;dispatchMenu(c.part,c.index);
        }else if(i<0){
            const auto k=scale();
            if(k>0){
                const auto x=(e.position.x-(getWidth()-designWidth*k)*.5f)/k;
                const auto y=(e.position.y-controlsTop(k))/k;
                if(x<410||x>1107||y<62||y>721)showMenu(ClosedPage);
            }
        }
        return;
    }
    if(i<0)return;
    auto h=hits[i];auto c=h.command;
    if(c.op==Op::Mute && c.part>=firstStream && e.mods.isShiftDown())c.index=1;
    if(h.variable){
        if(h.delta){
            c.value=jlimit(h.low,h.high,c.value+(e.mods.isShiftDown()?(h.delta<0?-1:1):h.delta));
            moveControl(h,c);if(c.op==Op::Cutoff)submit({Op::CutoffRelease,c.part});
        }else{
            drag=h;initialValue=c.value;originY=e.position.y;dragged=false;
        }
    }else switch(h.action){
        case Action::Part:
            if(c.part==Answer&&(runtime.link.view().state.take!=Idle||runtime.link.pending())){
                message("Finish the S1 take or pending edit first.");break;
            }
            selectPart(c.part);
            if((part<Bass||part==Snare)&&!c.value&&!e.mods.isShiftDown())submit(c);
            break;
        case Action::Tool:tool(c);break;
        case Action::Mode: endMode=pinMode=false;edit=c.value==1;break;
        case Action::Step:
            if(c.part!=part||c.index/16!=page)break;
            if(part!=Accent && endMode){
                endMode=false;submit({Op::Length,part,0,c.index+1});break;
            }
            if(part!=Accent && pinMode){
                const auto& s=runtime.link.view().state.session;
                submit({Op::Pin,part,c.index,!s.patterns[s.slot].pin[part][c.index]});break;
            }
            focusStep=c.index;
            if((part!=Bass&&part!=Answer)||!edit)submit(c);
            break;
        case Action::Menu:dispatchMenu(c.part,c.index);break;
        case Action::Mark:mark();break;
        default:submit(c);break;
    }
    repaint();
}
void Panel::mouseDrag(const MouseEvent& e){
    if(!drag)return;
    auto h=*drag;auto c=h.command;
    const float speed=c.op==Op::Tempo?10.f:c.op==Op::MasterEdit?std::max(.025f,(h.high-h.low)/145.f):(c.op==Op::RollType?.05f:.82f);
    const auto mult=e.mods.isShiftDown()?.1f:1.f;
    const int v=initialValue+roundToInt((originY-e.position.y)/scale()*speed*mult);
    c.value=jlimit(h.low,h.high,v);
    if(c.value!=h.command.value){
        moveControl(h,c);dragged=true;drag->command=c;
    }
}
void Panel::finishDrag(){
    if(drag&&dragged&&drag->command.op==Op::Cutoff)submit({Op::CutoffRelease,drag->command.part});
    drag.reset();dragged=false;
}
void Panel::mouseUp(const MouseEvent&){
    finishDrag();
    if(throwPart>=0){submit({Op::Throw,throwPart,0,0});throwPart=-1;}
}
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
    moveControl(h,c);
    if(c.op==Op::Cutoff)submit({Op::CutoffRelease,c.part});
}
bool Panel::keyPressed(const KeyPress& key){
    if(chooser||whenStopped||confirming)return false;
    if(drawerKey(key))return true;
    if(menuPage==ClosedPage&&!key.getModifiers().isAnyModifierKeyDown()){
        const auto code=key.getKeyCode();
        if(code=='D'){switchPage((panelPage+1)%(animal?3:2));return true;}
        if(animal&&(code=='L'||(code>='1'&&code<='4'))){
            const int i=code=='L'?streamCount:code-'1';
            submit({Op::Mute,firstStream+i,0,!runtime.link.view().state.session.streamMute[i]});return true;
        }
        if(devicesOpen){
            const int hot[]={'A','S','F','G'};
            for(int j=0;j<streamCount;++j)if(code==hot[j]){submit({Op::Call,j});return true;}
        }
    }
    if(key==KeyPress::spaceKey){
        submit({runtime.link.view().state.playing?Op::Stop:Op::Play});return true;
    }
    if(key==KeyPress::escapeKey){submit({Op::Stop});return true;}
    if(key.getKeyCode()=='M'&&!key.getModifiers().isAnyModifierKeyDown()){
        if(!runtime.hasMark())mark();
        else message("First mark kept. Stop and click REPORT to save it.");
        return true;
    }
    return false;
}
} // namespace studio
