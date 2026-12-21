// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Forest.h"
#include "Exports.h"
#include "Finish.h"
#include <chrono>
#include <utility>
namespace studio {
using namespace juce;
using namespace emx;
using WeakPanel=Component::SafePointer<Panel>;
namespace {
using R=Rectangle<float>;
constexpr int lengths[]={1,2,4,8,16};
constexpr const char* chapter[]={"Your first pattern","Moving clocks","Build a kit","Effects and throws","Write an ending","Live replies"};
struct Tutorial { const char* head[3]; const char* body[3]; };
constexpr Tutorial guide[]{
    {{"Start a groove","Put down the kick","Add a synth line"},
     {"Start with Session  >  New session  >  Empty project. Press Space to start the clock.",
      "Select Kick by its name. Turn on pads 1, 5, 9 and 13. Select Closed Hat and add 3, 7, 11 and 15.",
      "Select S1 Bass. Trigger places notes. Edit selects a note so you can change Note and Gate. Stop, then use Ctrl+S to save."}},
    {{"Start with After 16","Bring two hits together","Return to the downbeat"},
     {"On pattern A, select Closed Hat and open Track. The hat repeats after 15 steps while the kick plays 16.",
      "Set Meet Step to 3 and Max Bars to 8. During playback press Meet Kick. Their next shared hit gets a single echo.",
      "Try a triplet Step Time or length 19. Use P2 to reach steps 17 to 32. Land brings every row back to step 1 on the next bar."}},
    {{"Choose a drum","Shape the hit","Pack the samples"},
     {"Drop a WAV on a drum row or use Sound  >  Import. WAVs can be mono or stereo, up to 8 seconds and 16 MiB. They play in mono.",
      "Listen previews the raw sample. Assign puts it on the row. Now adjust Pitch, Start, End, Fade and Gain.",
      "Save embeds both patterns and the samples they use. Export  >  Sample set creates separate drum WAVs for another instrument."}},
    {{"Choose one part","Send it into space","Catch one hit"},
     {"On FX, select Filter or Saturate and adjust Amount. The insert affects only this part.",
      "Raise Delay Send on the snare and Room Send on S2. Each track has its own sends. The return settings are shared.",
      "Hold Throw through a hit to send it into delay once. Release early to cancel. Mute lets the echo ring. Stop clears all tails."}},
    {{"Set the range","Hear the options","Choose what stays"},
     {"On S1 open Fill. Read steps 1 to 8 and write steps 9 to 16. Pin Pads protects notes and rests. Empty Only preserves existing hits.",
      "Repeat copies literally. Turn on GEN for Random, Continue or Answer. Use Replace to rewrite unpinned notes. New Take previews one cycle.",
      "Keep writes the outlined steps. Undo reverses the last kept fill. Cancel drops the idea. Return to Manual to end generation."}},
    {{"Make a call","Listen for an answer","Keep your favourite"},
     {"Set S1 and S2 to 16 steps of 1/16. Put a short phrase on S1 and leave some space on S2. Unmute S2 and press Play.",
      "Switch Manual to GEN, open Live and press Arm S2. After one full S1 bar, S2 has four bars to reply. Each can add up to three attacks.",
      "Freeze holds a reply for the remaining bars. Keep writes the current reply to S2. Cancel leaves the original part intact."}}
};
}
void Panel::restorePreferences(){
    if(preferenceFile==File{}||!preferenceFile.existsAsFile()||preferenceFile.getSize()>65536)return;
    const auto xml=XmlDocument::parse(preferenceFile);
    if(!xml||!xml->hasTagName("TribalistMenu"))return;
    const int id=xml->getIntAttribute("finish",canopyId);
    theme=isPositiveAndBelow(id,canopyId+1)?id:canopyId;
    recents.clear();
    for(int i=0;i<3;i++){
        const auto path=xml->getStringAttribute("recent"+String(i));
        if(path.isNotEmpty()&&File::isAbsolutePath(path)&&path.endsWithIgnoreCase(".emxstudy"))
            recents.addIfNotAlreadyThere(path,true);
    }
}
void Panel::persistPreferences(){
    if(preferenceFile==File{})return;
    XmlElement xml("TribalistMenu");
    xml.setAttribute("finish",theme);
    for(int i=0;i<recents.size();++i)xml.setAttribute("recent"+String(i),recents[i]);
    if(preferenceFile.getParentDirectory().createDirectory().failed()||
       !preferenceFile.replaceWithText(xml.toString(),false,false,"\n"))
        message("Could not save your theme and recent list. They will last until you quit.");
}
void Panel::rememberFile(const File& file,MemoryBlock bytes){
    documentImage=std::move(bytes);
    document=documentImage.getSize()?file:File{};
    recents.removeString(file.getFullPathName(),true);
    recents.insert(0,file.getFullPathName());
    while(recents.size()>3)recents.remove(3);
    persistPreferences();
}
bool Panel::quickSaveReady() const{
    return documentImage.getSize()>0 && document.hasFileExtension("emxstudy")
        && documentMatches(document,documentImage);
}
void Panel::showMenu(MenuPage pageId){
    finishDrag();
    if(throwPart>=0){submit({Op::Throw,throwPart,0,0});throwPart=-1;}
    hits.clear();hover=menuFocus=-1;menuPage=pageId;
    setMouseCursor(MouseCursor::NormalCursor);
    repaint();
}
bool Panel::drawerKey(const KeyPress& key){
    const int k=key.getKeyCode();
    const auto mods=key.getModifiers();
    const bool open=menuPage!=ClosedPage;
    if(k==KeyPress::escapeKey){if(open)showMenu(ClosedPage);return false;}
    if(k==KeyPress::F10Key){showMenu(open?ClosedPage:SessionPage);return true;}
    if(k==KeyPress::F1Key){showMenu(HelpPage);return true;}
    if(mods.isCommandDown()){
        if(k=='S'){dispatchMenu(mods.isShiftDown()?SaveCopy:SaveItem);return true;}
        if(k=='O'){dispatchMenu(OpenItem);return true;}
        if(k=='N'){showMenu(StartPage);return true;}
        if(k=='E'){showMenu(ExportPage);return true;}
        if(k==','){showMenu(AudioPage);return true;}
    }
    if(!open)return false;
    if(k==KeyPress::backspaceKey){
        showMenu(menuPage==PresetPage?StartPage:menuPage==StartPage?SessionPage:
            menuPage==GuidePage||menuPage==KeysPage?HelpPage:ClosedPage);
        return true;
    }
    if(k==KeyPress::tabKey||k==KeyPress::downKey||k==KeyPress::upKey){
        const int n=int(hits.size());
        const int delta=(k==KeyPress::upKey||(k==KeyPress::tabKey&&mods.isShiftDown()))?-1:1;
        if(n)menuFocus=menuFocus<0?(delta>0?0:n-1):(menuFocus+n+delta)%n;
        hover=-1;repaint();return true;
    }
    if(k==KeyPress::returnKey){
        if(isPositiveAndBelow(menuFocus,int(hits.size()))){
            auto c=hits[menuFocus].command;dispatchMenu(c.part,c.index);
        }
        return true;
    }
    return false;
}
void Panel::dispatchMenu(int item,int index){
    switch(item){
        case Dismiss: showMenu(ClosedPage);return;
        case Go: if(isPositiveAndBelow(index,int(ClosedPage)))showMenu(MenuPage(index));return;
        case Lesson: lessonId=jlimit(0,5,index);showMenu(GuidePage);return;
        case PickTheme:
            theme=jlimit(0,canopyId,index);hover=-1;persistPreferences();repaint();return;
        case ClearLog: recents.clear();persistPreferences();showMenu(SessionPage);return;
        case ReportItem: showMenu(ClosedPage);mark();return;
        case AudioRetry:case AudioOff:case AudioConfig:
            if(runtime.link.view().state.playing||runtime.link.view().state.take!=Idle||runtime.link.pending()){
                message("Stop playback and finish recording before changing devices.");return;
            }
            if(item==AudioRetry){runtime.connect();message(runtime.connected()?"Connected to "+runtime.name:runtime.error);}
            else if(item==AudioOff){runtime.disconnect();runtime.error="Disconnected. Reconnect in Menu > Audio.";}
            else audioMenu(index);
            return;
        case ChooseExport: exportMode=jlimit(0,2,index);showMenu(ExportPage);return;
        case BarCount: exportBars=lengths[jlimit(0,4,index)];repaint();return;
        case FxTail: exportTail=index!=0;repaint();return;
        case RunExport: chooseExport();return;
        case ShowExport: if(lastExport.exists())lastExport.revealToUser();return;
        default: break;
    }
    if((item<NewBlank || item>Recent) && item!=NewForest)return;
    if(item==Recent&&!isPositiveAndBelow(index,recents.size()))return;
    const auto recent=item==Recent?recents[index]:String{};
    showMenu(ClosedPage);
    auto next=[this,item,recent]{
        untilStopped([this,item,recent]{
            if(item==SaveItem||item==SaveCopy){save({},item==SaveCopy);return;}
            confirm([this,item,recent]{
                switch(item){
                    case OpenItem:load();break;
                    case Recent:openFrom(File(recent));break;
                    case NewBlank:install(Session{},"Untitled");break;
                    case NewAfter:install(after16(),"After 16");break;
                    case NewForest:install(forest(),"Rainforest");break;
                    case NewResponse:install(response(),"Response");break;
                    case NewRelay:install(examples(),"Night Relay");break;
                }
            });
        });
    };
    const auto& state=runtime.link.view().state;
    if(state.playing||state.take!=Idle||state.audition>=0||idea){
        confirming=true;
        AlertWindow::showOkCancelBox(MessageBoxIconType::QuestionIcon,"Stop and continue?",
            "This stops playback and clears any unkept fill, reply or motion take.",
            "Stop and continue","Cancel",this,ModalCallbackFunction::create([w=WeakPanel(this),next](int ok){
                if(!w)return;
                w->confirming=false;if(ok)next();
            }));
    }else next();
}
void Panel::audioMenu(int setting){
    auto caps=runtime.query(runtime.name);
    PopupMenu menu;
    if(setting==0){
        for(int i=0;i<caps.endpoints.size();++i)menu.addItem(i+1,caps.endpoints[i],true,runtime.connected()&&caps.endpoints[i]==runtime.name);
    }else if(setting==1&&runtime.connected()){
        for(int i=0;i<caps.rates.size();++i)menu.addItem(i+1,String(int(caps.rates[i]))+" Hz",true,caps.rates[i]==runtime.rate);
    }else if(setting==2&&runtime.connected()){
        for(int i=0;i<caps.sizes.size();++i)menu.addItem(i+1,String(caps.sizes[i])+" frames",true,caps.sizes[i]==runtime.frames);
    }
    if(menu.getNumItems()==0){message("No available choices. Connect an output, then retry.");return;}
    const float k=scale();
    const int x=roundToInt((getWidth()-designWidth*k)*.5f+k*620);
    const int y=roundToInt(controlsTop(k)+k*(198+setting*72));
    const auto pos=localPointToGlobal(Point<int>(x,y));
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({pos.x,pos.y,roundToInt(450*k),roundToInt(60*k)}),
        [w=WeakPanel(this),caps,setting](int id){
            if(!w||id<=0)return;
            auto& d=w->runtime;
            if(d.link.view().state.playing||d.link.view().state.take!=Idle||d.link.pending()){
                w->message("Stop before changing the audio device.");return;
            }
            --id;
            if(setting==0)d.connect(caps.endpoints[id]);
            else if(setting==1)d.connect(d.name,int(caps.rates[id]),d.frames);
            else d.connect(d.name,d.rate,caps.sizes[id]);
            w->message(d.connected()?"Output ready. "+d.name:d.error);
        });
}
void Panel::chooseExport(){
    if(renderJob.valid()){message("One export at a time.");return;}
    const auto& st=runtime.link.view().state;
    if(st.take!=Idle||st.live||st.audition>=0||idea||st.pending!=-1||runtime.link.pending()){
        message("Finish the take, fill or pending pattern change first.");return;
    }
    const auto frozen=st.session;
    const auto bank=runtime.assets;
    const int mode=exportMode,bars=exportBars;
    const bool tail=exportTail;
    const auto dir=File::getSpecialLocation(File::userDocumentsDirectory);
    const String name=File::createLegalFileName(title).substring(0,55).trim()
                     +(mode==2?String(" - Sample set"):String(frozen.slot?" - B":" - A")+(mode==1?" - Stems":" - Mix"));
    const auto target=mode==0?dir.getNonexistentChildFile(name,".wav",true):dir;
    chooser=std::make_unique<FileChooser>(mode==0?"Export mix to a new WAV":mode==1?"Choose a parent folder for the stems":"Choose a parent folder for the sample set",
        target,mode==0?"*.wav":"",true);
    const auto flags=mode==0?FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles:
                             FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories;
    chooser->launchAsync(flags,[w=WeakPanel(this),frozen,bank,mode,bars,tail,name](const FileChooser& ch){
        if(!w)return;
        auto dest=ch.getResult();w->chooser.reset();
        if(dest==File{})return;
        if(mode!=0)dest=dest.getNonexistentChildFile(name,"",true);
        else if(dest.getFileExtension().isEmpty())dest=dest.withFileExtension("wav");
        w->beginExport(dest,mode,bars,tail,frozen,bank);
    });
}
void Panel::beginExport(File target,int mode,int bars,bool tail,Session snapshot,Bank bank){
    if(renderJob.valid())return;
    renderTarget=target;
    try{
        renderJob=std::async(std::launch::async,[target,mode,bars,tail,snapshot,bank=std::move(bank)]{
            return writeExport(target,ExportKind(mode),bars,tail,snapshot,bank);
        });
    }catch(...){message("Could not start the export.");return;}
    message("Rendering a snapshot. You can close the menu and keep playing.");
}
void Panel::checkExport(){
    if(!renderJob.valid()||renderJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    String error;
    try{error=renderJob.get();}catch(...){error="Export failed. Try another location.";}
    if(error.isNotEmpty()){message(error);return;}
    lastExport=renderTarget;
    message("Exported "+lastExport.getFileName()+"   /   Menu > Export to reveal it.");
}

namespace {
void drawNavGlyph(Graphics& g, int id,float x,float y, Colour ink){
    g.setColour(ink);
    auto line=[&](float a,float b,float c,float d){g.drawLine(x+a,y+b,x+c,y+d,1.7f);};
    if(id==0){
        g.drawRoundedRectangle(x+1,y+5,18,13,2.f,1.7f);
        line(1,10,19,10);line(2,5,2,2);line(2,2,8,2);line(8,2,10,5);
    }else if(id==1){
        line(10,2,10,13);line(5,7,10,2);line(15,7,10,2);
        line(2,12,2,18);line(2,18,18,18);line(18,18,18,12);
    }else if(id==2){
        for(int i=0;i<5;i++){const float h=i==1?9.f:i==3?6.f:3.f;line(2+4*i,10-h,2+4*i,10+h);}
    }else if(id==3){
        g.fillEllipse(x+2,y+2,7,7);g.drawEllipse(x+12,y+2,6,6,1.6f);
        g.drawEllipse(x+2,y+12,6,6,1.6f);g.fillEllipse(x+11,y+11,7,7);
    }else{
        line(1,3,10,5);line(10,5,19,3);line(1,16,10,18);line(10,18,19,16);
        line(1,3,1,16);line(10,5,10,18);line(19,3,19,16);
    }
}
}
void Panel::paintMenu(Graphics& g){
    hits.clear();
    const auto& p=finishFor(theme);
    const auto ink=p.white,dim=p.dim,accent=p.mint;
    constexpr float x=631,W=443;
    auto box=[&](R r, Colour col,float rad=7.f){g.setColour(col);g.fillRoundedRectangle(r,rad);};
    auto frame=[&](R r,Colour col,float thickness=1.f){
        g.setColour(col);g.drawRoundedRectangle(r,7,thickness);
    };
    auto txt=[&](R r,const String& v,float size,Colour colour,bool bold=false,int alignment=Justification::centredLeft,int lines=1){
        g.setColour(colour);
        g.setFont(Font(FontOptions("Segoe UI",size,bold?Font::bold:Font::plain)));
        g.drawFittedText(v,r.toNearestInt(),Justification(alignment),lines,.92f);
    };
    auto centre=[&](R r,const String& v,float size,Colour colour,bool bold=true){
        txt(r,v,size,colour,bold,Justification::centred);
    };
    auto right=[&](R r,const String& v,float size,Colour colour,bool bold=false){
        txt(r,v,size,colour,bold,Justification::centredRight);
    };
    auto line=[&](float a,float b,float c,float d){g.setColour(ink.withAlpha(.15f));g.drawLine(a,b,c,d,1.f);};
    auto action=[&](R r,int id,int index=0){
        const auto i=int(hits.size());
        hits.push_back({r,Action::Menu,Command{Op::Stop,id,index},{}});
        if(hover==i||menuFocus==i)frame(r.expanded(1),menuFocus==i?p.amber:accent,1.6f);
    };
    auto chip=[&](R r,String s,int id,int value,bool on=false){
        box(r,on?accent:p.keyface);
        centre(r,s,16,on?p.well:ink);
        action(r,id,value);
    };
    auto eyebrow=[&](float y,const String& v){txt({x,y,W,19},v,13,dim,true);};
    auto row=[&](float y,String name,String detail,int id,int value=0,String key={}){
        R r(x,y,W,61);
        box(r,p.field);
        const float space=key.isEmpty()?48.f:130.f;
        txt({x+16,y+6,W-space,25},name,18,ink,true);
        txt({x+16,y+30,W-50,24},detail,15,dim);
        if(key.isNotEmpty())right({x+W-133,y+7,117,24},key,14,dim,true);
        else{
            g.setColour(dim);g.drawLine(x+W-23,y+25,x+W-17,y+31,1.7f);g.drawLine(x+W-17,y+31,x+W-23,y+37,1.7f);
        }
        action(r,id,value);
    };
    auto banner=[&](String heading,String sub){
        txt({x,87,W,43},heading,31,ink,true);
        txt({x,130,W,41},sub,16,dim,false,Justification::topLeft,2);
    };
    auto back=[&](int pageId,String name,float y=590.f){
        chip({x,y,171,41},name,Go,pageId);
    };
    auto foot=[&](String str){
        const bool tip=Time::getMillisecondCounterHiRes()<messageUntil;
        line(x,650,x+W,650);
        txt({x,659,W,44},tip?info:str,15,tip?p.amber:dim,false,Justification::centredLeft,2);
    };
    // Overlay intercepts the complete pad area. The header still offers Mark and Close.
    g.setColour(Colours::black.withAlpha(.42f));g.fillRect(0.f,61.f,1120.f,677.f);
    box({405,66,703,659},Colours::black.withAlpha(.22f),14);
    box({410,62,697,657},p.plate,13);
    box({410,62,192,657},p.well,13);
    g.setColour(p.well);g.fillRect(580.f,63.f,23.f,655.f);
    frame({410,62,697,657},ink.withAlpha(.22f));line(603,63,603,718);
    txt({433,94,153,25},"APP MENU",15,dim,true);
    int active=menuPage;
    if(menuPage==StartPage||menuPage==PresetPage)active=SessionPage;
    if(menuPage==GuidePage||menuPage==KeysPage)active=HelpPage;
    const char* labels[]{"Session","Export","Audio","Themes","Tutorials"};
    for(int i=0;i<5;i++){
        R r(423,142.f+i*55,167,47);
        bool on=i==active;
        if(on)box(r,accent);
        drawNavGlyph(g,i,r.getX()+14,r.getY()+13,on?p.well:dim);
        txt(r.withTrimmedLeft(48),labels[i],18,on?p.well:ink,true);
        action(r,Go,i);
    }
    line(434,553,579,553);
    txt({434,568,146,23},theme?finishLabel(theme):String("After 16"),16,ink,true);
    txt({434,593,147,21},"v0.4.0   /   STREAMS",12.5f,dim,true);
    txt({434,642,148,23},"F10    Close menu",15,dim);
    txt({434,669,148,23},"Esc    Stop & close",15,dim);
    const auto& st=runtime.link.view().state;
    const auto& session=st.session;
    const auto slot=String(session.slot?"B":"A");
    if(menuPage==SessionPage){
        banner("Session",title.substring(0,35)+(dirty()?"   /   Unsaved changes":"   /   Pattern "+slot));
        row(175,"New session","Start empty or choose a preset.",Go,StartPage,"Ctrl + N");
        row(244,"Open session","Load a saved .emxstudy file.",OpenItem,0,"Ctrl + O");
        row(313,"Save",documentImage.getSize()>0?"Update both patterns and the samples in use.":"Choose a file for both patterns and their samples.",SaveItem,0,"Ctrl + S");
        row(382,"Save as","Save under a different name and work in that file.",SaveCopy,0,"Ctrl + Shift + S");
        eyebrow(467,"RECENT SESSIONS");
        if(recents.isEmpty()){
            txt({x,492,W,40},"Your last three sessions will appear here.",16,dim);
        }else{
            right({x+313,462,125,28},"Clear list",15,accent,true);
            action({x+349,461,94,31},ClearLog);
            for(int i=0;i<recents.size();++i){
                const File f(recents[i]);
                R r(x,498.f+i*46,W,41);box(r,p.field);
                txt({x+14,r.getY(),253,41},f.getFileNameWithoutExtension(),16,ink,true);
                right({x+270,r.getY(),157,41},f.getParentDirectory().getFileName(),15,dim);
                action(r,Recent,i);
            }
        }
        foot("Both A and B share one file. Older sessions open safely and save under a new name.");
    }else if(menuPage==StartPage){
        banner("New session","Choose how to start. Your current session stays open until you choose a project.");
        row(195,"Empty project","Two blank patterns on the six-track instrument.",NewBlank);
        row(268,"Load a preset","Choose a starting groove with two patterns.",Go,PresetPage);
        back(SessionPage,"Back to session");
        foot("You will be asked to save any changes before the current session is replaced.");
    }else if(menuPage==PresetPage){
        banner("Choose a preset","Each preset opens in Manual. Your edits go to a new file.");
        row(188,"After 16","150 BPM    /    Moving hats and a seven-step metal hit.",NewAfter);
        row(261,"Response","Six parts with a second synth and a fuller kick.",NewResponse);
        row(334,"Night Relay","The original four-part groove. Two spare rows.",NewRelay);
        row(407,"Rainforest","Bending kicks and four granular streams. Press D.",NewForest);
        back(StartPage,"Back to new");
        foot("Use Open session for one of your own saved grooves.");
    }else if(menuPage==ExportPage){
        banner("Export","Pattern "+slot+"   /   "+String(session.tempo*.1,1)+" BPM     ·     48 kHz   /   24-bit WAV");
        const char* mode[]{"Stereo mix","Track stems","Sample set"};
        for(int i=0;i<3;i++)chip({x+151*i,180,141,44},mode[i],ChooseExport,i,exportMode==i);
        if(exportMode!=2){
            eyebrow(248,"MASTER BARS");
            for(int i=0;i<5;++i)chip({x+i*90,276,83,42},String(lengths[i]),BarCount,i,exportBars==lengths[i]);
            chip({x,333,215,41},"Exact length",FxTail,0,!exportTail);
            chip({x+225,333,218,41},"Add 2 s tail",FxTail,1,exportTail);
            txt({x,393,W,26},String(exportBars*2400./session.tempo+(exportTail?2.:0.),2)+" seconds   /   Starts on beat one",17,ink,true);
            txt({x,425,W,72},exportMode==0?"Current mutes, effects and master settings. Only programmed notes are rendered. Live and Weave generation are excluded.":"Six tracks plus programmed voices. Each has separate effects and master processing. Live and Weave generation are excluded.",16,dim,false,Justification::topLeft,3);
        }else{
            eyebrow(254,"BOTH PATTERNS");
            const char* names[]{"Kick","Open hat","Closed hat","Snare"};
            for(int i=0;i<4;i++){
                R r(x+(i%2)*225,283.f+(i/2)*50,218,43);box(r,p.field);
                txt(r.withTrimmedLeft(14),names[i],16,ink,true);
                right(r.withTrimmedRight(14),"A + B",14,accent,true);
            }
            txt({x,394,W,92},"Eight edited hits and a track map. Includes raw mono copies of imported drum sources. Recordings used only by the four granular streams are excluded.",16,dim,false,Justification::topLeft,4);
        }
        if(renderJob.valid()){
            box({x,506,W,49},p.field);centre({x,506,W,49},"Rendering in the background...",17,accent);
        }else chip({x,506,W,49},exportMode==0?"Export mix...":exportMode==1?"Export stems...":"Export sample set...",RunExport,0,true);
        if(lastExport!=File{}){
            txt({x,573,285,42},lastExport.getFileName(),15,dim);
            chip({x+294,574,149,40},"Show in folder",ShowExport,0);
        }
        foot(exportMode==0?"Choose a new WAV filename. Existing files are protected.":"Choose a parent folder. A new named folder will be created inside it.");
    }else if(menuPage==AudioPage){
        banner("Audio","Windows shared stereo   /   WASAPI");
        row(188,"Output device",runtime.connected()?runtime.name:"Choose a stereo output",AudioConfig,0);
        row(260,"Sample rate",runtime.connected()?String(runtime.rate)+" Hz":"Connect an output first",AudioConfig,1);
        row(332,"Buffer size",runtime.connected()?String(runtime.frames)+" frames   /   "+String(1000.*runtime.frames/std::max(1,runtime.rate),1)+" ms per block":"Connect an output first",AudioConfig,2);
        chip({x,410,214,44},"Retry default",AudioRetry,0,true);
        if(runtime.connected())chip({x+226,410,217,44},"Disconnect",AudioOff,0);
        eyebrow(483,"DIAGNOSTICS");
        row(511,runtime.hasMark()?"Save timing report":"Mark playback",runtime.hasMark()?"Stop, then save or discard the first mark.":"Press M if you hear a crackle. No audio is recorded.",ReportItem,0,"M");
        if(runtime.error.isNotEmpty())txt({x,583,W,51},runtime.error,15,p.amber,false,Justification::centredLeft,2);
        foot("Stop playback before changing outputs. The buffer determines how often the device requests audio.");
    }else if(menuPage==ThemePage){
        banner("Device themes","Select a finish to apply it immediately. This choice stays on this computer.");
        const char* names[]{"Ion Blue","Rhythm","Cult of 23"};
        const char* notes[]{"Electribe inspired","Roland inspired","High contrast"};
        for(int i=0;i<3;++i){
            const auto y=183.f+i*120;
            paintSignature(g,2*i+1,{x+1,y+14,32,28});
            txt({x,y+46,146,25},names[i],19,ink,true);
            txt({x,y+72,145,22},notes[i],14.5f,dim);
            for(int j=0;j<2;j++){
                const auto n=2*i+1+j;
                const auto& f=finishFor(n);
                R r(x+147+j*151,y,142,101);
                box(r,f.plate);frame(r,n==theme?accent:ink.withAlpha(.18f),n==theme?2.5f:1.f);
                const auto sx=r.getX()+12;
                box({sx,y+12,118,18},f.field,3);
                box({sx+5,y+17,42,7},f.mint,1.5f);
                box({sx+95,y+17,17,7},f.amber,1.5f);
                for(int pad=0;pad<6;++pad){
                    R b(sx+20*pad,y+36,17,19);
                    const bool lit=pad==0||pad==3;
                    box(b,lit?f.pale:pad==4?f.amber:f.keyface,2);
                    if(lit)box({b.getX()+5,y+39,7,2},f.well,1);
                }
                txt({sx,y+62,92,28},j?"Dark":"Light",16,f.white,true);
                if(theme==n){
                    g.setColour(f.mint);
                    g.drawLine(sx+98,y+76,sx+103,y+82,2.4f);
                    g.drawLine(sx+103,y+82,sx+114,y+69,2.4f);
                }
                action(r,PickTheme,n);
            }
            line(x,y+110,x+W,y+110);
        }
        chip({x,565,192,49},theme==0?"After 16   /   Selected":"After 16   /   Original",PickTheme,0,theme==0);
        chip({x+201,565,W-201,49},theme==canopyId?"Canopy   /   Selected":"Canopy   /   Default",PickTheme,canopyId,theme==canopyId);
        const auto& rain=finishFor(canopyId);
        for(int i=0;i<3;i++){g.setColour(i==0?rain.pale:i==1?rain.mint:rain.amber);g.fillRect(x+211+i*5,581.f,3.f,16.f);}
        foot("The finish changes the instrument and this menu. It leaves the sound, tempo and session file alone.");
    }else if(menuPage==HelpPage){
        banner("Tutorials","Short lessons you can open while the pattern plays.");
        const char* hint[]{"Program drums and bass.","Try a 15-step hat and Meet Kick.","Import, edit and export your own samples.",
            "Put an echo on a single hit.","Use Repeat, Random, Continue and Answer.","Let S2 respond to S1 for four bars."};
        for(int i=0;i<6;++i)row(171.f+i*68,"0"+String(i+1)+"     "+chapter[i],hint[i],Lesson,i);
        chip({x,586,W,44},"Keyboard shortcuts",Go,KeysPage);
        foot("Reading a lesson never loads a preset or edits your music.");
    }else if(menuPage==GuidePage){
        const auto& lesson=guide[lessonId];
        banner(chapter[lessonId],"Lesson "+String(lessonId+1)+" of 6");
        for(int i=0;i<3;++i){
            float y=177.f+i*131;
            box({x,y+2,29,29},p.field);
            centre({x,y+2,29,29},String(i+1),16,accent);
            txt({x+42,y,W-42,31},lesson.head[i],19,ink,true);
            txt({x+42,y+32,W-43,87},lesson.body[i],17,dim,false,Justification::topLeft,4);
        }
        back(HelpPage,"All tutorials");
        if(lessonId<5)chip({x+238,590,205,41},"Next lesson",Lesson,lessonId+1,true);
        else chip({x+238,590,205,41},"Back to playing",Dismiss,0,true);
        foot("F10 closes this menu without stopping playback. F1 opens the tutorials.");
    }else{
        banner("Keyboard shortcuts","Use the keyboard while the instrument has focus.");
        const char* keys[]{"Space","Esc","M","F10","F1","Ctrl + N","Ctrl + O","Ctrl + S","Ctrl + Shift + S","Ctrl + E","Ctrl + ,"};
        const char* meanings[]{"Play or stop","Stop and close the menu","Mark an audio glitch","Open or close the menu","Open tutorials","New session","Open session","Save","Save as","Export","Audio settings"};
        for(int i=0;i<11;++i){
            const float y=167.f+36*i;
            txt({x,y,155,33},keys[i],16,accent,true);
            txt({x+171,y,W-172,33},meanings[i],16,ink);
            line(x,y+34,x+W,y+34);
        }
        back(HelpPage,"All tutorials");
        foot("Use Tab or the up and down arrows to move, Enter to choose and Backspace to go back.");
    }
    action({1046,16,44,40},Dismiss);
    action({632,20,82,32},ReportItem);
}
} // namespace studio
