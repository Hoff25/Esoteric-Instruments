// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include "Rack.h"
#include <algorithm>
#include <chrono>

namespace studio {
using namespace juce;
using namespace emx;
using WeakPanel=Component::SafePointer<Panel>;

void Panel::clearIdea(bool notify){
    if(notify && (idea || runtime.link.view().state.audition>=0)) submit({Op::Cancel});
    idea.reset();
}
void Panel::selectPart(int id){
    if(id!=part){
        clearIdea();
        picked=-1;page=0;focusStep=0;endMode=false;pinMode=false;
        part=id;
        const auto& s=runtime.link.view().state.session;
        meetStep=0;
        const auto& p=s.patterns[s.slot];
        if(id!=Accent)for(int j=0;j<p.length[id];++j)if(p.steps[id][j]){meetStep=j;break;}
        if(part==Accent)tab=0;
        resetRange();
    }
}
void Panel::resetRange(){
    if(part==Accent)return;
    const auto& s=runtime.link.view().state.session;
    const auto& p=s.patterns[s.slot];
    const int n=p.length[part];
    request.part=part;
    request.source=algo==3?(part==Bass?Answer:Bass):part;
    request.first=0;request.last=algo==3?p.length[request.source]-1:std::max(0,n/2-1);
    request.from=algo==3?0:n/2;request.to=n-1;
    request.replace=false;
    variant=0;
}
static bool different(const Row& r,const Pattern& p,int part){
    const auto old=p.row(part);
    for(int i=0;i<64;i++)
        if(r.hit[i]!=old.hit[i] || ((part==Bass||part==Answer) &&
           (r.gate[i]!=old.gate[i]||r.note[i]!=old.note[i])))return true;
    return false;
}
void Panel::suggest(bool reroll){
    auto& b=runtime.link;
    const auto& st=b.view().state;
    const auto& p=st.session.patterns[st.session.slot];
    if(part==Accent || st.live || st.weave || st.pending!=-1 || b.pending()){
        message("Finish pending edits, pattern changes, Weave or Live first.");return;
    }
    clearIdea();
    if(algo && !st.gen){message("Switch MANUAL to GEN before generating a variation.");return;}
    if(reroll && algo){drawSeed=drawSeed>=2147483640?1:drawSeed+1;variant=0;}
    request.gen=st.gen; request.mode=FillMode(algo);
    request.seed=drawSeed;request.variation=variant;
    const auto& ex=lessons[request.source];
    const auto result=fill(p,request,ex?&*ex:nullptr);
    if(!result.ok){message(result.message);return;}
    if(!different(result.row,p,part)){
        message(String(result.message)+"  /  No change. Try empty steps or select Replace.");return;
    }
    Command c{Op::Audition,part,0,algo?1:0};
    c.row=result.row;c.revision=st.revision;idea=c;
    page=request.from/16;
    submit(c);
    message(String(result.message)+(st.playing?"  /  Listen on the next track cycle.":"  /  Press Play to hear once.")+"  Keep writes the outlined steps.");
}
void Panel::studioTick(){
    const auto& st=runtime.link.view().state;
    const auto& p=st.session.patterns[st.session.slot];
    if(lastSlot!=st.session.slot){
        lastSlot=st.session.slot;page=0;focusStep=0;picked=-1;
        clearIdea(false);resetRange();
    }
    if(part!=Accent){
        const int n=p.length[part];
        focusStep=std::min(focusStep,n-1);
        meetStep=std::min(meetStep,n-1);
        if(request.to>=n || request.last>=p.length[request.source])resetRange();
    }
    if(idea && (idea->revision!=st.revision || (idea->value&&!st.gen)))clearIdea(false);
    if(importing.valid() && importing.wait_for(std::chrono::seconds(0))==std::future_status::ready && !runtime.link.pending())
        readFile();
    if(!st.live || !st.gen || st.nextReply<0 || st.ready || st.frozen || runtime.link.pending())return;
    if(st.nextReply==sentBar && st.run==sentRun)return;
    sentBar=st.nextReply;sentRun=st.run;
    FillRequest req;
    req.mode=FillMode::Answer;req.source=Bass;req.part=Answer;req.first=req.from=0;req.last=req.to=15;
    req.gen=true;req.low=request.low;req.high=request.high;
    req.count=3;req.spacing=2;req.seed=int((st.run*1291u+st.nextReply*269u)&0x7fffffffu);
    req.variation=(st.nextReply-st.listenBar-1)%3;
    const auto result=fill(p,req,lessons[Bass]?&*lessons[Bass]:nullptr);
    if(!result.ok || !different(result.row,p,Answer)){message(result.message);return;}
    Command c{Op::Reply,Answer,st.nextReply};
    c.row=result.row;c.revision=st.revision;c.run=st.run;submit(c);
}
void Panel::moveControl(const Hit& h, Command c){
    if(h.action==Action::Setting)tool(c);
    else submit(c);
}
void Panel::showDevices(bool open){
    if(devicesOpen==open)return;
    finishDrag();
    if(throwPart>=0){submit({Op::Throw,throwPart,0,0});throwPart=-1;}
    devicesOpen=open;
    hits.clear();hover=-1;messageUntil=0;
    setMouseCursor(MouseCursor::NormalCursor);
    repaint();
}
void Panel::tool(Command c){
    const int v=c.value;
    const auto& st=runtime.link.view().state;
    const auto& p=st.session.patterns[st.session.slot];
    if(c.index==Workspace){showDevices(v!=0);return;}
    if(c.index==VoiceSelect){
        deviceVoice=v;showDevices(true);hits.clear();hover=-1;messageUntil=0;return;
    }
    if(devicesOpen){
        switch(c.index){
            case VoiceSource:voiceMenu();break;
            case VoiceImport:choose(voiceTarget+deviceVoice);break;
            case UseKick:
                if(st.pending>=0){message("Wait for the pattern change first.");return;}
                submit({Op::Source,Kick,st.session.slot+1,0});
                if(st.playing)message("The kick model takes over on the next bar.");
                break;
            case WeaveSwitch:
                if(st.weave){submit({Op::Weave,0,0,0});return;}
                if(st.live||st.audition>=0){message("Finish Live or cancel your Fill audition first.");return;}
                if(!st.gen||!st.playing){message("Start playback and switch Manual to GEN, then press Weave.");return;}
                submit({Op::Weave,0,0,1});
                break;
            default:break;
        }
        return;
    }
    if(c.index==Tab){
        messageUntil=0;
        if(part==Accent && v){message("Select a drum or synth first. Accent follows the master bar.");return;}
        tab=v;endMode=pinMode=false;
        if(tab==5 && part!=Answer)selectPart(Answer);
        if(tab==4 && !idea)resetRange();
        return;
    }
    if(part==Accent)return;
    if(c.index>=Algorithm && c.index<=Replace)clearIdea();
    switch(c.index){
        case MeetStep:meetStep=v;break;
        case MeetLimit:meetBars=v;break;
        case MeetArm:{
            if(st.meetPart>=0){submit({Op::Meet});break;}
            if(!st.playing||st.live||st.audition>=0||part==Kick||st.pending>=0||st.land){
                message("Play a stable pattern without any previews. Choose a row to meet the kick.");break;
            }
            if(!p.steps[part][meetStep]||st.session.mute[part]||st.session.mute[Kick]){
                message("Choose a lit pad. Unmute this track and the kick.");break;
            }
            submit({Op::Meet,part,meetStep,meetBars});break;
        }
        case Page:page=v;break;
        case SetEnd:endMode=!endMode;pinMode=false;break;
        case PinMode:pinMode=!pinMode;endMode=false;break;
        case Algorithm:algo=v;resetRange();break;
        case First:request.first=v;break;
        case Last:request.last=v;break;
        case From:request.from=v;break;
        case To:request.to=v;break;
        case Spacing:request.spacing=v;break;
        case Count:request.count=v;break;
        case Low:request.low=v;break;
        case High:request.high=v;break;
        case Landing:request.landing=v==23?0:v;break;
        case Replace:request.replace=!request.replace;break;
        case SourcePart:sourceMenu();break;
        case Try:suggest(true);break;
        case Variant:variant=v;suggest(false);break;
        case Apply:{
            if(st.live){
                if(!st.replyNumber||st.skipped){message("Wait for a sounding reply to keep.");return;}
                Command k{Op::Keep,Answer,st.bar,2};k.revision=st.revision;k.run=st.run;
                submit(k);
            }else if(idea){
                auto k=*idea;k.op=Op::Keep;submit(k);idea.reset();
            }else message("Try a fill before pressing Keep.");
            break;
        }
        case Clear:clearIdea(false);submit({Op::Cancel});break;
        case Teach:{
            if(!st.gen){message("Enable GEN before adding a phrase example.");return;}
            auto& lesson=lessons[request.source];
            if(lesson){lesson.reset();message("Example removed.");}
            else {lesson=p.row(request.source);message("This source row will guide Continue and Answer until you forget it or load a session.");}
            clearIdea();break;
        }
        case ReplyLive:{
            if(st.live){submit({Op::Cancel});break;}
            if(st.weave){message("Turn off Weave on Devices first.");return;}
            if(!st.gen||!st.playing){message("Press Play and light GEN first. Live listens to S1 for one full bar.");return;}
            if(st.pending>=0||p.length[Bass]!=16||p.length[Answer]!=16||p.division[Bass]||p.division[Answer]){
                message("Use 16 steps at 1/16 on S1 and S2. Cancel any queued A/B change.");return;
            }
            if(st.session.mute[Answer]){message("Unmute S2 to hear its reply.");return;}
            selectPart(Answer);clearIdea();
            submit({Op::Live,Answer});break;
        }
        case FreezeLive:
            if(st.frozen)sentBar=-1;
            submit({Op::Freeze,Answer,0,!st.frozen});break;
        case Pick:soundMenu();break;
        case Import:choose();break;
        case Listen:
            if(selectedSource())submit({Op::Listen,part,0,selectedSource()});
            else if(p.sound[part].source==0)submit({Op::Preview,part});
            else message("Assign Model, then click the track number to hear it.");
            break;
        case Assign:
            if(st.pending>=0){message("Wait for the pattern change first.");return;}
            submit({Op::Listen,part,0,0});submit({Op::Source,part,st.session.slot+1,selectedSource()});
            picked=-1;break;
        case ThrowOnce:throwPart=part;submit({Op::Throw,part,0,1});break;
        default:break;
    }
}
void Panel::sourceMenu(){
    PopupMenu m;
    const char* names[]={"Kick","Open hat","Closed hat","S1 Bass","Snare","S2 Answer"};
    for(int i=0;i<Accent;++i)m.addItem(i+1,names[i],i!=part,i==request.source);
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this),[w=WeakPanel(this)](int id){
        if(!w||id<=0||w->part==Accent||id-1==w->part)return;
        w->clearIdea();
        const auto& s=w->runtime.link.view().state.session;
        w->request.source=id-1;w->request.first=0;w->request.last=s.patterns[s.slot].length[id-1]-1;
    });
}
int Panel::selectedSource() const{
    const auto& s=runtime.link.view().state.session;
    return picked>=0?picked:(part<Accent?s.patterns[s.slot].sound[part].source:0);
}
String Panel::sourceName(int id) const{
    if(id<userBase)return Rack::name(id);
    const auto& a=runtime.assets[id-userBase];
    return a ? a->name : "Missing WAV";
}
void Panel::soundMenu(){
    PopupMenu m;
    const auto choice=selectedSource();
    m.addItem(1,"Original model",true,choice==0);
    for(int i=1;i<userBase;++i){
        if(i==1||i==5||i==9)m.addSectionHeader(i==1?"Clean":i==5?"Driven":"Metal");
        m.addItem(1+i,sourceName(i),true,choice==i);
    }
    bool any=false;
    for(int j=0;j<userCount;++j)if(runtime.assets[j]){
        if(!any)m.addSectionHeader("My WAVs");
        any=true;m.addItem(1+userBase+j,sourceName(userBase+j),true,choice==userBase+j);
    }
    m.addSeparator();m.addItem(100,"Import WAV...");
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMinimumWidth(220),
        [w=WeakPanel(this),id=part,serial=sessionSerial](int n){
            if(!w || n<=0||serial!=w->sessionSerial||id!=w->part)return;
            if(n==100){w->choose();return;}
            w->picked=n-1;w->submit({Op::Listen,id,0,n-1});
            w->message("Choose Assign to use "+w->sourceName(n-1)+".");
        });
}
void Panel::voiceMenu(){
    PopupMenu m;
    const auto& state=runtime.link.view().state;
    const auto slot=state.session.slot;
    const auto current=state.session.patterns[slot].devices.voice[deviceVoice][VSource];
    m.addSectionHeader("Internal sources");
    const char* names[]={"Throat","Modem","Syllables","Whistle","Cicada"};
    for(int i=0;i<internalTapes;++i)m.addItem(1+i,names[i],true,current==i);
    bool first=true;
    for(int i=0;i<userCount;++i)if(runtime.assets[i]){
        if(first)m.addSectionHeader("My WAVs");
        first=false;
        m.addItem(1+userBase+i,sourceName(userBase+i),true,current==userBase+i);
    }
    m.addSeparator();m.addItem(100,"Import WAV...");
    m.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMinimumWidth(240),
        [w=WeakPanel(this),id=deviceVoice,serial=sessionSerial,slot](int n){
            if(!w||n<=0||serial!=w->sessionSerial||id!=w->deviceVoice||!w->devicesOpen)return;
            const auto& st=w->runtime.link.view().state;
            if(slot!=st.session.slot||st.pending>=0){w->message("Pattern changed. Select the voice source again.");return;}
            if(n==100){w->choose(voiceTarget+id);return;}
            Command c{Op::Device,id+1,VSource,n-1};c.run=slot+1;
            w->submit(c);
        });
}
void Panel::choose(int target){
    if(importing.valid()||chooser){message("Wait for the current import.");return;}
    const auto& st=runtime.link.view().state;
    if(st.pending>=0){message("Wait for the pattern change first.");return;}
    chooser=std::make_unique<FileChooser>(target>=voiceTarget?"Choose a voice WAV, up to 8 seconds":"Choose a one-shot, up to 8 seconds",File{},"*.wav",true);
    chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
        [w=WeakPanel(this),id=target<0?part:target,slot=st.session.slot,serial=sessionSerial](const FileChooser& ch){
            if(!w)return;
            auto f=ch.getResult();w->chooser.reset();
            if(serial!=w->sessionSerial||slot!=w->runtime.link.view().state.session.slot){
                w->message("Pattern changed. Choose the WAV again.");return;
            }
            if(f!=File{})w->import(f,id);
        });
}
bool Panel::isInterestedInFileDrag(const StringArray& names){
    return menuPage==ClosedPage && names.size()==1 && names[0].endsWithIgnoreCase(".wav");
}
void Panel::filesDropped(const StringArray& names,int x,int y){
    if(whenStopped||chooser||confirming||!isInterestedInFileDrag(names))return;
    const auto k=scale();if(k<=0)return;
    const float px=(x-(getWidth()-designWidth*k)*.5f)/k, py=(y-controlsTop(k))/k;
    if(devicesOpen){
        int target=deviceVoice;
        if(px>=28&&px<=1092&&py>=556&&py<698)target=int((py-556)/37);
        else if(px<344||px>1092||py<140||py>496){message("Drop your WAV on the granular editor or a voice row.");return;}
        import(File(names[0]),voiceTarget+target);return;
    }
    if(py>=678&&py<709&&px>=30&&px<1092){
        import(File(names[0]),voiceTarget+int((px-30)/267));return;
    }
    int id=part;
    if(px>=30&&px<=495&&py>=167&&py<467)id=int((py-167)/50);
    import(File(names[0]),id);
}
void Panel::import(const File& file,int id){
    if(importing.valid()){message("One WAV at a time.");return;}
    if(id<0||id==Accent||id==Bass||id==Answer||id>=voiceTarget+streamCount){message("Drop a WAV on a drum or open Devices to load a granular source.");return;}
    const auto& st=runtime.link.view().state;
    if(st.pending>=0){message("Wait for the pattern change first.");return;}
    const auto& s=st.session;
    int slot=-1;
    for(int i=0;i<userCount;++i){
        if(runtime.assets[i])continue;
        bool inUse=false;
        for(const auto& p:s.patterns){
            for(const auto& a:p.sound)if(a.source==userBase+i)inUse=true;
            for(const auto& v:p.devices.voice)if(v[VSource]==userBase+i)inUse=true;
        }
        if(!inUse){slot=i;break;}
    }
    if(slot<0){message("32 WAVs loaded. Save and reopen to release unused sounds.");return;}
    importId=slot+userBase;importPart=id;importSerial=sessionSerial;importSlot=s.slot;
    importSource=id>=voiceTarget?s.patterns[s.slot].devices.voice[id-voiceTarget][VSource]:-1;
    try{
        importing=std::async(std::launch::async,[file]{
            Loaded a;a.asset=loadWave(file,a.error);return a;
        });
        message("Checking WAV...");
    }catch(...){message("Could not start import. Current sound retained.");}
}
void Panel::readFile(){
    Loaded result;
    try{result=importing.get();}catch(...){message("Could not decode WAV.");return;}
    if(importSerial!=sessionSerial)return;
    if(!result.asset){message(result.error);return;}
    const int slot=importId-userBase;
    runtime.assets[slot]=std::move(result.asset);
    Command cmd{Op::Bind,importPart>=voiceTarget?0:importPart,0,importId};cmd.sample=runtime.assets[slot]->view();
    if(!runtime.link.submit(cmd)){runtime.assets[slot].reset();message("Import failed. Retry after Stop.");return;}
    const auto& st=runtime.link.view().state;
    if(importSlot!=st.session.slot||st.pending>=0){message("Imported to My WAVs. Select a sound to assign.");return;}
    if(importPart>=voiceTarget){
        const int voice=importPart-voiceTarget;
        if(st.session.patterns[importSlot].devices.voice[voice][VSource]!=importSource){
            message("Voice source changed. The import is available in My WAVs.");return;
        }
        Command c{Op::Device,voice+1,VSource,importId};c.run=importSlot+1;
        if(!runtime.link.submit(c)){message("Select your import from My WAVs to assign it.");return;}
        message(String("Stream ")+String(voice+1)+" WAV assigned. Try Shred. Saving the session embeds your original audio.");
        return;
    }
    selectPart(importPart);tab=2;picked=importId;
    if(runtime.link.running())submit({Op::Listen,part,0,picked});
    message("WAV ready. Assign it to this track or choose another sound. Original file untouched.");
}
} // namespace studio
